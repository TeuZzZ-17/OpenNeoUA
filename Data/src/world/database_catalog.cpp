// Database/Workshop catalog: entries, unlock state and stats collected from the prototypes.
#include "database_catalog.h"
#include "game/yw.h"
#include "world/protos.h"
#include "world/tools.h"
#include "game/ypagun.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <utility>

namespace World { namespace Database {
namespace {

bool Valid(int id, size_t count) { return id >= 0 && static_cast<size_t>(id) < count; }

bool EligibleVehicle(const TVhclProto &p) { return p.Index >= 0; }
bool EligibleBuilding(const TBuildingProto &p) { return p.Index >= 0; }

void AddVersus(Card &card, const TVhclProto &v)
{
    const std::pair<const char *, int> values[] = {
        {"tank", v.job_fighttank}, {"helicopter", v.job_fighthelicopter},
        {"flyer", v.job_fightflyer}, {"robo", v.job_fightrobo},
        {"plane", v.job_fightplane}, {"cruiser", v.job_fightcruiser},
        {"glider", v.job_fightglider}, {"zeppelin", v.job_fightzeppelin},
        {"ufo", v.job_fightufo}, {"car", v.job_fightcar}, {"gun", v.job_fightgun}
    };
    const bool defined[] = {v.job_fighttank_defined, v.job_fighthelicopter_defined,
        v.job_fightflyer_defined, v.job_fightrobo_defined, v.job_fightplane_defined,
        v.job_fightcruiser_defined, v.job_fightglider_defined, v.job_fightzeppelin_defined,
        v.job_fightufo_defined, v.job_fightcar_defined, v.job_fightgun_defined};
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); ++i)
        if (defined[i] && values[i].second >= 0 && values[i].second <= 10)
        {
            auto existing = std::find_if(card.versus.begin(), card.versus.end(),
                [&](const std::pair<std::string, int> &entry) { return entry.first == values[i].first; });
            if (existing == card.versus.end())
                card.versus.emplace_back(values[i].first, values[i].second);
            else
                existing->second = std::max(existing->second, values[i].second);
        }
}

void AddArmament(Card &card, const TVhclProto &vehicle, const std::vector<TWeapProto> &weapons,
                 const std::vector<TVhclProto> &vehicles, std::set<int> &visited)
{
    if (!visited.insert(static_cast<int>(&vehicle - vehicles.data())).second)
        return;

    AddVersus(card, vehicle);
    auto addWire = [&](NC_STACK_skeleton *wire) {
        if (wire && std::find(card.weaponWires.begin(), card.weaponWires.end(), wire) == card.weaponWires.end())
            card.weaponWires.push_back(wire);
    };
    auto add = [&](int id) {
        if (id <= 0 || !Valid(id, weapons.size()) || weapons[id].disable_database || std::find(card.weapons.begin(), card.weapons.end(), id) != card.weapons.end())
            return;
        card.weapons.push_back(id);
        addWire(weapons[id].wireframe);
    };
    add(vehicle.weapon);
    for (int id : vehicle.extra_weapons)
        if (id > 0) add(id);
    if (vehicle.mgun_set)
    {
        add(vehicle.mgun);
        addWire(vehicle.mgun_wireframe);
    }
    if (vehicle.radial_shot_enable) add(vehicle.radial_shot_weapon);
    if (vehicle.orbiter_weapon > 0) add(vehicle.orbiter_weapon); // OpenNeoUA Orbiter guardians

    auto mounts = [&](const std::vector<TRoboGun> &guns) {
        for (const TRoboGun &gun : guns)
            if (Valid(gun.robo_gun_type, vehicles.size()) && vehicles[gun.robo_gun_type].Index >= 0)
                AddArmament(card, vehicles[gun.robo_gun_type], weapons, vehicles, visited);
    };
    mounts(vehicle.unit_guns);
    if (vehicle.RoboProto) mounts(vehicle.RoboProto->guns);
}

std::string DisplayClass(const std::string &name)
{
    if(!StriCmp(name,"robo"))return "Host Station";
    if(!StriCmp(name,"kraftwerk"))return "Power Station";
    if(!StriCmp(name,"defcenter"))return "Flak Station";
    if(!StriCmp(name,"radar"))return "Radar Station";
    if(!StriCmp(name,"sector"))return "Sector";
    return name;
}


// The adapter is the only layer that knows engine prototypes. The numerical
// model is independent of assets, renderer and runtime actors.
namespace SR = StaticRating;

double Positive(double value) { return std::isfinite(value) ? std::max(0.0, value) : 0.0; }
double Fraction(double value) { return std::min(1.0, Positive(value)); }
double Seconds(double ms) { return Positive(ms) / 1000.0; }
double Average(double a, double b) { return (Positive(a) + Positive(b)) * .5; }

const VehicleCombatClass TargetClasses[SR::TargetCount] = {
    VEHICLE_COMBAT_CLASS_HELI, VEHICLE_COMBAT_CLASS_TANK, VEHICLE_COMBAT_CLASS_CAR,
    VEHICLE_COMBAT_CLASS_PLANE, VEHICLE_COMBAT_CLASS_GLIDER, VEHICLE_COMBAT_CLASS_ZEPPELIN,
    VEHICLE_COMBAT_CLASS_UFO, VEHICLE_COMBAT_CLASS_CRUISER, VEHICLE_COMBAT_CLASS_ROBO,
    VEHICLE_COMBAT_CLASS_GUN
};

bool Air(VehicleCombatClass c)
{
    return c == VEHICLE_COMBAT_CLASS_HELI || c == VEHICLE_COMBAT_CLASS_PLANE ||
           c == VEHICLE_COMBAT_CLASS_GLIDER || c == VEHICLE_COMBAT_CLASS_ZEPPELIN ||
           c == VEHICLE_COMBAT_CLASS_UFO || c == VEHICLE_COMBAT_CLASS_CRUISER;
}

double Connection(const TWeapProto &w, VehicleCombatClass c)
{
    const bool air = Air(c);
    // These are reference scenario assumptions, not measured hit probabilities.
    if (w.IsKamikaze()) return .8;
    if (w.IsVerticalBomb()) return .85;
    if (w.IsBombClass() || w.IsArtilleryShell() || w.IsDownwardLaser())
        return air ? 0.0 : (w.IsGuidedBomb() ? .85 : .7);
    if (w.IsAntiAirMissile())
    {
        if (c == VEHICLE_COMBAT_CLASS_TANK || c == VEHICLE_COMBAT_CLASS_CAR)
            return 0.0;
        return w.HasDisabledHoming() ? (air ? .55 : .8) : .9;
    }
    if (w.IsOrbiter() || w.IsLaser()) return .9;
    if (w._weaponFlags & TWeapProto::WEAPON_FLAG_TARGETED)
        return w.HasDisabledHoming() ? (air ? .55 : .8) : .9;
    if (w._weaponFlags & TWeapProto::WEAPON_FLAG_GRENADE) return air ? .25 : .65;
    return air ? .55 : .8;
}

void AddEffect(SR::Weapon &weapon, const TWeaponDebuffConfig &effect, double hitShare = 1, bool blast = false)
{
    if (!effect.valid || effect.duration <= 0) return;
    SR::Status e;
    e.id = effect.profile_id;
    e.duration = Seconds(effect.duration);
    e.tick = std::max(.02, Seconds(effect.tick_time));
    // The game applies percentage DOT to target max HP, not carrier HP.
    if (effect.energy.defined)
        e.damage = Positive(effect.energy.value) * (effect.energy.percent ? 400.0 : 1.0);
    if (effect.energy_per_second.defined && Positive(effect.energy_per_second.value) > 0)
    {
        const double perSecond = Positive(effect.energy_per_second.value) *
                                 (effect.energy_per_second.percent ? 400.0 : 1.0);
        e.damage = perSecond * e.tick;
    }
    const double firing = std::max({Fraction(effect.damage_malus), Fraction(effect.shot_time_malus),
                                   Fraction(effect.mgun_shot_time_malus), effect.stun && effect.stun_unit_fire ? 1.0 : 0.0});
    const double movement = std::max({Fraction(effect.force_malus), Fraction(effect.maxrot_malus),
                                     effect.stun ? Fraction(1.0 - effect.stun_motion_level) : 0.0});
    e.shieldMalus = Fraction(effect.shield_malus);
    const double regen = Fraction(effect.regen_malus);
    e.severity = effect.mindcontrol ? 1.0 : 1.0 - (1.0 - .65 * firing) * (1.0 - .35 * movement) * (1.0 - .5 * regen);
    if (effect.stun && effect.stun_unit_fire && effect.stun_motion_level <= 0) e.severity = 1.0;
    e.stacks = std::max(1, effect.stack_max);
    e.hostAllowed = effect.allow_on_host_station;
    e.deathSpawn.assign(effect.death_spawn.vehicles.begin(), effect.death_spawn.vehicles.end());
    e.deathCount = effect.death_spawn.count;
    e.hitShare = hitShare;
    e.blast = blast;
    if (e.severity > 0 || e.shieldMalus > 0 || e.damage > 0 || !e.deathSpawn.empty()) weapon.effects.push_back(e);
}

SR::Model BuildRatingModel(const NC_STACK_ypaworld &world)
{
    SR::Model model;
    const auto &weapons = world.GetWeaponsProtos();
    const auto &vehicles = world.GetVhclProtos();
    const auto &buildings = world.GetBuildProtos();
    model.weapons.resize(weapons.size());
    model.units.resize(vehicles.size());
    model.buildings.resize(buildings.size());
    for (size_t id = 1; id < weapons.size(); ++id)
    {
        const auto &w = weapons[id];
        auto &out = model.weapons[id];
        out.valid = (w._weaponFlags & TWeapProto::WEAPON_FLAG_PROJECTILE) != 0;
        if (!out.valid) continue;
        out.suicide = w.IsKamikaze();
        out.laser = w.IsLaser();
        out.orbiter = w.IsOrbiter();
        out.artillery = w.IsArtilleryShell();
        const int laserTickMs = w.laser_energy_tick_time > 0 ? w.laser_energy_tick_time : 250;
        const auto laserTick = w.GetLaserTickEnergy();
        out.baseDamage = out.laser ? laserTick.base : Positive(w.energy);
        out.energyScale = Positive(w.energy_all);
        const bool blast = !out.laser && w.blast_radius > 0 && w.blast_energy > 0;
        // Catalog power is intrinsic: per-class energy modifiers belong to combat only.
        // Direct victim is excluded from the blast pass; splash counts nearby units.
        out.direct = out.laser ? laserTick.base : (w.energy > 0 ? w.energy : blast ? w.blast_energy : 0);
        out.splash = blast ? .35 * Fraction(w.blast_radius / 300.0) * w.blast_energy : 0;
        if (!out.laser)
        {
            out.directPush = ConfiguredPushDistance(w.push);
            if (w.blast_radius > 0)
            {
                out.blastPush = ConfiguredPushDistance(w.blast_push);
                const double midpointFalloff = BlastPushFalloffFactor(w.blast_radius * .5f, w.blast_radius, w.blast_falloff);
                out.blastPushCoverage = .35 * Fraction(w.blast_radius / 300.0) * midpointFalloff * midpointFalloff;
            }
        }
        for (size_t i = 0; i < SR::TargetCount; ++i)
            out.reach[i] = Connection(w, TargetClasses[i]);
        out.interval = Seconds(std::max(1, w.ShotTime(true)));
        out.burstShots = w.salve_shots;
        out.burstDelay = Seconds(w.SalveDelay(true));
        out.rampInterval = Seconds(w.ramp_up_max_shot_time);
        out.rampTime = Seconds(w.ramp_up_time);
        if (out.laser)
        {
            out.interval = Seconds(laserTickMs);
            out.burstShots = 0;
            out.rampTime = 0;
            out.laserIncrement = laserTick.increment;
            out.laserCap = laserTick.cap;
        }
        if (out.artillery)
        {
            out.interval = w.artillery_shell_barrage_shots > 0 && w.artillery_shell_max_range > 0 ?
                Seconds(((w.artillery_shell_barrage_cooldown > 0 ? w.artillery_shell_barrage_cooldown : 10000) +
                    (w.artillery_shell_barrage_shots - 1.0) * Positive(w.artillery_shell_barrage_shot_time)) /
                    w.artillery_shell_barrage_shots) : 0;
            out.burstShots = 0;
            out.rampTime = 0;
        }
        if (w.cluster.IsActive() && Valid(w.cluster.weapon_id, weapons.size()) &&
            (weapons[w.cluster.weapon_id]._weaponFlags & TWeapProto::WEAPON_FLAG_PROJECTILE))
        {
            int lo = 0, hi = 0;
            w.cluster.GetCountRange(lo, hi);
            out.cluster = w.cluster.weapon_id;
            out.clusterCount = Average(lo, hi);
            out.clusterGenerations = w.cluster.generations;
            out.clusterRetargets = w.cluster.target_radius > 0 &&
                (weapons[w.cluster.weapon_id]._weaponFlags & TWeapProto::WEAPON_FLAG_TARGETED) &&
                !weapons[w.cluster.weapon_id].HasDisabledHoming();
            // Timed splits replace the parent. Impact-triggered splits can occur
            // after the initial impact and retain a direct hit contribution.
            out.clusterReplacesParent = w.cluster.trigger_time > 0;
        }
        out.jumps = out.laser ? (w.laser_chain_allow ? w.laser_chain_max_jumps : 0) : (w.chain.allow ? w.chain.max_jumps : 0);
        out.jumpRadius = out.laser ? w.laser_chain_radius : w.chain.radius;
        out.jumpMultiplier = out.laser ? w.laser_chain_energy_mult : w.chain.energy_mult;
        out.penetration = w.armor_penetration_targets;
        out.energyCost = !out.laser && !out.artillery && w.weapon_energy_cost_defined ? Positive(w.weapon_energy_cost) / 100.0 : 0;
        AddEffect(out, w.debuff);
        // A zero-damage area weapon can still apply an area debuff. When no
        // direct debuff is authored the primary victim can receive it too.
        if (!out.laser && w.blast_radius > 0)
            AddEffect(out, w.blast_debuff, w.debuff.valid ? .35 * Fraction(w.blast_radius / 300.0) : 1.0, true);
        if (w.delay_time > 0) AddEffect(out, w.delay_time_debuff);
    }
    for (size_t id = 1; id < vehicles.size(); ++id)
    {
        const auto &v = vehicles[id];
        auto &out = model.units[id];
        out.valid = v.Index >= 0;
        if (!out.valid) continue;
        const bool gun = v.model_id == BACT_TYPES_GUN;
        int gunType = NC_STACK_ypagun::GUN_TYPE_REAL;
        if (gun)
        {
            const auto param = v.initParams.find(NC_STACK_ypagun::GUN_ATT_FIRETYPE);
            if (param != v.initParams.end() && !param->second.Skip)
            {
                auto copy = param->second;
                gunType = copy.Get<int32_t>();
            }
        }
        out.mobile = !gun;
        out.host = v.model_id == BACT_TYPES_ROBO;
        out.hp = Positive(v.energy);
        out.shield = v.shield;
        out.dodgeChance = v.dodge_chance;
        double forceMultiplier = 1.0;
        const auto addStats = [&out, &forceMultiplier](const TVehicleBuffConfig &buff) {
            if (!buff.valid) return;
            out.hp *= buff.hp_multiplier;
            out.shield *= buff.shield_multiplier;
            forceMultiplier *= buff.force_multiplier;
            out.buffShotTimeMultiplier *= buff.shot_time_multiplier;
            out.dodgeChance += buff.dodge_chance;
        };
        for (const auto &buff : v.buffs) addStats(buff);
        for (const auto &[id, buff] : world._buffProfiles)
            if (buff.born_owner > 0 && v.disable_enable_bitmask == (1u << buff.born_owner) &&
                std::find(v.buff_ids.begin(), v.buff_ids.end(), id) == v.buff_ids.end())
                addStats(buff);
        // Approximate time spent damaged by the fraction of hull below the
        // runtime threshold. The actual damage history is encounter-dependent.
        if (v.damaged_fx.threshold.defined && out.hp > 0)
            out.damagedFraction = Fraction(v.damaged_fx.threshold.percent ? v.damaged_fx.threshold.value / 100.0 :
                                           v.damaged_fx.threshold.value / out.hp);
        out.damagedPrimary = v.damaged_shot_time_malus;
        out.damagedMgun = v.damaged_mgun_shot_time_malus;
        out.force = v.force * forceMultiplier; out.mass = v.mass; out.drag = v.airconst; out.turn = v.maxrot;
        if (v.model_id == BACT_TYPES_BACT || v.model_id == BACT_TYPES_FLYER || v.model_id == BACT_TYPES_UFO)
            out.verticalForceMult = v.vertical_force_mult;
        out.radar = static_cast<uint8_t>(v.radar); // same type as runtime _radar
        out.disposable = v.kill_after_shot != 0;
        out.smart = v.weapon_ai_switch_mode == TVhclProto::WEAPON_AI_SWITCH_MODE_SMART;
        out.invulnerable = v.HasInvulnerableBuff();
        out.invisible = v.HasInvisibleBuff();
        for (const auto &buff : v.buffs)
            if (buff.valid && buff.deflect_charges > 0)
            {
                // Runtime takes the first deflect profile's return configuration.
                if (out.deflectCharges <= 0)
                {
                    out.deflectReturns = buff.deflect_to_enemy;
                    out.deflectWeapon = buff.deflect_weapon;
                }
                out.deflectCharges += buff.deflect_charges;
                out.deflectThreshold = std::max(out.deflectThreshold, Positive(buff.deflect_max_energy));
                const double recharge = Seconds(buff.stacks_recharge_time);
                if (recharge > 0 && (out.deflectRecharge <= 0 || recharge < out.deflectRecharge)) out.deflectRecharge = recharge;
            }
        if (v.model_id != BACT_TYPES_ROBO && (!gun || gunType == NC_STACK_ypagun::GUN_TYPE_POWER) &&
            v.power > 0 && v.power_radius_xyz.x > 0 && v.power_radius_xyz.z > 0)
        {
            out.power = v.power;
            // Relative coverage of the authored healing/drain ellipse. The engine
            // takes the strongest generator, not the sum of overlapping fields.
            out.powerCoverage = std::min(1.0, std::sqrt(Positive(v.power_radius_xyz.x) * Positive(v.power_radius_xyz.z)) / 300.0);
            if (v.power_falloff) out.powerCoverage *= .8;
        }
        if (!gun || gunType == NC_STACK_ypagun::GUN_TYPE_REAL)
        {
            for (size_t slot = 0; slot <= v.extra_weapons.size(); ++slot)
            {
                const int weapon = slot == 0 ? v.weapon : v.extra_weapons[slot - 1];
                if (weapon <= 0 || !Valid(weapon, model.weapons.size()) || !model.weapons[weapon].valid) continue;
                int lo = 0, hi = 0;
                v.GetWeaponProjectileCountRange(static_cast<int>(slot), lo, hi);
                out.primary.push_back({weapon, Average(lo, hi)});
            }
        }
        if ((!gun || gunType == NC_STACK_ypagun::GUN_TYPE_PROTO) && (v.mgun_set ? v.mgun >= 0 : v.mgun_shot_time > 0))
        {
            if (v.mgun_energy_set) out.mgunDamage = Positive(v.mgun_energy);
            else out.mgunDps = Positive(v.gun_power);
            const int cadence = v.mgun_set && Valid(v.mgun, weapons.size()) ? weapons[v.mgun].ShotTime(true) :
                (v.mgun_shot_time_user > 0 ? v.mgun_shot_time_user : v.mgun_shot_time);
            out.mgunInterval = Seconds(std::max(20, cadence));
            out.mgunEnergyCost = v.mgun_fire_energy_cost_defined ? Positive(v.mgun_fire_energy_cost) / 100.0 : 0;
        }
        if (v.radial_shot_enable && v.radial_shot_weapon > 0 && v.radial_shot_shots > 0 &&
            (v.radial_shot_mode == 1 || v.radial_shot_trigger_radius > 0))
        {
            out.radialWeapon = v.radial_shot_weapon;
            out.radialAtDeath = v.radial_shot_mode == 1;
            out.radialCount = v.radial_shot_shots;
            out.radialInterval = Seconds((v.radial_shot_interval > 0 ? v.radial_shot_interval : 1000) +
                (v.radial_shot_fire_mode == 1 ? (v.radial_shot_shots - 1.0) * (v.radial_shot_sequence_delay > 0 ? v.radial_shot_sequence_delay : 100) : 0));
        }
        if (v.orbiter_weapon > 0 && Valid(v.orbiter_weapon, weapons.size()) && weapons[v.orbiter_weapon].IsOrbiter())
        {
            const auto &o = weapons[v.orbiter_weapon].orbiter;
            out.orbiterWeapon = v.orbiter_weapon;
            out.orbiterCount = Average(o.count_min, o.count_max);
            out.orbiterStrikes = Average(o.strike_count_min, o.strike_count_max);
            out.orbiterStrikeMin = o.strike_count_min;
            out.orbiterStrikeMax = o.strike_count_max;
            if (o.strike_mode == TWeaponOrbiterConfig::STRIKE_ONE_BY_ONE)
                out.orbiterLaunchInterval = Seconds(std::max(1, weapons[v.orbiter_weapon].shot_time));
            out.orbiterMultiplier = o.strike_energy_mult;
            out.orbiterInterval = Seconds(Average(o.respawn_time_min, o.respawn_time_max) + Positive(o.fade_in) +
                Average(o.strike_first_delay_min, o.strike_first_delay_max) +
                std::max(0.0, out.orbiterStrikes - 1) * Average(o.strike_interval_min, o.strike_interval_max));
            out.orbiterInterval = std::max(.02, out.orbiterInterval);
        }
        auto addMount = [&](const TRoboGun &mount, bool hostGun) {
            const int gunId = mount.robo_gun_type;
            const bool protects = mount.protect && Valid(gunId, vehicles.size()) &&
                                  !vehicles[gunId].disable_collision;
            out.mounts.push_back({gunId, protects, hostGun});
        };
        for (const auto &mount : v.unit_guns) addMount(mount, out.host);
        if (v.RoboProto)
            for (const auto &mount : v.RoboProto->guns) addMount(mount, true);
        if (v.spawn_units && !v.spawn_vehicle.empty())
        {
            out.spawn.assign(v.spawn_vehicle.begin(), v.spawn_vehicle.end());
            out.spawnCount = std::max(1, v.spawn_count);
            out.spawnCap = std::max(1, v.spawn_max_active);
            out.spawnInterval = Seconds(v.spawn_interval > 0 ? v.spawn_interval : 5000);
        }
        if (v.at_death_spawn_units)
        {
            out.deathSpawn.assign(v.at_death_spawn.vehicles.begin(), v.at_death_spawn.vehicles.end());
            out.deathCount = v.at_death_spawn.count;
        }
        out.deathDamage = v.at_death_energy;
        out.deathRadius = v.at_death_energy_radius;
        out.pushResistance = gun ? 0 : v.push_resistance;
        if (v.at_death_push_radius > 0)
        {
            const float falloff = BlastPushFalloffFactor(v.at_death_push_radius * .5f, v.at_death_push_radius, v.at_death_push_falloff);
            out.deathPush = ConfiguredPushDistance(v.at_death_push_force * falloff) *
                Fraction(v.at_death_push_radius / 300.0);
        }
    }
    for (size_t id = 1; id < buildings.size(); ++id)
    {
        const auto &b = buildings[id];
        auto &out = model.buildings[id];
        out.valid = b.Index >= 0;
        if (!out.valid) continue;
        out.power = b.ModelID == 1 ? b.Power : 0;
        for (const auto &mount : b.Guns)
        {
            if (!mount.VhclID) break;
            out.mounts.push_back({mount.VhclID, false});
        }
        // Energy is the build cost, not structure HP. Actual brick HP/shields
        // are SET-dependent. Do not invent a durability value from the price.
    }
    return model;
}

}

