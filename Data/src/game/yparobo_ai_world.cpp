// Host station AI world scan, layer 3, squads and messages.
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

namespace {
// Count allied commanders (including the one currently occupying the dock)
// already targeting the given unit or sector.
int CountCommandersTargeting(NC_STACK_yparobo *robo, int tgType, uint32_t primCommId, const Common::Point &tgSec)
{
    int count = 0;
    for ( NC_STACK_ypabact *node : robo->_kidList )
    {
        // Same rule as yparobo_func128: a dying commander holds no target.
        if ( node->_status == BACT_STATUS_DEAD || (node->_status_flg & BACT_STFLAG_DEATH1) )
            continue;
        if ( node->_primTtype != tgType && robo->_roboDockTargetType != tgType )
            continue;

        Common::Point rbtg;
        uint32_t cmdId = 0;
        if ( node->_commandID == robo->_roboDockUser && robo->_roboDockUser )
        {
            rbtg = World::PositionToSectorID(robo->_roboDockTargetPos);
            cmdId = robo->_roboDockTargetCommandID;
        }
        else
        {
            rbtg = World::PositionToSectorID(node->_primTpos);
            cmdId = node->_primT_cmdID;
        }

        if ( (tgType == BACT_TGT_TYPE_UNIT && primCommId != 0 && cmdId == primCommId) ||
             (tgType == BACT_TGT_TYPE_CELL && rbtg == tgSec) )
        {
            count++;
        }
    }
    return count;
}
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub0(const Common::Point &sc)
{
    cellArea &cell = _world->SectorAt(sc);

    // Capture the Flag: nothing is built on a flag's home.
    if ( _world->ArenaIsFlagHome(sc) )
        return -1;

    if ( !cell.IsCanSee(_owner) )
        return -1;

//

    if ( cell.owner != _owner )
        return -1;

    if ( cell.PurposeType != cellArea::PT_NONE )
        return -1;

    float v8 = _cellId.LengthTo<float>( sc );

    float v14 = ( v8 <= 0.01 ? 500.0 : 1000.0 / v8 );

    int v9 = 0;

    for (Common::Point ds : NearDxy)
    {
        if ( !_world->SectorAt(sc + ds).IsCanSee(_owner) )
        {
            v9 = 1;
            v14 += 10.0;
        }
    }

    if (  !v9 || _world->IsSectorBorder(sc, 2) )
        return -1;

    return v14;
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub1(const Common::Point &sc)
{
    cellArea &cell = _world->SectorAt(sc);

    if ( cell.IsCanSee(_owner) )
        return -1;

    float dist = _cellId.LengthTo<float>( sc );
    float v13 = (dist <= 0.01f ? 500.0f : 100.0f / (dist + 1.0f));

    for (Common::Point ds : NearDxy)
    {
        if ( !_world->SectorAt(sc + ds).IsCanSee(_owner) )
        {
            v13 += 5.0;
        }
    }

    return v13;
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub2(const Common::Point &sc)
{
    cellArea &cell = _world->SectorAt(sc);

    // Capture the Flag: nothing is built on a flag's home.
    if ( _world->ArenaIsFlagHome(sc) )
        return -1;

    if ( !cell.IsCanSee(_owner) )
        return -1;

//

    if ( cell.owner != _owner || cell.PurposeType != cellArea::PT_NONE )
        return -1;

    float v9 = _cellId.LengthTo<float>( sc );

    float v14;

    if ( v9 <= 0.01 )
        v14 = 500.0;
    else
        v14 = 1000.0 / v9;

    for (Common::Point ds : NearDxy)
    {
        cellArea &cll = _world->SectorAt(sc + ds);

        if ( cll.PurposeType != cellArea::PT_NONE && _owner == cll.owner )
        {
            if ( _roboNewAI )
            {
                if ( cll.PurposeType == cellArea::PT_POWERSTATION )
                    v14 += 220.0f;
                else if ( cll.PurposeType == cellArea::PT_GATEOPENED )
                    v14 += 120.0f;
                else
                    v14 += 30.0f;
            }
            else
            {
                v14 += 10.0f;
            }
        }
    }

    return v14;
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub3(const Common::Point &sc)
{
    cellArea &cell = _world->SectorAt(sc);

    // Capture the Flag: nothing is built on a flag's home.
    if ( _world->ArenaIsFlagHome(sc) )
        return -1;

    if ( !cell.IsCanSee(_owner) )
        return -1;

    if ( cell.energy_power >= 255 )
        return -1;

    if ( cell.PurposeType != cellArea::PT_NONE )
        return -1;

//

    if ( cell.owner != _owner )
        return -1;

    float v9 = _cellId.LengthTo<float>( sc );
    float v26 = v9 <= 0.01 ? 500.0 : 1000.0 / v9;

    if ( v9 > 8.0 )
        return -1;

    float v27 = v26 + (255 - cell.energy_power) / 3.0;

    for (Common::Point ds : NearDxy)
    {
        cellArea &cll = _world->SectorAt(sc + ds);

        if ( cll.owner == _owner )
        {
            int v11 = cll.GetEnergy();
            v27 += (255 - v11) * 0.05 + 10.0;
        }
        else if ( _roboNewAI && cll.owner != 0 )
        {
            v27 -= 80.0f;
        }

        if ( cll.PurposeType == cellArea::PT_POWERSTATION )
            v27 *= 0.7;
    }

    if ( _roboNewAI )
    {
        for ( NC_STACK_ypabact *bct : cell.unitsList )
        {
            if ( bct->_owner != _owner && bct->_owner != 0 &&
                 bct->_status != BACT_STATUS_DEAD && !bct->IsIgnoredByAI() &&
                 bct->_bact_type != BACT_TYPES_MISSLE )
            {
                v27 -= 200.0f;
            }
        }
    }

    return v27;
}

int32_t NC_STACK_yparobo::yparobo_func70__sub6__sub4(const Common::Point &sc)
{
    cellArea &cell = _world->SectorAt(sc);

    if ( cell.owner == _owner )
        return -1;

    float v7 = _cellId.LengthTo<float>( sc );
    int32_t val = 0;

    if ( v7 <= 0.01 )
        val = 1500;
    else
        val = 1000.0 / v7;

    // Capture the Flag: nothing is worth more than the home of somebody else's flag,
    // whether or not the flag is there. The nearest one comes first.
    if ( _world->ArenaIsFlagHome(sc, _owner) )
        return val + 10000;

    if ( cell.IsCanSee(_owner) )
    {
        if ( cell.PurposeType != cellArea::PT_NONE )
            val += 20;
        if ( cell.PurposeType == cellArea::PT_BUILDINGS )
            val += 80;
        if ( cell.PurposeType == cellArea::PT_GATEOPENED )
            val += 200;
        if ( cell.PurposeType == cellArea::PT_POWERSTATION )
            val += 250;
    }

    for ( Common::Point ds : NearDxy )
    {
        Common::Point pt = sc + ds;

        if ( _world->IsGamePlaySector(pt))
        {
            if ( _world->SectorAt(pt).owner == _owner )
                val += 3;
        }
    }

    if ( cell.IsCanSee(_owner) )
    {
        for ( NC_STACK_ypabact* &bct : cell.unitsList )
        {
            if ( bct->_owner != _owner && bct->_owner && !bct->IsIgnoredByAI() )
            {
                if ( bct->_bact_type != BACT_TYPES_MISSLE)
                {
                    if ( bct->_bact_type == BACT_TYPES_ROBO)
                        val += 100;
                    else
                        val += 5;
                }
            }
        }
    }

    return val;
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub8()
{
    int v4 = 0;

    for (cellArea &cll : _world->Sectors())
    {
        if ( cll.PurposeType == cellArea::PT_BUILDINGS )
        {
            for ( NC_STACK_ypabact* &bct : cll.unitsList )
            {
                if ( bct->_bact_type == BACT_TYPES_GUN && bct->_status != BACT_STATUS_DEAD && _owner == bct->_owner )
                {
                    NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( bct );
                    int a4 = gun->IsRoboGun();

                    if ( a4 == 0 && ( bct->_weapon != -1 || bct->HasMinigun() ) )
                    {
                        v4++;
                        break;
                    }
                }
            }
        }
    }

    return v4;
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub9()
{
    int v4 = 0;

    for (cellArea &cll : _world->Sectors())
    {
        if ( cll.PurposeType == cellArea::PT_BUILDINGS )
        {
            for (NC_STACK_ypabact* &bct : cll.unitsList )
            {
                if ( bct->_bact_type == BACT_TYPES_GUN && bct->_status != BACT_STATUS_DEAD && _owner == bct->_owner )
                {
                    NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( bct );
                    int a4 = gun->IsRoboGun();

                    if ( a4 == 0 && bct->_weapon == -1 && !bct->HasMinigun() )
                    {
                        v4++;
                        break;
                    }
                }
            }
        }
    }

    return v4;
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub10()
{
    if ( _owner < _world->_countSectorsPerOwner.size() )
        return (int)_world->_countSectorsPerOwner[_owner];

    int v4 = 0;

    for (cellArea &cll : _world->Sectors())
    {
        if ( cll.owner == _owner )
            v4++;
    }

    return v4;
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub11()
{
    int v4 = 0;

    for (cellArea &cll : _world->Sectors())
    {
        if ( !cll.IsCanSee(_owner) )
            v4++;
    }

    return v4;
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub12()
{
    if (_kidRef)
    {
        for(NC_STACK_ypabact* &node : *_kidRef.PList())
        {
            if ( node->_bact_type == BACT_TYPES_ROBO)
            {
                if ( _owner != node->_owner && !node->IsIgnoredByAI() )
                {
                    Common::Point dist = _cellId.AbsDistance( node->_cellId );
                    if ( dist.x < 3 && dist.y < 3 )
                        return 1;
                }
            }
        }
    }

    return 0;
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub13()
{
    for (int i = -2; i <= 2; i++)
    {
        for (int j = -2; j <= 2; j++)
        {
            Common::Point pt = _cellId + Common::Point(i, j);

            if ( _world->IsGamePlaySector(pt) )
            {
                for ( NC_STACK_ypabact* &bct : _world->SectorAt(pt).unitsList )
                {
                    if ( bct->_owner )
                    {
                        if ( bct->_owner != _owner && !bct->IsIgnoredByAI() )
                        {
                            if ( bct->_bact_type != BACT_TYPES_MISSLE && bct->_bact_type != BACT_TYPES_ROBO && bct->_status != BACT_STATUS_DEAD )
                                return 1;
                        }
                    }
                }
            }
        }
    }

    return 0;
}

float NC_STACK_yparobo::sub_4F4C6C(NC_STACK_ypabact *bact)
{
    if ( (bact->_status_flg & BACT_STFLAG_DEATH1) || bact->IsIgnoredByAI() )
        return -1.0;

    float v8 = _cellId.LengthTo<float>( bact->_cellId );

    if (v8 != 0.0)
        v8 = 100.0 / v8;
    else
        v8 = 200.0;

    if ( bact->_pSector->owner == _owner )
        v8 += 100.0;

    if ( _roboNewAI )
    {
        float infraBonus = 0.0f;
        for (int i = -1; i <= 1; i++)
        {
            for (int j = -1; j <= 1; j++)
            {
                Common::Point pt = bact->_cellId + Common::Point(i, j);
                if ( !_world->IsGamePlaySector(pt) )
                    continue;

                const cellArea &cll = _world->SectorAt(pt);
                if ( cll.owner != _owner )
                    continue;

                if ( cll.PurposeType == cellArea::PT_POWERSTATION )
                    infraBonus = std::max(infraBonus, 180.0f);
                else if ( cll.PurposeType == cellArea::PT_GATEOPENED )
                    infraBonus = std::max(infraBonus, 100.0f);
                else if ( cll.PurposeType == cellArea::PT_BUILDINGS )
                    infraBonus = std::max(infraBonus, 90.0f);
            }
        }
        v8 += infraBonus;
        v8 += std::min(80.0f, std::max(0.0f, (float)bact->_energy / 500.0f));
    }

    return v8;
}

// Whether one of its squads is after this very unit: still being built, on its way from
// waypoint to waypoint, or at it already.
bool NC_STACK_yparobo::ArenaIsHunted(const NC_STACK_ypabact *prey)
{
    if ( _roboDockUser && _roboDockTargetType == BACT_TGT_TYPE_UNIT && _roboDockTargetCommandID == prey->_commandID )
        return true;

    for ( NC_STACK_ypabact *squad : _kidList )
    {
        if ( squad->_status == BACT_STATUS_DEAD || (squad->_status_flg & BACT_STFLAG_DEATH1) )
            continue;

        if ( (squad->_primTtype == BACT_TGT_TYPE_UNIT && squad->_primT.pbact == prey) ||
             (squad->_m_cmdID == (int)prey->_commandID && squad->_m_owner == prey->_owner) )
            return true;
    }
    return false;
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub5(int *a2, Common::Point *pCellId)
{
    float v32 = -0.5;

    int v29 = 0;

    // Capture the Flag: the thief of its own flag before everybody else, until a squad is
    // after him.
    NC_STACK_ypabact *thief = _world->ArenaThiefOf(_owner);
    if ( thief && !ArenaIsHunted(thief) )
    {
        *a2 = thief->_commandID;
        *pCellId = thief->_cellId;
        return ARENA_THIEF_VALUE;
    }

    if (_kidRef)
    {
        for(NC_STACK_ypabact* &node : *_kidRef.PList())
        {
            if ( node->_owner != _owner  &&  node->_owner  &&  node->_status != BACT_STATUS_DEAD )
            {
                Common::Point dist = _cellId.AbsDistance( node->_cellId );
                if ( dist.x <= 2 && dist.y <= 2 && !node->IsIgnoredByAI() )
                {
                    *a2 = node->_commandID;
                    *pCellId = node->_cellId;

                    return 500;
                }

                for(NC_STACK_ypabact* &ndbct : node->_kidList)
                {

                    if ( (ndbct->_gid & 0xF) == _roboEnemyDiv )
                    {
                        int v26 = 0;

                        if ( ndbct->_bact_type == BACT_TYPES_GUN )
                        {
                            NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( ndbct );
                            v26 = gun->IsRoboGun();
                        }

                        if ( ndbct->_pSector->IsCanSee(_owner) )
                        {
                            if ( ndbct->_status != BACT_STATUS_DEAD && !v26 )
                            {
                                float tmp = sub_4F4C6C(ndbct);
                                if ( tmp > v32 )
                                {
                                    v32 = tmp;
                                    v29 = ndbct->_commandID;
                                    *pCellId = ndbct->_cellId;
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    _roboEnemyDiv++;

    if ( _roboEnemyDiv > 15 )
        _roboEnemyDiv = 0;

    if ( v32 < 0.0 )
    {
        *a2 = 0;
        return -1;
    }

    *a2 = v29;
    return v32;
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub6(int *a2, Common::Point *pCellId)
{
    float v32 = -0.5;
    int v21 = 0;

    if (_kidRef)
    {
        for(NC_STACK_ypabact* &node : *_kidRef.PList())
        {
            if ( node->_owner != _owner && node->_owner && node->_status != BACT_STATUS_DEAD )
            {
                if ( node->_pSector->IsCanSee(_owner) )
                {
                    float v13 = sub_4F4C6C(node);
                    if ( v13 > v32 )
                    {
                        v21 = node->_commandID;
                        v32 = v13;
                        *pCellId = node->_cellId;
                    }
                }
            }
        }
    }

    if ( v32 < 0.0 )
    {
        *a2 = 0;
        return -1;
    }

    *a2 = v21;
    return v32;
}

int NC_STACK_yparobo::sub_4F4E48(const Common::Point &cellId)
{
    float v14 = 0.0;

    for (int i = -1; i <= 1; i++)
    {
        for (int j = -1; j <= 1; j++)
        {
            Common::Point pt = cellId + Common::Point(i, j);
            if ( !_world->IsGamePlaySector(pt) )
                continue;

            cellArea &cll = _world->SectorAt(pt);

            yw_arg176 arg176;
            arg176.owner = cll.owner;

            _world->ypaworld_func176(&arg176);

            float v15;

            if ( i || j )
                v15 = 1.0;
            else
                v15 = 3.0;

            if ( _owner == cll.owner )
                v14 += cll.energy_power * arg176.field_4 + v15;
            else
                v14 -= cll.energy_power * arg176.field_4 + v15;

            const bool canSeeCell = cll.IsCanSee(_owner);

            for ( NC_STACK_ypabact* &bct : cll.unitsList )
            {
                float v16 = 0;

                if ( bct->_bact_type == BACT_TYPES_ROBO && bct != this )
                {
                    v16 = 5.0;
                }
                else if ( bct->_bact_type == BACT_TYPES_GUN )
                {
                    NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>( bct );

                    if ( !gun->IsRoboGun() )
                        v16 = 1.0;
                }
                else if ( _roboNewAI && canSeeCell && bct->_owner != _owner && bct->_owner != 0 &&
                          bct->_status != BACT_STATUS_DEAD && !bct->IsIgnoredByAI() &&
                          bct->_bact_type != BACT_TYPES_MISSLE )
                {
                    v14 -= (i == 0 && j == 0) ? 4.0f : 2.0f;
                }

                if ( v16 > 0.0 )
                {
                    if ( bct->_owner == _owner )
                        v14 += v16;
                    else
                        v14 -= v16;
                }
            }
        }
    }

    return v14;
}

int NC_STACK_yparobo::yparobo_func70__sub6__sub7()
{
    Common::Point pt( _roboPositionCellIndex % _wrldSectors.x, _roboPositionCellIndex / _wrldSectors.x);

    int a1_4 = sub_4F4E48(_cellId);
    int v14 = sub_4F4E48( pt );

    float v12 = _cellId.LengthTo<float>( pt );

    if ( v12 > 0.0 && a1_4 < v14 )
        v14 = ((float)v14 * (1.0 - v12 * 0.8 / 91.0));

    if ( v14 <= a1_4 )
        return -1;

    return v14;
}

void NC_STACK_yparobo::AI_checkWorld(update_msg *arg)
{
    int v6 = 1;
    if ( _roboNewAI )
    {
        _roboConqDelay = HostAI::Tick(_roboConqDelay, arg->frameTime);
        if ( _roboConqDelay > 0 )
            v6 = 0;
    }

    robo_arg128 arg128;

    if ( _roboEpConquer && v6 )
    {
        int v89 = (_wrldSectors.y + _wrldSectors.x) / 20 + 1;

        for (int i = v89; i > 0; i--)
        {
            if ( _wrldSectors.x * _wrldSectors.y == _roboConqCellIndex )
            {
                _roboConqCellIndex = 0;
                _roboState |= ROBOSTATE_READYCONQUER;
                break;
            }

            Common::Point pt (_roboConqCellIndex % _wrldSectors.x, _roboConqCellIndex / _wrldSectors.x);

            if ( _world->IsGamePlaySector(pt) )
            {
                int v12 = yparobo_func70__sub6__sub4(pt);
                if ( v12 > _roboConqValue )
                {
                    const cellArea &targetCell = _world->SectorAt(pt);
                    const int maxSquads = (targetCell.IsCanSee(_owner) &&
                        (targetCell.PurposeType == cellArea::PT_POWERSTATION ||
                         targetCell.PurposeType == cellArea::PT_GATEOPENED)) ? 2 : 1;

                    if ( !_roboNewAI || CountCommandersTargeting(this, BACT_TGT_TYPE_CELL, 0, pt) < maxSquads )
                    {
                        _roboConqValue = v12;
                        _roboConqCellID = _roboConqCellIndex;
                        _roboConqCell = &_world->SectorAt( _roboConqCellIndex );
                        _roboConqTime = arg->gTime;
                    }
                }
            }

            _roboConqCellIndex++;
        }
    }
    else
    {
        _roboConqCellIndex = 0;
        _roboConqValue = 0;
        _roboState &= ~ROBOSTATE_READYCONQUER;
    }

    v6 = 1;
    if ( _roboNewAI )
    {
        _roboEnemyDelay = HostAI::Tick(_roboEnemyDelay, arg->frameTime);

        if ( _roboEnemyDelay > 0 )
            v6 = 0;
    }

    if ( yparobo_func70__sub6__sub13() )
        v6 = 1;

    if ( _roboEpDefense && v6 )
    {
        Common::Point cellId;
        int v91;

        int v17 = yparobo_func70__sub6__sub5(&v91, &cellId);
        if ( v17 > _roboEnemyValue )
        {
            arg128.flags = 2;
            arg128.tgType = BACT_TGT_TYPE_UNIT;
            arg128.prim_comm_id = v91;
            yparobo_func128(&arg128);

            // A squad that fights the thief's companions does not stop him.
            if ( !arg128.comm_bacto || v17 == ARENA_THIEF_VALUE )
            {
                _roboEnemyValue = v17;
                _roboEnemyCommandID = v91;
                _roboEnemyTime = arg->gTime;
                _roboEnemyCellID = cellId.y * _wrldSectors.x + cellId.x;
            }
        }
        _roboState |= ROBOSTATE_READYDEFENSE;
    }
    else
    {
        _roboEnemyValue = 0;
        _roboState &= ~ROBOSTATE_READYDEFENSE;
    }

    v6 = 1;
    if ( _roboNewAI )
    {
        _roboDangerDelay = HostAI::Tick(_roboDangerDelay, arg->frameTime);
        if ( _roboDangerDelay > 0 )
            v6 = 0;
    }

    if ( yparobo_func70__sub6__sub12() )
        v6 = 1;

    if ( _roboEpRobo && v6 )
    {
        Common::Point cellId;
        int v91;
        int v22 = yparobo_func70__sub6__sub6(&v91, &cellId);

        if ( v22 > _roboDangerValue )
        {
            if ( !_roboNewAI || CountCommandersTargeting(this, BACT_TGT_TYPE_UNIT, v91, cellId) < 2 )
            {
                _roboDangerValue = v22;
                _roboDangerCommandID = v91;
                _roboDangerTime = arg->gTime;
                _roboDangerCellID = _wrldSectors.x * cellId.y + cellId.x;
            }
        }
        _roboState |= ROBOSTATE_READYROBO;
    }
    else
    {
        _roboDangerValue = 0;
        _roboState &= ~ROBOSTATE_READYROBO;
    }

    v6 = 1;
    if ( _roboNewAI )
    {
        _roboPositionDelay = HostAI::Tick(_roboPositionDelay, arg->frameTime);
        if ( _roboPositionDelay > 0 )
            v6 = 0;
    }

    if ( HostAI::EmergencyMove(_roboNewAI, _roboState & ROBOSTATE_DANGER, _energy, _energy_max) )
        v6 = 1;

    if ( _roboEpChangePlace && v6 )
    {
        int v25 = (_wrldSectors.x + _wrldSectors.y) / 10 + 1;

        for (int i = v25; i > 0; i--)
        {
            if ( _wrldSectors.x * _wrldSectors.y == _roboPositionCellIndex )
            {
                _roboPositionCellIndex = 0;
                _roboState |= ROBOSTATE_FOUNDPLACE;
                break;
            }

            if ( _world->IsGamePlaySector( {_roboPositionCellIndex % _wrldSectors.x, _roboPositionCellIndex / _wrldSectors.x} ) )
            {
                int v34 = yparobo_func70__sub6__sub7();
                if ( v34 > _roboPositionValue )
                {
                    _roboPositionValue = v34;
                    _roboPositionCellID = _roboPositionCellIndex;
                    _roboPositionTime = arg->gTime;
                }
            }
            _roboPositionCellIndex++;
        }
    }
    else
    {
        _roboPositionValue = 0;
        _roboPositionCellIndex = 0;
        _roboState &= ~ROBOSTATE_FOUNDPLACE;
    }

    yw_arg176 v85;
    v85.owner = _owner;
    _world->ypaworld_func176(&v85);

    v6 = 1;
    if ( _roboNewAI )
    {
        _roboPowerDelay = HostAI::Tick(_roboPowerDelay, arg->frameTime);
        if ( _roboPowerDelay > 0 )
            v6 = 0;
    }

    if ( v85.field_4 == 0.0 )
    {
        if ( _roboEpPower )
            v6 = 1;
    }

    float v93;
    if ( _roboEpPower )
        v93 = 100.0 / (float)_roboEpPower * 0.9;
    else
        v93 = 0.89999998;

    if ( _roboEpPower && (v85.field_8 > v93 || v85.field_4 < 0.0001) && v6 )
    {
        int v99 = (_wrldSectors.x + _wrldSectors.y) / 20 + 1;
        for (int i = v99; i > 0; i--)
        {
            if ( _wrldSectors.x * _wrldSectors.y == _roboPowerCellIndex )
            {
                _roboPowerCellIndex = 0;
                _roboState |= ROBOSTATE_READYPOWER;
                break;
            }

            Common::Point pt(_roboPowerCellIndex % _wrldSectors.x, _roboPowerCellIndex / _wrldSectors.x);

            if ( _world->IsGamePlaySector(pt) )
            {
                int v46 = yparobo_func70__sub6__sub3(pt);
                if ( v46 > _roboPowerValue )
                {
                    _roboPowerValue = v46;
                    _roboPowerCell = &_world->SectorAt( _roboPowerCellIndex );
                    _roboPowerCellID = _roboPowerCellIndex;
                    _roboPowerTime = arg->gTime;
                }
            }
            _roboPowerCellIndex++;
        }
    }
    else
    {
        _roboPowerValue = 0;
        _roboPowerCellIndex = 0;
        _roboState &= ~ROBOSTATE_READYPOWER;
    }

    v6 = 1;
    if ( _roboNewAI )
    {
        _roboRadarDelay = HostAI::Tick(_roboRadarDelay, arg->frameTime);
        if ( _roboRadarDelay > 0 )
            v6 = 0;
    }

    if ( _roboEpRadar && (yparobo_func70__sub6__sub11() / 64 > yparobo_func70__sub6__sub9()) && v6 )
    {
        int v48 = (_wrldSectors.y + _wrldSectors.x) / 20 + 1;

        for(int i = v48; i > 0; i--)
        {
            if ( _wrldSectors.x * _wrldSectors.y == _roboRadarCellIndex )
            {
                _roboRadarCellIndex = 0;
                _roboState |= ROBOSTATE_READYRADAR;
                break;
            }

            Common::Point pt(_roboRadarCellIndex % _wrldSectors.x, _roboRadarCellIndex / _wrldSectors.x);

            if ( _world->IsGamePlaySector(pt) )
            {
                int v58 = yparobo_func70__sub6__sub0(pt);

                if ( v58 > _roboRadarValue )
                {
                    _roboRadarValue = v58;
                    _roboRadarCell = &_world->SectorAt( _roboRadarCellIndex );
                    _roboRadarCellID = _roboRadarCellIndex;
                    _roboRadarTime = arg->gTime;
                }
            }
            _roboRadarCellIndex++;
        }
    }
    else
    {
        _roboRadarCellIndex = 0;
        _roboRadarValue = 0;
        _roboState &= ~ROBOSTATE_READYRADAR;
    }


    v6 = 1;
    if ( _roboNewAI )
    {
        _roboSafetyDelay = HostAI::Tick(_roboSafetyDelay, arg->frameTime);
        if ( _roboSafetyDelay > 0 )
            v6 = 0;
    }

    const int v92 = HostAI::SafetyDivisor(_roboEpSafety);

    if ( _roboEpSafety && (yparobo_func70__sub6__sub10() / v92) >= yparobo_func70__sub6__sub8() && v6 )
    {
        int v60 = (_wrldSectors.y + _wrldSectors.x) / 20 + 1;

        for(int i = v60; i > 0; i--)
        {
            if ( _wrldSectors.x * _wrldSectors.y == _roboSafetyCellIndex )
            {
                _roboSafetyCellIndex = 0;
                _roboState |= ROBOSTATE_READYSAFE;
                break;
            }

            Common::Point pt(_roboSafetyCellIndex % _wrldSectors.x, _roboSafetyCellIndex / _wrldSectors.x);

            if ( _world->IsGamePlaySector(pt) )
            {
                int v71 = yparobo_func70__sub6__sub2(pt);

                if ( v71 > _roboSafetyValue )
                {
                    _roboSafetyValue = v71;
                    _roboSafetyCell = &_world->SectorAt( _roboSafetyCellIndex );
                    _roboSafetyCellID = _roboSafetyCellIndex;
                    _roboSafetyTime = arg->gTime;
                }
            }
            _roboSafetyCellIndex++;
        }
    }
    else
    {
        _roboSafetyValue = 0;
        _roboSafetyCellIndex = 0;
        _roboState &= ~ROBOSTATE_READYSAFE;
    }


    v6 = 1;
    if ( _roboNewAI )
    {
        _roboExploreDelay = HostAI::Tick(_roboExploreDelay, arg->frameTime);
        if ( _roboExploreDelay > 0 )
            v6 = 0;
    }

    if ( _roboEpRecon && v6 )
    {
        int v90 = (_wrldSectors.y + _wrldSectors.x) / 20 + 1;

        for (int i = v90; i > 0; i-- )
        {
            if ( _wrldSectors.x * _wrldSectors.y == _roboExploreCellIndex )
            {
                _roboExploreCellIndex = 0;
                _roboState |= ROBOSTATE_READYRECON;
                break;
            }

            Common::Point pt(_roboExploreCellIndex % _wrldSectors.x, _roboExploreCellIndex / _wrldSectors.x);

            if ( _world->IsGamePlaySector(pt) )
            {
                int v81 = yparobo_func70__sub6__sub1(pt);

                if ( v81 > _roboExploreValue )
                {
                    robo_arg128 arg128_1;
                    arg128_1.tgType = BACT_TGT_TYPE_CELL;
                    arg128_1.flags = 2;
                    arg128_1.tgt_pos = World::SectorIDToCenterPos3(pt);

                    yparobo_func128(&arg128_1);

                    if ( !arg128_1.comm_bacto )
                    {
                        _roboExploreValue = v81;
                        _roboExploreCellID = _roboExploreCellIndex;
                        _roboExploreCell = &_world->SectorAt( _roboExploreCellIndex );
                        _roboExploreTime = arg->gTime;
                    }
                }
            }
            _roboExploreCellIndex++;
        }
    }
    else
    {
        _roboExploreValue = 0;
        _roboExploreCellIndex = 0;
        _roboState &= ~ROBOSTATE_READYRECON;
    }
}

void NC_STACK_yparobo::AI_layer3(update_msg *arg)
{
    int a4 = getBACT_bactCollisions();

    // Feed the shared live XYZ Kamikaze destination into the native Robo
    // locomotion path. Direct player control is rejected by the shared helper.
    ApplyKamikazeRammingGuidance();

    float tmp = _target_vec.length();

    if ( tmp <= 0.0 )
        _target_dir = vec3d(0.0, 0.0, 0.0);
    else
        _target_dir = _target_vec / tmp;

    if ( _status == BACT_STATUS_NORMAL )
    {
        if ( _roboState & ROBOSTATE_MOVE )
            doBeamUpdate(arg->frameTime);

        if ( !a4 || ! CollisionWithBact(arg->frameTime) )
        {
            checkCollisions(arg->frameTime * 0.001);

            if ( IsPlayerRobo() )
            {
                if ( !UpdatePlayerMobileMove(arg) && !UpdatePlayerRoboIdleMotion(arg) )
                    wallow(arg);
            }
            else
            {
                if ( _playerRoboAIBehaviorMoveActive )
                    ResetPlayerMobileMove();
                AI_doMove(arg);
            }

            if ( IsPlayerRobo() )
            {
                searchEnemyRobo();
                usersRoboEnergyCheck();
            }

            if ( !IsPlayerRobo() )
            {
                AI_checkWorld(arg);
                AI_doWish(arg);
                AI_service(arg);
                AI_clearAttackerSlots();
            }

            checkCommander();

            checkDanger();

            if ( _roboState & ROBOSTATE_DANGER && !IsPlayerRobo() )
                AI_solveTrouble(arg);
        }
    }
    else if ( _status == BACT_STATUS_DEAD )
    {
        DeadTimeUpdate(arg);
    }
}

// Create squad for robo
bool NC_STACK_yparobo::MakeSquad(const std::vector<int> &VhclIDS, vec3d pos, bool usable)
{
    size_t curid = 0;
    int col = sqrt(VhclIDS.size()) + 2;

    ypaworld_arg146 arg146;
    arg146.pos.y = pos.y;
    arg146.pos.x = 100.0 * (curid % col - col / 2.0) + pos.x;
    arg146.pos.z = 100.0 * (curid / col) + pos.z;

    arg146.vehicle_id = VhclIDS[0];

    NC_STACK_ypabact *squad_commander = _world->ypaworld_func146(&arg146); //Create first bact

    if ( !squad_commander )
        return false;

    squad_commander->setBACT_bactCollisions( getBACT_bactCollisions() );

    if ( !usable )
        squad_commander->_status_flg |= BACT_STFLAG_UNUSE;

    squad_commander->_owner = _owner;
    _world->ApplyWorkshopUpgrades(squad_commander);
    squad_commander->_commandID = dword_5B1128;
    squad_commander->_host_station = this;
    squad_commander->InheritActiveStatusFromParent(this);
    squad_commander->_aggr = 60;

    setState_msg arg78;
    arg78.newStatus = BACT_STATUS_IDLE;
    arg78.setFlags = 0;
    arg78.unsetFlags = 0;

    squad_commander->SetState(&arg78);

    setTarget_msg arg67;
    // The squad is already at its spawn position. A CELL target here is not a
    // real order: in a hostile sector TargetAssess() treats it as an attack and
    // makes the newly created squad fire at the ground around itself.
    arg67.tgt_type = BACT_TGT_TYPE_NONE;
    arg67.priority = 0;

    squad_commander->SetTarget(&arg67);

    for ( curid = 1; curid < VhclIDS.size(); curid++)
    {
        arg146.vehicle_id = VhclIDS[VhclIDS.size() - curid]; // CHECK IT Why from end ?

        arg146.pos.x = 100.0 * (curid % col - col / 2.0) + pos.x;
        arg146.pos.z = 100.0 * (curid / col) + pos.z;

        NC_STACK_ypabact *next_bact = (NC_STACK_ypabact *)_world->ypaworld_func146(&arg146);

        if ( !next_bact )
            break;

        squad_commander->AddSubject(next_bact); // Add to squad commander list

        next_bact->SetTarget(&arg67);

        next_bact->setBACT_bactCollisions( getBACT_bactCollisions() );

        if ( !usable )
            next_bact->_status_flg |= BACT_STFLAG_UNUSE;

        next_bact->_owner = _owner;
        _world->ApplyWorkshopUpgrades(next_bact);
        next_bact->_commandID = dword_5B1128;
        next_bact->_host_station = this;
        next_bact->InheritActiveStatusFromParent(this);
        next_bact->_aggr = 60;

        next_bact->SetState(&arg78);
    }

    dword_5B1128++;

    AddSubject(squad_commander);  //Add squad commander into robo list

    return true;
}

int NC_STACK_yparobo::placeMessage(robo_arg134 *arg)
{
    if ( arg->unit && arg->unit->_bact_type == BACT_TYPES_GUN && arg->field_4 != 7 && arg->field_4 != 19 && arg->field_4 != 6 )
        return 0;

    if ( !yparobo_func134__sub1(arg) )
        return 0;

    yw_arg159 v8;
    v8.Priority = arg->field_14;
    v8.unit = arg->unit;
    v8.MsgID = arg->field_4;

    switch ( arg->field_4 )
    {
    case 2:
        v8.txt = Locale::Text::Feedback(Locale::FEEDBACK_SECTCONQ);
        break;

    case 6:
        v8.txt =  Locale::Text::Feedback(Locale::FEEDBACK_FOUNDEHS);
        break;

    case 11:
        v8.txt = Locale::Text::Feedback(Locale::FEEDBACK_HSDESTR);
        break;

    case 12:
        v8.txt = Locale::Text::Feedback(Locale::FEEDBACK_OWNHSDESTR);
        break;

    case 13:
        v8.txt = Locale::Text::Feedback(Locale::FEEDBACK_ENMYNEARHS);
        break;

    case 18:
        v8.txt = Locale::Text::Feedback(Locale::FEEDBACK_REQSUP);
        break;

    case 31:
        v8.txt = Locale::Text::Feedback(Locale::FEEDBACK_FLAKDESTR);
        break;

    case 32:
        v8.txt = Locale::Text::Feedback(Locale::FEEDBACK_RADARDESTR);
        break;

    case 33:
        v8.txt = Locale::Text::Feedback(Locale::FEEDBACK_ATKPS);
        break;

    case 34:
        v8.txt = Locale::Text::Feedback(Locale::FEEDBACK_ATKFLAK);
        break;

    case 35:
        v8.txt = Locale::Text::Feedback(Locale::FEEDBACK_ATKRADAR);
        break;

    case 40:
        v8.txt = Locale::Text::Feedback(Locale::FEEDBACK_HSENERGY);
        break;

    default:
        break;
    }

    _world->ypaworld_func159(&v8);

    return 1;
}
