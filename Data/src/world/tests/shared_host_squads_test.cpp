// Link with the production game objects using run_runtime_probe.py.
#include "game/yw.h"
#include "game/yparobo.h"
#include "system/inivals.h"
#include <algorithm>
#include <cstdio>
#undef main

namespace {
struct TestWorld : NC_STACK_ypaworld {
    void ypaworld_func159(yw_arg159 *) override {}
};

struct TestHost : NC_STACK_yparobo {
    using NC_STACK_yparobo::AllocForce;
    using NC_STACK_yparobo::checkCommander;
    void Bind(NC_STACK_ypaworld &world, int owner)
    {
        _world = &world;
        _owner = owner;
        _bact_type = BACT_TYPES_ROBO;
        _status = BACT_STATUS_NORMAL;
        _status_flg = 0;
        _energy = _energy_max = 100;
    }
};

struct TestUnit : NC_STACK_ypabact {
    void Bind(NC_STACK_ypaworld &world, TestHost &host, int id)
    {
        _world = &world;
        _owner = host._owner;
        _host_station = &host;
        _bact_type = BACT_TYPES_TANK;
        _status = BACT_STATUS_NORMAL;
        _status_flg = 0;
        _commandID = id;
        _energy = _energy_max = 100;
        host.AddSubject(this);
    }
};
}

int main()
{
    TestWorld world;
    TestHost first, allied, enemy;
    TestUnit existing, produced, foreign;
    first.Bind(world, 1);
    allied.Bind(world, 1);
    enemy.Bind(world, 2);
    existing.Bind(world, first, 101);
    produced.Bind(world, allied, 102);
    foreign.Bind(world, enemy, 103);
    world.ypaworld_func134(&first);
    world.ypaworld_func134(&allied);
    world.ypaworld_func134(&enemy);
    world.setYW_userHostStation(&first);
    first._roboState |= NC_STACK_yparobo::ROBOSTATE_PLAYERROBO;

    int failures = 0;
    const auto check = [&](bool ok, const char *description) {
        std::printf("%s %s\n", ok ? "PASS" : "FAIL", description);
        failures += !ok;
    };
    world.sub_4C40AC();
    check(world._cmdrsRemap.size() == 2 &&
          std::find(world._cmdrsRemap.begin(), world._cmdrsRemap.end(), &produced) != world._cmdrsRemap.end(),
          "both allied squads are listed, the enemy squad is excluded");

    existing.AddSubject(&produced);
    check(produced._host_station == &first && produced._parent == &existing,
          "cross-host regrouping updates both references");

    cellArea target;
    target.owner = 2;
    existing._primTtype = BACT_TGT_TYPE_CELL;
    existing._primT.pcell = &target;
    existing._status_flg |= BACT_STFLAG_PLAYER_ORDER;
    world.setYW_userHostStation(&allied);
    allied._roboState |= NC_STACK_yparobo::ROBOSTATE_PLAYERROBO;
    check(!first.IsPlayerRobo() && allied.IsPlayerRobo(), "the previous host resumes AI mode");
    first.checkCommander();
    check(existing.HasActivePlayerOrder() && existing._primT.pcell == &target &&
          !(existing._status_flg & BACT_STFLAG_ESCAPE),
          "the former host cannot replace a player order");

    world.setYW_userHostStation(&first);
    first._roboState |= NC_STACK_yparobo::ROBOSTATE_PLAYERROBO;
    world.setYW_userVehicle(&existing);
    first.Die();
    check(existing._parent == &allied && existing._host_station == &allied &&
          produced._parent == &existing && produced._host_station == &allied &&
          !existing.IsDestroyed() && !produced.IsDestroyed() && existing.HasActivePlayerOrder(),
          "host death transfers the whole surviving squad and its order");
    check(world._userRobo == &allied && world._userUnit == &existing && allied.IsPlayerRobo(),
          "losing the active host moves command to its ally without leaving the controlled vehicle");
    existing._status = BACT_STATUS_IDLE;
    existing._position = existing._primTpos;
    target.owner = 1;
    check(!existing.HasActivePlayerOrder(), "a completed order lets AI reuse the idle squad");
    TestHost replacement;
    replacement.Bind(world, 1);
    world.ypaworld_func134(&replacement);
    auto &protos = world.GetVhclProtos();
    protos.resize(2);
    protos[1].weapon = -1;
    protos[1].job_reconnoitre = 5;
    existing._vehicleID = 1;
    replacement._roboState |= NC_STACK_yparobo::ROBOSTATE_DOCKINUSE;
    System::IniConf::GameNewAI.Value = false;
    robo_loct1 wish{};
    wish.job = 5;
    wish.energ = 100;
    wish.aggr = 50;
    wish.tgType = BACT_TGT_TYPE_UNIT;
    wish.tgt_bact = &foreign;
    wish.tgt_pos = foreign._position;
    check(replacement.AllocForce(&wish) == &existing &&
          existing._host_station == &replacement && existing._primT.pbact == &foreign,
          "allied AI dispatches a squad from the player host once its order is complete");
    world._isNetGame = true;
    check(!world.CanShareHostUnits(&first, &allied), "the network ownership model stays separate");
    std::fflush(stdout);
    return failures != 0;
}
