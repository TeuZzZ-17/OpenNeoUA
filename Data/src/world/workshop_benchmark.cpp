// Workshop benchmark: runs a unit in a throw-away world to measure offense, defense, agility and recovery.
#include "world/workshop_benchmark.h"
#include "world/database_catalog.h"
#include "game/yw.h"
#include "game/ypagun.h"
#include "game/ypaflyer.h"
#include "game/ypaufo.h"
#include "game/ypamissile.h"
#include "game/yparobo.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

extern uint32_t bact_id;
extern int dword_5B1128;

namespace World { namespace Database {
namespace {

constexpr int TickMs = 20;
constexpr int AttackMs = 60000;
constexpr int DefenseMs = 120000;
constexpr int TargetHP = 12000;
constexpr int Samples = 3;
constexpr int Attacker = 1;
constexpr int Defender = 2;
constexpr int StandardExtent = 8;
constexpr double BoundaryMargin = 180;
constexpr double RetryLargerArena = -2;

bool Alive(const NC_STACK_ypabact *actor)
{
    return actor && actor->_energy > 0 && !(actor->_status_flg & BACT_STFLAG_DEATH1);
}

class Arena : public NC_STACK_ypaworld
{
public:
    Arena(const NC_STACK_ypaworld &definitions, const NC_STACK_ypaworld &set, int extent = StandardExtent)
        : centerCell(extent / 2, extent / 2), center(SectorIDToCenterPos3(centerCell))
    {
        bact_id = 0x10000;
        dword_5B1128 = 0;
        _workshopBenchmark = true;
        groundSurface.polygons.resize(1);
        groundSurface.polygons.front().B = -1;
        _levelInfo.UserMask = 1 << Attacker;
        SetMapSize(Common::Point(extent, extent));
        _lvlBuildingsMap.Resize(_mapSize);
        _lvlTypeMap.Resize(_mapSize);
        for (auto &cell : _cells)
        {
            cell.CenterPos = SectorIDToCenterPos3(cell.CellId);
            cell.view_mask = cell.UnhideMask = 0xff;
        }
        _vhclProtos = definitions.GetVhclProtos();
        _weaponProtos = definitions.GetWeaponsProtos();
        _buildProtos = definitions.GetBuildProtos();
        auto mute = [](TVhclSound &sound) {
            sound.MainSample.Sample = nullptr;
            sound.MainSample.Name.clear();
            for (auto &sample : sound.ExtSamples)
                sample.Sample = nullptr;
            sound.ExtSamples.clear();
        };
        for (auto &vehicle : _vhclProtos)
        {
            vehicle.wireframe = vehicle.hud_wireframe = vehicle.mg_wireframe = vehicle.mgun_wireframe =
                vehicle.wpn_wireframe_1 = vehicle.wpn_wireframe_2 = nullptr;
            vehicle.RoboProto = vehicle.RoboProto ? new TRoboProto(*vehicle.RoboProto) : nullptr;
            for (auto &sound : vehicle.sndFX)
                mute(sound);
            mute(vehicle.snd_mimic);
        }
        for (const auto &building : _buildProtos)
        {
            if (const auto *sector = set.GetSectorDescriptor(building.SecType))
                _secTypeArray[building.SecType] = *sector;
        }
        _buildHealthModelId = set._buildHealthModelId;
        _sqrtTable = set._sqrtTable;
        _reloadRatioClamped.fill(1);
        // The arena borrows only the immutable SET data used by the damage calculation.
        // The live world keeps ownership of models and collision skeletons.
        for (size_t i = 0; i < _legoArray.size(); ++i)
            _legoArray[i].Shield = set._legoArray[i].Shield;
        for (auto &weapon : _weaponProtos)
        {
            weapon.wireframe = nullptr;
            for (auto &sound : weapon.sndFXes)
                mute(sound);
            weapon.energy_heli = weapon.energy_tank = weapon.energy_flyer = weapon.energy_robo = 1.0f;
            weapon.energy_all = 1.0f;
            weapon.energy_heli_defined = weapon.energy_tank_defined = weapon.energy_flyer_defined = weapon.energy_robo_defined = true;
            weapon.energy_plane = weapon.energy_cruiser = weapon.energy_glider = weapon.energy_zeppelin =
                weapon.energy_ufo = weapon.energy_car = weapon.energy_gun = 1.0f;
            weapon.energy_plane_defined = weapon.energy_cruiser_defined = weapon.energy_glider_defined =
                weapon.energy_zeppelin_defined = weapon.energy_ufo_defined = weapon.energy_car_defined =
                weapon.energy_gun_defined = true;
        }
    }

