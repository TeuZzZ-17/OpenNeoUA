// Host station strategy: level delays and budgets, task ranking, emergencies, squads already on a target.
#include "game/yw.h"
#include "game/yparobo.h"
#include "game/yparobo_internal.h"
#include "game/host_ai_timing.h"
#include <climits>
#include <cstdio>
#undef main

namespace {
int checks = 0, failures = 0;
void Check(bool ok, const char *label)
{
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s\n", label); }
}

struct TestWorld : NC_STACK_ypaworld
{
    TestWorld()
    {
        _mapSize = Common::Point(8, 8);
        _cells.Resize(_mapSize);
        _vhclProtos.resize(2);
        for (int i = 0; i < 64; ++i)
        {
            cellArea &c = _cells.At(i % 8, i / 8);
            c.CellId = Common::Point(i % 8, i / 8);
            c.Id = i;
            c.owner = 2;
            c.AddToViewMask(2);
            if (i % 8 == 0 || i % 8 == 7 || i / 8 == 0 || i / 8 == 7)
                c.Flags |= cellArea::CF_BORDER;
        }
    }
    cellArea &Cell(int x, int y) { return _cells.At(x, y); }
    void ypaworld_func136(ypaworld_arg136 *arg) override { arg->isect = 0; arg->isectPos = vec3d(0, 0, 0); }
    size_t GetSectorInfo(yw_130arg *arg) override
    {
        arg->CellId = World::PositionToSectorID(vec3d(arg->pos_x, 0, arg->pos_z));
        arg->pcell = &SectorAt(arg->CellId);
        return 1;
    }
};

struct Unit : NC_STACK_ypabact
{
    void Init(TestWorld &w, int owner, int command, int x, int y, int energy)
    {
        _world = &w;
        _owner = owner;
        _commandID = command;
        _bact_type = BACT_TYPES_TANK;
        _status = BACT_STATUS_NORMAL;
        _energy = _energy_max = energy;
        _cellId = Common::Point(x, y);
        _pSector = &w.Cell(x, y);
        _position = World::SectorIDToCenterPos3(_cellId);
        _cellRef = _pSector->unitsList.push_back(this);
    }
    ~Unit() { _cellRef.Detach(); }
};

struct Host : NC_STACK_yparobo
{
    using NC_STACK_yparobo::AI_checkWorld;
    using NC_STACK_yparobo::AI_doWish;
    using NC_STACK_yparobo::yparobo_func70__sub6__sub4;

