// Tank movement, unit contacts, collisions with units and world collision avoidance.
#include <cinttypes>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include <cmath>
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

    const double verticalDelta = (_status_flg & BACT_STFLAG_LAND) ? 0.0 : -v27.y;
    vec3d v24 = _position + vec3d(v27.x, verticalDelta, v27.z);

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
        (!_primTtype && !_secndTtype) || _groundUnstuckPhase != GROUND_UNSTUCK_NONE) return;
    vec2d toward = (-normal).XZ(), forward = _rotation.AxisZ().XZ();
    if (toward.normalise() < 1e-6 || forward.normalise() < 1e-6) return;
    const bool reverse = fabs(_fly_dir_length) >= 0.1 ? _fly_dir_length < 0 : _thraction < 0;
    const double approach = toward.dot(reverse ? -forward : forward);
    if (approach < 0.82) return;
    // Waiting only makes sense behind a vehicle that is driving away.
    const bool mustPass = _rotation.AxisZ().dot(other->_rotation.AxisZ()) < 0 ||
                          other->_status == BACT_STATUS_IDLE || other->_waitCol_time > 0 ||
                          fabs(other->_fly_dir_length) < 0.1;
    bool right = toward.cross(forward) > 0;
    float angle = clp_acos(approach);
    if (!reverse && other->_status == BACT_STATUS_IDLE && other->_owner == _owner &&
        !_secndTtype && _primTtype == BACT_TGT_TYPE_CELL && _primT.pcell &&
        _primT.pcell->owner == _owner && ypabact_IsNewAiEnabled())
    {
        // Keep passing around the goal in the same direction. Choosing a
        // new side from each hull normal can bounce a convoy between flanks.
        const double distance = (_primTpos - _position).XZ().length();
        const bool passRight = (_gid & 1) != 0;
        if (distance < World::CVSectorHalfLength && approach > .95 && passRight != right)
        {
            right = !right;
            angle = -angle;
        }
    }
    BeginUnitCollisionAvoidance(angle, right, mustPass);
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
                        v89 = v12->GetBodyOrigin();
                        v19 = v12->_radius;
                    }
                    else
                    {
                        World::TRoboColl &v15 = v96->roboColls[j];

                        v89 = v12->GetBodyOrigin() + v12->GetBodyRotation().Transpose().Transform(v15.coll_pos);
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
        v187 = normal * arg136_2.skel->GroundNormal(arg136_2.polyID);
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

    bool v86 = arg136_1.isect && arg136_1.skel->GroundNormal(arg136_1.polyID).y < 0.6;
    bool v87 = arg136_3.isect && arg136_3.skel->GroundNormal(arg136_3.polyID).y < 0.6;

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

    if ( _tankCollisionWay > 0.0 && (_tankCollisionFlag & COLL_WALL_L) && !wallLeft )
    {
        _tankCollisionAngle = C_PI - _tankCollisionAngle;
    }
    else if ( _tankCollisionWay > 0.0 && (_tankCollisionFlag & COLL_WALL_R) && wallLeft )
    {
        _tankCollisionAngle = C_PI - _tankCollisionAngle;
    }
    else
    {
        _tankCollisionFlag &= ~(COLL_WALL_L | COLL_WALL_R);
        if ( wallLeft )
            _tankCollisionFlag |= COLL_WALL_L;
        else
            _tankCollisionFlag |= COLL_WALL_R;
    }

    _tankCollisionWay = 100.0;
}

void NC_STACK_ypatank::HandleShapeWorldCollision(const Collision::Contact &contact)
{
    NC_STACK_ypabact::HandleShapeWorldCollision(contact);
    if (!(_status_flg & BACT_STFLAG_LAND) || getBACT_inputting() ||
        _status != BACT_STATUS_NORMAL || !_primTtype || _tankCollisionAngle != 0.0 ||
        _groundUnstuckPhase != GROUND_UNSTUCK_NONE)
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

    _groundHullAligned = false;
    _settlingOffEdge = false;
    _landingSpeed = _landingTravel = _landingVelocity = 0.0f;
    _tankWaitCount = 0;
    ResetGroundUnstuck();
}
