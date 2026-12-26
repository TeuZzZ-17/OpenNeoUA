// NC_STACK_ypamissile core: construction, parameters, movement and the property getters/setters. Feature files: ypamissile_blast.cpp (blast, push, armor penetration, direct hits),
// ypamissile_chain.cpp (chain and cluster projectiles), ypamissile_flight.cpp (arc grenade, artillery shell,
// guided bomb), ypamissile_tracer.cpp (weapon tracer visuals), ypamissile_orbiter.cpp (guardian orbiters).
// Shared helpers: ypamissile_internal.h.
// Split from this file:
//   ypamissile_collision.cpp - Missile deflection and collision tests against units and weapons
//   ypamissile_ai.cpp - Missile AI layer 3, renewal, state changes and impact
#include <cinttypes>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include "game/yw.h"
#include "game/ypamissile.h"
#include "game/yparobo.h"
#include "game/yw_net.h"
#include "system/inivals.h"
#include "common/log.h"
#include <algorithm>
#include <cmath>
#include "game/ypamissile_internal.h"

float ypamissile_Clamp01(float value)
{
    if ( value < 0.0 )
        return 0.0;

    if ( value > 1.0 )
        return 1.0;

    return value;
}

bool ypamissile_NormalizeXZ(vec3d *dir)
{
    dir->y = 0.0f;

    float len = dir->length();
    if ( !isfinite(len) || len <= 0.001f )
        return false;

    *dir /= len;
    return true;
}

NC_STACK_ypabact *ypamissile_FindLiveBactByGid(World::RefBactList &list, int32_t gid)
{
    for (NC_STACK_ypabact *unit : list)
    {
        if ( unit->_gid == gid )
        {
            if ( unit->_kidRef.IsListType(World::BLIST_CACHE) || unit->_status == BACT_STATUS_DEAD )
                return nullptr;

            return unit;
        }

        NC_STACK_ypabact *kid = ypamissile_FindLiveBactByGid(unit->_kidList, gid);
        if ( kid )
            return kid;
    }

    return nullptr;
}

size_t NC_STACK_ypamissile::Init(IDVList &stak)
{
    if ( !NC_STACK_ypabact::Init(stak) )
        return 0;

    _bact_type = BACT_TYPES_MISSLE;

    _mislEmitter = nullptr;
    _mislSpecificEnergy.fill(1.0f);
    _mislSpecificEnergyDefined.fill(false);
    _mislEnergyAll = 1.0f;
    _mislLifeTime = 5000;
    _mislHomingTimeRemaining = -1;
    _mislDelayTime = 0;
    _mislType = MISL_BOMB;
    _mislBlastPush = 0.0f;
    ResetRuntimeBlastState();
    ResetOrbiterState();
    _mislClusterSoundCarrier.Clear();
    _mislArmorPenetrationSoundCarrier.Clear();
    _weaponTracer = World::TWeaponTracerConfig();
    _weaponTracerStarted = false;
    _weaponTracerVisualSeed = 0;
    _weaponTracerPoints.clear();

    for( auto& it : stak )
    {
        IDVPair &val = it.second;

        if ( !val.Skip )
        {
            switch (val.ID)
            {
            case BACT_ATT_VIEWER:
                setBACT_viewer(val.Get<bool>());
                break;

            case MISS_ATT_LAUNCHER:
                SetLauncherBact(val.Get<NC_STACK_ypabact *>());
                break;

            case MISS_ATT_TYPE:
                SetMissileType(val.Get<int32_t>());
                break;

            case MISS_ATT_LIFETIME:
                SetLifeTime(val.Get<int32_t>());
                break;

            case MISS_ATT_DELAY:
                SetDelay(val.Get<int32_t>());
                break;

            case MISS_ATT_DRIVETIME:
                SetDriveTime(val.Get<int32_t>());
                break;

            case MISS_ATT_IGNOREBUILDS:
                SetIgnoreBuilds ( val.Get<int32_t>() );
                break;

            default:
                break;
            }
        }
    }

    return 1;
}

