// Missile AI layer 3, renewal, state changes and impact.
#include <inttypes.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include "game/yw.h"
#include "game/ypamissile.h"
#include "game/yparobo.h"
#include "game/yw_net.h"
#include "system/inivals.h"
#include "common/log.h"
#include <algorithm>
#include <math.h>
#include "game/ypamissile_internal.h"

void NC_STACK_ypamissile::AI_layer3(update_msg *arg)
{
    // OpenNeoUA Orbiter: guard/siege flight is fully isolated (ypamissile_orbiter.cpp);
    // a launched orbiter (FLIGHT) uses the classic path below.
    if (_orbiterState != ORBITER_OFF && _orbiterState != ORBITER_FLIGHT && _status == BACT_STATUS_NORMAL)
    {
        UpdateOrbiter(arg);
        return;
    }
    if (_boomerangReturning && _status == BACT_STATUS_NORMAL)
    {
        UpdateBoomerangReturn(arg);
        return;
    }
    // OpenNeoUA custom: artillery shells use a fully isolated ballistic path so normal
    // missile/bomb behavior is left completely unchanged.
    if ( _isArtilleryShellProjectile )
    {
        UpdateArtilleryShellBallistic(arg);
        return;
    }

    _world->ypaworld_func145(this);

    float v40 = _target_vec.length();

    if ( _mislHomingTimeRemaining != 0 && v40 > 0.1 )
    {
        if ( _primTtype != BACT_TGT_TYPE_DRCT )
            _target_dir = _target_vec / v40;
    }

    _AI_time1 = 0;

    _thraction = _force;

    float v38 = arg->frameTime * 0.001;

    if ( _status == BACT_STATUS_NORMAL )
    {
        _mislClusterAge += arg->frameTime;

        if ( _mislHomingTimeRemaining > 0 )
        {
            if ( arg->frameTime >= _mislHomingTimeRemaining )
            {
                _mislHomingTimeRemaining = 0;
                _mislHomingExitDirection = _fly_dir;
            }
            else
                _mislHomingTimeRemaining -= arg->frameTime;
        }

        if ( TryClusterSplit() )
            return;

        if ( _mislFlags & FLAG_MISL_COUNTDELAY)
            _mislDelayTime -= arg->frameTime;

        if ( _mislAttachedToTarget )
        {
            // Host dead or removed: vanish at once, no blast and no direct hit
            // (same silent death as a projectile-vs-projectile collision).
            if ( !FindAttachedTarget() )
            {
                setState_msg deathState;
                deathState.unsetFlags = 0;
                deathState.setFlags = 0;
                deathState.newStatus = BACT_STATUS_DEAD;

                ResetViewing();
                _mislAttachedToTarget = false;
                _mislAttachTargetGid = 0;
                SetStateInternal(&deathState, false);
                return;
            }

            UpdateAttachedDetonationPosition();
            _world->ypaworld_func145(this);
        }

        if ( (_mislFlags & FLAG_MISL_COUNTDELAY)  &&  _mislDelayTime <= 0 )
        {
            bool applySectorDamage = (!(_mislFlags & FLAG_MISL_IGNOREBUILDS) || _pSector->PurposeType == cellArea::PT_NONE) &&
                                     (!_world->_isNetGame || (_world->_userRobo && _world->_userRobo->_owner == _owner));
            vec3d directDamagePos = _position + _fly_dir * 5.0;

            if ( applySectorDamage )
            {
                RememberDirectHitBuildingAt(directDamagePos);
                RememberDirectHitSectorAt(directDamagePos);
            }

            if ( _mislAttachedToTarget )
            {
                ApplyAttachedDirectHitDamage();
                _mislAttachedToTarget = false;
                _mislAttachTargetGid = 0;
            }

            MakePendingWorldMark();
            Impact();

            _status = BACT_STATUS_DEAD;

            setState_msg arg78;
            arg78.setFlags = BACT_STFLAG_DEATH2;
            arg78.unsetFlags = 0;
            arg78.newStatus = BACT_STATUS_NOPE;

            SetState(&arg78);

            if ( applySectorDamage )
            {
                yw_arg129 v25;

                v25.pos.x = directDamagePos.x;
                v25.pos.z = directDamagePos.z;
                v25.field_10 = _energy;
                v25.unit = _mislEmitter;

                ChangeSectorEnergy(&v25);
            }
        }
        else
        {
            move_msg arg74;

            switch ( _mislType )
            {
            case MISL_BOMB:
                arg74.field_0 = v38;
                arg74.flag = 1;
                if ( _mislVerticalBomb && !ypamissile_HasGuidedBombTarget(this) &&
                     _force > 0.0 && (!_mislGuidedBombDriveLimit || _mislDriveTime >= 0) )
                {
                    arg74.flag = 0;
                    arg74.vec = vec3d(0.0, 1.0, 0.0);
                }
                else if ( _mislHomingTimeRemaining != 0 )
                {
                    // Homing bomb: force pushes toward the target like a missile, and
                    // homing_force adds the extra steering. A missile whose engine has
                    // burned out is also a MISL_BOMB and keeps homing_force until it explodes.
                    if ( _force > 0.0 && (!_mislGuidedBombDriveLimit || _mislDriveTime >= 0) && ypamissile_HasGuidedBombTarget(this) )
                    {
                        arg74.flag = 0;
                        ApplyHomingForce(v38);
                        arg74.vec = CalcForceVector();
                    }
                    else
                    {
                        ApplyHomingForce(v38);
                    }
                }
                Move(&arg74);
                break;

            case MISL_DIRECT:
                arg74.field_0 = v38;
                arg74.flag = 0;
                arg74.vec = CalcForceVector();
                Move(&arg74);
                break;

            case MISL_TARGETED:
                arg74.field_0 = v38;
                arg74.flag = 0;
                if ( _mislHomingTimeRemaining == 0 )
                    arg74.vec = _mislHomingExitDirection.length() > 0.001f ? _mislHomingExitDirection : _fly_dir;
                else
                {
                    ApplyHomingForce(v38);
                    arg74.vec = CalcForceVector();
                }
                Move(&arg74);
                break;

            case MISL_GRENADE:
                arg74.field_0 = v38;
                arg74.vec = _fly_dir;
                arg74.flag = 0;
                Move(&arg74);
                break;

            case MISL_ARC_GRENADE:
                UpdateArcGrenadeBallistic(v38);
                break;

            default:
                break;
            }

            if ( _mislType == MISL_INTERNAL )
                return;

            NC_STACK_ypabact *hitTarget = nullptr;
            bool deflected = false;
            std::optional<vec3d> visualContact;
            if ( TubeCollisionTest(_mislDelayTime <= 0, &hitTarget, &deflected,
                                   _mislDelayTime <= 0 ? &visualContact : nullptr) )
            {
                // A launched orbiter with more strikes turns this hit into strike 1.
                if ( hitTarget && hitTarget->_bact_type != BACT_TYPES_MISSLE && _mislDelayTime <= 0 &&
                     ContinueOrbiterSiege(hitTarget) )
                    return;
                if (_boomerangReturnMode == World::TWeapProto::BOOMERANG_LIFETIME_OR_IMPACT &&
                    hitTarget && hitTarget->_bact_type != BACT_TYPES_MISSLE && BeginBoomerangReturn())
                {
                    Impact();
                    return;
                }
                if ( hitTarget && hitTarget->_bact_type == BACT_TYPES_MISSLE )
                {
                    DetonateWeaponCollision(dynamic_cast<NC_STACK_ypamissile *>(hitTarget));
                    return;
                }

                ResetViewing();

                if ( _mislDelayTime > 0 )
                {
                    AttachDelayedDetonationToTarget(hitTarget);
                    _mislDirectHitUnits.clear();
                    return;
                }

                setState_msg arg78;
                Impact();
                arg78.newStatus = BACT_STATUS_DEAD;
                arg78.unsetFlags = 0;
                arg78.setFlags = 0;

                SetStateInternal(&arg78, true, true, visualContact ? &*visualContact : nullptr);

                return;
            }

            if ( deflected )
                return;

            ypaworld_arg136 arg136;
            arg136.stPos = _old_pos;
            arg136.vect = _position - _old_pos;
            arg136.flags = 0;

            TraceWorldCollision(&arg136);

            if ( arg136.isect )
            {
                vec3d impactNormal = arg136.skel->polygons[ arg136.polyID ].Normal();

                // Ground decals consume the actual collision data before a
                // later trace can mutate a shared filler/slurp skeleton.
                // A shot that now waits delay_time on the surface marks it when it
                // detonates instead (MakePendingWorldMark).
                if ( _mislDelayTime > 0 )
                {
                    _pendingWorldMark = true;
                    _pendingWorldMarkDir = arg136.vect;
                }
                else
                {
                    StartChainFXByTrigger(World::TChainFXConfig::TRIGGER_IMPACT_WORLD, &arg136);
                    MakeImpactCrater(arg136);
                }

                // Remember the surface normal, facing away from the incoming shot, for a cluster burst.
                {
                    vec3d away = impactNormal;
                    if ( away.normalise() > 0.001f )
                    {
                        if ( away.dot(_fly_dir) > 0.0f )
                            away = away * -1.0f;
                        _mislGroundNormal = away;
                        _mislGroundNormalValid = true;
                    }
                }

                AlignMissileByNormal( impactNormal );

                _position = arg136.isectPos;

                if (_boomerangReturnMode == World::TWeapProto::BOOMERANG_LIFETIME_OR_IMPACT && BeginBoomerangReturn())
                {
                    ApplyBoomerangWorldImpact(_position);
                    return;
                }

                ResetViewing();

                _mislType = MISL_INTERNAL;
                _mislFlags |= FLAG_MISL_COUNTDELAY;

                if ( !_mislDelayTime )
                {
                    bool applySectorDamage = (!(_mislFlags & FLAG_MISL_IGNOREBUILDS) || _pSector->PurposeType == cellArea::PT_NONE) &&
                                             (!_world->_isNetGame || (_world->_userRobo && _world->_userRobo->_owner == _owner));
                    vec3d directDamagePos = _position + _fly_dir * 5.0;

                    if ( applySectorDamage )
                    {
                        RememberDirectHitBuildingAt(directDamagePos);
                        RememberDirectHitSectorAt(directDamagePos);
                    }

                    Impact();

                    _status = BACT_STATUS_DEAD;

                    setState_msg arg78;
                    arg78.setFlags = BACT_STFLAG_DEATH2;
                    arg78.unsetFlags = 0;
                    arg78.newStatus = BACT_STATUS_NOPE;

                    const vec3d *worldContact = HasManualCompoundCollision() && !UsesLegacyRadiusCollision()
                        ? &arg136.isectPos : nullptr;
                    SetStateInternal(&arg78, true, true, worldContact);

                    if ( applySectorDamage )
                    {
                        yw_arg129 v25;

                        v25.pos.x = directDamagePos.x;
                        v25.pos.z = directDamagePos.z;
                        v25.field_10 = _energy;
                        v25.unit = _mislEmitter;

                        ChangeSectorEnergy(&v25);
                    }
                }

                int a4 = _mislEmitter->getBACT_inputting();

                if ( a4 )
                {
                    if ( _mislEmitter->IsParentMyRobo() )
                    {
                        setTarget_msg arg67;
                        arg67.tgt_type = BACT_TGT_TYPE_CELL;
                        arg67.tgt_pos = _position;
                        arg67.priority = 0;

                        _mislEmitter->SetTarget(&arg67);
                    }
                }
            }
            else
            {
                // A purely ballistic Arc Grenade has no powered drive phase.
                // Once delayed homing activates it is MISL_TARGETED and follows
                // the normal drive-time/fallout policy from that point onward.
                if ( _mislType != MISL_ARC_GRENADE )
                {
                    _mislDriveTime -= arg->frameTime;

                    if ( _mislDriveTime < 0 )
                    {
                        _mislType = MISL_BOMB;

                        _airconst = 10.0;
                        _airconst_static = 10.0;
                    }
                }

                _mislLifeTime -= arg->frameTime;

                if ( _mislLifeTime >= 0 )
                {
                    AlignMissile( arg->frameTime * 0.001 );
                }
                else
                {
                    if (BeginBoomerangReturn())
                        return;
                    Impact();

                    setState_msg arg78;
                    arg78.unsetFlags = 0;
                    arg78.setFlags = 0;
                    arg78.newStatus = BACT_STATUS_DEAD;

                    SetState(&arg78);

                    ResetViewing();
                }
            }
        }
    }
}

