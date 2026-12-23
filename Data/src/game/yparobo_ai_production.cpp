// Host station AI production: vehicle limits and costs, force allocation, conquer/defence/robo/reconnaissance builds.
#include <inttypes.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include "common/log.h"
#include "game/yw.h"
#include "game/yparobo.h"
#include "game/yw_net.h"
#include "fmtlib/printf.h"
#include "system/inivals.h"
#include "common/crashdiag.h"
#include "world/tools.h"
#include <math.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_set>
#include <vector>
#include <limits>
#include "game/yparobo_internal.h"
#include "game/host_ai_timing.h"

bool yparobo_IsActiveProducedVehicle(NC_STACK_ypabact *unit)
{
    return unit &&
           unit->_isGenesisProduced &&
           unit->_status != BACT_STATUS_NOPE &&
           unit->_status != BACT_STATUS_DEAD &&
           !(unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2));
}

int yparobo_CountActiveProducedVehicleRecursive(NC_STACK_ypabact *unit, int owner,
                                                       int vehicleId,
                                                       std::unordered_set<NC_STACK_ypabact *> &visited)
{
    if ( !unit || visited.count(unit) )
        return 0;

    visited.insert(unit);

    int count = 0;

    if ( yparobo_IsActiveProducedVehicle(unit) &&
         unit->_owner == owner &&
         unit->_vehicleID == vehicleId )
    {
        count++;
    }

    for ( NC_STACK_ypabact *kid : unit->GetKidList() )
        count += yparobo_CountActiveProducedVehicleRecursive(kid, owner, vehicleId, visited);

    return count;
}

int yparobo_CountActiveProducedVehicle(NC_STACK_ypaworld *world, int owner, int vehicleId)
{
    if ( !world || vehicleId <= 0 )
        return 0;

    int count = 0;
    std::unordered_set<NC_STACK_ypabact *> visited;

    // _unitsList mostly contains root/major BACTs, while sector cell lists contain
    // many live regular units. Scan both and deduplicate pointers so Genesis
    // production cannot bypass the owner-wide count through hierarchy placement.
    for ( NC_STACK_ypabact *unit : world->_unitsList )
        count += yparobo_CountActiveProducedVehicleRecursive(unit, owner, vehicleId, visited);

    for ( cellArea &cell : world->Sectors() )
    {
        for ( NC_STACK_ypabact *unit : cell.unitsList )
            count += yparobo_CountActiveProducedVehicleRecursive(unit, owner, vehicleId, visited);
    }

    return count;
}

int NC_STACK_ypaworld::GetVehicleProductionLimitRemaining(int owner, int vehicleId)
{
    // This campaign/GEM limit is intentionally disabled in network games.
    if ( _isNetGame )
        return -1;

    if ( owner < 0 || vehicleId <= 0 ||
         (size_t)vehicleId >= _vhclProtos.size() )
        return -1;

    // max_active_at_once is a player campaign/GEM progression limit. AI owners
    // must remain free to produce units regardless of the selected player faction.
    if ( !_userRobo || owner != _userRobo->_owner )
        return -1;

    // Shift+F11 also removes the player's production cap during stress tests.
    // Keep the authored/GEM limit intact so disabling the cheat restores it.
    if (IsDebugHostStationCheatEnabled())
        return -1;

    // Workshop Max Deployable Units: +10 per level, level 9 = unlimited (0).
    int effectiveMax = _vhclProtos[vehicleId].max_active_at_once;
    if ( IsPlasmaCurrencyEnabled() )
        effectiveMax = Workshop::DeployLimit(effectiveMax, GetVehicleLevels(vehicleId).Get(Workshop::Stat::Deploy));
    if ( effectiveMax <= 0 )
        return -1;

    const int activeProduced = yparobo_CountActiveProducedVehicle(this, owner, vehicleId);
    return activeProduced >= effectiveMax ? 0 : effectiveMax - activeProduced;
}

bool NC_STACK_ypaworld::IsVehicleProductionLimitReached(int owner, int vehicleId)
{
    return GetVehicleProductionLimitRemaining(owner, vehicleId) == 0;
}

// The unit limit of a multiplayer map, if it is a hard one.
bool NC_STACK_ypaworld::IsUnitLimitReached(int owner) const
{
    return _isNetGame && !_levelUnitLimitType && _levelUnitLimit <= _countUnitsPerOwner[owner];
}

