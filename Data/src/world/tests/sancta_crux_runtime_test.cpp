// Runtime checks for the Taerkasten Sancta Crux special ability:
// cast state, spherical strike damage (ground/air/robo/buildings), impact
// bursts and friendly/neutral/missile exclusions.
#include "game/yw.h"
#include "world/parsers.h"
#include "nucleus/bitmap.h"
#include "game/ypabact.h"
#include "game/yparobo.h"
#include "game/ypamissile.h"
#include "nucleus/base.h"
#include "game/ypabact_internal.h"
#include "common/env.h"
#include "../../system/inivals.h"
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#undef main

namespace
{
int checks = 0, failures = 0;
void Check(bool ok, const char *label)
{
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s\n", label); }
}

struct TestWorld;

struct TestHost : NC_STACK_yparobo
{
    void Bind(TestWorld &w, int owner);
    void MarkDead() { _status = BACT_STATUS_DEAD; }
    void Revive() { _status = BACT_STATUS_NORMAL; }
    int &EnergyLife() { return _roboEnergyLife; }
};

struct TestUnit : NC_STACK_ypabact
{
    int hits = 0;
    int lastDamage = 0;
    void Bind(TestWorld &w, cellArea &cell, int owner, int type, const vec3d &pos, int energy = 50000);
    void ModifyEnergy(bact_arg84 *arg) override
    {
        ++hits;
        lastDamage = arg ? -arg->energy : 0;
        if (arg) _energy += arg->energy;
    }
    void TickStatusAt(int time)
    {
        _clock = time;
        UpdateActiveDebuff(nullptr);
    }
    int Clock() const { return _clock; }
    float ForceMalus() const { return _active_debuff.force_malus; }
    float TurnMalus() const { return _active_debuff.maxrot_malus; }
    size_t DebuffCount() const { return _debuff_list.size(); }
    int DebuffStackCount(int32_t profileId) const
    {
        for (const auto &entry : _debuff_list)
            if (entry.profile_id == profileId)
                return entry.stack_count;
        return 0;
    }
};

struct TestWorld : NC_STACK_ypaworld
{
    int traces = 0;
    void ypaworld_func159(yw_arg159 *) override {}

    // Simple flat surface at y = groundY (negative = a raised roof).
    float groundY = 0.0f;
    UAskeleton::Data surface;

    void ypaworld_func136(ypaworld_arg136 *q) override
    {
        ++traces;
        if (!q) return;
        q->isect = false;
        if (q->vect.y <= 0.0f) return;
        const float t = (groundY - q->stPos.y) / q->vect.y;
        if (t < 0.0f || t > 1.0f) return;
        q->tVal = t;
        q->isectPos = q->stPos + q->vect * t;
        q->isect = true;
        // Real projectiles read the normal of the polygon they hit.
        surface.polygons.resize(1);
        surface.polygons[0].B = -1.0f;
        q->skel = &surface;
        q->polyID = 0;
    }
};

void TestHost::Bind(TestWorld &w, int owner)
{
    _world = &w;
    _owner = owner;
    _bact_type = BACT_TYPES_ROBO;
    _status = BACT_STATUS_NORMAL;
    _energy = 5000000;
    _energy_max = 5000000;
    _roboEnergyLife = 5000000;
    _kidRef = w._unitsList.push_back(this);
}

void TestUnit::Bind(TestWorld &w, cellArea &cell, int owner, int type, const vec3d &pos, int energy)
{
    _world = &w;
    _owner = owner;
    _bact_type = type;
    _status = BACT_STATUS_NORMAL;
    _status_flg = 0;
    _position = _old_pos = pos;
    _energy = _energy_max = energy;
    _pSector = &cell;
    _cellRef = cell.unitsList.push_back(this);
}
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    FSMgr::iDir::setBaseDir(".");
    Common::Env.SetPrefix("data", "Data");
    Common::Env.SetPrefix("rsrc", "data:");
    static TestWorld world;
    world.SetMapSize(Common::Point(21, 21));
    for (int y = 0; y < world._mapSize.y; ++y)
        for (int x = 0; x < world._mapSize.x; ++x)
            world.SectorAt(x, y).AddToViewMask(4);

    // Real building sectors need real subsector/LEGO descriptors so the
    // engine's ChangeSectorEnergy -> ypaworld_func129 path is exercised.
    static TSubSectorDesc subsectors[9];
    for (int i = 0; i < 9; ++i)
    {
        subsectors[i].StartHealth = 255;
        subsectors[i].HPModels.fill(0);
        world._secTypeArray[0].SubSectors.At(i % 3, i / 3) = &subsectors[i];
    }
    world._legoArray[0].Shield = 50;
    world._legoArray[0].Explosions.clear();

    const Common::Point centerCell(10, 10);
    cellArea &center = world.SectorAt(centerCell);
    center.CellId = centerCell;
    center.type_id = 0;
    center.owner = 6;
    center.SectorType = 0;
    center.PurposeType = cellArea::PT_BUILDINGS;
    center.buildings_health.fill(120);
    const vec3d target = World::SectorIDToCenterPos3(centerCell);

    static TestHost robo;
    robo.Bind(world, 4);
    world._userRobo = &robo;

    static TestUnit groundEnemy, airEnemy, roboEnemy, ownUnit, neutralUnit, missileEnemy;
    groundEnemy.Bind(world, center, 6, BACT_TYPES_TANK, target);
    airEnemy.Bind(world, center, 6, BACT_TYPES_FLYER, target + vec3d(145.0, -180.0, 0));
    roboEnemy.Bind(world, center, 6, BACT_TYPES_ROBO, target + vec3d(30.0, 0.0, 0.0));
    ownUnit.Bind(world, center, 4, BACT_TYPES_TANK, target);
    neutralUnit.Bind(world, center, 0, BACT_TYPES_TANK, target);
    missileEnemy.Bind(world, center, 6, BACT_TYPES_MISSLE, target);

