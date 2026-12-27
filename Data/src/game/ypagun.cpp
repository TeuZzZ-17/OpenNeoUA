// NC_STACK_ypagun: gun/flak turret attached to a host station or building.
#include <cinttypes>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <cmath>
#include "game/yw.h"
#include "game/ypagun.h"
#include "game/ypabact_internal.h"
#include "game/yparobo.h"
#include "world/gunrotation.h"

// OpenNeoUA custom: artillery shell guns are artillery pieces. They must be aimed only by
// UpdateArtilleryShell()/ypabact_AimArtilleryShellLauncherVisual() at the current barrage zone,
// not by the vanilla gun AI that tracks nearby visible enemies.
static bool ypagun_UsesArtilleryShellWeapon(NC_STACK_ypagun *gun)
{
    if ( !gun || !gun->getBACT_pWorld() )
        return false;

    std::vector<World::TWeapProto> &weapons = gun->getBACT_pWorld()->GetWeaponsProtos();
    int candidates[4] = { gun->_weapon, gun->_extra_weapons[0], gun->_extra_weapons[1], gun->_extra_weapons[2] };

    for (int i = 0; i < 4; i++)
    {
        int id = candidates[i];
        if ( id > 0 && (size_t)id < weapons.size() && weapons.at(id).IsArtilleryShell() )
            return true;
    }

    return false;
}

static void ypagun_ClearVanillaArtilleryShellTrackingTarget(NC_STACK_ypagun *gun)
{
    if ( !gun || gun->_secndTtype == BACT_TGT_TYPE_NONE )
        return;

    setTarget_msg clearTarget;
    clearTarget.tgt_type = BACT_TGT_TYPE_NONE;
    clearTarget.priority = 1;
    gun->SetTarget(&clearTarget);
}

size_t NC_STACK_ypagun::Init(IDVList &stak)
{
    if ( !NC_STACK_ypabact::Init(stak) )
        return 0;

    _bact_type = BACT_TYPES_GUN;

    _gunType = GUN_TYPE_REAL;
    _gunFireTime = 100;

    for( auto& it : stak )
    {
        IDVPair &val = it.second;

        if ( !val.Skip )
        {
            switch (val.ID)
            {
            case GUN_ATT_SIDEANGLE:
                setGUN_sideAngle(val.Get<int32_t>());
                break;

            case GUN_ATT_UPANGLE:
                setGUN_upAngle(val.Get<int32_t>());
                break;

            case GUN_ATT_DOWNANGLE:
                setGUN_downAngle(val.Get<int32_t>());
                break;

            case GUN_ATT_FIRETYPE:
                setGUN_fireType(val.Get<int32_t>());
                break;

            case GUN_ATT_FIRETIME:
                setGUN_fireTime(val.Get<int32_t>());
                break;

            case GUN_ATT_SETGROUND:
                setGUN_setGround ( val.Get<int32_t>() );
                break;

            case GUN_ATT_ROBOGUN:
                setGUN_roboGun ( val.Get<int32_t>() );
                break;

            case GUN_ATT_LEVITATE:
                setGUN_levitate( val.Get<int32_t>() );
                break;

            default:
                break;
            }
        }
    }

    return 1;
}

size_t NC_STACK_ypagun::Deinit()
{
    return NC_STACK_ypabact::Deinit();
}

size_t NC_STACK_ypagun::SetParameters(IDVList &stak)
{
    NC_STACK_ypabact::SetParameters(stak);

    for( auto& it : stak )
    {
        IDVPair &val = it.second;

        if ( !val.Skip )
        {
            switch (val.ID)
            {
            case GUN_ATT_SIDEANGLE:
                setGUN_sideAngle(val.Get<int32_t>());
                break;

            case GUN_ATT_UPANGLE:
                setGUN_upAngle(val.Get<int32_t>());
                break;

            case GUN_ATT_DOWNANGLE:
                setGUN_downAngle(val.Get<int32_t>());
                break;

            case GUN_ATT_FIRETYPE:
                setGUN_fireType(val.Get<int32_t>());
                break;

            case GUN_ATT_FIRETIME:
                setGUN_fireTime(val.Get<int32_t>());
                break;

            case GUN_ATT_SETGROUND:
                setGUN_setGround ( val.Get<int32_t>() );
                break;

            case GUN_ATT_ROBOGUN:
                setGUN_roboGun ( val.Get<int32_t>() );
                break;

            case GUN_ATT_LEVITATE:
                setGUN_levitate( val.Get<int32_t>() );
                break;

            default:
                break;
            }
        }
    }

    return 1;
}