size_t NC_STACK_ypamissile::Deinit()
{
    SFXEngine::SFXe.StopCarrier(&_mislClusterSoundCarrier);
    _mislClusterSoundCarrier.Clear();
    SFXEngine::SFXe.StopCarrier(&_mislArmorPenetrationSoundCarrier);
    _mislArmorPenetrationSoundCarrier.Clear();

    return NC_STACK_ypabact::Deinit();
}

size_t NC_STACK_ypamissile::SetParameters(IDVList &stak)
{
    NC_STACK_ypabact::SetParameters(stak);

    for( auto& it : stak )
    {
        IDVPair &val = it.second;

        if ( !val.Skip )
        {
            switch (val.ID)
            {
            case BACT_ATT_VIEWER:
                setBACT_viewer(val.Get<bool>());
                break;

            case MISS_ATT_LAUNCHER:
                SetLauncherBact(val.Get<NC_STACK_ypabact *>());
                break;

            case MISS_ATT_TYPE:
                SetMissileType(val.Get<int32_t>());
                break;

            case MISS_ATT_LIFETIME:
                SetLifeTime(val.Get<int32_t>());
                break;

            case MISS_ATT_DELAY:
                SetDelay(val.Get<int32_t>());
                break;

            case MISS_ATT_DRIVETIME:
                SetDriveTime(val.Get<int32_t>());
                break;

            case MISS_ATT_IGNOREBUILDS:
                SetIgnoreBuilds ( val.Get<int32_t>() );
                break;

            case MISS_ATT_POW_HELI:
                SetPowerHeli(val.Get<int32_t>());
                break;

            case MISS_ATT_POW_TANK:
                SetPowerTank(val.Get<int32_t>());
                break;

            case MISS_ATT_POW_FLYER:
                SetPowerFlyer(val.Get<int32_t>());
                break;

            case MISS_ATT_POW_ROBO:
                SetPowerRobo(val.Get<int32_t>());
                break;

            case MISS_ATT_RAD_HELI:
                SetRadiusHeli(val.Get<float>());
                break;

            case MISS_ATT_RAD_TANK:
                SetRadiusTank(val.Get<float>());
                break;

            case MISS_ATT_RAD_FLYER:
                SetRadiusFlyer(val.Get<float>());
                break;

            case MISS_ATT_RAD_ROBO:
                SetRadiusRobo(val.Get<float>());
                break;

            case MISS_ATT_STHEIGHT:
                SetStartHeight(val.Get<float>());
                break;

            default:
                break;
            }
        }
    }

    return 1;
}

void NC_STACK_ypamissile::AI_layer1(update_msg *arg)
{
    _collisionOldRotation = _rotation;
    _collisionOldRotationValid = true;

    if ( !_mislClusterSoundCarrier.Sounds.empty() )
        SFXEngine::SFXe.UpdateSoundCarrier(&_mislClusterSoundCarrier);

    if ( !_mislArmorPenetrationSoundCarrier.Sounds.empty() )
        SFXEngine::SFXe.UpdateSoundCarrier(&_mislArmorPenetrationSoundCarrier);

    UpdatePendingChainJump(arg);

    if ( _status == BACT_STATUS_DEAD )
        _yls_time -= arg->frameTime;


    if ( _primTtype )
    {
        if ( _primTtype == BACT_TGT_TYPE_UNIT )
            _target_vec = _primT.pbact->_position - _position;
        else
            _target_vec = _primTpos - _position;
    }

    AI_layer2(arg);
}

void NC_STACK_ypamissile::AI_layer2(update_msg *arg)
{
    AI_layer3(arg);
    UpdateWeaponTracer();
}

