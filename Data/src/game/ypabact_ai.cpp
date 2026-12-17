// AI layers, target assessment, path finding, group organisation and combat decisions.
// Split from this file:
//   ypabact_ai_combat.cpp - AI combat: fighting units and sectors, fire checks, unsticking and fight motivation
//   ypabact_ai_targets.cpp - AI target selection: air altitude config, bomber aim, enemy candidates, sector targets, forces ratio and formations
//   ypabact_ai_path.cpp - AI groups and routes: group reorganisation, target waypoints, target assessment and path finding
//   shared declarations: ypabact_ai_parts.h
#include <algorithm>
#include <queue>
#include "game/ypabact_internal.h"
#include "game/ypabact_ai_parts.h"
#include "system/inivals.h"

bool ypabact_IsNewAiEnabled()
{
    return System::IniConf::GameNewAI.Get<bool>();
}

bool NC_STACK_ypabact::HasDirectFireLineOfSight(const vec3d &from, const vec3d &to) const
{
    if ( !ypabact_IsNewAiEnabled() || !_world )
        return true;

    const vec3d path = to - from;
    const float length = path.length();
    if ( length <= 0.0f )
        return true;

    // A turret starts inside the building it stands on: geometry within the
    // shooter's own radius is skipped by tracing again just past it.
    const float ownSkip = std::max(_radius, 1.0f) / length;
    float startT = 0.0f;
    for ( int pass = 0; pass < 3; pass++ )
    {
        ypaworld_arg136 sight;
        sight.stPos = from + path * startT;
        sight.vect = path * (1.0f - startT);
        sight.flags = 0;
        _world->ypaworld_func149(&sight);
        if ( !sight.isect )
            return true;

        const float hitT = startT + sight.tVal * (1.0f - startT);
        if ( hitT >= 0.92f )
            return true;
        if ( hitT > ownSkip )
            return false;

        startT = std::min(ownSkip, 0.92f) + 0.001f;
    }
    return false;
}

float NC_STACK_ypabact::ComputeAIEffectiveFireRange(const World::TWeapProto *w) const
{
    if ( _unifiedAICombatDistance && _ai_attack_range > 0.0f )
        return _ai_attack_range;

    if ( w && w->force <= 0.0f && w->start_speed > 0.0f && w->life_time > 0 )
        return std::max(300.0f, std::min(2400.0f, w->start_speed * (w->life_time / 1000.0f)));

    return World::CVSectorLength;
}

bool ypabact_HasEnemyNearby(NC_STACK_ypabact *carrier, float radius)
{
    return carrier->FindNearestEnemy(radius) != nullptr;
}

// Nearest live enemy unit within radius (horizontal distance), or nullptr. With
// rank, the lowest rank wins first.
NC_STACK_ypabact *NC_STACK_ypabact::FindNearestEnemy(float radius, int (*rank)(NC_STACK_ypabact *, NC_STACK_ypabact *))
{
    NC_STACK_ypabact *carrier = this;
    NC_STACK_ypaworld *world = carrier->getBACT_pWorld();
    if ( !world )
        return nullptr;

    if ( radius <= 0.0 )
        return nullptr;

    NC_STACK_ypabact *best = nullptr;
    int bestRank = 0;
    const float limitSq = radius * radius;
    float bestSq = limitSq;
    int sectorRadius = (int)(radius / World::CVSectorLength) + 2;
    Common::Point center = World::PositionToSectorID(carrier->_position);

    for (int y = center.y - sectorRadius; y <= center.y + sectorRadius; y++)
    {
        for (int x = center.x - sectorRadius; x <= center.x + sectorRadius; x++)
        {
            Common::Point cellId(x, y);

            if ( !world->IsSector(cellId) )
                continue;

            cellArea &cell = world->SectorAt(cellId);

            for (NC_STACK_ypabact *unit : cell.unitsList)
            {
                if ( !ypabact_IsCarrierSpawnEnemy(carrier, unit) )
                    continue;

                const float distSq = (unit->_position.XZ() - carrier->_position.XZ()).square();
                if ( distSq > limitSq )
                    continue;

                const int unitRank = rank ? rank(carrier, unit) : 0;
                if ( !best || unitRank < bestRank || (unitRank == bestRank && distSq <= bestSq) )
                {
                    best = unit;
                    bestRank = unitRank;
                    bestSq = distSq;
                }
            }
        }
    }

    return best;
}

