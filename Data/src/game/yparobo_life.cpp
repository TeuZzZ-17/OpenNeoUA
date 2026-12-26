// Host station user layer, movement, unit guns, death, energy interaction and renewal.
#include <cinttypes>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include "common/log.h"
#include "game/yw.h"
#include "game/yparobo.h"
#include "game/yw_net.h"
#include "fmtlib/printf.h"
#include "system/inivals.h"
#include "common/crashdiag.h"
#include "world/tools.h"
#include <cmath>
#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_set>
#include <vector>
#include <limits>
#include "game/yparobo_internal.h"
#include "game/yparobo_parts.h"

void NC_STACK_yparobo::wallow(update_msg *arg)
{
    double amplitude = 25.0 * (_roboFluxStrength < 0.0f ? 1.0f : _roboFluxStrength);
    _shapeWallowPending = HasCollisionShape();
    _position.y = _roboYPos;
    if (IsPlayerRobo() && !_playerRoboAIBehavior && _world && _world->_collisionScene &&
        (_shapeWallowPending || _roboFluxStrength > 0.0f))
    {
        // Fit the whole bob above the floor so its trough cannot fight the collision solver.
        const double margin = 2.0;
        const double blocked = _world->_collisionScene->RoboGroundPenetration(this, amplitude + margin);
        amplitude = std::max(0.0, amplitude - blocked);
    }
    _position.y += sin(arg->gTime * C_PI / 3000.0) * amplitude;
    _shapeWallowRequestedY = _position.y;

    PositionRoboGuns();
}

void NC_STACK_yparobo::yparobo_func70__sub2__sub0()
{
    for (World::TRoboColl &rcoll : _roboColls.roboColls)
        rcoll.field_10 = _position + _rotation.Transform( rcoll.coll_pos );
}

bool NC_STACK_yparobo::yparobo_func70__sub2__sub1()
{
    NC_STACK_ypabact *yw_1b7c = _world->getYW_userVehicle();

    if ( yw_1b7c == this )
        return ShouldUsePlayerRoboIdleMotion();

    for (World::TRoboGun &gun : _roboGuns)
        if (gun.gun_obj && gun.gun_obj == yw_1b7c)
            return ShouldUsePlayerRoboIdleMotion();

    return true;
}

void NC_STACK_yparobo::sub_4A4538(NC_STACK_ypabact *bact)
{
    setTarget_msg arg67;
    arg67.tgt_type = BACT_TGT_TYPE_NONE;
    arg67.priority = 1;

    bact->SetTarget(&arg67);

    for( NC_STACK_ypabact* &node : bact->_kidList )
        node->SetTarget(&arg67);
}

void NC_STACK_yparobo::sub_4A448C(NC_STACK_ypabact *bact)
{
    for( NC_STACK_ypabact* &node : bact->_kidList )
    {
        node->_waypoints_count = bact->_waypoints_count;

        if ( node->_waypoints_count == 1 )
            node->_current_waypoint = 0;

        node->_status_flg |= BACT_STFLAG_WAYPOINT;

        if ( bact->_status_flg & BACT_STFLAG_WAYPOINTCCL )
            node->_status_flg |= BACT_STFLAG_WAYPOINTCCL;
        else
            node->_status_flg &= ~BACT_STFLAG_WAYPOINTCCL;

        for (int i = 0; i < 32; i++)
            node->_waypoints[i] = bact->_waypoints[i];
    }
}

int NC_STACK_yparobo::sb_0x4a45cc__sub0(NC_STACK_ypabact *bact)
{
    vec3d tmp;
    if ( bact->_primTtype == BACT_TGT_TYPE_UNIT )
    {
        tmp = bact->_primT.pbact->_position;
    }
    else if ( bact->_primTtype == BACT_TGT_TYPE_CELL )
    {
        tmp = bact->_primTpos;
    }
    else
        return 1;

    vec3d tmp2 = bact->_position - tmp;

    float v19 = tmp2.length();

    for( NC_STACK_ypabact* &node : bact->_kidList )
    {
        vec3d tmp3 = node->_position - tmp;

        if ( tmp3.length() < v19 )
            return 0;
    }
    return 1;
}

bool NC_STACK_yparobo::IsPlayerDirectlyControllingThisRobo() const
{
    if ( !IsPlayerRobo() || !_world || this != _world->getYW_userHostStation() )
        return false;

    NC_STACK_ypabact *userVehicle = _world->getYW_userVehicle();

    if ( userVehicle == this )
        return true;

    for (const World::TRoboGun &gun : _roboGuns)
    {
        if ( gun.gun_obj && gun.gun_obj == userVehicle )
            return true;
    }

    return false;
}