    ~Arena() override
    {
        BeginLevelTeardown();
        while (!_unitsList.empty())
            _unitsList.front()->Delete();
        while (!_deadCacheList.empty())
            _deadCacheList.front()->Delete();
        EndLevelTeardown();
    }

    void ypaworld_func136(ypaworld_arg136 *ray) override
    {
        ray->isect = false;
        if (ray->vect.y <= 0)
            return;
        const double t = -ray->stPos.y / ray->vect.y;
        if (t < 0 || t > 1)
            return;
        ray->isect = true;
        ray->skel = &groundSurface;
        ray->polyID = 0;
        ray->hitCollisionType = 1;
        ray->isectPos = ray->stPos + ray->vect * t;
        ray->tVal = t;
        ray->hitCell = PositionToSectorID(ray->isectPos);
    }

    void ypaworld_func149(ypaworld_arg136 *ray) override { ypaworld_func136(ray); }
    void ypaworld_func137(ypaworld_arg137 *contact) override { contact->coll_count = 0; }
    void ypaworld_func129(yw_arg129 *) override {}
    void ypaworld_func180(yw_arg180 *) override {}

    void SetUpgrades(int id, const Workshop::VehicleLevels &levels) { _workshopVehicleLevels[id] = levels; }
    const vec3d &Center() const { return center; }

    bool NearBoundary(const NC_STACK_ypabact &actor) const
    {
        const double innerLimit = CVSectorLength + 10 + BoundaryMargin;
        const double outerLimit = _mapSize.x * CVSectorLength - innerLimit;
        return actor._position.x <= innerLimit || actor._position.x >= outerLimit ||
                -actor._position.z <= innerLimit || -actor._position.z >= outerLimit;
    }

    NC_STACK_ypabact *Spawn(int id, vec3d position, int owner)
    {
        auto *prototype = FindVhclProto(id);
        if (!prototype || prototype->Index < 0)
            return nullptr;
        const bool stationary = prototype->model_id == BACT_TYPES_GUN || prototype->model_id == BACT_TYPES_ROBO;
        const bool ground = prototype->model_id == BACT_TYPES_TANK || prototype->model_id == BACT_TYPES_CAR;
        if (position.y == 0)
            position.y = -(stationary || ground ? std::max(5.0f, prototype->overeof) : 180.0f);
        ypaworld_arg146 request{};
        request.vehicle_id = id;
        request.pos = position;
        NC_STACK_ypabact *actor = ypaworld_func146(&request);
        if (!actor)
            return nullptr;
        actor->_owner = owner;
        actor->setBACT_bactCollisions(true);
        if (ground)
            actor->_status_flg |= BACT_STFLAG_LAND;
        if (auto *gun = dynamic_cast<NC_STACK_ypagun *>(actor))
        {
            gun->setGUN_levitate(1);
            gun->ypagun_func128(vec3d(0, 0, 1), false);
        }
        if (auto *host = dynamic_cast<NC_STACK_yparobo *>(actor))
        {
            _userRobo = host;
            if (prototype->RoboProto && host->_roboGuns.empty())
                host->setROBO_proto(prototype->RoboProto);
            for (const auto &mount : host->_roboGuns)
                if (mount.gun_obj)
                {
                    mount.gun_obj->_owner = owner;
                    ApplyWorkshopMountedUpgrades(mount.gun_obj, *host);
                }
        }
        ypaworld_func134(actor);
        return actor;
    }

    NC_STACK_ypabact *Dummy(vec3d position, bool air, int owner = Defender)
    {
        auto *actor = yw_createUnit(air ? BACT_TYPES_FLYER : BACT_TYPES_TANK);
        if (!actor)
            return nullptr;
        actor->_owner = owner;
        actor->_mass = 100;
        actor->_energy = actor->_energy_max = TargetHP;
        actor->_shield = 0;
        actor->_vp_normal = actor->_vp_fire = actor->_vp_wait = nullptr;
        actor->_vp_dead = actor->_vp_megadeth = actor->_vp_genesis = nullptr;
        actor->_radius = actor->_viewer_radius = 55;
        actor->_status = BACT_STATUS_NORMAL;
        actor->setBACT_bactCollisions(true);
        bact_arg80 positionMessage{position, 2};
        actor->SetPosition(&positionMessage);
        ypaworld_func134(actor);
        return actor;
    }