void NC_STACK_ypabact::AI_layer1(update_msg *arg)
{
    setTarget_msg v36;

    if ( _mass == 1.0 )
    {
        if ( _status_flg & BACT_STFLAG_DEATH2 )
        {
            _yls_time -= arg->frameTime;

            if ( _yls_time < 0 )
                _world->ypaworld_func144(this);
        }
        else
        {
            setState_msg v37;
            v37.newStatus = BACT_STATUS_NOPE;
            v37.unsetFlags = 0;
            v37.setFlags = BACT_STFLAG_DEATH2;

            SetState(&v37);

            _yls_time = 6000;
        }
        return;
    }

    if ( _bact_type != BACT_TYPES_MISSLE )
        EnergyInteract(arg);

    if ( _status == BACT_STATUS_DEAD )
    {
        if ( _status_flg & BACT_STFLAG_LAND )
            _yls_time -= arg->frameTime;
    }

    _airconst = _airconst_static;

    _soundcarrier.Sounds[0].Pitch = _soundcarrier.Sounds[0].PitchBase;
    _soundcarrier.Sounds[0].Volume = _volume;

    if ( _clock - _AI_time1 < 250 ||
         _primTtype == BACT_TGT_TYPE_DRCT ||
         _bact_type == BACT_TYPES_GUN ||
         _status == BACT_STATUS_DEAD ||
         _status == BACT_STATUS_BEAM ||
         _status == BACT_STATUS_CREATE )
    {
        AI_layer2(arg);
        return;
    }

    _AI_time1 = _clock;
    _target_vec = vec3d(0.0, 0.0, 0.0);

    if ( _clock - _brkfr_time > 5000 )
    {
        _brkfr_time = _clock;

        StuckFree(arg);
    }

    // Keep the common timing/stuck bookkeeping above, but do not let the
    // directly controlled unit execute AI target propagation or order recovery.
    // AI_layer2 routes it straight to the class-specific User_layer.
    if ( _oflags & BACT_OFLAG_USERINPT )
    {
        AI_layer2(arg);
        return;
    }

    // Support squads pick their own destination before it is passed on to the members.
    if ( IsParentMyRobo() && (_status == BACT_STATUS_NORMAL || _status == BACT_STATUS_IDLE) )
    {
        if ( IsActiveSupportUnit() )
            UpdateSupportAI();
        else if ( _supportZone.x >= 0 || _supportHasAnchor )
        {
            // Generator lost: back to a normal unit the Host Station can reassign.
            _supportZone = Common::Point(-1, -1);
            _supportHasAnchor = false;
            _supportMoving = false;
        }
    }

    if ( _status == BACT_STATUS_NORMAL && _primTtype != BACT_TGT_TYPE_NONE )
    {
        if ( _primTtype == BACT_TGT_TYPE_UNIT )
        {
            _target_vec = _primT.pbact->_position - _position;

            if ( _primT.pbact->_status != BACT_STATUS_DEAD)
                _primTpos = _primT.pbact->_position;
        }
        else
        {
            _target_vec = _primTpos - _position;
        }

        if ( _target_vec.length() > 2000.0 )
            _target_vec.y = 0;

        if ( IsParentMyRobo() && !_kidList.empty() && !(_status_flg & BACT_STFLAG_ESCAPE) )
        {
            bool doFight = _target_vec.length() < 800.0;
            const bool groundRoute = IsGroundUnit() && !_world->_isNetGame && ypabact_IsNewAiEnabled();
            const bool marchCell = groundRoute && _primTtype == BACT_TGT_TYPE_CELL;
            const bool leaderUnstuck = marchCell && IsGroundUnstuckActive();
            const double leaderGoalDist = _target_vec.XZ().length();
            vec2d routeDir = _target_vec.XZ();
            const bool useRouteHeading = marchCell && leaderGoalDist > 300.0 &&
                routeDir.normalise() > 1e-4 &&
                (_rotation.AxisZ().XZ().dot(_target_vec.XZ()) < 0.2 * leaderGoalDist || leaderUnstuck);

            int unitId = 0;
            for (NC_STACK_ypabact* &node : _kidList)
            {
                if ( node->_status != BACT_STATUS_DEAD )
                {
                    // A trailing vehicle must round its own corner before rejoining formation.
                    if (groundRoute && node->IsGroundUnit() && node->_primTtype == BACT_TGT_TYPE_CELL &&
                        (node->_status_flg & BACT_STFLAG_WAYPOINT) &&
                        !(node->_status_flg & BACT_STFLAG_WAYPOINTCCL))
                    {
                        ++unitId;
                        continue;
                    }
                    if ( doFight )
                    {
                        v36.tgt_type = _primTtype;
                        v36.priority = 0;
                        v36.tgt.pbact = _primT.pbact;
                        v36.tgt_pos = _primTpos;
                    }
                    else
                    {
                        bact_arg94 v35;
                        v35.field_0 = unitId;
                        if (useRouteHeading)
                        {
                            v35.pos1 = _position - vec3d(routeDir.x, 0.0, routeDir.y) * ((unitId / 3 + 1) * 150.0);
                            const int slotCol = unitId % 3;
                            if (slotCol == 0)
                            {
                                v35.pos1.x += 100.0 * routeDir.y;
                                v35.pos1.z += -100.0 * routeDir.x;
                            }
                            else if (slotCol == 2)
                            {
                                v35.pos1.x += -100.0 * routeDir.y;
                                v35.pos1.z += 100.0 * routeDir.x;
                            }
                        }
                        else
                        {
                            GetFormationPosition(&v35);
                        }

                        const bool sendDirectToCell = marchCell && node->IsGroundUnit() &&
                            (leaderUnstuck ||
                             (node->_position.XZ() - v35.pos1.XZ()).length() > 900.0 ||
                             (node->_position.XZ() - _primTpos.XZ()).length() + 200.0 < leaderGoalDist);
                        if (sendDirectToCell)
                        {
                            v36.tgt_type = BACT_TGT_TYPE_CELL;
                            v36.priority = 0;
                            v36.tgt.pbact = nullptr;
                            v36.tgt_pos = _primTpos;
                        }
                        else
                        {
                            v36.tgt_type = BACT_TGT_TYPE_FRMT;
                            v36.priority = 0;
                            v36.tgt_pos = v35.pos1;
                        }
                    }

                    node->SetTarget(&v36);
                }
                unitId++;
            }
        }
    }

    if ( _primTtype == BACT_TGT_TYPE_NONE)
    {
        if ( _host_station && _primT_cmdID )
        {
            v36.priority = _primT_cmdID;

            if ( _host_station->yparobo_func132(&v36) )
            {
                v36.priority = 0;
            }
            else
            {
                _primT_cmdID = 0;

                v36.tgt_type = BACT_TGT_TYPE_CELL;
                v36.priority = 0;
                v36.tgt_pos = _primTpos;
            }

            SetTarget(&v36);
        }
    }

    if ( _vp_active == 6 && _status == BACT_STATUS_NORMAL )
    {
        setState_msg v38;
        v38.newStatus = BACT_STATUS_NORMAL;
        v38.setFlags = 0;
        v38.unsetFlags = 0;
        SetState(&v38);
    }

    AI_layer2(arg);
}

