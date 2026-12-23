// NC_STACK_yparobo core: host station Init, parameters, forces, beam updates and collisions. The AI and the player-specific behaviour live in yparobo_ai.cpp and yparobo_player.cpp
// (shared helpers: yparobo_internal.h).
// Split from this file:
//   yparobo_life.cpp - Host station user layer, movement, unit guns, death, energy interaction and renewal
//   yparobo_props.cpp - Host station dead-time update, command lookups, prototype setup, property getters/setters and constructor
//   shared declarations: yparobo_parts.h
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
#include "game/yparobo_parts.h"

int dword_5B1128 = 1;
robo_t2 stru_5B0628[100];
int dword_515138[8];

size_t NC_STACK_yparobo::Init(IDVList &stak)
{
    if ( !NC_STACK_ypabact::Init(stak) )
        return 0;

    _roboEpConquer = 30;
    _roboEpDefense = 90;
    _roboEpRadar = 30;
    _roboEpPower = 50;
    _roboEpSafety = 50;
    _roboEpRecon = 80;
    _roboEpChangePlace = 100;
    _roboWFlags = 0;
    _roboFillMode = 15;

    for( auto& it : stak )
    {
        IDVPair &val = it.second;

        if ( !val.Skip )
        {
            switch (val.ID)
            {
            case BACT_ATT_INPUTTING:
                setBACT_inputting(val.Get<bool>());
                break;

            case ROBO_ATT_EP_CONQUER:
                setROBO_epConquer(val.Get<int32_t>());
                break;

            case ROBO_ATT_EP_DEFENSE:
                setROBO_epDefense(val.Get<int32_t>());
                break;

            case ROBO_ATT_EP_RADAR:
                setROBO_epRadar(val.Get<int32_t>());
                break;

            case ROBO_ATT_EP_POWER:
                setROBO_epPower(val.Get<int32_t>());
                break;

            case ROBO_ATT_EP_SAFETY:
                setROBO_epSafety(val.Get<int32_t>());
                break;

            case ROBO_ATT_BATT_VEHICLE:
                setROBO_battVehicle(val.Get<int32_t>());
                break;

            case ROBO_ATT_BATT_BEAM:
                setROBO_battBeam(val.Get<int32_t>());
                break;

            case ROBO_ATT_FILL_MODE:
                setROBO_fillMode(val.Get<int32_t>());
                break;

            case ROBO_ATT_WAIT_SWAY:
                setROBO_waitSway( val.Get<int32_t>() );
                break;

            case ROBO_ATT_WAIT_ROTATE:
                setROBO_waitRotate( val.Get<int32_t>() );
                break;

            case ROBO_ATT_EP_CHANGEPLACE:
                setROBO_epChangeplace(val.Get<int32_t>());
                break;

            case ROBO_ATT_EP_RECONNOITRE:
                setROBO_epReconnoitre(val.Get<int32_t>());
                break;

            case ROBO_ATT_EP_ROBO:
                setROBO_epRobo(val.Get<int32_t>());
                break;

            case ROBO_ATT_VIEWANGLE:
                setROBO_viewAngle(val.Get<int32_t>());
                break;

            case ROBO_ATT_SAFDELAY:
                setROBO_safDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_POWDELAY:
                setROBO_powDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_RADDELAY:
                setROBO_radDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_CPLDELAY:
                setROBO_cplDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_DEFDELAY:
                setROBO_defDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_CONDELAY:
                setROBO_conDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_ROBDELAY:
                setROBO_robDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_RECDELAY:
                setROBO_recDelay(val.Get<int32_t>());
                break;

            default:
                break;
            }
        }
    }

    _bact_type = BACT_TYPES_ROBO;

    return 1;
}

size_t NC_STACK_yparobo::Deinit()
{
    return NC_STACK_ypabact::Deinit();
}

