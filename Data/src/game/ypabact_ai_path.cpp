// AI groups and routes: group reorganisation, target waypoints, target assessment and path finding.
#include <algorithm>
#include <queue>
#include "game/ypabact_internal.h"
#include "game/ypabact_ai_parts.h"

NC_STACK_ypabact *sb_0x493984__sub1(NC_STACK_ypabact *bact)
{
    vec3d v12;

    if ( bact->_primTtype == BACT_TGT_TYPE_CELL )
        v12 = bact->_primTpos;
    else if ( bact->_primTtype == BACT_TGT_TYPE_UNIT )
        v12 = bact->_primT.pbact->_position;
    else
        return nullptr;

    float v14 = 215040.0;

    NC_STACK_ypabact *new_leader = nullptr;

    for ( NC_STACK_ypabact* &kid_unit : bact->_kidList )
    {
        if ( kid_unit->_status != BACT_STATUS_DEAD && !kid_unit->ShouldHideFromStrategicUI() )
        {
            int a4 = kid_unit->getBACT_inputting();

            if ( !a4 )
            {

                float v17 = (v12.XZ() - kid_unit->_position.XZ()).length();

                if ( !new_leader || (kid_unit->_bact_type != BACT_TYPES_UFO && v14 > v17) || (new_leader->_bact_type == BACT_TYPES_UFO && (kid_unit->_bact_type != BACT_TYPES_UFO || v14 > v17 )) )
                {
                    new_leader = kid_unit;
                    v14 = v17;
                }
            }
        }
    }
    return new_leader;
}

NC_STACK_ypabact *sb_0x493984__sub0(NC_STACK_ypabact *bact)
{
    float tmp = 0.0;
    NC_STACK_ypabact *new_leader = nullptr;

    for ( NC_STACK_ypabact* &kid_unit : bact->_kidList )
    {
        if ( kid_unit->_status != BACT_STATUS_DEAD && !kid_unit->ShouldHideFromStrategicUI() )
        {
            float v10;
            if ( kid_unit->_bact_type == BACT_TYPES_UFO )
            {
                v10 = 0.0;
            }
            else
            {
                float v8 = 1.0 - ( (bact->_position.XZ() - kid_unit->_position.XZ()).length() / 110400.0);
                v10 = (float)kid_unit->_energy / (float)kid_unit->_energy_max + v8;
            }

            if ( !new_leader || tmp < v10 )
            {
                new_leader = kid_unit;
                tmp = v10;
            }
        }
    }

    return new_leader;
}

NC_STACK_ypabact *sb_0x493984(NC_STACK_ypabact *bact, int a2)
{
    if ( !bact->_kidList.empty() )
    {
        NC_STACK_ypabact *new_leader = nullptr;

        if (a2)
            new_leader = sb_0x493984__sub1(bact);
        else
            new_leader = sb_0x493984__sub0(bact);

        if (!new_leader)
        {
            for ( NC_STACK_ypabact *kid : bact->_kidList )
            {
                if ( kid->_status != BACT_STATUS_DEAD && !kid->ShouldHideFromStrategicUI() )
                {
                    new_leader = kid;
                    break;
                }
            }
        }

        if (!new_leader)
            return nullptr;

        if (new_leader->_bact_type != BACT_TYPES_UFO || bact->_bact_type == BACT_TYPES_UFO ||
            std::none_of(bact->_kidList.begin(), bact->_kidList.end(), [](NC_STACK_ypabact *k) {
                return k->_status != BACT_STATUS_DEAD && !k->ShouldHideFromStrategicUI() && k->_bact_type != BACT_TYPES_UFO;
            }) )
        {
            bact->_host_station->AddSubject(new_leader);

            new_leader->CopyTargetOf(bact);

            for ( World::RefBactList::iterator it = bact->_kidList.begin(); it != bact->_kidList.end(); )
            {
                NC_STACK_ypabact *kid_unit = *it;
                it++;

                if ( kid_unit->ShouldHideFromStrategicUI() )
                    continue;

                new_leader->AddSubject(kid_unit);

                kid_unit->CopyTargetOf(new_leader);
            }
            new_leader->_commandID = bact->_commandID;
            return new_leader;
        }

    }
    return nullptr;
}