void NC_STACK_ypamissile::Render(baseRender_msg *arg)
{
    // Preserve the complete existing projectile VP path, including particles,
    // tint, scale and projectile visual motion. The procedural tracer is queued in addition.
    // Additive VP materials need brightness attenuation as well as alpha. The same
    // factor carries the orbiter fade-in: transparent cards (tracy) ignore tint alpha.
    float transferFade = GetArtilleryTransferFadeAlpha();
    if ( _orbiterState != ORBITER_OFF && !_artilleryShellVerticalBarrage )
        transferFade *= GetRenderFadeAlpha();
    if ( transferFade > 0.0f )
    {
        const float previousFade = arg->vpFadeFactor;
        arg->vpFadeFactor *= transferFade;
        NC_STACK_ypabact::Render(arg);
        arg->vpFadeFactor = previousFade;
    }
    RenderWeaponTracer(arg);
}

void NC_STACK_ypamissile::DetonateWeaponCollision(NC_STACK_ypamissile *other)
{
    if ( !other || other == this || _status == BACT_STATUS_DEAD )
        return;

    // Either projectile may own the missile camera. Return both viewers
    // before marking the projectiles dead.
    other->ResetViewing();
    ResetViewing();

    setState_msg deathState;
    deathState.unsetFlags = 0;
    deathState.setFlags = 0;
    deathState.newStatus = BACT_STATUS_DEAD;

    // Projectile contact has no payload impact or physical destruction FX.
    if ( other->_status != BACT_STATUS_DEAD )
        other->SetStateInternal(&deathState, false);

    SetStateInternal(&deathState, false);
}

void NC_STACK_ypamissile::ChangeSectorEnergy(yw_arg129 *arg)
{
    // Use the weapon model here: a deflected round can leave the artillery flight path
    // and reach this same damage path as an ordinary projectile.
    const World::TWeapProto *ownProto = GetWeaponProto();
    if ( arg->field_10 > 0 && _owner != World::OWNER_0 &&
         (_isArtilleryShellProjectile || (ownProto && ownProto->IsArtilleryShell())) )
    {
        const Common::Point cellId = World::PositionToSectorID(arg->pos);
        if ( _world->IsSector(cellId) )
        {
            const cellArea &cell = _world->SectorAt(cellId);
            if ( cell.owner == _owner && cell.HasFunctionalBuilding() )
                return;
        }
    }

    NC_STACK_ypabact::ChangeSectorEnergy(arg);
}

const char *NC_STACK_ypamissile::GetAreaBuildingSkipReason(const cellArea &cell, int bldX, int bldY) const
{
    if ( !cell.IsGamePlaySector() || cell.PurposeType == cellArea::PT_NONE || cell.PurposeType == cellArea::PT_CONSTRUCTING )
    {
        if ( !cell.IsGamePlaySector() )
            return "non_gameplay_sector";
        if ( cell.PurposeType == cellArea::PT_NONE )
            return "no_functional_building";
        return "constructing";
    }

    if ( cell.buildings_health.Get(bldX, bldY) <= 0 )
        return "destroyed_slot";

    // Direct energy replaces blast damage on the struck slot.
    if ( _energy > 0 && IsDirectHitBuilding(cell.CellId, bldX, bldY) )
        return "direct_hit";

    return nullptr;
}

const char *NC_STACK_ypamissile::GetAreaSectorSkipReason(const cellArea &cell, int bldX, int bldY) const
{
    if ( !cell.IsGamePlaySector() )
        return "non_gameplay_sector";

    if ( cell.PurposeType != cellArea::PT_NONE )
        return "functional_building_layer";

    if ( cell.buildings_health.Get(bldX, bldY) <= 0 )
        return "destroyed_slot";

    // Direct energy replaces blast damage on the struck slot.
    if ( _energy > 0 && IsDirectHitSector(cell.CellId, bldX, bldY) )
        return "direct_hit";

    return nullptr;
}