size_t NC_STACK_yparobo::SetParameters(IDVList &stak)
{
    NC_STACK_ypabact::SetParameters(stak);

    for( auto& it : stak )
    {
        IDVPair &val = it.second;

        if ( !val.Skip )
        {
            switch (val.ID)
            {
            case BACT_ATT_INPUTTING:
                setBACT_inputting(val.Get<bool>());
                break;

            case ROBO_ATT_PROTO:
                setROBO_proto(val.Get<World::TRoboProto *>());
                break;

            case ROBO_ATT_EP_CONQUER:
                setROBO_epConquer(val.Get<int32_t>());
                break;

            case ROBO_ATT_EP_DEFENSE:
                setROBO_epDefense(val.Get<int32_t>());
                break;

            case ROBO_ATT_EP_RADAR:
                setROBO_epRadar(val.Get<int32_t>());
                break;

            case ROBO_ATT_EP_POWER:
                setROBO_epPower(val.Get<int32_t>());
                break;

            case ROBO_ATT_EP_SAFETY:
                setROBO_epSafety(val.Get<int32_t>());
                break;

            case ROBO_ATT_COMM_COUNT:
                setROBO_commCount(val.Get<int32_t>());
                break;

            case ROBO_ATT_BATT_VEHICLE:
                setROBO_battVehicle(val.Get<int32_t>());
                break;

            case ROBO_ATT_BATT_BEAM:
                setROBO_battBeam(val.Get<int32_t>());
                break;

            case ROBO_ATT_FILL_MODE:
                setROBO_fillMode(val.Get<int32_t>());
                break;

            case ROBO_ATT_WAIT_SWAY:
                setROBO_waitSway( val.Get<int32_t>() );
                break;

            case ROBO_ATT_WAIT_ROTATE:
                setROBO_waitRotate( val.Get<int32_t>() );
                break;

            case ROBO_ATT_EP_CHANGEPLACE:
                setROBO_epChangeplace(val.Get<int32_t>());
                break;

            case ROBO_ATT_EP_RECONNOITRE:
                setROBO_epReconnoitre(val.Get<int32_t>());
                break;

            case ROBO_ATT_EP_ROBO:
                setROBO_epRobo(val.Get<int32_t>());
                break;

            case ROBO_ATT_VIEWANGLE:
                setROBO_viewAngle(val.Get<int32_t>());
                break;

            case ROBO_ATT_SAFDELAY:
                setROBO_safDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_POWDELAY:
                setROBO_powDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_RADDELAY:
                setROBO_radDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_CPLDELAY:
                setROBO_cplDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_DEFDELAY:
                setROBO_defDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_CONDELAY:
                setROBO_conDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_ROBDELAY:
                setROBO_robDelay(val.Get<int32_t>());
                break;

            case ROBO_ATT_RECDELAY:
                setROBO_recDelay(val.Get<int32_t>());
                break;

            default:
                break;
            }
        }
    }

    return 1;
}