void NC_STACK_ypabact::sub_493480(NC_STACK_ypabact *bact2, int mode)
{
    if ( _world->_isNetGame )
    {
        static uamessage_reorder ordMsg;

        ordMsg.comm = bact2->_gid;
        ordMsg.num = 0;
        ordMsg.commID = bact2->_commandID;

        for ( NC_STACK_ypabact* &bct : bact2->_kidList )
        {
            if ( bct->ShouldHideFromStrategicUI() )
                continue;

            if ( ordMsg.num < 500 )
            {
                ordMsg.units[ordMsg.num] = bct->_gid;
                ordMsg.num++;
            }
        }

        ordMsg.owner = _owner;
        ordMsg.sz = (char *)&ordMsg.units[ordMsg.num] - (char *)&ordMsg;
        ordMsg.mode = mode;
        ordMsg.msgID = UAMSG_REORDER;

        _world->NetBroadcastMessage(&ordMsg, ordMsg.sz, true);
    }
}

void NC_STACK_ypabact::ReorganizeGroup(bact_arg109 *arg)
{
    if ( arg->field_4 && arg->field_4->ShouldHideFromStrategicUI() )
        return;

    switch ( arg->field_0 )
    {
    case 1:
        if ( arg->field_4 )
        {
            if ( arg->field_4->_status == BACT_STATUS_DEAD )
            {
                ypa_log_out("ORG_NEWCHIEF: Dead master\n");
            }
            else if ( arg->field_4 != _parent && arg->field_4 != this )
            {
                _commandID = arg->field_4->_commandID;
                _aggr = arg->field_4->_aggr;

                arg->field_4->AddSubject(this);

                for ( World::RefBactList::iterator it = _kidList.begin(); it != _kidList.end(); )
                {
                    NC_STACK_ypabact *kid = *it;
                    it++;

                    if ( kid->ShouldHideFromStrategicUI() )
                        continue;

                    kid->_aggr = arg->field_4->_aggr;
                    kid->_commandID = arg->field_4->_commandID;

                    arg->field_4->AddSubject(kid);

                    kid->CopyTargetOf(arg->field_4);
                }

                CopyTargetOf(arg->field_4);
                sub_493480(arg->field_4, 1);
            }
        }
        break;

    case 2:
        if ( _host_station != _parent || arg->field_4 != this )
        {
            if ( _status == BACT_STATUS_DEAD )
            {
                ypa_log_out("ORG_BECOMECHIEF dead vehicle\n");
            }
            else
            {
                if ( _host_station != _parent && _host_station )
                    _host_station->AddSubject(this);

                if ( arg->field_4 )
                {
                    CopyTargetOf(arg->field_4);

                    _aggr = arg->field_4->_aggr;
                    _commandID = arg->field_4->_commandID;

                    AddSubject(arg->field_4);

                    for ( World::RefBactList::iterator it = arg->field_4->_kidList.begin(); it != arg->field_4->_kidList.end(); )
                    {
                        NC_STACK_ypabact *kid = *it;
                        it++;

                        if ( kid->ShouldHideFromStrategicUI() )
                            continue;

                        AddSubject(kid);
                        kid->_aggr = arg->field_4->_aggr;

                        kid->CopyTargetOf(this);
                    }

                    _commandID = arg->field_4->_commandID;
                    sub_493480(this, 2);
                }
                else
                {
                    if ( _host_station != _parent && _host_station )
                    {
                        int a4 = _host_station->getROBO_commCount();

                        _commandID = a4;

                        _host_station->setROBO_commCount(a4 + 1);
                    }
                    sub_493480(this, 2);
                }
            }
        }
        break;

    case 3:
        if ( _status == BACT_STATUS_DEAD )
        {
            ypa_log_out("ORG_NEWCOMMAND: dead vehicle\n");
        }
        else if (_host_station)
        {

            if ( _host_station == _parent )
            {
                NC_STACK_ypabact *v14 = sb_0x493984(this, 0);

                if ( v14 )
                    sub_493480(v14, 13);
            }
            else
            {
                _host_station->AddSubject(this);
            }

            int a4 = _host_station->getROBO_commCount();
            _commandID = a4;

            if (_world->_isNetGame)
                _commandID |= _owner << 24;

            _host_station->setROBO_commCount(a4 + 1);
            sub_493480(this, 3);
        }
        break;

    case 4:
        if ( arg->field_4->ShouldHideFromStrategicUI() )
            break;

        if ( arg->field_4->IsParentMyRobo() )
        {
            NC_STACK_ypabact *v19 = sb_0x493984(arg->field_4, 0);

            if ( v19 )
                sub_493480(v19, 14);
        }

        AddSubject(arg->field_4);

        arg->field_4->_commandID = _commandID;

        arg->field_4->CopyTargetOf(this);
        sub_493480(this, 4);
        break;

    case 6:
    {
        int a4 = getBACT_inputting();

        if ( !a4 )
        {
            NC_STACK_ypabact *v21 = sb_0x493984(this, 1);

            if ( v21 )
            {
                v21->AddSubject(this);
                v21->_commandID = _commandID;

                sub_493480(v21, 6);
            }
        }
    }
    break;

    default:
        break;
    }
}