void NC_STACK_ypabact::AI_layer2(update_msg *arg)
{
    // The directly controlled unit normally uses player targeting and input.
    // Bypass opportunistic enemy scans, AI speech/engagement messages and AI
    // secondary-target assignment; only the active single-player stun
    // movement controller below temporarily replaces direct driving.
    if ( _oflags & BACT_OFLAG_USERINPT )
    {
        // OpenNeoUA debuff stun: while movement stunation is active, the
        // directly controlled unit temporarily runs the same erratic movement
        // controller already used by AI units. This keeps one shared source of
        // truth for phases, traction and floor safety instead of duplicating the
        // behavior inside every vehicle-specific User_layer().
        const bool playerMovementStunEnabled = _world && !_world->_isNetGame;
        if ( playerMovementStunEnabled && IsActiveDebuffStunning() )
        {
            ReleaseHandBrake();
            _world->ResetPlayerSprint();
            RunAIWithActiveDebuffStun(arg);
        }
        else
        {
            // Fire-only stun keeps normal steering while the shared fire policy
            // applies to the directly controlled unit too. Random movement stays
            // single-player-only because that path has not been network-audited.
            UpdateActiveDebuffStunFire(arg);
            ypabact_RunPlayerUserLayer(this, arg);
        }
        return;
    }

    if ( ypabact_GetOrderedEnemy(this) && _secndTtype != BACT_TGT_TYPE_NONE )
    {
        setTarget_msg clear;
        clear.tgt_type = BACT_TGT_TYPE_NONE;
        clear.priority = 1;
        SetTarget(&clear);
    }

    constexpr float CurSectrLength = 1.05 * World::CVSectorLength;

    if ( (_clock - _AI_time2) < 250
       || _owner == 0
       || _secndTtype == BACT_TGT_TYPE_DRCT
       || _status == BACT_STATUS_CREATE
       || _status == BACT_STATUS_DEAD
       || _status == BACT_STATUS_BEAM )
    {
        RunAIWithActiveDebuffStun(arg);
        return;
    }

    _AI_time2 = _clock;

    if ( _status_flg & BACT_STFLAG_ESCAPE &&
         _target_vec.XZ().length() > 3600.0 )
    {
        setTarget_msg arg67;
        arg67.tgt_type = BACT_TGT_TYPE_NONE;
        arg67.priority = 1;

        for(NC_STACK_ypabact* &nod : _kidList)
            nod->SetTarget(&arg67);

        SetTarget(&arg67);

        RunAIWithActiveDebuffStun(arg);
        return;
    }

    NC_STACK_ypabact *wee = _world->getYW_userHostStation();

    if ( _status == BACT_STATUS_NORMAL || _status == BACT_STATUS_IDLE )
    {
        if ( _clock - _search_time1 > 500 )
        {
            _search_time1 = _clock;

            NC_STACK_ypabact *enemy = GetSectorTarget(_cellId);

            // A connected laser stays on the unit it is fighting: swapping would
            // reset the tick ramp, which is the whole strength of the weapon.
            NC_STACK_ypabact *fightUnit =
                _secndTtype == BACT_TGT_TYPE_UNIT ? _secndT.pbact :
                (_primTtype == BACT_TGT_TYPE_UNIT ? _primT.pbact : nullptr);
            const bool laserHold = ypabact_IsAILaserHoldingUnit(this, fightUnit);

            if ( _secndTtype != BACT_TGT_TYPE_UNIT )
                _debuffRetargetGid = 0;
            else if ( fightUnit && _aggr >= 50 &&
                      !(_status_flg & BACT_STFLAG_ESCAPE) )
            {
                if ( auto *fresh = FindDebuffRetarget(fightUnit) )
                {
                    _secndT_cmdID = fresh->_commandID;
                    setTarget_msg target;
                    target.tgt_type = BACT_TGT_TYPE_UNIT;
                    target.priority = 1;
                    target.tgt.pbact = fresh;
                    SetTarget(&target);
                    enemy = fresh;
                }
            }

            if ( enemy )
            {
                if ( enemy->_bact_type != BACT_TYPES_ROBO && IsParentMyRobo() && _host_station == wee && enemy->_commandID != _fe_cmdID && _clock - _fe_time > 45000 )
                {
                    bool isRoboGun = false;
                    if ( enemy->_bact_type == BACT_TYPES_GUN )
                    {
                        NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( enemy );
                        isRoboGun = gun->IsRoboGun();
                    }

                    if ( !isRoboGun )
                    {
                        _fe_cmdID = enemy->_commandID;
                        _fe_time = _clock;

                        robo_arg134 arg134;
                        arg134.field_4 = 7;
                        arg134.field_8 = enemy->_commandID;
                        arg134.field_C = 0;
                        arg134.field_10 = 0;
                        arg134.unit = this;
                        arg134.field_14 = 46;

                        _host_station->placeMessage(&arg134);
                    }
                }
            }

            // anti_air_missile carriers upgrade from ground/lower-tier targets to flying targets.
            // Ordered attacks are safe: GetSectorTarget() returns nothing for them.
            const bool hasAntiAir = ypabact_HasAntiAirMissileWeapon(this);
            const bool antiAirUpgrade = hasAntiAir && enemy &&
                _secndTtype == BACT_TGT_TYPE_UNIT && _secndT.pbact &&
                ypabact_GetAntiAirTargetTier(enemy) > ypabact_GetAntiAirTargetTier(_secndT.pbact);

            if ( _status == BACT_STATUS_IDLE ||
                 (  _aggr >= 50 &&
                  !(_status_flg & BACT_STFLAG_ESCAPE) &&
                     (_secndTtype == BACT_TGT_TYPE_NONE ||
                      _secndTtype == BACT_TGT_TYPE_CELL ||
                      _secndTtype == BACT_TGT_TYPE_FRMT ||
                      antiAirUpgrade) ) )
            {
                if ( enemy && !(laserHold && enemy != fightUnit) && SupportAllowsEnemyTarget(enemy) )
                {
                    _secndT_cmdID = enemy->_commandID;

                    setTarget_msg arg67;
                    arg67.tgt_type = BACT_TGT_TYPE_UNIT;
                    arg67.priority = 1;
                    arg67.tgt.pbact = enemy;

                    SetTarget(&arg67);
                }

                if ( (_clock - _search_time2) > 2000 &&
                     _aggr >= 75 &&
                    !(_oflags & BACT_OFLAG_VIEWER) &&
                     IsParentMyRobo() &&
                     (_secndTtype == BACT_TGT_TYPE_FRMT ||
                      _secndTtype == BACT_TGT_TYPE_NONE) )
                {
                    if (  _position.x > CurSectrLength &&
                          _position.x < _wrldSize.x + -CurSectrLength &&
                          _position.z < -CurSectrLength &&
                          _position.z > _wrldSize.y + CurSectrLength )
                    {
                        _search_time2 = _clock;

                        if ( _owner != _pSector->owner )
                        {
                            setTarget_msg arg67;
                            arg67.priority = 1;
                            arg67.tgt_type = BACT_TGT_TYPE_CELL;
                            arg67.tgt_pos.x = _position.x;
                            arg67.tgt_pos.z = _position.z;

                            SetTarget(&arg67);
                        }
                    }
                }

                if ( IsParentMyRobo() && _secndTtype == BACT_TGT_TYPE_CELL )
                {
                    for(NC_STACK_ypabact* &nod : _kidList)
                    {
                        if ( nod->_secndTtype == BACT_TGT_TYPE_NONE || nod->_secndTtype == BACT_TGT_TYPE_FRMT )
                        {
                            setTarget_msg arg67;
                            arg67.tgt_type = BACT_TGT_TYPE_CELL;
                            arg67.tgt_pos = _sencdTpos;
                            arg67.priority = 1;
                            nod->SetTarget(&arg67);
                        }
                    }
                }
            }
            else if ( ypabact_IsNewAiEnabled() &&
                      _secndTtype == BACT_TGT_TYPE_UNIT && _secndT.pbact &&
                      _aggr >= 50 && !(_status_flg & BACT_STFLAG_ESCAPE) &&
                      enemy && enemy != _secndT.pbact && !laserHold && SupportAllowsEnemyTarget(enemy) &&
                      !(hasAntiAir && ypabact_GetAntiAirTargetTier(enemy) < ypabact_GetAntiAirTargetTier(_secndT.pbact)) )
            {
                const bool enemyTargetingMe =
                    (enemy->_secndTtype == BACT_TGT_TYPE_UNIT && enemy->_secndT.pbact == this) ||
                    (enemy->_primTtype == BACT_TGT_TYPE_UNIT && enemy->_primT.pbact == this);

                if ( enemyTargetingMe )
                {
                    const float distToNew = (enemy->_position - _position).length();
                    const float distToCur = (_secndT.pbact->_position - _position).length();
                    if ( distToNew <= World::CVSectorLength && distToCur > World::CVSectorLength * 1.2f )
                    {
                        _secndT_cmdID = enemy->_commandID;

                        setTarget_msg arg67;
                        arg67.tgt_type = BACT_TGT_TYPE_UNIT;
                        arg67.priority = 1;
                        arg67.tgt.pbact = enemy;

                        SetTarget(&arg67);
                    }
                }
            }
        }

        // Individual tactical retreat-to-heal for non-kamikaze AI mobile units.
        if ( ypabact_IsNewAiEnabled() &&
             _bact_type != BACT_TYPES_GUN && _bact_type != BACT_TYPES_ROBO &&
             _bact_type != BACT_TYPES_MISSLE && _aggr < 100 && _energy_max > 0 &&
             !ypabact_IsKamikazeArmed(this) && _pSector )
        {
            if ( (_status_flg & BACT_STFLAG_ESCAPE) &&
                 _energy >= (int)(_energy_max * 0.65f) &&
                 _pSector->owner == _owner )
            {
                ChangeEscapeFlag(false);
                setTarget_msg arg67;
                arg67.tgt_type = BACT_TGT_TYPE_NONE;
                arg67.priority = 1;
                SetTarget(&arg67);
            }
            else if ( !(_status_flg & BACT_STFLAG_ESCAPE) &&
                      _energy < (int)(_energy_max * 0.25f) &&
                      (_pSector->owner != _owner || _pSector->energy_power == 0) &&
                      (_clock - _search_time2 > 2000) )
            {
                _search_time2 = _clock;
                const bool isGround = (_bact_type == BACT_TYPES_TANK || _bact_type == BACT_TYPES_CAR);
                Common::Point bestPt(-1, -1);
                float bestDist = 1e9f;

                for (int dx = -4; dx <= 4; dx++)
                {
                    for (int dy = -4; dy <= 4; dy++)
                    {
                        Common::Point pt = _cellId + Common::Point(dx, dy);
                        if ( !_world->IsGamePlaySector(pt) )
                            continue;

                        const cellArea &cll = _world->SectorAt(pt);
                        if ( cll.owner != _owner || cll.energy_power == 0 )
                            continue;
                        if ( isGround && fabs(cll.height - _pSector->height) >= 400.0f )
                            continue;

                        float d = _cellId.LengthTo<float>(pt);
                        if ( d < bestDist )
                        {
                            bestDist = d;
                            bestPt = pt;
                        }
                    }
                }

                if ( bestPt.x >= 0 )
                {
                    setTarget_msg arg67;
                    arg67.priority = 1;
                    arg67.tgt_type = BACT_TGT_TYPE_CELL;
                    arg67.tgt_pos = World::SectorIDToCenterPos3(bestPt);
                    SetTarget(&arg67);
                    ChangeEscapeFlag(true);
                }
            }
        }

        if ( _secndTtype == BACT_TGT_TYPE_UNIT )
            _target_vec = _secndT.pbact->_position - _position;
        else if ( _secndTtype == BACT_TGT_TYPE_CELL)
            _target_vec = _sencdTpos - _position;

        if ( _target_vec.length() > 2000.0 )
            _target_vec.y = 0;
    }

    RunAIWithActiveDebuffStun(arg);
}