void NC_STACK_yparobo::PositionRoboGuns()
{
    for (World::TRoboGun &gun : _roboGuns)
    {
        if (gun.gun_obj)
        {
            bact_arg80 arg80;
            arg80.pos = _position + _rotation.Transpose().Transform( gun.pos );
            arg80.field_C = 4;

            gun.gun_obj->SetPosition(&arg80);
        }
    }
}

void NC_STACK_yparobo::BeforeSoundCarrierUpdate()
{
    if ( !ShouldUsePlayerMobileMove() )
        return;

    float speedPitchScale = 0.0f;

    // The normal Robo Move() path computes pitch from current speed, but generic
    // damaged/debuff sound processing can reset SND_NORMAL immediately before
    // the sound carrier is submitted to the audio engine. Apply the player
    // mobile pitch here as the final per-frame audio step, after those resets
    // and before UpdateSoundCarrier().
    if ( _force > 0.0f && _airconst_static > 0.0f )
        speedPitchScale = fabs(_fly_dir_length) / (_force / _airconst_static) * 1.4f;

    // If the Host Station is physically travelling but its current speed is too
    // low to produce an audible raw legacy pitch delta, keep a small movement
    // floor. This only runs for the player mobile Host Station, not for AI HS.
    if ( speedPitchScale <= 0.0f && _primTtype == BACT_TGT_TYPE_CELL )
        speedPitchScale = 0.08f;

    ApplyPlayerMobileMovePitch(speedPitchScale);
}

void NC_STACK_yparobo::yparobo_func71__sub0(update_msg *arg)
{
    TInputState *inpt = arg->inpt;
    float v18 = arg->frameTime / 1000.0;


    if ( inpt->Sliders[1] < -0.001 )
    {
        _viewer_vert_angle += inpt->Sliders[1] * _maxrot * v18 * 2.0;

        if ( _viewer_vert_angle > _viewer_max_up )
            _viewer_vert_angle = _viewer_max_up;

        if ( _viewer_vert_angle < -_viewer_max_down )
            _viewer_vert_angle = -_viewer_max_down;
    }
    else if (inpt->Sliders[1] > 0.001)
    {
        _viewer_vert_angle += inpt->Sliders[1] * _maxrot * v18 * 2.0;

        if ( _viewer_vert_angle > _viewer_max_up )
            _viewer_vert_angle = _viewer_max_up;

        if ( _viewer_vert_angle < -_viewer_max_down )
            _viewer_vert_angle = -_viewer_max_down;
    }

    if ( inpt->Sliders[0] < -0.001 )
    {
        _viewer_horiz_angle -= inpt->Sliders[0] * _maxrot * v18 * 2.0;

        if ( _viewer_max_side < 3.15 )
        {
            if ( _viewer_horiz_angle > _viewer_max_side )
                _viewer_horiz_angle = _viewer_max_side;

            if ( _viewer_horiz_angle < -_viewer_max_side )
                _viewer_horiz_angle = -_viewer_max_side;
        }
    }
    else if (inpt->Sliders[0] > 0.001)
    {
        _viewer_horiz_angle -= inpt->Sliders[0] * _maxrot * v18 * 2.0;

        if ( _viewer_max_side < 3.15 )
        {
            if ( _viewer_horiz_angle > _viewer_max_side )
                _viewer_horiz_angle = _viewer_max_side;

            if ( _viewer_horiz_angle < -_viewer_max_side )
                _viewer_horiz_angle = -_viewer_max_side;
        }
    }
}