void NC_STACK_ypabact::DoTargetWaypoint()
{
    if ( ( _position.XZ() - _primTpos.XZ() ).length() >= 300.0 )
        return;

    const int waypointCapacity = sizeof(_waypoints) / sizeof(_waypoints[0]);
    if ( _waypoints_count <= 0 || _waypoints_count > waypointCapacity ||
            _current_waypoint < 0 || _current_waypoint >= _waypoints_count )
    {
        _waypoints_count = 0;
        _current_waypoint = 0;
        _m_owner = 0;
        _m_cmdID = 0;
        _status_flg &= ~(BACT_STFLAG_WAYPOINT | BACT_STFLAG_WAYPOINTCCL);
        return;
    }

    if ( !(_status_flg & BACT_STFLAG_WAYPOINTCCL) )
    {
        setTarget_msg arg67;

        if ( _current_waypoint < _waypoints_count - 1 )
        {
            _current_waypoint++;

            arg67.tgt_type = BACT_TGT_TYPE_CELL_IND;
            arg67.priority = 0;
            arg67.tgt_pos = _waypoints[ _current_waypoint ];

            SetTarget(&arg67);
        }

        if ( _current_waypoint >= _waypoints_count - 1 )
        {
            if ( _m_cmdID )
            {
                NC_STACK_ypabact *v9 = _world->FindBactByCmdOwn(_m_cmdID, _m_owner);

                // Capture the Flag: the thief himself and not his squad's leader, seen or not.
                NC_STACK_ypabact *thief = _world->ArenaThiefOf(_owner);
                const bool hunting = thief && thief->_commandID == _m_cmdID && thief->_owner == _m_owner;
                if ( hunting )
                    v9 = thief;

                if ( v9 )
                {
                    if ( hunting || v9->_pSector->IsCanSee(_owner) )
                    {
                        arg67.tgt.pbact = v9;
                        arg67.tgt_type = BACT_TGT_TYPE_UNIT;
                        arg67.priority = 0;

                        SetTarget(&arg67);
                    }
                }
            }

            _m_owner = 0;
            _m_cmdID = 0;
            _status_flg &= ~(BACT_STFLAG_WAYPOINT | BACT_STFLAG_WAYPOINTCCL);
        }
    }
    else
    {

        _current_waypoint++;

        int v5 = _current_waypoint;

        if ( _current_waypoint >= _waypoints_count )
        {
            _current_waypoint = 0;
            v5 = 0;
        }

        setTarget_msg arg67;

        arg67.tgt_type = BACT_TGT_TYPE_CELL_IND;
        arg67.priority = 0;
        arg67.tgt_pos = _waypoints[ v5 ];

        SetTarget(&arg67);
    }
}

bool NC_STACK_ypabact::HasActivePlayerOrder() const
{
    if ( !(_status_flg & BACT_STFLAG_PLAYER_ORDER) )
        return false;
    if ( _status_flg & BACT_STFLAG_WAYPOINT )
        return true;
    if ( _primTtype == BACT_TGT_TYPE_UNIT )
        return _primT.pbact && !_primT.pbact->IsDestroyed() &&
               (_primT.pbact->_owner != _owner || _status != BACT_STATUS_IDLE);
    return _primTtype == BACT_TGT_TYPE_CELL &&
           (_status != BACT_STATUS_IDLE ||
            (_primT.pcell && (_primT.pcell->owner != _owner ||
             (_primTpos.XZ() - _position.XZ()).length() >= 560.0)));
}

