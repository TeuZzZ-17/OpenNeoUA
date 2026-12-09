// Carrier unit spawning and spawn-at-death units.
#include "game/ypabact_internal.h"

void ypabact_UpdateStatusSoundCarrier(NC_STACK_ypabact *bact, TSndCarrier *carrier)
{
    if ( !bact || !carrier || carrier->Sounds.empty() )
        return;

    TSoundSource &snd = carrier->Sounds[0];
    if ( !snd.IsEnabled() && !snd.IsPFxEnabled() && !snd.IsShkEnabled() )
        return;

    carrier->Position = bact->_position;
    carrier->Vector = bact->_fly_dir * bact->_fly_dir_length;

    SFXEngine::SFXe.UpdateSoundCarrier(carrier);
}

void ypabact_TriggerLocalShakeCarrier(NC_STACK_ypabact *bact,
                                              TSndCarrier *carrier,
                                              TSndFxPosParam *shake)
{
    if ( !bact || !carrier || !shake || shake->time <= 0 )
        return;

    if ( carrier->Sounds.empty() )
        carrier->Resize(1);

    TSoundSource &snd = carrier->Sounds[0];
    snd.PSample = nullptr;
    snd.PFragments = nullptr;
    snd.PPFx = nullptr;
    snd.PShkFx = shake;
    snd.Volume = 0;
    snd.Pitch = 0;
    snd.PriorityBias = 0;
    snd.SetLoop(false);
    snd.SetFragmented(false);
    snd.SetPFx(false);
    snd.SetPFxEnable(false);
    snd.SetShk(true);

    carrier->Position = bact->_position;
    carrier->Vector = bact->_fly_dir * bact->_fly_dir_length;

    SFXEngine::SFXe.startSound(carrier, 0);
    SFXEngine::SFXe.UpdateSoundCarrier(carrier);
}

void ypabact_UpdateMimicSoundCarrier(NC_STACK_ypabact *bact)
{
    if ( !bact || bact->_mimic_soundcarrier.Sounds.empty() )
        return;

    if ( bact->_status == BACT_STATUS_DEAD ||
         bact->_status == BACT_STATUS_NOPE ||
         (bact->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) )
    {
        SFXEngine::SFXe.StopCarrier(&bact->_mimic_soundcarrier);
        return;
    }

    bact->_mimic_soundcarrier.Position = bact->_soundcarrier.Position;
    bact->_mimic_soundcarrier.Vector = bact->_soundcarrier.Vector;

    TSoundSource &snd = bact->_mimic_soundcarrier.Sounds[0];
    if ( !snd.IsEnabled() && !snd.IsPFxEnabled() && !snd.IsShkEnabled() )
        SFXEngine::SFXe.startSound(&bact->_mimic_soundcarrier, 0);

    SFXEngine::SFXe.UpdateSoundCarrier(&bact->_mimic_soundcarrier);
}

bool ypabact_IsCarrierSpawnAliveUnit(NC_STACK_ypabact *unit)
{
    if ( !unit )
        return false;

    if ( unit->_kidRef.IsListType(World::BLIST_CACHE) )
        return false;

    if ( unit->_status == BACT_STATUS_DEAD )
        return false;

    if ( unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2) )
        return false;

    return true;
}

int ypabact_CountCarrierSpawnedUnits(NC_STACK_ypabact *carrier)
{
    NC_STACK_ypaworld *world = carrier->getBACT_pWorld();

    if ( !world )
        return 0;

    int aliveCount = 0;

    for (auto it = carrier->_carrier_spawned_gids.begin(); it != carrier->_carrier_spawned_gids.end();)
    {
        NC_STACK_ypabact *unit = ypabact_FindLiveBactByGid(world->_unitsList, *it);

        if ( ypabact_IsCarrierSpawnAliveUnit(unit) )
        {
            aliveCount++;
            ++it;
        }
        else
        {
            it = carrier->_carrier_spawned_gids.erase(it);
        }
    }

    return aliveCount;
}