void NC_STACK_yparobo::User_layer(update_msg *arg)
{
    UpdateHandBrakeInput(arg->inpt->HandBrakePressed);

    int a4 = getBACT_bactCollisions();

    float v36 = _target_vec.length();

    if ( v36 <= 0.0 )
        _target_dir = vec3d(0.0, 0.0, 0.0);
    else
        _target_dir = _target_vec / v36;

    if ( _status == BACT_STATUS_NORMAL )
    {
        if ( _roboState & ROBOSTATE_MOVE )
            doBeamUpdate(arg->frameTime);

        if ( !a4 || !CollisionWithBact(arg->frameTime) )
        {
            checkCollisions(arg->frameTime * 0.001);

            checkCommander();
            checkDanger();
            searchEnemyRobo();
            usersRoboEnergyCheck();

            if ( arg->inpt->Buttons.Is(3) )
                HandBrake(arg);

            yparobo_func71__sub0(arg);
            if ( !UpdatePlayerMobileMove(arg) && !UpdatePlayerRoboIdleMotion(arg) )
                wallow(arg);

            _viewer_rotation = _rotation;

            _viewer_rotation = mat3x3::RotateY(_viewer_horiz_angle) * _viewer_rotation;
            _viewer_rotation = mat3x3::RotateX(_viewer_vert_angle) * _viewer_rotation;
        }
    }
    else if ( _status == BACT_STATUS_DEAD )
    {
        DeadTimeUpdate(arg);
    }
    else if ( _status == BACT_STATUS_IDLE )
    {
        setState_msg arg78;
        arg78.newStatus = BACT_STATUS_NORMAL;
        arg78.setFlags = 0;
        arg78.unsetFlags = 0;

        SetState(&arg78);

        _status_flg &= ~BACT_STFLAG_LAND;
    }
}

void NC_STACK_yparobo::Move(move_msg *arg)
{
    _old_pos = _position;
    const mat3x3 shapeOldRotation = _rotation;

    vec3d v63;
    if ( _status == BACT_STATUS_DEAD )
        v63 = vec3d::OY(_mass * 39.2266);
    else
        v63 = vec3d::OY(_mass * 9.80665);


    vec3d v52(0.0, 0.0, 0.0);
    if ( !(arg->flag & 1) )
        v52 = vec3d::OY(-_roboFlotage);

    vec3d v51(0.0, 0.0, 0.0);
    if ( !(arg->flag & 1) )
        v51 = arg->vec * _thraction;

    vec3d v57 = v63 + v51 - _fly_dir * (_fly_dir_length * _airconst) + v52;

    if ( v57.length() > 0.0 )
    {
        vec3d v67 = _fly_dir * _fly_dir_length + v57 * (arg->field_0 / _mass);

        _fly_dir_length = v67.normalise();
        _fly_dir = v67;
    }

    if ( fabs(_fly_dir_length) > 0.1 )
        _position += _fly_dir * (_fly_dir_length * arg->field_0 * 6.0);

    CorrectPositionInLevelBox(nullptr);

    ResolveShapeMovement(_old_pos, shapeOldRotation);

    PositionRoboGuns();
    _soundcarrier.Sounds[0].Pitch = _soundcarrier.Sounds[0].PitchBase;
    _soundcarrier.Sounds[0].Volume = _volume;

    float v60 = fabs(_fly_dir_length) / (_force / _airconst_static) * 1.4;

    if ( _soundcarrier.Sounds[0].PSample )
        _soundcarrier.Sounds[0].Pitch = (_soundcarrier.Sounds[0].PSample->SampleRate + _soundcarrier.Sounds[0].Pitch) * v60;

    if ( ShouldUsePlayerMobileMove() )
        ApplyPlayerMobileMovePitch(v60);
}

void NC_STACK_yparobo::HandleShapeWorldCollision(const Collision::Contact &contact)
{
    NC_STACK_ypabact::HandleShapeWorldCollision(contact);
    _fly_dir_length *= 0.4;
    _status_flg |= BACT_STFLAG_UPWRD;

    // Native Robo impact damage is horizontal travel per second * 15000.
    // Move converts velocity to travel with a factor of six.
    const double damage = contact.incomingVelocity.XZ().length() * 6.0 * 15000.0;
    yw_130arg sector;
    sector.pos_x = contact.point.x;
    sector.pos_z = contact.point.z;
    if (damage > 0 && _world->GetSectorInfo(&sector) &&
        (getBACT_inputting() || sector.pcell->PurposeType == cellArea::PT_NONE))
    {
        yw_arg129 impact;
        impact.pos = contact.point;
        impact.unit = nullptr;
        impact.OwnerID = World::OWNER_RECALC;
        impact.field_10 = damage;
        ChangeSectorEnergyFromRoboCollision(&impact);
    }
}

