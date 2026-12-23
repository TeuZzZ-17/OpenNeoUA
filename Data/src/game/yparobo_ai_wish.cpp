// Host station AI wishes, service, troubles, enemy host search, commanders and danger checks.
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
#include "game/host_ai_timing.h"

// Targets wait while the dock is busy: forget those already conquered or explored.
void NC_STACK_yparobo::dropStaleWishes()
{
    const auto sector = [&](int id) { return Common::Point(id % _wrldSectors.x, id / _wrldSectors.x); };

    if ( _roboConqValue && yparobo_func70__sub6__sub4(sector(_roboConqCellID)) <= 0 )
    {
        _roboConqValue = 0;
        _roboConqCellIndex = 0;
        _roboState &= ~ROBOSTATE_READYCONQUER;
    }

    if ( _roboExploreValue && yparobo_func70__sub6__sub1(sector(_roboExploreCellID)) <= 0 )
    {
        _roboExploreValue = 0;
        _roboExploreCellIndex = 0;
        _roboState &= ~ROBOSTATE_READYRECON;
    }
}

void NC_STACK_yparobo::AI_doWish(update_msg *arg)
{
    const auto readiness = [&](int delay, int targetTime, int budget)
    {
        return _roboNewAI ? -delay : delay > 0 ? 0 : HostAI::ClassicReadiness(arg->gTime - targetTime, budget);
    };
    // AI_checkWorld keeps targets of these tasks during a pause only in an emergency.
    const auto urgentReadiness = [&](int delay, int targetTime, int budget)
    {
        return _roboNewAI ? HostAI::Readiness(delay) : HostAI::ClassicReadiness(arg->gTime - targetTime, budget);
    };

    if ( _roboNewAI )
        dropStaleWishes();

    if ( !_roboBuildingDuty )
    {
        int found_time = 0;
        int found = 0;

        if ( _roboState & ROBOSTATE_READYPOWER )
        {
            if ( _roboPowerValue )
            {
                // The opening delay of the level holds; only pauses set by this AI are cut short without power.
                const int ready = _roboPowerPaused ? urgentReadiness(_roboPowerDelay, _roboPowerTime, _roboEpPower)
                                                   : readiness(_roboPowerDelay, _roboPowerTime, _roboEpPower);
                if ( ready > found_time )
                {
                    found = ROBOSTATE_BUILDPOWER;
                    found_time = ready;
                }
            }
        }
        if ( _roboState & ROBOSTATE_READYRADAR )
        {
            if ( _roboRadarValue )
            {
                if ( const int ready = readiness(_roboRadarDelay, _roboRadarTime, _roboEpRadar); ready > found_time )
                {
                    found = ROBOSTATE_BUILDRADAR;
                    found_time = ready;
                }
            }
        }
        if ( _roboState & ROBOSTATE_READYSAFE )
        {
            if ( _roboSafetyValue )
            {
                if ( const int ready = readiness(_roboSafetyDelay, _roboSafetyTime, _roboEpSafety); ready > found_time )
                {
                    found = ROBOSTATE_BUILDSAFE;
                    found_time = ready;
                }
            }
        }
        if ( _roboState & ROBOSTATE_FOUNDPLACE )
        {
            if ( _roboPositionValue )
            {
                if ( HostAI::EmergencyMove(_roboNewAI, _roboState & ROBOSTATE_DANGER, _energy, _energy_max) )
                {
                    found = ROBOSTATE_CHANGEPLACE;
                    found_time = std::numeric_limits<int>::max();
                }
                else if ( const int ready = readiness(_roboPositionDelay, _roboPositionTime, _roboEpChangePlace); ready > found_time )
                {
                    found = ROBOSTATE_CHANGEPLACE;
                    found_time = ready;
                }
            }
        }

        if ( found_time > 0 )
        {
            if ( found == ROBOSTATE_BUILDRADAR )
            {
                _roboRadarValue = 0;
                _roboRadarCellIndex = 0;
                _roboBuildingDuty = ROBOSTATE_BUILDRADAR;
                _roboBuildingCellID = _roboRadarCellID;
                _roboBuildingCell = _roboRadarCell;
                _roboState &= ~ROBOSTATE_READYRADAR;
            }
            else if ( found == ROBOSTATE_BUILDPOWER )
            {
                _roboPowerValue = 0;
                _roboPowerCellIndex = 0;
                _roboBuildingDuty = ROBOSTATE_BUILDPOWER;
                _roboBuildingCellID = _roboPowerCellID;
                _roboState &= ~ROBOSTATE_READYPOWER;
                _roboBuildingCell = _roboPowerCell;
            }
            else if ( found == ROBOSTATE_BUILDSAFE )
            {
                _roboSafetyValue = 0;
                _roboSafetyCellIndex = 0;
                _roboBuildingCellID = _roboSafetyCellID;
                _roboBuildingCell = _roboSafetyCell;
                _roboBuildingDuty = ROBOSTATE_BUILDSAFE;
                _roboState &= ~ROBOSTATE_READYSAFE;
            }
            else if ( found == ROBOSTATE_CHANGEPLACE )
            {
                _roboPositionValue = 0;
                _roboPositionCellIndex = 0;
                _roboBuildingCellID = _roboPositionCellID;
                _roboBuildingCell = _roboPositionCell;
                _roboBuildingDuty = ROBOSTATE_CHANGEPLACE;
                _roboState &= ~ROBOSTATE_FOUNDPLACE;
            }
        }
    }

    if ( !_roboVehicleDuty && !(_roboState & ROBOSTATE_DOCKINUSE) )
    {
        int found_time = 0;
        int found = 0;

        if ( _roboState & ROBOSTATE_READYDEFENSE )
        {
            if ( _roboEnemyValue )
            {
                if ( const int ready = urgentReadiness(_roboEnemyDelay, _roboEnemyTime, _roboEpDefense); ready > found_time )
                {
                    found = ROBOSTATE_BUILDDEFENSE;
                    found_time = ready;
                }
            }
        }

        if ( _roboState & ROBOSTATE_READYCONQUER )
        {
            if ( _roboConqValue )
            {
                if ( const int ready = readiness(_roboConqDelay, _roboConqTime, _roboEpConquer); ready > found_time )
                {
                    found = ROBOSTATE_BUILDCONQUER;
                    found_time = ready;
                }
            }
        }

        if ( _roboState & ROBOSTATE_READYRECON )
        {
            if ( _roboExploreValue )
            {
                if ( const int ready = readiness(_roboExploreDelay, _roboExploreTime, _roboEpRecon); ready > found_time )
                {
                    found = ROBOSTATE_BUILDRECON;
                    found_time = ready;
                }
            }
        }
        if ( _roboState & ROBOSTATE_READYROBO )
        {
            if ( _roboDangerValue )
            {
                if ( const int ready = urgentReadiness(_roboDangerDelay, _roboDangerTime, _roboEpRobo); ready > found_time )
                {
                    found = ROBOSTATE_BUILDROBO;
                    found_time = ready;
                }
            }
        }

        if ( found_time > 0 )
        {
            if ( found == ROBOSTATE_BUILDCONQUER )
            {
                _roboConqValue = 0;
                _roboConqCellIndex = 0;
                _roboVehicleCellID = _roboConqCellID;
                _roboVehicleCell = _roboConqCell;
                _roboVehicleDuty = ROBOSTATE_BUILDCONQUER;
                _roboState &= ~ROBOSTATE_READYCONQUER;
            }
            else if ( found == ROBOSTATE_BUILDDEFENSE )
            {
                _roboVehicleDuty = ROBOSTATE_BUILDDEFENSE;
                _roboEnemyValue = 0;
                _roboVehicleCommandID = _roboEnemyCommandID;
                _roboState &= ~ROBOSTATE_READYDEFENSE;
                _roboVehicleCellID = _roboEnemyCellID;
                _roboVehicleCell = _roboEnemyCell;
            }
            else if ( found == ROBOSTATE_BUILDRECON )
            {
                _roboVehicleDuty = ROBOSTATE_BUILDRECON;
                _roboExploreValue = 0;
                _roboExploreCellIndex = 0;
                _roboVehicleCellID = _roboExploreCellID;
                _roboVehicleCell = _roboExploreCell;
                _roboState &= ~ROBOSTATE_READYRECON;
            }
            else if ( found == ROBOSTATE_BUILDROBO )
            {
                _roboDangerValue = 0;
                _roboVehicleCommandID = _roboDangerCommandID;
                _roboVehicleCellID = _roboDangerCellID;
                _roboVehicleCell = _roboDangerCell;
                _roboVehicleDuty = ROBOSTATE_BUILDROBO;
                _roboState &= ~ROBOSTATE_READYROBO;
            }
        }
    }

    switch (_roboBuildingDuty)
    {
    case ROBOSTATE_BUILDRADAR:
        buildRadar(arg);
        break;

    case ROBOSTATE_BUILDPOWER:
        buildPower(arg);
        break;

    case ROBOSTATE_BUILDSAFE:
        buildSafe(arg);
        break;

    case ROBOSTATE_CHANGEPLACE:
        changePlace();
        break;

    default:
        break;
    }

    if ( _roboSupportDelay > 0 )
        _roboSupportDelay = std::max(0, _roboSupportDelay - arg->frameTime);

    // Support has the lowest priority: only when no other vehicle wish took the dock.
    if ( !_roboVehicleDuty && !(_roboState & ROBOSTATE_DOCKINUSE) )
        buildSupport(arg);

    switch (_roboVehicleDuty)
    {
    case ROBOSTATE_BUILDCONQUER:
        buildConquer();
        break;

    case ROBOSTATE_BUILDDEFENSE:
        buildDefense();
        break;

    case ROBOSTATE_BUILDRECON:
        buildReconnoitre();
        break;

    case ROBOSTATE_BUILDROBO:
        buildRobo();
        break;

    default:
        break;
    }
}