void NC_STACK_yparobo::sub_4A9F24(NC_STACK_ypabact *unit)
{
    if ( _roboState & ROBOSTATE_SETDOCKTARGET )
    {
        setTarget_msg arg67;
        arg67.tgt_type = _roboDockTargetType;
        arg67.priority = 0;
        arg67.tgt.pbact = _roboDockTargetBact;
        arg67.tgt_pos.x = _roboDockTargetPos.x;
        arg67.tgt_pos.z = _roboDockTargetPos.z;

        if ( arg67.tgt_type == BACT_TGT_TYPE_UNIT )
        {
            arg67.priority = _roboDockTargetCommandID;

            if ( yparobo_func132(&arg67) )
            {
                // Capture the Flag: the thief himself and not his squad's leader, seen or not.
                NC_STACK_ypabact *thief = _world->ArenaThiefOf(_owner);
                if ( thief && thief->_commandID == _roboDockTargetCommandID )
                    arg67.tgt.pbact = thief;
                else if ( !arg67.tgt.pbact->_pSector->IsCanSee(_owner) )
                {
                    arg67.tgt_type = BACT_TGT_TYPE_CELL;
                    arg67.tgt_pos.x = _roboDockTargetPos.x;
                    arg67.tgt_pos.z = _roboDockTargetPos.z;

                    _roboDockAggr = 50;
                }
            }
            else
            {
                arg67.tgt_type = BACT_TGT_TYPE_CELL;
                arg67.tgt_pos.x = unit->_position.x;
                arg67.tgt_pos.z = unit->_position.z;
            }
            arg67.priority = 0;
        }

        if ( unit->_status != BACT_STATUS_DEAD )
        {
            bact_arg124 arg124;
            arg124.from = unit->_position.XZ();

            if ( arg67.tgt_type == BACT_TGT_TYPE_UNIT )
            {
                arg124.to = arg67.tgt.pbact->_position.XZ();
            }
            else
            {
                arg124.to = arg67.tgt_pos.XZ();
            }

            arg124.field_12 = 1;
            arg124.steps_cnt = 32;

            const bool routeGround = unit->IsGroundUnit() && !_world->_isNetGame && ypabact_IsNewAiEnabled();
            if ( unit->IsNeedsWaypoints() && unit->SetPath(&arg124) )
            {
                if ( arg67.tgt_type == BACT_TGT_TYPE_UNIT )
                {
                    unit->_m_cmdID = arg67.tgt.pbact->_commandID;
                    unit->_m_owner = arg67.tgt.pbact->_owner;
                }
            }
            else if (routeGround)
            {
                // No route from the dock. Release the squad for another order.
                arg67.tgt_type = BACT_TGT_TYPE_NONE;
                unit->SetTarget(&arg67);
                for (auto *kid : unit->_kidList)
                    if (kid->IsGroundUnit())
                        kid->SetTarget(&arg67);
            }
            else
            {
                unit->SetTarget(&arg67);
            }
        }

        _roboState &= ~ROBOSTATE_SETDOCKTARGET;
        if ( _world->CanShareHostUnits(this, _world->_userRobo) &&
             arg67.tgt_type != BACT_TGT_TYPE_NONE )
        {
            const auto *cell = _world->GetSector(World::PositionToSectorID(arg67.tgt_pos));
            const bool attack = arg67.tgt_type == BACT_TGT_TYPE_UNIT
                ? arg67.tgt.pbact->_owner != _owner : cell && cell->owner != _owner;
            robo_arg134 feedback{};
            feedback.unit = unit;
            feedback.field_4 = attack ? 16 : 15;
            feedback.field_14 = 38;
            placeMessage(&feedback);
        }
    }

    unit->setBACT_aggression(_roboDockAggr);
    _roboDockCnt = 0;
    _roboDockUser = 0;
    _roboDockTime = 2000;
    _roboState &= ~ROBOSTATE_USEVHCLPARTS;
}

void NC_STACK_yparobo::InitForce(NC_STACK_ypabact *unit)
{
    if ( _roboDockTime > 0 )
        return;

    if ( _roboDockEnerg <= 0 )
    {
        sub_4A9F24(unit);
        return;
    }

    int v6 = _energy - _energy_max * 0.2;

    if ( _roboState & ROBOSTATE_USEVHCLPARTS )
        v6 += _roboVehicleSpare;

    bact_arg81 arg81;
    arg81.enrg_type = 3;
    arg81.enrg_sum = 0;

    GetSummary(&arg81);

    NC_STACK_ypabact *newUnit = nullptr;

    int unitCost = yparobo_GetUnitProductionCost(unit);
    int v23 = (arg81.enrg_sum * 0.05 + 1.0) * (float)unitCost;

    if ( v6 > (signed int)v23 )
    {
        ypaworld_arg146 arg146;
        arg146.vehicle_id = unit->_vehicleID;
        arg146.pos = yparobo_FindClearDockSpawnPos(this, unit->_vehicleID, _position + _roboDockPos);

        newUnit = yparobo_TryCreateGenesisUnit(this, &arg146);
    }

    if ( !newUnit )
    {
        sub_4A9F24(unit);
        return;
    }

    newUnit->_status = BACT_STATUS_CREATE;
    newUnit->_owner = _owner;
    newUnit->_commandID = unit->_commandID;
    newUnit->_host_station = this;
    newUnit->InheritActiveStatusFromParent(this);

    int v20 = getBACT_bactCollisions();
    newUnit->setBACT_bactCollisions(v20);

    unit->AddSubject(newUnit);

    setTarget_msg arg67;
    arg67.tgt_type = BACT_TGT_TYPE_CELL;
    arg67.priority = 0;
    arg67.tgt_pos.x = _position.x + _rotation.m20 * World::CVSectorLength * 0.5;
    arg67.tgt_pos.z = _position.z + _rotation.m22 * World::CVSectorLength * 0.5;
    newUnit->SetTarget(&arg67);

    if ( _world->_isNetGame )
    {
        newUnit->_gid |= newUnit->_owner << 24;

        uamessage_newVhcl nvMsg;
        nvMsg.msgID = UAMSG_NEWVHCL;
        nvMsg.owner = newUnit->_owner;
        nvMsg.pos = newUnit->_position;
        nvMsg.type = newUnit->_vehicleID;
        nvMsg.parent = newUnit->_parent->_gid;
        nvMsg.id = newUnit->_gid;
        nvMsg.kind = 2;
        nvMsg.commandID = unit->_commandID;

        _world->NetBroadcastMessage(&nvMsg, sizeof(nvMsg), true);
    }

    if ( _roboState & ROBOSTATE_USEVHCLPARTS )
    {
        if ( v23 > _roboVehicleSpare )
        {
            _energy -= v23 - _roboVehicleSpare;
            _roboVehicleSpare = 0;
        }
        else
        {
            _roboVehicleSpare -= v23;
        }
    }
    else
    {
        _energy -= v23;
    }

    _roboDockEnerg -= unitCost;

    setState_msg arg78;
    arg78.setFlags = 0;
    arg78.unsetFlags = 0;
    arg78.newStatus = BACT_STATUS_CREATE;
    newUnit->SetState(&arg78);

    newUnit->_scale_time = GetHostCreationTime(newUnit);
    _roboDockTime = newUnit->_scale_time + 2000;
    _roboDockCnt++;

    _world->HistoryAktCreate(newUnit);
    yparobo_AdvanceMimicProductionCost(_world, newUnit->_vehicleID);
}

