#include "game/yw.h"
#include "game/yw_game_ui_internal.h"
#include "game/database_session.h"
#include "world/database_catalog.h"
#include "world/workshop_benchmark.h"
#include "../parsers.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <functional>

#undef main
namespace {
int checks = 0, failures = 0;
void Check(bool ok, const char *label) { ++checks; if (!ok) { ++failures; std::printf("FAIL %s\n", label); } }
struct WorldProbe : NC_STACK_ypaworld {
    WorldProbe() { _vhclProtos.resize(8); _weaponProtos.resize(8); _buildProtos.resize(8); _roboProtos.resize(1); }
};
bool Parse(WorldProbe &world, Engine::StringList lines, int category) {
    ScriptParser::HandlersList handlers;
    if (category == World::Database::Vehicle) handlers += new World::Parsers::VhclProtoParser(&world);
    else if (category == World::Database::Building) handlers += new World::Parsers::BuildProtoParser(&world);
    else handlers += new World::Parsers::WeaponProtoParser(&world);
    return ScriptParser::ParseStringList(lines, handlers, 0);
}
const World::Database::Rating *FindRating(const World::Database::Card &c, World::Database::Metric m) {
    const auto it = std::find_if(c.ratings.begin(), c.ratings.end(), [m](const auto &r) { return r.kind == m; });
    return it == c.ratings.end() ? nullptr : &*it;
}
void TestAuthoredParserFields() {
    WorldProbe w;
    Check(Parse(w, {"new_vehicle 1", "model = tank", "vehicle_description = Heavy probe", "purchase_cost = 12345", "shield = 16", "energy = 900", "radar = 4", "type_icon = A", "end"}, World::Database::Vehicle), "vehicle metadata parses");
    const auto &v = w._vhclProtos[1];
    Check(v.script_class == "tank" && v.description == "Heavy probe", "vehicle class and description persist");
    Check(v.purchase_cost == 12345 && v.shield_defined && v.energy_defined && v.radar_defined && v.type_icon_defined, "vehicle authored flags persist");
    Check(w._vhclProtos[1].map_direction, "map_direction defaults to yes");
    Check(Parse(w, {"new_vehicle 5", "model = tank", "map_direction = no", "end"}, World::Database::Vehicle) && !w._vhclProtos[5].map_direction, "map_direction = no parses");
    Check(Parse(w, {"new_building 2", "model = building", "building_description = Relay", "energy = 77", "type_icon = B", "end"}, World::Database::Building), "building metadata parses");
    Check(w._buildProtos[2].script_class == "building" && w._buildProtos[2].description == "Relay" && w._buildProtos[2].energy_defined, "building metadata persists");
    Check(!w._vhclProtos[1].upgrade_cost_defined && w._vhclProtos[1].upgrade_cost == -1 && w._buildProtos[2].max_placements == 0, "upgrade fields default to formula and no limit");
    Check(Parse(w, {"modify_vehicle 1", "upgrade_cost = 250", "end"}, 0) && w._vhclProtos[1].upgrade_cost == 250 && w._vhclProtos[1].upgrade_cost_defined, "vehicle upgrade_cost parses");
    Check(Parse(w, {"modify_vehicle 1", "upgrade_cost = -4", "end"}, 0) && !w._vhclProtos[1].upgrade_cost_defined, "negative upgrade_cost falls back to the formula");
    Check(Parse(w, {"modify_vehicle 1", "upgrade_cost = 0", "end"}, 0) && w._vhclProtos[1].upgrade_cost == 0 && w._vhclProtos[1].upgrade_cost_defined, "zero upgrade_cost is free");
    Check(Parse(w, {"new_building 2", "model = building", "upgrade_cost = 250", "max_placements = 3", "end"}, World::Database::Building) &&
          w._buildProtos[2].upgrade_cost == 250 && w._buildProtos[2].upgrade_cost_defined && w._buildProtos[2].max_placements == 3, "building upgrade fields parse");
    Check(Parse(w, {"new_building 2", "model = building", "upgrade_cost = bad", "max_placements = -2", "end"}, World::Database::Building) &&
          !w._buildProtos[2].upgrade_cost_defined && w._buildProtos[2].max_placements == 0, "invalid building upgrade fields fall back");
}



void TestLifeTimeNtRange() {
    WorldProbe w;
    Check(Parse(w, {"new_weapon 1", "model = missile", "life_time = 3000~4000", "life_time_nt = 2200~1000", "end",
                    "new_weapon 2", "model = missile", "life_time_nt = 2200", "end",
                    "new_weapon 3", "model = missile", "life_time_nt = 100~200~300", "end",
                    "new_weapon 4", "model = missile", "end"}, World::Database::Weapon), "weapon life_time_nt forms parse");
    const auto &ranged = w._weaponProtos[1];
    Check(ranged.life_time_nt_min == 1000 && ranged.life_time_nt_max == 2200, "life_time_nt range is stored, reversed endpoints included");
    bool varies = false;
    for (int i = 0; i < 200; ++i) {
        const int roll = ranged.RollLifeTimeNt();
        Check(roll >= 1000 && roll <= 2200, "life_time_nt roll stays inside the range");
        varies = varies || roll != ranged.RollLifeTimeNt();
    }
    Check(varies, "life_time_nt rolls differ between projectiles");
    Check(w._weaponProtos[2].RollLifeTimeNt() == 2200, "single life_time_nt value stays fixed");
    Check(w._weaponProtos[3].RollLifeTimeNt() == 0, "malformed life_time_nt range disables the override");
    Check(w._weaponProtos[4].RollLifeTimeNt() == 0, "missing life_time_nt keeps the vanilla behavior");
    WorldProbe g;
    Check(Parse(g, {"new_weapon 1", "model = missile", "homing_time = 450", "end"}, World::Database::Weapon), "homing_time weapon parses");
    Check(g._weaponProtos[1].homing_time == 450 && g._weaponProtos[1].homing_time_explicit, "homing_time is stored");
    Check(Parse(g, {"new_weapon 2", "model = anti_air_missile", "homing_time = 0", "homing_force = 0", "end"}, World::Database::Weapon), "anti_air_missile with homing_time = 0 parses");
    Check(g._weaponProtos[2].IsAntiAirMissile() && g._weaponProtos[2].HasDisabledHoming(), "anti_air_missile homing_time = 0 disables homing");
    Check(Parse(g, {"new_weapon 1", "model = missile", "homing_force = 4", "end"}, World::Database::Weapon), "homing_force weapon parses");
    Check(g._weaponProtos[1].homing_force == 4.0f, "homing_force is stored");
    Check(Parse(g, {"new_weapon 1", "model = missile", "homing_force = -3", "end"}, World::Database::Weapon) && g._weaponProtos[1].homing_force == 0.0f, "negative homing_force is disabled");
    Check(Parse(g, {"new_weapon 1", "model = missile", "homing_force = 999", "end"}, World::Database::Weapon) && g._weaponProtos[1].homing_force == 10.0f, "homing_force is clamped to 10");
    WorldProbe old;
    Check(!Parse(old, {"new_weapon 1", "model = missile", "guide_time = 450", "end"}, World::Database::Weapon), "old guide_time key is no longer accepted");
}
void TestDisplayEnergy() {
    World::TWeapProto weapon;
    weapon.energy = 100; weapon.blast_energy = 300; weapon.blast_radius = 400;
    Check(weapon.GetDisplayEnergy() == 300, "higher blast_energy is shown");
    weapon.blast_energy = 50;
    Check(weapon.GetDisplayEnergy() == 100, "higher energy is shown");
    weapon.blast_energy = 300; weapon.blast_radius = 0;
    Check(weapon.GetDisplayEnergy() == 100, "blast without radius is not shown");
    weapon.blast_radius = 400; weapon.blast_energy = 0;
    Check(weapon.GetDisplayEnergy() == 100, "missing blast_energy keeps energy");
    weapon.blast_energy = 300; weapon.blast_radius = std::nanf("");
    Check(weapon.GetDisplayEnergy() == 100, "invalid blast_radius is not shown");
    weapon.energy_all = 2.0f;
    Check(weapon.GetDisplayEnergy() == 200, "shown damage includes energy_all");
}
// Duel mechanics that would otherwise change the score silently.

void TestEnergyPerSecond() {
    WorldProbe w;
    Check(Parse(w, {"new_weapon 1", "model = laser", "energy = 100",
                    "energy_per_second = 5000",
                    "ai_fire_trigger_cone_forward_xyz = 90|90|1200", "end"},
                World::Database::Weapon),
          "energy_per_second weapon parses");
    auto &rate = w._weaponProtos[1];
    Check(yw_BuildInfoWeaponDamageText(nullptr, nullptr, &rate, 5000) == "50/s",
          "HUD shows energy_per_second in game scale with /s");
    Check(Parse(w, {"new_weapon 2", "model = laser", "energy = 100",
                    "energy_per_second = 50",
                    "ai_fire_trigger_cone_forward_xyz = 90|90|1200", "end"},
                World::Database::Weapon),
          "fractional HUD energy_per_second parses");
    Check(yw_BuildInfoWeaponDamageText(nullptr, nullptr, &w._weaponProtos[2], 50) == "0.5/s",
          "HUD keeps fractional energy_per_second values");

    w._vhclProtos[1].Index = 1;
    w._vhclProtos[1].name = "Rate probe";
    w._vhclProtos[1].weapon = 3;
    w._vhclProtos[1].energy = 20000;
    w._vhclProtos[1].shield = 50;
    Check(Parse(w, {"new_weapon 3", "model = laser", "energy = 100",
                    "energy_per_second = 2000", "laser_energy_tick_time = 1000",
                    "ai_fire_trigger_cone_forward_xyz = 90|90|1200", "end"},
                World::Database::Weapon),
          "energy_per_second laser benchmark fixture parses");
    const Workshop::VehicleLevels vehicleLevels;
    const Workshop::BuildingLevels buildingLevels;
    Check(MeasureOffense(w, World::Database::Vehicle, 1, vehicleLevels, buildingLevels) == 2000.0,
          "Workshop laser DPS uses energy_per_second instead of tick energy");
    Check(Parse(w, {"new_weapon 4", "model = laser", "energy = 100",
                    "laser_energy_tick_time = 1000", "laser_energy_increment_rate = 10",
                    "ai_fire_trigger_cone_forward_xyz = 90|90|1200", "end"},
                World::Database::Weapon),
          "legacy laser HUD fixture parses");
    Check(yw_BuildInfoWeaponDamageText(nullptr, nullptr, &w._weaponProtos[4], 100) == "1 +",
          "laser without energy_per_second keeps the legacy + HUD");
    Check(Parse(w, {"new_weapon 5", "model = laser", "energy = 100",
                    "energy_per_second = 2000", "laser_energy_tick_time = 500",
                    "laser_energy_increment_rate = 1000", "laser_max_energy = 4000",
                    "ai_fire_trigger_cone_forward_xyz = 90|90|1200", "end"},
                World::Database::Weapon),
          "ramping energy_per_second laser fixture parses");
    const auto rampTick = w._weaponProtos[5].GetLaserTickEnergy();
    Check(rampTick.base == 1000.0 && rampTick.increment == 250.0 && rampTick.cap == 2000.0,
          "Database and Workshop read the per-second laser ramp as tick energy");
    Check(yw_BuildInfoWeaponDamageText(nullptr, nullptr, &w._weaponProtos[5], 5000) == "50/s +",
          "HUD marks a ramping energy_per_second laser");
}

void TestEnergyPerSecondCatalog() {
    using namespace World::Database;
    WorldProbe laserWorld;
    auto &lv = laserWorld._vhclProtos[1];
    lv.Index = 1; lv.name = "Rate laser"; lv.energy = 20000; lv.shield = 50; lv.weapon = 1;
    auto &lw = laserWorld._weaponProtos[1];
    lw._weaponFlags = World::TWeapProto::WEAPON_FLAGS_LASER;
    lw.energy = 0; lw.energy_per_second = 2000; lw.laser_energy_tick_time = 1000;
    lw.energy_heli = lw.energy_tank = lw.energy_flyer = lw.energy_robo = 1;
    Catalog laserCatalog;
    laserCatalog.Build(laserWorld);
    // The rating points into the description, which has to outlive it.
    const auto laserInfo = laserCatalog.Describe(laserWorld, Vehicle, 1);
    const auto *laserAttack = FindRating(laserInfo, Metric::Attack);
    Check(laserAttack && laserAttack->precise > 0,
          "static catalog laser offense uses energy_per_second when energy is zero");

    WorldProbe dotWorld;
    auto &dv = dotWorld._vhclProtos[1];
    dv.Index = 1; dv.name = "Rate debuff"; dv.energy = 20000; dv.shield = 50; dv.weapon = 1;
    auto &dw = dotWorld._weaponProtos[1];
    dw._weaponFlags = World::TWeapProto::WEAPON_FLAGS_MISSILE;
    dw.energy = 5000; dw.shot_time = 1000;
    dw.energy_heli = dw.energy_tank = dw.energy_flyer = dw.energy_robo = 1;
    dw.debuff.valid = true; dw.debuff.profile_id = 40;
    dw.debuff.duration = 5000; dw.debuff.tick_time = 1000;
    Catalog baseDotCatalog;
    baseDotCatalog.Build(dotWorld);
    const double baseAttack = FindRating(baseDotCatalog.Describe(dotWorld, Vehicle, 1), Metric::Attack)->precise;
    dw.debuff.energy_per_second.defined = true;
    dw.debuff.energy_per_second.value = 1000.0f;
    Catalog rateDotCatalog;
    rateDotCatalog.Build(dotWorld);
    const double rateAttack = FindRating(rateDotCatalog.Describe(dotWorld, Vehicle, 1), Metric::Attack)->precise;
    Check(rateAttack > baseAttack,
          "static catalog debuff damage uses energy_per_second instead of tick energy");
}

void TestClusterDisplayEnergy() {
    WorldProbe w;
    auto &vehicle = w._vhclProtos[1];
    vehicle.Index = 1; vehicle.type_icon = 'A'; vehicle.type_icon_defined = true; vehicle.weapon = 1; vehicle.num_weapons = 1;
    auto &parent = w._weaponProtos[1];
    parent.energy = 20000; parent.blast_energy = 30000; parent.blast_radius = 150;
    parent.cluster.enable = true; parent.cluster.count = 20; parent.cluster.count_max = 30; parent.cluster.weapon_id = 2;
    auto &child = w._weaponProtos[2];
    child.energy = 15000; child.blast_energy = 5000; child.blast_radius = 85;
    Check(yw_BuildInfoWeaponDamageText(nullptr, &vehicle, &parent,
                                       parent.GetDisplayEnergy(&w._weaponProtos)) == "150x20-30",
          "HUD shows child damage and cluster count");
    Check(parent.GetDisplayEnergy(&w._weaponProtos) == 15000,
          "weapon damage display uses child damage instead of parent blast damage");
    child.blast_energy = 18000;
    Check(parent.GetDisplayEnergy(&w._weaponProtos) == 18000,
          "cluster display uses the higher active child blast damage");
    parent.cluster.weapon_id = 99;
    Check(parent.GetDisplayEnergy(&w._weaponProtos) == 30000,
          "invalid cluster weapon falls back to parent damage");
    parent.cluster.weapon_id = 2; parent.cluster.enable = false;
    Check(parent.GetDisplayEnergy(&w._weaponProtos) == 30000,
          "inactive cluster keeps parent damage");
    child.energy_per_second = 5000; parent.cluster.enable = true;
    Check(yw_BuildInfoWeaponDamageText(nullptr, &vehicle, &parent, 5000, &w._weaponProtos) == "50/s x20-30",
          "HUD energy_per_second keeps cluster projectile count range");
}
}