void NC_STACK_yparobo::AI_service(update_msg *arg)
{
    if ( _roboDockUser )
    {
        int v4 = 0;
        for( NC_STACK_ypabact* &node : _kidList )
        {
            if (_roboDockUser == node->_commandID)
            {
                v4 = 1;
                break;
            }
        }

        if ( !v4 )
        {
            _roboDockTime = 0;
            _roboDockUser = 0;
            _roboState &= ~ROBOSTATE_DOCKINUSE;
        }
    }

    if ( _roboDockTime > 0 )
    {
        _roboDockTime -= arg->frameTime;
        if ( _roboDockTime <= 0 )
        {
            _roboDockTime = 0;

            if ( !_roboDockUser )
                _roboState &= ~ROBOSTATE_DOCKINUSE;
        }
    }

    if ( _roboDockTime <= 0 && !_roboDockUser )
        _roboState &= ~ROBOSTATE_DOCKINUSE;
}

void NC_STACK_yparobo::AI_solveTrouble(update_msg *arg)
{
    if ( (float)_energy / (float)_energy_max < 0.2 && (arg->gTime - _roboTestEnemyTime) > 20000 )
    {
        _roboTestEnemyTime = arg->gTime;

        int v3 = (float)_energy / (float)_energy_max < 0.1;

        for (NC_STACK_ypabact* &unit : _kidList )
        {
            if ( unit->HasActivePlayerOrder() || unit->getBACT_inputting() )
                continue;
            if ( unit->_status == BACT_STATUS_NORMAL || unit->_status == BACT_STATUS_IDLE )
            {
                if ( unit->_bact_type != BACT_TYPES_GUN )
                {
                    int v7;

                    if ( v3 )
                    {
                        v7 = 1;
                        unit->_status_flg &= ~BACT_STFLAG_UNUSE;
                    }
                    else
                    {
                        v7 = !(unit->_status_flg & BACT_STFLAG_UNUSE) && !unit->_secndTtype;
                    }

                    float v10 = unit->_position.x - _position.x;
                    float v11 = unit->_position.z - _position.z;

                    if ( (v10 * v10 + v11 * v11) < 4320000.0 && unit->_primTtype == BACT_TGT_TYPE_UNIT && this == unit->_primT.pbact )
                    {
                        if ( v3 )
                        {
                            unit->setBACT_aggression(99);
                            unit->_status_flg &= ~BACT_STFLAG_ESCAPE;
                        }
                        else
                        {
                            unit->setBACT_aggression(60);
                        }
                    }

                    if ( v7 )
                    {
                        setTarget_msg arg67;

                        arg67.tgt_type = BACT_TGT_TYPE_UNIT;
                        arg67.priority = 0;
                        arg67.tgt.pbact = this;

                        unit->SetTarget(&arg67);
                    }
                }
            }
        }
    }
}