    World::TWeaponDebuffConfig burn;
    burn.valid = true;
    burn.profile_id = 9;
    burn.duration = 6000;
    burn.tick_time = 1000;
    burn.stack_max = 3;
    burn.force_malus = 0.15f;
    burn.maxrot_malus = 0.15f;
    burn.allow_on_host_station = true;
    burn.tick_snd.MainSample.Name = "sounds/OpenNeoUA/burning.wav";

    World::TSpecialAbilityProfile ability;
    ability.id = 3;
    ability.name = "Sancta_Crux";
    ability.enable_mask = 1u << 4;
    ability.energy_cost = 1400;
    ability.cooldown = 240000;
    ability.countdown = 0;
    ability.duration = 5000;
    ability.radius = 700.0f;
    ability.mode = World::SpecialAbilityMode::SanctaCrux;
    ability.energy = 2000;
    ability.energy_building = 2000;
    ability.interval = 500;
    ability.height = 1250.0f;
    ability.host_damage_mult = 0.25f;
    ability.debuff = burn;
    ability.buff_id = 5;
    World::TVehicleBuffConfig buff;
    buff.valid = true;
    buff.profile_id = 5;
    buff.deflect_charges = 4;
    world._buffProfiles.emplace(buff.profile_id, buff);
    world._specialAbilityDefs[3] = ability;
    world.ResolveStatusProfileLinks();
    // Keep the synthetic Debuff used by the damage and stacking checks.
    world._specialAbilityDefs[3].debuff = burn;

    System::IniConf::GameSpecialAbilities.Value = true;
    Check(world.SpecialAbilitiesActive(), "special abilities active");
    Check(world.CanCastSpecialAbility(4, 3, target) == NC_STACK_ypaworld::ABILITY_CAST_OK, "cast is allowed");
    const int energyBefore = robo.EnergyLife();
    Check(world.CastSpecialAbility(4, 3, target), "cast accepted");
    Check(robo.EnergyLife() == energyBefore - 140000, "energy cost paid from Host Station battery");
    Check(world._specialAbilityCasts.size() == 1, "one active cast");
    Check(world.GetSpecialAbilityCooldown(4, 3) > 0, "cooldown started");
    Check(world._specialAbilityDefs[3].debuff.tick_snd.MainSample.Sample != nullptr,
          "ability debuff sound is loaded before pulses");

    world._frameTime = 100;
    for (int i = 0; i < 20; ++i)
    {
        world._timeStamp += world._frameTime;
        world.UpdateSpecialAbilities();
    }
    Check(world._specialAbilityCasts.size() == 1, "cast active during the light beam");
    const int markTraces = world.traces;
    Check(markTraces > 0, "the first pulse marks the ground");
    if (!world._specialAbilityCasts.empty())
        Check(world._specialAbilityCasts.front().laserStrikes.empty() &&
              world._specialAbilityCasts.front().captureFlashes.empty(), "the beam burns without separate strikes");
    Check(groundEnemy.hits >= 2, "ground enemy hit continuously");
    Check(airEnemy.hits >= 2, "airborne enemy hit continuously");
    Check(roboEnemy.hits >= 2, "enemy Host Station hit continuously");
    Check(groundEnemy.lastDamage == 2000, "ground unit takes full light damage per pulse");
    Check(airEnemy.lastDamage > 0 && airEnemy.lastDamage < 2000, "air unit under the beam is weakened only by its distance from the axis");
    Check(roboEnemy.lastDamage > 400 && roboEnemy.lastDamage < 500, "Host Station multiplier applied to strike falloff");
    Check(ownUnit.hits == 0, "own unit is never damaged");
    Check(ownUnit._buff_list.size() == 1 && ownUnit._buff.deflect_charges == 4,
          "repeated hits grant one linked Buff to the friendly unit");
    Check(groundEnemy._buff_list.empty() && neutralUnit._buff_list.empty() &&
          missileEnemy._buff_list.empty(), "Buff excludes enemies, neutral units and missiles");
    Check(neutralUnit.hits == 0, "neutral unit is never damaged");
    Check(missileEnemy.hits == 0, "missile is never damaged");
    Check(groundEnemy.DebuffCount() == 1 && airEnemy.DebuffCount() == 1 &&
          roboEnemy.DebuffCount() == 1, "ray applies linked debuff to enemy units and Host Station");
    Check(ownUnit.DebuffCount() == 0 && neutralUnit.DebuffCount() == 0 &&
          missileEnemy.DebuffCount() == 0, "debuff excludes friendly, neutral and missile units");
    Check(groundEnemy.DebuffStackCount(9) == 3, "repeated beam pulses stack Burning up to its cap");
    // shield 50 => 2000 * 50 / 100 / 400 = 2 building health per pulse per slot; 3 pulses so far.
    Check(center.buildings_health.At(0, 0) < 120 && center.buildings_health.At(2, 2) < 120 &&
          center.buildings_health.At(1, 1) <= 114, "real building health drops every pulse");

    for (int i = 0; i < 40; ++i)
    {
        world._timeStamp += world._frameTime;
        world.UpdateSpecialAbilities();
    }
    // 9 pulses => 102 health per slot; sector was below capture health all along,
    // yet the remote beam must neither flip ownership nor stop damaging the building.
    Check(center.owner == 6, "remote beam does not capture the damaged building sector");
    Check(center.buildings_health.At(1, 1) <= 102,
          "building keeps taking damage below the capture threshold");
    Check(world._specialAbilityCasts.size() == 1, "cast stays alive through opening and closing");
    for (int i = 0; i < 160; ++i)
    {
        world._timeStamp += world._frameTime;
        world.UpdateSpecialAbilities();
    }
    Check(world._specialAbilityCasts.empty(), "cast expires safely after its closing tail");
    Check(world.traces == markTraces, "later pulses never add more marks");

