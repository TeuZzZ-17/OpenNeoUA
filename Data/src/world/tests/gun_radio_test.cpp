// Probe: the player's guns with their own voice set report being hit, engaging
// and being destroyed; guns without one stay silent, as in the original game.
#include <bits/stdc++.h>
#define protected public
#define private public
#include "game/yw.h"
#include "game/ypagun.h"
#include "game/yparobo.h"
#undef protected
#undef private
#include <cstdio>
#undef main

namespace {
struct FlatWorld : NC_STACK_ypaworld {
    std::vector<int> radio;
    void ypaworld_func159(yw_arg159 *arg) override { radio.push_back(arg->MsgID); }
    void ypaworld_func136(ypaworld_arg136 *arg) override { arg->isect = false; }
};
int checks = 0, failures = 0;
void Check(bool value, const char *name) {
    ++checks;
    if (!value) { ++failures; std::printf("FAIL %s\n", name); }
}
NC_STACK_ypagun *AddGun(FlatWorld &world, NC_STACK_yparobo *host, int vehicle) {
    NC_STACK_ypagun *gun = new NC_STACK_ypagun;
    gun->_world = &world;
    gun->_bact_type = BACT_TYPES_GUN;
    gun->_gunType = NC_STACK_ypagun::GUN_TYPE_DUMMY;
    gun->_vehicleID = vehicle;
    gun->_owner = 3;
    gun->_host_station = host;
    gun->_parent = host;
    gun->_status = BACT_STATUS_NORMAL;
    gun->_energy = gun->_energy_max = 10000;
    gun->_position = vec3d(0, -10, 0);
    gun->_rotation = mat3x3::Ident();
    return gun;
}
void Hit(NC_STACK_ypagun *gun, NC_STACK_ypabact *attacker) {
    bact_arg84 hit{};
    hit.energy = -100;
    hit.unit = attacker;
    gun->ModifyEnergy(&hit);
}
}

int main() {
    // Units and world are left to the process: the list nodes outlive neither.
    FlatWorld &world = *new FlatWorld;
    world._vhclProtos.resize(4);
    world._vhclProtos[1].speech_voicepack = "Data/Sounds/Speech/Voicesets/taer-gun";

    NC_STACK_yparobo *host = new NC_STACK_yparobo;
    host->_world = &world;
    host->_bact_type = BACT_TYPES_ROBO;
    host->_owner = 3;
    host->_clock = 100000;
    world.setYW_userHostStation(host);

    NC_STACK_ypagun *voiced = AddGun(world, host, 1);
    NC_STACK_ypagun *silent = AddGun(world, host, 2);

    NC_STACK_ypagun *attacker = AddGun(world, host, 2);
    attacker->_owner = 6;
    attacker->_host_station = nullptr;
    attacker->_parent = nullptr;
    attacker->_position = vec3d(0, -10, 500);

    Hit(silent, attacker);
    Check(world.radio.empty(), "a gun without voice set says nothing when hit");

    Hit(voiced, attacker);
    Hit(voiced, attacker);
    Check(world.radio == std::vector<int>{18}, "a voiced gun calls for support once when hit repeatedly");

    world.radio.clear();
    bact_arg75 fight{};
    fight.target.pbact = attacker;
    silent->FightWithBact(&fight);
    Check(world.radio.empty(), "a gun without voice set engages silently");
    voiced->FightWithBact(&fight);
    voiced->FightWithBact(&fight);
    Check(world.radio == std::vector<int>{19}, "a voiced gun reports the engagement once");

    world.radio.clear();
    robo_arg134 lost{};
    lost.field_4 = 8;
    lost.unit = silent;
    host->placeMessage(&lost);
    Check(world.radio.empty(), "a gun without voice set keeps the original loss filter");
    lost.unit = voiced;
    host->placeMessage(&lost);
    Check(world.radio == std::vector<int>{8}, "a voiced gun may report its loss");

    // The cooldown table outlives a level, while unit clocks restart from zero.
    host->_clock = 2000;
    world.radio.clear();
    voiced->FightWithBact(&fight);
    Check(world.radio == std::vector<int>{19}, "a voiced gun reports the engagement again in a new level");
    world.radio.clear();
    robo_arg134 sighting{};
    sighting.field_4 = 19;
    sighting.unit = attacker;
    host->placeMessage(&sighting);
    Check(world.radio == std::vector<int>{19}, "an enemy sighting keeps its original lack of cooldown");
    world.radio.clear();
    Hit(voiced, attacker);
    Check(world.radio == std::vector<int>{18}, "a voiced gun calls for support again in a new level");

    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    std::fflush(stdout);
    std::_Exit(failures ? 1 : 0);
}