void NC_STACK_yparobo::AI_clearAttackerSlots()
{
    if ( _clock - _roboAttackersClearTime > 4000 )
    {
        _roboAttackersClearTime = _clock;
        for ( robo_t1 &ataker : _roboAttackers )
        {
            if ( ataker.field_0 )
            {
                int v6 = 0;
                for (NC_STACK_ypabact* &node : _kidList )
                {
                    if (node->_commandID == ataker.field_0)
                    {
                        v6 = 1;
                        break;
                    }
                }

                if ( !v6 )
                {
                    ataker.field_0 = 0;
                    ataker.field_4 = 0;
                }
            }
        }
    }
}

void NC_STACK_yparobo::searchEnemyRobo()
{
    for (NC_STACK_ypabact* &unit : _world->_unitsList)
    {
        if ( unit->_status != BACT_STATUS_DEAD &&
             unit != this && unit->_bact_type == BACT_TYPES_ROBO && !unit->IsIgnoredByAI() )
        {
            if ( unit->_pSector->IsCanSee(_owner) )
            {
                NC_STACK_ypabact *sel = nullptr;
                float selfl = 0.0;

                for (NC_STACK_ypabact* &kbct : _kidList )
                {
                    if (kbct->_status != BACT_STATUS_DEAD)
                    {
                        float v14 = (kbct->_position.XZ() - unit->_position.XZ()).square();

                        if ( !sel || v14 < selfl )
                        {
                            sel = kbct;
                            selfl = v14;
                        }
                    }
                }

                if ( sel )
                {
                    robo_arg134 v12;

                    v12.field_4 = 6;
                    v12.field_8 = unit->_owner;
                    v12.field_14 = 48;
                    v12.unit = sel;
                    v12.field_C = 0;
                    v12.field_10 = 0;

                    placeMessage(&v12);
                }
            }
        }
    }
}