// game.gun_fall_tolerance, 0..10 (5 = vanilla): extra reach of the support ray of a building
// turret, 60 world units per step away from 5 (0 = -300, 10 = +300). Absent or invalid = vanilla.
static float ypagun_GetFallToleranceExtra()
{
    constexpr float unitsPerStep = 60.0f;
    constexpr float vanillaSteps = 5.0f;
    const std::string value = System::IniConf::GameGunFallTolerance.Get<std::string>();
    if ( value.empty() )
        return 0.0f;

    try
    {
        size_t pos = 0;
        const float tolerance = std::stof(value, &pos);
        if ( value.find_first_not_of(" \t\r\n", pos) != std::string::npos || !std::isfinite(tolerance) )
            return 0.0f;

        return (std::min(std::max(tolerance, 0.0f), 10.0f) - vanillaSteps) * unitsPerStep;
    }
    catch (...)
    {
        return 0.0f;
    }
}

bool NC_STACK_ypagun::CheckPedestal()
{
    if (CollisionsDisabled()) return true;
    ypaworld_arg136 arg136;
    arg136.stPos = _position;
    arg136.vect.x = 0;

    // Host Station Robo-Guns and levitating guns keep the vanilla ray length.
    const float tolerance =
        (_gunFlags & (GUN_FLAGS_ROBO | GUN_FLAGS_LEVITATE)) ? 0.0f : ypagun_GetFallToleranceExtra();

    // A longer ray counts from the support really found under the turret, not from
    // the end of the vanilla ray: otherwise the ray reaches the terrain or a low ruin
    // once the platform is destroyed and the turret stays in the air.
    // A shorter ray is simply the vanilla one cut down; with no length left nothing holds it.
    float reach = _height + tolerance;
    if ( tolerance > 0.0f && _pedestalDistance >= 0.0f )
        reach = std::min(_height, _pedestalDistance) + tolerance;
    if ( tolerance < 0.0f && reach <= 0.0f )
        return false;

    if ( _gunFlags & GUN_FLAGS_FALLDOWN )
        arg136.vect.y = -reach;
    else
        arg136.vect.y = reach;

    arg136.vect.z = 0;
    arg136.flags = 0;

    TraceWorldCollision(&arg136);

    if ( arg136.isect && tolerance > 0.0f && _pedestalDistance < 0.0f && reach > 0.0f )
        _pedestalDistance = std::max(0.0f, arg136.tVal * reach);

    return arg136.isect;
}

void NC_STACK_ypagun::UpdateContinuousRotation(const update_msg *arg)
{
    if ( !arg || arg->frameTime <= 0 )
        return;

    // The mounting axis follows the parent for Unit Guns. Rebuild a level
    // orientation first, including when an older save left the dish tilted.
    vec3d axis = _gunRott;
    if ( !(axis.normalise() > 0.001) )
        return;

    vec3d forward = _rotation.AxisZ();
    forward -= axis * forward.dot(axis);
    if ( !(forward.normalise() > 0.001) )
    {
        forward = _gunBasis - axis * _gunBasis.dot(axis);
        if ( !(forward.normalise() > 0.001) )
            return;
    }

    vec3d right = axis * forward;
    if ( !(right.normalise() > 0.001) )
        return;

    _rotation.SetX(right);
    _rotation.SetY(axis);
    _rotation.SetZ(forward);

    if ( std::isfinite(_maxrot) && _maxrot > 0.0f )
    {
        const double angle = std::fmod(static_cast<double>(_maxrot) * arg->frameTime / 1000.0, C_2PI);
        _rotation *= mat3x3(axis, angle);
    }
    _viewer_rotation = _rotation;
}

void NC_STACK_ypagun::AI_layer2(update_msg *arg)
{
    if ( !UsesContinuousRotation() )
    {
        NC_STACK_ypabact::AI_layer2(arg);
        return;
    }

    // Continuously rotating modules do not select or follow a gun target.
    if ( _secndTtype != BACT_TGT_TYPE_NONE )
    {
        if ( _secndTtype != BACT_TGT_TYPE_UNIT || _secndT.pbact )
        {
            setTarget_msg clearTarget{};
            clearTarget.tgt_type = BACT_TGT_TYPE_NONE;
            clearTarget.priority = 1;
            SetTarget(&clearTarget);
        }
        else
            _secndTtype = BACT_TGT_TYPE_NONE;
    }
    AI_layer3(arg);
}