size_t NC_STACK_ypabact::TargetAssess(bact_arg110 *arg)
{
    bool primTgtDone = false;
    bool primTgtNear = false;

    if ( arg->tgType == BACT_TGT_TYPE_FRMT
         &&
        (_primTtype == BACT_TGT_TYPE_FRMT || _secndTtype == BACT_TGT_TYPE_FRMT) )
        return TA_MOVE;

    if ( arg->tgType == BACT_TGT_TYPE_NONE)
        return TA_IGNORE;

    if ( _primTtype == BACT_TGT_TYPE_CELL )
    {
        if ( (_position.XZ() - _primTpos.XZ()).length() < 1800.0 )
            primTgtNear = true;

        if ( _owner == _primT.pcell->owner )
            primTgtDone = true;
    }

    if ( _primTtype == BACT_TGT_TYPE_UNIT )
    {
        if ( (_position.XZ() - _primT.pbact->_position.XZ()).length() < 1800.0 )
            primTgtNear = true;

        if ( _owner == _primT.pbact->_owner )
            primTgtDone = true;
    }

    if ( arg->tgType == BACT_TGT_TYPE_UNIT )
    {
        NC_STACK_ypabact *enemy = nullptr;
        bool isSecTgt = false;
        int aggr = 0;

        if ( arg->priority == 1 )
        {
            enemy = _secndT.pbact;
            isSecTgt = true;
            aggr = 50;
        }
        else if ( arg->priority == 0)
        {
            enemy = _primT.pbact;
            isSecTgt = false;
            aggr = 25;
        }

        if ( enemy )
        {
            if ( enemy->_owner != _owner && enemy->_owner != World::OWNER_0 &&
                 ypabact_GetDebuffTargetLoad(this, enemy) < 0 )
                return isSecTgt ? TA_CANCEL : TA_IGNORE;

            if ( enemy->_owner != _owner && enemy->IsIgnoredByAI() )
                return TA_CANCEL;

            float enemyDistance = (enemy->_position.XZ() - _position.XZ()).length();

            if ( !enemy->_pSector->IsCanSee(_owner) && !_world->ArenaIsThiefOf(enemy, _owner) )
                return TA_CANCEL;

            if ( _aggr >= 100 )
            {
                if ( isSecTgt && enemyDistance > 2160.0 )
                    return TA_CANCEL;

                return TA_FIGHT;
            }

            if ( enemy->_owner == 0 || enemy->_owner == _owner )
            {
                if ( enemyDistance < 300.0 )
                    return TA_IGNORE;

                return TA_MOVE;
            }

            if ( _status_flg & BACT_STFLAG_ESCAPE )
            {
                if ( !primTgtNear )
                    return TA_CANCEL;

                return TA_FIGHT;
            }

            if ( _aggr < aggr )
            {
                if ( primTgtNear && primTgtDone )
                    return TA_FIGHT;

                return TA_CANCEL;
            }

            if ( !isSecTgt || _bact_type == BACT_TYPES_GUN )
                return TA_FIGHT;

            if ( enemyDistance > 2160.0 )
                return TA_CANCEL;

            vec3d tgtPos;

            if ( IsParentMyRobo() )
            {

                if ( _primTtype == BACT_TGT_TYPE_CELL )
                    tgtPos = _primTpos;
                else if ( _primTtype == BACT_TGT_TYPE_UNIT )
                    tgtPos = _primT.pbact->_position;
                else
                    tgtPos = _position;
            }
            else if ( _parent )
            {
                if ( _parent->_primTtype == BACT_TGT_TYPE_CELL )
                    tgtPos = _parent->_primTpos;
                else if ( _parent->_primTtype == BACT_TGT_TYPE_UNIT )
                    tgtPos = _parent->_primT.pbact->_position;
                else
                    tgtPos = _position;
            }

            if ( (tgtPos.XZ() - _position.XZ()).length() > 3600.0 )
            {
                int v28 = 0;

                for( const TBactAttacker &ainf : _secndT.pbact->_attackersList )
                {
                    if ( ainf.attacker->_secndTtype == BACT_TGT_TYPE_UNIT &&
                         ainf.attacker->_secndT.pbact == _secndT.pbact &&
                         ainf.attacker->_owner == _owner )
                        v28++;

                    if ( v28 > 2 )
                        break;
                }

                if ( v28 > 2 )
                    return TA_CANCEL;
            }
            return TA_FIGHT;
        }
    }
    else if ( arg->tgType == BACT_TGT_TYPE_CELL )
    {
        cellArea *pCell = nullptr;
        vec2d cellPos;
        bool isSecTgt = false;
        int aggr = 0;

        if ( _secndTtype == BACT_TGT_TYPE_CELL )
        {
            pCell = _secndT.pcell;
            cellPos = _sencdTpos.XZ();

            aggr = 75;
            isSecTgt = true;
        }
        else if ( _primTtype == BACT_TGT_TYPE_CELL )
        {
            pCell = _primT.pcell;
            cellPos = _primTpos.XZ();

            aggr = 25;
            isSecTgt = false;
        }

        if ( (_status_flg & BACT_STFLAG_WAYPOINT) && !isSecTgt )
        {
            DoTargetWaypoint();
            return TA_MOVE;
        }

        if ( !pCell )
            return TA_IGNORE;

        int cellEnergy = pCell->GetEnergy();

        float cellDistance = (_position.XZ() - cellPos).length();
        const float arriveDist = (pCell->PurposeType == cellArea::PT_POWERSTATION ||
                                  (pCell->SectorType == 1 && cellEnergy > 0))
                                 ? 560.0f : 300.0f;

        // Stopping the first arrivals on the perimeter creates a wall for
        // their squad. Use the free space inside an ordinary friendly goal,
        // never requiring a tank to push through a parked ally or a wall.
        if (cellDistance < arriveDist && cellDistance > 100 && !isSecTgt &&
            pCell->owner == _owner && pCell->SectorType != 1 && cellEnergy <= 0 &&
            pCell->PurposeType != cellArea::PT_POWERSTATION && IsGroundUnit() &&
            _status == BACT_STATUS_NORMAL && ypabact_IsNewAiEnabled())
        {
            vec2d forward = cellPos - _position.XZ();
            forward.normalise();
            bool clear = forward.dot(_rotation.AxisZ().XZ()) > 0.7;
            const double radius = GetCollisionBroadRadius();
            const double advance = cellDistance - 100.0;
            for (auto *other : pCell->unitsList)
            {
                if (!clear) break;
                if (!other || other == this || !other->IsGroundUnit() || other->IsDestroyed()) continue;
                const vec2d delta = other->_position.XZ() - _position.XZ();
                const double along = delta.dot(forward);
                const double gap = radius + other->GetCollisionBroadRadius();
                if (along > 0 && along < advance + gap && fabs(delta.cross(forward)) < gap)
                    clear = false;
            }
            if (clear)
            {
                ypaworld_arg136 ray;
                ray.stPos = _position;
                ray.vect = vec3d(forward.x,0,forward.y) * (advance + radius);
                ray.flags = 0;
                _world->ypaworld_func149(&ray);
                if (!ray.isect) return TA_MOVE;
            }
        }

        if ( _aggr >= 100 )
        {
            if ( cellEnergy <= 0 && pCell->owner == _owner )
            {
                if ( cellDistance < arriveDist )
                    return TA_IGNORE;

                return TA_MOVE;
            }

            return TA_FIGHT;
        }

        if ( cellDistance >= arriveDist )
        {
            if ( _owner != pCell->owner )
            {
                if ( (_status_flg & BACT_STFLAG_ESCAPE) || _aggr < aggr )
                    return TA_CANCEL;

                return TA_FIGHT;
            }

            if ( isSecTgt )
                return TA_CANCEL;

            return TA_MOVE;
        }

        if ( _owner == pCell->owner )
        {
            if ( isSecTgt )
                return TA_CANCEL;

            return TA_IGNORE;
        }

        if ( (_status_flg & BACT_STFLAG_ESCAPE) || _aggr < aggr )
            return TA_CANCEL;

        return TA_FIGHT;
    }

    return TA_IGNORE;
}

