// Mobile generators: who powers whom, and the per-frame candidate list when units die.
#include "game/yw.h"
#include "game/ypabact.h"
#include <cstdio>
#include <memory>
#undef main

struct PowerWorld : NC_STACK_ypaworld
{
    PowerWorld()
    {
        _vhclProtos.resize(8);
        _vhclProtos[5].power = 100;
        _vhclProtos[5].power_radius_xyz = vec3d(500.0, 500.0, 500.0);
        _vhclProtos[5].power_falloff = false;
    }
    void NextFrame() { _timeStamp += 16; }
};

struct PowerUnit : NC_STACK_ypabact
{
    void Bind(NC_STACK_ypaworld &world) { _world = &world; }
};

int main()
{
    PowerWorld world;
    int checks = 0, failures = 0;
    auto check = [&](bool ok, const char *label) {
        ++checks;
        if (!ok) { ++failures; std::printf("FAIL %s\n", label); }
    };
    auto setup = [&](PowerUnit &unit, int owner, int vehicle, double x) {
        unit.Bind(world);
        unit._owner = owner;
        unit._vehicleID = vehicle;
        unit._status = BACT_STATUS_NORMAL;
        unit._position = vec3d(x, 0.0, 0.0);
        unit._rotation = mat3x3::Ident();
    };
    PowerUnit commander, target;
    auto generator = std::make_unique<PowerUnit>();
    setup(commander, 1, 1, 0.0);
    setup(target, 1, 1, 100.0);
    setup(*generator, 1, 5, 0.0);
    commander._kidRef = world._unitsList.push_back(&commander);
    generator->_kidRef = commander._kidList.push_back(generator.get());

    check(world.FindMobilePowerInfluenceForUnit(&target).AlliedPower == 100, "a generator in a squad powers an ally");
    check(world.FindMobilePowerInfluenceForUnit(generator.get()).AlliedPower == 0, "a generator never powers itself");
    generator->_owner = 2;
    check(world.FindMobilePowerInfluenceForUnit(&target).EnemyPower == 100, "a captured generator drains in the same frame");
    generator->_owner = 1;
    generator->_position.x = 5000.0;
    check(world.FindMobilePowerInfluenceForUnit(&target).AlliedPower == 0, "out of range in the same frame");
    generator->_position.x = 0.0;
    generator->_status = BACT_STATUS_DEAD;
    check(world.FindMobilePowerInfluenceForUnit(&target).AlliedPower == 0, "a dead generator stops in the same frame");
    generator->_status = BACT_STATUS_NORMAL;

    check(world._mobileGenerators.size() == 1, "only the generator is a candidate");
    generator->_kidRef.Detach();
    generator->Deinit();
    check(world._mobileGenerators.empty(), "destroying a unit removes it from the running frame");
    generator.reset();
    check(world.FindMobilePowerInfluenceForUnit(&target).AlliedPower == 0, "no power after destruction");

    PowerUnit late;
    setup(late, 1, 5, 0.0);
    late._kidRef = world._unitsList.push_back(&late);
    world.NextFrame();
    check(world.FindMobilePowerInfluenceForUnit(&target).AlliedPower == 100, "a new generator counts from the next frame");
    late._kidRef.Detach();
    commander._kidRef.Detach();
    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
