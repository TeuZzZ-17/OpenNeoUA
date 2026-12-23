// The rules behind the multiplayer messages: pacing of updates, rebuilding a station
// from one, which message counts when, and the packet limit of the host.
#include "game/yw_net.h"
#include "netlib/ratelimit.h"
#include "world/net_protocol.h"
#include "world/net_restore.h"
#include "world/net_update_gate.h"
#include <cstdio>
#include <vector>
#undef main

static int checks=0, failures=0;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; std::printf("FAIL %d %s\n", __LINE__, #expr); } } while (false)

struct Record { int type; int id; };

static void Updates()
{
    using namespace World::NetUpdate;
    PeerGate gate;
    CHECK(gate.MayRequest(0) && !gate.HoldsEvents(0));
    gate.Requested(1000);
    // The other's further messages do not end the pause; the update or two seconds do.
    CHECK(gate.HoldsEvents(1000) && gate.HoldsEvents(2999) && !gate.HoldsEvents(3000));
    CHECK(!gate.MayRequest(1500) && !gate.MayRequest(5999) && gate.MayRequest(6000));
    gate.UpdateArrived();
    CHECK(!gate.HoldsEvents(1100) && !gate.MayRequest(1100));
    CHECK(gate.MayAnswer(0));
    gate.Answered(500);
    CHECK(!gate.MayAnswer(501) && !gate.MayAnswer(4499) && gate.MayAnswer(4500));
    // Whoever keeps to the interval between two requests gets an answer each time.
    CHECK(AnswerIntervalMs < RequestIntervalMs);
    // The clock may wrap, and a new level starts it again below an old stamp.
    PeerGate late;
    late.Requested(0xFFFFFF00u);
    CHECK(late.HoldsEvents(0x10u) && !late.HoldsEvents(0x10u + PendingHoldMs));
    PeerGate restarted;
    restarted.Requested(900000);
    CHECK(!restarted.HoldsEvents(5) && restarted.MayRequest(5));
}

static void Restore()
{
    using World::NetRestore::BuildPlan;
    std::vector<World::NetRestore::Step> plan;
    // A station whose two turrets have fired, with a squad of three and one of one.
    const Record station[] = {
        {1, 100}, {4, 101}, {5, 110}, {4, 111}, {4, 112}, {5, 120}, {4, 121},
        {2, 130}, {4, 131}, {3, 140}, {4, 141}, {3, 150}, {2, 160}, {0, 0}
    };
    CHECK(BuildPlan(station, 14, 2, plan) && plan.size() == 13);
    const auto parent = [&](size_t i) { return station[plan[i].parent].id; };
    CHECK(plan[2].gun == 0 && plan[5].gun == 1);
    CHECK(parent(1) == 100 && parent(3) == 110 && parent(4) == 110 && parent(6) == 120);
    CHECK(parent(8) == 130 && parent(9) == 130 && parent(10) == 140 && parent(11) == 130 && parent(12) == 100);

    const std::vector<std::vector<Record>> bad = {
        {}, {{0, 0}}, {{4, 1}, {0, 0}},             // no station
        {{1, 1}, {3, 2}, {0, 0}},                   // a squad member without a squad
        {{1, 1}, {1, 2}, {0, 0}},                   // two stations
        {{1, 1}, {9, 2}, {0, 0}},                   // an unknown record
        {{1, 1}, {5, 2}}, {{1, 1}, {0, 0}, {0, 0}}, // no end, and an early one
        {{1, 1}, {2, 2}, {5, 3}, {3, 4}, {0, 0}},   // a squad member behind a turret
        {{1, 1}, {5, 2}, {5, 3}, {5, 4}, {0, 0}}    // more turrets than the station has
    };
    for (const std::vector<Record> &records : bad)
        CHECK(!BuildPlan(records.data(), records.size(), 2, plan) && plan.empty());
}

static void Messages()
{
    CHECK(NetMsgScopeOf(UAMSG_WELCOME) == NetMsgScope::Lobby && NetMsgScopeOf(UAMSG_LOAD) == NetMsgScope::Lobby);
    CHECK(NetMsgScopeOf(UAMSG_NEWVHCL) == NetMsgScope::Level && NetMsgScopeOf(UAMSG_SECTORENERGY) == NetMsgScope::Level);
    CHECK(NetMsgScopeOf(UAMSG_MESSAGE) == NetMsgScope::Any);

    const double sector = World::CVSectorLength;
    for (double x = -2.5; x < 12.5; x += 0.25)
    {
        // The same cells as the conversion that is used to find the sector.
        const Common::Point cell = World::PositionToSectorID(vec3d(x * sector, 0.0, -3.0 * sector));
        CHECK(NetPositionOnMap(x * sector, 0.0, -3.0 * sector, 10, 8) == (cell.x >= 0 && cell.x < 10));
    }
    CHECK(!NetPositionOnMap(sector, 0.0, -9.0 * sector, 10, 8) && !NetPositionOnMap(NAN, 0.0, 0.0, 10, 8));
    CHECK(!NetPositionOnMap(0.0, INFINITY, 0.0, 10, 8) && !NetPositionOnMap(0.0, 0.0, 0.0, 0, 0));

    using namespace World::NetProtocol;
    unsigned char bytes[2];
    EncodeProtoVer(ProtoVer, bytes);
    CHECK(ProtoCompatible(DecodeProtoVer(bytes)));
    const unsigned char none[2] = {0, 0};
    CHECK(!ProtoCompatible(DecodeProtoVer(none)) && !ProtoCompatible(ProtoVer + 1));
}

static void PacketLimit()
{
    // Ten seconds of a busy player and of one who floods.
    ZNDNet::TokenBucket busy, flood;
    int busyLost = 0, floodPassed = 0;
    for (int ms = 0; ms < 10000; ++ms)
    {
        if (ms % 7 == 0 && !busy.Allow(ms)) ++busyLost;
        for (int i = 0; i < 5; ++i) floodPassed += flood.Allow(ms) ? 1 : 0;
    }
    CHECK(busyLost == 0);
    CHECK(floodPassed >= 2390 && floodPassed <= 2410); // 400 at once and 200 a second
}

int main()
{
    Updates();
    Restore();
    Messages();
    PacketLimit();
    std::printf("Network rules: %d checks, %d failures.\n", checks, failures);
    return failures != 0;
}