void TestStaticCatalog()
{
    using namespace World::Database;
    WorldProbe world;
    for (int id : {1, 2, 3}) {
        auto &v=world._vhclProtos[id]; v.Index=id; v.name="Probe"; v.energy=20000; v.shield=50;
    }
    auto &v=world._vhclProtos[1]; v.weapon=1; v.radar=3;
    auto &w=world._weaponProtos[1]; w._weaponFlags=World::TWeapProto::WEAPON_FLAGS_MISSILE;
    w.energy=5000; w.shot_time=1000; w.energy_heli=w.energy_tank=w.energy_flyer=w.energy_robo=1;
    auto &b=world._buildProtos[4]; b.Index=4; b.Name="Generator"; b.ModelID=1; b.Power=64;
    world._vhclProtos[2].name="zulu";
    world._vhclProtos[3].name="Alpha";
    world._vhclProtos[3].type_icon='I';world._vhclProtos[3].type_icon_defined=true;
    Catalog catalog; catalog.Build(world);
    Check(catalog.Entries(Vehicle)==std::vector<int>{3,1,2},"alphabetical catalogue includes hidden authored entry");
    const auto base=catalog.Describe(world,Vehicle,1);
    const auto power=catalog.Describe(world,Building,4);
    Check(base.scoreReady && base.scoreExact>0, "immediate static score");
    Check(FindRating(base,Metric::Attack)->precise>0, "armed vehicle has offense");
    Check(FindRating(power,Metric::Power)->precise==5, "power is rated independently");
    Check(FindRating(power,Metric::Defense)->precise<0, "unarmed building has no gun defense measurement");
    Overlay overlay; overlay.vehicles[1].Set(Workshop::Stat::Attack,1);
    overlay.buildings[4].Set(Workshop::Stat::Radar,1);
    const auto upgraded=catalog.Describe(world,Vehicle,1,&overlay);
    const auto generator=catalog.Describe(world,Building,4,&overlay);
    Check(FindRating(upgraded,Metric::Attack)->value==FindRating(base,Metric::Attack)->value+1,"attack upgrade gains one visible block");
    Check(FindRating(generator,Metric::Power)->value==FindRating(power,Metric::Power)->value+1,"power upgrade gains one visible block");
    Check(catalog.BaseScore(Vehicle,1)==base.scoreExact,"base cost score remains fixed");
}

