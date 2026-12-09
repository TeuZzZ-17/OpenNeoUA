// NC_STACK_ypatank: tank movement and AI details.
// Split from this file:
//   ypatank_collision.cpp - Tank movement, unit contacts, collisions with units and world collision avoidance
//   ypatank_align.cpp - Tank fire AI, ground support profile and terrain alignment
//   shared declarations: ypatank_parts.h
#include <inttypes.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <string>
#include "game/yw.h"
#include "game/ypatank.h"
#include "game/yparobo.h"
#include "game/yw_impl.h"
#include "common/log.h"
#include "system/inivals.h"
#include "game/yw_net.h"
#include "game/ypatank_parts.h"

NC_STACK_ypatank::NC_STACK_ypatank()
{
    _tankFlags = 0;
    _tankWaitCount = 0;
    _tankCollisionAngle = 0.;
    _tankCollisionWay = 0.;
    _tankCollisionFlag = 0;
    _tankExpectTgt = false;
    _tankCraterStuckTime = 0;
    _tankCraterAnchorPos = vec2d(0.0, 0.0);
    ResetGroundUnstuck();
}

void NC_STACK_ypatank::setBACT_inputting(bool inpt)
{
    const bool wasInputting = getBACT_inputting();

    NC_STACK_ypabact::setBACT_inputting(inpt);

    // A player-controlled ground vehicle is positioned with viewer_overeof.
    // During a normal vehicle switch the viewer flag is cleared first and the
    // input flag second; without an immediate AI-ground alignment, the old
    // tank becomes visible for a frame at the viewer height and only snaps to
    // overeof when its next AI update runs. Reuse the normal AI grounding once
    // at the completed player->AI transition so the first visible frame already
    // has the same pose the AI would calculate.
    if ( !inpt && wasInputting && !getBACT_viewer() && _world && !_world->_isNetGame &&
         (_status_flg & BACT_STFLAG_LAND) && _status != BACT_STATUS_DEAD )
    {
        if ( AlignVehicleAI(0.0f, nullptr) == ALIGN_DONE )
            _old_pos = _position;
    }
}

static bool ypatank_IsAiRecoilRecoveryActive(const NC_STACK_ypatank *tank)
{
    return tank &&
           tank->_recoilAiRecoveryEndTime > tank->_clock &&
           !(tank->_oflags & BACT_OFLAG_VIEWER) &&
           !(tank->_oflags & BACT_OFLAG_USERINPT);
}

static bool ypatank_IsPlayerRecoilRecoveryActive(const NC_STACK_ypatank *tank)
{
    return tank &&
           tank->_recoilPlayerRecoveryEndTime > tank->_clock &&
           (tank->_oflags & (BACT_OFLAG_VIEWER | BACT_OFLAG_USERINPT));
}

void ypatank_StartSoundOnce(NC_STACK_ypatank *tank, int soundId)
{
    if ( tank && !tank->_soundcarrier.Sounds[soundId].IsEnabled() )
        SFXEngine::SFXe.startSound(&tank->_soundcarrier, soundId);
}

int32_t ypatank_PlayerTankBrakeTimeMs()
{
    int32_t brakeTime = System::IniConf::GamePlayerTankBrakeTime.Get<int32_t>();

    if ( brakeTime <= 0 )
        return 0;

    // Keep malformed/extreme configuration from producing an effectively
    // permanent braking phase. Positive values below 100 ms remain a valid
    // near-instant stop; the upper bound is deliberately generous.
    return std::min<int32_t>(brakeTime, 60000);
}

static float ypatank_ApproachZero(float value, float amount)
{
    if ( amount <= 0.0f || !std::isfinite(amount) )
        return value;

    if ( value > amount )
        return value - amount;

    if ( value < -amount )
        return value + amount;

    return 0.0f;
}

size_t NC_STACK_ypatank::Init(IDVList &stak)
{
    if ( !NC_STACK_ypabact::Init(stak) )
        return 0;

    _bact_type = BACT_TYPES_TANK;

    _tankFlags = (FLAG_TANK_TIP | FLAG_TANK_ROTWAIT);

    for( auto& it : stak )
    {
        IDVPair &val = it.second;

        if ( !val.Skip )
        {
            switch (val.ID)
            {
            case TANK_ATT_TIP:
                setTANK_tip( val.Get<int32_t>() );
                break;

            default:
                break;
            }
        }
    }

    return 1;
}

size_t NC_STACK_ypatank::Deinit()
{
    return NC_STACK_ypabact::Deinit();
}

size_t NC_STACK_ypatank::SetParameters(IDVList &stak)
{
    NC_STACK_ypabact::SetParameters(stak);

    for( auto& it : stak )
    {
        IDVPair &val = it.second;

        if ( !val.Skip )
        {
            switch (val.ID)
            {
            case TANK_ATT_TIP:
                setTANK_tip( val.Get<int32_t>() );
                break;

            default:
                break;
            }
        }
    }

    return 1;
}

