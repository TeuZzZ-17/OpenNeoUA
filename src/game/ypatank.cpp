// NC_STACK_ypatank: tank movement and AI details.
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

NC_STACK_ypatank::NC_STACK_ypatank()
{
    _tankFlags = 0;
    _tankWaitCount = 0;
    _tankCollisionAngle = 0.;
    _tankCollisionWay = 0.;
    _tankCollisionFlag = 0;
    _tankExpectTgt = false;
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

static bool ypatank_ShouldPlayCrashlandSound(const NC_STACK_ypatank *tank, float speed, float minSpeed)
{
    // The crash-land sample belongs to the vehicle prototype, not to the
    // optional modern fall-damage percentage mode. AI tanks therefore make the
    // same hard-landing sound as a player-controlled tank whenever the impact
    // is strong enough. Pure viewer/spectator actors remain excluded.
    if ( !tank || fabs(speed) <= minSpeed )
        return false;

    if ( tank->getBACT_inputting() )
        return true;

    return !(tank->_oflags & BACT_OFLAG_VIEWER);
}

static void ypatank_StartSoundOnce(NC_STACK_ypatank *tank, int soundId)
{
    if ( tank && !tank->_soundcarrier.Sounds[soundId].IsEnabled() )
        SFXEngine::SFXe.startSound(&tank->_soundcarrier, soundId);
}

static bool ypatank_IsVehicleCollisionTarget(const NC_STACK_ypabact *target)
{
    if ( !target )
        return false;

    switch ( target->_bact_type )
    {
    case BACT_TYPES_BACT:
    case BACT_TYPES_TANK:
    case BACT_TYPES_ZEPP:
    case BACT_TYPES_FLYER:
    case BACT_TYPES_UFO:
    case BACT_TYPES_CAR:
        return true;
    default:
        return false;
    }
}

static const float YPATANK_FIXED_TICK_GROUND_POSE_ROT_MULT_DEFAULT = 5.5f;

static bool ypatank_UseFixedTickGroundPose()
{
    return true;
}

static float ypatank_FixedTickGroundPoseRotMult()
{
    static bool parsed = false;
    static float mult = YPATANK_FIXED_TICK_GROUND_POSE_ROT_MULT_DEFAULT;

    if ( parsed )
        return mult;

    parsed = true;

    std::string value = System::IniConf::GameFixedTickTankGroundPoseMult.Get<std::string>();
    if ( value.empty() || value.find(',') != std::string::npos )
        return mult;

    try
    {
        size_t pos = 0;
        float parsedMult = std::stof(value, &pos);
        if ( value.find_first_not_of(" \t\r\n", pos) != std::string::npos )
            return mult;

        if ( parsedMult < 2.0f )
            parsedMult = 2.0f;
        else if ( parsedMult > 30.0f )
            parsedMult = 30.0f;

        mult = parsedMult;
    }
    catch (...)
    {
    }

    return mult;
}

static int32_t ypatank_PlayerTankBrakeTimeMs()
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
            break;

        if ( _waitCol_time > 0 )
        {
            _waitCol_time -= arg->frameTime;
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
                    _tankCollisionWay -= ( _position.XZ() - _old_pos.XZ() ).length();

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

                    if ( (_tankCollisionFlag & COLL_HILL_L) && !collHillLeft )
                    {
                        _tankCollisionAngle = C_PI - _tankCollisionAngle;
                    }
                    else if ( (_tankCollisionFlag & COLL_HILL_R) && collHillLeft )
                    {
                        _tankCollisionAngle = C_PI - _tankCollisionAngle;
                    }
                    else if ( collHillLeft )
                    {
                        _tankCollisionFlag |= COLL_HILL_L;
                    }
                    else
                    {
                        _tankCollisionFlag |= COLL_HILL_R;
                    }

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
                    arg78.unsetFlags = BACT_STFLAG_LAND;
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
            if ( AlignVehicleAI(v244, nullptr) != ALIGN_DONE )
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

            if ( (a4 && CollisionWithBact(arg->frameTime)) || !arg136.isect ) // Check it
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

void NC_STACK_ypatank::Move(move_msg *arg)
{
    _old_pos = _position;
    const mat3x3 shapeOldRotation = _rotation;

    float v50;

    if ( arg->flag & 2 && _status_flg & BACT_STFLAG_LAND )
    {
        v50 = 0.0;
    }
    else
    {
        if ( _status == BACT_STATUS_DEAD )
            v50 = _mass * 39.2266;
        else
            v50 = _mass * 9.80665;
    }

    vec3d v47;

    if ( arg->flag & 1 )
        v47 = vec3d::OY(v50 * 2.0);
    else
    {
        float thraction = _thraction;
        if ( _world && _force > 0.0f )
            thraction *= _world->GetPlayerSprintForce(this) / _force;
        v47 = _rotation.AxisZ() * thraction;
    }

    vec3d v40 = vec3d::OY(v50) + v47 - _fly_dir * (_fly_dir_length * _airconst);

    float v45 = v40.length();

    if ( v45 > 0.0 )
    {
        vec3d v37 = _fly_dir * _fly_dir_length + v40 * ( arg->field_0 / _mass );

        float v42 = v37.length();

        if ( v42 > 0.0 )
            v37 /= v42;

        if ( _status_flg & BACT_STFLAG_LAND )
        {
            _fly_dir = _rotation.AxisZ();

            _fly_dir_length = v37.dot( _fly_dir ) * v42;
        }
        else
        {
            _fly_dir = v37;
            _fly_dir_length = v42;
        }
    }

    _position += _fly_dir * (_fly_dir_length * arg->field_0 * 6.0);

    CorrectPositionInLevelBox(nullptr);

    ResolveShapeMovement(_old_pos, shapeOldRotation);

    _soundcarrier.Sounds[0].Pitch = _soundcarrier.Sounds[0].PitchBase;
    _soundcarrier.Sounds[0].Volume = _volume;

    float v48 = fabs(_fly_dir_length) / (_force / _airconst_static);
    float v46;

    if ( _pitch_max <= -0.8 )
        v46 = 1.1;
    else
        v46 = _pitch_max;

    float v49 = v46 * v48;

    if ( v49 > v46 )
        v49 = v46;

    if ( _soundcarrier.Sounds[0].PSample )
        _soundcarrier.Sounds[0].Pitch += (float)(_soundcarrier.Sounds[0].PSample->SampleRate + _soundcarrier.Sounds[0].Pitch) * v49;
}

size_t NC_STACK_ypatank::SetPosition(bact_arg80 *arg)
{
    if ( NC_STACK_ypabact::SetPosition(arg) )
    {
        if (CollisionsDisabled()) return 1;
        if ( arg->field_C & 1 )
        {
            ypaworld_arg136 arg136;
            arg136.stPos = _position.X0Z() - vec3d::OY(30000.0);
            arg136.vect = vec3d::OY(50000.0);
            arg136.flags = 0;

            TraceWorldCollision(&arg136);

            if ( !arg136.isect )
                return 0;

            if ( getBACT_viewer() )
                _position.y = arg136.isectPos.y - _viewer_overeof;
            else
                _position.y = arg136.isectPos.y - _overeof;

            _status_flg |= BACT_STFLAG_LAND;
        }
        return 1;
    }
    return 0;
}

void NC_STACK_ypatank::ApplyImpulse(bact_arg83 *arg)
{
    float v30 = 500.0 / _mass;

    vec3d v27 = _position - arg->pos;

    float v31 = arg->energ * 0.0004;

    float v32 = v27.length();

    if ( v32 <= 1.0 )
    {
        v27 = arg->pos2;
        v32 = 1.0;
    }
    else
        v27 /= v32;

    v27 *= v31 * 10.0 * v30 / v32;

    vec3d v24 = _position + vec3d(v27.x, -v27.y, v27.z);

    ypaworld_arg136 arg136;
    arg136.stPos = _position;
    arg136.vect = v24 - _position;
    arg136.flags = 0;

    TraceWorldCollision(&arg136);

    if ( !arg136.isect )
        _position = v24;
}

void NC_STACK_ypatank::BeginUnitCollisionAvoidance(float angle, bool right, bool mustPass)
{
    _fly_dir_length = 0;
    _thraction = 0;
    _status_flg &= ~BACT_STFLAG_MOVE;
    if (!(_status_flg & BACT_STFLAG_BCRASH))
    {
        ypatank_StartSoundOnce(this, 6);
        _status_flg |= BACT_STFLAG_BCRASH;
    }
    if (mustPass)
    {
        if (!(_tankCollisionFlag & (COLL_HILL_L | COLL_HILL_R)))
        {
            if (_tankCollisionFlag & (COLL_WALL_L | COLL_WALL_R))
            {
                _tankCollisionWay = 100.0;
                _tankCollisionAngle = 1.5;
            }
            else
            {
                _tankCollisionFlag |= right ? COLL_WALL_R : COLL_WALL_L;
                _tankCollisionWay = 80.0;
                _tankCollisionAngle = 1.5 - angle;
            }
        }
    }
    else
        _waitCol_time = 1000;
}

void NC_STACK_ypatank::HandleShapeUnitCollision(NC_STACK_ypabact *other, const vec3d &normal)
{
    // Geometry owns the physical response. Give the existing AI controller
    // its normal wait/pass decision, which a stopped CCD sweep otherwise loses.
    if (!other || getBACT_inputting() || _status != BACT_STATUS_NORMAL ||
        !(_status_flg & BACT_STFLAG_LAND) || !(_status_flg & BACT_STFLAG_MOVE) ||
        (!_primTtype && !_secndTtype)) return;
    vec2d toward = (-normal).XZ(), forward = _rotation.AxisZ().XZ();
    if (toward.normalise() < 1e-6 || forward.normalise() < 1e-6) return;
    const bool reverse = fabs(_fly_dir_length) >= 0.1 ? _fly_dir_length < 0 : _thraction < 0;
    const double approach = toward.dot(reverse ? -forward : forward);
    if (approach < 0.82) return;
    const bool mustPass = _rotation.AxisZ().dot(other->_rotation.AxisZ()) < 0 ||
                          other->_status == BACT_STATUS_IDLE || other->_waitCol_time > 0;
    BeginUnitCollisionAvoidance(clp_acos(approach), toward.cross(forward) > 0, mustPass);
}

size_t NC_STACK_ypatank::HandleShapeUnitContact(const Collision::Contact &contact, int frameTime)
{
    if (!(_status_flg & BACT_STFLAG_LAND))
        return NC_STACK_ypabact::HandleShapeUnitContact(contact, frameTime);
    if (!contact.actor || contact.actor->IsDestroyed()) return 0;
    if (!getBACT_inputting())
    {
        HandleShapeUnitCollision(contact.actor, contact.normal);
        return 0;
    }
    vec3d toward = -contact.normal; toward.y = 0;
    if (toward.normalise() < 1e-6) return 0;
    const float speed = contact.incomingVelocity.dot(_rotation.AxisZ());
    const vec3d drive = speed < 0 ? -_rotation.AxisZ() : _rotation.AxisZ();
    if (drive.XZ().dot(toward.XZ()) < 0.6) return 0;
    auto *other = contact.actor;
    const double seconds = std::max(0, frameTime) * .001;
    // The player's original mass/traction shove still applies, but its whole
    // path is checked against shapes and buildings before accepting it.
    if (other->_mass > 0 && (!_world->_isNetGame || _owner == other->_owner))
    {
        const double push = seconds * (_mass * 8.0 * fabs(speed) +
                                      _thraction * seconds * 100.0) / other->_mass;
        if (push > 0.05)
        {
            const vec3d old = other->_position;
            const mat3x3 rotation = other->_rotation;
            other->_old_pos = old;
            other->_position += toward * push;
            other->ResolveShapeMovement(old, rotation);
            other->CorrectPositionInLevelBox(nullptr);
            if ((other->_position - old).square() > 1e-8 && !other->IsGroundUnit())
                other->_status_flg &= ~BACT_STFLAG_LAND;
        }
    }
    if (!(_status_flg & BACT_STFLAG_BCRASH))
    {
        ypatank_StartSoundOnce(this, 6);
        _status_flg |= BACT_STFLAG_BCRASH;
        yw_arg180 effect;
        effect.field_4 = 1.0; effect.field_8 = toward.x; effect.field_C = toward.z;
        effect.effects_type = 5;
        _world->ypaworld_func180(&effect);
    }
    return 1;
}

size_t NC_STACK_ypatank::CollisionWithBact(int arg)
{
    if (CollisionsDisabled()) return 0;
    Collision::Contact shapeContact;
    if (_world && _world->_collisionScene &&
        _world->_collisionScene->TakeUnitContact(this, &shapeContact))
        return HandleShapeUnitContact(shapeContact, arg);
    if (HasCollisionShape()) return 0;
    int v105 = 0;
    int v108 = 0;

    float v121 = 0.0;
    int v103 = 0;

    NC_STACK_ypabact *v80[10];
    vec3d v78[10];

    if ( _status_flg & BACT_STFLAG_LAND )
    {
        int a4 = getBACT_inputting();

        float v104;

        if ( a4 )
            v104 = 0.6;
        else
            v104 = 0.82;

        yw_130arg arg130;
        arg130.pos_x = _position.x;
        arg130.pos_z = _position.z;

        int v113 = 0;
        int v106 = 0;

        NC_STACK_ypabact *v117 = nullptr;

        float v99 = 300.0;
        float v124 = arg * 0.001;

        if ( !_world->GetSectorInfo(&arg130) )
            return 0;

        float v109 = World::CVSectorLength;

        for ( NC_STACK_ypabact* &v12 : arg130.pcell->unitsList )
        {
            if (v12->CollisionsDisabled() || v12->HasCollisionShape()) continue;
            const bool v114 = CanCollectPlasmaFrom(v12);

            if ( v12->_bact_type != BACT_TYPES_MISSLE
                    && (!v12->IsDestroyed() || v114)
                    && v12 != this )
            {

                if ( !v114 )
                {
                    vec3d collisionSelfCenter;
                    vec3d collisionTargetCenter;
                    if ( GetUnitCollisionContact(v12, &collisionSelfCenter, &collisionTargetCenter, nullptr) )
                        HandleUnitCollisionContact(v12, arg);
                }

                World::rbcolls *targetCompound = v12->getBACT_collNodes();
                bool useSingleCompoundContact = !v114 &&
                                                ypatank_IsVehicleCollisionTarget(v12) &&
                                                (HasManualCompoundCollision() ||
                                                 v12->HasManualCompoundCollision());

                // Feed every live compound vehicle through one symmetric
                // sphere-pair contact. This preserves the existing response
                // while preventing a compound target from being omitted or
                // appended once for every overlapping target sphere.
                if ( useSingleCompoundContact )
                {
                    vec3d selfCenter;
                    vec3d targetCenter;

                    if ( GetUnitCollisionContact(v12, &selfCenter, &targetCenter, nullptr) )
                    {
                        vec3d v93 = targetCenter - selfCenter;
                        float v126 = v93.length();
                        float v118 = v93.dot(_rotation.AxisZ());

                        if ( v126 > 0.01f )
                            v118 /= v126;

                        if ( fabs(_fly_dir_length) >= 0.1f )
                        {
                            if ( _fly_dir_length < 0.0f )
                                v118 = -v118;
                        }
                        else if ( _thraction < 0.0f )
                        {
                            v118 = -v118;
                        }

                        vec3d frameMotion = _position - _old_pos;
                        vec3d contactDirection = v93;
                        frameMotion.y = 0.0f;
                        contactDirection.y = 0.0f;
                        bool enteringCompoundContact =
                            frameMotion.normalise() > 0.001f &&
                            contactDirection.normalise() > 0.001f &&
                            frameMotion.dot(contactDirection) > 0.0f;
                        // Keep the vanilla forward cone, but do not ignore a
                        // real compound overlap that this frame is entering at
                        // a corner. The response below remains entirely vanilla.
                        if ( v126 < 300.0f && (v118 >= v104 || enteringCompoundContact) )
                        {
                            if ( !v117 || v126 < v109 )
                            {
                                v109 = v126;
                                v117 = v12;
                                v121 = clp_acos(v118);
                                v103 = v93.XZ().cross(_rotation.AxisZ().XZ()) > 0.0f;
                                v106 = 1;
                                v108 = _rotation.AxisZ().dot(v12->_rotation.AxisZ()) < 0.0f ||
                                       v12->_status == BACT_STATUS_IDLE;
                                v105 = v12->_waitCol_time <= 0;
                            }

                            if ( a4 && v113 < 10 )
                            {
                                v80[v113] = v12;
                                if ( v126 <= 0.0001f )
                                    v78[v113] = v93;
                                else
                                    v78[v113] = v93 / v126;
                                v113++;
                            }
                        }
                    }

                    continue;
                }

                World::rbcolls *v96 = targetCompound;

                int v110;

                if ( v96 )
                    v110 = v96->roboColls.size();
                else
                    v110 = 1;

                for (int j = v110 - 1; j >= 0; j--)
                {
                    vec3d v89;
                    float v19;

                    if ( !v96 )
                    {
                        v89 = v12->_position;
                        v19 = v12->_radius;
                    }
                    else
                    {
                        World::TRoboColl &v15 = v96->roboColls[j];

                        v89 = v12->_position + v12->_rotation.Transpose().Transform(v15.coll_pos);
                        v19 = v15.robo_coll_radius;
                    }

                    if (!v96 || v19 >= 0.01 )
                    {
                        vec3d v93 = v89 - _position;

                        float v126 = v93.length();

                        if ( v126 < 300.0 )
                        {
                            float v115 = _radius + v19;

                            if ( v114 && v126 < v115 )
                            {
                                CollectPlasmaFrom(v12);
                                break;
                            }
                            else
                            {

                                float v118 = v93.dot( _rotation.AxisZ() );

                                if ( v126 > 0.01 )
                                    v118 = v118 / v126;

                                if ( fabs(_fly_dir_length) >= 0.1 )
                                {
                                    if ( _fly_dir_length < 0.0 )
                                    {
                                        v118 = -v118;
                                    }
                                }
                                else if ( _thraction < 0.0 )
                                {
                                    v118 = -v118;
                                }

                                if ( v118 >= v104 && v126 < v115 )
                                {
                                    if ( !v117 || v126 < v109 )
                                    {
                                        v109 = v126;
                                        v117 = v12;

                                        v121 = clp_acos(v118);

                                        float v30 = v93.XZ().cross( _rotation.AxisZ().XZ() );
                                        v103 = v30 > 0.0;

                                        if ( v126 < v115 )
                                            v106 = 1;

                                        if ( _rotation.AxisZ().dot( v117->_rotation.AxisZ() ) < 0.0 )
                                            v108 = 1;

                                        if ( v117->_status == BACT_STATUS_IDLE )
                                            v108 = 1;

                                        if ( v117->_waitCol_time <= 0 )
                                            v105 = 1;
                                    }

                                    if ( a4 )
                                    {
                                        if ( !v96 && v113 < 10 )
                                        {
                                            v80[v113] = v12;

                                            if ( v126 <= 0.0001 )
                                                v78[v113] = v93;
                                            else
                                                v78[v113] = v93 / v126;
                                            v113++;
                                        }
                                    }
                                }

                            }
                        }
                    }



                }


            }
        }

        if ( !v117 )
        {
            _status_flg &= ~BACT_STFLAG_BCRASH;
            return 0;
        }

        if ( a4 )
        {
            if ( v106 && v113 )
            {
                vec3d v88(0.0, 0.0, 0.0);

                for (int i = 0; i < v113; i++)
                {
                    if ( !_world->_isNetGame || _owner == v80[i]->_owner )
                    {
                        float v40 = _mass * 8.0 * fabs(_fly_dir_length);
                        float v41 = _thraction * v124 * 100.0;
                        float v127 = v124 * ((v40 + v41) / v80[i]->_mass);

                        if ( v127 > 0.05 )
                        {
                            vec3d v85 = v78[i] * v127 + v80[i]->_position;

                            ypaworld_arg136 arg136;
                            arg136.stPos = v80[i]->_position;
                            arg136.vect = v85 - v80[i]->_position;
                            arg136.flags = 0;
                            TraceWorldCollision(&arg136);

                            if ( !arg136.isect )
                            {
                                v80[i]->_old_pos = v80[i]->_position;
                                v80[i]->_position = v85;
                                v80[i]->_status_flg &= ~BACT_STFLAG_LAND;
                                v80[i]->CorrectPositionInLevelBox(nullptr);
                            }
                        }

                        v88 += v78[i];
                    }
                }

                v88 /= (float)v113;

                vec3d v90 = _rotation.AxisZ();

                if ( _fly_dir_length < 0.0 )
                    v90 = -v90;

                float v125 = v90.XZ().dot( v88.XZ() );

                float v120 = v90.XZ().length();

                if ( v120 > 0.001 )
                    v125 = v125 / v120;

                float v122 = v88.XZ().length();

                if ( v122 > 0.001 )
                    v125 = v125 / v122;

                if ( v125 >= 0.95 )
                {
                    _position = _old_pos;
                    _fly_dir_length = 0;
                }
                else
                {
                    if ( v88.XZ().cross( v90.XZ() ) >= 0.0 )
                    {
                        int v61 = v88.x;
                        v88.x = -v88.z;
                        v88.z = v61;
                    }
                    else
                    {
                        int v60 = v88.x;
                        v88.x = v88.z;
                        v88.z = -v60;
                    }

                    float v62 = fabs(_fly_dir_length) * v124 * 6.0;

                    _position = v88 * v62 + _old_pos;
                }

                if ( !(_status_flg & BACT_STFLAG_BCRASH) )
                {
                    ypatank_StartSoundOnce(this, 6);
                    _status_flg |= BACT_STFLAG_BCRASH;
                }

                yw_arg180 arg180;

                arg180.field_4 = 1.0;
                arg180.field_8 = v88.x;
                arg180.field_C = v88.z;
                arg180.effects_type = 5;

                _world->ypaworld_func180(&arg180);
            }
            else
            {
                _status_flg &= ~BACT_STFLAG_BCRASH;
            }
        }
        else
        {
            if ( v106 )
            {
                _position = _old_pos;
                BeginUnitCollisionAvoidance(v121, v103, v108 || !v105);
            }
            else
            {
                _fly_dir_length *= v109 / v99;
                _status_flg &= ~BACT_STFLAG_BCRASH;
            }
        }

        if ( a4 && v106 )
            return 1;
        return 0;

    }

    return NC_STACK_ypabact::CollisionWithBact(arg);
}

void NC_STACK_ypatank::BeginWorldCollisionAvoidance(const vec3d &normal)
{
    ypaworld_arg136 arg136_2;
    arg136_2.stPos = _position;
    arg136_2.vect = _rotation.AxisY() * 300.0;
    arg136_2.flags = 1;

    TraceWorldCollision(&arg136_2);

    vec3d v187;

    if ( arg136_2.isect )
        v187 = normal * arg136_2.skel->polygons[ arg136_2.polyID ].Normal();
    else
        v187 = vec3d(-normal.z, 0.0, normal.x);

    if ( v187 == vec3d(0.0, 0.0, 0.0) )
        v187 = _rotation.AxisX();

    _tankCollisionVector = _rotation.AxisY() * v187;

    if ( _rotation.AxisZ().dot(_tankCollisionVector) < 0.0 )
        _tankCollisionVector = -_tankCollisionVector;

    float tmpLn = _tankCollisionVector.XZ().length();

    if (isnormal(tmpLn))  // Not nullptr, NAN, INF
        tmpLn = 1.0 / tmpLn;
    else
        tmpLn = 0.0;

    ypaworld_arg136 arg136_1;
    ypaworld_arg136 arg136_3;

    arg136_1.vect.x = _tankCollisionVector.z * 150.0 * tmpLn;
    arg136_1.vect.y = 0;
    arg136_1.vect.z = -_tankCollisionVector.x * 150.0 * tmpLn;
    arg136_1.stPos = _position;
    arg136_1.flags = 1;

    arg136_3.vect.x = -_tankCollisionVector.z * 150.0 * tmpLn;
    arg136_3.vect.y = 0;
    arg136_3.vect.z = _tankCollisionVector.x * 150.0 * tmpLn;
    arg136_3.stPos = _position;
    arg136_3.flags = 1;

    TraceWorldCollision(&arg136_1);
    TraceWorldCollision(&arg136_3);

    bool v86 = arg136_1.isect && arg136_1.skel->polygons[ arg136_1.polyID ].B < 0.6;
    bool v87 = arg136_3.isect && arg136_3.skel->polygons[ arg136_3.polyID ].B < 0.6;

    bool wallLeft = false;

    vec2d az2d = _rotation.AxisZ().XZ();

    if ( (v87 && !v86) || (v86 && !v87) )
    {
        if ( v87 )
        {
            float dotLen = 0.0;
            tmpLn = az2d.length();

            if (isnormal(tmpLn))  // Not nullptr, NAN, INF
                dotLen = arg136_1.vect.XZ().dot( az2d ) / tmpLn / 150.0;

            _tankCollisionAngle = clp_acos(dotLen);
            wallLeft = true;
        }
        else
        {
            float dotLen = 0.0;
            tmpLn = az2d.length();

            if (isnormal(tmpLn))  // Not nullptr, NAN, INF
                dotLen = az2d.dot( arg136_3.vect.XZ() ) / tmpLn / 150.0;

            _tankCollisionAngle = clp_acos(dotLen);
            wallLeft = false;
        }
    }
    else
    {
        float dotLen = 0.0;
        tmpLn = az2d.length();

        if (isnormal(tmpLn))  // Not nullptr, NAN, INF
            dotLen = az2d.dot( _tankCollisionVector.XZ() ) / tmpLn;

        tmpLn = _tankCollisionVector.XZ().length();

        if (isnormal(tmpLn))  // Not nullptr, NAN, INF
            dotLen = dotLen / tmpLn;
        else
            dotLen = 0.0;

        _tankCollisionAngle = C_PI_2 - clp_acos(dotLen) + 0.01;

        if ( az2d.cross( _tankCollisionVector.XZ() ) <= 0.0 )
            wallLeft = false;
        else
            wallLeft = true;
    }

    if ( (_tankCollisionFlag & COLL_WALL_L) && !wallLeft )
    {
        _tankCollisionAngle = C_PI - _tankCollisionAngle;
    }
    else if ( (_tankCollisionFlag & COLL_WALL_R) && wallLeft )
    {
        _tankCollisionAngle = C_PI - _tankCollisionAngle;
    }
    else if ( wallLeft )
    {
        _tankCollisionFlag |= COLL_WALL_L;
    }
    else
    {
        _tankCollisionFlag |= COLL_WALL_R;
    }

    _tankCollisionWay = 100.0;
}

void NC_STACK_ypatank::HandleShapeWorldCollision(const Collision::Contact &contact)
{
    NC_STACK_ypabact::HandleShapeWorldCollision(contact);
    if (!(_status_flg & BACT_STFLAG_LAND) || getBACT_inputting() ||
        _status != BACT_STATUS_NORMAL || !_primTtype || _tankCollisionAngle != 0.0)
        return;
    _status_flg &= ~BACT_STFLAG_MOVE;
    BeginWorldCollisionAvoidance(-contact.normal);
}

void NC_STACK_ypatank::Recoil(bact_arg88 *arg)
{
    if ( !(_status_flg & BACT_STFLAG_LAND) )
    {
        NC_STACK_ypabact::Recoil(arg);

        _fly_dir = _fly_dir * _fly_dir_length - arg->pos1 * 5.0;

        _fly_dir_length = _fly_dir.length();

        if ( _fly_dir_length > 0.001 )
            _fly_dir /= _fly_dir_length;
    }
}

void NC_STACK_ypatank::Renew()
{
    NC_STACK_ypabact::Renew();

    _tankWaitCount = 0;
}

size_t NC_STACK_ypatank::CheckFireAI(bact_arg101 *arg)
{
    vec3d v34 = arg->pos - _position;

    float v37 = v34.length();

    if ( v37 == 0.0 )
        return 0;

    v34 /= v37;

    _tankExpectTgt = true;

    ypaworld_arg136 arg149;

    arg149.stPos = _position;
    arg149.vect = arg->pos - arg149.stPos;
    arg149.flags = 0;

    _world->ypaworld_func149(&arg149);

    if ( arg149.isect )
    {
        if ( arg->unkn == 2 )
        {
            NC_STACK_ypabact *v15;

            if ( _secndTtype == BACT_TGT_TYPE_UNIT )
                v15 = _secndT.pbact;
            else
                v15 = _primT.pbact;

            if ( v15 )
            {
                if ( v15->_bact_type == BACT_TYPES_TANK || v15->_bact_type == BACT_TYPES_CAR || v15->_bact_type == BACT_TYPES_GUN )
                    _tankExpectTgt = false;
            }
        }
        else
        {
            yw_130arg arg130;
            yw_130arg arg130_1;

            arg130.pos_x = arg->pos.x;
            arg130.pos_z = arg->pos.z;

            arg130_1.pos_x = arg149.isectPos.x;
            arg130_1.pos_z = arg149.isectPos.z;

            if ( _world->GetSectorInfo(&arg130) )
            {
                if ( _world->GetSectorInfo(&arg130_1) )
                {
                    if ( arg130.pcell != arg130_1.pcell )
                    {
                        _tankExpectTgt = false;
                    }
                    else
                    {
                        if ( arg130.pcell->SectorType != 1 )
                        {
                            int v17 = (arg130.pos_x + -150.0) / 300.0;
                            int v18 = (arg130.pos_z + 150.0) / 300.0;

                            int v19 = (arg130_1.pos_x + -150.0) / 300.0;
                            int v20 = (arg130_1.pos_z + 150.0) / 300.0;

                            if ( v17 != v19 || v20 != v18 )
                            {
                                _tankExpectTgt = false;
                            }
                        }
                    }
                }
            }
        }
    }

    int v43 = 0;
    int fireWeapon = arg->weapon >= 0 ? arg->weapon : GetCurrentWeaponId();

    World::TWeapProto *v22 = _world->FindWeaponProto(fireWeapon);
    if ( v22 )
    {
        if ( (v22->_weaponFlags & World::TWeapProto::WEAPON_FLAG_PROJECTILE) &&
             !v22->IsKamikaze() )
            v43 = v22->GetFireControlFlags();
        else
            v22 = nullptr;
    }

    if ( !v22 )
    {
        if ( !HasMinigun() )
            return 0;
        v43 = 2;
    }

    // A fire trigger area replaces the downward bomb/vertical-laser test; its own
    // candidates already respect the primary weapon elevation window.
    size_t triggerAreaFire = 0;
    if ( v22 && CheckAIFireTriggerArea(*v22, arg, &triggerAreaFire) )
        return triggerAreaFire;

    // Only the primary Weapon uses this window. Keep the existing MGUN
    // fallback and independent AI minigun firing conditions unchanged.
    if ( v22 && !IsPrimaryWeaponElevationAllowed(v34) )
        return 0;

    if ( !_tankExpectTgt && !(v22 && v22->IsArcGrenade()) )
        return 0;

    if ( v22 && v22->IsArcGrenade() )
    {
        const vec3d launchPos = arg->has_launch_pos
                                    ? arg->launch_pos
                                    : _position + _rotation.Transpose().Transform(_fire_pos);
        vec3d launchDirection;
        if ( !ypabact_TrySolveArcGrenadeDirection(
                 launchPos, arg->pos, *v22, &launchDirection) )
        {
            return 0;
        }
    }

    float v38 = 0.0;

    if ( v34.XZ() != vec2d(0.0, 0.0) )
    {
        float tmpsq = v34.XZ().length();

        if (isnormal(tmpsq))  // Not nullptr, NAN, INF
            v38 = v34.XZ().dot( _rotation.AxisZ().XZ() ) / tmpsq;

        tmpsq = _rotation.AxisZ().XZ().length();

        if (isnormal(tmpsq))  // Not nullptr, NAN, INF
            v38 /= tmpsq;
        else
            v38 = 0.0;
    }
    else
    {
        v38 = 0.0;
    }

    const float maxFireRange = ComputeAIEffectiveFireRange(v22);

    if ( arg->unkn == 2 )
    {
        if ( v43 )
        {
            if ( v37 < maxFireRange && v38 > 0.93 )
            {
                if ( (v22 && v22->IsArcGrenade()) ||
                     (v34.y > -0.85 && v34.y < 0.2) )
                    return 1;
            }
        }
        else if ( v34.y > 0.98 )
        {
            return 1;
        }
    }
    else if ( v22 )
    {
        if ( v43 )
        {
            if ( v37 < maxFireRange && v38 > 0.91 )
            {
                if ( (v22 && v22->IsArcGrenade()) ||
                     (v34.y > -0.4 && v34.y < 0.3) )
                    return 1;
            }
        }
        else if ( v34.y > 0.92 )
        {
            return 1;
        }
    }
    return 0;
}

bool NC_STACK_ypatank::TestTargetSector(const NC_STACK_ypabact * tgt) const
{
    if ( tgt->_cellId.x == _cellId.x || tgt->_cellId.y == _cellId.y )
    {
        if ( fabs(_pSector->height - tgt->_pSector->height) >= 500.0 )
            return 0;
    }
    else
    {
        yw_130arg arg130;
        arg130.pos_x = _position.x;
        arg130.pos_z = tgt->_position.z;

        _world->GetSectorInfo(&arg130);

        cellArea *arg130_Pcell = arg130.pcell;
        arg130.pos_x = tgt->_position.x;
        arg130.pos_z = _position.z;

        _world->GetSectorInfo(&arg130);

        if ( fabs(_pSector->height    - arg130_Pcell->height) >= 500.0 && fabs(arg130.pcell->height -   tgt->_pSector->height) >= 500.0 )
            return 0;
        if ( fabs(_pSector->height    - arg130.pcell->height) >= 500.0 && fabs(arg130_Pcell->height -   tgt->_pSector->height) >= 500.0 )
            return 0;
        if ( fabs(_pSector->height    - arg130_Pcell->height) >= 500.0 && fabs(_pSector->height    - arg130.pcell->height) >= 500.0 )
            return 0;
        if ( fabs(arg130_Pcell->height -   tgt->_pSector->height) >= 500.0 && fabs(arg130.pcell->height -   tgt->_pSector->height) >= 500.0 )
            return 0;
    }
    return 1;
}

void NC_STACK_ypatank::CorrectPositionOnLand()
{
    if (CollisionsDisabled()) return;
    NC_STACK_ypabact::CorrectPositionOnLand();

    if ( _status_flg & BACT_STFLAG_LAND )
    {
        float v6;

        if ( getBACT_viewer() )
            v6 = _viewer_overeof;
        else
            v6 = _overeof;

        ypaworld_arg136 arg136;
        arg136.stPos = _position;
        arg136.vect = vec3d::OY( v6 * 2.0 );
        arg136.flags = 0;

        TraceWorldCollision(&arg136);

        if ( arg136.isect )
            _position.y = arg136.isectPos.y - v6;
        else
            _status_flg &= ~BACT_STFLAG_LAND;
    }
}

vec3d NC_STACK_ypatank::TankTip(vec3d v)
{
    float force = _thraction - _airconst * _fly_dir_length;

    if ( fabs(force) > 3.0 )
    {
        float angle = 0.2 * (force / _force);

        v = mat3x3::AxisAngle(_rotation.AxisX(), -angle).Transform(v);
    }
    return v;
}

// Lowest hull points near the front and rear ends. A centre-only ground ray
// lets long hulls dig their nose into concave slope changes (flat -> climb,
// descent -> flat) while the rate-limited pose is still turning.
bool NC_STACK_ypatank::UpdateGroundSupportProfile()
{
    const bool fromProfile = _collisionShape && !_collisionShape->parts.empty();
    const void *source = fromProfile ? static_cast<const void *>(_collisionShape.get())
                                     : static_cast<const void *>(_vp_normal);
    if ( source == _groundSupportSource )
        return _groundSupportValid;

    _groundSupportSource = source;
    _groundSupportValid = false;
    if ( !source )
        return false;

    std::vector<vec3d> points;
    if ( fromProfile )
    {
        for (const Collision::Part &part : _collisionShape->parts)
            points.insert(points.end(), part.vertices.begin(), part.vertices.end());
    }
    else
    {
        std::vector<yw_AttachedFXTriangle> triangles;
        mat3x3 transform = yw_BuildVPRotationMatrix(_vp_rotation);
        transform *= mat3x3::Scale(yw_SafeVPScale(_vp_scale));
        yw_CollectAttachedFXTriangles(_vp_normal, transform, vec3d(0.0, 0.0, 0.0), &triangles);
        for (const yw_AttachedFXTriangle &triangle : triangles)
            points.insert(points.end(), triangle.begin(), triangle.end());
    }
    if ( points.empty() )
        return false;

    float top = points[0].y, bottom = points[0].y;
    for (const vec3d &p : points)
    {
        top = std::min(top, (float)p.y);
        bottom = std::max(bottom, (float)p.y);
    }

    // Lower half only (y points down): barrels, antennas and turret
    // overhangs never touch the ground.
    const float middle = (top + bottom) * 0.5f;
    float front = -1e30f, rear = 1e30f;
    for (const vec3d &p : points)
    {
        if ( p.y < middle )
            continue;
        front = std::max(front, (float)p.z);
        rear = std::min(rear, (float)p.z);
    }

    const float length = front - rear;
    if ( !std::isfinite(length) || length <= 1.0f )
        return false;

    // Lowest point of each end within its last 12% of length.
    const float band = length * 0.12f;
    float frontLow = middle, rearLow = middle;
    for (const vec3d &p : points)
    {
        if ( p.y < middle )
            continue;
        if ( p.z >= front - band )
            frontLow = std::max(frontLow, (float)p.y);
        if ( p.z <= rear + band )
            rearLow = std::max(rearLow, (float)p.y);
    }

    _groundSupportFrontZ = front;
    _groundSupportRearZ = rear;
    _groundSupportFrontRise = bottom - frontLow;
    _groundSupportRearRise = bottom - rearLow;
    _groundSupportValid = true;
    return true;
}

// Ground under both hull ends. The hull bottom lies on the overeof line, so an
// end sits `rise` above it; only walkable ground counts, walls stay with the
// vanilla collision code. The search starts at most half a hull above the end,
// so a nearby roof can never lift the tank.
bool NC_STACK_ypatank::ProbeGroundSupport(float overeof, GroundSupportProbe *front, GroundSupportProbe *rear)
{
    *front = GroundSupportProbe();
    *rear = GroundSupportProbe();

    if ( !UpdateGroundSupportProfile() )
        return false;

    const float up = std::max(overeof, 0.5f * (_groundSupportFrontZ - _groundSupportRearZ));
    const float down = up + overeof + 100.0f;

    auto probe = [&](float z, float rise, GroundSupportProbe *out)
    {
        const vec3d end = _position + _rotation.AxisY() * (overeof - rise) + _rotation.AxisZ() * z;

        ypaworld_arg136 arg;
        arg.stPos = end - vec3d::OY(up);
        arg.vect = vec3d::OY(up + down);
        arg.flags = 0;

        TraceWorldCollision(&arg);

        if ( !arg.isect || !arg.skel )
            return;

        const vec3d normal = arg.skel->polygons[ arg.polyID ].Normal();
        if ( normal.y < 0.6 )
            return;

        out->hit = true;
        out->point = arg.isectPos;
        out->normal = normal;
    };

    probe(_groundSupportFrontZ, _groundSupportFrontRise, front);
    probe(_groundSupportRearZ, _groundSupportRearRise, rear);
    return front->hit || rear->hit;
}

// Raise needed so that neither hull end is under the ground plane it was
// probed on. Zero on flat ground and on any single plane.
float NC_STACK_ypatank::GroundSupportLift(float overeof, const GroundSupportProbe &front, const GroundSupportProbe &rear) const
{
    float lift = 0.0f;

    auto check = [&](const GroundSupportProbe &probe, float z, float rise)
    {
        if ( !probe.hit || probe.normal.y < 0.6 )
            return;

        const vec3d end = _position + _rotation.AxisY() * (overeof - rise) + _rotation.AxisZ() * z;
        const float groundY = probe.point.y -
                              (probe.normal.x * (end.x - probe.point.x) +
                               probe.normal.z * (end.z - probe.point.z)) / probe.normal.y;

        if ( std::isfinite(groundY) )
            lift = std::max(lift, (float)end.y - groundY);
    };

    check(front, _groundSupportFrontZ, _groundSupportFrontRise);
    check(rear, _groundSupportRearZ, _groundSupportRearRise);

    // Never more than the centre ground ray can still find next frame.
    const float limit = std::min(std::max(overeof, 0.5f * (_groundSupportFrontZ - _groundSupportRearZ)),
                                 overeof + 50.0f);
    return std::min(lift, limit);
}

// Pitch the hull along the chord between the ground under both ends, keeping
// the roll of the centre polygon: the tank starts to tilt when its nose meets a
// slope instead of when its centre does. Same normal on any single plane.
vec3d NC_STACK_ypatank::GroundSupportNormal(const vec3d &normal, const GroundSupportProbe &front, const GroundSupportProbe &rear) const
{
    if ( !front.hit || !rear.hit )
        return normal;

    vec3d chord = front.point - rear.point;
    const float chordLength = chord.length();
    if ( !(chordLength > 1.0f) )
        return normal;
    chord /= chordLength;

    vec3d support = normal - chord * normal.dot(chord);
    const float supportLength = support.length();
    if ( !(supportLength > 0.0001f) )
        return normal;
    support /= supportLength;

    if ( support.y < 0.6 )
        return normal;

    return support;
}

int NC_STACK_ypatank::AlignVehicleAI(float dtime, vec3d *pNormal)
{
    float v5;

    if ( getBACT_viewer() )
        v5 = _viewer_overeof;
    else
        v5 = _overeof;

    ypaworld_arg136 arg136;
    arg136.stPos = _rotation.AxisY() * v5 + _position - vec3d::OY(50.0);
    arg136.vect = vec3d::OY( _overeof + 110.0 );
    arg136.flags = 0;

    TraceWorldCollision(&arg136);

    if ( !arg136.isect )
        return ALIGN_NONE;

    vec3d normal = arg136.skel->polygons[ arg136.polyID ].Normal();

    if ( normal.y < 0.6 )
    {
        if (pNormal)
            *pNormal = normal;
        return ALIGN_NORMAL;
    }

    bool fixedTickGroundPose = ypatank_UseFixedTickGroundPose();

    GroundSupportProbe supportFront, supportRear;
    ProbeGroundSupport(v5, &supportFront, &supportRear);
    normal = GroundSupportNormal(normal, supportFront, supportRear);

    if ( !fixedTickGroundPose && (_tankFlags & FLAG_TANK_TIP) )
        normal = TankTip(normal);

    vec3d vaxis = _rotation.AxisY() * normal;

    float v46 = vaxis.length();

    if ( v46 > 0.0 )
    {
        float v57 = clp_acos( normal.dot( _rotation.AxisY() ) );

        float poseRotMult = fixedTickGroundPose ? ypatank_FixedTickGroundPoseRotMult() : 2.0f;
        float v47 = _maxrot * poseRotMult * dtime;

        if ( v57 > v47 )
            v57 = v47;

        if ( !fixedTickGroundPose )
        {
            if ( fabs(v57) < 0.01 )
                v57 = 0.0;
        }

        vaxis /= v46;

        _rotation *= mat3x3::AxisAngle(vaxis, v57);
    }

    _position = arg136.isectPos - _rotation.AxisY() * v5;
    _position.y -= GroundSupportLift(v5, supportFront, supportRear);

    return ALIGN_DONE;
}

int NC_STACK_ypatank::AlignVehicleUser(float dtime, const vec3d &oldDir)
{
    float v152 = 1.73;
    float v155 = 1.7;
    int v149 = 0;
    int v151 = 0;
    int v148 = 0;

    // The legacy three-probe support triangle changes shape when the signed
    // tank speed changes from forward to reverse. Its centroid is not the
    // vehicle centre, so averaging the three hit heights produces two
    // different vertical positions on the same planar slope. The custom
    // player coast brake makes that sign transition happen from a true stop,
    // exposing the difference as a visible one-frame "step". Keep vanilla
    // placement when the feature is disabled; with brake-time enabled, derive
    // the support height at the tank centre from the same three-hit plane.
    const bool useCenteredBrakeTimeGroundHeight = ypatank_PlayerTankBrakeTimeMs() > 0;
    bool haveCenteredGroundHeight = false;
    float centeredGroundHeight = 0.0f;

    bool isViewer = getBACT_viewer();

    int v143 = getBACT_inputting();

    float v5;
    if ( isViewer )
        v5 = _viewer_overeof;
    else
        v5 = _overeof;

    vec3d v133;
    vec3d v123;
    vec3d v122;
    float v156;

    if ( _fly_dir_length < 0.0 )
    {
        v123 = _position + (-_rotation.AxisZ() - _rotation.AxisX()) * _viewer_radius * 0.7071;

        v133 = _position + (_rotation.AxisX() - _rotation.AxisZ()) * _viewer_radius * 0.7071;

        v122 = _position + _rotation.AxisZ() * _viewer_radius;

        v156 = -1.0;
    }
    else
    {
        v123 = _position + (_rotation.AxisZ() - _rotation.AxisX()) * _viewer_radius * 0.7071;

        v133 = _position + (_rotation.AxisZ() + _rotation.AxisX()) * _viewer_radius * 0.7071;

        v122 = _position - _rotation.AxisZ() * _viewer_radius;

        v156 = 1.0;
    }

    v122.y += _viewer_overeof;
    v123.y += _viewer_overeof;
    v133.y += _viewer_overeof;

    ypaworld_arg136 arg136;
    ypaworld_arg136 arg136_1;
    ypaworld_arg136 arg136_2;

    arg136.stPos = _position - vec3d::OY(v152 * _viewer_radius);
    arg136_1.stPos = _position - vec3d::OY(v152 * _viewer_radius);
    arg136_2.stPos = _position - vec3d::OY(v152 * _viewer_radius);

    arg136.vect = (v123 - arg136.stPos) * v155;

    arg136_1.vect = (v133 - arg136_1.stPos) * v155;

    arg136_2.vect = (v122 - arg136_2.stPos) * v155;

    if ( isViewer )
    {
        arg136.flags = 0;
        arg136_1.flags = 0;
        arg136_2.flags = 0;
    }
    else
    {
        arg136.flags = 1;
        arg136_1.flags = 1;
        arg136_2.flags = 1;
    }

    TraceWorldCollision(&arg136);

    if ( arg136.isect )
    {
        vec3d v48 = arg136.skel->polygons[ arg136.polyID ].Normal();

        if ( fabs(v48.y) < 0.6 )
        {
            float v164 = v48.dot(_rotation.AxisZ()) * v156;

            if ( v164 <= 0.0 )
            {
                _thraction = 0;
            }
            else
            {

                if ( _fly_dir_length > 2.333333333333334 )
                {
                    bool playCrashlandSound = ypatank_ShouldPlayCrashlandSound(this, _fly_dir_length, 2.333333333333334f);
                    if ( playCrashlandSound )
                        ypatank_StartSoundOnce(this, 5);

                    if ( v143 )
                    {
                        yw_arg180 arg180;
                        arg180.field_4 = 1.0;
                        arg180.field_8 = arg136.isectPos.x;
                        arg180.field_C = arg136.isectPos.z;
                        arg180.effects_type = 5;

                        _world->ypaworld_func180(&arg180);
                    }
                }

                if ( v164 >= 0.82 )
                {
                    _thraction = 0;
                    _fly_dir_length = 0;
                    _position = _old_pos;
                    return 2;
                }

                _position.x = _old_pos.x - v48.x * 10.0;
                _position.z = _old_pos.z - v48.z * 10.0;
            }
            return 2;
        }
    }
    else
    {
        if ( !v143 )
            return 2;

        arg136.isectPos = _position + arg136.vect - vec3d::OY(v152 * _viewer_radius);

        v149 = 1;
    }

    TraceWorldCollision(&arg136_1);

    if ( arg136_1.isect )
    {
        vec3d v54 = arg136_1.skel->polygons[ arg136_1.polyID ].Normal();

        if ( fabs(v54.y) < 0.6 )
        {
            float v172 = v54.dot(_rotation.AxisZ()) * v156;

            if ( v172 <= 0.0 )
            {
                _thraction = 0;
            }
            else
            {
                if ( _fly_dir_length > 2.333333333333334 )
                {
                    bool playCrashlandSound = ypatank_ShouldPlayCrashlandSound(this, _fly_dir_length, 2.333333333333334f);
                    if ( playCrashlandSound )
                        ypatank_StartSoundOnce(this, 5);

                    if ( v143 )
                    {
                        yw_arg180 arg180_3;
                        arg180_3.field_8 = arg136_1.isectPos.x;
                        arg180_3.field_C = arg136_1.isectPos.z;
                        arg180_3.effects_type = 5;
                        arg180_3.field_4 = 1.0;

                        _world->ypaworld_func180(&arg180_3);
                    }
                }
                if ( v172 >= 0.82 )
                {
                    _thraction = 0;
                    _fly_dir_length = 0;
                    _position = _old_pos;

                    return 1;
                }

                _position.x = _old_pos.x - v54.x * 10.0;
                _position.z = _old_pos.z - v54.z * 10.0;
            }
            return 1;
        }
    }
    else
    {
        if ( !v143 )
            return 1;

        arg136_1.isectPos = _position + arg136_1.vect - vec3d::OY(v152 * _viewer_radius);
        v151 = 1;
    }

    TraceWorldCollision(&arg136_2);

    if ( arg136_2.isect )
    {
        if ( fabs(arg136_2.skel->polygons[arg136_2.polyID].B) < 0.6 )
        {
            _thraction = 0;

            if ( _fly_dir_length < -2.333333333333334 )
            {
                bool playCrashlandSound = ypatank_ShouldPlayCrashlandSound(this, _fly_dir_length, 2.333333333333334f);
                if ( playCrashlandSound )
                    ypatank_StartSoundOnce(this, 5);

                if ( v143 )
                {
                    yw_arg180 arg180_1;
                    arg180_1.field_4 = 1.0;
                    arg180_1.field_8 = arg136_2.isectPos.x;
                    arg180_1.field_C = arg136_2.isectPos.z;
                    arg180_1.effects_type = 5;

                    _world->ypaworld_func180(&arg180_1);
                }
            }

            _position += _fly_dir * (_fly_dir_length * dtime * 6.0);

            return 3;
        }
    }
    else
    {
        arg136_2.isectPos = _position + arg136_2.vect - vec3d::OY(v152 * _viewer_radius);

        v148 = 1;
    }

    if ( isViewer )
    {
        if ( v156 > 0.0 )
        {
            ypaworld_arg136 arg136_3;
            arg136_3.stPos = _position;
            arg136_3.vect = _rotation.AxisZ() * _viewer_radius;
            arg136_3.flags = 0;

            TraceWorldCollision(&arg136_3);

            if ( arg136_3.isect )
            {
                if ( arg136_3.skel->polygons[ arg136_3.polyID ].B < 0.6 )
                {
                    if ( _fly_dir_length > 2.333333333333334 )
                    {
                        bool playCrashlandSound = ypatank_ShouldPlayCrashlandSound(this, _fly_dir_length, 2.333333333333334f);
                        if ( playCrashlandSound )
                            ypatank_StartSoundOnce(this, 5);

                        if ( v143 )
                        {
                            yw_arg180 arg180_2;
                            arg180_2.effects_type = 5;
                            arg180_2.field_4 = 1.0;
                            arg180_2.field_8 = arg136_3.isectPos.x;
                            arg180_2.field_C = arg136_3.isectPos.z;

                            _world->ypaworld_func180(&arg180_2);
                        }
                    }

                    _thraction = 0;
                    _fly_dir_length = 0;
                    _position = _old_pos;
                }
            }
        }
    }

    if ( arg136_1.isect && arg136.isect && arg136_2.isect )
    {

        vec3d v124 = arg136_1.isectPos - arg136_2.isectPos;
        vec3d v127 = arg136.isectPos - arg136_2.isectPos;
        vec3d v170 = v127 * v124;

        float v171 = v170.length() * v156;

        if ( fabs(v171) <= 0.0001 )
            v170 = vec3d::OY(1.0);
        else
            v170 /= v171;

        if ( v170.y < -0.1 )
            v170 = -v170;

        if ( useCenteredBrakeTimeGroundHeight && fabs(v170.y) > 0.0001f )
        {
            // Solve the support plane at the tank centre X/Z instead of at
            // the direction-dependent probe triangle centroid. Forward and
            // reverse probe layouts then yield the same Y on a planar slope.
            centeredGroundHeight = arg136_2.isectPos.y -
                                   (v170.x * (_position.x - arg136_2.isectPos.x) +
                                    v170.z * (_position.z - arg136_2.isectPos.z)) / v170.y;
            haveCenteredGroundHeight = std::isfinite(centeredGroundHeight);
        }

        bool fixedTickGroundPose = ypatank_UseFixedTickGroundPose();

        if ( !fixedTickGroundPose && (_tankFlags & FLAG_TANK_TIP) )
            v170 = TankTip(v170);

        float v74 = fabs(_fly_dir_length);

        vec3d vaxis = _rotation.AxisY() * v170;;

        float v163;
        if ( v74 >= 5.0 )
            v163 = 0.007;
        else
            v163 = 0.01;

        float v147 = vaxis.length();
        if ( v147 > 0.0 )
        {
            vaxis /= v147;

            float v166 = clp_acos( v170.dot( _rotation.AxisY() ) );

            float poseRotMult = fixedTickGroundPose ? ypatank_FixedTickGroundPoseRotMult() : 2.0f;
            float maxPoseStep = _maxrot * poseRotMult * dtime;
            if ( v166 > maxPoseStep )
                v166 = maxPoseStep;

            if ( fixedTickGroundPose || fabs(v166) > v163 )
                _rotation *= mat3x3::AxisAngle(vaxis, v166);
        }
    }

    if ( arg136.isect || arg136_1.isect || arg136_2.isect )
    {
        if ( v149 || v151 || v148 )
        {
            float v92 = _viewer_overeof * v155 * 0.8;

            ypaworld_arg136 arg136_4;
            arg136_4.stPos = _position - vec3d::OY(v92);
            arg136_4.vect = vec3d::OY( v92 * 2.0 );

            arg136_4.flags = isViewer == 0;

            TraceWorldCollision(&arg136_4);

            if ( !arg136_4.isect || (arg136_4.isect && arg136_4.skel->polygons[ arg136_4.polyID ].B < 0.6) )
            {
                vec3d tmp(0.0, 0.0, 0.0);

                _status_flg &= ~BACT_STFLAG_LAND;

                if ( v149 )
                    tmp = _rotation.AxisZ() * v156 - _rotation.AxisX();

                if ( v151 )
                    tmp += _rotation.AxisZ() * v156 + _rotation.AxisX();

                if ( v148 )
                    tmp -= _rotation.AxisZ() * v156;

                _position += tmp * (dtime * 400.0);
                return 0;
            }
            _position.y = arg136_4.isectPos.y - v5;
        }
        else
        {
            if ( haveCenteredGroundHeight )
                _position.y = centeredGroundHeight - v5;
            else
                _position.y = (arg136.isectPos.y + arg136_1.isectPos.y + arg136_2.isectPos.y) * 0.33333334 - v5;
        }

        // The three probes sit inside vwr_radius: a longer hull still needs
        // its ends kept above the ground.
        GroundSupportProbe supportFront, supportRear;
        if ( ProbeGroundSupport(v5, &supportFront, &supportRear) )
            _position.y -= GroundSupportLift(v5, supportFront, supportRear);
    }
    else
    {
        _status_flg &= ~BACT_STFLAG_LAND;
    }
    return 0;
}

void NC_STACK_ypatank::setTANK_tip(int tip)
{
    if ( tip )
        _tankFlags |= FLAG_TANK_TIP;
    else
        _tankFlags &= ~FLAG_TANK_TIP;
}

int NC_STACK_ypatank::getTANK_tip()
{
    if (_tankFlags & FLAG_TANK_TIP)
        return 1;
    return 0;
}