void NC_STACK_ypamissile::AttachDelayedDetonationToTarget(NC_STACK_ypabact *target)
{
    if ( !target )
        return;

    _mislAttachedToTarget = true;
    _mislAttachTargetGid = target->_gid;
    _mislAttachOffset = _position - target->_position;
    _mislLastAttachedPosition = _position;
    _mislType = MISL_INTERNAL;
    _mislFlags |= FLAG_MISL_COUNTDELAY;
    _fly_dir_length = 0.0;
    _mislDirectPushRecipientGids.clear();

    // delay_time_debuff_id belongs to the successful attachment event, not to
    // the later explosion. Reuse the normal Debuff runtime so duration,
    // refresh, Host Station rules and all future Debuff behavior stay shared.
    World::TWeapProto *wproto = GetWeaponProto();
    if ( wproto && wproto->delay_time_debuff.valid )
        target->ApplyDebuff(wproto->delay_time_debuff, _mislEmitter);
}

bool NC_STACK_ypamissile::BeginBoomerangReturn()
{
    if (_boomerangReturnMode == World::TWeapProto::BOOMERANG_NONE || _boomerangReturning ||
        _mislClusterChild || !_world || !_world->FindLiveBactByGid(_boomerangEmitterGid))
        return false;
    _boomerangReturnSpeed = _fly_dir_length;
    if (!std::isfinite(_boomerangReturnSpeed) || _boomerangReturnSpeed <= 0)
        return false;
    _boomerangReturning = true;
    _boomerangReturnElapsed = 0;
    _boomerangReturnHitGids.clear();
    _mislArmorPenetratedGids.clear();
    return true;
}

void NC_STACK_ypamissile::FinishBoomerangReturn(bool reachedEmitter)
{
    _boomerangReturning = false;
    setState_msg state{};
    state.newStatus = BACT_STATUS_DEAD;
    SetStateInternal(&state, false, reachedEmitter);
    SetVP(nullptr);
    // Keep the normal projectile death timer for the hit sound, shake and palette.
    if (!reachedEmitter)
        _yls_time = 0;
    ResetViewing();
}

void NC_STACK_ypamissile::ApplyBoomerangWorldImpact(const vec3d &position)
{
    const vec3d end = _position;
    _position = position;
    const bool damageWorld = (!(_mislFlags & FLAG_MISL_IGNOREBUILDS) || _pSector->PurposeType == cellArea::PT_NONE) &&
        (!_world->_isNetGame || (_world->_userRobo && _world->_userRobo->_owner == _owner));
    if (damageWorld)
    {
        RememberDirectHitBuildingAt(position);
        RememberDirectHitSectorAt(position);
    }
    Impact();
    if (damageWorld)
    {
        yw_arg129 damage{};
        damage.pos.x = position.x; damage.pos.z = position.z;
        damage.field_10 = _energy; damage.unit = _mislEmitter;
        ChangeSectorEnergy(&damage);
    }
    _position = end;
}

void NC_STACK_ypamissile::UpdateBoomerangReturn(update_msg *arg)
{
    NC_STACK_ypabact *emitter = _world->FindLiveBactByGid(_boomerangEmitterGid);
    if (!emitter || arg->frameTime > 30000 - _boomerangReturnElapsed)
    {
        FinishBoomerangReturn(false);
        return;
    }
    _boomerangReturnElapsed += std::max(0, arg->frameTime);
    _mislEmitter = emitter;
    const vec3d target = emitter->GetBodyPosition() + emitter->GetBodyRotation().Transpose().Transform(_boomerangFireLocal);
    vec3d direction = target - _position;
    const float distance = direction.normalise();
    const float step = _boomerangReturnSpeed * std::max(0, arg->frameTime) * 0.006f;
    if (distance <= step + 0.001f)
    {
        _position = target;
        FinishBoomerangReturn(true);
        return;
    }
    _old_pos = _position;
    _fly_dir = direction;
    _position += direction * step;
    AlignMissile();
    _world->ypaworld_func145(this);
    const vec3d end = _position;
    NC_STACK_ypabact *hit = nullptr;
    if (TubeCollisionTest(true, &hit))
    {
        for (auto *unit : _mislDirectHitUnits)
            if (unit) _boomerangReturnHitGids.push_back(unit->_gid);
        Impact();
    }
    _position = end;
    ypaworld_arg136 contact{};
    contact.stPos = _old_pos;
    contact.vect = end - _old_pos;
    TraceWorldCollision(&contact);
    TBuildingHitRef slot;
    if (contact.isect && GetSectorSlotAtPosition(contact.isectPos, &slot.cellId, &slot.bldX, &slot.bldY) &&
        std::none_of(_boomerangReturnWorldHits.begin(), _boomerangReturnWorldHits.end(),
            [&](const TBuildingHitRef &hit) { return hit.cellId == slot.cellId && hit.bldX == slot.bldX && hit.bldY == slot.bldY; }))
    {
        _boomerangReturnWorldHits.push_back(slot);
        ApplyBoomerangWorldImpact(contact.isectPos);
    }
}

