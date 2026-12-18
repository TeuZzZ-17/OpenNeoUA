// Tactical map drawing: sectors, units, Host Stations, map icons and lines,
// map window creation, scrolling and zoom.
// Split from this file:
//   yw_ui_map_window.cpp - Tactical map window: map icons and lines, external sector icons, window creation, scrolling and zoom helpers
#include <inttypes.h>
#include <string.h>
#include <math.h>
#include <iterator>
#include <array>
#include <algorithm>
#include <map>
#include <vector>
#include "common/env.h"
#include "common/includes.h"
#include "game/yw_internal.h"
#include "game/yw.h"
#include "game/yw_net.h"
#include "nucleus/loaders.h"
#include "gui/font.h"
#include "game/yparobo.h"
#include "game/ypagun.h"
#include "platform/windp.h"
#include "world/analyzer.h"
#include "system/inivals.h"
#include "game/yw_game_ui_internal.h"

Common::Point sub_4F681C(vec2d in)
{
    if ( robo_map.field_1E8 & 0x100 )
    {
        float a1a = in.x - robo_map.field_1D8;
        float a2a = in.y - robo_map.field_1DC;

        in.x = robo_map.field_1D8 + robo_map.field_264 * a1a + flt_5164F4 * a2a;
        in.y = robo_map.field_1DC + flt_516504 * a1a + flt_51650C * a2a;
    }

    return Common::Point( robo_map.field_200 + dround(in.x / robo_map.field_1E0) - robo_map.field_1F0
                        , robo_map.field_204 + dround(-in.y / robo_map.field_1E4) - robo_map.field_1F4 );
}

void sub_4F68FC(float a3, float a4, float a5, float a6, SDL_Color a7)
{
    GFX::Engine.raster_func217(a7);
    GFX::Engine.raster_func201( Common::Line( sub_4F681C({a3, a4}), sub_4F681C({a5, a6}) )  );
}

bool GetPlayerRoboAIBehaviorMapTarget(NC_STACK_ypaworld *yw, vec3d *target)
{
    if ( !yw || !yw->_userRobo || !target )
        return false;

    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo);
    if ( !robo )
        return false;

    return robo->GetPlayerRoboAIBehaviorMoveTarget(target);
}

void sub_4F6980(CmdStream *cur, float a1, float a2, uint32_t a3, int a4, int a5, int screenYOffset)
{
    Common::Point tmp = sub_4F681C( {a1, a2} );

    int v7 = tmp.x - a4 / 2 - robo_map.field_200;
    int v8 = tmp.y - a5 / 2 - robo_map.field_204 + screenYOffset;
    int v9 = v7 + a4;
    int v10 = v8 + a5;

    if ( v7 < robo_map.field_1F8 && v8 < robo_map.field_1FC && v9 > 0 && v10 > 0 )
    {
        int v11;

        if ( v7 >= 0 )
        {
            v11 = 0;
        }
        else
        {
            v11 = -v7;
            v7 = 0;
        }

        int v33;

        if ( v8 >= 0 )
        {
            v33 = 0;
        }
        else
        {
            v33 = -v8;
            v8 = 0;
        }

        int v34;

        if ( v9 <= robo_map.field_1F8 )
            v34 = 0;
        else
            v34 = robo_map.field_1F8 - v7;

        int v35;

        if ( v10 <= robo_map.field_1FC )
            v35 = 0;
        else
            v35 = robo_map.field_1FC - v8;

        FontUA::set_center_xpos(cur, robo_map.field_200 + v7);
        FontUA::set_center_ypos(cur, robo_map.field_204 + v8);

        if ( v33 )
        {
            FontUA::set_yoff(cur, v33);
        }
        else if ( v35 )
        {
            FontUA::set_yheight(cur, v35);
        }

        if ( v11 )
        {
            FontUA::set_xoff(cur, v11);
        }
        else if ( v34 )
        {
            FontUA::set_xwidth(cur, v34);
        }

        FontUA::store_glyph(cur, a3);
    }
}

bool yw_IsDirectPlayerControlledUnit(NC_STACK_ypaworld *yw,
                                             NC_STACK_ypabact *bact)
{
    return yw && bact &&
           yw->_userUnit == bact &&
           (bact->_oflags & BACT_OFLAG_USERINPT);
}

