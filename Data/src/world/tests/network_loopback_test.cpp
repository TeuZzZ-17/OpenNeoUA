// Host and client of the netlib in the same process, over 127.0.0.1:
// connect, join, small and multipart data, sessions, disconnections and restarts.
#include "netlib/zndNet.h"
#include <SDL3/SDL_timer.h>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <numeric>
#include <string>
#include <vector>

using namespace ZNDNet;

static int failures = 0;

static void Check(bool ok, const char *what)
{
    if (!ok)
    {
        std::printf("FAILED: %s\n", what);
        failures++;
    }
}

// Collects events of one peer, by type
struct Peer
{
    ::ZNDNet::ZNDNet &net;
    std::vector<EventPtr> events;

    void Poll()
    {
        while (EventPtr evt = net.Events_Pop())
            events.push_back(std::move(evt));
    }

    size_t Count(uint32_t type)
    {
        Poll();
        return std::count_if(events.begin(), events.end(), [type](const EventPtr &e) { return e->type == type; });
    }

    std::vector<const EventData *> Data()
    {
        Poll();
        std::vector<const EventData *> res;
        for (const EventPtr &evt : events)
            if (evt->type == EVENT_DATA)
                res.push_back(static_cast<const EventData *>(evt.get()));
        return res;
    }
};

static bool WaitFor(const std::function<bool()> &cond, uint64_t limit = 5000)
{
    const uint64_t deadline = SDL_GetTicks() + limit;
    while (!cond())
    {
        if (SDL_GetTicks() > deadline)
            return false;
        SDL_Delay(2);
    }
    return true;
}

static std::vector<uint8_t> Pattern(size_t size, uint8_t first)
{
    std::vector<uint8_t> data(size);
    std::iota(data.begin(), data.end(), first);
    return data;
}

static IPaddress Local(uint16_t port)
{
    IPaddress addr;
    Check(Net::ResolveHost(&addr, "127.0.0.1", port), "resolve 127.0.0.1");
    return addr;
}

// The game never asks for the sessions list by itself: the request is protected
struct ListingClient : ZNDClient
{
    using ZNDClient::ZNDClient;
    using ZNDClient::RequestGamesList;
    ~ListingClient() override { Stop(); }
};

static void TestSingle(uint16_t port)
{
    ZNDSingle host("loopback test");
    host.Start("Host", port, "Session", 4);
    Peer hostPeer{host, {}};

    auto client = std::make_unique<ZNDClient>("loopback test");
    auto clientPeer = std::make_unique<Peer>(Peer{*client, {}});
    client->Start("Guest", Local(port));

    Check(WaitFor([&] { return clientPeer->Count(EVENT_SESSION_JOIN) == 1; }), "client joins the host session");
    Check(WaitFor([&] { return hostPeer.Count(EVENT_USER_ADD) == 1; }), "host sees the client");
    Check(client->GetMySesID() != 0, "client has the session ID");

    UserInfoVect users;
    Check(WaitFor([&] { return client->GetUsers(users) && users.size() == 2; }), "client has the user list");
    Check(host.GetUsers(users) && users.size() == 2, "host has the user list");

    UserInfo guest;
    Check(host.GetUser(guest, "Guest") && guest.ID == client->GetMyID(), "host finds the client by name");

    // Below, at and above the size of one packet, and many packets
    std::vector<std::vector<uint8_t>> sent;
    for (size_t size : {size_t(1), size_t(100), size_t(ZNDNET_PKT_MAXSZ), size_t(5000), size_t(100000)})
        sent.push_back(Pattern(size, uint8_t(size)));

    for (const auto &data : sent)
    {
        host.SendData(guest.ID, data.data(), data.size(), PKT_FLAG_GARANT);
        client->SendData(host.GetMyID(), data.data(), data.size(), PKT_FLAG_GARANT);
    }

    for (Peer *peer : {&hostPeer, clientPeer.get()})
    {
        Check(WaitFor([&] { return peer->Data().size() >= sent.size(); }), "all the data arrives");
        for (const auto &data : sent)
        {
            const auto got = peer->Data();
            Check(std::count_if(got.begin(), got.end(), [&](const EventData *e) { return e->data == data && !e->cast; }) == 1,
                  "every message arrives once and unchanged");
        }
        peer->events.clear();
    }

    const auto shout = Pattern(3000, 7);
    client->BroadcastData(shout.data(), shout.size(), 0);
    Check(WaitFor([&] { return hostPeer.Data().size() == 1; }), "broadcast arrives");
    Check(hostPeer.Data().size() == 1 && hostPeer.Data()[0]->data == shout, "broadcast is unchanged");
    Check(hostPeer.Data().size() == 1 && hostPeer.Data()[0]->from == guest.ID, "broadcast has the sender");

    host.KickUser(guest.ID);
    Check(WaitFor([&] { return hostPeer.Count(EVENT_USER_LEAVE) == 1; }), "host sees the kick");
    Check(WaitFor([&] { return clientPeer->Count(EVENT_DISCONNECT) == 1; }), "client is told about the kick");
    Check(WaitFor([&] { return client->GetStatus() == NetUser::STATUS_DISCONNECTED; }), "client is disconnected");

    // The same object connects again after its threads ended by themselves
    clientPeer->events.clear();
    client->Start("Guest", Local(port));
    Check(WaitFor([&] { return clientPeer->Count(EVENT_SESSION_JOIN) == 1; }), "client joins again");

    // Destroyed while connected and sending: threads must stop first
    const auto big = Pattern(200000, 3);
    client->BroadcastData(big.data(), big.size(), PKT_FLAG_GARANT);
    clientPeer.reset();
    client.reset();

    host.Stop();
    host.Stop();
}