int NC_STACK_yparobo::sub_4A5A08(NC_STACK_ypabact *bact, float a2, float a3)
{
    int v5 = 0;
    if ( bact->_bact_type == BACT_TYPES_TANK || bact->_bact_type == BACT_TYPES_CAR )
    {
        v5 = 1;
    }
    else
    {
        for ( NC_STACK_ypabact* &node : bact->_kidList )
        {
            if (node->_bact_type == BACT_TYPES_TANK || node->_bact_type == BACT_TYPES_CAR)
            {
                v5 = 1;
                break;
            }
        }
    }

    if ( v5 )
    {
        bact_arg124 arg125;
        arg125.steps_cnt = 32;
        arg125.from = bact->_position.XZ();
        arg125.to = vec2d(a2, a3);
        arg125.field_12 = 1;
        if ( !bact->SetPath(&arg125) )
            return 0;
    }
    else
    {
        setTarget_msg arg67;
        arg67.tgt_pos.x = a2;
        arg67.tgt_pos.z = a3;
        arg67.tgt_type = BACT_TGT_TYPE_CELL;
        arg67.priority = 0;
        bact->SetTarget(&arg67);
    }
    return 1;
}

int NC_STACK_yparobo::sub_4A58C0(NC_STACK_ypabact *bact, NC_STACK_ypabact *bact2)
{
    int v5 = 0;
    if ( bact->_bact_type == BACT_TYPES_TANK || bact->_bact_type == BACT_TYPES_CAR )
    {
        v5 = 1;
    }
    else
    {
        for ( NC_STACK_ypabact* &node : bact->_kidList )
        {
            if (node->_bact_type == BACT_TYPES_TANK || node->_bact_type == BACT_TYPES_CAR)
            {
                v5 = 1;
                break;
            }
        }
    }

    if ( v5 )
    {
        bact_arg124 arg124;
        arg124.steps_cnt = 32;
        arg124.from = bact->_position.XZ();
        arg124.to = bact2->_position.XZ();
        arg124.field_12 = 1;

        if ( !bact->PathFinder(&arg124) )
            return 0;

        if ( arg124.steps_cnt > 1 )
        {
            arg124.steps_cnt = 32;
            bact->SetPath(&arg124);

            bact->_m_cmdID = bact2->_commandID;
            bact->_m_owner = bact2->_owner;
            return 1;
        }
    }

    setTarget_msg arg67;
    arg67.tgt.pbact = bact2;
    arg67.priority = 0;
    arg67.tgt_type = BACT_TGT_TYPE_UNIT;
    bact->SetTarget(&arg67);
    return 1;
}