// OpenNeoUA: a dying gun_type=spawner takes every unit it spawned with it, no exceptions
// (invulnerable, spawn-protected or still in Genesis). Die() is called directly, so damage
// rules cannot save a child; its at-death spawn is cancelled so nothing survives it. No
// killer is passed: wiping a brood must not award kill marks per child. Skipped during level
// teardown, which already owns the whole hierarchy.
void ypabact_KillCarrierSpawnedUnits(NC_STACK_ypabact *carrier)
{
    NC_STACK_ypaworld *world = carrier->getBACT_pWorld();

    if ( !world || world->IsLevelTeardownInProgress() )
        return;

    // Copy: Die() must not invalidate the iteration if it touches the carrier's list.
    const std::vector<int32_t> gids = carrier->_carrier_spawned_gids;

    for (int32_t gid : gids)
    {
        NC_STACK_ypabact *unit = ypabact_FindLiveBactByGid(world->_unitsList, gid);

        if ( !ypabact_IsCarrierSpawnAliveUnit(unit) )
            continue;

        unit->_at_death_spawn_done = true;
        unit->_energy = 0;
        unit->Die();
    }
}

void NC_STACK_ypabact::InheritSpawnOrders(NC_STACK_ypabact *parent)
{
    if (!parent) return;
    setTarget_msg order{};
    order.tgt_type = parent->_primTtype;
    order.tgt = parent->_primT;
    order.tgt_pos = parent->_primTtype == BACT_TGT_TYPE_DRCT ? parent->_target_dir : parent->_primTpos;
    SetTarget(&order);
    _aggr = parent->_aggr;
    CopyWaypointsStuff(parent);
    _m_cmdID = parent->_m_cmdID;
    _m_owner = parent->_m_owner;
    const int flags = BACT_STFLAG_WAYPOINT | BACT_STFLAG_WAYPOINTCCL;
    _status_flg = (_status_flg & ~flags) | (parent->_status_flg & flags);
    _spawnSeparationPending = true;
}

// A candidate is usable when it is a real vehicle and not the chain root (no endless spawn loop).
static bool ypabact_IsCarrierSpawnVehicleUsable(NC_STACK_ypabact *carrier, int vehicleId)
{
    if ( vehicleId <= 0 || (size_t)vehicleId >= carrier->getBACT_pWorld()->GetVhclProtos().size() )
        return false;

    return !(carrier->_carrier_spawn_root_vehicle > 0 && vehicleId == carrier->_carrier_spawn_root_vehicle);
}

// Random pick among the usable spawn_vehicle entries; 0 when none is usable.
static int ypabact_PickCarrierSpawnVehicle(NC_STACK_ypabact *carrier)
{
    int usable = 0;
    for (int id : carrier->_spawn_vehicle)
        if ( ypabact_IsCarrierSpawnVehicleUsable(carrier, id) )
            usable++;

    if ( usable == 0 )
        return 0;

    int pick = usable > 1 ? rand() % usable : 0;
    for (int id : carrier->_spawn_vehicle)
        if ( ypabact_IsCarrierSpawnVehicleUsable(carrier, id) && pick-- == 0 )
            return id;

    return 0;
}

bool ypabact_CanCarrierSpawn(NC_STACK_ypabact *carrier)
{
    if ( !carrier || !carrier->getBACT_pWorld() )
        return false;

    if ( !carrier->_spawn_units )
        return false;

    bool anyUsable = false;
    for (int id : carrier->_spawn_vehicle)
        if ( ypabact_IsCarrierSpawnVehicleUsable(carrier, id) )
        {
            anyUsable = true;
            break;
        }

    if ( !anyUsable )
        return false;

    if ( carrier->_spawn_trigger_radius <= 0.0 )
        return false;

    if ( carrier->_owner == World::OWNER_0 )
        return false;

    if ( carrier->_bact_type == BACT_TYPES_MISSLE )
        return false;

    if ( carrier->_status == BACT_STATUS_DEAD ||
         carrier->_status == BACT_STATUS_CREATE ||
         carrier->_status == BACT_STATUS_BEAM )
        return false;

    if ( carrier->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_NORENDER) )
        return false;

    return true;
}

bool NC_STACK_ypabact::CanUseCarrierSpawn()
{
    return ypabact_CanCarrierSpawn(this);
}