NC_STACK_ypabact *yparobo_TryCreateGenesisUnit(NC_STACK_yparobo *robo,
                                                       ypaworld_arg146 *arg)
{
    if ( !robo || !arg )
        return nullptr;

    NC_STACK_ypaworld *world = robo->getBACT_pWorld();
    if ( !world || world->IsVehicleProductionLimitReached(robo->_owner, arg->vehicle_id) ||
         world->IsUnitLimitReached(robo->_owner) )
        return nullptr;

    NC_STACK_ypabact *unit = world->ypaworld_func146(arg);
    if (unit) unit->PlaceGenesisAboveTerrain();
    if ( unit && !world->_isNetGame )
    {
        unit->_owner = robo->_owner;
        world->ApplyWorkshopUpgrades(unit);
        unit->_isGenesisProduced = true;
    }

    return unit;
}

vec3d yparobo_FindClearDockSpawnPos(NC_STACK_yparobo *robo, int vehicleId, const vec3d &dockPos)
{
    NC_STACK_ypaworld *world = robo ? robo->getBACT_pWorld() : nullptr;
    if ( !world || vehicleId < 0 || (size_t)vehicleId >= world->GetVhclProtos().size() )
        return dockPos;

    const World::TVhclProto &proto = world->GetVhclProtos().at(vehicleId);
    if ( proto.model_id != BACT_TYPES_TANK && proto.model_id != BACT_TYPES_CAR )
        return dockPos;

    const float minClearance = std::max(proto.radius * 2.2f, 90.0f);
    const float minClearSq = minClearance * minClearance;
    const auto isClear = [&](const vec3d &candidate)
    {
        if ( !world->IsGamePlaySector(World::PositionToSectorID(candidate)) )
            return false;

        for (NC_STACK_ypabact *unit : world->_unitsList)
        {
            if ( !unit || unit->IsDestroyed() || unit->_bact_type == BACT_TYPES_ROBO ||
                 unit->_bact_type == BACT_TYPES_GUN )
                continue;
            const double dx = unit->_position.x - candidate.x;
            const double dz = unit->_position.z - candidate.z;
            if ( dx * dx + dz * dz < minClearSq )
                return false;
        }
        return true;
    };

    if ( isClear(dockPos) )
        return dockPos;

    static constexpr double kPi = 3.14159265358979323846;
    for (int ring = 0; ring < 2; ++ring)
    {
        const double dist = minClearance * (ring == 0 ? 1.0 : 1.7);
        for (int i = 0; i < 8; ++i)
        {
            const double angle = (double)i * (kPi * 0.25);
            const vec3d candidate(dockPos.x + std::cos(angle) * dist,
                                  dockPos.y,
                                  dockPos.z + std::sin(angle) * dist);
            if ( isClear(candidate) )
                return candidate;
        }
    }
    return dockPos;
}

int yparobo_GetVehicleProductionCost(NC_STACK_ypaworld *world, int vehicleId)
{
    if ( !world || vehicleId <= 0 || (size_t)vehicleId >= world->GetVhclProtos().size() )
        return 0;

    return world->GetVhclProtos().at(vehicleId).GetProductionCost();
}

int yparobo_GetUnitProductionCost(NC_STACK_ypabact *unit)
{
    if ( !unit )
        return 0;

    int cost = yparobo_GetVehicleProductionCost(unit->getBACT_pWorld(), unit->_vehicleID);
    return cost > 0 ? cost : unit->_energy_max;
}

void yparobo_AdvanceMimicProductionCost(NC_STACK_ypaworld *world, int vehicleId)
{
    if ( !world || vehicleId <= 0 || (size_t)vehicleId >= world->GetVhclProtos().size() )
        return;

    World::TVhclProto &proto = world->GetVhclProtos().at(vehicleId);
    if ( proto.is_mimic )
        proto.RollMimicProductionCost();
}

// What the station can spend on a vehicle. A fifth of its battery stays untouched, because that
// is also what it lives from. The purse is for attacks on other Host Stations only, unless the
// station is a skilled one; and that one needs the fifth for defenders when it is attacked.
int NC_STACK_yparobo::GetVehicleBudget(bool attack) const
{
    if ( _roboSkilled )
    {
        const float reserve = _roboState & ROBOSTATE_DANGER ? 0.05f : 0.2f;
        return std::max(0, int(_energy - _energy_max * reserve)) + _roboVehicleSpare;
    }

    const int budget = _energy - _energy_max * 0.2;
    return attack ? budget + _roboVehicleSpare : budget;
}

