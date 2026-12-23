// Players who join over real sockets on this machine: who gets in, who is refused, what
// he is told, and that he can try again.
#include <SDL3/SDL.h>
#include "netlib/zndNet.h"
#include "netlib/connfail.h"
#include "world/net_protocol.h"
#include <cstdio>
#include <memory>
#undef main

static int checks=0, failures=0;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; std::printf("FAIL %d %s\n", __LINE__, #expr); } } while (false)

using namespace ZNDNet;
using World::NetProtocol::ServiceId;

template<class Done> static bool Until(Done done, unsigned ms)
{
    for (const uint64_t end = SDL_GetTicks() + ms; SDL_GetTicks() < end; SDL_Delay(5))
        if (done()) return true;
    return done();
}

// Joins, and returns why it failed (netlib/connfail.h). Nobody waits longer than the game.
static int Join(ZNDClient &client, const char *name, const IPaddress &address)
{
    int result = CONNFAIL_NO_ANSWER;
    client.Start(name, address);
    Until([&]
    {
        while (Event *event = client.Events_PopSystem())
        {
            const std::unique_ptr<Event> owned(event);
            if (event->type == EVENT_CONNECTED) result = CONNFAIL_NONE;
            else if (event->type == EVENT_CONNERR) result = ConnectFailureFromRefusal(event->value);
            else continue;
            return true;
        }
        return false;
    }, 5000);
    if (result != CONNFAIL_NONE) client.Stop();
    return result;
}

static size_t Players(::ZNDNet::ZNDNet &node)
{
    UserInfoVect users;
    return node.GetUsers(users) ? users.size() : 0;
}

int main()
{
    if (!SDL_Init(0) || !Net::Init()) return 2;

    uint16_t port = 0;
    for (uint16_t p = 20000 + SDL_GetPerformanceCounter() % 20000; !port; ++p)
        if (UDPsocket free = Net::UdpOpen(p)) { Net::UdpClose(free); port = p; }
    IPaddress address;
    CHECK(Net::ResolveHost(&address, "127.0.0.1", port));

    {
        ZNDSingle host(ServiceId);
        host.Start("host", port, "test", 3);
        ZNDClient a(ServiceId), b(ServiceId), c(ServiceId);

        CHECK(Join(a, "anna", address) == CONNFAIL_NONE);
        CHECK(Until([&] { return Players(host) == 2 && Players(a) == 2; }, 5000));

        // Closed when the match starts, open again for a new lobby. The same object
        // that was refused gets in.
        host.ShowSession(false);
        CHECK(Join(b, "bert", address) == CONNFAIL_FULL);
        host.ShowSession(true);
        CHECK(Join(b, "bert", address) == CONNFAIL_NONE);
        CHECK(Until([&] { return Players(host) == 3 && Players(a) == 3 && Players(b) == 3; }, 5000));

        // Every seat is taken, then one is free again.
        CHECK(Join(c, "carl", address) == CONNFAIL_FULL);
        b.SendDisconnect();
        CHECK(Until([&] { return Players(host) == 2; }, 5000));
        b.Stop();
        CHECK(Join(c, "carl", address) == CONNFAIL_NONE);

        // A big message that every player gets in one piece.
        std::vector<uint8_t> sent(5000);
        for (size_t i = 0; i < sent.size(); ++i) sent[i] = uint8_t(i * 7);
        a.BroadcastData(sent.data(), sent.size(), PKT_FLAG_GARANT);
        const auto received = [&](::ZNDNet::ZNDNet &node)
        {
            while (Event *event = node.Events_Pop())
            {
                const std::unique_ptr<Event> owned(event);
                if (event->type != EVENT_DATA) continue;
                const EventData *data = static_cast<const EventData *>(event);
                if (data->size == sent.size() && !memcmp(data->data, sent.data(), sent.size())) return true;
            }
            return false;
        };
        CHECK(Until([&] { return received(host); }, 5000));
        CHECK(Until([&] { return received(c); }, 5000));
        a.Stop(); c.Stop();
    }
    {
        // A version of the game that sends no number yet, and one with a later number.
        ZNDSingle host(ServiceId);
        host.Start("host", port, "test", 4);
        UDPsocket sock = Net::UdpOpen(0);
        const auto refusal = [&](bool number, unsigned version)
        {
            std::string packet(1, char(PKT_FLAG_SYSTEM));
            packet += char(SYS_MSG_HANDSHAKE);
            packet += char(sizeof(ServiceId) - 1);
            packet += char(3);
            packet += ServiceId;
            packet += "old";
            unsigned char bytes[2];
            World::NetProtocol::EncodeProtoVer(version, bytes);
            if (number) packet.append(reinterpret_cast<char *>(bytes), 2);

            std::vector<uint8_t> buffer(ZNDNET_BUFF_SIZE);
            UDPpacket out, in;
            UDPpacket *incoming[] = {&in, nullptr};
            out.data = reinterpret_cast<uint8_t *>(&packet[0]);
            out.len = int(packet.size());
            out.address = address;
            in.data = buffer.data();
            in.maxlen = int(buffer.size());
            Net::UdpSend(sock, &out);
            int code = -1;
            Until([&]
            {
                if (Net::UdpRecv(sock, incoming) != 1 || in.len < 3 || in.data[1] != SYS_MSG_CONNERR) return false;
                code = in.data[2];
                return true;
            }, 3000);
            return code;
        };
        CHECK(refusal(false, 0) == ERR_CONN_VERSION);
        CHECK(refusal(true, World::NetProtocol::ProtoVer + 1) == ERR_CONN_VERSION);
        Net::UdpClose(sock);
        CHECK(Players(host) == 1);
    }
    {
        // Nobody is there, then the game is opened.
        ZNDClient early(ServiceId);
        CHECK(Join(early, "erna", address) == CONNFAIL_NO_ANSWER);
        ZNDSingle host(ServiceId);
        host.Start("host", port, "test", 4);
        CHECK(Join(early, "erna", address) == CONNFAIL_NONE);
        early.Stop();
    }

    std::printf("Network session: %d checks, %d failures.\n", checks, failures);
    SDL_Quit();
    return failures != 0;
}