void sub_4F72E8(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact)
{
    if ( !bact || bact->ShouldHideFromStrategicUI() )
        return;

    // OpenNeoUA invisible: do not draw strategic target/command lines for a cloaked unit.
    if ( bact->IsInvisibleUnrevealed() )
        return;

    // Keep this renderer close to vanilla. Spectator target filtering belongs in
    // gameplay/target selection, not in strategic-line drawing; filtering lines
    // here proved unsafe during in-game testing. Only null-check target pointers.
    const bool directPlayerControl = yw_IsDirectPlayerControlledUnit(yw, bact);

    if ( bact != yw->_userRobo && bact->_host_station != bact->_parent && bact->_parent )
    {
        SDL_Color clr;
        NC_STACK_ypabact *bct;

        if ( !directPlayerControl && bact->_secndTtype == BACT_TGT_TYPE_UNIT )
        {
            clr = yw->GetColor(10);
            bct = bact->_secndT.pbact;
        }
        else
        {
            if ( !bact->_parent )
                return;

            clr = yw->GetColor(11);
            bct = bact->_parent;
        }

        if ( !bct )
            return;

        sub_4F68FC(bact->_position.x, bact->_position.z, bct->_position.x, bct->_position.z, clr);
        return;
    }

    // A directly controlled unit may still have a transient player lock target,
    // but that is not an AI order and must not be represented by strategic
    // attack/waypoint lines. Squad relationship lines above remain available.
    if ( directPlayerControl )
        return;

    if ( bact->_secndTtype == BACT_TGT_TYPE_UNIT )
    {
        NC_STACK_ypabact *bct = bact->_secndT.pbact;
        if ( !bct )
            return;

        sub_4F68FC(bact->_position.x, bact->_position.z, bct->_position.x, bct->_position.z,  yw->GetColor(10));
        return;
    }

    if ( bact->_secndTtype == BACT_TGT_TYPE_CELL )
    {
        sub_4F68FC(bact->_position.x, bact->_position.z, bact->_sencdTpos.x, bact->_sencdTpos.z, yw->GetColor(10));
    }
    else
    {
        if ( bact->_primTtype == BACT_TGT_TYPE_CELL )
        {
            sub_4F68FC(bact->_position.x, bact->_position.z, bact->_primTpos.x, bact->_primTpos.z, yw->GetColor(9));
        }
        else if ( bact->_primTtype == BACT_TGT_TYPE_UNIT )
        {
            if ( !bact->_primT.pbact )
                return;

            sub_4F68FC(bact->_position.x, bact->_position.z, bact->_primT.pbact->_position.x, bact->_primT.pbact->_position.z, yw->GetColor(9));
        }

        if ( bact->_status_flg & BACT_STFLAG_WAYPOINT )
        {
            if ( bact->_status_flg & BACT_STFLAG_WAYPOINTCCL )
            {
                SDL_Color clr = yw->GetColor(9);

                for (int i = 1; i < bact->_waypoints_count; i++)
                    sub_4F68FC(bact->_waypoints[i - 1].x, bact->_waypoints[i - 1].z, bact->_waypoints[i].x, bact->_waypoints[i].z, clr);

                sub_4F68FC(bact->_waypoints[bact->_waypoints_count - 1].x, bact->_waypoints[bact->_waypoints_count - 1].z, bact->_waypoints[0].x, bact->_waypoints[0].z, clr);
            }
            else if ( bact->_waypoints_count > 0 )
            {
                SDL_Color clr = yw->GetColor(9);

                for (int i = bact->_current_waypoint; i < bact->_waypoints_count - 1; i++)
                    sub_4F68FC(bact->_waypoints[i].x, bact->_waypoints[i].z, bact->_waypoints[i + 1].x, bact->_waypoints[i + 1].z, clr);
            }
        }
    }
}

void  sb_0x4f8f64__sub1__sub0(NC_STACK_ypaworld *yw)
{
    for( NC_STACK_ypabact* &bact : yw->_unitsList )
    {
        if ( bact->_bact_type == BACT_TYPES_ROBO && bact != yw->_userRobo )
        {
            NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(bact);

            for (int i = 0; i < 8; i++)
            {
                int v10 = 0;

                switch ( i )
                {
                case 0:
                    if ( robo->_roboRadarValue > 0 )
                        v10 = robo->_roboRadarCellID;
                    break;

                case 1:
                    if ( robo->_roboSafetyValue > 0 )
                        v10 = robo->_roboSafetyCellID;
                    break;

                case 2:
                    if ( robo->_roboPowerValue > 0 )
                        v10 = robo->_roboPowerCellID;
                    break;

                case 3:
                    if ( robo->_roboEnemyValue > 0 )
                        v10 = robo->_roboEnemyCellID;
                    break;

                case 4:
                    if ( robo->_roboConqValue > 0 )
                        v10 = robo->_roboConqCellID;
                    break;

                case 5:
                    if ( robo->_roboPositionValue > 0 )
                        v10 = robo->_roboPositionCellID;
                    break;

                case 6:
                    if ( robo->_roboExploreValue > 0 )
                        v10 = robo->_roboExploreCellID;
                    break;

                case 7:
                    if ( robo->_roboDangerValue > 0 )
                        v10 = robo->_roboDangerCellID;
                    break;

                default:
                    break;
                }

                if ( v10 )
                {
                    vec2d secC = World::SectorIDToCenterPos2( {v10 % yw->_mapSize.x, v10 / yw->_mapSize.x} );

                    sub_4F68FC(bact->_position.x, bact->_position.z, secC.x, secC.y, yw->GetColor(i));
                }
            }

            if ( robo->_roboBuildingDuty )
            {
                vec2d secC = World::SectorIDToCenterPos2( {robo->_roboBuildingCellID % yw->_mapSize.x, robo->_roboBuildingCellID / yw->_mapSize.x} );

                if ( (yw->_timeStamp / 300) & 1 )
                    sub_4F68FC(bact->_position.x, bact->_position.z, secC.x, secC.y, yw->GetColor(0));
            }

            if ( robo->_roboVehicleDuty )
            {
                vec2d secC = World::SectorIDToCenterPos2( {robo->_roboVehicleCellID % yw->_mapSize.x, robo->_roboVehicleCellID / yw->_mapSize.x} );

                if ( (yw->_timeStamp / 300) & 1 )
                {
                    sub_4F68FC(bact->_position.x, bact->_position.z, secC.x, secC.y, yw->GetColor(7));
                }
            }
        }
    }
}