void NC_STACK_ypamissile::User_layer(update_msg *arg)
{
    _old_pos = _position;

    if (_status == BACT_STATUS_NORMAL)
        AI_layer1(arg);
    else
        ResetViewing();
}

void NC_STACK_ypamissile::Move(move_msg *arg)
{
    _old_pos = _position;

    // Movement, collision and lifetime remain active after guidance expires.
    if ( arg->flag != 2 )
    {
        float v8;

        // A vertical_bomb thrusts toward targets above and below it: bomb gravity (4x) would
        // pull it down faster than any realistic thrust can lift it.
        if ( _status != BACT_STATUS_DEAD && (_mislType != MISL_BOMB || _mislVerticalBomb) )
            v8 = _mass * 9.80665;
        else
            v8 = _mass * 39.2266;

        vec3d v26(0.0, 0.0, 0.0);

        if ( !(arg->flag & 1) )
            v26 = arg->vec * _thraction;

        vec3d vec1 = vec3d(0.0, v8, 0.0) + v26 - _fly_dir * (_fly_dir_length * _airconst);

        float v33 = vec1.normalise();

        if ( v33 > 0.0 )
        {
            vec3d v36 = _fly_dir * _fly_dir_length + vec1 * (v33 / _mass * arg->field_0);

            float v32 = v36.length();

            if ( v32 > 0.0 )
                v36 /= v32;

            _fly_dir = v36;

            _fly_dir_length = v32;
        }
    }

    _position += _fly_dir * (_fly_dir_length * arg->field_0 * 6.0);

    CorrectPositionInLevelBox(nullptr);
}