void NC_STACK_yparobo::sb_0x4a7010__sub1__sub0(NC_STACK_ypabact *unit1, NC_STACK_ypabact *unit2)
{
    for (int i = -1; i <= 1; i++)
    {
        for (int j = -1; j <= 1; j++)
        {
            Common::Point pt = unit1->_cellId + Common::Point(i, j);

            if ( _world->IsGamePlaySector(pt) )
            {
                cellArea &pcell = _world->SectorAt(pt);

                if ( pcell.owner == unit1->_owner && pcell.PurposeType == cellArea::PT_POWERSTATION )
                {
                    vec2d xy = World::SectorIDToCenterPos2(pt);
                    sub_4A5A08(unit2, xy.x, xy.y);

                    unit2->setBACT_aggression(25);
                    return;
                }

                if ( pcell.IsCanSee(unit2->_owner) )
                {
                    for( NC_STACK_ypabact* &v10 : pcell.unitsList )
                    {
                        if ( v10->_bact_type == BACT_TYPES_GUN && unit1->_owner == v10->_owner && v10->_status != BACT_STATUS_DEAD )
                        {
                            NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( v10 );

                            if ( !gun->IsRoboGun() )
                            {
                                if ( v10->IsParentMyRobo() )
                                    sub_4A58C0(unit2, v10);
                                else if (v10->_parent)
                                    sub_4A58C0(unit2, v10->_parent);

                                unit2->setBACT_aggression(25);
                                return;
                            }
                        }
                    }
                }
            }
        }
    }

    if ( unit1->_pSector->IsCanSee(unit2->_owner) )
    {
        sub_4A58C0(unit2, unit1);

        unit2->setBACT_aggression(25);
    }
    else
    {
        vec2d xy = World::SectorIDToCenterPos2( unit1->_cellId );

        sub_4A5A08(unit2, xy.x, xy.y);

        unit2->setBACT_aggression(50);
    }
}

void NC_STACK_yparobo::sb_0x4a7010__sub1(NC_STACK_ypabact *unit, robo_t1 *rbt)
{
    NC_STACK_ypabact *foundBact = nullptr;

    if (unit->_parent->_kidRef)
    {
        for(NC_STACK_ypabact* &nod : *unit->_parent->_kidRef.PList())
        {
            if ( nod->_commandID == rbt->field_4 )
            {
                foundBact = nod;
                break;
            }
        }
    }

    if ( foundBact )
    {
        if ( unit->_primTtype == BACT_TGT_TYPE_UNIT )
        {
            if ( unit->_primT.pbact->_bact_type == BACT_TYPES_ROBO )
                sb_0x4a7010__sub1__sub0(foundBact, unit);
        }
        else if ( unit->_primTtype == BACT_TGT_TYPE_CELL )
        {
            if (unit->_primT.pcell->owner == unit->_owner || foundBact->_pSector == unit->_primT.pcell)
                sb_0x4a7010__sub1__sub0(foundBact, unit);
        }
    }
    else
    {
        rbt->field_4 = 0;
        rbt->field_0 = 0;
    }
}

