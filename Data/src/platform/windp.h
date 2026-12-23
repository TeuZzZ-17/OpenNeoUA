// Multiplayer provider layer (sessions, players, messages) used by the network game.
#ifndef WINDP_H_INCLUDED
#define WINDP_H_INCLUDED

#include <memory>
#include <string>
#include "nucleus/nucleas.h"
#include "platform/network.h"
#include "gui/lstvw.h"
#include "netlib/zndNet.h"


struct ProviderStruct
{
    std::string name;
    int type = 0;
    //guid or other

    void clear()
    {
        name = "";
        type = 0;
    }
};

struct windp_getNameMsg
{
    std::string name;
    uint8_t id = 0;
};

struct windp_openSessionMsg
{
    const char *name;
    int maxplayers = 0;
};

struct windp_createPlayerMsg
{
    uint32_t flags = 0;
    const char *name;
    uint32_t data1 = 0;
    uint32_t data2 = 0;
};

struct TDPPlayerData
{
    enum NETPLAYERDATA
    {
        NPD_ITSME     =  (1 << 0),
    };

    uint32_t Index = 0;
    std::string name;
    uint32_t flags = 0;

    bool IsItMe() const { return (flags & NPD_ITSME) != 0; }
};

struct windp_recvMsg
{
    std::vector<uint8_t> _data;
    void *data = nullptr;
    uint32_t size = 0;
    uint32_t cast = 0;
    uint32_t msgType = 0;
    std::string senderName;
};

struct windp_arg87
{
    char callSIGN[64] = {};
    bool isHoster = false;
    bool isClient = false;
};




class NC_STACK_ypaworld;
class UserData;

void yw_HandleNetMsg(NC_STACK_ypaworld *yw);


void yw_CheckCRCs(NC_STACK_ypaworld *yw);


int yw_DestroyPlayer(NC_STACK_ypaworld *yw, const char *playerName);



class netgamelst: public GuiBase
{
public:
    int field_1CC = 0;
    int field_1D0 = 0;
    int field_1D4 = 0;
    int field_1D8 = 0;
    char field_1DC[64] = {};
    int field_21C = 0;
};

extern netgamelst netgame_wnd;

void sb_0x451034__sub6(NC_STACK_ypaworld *yw);
void ypaworld_func64__sub7__sub5(NC_STACK_ypaworld *yw, TInputState *inpt);




class NC_STACK_windp: public NC_STACK_network
{
public:
    size_t Init(IDVList &stak) override;
    size_t Deinit() override;

    virtual size_t SetMode(bool hosting);
    size_t GetMode();

    void SetWantedName(const std::string &name);
    std::string GetMyName();
    std::string GetCurrentSessionName();

    // Only for client
    bool Connect(const std::string &connString);
    bool IsConnected();
    bool HasLobby();
    bool IsJoined();


    // Only for host
    bool Host(const std::string &gameName, int playerNum);


    virtual size_t EnumSessions(IDVPair *stak);
    virtual size_t GetSessionName(windp_getNameMsg *arg);
    virtual size_t JoinSession(const std::string &stak);
    virtual size_t CreateSession(windp_openSessionMsg *os);
    virtual size_t CloseSession(IDVPair *stak);
    virtual size_t GetSessionStatus();
    virtual size_t SetSessionName(const char *sessName);


    virtual size_t CreatePlayer(windp_createPlayerMsg *pl);
    virtual size_t DeletePlayer(const char *playerName);

    virtual bool GetPlayerData(uint32_t index, TDPPlayerData *out) const;
    std::vector<TDPPlayerData> GetPlayersData() const;
    virtual uint32_t GetPlayerCount() const;
    int32_t GetMyIndex() const;
    int32_t GetPlayerIndex(const std::string &name) const;
    std::string GetPlayerName(uint32_t index) const;
    bool IsPlayer(const std::string &name) const;

    bool Send(void *data, size_t dataSize, const std::string &recvID, bool garantee);
    bool Broadcast(void *data, size_t dataSize, bool garantee);
    size_t QueueBroadcast(void *data, size_t dataSize, bool garantee);

    size_t BroadcastLowLevel(void *data, size_t dataSize, bool garantee);
    size_t SendLowLevel(void *data, size_t dataSize, const std::string &recvID, bool garantee);

    bool Recv(windp_recvMsg *recv);

    size_t FlushBroadcastBuffer();

    virtual size_t LockSession(int *);
    virtual size_t Reset(IDVPair *stak);


    virtual bool GetRemoteStart(windp_arg87 *arg);

    virtual void   SetVersion(const std::string &arg);
    virtual size_t GetProvType();

    virtual size_t GetStats(int *);

    NC_STACK_windp() {
        _clear();
    };
    ~NC_STACK_windp() override {};

    const std::string ClassName() const override {
        return __ClassName;
    };

    enum
    {
        MSG_T_UNKNOWN = 0,
        MSG_T_PLAYER = 1,
        MSG_T_ALL = 2
    };

    enum
    {
        SESSION_STATUS_NONE = 0,
        SESSION_STATUS_JOINED = 1,
        SESSION_STATUS_HOSTING = 2
    };

    enum
    {
        CONF_CONN_WAIT = 5000,
        CONF_USERS_GET_TIME = 1000,
        CONF_SESS_GET_TIME = 1000,

        CONF_SEND_SIZE = 1024,
    };

    bool init();
    void deinit();

protected:
    enum
    {
        MAX_PROVIDERS = 2, //64,
    };

    void _clear();

    void ReloadUsersList();
    void ReloadSessionsList();
    uint64_t GetUserID(const std::string &name);
    std::string GetUserName(uint64_t id);
    void UpdateOwnPlayerIndex();


    //Data
public:
    static constexpr const char * __ClassName = "windp.class";

    ProviderStruct providers[MAX_PROVIDERS];

    int connType = 0;

    std::unique_ptr<ZNDNet::ZNDClient> zcli;
    std::unique_ptr<ZNDNet::ZNDSingle> zhost;
    ZNDNet::ZNDNet    *zcon = nullptr; // The one in use of the two above
    bool _hasLobby = false;
    uint64_t    _myID = 0;
    std::string _myName;
    ZNDNet::UserInfoVect _rawUsers;
    int32_t _myIndex = -1;
    ZNDNet::SessionInfoVect _rawSessions;
    uint32_t _nextUsersGet = 0;
    uint32_t _nextSessionsGet = 0;
    uint64_t _sesID = 0;
    std::string _sesName;
    std::string version_ident;
    int version_check = 0;
    std::vector<uint8_t> broadcastBuff;
    int broadcastBuff_off = 0;

    int guaranteed_md = 0;
    int debug = 0;
};

#endif // WINDP_H_INCLUDED
