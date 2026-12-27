// Workshop upgrades applied in game: player units only, once, and only with Plasma enabled.
#include "game/yw.h"
#include "game/ypabact.h"
#include "system/inivals.h"
#include "world/database_catalog.h"
#include "world/parsers.h"
#include <cmath>
#include <cstdio>
#undef main

using Workshop::Stat;

struct RuntimeWorld : NC_STACK_ypaworld
{
    using NC_STACK_ypaworld::yw_createRobos;
    int requestedHost = 0;

    void ypaworld_func136(ypaworld_arg136 *arg) override { arg->isect = false; }
    NC_STACK_ypabact *ypaworld_func146(ypaworld_arg146 *arg) override
    {
        requestedHost = arg->vehicle_id;
        return nullptr;
    }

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
    levels.Set(Stat::Defense, 3); levels.Set(Stat::Speed, 1);
    levels.Set(Stat::Attack, 2); levels.Set(Stat::Radar, 1);
    world._workshopVehicleLevels[4] = levels;

    System::IniConf::GamePlasmaCurrencyEnable.Value = false;
    world.ApplyWorkshopUpgrades(&unit);
    check(unit._energy_max == 1000 && unit._shield == 90 && !unit._workshopApplied, "Plasma off keeps vanilla values");

    System::IniConf::GamePlasmaCurrencyEnable.Value = true;
    world.ApplyWorkshopUpgrades(&unit);
    check(unit._energy_max == 1240 && unit._energy == 1240, "energy scales by level");
    check(unit._shield == 93, "shield increases by percentage points");
    check(std::fabs(unit._force - 108.f) < 1e-3f, "speed scales force");
    check(unit._radar == 3, "radar level adds one sector");
    check(std::fabs(unit._upgradeAttackSpeed - 1.16f) < 1e-5f && std::fabs(unit._upgradeAttack - 1.16f) < 1e-5f, "unit factors set");
    check(unit._workshopApplied, "unit is marked");
    check(unit.GetEffectiveShotTime(1160, false) == 1000, "shot interval is divided by the attack speed factor");
    check(unit.GetEffectiveOutgoingEnergy(100) == 116, "outgoing damage is scaled by the attack factor");
    check(unit.UpgradedInterval(1160) == 1000, "other intervals use the same factor");
    world.ApplyWorkshopUpgrades(&unit);
    check(unit._energy_max == 1240 && unit._shield == 93, "a second call changes nothing");
    world.ApplyWorkshopUpgrades(&enemy);
    check(enemy._energy_max == 1000 && enemy._shield == 90 && !enemy._workshopApplied && enemy._upgradeAttack == 1.f, "enemy unit stays intact");
    check(enemy.GetEffectiveShotTime(1150, false) == 1150, "enemy cadence is vanilla");

    // A Host gun keeps its own purchased levels and inherits the parent's remaining cap.
    host._bact_type=BACT_TYPES_ROBO; host._vehicleID=6;
    world._vhclProtos[6].Index=6;world._vhclProtos[6].model_id=BACT_TYPES_ROBO;
    world._vhclProtos[4].Index=4;world._vhclProtos[4].model_id=BACT_TYPES_GUN;
    World::TRoboGun mount;mount.robo_gun_type=4;world._vhclProtos[6].unit_guns.push_back(mount);
    world._workshopOwned.insert(6);
    check(world.WorkshopOwnsHostGun(4),"owned host grants access to mounted gun");
    world._workshopVehicleLevels[6].Set(Stat::Attack,2);
    reset(unit,1);world.ApplyWorkshopMountedUpgrades(&unit,host);
    check(std::fabs(unit._upgradeAttack-1.24f)<1e-5f,"host and individual gun levels combine up to three");
    world._workshopOwned.clear();world._workshopVehicleLevels.erase(6);
    // Max Deployable Units.
    check(world.GetVehicleProductionLimitRemaining(1, 5) == 5, "deploy level 0 keeps the authored limit");
    world._workshopVehicleLevels[5].Set(Stat::Deploy, 2);
    check(world.GetVehicleProductionLimitRemaining(1, 5) == 25, "deploy level 2 with base 5 gives 25");
    world._workshopVehicleLevels[5].Set(Stat::Deploy, 3);
    check(world.GetVehicleProductionLimitRemaining(1, 5) == -1 && !world.IsVehicleProductionLimitReached(1, 5), "deploy level 3 removes the limit");
    check(world.GetVehicleProductionLimitRemaining(3, 5) == -1, "AI production defaults to unlimited");
    ScriptParser::HandlersList limits{new World::Parsers::VhclProtoParser(&world)};
    check(ScriptParser::ParseStringList(
              {"modify_vehicle 5", "ai_max_active_at_once = 3", "end"}, limits, 0),
          "vehicle parser accepts the AI production limit");
    check(world.GetVehicleProductionLimitRemaining(3, 5) == 3 &&
          world.GetVehicleProductionLimitRemaining(1, 5) == -1, "AI limit is independent of Workshop");
    world._isNetGame = true;
    check(world.GetVehicleProductionLimitRemaining(3, 5) == -1, "network ignores the AI limit");
    world._isNetGame = false;
    System::IniConf::GamePlasmaCurrencyEnable.Value = false;
    check(world.GetVehicleProductionLimitRemaining(1, 5) == 5, "Plasma off ignores deploy upgrades");
    System::IniConf::GamePlasmaCurrencyEnable.Value = true;