    // Visual-only profile: the beam continues without dealing any damage.
    {
        world.ClearSpecialAbilityRuntime();
        robo.EnergyLife() = 5000000;
        groundEnemy.ClearActiveDebuff();
        airEnemy.ClearActiveDebuff();
        roboEnemy.ClearActiveDebuff();
        ownUnit.ClearActiveDebuff();
        neutralUnit.ClearActiveDebuff();
        missileEnemy.ClearActiveDebuff();
        groundEnemy.hits = airEnemy.hits = roboEnemy.hits = 0;
        center.owner = 6;
        center.buildings_health.fill(255);
        ability.energy_building = 0;
        ability.energy = 0;
        world._specialAbilityDefs[3] = ability;
        Check(world.CastSpecialAbility(4, 3, target), "visual-only cast accepted");
        for (int i = 0; i < 20; ++i)
        {
            world._timeStamp += world._frameTime;
            world.UpdateSpecialAbilities();
        }
        Check(groundEnemy.hits == 0 && airEnemy.hits == 0 && roboEnemy.hits == 0,
              "visual-only light deals no unit damage");
        Check(center.buildings_health.At(0, 0) == 255 && center.buildings_health.At(1, 1) == 255,
              "visual-only light deals no building damage");
        Check(groundEnemy.DebuffCount() == 1 && airEnemy.DebuffCount() == 1 &&
              roboEnemy.DebuffCount() == 1,
              "visual-only light still applies linked debuff to enemies");
    }

    // Caster destroyed mid-beam: no damage is dealt after its death, closes cleanly.
    {
        world.ClearSpecialAbilityRuntime();
        robo.EnergyLife() = 5000000;
        groundEnemy.ClearActiveDebuff();
        airEnemy.ClearActiveDebuff();
        roboEnemy.ClearActiveDebuff();
        ownUnit.ClearActiveDebuff();
        neutralUnit.ClearActiveDebuff();
        missileEnemy.ClearActiveDebuff();
        groundEnemy.hits = airEnemy.hits = roboEnemy.hits = 0;
        center.owner = 6;
        center.buildings_health.fill(255);
        ability.energy = 2000;
        world._specialAbilityDefs[3] = ability;
        Check(world.CastSpecialAbility(4, 3, target), "dead-caster test cast accepted");
        for (int i = 0; i < 4; ++i)
        {
            world._timeStamp += world._frameTime;
            world.UpdateSpecialAbilities();
        }
        Check(!world._specialAbilityCasts.empty() && groundEnemy.hits == 0,
              "beam has not pulsed yet before the caster dies");
        robo.MarkDead();
        for (int i = 0; i < 160; ++i)
        {
            world._timeStamp += world._frameTime;
            world.UpdateSpecialAbilities();
        }
        Check(groundEnemy.hits == 0 && airEnemy.hits == 0 && roboEnemy.hits == 0 &&
              center.buildings_health.At(0, 0) == 255, "beam from a destroyed caster deals no damage");
        Check(groundEnemy.DebuffCount() == 0 && airEnemy.DebuffCount() == 0 &&
              roboEnemy.DebuffCount() == 0, "beam from a destroyed caster applies no debuff");
        Check(world._specialAbilityCasts.empty(), "destroyed-caster cast closes cleanly");
    }

    // Laser Storm: every enemy in the blast area gets the linked debuff, even without damage.
    {
        world.ClearSpecialAbilityRuntime();
        groundEnemy.ClearActiveDebuff();
        airEnemy.ClearActiveDebuff();
        roboEnemy.ClearActiveDebuff();
        ownUnit.ClearActiveDebuff();
        neutralUnit.ClearActiveDebuff();
        missileEnemy.ClearActiveDebuff();

        static TestHost laserHost;
        laserHost.Bind(world, 6);
        static TestUnit laserGround, laserRobo, laserOutside, laserNeutral;
        const vec3d outsidePos = target + vec3d(3000.0, 0.0, 0.0);
        laserGround.Bind(world, center, 4, BACT_TYPES_TANK, target);
        laserRobo.Bind(world, center, 5, BACT_TYPES_ROBO, target + vec3d(20.0, 0.0, 0.0));
        laserOutside.Bind(world, center, 4, BACT_TYPES_TANK, outsidePos);
        laserNeutral.Bind(world, center, 0, BACT_TYPES_TANK, target + vec3d(40.0, 0.0, 0.0));
        center.AddToViewMask(6);

        World::TSpecialAbilityProfile laser;
        laser.id = 2;
        laser.name = "Laser_Storm";
        laser.enable_mask = 1u << 6;
        laser.countdown = 0;
        laser.duration = 4000;
        laser.radius = 700.0f;
        laser.mode = World::SpecialAbilityMode::LaserStorm;
        laser.energy = 0; // debuff must still apply with zero ray damage.
        laser.blast_radius = 2000.0f;
        laser.count_min = laser.count_max = 1;
        laser.interval = 1000;
        laser.height = 1350.0f;
        laser.debuff = burn;
        world._specialAbilityDefs[2] = laser;
        Check(world.CastSpecialAbility(6, 2, target), "laser storm cast accepted");
        for (int i = 0; i < 10; ++i)
        {
            world._timeStamp += world._frameTime;
            world.UpdateSpecialAbilities();
        }
        Check(laserGround.DebuffCount() == 1 && laserRobo.DebuffCount() == 1,
              "laser storm applies linked debuff to enemy units and Host Station");
        Check(laserOutside.DebuffCount() == 0 && laserNeutral.DebuffCount() == 0,
              "laser storm debuff excludes units outside blast and neutral units");
        world.ClearSpecialAbilityRuntime();

        center.owner = 4;
        center.buildings_health.fill(255);
        laser.radius = 40.0f;
        laser.blast_radius = 75.0f;
        laser.energy_building = 4000;
        laser.debuff.valid = false;
        world._specialAbilityDefs[2] = laser;
        Check(world.CastSpecialAbility(6, 2, target), "laser building strike cast accepted");
        for (int i = 0; i < 10; ++i)
        {
            world._timeStamp += world._frameTime;
            world.UpdateSpecialAbilities();
        }
        Check(center.buildings_health.At(1, 1) == 250 && center.owner == 4,
              "laser damages building shield and health without claiming the sector");
        Check(center.buildings_health.At(2, 1) == 255, "laser leaves building outside its splash intact");
        world.ClearSpecialAbilityRuntime();
        laserGround._owner = 0;
    }