void TestHiddenVehicles()
{
    using namespace World::Database;
    DatabaseSession session;
    auto defs = std::make_unique<WorldProbe>();
    auto &world = *defs;
    Check(Parse(world, {
        "new_vehicle 1", "model = tank", "name = Carrier", "end",
        "new_vehicle 2", "model = gun", "name = Module", "end",
        "new_vehicle 3", "model = tank", "name = Offer", "purchase_cost = 50", "end",
        "new_vehicle 4", "model = tank", "name = Owned", "end",
    }, Vehicle), "parse catalog visibility fixture");
    World::TRoboGun mount{};
    mount.robo_gun_type = 2;
    world._vhclProtos[1].unit_guns.push_back(mount);
    world._vhclProtos[2].weapon = 1;
    auto &weapon = world._weaponProtos[1];
    weapon._weaponFlags = World::TWeapProto::WEAPON_FLAGS_MISSILE;
    weapon.energy = 5000;
    weapon.shot_time = 1000;
    weapon.energy_heli = weapon.energy_tank = weapon.energy_flyer = weapon.energy_robo = 1;
    world._workshopOwned = {1, 4};
    session.definitions = std::move(defs);
    session.catalog.Build(world);
    session.LoadWorkshopList(world);
    auto hasRow = [&](int id) {
        return std::any_of(session.workshopRows.begin(), session.workshopRows.end(),
            [&](const WorkshopRow &row) { return !row.header && row.category == Vehicle && row.id == id; });
    };
    Check(hasRow(2) && hasRow(3) && hasRow(4), "mounted, for-sale and owned vehicles are visible by default");
    const auto score = session.catalog.BaseScore(Vehicle, 1);
    const auto original = session.catalog.Describe(world, Vehicle, 1);
    const auto *offense = FindRating(original, Metric::Attack);
    Check(offense && offense->precise > 0, "carrier offense includes the mounted gun");

    Check(Parse(world, {
        "modify_vehicle 2", "disable_database = 1", "end",
        "modify_vehicle 3", "disable_database = 1", "end",
        "modify_vehicle 4", "disable_database = 1", "end",
    }, Vehicle), "parse hidden vehicle flags");
    session.catalog.Build(world);
    session.LoadWorkshopList(world);
    Check(session.catalog.Entries(Vehicle) == std::vector<int>{1}, "hidden vehicles are absent from Database");
    Check(hasRow(1) && !hasRow(2) && !hasRow(3) && !hasRow(4), "hidden vehicles are absent from all Workshop rows");
    Check(session.catalog.BaseScore(Vehicle, 1) == score, "hiding the mounted gun preserves the carrier Score");
    const auto hidden = session.catalog.Describe(world, Vehicle, 1);
    const auto *hiddenOffense = FindRating(hidden, Metric::Attack);
    Check(offense && hiddenOffense && hiddenOffense->precise == offense->precise,
          "hidden gun keeps contributing offense");
    Check(Parse(world, {"modify_vehicle 2", "disable_database = invalid", "end",
                       "modify_vehicle 3", "disable_database = 0", "end"}, Vehicle) &&
          !world._vhclProtos[2].disable_database && !world._vhclProtos[3].disable_database,
          "invalid or zero flag restores visibility");
}