void NC_STACK_yparobo::UpdateUnitGuns(update_msg *arg)
{
    NC_STACK_ypabact::UpdateUnitGuns(arg);

    // The final collision pass may change the Host pose after Move or wallow.
    // Keep its mounted guns above the terrain in that final pose as well.
    if (_shapeWallowPending && HasCollisionShape() && !IsDestroyed())
        _roboYPos += _position.y - _shapeWallowRequestedY;

    bool lifted = false;
    if (_status == BACT_STATUS_NORMAL && _roboFluxStrength > 0.0f &&
        _world && _world->_collisionScene)
    {
        const double penetration = _world->_collisionScene->RoboGroundPenetration(this);
        if (penetration > 0.0)
        {
            const double dt = std::max(0.001, std::min(0.1, (arg ? arg->frameTime : 20) * 0.001));
            const double maxLift = std::max(1.5, 500.0 * dt);
            const double lift = std::min(penetration, maxLift);
            _position.y -= lift;
            lifted = true;
            if (_shapeWallowPending)
            {
                _roboYPos -= lift;
            }
            else
            {
                // Stop the downward drift and let the existing flux controller rise.
                vec3d velocity = _fly_dir * _fly_dir_length;
                if (velocity.y >= 0.0)
                {
                    velocity.y = -std::max(0.5, std::min(8.0, velocity.y * 0.35));
                    _fly_dir_length = velocity.normalise();
                    _fly_dir = velocity;
                }
                _status_flg |= BACT_STFLAG_UPWRD;
            }
            _world->_collisionScene->UpdateActor(this);
        }
    }
    if ((HasCollisionShape() && !IsDestroyed()) || lifted)
        PositionRoboGuns();
    _shapeWallowPending = false;
}

