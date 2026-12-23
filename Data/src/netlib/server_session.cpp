// zndNet server: sessions (create, join, leave, close, lobby).
#include "zndNet.h"

namespace ZNDNet
{

NetSession *ZNDServer::SessionFind(uint64_t _ID)
{
    if (_ID == 0)
        return nullptr;

    if (_ID == sLobby.ID)
        return &sLobby;

    const auto fnd = sessions.find(_ID);
    return fnd != sessions.end() ? fnd->second.get() : nullptr;
}

NetSession *ZNDServer::SessionFind(const std::string &name)
{
    for (const auto &[id, ses] : sessions)
    {
        if (ses->name == name)
            return ses.get();
    }
    return nullptr;
}

void ZNDServer::SessionDelete(uint64_t ID)
{
    const auto fnd = sessions.find(ID);
    if (fnd == sessions.end())
        return;

    const NetSessionPtr ses = std::move(fnd->second);
    sessions.erase(fnd);
    SessionDisconnectAllUsers(ses.get(), 1);
}

void ZNDServer::SessionListUsers(NetUser *usr)
{
    if (!usr)
        return;

    if (!usr->IsOnline() || usr->sesID == 0 || usr->sesID == sLobby.ID)
        return;

    NetSession *ses = SessionFind(usr->sesID);
    if (ses)
    {
        RefDataPtr dat = SrvDataGenUserList(ses);
        if (dat)
            Send_PushData( MkSendingData(usr, dat, 0, 0) ); //Send it in sync System channel
    }
}


void ZNDServer::SessionDisconnectAllUsers(NetSession *ses, uint8_t type)
{
    if (!ses || ses->lobby)
        return;

    const RefDataPtr dat = SYSDataGenSesLeave(type);

    for (NetUser *usr : ses->users)
    {
        if (!usr)
            continue;

        if (usr->IsOnline())
            Send_PushData(MkSendingData(usr, dat, PKT_FLAG_SYSTEM, 0));

        usr->sesID = sLobby.ID;
        sLobby.users.push_back(usr);
    }
    ses->users.clear();
}


void ZNDServer::SessionUserLeave(NetUser *usr, uint8_t type)
{
    if (!usr)
        return;

    NetSession *sold = SessionFind(usr->sesID);
    if (!sold)
        return;

    if (sold->lobby)
    {
        sold->users.remove(usr);
        usr->sesID = 0;
        return;
    }

    Send_PushData(MkSendingData(usr, SYSDataGenSesLeave(type), PKT_FLAG_SYSTEM, 0));

    sold->users.remove(usr); // Remove this luser

    if (!sold->users.empty()) // Tell the others about it, in sync System channel
        SrvSessionBroadcast(sold, SrvDataGenUserLeave(usr, type), 0, 0, usr);

    if (sold->lead == usr) // Oh my... this luser was a leader
    {
        if (!sold->users.empty())
        {
            sold->lead = sold->users.front();
            SendLeaderStatus(sold->lead, true);
        }
        else
        {
            sold->lead = nullptr;
            SessionDelete(sold->ID); // sold is not valid from here
        }
    }

    usr->sesID = 0;
}

void ZNDServer::DoSessionUserJoin(NetUser *usr, NetSession *ses)
{
    if (!usr || !ses)
        return;

    const uint64_t sesID = ses->ID;
    SessionUserLeave(usr, 0);

    // The last user that leaves deletes the session, even if it is joining the same one again
    ses = SessionFind(sesID);
    if (!ses)
        return;

    if (ses->ID != sLobby.ID)
    {
        if (!ses->users.empty())
        {
            RefDataPtr dat = SrvDataGenUserJoin(usr);
            SrvSessionBroadcast(ses, dat, 0, 0, usr); //Send it in sync System channel
        }

        if (!ses->lead)
        {
            ses->lead = usr;
            SrvSendSessionJoin(usr, ses, true);
        }
        else
            SrvSendSessionJoin(usr, ses, false);
    }

    usr->sesID = ses->ID;
    ses->users.push_back(usr);

    SessionListUsers(usr);
}

RefDataPtr ZNDServer::SessionErr(uint8_t code)
{
    auto dt = std::make_shared<RefDataStatic>(2);
    uint8_t *data = dt->get();
    data[0] = SYS_MSG_SES_ERR;
    data[1] = code;
    return dt;
}

void ZNDServer::SessionErrSend(NetUser *usr, uint8_t code)
{
    if (usr)
        Send_PushData(MkSendingData(usr, SessionErr(code), PKT_FLAG_SYSTEM, 0));
}


void ZNDServer::SessionClear()
{
    sessions.clear();
}


}