size_t NC_STACK_ypabact::PathFinder(bact_arg124 *arg)
{
    //path find for ground units (tank & car)
    int maxsteps = arg->steps_cnt;

    for (cellArea &cll : _world->_cells)
    {
        cll.pf_flags = 0;
        cll.cost_to_this = 0;
        cll.cost_to_target = 0;
        cll.pf_treeup= nullptr;
    }

    cellArea *target_pcell = _world->GetSector( World::PositionToSectorID( arg->to ) );
    cellArea *start_pcell = _world->GetSector( World::PositionToSectorID( arg->from ) );
    if (!start_pcell || !target_pcell || maxsteps <= 0)
    {
        arg->steps_cnt = 0;
        return 0;
    }

    const bool safeTurns = !_world->_isNetGame && ypabact_IsNewAiEnabled();
    const auto blocked = [&](const cellArea *cell) {
        if (cell->addit_cost >= 100)
            return true;
        if (cell->SectorType != 1 || cell == target_pcell)
            return false;
        const auto &lego = _world->_legoArray[_world->GetLegoBld(cell, 0, 0)];
        return lego.UseCollisionSkelet != lego.CollisionSkelet;
    };

    if ( target_pcell == start_pcell )
    {
        arg->steps_cnt = 1;
        arg->waypoints[0].x = arg->to.x;
        arg->waypoints[0].z = arg->to.y;
        return 1;
    }

    struct PfEntry
    {
        float f;
        cellArea *cell;
        bool operator>(const PfEntry &o) const { return f > o.f; }
    };
    std::priority_queue<PfEntry, std::vector<PfEntry>, std::greater<PfEntry>> openList;

    start_pcell->pf_flags |= CELL_PFLAGS_IN_CLST;

    cellArea *current_pcell = start_pcell;

    int v23 = Common::ABS(target_pcell->CellId.x - current_pcell->CellId.x);
    int v24 = Common::ABS(target_pcell->CellId.y - current_pcell->CellId.y);

    float sq2 = sqrt(2.0);

    current_pcell->cost_to_target = Common::MIN(v23, v24) * sq2 + Common::ABS(v23 - v24);
    current_pcell->cost_to_this = 0;
    while ( 1 )
    {

        for(int dx = -1; dx <= 1; dx++)
        {
            for(int dz = -1; dz <= 1; dz++)
            {
                if ( dx == 0.0 && dz == 0.0 )
                    continue;

                Common::Point currentSec = current_pcell->CellId;
                Common::Point t = currentSec + Common::Point(dx, dz);

                if ( _world->IsGamePlaySector(t) )
                {
                    cellArea *cell_tzx = _world->GetSector(t);

                    if ( cell_tzx->pf_flags & CELL_PFLAGS_IN_CLST )
                        continue;

                    if (fabs(current_pcell->height - cell_tzx->height) >= 500.0 )
                        continue;

                    if (blocked(cell_tzx))
                        continue;

                    if ( dx != 0 && dz != 0)
                    {
                        cellArea *cell_tz = _world->GetSector(currentSec.x, t.y);
                        cellArea *cell_tx = _world->GetSector(t.x, currentSec.y);

                        // An off-centre hull can enter either flank of a diagonal.
                        if (safeTurns && (blocked(cell_tz) || blocked(cell_tx)))
                            continue;

                        if ( fabs(current_pcell->height - cell_tzx->height) > 300.0
                                || fabs(current_pcell->height - cell_tz->height) > 300.0
                                || fabs(current_pcell->height - cell_tx->height) > 300.0
                                || fabs(cell_tz->height - cell_tx->height) > 300.0
                                || fabs(cell_tzx->height - cell_tz->height) > 300.0
                                || fabs(cell_tzx->height - cell_tx->height) > 300.0)
                            continue;
                    }

                    float new_cost_to_this = sqrt(POW2(dx) + POW2(dz)) + cell_tzx->addit_cost + current_pcell->cost_to_this;

                    int v40 = Common::ABS(target_pcell->CellId.x - t.x);
                    int v41 = Common::ABS(target_pcell->CellId.y - t.y);

                    float new_cost_to_target = Common::MIN(v40, v41) * sq2 + Common::ABS(v40 - v41);

                    if ( (cell_tzx->pf_flags & CELL_PFLAGS_IN_OLST)
                            && new_cost_to_this + new_cost_to_target >= cell_tzx->cost_to_this + cell_tzx->cost_to_target )
                        continue;

                    cell_tzx->cost_to_this = new_cost_to_this;
                    cell_tzx->cost_to_target = new_cost_to_target;
                    cell_tzx->pf_treeup = current_pcell;
                    cell_tzx->pf_flags |= CELL_PFLAGS_IN_OLST;
                    openList.push({new_cost_to_this + new_cost_to_target, cell_tzx});
                }
            }
        }

        current_pcell = nullptr;
        while ( !openList.empty() )
        {
            cellArea *cand = openList.top().cell;
            openList.pop();
            if ( !(cand->pf_flags & CELL_PFLAGS_IN_CLST) )
            {
                current_pcell = cand;
                break;
            }
        }

        if ( !current_pcell )
        {
            arg->steps_cnt = 0;
            return 0;
        }

        current_pcell->pf_flags &= ~CELL_PFLAGS_IN_OLST;
        current_pcell->pf_flags |= CELL_PFLAGS_IN_CLST;

        if ( current_pcell == target_pcell )
            break;
    }

    std::stack<cellArea *> pathCells;

    cellArea *iter_cell = target_pcell;

    while(iter_cell)
    {
        pathCells.push(iter_cell);
        iter_cell = iter_cell->pf_treeup;
    }

    cellArea *curcell = pathCells.top();
    pathCells.pop();

    cellArea *nextcell = pathCells.top();

    int v61 = nextcell->CellId.x - curcell->CellId.x;
    int v62 = nextcell->CellId.y - curcell->CellId.y;

    int step_id = 0;

    while ( !pathCells.empty() )
    {
        if ( maxsteps <= 1 || nextcell == target_pcell)
        {
            arg->waypoints[ step_id ].x = arg->to.x;
            arg->waypoints[ step_id ].z = arg->to.y;
            break;
        }

        curcell = nextcell;

        pathCells.pop();
        nextcell = pathCells.top();

        if ( nextcell->CellId.x - curcell->CellId.x != v61 || nextcell->CellId.y - curcell->CellId.y != v62 )
        {
            float tx, tz;

            if ( Common::ABS(v61) < Common::ABS(v62) )
            {
                if ( v61 > 0 )
                {
                    tz = 0.0;
                    tx = -200.0;
                }
                else
                {
                    tz = 0.0;
                    tx = 200.0;
                }
            }
            else
            {
                if ( v62 > 0 )
                {
                    tz = 200.0;
                    tx = 0.0;
                }
                else
                {
                    tz = -200.0;
                    tx = 0.0;
                }
            }

            v61 = nextcell->CellId.x - curcell->CellId.x;
            v62 = nextcell->CellId.y - curcell->CellId.y;

            arg->waypoints[ step_id ] = World::SectorIDToCenterPos3(curcell->CellId);
            if (!safeTurns)
                arg->waypoints[ step_id ] += vec3d(tx, 0.0, tz);
            maxsteps--;
            step_id++;
        }
    }

    arg->steps_cnt = step_id + 1;
    return 1;
}