void NC_STACK_yparobo::PayVehicle(int cost, bool attack)
{
    const int spare = attack || _roboSkilled ? std::min(cost, _roboVehicleSpare) : 0;
    _roboVehicleSpare -= spare;
    _energy -= cost - spare;
}

NC_STACK_ypabact *NC_STACK_yparobo::AllocForce(robo_loct1 *arg)
{
    int v72 = 0;
    float v73 = 0.0;

    int v85 = -1;
    int v86 = -1;
    int v87 = -1;

    int v75 = 10000000;
    int v2 = 0;
    int v77 = 0;
    int v82 = -2;
    float v76 = 153600.0;
    NC_STACK_ypabact *selectedCommander = nullptr;
    const auto dispatchIdle = [&]() -> NC_STACK_ypabact * {
        if ( !selectedCommander || selectedCommander->HasActivePlayerOrder() )
            return nullptr;
        if (selectedCommander->IsGroundUnit() && !_world->_isNetGame && ypabact_IsNewAiEnabled() &&
            (arg->tgType == BACT_TGT_TYPE_CELL || arg->tgType == BACT_TGT_TYPE_UNIT))
        {
            const bool routed = arg->tgType == BACT_TGT_TYPE_CELL
                ? sub_4A5A08(selectedCommander, arg->tgt_pos.x, arg->tgt_pos.z)
                : arg->tgt_bact && sub_4A58C0(selectedCommander, arg->tgt_bact);
            if (!routed)
                return nullptr;
        }
        else
        {
            setTarget_msg order;
            order.tgt_pos = arg->tgt_pos;
            order.priority = 0;
            order.tgt.pbact = arg->tgt_bact;
            order.tgt_type = arg->tgType;
            selectedCommander->SetTarget(&order);
        }
        selectedCommander->setBACT_aggression(arg->aggr);
        RememberOrder(selectedCommander, World::PositionToSectorID(arg->tgt_pos));
        selectedCommander->_status_flg &= ~BACT_STFLAG_PLAYER_ORDER;
        if ( _world->CanShareHostUnits(selectedCommander->_host_station, this) )
            AddSubject(selectedCommander);
        if ( _world->CanShareHostUnits(this, _world->_userRobo) )
        {
            robo_arg134 feedback{};
            feedback.unit = selectedCommander;
            const auto *cell = _world->GetSector(World::PositionToSectorID(arg->tgt_pos));
            const bool attack = arg->tgType == BACT_TGT_TYPE_UNIT
                ? arg->tgt_bact && arg->tgt_bact->_owner != _owner
                : cell && cell->owner != _owner;
            feedback.field_4 = attack ? 16 : 15;
            feedback.field_14 = 38;
            placeMessage(&feedback);
        }
        return selectedCommander;
    };

    // Support wishes (job 7) already verified supports < squads; always produce a new
    // support unit instead of reusing or recalling an existing idle support.
    if ( arg->job != 7 )
    {
        const auto considerSquads = [&](NC_STACK_ypabact *host)
        {
            for ( auto *node : host->GetKidList() )
            {
                if ( node->HasActivePlayerOrder() || node->getBACT_inputting() ||
                     (host != this && (node->_status_flg & BACT_STFLAG_WAYPOINT)) )
                    continue;
                if ( node->_status == BACT_STATUS_IDLE &&
                     !(node->_status_flg & (BACT_STFLAG_UNUSE | BACT_STFLAG_ESCAPE)) &&
                     node->_bact_type != BACT_TYPES_GUN )
                {
                    v2++;

                    int v8 = _world->TestVehicle(node->_vehicleID, arg->job, arg->tgt_bact,
                                                 node->GetLiveSupportGenerator() == nullptr);
                    if ( _roboSkilled )
                        v8 = RateVehicle(node->_vehicleID, arg->job, v8);

                    Common::Point tmp = _cellId.AbsDistance( node->_cellId );
                    if ( tmp.x < 2 && tmp.y < 2 )
                        v77 = 1;

                    if ( v8 > -1 && v8 >= v82 )
                    {

                        bact_arg81 arg81;
                        arg81.enrg_type = 1;
                        arg81.enrg_sum = 0;
                        node->GetSummary(&arg81);

                        int v11 = abs(arg81.enrg_sum - arg->energ);
                        int v15 = 0;

                        int v16;

                        if ( v11 )
                            v16 = arg->energ / v11;
                        else
                            v16 = 6;

                        float v78 = (node->_position.XZ() - arg->tgt_pos.XZ()).length();

                        if ( v16 <= 5 )
                        {
                            if ( v11 < v75 )
                            {
                                v15 = 1;
                            }
                        }
                        else if ( v78 < v76 )
                        {
                            v15 = 1;
                        }

                        if ( v8 > v82 || (v8 == v82 && v15) )
                        {
                            v75 = v11;
                            v76 = v78;
                            selectedCommander = node;
                            v82 = v8;
                        }

                    }
                }
            }
        };
        considerSquads(this);
        for ( auto *host : _world->_unitsList )
            if ( _world->CanShareHostUnits(this, host) )
                considerSquads(host);
    }

    if ( !(_roboState & ROBOSTATE_DOCKINUSE) )
    {
        bact_arg81 arg81_2;
        arg81_2.enrg_sum = 0;
        arg81_2.enrg_type = 3;

        GetSummary(&arg81_2);

        v85 = -1;
        v86 = -1;
        v87 = -1;

        v73 = arg81_2.enrg_sum * 0.05 + 1.0;

        int i = 0;
        for ( const World::TVhclProto &proto : _world->GetVhclProtos() )
        {
            if ( proto.model_id != BACT_TYPES_NOPE )
            {
                const int v67 = GetVehicleBudget(_roboState & ROBOSTATE_BUILDROBO);

                if ( (1 << _owner) & proto.disable_enable_bitmask )
                {
                    if ( proto.model_id != BACT_TYPES_ROBO && proto.model_id != BACT_TYPES_GUN && proto.model_id != BACT_TYPES_MISSLE )
                    {
                        int protoCost = proto.GetProductionCost();
                        if ( v67 > ((float)protoCost * v73) &&
                             !_world->IsVehicleProductionLimitReached(_owner, i) )
                        {
                            int v80 = _world->TestVehicle(i, arg->job, arg->tgt_bact);
                            if ( _roboSkilled )
                                v80 = RateVehicle(i, arg->job, v80);

                            int v27 = 0;
                            if ( v2 < (_wrldSectors.x + _wrldSectors.y) / 5 )
                                v27 = 1;

                            if ( _energy < ((float)_energy_max * 0.9) )
                                v27 = 0;

                            if ( _roboState & ROBOSTATE_DOCKINUSE )
                                v27 = 0;

                            if ( v77 )
                                v27 = 0;

                            if ( v80 > -1 && (v80 > v82 || (v80 == v82 && v27)) )
                            {
                                v82 = v80;
                                v87 = v86;
                                v86 = v85;
                                v85 = i;
                            }
                        }
                    }
                }
            }

            i++;
        }
    }

    //there must be switch, but it's originally deleted
    //arg->field_34;

    if ( v85 == -1 && !selectedCommander )
        return nullptr;

    if ( v85 == -1 )
    {
        if ( selectedCommander->_host_station == this && !(_roboState & ROBOSTATE_DOCKINUSE) )
        {
            // Only reinforce an existing idle commander at the dock if it is reasonably
            // close to the Host Station, avoiding cross-map trickle reinforcements.
            const float distToCmd = (selectedCommander->_position.XZ() - _position.XZ()).length();
            if ( !_roboNewAI || distToCmd <= World::CVSectorLength * 3.5f )
            {
                bact_arg81 arg81_3;
                arg81_3.enrg_type = 1;
                arg81_3.enrg_sum = 0;

                selectedCommander->GetSummary(&arg81_3);

                if ( arg81_3.enrg_sum < arg->energ )
                {
                    _roboDockUser = selectedCommander->_commandID;
                    _roboDockEnerg = arg->energ - arg81_3.enrg_sum;
                    v72 = 1;
                }
            }
        }
    }
    else
    {
        int v32 = _clock % 10;
        int v33;

        if ( v32 <= 8 || v87 == -1 )
        {
            if ( v32 <= 5 || v86 == -1 )
                v33 = v85;
            else
                v33 = v86;
        }
        else
        {
            v33 = v87;
        }

        if ( _world->IsVehicleProductionLimitReached(_owner, v33) || _world->IsUnitLimitReached(_owner) )
            return dispatchIdle();

        ypaworld_arg146 arg146;
        arg146.vehicle_id = v33;
        arg146.pos = yparobo_FindClearDockSpawnPos(this, v33, _position + _roboDockPos);

        const int producedUnitCost = yparobo_GetVehicleProductionCost(_world, v33);

        NC_STACK_ypabact *newUnit = yparobo_TryCreateGenesisUnit(this, &arg146);

        if ( !newUnit )
            return nullptr;

        newUnit->_commandID = dword_5B1128;
        dword_5B1128++;

        newUnit->_owner = _owner;
        newUnit->_host_station = this;
        newUnit->InheritActiveStatusFromParent(this);

        int v69 = getBACT_bactCollisions();
        newUnit->setBACT_bactCollisions(v69);

        AddSubject(newUnit);
        if ( _world->_isNetGame )
        {
            newUnit->_gid |= newUnit->_owner << 24;
            newUnit->_commandID |= newUnit->_owner << 24;

            uamessage_newVhcl nvMsg;

            nvMsg.msgID = UAMSG_NEWVHCL;
            nvMsg.owner = newUnit->_owner;
            nvMsg.pos = newUnit->_position;
            nvMsg.type = newUnit->_vehicleID;
            nvMsg.parent = newUnit->_parent->_gid;
            nvMsg.id = newUnit->_gid;
            nvMsg.kind = 1;
            nvMsg.commandID = newUnit->_commandID;

            _world->NetBroadcastMessage(&nvMsg, sizeof(nvMsg), true);
        }

        _roboState |= ROBOSTATE_DOCKINUSE;

        newUnit->setBACT_aggression(60);

        _roboDockUser = newUnit->_commandID;
        _roboDockEnerg = arg->energ - producedUnitCost;

        newUnit->_scale_time = GetHostCreationTime(newUnit);

        _roboDockTime = newUnit->_scale_time + 2000;

        newUnit->ChangeEscapeFlag(false);

        setState_msg arg78;
        arg78.newStatus = BACT_STATUS_CREATE;
        arg78.setFlags = 0;
        arg78.unsetFlags = 0;

        newUnit->SetState(&arg78);


        setTarget_msg arg67;
        arg67.tgt_type = BACT_TGT_TYPE_CELL;
        arg67.priority = 0;
        arg67.tgt_pos.x = _rotation.m20 * World::CVSectorLength * 0.5 + _position.x;
        arg67.tgt_pos.z = _rotation.m22 * World::CVSectorLength * 0.5 + _position.z;

        newUnit->SetTarget(&arg67);

        int v70 = (float)producedUnitCost * v73;

        PayVehicle(v70, _roboState & ROBOSTATE_BUILDROBO);

        selectedCommander = newUnit;
        v72 = 1;
        RememberOrder(newUnit, World::PositionToSectorID(arg->tgt_pos));
        _world->HistoryAktCreate(newUnit);
        yparobo_AdvanceMimicProductionCost(_world, newUnit->_vehicleID);
    }

    if ( v72 )
    {
        _roboState |= (ROBOSTATE_SETDOCKTARGET | ROBOSTATE_DOCKINUSE);
        _roboDockTargetBact = arg->tgt_bact;
        _roboDockTargetType = arg->tgType;
        _roboDockTargetCommandID = arg->command_id;

        _roboDockTargetPos = arg->tgt_pos;
        _roboDockAggr = arg->aggr;

        if ( arg->tgType == BACT_TGT_TYPE_UNIT )
            _roboDockTargetPos = arg->tgt_bact->_position;
    }
    else
        return dispatchIdle();

    return selectedCommander;
}