void sb_0x4f8f64__sub1(NC_STACK_ypaworld *yw)
{
    if ( robo_map.field_1E8 & 0x100 )
    {
        if ( yw->_userRobo != yw->_userUnit && yw->_userUnit->_parent )
        {
            sub_4F68FC(yw->_userUnit->_position.x, yw->_userUnit->_position.z, yw->_userUnit->_parent->_position.x, yw->_userUnit->_parent->_position.z, yw->GetColor(11));

            if ( yw->_userUnit->IsParentMyRobo() &&
                 !yw_IsDirectPlayerControlledUnit(yw, yw->_userUnit) )
            {
                int v7 = 0;
                float a5, a6;

                if ( yw->_userUnit->_primTtype == BACT_TGT_TYPE_CELL )
                {
                    a5 = yw->_userUnit->_primTpos.x;
                    a6 = yw->_userUnit->_primTpos.z;
                    v7 = 1;
                }
                else if ( yw->_userUnit->_primTtype == BACT_TGT_TYPE_UNIT )
                {
                    a5 = yw->_userUnit->_primT.pbact->_position.x;
                    a6 = yw->_userUnit->_primT.pbact->_position.z;
                    v7 = 1;
                }

                if ( v7 )
                    sub_4F68FC(yw->_userUnit->_position.x, yw->_userUnit->_position.z, a5, a6, yw->GetColor(9));
            }
        }
    }
    else
    {
        if ( robo_map.field_1EC & 4 )
        {
            for (NC_STACK_ypabact* const comm: yw->_cmdrsRemap)
            {
                if (comm->_status != BACT_STATUS_DEAD)
                    sub_4F72E8(yw, comm);

                for( NC_STACK_ypabact* &kid : comm->_kidList )
                {
                    if ( kid->_status != BACT_STATUS_DEAD && !kid->ShouldHideFromStrategicUI() )
                        sub_4F72E8(yw, kid);
                }
            }
        }
        else
        {
            for ( size_t i = 0; i < yw->_cmdrsRemap.size(); ++i )
            {
                auto *commander = yw->_cmdrsRemap[i];
                if ( commander->_status != BACT_STATUS_DEAD &&
                     (static_cast<int>(i) == yw->_activeCmdrRemapIndex ||
                      yw->CanShareHostUnits(yw->_userRobo, commander->_host_station)) )
                    sub_4F72E8(yw, commander);
            }
        }

        // Position cross of the controlled unit; the Spectator has none.
        if ( yw->_userUnit && !yw->IsSpectatorControlled() )
        {
            sub_4F68FC(yw->_userUnit->_position.x, 0.0, yw->_userUnit->_position.x, -yw->_mapLength.y, yw->GetColor(13));
            sub_4F68FC(0.0, yw->_userUnit->_position.z, yw->_mapLength.x, yw->_userUnit->_position.z, yw->GetColor(13));
        }

        if ( !yw->IsSpectatorControlled() )
        {
            vec3d playerRoboTarget;
            if ( GetPlayerRoboAIBehaviorMapTarget(yw, &playerRoboTarget) )
            {
                sub_4F68FC(yw->_userRobo->_position.x,
                           yw->_userRobo->_position.z,
                           playerRoboTarget.x,
                           playerRoboTarget.z,
                           yw->GetColor(9));
            }
        }

        if ( robo_map.field_1E8 & 0x200 )
        {
            int wh = yw->_screenSize.x / 2;
            int hh = yw->_screenSize.y / 2;

            SDL_Color selectionColor = yw->GetColor(12);
            yw_GetFactionUiAccent(yw, &selectionColor);
            GFX::Engine.raster_func217(selectionColor);

            GFX::Engine.raster_func201( {dword_516510 - wh,
                                         dword_516514 - hh,
                                         dword_516518 - wh,
                                         dword_516514 - hh} );
            GFX::Engine.raster_func201( {dword_516518 - wh,
                                         dword_516514 - hh,
                                         dword_516518 - wh,
                                         dword_51651C - hh} );
            GFX::Engine.raster_func201( {dword_516518 - wh,
                                         dword_51651C - hh,
                                         dword_516510 - wh,
                                         dword_51651C - hh} );
            GFX::Engine.raster_func201( {dword_516510 - wh,
                                         dword_51651C - hh,
                                         dword_516510 - wh,
                                         dword_516514 - hh} );
        }
    }

    if ( yw->_showDebugMode )
        sb_0x4f8f64__sub1__sub0(yw);
}

