// AI combat: fighting units and sectors, fire checks, unsticking and fight motivation.
#include <algorithm>
#include <queue>
#include "game/ypabact_internal.h"
#include "game/ypabact_ai_parts.h"

void NC_STACK_ypabact::FightWithBact(bact_arg75 *arg)
{
    constexpr float CurSectrLen = 1.1 * World::CVSectorLength;

    arg->pos = arg->target.pbact->_position;

    vec3d v40 = arg->target.pbact->_position - _position;
    float v45 = v40.normalise();

    bact_arg110 arg110;

    vec3d *foePos;
    bool isSecTarget = false;
    bool isPrimTarget = 0;

    if ( _secndT.pbact == arg->target.pbact )
    {
        foePos = &_secndT.pbact->_position;
        arg110.priority = 1;
        isSecTarget = true;
    }
    else
    {
        foePos = &_primT.pbact->_position;
        arg110.priority = 0;
        isPrimTarget = true;
    }

    NC_STACK_ypabact *a4 = _world->getYW_userHostStation();

    if ( _clock - _assess_time > 500 || _clock < 500 )
    {
        _assess_time = _clock;

        arg110.tgType = BACT_TGT_TYPE_UNIT;
        _atk_ret = TargetAssess(&arg110);
    }

    if ( _atk_ret == TA_FIGHT )
    {
        float foeDistance = ( foePos->XZ() - _position.XZ() ).length();
        bool kamikazeArmed = ypabact_IsKamikazeArmed(this);

        // Connected laser: the fly-away retreat would turn the nose and break
        // the beam, so it waits until the unit is really on top of the target.
        // ATTACK keeps tanks standing still while they burn.
        const bool laserHold =
            !(_status_flg & BACT_STFLAG_APPROACH) &&
            ypabact_IsAILaserHoldingUnit(this, arg->target.pbact) &&
            foeDistance >= GetCollisionBroadRadius() + arg->target.pbact->GetCollisionBroadRadius();

        if ( kamikazeArmed )
        {
            _status_flg &= ~BACT_STFLAG_APPROACH;
            _status_flg |= BACT_STFLAG_ATTACK;
            _target_vec = *foePos - _position;
        }
        else if ( laserHold )
        {
            _status_flg |= BACT_STFLAG_ATTACK;
        }
        else if ( _unifiedAICombatDistance )
        {
            const bool atMovementBoundary =
                _position.x < CurSectrLen || _position.z > -CurSectrLen ||
                _position.x > _wrldSize.x - CurSectrLen ||
                _position.z < _wrldSize.y + CurSectrLen;

            if ( atMovementBoundary )
            {
                // Preserve the existing world-bound escape: do not repeatedly
                // re-enter APPROACH while there is no room to increase range.
                _status_flg &= ~BACT_STFLAG_APPROACH;
                if ( foeDistance >= _ai_retreat_start_range &&
                     foeDistance <= _ai_attack_range )
                    _status_flg |= BACT_STFLAG_ATTACK;
                else
                    _status_flg &= ~BACT_STFLAG_ATTACK;
            }
            else
            {
                bool startedRetreat = false;
                ApplyUnifiedAICombatDistance(foeDistance, &startedRetreat);
                if ( startedRetreat )
                {
                    _target_vec.x = -_fly_dir.x;
                    _target_vec.z = -_fly_dir.z;
                }
            }
        }
        else if ( _status_flg & BACT_STFLAG_APPROACH )
        {
            _status_flg &= ~BACT_STFLAG_ATTACK;

            if ( (_position.x < CurSectrLen || _position.z > -CurSectrLen || _position.x > _wrldSize.x - CurSectrLen || _position.z < _wrldSize.y + CurSectrLen) || _adist_bact < foeDistance )
            {
                _status_flg &= ~BACT_STFLAG_APPROACH;
            }
            else
            {
                _AI_time2 = _clock;
                _AI_time1 = _clock;
            }
        }
        else
        {
            if ( _sdist_bact <= foeDistance )
            {
                if ( _adist_sector <= foeDistance )
                    _status_flg &= ~BACT_STFLAG_ATTACK;
                else
                    _status_flg |= BACT_STFLAG_ATTACK;
            }
            else
            {
                _status_flg &= ~BACT_STFLAG_ATTACK;

                {
                    _target_vec.x = -_fly_dir.x;
                    _target_vec.z = -_fly_dir.z;
                }

                _AI_time2 = _clock;
                _AI_time1 = _clock;
                _status_flg |= BACT_STFLAG_APPROACH;
            }
        }
    }
    else
    {
        _status_flg &= ~(BACT_STFLAG_APPROACH | BACT_STFLAG_ATTACK);
    }

    switch( _atk_ret )
    {
        case TA_CANCEL:
        {
            if ( isPrimTarget )
            {
                _status_flg &= ~BACT_STFLAG_FIGHT_P;

                setTarget_msg arg67;
                arg67.priority = 0;
                arg67.tgt_type = BACT_TGT_TYPE_CELL;
                arg67.tgt_pos = _primTpos;

                SetTarget(&arg67);
            }

            if ( isSecTarget )
            {
                _status_flg &= ~BACT_STFLAG_FIGHT_S;

                setTarget_msg arg67;
                arg67.priority = 1;
                arg67.tgt_type = BACT_TGT_TYPE_NONE;

                SetTarget(&arg67);
            }

            _status_flg &= ~BACT_STFLAG_APPROACH;

            if ( _status_flg & BACT_STFLAG_FIRE )
            {
                setState_msg arg78;
                arg78.setFlags = 0;
                arg78.newStatus = BACT_STATUS_NOPE;
                arg78.unsetFlags = BACT_STFLAG_FIRE;

                SetState(&arg78);
            }
        }
        break;

        case TA_MOVE:
        {
            if ( _status_flg & BACT_STFLAG_FIRE )
            {
                setState_msg arg78;
                arg78.setFlags = 0;
                arg78.newStatus = BACT_STATUS_NOPE;
                arg78.unsetFlags = BACT_STFLAG_FIRE;

                SetState(&arg78);
            }
        }
        break;

        case TA_FIGHT:
        {
            bact_arg101 arg101;
            arg101.pos = arg->target.pbact->_position;
            arg101.unkn = 2;
            arg101.radius = arg->target.pbact->GetCollisionBroadRadius();
            arg101.target = arg->target.pbact;
            int aiWeaponSourceSlot = -1;
            arg101.weapon = ypabact_SelectAIPrimaryWeaponSlotWithLaserHold(
                this, arg->target.pbact, &aiWeaponSourceSlot);

            vec3d aiStartPoint;
            aiStartPoint.x = (arg->g_time & 1) ? _fire_pos.x : -_fire_pos.x;
            aiStartPoint.y = _fire_pos.y;
            aiStartPoint.z = _fire_pos.z;
            arg101.launch_pos =
                _position + _rotation.Transpose().Transform(aiStartPoint);
            arg101.has_launch_pos = true;

            const bool keepContinuousLaser =
                ypabact_ShouldPersistAILaserFire(this, arg101.weapon, &arg101, arg->target.pbact);

            if ( CheckFireAI(&arg101) || keepContinuousLaser )
            {
                if ( isSecTarget )
                    _status_flg |= BACT_STFLAG_FIGHT_S;
                else
                    _status_flg |= BACT_STFLAG_FIGHT_P;

                bact_arg79 arg79;
                // CheckFireAI already approved this target. Under game.new_ai, fire along
                // the actual target vector; using only the vehicle nose caused a
                // small angular error to become a guaranteed long-range miss.
                arg79.direction = ypabact_IsNewAiEnabled() ? v40 : _rotation.AxisZ();
                arg79.tgType = BACT_TGT_TYPE_UNIT;
                arg79.target.pbact = arg->target.pbact;
                arg79.tgt_pos = arg->pos;
                arg79.weapon = _weapon;
                arg79.weapon_source_slot = aiWeaponSourceSlot;
                arg79.g_time = _clock;

                arg79.start_point = aiStartPoint;
                arg79.flags = BACT_ARG79_FLAG_AI_BALLISTIC_AIM;
                ypabact_AimAtFireTriggerAreaTarget(arg101, &arg79);

                LaunchMissile(&arg79);
            }
            else
            {
                if ( ypabact_IsKamikazeArmed(this) )
                    _status_flg |= BACT_STFLAG_ATTACK;
                else
                    _status_flg &= ~BACT_STFLAG_ATTACK;
            }

            bool minigunHasLineOfSight = false;
            if ( v45 < ypabact_GetMinigunRange() && HasMinigun() &&
                 v40.dot(_rotation.AxisZ()) > ypabact_GetMinigunAiFireAlignment() )
            {
                if ( ypabact_IsNewAiEnabled() )
                {
                    ypaworld_arg136 sight;
                    sight.stPos = _position;
                    sight.vect = arg->target.pbact->_position - _position;
                    sight.flags = 0;
                    // The short world trace only samples the start/end collision
                    // cells and can miss an intermediate building on a long MGUN
                    // line. Use the existing full stepped trace so AI fire is
                    // gated by every terrain/building cell between shooter and
                    // target.
                    _world->ypaworld_func149(&sight);
                    minigunHasLineOfSight = !sight.isect;
                }
                else
                {
                    minigunHasLineOfSight = true;
                }
            }

            if ( minigunHasLineOfSight )
            {
                if ( isSecTarget )
                    _status_flg |= BACT_STFLAG_FIGHT_S;
                else
                    _status_flg |= BACT_STFLAG_FIGHT_P;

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
                arg105.field_10 = _clock;
                arg105.field_0 = v40;

                FireMinigun(&arg105);
            }
            else if ( !UsesVehicleMinigunTiming() && (_status_flg & BACT_STFLAG_FIRE) )
            {
                setState_msg arg78;
                arg78.setFlags = 0;
                arg78.newStatus = BACT_STATUS_NOPE;
                arg78.unsetFlags = BACT_STFLAG_FIRE;

                SetState(&arg78);
            }
        }
        break;

        case TA_IGNORE:
        {
            _status_flg &= ~BACT_STFLAG_APPROACH;

            if ( _status_flg & BACT_STFLAG_FIRE )
            {
                setState_msg arg78;
                arg78.setFlags = 0;
                arg78.newStatus = BACT_STATUS_NOPE;
                arg78.unsetFlags = BACT_STFLAG_FIRE;

                SetState(&arg78);
            }

            if ( _secndT.pbact == arg->target.pbact )
            {
                _status_flg &= ~BACT_STFLAG_FIGHT_S;

                setTarget_msg arg67;
                arg67.tgt_type = BACT_TGT_TYPE_NONE;
                arg67.priority = 1;

                SetTarget(&arg67);

                isSecTarget = 0;
            }
            else
            {
                _status_flg &= ~BACT_STFLAG_FIGHT_P;

                if ( (IsParentMyRobo() && _host_station == a4) && _status != BACT_STATUS_IDLE && !(_status_flg & BACT_STFLAG_ESCAPE) )
                {
                    robo_arg134 arg134;
                    arg134.unit = this;
                    arg134.field_4 = 1;
                    arg134.field_10 = 0;
                    arg134.field_C = 0;
                    arg134.field_8 = 0;
                    arg134.field_14 = 32;

                    _host_station->placeMessage(&arg134);
                }

                setState_msg arg78;
                arg78.unsetFlags = 0;
                arg78.setFlags = 0;
                arg78.newStatus = BACT_STATUS_NORMAL;

                SetState(&arg78);

                _status = BACT_STATUS_IDLE;
            }
        }
        break;

        default:
        break;
    }
}