bool ypabact_IsCarrierSpawnEnemy(NC_STACK_ypabact *carrier, NC_STACK_ypabact *unit)
{
    if ( !ypabact_IsCarrierSpawnAliveUnit(unit) )
        return false;

    if ( unit == carrier )
        return false;

    if ( unit->_bact_type == BACT_TYPES_MISSLE )
        return false;

    if ( unit->_status == BACT_STATUS_CREATE || unit->_status == BACT_STATUS_BEAM )
        return false;

    if ( unit->_owner == World::OWNER_0 || unit->_owner == carrier->_owner )
        return false;

    // OpenNeoUA invisible: cloaked stealth units are ignored by carrier spawn-trigger and
    // radial-shot scans (both go through this predicate).
    if ( !unit->CanBeSeenByAIOrRadar() )
        return false;

    return true;
}

bool ypabact_CarrierHasEnemyNearby(NC_STACK_ypabact *carrier)
{
    return ypabact_HasEnemyNearby(carrier, carrier->_spawn_trigger_radius);
}

bool ypabact_IsCarrierSpawnPositionValid(NC_STACK_ypabact *carrier, const vec3d &pos)
{
    NC_STACK_ypaworld *world = carrier->getBACT_pWorld();
    if ( !world )
        return false;

    yw_130arg sect;
    sect.pos_x = pos.x;
    sect.pos_z = pos.z;

    if ( !world->GetSectorInfo(&sect) || !sect.pcell )
        return false;

    return true;
}

bool ypabact_FindCarrierSpawnPosition(NC_STACK_ypabact *carrier, vec3d *outPos)
{
    int attempts = carrier->_spawn_random_pos > 0.0 ? 8 : 1;
    const vec3d basePos = carrier->_position + carrier->_rotation.Transpose().Transform(carrier->_spawn_offset);

    for (int i = 0; i < attempts; i++)
    {
        vec3d pos = basePos;

        if ( carrier->_spawn_random_pos > 0.0 )
        {
            float angle = ((float)rand() / (float)RAND_MAX) * (2.0 * C_PI);
            float dist = ((float)rand() / (float)RAND_MAX) * carrier->_spawn_random_pos;
            vec3d localOffset(cos(angle) * dist, 0.0, sin(angle) * dist);

            pos += carrier->_rotation.Transpose().Transform(localOffset);
        }

        if ( ypabact_IsCarrierSpawnPositionValid(carrier, pos) )
        {
            *outPos = pos;
            return true;
        }
    }

    if ( carrier->_spawn_random_pos > 0.0 && ypabact_IsCarrierSpawnPositionValid(carrier, basePos) )
    {
        *outPos = basePos;
        return true;
    }

    return false;
}

NC_STACK_ypabact *ypabact_CreateCarrierSpawnedUnit(NC_STACK_ypabact *carrier, const vec3d &pos)
{
    NC_STACK_ypaworld *world = carrier->getBACT_pWorld();
    if ( !world )
        return nullptr;

    const int vehicleId = ypabact_PickCarrierSpawnVehicle(carrier);
    if ( vehicleId <= 0 )
        return nullptr;

    ypaworld_arg146 arg146;
    arg146.vehicle_id = vehicleId;
    arg146.pos = pos;

    NC_STACK_ypabact *unit = world->ypaworld_func146(&arg146);
    if ( !unit )
        return nullptr;

    unit->_owner = carrier->_owner;
    world->ApplyWorkshopUpgrades(unit);
    unit->_carrier_spawn_root_gid = carrier->_carrier_spawn_root_gid ? carrier->_carrier_spawn_root_gid : carrier->_gid;
    unit->_carrier_spawn_root_vehicle = carrier->_carrier_spawn_root_vehicle > 0 ? carrier->_carrier_spawn_root_vehicle : carrier->_vehicleID;

    unit->InheritActiveStatusFromParent(carrier);
    unit->InheritSpawnOrders(carrier);

    if ( unit->_spawn_units )
        unit->_spawn_last_time = unit->_clock > 0 ? unit->_clock : 1;

    // A spawned unit serves the owner's Host Station like a produced one, also
    // when the spawner is a module (no Host Station link of its own).
    NC_STACK_yparobo *carrierRobo = dynamic_cast<NC_STACK_yparobo *>(carrier);
    unit->_host_station = carrierRobo ? carrierRobo : ypabact_GetOwnerHostStation(carrier);

    // A passive spawner module has no fighting attitude to pass on: its units
    // get the aggression of produced units.
    if ( carrier->_bact_type == BACT_TYPES_GUN && unit->_aggr == 0 )
        unit->_aggr = unit->_bact_type == BACT_TYPES_UFO ? 25 : 60;

    unit->setBACT_bactCollisions(carrier->getBACT_bactCollisions());

    if ( !carrier->_spawn_instant )
    {
        setState_msg state;
        state.setFlags = 0;
        state.unsetFlags = 0;
        state.newStatus = BACT_STATUS_CREATE;
        unit->SetState(&state);

        unit->_scale_time = unit->GetCreationTime(unit->_energy_max * 0.2);
    }

    world->HistoryAktCreate(unit);

    return unit;
}