void NC_STACK_ypamissile::DetonateAtContact(NC_STACK_ypabact *directHit)
{
    DetonateKamikazePayload(directHit);
}

void NC_STACK_ypamissile::DetonateKamikazePayload(NC_STACK_ypabact *directHit)
{
    if ( _status == BACT_STATUS_DEAD )
        return;

    if ( directHit &&
         directHit != this &&
         directHit != _mislEmitter &&
         directHit->_bact_type != BACT_TYPES_MISSLE &&
         directHit->_status != BACT_STATUS_DEAD )
    {
        ApplyDirectHitToBact(directHit);
    }

    Impact();

    setState_msg arg78;
    arg78.unsetFlags = 0;
    arg78.setFlags = 0;
    arg78.newStatus = BACT_STATUS_DEAD;

    SetState(&arg78);

    StartChainFXByTrigger(World::TChainFXConfig::TRIGGER_IMPACT_WORLD);
    StartDestFXByType(World::DestFX::FX_MEGADETH);
}

World::TWeapProto *NC_STACK_ypamissile::GetWeaponProto() const
{
    return _world ? _world->FindWeaponProto(_vehicleID) : nullptr;
}

bool NC_STACK_ypamissile::HasImpactCrater() const
{
    const World::TWeapProto *wproto = GetWeaponProto();
    // Where an ability missile lands, the ability does the digging.
    return !_abilityStrikeSerial && wproto && wproto->crater.defined && wproto->LeavesGroundMarks();
}

// OpenNeoUA custom: crater_radius / crater_depth dig the ground at a real
// world hit, once per shot. SpawnTerrainCrater refuses roofs, walls and netgames.
void NC_STACK_ypamissile::MakeImpactCrater(const ypaworld_arg136 &hit)
{
    if ( _impactCraterMade || !HasImpactCrater() )
        return;

    _impactCraterMade = true;
    _world->SpawnTerrainCrater(GetWeaponProto()->crater, hit);
}

// OpenNeoUA custom: decal and crater of a shot that stayed stuck for delay_time, made when it
// detonates. The surface is found again with a short trace along the flight direction, since the
// collision data of the first contact must not be kept (it can be reused by later traces).
void NC_STACK_ypamissile::MakePendingWorldMark()
{
    if ( !_pendingWorldMark )
        return;

    _pendingWorldMark = false;

    vec3d dir = _pendingWorldMarkDir;
    if ( dir.normalise() <= 0.001 )
        return;

    ypaworld_arg136 hit;
    hit.stPos = _position - dir * 10.0;
    hit.vect = dir * 30.0;
    hit.flags = 0;

    TraceWorldCollision(&hit);

    // The surface may be gone (building destroyed meanwhile): then nothing is marked.
    if ( !hit.isect )
        return;

    StartChainFXByTrigger(World::TChainFXConfig::TRIGGER_IMPACT_WORLD, &hit);
    MakeImpactCrater(hit);
}