void NC_STACK_ypamissile::SetState(setState_msg *arg)
{
    SetStateInternal(arg);
}

void NC_STACK_ypamissile::Renew()
{
    NC_STACK_ypabact::Renew();
    _debugPlayerProjectile=false;
    _mislEmitter=nullptr;
    _boomerangReturnMode = World::TWeapProto::BOOMERANG_NONE;
    _boomerangReturning = false;
    _boomerangReturnElapsed = 0;
    _boomerangEmitterGid = 0;
    _boomerangReturnSpeed = 0;
    _boomerangFireLocal = vec3d();
    _boomerangReturnHitGids.clear();
    _boomerangReturnWorldHits.clear();

    // Missiles are recycled from the world's dead cache. Never let the
    // previous shot's fine energy snapshot leak into a new projectile before
    // ypaworld_func147() reconfigures it.
    _mislSpecificEnergy.fill(1.0f);
    _mislSpecificEnergyDefined.fill(false);
    _mislEnergyAll = 1.0f;

    _mislFlags  = 0;
    _mislDelayTime = 0;
    _mislHomingTimeRemaining = -1;
    _mislHomingExitDirection = vec3d(0.0, 0.0, 0.0);
    _mislGuidedBombDriveLimit = false;
    _mislVerticalBomb = false;
    _mislHomingForce = 0.0f;
    _mislBlastFalloff = 0;
    _mislBlastPush = 0.0f;
    _mislDirectPush = 0.0f;
    ResetRuntimeBlastState();
    ResetOrbiterState();
    SFXEngine::SFXe.StopCarrier(&_mislClusterSoundCarrier);
    _mislClusterSoundCarrier.Clear();
    _weaponTracer = World::TWeaponTracerConfig();
    _weaponTracerStarted = false;
    _weaponTracerVisualSeed = 0;
    _weaponTracerPoints.clear();

    // OpenNeoUA custom: clear Arc Grenade ballistic state on recycle.
    _arcGrenadeVelocity = vec3d(0.0, 0.0, 0.0);
    _arcGrenadeGravity = 9.80665f;

    // OpenNeoUA custom: clear artillery shell state on recycle.
    _isArtilleryShellProjectile = false;
    _artilleryShellStartPos  = vec3d(0.0, 0.0, 0.0);
    _artilleryShellTargetPos = vec3d(0.0, 0.0, 0.0);
    _artilleryShellElapsed    = 0;
    _artilleryShellFlightTime = 0;
    _artilleryShellArcHeight  = 0.0;
    _artilleryShellImpactOnSurface = false;
    _impactCraterMade = false;
    _pendingWorldMark = false;
    _artilleryShellVerticalBarrage = false;
    _artilleryShellVerticalTransferred = false;
    _artilleryShellVerticalApexOffset = vec3d(0.0, 0.0, 0.0);
    _artilleryShellVerticalAscentTime = 0;
    _artilleryShellVerticalFallStartTime = 0;
    _artilleryShellVerticalDescentTime = 0;
    _artilleryShellTransferFadeInOut = {};

    setBACT_yourLastSeconds(3000);
}