void NC_STACK_ypabact::FightWithSect(bact_arg75 *arg)
{
    constexpr float CurSectrLen = 1.1 * World::CVSectorLength;

    int v64 = 0;
    int v68 = 0;

    vec3d *cellPos;

    bact_arg110 arg110;

    if ( _secndT.pcell == arg->target.pcell )
    {
        cellPos = &_sencdTpos;
        v64 = 1;

        arg110.priority = 1;
    }
    else
    {
        cellPos = &_primTpos;
        v68 = 1;

        arg110.priority = 0;
    }

    NC_STACK_ypabact *a4 = _world->getYW_userHostStation();

    int v65 = IsParentMyRobo() && _host_station == a4;

    float v62 = (_position.XZ() - cellPos->XZ()).length();

    if ( _clock - _assess_time > 500 || _clock < 500 )
    {
        _assess_time = _clock;

        arg110.tgType = BACT_TGT_TYPE_CELL;
        _atk_ret = TargetAssess(&arg110);
    }

    const bool kamikazeArmed = ypabact_IsKamikazeArmed(this);

    if ( _atk_ret == TA_FIGHT )
    {
        float cellDistance = (cellPos->XZ() - _position.XZ()).length();

        // A Kamikaze assigned to a neutral/enemy sector must close all the way
        // to its fuse point instead of using the vanilla sector standoff orbit.
        // This mirrors the already-authoritative unit-target Kamikaze path.
        if ( kamikazeArmed )
        {
            _status_flg &= ~BACT_STFLAG_APPROACH;
            _status_flg |= BACT_STFLAG_ATTACK;
        }
        else if ( _unifiedAICombatDistance )
        {
            const bool atMovementBoundary =
                _position.x < CurSectrLen || _position.z > -CurSectrLen ||
                _position.x > _wrldSize.x - CurSectrLen ||
                _position.z < _wrldSize.y + CurSectrLen;

            if ( atMovementBoundary )
            {
                _status_flg &= ~BACT_STFLAG_APPROACH;
                if ( cellDistance >= _ai_retreat_start_range &&
                     cellDistance <= _ai_attack_range )
                    _status_flg |= BACT_STFLAG_ATTACK;
                else
                    _status_flg &= ~BACT_STFLAG_ATTACK;
            }
            else
            {
                bool startedRetreat = false;
                ApplyUnifiedAICombatDistance(cellDistance, &startedRetreat);
                if ( startedRetreat )
                    _target_vec = -_fly_dir;
            }
        }
        else if ( _status_flg & BACT_STFLAG_APPROACH )
        {
            _status_flg &= ~BACT_STFLAG_ATTACK;

            if ( (_position.x < CurSectrLen || _position.z > -CurSectrLen || _position.x > _wrldSize.x - CurSectrLen || _position.z < _wrldSize.y + CurSectrLen) || _adist_sector < cellDistance )
            {
                _status_flg &= ~BACT_STFLAG_APPROACH;
            }
            else
            {
                _AI_time2 = _clock;
                _AI_time1 = _clock;
            }
        }
        else if ( _sdist_sector <= cellDistance )
        {
            if ( _adist_sector <= cellDistance )
                _status_flg &= ~BACT_STFLAG_ATTACK;
            else
                _status_flg |= BACT_STFLAG_ATTACK;
        }
        else
        {
            _status_flg &= ~BACT_STFLAG_ATTACK;

            {
                _target_vec = -_fly_dir;
            }

            _AI_time2 = _clock;
            _AI_time1 = _clock;

            _status_flg |= BACT_STFLAG_APPROACH;
        }
    }
    else
    {
        _status_flg &= ~(BACT_STFLAG_APPROACH | BACT_STFLAG_ATTACK);
    }

    // As in vanilla, a sector order stops MGUN fire and uses the primary weapon.
    if ( _status_flg & BACT_STFLAG_FIRE )
    {
        setState_msg arg78;
        arg78.unsetFlags = BACT_STFLAG_FIRE;
        arg78.setFlags = 0;
        arg78.newStatus = BACT_STATUS_NOPE;

        SetState(&arg78);
    }

    switch(_atk_ret)
    {
        case TA_CANCEL:
        {
            _status_flg &= ~BACT_STFLAG_APPROACH;

            if ( v68 )
            {
                if ( v65 )
                {
                    robo_arg134 arg134;

                    Common::Point tmp = World::PositionToSectorID(_primTpos);

                    arg134.unit = this;
                    arg134.field_4 = 4;
                    arg134.field_8 = tmp.x;
                    arg134.field_C = tmp.y;
                    arg134.field_14 = 18;
                    arg134.field_10 = 0;

                    _host_station->placeMessage(&arg134);
                }

                _status_flg &= ~BACT_STFLAG_FIGHT_P;

                setTarget_msg arg67;
                arg67.tgt_type = BACT_TGT_TYPE_CELL;
                arg67.tgt_pos.x = _position.x;
                arg67.tgt_pos.z = _position.z;
                arg67.priority = 0;

                SetTarget(&arg67);
            }

            if ( v64 )
            {
                if ( v65 )
                {
                    robo_arg134 arg134;

                    Common::Point tmp = World::PositionToSectorID(_sencdTpos);

                    arg134.unit = this;
                    arg134.field_4 = 4;
                    arg134.field_8 = tmp.x;
                    arg134.field_10 = 0;
                    arg134.field_14 = 18;
                    arg134.field_C = tmp.y;

                    _host_station->placeMessage(&arg134);
                }

                _status_flg &= ~BACT_STFLAG_FIGHT_S;

                setTarget_msg arg67;
                arg67.tgt_type = BACT_TGT_TYPE_NONE;
                arg67.priority = 1;
                SetTarget(&arg67);
            }
        }
        break;

        case TA_MOVE:
        {
        }
        break;

        case TA_FIGHT:
        {
            // A continuous AI laser should behave like a held trigger, not like a
            // sequence of unrelated shots.  Once its primary beam is actually
            // contacting a sector, keep that exact sector aim point until the beam
            // breaks.  Non-laser weapons retain the vanilla per-frame best-part
            // selection below.
            const bool keepLaserSectorFocus = ypabact_HasActiveAILaserSectorFocus(this);

            if ( v68 )
            {
                if ( v62 < World::CVSectorLength )
                {
                    if ( !(_status_flg & BACT_STFLAG_FIGHT_P) && v65 && _secndT.pcell != _primT.pcell )
                    {
                        robo_arg134 arg134;

                        Common::Point tmp = World::PositionToSectorID(_primTpos);

                        arg134.field_4 = 3;
                        arg134.field_8 = tmp.x;
                        arg134.field_C = tmp.y;
                        arg134.unit = this;
                        arg134.field_10 = 0;
                        arg134.field_14 = 20;

                        _host_station->placeMessage(&arg134);
                    }

                    _status_flg |= BACT_STFLAG_FIGHT_P;
                }

                if ( !keepLaserSectorFocus )
                    GetBestSectorPart(&_primTpos);

                arg->pos = _primTpos;
            }

            if ( v64 )
            {
                if ( v62 < World::CVSectorLength )
                {
                    if ( v65 && !(_status_flg & BACT_STFLAG_FIGHT_S) )
                    {
                        robo_arg134 arg134;

                        Common::Point tmp = World::PositionToSectorID(_sencdTpos);

                        arg134.field_4 = 3;
                        arg134.field_8 = tmp.x;
                        arg134.field_C = tmp.y;
                        arg134.unit = this;
                        arg134.field_10 = 0;
                        arg134.field_14 = 20;

                        _host_station->placeMessage(&arg134);
                    }

                    _status_flg |= BACT_STFLAG_FIGHT_S;
                }

                if ( !keepLaserSectorFocus )
                    GetBestSectorPart(&_sencdTpos);

                arg->pos = _sencdTpos;
            }

            bact_arg101 arg101;
            arg101.unkn = 1;
            arg101.pos = arg->pos;
            int aiWeaponSourceSlot = -1;
            // Sector/building attacks have no class-specific unit target. Smart
            // therefore follows its documented Random fallback when no continuous
            // laser is already held.  An active laser keeps the same weapon slot
            // until its beam genuinely breaks.
            arg101.weapon = ypabact_SelectAIPrimaryWeaponSlotWithLaserHold(
                this, nullptr, &aiWeaponSourceSlot);

            vec3d aiStartPoint;
            aiStartPoint.x = (arg->g_time & 1) ? _fire_pos.x : -_fire_pos.x;
            aiStartPoint.y = _fire_pos.y;
            aiStartPoint.z = _fire_pos.z;
            arg101.launch_pos =
                _position + _rotation.Transpose().Transform(aiStartPoint);
            arg101.has_launch_pos = true;

            const bool keepContinuousLaser =
                ypabact_ShouldPersistAILaserFire(this, arg101.weapon, &arg101, nullptr);

            if ( CheckFireAI(&arg101) || keepContinuousLaser )
            {
                vec3d tmp = arg101.launch_pos - arg->pos;

                float v60 = tmp.length();

                if ( v60 < 0.01 )
                    v60 = 0.01;

                if ( v64 )
                    _status_flg |= BACT_STFLAG_FIGHT_S;
                else
                    _status_flg |= BACT_STFLAG_FIGHT_P;

                bact_arg79 arg79;

                arg79.direction = -(arg101.launch_pos - arg->pos) / v60;
                arg79.tgType = BACT_TGT_TYPE_CELL;
                arg79.target.pbact = arg->target.pbact;
                arg79.tgt_pos = arg->pos;
                arg79.weapon = _weapon;
                arg79.weapon_source_slot = aiWeaponSourceSlot;
                arg79.g_time = _clock;

                arg79.start_point = aiStartPoint;
                arg79.flags = BACT_ARG79_FLAG_AI_BALLISTIC_AIM;
                ypabact_AimAtFireTriggerAreaTarget(arg101, &arg79);

                LaunchMissile(&arg79);
            }
            else if ( !kamikazeArmed )
            {
                // No normal Weapon can fire at this sector. A mounted Kamikaze
                // is itself a valid sector attack path, so keep ATTACK latched
                // for ApplyKamikazeRammingGuidance()/UpdateKamikaze().
                _status_flg &= ~BACT_STFLAG_ATTACK;
            }

        }
        break;

        case TA_IGNORE:
        {
            _status_flg &= ~BACT_STFLAG_APPROACH;

            if ( v64 )
            {
                _status_flg &= ~BACT_STFLAG_FIGHT_S;

                if ( v65 && _secndT.pcell != _primT.pcell )
                {
                    robo_arg134 arg134;

                    Common::Point tmp = World::PositionToSectorID(_sencdTpos);

                    arg134.field_4 = 2;
                    arg134.field_8 = tmp.x;
                    arg134.field_C = tmp.y;
                    arg134.field_10 = 0;
                    arg134.field_14 = 22;
                    arg134.unit = this;

                    _host_station->placeMessage(&arg134);
                }

                setTarget_msg arg67;
                arg67.priority = 1;
                arg67.tgt_type = BACT_TGT_TYPE_NONE;

                SetTarget(&arg67);

                v64 = 0;
            }
            else
            {
                _status_flg &= ~BACT_STFLAG_FIGHT_P;

                if ( v65 && _status != BACT_STATUS_IDLE )
                {
                    robo_arg134 arg134;

                    arg134.field_10 = 0;
                    arg134.field_C = 0;
                    arg134.field_8 = 0;
                    arg134.unit = this;
                    arg134.field_4 = 1;
                    arg134.field_14 = 32;

                    _host_station->placeMessage(&arg134);
                }

                _status = BACT_STATUS_IDLE;
            }
        }
        break;

        default:
            break;
    }
}