void AI_layer3__sub1(NC_STACK_ypabact *bact, update_msg *arg)
{
    bact->_thraction = bact->_force;

    float v39 = arg->frameTime / 1000.0;

    float top = -bact->_target_dir.y;

    if ( top == 1.0 )
        top = 0.99998999;

    if ( top == -1.0 )
        top = -0.99998999;

    float weight = bact->_mass * 9.80665;
    float thraction = bact->_thraction;

    if ( thraction == 0.0 )
        thraction = 0.1;

    float v5 = sqrt( (1.0 - POW2(top)) ) * (top * -0.5);

    float v6 = (1.0 - 0.25 * POW2(top) + 0.25 * POW2(top) * POW2(top)) * (POW2(weight) / POW2(thraction));

    float v58 = sqrt( (1.0 - v6) ) + (weight * v5 / thraction);

    vec3d tmp;
    tmp.y = -cos( clp_asin(v58) );

    if ( bact->_target_dir.z != 0.0 )
    {
        float v62 = (1.0 - POW2(tmp.y)) / (POW2(bact->_target_dir.x) / POW2(bact->_target_dir.z) + 1.0);

        if ( v62 < 0.0 )
            v62 = 0.0;

        tmp.z = sqrt(v62);

        if ( bact->_target_dir.z < 0.0 )
            tmp.z = -tmp.z;
    }
    else
    {
        tmp.z = 0.0;
    }

    if ( bact->_target_dir.x != 0.0 )
    {
        float v57 = (1.0 - POW2(tmp.y)) / (POW2(bact->_target_dir.z) / POW2(bact->_target_dir.x) + 1.0);

        if ( v57 < 0.0 )
            v57 = 0.0;

        tmp.x = sqrt(v57);

        if ( bact->_target_dir.x < 0.0 )
            tmp.x = -tmp.x;
    }
    else
    {
        tmp.x = 0.0;
    }

    vec3d vaxis = (-bact->_rotation.AxisY()) * tmp;;

    if ( vaxis.normalise() != 0.0 )
    {
        float maxrot = bact->_maxrot * v39;

        float v56 = clp_acos( tmp.dot( -bact->_rotation.AxisY() ) );

        if ( v56 > maxrot )
            v56 = maxrot;

        if ( fabs(v56) > BACT_MIN_ANGLE )
            bact->_rotation *= mat3x3::AxisAngle(vaxis, v56);
    }
}