    Host(TestWorld &w, bool newAI)
    {
        _world = &w;
        Renew();
        _owner = 2;
        _commandID = 900;
        _bact_type = BACT_TYPES_ROBO;
        _status = BACT_STATUS_NORMAL;
        _energy = _energy_max = 100000;
        _soundcarrier.Resize(17);
        _wrldSectors = w._mapSize;
        _wrldSize = vec2d(9600, -9600);
        _cellId = Common::Point(2, 2);
        _pSector = &w.Cell(2, 2);
        _position = _old_pos = World::SectorIDToCenterPos3(_cellId);
        _rotation = mat3x3::Ident();
        _roboNewAI = newAI;
        _roboTimeScale = 600000;
        _roboEpConquer = _roboEpRecon = 50;
        _roboEpDefense = _roboEpRobo = _roboEpPower = _roboEpRadar = _roboEpSafety = _roboEpChangePlace = 0;
    }
    update_msg Step(int ms)
    {
        _clock += ms;
        update_msg u;
        u.frameTime = ms;
        u.gTime = _clock;
        return u;
    }
    void Look(int ms) { update_msg u = Step(ms); AI_checkWorld(&u); }
    void Act(int ms) { update_msg u = Step(ms); AI_doWish(&u); }
    void WantConquest(TestWorld &w, int x, int y)
    {
        _roboConqValue = 100;
        _roboConqCellID = x + y * 8;
        _roboConqCell = &w.Cell(x, y);
        _roboConqTime = _clock;
        _roboState |= ROBOSTATE_READYCONQUER;
    }
    void WantRecon(TestWorld &w, int x, int y)
    {
        _roboExploreValue = 100;
        _roboExploreCellID = x + y * 8;
        _roboExploreCell = &w.Cell(x, y);
        _roboExploreTime = _clock;
        _roboState |= ROBOSTATE_READYRECON;
    }
    bool Wants(int flag) const { return _roboState & flag; }
};

void TestRules()
{
    Check(HostAI::Readiness(5) == INT_MAX - 1 && HostAI::Readiness(-7) == 7, "a target during a pause is an emergency");
    Check(HostAI::ClassicReadiness(0, 50) == 1 && HostAI::ClassicReadiness(1000, 30) == 300, "classic ranking uses age and budget");
    Check(HostAI::ClassicReadiness(INT_MAX, 100) == INT_MAX, "classic ranking does not wrap");
    Check(HostAI::NextDelay(-50, true, 600000, 70) == 180000, "a sent squad starts the whole pause");
    Check(HostAI::NextDelay(-50, false, 600000, 70) == HostAI::RetryDelay, "without units the Host retries soon");
    Check(HostAI::NextDelay(-50, true, 600000, 100) == 0 && HostAI::NextDelay(-50, false, 600000, 100) == 0, "budget 100 never pauses");
    Check(HostAI::NextDelay(900000, true, 600000, 70) == 900000, "an emergency keeps the opening delay of the level");
    Check(HostAI::ConquestValue(100, 0, 20000) == 100 && HostAI::ConquestValue(100, 20000, 20000) == 50, "defended land is worth less");
    Check(HostAI::ConquestValue(1, INT_MAX, 20000) == 1 && HostAI::ConquestValue(-1, 5, 5) == -1, "defended land stays a target");
    Check(HostAI::DefenceForce(30000, 0) == 30000 && HostAI::DefenceForce(90000, 0) == 40000 &&
          HostAI::DefenceForce(500000, 400000) == 100000 && HostAI::DefenceForce(500000, INT_MAX) == 120000, "defence grows within the means");
    Check(HostAI::PlaceGain(-100, -20, 0) == 80 && HostAI::PlaceGain(50, 50, 0) == -1 && HostAI::PlaceGain(-20, -18, 0) == -1, "moves only for a better place");
    Check(HostAI::PlaceGain(0, -20, 0) == -1, "never moves to a worse place");
    Check(HostAI::WorthyAlternative(70, 100) && !HostAI::WorthyAlternative(69, 100), "variety among similar vehicles");
}

void TestDelays(bool newAI)
{
    std::printf("INFO new_ai %d\n", newAI);
    TestWorld w;
    w.Cell(5, 5).owner = 1;
    Host h(w, newAI);
    h._roboEpRecon = 0;
    h._roboConqDelay = 5000;
    for (int i = 0; i < 70; ++i) { h.Look(50); h.Act(0); }
    Check(!h._roboConqValue && h._roboConqDelay == 1500, "the opening delay holds back the task");
    for (int i = 0; i < 200 && !h.Wants(NC_STACK_yparobo::ROBOSTATE_READYCONQUER); ++i) h.Look(50);
    Check(h._roboConqValue > 0 && h._roboConqCellID == 45, "the task finds the enemy sector after the delay");
    h.Act(50);
    Check(!h.Wants(NC_STACK_yparobo::ROBOSTATE_READYCONQUER) && !h._roboConqValue, "the Host acts on its target");
    Check(newAI ? h._roboConqDelay == HostAI::RetryDelay : h._roboConqDelay <= 0, "pause after an order without units");

    Host idle(w, newAI);
    idle._roboEpConquer = idle._roboEpRecon = 0;
    for (int i = 0; i < 200; ++i) idle.Look(50);
    Check(!idle._roboConqValue && !idle.Wants(NC_STACK_yparobo::ROBOSTATE_READYCONQUER), "budget 0 disables the task");
}

// An enemy next to the station is answered even while the opening delay runs.
void TestEmergency(bool newAI)
{
    TestWorld w;
    Host h(w, newAI);
    h._roboEpConquer = h._roboEpRecon = 0;
    h._roboEpDefense = 50;
    h._roboEnemyDelay = 500000;
    h._kidRef = w._unitsList.push_back(&h);
    Unit enemy;
    enemy.Init(w, 1, 50, 6, 6, 10000);
    enemy._kidRef = w._unitsList.push_back(&enemy);
    for (int i = 0; i < 20; ++i) h.Look(50);
    Check(!h._roboEnemyValue, "a distant enemy waits for the opening delay");
    enemy._cellRef.Detach();
    enemy._cellId = Common::Point(3, 3);
    enemy._position = World::SectorIDToCenterPos3(enemy._cellId);
    enemy._pSector = &w.Cell(3, 3);
    enemy._cellRef = enemy._pSector->unitsList.push_back(&enemy);
    for (int i = 0; i < 20; ++i) h.Look(50);
    Check(h._roboEnemyValue > 0 && h.Wants(NC_STACK_yparobo::ROBOSTATE_READYDEFENSE), "a close enemy becomes a target at once");
    h.Act(50);
    Check(!h._roboEnemyValue, "the Host answers during the opening delay");
    Check(h._roboEnemyDelay > 480000, "the opening delay goes on after the emergency");
    enemy._kidRef.Detach();
    h._kidRef.Detach();
}

void TestRanking()
{
    TestWorld w;
    w.Cell(5, 5).owner = 1;
    w.Cell(5, 2).view_mask = 0;

    Host classic(w, false);
    classic._roboEpConquer = 90;
    classic._roboEpRecon = 10;
    classic.WantConquest(w, 5, 5);
    classic.WantRecon(w, 5, 2);
    classic.Act(1000);
    Check(!classic.Wants(NC_STACK_yparobo::ROBOSTATE_READYCONQUER) && classic.Wants(NC_STACK_yparobo::ROBOSTATE_READYRECON),
          "classic Host follows the larger budget");

    Host modern(w, true);
    modern._roboConqDelay = -100;
    modern._roboExploreDelay = -5000;
    modern.WantConquest(w, 5, 5);
    modern.WantRecon(w, 5, 2);
    modern.Act(1);
    Check(modern.Wants(NC_STACK_yparobo::ROBOSTATE_READYCONQUER) && !modern.Wants(NC_STACK_yparobo::ROBOSTATE_READYRECON),
          "new Host serves the task waiting longest");

    Host stale(w, true);
    stale._roboConqDelay = stale._roboExploreDelay = -100;
    stale._roboState |= NC_STACK_yparobo::ROBOSTATE_DOCKINUSE;
    stale.WantConquest(w, 5, 5);
    stale.WantRecon(w, 5, 2);
    stale.Act(1);
    Check(stale.Wants(NC_STACK_yparobo::ROBOSTATE_READYCONQUER) && stale._roboConqValue, "a valid target waits for the dock");
    w.Cell(5, 5).owner = 2;
    w.Cell(5, 2).AddToViewMask(2);
    stale.Act(1);
    Check(!stale.Wants(NC_STACK_yparobo::ROBOSTATE_READYCONQUER) && !stale._roboConqValue &&
          !stale.Wants(NC_STACK_yparobo::ROBOSTATE_READYRECON) && !stale._roboExploreValue, "reached targets are forgotten");
}

void TestTargets()
{
    TestWorld w;
    w.Cell(5, 2).owner = 1;
    w.Cell(2, 5).owner = 1;
    Host h(w, true), classic(w, false);
    Check(h.yparobo_func70__sub6__sub4({5, 2}) == h.yparobo_func70__sub6__sub4({2, 5}), "equal sectors have equal value");
    const int before = classic.yparobo_func70__sub6__sub4({5, 2});
    Unit guard;
    guard.Init(w, 1, 50, 5, 2, 200000);
    Check(h.yparobo_func70__sub6__sub4({5, 2}) > 0 && h.yparobo_func70__sub6__sub4({5, 2}) < h.yparobo_func70__sub6__sub4({2, 5}),
          "the undefended sector comes first");
    guard._status = BACT_STATUS_DEAD;
    Check(h.yparobo_func70__sub6__sub4({5, 2}) == h.yparobo_func70__sub6__sub4({2, 5}), "wrecks do not defend");
    Check(before > 0, "classic value stays available");

    Unit squad;
    squad.Init(w, 2, 70, 3, 3, 10000);
    h.AddSubject(&squad);
    const Common::Point goal(5, 2);
    squad._primTtype = BACT_TGT_TYPE_CELL;
    squad._primTpos = World::SectorIDToCenterPos3(goal);
    Check(yparobo_CountCommandersTargeting(&h, BACT_TGT_TYPE_CELL, 0, goal) == 1 &&
          yparobo_CountCommandersTargeting(&h, BACT_TGT_TYPE_UNIT, 50, goal) == 0, "direct sector order counted once by type");
    squad._status_flg |= BACT_STFLAG_WAYPOINT;
    squad._waypoints_count = 2;
    squad._waypoints[0] = World::SectorIDToCenterPos3(Common::Point(3, 3));
    squad._waypoints[1] = World::SectorIDToCenterPos3(goal);
    squad._primTpos = squad._waypoints[0];
    Check(yparobo_CountCommandersTargeting(&h, BACT_TGT_TYPE_CELL, 0, goal) == 1 &&
          yparobo_CountCommandersTargeting(&h, BACT_TGT_TYPE_CELL, 0, {3, 3}) == 0, "a routed squad counts at its destination");
    squad._m_cmdID = 50;
    Check(yparobo_CountCommandersTargeting(&h, BACT_TGT_TYPE_UNIT, 50, goal) == 1, "a routed attack counts on its target");
    h._roboDockUser = 70;
    h._roboDockTargetType = BACT_TGT_TYPE_CELL;
    h._roboDockTargetPos = World::SectorIDToCenterPos3(Common::Point(2, 5));
    Check(yparobo_CountCommandersTargeting(&h, BACT_TGT_TYPE_CELL, 0, {2, 5}) == 1, "a squad in the dock counts on its future target");
    h._roboDockUser = 0;
    squad._status = BACT_STATUS_DEAD;
    Check(yparobo_CountCommandersTargeting(&h, BACT_TGT_TYPE_UNIT, 50, goal) == 0, "a dead squad leaves the target open");
}
}

int main()
{
    TestRules();
    TestDelays(true);
    TestDelays(false);
    TestEmergency(true);
    TestEmergency(false);
    TestRanking();
    TestTargets();
    std::printf("%d checks, %d failures\n", checks, failures);
    std::fflush(stdout);
    std::_Exit(failures != 0);
}
