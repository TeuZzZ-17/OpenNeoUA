// Probe: only guns physically mounted on a unit or Host Station can be "buried" and refused.
#include "game/yw.h"
#include "game/yparobo.h"
#include "game/yw_game_ui_internal.h"
#include <cstdio>
#define protected public
#include "game/ypagun.h"
#undef protected
#undef main

namespace {
// Flat ground at y = 0 (y grows downwards).
struct FlatWorld : NC_STACK_ypaworld {
    void ypaworld_func136(ypaworld_arg136 *arg) override {
        arg->isect = false;
        const double t = -arg->stPos.y / arg->vect.y;
        if (t < 0 || t > 1) return;
        arg->isect = true;
        arg->isectPos = arg->stPos + arg->vect * t;
    }
};
int checks = 0, failures = 0;
void Check(bool value, const char *name) {
    ++checks;
    if (!value) { ++failures; std::printf("FAIL %s\n", name); }
}
void Place(NC_STACK_ypagun &gun, double height) {
    gun._bact_type = BACT_TYPES_GUN;
    gun._rotation = mat3x3::Ident();
    gun._position = gun._old_pos = vec3d(100, -height, -100);
    gun._overeof = 30;
    gun._radius = 1;
}
}

int main() {
    FlatWorld world;
    NC_STACK_yparobo station;

    // Sector-building and level guns belong to a Host Station but stand on their own.
    NC_STACK_ypagun ground;
    Place(ground, 5);
    ground._host_station = &station;
    Check(!ypaworld_IsAttachedGunUnderTerrain(&world, &ground),
          "a building gun resting on the ground stays enterable");

    NC_STACK_ypagun stationGun;
    Place(stationGun, -50);
    stationGun._host_station = &station;
    stationGun._gunFlags |= NC_STACK_ypagun::GUN_FLAGS_ROBO;
    Check(ypaworld_IsAttachedGunUnderTerrain(&world, &stationGun),
          "a buried Host Station gun is refused");
    Place(stationGun, 300);
    Check(!ypaworld_IsAttachedGunUnderTerrain(&world, &stationGun),
          "a Host Station gun above the ground is enterable");

    NC_STACK_ypagun unitGun;
    Place(unitGun, 5);
    unitGun._isUnitGunChild = true;
    Check(ypaworld_IsAttachedGunUnderTerrain(&world, &unitGun),
          "a unit-mounted gun touching the terrain is refused");

    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