size_t NC_STACK_ypamissile::SetStateInternal(setState_msg *arg)
{
    return SetStateInternal(arg, true);
}

size_t NC_STACK_ypamissile::SetStateInternal(setState_msg *arg, bool allowConfiguredEffects, bool playHitEffects,
                                            const vec3d *visualContact)
{
    SFXEngine::SFXe.sub_424000(&_soundcarrier, 2);
    SFXEngine::SFXe.sub_424000(&_soundcarrier, 0);
    const bool preserveClusterLaunch = allowConfiguredEffects && _mislClusterGeneration > 0 &&
        (arg->newStatus == BACT_STATUS_DEAD || (arg->setFlags & BACT_STFLAG_DEATH2));
    if ( preserveClusterLaunch && _soundcarrier.Sounds.size() > World::TWeapProto::SND_LAUNCH )
    {
        TSoundSource &launch = _soundcarrier.Sounds[World::TWeapProto::SND_LAUNCH];
        launch.SetPFxEnable(false);
        launch.SetShkEnable(false);
    }
    else
        SFXEngine::SFXe.sub_424000(&_soundcarrier, 1);

    if ( arg->newStatus )
        _status = arg->newStatus;

    if ( arg->setFlags )
        _status_flg |= arg->setFlags;

    if ( arg->unsetFlags )
        _status_flg &= ~arg->unsetFlags;

    if ( arg->newStatus == BACT_STATUS_DEAD )
    {
        FreezeProjectileVisualMotion();
        SetVP(_vp_dead);

        SFXEngine::SFXe.StopCarrier(&_mislArmorPenetrationSoundCarrier);
        if (playHitEffects)
            SFXEngine::SFXe.startSound(&_soundcarrier, World::TWeapProto::SND_HIT);

        if ( allowConfiguredEffects )
        {
            StartChainFXByTrigger(World::TChainFXConfig::TRIGGER_DETONATE,
                                  nullptr, nullptr, nullptr, nullptr, visualContact);
            StartDestFXByType(World::DestFX::FX_DEATH);
        }
        else
        {
            std::vector<World::TChainFXConfig> visualFX;
            for (const World::TChainFXConfig &fx : _chainFX)
            {
                if ( fx.trigger != World::TChainFXConfig::TRIGGER_DETONATE )
                    continue;
                World::TChainFXConfig playback;
                if ( _world->ResolveChainVisualFX(fx, playback) )
                    visualFX.push_back(std::move(playback));
            }
            StartChainFXByTrigger(World::TChainFXConfig::TRIGGER_DETONATE,
                                  nullptr, &visualFX);
        }

        _fly_dir_length = 0;
    }

    if ( arg->newStatus == BACT_STATUS_NORMAL )
    {
        ResetProjectileVisualMotionFreeze();
        SetVP(_vp_normal);

        SFXEngine::SFXe.startSound(&_soundcarrier, 0);
    }

    if ( arg->unsetFlags == BACT_STFLAG_DEATH2 )
    {
        ResetProjectileVisualMotionFreeze();
        SetVP(_vp_normal);

        SFXEngine::SFXe.startSound(&_soundcarrier, 0);
    }

    if ( arg->setFlags == BACT_STFLAG_DEATH2 )
    {
        _status = BACT_STATUS_DEAD;

        FreezeProjectileVisualMotion();
        SetVP(_vp_megadeth);

        SFXEngine::SFXe.StopCarrier(&_mislArmorPenetrationSoundCarrier);
        SFXEngine::SFXe.startSound(&_soundcarrier, 2);

        StartChainFXByTrigger(World::TChainFXConfig::TRIGGER_IMPACT_WORLD,
                              nullptr, nullptr, nullptr, nullptr, visualContact);
        StartDestFXByType(World::DestFX::FX_MEGADETH);

        _fly_dir_length = 0;
    }

    return 1;
}