void NC_STACK_yparobo::usersRoboEnergyCheck()
{
    float v1 = (float)_energy / (float)_energy_max;

    if ( v1 < 0.2 )
    {
        if ( v1 < 0.07 )
            v1 = 0.01;

        robo_arg134 v2;
        v2.field_4 = 40;
        v2.field_C = 0;
        v2.field_10 = 0;
        v2.field_14 = 98;
        v2.field_8 = (v1 * 60000.0 * 5.0);
        v2.unit = this;

        placeMessage(&v2);
    }
}

void NC_STACK_yparobo::checkCommander()
{
    bool userRobo =  (this == _world->getYW_userHostStation());

    float v31;

    for ( NC_STACK_ypabact* &commander : _kidList )
    {
        if ( commander->_status == BACT_STATUS_DEAD )
            continue;

        if ( !userRobo && (commander->HasActivePlayerOrder() || commander->getBACT_inputting()) )
        {
            if ( _roboDockUser == commander->_commandID )
            {
                _roboDockUser = 0;
                _roboDockTime = 0;
                _roboState &= ~(ROBOSTATE_DOCKINUSE | ROBOSTATE_SETDOCKTARGET);
            }
            continue;
        }

        if ( _roboDockUser == commander->_commandID && _roboDockUser )
        {
            InitForce(commander);
            continue;
        }

        if ( commander->_bact_type == BACT_TYPES_GUN )
            continue;

        if ( commander->_status_flg & BACT_STFLAG_ESCAPE )
        {
            if ( commander->GetFightMotivation(&v31) )
            {
                if ( commander->_owner == commander->_pSector->owner && commander->_pSector->energy_power )
                {
                    setTarget_msg arg67;
                    arg67.tgt_type = BACT_TGT_TYPE_CELL;
                    arg67.priority = 0;
                    arg67.tgt_pos = commander->_position;

                    commander->SetTarget(&arg67);
                }

                commander->ChangeEscapeFlag(false);

                if ( userRobo )
                {
                    robo_arg134 arg134;
                    arg134.field_8 = commander->_commandID;
                    arg134.field_4 = 10;
                    arg134.field_10 = 0;
                    arg134.field_C = 0;
                    arg134.unit = commander;
                    arg134.field_14 = 28;

                    placeMessage(&arg134);
                }
            }
            continue;
        }

        if ( commander->GetFightMotivation(&v31) )
        {
            if ( v31 < 0.5 && userRobo )
            {
                bact_arg81 arg81;
                arg81.enrg_sum = 0;
                arg81.enrg_type = 3;

                commander->GetSummary(&arg81);

                int v18 = arg81.enrg_sum;

                arg81.enrg_sum = 0;
                arg81.enrg_type = 5;
                commander->GetSummary(&arg81);

                if ( v18 < arg81.enrg_sum )
                {
                    robo_arg134 arg134;
                    arg134.field_8 = 20000;
                    arg134.field_10 = 0;
                    arg134.field_C = 0;
                    arg134.field_4 = 18;
                    arg134.unit = commander;
                    arg134.field_14 = 42;

                    placeMessage(&arg134);
                }
            }

            if ( !userRobo )
            {
                if ( _clock - _roboAttackersTime > 1000 )
                {
                    for ( robo_t1 &ataker : _roboAttackers )
                    {
                        if ( ataker.field_0 == commander->_commandID)
                        {
                            _roboAttackersTime = _clock;
                            sb_0x4a7010__sub1(commander, &ataker);
                            break;
                        }
                    }
                }
            }
        }
        else
        {
            commander->ChangeEscapeFlag(true);


            commander->_status_flg &= ~(BACT_STFLAG_WAYPOINT | BACT_STFLAG_WAYPOINTCCL);
            commander->_waypoints_count = 0;
            commander->_status_flg &= ~BACT_STFLAG_UNUSE;


            for (NC_STACK_ypabact* &nod : commander->_kidList)
                nod->_status_flg &= ~BACT_STFLAG_UNUSE;

            if ( commander->IsNeedsWaypoints() )
            {
                bact_arg124 arg124;
                arg124.steps_cnt = 32;
                arg124.from = commander->_position.XZ();
                arg124.to = _position.XZ();
                arg124.field_12 = 1;

                // Without a route retreat straight home instead of skipping the other squads.
                if ( commander->PathFinder(&arg124) && arg124.steps_cnt > 1 )
                {
                    arg124.steps_cnt = 32;
                    commander->SetPath(&arg124);

                    commander->_m_cmdID = _commandID;
                    commander->_m_owner = _owner;
                }
                else
                {
                    setTarget_msg arg67;
                    arg67.tgt.pbact = this;
                    arg67.priority = 0;
                    arg67.tgt_type = BACT_TGT_TYPE_UNIT;
                    commander->SetTarget(&arg67);
                }
            }
            else
            {
                setTarget_msg arg67;
                arg67.tgt.pbact = this;
                arg67.tgt_type = BACT_TGT_TYPE_UNIT;
                arg67.priority = 0;
                commander->SetTarget(&arg67);
            }

            if ( userRobo )
            {
                robo_arg134 arg134;
                arg134.field_8 = commander->_commandID;
                arg134.field_10 = 0;
                arg134.field_C = 0;
                arg134.field_4 = 9;
                arg134.unit = commander;
                arg134.field_14 = 40;

                placeMessage(&arg134);

                if ( _world->_isNetGame  )
                {
                    NC_STACK_ypabact *enemy = commander->GetSectorTarget(commander->_cellId);
                    if ( enemy )
                    {
                        uamessage_logmsg logMsg;
                        logMsg.msgID = UAMSG_LOGMSG;
                        logMsg.owner = _owner;
                        logMsg.sender = enemy->_gid;
                        logMsg.senderOwner = enemy->_owner;
                        logMsg.pr1 = 0;
                        logMsg.pr2 = 0;
                        logMsg.pr3 = 0;
                        logMsg.pri = 34;
                        logMsg.id = 19;

                        _world->NetBroadcastMessage(&logMsg, sizeof(logMsg), true);
                    }
                }
            }
            else
            {
                for ( const TBactAttacker &ainf : commander->_attackersList )
                {
                    if (_world->_userRobo->_owner == ainf.attacker->_owner)
                    {
                        NC_STACK_ypabact *realbact = ainf.attacker;
                        if ( realbact->_bact_type == BACT_TYPES_MISSLE ) //If missile
                        {
                            NC_STACK_ypamissile *miss = dynamic_cast<NC_STACK_ypamissile *>(realbact);
                            realbact = miss->GetLauncherBact(); //Get emitter bact
                        }

                        if ( realbact->_host_station != realbact->_parent &&
                             realbact->_parent )
                            realbact = realbact->_parent;

                        robo_arg134 arg134;
                        arg134.field_8 = 0;
                        arg134.field_10 = 0;
                        arg134.field_C = 0;
                        arg134.field_4 = 19;
                        arg134.unit = realbact;
                        arg134.field_14 = 34;
                        placeMessage(&arg134);
                        break;
                    }
                }
            }
        }
    }
}