    // The light overlaps the eastern building's footprint without reaching its center.
    // Explicit building energy works with zero unit damage.
    {
        robo.Revive();
        robo.EnergyLife() = 5000000;
        center.owner = 6;
        center.buildings_health.fill(255);
        auto edgeLight = ability;
        edgeLight.radius = 55.0f;
        edgeLight.energy = 0;
        edgeLight.energy_building = 2000;
        edgeLight.debuff.valid = false;
        world._specialAbilityDefs[3] = edgeLight;
        Check(world.CastSpecialAbility(4, 3, target + vec3d(230, 0, 0)), "edge cast accepted");
        for (int i = 0; i < 10; ++i)
        {
            world._timeStamp += world._frameTime;
            world.UpdateSpecialAbilities();
        }
        Check(center.buildings_health.At(2, 1) == 253, "beam damages building footprint near its edge");
        Check(center.buildings_health.At(1, 1) == 255, "beam leaves the next building alone");
        world.ClearSpecialAbilityRuntime();
    }

    // The beam burns its whole column on every pulse: nothing outside the radius,
    // nothing above the emblem.
    {
        auto beam = ability;
        beam.radius = 300.0f;
        beam.energy = 1000;
        beam.energy_building = 0;
        beam.debuff.valid = false;
        world._specialAbilityDefs[3] = beam;
        static TestUnit edgeUnit, outsideUnit, highUnit;
        edgeUnit.Bind(world, center, 6, BACT_TYPES_TANK, target + vec3d(290.0, 0.0, 0.0));
        outsideUnit.Bind(world, center, 6, BACT_TYPES_TANK, target + vec3d(0.0, 0.0, 420.0));
        highUnit.Bind(world, center, 6, BACT_TYPES_FLYER, target + vec3d(0.0, -beam.height - 100.0, 0.0));
        robo.EnergyLife() = 5000000;
        groundEnemy.hits = 0;
        Check(world.CastSpecialAbility(4, 3, target), "column cast accepted");
        for (int i = 0; i < 20; ++i)
        {
            world._timeStamp += world._frameTime;
            world.UpdateSpecialAbilities();
        }
        Check(groundEnemy.hits >= 3 && edgeUnit.hits == groundEnemy.hits,
              "every pulse burns the whole area, edge included");
        Check(edgeUnit.lastDamage > 400 && edgeUnit.lastDamage < 600, "the edge burns less than the center");
        Check(outsideUnit.hits == 0 && highUnit.hits == 0, "the beam spares units outside its column");
        world.ClearSpecialAbilityRuntime();
        edgeUnit._owner = outsideUnit._owner = highUnit._owner = 0;
    }

    // Electric Storm uses the same impact sphere and sector protection.
    {
        auto electric = ability;
        electric.id = 4;
        electric.mode = World::SpecialAbilityMode::ElectricStorm;
        electric.count_min = electric.count_max = 1;
        electric.radius = 1.0f;
        electric.blast_radius = 100.0f;
        electric.energy = 2000;
        electric.buff = buff;
        // Own values: the shipped profile can be rebalanced without breaking this probe.
        electric.debuff = World::TWeaponDebuffConfig();
        electric.debuff.valid = true;
        electric.debuff.profile_id = 10;
        electric.debuff.name = "Storm_Overload";
        electric.debuff.energy.defined = true;
        electric.debuff.energy.value = 650.0f;
        electric.debuff.tick_time = 800;
        electric.debuff.duration = 4800;
        electric.debuff.force_malus = 0.30f;
        electric.debuff.maxrot_malus = 0.18f;
        groundEnemy.ClearActiveDebuff();
        ownUnit.ClearActiveDebuff();
        ownUnit.ResetBuffState();
        world._specialAbilityDefs[4] = electric;
        robo.EnergyLife() = 5000000;
        center.owner = 6;
        center.buildings_health.fill(255);
        const int before = groundEnemy.hits;
        Check(world.CastSpecialAbility(4, 4, target), "electric cast accepted");
        for (int i = 0; i < 10; ++i)
            world.UpdateSpecialAbilities();
        Check(groundEnemy.hits > before, "electric storm damages enemy vehicles repeatedly");
        Check(groundEnemy.DebuffCount() == 1 && ownUnit.DebuffCount() == 0,
              "storm overload only applies to the enemy");
        Check(ownUnit._buff_list.size() == 1 && ownUnit._buff_list.front().config.profile_id == 5,
              "electric storm applies the linked Buff to allies");
        Check(std::abs(groundEnemy.ForceMalus() - 0.30f) < 0.001f &&
              std::abs(groundEnemy.TurnMalus() - 0.18f) < 0.001f, "storm slows movement and turning");
        const int beforeTick = groundEnemy.hits;
        groundEnemy.TickStatusAt(groundEnemy.Clock() + electric.debuff.tick_time);
        Check(groundEnemy.hits == beforeTick + 1 && groundEnemy.lastDamage > 0,
              "electric status inflicts tick damage independently of the strikes");
        groundEnemy.TickStatusAt(groundEnemy.Clock() + electric.debuff.duration);
        Check(groundEnemy.DebuffCount() == 0 && groundEnemy.ForceMalus() == 0.0f,
              "storm overload expires and movement recovers");
        for (const char *path : {"Graphics/Abilities/Electric_Storm_Cloud.png",
                                 "Graphics/GroundDecals/Mykonian_Storm_Scar.png"})
        {
            auto *texture = world.LoadEffectTexture(path);
            Check(texture && texture->GetBitmap() && world.LoadEffectTexture(path) == texture,
                  "storm texture loads through the shared effect cache");
        }
        Check(center.buildings_health.At(1, 1) == 255, "omitted energy_building gives no structure damage");
        world.ClearSpecialAbilityRuntime();
        world._specialAbilityDefs[4].energy_building = 4000;
        Check(world.CastSpecialAbility(4, 4, target), "electric structural cast accepted");
        for (int i = 0; i < 10; ++i)
            world.UpdateSpecialAbilities();
        Check(center.buildings_health.At(1, 1) < 255, "electric storm damages enemy buildings");
        world.ClearSpecialAbilityRuntime();
    }