void sb_0x4f8f64__sub2__sub0(CmdStream *cur, float a1, float a2, char a3, int a4, int a5)
{
    Common::Point tmp = sub_4F681C( {a1, a2} );

    int v8 = tmp.x - a4 / 2 - robo_map.field_200;
    int v9 = tmp.y - a4 / 2 - robo_map.field_204;
    int v10 = v8 + a4;
    int v11 = v9 + a5;

    if ( v8 < robo_map.field_1F8 && v9 < robo_map.field_1FC && v10 > 0 && v11 > 0 )
    {
        int v31;
        if ( v8 >= 0 )
        {
            v31 = 0;
        }
        else
        {
            v31 = -v8;
            v8 = 0;
        }

        int v12;
        if ( v9 >= 0 )
        {
            v12 = 0;
        }
        else
        {
            v12 = -v9;
            v9 = 0;
        }

        int v30;
        if ( v10 <= robo_map.field_1F8 )
            v30 = 0;
        else
            v30 = robo_map.field_1F8 - v8;

        int v32;
        if ( v11 <= robo_map.field_1FC )
            v32 = a5;
        else
            v32 = robo_map.field_1FC - v9;

        FontUA::set_center_xpos(cur, robo_map.field_200 + v8);
        FontUA::set_center_ypos(cur, robo_map.field_204 + v9);

        if ( v12 )
            FontUA::set_yoff(cur, v12);

        if ( v32 )
            FontUA::set_yheight(cur, v32);

        if ( v31 )
        {
            FontUA::set_xoff(cur, v31);
        }
        else if ( v30 )
        {
            FontUA::set_xwidth(cur, v30);
        }

        FontUA::store_u8(cur, a3);
    }
}