void NC_STACK_ypamissile::AlignMissile(float dtime)
{
    if ( _fly_dir != vec3d(0.0, 0.0, 0.0) )
    {
        vec3d dir = _rotation.AxisZ(); // Get Z-axis, as dir
        vec3d u = vec3d::Normalise(dir * _fly_dir); // vector cross product

        // If length == 0 - no rotation
        if ( u.length() > 0.0 )
        {
            //scalar cross product
            float rotAngle = clp_acos( dir.dot(_fly_dir) );

            if ( _mislType == MISL_BOMB )
            {
                if ( dtime != 0.0 )
                {
                    float mxrot = _maxrot * dtime;

                    if ( rotAngle < -mxrot )
                        rotAngle = -mxrot;

                    if ( rotAngle > mxrot )
                        rotAngle = mxrot;
                }
            }

            if ( fabs(rotAngle) > BOMB_MIN_ANGLE )
                _rotation *= mat3x3::AxisAngle(u, rotAngle);
        }

        // Fix camera Z-axis rotation
        if ( _mislFlags & FLAG_MISL_VIEW )
        {
            float ZAngle = clp_acos( _rotation.AxisX().XZ().length() ); // Get degree of current Z-axis rotation

            if ( _rotation.m11 < 0.0 )
                ZAngle = C_PI - ZAngle;

            if ( _rotation.m01 < 0.0 )
                ZAngle = -ZAngle;

            _rotation = mat3x3::RotateZ(-ZAngle) * _rotation;
        }
    }
}

void NC_STACK_ypamissile::AlignMissileByNormal(const vec3d &normal)
{
    vec3d UpVector = _rotation.AxisY();

    vec3d vaxis = UpVector * normal;

    if ( vaxis.normalise() != 0.0 )
    {
        float angle = clp_acos( UpVector.dot(normal) );

        if ( fabs(angle) > BACT_MIN_ANGLE )
            _rotation *= mat3x3::AxisAngle(vaxis, angle);
    }
}

NC_STACK_ypamissile::NC_STACK_ypamissile()
{
    _mislType = 0;
    _mislEmitter = nullptr;
    _mislLifeTime = 0;
    _mislDriveTime = 0;
    _mislDelayTime = 0;
    _mislFlags = 0;
    _mislStartHeight = 0.;
    _mislEnergyHeli = 0.;
    _mislEnergyTank = 0.;
    _mislEnergyFlyer = 0.;
    _mislEnergyRobo = 0.;
    _mislBlastFalloff = 0;
    _mislClusterGeneration = 0;
    _artilleryShellImpactOnSurface = false;
    _impactCraterMade = false;
    _pendingWorldMark = false;
}

void NC_STACK_ypamissile::setBACT_viewer(bool vwr)
{
    NC_STACK_ypabact::setBACT_viewer(vwr);

    if ( vwr )
        _mislFlags |= FLAG_MISL_VIEW;
    else
        _mislFlags &= ~FLAG_MISL_VIEW;
}

void NC_STACK_ypamissile::SetLauncherBact(NC_STACK_ypabact *bact)
{
    if(!_mislEmitter&&bact)
        _debugPlayerProjectile=bact->IsPlayerTimeOwner();
    _mislEmitter = bact;
    _boomerangReturnMode = World::TWeapProto::BOOMERANG_NONE;
    const World::TWeapProto *proto = bact ? GetWeaponProto() : nullptr;
    if (proto)
    {
        if (!proto->IsLaser() && !proto->IsArtilleryShell() && !proto->IsKamikaze() && proto->delay_time <= 0)
            _boomerangReturnMode = proto->boomerang_return_mode;
        _boomerangEmitterGid = bact->_gid;
        _boomerangFireLocal = bact->GetBodyRotation().Transform(_position - bact->GetBodyPosition());
    }

}

void NC_STACK_ypamissile::SetMissileType(int tp)
{
    _mislType = tp;
}

void NC_STACK_ypamissile::SetLifeTime(int time)
{
    _mislLifeTime = time;
}

void NC_STACK_ypamissile::SetDelay(int delay)
{
    _mislDelayTime = delay;
}

void NC_STACK_ypamissile::SetDriveTime(int time)
{
    _mislDriveTime = time;
}

void NC_STACK_ypamissile::SetHomingTime(int time)
{
    _mislHomingTimeRemaining = time > 0 ? time : -1;
}

