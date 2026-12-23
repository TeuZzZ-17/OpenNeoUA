// zndNet: sessions and their public description.
#ifndef ZNDNET_NETSESSION_H_INCLUDED
#define ZNDNET_NETSESSION_H_INCLUDED

#include <string>
#include <unordered_map>
#include <vector>

#include "netuser.h"

namespace ZNDNet
{

struct NetSession
{
    uint64_t    ID = 0;
    bool        lobby = false;
    std::string name;
    NetUserList users;
    NetUser    *lead = nullptr;
    std::string password;
    bool        open = true;

    uint32_t     max_players = 0;

    uint64_t  orphanedTimer = 0;
    uint64_t  closeTimer = 0;

    void Init(uint64_t _ID, const std::string &_name, bool _lobby = false)
    {
        ID = _ID;
        name = _name;
        users.clear();
        password.clear();
        lead = nullptr;
        lobby = _lobby;
        max_players = 0;
        closeTimer = 0;
        open = true;
    }

    void clear() { *this = NetSession(); }

    bool HasSlot() const { return !max_players || users.size() < max_players; }
};

using NetSessionPtr = std::unique_ptr<NetSession>;
using NetSessionMap = std::unordered_map<uint64_t, NetSessionPtr>;


struct SessionInfo
{
    uint64_t    ID = 0;
    std::string name;
    bool        pass = false;
    uint32_t    players = 0;
    uint32_t    max_players = 0;
};
using SessionInfoVect = std::vector<SessionInfo>;

}

#endif
