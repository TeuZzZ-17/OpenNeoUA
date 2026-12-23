// zndNet: users of a session.
#ifndef ZNDNET_NETUSER_H_INCLUDED
#define ZNDNET_NETUSER_H_INCLUDED

#include <deque>
#include <list>
#include <string>
#include <vector>

#include "utils.h"

namespace ZNDNet
{

struct NetUser
{
    enum
    {
        STATUS_DISCONNECTED     = 0,
        STATUS_CONNECTING       = 1,
        STATUS_CONNECTED        = 2
    };

    uint64_t ID = 0;
    std::string name;
    IPaddress addr;
    uint64_t sesID = 0;
    uint8_t status = STATUS_DISCONNECTED;

    uint64_t pingTime = 0;
    uint32_t pingSeq = 0;
    uint64_t pongTime = 0;
    uint32_t pongSeq = 0;

    int32_t latence = 0;
    uint32_t seqid = 0;

    int32_t __idx = -1;

    bool net = false;
    const void *__master = nullptr; // Pack that owns this user, null for the local one

    bool IsOnline() const { return status == STATUS_CONNECTED; }

    uint32_t GetSeq() { return seqid++; }
};

// Pointers into a NetUsersPack, never owned here
using NetUserList = std::list<NetUser *>;
using NetUserQueue = std::deque<NetUser *>;

class NetUsersPack
{
public:
    explicit NetUsersPack(uint32_t allocUsers)
    : users(allocUsers)
    {
        Init();
    }

    // Everybody points into the pack
    NetUsersPack(const NetUsersPack &) = delete;
    NetUsersPack &operator=(const NetUsersPack &) = delete;

    NetUser *Alloc()
    {
        if (freeUsers.empty())
            return nullptr;

        NetUser *usr = freeUsers.front();
        freeUsers.pop_front();

        activeUsers.push_back(usr);

        return usr;
    }

    void Free(NetUser *usr)
    {
        if (!usr || usr->__master != this)
            return;

        activeUsers.remove(usr);
        freeUsers.push_back(usr);

        usr->status = NetUser::STATUS_DISCONNECTED;
    }

    NetUser *FindByIP(const IPaddress &addr)
    {
        return Find([&addr](const NetUser &usr) { return IPCMP(usr.addr, addr); });
    }

    NetUser *FindByID(uint64_t ID)
    {
        return Find([ID](const NetUser &usr) { return usr.ID == ID; });
    }

    NetUser *FindByName(const std::string &name)
    {
        return Find([&name](const NetUser &usr) { return usr.name == name; });
    }

    void Init()
    {
        activeUsers.clear();
        freeUsers.clear();

        int32_t idx = 0;
        for (NetUser &usr : users)
        {
            usr.__idx = idx++;
            usr.__master = this;

            freeUsers.push_back(&usr);
        }
    }

    NetUserList::iterator begin() { return activeUsers.begin(); }
    NetUserList::iterator end() { return activeUsers.end(); }

    NetUserList::iterator erase(NetUserList::iterator it)
    {
        NetUser *usr = *it;
        if (usr->__master == this)
        {
            freeUsers.push_back(usr);
            return activeUsers.erase(it);
        }

        return ++it;
    }

    uint32_t size() const { return activeUsers.size(); }

protected:
    template <typename Predicate>
    NetUser *Find(Predicate match)
    {
        for (NetUser *usr : activeUsers)
        {
            if (match(*usr))
                return usr;
        }

        return nullptr;
    }

    std::vector<NetUser> users; // Never resized
    NetUserList  activeUsers;
    NetUserQueue freeUsers;
};


struct UserInfo
{
    uint64_t    ID = 0;
    std::string name;
    bool        lead = false;

    UserInfo() = default;
    UserInfo(const NetUser &x) : ID(x.ID), name(x.name) {}
};
using UserInfoVect = std::vector<UserInfo>;

}

#endif