void NC_STACK_ypatank::AI_layer3(update_msg *arg)
{
    float v244 = arg->frameTime / 1000.0;

    int v194 = getBACT_bactCollisions();

    float v224 = _radius + 300.0;

    int v212 = _world->ypaworld_func145(this);

    bool kamikazeRamming = ApplyKamikazeRammingGuidance();

    float v220 = _target_vec.length();

    if ( v220 > 0.0 )
        _target_dir = _target_vec / v220;

    if ( IsActiveDebuffStunning() )
    {
        UpdateActiveDebuffStunMoveIntent();
        v220 = 1200.0f;
    }

    bool v215 = !_secndTtype && v220 < World::CVSectorLength;

    constexpr int32_t kTankCraterStuckTimeoutMs = 30000;
    if ( _status == BACT_STATUS_NORMAL &&
         (_primTtype || _secndTtype) &&
         !((_status_flg & BACT_STFLAG_ATTACK) && _tankExpectTgt) &&
         (_status_flg & BACT_STFLAG_LAND) &&
         !getBACT_inputting() && !getBACT_viewer() &&
         _world && _world->TerrainCraterCount() > 0 &&
         _world->TerrainCraterDepthAt(_position.x, _position.z) >= 25.0f )
    {
        const vec2d posXZ = _position.XZ();
        if ( _tankCraterStuckTime == 0 )
        {
            _tankCraterAnchorPos = posXZ;
            _tankCraterStuckTime = std::max<int32_t>(1, arg->frameTime);
        }
        else if ( (posXZ - _tankCraterAnchorPos).length() >= 120.0 )
        {
            _tankCraterAnchorPos = posXZ;
            _tankCraterStuckTime = 1;
        }
        else
        {
            _tankCraterStuckTime += arg->frameTime;
            if ( _tankCraterStuckTime >= kTankCraterStuckTimeoutMs )
            {
                _tankCraterStuckTime = 0;
                Die();
                return;
            }
        }
    }
    else
        _tankCraterStuckTime = 0;

    if ( _status != BACT_STATUS_NORMAL ||
         !(_status_flg & BACT_STFLAG_LAND) ||
         getBACT_inputting() || getBACT_viewer() ||
         IsActiveDebuffStunning() || kamikazeRamming )
    {
        ResetGroundUnstuck();
    }

    switch ( _status )
    {
    case BACT_STATUS_NORMAL:
    {
        if ( !(_status_flg & BACT_STFLAG_LAND) )
        {
            bact_arg86 arg86;
            arg86.field_one = 1;
            arg86.field_two = arg->frameTime;

            CrashOrLand(&arg86);
            break;
        }

        if ( !_primTtype && !_secndTtype && !IsActiveDebuffStunning() )
        {
            _status = BACT_STATUS_IDLE;
            _status_flg &= ~(BACT_STFLAG_FIGHT_P | BACT_STFLAG_FIGHT_S);

            if ( _status_flg & BACT_STFLAG_FIRE )
            {
                setState_msg arg78;
                arg78.newStatus = BACT_STATUS_NOPE;
                arg78.setFlags = 0;
                arg78.unsetFlags = BACT_STFLAG_FIRE;

                SetState(&arg78);
            }
            break;
        }

        if ( v220 == 0.0 )
        {
            ResetGroundUnstuck();
            break;
        }

        const bool activeCombatHold =
            ((_status_flg & BACT_STFLAG_ATTACK) && _tankExpectTgt) ||
            (_status_flg & (BACT_STFLAG_FIGHT_P | BACT_STFLAG_FIGHT_S)) ||
            _secndTtype == BACT_TGT_TYPE_UNIT;
        const bool nearDestination =
            !_secndTtype && v220 <= std::max(140.0f, _radius * 3.0f);
        const float aimAngle = std::fabs(clp_acos(std::max(-1.0f, std::min(1.0f,
            (_rotation.AxisZ().XZ().length() > 1e-4 && _target_dir.XZ().length() > 1e-4)
            ? (float)(_target_dir.XZ().dot(_rotation.AxisZ().XZ()) /
                      (_target_dir.XZ().length() * _rotation.AxisZ().XZ().length()))
            : 1.0f))));
        const bool turningInOpen = aimAngle > 0.85f && _tankCollisionFlag == 0;
        const bool blockedOnObstacle =
            _tankCollisionFlag != 0 ||
            _waitCol_time > 0 ||
            (!turningInOpen && (_status_flg & BACT_STFLAG_MOVE) && std::fabs(_fly_dir_length) < 0.25f);
        const bool wantsUnstuckProgress =
            (_primTtype || _secndTtype) &&
            !activeCombatHold &&
            !nearDestination &&
            blockedOnObstacle;
        if ( UpdateGroundUnstuck(arg->frameTime, wantsUnstuckProgress) )
        {
            StepGroundUnstuck(v244);
        }
        else if ( _waitCol_time > 0 )
        {
            _waitCol_time -= arg->frameTime;
            _status_flg &= ~BACT_STFLAG_MOVE;
        }
        else
        {
            float tmpsq = _rotation.AxisZ().XZ().length();
            float v206 = 0.0;

            if (isnormal(tmpsq))  // Not nullptr, NAN, INF
                v206 = _target_dir.XZ().dot( _rotation.AxisZ().XZ() ) / tmpsq;

            tmpsq = _target_dir.XZ().length();
            if (isnormal(tmpsq))  // Not nullptr, NAN, INF
                v206 /= tmpsq;
            else
                v206 = 0.0;

            float v240 = clp_acos(v206);

            if ( _tankCollisionFlag & (COLL_WALL_L | COLL_WALL_R | COLL_HILL_L | COLL_HILL_R) )
            {
                const bool atFriendlyPowerStation =
                    _pSector && _pSector->owner == _owner &&
                    _pSector->PurposeType == cellArea::PT_POWERSTATION &&
                    ((_primTtype == BACT_TGT_TYPE_CELL && !_secndTtype && _primT.pcell == _pSector) ||
                     (_secndTtype == BACT_TGT_TYPE_CELL && _secndT.pcell == _pSector));
                if ( atFriendlyPowerStation )
                {
                    _tankCollisionWay = 0;
                    _tankCollisionAngle = 0;
                    _tankCollisionFlag &= ~(COLL_WALL_L | COLL_WALL_R | COLL_HILL_L | COLL_HILL_R);
                    break;
                }

                if ( _tankCollisionVector.XZ().dot( _target_dir.XZ() ) < 0.0
                        && _tankCollisionAngle == 0.0
                        && _tankCollisionWay == 0.0 )
                {
                    _tankCollisionWay = 0;
                    _tankCollisionAngle = 0;
                    _tankCollisionFlag &= ~(COLL_WALL_L | COLL_WALL_R | COLL_HILL_L | COLL_HILL_R);
                    break;
                }

                if ( (_tankCollisionFlag & (COLL_HILL_L | COLL_HILL_R)) &&
                     _tankCollisionAngle == 0.0 &&
                     _tankCollisionWay == 0.0 )
                {
                    ypaworld_arg136 arg136;

                    if ( _tankCollisionFlag & COLL_HILL_L )
                    {
                        arg136.stPos = _position - _rotation.AxisX() * (2.0 * _radius);
                        arg136.vect = (_rotation.AxisX() * 4.0 + _rotation.AxisY() * 3.0) * _radius;
                    }
                    else
                    {
                        arg136.stPos = _position + _rotation.AxisX() * (2.0 * _radius);
                        arg136.vect = (_rotation.AxisX() * -4.0 + _rotation.AxisY() * 3.0) * _radius;
                    }
                    arg136.flags = 1;

                    TraceWorldCollision(&arg136);

                    if ( !arg136.isect || arg136.skel->polygons[ arg136.polyID ].B > 0.6 )
                        _tankCollisionFlag &= ~(COLL_HILL_L | COLL_HILL_R);

                    if ( !(_tankCollisionFlag & (COLL_HILL_L | COLL_HILL_R)) )
                        _tankCollisionWay = 80.0;
                }

                if ( _tankCollisionFlag & (COLL_WALL_L | COLL_WALL_R) )
                {
                    if ( _tankCollisionAngle == 0.0 && _tankCollisionWay == 0.0 )
                    {
                        ypaworld_arg136 arg136;

                        if ( _tankCollisionFlag & COLL_WALL_L )
                            arg136.vect = -_rotation.AxisX() * 150.0;
                        else
                            arg136.vect = _rotation.AxisX() * 150.0;

                        arg136.stPos = _position;
                        arg136.flags = 1;

                        TraceWorldCollision(&arg136);

                        if ( !arg136.isect || arg136.skel->polygons[ arg136.polyID ].B > 0.6 )
                            _tankCollisionFlag &= ~(COLL_WALL_L | COLL_WALL_R);

                        if ( !(_tankCollisionFlag & (COLL_WALL_L | COLL_WALL_R)) )
                            _tankCollisionWay = 80.0;
                    }
                }

                if ( _tankCollisionAngle <= 0.001 )
                {
                    _tankCollisionAngle = 0;
                }
                else
                {
                    float v236 = _maxrot * v244;

                    if ( v236 <= _tankCollisionAngle )
                    {
                        _tankCollisionAngle -= v236;
                    }
                    else
                    {
                        v236 = _tankCollisionAngle;
                        _tankCollisionAngle = 0;
                    }

                    if ( _tankCollisionFlag & (COLL_WALL_L | COLL_HILL_L) )
                        _rotation = mat3x3::RotateY(-v236) * _rotation;
                    else
                        _rotation = mat3x3::RotateY(v236) * _rotation;
                }

                if ( _tankCollisionAngle == 0.0 )
                    _status_flg |= BACT_STFLAG_MOVE;
            }
            else
            {
                _status_flg |= BACT_STFLAG_MOVE;

                if ( v240 > 1.1 && _tankCollisionWay <= 0.001 )
                    _thraction *= 0.1 / (v244 + 0.1);

                if ( _rotation.AxisZ().XZ().cross( _target_dir.XZ() ) < 0.0 )
                    v240 = -v240;

                if ( v240 >= 0.0 )
                {
                    float v195 = _maxrot * v244;

                    if ( v240 <= v195 )
                    {
                        if ( v240 < 0.05 )
                            v240 = 0.0;
                    }
                    else
                    {
                        v240 = v195;
                    }
                }
                else
                {
                    float v218 = -_maxrot * v244;

                    if ( v240 >= v218 )
                    {
                        if ( v240 > -0.05 )
                            v240 = 0.0;
                    }
                    else
                    {
                        v240 = v218;
                    }
                }

                if ( _tankCollisionWay <= 0.0001 )
                    _rotation = mat3x3::RotateY(v240) * _rotation;
            }

            if ( _status_flg & BACT_STFLAG_MOVE )
            {
                bool recoilRecovery = ypatank_IsAiRecoilRecoveryActive(this);

                if ( recoilRecovery )
                {
                    _old_pos = _position;

                    // OpenNeoUA shared recoil: AI tanks use a render-only recoil offset.
                    // Briefly suppress forward recovery so the controller does
                    // not visually cancel the kick on the next frame.
                    if ( _thraction > 0.0f )
                        _thraction = 0.0f;

                    vec2d flyXZ = _fly_dir.XZ();
                    vec2d forwardXZ = _rotation.AxisZ().XZ();
                    if ( _fly_dir_length > 0.0f && flyXZ.length() > 0.001f && forwardXZ.length() > 0.001f &&
                         flyXZ.dot(forwardXZ) > 0.0f )
                        _fly_dir_length = 0.0f;
                }
                else
                {
                    _thraction += _force * v244 * 0.8;

                    if ( _thraction > _force )
                        _thraction = _force;
                }

                if ( !(_tankCollisionFlag & (COLL_WALL_L | COLL_WALL_R | COLL_HILL_L | COLL_HILL_R)) &&
                      _tankCollisionWay > 0.0 )
                    _thraction -= _force * v244 * 0.6;

                if ( _thraction < 0.0 )
                    _thraction = 0;

                if ( !(_tankCollisionFlag &
                       (COLL_WALL_L | COLL_WALL_R | COLL_HILL_L | COLL_HILL_R)) )
                    _thraction = GetActiveDebuffStunTraction(_thraction, true);

                bool allowRecoilRecoveryMove = !recoilRecovery || kamikazeRamming || _tankCollisionFlag;

                if ( allowRecoilRecoveryMove &&
                     (IsActiveDebuffStunning() ||
                      kamikazeRamming ||
                      !(_status_flg & BACT_STFLAG_ATTACK) ||
                      !_tankExpectTgt ||
                      _tankCollisionFlag) )
                {
                    move_msg arg74;
                    arg74.flag = 0;
                    arg74.field_0 = v244;

                    Move(&arg74);
                }

                if ( _tankCollisionWay > 0.0 )
                {
                    vec2d fwdXZ = _rotation.AxisZ().XZ();
                    if ( fwdXZ.normalise() > 1e-4 )
                    {
                        const double forwardStep = (_position.XZ() - _old_pos.XZ()).dot(fwdXZ);
                        if ( forwardStep > 0.0 )
                            _tankCollisionWay -= forwardStep;
                    }

                    if ( _tankCollisionWay <= 0.0 )
                        _tankCollisionWay = 0;
                }
            }
            else
            {
                _old_pos = _position;
                _thraction = 0;
            }

            ypaworld_arg136 arg136;
            arg136.stPos = _old_pos;
            arg136.vect = _position - _old_pos;

            float v217 = arg136.vect.length();

            if ( v217 > 5.0 && _status_flg & BACT_STFLAG_MOVE )
                arg136.vect *= v224 / v217;
            else
                arg136.vect = _rotation.AxisZ() * v224;

            arg136.flags = 1;

            TraceWorldCollision(&arg136);

            if ( arg136.isect )
            {
                vec3d v55 = arg136.skel->polygons[ arg136.polyID ].Normal();

                if ( v55.y < 0.6 && _tankCollisionAngle == 0.0)
                {
                    if ( arg136.tVal * v224 > (_radius + 50.0) && fabs(v240) < 1.0 && fabs(0.0) < 0.7 && v220 >= 840.0 )
                    {
                        if ( !_secndTtype )
                        {
                            float v242 = (_fly_dir_length * 0.1) * arg->frameTime / 1000.0;

                            if ( _rotation.AxisZ().XZ().cross( v55.XZ() ) >= 0.0 )
                                _rotation = mat3x3::RotateY(-v242) * _rotation;
                            else
                                _rotation = mat3x3::RotateY(v242) * _rotation;

                            _tankCollisionWay = arg136.tVal * v224 + 10.0;
                        }
                    }

                    if ( arg136.tVal * v224 <= (_radius + 50.0) )
                    {
                        _status_flg &= ~BACT_STFLAG_MOVE;
                        if ( !HasCollisionShape() )
                            _position = _old_pos;

                        BeginWorldCollisionAvoidance(v55);
                    }
                }
            }

            vec3d alignNorm;
            int alignRes = AlignVehicleAI(v244, &alignNorm);
            if ( alignRes != ALIGN_DONE )
            {
                _fly_dir_length = 0;
                _thraction = 0;

                arg136.isect = 0;

                if ( alignRes == ALIGN_NONE )
                {
                    arg136.stPos = _position + _rotation.AxisZ() * _radius;

                    float v223 = _radius * 8.0;
                    arg136.vect = (_rotation.AxisY() - _rotation.AxisZ()) * v223;
                    arg136.flags = 1;

                    TraceWorldCollision(&arg136);

                    if ( !arg136.isect || ( arg136.isect && arg136.tVal * v223 * 0.7 > (_overeof + 30.0) ) )
                    {
                        _status_flg &= ~BACT_STFLAG_LAND;
                        break;
                    }
                }

                _position = _old_pos;

                if ( (arg136.isect && arg136.skel->polygons[ arg136.polyID ].B < 0.6) || alignRes == ALIGN_NORMAL )
                {
                    _status_flg &= ~BACT_STFLAG_MOVE;
                    _tankCollisionFlag &= ~(COLL_WALL_L | COLL_WALL_R);

                    vec3d v208(0.0, 0.0, 0.0);

                    if ( arg136.isect )
                        v208 = -arg136.skel->polygons[ arg136.polyID ].Normal();

                    ypaworld_arg136 arg136_4;

                    arg136_4.stPos = _position;
                    arg136_4.vect = _rotation.AxisY() * 300.0;
                    arg136_4.flags = 1;

                    TraceWorldCollision(&arg136_4);

                    if ( alignRes == ALIGN_NORMAL )
                        v208 = -alignNorm;

                    vec3d v184;

                    if ( arg136_4.isect )
                        v184 = v208 * arg136_4.skel->polygons[arg136_4.polyID].Normal();
                    else
                        v184 = vec3d(-v208.z, 0.0, v208.x);

                    _tankCollisionVector = _rotation.AxisY() * v184;

                    if ( _tankCollisionVector.dot( _rotation.AxisZ() ) < 0.0 )
                        _tankCollisionVector = -_tankCollisionVector;

                    vec2d axsZ = _rotation.AxisZ().XZ();

                    float ln = axsZ.length();
                    float dotLen = 0.0;

                    if (isnormal(ln))  // Not nullptr, NAN, INF
                        dotLen = axsZ.dot( _tankCollisionVector.XZ() ) / ln;
                    else
                        dotLen = 0.0;

                    ln = _tankCollisionVector.XZ().length();

                    if (isnormal(ln))  // Not nullptr, NAN, INF
                        dotLen /= ln;
                    else
                        dotLen = 0.0;

                    _tankCollisionAngle = C_PI_2 - clp_acos(dotLen);

                    if ( _tankCollisionAngle < 0.1 )
                        _tankCollisionAngle = 0.1;

                    bool collHillLeft = axsZ.cross( _tankCollisionVector.XZ() ) > 0.0;

                    const bool activeHillAvoid = (_tankCollisionWay > 0.0);
                    const uint8_t prevHillFlags = _tankCollisionFlag;
                    _tankCollisionFlag &= ~(COLL_HILL_L | COLL_HILL_R);

                    if ( activeHillAvoid && (prevHillFlags & COLL_HILL_L) && !collHillLeft )
                    {
                        _tankCollisionAngle = C_PI - _tankCollisionAngle;
                        _tankCollisionFlag |= COLL_HILL_L;
                    }
                    else if ( activeHillAvoid && (prevHillFlags & COLL_HILL_R) && collHillLeft )
                    {
                        _tankCollisionAngle = C_PI - _tankCollisionAngle;
                        _tankCollisionFlag |= COLL_HILL_R;
                    }
                    else if ( collHillLeft )
                        _tankCollisionFlag |= COLL_HILL_L;
                    else
                        _tankCollisionFlag |= COLL_HILL_R;

                    _tankCollisionWay = 100.0;
                }
            }

            if ( v194 && ( v212 || v215 ) )
            {
                if ( CollisionWithBact(arg->frameTime) )
                    break;
            }
        }

        bact_arg75 arg75;
        arg75.fperiod = v244;
        arg75.g_time = _clock;

        if ( _secndTtype == BACT_TGT_TYPE_UNIT )
        {
            arg75.prio = 1;
            arg75.target.pbact = _secndT.pbact;

            FightWithBact(&arg75);
        }
        else if ( _secndTtype == BACT_TGT_TYPE_CELL )
        {
            arg75.pos = _sencdTpos;
            arg75.target.pcell = _secndT.pcell;
            arg75.prio = 1;

            FightWithSect(&arg75);
        }
        else if ( _primTtype == BACT_TGT_TYPE_UNIT )
        {
            arg75.target.pbact = _primT.pbact;
            arg75.prio = 0;

            FightWithBact(&arg75);
        }
        else if ( _primTtype == BACT_TGT_TYPE_CELL )
        {
            arg75.pos = _primTpos;
            arg75.target.pcell = _primT.pcell;
            arg75.prio = 0;

            FightWithSect(&arg75);
        }
        else
        {
            _status_flg &= ~(BACT_STFLAG_FIGHT_P | BACT_STFLAG_FIGHT_S);

            if ( _status_flg & BACT_STFLAG_FIRE )
            {
                setState_msg arg78;
                arg78.newStatus = BACT_STATUS_NOPE;
                arg78.setFlags = 0;
                arg78.unsetFlags = BACT_STFLAG_FIRE;

                SetState(&arg78);
            }
        }
    }
    break;

    case BACT_STATUS_IDLE:
    {
        if ( _clock - _newtarget_time > 500 )
        {
            _newtarget_time = _clock;

            bact_arg110 arg110;
            bact_arg110 arg110_1;

            arg110.tgType = _secndTtype;
            arg110.priority = 1;

            arg110_1.tgType = _primTtype;
            arg110_1.priority = 0;

            const int v150 = TargetAssess(&arg110);
            const int v153 = TargetAssess(&arg110_1);
            const bool secondaryNeedsAction = v150 == TA_MOVE || v150 == TA_FIGHT;
            const bool primaryNeedsAction = v153 == TA_MOVE || v153 == TA_FIGHT;

            if ( v150 != TA_IGNORE || v153 != TA_IGNORE )
            {
                if ( v150 == TA_CANCEL )
                {
                    setTarget_msg arg67;
                    arg67.tgt_type = BACT_TGT_TYPE_NONE;
                    arg67.priority = 1;

                    SetTarget(&arg67);
                }

                if ( v153 == TA_CANCEL)
                {
                    setTarget_msg arg67;
                    arg67.priority = 0;
                    arg67.tgt_type = BACT_TGT_TYPE_CELL;
                    arg67.tgt_pos.x = _position.x;
                    arg67.tgt_pos.z = _position.z;

                    SetTarget(&arg67);
                }

                if ( secondaryNeedsAction || primaryNeedsAction )
                {
                    setState_msg arg78;
                    arg78.unsetFlags = 0;
                    arg78.setFlags = 0;
                    arg78.newStatus = BACT_STATUS_NORMAL;

                    SetState(&arg78);
                    break;
                }
            }
        }

        setState_msg arg78;
        arg78.unsetFlags = 0;
        arg78.setFlags = 0;
        arg78.newStatus = BACT_STATUS_IDLE;

        SetState(&arg78);

        _thraction = 0;

        if ( _status_flg & BACT_STFLAG_LAND )
        {
            _fly_dir_length = 0;

            if ( _tankWaitCount > 0 )
            {
                if ( _status_flg & BACT_STFLAG_DODGE_LEFT )
                    _rotation = mat3x3::RotateY(v244 * 0.33333334) * _rotation;
                else if ( _status_flg & BACT_STFLAG_DODGE_RIGHT )
                    _rotation = mat3x3::RotateY(-v244 * 0.33333334) * _rotation;

                _tankWaitCount -= arg->frameTime;
            }
            else
            {
                _status_flg &= ~(BACT_STFLAG_DODGE_LEFT | BACT_STFLAG_DODGE_RIGHT);

                // Was a per-frame counter reloaded with frameTime/5: 3 at the vanilla
                // 60fps frame (~18 clock units), but it truncates to 0 at high frame
                // rates (frameTime ~4 at 240fps), breaking the dodge cadence. Hold in
                // clock units instead: 54 units == exactly 3 vanilla 60fps frames, so
                // 60fps behavior is unchanged and the dodge phase keeps the same
                // real-time duration at any frame rate.
                _tankWaitCount = 54;

                if ( _tankFlags & FLAG_TANK_ROTWAIT )
                {
                    switch( (_gid + _clock) % 7 )
                    {
                        case 0:
                            _status_flg |= BACT_STFLAG_DODGE_LEFT;
                            break;
                        case 1:
                            _status_flg |= BACT_STFLAG_DODGE_RIGHT;
                            break;
                        default:
                            break;
                    }
                }
            }
            if ( AlignVehicleAI(v244, nullptr) == ALIGN_NONE )
                _status_flg &= ~BACT_STFLAG_LAND;
        }
        else
        {
            bact_arg86 arg86;
            arg86.field_one = 1;
            arg86.field_two = arg->frameTime;

            CrashOrLand(&arg86);
        }
    }
    break;

    case BACT_STATUS_DEAD:
        DeadTimeUpdate(arg);
        break;

    case BACT_STATUS_CREATE:
        CreationTimeUpdate(arg);
        break;

    case BACT_STATUS_BEAM:
        BeamingTimeUpdate(arg);
        break;
    }
}

