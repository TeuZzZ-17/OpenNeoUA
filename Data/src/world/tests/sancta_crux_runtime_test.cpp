// Runtime checks for the Taerkasten Sancta Crux special ability:
// cast state, spherical strike damage (ground/air/robo/buildings), impact
// bursts and friendly/neutral/missile exclusions.
#include "game/yw.h"
#include "world/parsers.h"
#include "nucleus/bitmap.h"
#include "game/ypabact.h"
#include "game/yparobo.h"
#include "game/ypabact_internal.h"
#include "common/env.h"
#include "../../system/inivals.h"
#include <cmath>
#include <cstdio>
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

    // Simple ground plane: y = 0.
    void ypaworld_func136(ypaworld_arg136 *q) override
    {
        ++traces;
        if (!q) return;
        q->isect = false;
        if (q->vect.y <= 0.0f) return;
        const float t = -q->stPos.y / q->vect.y;
        if (t < 0.0f || t > 1.0f) return;
        q->tVal = t;
        q->isectPos = q->stPos + q->vect * t;
        q->isect = true;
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
    ability.count_min = ability.count_max = 1;
    ability.blast_radius = 250.0f;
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
    if (!world._specialAbilityCasts.empty())
        Check(!world._specialAbilityCasts.front().sanctaImpacts.empty(), "impact bursts are active");
    Check(groundEnemy.hits >= 2, "ground enemy hit continuously");
    Check(airEnemy.hits >= 2, "airborne enemy hit continuously");
    Check(roboEnemy.hits >= 2, "enemy Host Station hit continuously");
    Check(groundEnemy.lastDamage == 2000, "ground unit takes full light damage per pulse");
    Check(airEnemy.lastDamage > 0 && airEnemy.lastDamage < 2000, "air unit receives spherical falloff");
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
    if (!world._specialAbilityCasts.empty())
        Check(world._specialAbilityCasts.front().sanctaImpacts.empty(), "impact bursts expire after 750 ms");
    for (int i = 0; i < 160; ++i)
    {
        world._timeStamp += world._frameTime;
        world.UpdateSpecialAbilities();
    }
    Check(world._specialAbilityCasts.empty(), "cast expires safely after its closing tail");

    // Visual-only profile: beam and impacts continue without dealing any damage.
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
        Check(!world._specialAbilityCasts.empty() &&
              !world._specialAbilityCasts.front().sanctaImpacts.empty(),
              "visual-only impacts still spawn");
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
        Check(!world._specialAbilityCasts.empty() &&
              world._specialAbilityCasts.front().sanctaImpacts.empty(),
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
        edgeLight.count_min = edgeLight.count_max = 1;
        edgeLight.blast_radius = 55.0f;
        world._specialAbilityDefs[3] = edgeLight;
        Check(world.CastSpecialAbility(4, 3, target + vec3d(230, 0, 0)), "edge cast accepted");
        for (int i = 0; i < 10; ++i)
        {
            world._timeStamp += world._frameTime;
            world.UpdateSpecialAbilities();
        }
        Check(center.buildings_health.At(2, 1) == 253, "beam damages building footprint near its edge");
        Check(center.buildings_health.At(1, 1) == 255, "beam leaves the next building alone");
        Check(!world._specialAbilityCasts.front().sanctaImpacts.empty(), "structure-only strike still shows its impact");
        world.ClearSpecialAbilityRuntime();
    }

    // Electric Storm uses the same impact sphere and sector protection.
    {
        auto electric = ability;
        electric.id = 4;
        electric.mode = World::SpecialAbilityMode::ElectricStorm;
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

    System::IniConf::GameSpecialAbilities.Value = false;

    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