void ypabact_AttachCarrierSpawnLeader(NC_STACK_ypabact *carrier, NC_STACK_ypabact *leader)
{
    NC_STACK_ypaworld *world = carrier->getBACT_pWorld();
    if ( !world || !leader )
        return;

    // Its own squad under the Host Station, never inside the carrier's squad.
    if ( leader->_host_station )
        leader->_host_station->AddSubject(leader);
    else
        world->ypaworld_func134(leader);
}

NC_STACK_yparobo *ypabact_FindSpawnAtDeathOwnerRobo(NC_STACK_ypaworld *world, uint8_t owner)
{
    if ( !world )
        return nullptr;

    for (NC_STACK_ypabact *unit : world->_unitsList)
    {
        NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(unit);
        if ( robo &&
             robo->_owner == owner &&
             robo->_status != BACT_STATUS_DEAD &&
             !(robo->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_NORENDER)) )
            return robo;
    }

    return nullptr;
}

bool ypabact_IsSpawnAtDeathPositionValid(NC_STACK_ypabact *parent, const vec3d &pos)
{
    NC_STACK_ypaworld *world = parent->getBACT_pWorld();
    if ( !world )
        return false;

    yw_130arg sect;
    sect.pos_x = pos.x;
    sect.pos_z = pos.z;

    if ( !world->GetSectorInfo(&sect) || !sect.pcell )
        return false;

    return true;
}

bool ypabact_FindSpawnAtDeathPosition(NC_STACK_ypabact *parent, vec3d *outPos)
{
    int attempts = parent->_at_death_spawn.random_pos > 0.0 ? 8 : 1;

    for (int i = 0; i < attempts; i++)
    {
        vec3d pos = parent->_position;

        if ( parent->_at_death_spawn.random_pos > 0.0 )
        {
            float angle = ((float)rand() / (float)RAND_MAX) * (2.0 * C_PI);
            float dist = ((float)rand() / (float)RAND_MAX) * parent->_at_death_spawn.random_pos;

            pos.x += cos(angle) * dist;
            pos.z += sin(angle) * dist;
        }

        if ( ypabact_IsSpawnAtDeathPositionValid(parent, pos) )
        {
            *outPos = pos;
            return true;
        }
    }

    if ( parent->_at_death_spawn.random_pos > 0.0 && ypabact_IsSpawnAtDeathPositionValid(parent, parent->_position) )
    {
        *outPos = parent->_position;
        return true;
    }

    return false;
}

void ypabact_EnableSpawnAtDeathProtection(NC_STACK_ypabact *unit, int immunityTime)
{
    if ( !unit || immunityTime <= 0 )
        return;

    unit->_at_death_spawn_protection_end_time = unit->_clock + immunityTime;
    unit->_at_death_spawn_restore_vulnerable = !unit->_invulnerable;
    unit->_invulnerable = true;
}

void ypabact_UpdateSpawnAtDeathProtection(NC_STACK_ypabact *unit)
{
    if ( !unit || unit->_at_death_spawn_protection_end_time <= 0 )
        return;

    if ( unit->_clock < unit->_at_death_spawn_protection_end_time )
        return;

    if ( unit->_at_death_spawn_restore_vulnerable )
        unit->_invulnerable = false;

    unit->_at_death_spawn_protection_end_time = 0;
    unit->_at_death_spawn_restore_vulnerable = false;
}

// A Debuff's spawn belongs to the side that applied the Debuff (like mind control); the
// vehicle's own at_death_spawn_* belongs to the dead unit's side.
static bool ypabact_IsForeignDeathSpawn(const NC_STACK_ypabact *parent)
{
    return parent->_at_death_spawn_owner >= 0 && parent->_at_death_spawn_owner != parent->_owner;
}