// The diagnostic benchmark still uses real target lethality; the catalog must not.
void TestClassNeutralCatalog()
{
    using namespace World::Database;
    WorldProbe world;
    auto &v = world._vhclProtos[1];
    v.Index = 1; v.name = "Neutral probe"; v.weapon = 1; v.energy = 20000; v.shield = 50;
    auto &w = world._weaponProtos[1];
    w.energy = 5000; w.shot_time = 1000;
    w.blast_radius = 150; w.blast_energy = 2000;
    Overlay overlay; overlay.vehicles[1].Set(Workshop::Stat::Attack, 1);
    for (auto flags : {World::TWeapProto::WEAPON_FLAGS_MISSILE, World::TWeapProto::WEAPON_FLAGS_LASER})
    {
        w._weaponFlags = flags;
        w.laser_energy_tick_time = 1000; w.laser_energy_increment_rate = 100;
        w.energy_heli = w.energy_tank = w.energy_flyer = w.energy_robo = 1;
        w.energy_plane = 1; w.energy_plane_defined = true;
        Catalog before; before.Build(world);
        const auto base = before.Describe(world, Vehicle, 1);
        const auto upgraded = before.Describe(world, Vehicle, 1, &overlay);
        Check(base.hasOffense, "neutral weapon has measurable offense");
        w.energy_heli = w.energy_tank = w.energy_flyer = w.energy_robo = 0;
        w.energy_plane = 100; // explicit class override must also be ignored
        Catalog after; after.Build(world);
        const auto changed = after.Describe(world, Vehicle, 1);
        const auto changedUpgrade = after.Describe(world, Vehicle, 1, &overlay);
        Check(FindRating(base, Metric::Attack)->value == FindRating(changed, Metric::Attack)->value,
              "base offense ignores class energy modifiers");
        Check(FindRating(upgraded, Metric::Attack)->value == FindRating(changedUpgrade, Metric::Attack)->value,
              "workshop offense ignores class energy modifiers");
        Check(before.BaseScore(Vehicle, 1) == after.BaseScore(Vehicle, 1) &&
              upgraded.scoreValue == changedUpgrade.scoreValue,
              "base price score and upgraded score ignore class energy modifiers");
    }
}