void NC_STACK_ypagun::AI_layer3(update_msg *arg)
{
    if ( IsPassiveModule() )
    {
        // Passive modules do not aim or fire. Radar and spawner modules can rotate;
        // ordinary Unit Gun attachments must not run the ground pedestal test.
        switch ( _status )
        {
        case BACT_STATUS_NORMAL:
        case BACT_STATUS_IDLE:
            if ( UsesContinuousRotation() ||
                 (_gunType == GUN_TYPE_DUMMY && _spawn_units) )
            {
                // Preserve the legacy building-gun support check. Mounted and
                // levitating modules have their support supplied by the parent.
                if ( !(_gunFlags & (GUN_FLAGS_ROBO | GUN_FLAGS_LEVITATE)) &&
                     _clock - _gunDownTime > 800 )
                {
                    _gunDownTime = _clock;
                    if ( !CheckPedestal() )
                    {
                        if ( !_world || !_world->IsDebugGlobalInvulnerabilityEnabled() )
                            DieFromLostSupport();
                        break;
                    }
                }
                if ( UsesContinuousRotation() )
                    UpdateContinuousRotation(arg);
            }
            break;

        case BACT_STATUS_DEAD:
            DeadTimeUpdate(arg);
            break;

        case BACT_STATUS_CREATE:
            _scale_time -= arg->frameTime;

            if ( _scale_time <= 0 )
            {
                _status_flg &= ~BACT_STFLAG_SCALE; // set while it followed a carrier's Genesis
                setState_msg arg78;
                arg78.newStatus = BACT_STATUS_NORMAL;
                arg78.setFlags = 0;
                arg78.unsetFlags = 0;

                SetState(&arg78);
            }
            break;

        default:
            break;
        }
        return;
    }

    float fTime = arg->frameTime / 1000.0;

    switch ( _status )
    {
    case BACT_STATUS_NORMAL:
    case BACT_STATUS_IDLE:
    {
        const bool stunned = IsActiveDebuffStunning();
        if ( stunned )
            UpdateActiveDebuffStunMoveIntent();

        if ( !(_gunFlags & (GUN_FLAGS_ROBO | GUN_FLAGS_LEVITATE)) )
        {
            if ( _clock - _gunDownTime > 800 )
            {
                _gunDownTime = _clock;

                if ( !CheckPedestal() )
                {
                    if ( !_world || !_world->IsDebugGlobalInvulnerabilityEnabled() )
                        DieFromLostSupport();
                    break;
                }
            }
        }

        if ( _gunFireCount > 0 )
        {
            _gunFireCount -= arg->frameTime;

            if ( _gunFireCount <= 0 )
            {
                _gunFireCount = 0;

                setState_msg arg78;
                arg78.unsetFlags = BACT_STFLAG_FIRE;
                arg78.newStatus = BACT_STATUS_NOPE;
                arg78.setFlags = 0;

                SetState(&arg78);
            }
        }

        // OpenNeoUA custom: if this gun uses an artillery shell weapon, do not let the
        // vanilla flak/gun AI visually track or fire at nearby enemies. Artillery-shell
        // aiming is handled exclusively by UpdateArtilleryShell() while a barrage is
        // active/pending, so idle artillery shell turrets keep their artillery posture
        // instead of "following" units they cannot directly shoot.
        if ( ypagun_UsesArtilleryShellWeapon(this) && !stunned )
        {
            ypagun_ClearVanillaArtilleryShellTrackingTarget(this);
            break;
        }

        if ( !stunned && _secndTtype != BACT_TGT_TYPE_UNIT )
        {
            if ( !_secndTtype && _gunType == GUN_TYPE_PROTO && _gunFireCount <= 0 )
            {
                if ( _status_flg & BACT_STFLAG_FIRE )
                {
                    setState_msg arg78;
                    arg78.unsetFlags = BACT_STFLAG_FIRE;
                    arg78.newStatus = BACT_STATUS_NOPE;
                    arg78.setFlags = 0;

                    SetState(&arg78);
                }
            }
            break;
        }

        vec3d vTgt;
        if ( stunned )
            vTgt = _target_dir;
        else
            vTgt = _secndT.pbact->_position - GetBodyPosition();

        float dist = vTgt.length();

        if ( dist <= 0.001 )
            break;

        vTgt /= dist;


        float xzAngle = 0.0; // Current
        float xzWanted = 0.0; // Wanted

        // local X coordinate axis. Used for calculate rotation on XZ-plane
        // because always lie on XZ-plane
        vec3d lx = _gunRott * _gunBasis;

        // Calculate projection gun rotation X-axis onto XZ basis plane
        vec2d xzRot( _rotation.AxisX().dot(lx),
                     _rotation.AxisX().dot(_gunBasis));

        // Normolise for unit circle.
        // If it's too short - X-rotation-axis near -/+rott axis,
        if (xzRot.normalise() > 0.001)
            xzAngle = xzRot.xyAngle();

        vec2d xzWant( vTgt.dot(_gunBasis),
                      vTgt.dot(-lx) );

        if ( xzWant.normalise() > 0.001 )
            xzWanted = xzWant.xyAngle();
        else
            xzWanted = xzAngle;

        if ( _gunMaxSide <= 3.1 )
        {
            if ( xzWanted < -_gunMaxSide )
                xzWanted = -_gunMaxSide;

            if ( xzWanted > _gunMaxSide )
                xzWanted = _gunMaxSide;
        }

        float xz_delta = xzWanted - xzAngle;

        if ( _gunMaxSide > 3.1 )
        {
            if ( fabs(xz_delta) > C_PI )
            {
                if ( xz_delta < -C_PI )
                    xz_delta += C_2PI;

                if ( xz_delta > C_PI )
                    xz_delta -= C_2PI;
            }
        }

        float MaxRot = _maxrot * fTime;

        if ( xz_delta >= 0.0 )
        {
            if ( xz_delta > MaxRot )
                xz_delta = MaxRot;
        }
        else
        {
            if ( xz_delta < -MaxRot )
                xz_delta = -MaxRot;
        }

        if ( fabs(xz_delta) > 0.001 )
            _rotation *= mat3x3(_gunRott, xz_delta);

        vec3d invRed = -_gunRott;

        float y_angle = clp_asin( invRed.dot(_rotation.AxisZ()) );

        float y_want = clp_asin( invRed.dot( vTgt ) );

        if ( y_want > _gunMaxUp )
            y_want = _gunMaxUp;

        if ( y_want < -_gunMaxDown )
            y_want = -_gunMaxDown;

        float y_delta = y_want - y_angle;

        if ( y_delta > MaxRot )
            y_delta = MaxRot;
        else if ( y_delta < -MaxRot )
            y_delta = -MaxRot;

        if ( fabs(y_delta) > 0.001 )
            _rotation = mat3x3::RotateX(y_delta) * _rotation;

        if ( stunned )
            break;

        bact_arg75 arg75;
        arg75.fperiod = fTime;
        arg75.g_time = _clock;
        arg75.target.pbact = _secndT.pbact;

        FightWithBact(&arg75);

        if ( _secndTtype != BACT_TGT_TYPE_UNIT || !_secndT.pbact )
            break;

        bool dropTarget = !TestTargetSector(_secndT.pbact) ||
                          ypabact_GetDebuffTargetLoad(this, _secndT.pbact) < 0;
        if ( !dropTarget )
        {
            if ( auto *fresh = FindDebuffRetarget(_secndT.pbact) )
            {
                setTarget_msg target;
                target.tgt_type = BACT_TGT_TYPE_UNIT;
                target.priority = 1;
                target.tgt.pbact = fresh;
                SetTarget(&target);
                break;
            }
        }
        if ( !dropTarget && !ypagun_UsesArtilleryShellWeapon(this) && (_clock - _search_time2 > 1000) )
        {
            _search_time2 = _clock;
            bool isArc = false;
            const World::TWeapProto *gunWeapon = _world ? _world->FindWeaponProto(_weapon) : nullptr;
            if ( _gunType == GUN_TYPE_REAL && gunWeapon )
                isArc = gunWeapon->IsArcGrenade();
            if ( !isArc && !HasDirectFireLineOfSight(GetBodyPosition(), _secndT.pbact->_position) )
                dropTarget = true;
        }

        if ( dropTarget )
        {
            setTarget_msg arg67;
            arg67.tgt_type = BACT_TGT_TYPE_NONE;
            arg67.priority = 1;

            SetTarget(&arg67);

            if ( _gunType == GUN_TYPE_PROTO )
            {
                setState_msg arg78;
                arg78.unsetFlags = BACT_STFLAG_FIRE;
                arg78.newStatus = BACT_STATUS_NOPE;
                arg78.setFlags = 0;

                SetState(&arg78);
            }
        }
    }
    break;

    case BACT_STATUS_DEAD:
        DeadTimeUpdate(arg);
        break;

    case BACT_STATUS_CREATE:
        _scale_time -= arg->frameTime;

        if ( _scale_time <= 0 )
        {
            _status_flg &= ~BACT_STFLAG_SCALE; // set while it followed a carrier's Genesis
            setState_msg arg78;
            arg78.newStatus = BACT_STATUS_NORMAL;
            arg78.setFlags = 0;
            arg78.unsetFlags = 0;

            SetState(&arg78);
        }
        break;

    default:
        break;
    }
}