void AI_layer3__sub0(NC_STACK_ypabact *bact, int a2)
{
    if ( clp_acos(bact->_rotation.m11) > 0.003 && (bact->_fly_dir.z != 0.0 || bact->_fly_dir.x != 0.0) && bact->_fly_dir_length > 0.0 )
    {
        float v11 = a2 / 1000.0;

        vec2d flydir = bact->_fly_dir.XZ();
        vec2d axisZ = bact->_rotation.AxisZ().XZ();

        float tmpsq = flydir.length();
        float v18 = 0.0;

        if ( isnormal(tmpsq) ) // Not nullptr, NAN, INF
            v18 = flydir.dot(axisZ) / tmpsq;

        tmpsq = axisZ.length();

        if ( isnormal(tmpsq) ) // Not nullptr, NAN, INF
            v18 /= tmpsq;
        else
            v18 = 0.0;

        float v20 = clp_acos( v18 );

        float v13 = bact->_maxrot * v11 * (fabs(v20) * 0.8 + 0.2);

        if ( v20 > v13 )
            v20 = v13;

        if ( bact->_fly_dir.x * bact->_rotation.m22 - bact->_rotation.m20 * bact->_fly_dir.z < 0.0 )
            v20 = -v20;

        bact->_rotation *= mat3x3::RotateY(-v20);
    }
}