void NC_STACK_ypabact::SetKidsPath(int beginWp)
{
    for (NC_STACK_ypabact* &kidunit : _kidList)
    {
        if ( kidunit->ShouldHideFromStrategicUI() )
            continue;

        kidunit->_waypoints_count = _waypoints_count;
        kidunit->_current_waypoint = beginWp;

        kidunit->_status_flg |= BACT_STFLAG_WAYPOINT;

        if ( _status_flg & BACT_STFLAG_WAYPOINTCCL )
            kidunit->_status_flg |= BACT_STFLAG_WAYPOINTCCL;
        else
            kidunit->_status_flg &= ~BACT_STFLAG_WAYPOINTCCL;

        for (int i = 0; i < 32; i++)
        {
            kidunit->_waypoints[i] = _waypoints[i];
        }
    }
}

size_t NC_STACK_ypabact::SetPath(bact_arg124 *arg)
{
    // path find caller for ground squads
    int maxsteps = arg->steps_cnt;

    if ( arg->field_12 >= 2 || arg->field_12 != 1 )
        return 0; //may be 1   CHECK IT

    if ( !PathFinder(arg) )
        return 0;

    if (IsGroundUnit() && !_world->_isNetGame && ypabact_IsNewAiEnabled())
    {
        // A replacement order must not resume a previous patrol or unit chase.
        _status_flg &= ~(BACT_STFLAG_WAYPOINT | BACT_STFLAG_WAYPOINTCCL);
        _current_waypoint = _waypoints_count = 0;
        _m_cmdID = _m_owner = 0;
    }

    setTarget_msg arg67;
    if ( arg->steps_cnt <= 1 )
    {
        arg67.tgt_pos.x = arg->to.x;
        arg67.tgt_pos.z = arg->to.y;
    }
    else
    {
        for (int i = 0; i < arg->steps_cnt; i++)
        {
            _waypoints[i] = arg->waypoints[i];
        }

        _status_flg |= BACT_STFLAG_WAYPOINT;

        _current_waypoint = 0;
        _waypoints_count = arg->steps_cnt;

        SetKidsPath(0);

        arg67.tgt_pos.x = arg->waypoints[0].x;
        arg67.tgt_pos.z = arg->waypoints[0].z;
    }

    arg67.tgt_type = BACT_TGT_TYPE_CELL;
    arg67.priority = 0;
    SetTarget(&arg67);

    for (NC_STACK_ypabact* &kidunit : _kidList)
    {
        if ( kidunit->ShouldHideFromStrategicUI() )
            continue;

        if ( (kidunit->_bact_type == BACT_TYPES_CAR || kidunit->_bact_type == BACT_TYPES_TANK) && _pSector != kidunit->_pSector )
        {
            bact_arg124 arg125;
            arg125.steps_cnt = maxsteps;
            arg125.from = kidunit->_position.XZ();
            arg125.to = arg->to;
            arg125.field_12 = arg->field_12;

            kidunit->SetPath(&arg125);
        }
    }

    return 1;
}

