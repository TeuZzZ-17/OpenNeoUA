// zndNet client: connection, session join/leave and packet handling.
#include "zndNet.h"

namespace ZNDNet
{

ZNDClient::ZNDClient(const std::string &servstring)
: ZNDNet(servstring)
{
    cSessionsReqTimeNext = 0;
    cME.status = NetUser::STATUS_DISCONNECTED;
    eStatus = 0;
}

void ZNDClient::ProcessSystemPkt(Pkt* pkt)
{
    if (!pkt)
        return;

    if (pkt->datasz < 1 )
        return;

    MemReader rd(pkt->data + 1, pkt->datasz - 1);

    switch(pkt->data[0])
    {
        case SYS_MSG_CONNECTED:
            {
                if (cME.status == NetUser::STATUS_CONNECTING)
                {
                    cServHasLobby = rd.readU8() != 0;
                    uint64_t ID = rd.readU64();
                    std::string nm;
                    rd.readSzStr(nm);
                    cME.name = nm;
                    cME.ID = ID;
                    cME.status = NetUser::STATUS_CONNECTED;

                    Events_Push( std::make_unique<EventNameID>(EVENT_CONNECTED, cServHasLobby, cME.name, cME.ID) );

                    cTimeOut = ttime.GetTicks() + TIMEOUT_USER;
                }
            }
            break;

        case SYS_MSG_DISCONNECT:
            {
                eStatus = 0;
                threadsEnd = true;
                Events_Push( std::make_unique<Event>(EVENT_DISCONNECT, ERR_DISCONNECT_SERVER) );
            }
            break;

        case SYS_MSG_SES_JOIN:
            {
                cLeader = (rd.readU8() == 1);
                cME.sesID = rd.readU64();
                rd.readSzStr( cJoinedSessionName );
                eStatus &= ~(FLAGS_USERS_LIST_GET | FLAGS_USERS_LIST_UPD);
                eStatus |= FLAGS_SESSION_JOINED;

                Events_Push( std::make_unique<EventNameID>(EVENT_SESSION_JOIN, 0, cJoinedSessionName, cME.sesID) );
            }
            break;

        case SYS_MSG_SES_LEAVE:
            {
                cLeader = false;
                cME.sesID = 0;
                eStatus &= ~(FLAGS_SESSION_JOINED | FLAGS_USERS_LIST_GET | FLAGS_USERS_LIST_UPD);

                Events_Push( std::make_unique<Event>(EVENT_SESSION_LEAVE, rd.readU8()) );
            }
            break;

        case SYS_MSG_SES_LEAD:
            {
                if (cME.sesID)
                {
                    cLeader = (rd.readU8() == 1);
                    Events_Push( std::make_unique<Event>(EVENT_SESSION_LEAD, cLeader ? 1 : 0) );
                }
            }
            break;

        case SYS_MSG_PING:
            if (rd.size() == 4)
            {
                uint32_t seq = rd.readU32();
                auto rfdat = std::make_shared<RefDataWStream>();
                rfdat->writeU8(SYS_MSG_PING);
                rfdat->writeU32(seq);

                Send_PushData( std::make_unique<SendingData>(cServAddress, 0, rfdat, PKT_FLAG_SYSTEM) );

                cTimeOut = ttime.GetTicks() + TIMEOUT_USER;
            }
            break;

        case SYS_MSG_DELIVERED:
            if (rd.size() == 4)
            {
                uint32_t seq = rd.readU32();
                ConfirmReceive( AddrSeq(cServAddress, seq) );
            }
            break;

        case SYS_MSG_RETRY:
            if (rd.size() == 12)
            {
                uint32_t seq = rd.readU32();
                uint32_t from = rd.readU32();
                uint32_t upto = rd.readU32();
                ConfirmRetry( AddrSeq(cServAddress, seq), from, upto );
            }
            break;

        case SYS_MSG_SES_CLOSE:
            if (rd.size() == sizeof(uint32_t))
            {
                if (eStatus & FLAGS_SESSION_JOINED)
                    Events_Push( std::make_unique<Event>(EVENT_SESSION_END, rd.readU32()) );
            }
            break;

        case SYS_MSG_CONNERR:
            if (cME.status == NetUser::STATUS_CONNECTING && rd.size() == 1)
            {
                uint8_t type = rd.readU8();
                if (type == ERR_CONN_FULL || type == ERR_CONN_NAME)
                {
                    threadsEnd = true; //Go to
                    Events_Push( std::make_unique<Event>(EVENT_CONNERR, type) );
                }
            }
            break;

        default:
            break;
    }
}

void ZNDClient::ProcessRegularPkt(Pkt* pkt)
{
    if (!pkt)
        return;

    if (pkt->datasz < 1 )
        return;

    MemReader rd(pkt->data + 1, pkt->datasz - 1);

    switch(pkt->data[0])
    {
        case USR_MSG_LIST_GAMES: //New sessions list arrived -> mark it's
            {
                if (rd.size() < 4)
                    return;

                uint32_t numSessions = rd.readU32();

                // The count comes from the network: no more than what the packet can hold
                // (every entry is at least ID, users, max users, password flag and end of name)
                numSessions = std::min<size_t>(numSessions, (rd.size() - rd.tell()) / (8 + 4 + 4 + 1 + 1));

                eStatus &= (~FLAGS_SESSIONS_LIST_GET);

                cSessions.resize(numSessions);

                for(uint32_t i = 0; i < numSessions; i++)
                {
                    SessionInfo *inf = &cSessions[i];
                    inf->ID = rd.readU64();
                    inf->players = rd.readU32();
                    inf->max_players = rd.readU32();
                    inf->pass = rd.readU8() > 0;
                    rd.readSzStr(inf->name);
                }

                eStatus |= FLAGS_SESSIONS_LIST_GET | FLAGS_SESSIONS_LIST_UPD;
                Events_Push( std::make_unique<Event>(EVENT_SESSION_LIST, 0) );
            }
            break;

        case USR_MSG_SES_USERLIST:
            {
                if (rd.size() < 4)
                    return;

                uint32_t numUsers = rd.readU32();
                numUsers = std::min<size_t>(numUsers, (rd.size() - rd.tell()) / (8 + 1)); // ID and end of name

                eStatus &= (~FLAGS_USERS_LIST_GET);

                cUsers.resize(numUsers);

                for(uint32_t i = 0; i < numUsers; i++)
                {
                    UserInfo *inf = &cUsers[i];
                    inf->ID = rd.readU64();
                    rd.readSzStr(inf->name);
                }

                eStatus |= FLAGS_USERS_LIST_GET | FLAGS_USERS_LIST_UPD;
                Events_Push( std::make_unique<Event>(EVENT_USER_LIST, 0) );
            }
            break;

        case USR_MSG_SES_USERJOIN: //Somebody join to session where you
            {
                UserInfo inf;
                inf.lead = false;

                inf.ID = rd.readU64();
                rd.readSzStr(inf.name);

                cUsers.push_back(inf);

                eStatus |= FLAGS_USERS_LIST_UPD;
                Events_Push( std::make_unique<EventNameID>(EVENT_USER_ADD, 0, inf.name, inf.ID) );
            }
            break;

        case USR_MSG_SES_USERLEAVE: //Somebody leav session where you
            {
                uint64_t UID = rd.readU64();
                uint8_t tp = rd.readU8();

                for(UserInfoVect::iterator it = cUsers.begin(); it != cUsers.end(); it++)
                {
                    if (it->ID == UID)
                    {
                        Events_Push( std::make_unique<EventNameID>(EVENT_USER_LEAVE, tp, it->name, it->ID) );
                        cUsers.erase(it);
                        eStatus |= FLAGS_USERS_LIST_UPD;
                        break;
                    }
                }
            }
            break;

        case USR_MSG_DATA:
            if (rd.size() > 21)
            {
                uint64_t from = rd.readU64();
                uint8_t  cast = rd.readU8();
                uint64_t to = rd.readU64();
                uint32_t sz = rd.readU32();

                if (rd.size() == sz + rd.tell())
                {
                    if ( (cast == 0 && to == cME.ID) ||
                         (cast == 1 && to == cME.sesID) )
                    {
                        Events_Push( std::make_unique<EventData>(EVENT_DATA, pkt->flags & (PKT_FLAG_GARANT | PKT_FLAG_ASYNC),
                                                   from, (cast == 1 ? true : false),  to,
                                                   sz,
                                                   pkt->data + 1 + rd.tell(),
                                                   pkt->uchnl ) );
                    }
                }
            }
            break;

        default:
            break;
    }
}


void ZNDClient::Start(const std::string &name, const IPaddress &addr)
{
    if (cME.status != NetUser::STATUS_DISCONNECTED)
        return;

    Stop(); // Join the threads of the previous connection

    mode = MODE_CLIENT;
    sock = Net::UdpOpen(0);

    cServAddress = addr;
    cME.name = name;
    cME.status = NetUser::STATUS_CONNECTING;

    eStatus = 0;

    cSessionsReqTimeNext = 0;
    cSessionsMakeRequest = false;

    cTimeOut = ttime.GetTicks() + TIMEOUT_CONNECT;

    StartWorkers(ZNDNET_USER_SCHNLS);

    SendConnect();
}

void ZNDClient::SendConnect()
{
    auto rfdata = std::make_shared<RefDataWStream>();
    rfdata->writeU8(SYS_MSG_HANDSHAKE);
    rfdata->writeU8(servString.size());
    rfdata->writeU8(cME.name.size());
    rfdata->writeStr(servString);
    rfdata->writeStr(cME.name);

    Send_PushData( std::make_unique<SendingData>(cServAddress, 0, rfdata, PKT_FLAG_SYSTEM));
}


void ZNDClient::RequestGamesList()
{
    auto rfdata = std::make_shared<RefDataWStream>();
    rfdata->writeU8(SYS_MSG_LIST_GAMES);
    rfdata->writeU64(cME.ID);

    Send_PushData( std::make_unique<SendingData>(cServAddress, 0, rfdata, PKT_FLAG_SYSTEM));
}

uint8_t ZNDClient::GetStatus()
{
    return cME.status;
}

bool ZNDClient::GetSessions(SessionInfoVect &dst)
{
    if ( !cME.IsOnline() )
        return false;

    if ( !(eStatus & FLAGS_SESSIONS_LIST_GET) )
        return false;

    bool res = false;

    {
        std::scoped_lock sync(eSyncMutex);
        if (eStatus & FLAGS_SESSIONS_LIST_GET)
        {
            eStatus &= (~FLAGS_SESSIONS_LIST_UPD);
            dst = cSessions;
            res = true;
        }
    }

    return res;
}

void ZNDClient::CreateSession(const std::string &name, const std::string &pass, uint32_t max_players)
{
    if ( !cME.IsOnline() )
        return;

    if ( !SessionCheckName(name) || ( pass.size() > 0 && !SessionCheckPswd(pass) ))
        return;

    auto rfdata = std::make_shared<RefDataWStream>();
    rfdata->writeU8(SYS_MSG_SES_CREATE);
    rfdata->writeSzStr(name);
    rfdata->writeU32(max_players);
    rfdata->writeSzStr(pass);

    Send_PushData( std::make_unique<SendingData>(cServAddress, 0, rfdata, PKT_FLAG_SYSTEM));
}

void ZNDClient::JoinSession(uint64_t SID, const std::string &pass)
{
    if ( !cME.IsOnline() )
        return;

    auto rfdata = std::make_shared<RefDataWStream>();
    rfdata->writeU8(SYS_MSG_SES_JOIN);
    rfdata->writeU64(SID);
    rfdata->writeSzStr(pass);

    Send_PushData( std::make_unique<SendingData>(cServAddress, 0, rfdata, PKT_FLAG_SYSTEM));
}


bool ZNDClient::GetUsers(UserInfoVect &dst)
{
    if ( !cME.IsOnline() )
        return false;

    if ( !(eStatus & FLAGS_USERS_LIST_GET) )
        return false;

    bool res = false;

    {
        std::scoped_lock sync(eSyncMutex);
        if (eStatus & FLAGS_USERS_LIST_GET)
        {
            eStatus &= (~FLAGS_USERS_LIST_UPD);
            dst = cUsers;
            res = true;
        }
    }

    return res;
}


bool ZNDClient::GetUser(UserInfo &dst, const char *name)
{
    if ( !cME.IsOnline() || !(eStatus & FLAGS_USERS_LIST_GET) )
        return false;

    bool res = false;

    {
        std::scoped_lock sync(eSyncMutex);
        if (eStatus & FLAGS_USERS_LIST_GET)
        {
            for(UserInfoVect::iterator it = cUsers.begin(); it != cUsers.end(); it++)
            {
                if (it->name == name)
                {
                    dst = *it;
                    res = true;
                    break;
                }
            }
        }
    }

    return res;
}

bool ZNDClient::GetUser(UserInfo &dst, uint64_t _ID)
{
    if ( !cME.IsOnline() || !(eStatus & FLAGS_USERS_LIST_GET) )
        return false;

    bool res = false;

    {
        std::scoped_lock sync(eSyncMutex);
        if (eStatus & FLAGS_USERS_LIST_GET)
        {
            for(UserInfoVect::iterator it = cUsers.begin(); it != cUsers.end(); it++)
            {
                if (it->ID == _ID)
                {
                    dst = *it;
                    res = true;
                    break;
                }
            }
        }
    }

    return res;
}


void ZNDClient::InterprocessUpdate()
{
    uint64_t curTime = ttime.GetTicks();

    if (curTime > cTimeOut)
    {
        threadsEnd = true;

        if (cME.status == NetUser::STATUS_CONNECTING)
            Events_Push( std::make_unique<Event>(EVENT_CONNERR, ERR_CONN_TIMEOUT) );
        else
            Events_Push( std::make_unique<Event>(EVENT_DISCONNECT, ERR_DISCONNECT_TIMEOUT) );

        return;
    }


    if (cSessionsMakeRequest && cSessionsReqTimeNext < curTime)
    {
        cSessionsMakeRequest = false;
        cSessionsReqTimeNext = curTime + DELAY_SESS_REQ;

        RequestGamesList();
    }

    PendingCheck(); // Delete timeout packets
    ConfirmQueueCheck();
}

void ZNDClient::SendDisconnect()
{
    if ( cME.IsOnline() )
    {
        Send_Clear();

        auto rfdata = std::make_shared<RefDataWStream>(4);
        rfdata->writeU8(SYS_MSG_DISCONNECT);
        Send_PushData( std::make_unique<SendingData>(cServAddress, 0, rfdata, PKT_FLAG_SYSTEM));
    }
}

void ZNDClient::ShowSession(bool show)
{
    if ( !cME.IsOnline() || !(eStatus & FLAGS_SESSION_JOINED) || !cLeader )
        return;

    auto rfdata = std::make_shared<RefDataWStream>(4);
    rfdata->writeU8(SYS_MSG_SES_SHOW);
    rfdata->writeU8(show ? 1 : 0);
    Send_PushData( std::make_unique<SendingData>(cServAddress, 0, rfdata, PKT_FLAG_SYSTEM));
}

void ZNDClient::CloseSession(uint32_t closeTime)
{
    if ( !cME.IsOnline() || !(eStatus & FLAGS_SESSION_JOINED) || !cLeader )
        return;

    if (closeTime > 60000)
        closeTime = 60000;

    auto rfdata = std::make_shared<RefDataWStream>(8);
    rfdata->writeU8(SYS_MSG_SES_CLOSE);
    rfdata->writeU32(closeTime);
    Send_PushData( std::make_unique<SendingData>(cServAddress, 0, rfdata, PKT_FLAG_SYSTEM));
}

void ZNDClient::KickUser(uint64_t _ID)
{
    if ( !cME.IsOnline() || !(eStatus & FLAGS_SESSION_JOINED) || !cLeader )
        return;

    auto rfdata = std::make_shared<RefDataWStream>(16);
    rfdata->writeU8(SYS_MSG_SES_KICK);
    rfdata->writeU64(_ID);
    Send_PushData( std::make_unique<SendingData>(cServAddress, 0, rfdata, PKT_FLAG_SYSTEM));
}


void ZNDClient::SendData(uint64_t to, const void *data, uint32_t sz, uint8_t flags, uint8_t channel)
{
    if (!data || !sz)
        return;

    RefDataPtr rfdat = USRDataGenData(cME.ID, false, to, data, sz);

    flags &= (PKT_FLAG_GARANT | PKT_FLAG_ASYNC);

    if (channel >= ZNDNET_USER_SCHNLS)
        channel = ZNDNET_USER_SCHNLS - 1;

    auto snd = std::make_unique<SendingData>(cServAddress, cME.GetSeq(), rfdat, flags);
    snd->SetChannel(0, channel);

    Send_PushData(std::move(snd));
}

void ZNDClient::BroadcastData(const void *data, uint32_t sz, uint8_t flags, uint8_t channel)
{
    if (!data || !sz)
        return;

    RefDataPtr rfdat = USRDataGenData(cME.ID, true, cME.sesID, data, sz);

    flags &= (PKT_FLAG_GARANT | PKT_FLAG_ASYNC);

    if (channel >= ZNDNET_USER_SCHNLS)
        channel = ZNDNET_USER_SCHNLS - 1;

    auto snd = std::make_unique<SendingData>(cServAddress, cME.GetSeq(), rfdat, flags);
    snd->SetChannel(0, channel);

    Send_PushData(std::move(snd));
}

uint64_t ZNDClient::GetMyID()
{
    if ( !cME.IsOnline() )
        return 0;
    return cME.ID;
}

std::string ZNDClient::GetMyName()
{
    if ( !cME.IsOnline() )
        return std::string();
    return cME.name;
}

uint64_t ZNDClient::GetMySesID()
{
    if ( !cME.IsOnline() )
        return 0;
    return cME.sesID;
}


}