static void TestServer(uint16_t port)
{
    ZNDServer server("loopback test");
    server.Start(port);

    ListingClient first("loopback test"), second("loopback test");
    Peer firstPeer{first, {}}, secondPeer{second, {}};
    first.Start("First", Local(port));
    second.Start("Second", Local(port));
    Check(WaitFor([&] { return firstPeer.Count(EVENT_CONNECTED) == 1 && secondPeer.Count(EVENT_CONNECTED) == 1; }), "both connect");

    first.CreateSession("My Session", "", 4);
    Check(WaitFor([&] { return firstPeer.Count(EVENT_SESSION_JOIN) == 1; }), "create a session");
    const uint64_t sesID = first.GetMySesID();

    SessionInfoVect sessions;
    second.RequestGamesList();
    Check(WaitFor([&] { return second.GetSessions(sessions) && sessions.size() == 1; }), "list the sessions");
    Check(sessions.size() == 1 && sessions[0].name == "My Session" && !sessions[0].pass, "session data");

    second.JoinSession(sesID, "");
    Check(WaitFor([&] { return secondPeer.Count(EVENT_SESSION_JOIN) == 1; }), "join the session");
    Check(WaitFor([&] { return firstPeer.Count(EVENT_USER_ADD) == 1; }), "the first one sees the second");

    const auto data = Pattern(4000, 9);
    second.SendData(first.GetMyID(), data.data(), data.size(), PKT_FLAG_GARANT);
    Check(WaitFor([&] { return firstPeer.Data().size() == 1; }), "data goes through the server");
    Check(firstPeer.Data().size() == 1 && firstPeer.Data()[0]->data == data, "data is unchanged");

    // Alone in a session and joining the same one: the server deleted it and kept using it
    second.SendDisconnect();
    Check(WaitFor([&] { return firstPeer.Count(EVENT_USER_LEAVE) == 1; }), "the first one sees the second leave");
    first.JoinSession(sesID, "");
    Check(WaitFor([&] { return firstPeer.Count(EVENT_SESSION_LEAVE) + firstPeer.Count(EVENT_SESSION_END)
                             + firstPeer.Count(EVENT_SESSION_FAIL) + firstPeer.Count(EVENT_SESSION_JOIN) > 1; }), "answer to the second join");
    first.CreateSession("Other Session", "", 4);
    Check(WaitFor([&] { return first.GetMySesID() != 0 && first.GetMySesID() != sesID; }), "the server is still alive");
}

int main()
{
    TestSingle(61981);
    TestServer(61982);
    std::printf("network loopback: %d failures\n", failures);
    return failures != 0;
}