void NC_STACK_yparobo::buildConquer()
{
    bact_arg92 arg92;
    arg92.field_14 = 2;
    arg92.pos = World::SectorIDToCenterPos3( {_roboVehicleCellID % _wrldSectors.x, _roboVehicleCellID / _wrldSectors.x} );

    GetForcesRatio(&arg92);

    int v20 = (arg92.energ2 - arg92.energ1) * 0.5;

    if ( v20 < 15000 )
        v20 = 15000;

    yw_130arg arg130;
    arg130.pos_x = arg92.pos.x;
    arg130.pos_z = arg92.pos.z;

    _world->GetSectorInfo(&arg130);

    int enrg = 0;
    NC_STACK_ypabact *bestDefender = nullptr;
    int bestDefenderEnergy = -1;

    for ( NC_STACK_ypabact* &cell_unit : arg130.pcell->unitsList )
    {
        if ( _owner != cell_unit->_owner && cell_unit->_owner != 0 &&
             cell_unit->_status != BACT_STATUS_DEAD && !cell_unit->IsIgnoredByAI() &&
             cell_unit->_bact_type != BACT_TYPES_MISSLE )
        {
            if ( cell_unit->_energy > bestDefenderEnergy )
            {
                bestDefenderEnergy = cell_unit->_energy;
                bestDefender = cell_unit;
            }

            if ( !enrg && cell_unit->_bact_type == BACT_TYPES_GUN && (cell_unit->_weapon != -1 || cell_unit->HasMinigun()) )
            {
                NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( cell_unit );
                int a4 = gun->IsRoboGun();

                if ( !a4 )
                {
                    for (NC_STACK_ypabact* &bctt : _world->_unitsList)
                    {
                        if ( bctt->_bact_type == BACT_TYPES_ROBO && bctt->_status != BACT_STATUS_DEAD && cell_unit->_owner == bctt->_owner )
                        {
                            int v6 = bctt->_energy_max / 2;

                            if ( v6 < 120000 )
                                v6 = 120000;

                            enrg = v6;
                            break;
                        }
                    }
                }
            }
        }
    }

    if ( enrg > v20 )
        v20 = enrg;

    if ( _roboSkilled )
        v20 = std::max(v20, GetSquadFor(arg130.pcell->CellId));

    ypaworld_arg136 arg136;
    arg136.stPos = _position + _roboDockPos - vec3d::OY(100.0);
    arg136.vect = vec3d::OY(20000.0);
    arg136.flags = 0;

    _world->ypaworld_func136(&arg136);

    if ( _pSector->height - arg136.isectPos.y >= 50.0 )
    {
        setTarget_msg arg67;
        arg67.tgt_pos.x = _position.x + 200.0;
        arg67.tgt_pos.z = _position.z + 300.0;
        arg67.priority = 0;
        arg67.tgt_type = BACT_TGT_TYPE_CELL_IND;

        SetTarget(&arg67);
    }
    else
    {
        robo_loct1 loct;

        loct.distance = (arg92.pos.XZ() - _position.XZ()).length();
        loct.tgt_pos = arg92.pos.X0Z();

        loct.tgt_bact = bestDefender;

        if ( v20 <= 20000 )
            loct.energ = 20000;
        else
            loct.energ = v20;

        loct.tgType = BACT_TGT_TYPE_CELL;

        if ( _roboVehicleCell->PurposeType == cellArea::PT_POWERSTATION )
            loct.aggr = 49;
        else
            loct.aggr = 60;

        loct.forbidden = 1;
        loct.want = 32;
        loct.good = 130;
        loct.bad = 0;
        loct.job = 6;
        if ( bestDefender )
        {
            switch ( bestDefender->_bact_type )
            {
            case BACT_TYPES_TANK:
            case BACT_TYPES_CAR:
                loct.job = 2;
                break;
            case BACT_TYPES_FLYER:
            case BACT_TYPES_UFO:
                loct.job = 3;
                break;
            case BACT_TYPES_ROBO:
                loct.job = 1;
                break;
            default:
                loct.job = 4;
                break;
            }
        }

        AllocForce(&loct);

        if ( _roboNewAI )
            _roboConqDelay = HostAI::Cooldown(_roboTimeScale, _roboEpConquer);

        _roboVehicleDuty = 0;
    }
}