void NC_STACK_yparobo::Die()
{
    CrashDiag::Breadcrumb("HOST_DEATH",
                          "enter ptr=%p gid=%d owner=%d status=%d flags=0x%x energy=%d killer_gid=%d killer_owner=%d commanders=%zu guns=%zu deinit=%d",
                          this, _gid, _owner, _status, _status_flg, _energy,
                          _killer ? _killer->_gid : 0, _killer_owner,
                          _kidList.size(), _roboGuns.size(), _deinitInProgress ? 1 : 0);

    // DeleteLevel already destroys every hierarchy node. Calling the normal
    // Host death cascade from NC_STACK_ypabact::Deinit() walked squad lists
    // while child cleanup was mutating them, leaving a stale subnode pointer
    // (WER crash RVA 0x232c16). Gameplay deaths still use the full path below.
    if ( _deinitInProgress )
    {
        CrashDiag::Breadcrumb("HOST_DEATH", "deinit shortcut gid=%d", _gid);
        _status = BACT_STATUS_DEAD;
        _status_flg |= BACT_STFLAG_DEATH1;
        return;
    }

    int a4 = getBACT_yourLastSeconds();

    uamessage_hostDie hdMsg;

    if ( !(_status_flg & BACT_STFLAG_DEATH1) )
    {
        CrashDiag::RequestCheckpoint("host_station_death_begin");

        // Only a real gameplay Host Station death may request the global
        // slowdown. The world applies the configured scale, duration and
        // maximum-distance gates, independently of the damage source.
        if ( _world )
            _world->StartRoboDeathTimeScale(this);

        hdMsg.msgID = UAMSG_HOSTDIE;
        hdMsg.owner = _owner;

        if (_killer)
            hdMsg.killer = _killer->_gid;
        else
            hdMsg.killer = 0;

        hdMsg.killerOwner = _killer_owner;

        if ( _killer_owner )
        {
            if ( !(_status_flg & BACT_STFLAG_CLEAN) )
            {
                yw_arg177 arg177;
                arg177.field_4 = _killer_owner;
                arg177.bact = this;

                _world->ypaworld_func177(&arg177); //Reown sectors for new owner
            }
        }

        NC_STACK_yparobo *survivor = _world ? _world->FindAlliedHost(this) : nullptr;
        if ( survivor )
        {
            for ( auto *root : _kidList.safe_iter() )
            {
                const bool mounted = std::any_of(_roboGuns.begin(), _roboGuns.end(),
                    [root](const World::TRoboGun &gun) { return gun.gun_obj == root; });
                if ( !mounted && root->_owner == _owner && root->_host_station == this &&
                     !root->IsDestroyed() )
                    survivor->AddSubject(root);
            }
        }

        // Snapshot the complete descendant hierarchy before the first Die().
        // A Host Station normally owns commanders and their squad members, but
        // regrouping and carrier-like units may create deeper levels.  Killing
        // only two levels could therefore leave a live descendant attached to
        // a dead hierarchy: it remained visible, but AI target filters ignored
        // it because its Host Station was already dead.  Build a stable
        // post-order snapshot so every descendant dies before its parent while
        // the live RefLists are still untouched.
        struct RoboDeathCascadeFrame
        {
            NC_STACK_ypabact *unit;
            bool expanded;
        };

        std::vector<NC_STACK_ypabact *> deathCascade;
        std::unordered_set<NC_STACK_ypabact *> visited;
        std::vector<RoboDeathCascadeFrame> pending;

        auto collectPendingPostOrder = [&]()
        {
            while ( !pending.empty() )
            {
                const RoboDeathCascadeFrame frame = pending.back();
                pending.pop_back();

                NC_STACK_ypabact *unit = frame.unit;
                if ( !unit || unit == this )
                    continue;

                if ( frame.expanded )
                {
                    deathCascade.push_back(unit);
                    continue;
                }

                if ( !visited.insert(unit).second )
                    continue;

                pending.push_back({unit, true});
                const std::vector<NC_STACK_ypabact *> children = unit->_kidList.safe_iter();
                for ( auto it = children.rbegin(); it != children.rend(); ++it )
                    pending.push_back({*it, false});
            }
        };

        const std::vector<NC_STACK_ypabact *> roots = _kidList.safe_iter();
        for ( auto it = roots.rbegin(); it != roots.rend(); ++it )
            pending.push_back({*it, false});
        collectPendingPostOrder();

        // A unit can remain registered in a world/cell list with this Host
        // Station in _host_station even after a legacy reparenting path has
        // detached it from the Robo's _kidList. Such a unit is still visually
        // alive, but faction/AI logic treats its dead Host Station as defeated
        // and may stop acquiring it. Recover those host-bound roots here and
        // feed them through the same post-order cascade; missiles are excluded
        // so already-fired projectiles preserve their vanilla lifetime.
        size_t recoveredHostBoundRoots = 0;
        std::unordered_set<NC_STACK_ypabact *> recoveredQueued;
        auto queueHostBoundRoot = [&](NC_STACK_ypabact *unit)
        {
            if ( !unit || unit == this || unit->_host_station != this )
                return;

            const bool gameplayVehicle =
                unit->_bact_type == BACT_TYPES_BACT
                || unit->_bact_type == BACT_TYPES_TANK
                || unit->_bact_type == BACT_TYPES_ZEPP
                || unit->_bact_type == BACT_TYPES_FLYER
                || unit->_bact_type == BACT_TYPES_UFO
                || unit->_bact_type == BACT_TYPES_CAR
                || unit->_bact_type == BACT_TYPES_GUN;

            if ( !gameplayVehicle || unit->_status == BACT_STATUS_DEAD
                    || (unit->_status_flg & (BACT_STFLAG_DEATH1
                                           | BACT_STFLAG_DEATH2
                                           | BACT_STFLAG_CLEAN))
                    || visited.find(unit) != visited.end()
                    || !recoveredQueued.insert(unit).second )
                return;

            if ( survivor && unit->_owner == _owner && !unit->_isUnitGunChild )
            {
                survivor->AddSubject(unit);
                return;
            }
            pending.push_back({unit, false});
            recoveredHostBoundRoots++;
        };

        if ( _world )
        {
            for ( NC_STACK_ypabact *unit : _world->_unitsList.safe_iter() )
                queueHostBoundRoot(unit);

            for ( cellArea &cell : _world->_cells )
            {
                for ( NC_STACK_ypabact *unit : cell.unitsList.safe_iter() )
                    queueHostBoundRoot(unit);
            }
        }

        collectPendingPostOrder();

        for ( NC_STACK_ypabact *unit : deathCascade )
        {
            unit->_killer = _killer;

            if ( _status_flg & BACT_STFLAG_CLEAN )
                unit->_status_flg |= BACT_STFLAG_CLEAN;

            unit->Die();

            // The cascade reuses the genesis VP before the normal dead-time
            // phase. Landed vehicles may already have entered DEATH2 in Die();
            // clear that phase together with LAND so DeadTimeUpdate can enter
            // DEATH2 once, stop the godown loop and replace the genesis VP.
            unit->_status_flg &= ~(BACT_STFLAG_LAND | BACT_STFLAG_DEATH2);

            setState_msg arg119;
            arg119.unsetFlags = 0;
            arg119.setFlags = 0;
            arg119.newStatus = BACT_STATUS_CREATE;
            unit->SetStateInternal(&arg119);

            unit->_status = BACT_STATUS_DEAD;

            SFXEngine::SFXe.sub_424000(&unit->_soundcarrier, 3);
            SFXEngine::SFXe.startSound(&unit->_soundcarrier, 7);

            unit->_soundFlags &= 0xFFFFFFF7;
            unit->_soundFlags |= 0x80;

            unit->setBACT_yourLastSeconds(a4);
        }

        CrashDiag::Breadcrumb("HOST_DEATH",
                              "descendant cascade count=%zu recovered_roots=%zu gid=%d",
                              deathCascade.size(), recoveredHostBoundRoots, _gid);

        NC_STACK_ypabact *v20 = _world->getYW_userHostStation();

        if ( this == v20 )
        {
            if ( !(_status_flg & BACT_STFLAG_CLEAN) )
            {
                robo_arg134 arg134;
                arg134.field_4 = 12;
                arg134.field_8 = 0;
                arg134.field_10 = 0;
                arg134.field_C = 0;
                arg134.unit = this;
                arg134.field_14 = 100;

                placeMessage(&arg134);
            }
        }
        else
        {
            robo_arg134 arg134;
            arg134.field_4 = 11;
            arg134.field_8 = _owner;
            arg134.field_10 = 0;
            arg134.field_C = 0;
            arg134.unit = _killer;
            arg134.field_14 = 50;

            placeMessage(&arg134);
        }

        if ( survivor && this == _world->_userRobo )
        {
            auto *controlled = _world->_userUnit;
            if ( !controlled || controlled == this || controlled->IsDestroyed() )
            {
                if ( controlled )
                {
                    controlled->setBACT_inputting(false);
                    controlled->setBACT_viewer(false);
                }
                survivor->setBACT_inputting(true);
                survivor->setBACT_viewer(true);
                _world->_playerInHSGun = false;
            }
            else
            {
                _world->setYW_userHostStation(survivor);
                survivor->_roboState |= ROBOSTATE_PLAYERROBO;
                survivor->_playerRoboAIBehavior = System::IniConf::GameRoboPlayerAIBehavior.Get<bool>();
            }
            _world->sub_4C40AC();
        }

        CrashDiag::Breadcrumb("HOST_DEATH", "child cascade complete gid=%d", _gid);
        NC_STACK_ypabact::Die();
        CrashDiag::Breadcrumb("HOST_DEATH", "base death complete gid=%d flags=0x%x", _gid, _status_flg);

        _vp_extra[1].flags = 0;

        if ( _world->_isNetGame )
        {
            if ( _owner )
            {
                _world->NetBroadcastMessage(&hdMsg, sizeof(hdMsg), true);

                if ( this == _world->_userRobo )
                {
                    _world->_userUnit->setBACT_inputting(false);
                    _world->_userUnit->setBACT_viewer(false);

                    setBACT_inputting(true);
                    setBACT_viewer(true);
                }
            }
        }

        CrashDiag::Breadcrumb("HOST_DEATH", "exit gid=%d status=%d flags=0x%x", _gid, _status, _status_flg);
        CrashDiag::RequestCheckpoint("host_station_death_end");
    }
}