// Unlike the per-class keys, energy_all is real weapon power: the score counts it.
void TestEnergyAllScore()
{
    using namespace World::Database;
    WorldProbe world;
    auto &v = world._vhclProtos[1];
    v.Index = 1; v.name = "Energy probe"; v.weapon = 1; v.energy = 20000; v.shield = 50;
    auto &w = world._weaponProtos[1];
    w.energy = 5000; w.shot_time = 1000;
    w.energy_heli = w.energy_tank = w.energy_flyer = w.energy_robo = 1;
    w._weaponFlags = World::TWeapProto::WEAPON_FLAGS_MISSILE;
    const Workshop::VehicleLevels vehicle;
    const Workshop::BuildingLevels building;
    const auto dps = [&] { return MeasureOffense(world, Vehicle, 1, vehicle, building); };
    const double plainDps = dps();
    for (auto flags : {World::TWeapProto::WEAPON_FLAGS_MISSILE, World::TWeapProto::WEAPON_FLAGS_LASER})
    {
        w._weaponFlags = flags;
        w.laser_energy_tick_time = 1000;
        const auto attack = [&](float all) {
            w.energy_all = all;
            Catalog catalog; catalog.Build(world);
            return FindRating(catalog.Describe(world, Vehicle, 1), Metric::Attack)->precise;
        };
        const double plain = attack(1.0f);
        Check(attack(3.0f) > plain, "energy_all above 1 raises offense");
        Check(attack(0.25f) < plain, "energy_all below 1 lowers offense");
    }
    w._weaponFlags = World::TWeapProto::WEAPON_FLAGS_MISSILE;
    w.energy_all = 2.0f;
    Check(dps() == plainDps * 2, "diagnostic damage includes energy_all");
}