void NC_STACK_yparobo::buildDefense()
{
    setTarget_msg arg132;
    arg132.priority = _roboVehicleCommandID;

    if ( yparobo_func132(&arg132) )
    {
        bact_arg81 arg81;
        arg81.enrg_sum = 0;
        arg81.enrg_type = 1;

        arg132.tgt.pbact->GetSummary(&arg81);

        int v18 = arg81.enrg_sum / 2;

        if ( v18 < 15000 )
            v18 = 15000;

        bool isStaticTurret = false;
        if ( arg132.tgt.pbact->_bact_type == BACT_TYPES_GUN && (arg132.tgt.pbact->_weapon != -1 || arg132.tgt.pbact->HasMinigun()) )
        {
            NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( arg132.tgt.pbact );
            int a4 = gun->IsRoboGun();

            if ( !a4 )
            {
                isStaticTurret = true;
                for (NC_STACK_ypabact* &node : _world->_unitsList)
                {
                    if ( node->_bact_type == BACT_TYPES_ROBO && node->_status != BACT_STATUS_DEAD && arg132.tgt.pbact->_owner == node->_owner )
                    {
                        int v4 = node->_energy_max / 2;

                        if ( v4 < 120000 )
                            v4 = 120000;

                        v18 = v4;
                        break;
                    }
                }
            }
        }

        ypaworld_arg136 arg136;
        arg136.stPos = _position + _roboDockPos - vec3d::OY(100.0);
        arg136.vect = vec3d::OY(20000.0);
        arg136.flags = 0;

        _world->ypaworld_func136(&arg136);

        if ( _pSector->height - arg136.isectPos.y >= 50.0 )
        {
            arg132.tgt_pos.x = _position.x + 200.0;
            arg132.tgt_pos.z = _position.z + 300.0;
            arg132.priority = 0;
            arg132.tgt_type = BACT_TGT_TYPE_CELL_IND;

            SetTarget(&arg132);
        }
        else
        {
            robo_loct1 loct;
            loct.distance = (arg132.tgt.pbact->_position.XZ() - _position.XZ()).length();
            loct.tgt_pos = arg132.tgt.pbact->_position;

            int v9 = v18;
            if ( _roboNewAI )
            {
                if ( !isStaticTurret && v9 >= 40000 )
                    v9 = 40000;
                else if ( isStaticTurret )
                    v9 = std::min(v9, std::max(120000, _energy_max / 2));
            }

            loct.energ = v9;
            loct.tgType = BACT_TGT_TYPE_UNIT;
            loct.tgt_bact = arg132.tgt.pbact;
            loct.command_id = _roboVehicleCommandID;
            loct.aggr = 60;

            if ( arg132.tgt.pbact->_bact_type != BACT_TYPES_TANK && arg132.tgt.pbact->_bact_type != BACT_TYPES_CAR )
            {
                loct.bad = 2;
                loct.want = 32;
                loct.good = 852;
                loct.forbidden = 129;
            }
            else
            {
                loct.want = 32;
                loct.good = 578;
                loct.bad = 256;
                loct.forbidden = 1;
            }

            switch ( arg132.tgt.pbact->_bact_type )
            {
            case BACT_TYPES_TANK:
            case BACT_TYPES_CAR:
                loct.job = 2;
                break;

            case BACT_TYPES_FLYER:
            case BACT_TYPES_UFO:
                loct.job = 3;
                break;

            default:
                loct.job = 4;
                break;
            }

            AllocForce(&loct);

            if ( _roboNewAI )
                _roboEnemyDelay = HostAI::Cooldown(_roboTimeScale, _roboEpDefense);

            _roboVehicleDuty = 0;
        }
    }
    else
    {
        _roboVehicleDuty = 0;
    }
}