void NC_STACK_yparobo::doBeamUpdate(int a2)
{
    _roboBeamTimePre -= a2;

    if ( _roboBeamTimePre > 0 )
    {
        if ( _roboBeamFXTime <= 0 )
        {
            int v23 = (1500 - _roboBeamTimePre) / 10;
            int v10 = _roboBeamTimePre / 10;

            if ( _vp_extra[0].flags & EVPROTO_FLAG_ACTIVE )
            {
                _roboBeamFXTime = v10;
                _vp_extra[0].flags &= ~EVPROTO_FLAG_ACTIVE;
            }
            else
            {
                _roboBeamFXTime = v23;

                _vp_extra[0].pos = _position;
                _vp_extra[0].rotate = _rotation;
                _vp_extra[0].flags = (EVPROTO_FLAG_ACTIVE | EVPROTO_FLAG_SCALE);
                _vp_extra[0].scale = 1.0;
                _vp_extra[0].SetVP(_vp_genesis);
            }

            if ( _vp_extra[1].flags & EVPROTO_FLAG_ACTIVE )
            {
                _roboBeamFXTime = v10;
                _vp_extra[1].flags &= ~EVPROTO_FLAG_ACTIVE;
            }
            else
            {
                _roboBeamFXTime = v23;

                _vp_extra[1].pos = _roboBeamPos;
                _vp_extra[1].rotate = _rotation;
                _vp_extra[1].flags = EVPROTO_FLAG_ACTIVE;
                _vp_extra[1].SetVP(_vp_genesis);
            }
        }

        _roboBeamFXTime -= a2;
    }
    else
    {
        _roboBeamTimePre = 0;

        vec3d tmp = _position;

        tmp.y = _roboYPos;

        bact_arg80 v18;
        v18.pos = _roboBeamPos;
        v18.field_C = 0;

        SetPosition(&v18);

        if ( _world->_isNetGame )
        {
            _status_flg |= BACT_STFLAG_DSETTED;

            for (NC_STACK_ypabact* &node : _kidList)
            {
                if ( node->_bact_type == BACT_TYPES_GUN )
                {
                    NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( node );
                    if ( gun->IsRoboGun() )
                        node->_status_flg |= BACT_STFLAG_DSETTED;
                }
            }
        }

        _old_pos = tmp;
        _old_pos.y = tmp.y;

        SFXEngine::SFXe.startSound(&_soundcarrier, 10);

        _roboState &= ~ROBOSTATE_MOVE;
        _vp_extra[0].flags = 0;
        _vp_extra[1].flags = 0;

        if ( _world->_isNetGame )
        {
            uamessage_endBeam ebMsg;
            ebMsg.msgID = UAMSG_ENDBEAM;
            ebMsg.owner = _owner;
            ebMsg.id = _gid;

            _world->NetBroadcastMessage(&ebMsg, sizeof(ebMsg), true);
        }
    }
}

void NC_STACK_yparobo::sub_4A1270(const vec3d &vaxis, float angle)
{
    for (World::TRoboGun &gun : _roboGuns)
    {
        if ( gun.gun_obj )
        {
            NC_STACK_ypagun *gungun = dynamic_cast<NC_STACK_ypagun *>(gun.gun_obj);

            if (gungun)
                gun.dir = gungun->ypagun_func129(vaxis, -angle);
        }
    }
}

void NC_STACK_yparobo::sub_4A1014(float angle)
{
    _rotation = mat3x3::RotateY(angle) * _rotation;

    sub_4A1270(_rotation.AxisY(), angle);

    _roboColls.field_0 = angle;
}

void NC_STACK_yparobo::sub_4A10E8(float angle)
{
    _rotation = mat3x3::RotateY(angle) * _rotation;

    sub_4A1270(vec3d::OY(1.0), angle);

    _roboColls.field_0 = angle;
}

void NC_STACK_yparobo::ChangeSectorEnergyFromRoboCollision(yw_arg129 *arg)
{
    yw_130arg sectorInfo;
    sectorInfo.pos_x = arg->pos.x;
    sectorInfo.pos_z = arg->pos.z;

    int buildingsBefore = 0;
    if ( _world->GetSectorInfo(&sectorInfo) )
    {
        for (int health : sectorInfo.pcell->buildings_health)
        {
            if ( health > 0 )
                buildingsBefore++;
        }
    }

    ChangeSectorEnergy(arg);

    if ( buildingsBefore <= 0 || !_world->GetSectorInfo(&sectorInfo) )
        return;

    int buildingsAfter = 0;
    for (int health : sectorInfo.pcell->buildings_health)
    {
        if ( health > 0 )
            buildingsAfter++;
    }

    int destroyedBuildings = buildingsBefore - buildingsAfter;
    if ( destroyedBuildings <= 0 || _energy_max <= 0 || IsInvulnerableToDamage() )
        return;

    World::TAuthoredScalar authoredDamage;
    if ( !World::ParseAuthoredScalar(
             System::IniConf::GameRoboBuildingCollisionEnergy.Get<std::string>(),
             authoredDamage) ||
         !std::isfinite(authoredDamage.value) || authoredDamage.value <= 0.0f )
    {
        return;
    }

    double resolvedRawDamage = authoredDamage.percent
        ? (double)_energy_max * (double)std::min(authoredDamage.value, 100.0f) / 100.0
        : (double)authoredDamage.value;
    if ( !std::isfinite(resolvedRawDamage) || resolvedRawDamage <= 0.0 )
        return;

    resolvedRawDamage = std::min(resolvedRawDamage, (double)std::numeric_limits<int>::max());
    int rawDamage = std::max(1, (int)ceil(resolvedRawDamage));

    const int selfDamage = CalcShieldedCustomDamage(rawDamage);
    if ( selfDamage <= 0 )
        return;

    while ( destroyedBuildings > 0 && _energy > 0 )
    {
        if ( selfDamage >= _energy )
            _energy = 0;
        else
            _energy -= selfDamage;

        destroyedBuildings--;
    }
}