void NC_STACK_ypamissile::ConfigureSuicideViewerReturn(
    const std::vector<int32_t> &squadGids, int32_t hostGid)
{
    _suicideViewerReturnGids = squadGids;
    _suicideViewerHostGid = hostGid;
}

bool ypamissile_IsUsableSuicideReturn(NC_STACK_ypabact *candidate)
{
    return candidate && candidate->_energy > 0 &&
           candidate->_status != BACT_STATUS_DEAD &&
           candidate->_status != BACT_STATUS_CREATE &&
           candidate->_status != BACT_STATUS_BEAM &&
           !(candidate->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) &&
           candidate->_bact_type != BACT_TYPES_MISSLE &&
           candidate->_bact_type != BACT_TYPES_GUN &&
           !candidate->ShouldHideFromStrategicUI();
}

void NC_STACK_ypamissile::ResetViewing()
{
    if ( !getBACT_viewer() )
        return;

    setBACT_viewer(false);
    setBACT_inputting(false);

    NC_STACK_ypabact *returnUnit = nullptr;
    if ( !_suicideViewerReturnGids.empty() || _suicideViewerHostGid )
    {
        for ( int32_t gid : _suicideViewerReturnGids )
        {
            NC_STACK_ypabact *candidate = _world ? _world->FindLiveBactByGid(gid) : nullptr;
            if ( ypamissile_IsUsableSuicideReturn(candidate) )
            {
                returnUnit = candidate;
                break;
            }
        }

        if ( !returnUnit && _suicideViewerHostGid && _world )
        {
            NC_STACK_ypabact *host = _world->FindLiveBactByGid(_suicideViewerHostGid);
            if ( ypamissile_IsUsableSuicideReturn(host) )
                returnUnit = host;
        }

        _suicideViewerReturnGids.clear();
        _suicideViewerHostGid = 0;
    }

    if ( returnUnit )
    {
        returnUnit->setBACT_viewer(true);
        returnUnit->setBACT_inputting(true);
        returnUnit->ArmSuicideHandoffFireRelease();
        return;
    }

    // Non-suicide cameras retain the original launcher/parent return semantics.
    if ( _mislEmitter )
    {
        if ( _mislEmitter->_status != BACT_STATUS_DEAD || _mislEmitter->_parent == nullptr )
        {
            _mislEmitter->setBACT_viewer(true);
            _mislEmitter->setBACT_inputting(true);
        }
        else
        {
            _mislEmitter->_parent->setBACT_viewer(true);
            _mislEmitter->_parent->setBACT_inputting(true);
        }
    }
}