    bool Place(int id, const Workshop::BuildingLevels &levels, std::vector<NC_STACK_ypabact *> &guns)
    {
        const auto &building = _buildProtos.at(id);
        const auto &sector = _secTypeArray[building.SecType];
        const int dimension = sector.SectorType == 1 ? 1 : 3;
        auto &cell = SectorAt(centerCell);
        cell.type_id = building.SecType;
        cell.SectorType = sector.SectorType;
        cell.owner = Attacker;
        cell.PurposeType = cellArea::PT_BUILDINGS;
        cell.PurposeIndex = id;
        for (int y = 0; y < dimension; ++y)
            for (int x = 0; x < dimension; ++x)
            {
                const auto *tile = sector.SubSectors.Get(x, y);
                if (!tile)
                    return false;
                cell.buildings_health.At(x, y) = tile->StartHealth;
            }
        for (const auto &mount : building.Guns)
        {
            if (!mount.VhclID)
                break;
            auto *actor = Spawn(mount.VhclID, center + mount.Pos, Attacker);
            if (!actor)
                return false;
            if (auto *gun = dynamic_cast<NC_STACK_ypagun *>(actor))
                gun->ypagun_func128(mount.Dir, false);
            Workshop::ApplyCombatLevels(*actor, levels.GunLevels());
            guns.push_back(actor);
        }
        return true;
    }

    bool DamageStructure()
    {
        auto &cell = SectorAt(centerCell);
        const int dimension = cell.SectorType == 1 ? 1 : 3;
        for (int y = 0; y < dimension; ++y)
            for (int x = 0; x < dimension; ++x)
            {
                auto &health = cell.buildings_health.At(x, y);
                if (health <= 0)
                    continue;
                const int lego = GetLegoBld(&cell, x, y);
                const int shield = std::min<int>(_legoArray.at(lego).Shield, 100);
                constexpr int referenceEnergy = 12000;
                const int damage = referenceEnergy * (100 - shield) / 100 / 400;
                health = std::max(0, health - damage);
                return true;
            }
        return false;
    }

    void PrepareStationPower(int id, int level)
    {
        const auto &building = _buildProtos.at(id);
        if (building.ModelID != 1 || building.Power <= 0)
            return;
        SetupPowerStationInfo(&SectorAt(centerCell), Workshop::PowerValue(building.Power, level), id);
        DoSectorsEnergyRecalc();
        DoSectorsEnergyRecalc();
    }

    update_msg Frame(int time)
    {
        _timeStamp = time;
        update_msg update{};
        update.gTime = time;
        update.frameTime = TickMs;
        return update;
    }

    template <class Ignore>
    void UpdateActors(update_msg &frame, Ignore ignore)
    {
        for (auto *actor : SnapshotBacts(_unitsList))
            if (!ignore(actor))
                actor->Update(&frame);
    }

private:
    const Common::Point centerCell;
    const vec3d center;
    UAskeleton::Data groundSurface;
};

class ReferenceRound : public NC_STACK_ypamissile
{
public:
    ReferenceRound(Arena &arena, NC_STACK_ypabact &attacker)
    {
        _world = &arena;
        _owner = Defender;
        _vehicleID = -1;
        SetLauncherBact(&attacker);
        SetPowerHeli(1000);
        SetPowerTank(1000);
        SetPowerFlyer(1000);
        SetPowerRobo(1000);
    }

    void Hit(NC_STACK_ypabact *target) { ApplyEnergyToBact(target, 500, 1.0f, false); }
};

// This benchmark counts hits directly; no aiming, flight, collision or target AI is involved.


struct OffenseSimulation
{
    const NC_STACK_ypaworld &world;
    double speedMultiplier;
    int durationMs;
    std::vector<int> activeVehicles;
    std::vector<int> activeWeapons;

    const TWeapProto *Weapon(int id) const
    {
        const auto &weapons = world.GetWeaponsProtos();
        return id > 0 && static_cast<size_t>(id) < weapons.size() ? &weapons[id] : nullptr;
    }