void NC_STACK_ypabact::AI_layer3(update_msg *arg)
{
    float v75 = arg->frameTime / 1000.0;

    const bool kamikazeRamming = ApplyKamikazeRammingGuidance();

    float v77 = _target_vec.length();

    if ( v77 > 0.0 )
        _target_dir = _target_vec / v77;

    if ( !kamikazeRamming )
        ApplyBomberAltitude();

    if ( IsActiveDebuffStunning() )
    {
        UpdateActiveDebuffStunMoveIntent();
        v77 = 1200.0f;
    }

    int v82 = _oflags & BACT_OFLAG_VIEWER;
    int v70 = _oflags & BACT_OFLAG_EXACTCOLL;

    int v80 = _world->ypaworld_func145(this);

    int v79;

    if ( v82 )
        v79 = _viewer_radius;
    else
        v79 = _radius;

    switch ( _status )
    {
    case BACT_STATUS_NORMAL:
    {
        if ( _oflags & BACT_OFLAG_BACTCOLL )
        {
            if ( (v80 || (_secndTtype == BACT_TGT_TYPE_NONE && v77 < World::CVSectorLength)) && !(_status_flg & BACT_STFLAG_LAND) )
            {
                CollisionWithBact(arg->frameTime);
            }
        }

        if ( !_primTtype && !_secndTtype && !IsActiveDebuffStunning() )
        {
            _status = BACT_STATUS_IDLE;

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

        ypaworld_arg136 arg136;

        arg136.isect = false;
        arg136.stPos = _old_pos;
        arg136.vect = _position - _old_pos;
        arg136.vect.y = 0;

        float len = arg136.vect.length();

        if ( len > 0.0 )
            arg136.vect *= 300.0 / len;
        else
            arg136.vect = _rotation.AxisZ() * 300.0;

        arg136.isect = false;
        arg136.flags = 0;

        ypaworld_arg136 arg136_1;
        arg136_1.isect = false;
        arg136_1.flags = 0;

        if ( v82 || (_status_flg & BACT_STFLAG_DODGE_RIGHT) || (v80 && v70) )
        {
            arg136_1.stPos = _old_pos;
            arg136_1.vect.x = arg136.vect.x * 0.93969 - arg136.vect.z * 0.34202;
            arg136_1.vect.y = arg136.vect.y;
            arg136_1.vect.z = arg136.vect.z * 0.93969 + arg136.vect.x * 0.34202;

            TraceWorldCollision(&arg136_1);
        }

        ypaworld_arg136 arg136_2;
        arg136_2.isect = false;
        arg136_2.flags = 0;

        if ( v82 || (_status_flg & BACT_STFLAG_DODGE_LEFT) || (v80 && v70) )
        {
            arg136_2.stPos = _old_pos;
            arg136_2.vect.x = arg136.vect.x * 0.93969 + arg136.vect.z * 0.34202;
            arg136_2.vect.y = arg136.vect.y;
            arg136_2.vect.z = arg136.vect.z * 0.93969 - arg136.vect.x * 0.34202;

            TraceWorldCollision(&arg136_2);
        }

        if ( v82 || !(_status_flg & (BACT_STFLAG_DODGE_LEFT | BACT_STFLAG_DODGE_RIGHT)) || (v80 && v70) )
            TraceWorldCollision(&arg136);

        int v18 = 0;

        bact_arg88 arg88;
        arg88.pos1 = vec3d(0.0, 0.0, 0.0);

        if ( arg136.isect )
        {
            if ( len + v79 > arg136.tVal * 300.0 )
            {
                arg88.pos1 = arg136.skel->polygons[arg136.polyID].Normal();
                v18++;
            }
        }

        if ( arg136_1.isect )
        {
            if ( len + v79 > arg136_1.tVal * 300.0 )
            {
                arg88.pos1 += arg136_1.skel->polygons[arg136_1.polyID].Normal();
                v18++;
            }
        }

        if ( arg136_2.isect )
        {
            if ( len + v79 > arg136_2.tVal * 300.0 )
            {
                arg88.pos1 += arg136_2.skel->polygons[arg136_2.polyID].Normal();
                v18++;
            }
        }

        if ( !arg136.isect && !arg136_1.isect && !arg136_2.isect )
        {
            _status_flg &= ~(BACT_STFLAG_DODGE_LEFT | BACT_STFLAG_DODGE_RIGHT | BACT_STFLAG_MOVE);
            _status_flg |= BACT_STFLAG_MOVE;
        }

        if ( !(_status_flg & (BACT_STFLAG_DODGE_LEFT | BACT_STFLAG_DODGE_RIGHT)) )
        {

            if ( arg136_1.isect == 1 && arg136_2.isect == 1 )
            {
                if ( arg136_1.tVal >= arg136_2.tVal )
                    _status_flg |= BACT_STFLAG_DODGE_LEFT;
                else
                    _status_flg |= BACT_STFLAG_DODGE_RIGHT;
            }

            if ( arg136_1.isect == 1 && !arg136_2.isect )
                _status_flg |= BACT_STFLAG_DODGE_RIGHT;

            if ( !arg136_1.isect && arg136_2.isect == 1 )
                _status_flg |= BACT_STFLAG_DODGE_LEFT;

            if ( !arg136_1.isect && !arg136_2.isect && arg136.isect == 1 )
                _status_flg |= BACT_STFLAG_DODGE_LEFT;
        }

        float v21 = _mass * 9.80665;

        if ( v21 <= _force )
            v21 = _force;

        float v88;

        if ( _airconst >= 10.0 )
            v88 = _airconst;
        else
            v88 = 10.0;


        ypaworld_arg136 arg136_3;

        arg136_3.vect.x = (_fly_dir.x * 200.0 * _fly_dir_length) / (v21 / v88);

        if ( arg136_3.vect.x < -200.0 )
            arg136_3.vect.x = -200.0;

        if ( arg136_3.vect.x > 200.0 )
            arg136_3.vect.x = 200.0;

        const float groundClearance = GetAiGroundClearance();
        arg136_3.vect.y = groundClearance;

        arg136_3.vect.z = (_fly_dir.z * 200.0 * _fly_dir_length) / (v21 / v88);

        if ( arg136_3.vect.z < -200.0 )
            arg136_3.vect.z = -200.0;

        if ( arg136_3.vect.z > 200.0 )
            arg136_3.vect.z = 200.0;

        arg136_3.stPos = _old_pos;
        arg136_3.flags = 0;

        TraceWorldCollision(&arg136_3);

        if ( arg136_3.isect )
        {
            _target_dir.y = -(1.0 - arg136_3.tVal);
        }
        else
        {
            if ( (!kamikazeRamming && !HasVerticalPursuitTarget()) ||
                 _target_dir.y >= -0.01 )
            {
                if ( _target_dir.y < 0.15 )
                    _target_dir.y = 0.15;
            }
        }

        if ( _status_flg & (BACT_STFLAG_DODGE_LEFT | BACT_STFLAG_DODGE_RIGHT) )
            _target_dir.y = -0.2;

        if ( arg136_3.isect )
        {
            if ( arg136_3.tVal * groundClearance < _radius && _fly_dir.y > 0.0 )
            {
                arg88.pos1 += arg136_3.skel->polygons[arg136_3.polyID].Normal();

                v18++;
            }
        }

        if ( v18 )
        {
            float v29 = v18;

            arg88.pos1 /= v29;

            Recoil(&arg88);
        }
        else
        {
            _status_flg &= ~BACT_STFLAG_LCRASH;
        }

        if ( _target_dir.y != 0.0 )
            _target_dir.normalise();

        float tmpsq = arg136.vect.XZ().length();
        if (isnormal(tmpsq)) // not nullptr, NAN, INF
        {
            if ( _status_flg & BACT_STFLAG_DODGE_LEFT )
            {
                _target_dir.x = -arg136.vect.z / tmpsq;
                _target_dir.z = arg136.vect.x / tmpsq;
            }
            else if ( _status_flg & BACT_STFLAG_DODGE_RIGHT )
            {
                _target_dir.x = arg136.vect.z / tmpsq;
                _target_dir.z = -arg136.vect.x / tmpsq;
            }
        }
        else // emulate watcom div 0.0
        {
            if ( _status_flg & (BACT_STFLAG_DODGE_LEFT | BACT_STFLAG_DODGE_RIGHT) )
            {
                _target_dir.x = 0.0;
                _target_dir.z = 0.0;
            }
        }

        if ( !kamikazeRamming )
            ApplyAiMaxAltitudeAboveGround();

        AI_layer3__sub1(this, arg);

        /*if ( bact->status_flg & BACT_STFLAG_DODGE ) //Unused flag
            bact->fly_dir_length *= 0.95;*/

        // vertical_force_mult scales how strongly the thrust follows the climb or descent slope.
        // 1 (or absent) is the vanilla thrust; the floor is the vanilla minimum, reached on a vertical dive.
        const float verticalForce = GetVerticalForceMult();
        _thraction = std::max((0.85 - _target_dir.y * verticalForce) * _force, -0.15 * _force);
        _thraction = GetActiveDebuffStunTraction(_thraction, false);

        move_msg arg74;
        arg74.flag = 0;
        arg74.field_0 = arg->frameTime / 1000.0;

        Move(&arg74);

        AI_layer3__sub0(this, arg->frameTime);

        bact_arg75 arg75;

        arg75.fperiod = v75;
        arg75.g_time = _clock;

        if ( _secndTtype == BACT_TGT_TYPE_UNIT )
        {
            arg75.target.pbact = _secndT.pbact;
            arg75.prio = 1;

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
            if ( _status_flg & BACT_STFLAG_FIRE )
            {
                setState_msg arg78;
                arg78.unsetFlags = BACT_STFLAG_FIRE;
                arg78.newStatus = BACT_STATUS_NOPE;
                arg78.setFlags = 0;

                SetState(&arg78);
            }

            _status_flg &= ~(BACT_STFLAG_FIGHT_P | BACT_STFLAG_FIGHT_S);
        }
    }
    break;

    case BACT_STATUS_DEAD:
        DeadTimeUpdate(arg);
        break;

    case BACT_STATUS_IDLE:

        if ( _clock - _newtarget_time > 500 )
        {
            _newtarget_time = _clock;

            bact_arg110 arg110;
            arg110.tgType = _secndTtype;
            arg110.priority = 1;

            const int v46 = TargetAssess(&arg110);

            arg110.priority = 0;
            arg110.tgType = _primTtype;
            const int v48 = TargetAssess(&arg110);
            const bool secondaryNeedsAction = v46 == TA_MOVE || v46 == TA_FIGHT;
            const bool primaryNeedsAction = v48 == TA_MOVE || v48 == TA_FIGHT;

            if ( v46 != TA_IGNORE || v48 != TA_IGNORE )
            {
                setTarget_msg arg67;

                if ( v46 == TA_CANCEL )
                {
                    arg67.tgt_type = BACT_TGT_TYPE_NONE;
                    arg67.priority = 1;
                    SetTarget(&arg67);
                }

                if ( v48 == TA_CANCEL )
                {
                    arg67.tgt_type = BACT_TGT_TYPE_CELL;
                    arg67.tgt_pos.x = _position.x;
                    arg67.tgt_pos.z = _position.z;
                    arg67.priority = 0;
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

        if ( _oflags & BACT_OFLAG_LANDONWAIT )
        {
            _thraction = 0;

            if ( _status_flg & BACT_STFLAG_LAND )
            {
                setState_msg arg78;
                arg78.unsetFlags = 0;
                arg78.setFlags = 0;
                arg78.newStatus = BACT_STATUS_IDLE;
                SetState(&arg78);

                MaintainIdleGroundSupport(arg->frameTime);
            }
            else
            {
                bact_arg86 v65;
                v65.field_one = 0;
                v65.field_two = arg->frameTime;

                CrashOrLand(&v65);
            }
        }
        break;

    case BACT_STATUS_CREATE:
        CreationTimeUpdate(arg);
        break;

    case BACT_STATUS_BEAM:
        BeamingTimeUpdate(arg);
        break;
    }
}

bool NC_STACK_ypabact::ApplyUnifiedAICombatDistance(float distance, bool *startedRetreat)
{
    if ( startedRetreat )
        *startedRetreat = false;

    if ( !_unifiedAICombatDistance || !std::isfinite(distance) )
        return false;

    if ( _status_flg & BACT_STFLAG_APPROACH )
    {
        _status_flg &= ~BACT_STFLAG_ATTACK;

        if ( distance >= _ai_retreat_stop_range )
        {
            _status_flg &= ~BACT_STFLAG_APPROACH;
            if ( distance <= _ai_attack_range )
                _status_flg |= BACT_STFLAG_ATTACK;
        }
        else
        {
            _AI_time2 = _clock;
            _AI_time1 = _clock;
        }

        return true;
    }

    if ( distance < _ai_retreat_start_range )
    {
        _status_flg &= ~BACT_STFLAG_ATTACK;
        _status_flg |= BACT_STFLAG_APPROACH;
        _AI_time2 = _clock;
        _AI_time1 = _clock;
        if ( startedRetreat )
            *startedRetreat = true;
        return true;
    }

    if ( distance <= _ai_attack_range )
        _status_flg |= BACT_STFLAG_ATTACK;
    else
        _status_flg &= ~BACT_STFLAG_ATTACK;

    return true;
}