    // Air raid: the craft leave the portal, circle, fire and are home before the end.
    {
        using Cast = NC_STACK_ypaworld::TSpecialAbilityCast;
        auto raid = ability;
        raid.id = 6;
        raid.mode = World::SpecialAbilityMode::AirRaid;
        raid.count_min = raid.count_max = 2;
        raid.interval = 300;
        raid.duration = 9000;
        raid.radius = 600.0f;
        raid.height = 1250.0f;
        raid.blast_radius = 700.0f;
        raid.energy = 2000;
        raid.energy_building = 0;
        raid.debuff = World::TWeaponDebuffConfig();
        raid.spawn_vehicles = {4};
        raid.spawn_total = 5;
        world._specialAbilityDefs[6] = raid;
        robo.EnergyLife() = 5000000;

        const auto savedProtos = world._vhclProtos;
        world._vhclProtos.assign(8, World::TVhclProto());
        world._vhclProtos[4].model_id = BACT_TYPES_NOPE;
        Check(world.GetAbilityCraftCount(raid) == 0 && !world.GetAbilityCraftProto(raid, 0),
              "a raid without a usable vehicle has no craft");
        world._vhclProtos[4].model_id = BACT_TYPES_FLYER;
        Check(world.GetAbilityCraftCount(raid) == 5 && world.GetAbilityCraftProto(raid, 3) == &world._vhclProtos[4],
              "a raid takes its craft from spawn_vehicles");
        raid.spawn_total = 99;
        Check(world.GetAbilityCraftCount(raid) == World::AIR_RAID_CRAFT_MAX, "the craft count is capped");
        raid.spawn_total = 5;

        // The craft fire a real projectile weapon.
        Nucleus::ClassList.push_back(Nucleus::MakeClassDescr<NC_STACK_ypamissile>());
        static NC_STACK_base visual;
        const auto raidModels = world._vhclModels;
        const auto raidWeapons = world._weaponProtos;
        world._vhclModels.assign(256, &visual);
        world._weaponProtos.assign(8, World::TWeapProto());
        {
            ScriptParser::HandlersList handlers{new World::Parsers::WeaponProtoParser(&world)};
            Check(ScriptParser::ParseStringList(
                      {"new_weapon 4", "model = missile", "chaos_factor = 5.0", "chaos_radius = 20", "mass = 50", "force = 30000", "maxrot = 3.0",
                       "airconst = 200", "start_speed = 300", "life_time = 2500", "life_time_nt = 1800",
                       "homing_time = 2600", "drive_time = 2900", "energy = 9000", "crater_radius = 20", "crater_depth = 10", "end"},
                      handlers, 0),
                  "craft weapon parses");
        }
        {
            // What the weapon's own ground_decal_id becomes once the profiles are linked.
            World::TChainFXConfig mark;
            mark.mode = World::TChainFXConfig::MODE_GROUND_DECAL;
            mark.trigger = World::TChainFXConfig::TRIGGER_IMPACT_WORLD;
            world._weaponProtos[4].chain_fx.push_back(mark);
        }
        world._vhclProtos[4].weapon = 4;

        // Ticks the projectiles the station launched and notes where each one stops.
        std::set<NC_STACK_ypamissile *> flying;
        std::vector<vec3d> impacts;
        size_t launched = 0;
        int missileClock = 0;
        // Ability missiles whose model wobbles away from the drawn trail.
        int wobbling = 0;
        // Ability missiles that would dig or stain the ground on their own.
        int marking = 0;
        auto flyMissiles = [&]() {
            update_msg frame{};
            frame.frameTime = world._frameTime;
            frame.gTime = missileClock += world._frameTime;
            for (NC_STACK_ypamissile *m : Utils::IterateListCopy<NC_STACK_ypamissile *>(robo._missiles_list))
            {
                if (m->_status != BACT_STATUS_DEAD)
                {
                    launched += flying.insert(m).second ? 1 : 0;
                    vec3d offset;
                    mat3x3 turn;
                    m->GetProjectileVisualMotionDelta(&offset, &turn);
                    if (m->_abilityStrikeSerial && offset.length() > 0.01)
                        ++wobbling;
                    if (m->_abilityStrikeSerial &&
                        (m->HasImpactCrater() ||
                         std::any_of(m->_chainFX.begin(), m->_chainFX.end(), [](const World::TChainFXConfig &fx)
                                     { return fx.mode == World::TChainFXConfig::MODE_GROUND_DECAL; })))
                        ++marking;
                    m->Update(&frame);
                }
                if (m->_status == BACT_STATUS_DEAD && flying.erase(m))
                    impacts.push_back(m->_position);
            }
        };
        // Flies a whole raid, including the projectiles still in the air at the end.
        auto runRaid = [&]() {
            world.ClearSpecialAbilityRuntime();
            flying.clear();
            impacts.clear();
            launched = 0;
            if (!world.CastSpecialAbility(4, 6, target))
                return;
            for (int i = 0; i < 1200 && (!world._specialAbilityCasts.empty() || !flying.empty()); ++i)
            {
                world.UpdateSpecialAbilities();
                flyMissiles();
            }
        };

        const int savedFrame = world._frameTime;
        const vec3d airHome = airEnemy._position;
        world._frameTime = 50;
        const int before = groundEnemy.hits;
        const size_t unitsBefore = world._unitsList.size();
        Check(world.CastSpecialAbility(4, 6, target), "air raid cast accepted");
        bool earlyShot = false, early = true, finite = true, square = true, homeInTime = true;
        bool emulated = false;
        float widest = 0.0f, fastest = 0.0f;
        std::map<int, vec3d> last;
        for (int i = 0; i < 1200 && !world._specialAbilityCasts.empty(); ++i)
        {
            world.UpdateSpecialAbilities();
            if (world._specialAbilityCasts.empty())
                break;
            const Cast &cast = world._specialAbilityCasts.front();
            flyMissiles();
            if (cast.phase == Cast::PHASE_OPEN && cast.timer < World::AIR_RAID_FLIGHT)
                earlyShot = earlyShot || launched > 0;
            emulated = emulated || !cast.laserStrikes.empty();
            for (int n = 0; n < 5; ++n)
            {
                NC_STACK_ypaworld::TAbilityCraftPose pose;
                if (!world.GetAbilityCraftPose(raid, cast, n, &pose))
                {
                    last.erase(n);
                    continue;
                }
                early = early && cast.phase != Cast::PHASE_COUNTDOWN;
                finite = finite && std::isfinite(pose.pos.x) && std::isfinite(pose.pos.y) &&
                         std::isfinite(pose.pos.z);
                square = square && std::abs(pose.rot.AxisZ().length() - 1.0) < 0.001 &&
                         std::abs(pose.rot.AxisX().dot(pose.rot.AxisZ())) < 0.001 &&
                         std::abs(pose.rot.AxisX().dot(pose.rot.AxisY())) < 0.001 &&
                         (pose.rot.AxisX() * pose.rot.AxisY()).dot(pose.rot.AxisZ()) > 0.99;
                widest = std::max(widest, (float)(pose.pos - cast.pos).XZ().length());
                if (last.count(n))
                    fastest = std::max(fastest, (float)(pose.pos - last[n]).length());
                last[n] = pose.pos;
                if (cast.phase == Cast::PHASE_CLOSING && cast.timer < 300)
                    homeInTime = false;
            }
        }
        Check(world._specialAbilityCasts.empty(), "the raid ends by itself");
        for (int i = 0; i < 200 && !flying.empty(); ++i)
            flyMissiles();
        Check(!emulated && launched > 1, "the raid launches real projectiles, not drawn ones");
        Check(wobbling == 0, "the raid missiles fly clean, on the line of their trail");
        Check(marking == 0, "the raid missiles leave craters and decals to the ability");
        Check(!earlyShot, "missiles leave only after the craft are down");
        Check(early && finite && square, "craft poses are valid and right-handed for the whole raid");
        Check(widest > 440.0f && widest < 620.0f, "the craft circle inside the area");
        Check(fastest < 120.0f, "no craft jumps between two frames");
        Check(homeInTime, "every craft is home before the portal is gone");
        Check(groundEnemy.hits > before, "missiles damage enemies when they land");
        Check(world._unitsList.size() == unitsBefore, "the craft never become units");

        // A raised roof stops the missiles and takes the damage.
        {
            auto roofRaid = raid;
            roofRaid.blast_radius = 215;
            roofRaid.energy_building = 20000;
            world._specialAbilityDefs[6] = roofRaid;
            const auto savedHealth = center.buildings_health;
            center.buildings_health.fill(255);
            world.groundY = -600.0f;
            runRaid();
            bool onRoof = !impacts.empty();
            for (const vec3d &p : impacts)
                onRoof = onRoof && std::abs(p.y - world.groundY) < 40.0;
            Check(onRoof, "missiles stop on a raised roof instead of passing through it");
            bool damaged = false;
            for (int by = 0; by < 3; ++by)
                for (int bx = 0; bx < 3; ++bx)
                    damaged = damaged || center.buildings_health.At(bx, by) < 255;
            Check(damaged, "a missile that hits a roof damages that building");
            world.groundY = 0.0f;
            center.buildings_health = savedHealth;
            world._specialAbilityDefs[6] = raid;
        }

        // A unit that is not a target still stops whatever flies into it.
        {
            static TestUnit blocker;
            blocker.Bind(world, center, 0, BACT_TYPES_FLYER, target + vec3d(0, -400.0, 0));
            blocker._radius = 350.0f;
            runRaid();
            Check(std::any_of(impacts.begin(), impacts.end(), [](const vec3d &p) { return p.y < -150.0; }),
                  "missiles collide with units in their path");
            blocker._cellRef.Detach();
        }

        world.ClearSpecialAbilityRuntime();
        world._vhclModels = raidModels;
        world._weaponProtos = raidWeapons;

        // Scrap rain: every real vehicle loaded can fall, nothing else.
        auto scrap = raid;
        scrap.id = 7;
        scrap.mode = World::SpecialAbilityMode::ScrapRain;
        scrap.duration = 3000;
        scrap.spawn_total = 0;
        scrap.spawn_vehicles.clear();
        world._specialAbilityDefs[7] = scrap;
        const auto savedModels = world._vhclModels;
        world._vhclModels.assign(2, nullptr);
        world._vhclModels[1] = reinterpret_cast<NC_STACK_base *>(&world);
        world._vhclProtos.assign(12, World::TVhclProto());
        const int types[12] = {BACT_TYPES_TANK, BACT_TYPES_TANK, BACT_TYPES_NOPE, BACT_TYPES_ROBO,
                               BACT_TYPES_GUN, BACT_TYPES_MISSLE, BACT_TYPES_FLYER, BACT_TYPES_CAR,
                               BACT_TYPES_UFO, BACT_TYPES_TANK, BACT_TYPES_TANK, BACT_TYPES_TANK};
        for (int n = 0; n < 12; ++n)
        {
            world._vhclProtos[n].model_id = types[n];
            world._vhclProtos[n].vp_normal = 1;
        }
        world._vhclProtos[7].hidden = true;
        world._vhclProtos[9].is_mimic = true;
        world._vhclProtos[10].vp_normal = 0;
        world._vhclProtos[11].vp_normal = 999;
        Check(world.GetAbilityWrecks(scrap) == std::vector<int16_t>{1, 6, 8},
              "wrecks are every real, visible vehicle with a model");
        Check(world.GetAbilityCraftCount(scrap) == 0, "a scrap rain has no circling craft");
        scrap.spawn_vehicles = {4, 6, 500, -1};
        Check(world.GetAbilityWrecks(scrap) == std::vector<int16_t>{6}, "spawn_vehicle narrows the wrecks safely");
        scrap.spawn_vehicles.clear();

        world.ClearSpecialAbilityRuntime();
        groundEnemy._energy = groundEnemy._energy_max; // the raid wore it out
        const int scrapBefore = groundEnemy.hits;
        Check(world.CastSpecialAbility(4, 7, target), "scrap rain cast accepted");
        std::set<int16_t> fallen;
        bool falls = true;
        for (int i = 0; i < 1200 && !world._specialAbilityCasts.empty(); ++i)
        {
            world.UpdateSpecialAbilities();
            if (world._specialAbilityCasts.empty())
                break;
            for (const auto &strike : world._specialAbilityCasts.front().laserStrikes)
            {
                fallen.insert(strike.vehicle);
                falls = falls && strike.vehicle && strike.end.y > strike.start.y && strike.via.y == strike.start.y &&
                        strike.start.x == strike.end.x && strike.start.z == strike.end.z &&
                        strike.via.x == strike.start.x && strike.via.z == strike.start.z;
            }
        }
        Check(world._specialAbilityCasts.empty(), "the scrap rain ends by itself");
        Check(falls && fallen == std::set<int16_t>{1, 6, 8}, "wrecks of every kind fall vertically from the gate");
        Check(groundEnemy.hits > scrapBefore, "wrecks damage enemies when they land");
        Check(world._unitsList.size() == unitsBefore, "wrecks never become units");
        world._vhclProtos.assign(12, World::TVhclProto());
        Check(world.GetAbilityWrecks(scrap).empty(), "no usable vehicle gives an empty, safe pool");
        world._vhclModels = savedModels;
        world._frameTime = savedFrame;
        world._vhclProtos = savedProtos;
        world.ClearSpecialAbilityRuntime();
        world._specialAbilityDefs.erase(6);
        for (TestUnit *unit : {&groundEnemy, &airEnemy, &roboEnemy})
            unit->_energy = unit->_energy_max; // the next blocks need them alive
        // The missiles push flyers, and this world has no map size to keep one in place.
        airEnemy._position = airHome;
    }

