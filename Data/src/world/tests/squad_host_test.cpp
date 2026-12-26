// Probe: level squads of the player's faction join the player's Host Station,
// even when the level has a second Host Station of the same owner.
#include <bits/stdc++.h>
#define protected public
#define private public
#include "game/yw.h"
#include "game/yparobo.h"
#undef protected
#undef private
#include "world/collision_shape.h"
#include <cstdio>
#undef main

namespace {
struct FlatWorld : NC_STACK_ypaworld {
    void ypaworld_func136(ypaworld_arg136 *arg) override {
        arg->isect = false;
        const double t = -arg->stPos.y / arg->vect.y;
        if (t < 0 || t > 1) return;
        arg->isect = true;
        arg->isectPos = arg->stPos + arg->vect * t;
    }
};
struct FakeHost : NC_STACK_yparobo {
    int squads = 0;
    bool MakeSquad(const std::vector<int> &, vec3d, bool) override { ++squads; return true; }
};
int checks = 0, failures = 0;
void Check(bool value, const char *name) {
    ++checks;
    if (!value) { ++failures; std::printf("FAIL %s\n", name); }
}
FakeHost *AddHost(NC_STACK_ypaworld &world, int owner) {
    FakeHost *host = new FakeHost;
    host->_bact_type = BACT_TYPES_ROBO;
    host->_owner = owner;
    world.ypaworld_func134(host);
    return host;
}
MapSquad Squad(int owner) {
    MapSquad squad{};
    squad.Owner = owner;
    squad.VhclID = 1;
    squad.Count = 1;
    squad.X = 100;
    squad.Z = -100;
    return squad;
}
}

int main() {
    // Units and world are left to the process: the list nodes outlive neither.
    FlatWorld &world = *new FlatWorld;

    // Play As: the player's Host Station is created first, an AI one of the
    // same faction later in the level.
    FakeHost *player = AddHost(world, 3);
    FakeHost *ally = AddHost(world, 3);
    // A second faction with two Host Stations, none of them the player's.
    FakeHost *enemyFirst = AddHost(world, 6);
    FakeHost *enemyLast = AddHost(world, 6);
    world.setYW_userHostStation(player);

    world.yw_InitSquads({Squad(3)});
    Check(player->squads == 1, "the player's Host Station receives its faction's level squad");
    Check(ally->squads == 0, "the other Host Station of the same faction receives nothing");

    world.yw_InitSquads({Squad(6)});
    Check(enemyLast->squads == 1 && enemyFirst->squads == 0,
          "AI factions keep the previous assignment");

    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    std::fflush(stdout);
    std::_Exit(failures ? 1 : 0);
}
