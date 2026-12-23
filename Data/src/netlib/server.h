// zndNet server: users, sessions, packets and delivery.
#ifndef ZNDNET_SERVER_H_INCLUDED
#define ZNDNET_SERVER_H_INCLUDED

#include <vector>
#include <string>
#include <atomic>

namespace ZNDNet
{


class ZNDServer: public ZNDNet
{
public:
    explicit ZNDServer(const std::string &servstring);
    ~ZNDServer() override { Stop(); }

    void Start(uint16_t port);

    void ShowSession(bool show) override {}
    void CloseSession(uint32_t closeTime) override {}

    void KickUser(uint64_t _ID) override {}

    bool GetUsers(UserInfoVect &dst) override { return false; }
    bool GetUser(UserInfo &dst, const char *name) override { return false; }
    bool GetUser(UserInfo &dst, uint64_t _ID) override { return false; }

    void SendData(uint64_t to, const void *data, uint32_t sz, uint8_t flags = 0, uint8_t channel = CHANNEL_USR) override {}
    void BroadcastData(const void *data, uint32_t sz, uint8_t flags = 0, uint8_t channel = CHANNEL_USR) override {}

protected:
    NetUser *FindSender(const IPaddress &addr) override { return users.FindByIP(addr); }
    void OnWorkersEnd() override { SessionClear(); }

    void ProcessSystemPkt(Pkt *pkt) override;
    void ProcessRegularPkt(Pkt *pkt) override;

    void InterprocessUpdate() override;

    void SendLeaderStatus(NetUser *usr, bool lead);

    void DisconnectUser(NetUser *usr);

    NetSession *SessionFind(uint64_t _ID);
    NetSession *SessionFind(const std::string &name);
    void SessionDelete(uint64_t ID);
    void SessionDisconnectAllUsers(NetSession *ses, uint8_t type);

    void DoSessionUserJoin(NetUser *usr, NetSession *ses);
    void SessionUserLeave(NetUser *usr, uint8_t type = 0);
    void UserToLobby(NetUser *usr, uint8_t type);
    void SessionListUsers(NetUser *usr);

    RefDataPtr SessionErr(uint8_t code);
    void SessionErrSend(NetUser *usr, uint8_t code);


    RefDataPtr USRDataGenGamesList();
    RefDataPtr SYSDataGenSesLeave(int8_t type);

    void SessionClear();

// Data
public:
protected:
    NetUsersPack users;

    NetSession    sLobby;
    NetSessionMap sessions;
};

}

#endif