size_t NC_STACK_ypabact::CheckFireAI(bact_arg101 *arg)
{
    vec3d tmp;

    if ( arg->unkn == 2 )
        tmp = arg->pos - _position;
    else
        tmp = arg->pos.X0Z() - _position.X0Z() + vec3d::OY(_height);

    float len = tmp.normalise();

    if ( len == 0.0 )
        return 0;

    World::TWeapProto *v8 = nullptr;

    int v36;
    int fireWeapon = arg->weapon >= 0 ? arg->weapon : GetCurrentWeaponId();

    if ( ypabact_IsValidFireWeaponId(this, fireWeapon) )
    {
        v8 = &_world->GetWeaponsProtos().at( fireWeapon );
        v36 = v8->GetFireControlFlags();
    }

    if ( !v8 )
    {
        if ( !HasMinigun() )
            return 0;

        v36 = 2;
    }

    size_t triggerAreaFire = 0;
    if ( v8 && CheckAIFireTriggerArea(*v8, arg, &triggerAreaFire) )
    {
        if ( triggerAreaFire && arg->unkn == 2 && !v8->IsBombLike() && !v8->IsArcGrenade() )
        {
            const vec3d origin = arg->has_launch_pos ? arg->launch_pos : _position;
            const vec3d target = arg->fire_trigger_area_target ? arg->fire_trigger_area_target->_position : arg->pos;
            if ( !HasDirectFireLineOfSight(origin, target) )
                return 0;
        }
        return triggerAreaFire;
    }

    if ( v8 && ((arg->unkn == 2 && !ypabact_CanWeaponTargetUnit(*v8, arg->target)) ||
                !IsPrimaryWeaponElevationAllowed(arg->pos - _position, false)) )
        return 0;

    if ( v8 && v8->IsArcGrenade() )
    {
        const vec3d launchPos = arg->has_launch_pos
                                    ? arg->launch_pos
                                    : _position + _rotation.Transpose().Transform(_fire_pos);
        vec3d launchDirection;
        if ( !ypabact_TrySolveArcGrenadeDirection(
                 launchPos, arg->pos, *v8, &launchDirection) )
        {
            // No physical trajectory exists at the authored speed/gravity.
            // Returning through the normal fire-control gate lets the existing
            // AI movement and weapon-selection logic keep repositioning.
            return 0;
        }
    }

    if ( arg->unkn == 2 )
    {
        float v32;

        if ( v8 )
        {

            float v38 = arg->radius * 0.8 + v8->radius;

            if ( v38 >= 40.0 )
            {
                v32 = v38;
            }
            else
            {
                v32 = 40.0;
            }
        }
        else
        {
            float v41 = arg->radius * 0.8;

            if ( v41 >= 40.0 )
                v32 = v41;
            else
                v32 = 40.0;
        }

        const float maxFireRange = ComputeAIEffectiveFireRange(v8);
        const vec3d launchPos = arg->has_launch_pos ? arg->launch_pos : _position;
        const bool needsDirectLOS = !v8 || !v8->IsArcGrenade();

        if ( v36 )
        {
            if ( v36 == 16 )
            {
                if ( len < maxFireRange && tmp.XZ().dot( _rotation.AxisZ().XZ() ) > 0.93 &&
                     (!needsDirectLOS || HasDirectFireLineOfSight(launchPos, arg->pos)) )
                    return 1;
            }
            else
            {
                vec3d tmp2 = tmp * _rotation.AxisZ();

                if ( len < maxFireRange && (tmp.dot( _rotation.AxisZ() ) > 0.0) && v32 / len > tmp2.length() &&
                     (!needsDirectLOS || HasDirectFireLineOfSight(launchPos, arg->pos)) )
                    return 1;
            }
        }
        else
        {
            if ( (arg->pos.XZ() - _position.XZ()).length() < v32 && arg->pos.y > _position.y )
                return 1;
        }
    }
    else if ( v8 )
    {
        const float maxFireRange = ComputeAIEffectiveFireRange(v8);

        if ( v36 )
        {
            if ( v36 == 16 )
            {
                if ( len < maxFireRange && tmp.XZ().dot( _rotation.AxisZ().XZ() ) > 0.91 )
                    return 1;
            }
            else if ( len < maxFireRange && tmp.dot( _rotation.AxisZ() ) > 0.91 )
            {
                return 1;
            }
        }
        else
        {
            if ( (arg->pos.XZ() - _position.XZ()).length() < v8->radius )
                return 1;
        }
    }
    return 0;
}

