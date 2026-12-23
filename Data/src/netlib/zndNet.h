// zndNet: UDP networking library of the multiplayer game, shared base and tuning constants.
#ifndef ZNDNET_H_INCLUDED
#define ZNDNET_H_INCLUDED

#include "udpsocket.h"
#include <algorithm>
#include <atomic>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

inline constexpr int      ZNDNET_BUFF_SIZE     = 4096;
inline constexpr uint32_t ZNDNET_USERS_MAX     = 1024;
inline constexpr uint32_t ZNDNET_SES_USERS_MAX = ZNDNET_USERS_MAX / 4;
inline constexpr uint32_t ZNDNET_USER_NAME_MAX = 20;
inline constexpr uint32_t ZNDNET_MAX_MTU       = 1400;
inline constexpr uint32_t ZNDNET_PKT_UDPSZ     = 8;
inline constexpr uint32_t ZNDNET_PKT_MAXSZ     = ZNDNET_MAX_MTU - ZNDNET_PKT_UDPSZ;
inline constexpr uint32_t ZNDNET_USER_SCHNLS   = 2; // Minimum 2 (0 - always system synced, 1+ user channels)
inline constexpr uint32_t ZNDNET_SYNC_CHANNELS = ZNDNET_USERS_MAX * ZNDNET_USER_SCHNLS;

inline constexpr uint32_t ZNDNET_TUNE_MAXDELAY     = 10;
inline constexpr uint32_t ZNDNET_TUNE_MAXPKTS      = 16;    // Maximum packets that will be polled at once
inline constexpr uint32_t ZNDNET_TUNE_SEND_DELAY   = 1;     // millisecond
inline constexpr uint32_t ZNDNET_TUNE_SEND_MAXDATA = 13107; // how many bytes can be sent before force delay (13107 ~bytes per 1ms on 100Mbit/s)

#include "errcode.h"
#include "types.h"
#include "tick.h"
#include "events.h"
#include "addrseq.h"
#include "sendstorage.h"
#include "netuser.h"
#include "netsession.h"
#include "inpacket.h"
#include "utils.h"

namespace ZNDNet
{

enum MODE
{
    MODE_UNKNOWN,
    MODE_SERVER,
    MODE_CLIENT,
    MODE_SINGLE
};

// Client flags
enum
{
    FLAGS_SESSIONS_LIST_GET = 0x1,
    FLAGS_SESSIONS_LIST_UPD = 0x2,
    FLAGS_USERS_LIST_GET    = 0x4,
    FLAGS_USERS_LIST_UPD    = 0x8,
    FLAGS_SESSION_JOINED    = 0x10,
};

// PACKETS
enum
{
    // user<->server manipulations
    SYS_MSG_HANDSHAKE    = 1,
    SYS_MSG_CONNECTED    = 2,
    SYS_MSG_DISCONNECT   = 3,
    SYS_MSG_PING         = 5,
    SYS_MSG_DELIVERED    = 7,
    SYS_MSG_RETRY        = 8,
    SYS_MSG_LIST_GAMES   = 0x30,
    SYS_MSG_SES_JOIN     = 0x40, //Server->User if joined (or create). User->Server for request for join
    SYS_MSG_SES_LEAVE    = 0x41, //User->Server request. Server->User kick/disconnect
    SYS_MSG_SES_LEAD     = 0x42, //Server->User
    SYS_MSG_SES_CREATE   = 0x43, //User->Server
    SYS_MSG_SES_SHOW     = 0x44, //User->Server
    SYS_MSG_SES_KICK     = 0x45, //User->Server
    SYS_MSG_SES_CLOSE    = 0x46, //User->Server, Server->User
    SYS_MSG_SES_ERR      = 0x4F,
    SYS_MSG_CONNERR      = 0x81,

    // server->user big answers, user<->user info/manipulations
    USR_MSG_DATA          = 0x10,
    USR_MSG_LIST_GAMES    = 0x30, //Server->User
    USR_MSG_SES_USERJOIN  = 0x40, //Broadcasting Server->[users]
    USR_MSG_SES_USERLEAVE = 0x41, //Broadcasting Server->[users]
    USR_MSG_SES_USERLIST  = 0x42, //Server->User (list users in session)
};

class ZNDNet
{
// Methods
public:
    // The final classes must call Stop() in their destructor: the threads use their members
    virtual ~ZNDNet();

    ZNDNet(const ZNDNet &) = delete;
    ZNDNet &operator=(const ZNDNet &) = delete;

    EventPtr Events_Pop();
    void     Events_Clear();
    EventPtr Events_PopSystem(); // Without data events

    void   Stop(); // Don't call it from internal threads!

    virtual void ShowSession(bool show) = 0;
    virtual void CloseSession(uint32_t closeTime) = 0;

    virtual void KickUser(uint64_t _ID) = 0;

    virtual bool GetUsers(UserInfoVect &dst) = 0;
    virtual bool GetUser(UserInfo &dst, const char *name) = 0;
    virtual bool GetUser(UserInfo &dst, uint64_t _ID) = 0;

    virtual void SendData(uint64_t to, const void *data, uint32_t sz, uint8_t flags = 0, uint8_t channel = CHANNEL_USR) = 0;
    virtual void BroadcastData(const void *data, uint32_t sz, uint8_t flags = 0, uint8_t channel = CHANNEL_USR) = 0;