size_t NC_STACK_yparobo::SetPosition(bact_arg80 *arg)
{
    int v5 = NC_STACK_ypabact::SetPosition(arg);
    if ( !v5 )
        return 0;

    _roboFlotage = _mass * 9.80665;

    for (World::TRoboGun &gun : _roboGuns)
    {
        if (gun.gun_obj)
        {
            bact_arg80 v11;
            v11.pos = _position + _rotation.Transpose().Transform(gun.pos);
            v11.field_C = 4;

            gun.gun_obj->SetPosition(&v11);
            if (HasCollisionShape() && gun.gun_obj->HasCollisionShape() && _world->_collisionScene)
                _world->_collisionScene->ResetActorPose(gun.gun_obj);
        }
    }

    _roboYPos = _position.y;
    _shapeWallowPending = false;
    if (HasCollisionShape() && _world->_collisionScene)
        _world->_collisionScene->ResetActorPose(this);

    return 1;
}

// Update robo energys
void NC_STACK_yparobo::EnergyInteract(update_msg *arg)
{
    float v65 = _reload_const;
    float v63 = (_clock - _energy_time) / 1000.0;

    if ( _status != BACT_STATUS_DEAD && v63 >= 0.25 )
    {
        int v62 = _energy;

        int v61 = _roboEnergyLife;
        int v59 = _roboEnergyMove;

        _energy_time = _clock;

        yw_arg176 arg176;
        arg176.owner = _pSector->owner;

        _world->ypaworld_func176(&arg176);

        float v64 = _pSector->energy_power;
        const float powerStationEnergyMultiplier = ReadPowerStationEnergyMultiplier();

        float v70 = powerStationEnergyMultiplier * v65 * v63 * v64 * arg176.field_4;

        // regen_malus (Debuff, needs allow_on_host_station) lowers only what the Host Station gains
        // from its own sector; the drain of an enemy sector is left alone.
        const float regenMult = _active_debuff.active
            ? std::max(0.0f, 1.0f - std::min(_active_debuff.regen_malus, 1.0f)) : 1.0f;

        if ( IsPlayerRobo() )
        {
            int v67 = 0;

            float v68 = v70 / 6000.0;

            if ( _pSector->owner )
            {
                if ( _pSector->owner != _owner )
                    v68 = -v68;
            }
            else
            {
                v68 = 0.0;
            }

            if ( v68 > 0.0 )
                v68 *= regenMult;

            uint8_t playerFillMode = _roboFillMode;

            // Player Host Station physical relocation charges the same resource
            // as vanilla teleport: _roboEnergyMove / beam energy.  The vanilla
            // player resource logic below can slowly rebalance selected resource
            // bars toward their average according to _roboFillMode.  During a
            // long physical relocation that rebalancing was refilling the beam
            // bar from the other two bars, so the final beam cost no longer
            // matched the instant vanilla teleport cost.
            //
            // While the explicit player mobile move is active, keep normal
            // main/build resource behaviour, but do not let the fill-mode
            // balancer regenerate or average the beam/move battery.  The mobile
            // move drain itself is applied separately in UpdatePlayerMobileMoveEnergy().
            if ( _playerRoboAIBehaviorMoveActive && IsPlayerRobo() && _world && this == _world->getYW_userHostStation() )
                playerFillMode &= ~8;

            if ( playerFillMode & 1 || v68 < 0.0 )
                v67++;

            if ( playerFillMode & 4 )
                v67++;

            if ( playerFillMode & 8 )
                v67++;

            _roboEnergyReloadPS = powerStationEnergyMultiplier * v65 * v64 / 6000.0;

            if ( v67 > 0 )
            {
                int v25 = 0;
                int v26 = 0;
                int v66 = 0;

                v68 = v68 / (float)v67;

                if ( playerFillMode & 1 || v68 < 0.0 )
                    _energy += v68;

                if ( playerFillMode & 4 )
                    _roboEnergyLife += v68;

                if ( playerFillMode & 8 )
                    _roboEnergyMove += v68;

                float v60 = v63 * v65 / 30.0;

                if ( playerFillMode & 1 )
                    v25 = _energy;

                if ( playerFillMode & 4 )
                    v25 += _roboEnergyLife;

                if ( playerFillMode & 8 )
                    v25 += _roboEnergyMove;

                int v34 = v25 / v67;

                if ( playerFillMode & 1 )
                {
                    if ( v34 > _energy )
                        v26++;
                    else if ( v34 < _energy )
                        v66++;
                }

                if ( playerFillMode & 4 )
                {
                    if ( v34 > _roboEnergyLife )
                        v26++;
                    else if ( v34 < _roboEnergyLife )
                        v66++;
                }

                if ( playerFillMode & 8 )
                {
                    if ( v34 > _roboEnergyMove )
                        v26++;
                    else if ( v34 < _roboEnergyMove )
                        v66++;
                }

                if ( v26 )
                    v26 = (int)v60 / v26;

                if ( v66 )
                    v66 = (int)v60 / v66;

                if ( playerFillMode & 1 )
                {
                    if ( _energy <= v34 )
                    {
                        _energy += v26;

                        if ( _energy >= v34 )
                            _energy = v34;
                    }
                    else
                    {
                        _energy -= v66;
                        if ( _energy <= v34 )
                            _energy = v34;
                    }
                }

                if ( playerFillMode & 4 )
                {
                    if ( _roboEnergyLife <= v34 )
                    {
                        _roboEnergyLife += v26;
                        if ( _roboEnergyLife >= v34)
                            _roboEnergyLife = v34;
                    }
                    else
                    {
                        _roboEnergyLife -= v66;
                        if ( _roboEnergyLife <= v34 )
                            _roboEnergyLife = v34;
                    }
                }

                if ( playerFillMode & 8 )
                {
                    if ( v34 >= _roboEnergyMove )
                    {
                        _roboEnergyMove += v26;
                        if ( _roboEnergyMove >= v34)
                            _roboEnergyMove = v34;
                    }
                    else
                    {
                        _roboEnergyMove -= v66;
                        if ( _roboEnergyMove <= v34 )
                            _roboEnergyMove = v34;
                    }
                }

            }
        }
        else
        {
            _roboEnergyReloadPS = powerStationEnergyMultiplier * v65 * v64 / 7000.0;
            float v71 = v70 / 7000.0;
            if ( _owner == _pSector->owner )
            {
                v71 *= regenMult;
                _roboBuildSpare += v71 * 0.15;
                _roboVehicleSpare += v71 * 0.7;
                _energy += v71 * 0.7;
            }
            else
            {
                if ( !_world || !_world->IsDebugGlobalInvulnerabilityEnabled() )
                    _energy -= v71;
            }
        }

        if ( _energy < 0 )
            _energy = 0;

        if ( _roboEnergyLife < 0 )
            _roboEnergyLife = 0;

        if ( _roboEnergyMove < 0 )
            _roboEnergyMove = 0;

        if ( _roboBuildSpare < 0 )
            _roboBuildSpare = 0;

        if ( _roboVehicleSpare < 0 )
            _roboVehicleSpare = 0;

        if ( _energy_max < _energy )
            _energy = _energy_max;

        if ( _energy_max < _roboEnergyLife )
            _roboEnergyLife = _energy_max;

        if ( _energy_max < _roboEnergyMove )
            _roboEnergyMove = _energy_max;

        if ( _energy_max < _roboBuildSpare )
            _roboBuildSpare = _energy_max;

        if ( _energy_max < _roboVehicleSpare )
            _roboVehicleSpare = _energy_max;

        _roboEnergyLossFlags = 0;
        _roboEnergyLoadFlags = 0;

        if ( v62 < _energy )
            _roboEnergyLoadFlags |= 1;
        else if ( v62 > _energy )
            _roboEnergyLossFlags |= 1;

        if ( v61 < _roboEnergyLife )
            _roboEnergyLoadFlags |= 4;
        else if ( v61 > _roboEnergyLife )
            _roboEnergyLossFlags |= 4;

        if ( v59 < _roboEnergyMove )
            _roboEnergyLoadFlags |= 8;
        else if ( v59 > _roboEnergyMove )
            _roboEnergyLossFlags |= 8;

        UpdatePlayerRoboResourceTrend((int)(v63 * 1000.0));
    }
}