void NC_STACK_ypamissile::Impact()
{
    // OpenNeoUA gfx.dynamic_lights (render only): the flash of the detonation, wider with a blast.
    if ( _world )
    {
        const float blast = std::isfinite(_mislBlastRadius) ? _mislBlastRadius : 0.0f;
        _world->AddFlashLight(_position, std::max(300.0f, std::min(blast * 2.5f, 900.0f)),
                              1.6f, 1.0f, 0.45f, 350);
    }

    bact_arg83 arg83;
    arg83.energ = _energy;
    arg83.pos = _position;
    arg83.pos2 = _fly_dir;
    arg83.force = _fly_dir_length;
    arg83.mass = _mass;

    float v16 = _fly_dir_length * _mass;

    if ( v16 > _world->_maxImpulse && _world->_maxImpulse > 0.0 )
    {
        float v7 = _world->_maxImpulse / v16;
        arg83.force *= v7;
        arg83.mass *= v7;
    }

    /* FIXME:
       Needs to check all near sectors too if effective radius affect it*/

    const bool validDirectPush = isfinite(_mislDirectPush) && _mislDirectPush > 0;
    const bool validBlastPush = isfinite(_mislBlastPush) && _mislBlastPush > 0 &&
                             isfinite(_mislBlastRadius) &&
                             _mislBlastRadius > 0.0f;
    bool modernPushWeapon = validDirectPush || validBlastPush;
    bool hasLegacyImpulseTarget = false;

    for( NC_STACK_ypabact* &bct : _pSector->unitsList )
    {
        if ( _mislEmitter && _mislEmitter->IsMountedFamilyWith(bct) )
            continue;

        if ( IsArtilleryAlly(bct) )
            continue;

        if ( bct->_bact_type != BACT_TYPES_MISSLE && bct->_bact_type != BACT_TYPES_ROBO && bct->_bact_type != BACT_TYPES_TANK && bct->_bact_type != BACT_TYPES_CAR && bct->_bact_type != BACT_TYPES_GUN && !(bct->_status_flg & BACT_STFLAG_DEATH2) )
        {
            int v10 = 1;

            if ( _world->_isNetGame && _owner != bct->_owner )
                v10 = 0;

            if ( v10 )
            {
                if ( bct->_status == BACT_STATUS_DEAD ||
                     (bct->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) )
                    continue;

                const bool modernPushTarget =
                    modernPushWeapon && bct->CanReceiveConfiguredPush();

                if ( modernPushTarget )
                    continue;

                hasLegacyImpulseTarget = true;
                bct->ApplyImpulse(&arg83);
            }
            else
            {
                hasLegacyImpulseTarget = true;
            }
        }
    }

    if ( _world->_isNetGame && hasLegacyImpulseTarget )
    {
        uamessage_impulse impMsg;
        impMsg.msgID = UAMSG_IMPULSE;
        impMsg.p[0] = modernPushWeapon ? 1 : 0;
        impMsg.owner = _owner;
        impMsg.id = _gid;
        impMsg.pos = _position;
        impMsg.impulse = _energy;
        impMsg.dir = _fly_dir;
        impMsg.dir_len = _fly_dir_length;
        impMsg.mass = _mass;

        _world->NetBroadcastMessage(&impMsg, sizeof(impMsg), true);
    }

    ApplyBlastToUnits();
    ApplyBlastToBuildings();
    ApplyBlastToSectors();

    // A missing or invalid cluster_trigger_type, or detonate, uses the existing
    // impact/detonation path. Positive times are handled only by AI_layer3.
    TryClusterSplit(true);

    // F9 shows the shared blast radius at the impact position.
    if ( _world && _world->_showCollDebug )
        _world->DebugAddBlastRing(_position, _mislBlastRadius, 255, 40, 40);

    _mislDirectHitUnits.clear();
    _mislDirectPushRecipientGids.clear();
    _mislDirectHitBuildings.clear();
    _mislDirectHitSectors.clear();
}