void NC_STACK_yparobo::buildRobo()
{
    setTarget_msg arg132;
    arg132.priority = _roboVehicleCommandID;
    if ( yparobo_func132(&arg132) )
    {
        ypaworld_arg136 arg136;
        arg136.stPos = _position + _roboDockPos - vec3d::OY(100.0);
        arg136.vect = vec3d::OY(20000.0);
        arg136.flags = 0;

        _world->ypaworld_func136(&arg136);

        if ( _pSector->height - arg136.isectPos.y >= 50.0 )
        {
            arg132.tgt_pos.x = _position.x + 200.0;
            arg132.tgt_pos.z = _position.z + 300.0;
            arg132.tgt_type = BACT_TGT_TYPE_CELL_IND;
            arg132.priority = 0;
            SetTarget(&arg132);
        }
        else
        {
            robo_loct1 loct;
            loct.distance = (arg132.tgt.pbact->_position.XZ() - _position.XZ()).length();
            loct.tgt_pos = arg132.tgt.pbact->_position;

            int v6 = arg132.tgt.pbact->_energy_max / 2;
            if ( v6 < 120000 )
                v6 = 120000;

            loct.energ = v6;
            loct.tgType = BACT_TGT_TYPE_UNIT;
            loct.tgt_bact = arg132.tgt.pbact;
            loct.command_id = _roboVehicleCommandID;
            loct.aggr = 60;
            loct.want = 32;
            loct.good = 852;
            loct.bad = 2;
            loct.forbidden = 1;
            loct.job = 1;
            _roboState |= ROBOSTATE_BUILDROBO;

            NC_STACK_ypabact *force = AllocForce(&loct);
            _roboState &= ~ROBOSTATE_BUILDROBO;
            if ( force )
            {
                if ( _roboDockUser == force->_commandID )
                    _roboState |= ROBOSTATE_USEVHCLPARTS;

                for ( robo_t1 &ataker : _roboAttackers )
                {
                    if ( !ataker.field_0 )
                    {
                        ataker.field_0 = force->_commandID;
                        ataker.field_4 = arg132.tgt.pbact->_commandID;
                        break;
                    }
                }
            }

            if ( _roboNewAI )
                _roboDangerDelay = HostAI::Cooldown(_roboTimeScale, _roboEpRobo);

            _roboVehicleDuty = 0;
        }
    }
    else
    {
        _roboVehicleDuty = 0;
    }
}