void NC_STACK_yparobo::checkDanger()
{
    int v11 = 0;
    int v12;

    for(int i = -1; i <= 1; i++)
    {
        for(int j = -1; j <= 1; j++)
        {
            Common::Point pt = _cellId + Common::Point(i, j);

            if ( _world->IsGamePlaySector(pt) )
            {
                for ( NC_STACK_ypabact* &v7 : _world->SectorAt(pt).unitsList )
                {
                    if (v7->_owner != _owner && !v7->IsIgnoredByAI() &&
                        v7->_status != BACT_STATUS_DEAD && (v7->_weapon != -1 || v7->HasMinigun()))
                    {
                        v11 = 1;
                        v12 = v7->_commandID;
                        break;
                    }
                }
            }

        }
    }

    if ( v11 )
    {
        if ( !(_roboState & ROBOSTATE_DANGER) && IsPlayerRobo() )
        {
            robo_arg134 arg134;
            arg134.field_4 = 13;
            arg134.field_8 = v12;
            arg134.field_10 = 0;
            arg134.field_C = 0;
            arg134.unit = this;
            arg134.field_14 = 99;

            placeMessage(&arg134);
        }

        _roboState |= ROBOSTATE_DANGER;
    }
    else
    {
        _roboState &= ~ROBOSTATE_DANGER;
    }
}