void NC_STACK_ypamissile::SetHomingForce(float turnRate)
{
    _mislHomingForce = turnRate;
}

void NC_STACK_ypamissile::DisableHoming()
{
    _mislHomingTimeRemaining = 0;
    _mislHomingForce = 0.0f;
    _mislHomingExitDirection = vec3d(0.0, 0.0, 0.0);
}

void NC_STACK_ypamissile::SetIgnoreBuilds(int ign)
{
    if ( ign )
        _mislFlags |= FLAG_MISL_IGNOREBUILDS;
    else
        _mislFlags &= ~FLAG_MISL_IGNOREBUILDS;
}

void NC_STACK_ypamissile::SetPowerHeli(int po)
{
    _mislEnergyHeli = po * 0.001;
}

void NC_STACK_ypamissile::SetPowerTank(int po)
{
    _mislEnergyTank = po * 0.001;
}

void NC_STACK_ypamissile::SetPowerFlyer(int po)
{
    _mislEnergyFlyer = po * 0.001;
}

void NC_STACK_ypamissile::SetPowerRobo(int po)
{
    _mislEnergyRobo = po * 0.001;
}

void NC_STACK_ypamissile::SetRadiusHeli(float rad)
{
    _mislRadiusHeli = rad;
}

void NC_STACK_ypamissile::SetRadiusTank(float rad)
{
    _mislRadiusTank = rad;
}

void NC_STACK_ypamissile::SetRadiusFlyer(float rad)
{
    _mislRadiusFlyer = rad;
}

void NC_STACK_ypamissile::SetRadiusRobo(float rad)
{
    _mislRadiusRobo = rad;
}

void NC_STACK_ypamissile::SetStartHeight(float posy)
{
    _mislStartHeight = posy;
}

void NC_STACK_ypamissile::SetClusterSpawnedChild(bool child)
{
    _mislClusterChild = child;
    _mislClusterDone = child;
    _mislClusterAge = 0;
}

void NC_STACK_ypamissile::ConfigureSpawnedProjectileBase(
    NC_STACK_ypabact *launcher,
    NC_STACK_yparobo *hostStation,
    uint8_t owner,
    const vec3d &direction)
{
    SetLauncherBact(launcher);
    SetStartHeight(_position.y);
    _owner = owner;
    _host_station = hostStation;
    _fly_dir = direction;
}

NC_STACK_ypabact *NC_STACK_ypamissile::GetLauncherBact()
{
    return _mislEmitter;
}

int NC_STACK_ypamissile::GetMissileType()
{
    return _mislType;
}

int NC_STACK_ypamissile::GetLifeTime()
{
    return _mislLifeTime;
}

int NC_STACK_ypamissile::GetDelay()
{
    return _mislDelayTime;
}

int NC_STACK_ypamissile::GetDriveTime()
{
    return _mislDriveTime;
}

int NC_STACK_ypamissile::GetIgnoreBuilds()
{
    return (_mislFlags & FLAG_MISL_IGNOREBUILDS) != 0;
}

int NC_STACK_ypamissile::GetPowerHeli()
{
    return _mislEnergyHeli * 1000.0;
}

int NC_STACK_ypamissile::GetPowerTank()
{
    return _mislEnergyTank * 1000.0;
}

int NC_STACK_ypamissile::GetPowerFlyer()
{
    return _mislEnergyFlyer * 1000.0;
}

int NC_STACK_ypamissile::GetPowerRobo()
{
    return _mislEnergyRobo * 1000.0;
}

float NC_STACK_ypamissile::GetRadiusHeli()
{
    return _mislRadiusHeli;
}

float NC_STACK_ypamissile::GetRadiusTank()
{
    return _mislRadiusTank;
}

float NC_STACK_ypamissile::GetRadiusFlyer()
{
    return _mislRadiusFlyer;
}

float NC_STACK_ypamissile::GetRadiusRobo()
{
    return _mislRadiusRobo;
}

float NC_STACK_ypamissile::GetStartHeight()
{
    return _mislStartHeight;
}