// One support unit for every squad on own land that has none yet. Paced by the level's
// defence effort (robo_ep_defense): 0 = this Host Station never builds supports.
void NC_STACK_yparobo::buildSupport(update_msg *arg)
{
    (void)arg;
    if ( _roboSupportDelay > 0 || !_roboEpDefense )
        return;

    int squads = 0;
    int supports = 0;
    for (NC_STACK_ypabact *unit : _kidList)
    {
        if ( unit->_status == BACT_STATUS_DEAD || unit->_status == BACT_STATUS_BEAM ||
             (unit->_status_flg & BACT_STFLAG_DEATH1) ||
             unit->_bact_type == BACT_TYPES_GUN || unit->_bact_type == BACT_TYPES_MISSLE )
            continue;
        if ( unit->IsActiveSupportUnit() ||
             (unit->_status == BACT_STATUS_CREATE &&
              _world->IsSupportVehicleProto(unit->GetRuntimeVehicleID())) )
            ++supports;
        else if ( unit->_pSector && unit->_pSector->owner == _owner )
            ++squads;
    }
    if ( supports >= squads )
        return;

    robo_loct1 loct;
    loct.tgt_pos = _position;
    loct.energ = 10;
    loct.aggr = 60;
    loct.forbidden = 0;
    loct.want = 1024;
    loct.good = 9;
    loct.job = 7;
    loct.tgType = BACT_TGT_TYPE_CELL;
    loct.bad = 32;
    loct.distance = 0;
    loct.tgt_bact = nullptr;
    loct.command_id = 0;
    if ( AllocForce(&loct) )
        _roboSupportDelay = HostAI::Cooldown(_roboTimeScale / 6, _roboEpDefense);
    else
        _roboSupportDelay = 3000;
}