void sb_0x4f8f64__sub2(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    int a4 = 0, v4 = 0;

    switch ( robo_map.field_1EE )
    {
    case 0:
        v4 = 16;
        a4 = 4;
        break;

    case 1:
        v4 = 17;
        a4 = 8;
        break;

    case 2:
        v4 = 18;
        a4 = 16;
        break;

    case 3:
        v4 = 19;
        a4 = 32;
        break;

    case 4:
        v4 = 20;
        a4 = 64;
        break;

    default:
        break;
    }

    if ( a4 >= 8 )
    {
        if ( robo_map.field_1EC & 1 )
        {
            FontUA::select_tileset(cur, v4);

            for ( const auto &ps : yw->_powerStations )
            {
                if ( ps.second.pCell )
                {
                    if ( yw_IsStrategicMapCellVisible(yw, ps.second.pCell) )
                    {
                        if ( ps.second.EffectivePower > 0 )
                        {
                            int v9 = 0;

                            vec2d tmp = World::SectorIDToCenterPos2(ps.second.CellId);

                            if ( ps.second.EffectivePower <= 32)
                                v9 = 0x80;
                            else if ( ps.second.EffectivePower <= 64)
                                v9 = 0x81;
                            else if ( ps.second.EffectivePower <= 96)
                                v9 = 0x82;
                            else if ( ps.second.EffectivePower <= 128)
                                v9 = 0x83;
                            else if ( ps.second.EffectivePower <= 160)
                                v9 = 0x84;
                            else if ( ps.second.EffectivePower <= 192)
                                v9 = 0x85;
                            else if ( ps.second.EffectivePower <= 224)
                                v9 = 0x86;
                            else if ( ps.second.EffectivePower <= 256)
                                v9 = 0x87;

                            sub_4F6980(cur, tmp.x, tmp.y, 0x89, a4, a4);
                            sb_0x4f8f64__sub2__sub0(cur, tmp.x, tmp.y, v9, a4, a4 / 8);
                        }
                    }
                }
            }

            for ( const TMapGem &gem : yw->_techUpgrades )
            {
                cellArea &cell = yw->SectorAt(gem.CellId);
                if ( yw_IsStrategicMapCellVisible(yw, &cell) )
                {
                    int v13 = 1;

                    if ( cell.PurposeType == cellArea::PT_TECHUPGRADE )
                    {
                        if ( yw->_timeStamp / 300 & 1 )
                            v13 = 0;
                    }

                    if ( v13 )
                    {
                        vec2d tmp = World::SectorIDToCenterPos2( gem.CellId );
                        sub_4F6980(cur, tmp.x, tmp.y, 0x88, a4, a4);
                    }
                }
            }

            for ( const TMapGate &gate : yw->_levelInfo.Gates )
            {
                if ( gate.PCell->PurposeType == cellArea::PT_GATECLOSED )
                {
                    if ( yw_IsStrategicMapCellVisible(yw, gate.PCell) )
                    {
                        vec2d tmp = World::SectorIDToCenterPos2( gate.CellId );
                        sub_4F6980(cur, tmp.x, tmp.y, 0x93, a4, a4);
                    }

                    for ( const TMapKeySector &ks : gate.KeySectors )
                    {
                        if ( ks.PCell )
                        {
                            if ( yw_IsStrategicMapCellVisible(yw, ks.PCell) )
                            {
                                if ( ks.PCell->owner == yw->_userRobo->_owner || yw->_timeStamp / 300 & 1 )
                                {
                                    vec2d tmp = World::SectorIDToCenterPos2( ks.CellId );
                                    sub_4F6980(cur, tmp.x, tmp.y, 0x8A, a4, a4);
                                }
                            }
                        }
                    }
                }
                else if ( gate.PCell->PurposeType == cellArea::PT_GATEOPENED )
                {
                    if ( yw_IsStrategicMapCellVisible(yw, gate.PCell) )
                    {
                        if ( yw->_timeStamp / 300 & 1 )
                        {
                            vec2d tmp = World::SectorIDToCenterPos2( gate.CellId );
                            sub_4F6980(cur, tmp.x, tmp.y, 0x94, a4, a4);
                        }
                    }
                }
            }

            for (const TMapSuperItem &sitem : yw->_levelInfo.SuperItems)
            {
                int v29 = 0;
                int v61 = 0;

                if ( sitem.Type == TMapSuperItem::TYPE_BOMB )
                {
                    v29 = 0x8E;

                    if ( sitem.State == TMapSuperItem::STATE_INACTIVE )
                        v61 = 0x8B;
                    else if ( sitem.State == TMapSuperItem::STATE_ACTIVE ||
                              sitem.State == TMapSuperItem::STATE_STOPPED )
                        v61 = 0x8C;
                    else if ( sitem.State == TMapSuperItem::STATE_TRIGGED )
                        v61 = 0x8D;
                }
                else if ( sitem.Type == TMapSuperItem::TYPE_WAVE )
                {
                    v29 = 0x92;

                    if ( sitem.State == TMapSuperItem::STATE_INACTIVE )
                        v61 = 0x8F;
                    else if ( sitem.State == TMapSuperItem::STATE_ACTIVE ||
                              sitem.State == TMapSuperItem::STATE_STOPPED )
                        v61 = 0x90;
                    else if ( sitem.State == TMapSuperItem::STATE_TRIGGED )
                        v61 = 0x91;
                }

                if ( v61 )
                {
                    int v34 = 0;

                    if ( yw_IsStrategicMapCellVisible(yw, sitem.PCell) )
                    {
                        if ( sitem.PCell->owner == yw->_userRobo->_owner || yw->_timeStamp / 300 & 1 )
                            v34 = 1;
                    }

                    if ( v34 )
                    {
                        vec2d tmp = World::SectorIDToCenterPos2( sitem.CellId );
                        sub_4F6980(cur, tmp.x, tmp.y, v61, a4, a4);
                    }

                    if ( v29 )
                    {
                        for ( const TMapKeySector &ks : sitem.KeySectors )
                        {
                            if ( ks.PCell )
                            {
                                if ( yw_IsStrategicMapCellVisible(yw, ks.PCell) )
                                {
                                    if ( ks.PCell->owner == yw->_userRobo->_owner || yw->_timeStamp / 500 & 1 )
                                    {
                                        vec2d tmp = World::SectorIDToCenterPos2( ks.CellId );
                                        sub_4F6980(cur, tmp.x, tmp.y, v61, a4, a4);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

void sub_4F6DFC(NC_STACK_ypaworld *yw, CmdStream *cur, int height, int width, NC_STACK_ypabact *bact, int a6)
{
    // OpenNeoUA invisible: cloaked stealth units never appear on the strategic map / radar
    // (icon, view triangle and health bar are all drawn from here).
    // The Spectator's own UFO never appears on the map or radar (icon and view triangle).
    if ( yw->IsSpectatorBact(bact) )
        return;

    // Spectator Mode sees every faction, including the hidden Black Sect.
    if ( bact->_status != BACT_STATUS_DEAD && !bact->IsInvisibleUnrevealed() &&
         (yw->IsSpectatorControlled() || !bact->IsHiddenFor( yw->GetPlayerOwner() )) )
    {
        int v8 = 0;

        if ( a6 )
        {
            if ( bact->_bact_type == BACT_TYPES_MISSLE )
                v8 = bact->_owner + 1;
            else
            {
                int protoId = ResolveUnitDisplayVehicleProtoId(yw, bact);
                v8 = protoId >= 0 ? yw->_vhclProtos[protoId].type_icon : 0;
            }
        }
        else
        {
            switch ( bact->_bact_type )
            {
            case BACT_TYPES_BACT:
                v8 = bact->_owner + 9;
                break;

            case BACT_TYPES_ROBO:
                switch ( robo_map.field_1EE )
                {
                case 0:
                case 1:
                    v8 = bact->_owner + 0x30;
                    break;

                case 2:
                    v8 = bact->_owner + 0x28;
                    break;

                case 3:
                    v8 = bact->_owner + 0x20;
                    break;

                case 4:
                    v8 = bact->_owner + 0x18;
                    break;
                }
                break;

            case BACT_TYPES_MISSLE:
                v8 = bact->_owner + 1;
                break;

            case BACT_TYPES_TANK:
            case BACT_TYPES_CAR:
                v8 = bact->_owner + 0x19;
                break;

            case BACT_TYPES_FLYER:
                v8 = bact->_owner + 0x11;
                break;

            case BACT_TYPES_UFO:
                v8 = bact->_owner + 0x21;
                break;

            case BACT_TYPES_GUN:
                v8 = bact->_owner + 0x29;
                break;

            default:
                v8 = 0x41;
                break;
            }
        }

        sub_4F6980(cur, bact->_position.x, bact->_position.z, v8, height, width);

        // map_direction = no (static units such as spawners): no view triangle.
        const int dirProtoId = bact->_bact_type == BACT_TYPES_MISSLE ? -1
                             : ResolveUnitDisplayVehicleProtoId(yw, bact);
        const bool showDirection = dirProtoId < 0 || yw->_vhclProtos[dirProtoId].map_direction;

        if ( bact->_bact_type != BACT_TYPES_MISSLE && robo_map.field_1EE > 2 && showDirection )
        {
            SDL_Color clr = yw->GetColor(bact->_owner);

            int v31 = 0;
            float v33, v35;

            float v21;
            float v22;
            float v23;
            float v24;
            float v25;

            if ( bact == yw->_userRobo )
            {
                v33 = bact->_viewer_rotation.m02;
                v35 = bact->_viewer_rotation.m22;

                if ( bact == yw->_userUnit )
                {
                    v21 = -380.0;
                    v22 = 380.0;

                    v23 = -300.0;
                    v24 = 600.0;
                    v25 = -300.0;

                    v31 = 1;

                    clr = yw->GetColor(13);
                }
                else
                {
                    v21 = -85.0;
                    v22 = 85.0;

                    v23 = 0.0;
                    v24 = 700.0;
                    v25 = 0.0;
                }
            }
            else if ( bact == yw->_userUnit )
            {
                v33 = yw->_viewerRotation.m02;
                v35 = yw->_viewerRotation.m22;

                v21 = -190.0;
                v22 = 190.0;

                v23 = -200.0;
                v24 = 400.0;
                v25 = -200.0;

                v31 = 1;

                clr = yw->GetColor(13);
            }
            else
            {
                v33 = bact->_rotation.m02;
                v35 = bact->_rotation.m22;

                v21 = -40.0;
                v22 = 40.0;

                v23 = 0.0;
                v24 = 350.0;
                v25 = 0.0;
            }

            float v30 = sqrt(POW2(v33) + POW2(v35));
            float v34, v36;

            if ( v30 <= 0.0 )
            {
                v36 = 1.0;
                v34 = 0.0;
            }
            else
            {
                v34 = v33 / v30;
                v36 = v35 / v30;
            }

            float v14 = -v34;

            float a3 = v36 * v21 + v14 * v23 + bact->_position.x;
            float v28 = v34 * v21 + v36 * v23 + bact->_position.z;
            float v16 = v36 * 0.0 + v14 * v24 + bact->_position.x;
            float v15 = v34 * 0.0 + v36 * v24 + bact->_position.z;

            sub_4F68FC(a3, v28, v16, v15, clr);

            float v27 = v36 * v22 + v14 * v25 + bact->_position.x;
            float v29 = v34 * v22 + v36 * v25 + bact->_position.z;

            sub_4F68FC(v27, v29, v16, v15, clr);

            if ( v31 )
                sub_4F68FC(a3, v28, v27, v29, clr); // Also draw base of view triangle
        }

        // This function is reached only for units in cells visible through
        // MapViewMask. When the Energy layer is enabled, show HP for every
        // currently visible non-neutral unit, including enemies and remote
        // Host Stations.
        const bool drawHealthBar = bact->_owner != World::OWNER_0
            && (!yw->IsSpectatorControlled() || !yw->IsSpectatorBact(bact));
        const bool isPlayerHostStation = bact->_bact_type == BACT_TYPES_ROBO
            && bact == yw->_userRobo;

        const bool drawHostStationAtSmallZoom = bact->_bact_type == BACT_TYPES_ROBO;

        if ( bact->_bact_type != BACT_TYPES_MISSLE && !isPlayerHostStation && drawHealthBar )
        {
            if ( robo_map.field_1EC & 4 && bact->_energy_max > 0
                    && (robo_map.field_1EE > 2 || drawHostStationAtSmallZoom) )
            {
                float v32 = (float)bact->_energy / (float)bact->_energy_max;
                int v19;

                if ( v32 > 0.25 )
                {
                    if ( v32 > 0.5 )
                    {
                        if ( v32 > 0.75 )
                            v19 = 0x83;
                        else
                            v19 = 0x82;
                    }
                    else
                    {
                        v19 = 0x81;
                    }
                }
                else
                {
                    v19 = 0x80;
                }

                if ( bact->_bact_type == BACT_TYPES_ROBO )
                {
                    // Host Station icons use MAPROBO, which has no lifemeter
                    // glyphs. Use the same zoom-dependent lifemeter tileset
                    // and dimensions as ordinary units, then restore MAPROBO
                    // for the caller's next Host Station icon.
                    const int healthTileset = yw_RoboMapVehicleTileset();
                    const int healthWidth = yw->_guiTiles[healthTileset]->map[128].w;
                    const int healthHeight = yw->_guiTiles[healthTileset]->h;

                    FontUA::select_tileset(cur, healthTileset);

                    const int hostIconHeight = yw->_guiTiles[1]->h;
                    const int healthBarYOffset = -(hostIconHeight + healthHeight) / 2 + 14;

                    sub_4F6980(cur, bact->_position.x, bact->_position.z, v19,
                                healthWidth, healthHeight, healthBarYOffset);
                    FontUA::select_tileset(cur, 1);
                }
                else
                {
                    // Keep the vanilla vehicle lifemeter dimensions and
                    // tileset. Only Host Stations need the separate MAPROBO
                    // lifemeter path above.
                    sub_4F6980(cur, bact->_position.x, bact->_position.z, v19,
                                height, width);
                }
            }
        }
    }
}

NC_STACK_ypabact * sub_4D3C3C(NC_STACK_ypabact *bact)
{
    if ( !bact )
        return nullptr;

    if ( !bact->_parent )
        return nullptr;

    if ( bact->_parent != bact->_host_station )
        return bact->_parent;

    return bact;
}

void sub_4F7BE8(NC_STACK_ypaworld *yw, CmdStream *cur, NC_STACK_ypabact *bact, int a2, int a4, int a5, int a6)
{
    if ( bact )
    {
        if ( bact->ShouldHideFromStrategicUI() )
            return;

        // OpenNeoUA invisible: no strategic-map marker dots for a cloaked unit/squad member.
        if ( bact->IsInvisibleUnrevealed() )
            return;

        FontUA::select_tileset(cur, a2);

        sub_4F6980(cur, bact->_position.x, bact->_position.z, a4, a5, a6);

        for( NC_STACK_ypabact* &kid : bact->_kidList )
        {
            if ( kid->_status != BACT_STATUS_DEAD && !kid->ShouldHideFromStrategicUI() )
                sub_4F6980(cur, kid->_position.x, kid->_position.z, a4, a5, a6);
        }
    }
}

int NC_STACK_ypaworld::sb_0x4f8f64__sub3__sub0(const Common::Point &sector)
{
    int enrg = 0;

    for( NC_STACK_ypabact* &v2 : _cells(sector).unitsList )
    {
        if ( v2->_status != BACT_STATUS_DEAD && v2->_status != BACT_STATUS_BEAM )
        {
            if ( v2->_bact_type != BACT_TYPES_ROBO && v2->_bact_type != BACT_TYPES_MISSLE && v2->_bact_type != BACT_TYPES_GUN )
                enrg += (v2->_energy_max + 99) / 100;
        }
    }

    return enrg;
}

void sb_0x4f8f64__sub3__sub1(NC_STACK_ypaworld *yw, const std::string &labl, int tileset_id, CmdStream *cur, int a4, int a5)
{
    int v8 = yw->_guiTiles[tileset_id]->GetWidth(labl);

    Common::Point tmp = sub_4F681C( World::SectorIDToPos2( {a4, a5} ) );

    int v9 = tmp.x - robo_map.field_200;
    int v10 = tmp.y - robo_map.field_204;

    if ( tmp.x - robo_map.field_200 > 0 && v10 > 0 && tmp.x - robo_map.field_200 + v8 < robo_map.field_1F8 && tmp.y - robo_map.field_204 + yw->_guiTiles[tileset_id]->h < robo_map.field_1FC )
    {
        FontUA::select_tileset(cur, tileset_id);
        FontUA::set_center_xpos(cur, robo_map.field_200 + v9);
        FontUA::set_center_ypos(cur, robo_map.field_204 + v10);

        for ( uint8_t c : labl )
            FontUA::store_s8(cur, c);
    }
}

void sb_0x4f8f64__sub3(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    int v111 = 0;
    int a5 = 0;
    int a4 = 0;
    int v114 = 0;
    int v110 = 0;
    int v7 = 0;
    int v99 = 0;

    switch ( robo_map.field_1EE )
    {
    case 0:
        v111 = 4;
        v114 = 59;
        v110 = 16;
        a5 = yw->_guiTiles[59]->h;
        a4 = yw->_guiTiles[59]->map[1].w;
        v7 = 23;
        v99 = 19;
        break;

    case 1:
        v114 = 59;
        v111 = 8;
        v110 = 17;
        a5 = yw->_guiTiles[59]->h;
        a4 = yw->_guiTiles[59]->map[1].w;
        v7 = 23;
        v99 = 19;
        break;

    case 2:
        v111 = 16;
        v114 = 60;
        v110 = 18;
        a5 = yw->_guiTiles[60]->h;
        a4 = yw->_guiTiles[60]->map[1].w;
        v7 = 22;
        v99 = 18;
        break;

    case 3:
        v110 = 19;
        v111 = 32;
        v114 = 61;
        a5 = yw->_guiTiles[61]->h;
        a4 = yw->_guiTiles[61]->map[1].w;
        v7 = 21;
        v99 = 17;
        break;

    case 4:
        v110 = 20;
        v111 = 64;
        v114 = 28;
        a5 = yw->_guiTiles[28]->h;
        a4 = yw->_guiTiles[28]->map[1].w;
        v7 = 20;
        v99 = 16;
        break;
    }

    switch ( yw->_doAction )
    {
    case World::DOACTION_2:
        if ( !(robo_map.field_1E8 & 0x200) )
        {
            if ( yw->_guiActFlags & 0x20 )
            {
                FontUA::select_tileset(cur, v114);

                sub_4F6980(cur, yw->_bactOnMouse->_position.x, yw->_bactOnMouse->_position.z, 0x86, a4, a5);
            }
            else if ( yw->_guiActFlags & 0x10 && yw->_mouseGrabbed == false)
            {
                if ( yw->_cellOnMouse->owner == yw->_userRobo->_owner && yw->_cellOnMouse->IsCanSee(yw->_userRobo->_owner) )
                {
                    FontUA::select_tileset(cur, v114);

                    sub_4F6980(cur, yw->_cellMouseIsectPos.x, yw->_cellMouseIsectPos.z, 0x88, a4, a5);
                }
                else
                {
                    FontUA::select_tileset(cur, v110);

                    sub_4F6980(cur, yw->_cellOnMouse->CenterPos.x, yw->_cellOnMouse->CenterPos.z, 66, v111, v111);
                }
            }
        }
        break;

    case World::DOACTION_5:
        FontUA::select_tileset(cur, v114);

        sub_4F6980(cur, yw->_bactOnMouse->_position.x, yw->_bactOnMouse->_position.z, 0x85, a4, a5);
        break;

    case World::DOACTION_6:
        FontUA::select_tileset(cur, v110);

        sub_4F6980(cur, yw->_cellOnMouse->CenterPos.x, yw->_cellOnMouse->CenterPos.z, 65, v111, v111);
        break;

    case World::DOACTION_8:
        if ( !(robo_map.field_1E8 & 0x200) )
        {
            if ( yw->_bactOnMouse )
            {
                if ( yw->_bactOnMouse == yw->_userRobo )
                {
                    int v22 = yw->_guiTiles[1]->h;

                    FontUA::select_tileset(cur, 1);

                    sub_4F6980(cur, yw->_bactOnMouse->_position.x, yw->_bactOnMouse->_position.z, v7, v22, v22);
                }
                else
                {
                    NC_STACK_ypabact *v25 = sub_4D3C3C(yw->_bactOnMouse);

                    if ( v25 )
                    {
                        sub_4F7BE8(yw, cur, v25, v114, 0x85, a4, a5);
                    }

                }
            }
        }
        break;

    case World::DOACTION_10:
        FontUA::select_tileset(cur, v114);

        sub_4F6980(cur, yw->_cellMouseIsectPos.x, yw->_cellMouseIsectPos.z, 0x88, a4, a5);
        break;

    default:
        break;
    }

    {
        vec3d playerRoboTarget;
        if ( GetPlayerRoboAIBehaviorMapTarget(yw, &playerRoboTarget) )
        {
            FontUA::select_tileset(cur, v114);
            sub_4F6980(cur, playerRoboTarget.x, playerRoboTarget.z, 0x88, a4, a5);
        }
    }

    if ( bzda.field_1D0 & 0x20 )
    {
        FontUA::select_tileset(cur, 1);

        int v44 = yw->_guiTiles[1]->h;

        sub_4F6980(cur, yw->_userRobo->_position.x, yw->_userRobo->_position.z, v99, v44, v44);
    }
    else
    {
        if ( yw->_activeCmdrRemapIndex != -1 )
        {
            NC_STACK_ypabact *v47 = yw->_cmdrsRemap[yw->_activeCmdrRemapIndex];

            if ( v47 )
            {
                sub_4F7BE8(yw, cur, v47, v114, 0x84, a4, a5);

                if ( v47->_primTtype == BACT_TGT_TYPE_CELL )
                {
                    if ( v47->_primT.pcell->owner != yw->_userRobo->_owner )
                    {
                        vec2d tmp = World::SectorIDToCenterPos2( World::PositionToSectorID(v47->_primTpos) );

                        FontUA::select_tileset(cur, v110);

                        sub_4F6980(cur, tmp.x, tmp.y, 66, v111, v111);

                        FontUA::select_tileset(cur, v114);

                        sub_4F6980(cur, v47->_primTpos.x, v47->_primTpos.z, 0x88, a4, a5);
                    }
                    else
                    {
                        FontUA::select_tileset(cur, v114);

                        sub_4F6980(cur, v47->_primTpos.x, v47->_primTpos.z, 0x88, a4, a5);
                    }
                }
                else if ( v47->_primTtype == BACT_TGT_TYPE_UNIT )
                {
                    FontUA::select_tileset(cur, v114);

                    sub_4F6980(cur, v47->_primT.pbact->_position.x, v47->_primT.pbact->_position.z, 0x86, a4, a5);
                }

                if ( v47->_status_flg & BACT_STFLAG_WAYPOINT )
                {
                    if ( v47->_waypoints_count > 0 )
                    {
                        int v68;

                        if ( v47->_status_flg & BACT_STFLAG_WAYPOINTCCL )
                            v68 = 0;
                        else
                            v68 = v47->_current_waypoint;

                        for (int i = v68; i < v47->_waypoints_count; i++)
                        {
                            FontUA::select_tileset(cur, v114);

                            sub_4F6980(cur, v47->_waypoints[i].x, v47->_waypoints[i].z, 0x88, a4, a5);
                        }
                    }
                }
            }
        }
    }

    // Blinking marker of the controlled unit; the Spectator has none.
    if ( yw->_userUnit && !yw->IsSpectatorControlled() )
    {
        if ( yw->_timeStamp / 300 & 1 )
        {
            FontUA::select_tileset(cur, v114);

            sub_4F6980(cur, yw->_userUnit->_position.x, yw->_userUnit->_position.z, 0x89, a4, a5);
        }
    }

    if ( yw->_lastMsgSender )
    {
        if ( yw->_timeStamp / 300 & 1 )
        {
            FontUA::select_tileset(cur, v114);

            sub_4F6980(cur, yw->_lastMsgSender->_position.x, yw->_lastMsgSender->_position.z, 0x8A, a4, a5);
        }
    }

    for ( const TMapGate &gate : yw->_levelInfo.Gates )
    {
        if ( gate.PCell->PurposeType == cellArea::PT_GATEOPENED )
        {
            int v81 = yw->sb_0x4f8f64__sub3__sub0(gate.CellId);

            int v85 = 1;

            if ( 2 * yw->_beamEnergyCapacity < 2 * v81 )
            {
                v85 = (yw->_timeStamp / 300) & 1; // FLASHING GATES TITLE
            }

            if ( v85 )
                sb_0x4f8f64__sub3__sub1(yw,  fmt::sprintf("%d / %d", 2 * v81, 2 * yw->_beamEnergyCapacity), 0x1F, cur, gate.CellId.x, gate.CellId.y);
        }
    }
}

void sb_0x4f8f64__sub0(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    // OpenNeoUA: the strategic-map controls are now drawn in the title bar.
    // Keep this legacy hook as a no-op so the map render order stays intact.
    (void)yw;
    (void)cur;
}
