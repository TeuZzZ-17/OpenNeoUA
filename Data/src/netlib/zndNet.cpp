// zndNet: UDP networking library of the multiplayer game, shared base of client, server and single.
#include "zndNet.h"
#include <regex>


namespace ZNDNet
{

ZNDNet::ZNDNet(const std::string &servstring)
: servString(servstring)
{}

ZNDNet::~ZNDNet()
{
    Stop();
}

uint64_t ZNDNet::GenerateID()
{
    return 1 + SDL_GetPerformanceCounter();
}

void ZNDNet::CorrectName(std::string &name)
{
    if (name.size() > ZNDNET_USER_NAME_MAX)
        name.resize(ZNDNET_USER_NAME_MAX);

    for(size_t i = 0; i < name.size(); i++)
    {
        char chr = name[i];
        chr &= 0x7F;
        if (chr < ' ')
            chr = ' ';
        name[i] = chr;
    }
}


SendingDataPtr ZNDNet::MkSendingData(NetUser *usr, RefDataPtr data, uint8_t flags, uint32_t chnl)
{
    auto dta = std::make_unique<SendingData>(usr->addr, usr->GetSeq(), std::move(data), flags);
    dta->SetChannel(usr->__idx, chnl);
    return dta;
}


void ZNDNet::ConfirmQueueCheck()
{
    const uint64_t tcur = ttime.GetTicks();

    std::scoped_lock lock(confirmQueueMutex);
    for (auto it = confirmQueue.begin(); it != confirmQueue.end(); )
    {
        if (tcur >= (*it)->timeout)
        {
            Send_RetryData(std::move(*it));
            it = confirmQueue.erase(it);
        }
        else
            ++it;
    }
}

void ZNDNet::PendingCheck()
{
    const uint64_t tcur = ttime.GetTicks();

    std::erase_if(pendingPkt, [&](const InPartedPktPtr &pkt)
    {
        if (tcur < pkt->timeout)
            return false;

        if (!(pkt->flags & PKT_FLAG_GARANT) || pkt->retry == 0)
            return true;

        const size_t upto = pkt->RetryUpTo();
        if (!upto)
            return true;

        pkt->retry--;
        pkt->timeout = tcur + TIMEOUT_PENDING_GARANT;
        SendRetry(pkt->ipseq.seq, pkt->ipseq.addr, pkt->nextOff, upto);
        return false;
    });
}

void ZNDNet::ConfirmReceive(const AddrSeq &_seq)
{
    std::scoped_lock lock(confirmQueueMutex);
    auto it = std::find_if(confirmQueue.begin(), confirmQueue.end(),
        [&_seq](const SendingDataPtr &dta) { return dta->addr == _seq; });

    if (it != confirmQueue.end())
        confirmQueue.erase(it);
}

void ZNDNet::ConfirmRetry(const AddrSeq &_seq, uint32_t from, uint32_t to)
{
    if (to <= from)
        return;

    std::scoped_lock lock(confirmQueueMutex);
    auto it = std::find_if(confirmQueue.begin(), confirmQueue.end(),
        [&_seq](const SendingDataPtr &dta) { return dta->addr == _seq; });

    if (it != confirmQueue.end() && (*it)->pdata->size() >= to)
    {
        Send_RetryData(std::move(*it), from, to, false);
        confirmQueue.erase(it);
    }
}

void ZNDNet::SendDelivered(uint32_t _seqid, const IPaddress &addr)
{
    auto dat = std::make_shared<RefDataWStream>();
    dat->writeU8(SYS_MSG_DELIVERED);
    dat->writeU32(_seqid);

    Send_PushData( std::make_unique<SendingData>(addr, 0, dat, PKT_FLAG_SYSTEM) );
}

void ZNDNet::SendRetry(uint32_t _seqid, const IPaddress &addr, uint32_t nextOff, uint32_t upto)
{
    auto dat = std::make_shared<RefDataWStream>();
    dat->writeU8(SYS_MSG_RETRY);
    dat->writeU32(_seqid);
    dat->writeU32(nextOff);
    dat->writeU32(upto);

    Send_PushData( std::make_unique<SendingData>(addr, 0, dat, PKT_FLAG_SYSTEM) );
}

void ZNDNet::Events_Push(EventPtr evnt)
{
    if (!evnt || evnt->size >= EVENTS_DATA_MAX)
        return;

    std::scoped_lock lock(eEventMutex);

    // Too many events and nobody reads them: forget the oldest ones
    while (!eEventList.empty() &&
           (eEventList.size() >= EVENTS_MAX || eEventDataSize + evnt->size >= EVENTS_DATA_MAX))
    {
        eEventDataSize -= eEventList.front()->size;
        eEventList.pop_front();
    }

    if (eEventList.empty())
        eEventNextID = 0; //Clear ID for avoid overflow

    eEventDataSize += evnt->size;
    evnt->__id = eEventNextID++;
    eEventList.push_back(std::move(evnt));
}

EventPtr ZNDNet::Events_Pop()
{
    std::scoped_lock lock(eEventMutex);
    if (eEventList.empty())
        return nullptr;

    EventPtr evt = std::move(eEventList.front());
    eEventList.pop_front();
    eEventDataSize -= evt->size;
    return evt;
}

void ZNDNet::Events_Clear()
{
    std::scoped_lock lock(eEventMutex);
    eEventList.clear();
    eEventDataSize = 0;
    eEventNextID = 0; //Clear ID for avoid overflow
}

EventPtr ZNDNet::Events_PopSystem()
{
    std::scoped_lock lock(eEventMutex);
    auto it = std::find_if(eEventList.begin(), eEventList.end(),
        [](const EventPtr &evt) { return evt->type != EVENT_DATA; });

    if (it == eEventList.end())
        return nullptr;

    EventPtr evt = std::move(*it);
    eEventList.erase(it);
    eEventDataSize -= evt->size;
    return evt;
}

void ZNDNet::Confirm_Clear(const IPaddress &addr)
{
    std::scoped_lock lock(confirmQueueMutex);
    std::erase_if(confirmQueue, [&addr](const SendingDataPtr &dta) { return IPCMP(dta->addr.addr, addr); });
}

void ZNDNet::Confirm_Clear()
{
    std::scoped_lock lock(confirmQueueMutex);
    confirmQueue.clear();
}

void ZNDNet::Pending_Clear(const IPaddress &addr)
{
    std::erase_if(pendingPkt, [&addr](const InPartedPktPtr &pkt) { return IPCMP(pkt->ipseq.addr, addr); });
}

void ZNDNet::Pending_Clear()
{
    pendingPkt.clear();
}

RefDataPtr ZNDNet::USRDataGenData(uint64_t from, bool cast, uint64_t to, const void *data, uint32_t sz)
{
    if (!data || !sz)
        return nullptr;

    auto rfdat = std::make_shared<RefDataWStream>(32 + sz);
    rfdat->writeU8(USR_MSG_DATA);
    rfdat->writeU64(from);
    rfdat->writeU8(cast ? 1 : 0);
    rfdat->writeU64(to);
    rfdat->writeU32(sz);
    rfdat->write(data, sz);
    return rfdat;
}

uint8_t ZNDNet::PrepareOutPacket(SendingData &data, UDPpacket &out )
{
    if (data.flags & PKT_FLAG_SYSTEM)
    {
        if ( data.pdata->size() <= (ZNDNET_PKT_MAXSZ - HDR_OFF_SYS_DATA) )
        {
            out.address = data.addr.addr;
            out.len = data.pdata->size() + HDR_OFF_SYS_DATA;
            out.maxlen = out.len;
            out.data[HDR_OFF_FLAGS] = PKT_FLAG_SYSTEM;
            data.pdata->copy(&out.data[HDR_OFF_SYS_DATA]);
            return 1;
        }
    }
    else
    {
        if ( data.pdata->size() <= (ZNDNET_PKT_MAXSZ - HDR_OFF_DATA) ) //Normal MSG by one piece
        {
            out.address = data.addr.addr;
            out.len = data.pdata->size() + HDR_OFF_DATA;
            out.maxlen = out.len;

            out.data[HDR_OFF_FLAGS] = data.flags & (PKT_FLAG_GARANT | PKT_FLAG_ASYNC);
            writeU32(data.addr.seq, &out.data[HDR_OFF_SEQID]);
            out.data[HDR_OFF_CHANNEL] = data.uchnl;

            data.pdata->copy(&out.data[HDR_OFF_DATA]);
            return 1;
        }
        else if ( data.sended < data.pdata->size() ) // Multipart
        {
            uint32_t UpTo = data.pdata->size();

            if (data.retryUpTo)
                UpTo = data.retryUpTo; //Set upper border, if some part not receieved

            uint32_t pktdatalen = UpTo - data.sended;  //How many bytes we needed to send

            if ( pktdatalen > (ZNDNET_PKT_MAXSZ - HDR_OFF_PART_DATA) )
                pktdatalen = (ZNDNET_PKT_MAXSZ - HDR_OFF_PART_DATA); //Maximum size we can handle by 1 packet

            out.address = data.addr.addr;
            out.len = HDR_OFF_PART_DATA + pktdatalen;
            out.maxlen = out.len;

            out.data[HDR_OFF_FLAGS] = PKT_FLAG_PART | (data.flags & PKT_FLAG_MASK_NORMAL);
            writeU32(data.addr.seq, &out.data[HDR_OFF_SEQID]);
            out.data[HDR_OFF_CHANNEL] = data.uchnl;

            writeU32(data.pdata->size(), &out.data[HDR_OFF_PART_FSIZE]);
            writeU32(data.sended, &out.data[HDR_OFF_PART_OFFSET]);

            data.pdata->copy(&out.data[HDR_OFF_PART_DATA], data.sended, pktdatalen);

            data.sended += pktdatalen;

            if (data.sended >= UpTo)
                return 1;
            else
                return 2;
        }
    }
    return 0;
}


void ZNDNet::SrvSendConnected(NetUser *usr, bool multisession)
{
    if (!usr)
        return;

    auto strm = std::make_shared<RefDataWStream>();

    strm->writeU8(SYS_MSG_CONNECTED);
    strm->writeU8( multisession ? 1 : 0 ); //has lobby
    strm->writeU64(usr->ID);
    strm->writeSzStr(usr->name);

    Send_PushData( std::make_unique<SendingData>(usr->addr, 0, strm, PKT_FLAG_SYSTEM) );
}

void ZNDNet::SrvSendConnErr(const IPaddress &addr, uint8_t type)
{
    auto strm = std::make_shared<RefDataWStream>(4);
    strm->writeU8(SYS_MSG_CONNERR);
    strm->writeU8(type);

    Send_PushData( std::make_unique<SendingData>(addr, 0, strm, PKT_FLAG_SYSTEM) );
}

RefDataPtr ZNDNet::SrvDataGenUserJoin(NetUser *usr)
{
    if (!usr)
        return nullptr;

    auto dat = std::make_shared<RefDataWStream>();
    dat->writeU8(USR_MSG_SES_USERJOIN);
    dat->writeU64(usr->ID);
    dat->writeSzStr(usr->name);
    return dat;
}

void ZNDNet::SrvSendSessionJoin(NetUser *usr, NetSession *ses, bool leader)
{
    if (!usr || !ses)
        return;

    auto dat = std::make_shared<RefDataWStream>();
    dat->writeU8(SYS_MSG_SES_JOIN);
    dat->writeU8(leader ? 1 : 0);
    dat->writeU64(ses->ID);
    dat->writeSzStr(ses->name);

    auto dta = std::make_unique<SendingData>(usr->addr, usr->GetSeq(), dat, PKT_FLAG_SYSTEM); // Send, NOW YOU A LEADER!
    dta->SetChannel(usr->__idx, 0);
    Send_PushData(std::move(dta));
}

RefDataPtr ZNDNet::SrvDataGenUserList(NetSession *ses)
{
    if (!ses || ses->lobby)
        return nullptr;

    auto dat = std::make_shared<RefDataWStream>();
    dat->writeU8(USR_MSG_SES_USERLIST);
    dat->writeU32(ses->users.size());

    for(NetUserList::iterator it = ses->users.begin(); it != ses->users.end(); it++)
    {
        dat->writeU64( (*it)->ID );
        dat->writeSzStr( (*it)->name );
    }

    return dat;
}

void ZNDNet::SrvSendPing(NetUser *usr)
{
    if (!usr)
        return;

    auto strm = std::make_shared<RefDataWStream>();

    strm->writeU8(SYS_MSG_PING);
    strm->writeU32(usr->pingSeq);

    Send_PushData( std::make_unique<SendingData>(usr->addr, 0, strm, PKT_FLAG_SYSTEM) );
}

void ZNDNet::SrvSendDisconnect(NetUser *usr)
{
    if (!usr)
        return;

    auto strm = std::make_shared<RefDataWStream>(4);

    strm->writeU8(SYS_MSG_DISCONNECT);

    Send_PushData( std::make_unique<SendingData>(usr->addr, 0, strm, PKT_FLAG_SYSTEM) );
}

RefDataPtr ZNDNet::SrvDataGenUserLeave(NetUser *usr, uint8_t type)
{
    if (!usr)
        return nullptr;

    auto dat = std::make_shared<RefDataWStream>(16);
    dat->writeU8(USR_MSG_SES_USERLEAVE);
    dat->writeU64(usr->ID);
    dat->writeU8(type);
    return dat;
}

void ZNDNet::SrvSessionBroadcast(NetSession *ses, RefDataPtr dat, uint8_t flags, uint8_t chnl, NetUser *from)
{
    if (!ses || !dat)
        return;

    for (NetUser *usr : ses->users)
    {
        if (usr && usr != from && usr->net && usr->IsOnline())
            Send_PushData(MkSendingData(usr, dat, flags, chnl));
    }
}

bool ZNDNet::SessionCheckName(const std::string &name)
{
    if (name.size() > SES_NAME_MAX)
        return false;

    std::regex re("[[:alnum:]][[:print:]]+[[:graph:]]" );

    if ( std::regex_match (name,  re) )
        return true;

    return false;
}

bool ZNDNet::SessionCheckPswd(const std::string &pswd)
{
    std::regex re("[[:graph:]]{4,16}");

    if ( std::regex_match (pswd,  re) )
        return true;

    return false;
}

void ZNDNet::Recv_PushInRaw(InRawPktPtr inpkt)
{
    std::scoped_lock lock(recvPktListMutex);
    recvPktList.push_back(std::move(inpkt));
}


InRawPktPtr ZNDNet::Recv_PopInRaw()
{
    std::scoped_lock lock(recvPktListMutex);
    if (recvPktList.empty())
        return nullptr;

    InRawPktPtr ret = std::move(recvPktList.front());
    recvPktList.pop_front();
    return ret;
}

void ZNDNet::Send_PushData(SendingDataPtr data)
{
    if (!data || !data->pdata)
        return;

    std::scoped_lock lock(sendPktListMutex);
    sendPktList.push_back(std::move(data));
}

void ZNDNet::Send_TakePushed()
{
    std::scoped_lock lock(sendPktListMutex);
    sendActive.splice(sendActive.end(), sendPktList);
}

void ZNDNet::Send_RetryData(SendingDataPtr data, size_t from, size_t to, bool decr)
{
    if (!data)
        return;

    if (decr && data->tr_cnt > 0)
        data->tr_cnt--;

    const size_t size = data->pdata->size();
    if (from >= size || to > size || (to != 0 && to < from))
        return;

    data->sended = from;
    data->retryUpTo = to;
    Send_PushData(std::move(data));
}

void ZNDNet::Send_Clear(const IPaddress &addr)
{
    std::scoped_lock modify(sendModifyMutex);
    Send_TakePushed();
    std::erase_if(sendActive, [&addr](const SendingDataPtr &dta) { return IPCMP(dta->addr.addr, addr); });
}

void ZNDNet::Send_Clear()
{
    std::scoped_lock modify(sendModifyMutex);
    Send_TakePushed();
    sendActive.clear();
}

void ZNDNet::Recv_Clear()
{
    std::scoped_lock lock(recvPktListMutex);
    recvPktList.clear();
}


}