void NC_STACK_ypagun::User_layer(update_msg *arg)
{
    if ( UsesContinuousRotation() )
    {
        AI_layer3(arg);
        return;
    }

    if ( IsPassiveModule() )
    {
        // OpenNeoUA: passive modules are never player-controlled; stay inert.
        if ( _status == BACT_STATUS_DEAD )
            DeadTimeUpdate(arg);
        return;
    }

    float fTime = arg->frameTime / 1000.0;

    if ( _status == BACT_STATUS_NORMAL )
    {
        if ( _gunFlags & (GUN_FLAGS_ROBO | GUN_FLAGS_LEVITATE) || CheckPedestal() )
        {
            if ( _viewer_position.length() >= 3.0 )
            {
                float v33 = arg->frameTime + 50.0;

                _viewer_position *= 50.0 / v33;
            }
            else
            {
                _viewer_position = 0;
            }

            if ( _status_flg & BACT_STFLAG_FIRE )
            {
                if ( !arg->inpt->Buttons.IsAny({0, 5}) )
                {
                    setState_msg arg78;
                    arg78.setFlags = 0;
                    arg78.newStatus = BACT_STATUS_NOPE;
                    arg78.unsetFlags = BACT_STFLAG_FIRE;

                    SetState(&arg78);
                }
            }

            bact_arg79 arg79;
            arg79.tgType = BACT_TGT_TYPE_CELL;
            arg79.tgt_pos = _position + _rotation.AxisZ() * (World::CVSectorLength * 3.0);

            bact_arg106 arg106;
            arg106.field_4 = _rotation.AxisZ();
            arg106.field_0 = 5;

            if ( UserTargeting(&arg106) )
            {
                arg79.target.pbact = arg106.ret_bact;
                arg79.tgType = BACT_TGT_TYPE_UNIT;
            }

            if ( arg->inpt->Buttons.IsAny({0, 5}) )
            {
                if ( _gunType == GUN_TYPE_REAL )
                {
                    arg79.weapon = _weapon;
                    arg79.direction = _rotation.AxisZ();
                    arg79.g_time = _clock;
                    arg79.start_point = _fire_pos;
                    arg79.flags = (arg->inpt->Buttons.Is(5) ? 1 : 0) | 2;
                    if ( (_oflags & BACT_OFLAG_VIEWER) && arg->inpt->HandBrakePressed )
                        arg79.flags |= BACT_ARG79_FLAG_RECOIL_BRAKE_HELD;

                    if ( LaunchMissile(&arg79) )
                    {
                        _viewer_position = vec3d(0, 0, -25.0);

                        // In Cockpit Camera the turret body is visible, so show its
                        // fire model briefly without triggering MGUN sound/FF loops.
                        if ( IsCockpitCameraActive() && _vp_fire )
                            ypabact_StartVehicleFireVP(this, _clock);
                    }
                }
                else if ( _gunType == GUN_TYPE_PROTO )
                {
                    if ( !UsesVehicleMinigunTiming() && !(_status_flg & BACT_STFLAG_FIRE) )
                    {
                        setState_msg arg78;
                        arg78.unsetFlags = 0;
                        arg78.newStatus = BACT_STATUS_NOPE;
                        arg78.setFlags = BACT_STFLAG_FIRE;

                        SetState(&arg78);
                    }

                    bact_arg105 arg105;
                    arg105.field_0 = _rotation.AxisZ();
                    arg105.field_C = fTime;
                    arg105.field_10 = _clock;

                    FireMinigun(&arg105);

                    if ( _gunFlags & GUN_FLAGS_SHOT )
                    {
                        _gunFlags &= ~GUN_FLAGS_SHOT;
                    }
                    else
                    {
                        _gunFlags |= GUN_FLAGS_SHOT;

                        _viewer_position = vec3d(0, -20.0, -30.0);
                    }
                }
            }

            float yRot = arg->inpt->Sliders[0] * _maxrot * fTime;

            if ( fabs( yRot ) > 0.001 )
            {
                vec3d tmp = _gunRott * _gunBasis;

                float yAngle = clp_acos( tmp.dot( _rotation.AxisX() ) );

                if ( tmp.x * _rotation.m02 - tmp.z * _rotation.m00 > 0.0 )
                    yAngle = -yAngle;

                if ( yAngle + yRot < -_gunMaxSide )
                    yRot = -_gunMaxSide - yAngle;

                if ( yAngle + yRot > _gunMaxSide )
                    yRot = _gunMaxSide - yAngle;

                _rotation *= mat3x3(_gunRott, yRot, MAT_FLAG_INV_SIN);
            }

            float xRot = arg->inpt->Sliders[1] * _maxrot * fTime;

            if ( fabs(xRot) > 0.001 )
            {
                vec3d tmp = -_gunRott;
                float xAngle = clp_asin( tmp.dot( _rotation.AxisZ() ) );

                if ( xAngle + xRot < -_gunMaxDown )
                    xRot = -_gunMaxDown - xAngle;

                if ( xAngle + xRot > _gunMaxUp )
                    xRot = _gunMaxUp - xAngle;

                _rotation = mat3x3::RotateX(xRot) * _rotation;
            }

            _viewer_rotation = _rotation;
        }
        else
        {
            if ( !_world || !_world->IsDebugGlobalInvulnerabilityEnabled() )
                DieFromLostSupport();
        }
    }
    else if ( _status == BACT_STATUS_DEAD )
        DeadTimeUpdate(arg);
}

