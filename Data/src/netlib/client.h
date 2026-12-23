// zndNet client: connection, session join/leave and packet handling.
#ifndef ZNDNET_CLIENT_H_INCLUDED
#define ZNDNET_CLIENT_H_INCLUDED

#include <vector>
#include <string>
#include <atomic>

namespace ZNDNet
{

class ZNDClient: public ZNDNet
{
public:
    explicit ZNDClient(const std::string &servstring);
    ~ZNDClient() override { Stop(); }

    //Client methods
    void Start(const std::string &name, const IPaddress &addr);
    uint8_t GetStatus();

    bool GetSessions(SessionInfoVect &dst);
    void CreateSession(const std::string &name, const std::string &pass, uint32_t max_players);
    void JoinSession(uint64_t SID, const std::string &pass);
    void SendDisconnect();

    void CloseSession(uint32_t closeTime) override;
    void KickUser(uint64_t _ID) override;

    bool GetUsers(UserInfoVect &dst) override;
    bool GetUser(UserInfo &dst, const char *name) override;
    bool GetUser(UserInfo &dst, uint64_t _ID) override;

    void SendData(uint64_t to, const void *data, uint32_t sz, uint8_t flags = 0, uint8_t channel = CHANNEL_USR) override;
    void BroadcastData(const void *data, uint32_t sz, uint8_t flags = 0, uint8_t channel = CHANNEL_USR) override;

    void ShowSession(bool show) override;

    uint64_t GetMyID() override;
    std::string GetMyName() override;

    uint64_t GetMySesID() override;

protected:


    bool AcceptsFrom(const IPaddress &addr) const override { return IPCMP(addr, cServAddress); }
    bool KnownSendersOnly() const override { return false; } // AcceptsFrom() did it
    void OnWorkersEnd() override { cME.status = NetUser::STATUS_DISCONNECTED; }

    void ProcessSystemPkt(Pkt *pkt) override;
    void ProcessRegularPkt(Pkt *pkt) override;

    void SendConnect();
    void RequestGamesList();

    void InterprocessUpdate() override;

// Data
public:

protected:

    std::atomic_uint_fast32_t eStatus{0};

    IPaddress   cServAddress;
    bool        cServHasLobby = false;
    NetUser     cME;
    bool        cLeader = false;
    std::string cJoinedSessionName;
    uint64_t    cTimeOut = 0;

    SessionInfoVect cSessions;
    uint64_t        cSessionsReqTimeNext = 0;
    std::atomic_bool cSessionsMakeRequest{false};

    UserInfoVect    cUsers;
};

}

#endif