NC_STACK_yparobo *ypabact_GetSpawnAtDeathOwnerRobo(NC_STACK_ypabact *parent)
{
    if ( !parent )
        return nullptr;

    if ( ypabact_IsForeignDeathSpawn(parent) )
        return ypabact_FindSpawnAtDeathOwnerRobo(parent->getBACT_pWorld(), (uint8_t)parent->_at_death_spawn_owner);

    return ypabact_GetOwnerHostStation(parent);
}

// The unit's own live Host Station, otherwise the live Host Station of its owner.
NC_STACK_yparobo *ypabact_GetOwnerHostStation(NC_STACK_ypabact *unit)
{
    if ( !unit )
        return nullptr;

    if ( unit->_host_station &&
         unit->_host_station != unit &&
         unit->_host_station->_status != BACT_STATUS_DEAD &&
         !(unit->_host_station->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) )
        return unit->_host_station;

    return ypabact_FindSpawnAtDeathOwnerRobo(unit->getBACT_pWorld(), unit->_owner);
}

void ypabact_ApplyEjectForce(NC_STACK_ypabact *unit, float force)
{
    if (!unit || !std::isfinite(force) || force <= 0.0f)
        return;

    // Uses the shared configured-push path (same one as at_death_push_force), because
    // the per-class flight code (e.g. helicopter braking) would erase a direct fly_dir write.
    // Air units flying freely get the horizontal part only.
    const float vertical = 2.0f * ((float)rand() / (float)RAND_MAX) - 1.0f;
    const float angle = ((float)rand() / (float)RAND_MAX) * (2.0f * C_PI);
    const float horizontal = sqrtf(std::max(0.0f, 1.0f - vertical * vertical));
    const vec3d direction(cosf(angle) * horizontal, vertical, sinf(angle) * horizontal);
    unit->ApplyConfiguredPush(direction, force);
}

NC_STACK_ypabact *ypabact_CreateSpawnAtDeathUnit(NC_STACK_ypabact *parent, const vec3d &pos, int vehicleId)
{
    NC_STACK_ypaworld *world = parent->getBACT_pWorld();
    if ( !world )
        return nullptr;

    ypaworld_arg146 arg146;
    arg146.vehicle_id = vehicleId;
    arg146.pos = pos;

    NC_STACK_ypabact *unit = world->ypaworld_func146(&arg146);
    if ( !unit )
        return nullptr;

    const bool foreign = ypabact_IsForeignDeathSpawn(parent);
    unit->_owner = foreign ? (uint8_t)parent->_at_death_spawn_owner : parent->_owner;
    world->ApplyWorkshopUpgrades(unit);
    unit->_carrier_spawn_root_gid = 0;
    unit->_carrier_spawn_root_vehicle = 0;
    // A recycled bact keeps the aggression of its previous life (Renew() does not reset it):
    // below 50 TargetAssess cancels every secondary target and the unit idles next to enemies.
    // A foreign spawn gets the vanilla aggression of a freshly built unit (yparobo_player).
    if ( foreign )
        unit->setBACT_aggression(unit->_bact_type == BACT_TYPES_UFO ? 25 : 60);
    else
        unit->_aggr = parent->_aggr;
    ypabact_EnableSpawnAtDeathProtection(unit, parent->_at_death_spawn.immunity_time);

    if ( unit->_spawn_units )
        unit->_spawn_last_time = unit->_clock > 0 ? unit->_clock : 1;

    NC_STACK_yparobo *ownerRobo = ypabact_GetSpawnAtDeathOwnerRobo(parent);

    unit->_host_station = ownerRobo;
    if ( ownerRobo )
        unit->setBACT_bactCollisions(ownerRobo->getBACT_bactCollisions());
    else
        unit->setBACT_bactCollisions(parent->getBACT_bactCollisions());

    unit->InheritActiveStatusFromParent(parent);

    // The dead unit's orders mean nothing to a unit of another side: it keeps its own AI.
    if ( foreign )
        unit->_spawnSeparationPending = true;
    else
        unit->InheritSpawnOrders(parent);

    if ( !parent->_at_death_spawn.instant )
    {
        setState_msg state;
        state.setFlags = 0;
        state.unsetFlags = 0;
        state.newStatus = BACT_STATUS_CREATE;
        unit->SetState(&state);
        unit->_scale_time = unit->GetCreationTime(unit->_energy_max * 0.2);
    }

    ypabact_ApplyEjectForce(unit, parent->_at_death_spawn.eject_force);
    world->HistoryAktCreate(unit);

    return unit;
}