void NC_STACK_ypatank::User_layer(update_msg *arg)
{
    _airconst = _airconst_static;

    UpdateHandBrakeInput(arg->inpt->HandBrakePressed);

    int a4 = getBACT_bactCollisions();

    float v90 = arg->frameTime * 0.001;
    vec3d oldDir = _rotation.AxisZ();

    if (_status == BACT_STATUS_NORMAL || _status == BACT_STATUS_IDLE)
    {
        if ( _fly_dir_length != 0.0 )
        {
            if ( !(_status_flg & BACT_STFLAG_FIRE) )
            {
                setState_msg arg78;
                arg78.newStatus = BACT_STATUS_NORMAL;
                arg78.unsetFlags = 0;
                arg78.setFlags = 0;

                SetState(&arg78);
            }
        }
        else
        {

            if ( _primTtype != BACT_TGT_TYPE_CELL || (_primTpos.XZ() - _position.XZ()).length() <= 800.0 )
            {
                if ( !(_status_flg & BACT_STFLAG_FIRE) )
                {
                    setState_msg arg78;
                    arg78.newStatus = BACT_STATUS_IDLE;
                    arg78.unsetFlags = 0;
                    arg78.setFlags = 0;

                    SetState(&arg78);
                }

                _status = BACT_STATUS_NORMAL;
            }
            else
            {
                if ( !(_status_flg & BACT_STFLAG_FIRE) )
                {
                    setState_msg arg78;
                    arg78.newStatus = BACT_STATUS_IDLE;
                    arg78.unsetFlags = 0;
                    arg78.setFlags = 0;

                    SetState(&arg78);
                }
                else
                    _status = BACT_STATUS_IDLE;
            }
        }

        float v85 = -arg->inpt->Sliders[3] * _maxrot * v90 * 2.0;

        if ( fabs(v85) > 0.0 )
            _rotation = mat3x3::RotateY(v85) * _rotation;

        if ( (_fly_dir_length < 0.0 && _thraction > 0.0) || (_fly_dir_length > 0.0 && _thraction < 0.0) )
        {
            if ( fabs(_fly_dir.y) > 0.1 )
            {
                float v84 = 1.0 - v90 * 4.0;

                if ( v84 < 0.1 )
                    v84 = 0.1;

                _fly_dir_length *= v84;
            }
        }

        float v88 = arg->inpt->Sliders[4];

        if ( v88 > 1.0 )
            v88 = 1.0;
        else if ( v88 < -1.0 )
            v88 = -1.0;

        bool playerRecoilRecovery = ypatank_IsPlayerRecoilRecoveryActive(this);
        if ( playerRecoilRecovery && v88 > 0.0f )
        {
            // OpenNeoUA dynamic tank recoil: never erase the tank's existing
            // forward velocity just because a shot fired. Instead, compose the
            // active backward recoil with engine thrust. The shared recoil push
            // already moves the body backwards after Move(); here we only reduce
            // the forward drive in proportion to the opposing recoil component.
            // recoil=0.5 therefore barely trims thrust, while high/stacked recoil
            // can remove it completely and allow the kick to stop/reverse the tank.
            const float recoilForwardScale =
                GetRecoilForwardControlScale(_rotation.AxisZ());

            v88 *= recoilForwardScale;

            if ( _thraction > 0.0f )
            {
                const float recoilLimitedTraction = _force * recoilForwardScale;
                if ( _thraction > recoilLimitedTraction )
                    _thraction = recoilLimitedTraction;
            }
        }

        float v75 = fabs(v88);
        bool handBrakePressed = arg->inpt->Buttons.Is(3);
        int32_t playerTankBrakeTimeMs = ypatank_PlayerTankBrakeTimeMs();
        bool tractionMatchesRequestedDirection =
            (_thraction < -0.001f && v88 < -0.001f) ||
            (_thraction > 0.001f && v88 > 0.001f);
        bool playerTankDirectionReversal =
            (((_fly_dir_length > 0.001f && v88 < -0.001f) ||
              (_fly_dir_length < -0.001f && v88 > 0.001f)) &&
             !tractionMatchesRequestedDirection);
        bool applyPlayerCoastBrake = playerTankBrakeTimeMs > 0 &&
                                    !handBrakePressed &&
                                    (fabs(v88) <= 0.001f || playerTankDirectionReversal) &&
                                    (_status_flg & BACT_STFLAG_LAND);

        if ( applyPlayerCoastBrake )
        {
            // User_layer is the direct-player path. Releasing forward/reverse
            // or starting a genuine direction change removes engine traction
            // immediately, then the actual ground speed approaches zero over
            // the configured time. Once traction is already accumulating in
            // the requested direction, do not classify a small opposite slope
            // drift as a new reversal every frame: doing so reset traction to
            // zero forever and prevented a stopped tank from pulling away
            // uphill or backing down an incline. AI_layer3 and shared prototype
            // force/airconst remain untouched.
            _thraction = 0.0f;

            float referenceSpeed = 0.0f;
            if ( _force > 0.0f && _airconst_static > 0.0001f )
                referenceSpeed = _force / _airconst_static;

            if ( !std::isfinite(referenceSpeed) || referenceSpeed <= 0.0001f )
                referenceSpeed = fabs(_fly_dir_length);

            float brakeTimeSeconds = playerTankBrakeTimeMs * 0.001f;
            float speedStep = referenceSpeed * v90 / brakeTimeSeconds;
            _fly_dir_length = ypatank_ApproachZero(_fly_dir_length, speedStep);

            if ( fabs(_fly_dir_length) <= 0.001f )
            {
                _fly_dir_length = 0.0f;
                _status_flg &= ~BACT_STFLAG_MOVE;
            }
            else
            {
                _status_flg |= BACT_STFLAG_MOVE;
            }
        }
        else
        {
            _thraction += _force * (v90 * 0.75) * v88;

            float v78;

            if ( arg->inpt->Buttons.Is(31) )
                v78 = _force * v75;
            else
                v78 = _force;

            if ( _thraction > v78 )
                _thraction = v78;
            if ( _thraction < -v78 )
                _thraction = -v78;

            if ( fabs(v88) > 0.001 )
                _status_flg |= BACT_STFLAG_MOVE;
        }

        _gun_angle_user += v90 * arg->inpt->Sliders[5];

        if ( _gun_angle_user < USER_GROUND_AIM_MIN )
            _gun_angle_user = USER_GROUND_AIM_MIN;

        if ( _gun_angle_user > USER_GROUND_AIM_MAX )
            _gun_angle_user = USER_GROUND_AIM_MAX;


        _gun_leftright = _gun_leftright - v90 * arg->inpt->Sliders[15];

        if ( _gun_leftright < -0.8 )
            _gun_leftright = -0.8;

        if ( _gun_leftright > 0.8 )
            _gun_leftright = 0.8;

        vec3d v67 = GetUserWeaponAimDirection();

        float v89 = v67.length();

        if ( v89 > 0.0001 )
            v67 /= v89;

        bact_arg79 arg79;
        bact_arg106 arg106;

        arg79.tgt_pos = v67;
        arg79.tgType = BACT_TGT_TYPE_DRCT;

        arg106.field_4 = v67;
        arg106.field_0 = 5;

        if ( UserTargeting(&arg106) )
        {
            arg79.target.pbact = arg106.ret_bact;
            arg79.tgType = BACT_TGT_TYPE_UNIT;
        }

        if ( arg->inpt->Buttons.IsAny({0, 5}) )
        {
            arg79.direction = v67;
            arg79.weapon = _weapon;
            arg79.g_time = _clock;

            if ( _clock % 2 )
                arg79.start_point.x = -_fire_pos.x;
            else
                arg79.start_point.x = _fire_pos.x;

            arg79.start_point.y = _fire_pos.y;
            arg79.start_point.z = _fire_pos.z;
            arg79.flags = (arg->inpt->Buttons.Is(5) ? 1 : 0);
            arg79.flags |= 2;
            if ( (_oflags & BACT_OFLAG_VIEWER) && arg->inpt->HandBrakePressed )
                arg79.flags |= BACT_ARG79_FLAG_RECOIL_BRAKE_HELD;

            LaunchMissile(&arg79);
        }

        if ( HasMinigun() )
        {
            if ( !UsesVehicleMinigunTiming() && (_status_flg & BACT_STFLAG_FIRE) )
            {
                if ( !(arg->inpt->Buttons.Is(2)) )
                {
                    setState_msg arg78;
                    arg78.setFlags = 0;
                    arg78.newStatus = BACT_STATUS_NOPE;
                    arg78.unsetFlags = BACT_STFLAG_FIRE;

                    SetState(&arg78);
                }
            }

            if ( arg->inpt->Buttons.Is(2) )
            {
                if ( !UsesVehicleMinigunTiming() && !(_status_flg & BACT_STFLAG_FIRE) )
                {
                    setState_msg arg78;
                    arg78.setFlags = BACT_STFLAG_FIRE;
                    arg78.unsetFlags = 0;
                    arg78.newStatus = BACT_STATUS_NOPE;

                    SetState(&arg78);
                }

                bact_arg105 arg105;
                arg105.field_0 = v67;
                arg105.field_C = v90;
                arg105.field_10 = _clock;

                FireMinigun(&arg105);
            }

        }

        if ( _status_flg & BACT_STFLAG_LAND )
        {
            move_msg arg74;

            if ( handBrakePressed )
            {
                HandBrake(arg);
                if ( GetHandBrakePower() > 0.0f )
                {
                    _thraction = 0;
                    arg74.flag = 2;
                }
                else
                    arg74.flag = 0;
            }
            else
            {
                arg74.flag = 0;
            }

            arg74.field_0 = v90;

            if ( _status_flg & BACT_STFLAG_MOVE )
                Move(&arg74);

            ypaworld_arg136 arg136;

            arg136.stPos = _old_pos;
            arg136.vect = _position - _old_pos;
            arg136.flags = 0;

            TraceWorldCollision(&arg136);

            // A collision shape already swept this move against walls: the
            // legacy ray must not undo it a second time.
            if ( (a4 && CollisionWithBact(arg->frameTime)) || !arg136.isect || HasCollisionShape() ) // Check it
            {
                AlignVehicleUser(v90, oldDir);
            }
            else
            {
                _position = _old_pos;
                _fly_dir_length = 0;
                _thraction = 0;
            }
        }
        else
        {
            bact_arg86 arg86;
            arg86.field_one = 1;
            arg86.field_two = arg->frameTime;

            CrashOrLand(&arg86);
        }
    }
    else if (_status == BACT_STATUS_DEAD)
    {
        DeadTimeUpdate(arg);
    }
}