void NC_STACK_ypabact::StuckFree(update_msg *arg)
{


    if ( _bflags & BACT_OFLAG_BACTCOLL )
    {
        _oflags |= BACT_OFLAG_BACTCOLL;
    }

    if ( _status != BACT_STATUS_NORMAL || _oflags & BACT_OFLAG_USERINPT )
    {
        _mpos = _position;
        _brkfr_time2 = _clock;
    }
    else
    {
        vec3d tmp = _mpos - _position;

        if (tmp.length() >= 12.0)
        {
            _mpos = _position;
            _brkfr_time2 = _clock;
        }
        else
        {
            if ( _oflags & BACT_OFLAG_BACTCOLL )
                _bflags |= BACT_OFLAG_BACTCOLL;

            // The vanilla unstuck hop teleports 20 units back through other units.
            // With a collision shape the solver and the avoidance AI free the vehicle.
            if ( _clock - _brkfr_time2 > 6000 && !HasCollisionShape() )
            {
                if ( (_bact_type == BACT_TYPES_TANK || _bact_type == BACT_TYPES_CAR) &&
                     (!(_status_flg & BACT_STFLAG_ATTACK) || !(_status_flg & BACT_STFLAG_FIRE)) )
                {
                    _old_pos = _position;

                    _position += -_rotation.AxisZ() * 20.0;

                    CorrectPositionInLevelBox(nullptr);

                    _rotation = mat3x3::RotateY(0.35) * _rotation;

                    ypaworld_arg136 arg136;
                    arg136.stPos = _old_pos;
                    arg136.vect = _position - _old_pos;
                    arg136.flags = 1;

                    TraceWorldCollision(&arg136);

                    if ( arg136.isect )
                    {
                        _position = arg136.isectPos - vec3d::OY(5.0);
                    }
                }
            }
        }
    }
}