bool NC_STACK_ypagun::HasVoiceSet() const
{
    const World::TVhclProto *proto = _world ? _world->FindVhclProto(GetRuntimeVehicleID()) : nullptr;
    return proto && !proto->speech_voicepack.empty();
}

void NC_STACK_ypagun::ReportToHostStation(int msgID, int priority, int cooldownMs)
{
    if ( !IsParentMyRobo() || _host_station != _world->getYW_userHostStation() || !HasVoiceSet() )
        return;

    robo_arg134 report{};
    report.unit = this;
    report.field_4 = msgID;
    report.field_8 = cooldownMs;
    report.field_14 = priority;
    _host_station->placeMessage(&report);
}

void NC_STACK_ypagun::FightWithBact(bact_arg75 *arg)
{
    // OpenNeoUA custom: artillery shell guns fire only through the artillery shell barrage system.
    // The vanilla close-range gun combat path would make them snap/chase nearby
    // enemies and can launch direct shots, which looks wrong for artillery.
    if ( ypagun_UsesArtilleryShellWeapon(this) )
        return;

    vec3d vTgt = arg->target.pbact->_position - GetBodyPosition();

    float dist = vTgt.length();

    if ( dist < 0.001 )
        return;

    vTgt /= dist;

    // OpenNeoUA: projectile flak guns keep the original 2400 engagement envelope.
    // gun_type = mg (GUN_TYPE_PROTO) instead uses the exact same effective
    // global MGUN range as FireMinigun(), so AI never opens fire beyond the
    // distance its hitscan can actually reach. Missing/invalid config resolves
    // through the existing MGUN fallback (1000).
    const float engagementRange = (_gunType == GUN_TYPE_PROTO) ? GetMinigunRange() : 2400.0f;
    bool arcGrenadeReachable = true;
    bool usesArcGrenade = false;
    int aiWeaponSourceSlot = -1;
    bact_arg101 fireTest;
    bool usesTriggerArea = false;
    size_t triggerAreaFire = 0;
    bool hasConfiguredTrigger = false;
    if ( _gunType == GUN_TYPE_REAL )
    {
        int slots[4];
        const int count = ypabact_GetPrimaryWeaponSlots(this, slots, nullptr);
        for (int i = 0; i < count; ++i)
            hasConfiguredTrigger |= _world->GetWeaponsProtos().at(slots[i]).HasAIFireTriggerArea();
    }

    if ( hasConfiguredTrigger )
    {
        fireTest.weapon = ypabact_SelectAIPrimaryWeaponSlotWithLaserHold(
            this, arg->target.pbact, &aiWeaponSourceSlot);
        fireTest.unkn = 2;
        fireTest.pos = arg->target.pbact->_position;
        fireTest.radius = arg->target.pbact->GetCollisionBroadRadius();
        fireTest.launch_pos = GetBodyPosition() + GetBodyRotation().Transpose().Transform(_fire_pos);
        fireTest.has_launch_pos = true;
        if ( ypabact_IsValidFireWeaponId(this, fireTest.weapon) )
            usesTriggerArea = CheckAIFireTriggerArea(
                _world->GetWeaponsProtos().at(fireTest.weapon), &fireTest, &triggerAreaFire);
    }

    const int checkedWeapon = hasConfiguredTrigger ? fireTest.weapon : _weapon;
    const World::TWeapProto *checkedProto = _world ? _world->FindWeaponProto(checkedWeapon) : nullptr;
    if ( !usesTriggerArea && _gunType == GUN_TYPE_REAL && checkedProto )
    {
        const World::TWeapProto &wproto = *checkedProto;
        usesArcGrenade = wproto.IsArcGrenade();
        if ( usesArcGrenade )
        {
            vec3d launchDirection;
            const vec3d launchPos =
                GetBodyPosition() + GetBodyRotation().Transpose().Transform(_fire_pos);
            arcGrenadeReachable = ypabact_TrySolveArcGrenadeDirection(
                launchPos, arg->target.pbact->_position, wproto, &launchDirection);
        }
    }

    const bool directFireLOS = usesArcGrenade || usesTriggerArea ||
                               HasDirectFireLineOfSight(GetBodyPosition(), arg->target.pbact->_position);

    if ( usesTriggerArea ? (triggerAreaFire != 0 && directFireLOS) :
         (dist <= engagementRange && arcGrenadeReachable && directFireLOS && vTgt.dot( _rotation.AxisZ() ) >= 0.95) )
    {
        ReportToHostStation(19, 34, 30000); // enemy unit engaged

        if ( _gunType == GUN_TYPE_REAL )
        {
            bact_arg79 arg79;
            arg79.direction = vTgt;
            arg79.start_point = _fire_pos;
            arg79.tgType = BACT_TGT_TYPE_UNIT;
            arg79.target.pbact = arg->target.pbact;
            arg79.tgt_pos = arg->target.pbact->_position;
            arg79.weapon = _weapon;
            if ( hasConfiguredTrigger )
            {
                arg79.weapon_source_slot = aiWeaponSourceSlot;
                ypabact_AimAtFireTriggerAreaTarget(fireTest, &arg79);
            }
            arg79.g_time = arg->g_time;
            arg79.flags = (!getBACT_inputting() ? 4 : 0) |
                          ((usesArcGrenade || usesTriggerArea) ? BACT_ARG79_FLAG_AI_BALLISTIC_AIM : 0);

            if ( LaunchMissile(&arg79) )
            {
                _gunFireCount = _gunFireTime;

                setState_msg arg78;
                arg78.unsetFlags = 0;
                arg78.newStatus = BACT_STATUS_NOPE;
                arg78.setFlags = BACT_STFLAG_FIRE;

                SetState(&arg78);
            }
        }
        else if ( _gunType == GUN_TYPE_PROTO )
        {
            if ( !UsesVehicleMinigunTiming() && !(_status_flg & BACT_STFLAG_FIRE) )
            {
                setState_msg arg78;
                arg78.unsetFlags = 0;
                arg78.newStatus = BACT_STATUS_NOPE;
                arg78.setFlags = BACT_STFLAG_FIRE;

                SetState(&arg78);
            }

            bact_arg105 arg105;
            arg105.field_C = arg->fperiod;
            arg105.field_10 = arg->g_time;
            arg105.field_0 = _rotation.AxisZ();

            FireMinigun(&arg105);
        }
    }
    else if ( _gunType == GUN_TYPE_PROTO )
    {
        if ( !UsesVehicleMinigunTiming() )
        {
            setState_msg arg78;
            arg78.setFlags = 0;
            arg78.newStatus = BACT_STATUS_NOPE;
            arg78.unsetFlags = BACT_STFLAG_FIRE;

            SetState(&arg78);
        }
    }
}