void ypabact_AttachSpawnAtDeathLeader(NC_STACK_ypabact *parent, NC_STACK_ypabact *leader)
{
    NC_STACK_ypaworld *world = parent->getBACT_pWorld();
    if ( !world || !leader )
        return;

    NC_STACK_yparobo *ownerRobo = ypabact_GetSpawnAtDeathOwnerRobo(parent);
    if ( ownerRobo )
        ownerRobo->AddSubject(leader);
    else
        world->ypaworld_func134(leader);
}

// The newest Debuff with death_spawn_* replaces the unit's own at_death_spawn_*.
// Runs in Die() while the Debuffs still exist; TrySpawnAtDeath reads the result.
void ypabact_ApplyDebuffDeathSpawn(NC_STACK_ypabact *unit)
{
    if ( unit->_at_death_spawn_done )
        return;

    for (auto it = unit->_debuff_list.rbegin(); it != unit->_debuff_list.rend(); ++it)
    {
        if ( it->death_spawn.vehicles.empty() )
            continue;

        unit->_at_death_spawn = it->death_spawn;
        unit->_at_death_spawn_units = 1;
        unit->_at_death_spawn_owner = it->source_owner > World::OWNER_0 && it->source_owner <= World::OWNER_7
            ? it->source_owner : -1;
        return;
    }
}

void ypabact_TrySpawnAtDeath(NC_STACK_ypabact *parent)
{
    if ( !parent ||
         parent->_at_death_spawn_done ||
         !parent->_at_death_spawn_units ||
         parent->_bact_type == BACT_TYPES_MISSLE ||
         parent->_energy > 0 ||
         (parent->_status_flg & BACT_STFLAG_CLEAN) )
        return;

    parent->_at_death_spawn_done = true;

    NC_STACK_ypaworld *world = parent->getBACT_pWorld();
    if ( !world || world->_isNetGame )
        return;

    const std::vector<World::TVhclProto> &protos = world->GetVhclProtos();
    // Each spawned unit picks one of the listed vehicles; invalid ids are dropped.
    std::vector<int> candidates;
    for (int16_t id : parent->_at_death_spawn.vehicles)
    {
        if ( id > 0 && (size_t)id < protos.size() && protos[id].model_id != BACT_TYPES_NOPE )
            candidates.push_back(id);
    }

    if ( candidates.empty() )
        return;

    const int spawnCount = parent->_at_death_spawn.count;

    NC_STACK_ypabact *squadLeader = nullptr;
    int squadCommandId = dword_5B1128;
    std::vector<NC_STACK_ypabact *> spawned;

    for (int i = 0; i < spawnCount; i++)
    {
        vec3d spawnPos;
        if ( !ypabact_FindSpawnAtDeathPosition(parent, &spawnPos) )
            continue;

        NC_STACK_ypabact *unit = ypabact_CreateSpawnAtDeathUnit(parent, spawnPos,
                                                                candidates[rand() % candidates.size()]);
        if ( !unit )
            continue;

        unit->_commandID = squadCommandId;
        spawned.push_back(unit);

        if ( !squadLeader )
        {
            squadLeader = unit;
            ypabact_AttachSpawnAtDeathLeader(parent, squadLeader);
        }
        else
        {
            squadLeader->AddSubject(unit);
        }
    }

    if ( squadLeader )
        dword_5B1128++;

    // The player controlling the dying unit continues in one of its new units,
    // picked at random, instead of falling back to the Host Station.
    if ( !spawned.empty() && !ypabact_IsForeignDeathSpawn(parent) &&
         (world->_userUnit == parent || world->_viewerBact == parent) )
        ypabact_SafeDetachControlFrom(parent, spawned[rand() % spawned.size()]);
}

void NC_STACK_ypabact::BeforeSoundCarrierUpdate()
{
}