void NC_STACK_ypabact::sub_4843BC(NC_STACK_ypabact *bact2, int a3)
{
    bact_hudi hudi;

    float v23;
    float v24;

    if ( bact2 )
    {
        vec3d v17 = bact2->_position - _position;

        mat3x3 corrected = _rotation;
        GFX::Engine.matrixAspectCorrection(corrected, false);

        vec3d v20 = corrected.Transform(v17);

        if ( v20.z != 0.0 )
        {
            v23 = v20.x / v20.z;
            v24 = v20.y / v20.z;
            GFX::Engine.viewZoomCorrection(v23, v24);
        }
        else
        {
            v24 = 0.0;
            v23 = 0.0;
        }

        hudi.field_18 = bact2;
    }
    else
    {
        v23 = -_gun_leftright;
        v24 = -_gun_angle_user;

        hudi.field_18 = nullptr;
    }

    if ( !HasMinigun() )
    {
        hudi.field_0 = 0;
    }
    else
    {
        hudi.field_0 = 1;
        hudi.field_8 = -_gun_leftright;
        hudi.field_C = -_gun_angle_user;
    }

    int hudWeaponId = GetCurrentWeaponId();
    const bool hasHudWeapon = ypabact_IsValidWeaponId(this, hudWeaponId);
    const World::TWeapProto *hudWeaponProto = hasHudWeapon
        ? &_world->GetWeaponsProtos().at(hudWeaponId) : nullptr;
    int hudWeaponFlags = hudWeaponProto ? hudWeaponProto->_weaponFlags : _weapon_flags;
    if ( hudWeaponProto && hudWeaponProto->HasDisabledHoming() )
        hudWeaponFlags &= ~World::TWeapProto::WEAPON_FLAG_TARGETED;
    const bool hudUsesMissileTargeting =
        hudWeaponProto && ypabact_UsesMissileTargeting(*hudWeaponProto);

    if ( !hasHudWeapon || a3 )
    {
        hudi.field_4 = 0;
    }
    else
    {
        if ( (hudWeaponFlags & 4) || hudUsesMissileTargeting )
        {
            hudi.field_4 = 4;
            hudi.field_10 = v23;
            hudi.field_14 = v24;
        }
        else
        {
            if ( (hudWeaponFlags & 4) || !(hudWeaponFlags & 2) )
                hudi.field_4 = 2;
            else
                hudi.field_4 = 3;

            hudi.field_10 = -_gun_leftright;
            hudi.field_14 = -_gun_angle_user;
        }
    }

    _world->ypaworld_func153(&hudi);
}

bool NC_STACK_ypabact::GetFightMotivation(float *arg)
{
    if ( _aggr == 100 )
        return true;

    if ( _aggr == 0 )
        return false;

    // Capture the Flag: the AI's squads do not go home for repairs.
    if ( _world->_arena.IsCTF() && _host_station &&
         (_host_station != _world->_userRobo || _world->IsSpectatorControlled()) )
    {
        if ( arg )
            *arg = 1.0;

        return true;
    }

    bact_arg81 arg81;
    arg81.enrg_sum = 0;
    arg81.enrg_type = 1;

    GetSummary(&arg81);

    float v11 = arg81.enrg_sum;

    arg81.enrg_sum = 0;
    arg81.enrg_type = 4;

    GetSummary(&arg81);

    if (arg81.enrg_sum == 0) // Possible devision by zero
        arg81.enrg_sum = 1;

    v11 = v11 / (float)arg81.enrg_sum;

    if ( arg )
        *arg = v11;

    if ( (_status_flg & BACT_STFLAG_ESCAPE) && v11 > 0.5 )
    {
        return true;
    }
    else if ( v11 > 0.2 )
    {
        return true;
    }
    return false;
}