std::string EntryName(const NC_STACK_ypaworld &world, int category, int id)
{
    const auto &name = category == Vehicle ? world.GetVhclProtos()[id].name : world.GetBuildProtos()[id].Name;
    return name.empty() ? std::string(category == Vehicle ? "Vehicle #" : "Building #") + std::to_string(id) : name;
}

bool EntryNameLess(const NC_STACK_ypaworld &world, int category, int a, int b)
{
    auto key = [&](int id) { auto name = EntryName(world, category, id);
        for (char &c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return name;
    };
    const auto x = key(a), y = key(b);
    return x == y ? a < b : x < y;
}

struct Catalog::Model
{
    StaticRating::Model data;
    StaticRating::Scale scale;
    std::map<int, StaticRating::Raw> base[3];
    std::map<int, double> scores[3];
};

void Catalog::Build(NC_STACK_ypaworld &world)
{
    for (auto &entries : entries_) entries.clear();
    const auto &vehicles = world.GetVhclProtos();
    for (size_t id = 1; id < vehicles.size(); ++id)
        if (EligibleVehicle(vehicles[id])) entries_[Vehicle].push_back(static_cast<int>(id));
    const auto &buildings = world.GetBuildProtos();
    for (size_t id = 1; id < buildings.size(); ++id)
        if (EligibleBuilding(buildings[id])) entries_[Building].push_back(static_cast<int>(id));
    for (int category : {Vehicle, Building})
        std::sort(entries_[category].begin(), entries_[category].end(), [&](int a, int b) {
            return EntryNameLess(world, category, a, b);
        });
    model_ = std::make_shared<Model>();
    model_->data = BuildRatingModel(world);
    for (int category : {Vehicle, Building})
        for (size_t idx = 1; idx < (category == Vehicle ? model_->data.units.size() : model_->data.buildings.size()); ++idx)
        {
            const int id = static_cast<int>(idx);
            if (!(category == Vehicle ? model_->data.units[idx].valid : model_->data.buildings[idx].valid)) continue;
            const auto raw = category == Vehicle ? model_->data.Vehicle(id) : model_->data.Building(id);
            model_->base[category][id] = raw;
        }
    // Fit the unmodified roster before applying the display filter. Explicitly
    // hiding a vehicle must not change its contribution or recalibrate scores.
    std::vector<SR::Raw> roster;
    for (int category : {Vehicle, Building})
        for (int id : entries_[category])
            if (category == Vehicle ? (vehicles[id].type_icon != static_cast<uint32_t>('I') && (!vehicles[id].name.empty() || vehicles[id].type_icon_defined)) :
                (buildings[id].TypeIcon != static_cast<uint32_t>('I') && (!buildings[id].Name.empty() || buildings[id].type_icon_defined)))
                roster.push_back(model_->base[category].at(id));
    model_->scale = SR::Scale::Fit(roster);
    for (int category : {Vehicle, Building})
        for (const auto &entry : model_->base[category])
        {
            auto ratings = model_->scale.Rate(entry.second);
            for (double &r : ratings) r = SR::Blocks(r);
            model_->scores[category][entry.first] = SR::Blocks(SR::Score(ratings));
        }
    auto &listedVehicles = entries_[Vehicle];
    listedVehicles.erase(std::remove_if(listedVehicles.begin(), listedVehicles.end(),
        [&](int id) { return vehicles[id].disable_database; }), listedVehicles.end());
    auto &listedBuildings = entries_[Building];
    listedBuildings.erase(std::remove_if(listedBuildings.begin(), listedBuildings.end(),
        [&](int id) { return buildings[id].disable_database; }), listedBuildings.end());
}

const std::vector<int> &Catalog::Entries(int category) const
{
    static const std::vector<int> empty;
    return category >= 0 && category < 3 ? entries_[category] : empty;
}

double Catalog::BaseScore(int category, int id) const
{
    if (!model_ || category < 0 || category >= 3)
        return 0;
    const auto found = model_->scores[category].find(id);
    return found == model_->scores[category].end() ? 0 : found->second;
}

Card Catalog::Describe(const NC_STACK_ypaworld &world, int category, int id,
                       const Overlay *overlay) const
{
    Card card;
    if (!model_ || (category != Vehicle && category != Building) || model_->base[category].count(id)==0)
        return card;
    card.valid = true;
    const auto &vehicles = world.GetVhclProtos();
    const auto &weapons = world.GetWeaponsProtos();
    std::set<int> visited;
    Workshop::VehicleLevels vehicleLevels;
    Workshop::BuildingLevels buildingLevels;
    if (category == Vehicle)
    {
        const auto &vehicle = vehicles[id];
        card.name = EntryName(world, category, id);
        card.description = vehicle.description;
        card.className = DisplayClass(vehicle.script_class);
        card.icon = vehicle.type_icon;
        card.purchaseCost = vehicle.purchase_cost;
        card.productionCost = vehicle.production_cost_defined ? vehicle.production_cost : -1;
        card.healingPower = Workshop::PowerValue(model_->data.units[id].power, overlay && overlay->vehicles.count(id) ? overlay->vehicles.at(id).Get(Workshop::Stat::Radar) : 0);
        card.guardians = vehicle.spawn_units ? std::max(1, vehicle.spawn_max_active) : 0;
        card.guns = static_cast<int>(vehicle.unit_guns.size() + (vehicle.RoboProto ? vehicle.RoboProto->guns.size() : 0));
        AddArmament(card, vehicle, weapons, vehicles, visited);
        if (overlay)
        {
            const auto levels = overlay->vehicles.find(id);
            if (levels != overlay->vehicles.end())
                vehicleLevels = levels->second;
        }
    }
    else
    {
        const auto &building = world.GetBuildProtos()[id];
        card.name = EntryName(world, category, id);
        card.description = building.description;
        card.className = DisplayClass(building.script_class);
        card.icon = building.TypeIcon;
        card.productionCost = building.production_cost_defined ? building.production_cost : -1;
        card.healingPower = Workshop::PowerValue(model_->data.buildings[id].power, overlay && overlay->buildings.count(id) ? overlay->buildings.at(id).Get(Workshop::Stat::Radar) : 0);
        for (const auto &gun : building.Guns)
        {
            if (!gun.VhclID)
                break;
            if (Valid(gun.VhclID, vehicles.size()))
            {
                ++card.guns;
                AddArmament(card, vehicles[gun.VhclID], weapons, vehicles, visited);
            }
        }
        if (overlay)
        {
            const auto levels = overlay->buildings.find(id);
            if (levels != overlay->buildings.end())
            {
                buildingLevels = levels->second;
            }
        }
    }

    namespace SR = StaticRating;
    const auto found = model_->base[category].find(id);
    if (found == model_->base[category].end()) return card;
    const auto &rawBase = found->second;
    const auto *gunLevels = overlay ? &overlay->vehicles : nullptr;
    const auto rawCurrent = overlay ? (category == Vehicle ? model_->data.Vehicle(id, vehicleLevels, gunLevels) :
                                                          model_->data.Building(id, buildingLevels)) : rawBase;
    const auto base = model_->scale.Rate(rawBase);
    const auto current = model_->scale.Rate(rawCurrent);
    const Metric rows[] = {Metric::Attack, Metric::Defense, Metric::Agility, Metric::Radar, Metric::Power, Metric::Control};
    using Workshop::Stat;
    const Stat axisStat[] = {Stat::Attack, Stat::Defense, Stat::Speed, Stat::Radar, Stat::Radar, Stat::Attack};
    const auto progressBase = overlay && category == Vehicle ? model_->data.Vehicle(id, {}, gunLevels) : rawBase;
    auto measure = [&](Stat stat, int level) {
        Workshop::VehicleLevels v;
        Workshop::BuildingLevels b;
        v.Set(stat, level); b.Set(stat, level);
        return category == Vehicle ? model_->data.Vehicle(id, v, gunLevels) : model_->data.Building(id, b);
    };
    auto levelOf = [&](Stat stat) { return category == Vehicle ? vehicleLevels.Get(stat) : buildingLevels.Get(stat); };
    // Replay purchased levels against raw capability, not a rounded/clipped delta.
    // Each real improvement earns exactly one block; no purchase can jump over a block.
    std::array<std::vector<SR::Raw>, SR::AxisCount> steps;
    if (overlay)
        for (Stat stat : {Stat::Attack, Stat::Defense, Stat::Speed, Stat::Radar})
            for (int level = 1; level <= levelOf(stat); ++level)
            {
                const auto raw = measure(stat, level);
                for (size_t i = 0; i < SR::AxisCount; ++i)
                    if (axisStat[i] == stat) steps[i].push_back(raw);
            }
    const auto displayed = SR::Progress(model_->scale, progressBase, steps);
    card.scoreReady = true;
    card.hasOffense = displayed[SR::Offense] > 0;
    card.attackUpgradeable = rawCurrent.attackUpgradeable;
    card.radarUpgradeable = rawCurrent.radarUpgradeable;
    card.powerUpgradeable = rawCurrent.powerUpgradeable;
    SR::Values baseBlocks{}, currentBlocks{};
    for (size_t i = 0; i < current.size(); ++i)
    {
        const int before = SR::Blocks(base[i]), now = displayed[i];
        baseBlocks[i] = before; currentBlocks[i] = now;
        if (category == Building && i == SR::Mobility) continue;
        card.ratings.push_back({rows[i], now, before, std::max(0, now - before), current[i], base[i]});
    }
    card.score = SR::Blocks(SR::Score(baseBlocks));
    card.scoreValue = SR::Blocks(SR::Score(currentBlocks));
    card.scoreExact = card.score;
    card.scoreValueExact = card.scoreValue;
    card.scoreUpgraded = std::max(0, card.scoreValue - card.score);

    if (overlay)
        for (Stat stat : {Stat::Attack, Stat::Defense, Stat::Speed, Stat::Radar})
        {
            auto v = vehicleLevels;
            auto b = buildingLevels;
            const int level = levelOf(stat);
            if (level >= Workshop::MaxLevel(stat) || (category == Building && stat == Stat::Speed)) continue;
            if (category == Vehicle) v.Set(stat, level + 1); else b.Set(stat, level + 1);
            const auto next = category == Vehicle ? model_->data.Vehicle(id, v, gunLevels) : model_->data.Building(id, b);
            for (size_t i = 0; i < SR::AxisCount; ++i)
            {
                if (axisStat[i] != stat || displayed[i] < 0 || displayed[i] >= 10) continue;
                if (stat == Stat::Attack && !rawCurrent.attackUpgradeable) continue;
                if (i == SR::Radar && !rawCurrent.radarUpgradeable) continue;
                if (i == SR::Power && !rawCurrent.powerUpgradeable) continue;
                // Require both an actual effect at the current combined levels and an earned block on replay.
                const auto previous = level > 0 ? measure(stat, level) : progressBase;
                const auto following = measure(stat, level + 1);
                const bool improves = SR::Improves(static_cast<SR::Axis>(i), rawCurrent, next) &&
                    SR::Improves(static_cast<SR::Axis>(i), previous, following);
                card.canImproveAxis[i] = improves;
                card.canImprove[static_cast<size_t>(stat)] = card.canImprove[static_cast<size_t>(stat)] || improves;
            }
        }
    return card;
}

} }