void NC_STACK_yparobo::Renew()
{
    NC_STACK_ypabact::Renew();
    _shapeWallowPending = false;

    _roboRadarValue = 0;
    _roboEnemyValue = 0;
    _roboPowerValue = 0;
    _roboSafetyValue = 0;
    _roboConqValue = 0;
    _roboPositionValue = 0;
    _roboDangerValue = 0;
    _roboExploreValue = 0;
    _roboPowerCellIndex = 0;
    _roboRadarCellIndex = 0;
    _roboSafetyCellIndex = 0;
    _roboConqCellIndex = 0;
    _roboRadarDelay = 0;
    _roboEnemyDelay = 0;
    _roboPowerDelay = 0;
    _roboSafetyDelay = 0;
    _roboConqDelay = 0;
    _roboDangerDelay = 0;
    _roboExploreDelay = 0;
    _roboSupportDelay = 0;
    _roboPositionDelay = 0;
    _roboBuildSpare = 0;

    _roboDockEnerg = 0;
    _roboDockCnt = 0;
    _roboDockTime = 0;
    _roboDockTargetType = BACT_TGT_TYPE_NONE;
    _roboDockAggr = 0;
    _roboDockTargetCommandID = 0;
    _roboDockTargetPos.x = 0;
    _roboDockTargetPos.y = 0;
    _roboDockTargetPos.z = 0;
    _roboDockTargetBact = nullptr;
    _roboTestEnemyTime = 0;
    _roboBeamTimePre = 0;
    _playerRoboAIBehavior = false;
    ResetPlayerMobileMove();
    ResetPlayerRoboResourceTrend();
    _roboAttackersClearTime = 0;
    _roboAttackersTime = 0;
    _roboState = 0;

    _roboDockTime = 0;

    _roboGuns.clear();

    _roboAttackers.fill( robo_t1() );

    _commandID = dword_5B1128;

    dword_5B1128++;

    setBACT_yourLastSeconds(3000);

    System::IniConf::ReadFromNucleusIni();

    _roboNewAI = System::IniConf::GameNewAI.Get<bool>();
    _roboTimeScale = System::IniConf::GameTimeLine.Get<int>();
}