void TestForcedHitOffense()
{
    using namespace World::Database;
    WorldProbe world;
    auto &unit = world._vhclProtos[1];
    unit.Index = 1;
    unit.weapon = 1;
    auto &bomb = world._weaponProtos[1];
    bomb._weaponFlags = World::TWeapProto::WEAPON_FLAGS_BOMB;
    bomb.energy = 1000;
    bomb.shot_time = 1000;
    bomb.energy_heli = bomb.energy_tank = bomb.energy_flyer = bomb.energy_robo = 1;
    const Workshop::VehicleLevels vehicle;
    const Workshop::BuildingLevels building;
    const auto dps = [&] { return MeasureOffense(world, Vehicle, 1, vehicle, building); };
    Check(dps() == 1000, "twenty guaranteed bomb hits produce expected DPS");
    unit.kill_after_shot = 1;
    Check(dps() == 50, "disposable carrier fires once");
    unit.kill_after_shot = 0;
    auto &gun = world._vhclProtos[2];
    gun.Index = 2;
    gun.weapon = 2;
    auto &round = world._weaponProtos[2];
    round._weaponFlags = World::TWeapProto::WEAPON_FLAGS_MISSILE;
    round.energy = 500;
    round.shot_time = 500;
    round.energy_heli = round.energy_tank = round.energy_flyer = round.energy_robo = 1;
    World::TRoboGun mount;
    mount.robo_gun_type = 2;
    unit.unit_guns.push_back(mount);
    Check(dps() == 2000, "bomb and mounted turret fire simultaneously");
    unit.unit_guns.push_back(mount);
    Check(dps() == 3000, "identical mounts each contribute damage");
    unit.mgun_shot_time = 1000;
    unit.mgun_energy_set = true;
    unit.mgun_energy = 100;
    Check(dps() == 3095, "minigun contributes its timed hits");
    bomb.salve_shots = 2;
    bomb.salve_delay = 3000;
    Check(dps() == 2595, "burst cooldown is included over the full interval");
    bomb.salve_shots = 0;
    bomb.energy_tank = 0;
    Check(dps() == 2845, "weapon lethality affects the reference damage");
    World::TBuildingProto::TGun structureGun{};
    structureGun.VhclID = 2;
    world._buildProtos[1].Guns = {structureGun, structureGun};
    Check(MeasureOffense(world, Building, 1, vehicle, building) == 2000,
          "building counts every mounted flak");
    Check(dps() == dps(), "offense is deterministic");
    unit.unit_guns.clear();
    unit.mgun_shot_time = 0;
    bomb.energy_tank = 1;
    bomb.blast_radius = 100;
    bomb.blast_energy = 3000;
    Check(dps() == 1000, "direct hits do not also receive blast damage");
    bomb.cluster.enable = true;
    bomb.cluster.count = bomb.cluster.count_max = 2;
    bomb.cluster.weapon_id = 2;
    Check(dps() == 2000, "cluster children contribute their expected hits");
    bomb.cluster.enable = false;
    bomb._weaponFlags = World::TWeapProto::WEAPON_FLAGS_LASER;
    bomb.laser_energy_tick_time = 1000;
    bomb.laser_energy_increment_rate = 100;
    Check(dps() == 1950, "laser ticks include progressive damage");
    bomb._weaponFlags = World::TWeapProto::WEAPON_FLAGS_KAMIKAZE;
    bomb.energy = 60000;
    bomb.shot_time = 1;
    unit.num_weapons = 5;
    Check(dps() == 3000, "kamikaze deals exactly one hit over the 20 second interval");
}