    // Disabled profile: casting must fail and nothing changes.
    ability.enable_mask = 0;
    world._specialAbilityDefs[3] = ability;
    world.ClearSpecialAbilityRuntime();
    Check(world.CanCastSpecialAbility(4, 3, target) == NC_STACK_ypaworld::ABILITY_CAST_UNAVAILABLE,
          "ability disabled for owner cannot cast");

    {
        static TestUnit secondGround, thirdGround, outside, aboveEmitter;
        const auto groundOffset = vec3d(80.0, 0.0, 0.0);
        secondGround.Bind(world, center, 6, BACT_TYPES_TANK, target + groundOffset);
        thirdGround.Bind(world, center, 6, BACT_TYPES_TANK, target - groundOffset);
        outside.Bind(world, center, 6, BACT_TYPES_TANK, target + vec3d(280.0, 0.0, 0.0));
        airEnemy._position.y = -800.0;
        aboveEmitter.Bind(world, center, 6, BACT_TYPES_FLYER, target - vec3d::OY(1400.0));
        robo._owner = 5;
        robo.Revive();
        robo.EnergyLife() = 5000000;
        world._userRobo = nullptr;
        center.AddToViewMask(5);

        World::TSpecialAbilityProfile hijack;
        hijack.id = 5;
        hijack.enable_mask = 1u << 5;
        hijack.mode = World::SpecialAbilityMode::SignalHijack;
        hijack.ai_cast = true;
        hijack.duration = 2100;
        hijack.radius = 250.0f;
        hijack.height = 1250.0f;
        hijack.debuff.valid = true;
        hijack.debuff.profile_id = 11;
        hijack.debuff.duration = 750;
        hijack.debuff.mindcontrol = true;
        world._specialAbilityDefs[5] = hijack;
        world._timeStamp = 61000;
        ownUnit._owner = 5;
        thirdGround._owner = 5;
        world.UpdateSpecialAbilities();
        Check(world._specialAbilityCasts.empty(), "AI does not count aircraft above the emitter");
        thirdGround._owner = 6;
        world._specialAbilityAiThink[5] = 0;
        for (int i = 0; i < 10; ++i)
            world.UpdateSpecialAbilities();
        Check(world._specialAbilityCasts.size() == 1, "Black Sect AI casts at four eligible targets");
        Check(groundEnemy._owner == 5 && airEnemy._owner == 5 &&
              secondGround._owner == 5 && thirdGround._owner == 5,
              "area converts every eligible unit, including high aircraft");
        Check(roboEnemy._owner == 6 && outside._owner == 6 && neutralUnit._owner == 0 &&
              missileEnemy._owner == 6, "hijack excludes hosts, units outside the radius, neutrals and missiles");
        Check(aboveEmitter._owner == 6, "hijack excludes aircraft above the emitter");
        Check(groundEnemy._parent == &robo && airEnemy._parent == &groundEnemy &&
              secondGround._parent == &groundEnemy && thirdGround._parent == &groundEnemy &&
              airEnemy._commandID == groundEnemy._commandID &&
              secondGround._commandID == groundEnemy._commandID &&
              thirdGround._commandID == groundEnemy._commandID,
              "one impulse forms one squad led by the nearest captured unit");
        Check(ownUnit._parent != &groundEnemy, "hijack leaves existing allied units out of the new squad");
        world.ClearSpecialAbilityRuntime();
    }