bool NC_STACK_ypabact::HasSpawningChild() const
{
    if ( !_world || _spawn_instant ||
         (_status != BACT_STATUS_NORMAL && _status != BACT_STATUS_IDLE) ||
         (_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) )
        return false;

    for (int32_t gid : _carrier_spawned_gids)
    {
        auto *child = _world->FindLiveBactByGid(gid);
        if ( ypabact_IsCarrierSpawnAliveUnit(child) &&
             child->_status == BACT_STATUS_CREATE && !child->DisableCreationGenesis() &&
             child->_scale_time > 0 )
            return true;
    }
    return false;
}

// snd/pal/shk_spawn_*: one looping slot started when the spawn state begins and
// stopped as soon as it ends (last Genesis child done, death, instant spawner).
// Without spawn keys the slot is empty and startSound plays nothing.
void NC_STACK_ypabact::UpdateSpawnStateSound()
{
    if ( _soundcarrier.Sounds.size() <= World::TVhclProto::SND_SPAWN )
        return;

    const bool active = HasSpawningChild();
    if ( active == _spawn_sound_active )
        return;

    _spawn_sound_active = active;
    if ( active )
        SFXEngine::SFXe.startSound(&_soundcarrier, World::TVhclProto::SND_SPAWN);
    else
        SFXEngine::SFXe.sub_424000(&_soundcarrier, World::TVhclProto::SND_SPAWN);
}

// base_spawn/3ds_spawn/vp_spawn particle emitters: not gated on snd_spawn_*
// being configured, unlike UpdateSpawnStateSound above, so a spawn visual
// with no spawn sound still gets its particles rearmed every time.
void NC_STACK_ypabact::UpdateSpawnStateParticles()
{
    const bool active = HasSpawningChild();
    if ( active == _spawn_particles_active )
        return;

    _spawn_particles_active = active;
    if ( active && _spawn_visual.vp )
        _spawn_visual.vp->RearmParticles();
}

static int ypabact_GetCarrierSpawnInterval(int interval)
{
    return interval > 0 ? std::max(1000, interval) : 5000;
}

bool NC_STACK_ypabact::GetCarrierSpawnCountdown(float &progress, bool &waiting)
{
    if ( !CanUseCarrierSpawn() || _world->_isNetGame )
        return false;

    const int interval = ypabact_GetCarrierSpawnInterval(_spawn_interval);
    progress = _spawn_last_time
        ? std::max(0.0f, std::min(1.0f, float(_clock - _spawn_last_time) / interval))
        : 1.0f;
    waiting = progress >= 1.0f && _spawn_waiting;
    return true;
}

void NC_STACK_ypabact::UpdateCarrierSpawn(update_msg *)
{
    if ( !ypabact_CanCarrierSpawn(this) )
        return;

    // V1 is single-player/local only; avoiding unsynchronised network spawns is safer.
    if ( _world->_isNetGame )
        return;

    const int interval = ypabact_GetCarrierSpawnInterval(_spawn_interval);

    if ( _spawn_last_time && _clock - _spawn_last_time < interval )
        return;

    int maxActive = _spawn_max_active > 0 ? _spawn_max_active : 1;
    int activeCount = ypabact_CountCarrierSpawnedUnits(this);
    // Cache the result for the HUD, which must not scan or change gameplay state.
    _spawn_waiting = activeCount >= maxActive || !ypabact_CarrierHasEnemyNearby(this);
    if ( _spawn_waiting )
        return;

    _spawn_last_time = _clock;

    int spawnCount = _spawn_count > 0 ? _spawn_count : 1;
    if ( spawnCount > 8 )
        spawnCount = 8;

    int remainingSlots = maxActive - activeCount;
    if ( spawnCount > remainingSlots )
        spawnCount = remainingSlots;

    NC_STACK_ypabact *squadLeader = nullptr;
    int squadCommandId = dword_5B1128;

    for (int i = 0; i < spawnCount; i++)
    {
        vec3d spawnPos;
        if ( !ypabact_FindCarrierSpawnPosition(this, &spawnPos) )
            continue;

        NC_STACK_ypabact *unit = ypabact_CreateCarrierSpawnedUnit(this, spawnPos);
        if ( !unit )
            continue;

        unit->_commandID = squadCommandId;

        if ( !squadLeader )
        {
            squadLeader = unit;
            ypabact_AttachCarrierSpawnLeader(this, squadLeader);
        }
        else
        {
            squadLeader->AddSubject(unit);
        }

        _carrier_spawned_gids.push_back(unit->_gid);
    }

    if ( squadLeader )
        dword_5B1128++;
}