// The building under the gun is gone: enter the dead state like a destroyed gun,
// so its airexplode set plays before it falls. Die() follows on the next Update().
void NC_STACK_ypagun::DieFromLostSupport()
{
    _status_flg &= ~BACT_STFLAG_LAND;

    setState_msg dead;
    dead.newStatus = BACT_STATUS_DEAD;
    dead.setFlags = 0;
    dead.unsetFlags = 0;
    SetState(&dead);

    _energy = -10;
}

void NC_STACK_ypagun::Die()
{
    if ( !(_status_flg & BACT_STFLAG_DEATH1) )
    {
        // Before the base Die(), which forgets the spawned-unit list.
        if ( IsSpawner() )
            ypabact_KillCarrierSpawnedUnits(this);

        NC_STACK_ypabact::Die();

        int v6 = 1;
        HandleVisChildrens(&v6);

        if ( (_gunFlags & GUN_FLAGS_ROBO) && _host_station )
        {
            for (World::TRoboGun &gun : _host_station->GetGuns())
            {
                if ( this == gun.gun_obj )
                    gun.gun_obj = nullptr;
            }
        }

        if ( (_gunFlags & GUN_FLAGS_ROBO) && _parent )
            _parent->ClearUnitGunPointer(this);

    }
}

size_t NC_STACK_ypagun::SetPosition(bact_arg80 *arg)
{
    if ( !NC_STACK_ypabact::SetPosition(arg) )
        return 0;

    if ( _gunFlags & GUN_FLAGS_GROUND )
    {
        ypaworld_arg136 arg136;
        arg136.stPos.x = arg->pos.x;
        arg136.stPos.y = arg->pos.y + -10000.0;
        arg136.stPos.z = arg->pos.z;
        arg136.vect.x = 0;
        arg136.vect.y = 20000.0;
        arg136.vect.z = 0;
        arg136.flags = 0;

        TraceWorldCollision(&arg136);

        if ( arg136.isect )
            _position.y = arg136.isectPos.y - _overeof;

        ypagun_func128(vec3d(0, 0, 1.0), false);
    }
    else if ( !(arg->field_C & 4) )
    {
        _position.y = arg->pos.y + _pSector->height;
    }

    _old_pos = _position;
    _pedestalDistance = -1.0f; // new mount point: measure its support again

    if (HasCollisionShape() && _world->_collisionScene)
        _world->_collisionScene->UpdateActor(this);

    int v12 = 2;
    HandleVisChildrens(&v12);

    return 1;
}