    // energy_per_second: continuous ability area drain and continuous Debuff drain.
    {
        Engine::StringList lines = {
            "new_ability 10",
            "name = Rate_Storm",
            "mode = laser_storm",
            "count = 1",
            "interval = 500",
            "duration = 2000",
            "radius = 700",
            "blast_radius = 100",
            "height = 1000",
            "host_damage_mult = 0.25",
            "energy = 2000",
            "energy_per_second = 1000",
            "end"
        };
        std::map<int32_t, World::TSpecialAbilityProfile> parsed;
        ScriptParser::HandlersList handlers{
            new World::Parsers::SpecialAbilityProfileParser(&parsed)};
        Check(ScriptParser::ParseStringList(lines, handlers, ScriptParser::FLAG_NO_SCOPE_SKIP),
              "ability energy_per_second block parses");
        World::TSpecialAbilityProfile continuous = parsed[10];
        continuous.id = 10;
        continuous.enable_mask = 1u << 4;
        continuous.countdown = 0;
        continuous.cooldown = 0;
        world._specialAbilityDefs[10] = continuous;

        static TestHost rateRobo;
        static TestUnit rateEnemy;
        world.ClearSpecialAbilityRuntime();
        rateRobo.Bind(world, 4);
        world._userRobo = &rateRobo;
        rateEnemy.Bind(world, center, 6, BACT_TYPES_TANK, target + vec3d(40.0, 0.0, 0.0), 50000);
        rateEnemy._shield = 0;
        center.AddToViewMask(4);
        Check(world.CastSpecialAbility(4, 10, target), "continuous storm cast accepted");
        world._frameTime = 100;
        for (int i = 0; i < 6; ++i) {
            world._timeStamp += world._frameTime;
            world.UpdateSpecialAbilities();
        }
        Check(rateEnemy._energy == 49500,
              "storm energy_per_second drains the area continuously without pulse bursts");
        world.ClearSpecialAbilityRuntime();

        Engine::StringList debuffLines = {
            "new_debuff 20",
            "name = Rate_Burn",
            "energy = 2500",
            "energy_per_second = 5000",
            "tick_time = 1000",
            "duration = 5000",
            "end"
        };
        std::map<int32_t, World::TWeaponDebuffConfig> debuffs;
        ScriptParser::HandlersList debuffHandlers{
            new World::Parsers::DebuffProfileParser(&debuffs)};
        Check(ScriptParser::ParseStringList(debuffLines, debuffHandlers,
                                            ScriptParser::FLAG_NO_SCOPE_SKIP),
              "debuff energy_per_second block parses");
        static TestUnit rateTarget;
        rateTarget.Bind(world, center, 6, BACT_TYPES_TANK, target + vec3d(0.0, 0.0, 40.0), 50000);
        rateTarget._shield = 0;
        rateTarget._clock = 0;
        rateTarget.ApplyDebuff(debuffs[20], &groundEnemy);
        update_msg debuffFrame{};
        debuffFrame.frameTime = 100;
        for (int i = 0; i < 10; ++i) {
            rateTarget._clock += 100;
            rateTarget.UpdateActiveDebuff(&debuffFrame);
        }
        Check(rateTarget._energy == 45000,
              "debuff energy_per_second drains continuously and replaces tick energy");
        rateTarget.ClearActiveDebuff();

        center.buildings_health.fill(255);
        double buildingRemainder = 0.0;
        yw_arg129 buildingArg{};
        buildingArg.unit = &groundEnemy;
        buildingArg.pos = target;
        world.ApplyBuildingContinuousEnergyDamage(
            center, 0, 0, 400.0, &buildingRemainder, &buildingArg);
        Check(center.buildings_health.At(0, 0) == 255,
              "fractional building energy_per_second damage waits for a whole health step");
        world.ApplyBuildingContinuousEnergyDamage(
            center, 0, 0, 400.0, &buildingRemainder, &buildingArg);
        Check(center.buildings_health.At(0, 0) == 254,
              "building energy_per_second damage keeps fractional progress between frames");
        world._userRobo = nullptr;
    }

    System::IniConf::GameSpecialAbilities.Value = false;

    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