    System::IniConf::GamePlasmaCurrencyEnable.Value = false;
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
    world._workshopBuildings.insert(2);
    world._workshopBuildingLevels[2].placements = 2;
    check(!world.IsBuildingPlacementLimitReached(1, 2), "base one plus two upgrades allows a third building");
    world.CountBuildingPlacement(1, 2);
    check(world.IsBuildingPlacementLimitReached(1, 2), "third placement reaches the upgraded limit");
    world._campaignProtos = std::make_unique<RuntimeWorld::MissionPrototypes>();
    host._owner = 3;
    reset(unit, 3);
    world.ApplyWorkshopUpgrades(&unit);
    check(unit._energy_max == 1000 && !unit._workshopApplied, "alternate faction ignores the personal Workshop");
    world.ApplyWorkshopMountedUpgrades(&unit,host);
    check(unit._energy_max == 1000 && !unit._workshopApplied, "alternate faction ignores the host gun levels too");
    check(world.GetVehicleProductionLimitRemaining(3, 5) == 5, "alternate faction uses the authored deploy limit");
    check(world.IsBuildingPlacementLimitReached(3, 2), "alternate faction keeps the authored placement limit");
    check(!world.IsPlasmaCurrencyEnabled(), "alternate faction does not earn Plasma");
    MapRobo mapHost{};
    mapHost.Owner = 3;
    mapHost.VhclID = 7;
    world._workshopHost = 6;
    world._workshopOwned = {4, 6};
    world._workshopBuildings = {2};
    world._vhclProtos[4].Index = 4;
    world._vhclProtos[4].model_id = BACT_TYPES_TANK;
    world._vhclProtos[6].Index = 6;
    world._vhclProtos[6].model_id = BACT_TYPES_ROBO;
    world._buildProtos[2].Index = 2;
    world._vhclProtos[4].disable_enable_bitmask = 1 << 1;
    world._buildProtos[2].EnableMask = 1 << 1;
    ScriptParser::HandlersList edfParsers{new World::Parsers::LevelEnableParser(&world)};
    check(ScriptParser::ParseStringList(
              {"begin_enable 3", "vehicle = 5", "building = 3", "end"}, edfParsers, 0),
          "EDF specifies the alternate faction roster");
    world.yw_createRobos({mapHost});
    check((world._vhclProtos[5].disable_enable_bitmask & (1 << 3)) &&
          (world._buildProtos[3].EnableMask & (1 << 3)), "the EDF roster remains available");
    check(world.requestedHost == 7, "alternate faction spawns the EDF host");
    check(world._vhclProtos[4].disable_enable_bitmask == (1 << 1) &&
          world._buildProtos[2].EnableMask == (1 << 1), "Workshop purchases do not expand the EDF roster");

    world._campaignProtos.reset();
    host._owner = 1;
    mapHost.Owner = 1;
    world.yw_createRobos({mapHost});
    check(world.requestedHost == 6, "campaign still uses the equipped host");
    check(world.IsPlasmaCurrencyEnabled(), "returning to the campaign enables Plasma again");
    world._isNetGame = true;
    check(!world.IsBuildingPlacementLimitReached(1, 2), "network games are never limited");
    world._isNetGame = false;
    System::IniConf::GamePlasmaCurrencyEnable.Reset();
    world._userRobo = nullptr;
    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