bool NC_STACK_ypabact::IsNeedsWaypoints() const
{
    if (IsGroundUnit())
        return true;

    for (NC_STACK_ypabact* const &unit : _kidList)
    {
        if (unit->IsGroundUnit())
            return true;
    }

    return false;
}

void NC_STACK_ypabact::CleanAttackersTarget()
{
    for(auto it = _attackersList.begin();
        it != _attackersList.end();
        it = _attackersList.erase(it))
    {
        NC_STACK_ypabact *attacker = it->attacker;

        if ( attacker->_primTtype == BACT_TGT_TYPE_UNIT &&
             attacker->_primT.pbact == this )
        {
            attacker->_primT.pbact = nullptr;
            attacker->_primTtype = BACT_TGT_TYPE_NONE;
            attacker->_assess_time = 0;
        }

        if ( attacker->_secndTtype == BACT_TGT_TYPE_UNIT &&
             attacker->_secndT.pbact == this )
        {
            attacker->_secndT.pbact = nullptr;
            attacker->_secndTtype = BACT_TGT_TYPE_NONE;
            attacker->_assess_time = 0;
        }
    }
}

void NC_STACK_ypabact::DeleteAttacker(NC_STACK_ypabact *bact, int tgtType)
{
    _attackersList.remove( TBactAttacker(tgtType, bact) );
}

void NC_STACK_ypabact::AddAttacker(NC_STACK_ypabact *bact, int tgtType)
{
    _attackersList.push_back(TBactAttacker(tgtType, bact));
}

bool NC_STACK_ypabact::IsIgnoredByAI() const
{
    // Attached guns/modules inherit their carrier's debug exclusion.
    if ( (_debugIgnoredByAI && System::IniConf::IsGameNewDebugEnabled()) ||
         (_world && _world->IsSpectatorBact(this)) )
        return true;

    return (_isUnitGunChild || _isDummy || _bact_type == BACT_TYPES_GUN) &&
           _parent && _parent != this &&
           _parent->IsIgnoredByAI();
}