void NC_STACK_ypagun::EnergyInteract(update_msg *arg)
{
    if ( _status != BACT_STATUS_DEAD )
    {
        if ( EnergyFlowDynamicEnabled() )
        {
            const int step = EnergyFlow::Step(_energyFlowRemainder, GetPowerFlow().Net(), arg->frameTime);
            if ( step )
                _energy = std::max(0, std::min(_energy + step, _energy_max));
            return;
        }

        const float powerEnergyMultiplier = ReadPowerStationEnergyMultiplier();

        // OpenNeoUA rule: every GUN actor (Host Station Robo-Guns, building
        // turrets, Unit Guns/flak mounted on vehicles) can never regenerate,
        // not even inside a powered sector or near an allied mobile generator.
        // The sector/allied power is therefore NOT added any more; only the
        // enemy drain below can still lower their energy, exactly as before.
        TMobilePowerInfluence mobilePower = _world->FindMobilePowerInfluenceForUnit(this);
        float mobileDelta = powerEnergyMultiplier * _energy_max * (arg->frameTime / 1000.0) * (-mobilePower.EnemyEnergyPower) / 40000.0;

        if ( mobileDelta < 0.0 && !IsInvulnerableToDamage() )
            _energy += mobileDelta;

        if ( _energy < 0 )
            _energy = 0;

        if ( _energy > _energy_max )
            _energy = _energy_max;
    }
}

void NC_STACK_ypagun::Renew()
{
    NC_STACK_ypabact::Renew();

    _gunFlags = 0;
    _gunDownTime = 0;
    _pedestalDistance = -1.0f;

    setBACT_extraViewer(true);

    _viewer_position = vec3d(0, 0, 0);

    _viewer_rotation = _rotation;
}

