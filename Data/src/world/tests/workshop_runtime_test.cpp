// Workshop upgrades applied in game: player units only, once, and only with Plasma enabled.
#include "game/yw.h"
#include "game/ypabact.h"
#include "system/inivals.h"
#include "world/database_catalog.h"
#include <cmath>
#include <cstdio>
#undef main

using Workshop::Stat;

struct RuntimeWorld : NC_STACK_ypaworld
{
    RuntimeWorld()
    {
        _vhclProtos.resize(8);
        _buildProtos.resize(4);
        _vhclProtos[5].max_active_at_once = 5;
        _buildProtos[2].max_placements = 2;
        _buildProtos[3].max_placements = 0;
    }
};

int main()
{
    int checks = 0, failures = 0;
    auto check = [&](bool ok, const char *label) {
        ++checks;
        if (!ok) { ++failures; std::printf("FAIL %s\n", label); }
    };
    RuntimeWorld world;
    NC_STACK_ypabact host, unit, enemy;
    world._userRobo = &host;
    host._owner = 1;
    auto reset = [&](NC_STACK_ypabact &u, int owner) {
        u._owner = owner; u._vehicleID = 4; u._energy = u._energy_max = 1000; u._shield = 90; u._force = 100.f; u._radar = 2;
        u._workshopApplied = false; u._upgradeAttack = u._upgradeAttackSpeed = 1.f;
    };
    reset(unit, 1); reset(enemy, 3);
    Workshop::VehicleLevels levels;
    levels.Set(Stat::Energy, 2); levels.Set(Stat::Defense, 3); levels.Set(Stat::Speed, 1);
    levels.Set(Stat::AttackSpeed, 3); levels.Set(Stat::Attack, 2); levels.Set(Stat::Radar, 1);
    world._workshopVehicleLevels[4] = levels;

    System::IniConf::GamePlasmaCurrencyEnable.Value = false;
    world.ApplyWorkshopUpgrades(&unit);
    check(unit._energy_max == 1000 && unit._shield == 90 && !unit._workshopApplied, "Plasma off keeps vanilla values");

    System::IniConf::GamePlasmaCurrencyEnable.Value = true;
    world.ApplyWorkshopUpgrades(&unit);
    check(unit._energy_max == 1100 && unit._energy == 1100, "energy scales by level");
    check(unit._shield == 99, "shield is capped at 99");
    check(std::fabs(unit._force - 105.f) < 1e-3f, "speed scales force");
    check(unit._radar == 3, "radar level adds one sector");
    check(std::fabs(unit._upgradeAttackSpeed - 1.15f) < 1e-5f && std::fabs(unit._upgradeAttack - 1.10f) < 1e-5f, "unit factors set");
    check(unit._workshopApplied, "unit is marked");
    check(unit.GetEffectiveShotTime(1150, false) == 1000, "shot interval is divided by the attack speed factor");
    check(unit.GetEffectiveOutgoingEnergy(100) == 110, "outgoing damage is scaled by the attack factor");
    check(unit.UpgradedInterval(1150) == 1000, "other intervals use the same factor");
    world.ApplyWorkshopUpgrades(&unit);
    check(unit._energy_max == 1100 && unit._shield == 99, "a second call changes nothing");
    world.ApplyWorkshopUpgrades(&enemy);
    check(enemy._energy_max == 1000 && enemy._shield == 90 && !enemy._workshopApplied && enemy._upgradeAttack == 1.f, "enemy unit stays intact");
    check(enemy.GetEffectiveShotTime(1150, false) == 1150, "enemy cadence is vanilla");

    // Max Deployable Units.
    check(world.GetVehicleProductionLimitRemaining(1, 5) == 5, "deploy level 0 keeps the authored limit");
    world._workshopVehicleLevels[5].Set(Stat::Deploy, 2);
    check(world.GetVehicleProductionLimitRemaining(1, 5) == 25, "deploy level 2 with base 5 gives 25");
    world._workshopVehicleLevels[5].Set(Stat::Deploy, 9);
    check(world.GetVehicleProductionLimitRemaining(1, 5) == -1 && !world.IsVehicleProductionLimitReached(1, 5), "deploy level 9 removes the limit");
    check(world.GetVehicleProductionLimitRemaining(3, 5) == -1, "AI production stays unrestricted");
    System::IniConf::GamePlasmaCurrencyEnable.Value = false;
    check(world.GetVehicleProductionLimitRemaining(1, 5) == 5, "Plasma off ignores deploy upgrades");
    System::IniConf::GamePlasmaCurrencyEnable.Value = true;

    // Production Cost.
    world._workshopVehicleLevels[5].Set(Stat::Production, 3);
    check(world.PlayerProductionCost(World::Database::Vehicle, 5, 1000) == 850, "production level 3 costs 15% less");
    check(world.PlayerProductionCost(World::Database::Vehicle, 6, 1000) == 1000, "no level keeps the cost");
    world._workshopBuildingLevels[2].production = 1;
    check(world.PlayerProductionCost(World::Database::Building, 2, 1000) == 950, "building production level");
    System::IniConf::GamePlasmaCurrencyEnable.Value = false;
    check(world.PlayerProductionCost(World::Database::Vehicle, 5, 1000) == 1000, "Plasma off keeps the cost");
    // Max Placements: counted per mission, destroyed buildings still count.
    check(!world.IsBuildingPlacementLimitReached(1, 2), "no placement yet");
    world.CountBuildingPlacement(1, 2); world.CountBuildingPlacement(1, 2);
    check(world.IsBuildingPlacementLimitReached(1, 2), "two placements reach max_placements = 2 (Plasma off)");
    check(!world.IsBuildingPlacementLimitReached(3, 2), "enemy is never limited");
    world.CountBuildingPlacement(3, 2);
    check(world._buildingPlacements[2] == 2, "enemy placements are not counted");
    for (int i = 0; i < 5; ++i) world.CountBuildingPlacement(1, 3);
    check(!world.IsBuildingPlacementLimitReached(1, 3), "absent max_placements never limits");
    System::IniConf::GamePlasmaCurrencyEnable.Value = true;
    world._workshopBuildingLevels[2].placements = 1;
    check(!world.IsBuildingPlacementLimitReached(1, 2), "placements level 1 allows a third building");
    world.CountBuildingPlacement(1, 2);
    check(world.IsBuildingPlacementLimitReached(1, 2), "third placement reaches the upgraded limit");
    world._isNetGame = true;
    check(!world.IsBuildingPlacementLimitReached(1, 2), "network games are never limited");
    world._isNetGame = false;
    System::IniConf::GamePlasmaCurrencyEnable.Reset();
    world._userRobo = nullptr;
    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