void NC_STACK_yparobo::buildReconnoitre()
{
    ypaworld_arg136 arg136;
    arg136.stPos = _position + _roboDockPos - vec3d::OY(100.0);
    arg136.vect = vec3d::OY(20000.0);
    arg136.flags = 0;

    _world->ypaworld_func136(&arg136);

    if ( _pSector->height - arg136.isectPos.y >= 50.0 )
    {
        setTarget_msg arg67;
        arg67.tgt_pos.x = _position.x + 200.0;
        arg67.tgt_pos.z = _position.z + 300.0;
        arg67.tgt_type = BACT_TGT_TYPE_CELL_IND;
        arg67.priority = 0;

        SetTarget(&arg67);
    }
    else
    {
        robo_loct1 loct;
        loct.tgt_pos = World::SectorIDToCenterPos3( {_roboVehicleCellID % _wrldSectors.x, _roboVehicleCellID / _wrldSectors.x} );

        loct.energ = 10;
        loct.aggr = 25;
        loct.forbidden = 0;
        loct.want = 1024;
        loct.good = 9;
        loct.job = 5;
        loct.tgType = BACT_TGT_TYPE_CELL;
        loct.bad = 32;
        loct.distance = (loct.tgt_pos.XZ() - _position.XZ()).length();
        loct.tgt_bact = nullptr;

        NC_STACK_ypabact *force = AllocForce(&loct);

        if ( force )
            force->_aggr = 25;

        if ( _roboNewAI )
            _roboExploreDelay = HostAI::Cooldown(_roboTimeScale, _roboEpRecon);

        _roboVehicleDuty = 0;
    }
}