bool NC_STACK_ypagun::TestTargetSector(const NC_STACK_ypabact * cel_unit) const
{
    vec3d vTgt = cel_unit->_position - GetBodyPosition();

    float dist = vTgt.length();

    if ( dist < 1.0 )
        return true;

    if ( dist > 2400.0 )
        return false;

    return IsPrimaryWeaponElevationAllowed(vTgt, true);
}

bool NC_STACK_ypagun::IsPrimaryWeaponElevationAllowed(const vec3d &direction, bool useNativeLimits) const
{
    if ( !useNativeLimits )
        return NC_STACK_ypabact::IsPrimaryWeaponElevationAllowed(direction);

    // Reuse the turret's native angular limits without its target-search range.
    vec3d vTgt = direction;
    const float dist = vTgt.length();
    if ( dist < 0.001f )
        return false;
    vTgt /= dist;

    if ( C_PI_2 - clp_acos( vTgt.dot(-_gunRott) ) > _gunMaxUp )
        return false;

    if ( C_PI_2 - clp_acos( vTgt.dot(_gunRott) ) > _gunMaxDown )
        return false;

    vec3d tmp = vTgt - _gunRott * vTgt.dot(_gunRott);

    float ln = tmp.length();

    if ( ln <= 0.1 )
        return true;

    if ( clp_acos( tmp.dot(_gunBasis) / ln ) <= _gunMaxSide )
        return true;

    return false;
}

void NC_STACK_ypagun::ypagun_func128(const vec3d &_basis, bool directDown)
{
    _rotation = World::InitialGunRotation(_basis, directDown);
    _gunBasis = _rotation.AxisZ();
    if ( directDown )
        _gunFlags |= GUN_FLAGS_FALLDOWN;
    _gunRott = _rotation.AxisY();
}


vec3d NC_STACK_ypagun::ypagun_func129(const vec3d &axis, float angle)
{
    _gunBasis = mat3x3(axis, -angle, MAT_FLAG_INV_SIN).Transform(_gunBasis);

    _rotation *= mat3x3(axis, angle, MAT_FLAG_INV_SIN);

    return _gunBasis;
}


void NC_STACK_ypagun::ApplyMountAngles(const World::TRoboGun &mount)
{
    if (mount.sideAngle >= 0)
        setGUN_sideAngle(mount.sideAngle);
    if (mount.upAngle >= 0)
        setGUN_upAngle(mount.upAngle);
    if (mount.downAngle >= 0)
        setGUN_downAngle(mount.downAngle);
}

void NC_STACK_ypagun::setGUN_sideAngle(int angl)
{
    _gunMaxSide = angl / 1000.0;
}

void NC_STACK_ypagun::setGUN_upAngle(int angl)
{
    _gunMaxUp = angl / 1000.0;
}

void NC_STACK_ypagun::setGUN_downAngle(int angl)
{
    _gunMaxDown = angl / 1000.0;
}

void NC_STACK_ypagun::setGUN_fireType(int tp)
{
    _gunType = tp;
    // _isDummy is an attachment-runtime semantic, not a global gun_type side
    // effect. UpdateUnitGuns() sets it only for attached dummy modules so
    // existing standalone/Host-Station gun prototypes keep normal visibility
    // and targetability semantics.
}

void NC_STACK_ypagun::setGUN_fireTime(int time)
{
    _gunFireTime = time;
}

void NC_STACK_ypagun::setGUN_setGround(int grnd)
{
    if ( grnd )
        _gunFlags |= GUN_FLAGS_GROUND;
    else
        _gunFlags &= ~GUN_FLAGS_GROUND;
}

void NC_STACK_ypagun::setGUN_roboGun(int rbo)
{
    if ( rbo )
        _gunFlags |= GUN_FLAGS_ROBO;
    else
        _gunFlags &= ~GUN_FLAGS_ROBO;
}

void NC_STACK_ypagun::setGUN_levitate(int levitate)
{
    if ( levitate )
        _gunFlags |= GUN_FLAGS_LEVITATE;
    else
        _gunFlags &= ~GUN_FLAGS_LEVITATE;
}



int NC_STACK_ypagun::getGUN_sideAngle()
{
    return _gunMaxSide * 1000.0;
}

int NC_STACK_ypagun::getGUN_upAngle()
{
    return _gunMaxUp * 1000.0;
}

int NC_STACK_ypagun::getGUN_downAngle()
{
    return _gunMaxDown * 1000.0;
}

int NC_STACK_ypagun::getGUN_fireType()
{
    return _gunType;
}

int NC_STACK_ypagun::getGUN_fireTime()
{
    return _gunFireTime;
}

bool NC_STACK_ypagun::getGUN_setGround()
{
    return (_gunFlags & GUN_FLAGS_GROUND) != 0;
}

bool NC_STACK_ypagun::IsRoboGun() const
{
    return (_gunFlags & GUN_FLAGS_ROBO) != 0;
}