void TestAntiAirCatalogReach()
{
    using namespace World::Database;
    WorldProbe world;
    for (int id : {1, 2, 3})
    {
        auto &v = world._vhclProtos[id];
        v.Index = id;
        v.name = "Probe " + std::to_string(id);
        v.energy = 20000;
        v.shield = 50;
        v.weapon = id;

        auto &w = world._weaponProtos[id];
        w.energy = 5000;
        w.shot_time = 1000;
        w.energy_heli = w.energy_tank = w.energy_flyer = w.energy_robo = 1;
    }
    world._weaponProtos[1]._weaponFlags = World::TWeapProto::WEAPON_FLAGS_MISSILE;
    world._weaponProtos[2]._weaponFlags = World::TWeapProto::WEAPON_FLAGS_ANTI_AIR_MISSILE;
    world._weaponProtos[3]._weaponFlags = World::TWeapProto::WEAPON_FLAGS_ANTI_AIR_MISSILE;
    world._weaponProtos[3].homing_time = 0;
    world._weaponProtos[3].homing_time_explicit = true;

    Catalog catalog;
    catalog.Build(world);
    const auto c1 = catalog.Describe(world, Vehicle, 1);
    const auto c2 = catalog.Describe(world, Vehicle, 2);
    const auto c3 = catalog.Describe(world, Vehicle, 3);
    const auto *r1 = FindRating(c1, Metric::Attack);
    const auto *r2 = FindRating(c2, Metric::Attack);
    const auto *r3 = FindRating(c3, Metric::Attack);
    Check(r1 && r2 && r3, "attack ratings exist for missile, guided anti_air_missile, and unguided anti_air_missile");
    if (r1 && r2 && r3)
    {
        Check(r1->precise > r2->precise, "guided anti_air_missile rates below standard missile due to zero reach vs tank and car");
        Check(r2->precise > r3->precise, "unguided anti_air_missile rates below guided anti_air_missile");
        Check(r3->precise > 0.0, "unguided anti_air_missile retains positive catalog attack rating");
    }

    const Workshop::VehicleLevels vehicleLevels;
    const Workshop::BuildingLevels buildingLevels;
    Check(MeasureOffense(world, Vehicle, 2, vehicleLevels, buildingLevels) == 5000,
          "guided anti_air_missile measures expected forced-hit Workshop DPS");
    Check(MeasureOffense(world, Vehicle, 3, vehicleLevels, buildingLevels) == 5000,
          "unguided anti_air_missile measures expected forced-hit Workshop DPS");
}

int main() {
    TestForcedHitOffense();
    TestEnergyAllScore();
    TestAntiAirCatalogReach();
    TestClassNeutralCatalog();
    TestStaticCatalog();
    TestHiddenVehicles();
    TestDisplayEnergy();
    TestEnergyPerSecond();
    TestEnergyPerSecondCatalog();
    TestClusterDisplayEnergy();
    TestLifeTimeNtRange();
    TestAuthoredParserFields();
    std::printf("database_catalog_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