    // Average the four vanilla target-class lethality multipliers. This gives
    // every weapon the same very resistant, unshielded reference target.
    double Lethality(const TWeapProto &weapon) const
    {
        return (std::max(0.0f, weapon.energy_heli) + std::max(0.0f, weapon.energy_tank) +
                std::max(0.0f, weapon.energy_flyer) + std::max(0.0f, weapon.energy_robo)) / 4.0 *
            std::max(0.0f, weapon.energy_all);
    }

    double Hit(int id)
    {
        const auto *weapon = Weapon(id);
        if (!weapon || std::find(activeWeapons.begin(), activeWeapons.end(), id) != activeWeapons.end())
            return 0;
        activeWeapons.push_back(id);
        // A direct victim is excluded from the blast damage pass in the engine.
        const double energy = weapon->energy > 0 ? weapon->energy :
            std::max(0, weapon->blast_radius > 0 ? weapon->blast_energy : 0);
        double damage = energy * Lethality(*weapon);
        if (weapon->cluster.IsActive())
        {
            int minimum = 0, maximum = 0;
            weapon->cluster.GetCountRange(minimum, maximum);
            damage += (minimum + maximum) * 0.5 * Hit(weapon->cluster.weapon_id);
        }
        activeWeapons.pop_back();
        return damage;
    }

    int Interval(double ms) const
    {
        const int interval = std::max(1, static_cast<int>(std::floor(ms / speedMultiplier + 0.5)));
        return std::max(TickMs, ((interval + TickMs - 1) / TickMs) * TickMs);
    }

    double FireWeapon(int id, double projectiles, bool singleVolley = false)
    {
        const auto *weapon = Weapon(id);
        if (!weapon || !(weapon->_weaponFlags & TWeapProto::WEAPON_FLAG_PROJECTILE) || weapon->IsOrbiter())
            return 0;
        // The carrier is destroyed by the detonation: count exactly one hit,
        // regardless of the weapon's normal shot time or projectile count.
        if (weapon->IsKamikaze())
            return Hit(id);
        if (singleVolley)
            return projectiles * Hit(id);
        if (weapon->IsLaser())
        {
            const int tick = std::max(1, weapon->laser_energy_tick_time > 0 ? weapon->laser_energy_tick_time : 250);
            const auto laser = weapon->GetLaserTickEnergy();
            double damage = 0;
            int connected = 0;
            for (int time = tick; time <= durationMs; time += tick, ++connected)
            {
                double energy = laser.base + connected * laser.increment;
                if (laser.cap > 0)
                    energy = std::min(energy, laser.cap);
                damage += energy * Lethality(*weapon) * projectiles;
            }
            return damage;
        }
        if (weapon->IsArtilleryShell())
        {
            if (weapon->artillery_shell_barrage_shots <= 0 || weapon->artillery_shell_max_range <= 0)
                return 0;
            int time = 0;
            int fired = 0;
            while (time < durationMs)
            {
                ++fired;
                if (fired % weapon->artillery_shell_barrage_shots == 0)
                    time += Interval(std::max(1, weapon->artillery_shell_barrage_cooldown));
                else
                    time += Interval(std::max(1, weapon->artillery_shell_barrage_shot_time));
            }
            return fired * projectiles * Hit(id);
        }
        int time = 0, burst = 0, rampStart = 0, shots = 0;
        while (time < durationMs)
        {
            ++shots;
            ++burst;
            if (weapon->salve_shots > 0 && weapon->salve_delay > 0 && burst >= weapon->salve_shots)
            {
                time += Interval(weapon->SalveDelay(true));
                burst = 0;
                rampStart = time;
            }
            else
            {
                double interval = std::max(1, weapon->ShotTime(true));
                if (weapon->ramp_up_time > 0 && weapon->ramp_up_max_shot_time > 0 &&
                    weapon->ramp_up_max_shot_time < interval)
                {
                    const double progress = std::min(1.0, static_cast<double>(time - rampStart) / weapon->ramp_up_time);
                    interval += (weapon->ramp_up_max_shot_time - interval) * progress;
                }
                time += Interval(interval);
            }
        }
        return shots * projectiles * Hit(id);
    }