size_t NC_STACK_yparobo::checkCollisions(float a2)
{
    if (CollisionsDisabled()) return 0;
    bool isViewer = getBACT_viewer();
    int v81 = getBACT_inputting();
    int v79 = getBACT_exactCollisions();

    if ( _position == _old_pos )
        return 0;

    bact_arg88 arg88_2;
    arg88_2.pos1 = vec3d(0.0, 0.0, 0.0);

    int v86 = 0;

    ypaworld_arg136 arg136;

    // A valid shape owns physical contacts; retain the height probe below.
    if (!HasCollisionShape())
    for (const World::TRoboColl &rcoll : _roboColls.roboColls)
    {
        if ( !v81 || _primTtype )
        {
            vec3d tmp = rcoll.field_10;
            vec3d t = _position + _rotation.Transform( rcoll.coll_pos );

            arg136.stPos = tmp;
            arg136.flags = 0;

            float v82 = (tmp.XZ() - t.XZ()).length();

            if ( v82 <= 1.0 )
                arg136.vect = _fly_dir * 300.0;
            else
                arg136.vect = vec3d::X0Z( (t.XZ() - tmp.XZ()) * 300.0 / v82 );

            TraceWorldCollision(&arg136);


            if ( arg136.isect )
            {
                if ( arg136.tVal * 300.0 >= rcoll.robo_coll_radius + v82)
                {
                    _status_flg &= ~BACT_STFLAG_LCRASH;
                    _status_flg |= BACT_STFLAG_UPWRD;
                    return 0;
                }
                else if ( rcoll.robo_coll_radius > 0.01 )
                {
                    bact_arg88 arg88;
                    arg88.pos1 = arg136.skel->polygons[ arg136.polyID ].Normal();

                    Recoil(&arg88);

                    if ( fabs(_roboColls.field_0) > 0.0 )
                    {
                        sub_4A1014(-_roboColls.field_0);

                        _roboColls.field_0 = 0;
                    }

                    yw_130arg arg130;
                    arg130.pos_x = arg136.isectPos.x;
                    arg130.pos_z = arg136.isectPos.z;

                    _world->GetSectorInfo(&arg130);

                    if ( v81 || arg130.pcell->PurposeType == cellArea::PT_NONE )
                    {
                        yw_arg129 v60;
                        v60.pos = arg136.isectPos;
                        v60.unit = nullptr;
                        v60.OwnerID = World::OWNER_RECALC;
                        v60.field_10 = v82 * 15000.0 / a2;

                        ChangeSectorEnergyFromRoboCollision(&v60);
                    }

                    _fly_dir_length *= 0.4;
                    _status_flg |= BACT_STFLAG_UPWRD;

                    return 1;
                }
            }
        }


        int v26 = _world->ypaworld_func145(this);

        if ( (isViewer || (v26 && v79)) && rcoll.robo_coll_radius > 0.01 )
        {
            vec3d tmp = rcoll.field_10;
            vec3d t = _position + _rotation.Transform( rcoll.coll_pos );

            ypaworld_arg137 arg137;
            arg137.pos = tmp;

            float v83 = (tmp.XZ() - t.XZ()).length();

            if ( v83 <= 1.0 )
                arg137.pos2 = _fly_dir;
            else
            {
                arg137.pos2 = vec3d::X0Z( (t.XZ() - tmp.XZ()) ) / v83;

                // TYPO??
                /*arg137.pos2.x = 1.0 / v83 * (t.x - tmp.x);
                arg137.pos2.y = 0;
                arg137.pos2.z = 1.0 / v83 * (t.x - tmp.x); */
            }

            yw_137col v57[32];

            arg137.radius = rcoll.robo_coll_radius;
            arg137.collisions = v57;
            arg137.field_30 = 0;
            arg137.coll_max = 32;

            QueryWorldCollisions(&arg137);

            if ( arg137.coll_count )
            {
                v86++;

                float v89 = v83 * 15000.0;

                vec3d ttmp(0.0, 0.0, 0.0);

                for (int j = arg137.coll_count - 1; j >= 0; j--)
                {
                    yw_137col *clzn = &arg137.collisions[j];

                    ttmp += clzn->pos2;

                    yw_130arg arg130;
                    arg130.pos_x = clzn->pos1.x;
                    arg130.pos_z = clzn->pos1.z;

                    _world->GetSectorInfo(&arg130);

                    if ( v81 || arg130.pcell->PurposeType == cellArea::PT_NONE )
                    {
                        yw_arg129 v60;
                        v60.pos = clzn->pos1;
                        v60.unit = nullptr;
                        v60.OwnerID = World::OWNER_RECALC;
                        v60.field_10 = v89 / a2;

                        ChangeSectorEnergyFromRoboCollision(&v60);
                    }
                }

                float v84 = ttmp.length();

                if ( v84 != 0.0 )
                    arg88_2.pos1 += ttmp / v84;
                else
                    arg88_2.pos1 += _fly_dir;
            }

            if ( v86 )
            {
                arg88_2.pos1 /= (float)v86;

                _position = _old_pos;


                Recoil(&arg88_2);

                if ( fabs(_roboColls.field_0) > 0.0 )
                {
                    sub_4A1014(-_roboColls.field_0);
                    _roboColls.field_0 = 0;
                }

                _fly_dir_length *= 0.4;
                _status_flg |= BACT_STFLAG_UPWRD;

                return 1;
            }
        }
    }

    _status_flg &= ~BACT_STFLAG_LCRASH;

    arg136.stPos = _position;
    double hoverHeight = _height;
    double bottom = 0.0;
    if (HasCollisionShape())
        bottom = GetBodyPosition().y - _position.y +
            Collision::DownExtent(*_collisionShape, _rotation) + _collisionShape->tolerance;

    if (_roboWFlags & 1)
    {
        if (!HasCollisionShape())
            for (const World::TRoboColl &sphere : _roboColls.roboColls)
                bottom = std::max(bottom,
                    _rotation.Transform(sphere.coll_pos).y + sphere.robo_coll_radius);
    }
    // The native 0.66 trigger on a 1.5-height ray must precede body contact.
    if (bottom > 0.0)
        hoverHeight = std::max(hoverHeight, bottom / (0.66 * 1.5));
    arg136.vect = vec3d::OY( hoverHeight * 1.5 ) + _fly_dir.X0Z() * 100.0;
    arg136.flags = 0;

    TraceWorldCollision(&arg136);

    if ( arg136.isect )
    {
        if ( arg136.tVal < 0.66 )
        {
            _target_dir.y = -1.0;
            _status_flg |= BACT_STFLAG_UPWRD;
        }
    }
    else
    {
        _target_dir.y = 1.0;
        _status_flg &= ~BACT_STFLAG_UPWRD;
    }

    if ( (_roboWFlags & 1) && !(_status_flg & BACT_STFLAG_UPWRD) &&
         _world && _world->_collisionScene )
    {
        const double hoverMargin = std::max(30.0, hoverHeight * 0.25);
        if ( _world->_collisionScene->RoboGroundPenetration(this, hoverMargin) > 0.0 )
        {
            _target_dir.y = -1.0;
            _status_flg |= BACT_STFLAG_UPWRD;
        }
    }

    _roboColls.field_0 = 0;

    return 0;
}