    virtual uint64_t GetMyID() {return 0;}
    virtual std::string GetMyName() {return std::string();}

    virtual uint64_t GetMySesID() {return 0;}


    bool SessionCheckName(const std::string &name);
    bool SessionCheckPswd(const std::string &pswd);

protected:
    explicit ZNDNet(const std::string &servstring);

    // Run the receive, send and update threads until Stop(), or until threadsEnd is set by the update thread
    void StartWorkers(uint32_t sendChannels);

    // What client, server and single do in their own way, called by the update thread
    virtual void ProcessSystemPkt(Pkt *pkt) = 0;
    virtual void ProcessRegularPkt(Pkt *pkt) = 0;
    virtual void InterprocessUpdate() = 0;
    virtual void OnWorkersEnd() {}
    virtual NetUser *FindSender(const IPaddress &) { return nullptr; }
    virtual bool KnownSendersOnly() const { return true; } // Drop data packets when FindSender() finds nobody

    // Called by the receive thread
    virtual bool AcceptsFrom(const IPaddress &) const { return true; }

    //For receive thread
    void Recv_PushInRaw(InRawPktPtr inpkt);
    InRawPktPtr Recv_PopInRaw();
    void Recv_Clear();

    //For sending thread
    void Send_PushData(SendingDataPtr data);
    void Send_RetryData(SendingDataPtr data, size_t from = 0, size_t to = 0, bool decr = true);
    void Send_Clear(const IPaddress &addr);
    void Send_Clear();

    void ConfirmQueueCheck();
    void ConfirmReceive(const AddrSeq &_seq);
    void PendingCheck();
    void ConfirmRetry(const AddrSeq &_seq, uint32_t from, uint32_t to);

    void Confirm_Clear(const IPaddress &addr);
    void Confirm_Clear();
    void Pending_Clear(const IPaddress &addr);
    void Pending_Clear();

    RefDataPtr USRDataGenData(uint64_t from, bool cast, uint64_t to, const void *data, uint32_t sz);

    void SendDelivered(uint32_t _seqid, const IPaddress &addr);
    void SendRetry(uint32_t _seqid, const IPaddress &addr, uint32_t nextOff, uint32_t upto);

    static uint8_t PrepareOutPacket(SendingData &dat, UDPpacket &out);


    void SrvSendConnected(NetUser *usr, bool multisession);
    void SrvSendConnErr(const IPaddress &addr, uint8_t type);

    void SrvSendSessionJoin(NetUser *usr, NetSession *ses, bool leader);

    void SrvSessionBroadcast(NetSession *ses, RefDataPtr dat, uint8_t flags, uint8_t chnl = 0, NetUser *from = nullptr);

    RefDataPtr SrvDataGenUserJoin(NetUser *usr);
    RefDataPtr SrvDataGenUserList(NetSession *ses);
    RefDataPtr SrvDataGenUserLeave(NetUser *usr, uint8_t type);

    void SrvSendPing(NetUser *usr);
    void SrvSendDisconnect(NetUser *usr);


    uint64_t GenerateID();
    void CorrectName(std::string &_name);
    SendingDataPtr MkSendingData(NetUser *usr, RefDataPtr data, uint8_t flags, uint32_t chnl = 0);

// Events
    void Events_Push(EventPtr evnt);

private:
    void RecvLoop();
    void SendLoop(uint32_t channels);
    void UpdateLoop();

    static uint32_t IdleDelay(size_t pkts) // The more packets, the shorter
    {
        return ZNDNET_TUNE_MAXDELAY - ZNDNET_TUNE_MAXDELAY * std::min<size_t>(pkts, ZNDNET_TUNE_MAXPKTS) / ZNDNET_TUNE_MAXPKTS;
    }

    bool ProcessNextPacket();                       // False if there are no more packets
    PktPtr Recv_PreparePacket(InRawPktPtr raw);     // Null if incorrect, unknown or not complete yet
    void Send_TakePushed();                         // Call it with sendModifyMutex locked
    bool SendNext(SendingData &dta, UDPpacket &pkt, bool &sent); // False if there are other parts to send

// Data
protected:
    int         mode = MODE_UNKNOWN;
    std::string servString;
    UDPsocket   sock = nullptr;

    std::atomic_bool threadsEnd{true}; //Run threads

    // External sync. Recursive: public methods call each other
    std::recursive_mutex eSyncMutex;

    PartedList  pendingPkt; // Update thread only
    Tick64      ttime;

private:
    std::thread recvThread;
    std::thread sendThread;
    std::thread updateThread;

    // In Raw packets
    std::mutex  recvPktListMutex;
    InRawList   recvPktList;

    // Sending packets. Lock order: sendModifyMutex or confirmQueueMutex, then sendPktListMutex
    std::mutex  sendPktListMutex; // Short locks: pushed by any thread
    SendingList sendPktList;

    std::mutex  sendModifyMutex;  // Long locks: the send thread keeps it for a whole loop
    SendingList sendActive;

    std::mutex  confirmQueueMutex;
    SendingList confirmQueue;

    std::mutex  eEventMutex;
    EventList   eEventList;
    int32_t     eEventDataSize = 0;
    uint32_t    eEventNextID = 0;
};

}

#include "client.h"
#include "server.h"
#include "single.h"

#endif // ZNDNET_H_INCLUDED