    static double Count(int minimum, int maximum, int fallback)
    {
        if (minimum <= 0) minimum = fallback;
        if (maximum <= 0) maximum = minimum;
        minimum = std::max(1, minimum);
        maximum = std::max(minimum, maximum);
        return (minimum + maximum) * 0.5;
    }

    double Vehicle(int id)
    {
        const auto &vehicles = world.GetVhclProtos();
        if (id <= 0 || static_cast<size_t>(id) >= vehicles.size() || vehicles[id].Index < 0 ||
            std::find(activeVehicles.begin(), activeVehicles.end(), id) != activeVehicles.end())
            return 0;
        activeVehicles.push_back(id);
        const auto &v = vehicles[id];
        double damage = FireWeapon(v.weapon, Count(v.num_weapons_min, v.num_weapons_max, v.num_weapons), v.kill_after_shot);
        for (size_t i = 0; i < v.extra_weapons.size(); ++i)
            if (v.extra_weapons[i] > 0)
            {
                const int fallback = v.extra_num_weapons[i] > 0 ? v.extra_num_weapons[i] : v.num_weapons;
                damage += FireWeapon(v.extra_weapons[i], Count(v.extra_num_weapons_min[i], v.extra_num_weapons_max[i], fallback), v.kill_after_shot);
            }
        if (v.mgun_set || v.mgun_shot_time > 0)
        {
            if (v.mgun_energy_set)
            {
                const auto *gun = Weapon(v.mgun);
                const int cadence = v.mgun_set && gun ? gun->ShotTime(true) :
                    (v.mgun_shot_time_user > 0 ? v.mgun_shot_time_user : v.mgun_shot_time);
                // MGUN uses a strict greater-than interval on 20 ms frames.
                const int interval = std::max(TickMs, static_cast<int>(std::floor(std::max(1, cadence) / speedMultiplier + 0.5)));
                const int ticks = durationMs / ((interval / TickMs + 1) * TickMs);
                damage += ticks * std::max(0.0f, v.mgun_energy);
            }
            else
                damage += std::max(0.0f, v.gun_power) * durationMs / 1000.0;
        }
        if (v.radial_shot_enable && v.radial_shot_weapon > 0 && v.radial_shot_shots > 0)
        {
            const int interval = Interval(v.radial_shot_interval > 0 ? v.radial_shot_interval : 1000);
            const int sequence = v.radial_shot_fire_mode == 1 ?
                (v.radial_shot_shots - 1) * Interval(std::max(1, v.radial_shot_sequence_delay)) : 0;
            for (int start = 0; start < durationMs; start += std::max(1, interval + sequence))
                for (int shot = 0; shot < v.radial_shot_shots; ++shot)
                    if (start + (v.radial_shot_fire_mode == 1 ? shot * Interval(std::max(1, v.radial_shot_sequence_delay)) : 0) < durationMs)
                        damage += Hit(v.radial_shot_weapon);
        }
        if (const auto *orbiter = Weapon(v.orbiter_weapon))
        {
            if (orbiter->IsOrbiter())
            {
                const auto &o = orbiter->orbiter;
                const double count = (std::max(0, o.count_min) + std::max(0, o.count_max)) * 0.5;
                const int strikes = std::max(1, (o.strike_count_min + o.strike_count_max) / 2);
                const int delay = std::max(0, (o.strike_first_delay_min + o.strike_first_delay_max) / 2);
                const int spacing = std::max(TickMs, (o.strike_interval_min + o.strike_interval_max) / 2);
                const int respawn = std::max(TickMs, (o.respawn_time_min + o.respawn_time_max) / 2);
                for (int start = std::max(0, o.fade_in) + delay; start < durationMs;
                     start += std::max(TickMs, strikes * spacing + respawn + std::max(0, o.fade_in) + delay))
                {
                    double factor = 1;
                    for (int strike = 0; strike < strikes && start + strike * spacing < durationMs; ++strike)
                    {
                        damage += count * Hit(v.orbiter_weapon) * factor;
                        factor *= std::max(0.0f, o.strike_energy_mult);
                    }
                }
            }
        }
        for (const auto &mount : v.unit_guns)
            damage += Vehicle(mount.robo_gun_type);
        if (v.RoboProto)
            for (const auto &mount : v.RoboProto->guns)
                damage += Vehicle(mount.robo_gun_type);
        activeVehicles.pop_back();
        return damage;
    }
};

double Defense(const NC_STACK_ypaworld &definitions, const NC_STACK_ypaworld &set, int category, int id,
               const Workshop::VehicleLevels &vehicle, const Workshop::BuildingLevels &building,
               int sample, int extent)
{
    std::srand(541 + sample * 17);
    auto storage = std::make_unique<Arena>(definitions, set, extent);
    auto &arena = *storage;
    std::vector<NC_STACK_ypabact *> defenders;
    if (category == Building)
    {
        if (!arena.Place(id, building, defenders))
            return -1;
    }
    else
    {
        arena.SetUpgrades(id, vehicle);
        auto *actor = arena.Spawn(id, arena.Center(), Attacker);
        if (!actor)
            return -1;
        Workshop::ApplyCombatLevels(*actor, vehicle);
        defenders.push_back(actor);
    }
    auto *attacker = arena.Dummy(arena.Center() + vec3d(-300, -55, (sample - 1) * 120), false);
    if (!attacker)
        return -1;
    // The reference attacker applies damage directly and must not trigger
    // contact weapons or attract the defender's AI during this measurement.
    attacker->_isDummy = true;

    ReferenceRound round(arena, *attacker);
    for (int time = TickMs; time <= DefenseMs; time += TickMs)
    {
        auto frame = arena.Frame(time);
        arena.UpdateActors(frame, [&](const NC_STACK_ypabact *actor) { return actor == attacker; });
        for (const auto *defender : defenders)
            if (Alive(defender) && arena.NearBoundary(*defender))
                return RetryLargerArena;
        if (time % 100 != 0)
            continue;
        const auto target = std::find_if(defenders.begin(), defenders.end(), Alive);
        if (target != defenders.end())
        {
            round.Hit(*target);
        }
        else if (category == Vehicle)
            return time - 100;
        else if (!arena.DamageStructure())
            return time - 100;
    }
    return DefenseMs;
}

double Agility(const NC_STACK_ypaworld &definitions, const NC_STACK_ypaworld &set, int id,
               const Workshop::VehicleLevels &levels)
{
    const auto &prototype = definitions.GetVhclProtos()[id];
    if (prototype.model_id == BACT_TYPES_GUN)
        return -1;
    auto storage = std::make_unique<Arena>(definitions, set);
    auto &arena = *storage;
    auto *actor = arena.Spawn(id, arena.Center() + vec3d(-CVSectorLength, 0, 0), Attacker);
    if (!actor)
        return -2;
    Workshop::ApplyCombatLevels(*actor, levels);
    if (!std::isfinite(actor->_maxrot) || actor->_maxrot <= 0)
        return 0;
    // The engine applies maxrot in radians per second. Accumulate a full
    // in-place turn at that limit with the same step as the straight run.
    const double turnTime = TickMs * std::ceil((2 * C_PI * 1000.0) / (actor->_maxrot * TickMs));
    const auto start = actor->_position;
    const vec3d forward(1, 0, 0);
    actor->_rotation = mat3x3::RotateY(-1.5707963267948966);
    auto *host = dynamic_cast<NC_STACK_yparobo *>(actor);
    if (host)
    {
        // Host AI starts braking 100 units before its destination. Place the
        // target beyond the finish so it travels the full measured sector.
        setTarget_msg order{};
        order.tgt_type = BACT_TGT_TYPE_CELL;
        order.tgt_pos = start + forward * (CVSectorLength + 150);
        host->SetTarget(&order);
    }
    if (actor->_bact_type == BACT_TYPES_BACT && actor->_force > 0)
    {
        const double vertical = std::min<double>(1, actor->_mass * 9.80665 / actor->_force);
        const vec3d up(-std::sqrt(1 - vertical * vertical), vertical, 0);
        actor->_rotation.SetX(vec3d(0, 0, 1));
        actor->_rotation.SetY(up);
        actor->_rotation.SetZ(vec3d(vertical, -up.x, 0));
    }
    if (auto *flyer = dynamic_cast<NC_STACK_ypaflyer *>(actor))
        flyer->_flyerBoost = actor->_mass * 9.80665;
    if (auto *ufo = dynamic_cast<NC_STACK_ypaufo *>(actor))
        ufo->_ufoBoost = actor->_mass * 9.80665;
    for (int time = TickMs; time <= AttackMs && Alive(actor); time += TickMs)
    {
        if (host)
        {
            host->_target_vec = host->_primTpos - host->_position;
            host->_target_dir = host->_target_vec;
            host->_target_dir.normalise();
            auto frame = arena.Frame(time);
            host->AI_doMove(&frame);
        }
        else
        {
            actor->_thraction = actor->_force;
            move_msg movement{TickMs / 1000.0f, forward, actor->IsGroundUnit() ? 2 : 0};
            actor->Move(&movement);
        }
        if ((actor->_position - start).dot(forward) >= CVSectorLength)
            return static_cast<double>(AttackMs) / (time + turnTime);
    }
    return 0;
}

double Recovery(const NC_STACK_ypaworld &definitions, const NC_STACK_ypaworld &set, int id,
                const Workshop::BuildingLevels &building)
{
    auto storage = std::make_unique<Arena>(definitions, set);
    auto &arena = *storage;
    std::vector<NC_STACK_ypabact *> guns;
    if (!arena.Place(id, building, guns))
        return -1;
    arena.PrepareStationPower(id, building.Get(Workshop::Stat::Radar));
    constexpr int ReferenceDistance = 300;
    auto *ally = arena.Dummy(arena.Center() + vec3d(ReferenceDistance, -55, 0), false, Attacker);
    if (!ally)
        return -1;
    ally->_energy_max = 100000;
    ally->_energy = 1;
    ally->_energy_time = 0;
    double recovered = 0;
    for (int time = TickMs; time <= 10000; time += TickMs)
    {
        auto frame = arena.Frame(time);
        ally->_clock = time;
        // Keep a constant missing-energy reservoir. The arena contains no
        // other power sources, and the recipient uses the normal recharge ticks.
        ally->_energy = 1;
        ally->EnergyInteract(&frame);
        if (ally->_energy >= ally->_energy_max)
            return -1;
        recovered += ally->_energy - 1;
    }
    return recovered;
}
}

double MeasureOffense(const NC_STACK_ypaworld &definitions, int category, int id,
                      const Workshop::VehicleLevels &vehicle, const Workshop::BuildingLevels &building,
                      int durationMs)
{
    if (durationMs <= 0) return 0;
    const int level = category == Building ? building.Get(Workshop::Stat::Attack) : vehicle.Get(Workshop::Stat::Attack);
    const double multiplier = Workshop::Multiplier(level);
    OffenseSimulation simulation{definitions, multiplier, durationMs, {}, {}};
    double damage = 0;
    if (category == Vehicle)
        damage = simulation.Vehicle(id);
    else if (category == Building && id > 0 && static_cast<size_t>(id) < definitions.GetBuildProtos().size())
    {
        for (const auto &mount : definitions.GetBuildProtos()[id].Guns)
        {
            if (!mount.VhclID) break;
            damage += simulation.Vehicle(mount.VhclID);
        }
    }
    return damage * multiplier / (durationMs / 1000.0);
}

TrialResult Benchmark(const NC_STACK_ypaworld &definitions, const NC_STACK_ypaworld &set,
                      int category, int id, const Workshop::VehicleLevels &vehicle,
                      const Workshop::BuildingLevels &building)
{
    TrialResult trial;
    auto retryIfAtBoundary = [](auto measure) {
        for (const int extent : {StandardExtent, 12, 20})
        {
            const double measured = measure(extent);
            if (measured != RetryLargerArena)
                return measured;
        }
        return -1.0;
    };
    trial.opening = MeasureOffense(definitions, category, id, vehicle, building, 1000);
    trial.dps = MeasureOffense(definitions, category, id, vehicle, building);
    for (int sample = 0; sample < Samples; ++sample)
    {
        const double defense = retryIfAtBoundary([&](int extent) {
            return Defense(definitions, set, category, id, vehicle, building, sample, extent);
        });
        if (defense < 0)
            return {};
        trial.defense += defense / Samples;
    }
    trial.agility = category == Vehicle ? Agility(definitions, set, id, vehicle) : -1;
    if (category == Building)
        trial.recovery = Recovery(definitions, set, id, building);
    trial.valid = trial.dps >= 0 && trial.opening >= 0 && trial.defense >= 0 &&
                  trial.agility >= -1 && trial.recovery >= 0;
    return trial;
}

} }
