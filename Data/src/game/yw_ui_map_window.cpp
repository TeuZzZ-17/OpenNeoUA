// Tactical map window: map icons and lines, external sector icons, window creation, scrolling and zoom helpers.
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

void sb_0x4f8f64(NC_STACK_ypaworld *yw)
{
    yw_RenderLegacyStrategicMap(yw);
    yw_RenderArenaMarks(yw, 2 * yw_RoboMapMarkerSizePx());
    yw_RenderCustomMapMarkers(yw);
    yw_RenderMapTitleToolbar(yw);
}

void sub_4C157C(NC_STACK_ypaworld *yw)
{
    float v1 = (robo_map.h - robo_map.field_250) * robo_map.field_1E4;
    float v3 = (robo_map.w - robo_map.field_24C) * robo_map.field_1E0;

    float v6 = (yw->_mapSize.x * World::CVSectorLength);
    int v20 = robo_map.w - robo_map.field_248;

    int v17 = ((robo_map.field_1D8 - v3 * 0.5) * v20) / v6;
    int v19 = v20 * v3 / v6;

    if ( v19 >= robo_map.field_228 )
    {
        if ( v19 > v20 )
            v19 = v20;
    }
    else
    {
        v17 -= (robo_map.field_228 - v19) >> 1;
        v19 = robo_map.field_228;
    }

    if ( v17 < 0 )
        v17 = 0;

    if ( v17 + v19 > v20 )
        v17 = v20 - v19;

    robo_map.field_1CC = v20;
    robo_map.field_1CE = v17;
    robo_map.field_1D0 = v19;

    float v15 = -(robo_map.field_1DC + v1 * 0.5);
    float v14 = (yw->_mapSize.y * World::CVSectorLength);

    v20 = robo_map.h - robo_map.field_250;
    v19 = (v20 * v1 / v14);

    int v18 = ((v20 * v15) / v14);

    if ( v19 >= robo_map.field_228 )
    {
        if ( v19 > v20 )
            v19 = v20;
    }
    else
    {
        v18 -= (robo_map.field_228 - v19) >> 1;
        v19 = robo_map.field_228;
    }

    if ( v18 < 0 )
        v18 = 0;

    if ( v19 + v18 > v20 )
        v18 = v20 - v19;

    robo_map.field_1D2 = v20;
    robo_map.field_1D4 = v18;
    robo_map.field_1D6 = v19;
}

void sub_4C0C00(NC_STACK_ypaworld *yw)
{
    int v20 = robo_map.x - (yw->_screenSize.x / 2);
    int v21 = robo_map.y - (yw->_screenSize.y / 2);
    int v22 = robo_map.w;
    int v23 = robo_map.h;
    const int horizontalTrim = std::max(0, robo_map.field_240 - kRoboMapScrollbarVisualSize);

    const int closeW = std::max(18, yw->_fontDefCloseW);
    const int toolW = std::max(18, std::min(24, yw->_fontH));
    const int toolbarIds[] = {3, 4, 5, 6, 9, 18, 19};
    const bool spectator = yw->IsSpectatorControlled();
    const int toolCount = (int)(sizeof(toolbarIds) / sizeof(toolbarIds[0])) - (spectator ? 1 : 0);
    const int toolStart = std::max(0, robo_map.w - closeW - toolCount * toolW);
    const int toolbarOffsetX = 1;
    const int toolbarOffsetY = 1;

    robo_map.buttons[0] = ButtonBox(robo_map.w - closeW + toolbarOffsetX, toolbarOffsetY,
                                    closeW, yw->_fontH);
    robo_map.buttons[1] = ButtonBox(0, 0, toolStart, yw->_fontH);
    robo_map.buttons[2] = ButtonBox();
    robo_map.buttons[7] = ButtonBox();
    robo_map.buttons[8] = ButtonBox();
    robo_map.buttons[9] = ButtonBox();

    for ( int i = 0; i < toolCount; i++ )
    {
        const int buttonId = toolbarIds[i + (spectator && i >= 4 ? 1 : 0)];
        robo_map.buttons[buttonId] = ButtonBox(toolStart + i * toolW + toolbarOffsetX, toolbarOffsetY,
                                               toolW, yw->_fontH);
    }

    robo_map.cmdCommands.clear();

    // Keep FLAG_WITH_CLOSE on the window so the existing input/close lifecycle
    // remains untouched, but suppress the legacy atlas X. A matching vector X
    // is drawn by yw_RenderMapTitleToolbar() in the exact ButtonBox[0].
    GuiBase::FormateTitle(yw, v20, v21, v22,
                          Locale::Text::WinName(Locale::WINNAME_MAP),
                          &robo_map.cmdCommands, 0,
                          robo_map.flags & ~GuiBase::FLAG_WITH_CLOSE);

    FontUA::next_line(&robo_map.cmdCommands);
    // next_line() returns to the line origin set by FormateTitle. Keep this
    // frame glyph on the map's left edge; the right scrollbar has its own
    // command buffer and remains visually trimmed there.
    FontUA::set_center_xpos(&robo_map.cmdCommands, v20);
    FontUA::reset_tileset(&robo_map.cmdCommands, 13);

    FontUA::store_u8(&robo_map.cmdCommands, 65);

    FontUA::next_line(&robo_map.cmdCommands);
    FontUA::reset_tileset(&robo_map.cmdCommands, 12);

    // The visible horizontal scrollbar starts horizontalTrim pixels below
    // its logical track. Extend only the left frame's final vertical segment
    // by the same amount so the lower-left corner remains connected.
    int v13 = v23 - robo_map.field_250 - 1 + horizontalTrim;
    while (v13 > yw->_fontVScrollH)
    {
        FontUA::store_u8(&robo_map.cmdCommands, 65);
        FontUA::next_line(&robo_map.cmdCommands);

        v13 -= yw->_fontVScrollH;
    }

    if ( v13 > 1 )
    {
        FontUA::set_yheight(&robo_map.cmdCommands, v13 - 1);
        FontUA::store_u8(&robo_map.cmdCommands, 65);
        FontUA::next_line(&robo_map.cmdCommands);
    }

    FontUA::reset_tileset(&robo_map.cmdCommands, 13);
    FontUA::store_u8(&robo_map.cmdCommands, 66);
    FontUA::next_line(&robo_map.cmdCommands);

    FontUA::include(&robo_map.cmdCommands, 0);
    FontUA::include(&robo_map.cmdCommands, 1);
    FontUA::include(&robo_map.cmdCommands, 2);
    FontUA::set_end(&robo_map.cmdCommands);
}

void sub_4C0FEC(NC_STACK_ypaworld *yw)
{
    int v1 = robo_map.x - (yw->_screenSize.x / 2);
    const int horizontalTrim = std::max(0, robo_map.field_240 - kRoboMapScrollbarVisualSize);
    const int verticalTrim = std::max(0, robo_map.field_248 - kRoboMapScrollbarVisualSize);
    int v3 = robo_map.y + robo_map.h - robo_map.field_240 + horizontalTrim
             - (yw->_screenSize.y / 2);

    robo_map.buttons[13] = ButtonBox(0, robo_map.h - robo_map.field_240,
                                     robo_map.field_1CE, robo_map.field_240);

    robo_map.buttons[14] = ButtonBox(robo_map.field_1CE, robo_map.h - robo_map.field_240,
                                     robo_map.field_1D0, robo_map.field_240);

    robo_map.buttons[16] = ButtonBox(robo_map.w - robo_map.field_248,  robo_map.h - robo_map.field_240,
                                     robo_map.field_248,  robo_map.field_240);

    robo_map.buttons[15] = ButtonBox(robo_map.field_1D0 + robo_map.field_1CE,   robo_map.h - robo_map.field_240,
                                     robo_map.field_1CC - robo_map.field_1CE - robo_map.field_1D0,   robo_map.field_240);

    robo_map.t1_cmdbuf_2.clear();

    FontUA::select_tileset(&robo_map.t1_cmdbuf_2, 11);
    FontUA::set_center_xpos(&robo_map.t1_cmdbuf_2, v1);
    FontUA::set_center_ypos(&robo_map.t1_cmdbuf_2, v3);

    int v4 = robo_map.field_1CE;

    if ( v4 > 0 )
    {
        yw_RoboMapStoreTrimmedHorizontalGlyph(&robo_map.t1_cmdbuf_2, 65, horizontalTrim);
        if ( v4 > 1 )
        {
            FontUA::op17(&robo_map.t1_cmdbuf_2, v4);
            yw_RoboMapStoreTrimmedHorizontalGlyph(&robo_map.t1_cmdbuf_2, 66, horizontalTrim);
        }
    }

    yw_RoboMapStoreTrimmedHorizontalGlyph(&robo_map.t1_cmdbuf_2, 68, horizontalTrim);

    FontUA::op17(&robo_map.t1_cmdbuf_2, robo_map.field_1D0 + v4 - 1);

    yw_RoboMapStoreTrimmedHorizontalGlyph(&robo_map.t1_cmdbuf_2, 69, horizontalTrim);
    yw_RoboMapStoreTrimmedHorizontalGlyph(&robo_map.t1_cmdbuf_2, 70, horizontalTrim);

    int v11 = v4 + robo_map.field_1D0;
    if ( v11 < robo_map.field_1CC )
    {
        if ( v11 < robo_map.field_1CC - 1 )
        {
            FontUA::op17(&robo_map.t1_cmdbuf_2, robo_map.field_1CC - 1);

            yw_RoboMapStoreTrimmedHorizontalGlyph(&robo_map.t1_cmdbuf_2, 66, horizontalTrim);
        }
        yw_RoboMapStoreTrimmedHorizontalGlyph(&robo_map.t1_cmdbuf_2, 67, horizontalTrim);
    }

    if ( verticalTrim > 0 )
    {
        // Keep the resize cube trimmed, but compensate half of the removed
        // scrollbar width so it joins the two bars without overshooting.
        FontUA::op17(&robo_map.t1_cmdbuf_2,
                     robo_map.field_1CC + verticalTrim - 1);
        yw_RoboMapStoreTrimmedHorizontalGlyph(&robo_map.t1_cmdbuf_2, 67, horizontalTrim);

        FontUA::add_xpos(&robo_map.t1_cmdbuf_2,
                         std::max(0, verticalTrim / 2 - 1));
        FontUA::set_xoff(&robo_map.t1_cmdbuf_2, (uint8_t)verticalTrim);
    }
    yw_RoboMapStoreTrimmedHorizontalGlyph(&robo_map.t1_cmdbuf_2, 71, horizontalTrim);

    FontUA::set_end(&robo_map.t1_cmdbuf_2);
}

void sub_4C1214(NC_STACK_ypaworld *yw)
{
    const int horizontalTrim = std::max(0, robo_map.field_240 - kRoboMapScrollbarVisualSize);
    const int verticalTrim = std::max(0, robo_map.field_248 - kRoboMapScrollbarVisualSize);
    int v2 = robo_map.x + robo_map.w - robo_map.field_248 + verticalTrim
             - (yw->_screenSize.x / 2);
    int v3 = robo_map.y + robo_map.field_23C - (yw->_screenSize.y / 2);

    robo_map.buttons[10] = ButtonBox(robo_map.w - robo_map.field_248,    robo_map.field_23C,
                                     robo_map.field_248,   robo_map.field_1D4);

    robo_map.buttons[11] = ButtonBox(robo_map.w - robo_map.field_248,    robo_map.field_1D4 + robo_map.field_23C,
                                     robo_map.field_248,   robo_map.field_1D6);

    robo_map.buttons[12] = ButtonBox(robo_map.w - robo_map.field_248,    robo_map.field_1D6 + robo_map.field_1D4 + robo_map.field_23C,
                                     robo_map.field_248,   robo_map.field_1D2 - robo_map.field_1D4 - robo_map.field_1D6);

    robo_map.t1_cmdbuf_1.clear();

    FontUA::set_center_xpos(&robo_map.t1_cmdbuf_1, v2);
    FontUA::set_center_ypos(&robo_map.t1_cmdbuf_1, v3);

    if ( robo_map.field_1D4 > 0 )
    {
        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 13);

        yw_RoboMapStoreTrimmedVerticalGlyph(&robo_map.t1_cmdbuf_1, 67, verticalTrim);
        FontUA::next_line(&robo_map.t1_cmdbuf_1);

        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 12);

        int v9 = robo_map.field_1D4 - 1;
        if ( robo_map.field_1D6 <= 0
                && robo_map.field_1D2 - robo_map.field_1D4 <= 0 )
        {
            // If the scrollbar has no knob or lower track, this is the
            // final vertical segment. Extend it to the trimmed bottom bar.
            v9 += horizontalTrim;
        }

        while (v9 >= yw->_fontVScrollH )
        {
            yw_RoboMapStoreTrimmedVerticalGlyph(&robo_map.t1_cmdbuf_1, 66, verticalTrim);
            FontUA::next_line(&robo_map.t1_cmdbuf_1);

            v9 -= yw->_fontVScrollH;
        }

        if ( v9 > 0 )
        {
            FontUA::set_yheight(&robo_map.t1_cmdbuf_1, v9);
            yw_RoboMapStoreTrimmedVerticalGlyph(&robo_map.t1_cmdbuf_1, 66, verticalTrim);
            FontUA::next_line(&robo_map.t1_cmdbuf_1);
        }
    }

    if ( robo_map.field_1D6 > 0 )
    {
        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 13);
        yw_RoboMapStoreTrimmedVerticalGlyph(&robo_map.t1_cmdbuf_1, 69, verticalTrim);

        FontUA::next_line(&robo_map.t1_cmdbuf_1);

        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 12);

        int v14 = robo_map.field_1D6 - 1;
        if ( robo_map.field_1D2 - robo_map.field_1D4 - robo_map.field_1D6 <= 0 )
            v14 += horizontalTrim;

        while ( v14 > yw->_fontVScrollH )
        {
            yw_RoboMapStoreTrimmedVerticalGlyph(&robo_map.t1_cmdbuf_1, 67, verticalTrim);
            FontUA::next_line(&robo_map.t1_cmdbuf_1);

            v14 -= yw->_fontVScrollH;
        }

        if ( v14 > 1 )
        {
            FontUA::set_yheight(&robo_map.t1_cmdbuf_1, v14 - 1);
            yw_RoboMapStoreTrimmedVerticalGlyph(&robo_map.t1_cmdbuf_1, 67, verticalTrim);
            FontUA::next_line(&robo_map.t1_cmdbuf_1);
        }

        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 13);

        yw_RoboMapStoreTrimmedVerticalGlyph(&robo_map.t1_cmdbuf_1, 70, verticalTrim);
        FontUA::next_line(&robo_map.t1_cmdbuf_1);
    }

    int v21 = robo_map.field_1D2 - robo_map.field_1D4 - robo_map.field_1D6;

    if ( v21 > 0 )
    {
        // When the lower scrollbar track is visible, continue it to the
        // shifted horizontal scrollbar instead of leaving a lower-right gap.
        v21 += horizontalTrim;
        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 12);

        while ( v21 > yw->_fontVScrollH )
        {
            yw_RoboMapStoreTrimmedVerticalGlyph(&robo_map.t1_cmdbuf_1, 66, verticalTrim);
            FontUA::next_line(&robo_map.t1_cmdbuf_1);

            v21 -= yw->_fontVScrollH;
        }

        if ( v21 > 1 )
        {
            FontUA::set_yheight(&robo_map.t1_cmdbuf_1, v21 - 1);

            yw_RoboMapStoreTrimmedVerticalGlyph(&robo_map.t1_cmdbuf_1, 66, verticalTrim);
            FontUA::next_line(&robo_map.t1_cmdbuf_1);
        }
        FontUA::reset_tileset(&robo_map.t1_cmdbuf_1, 13);

        yw_RoboMapStoreTrimmedVerticalGlyph(&robo_map.t1_cmdbuf_1, 68, verticalTrim);
        FontUA::next_line(&robo_map.t1_cmdbuf_1);
    }
    FontUA::set_end(&robo_map.t1_cmdbuf_1);
}

void sub_4F6114(NC_STACK_ypaworld *yw, int a2, CmdStream *cmdbuf, int a3, int a4, int a5, int a6, int a7, mapFunc ffunc, int xpos, int ypos)
{
    int v33;

    if ( a2 == 4)
        v33 = 2;
    else if ( a2 == 8)
        v33 = 3;
    else if ( a2 == 16 )
        v33 = 4;
    else if ( a2 == 32 )
        v33 = 5;
    else if ( a2 == 64 )
        v33 = 6;
    else
    {
        ypa_log_out("yw_maprnd.c/yw_RMapLego(): wrong size\n");

        FontUA::set_end(cmdbuf);
        return ;
    }

    FontUA::set_center_xpos(cmdbuf, xpos);
    FontUA::set_center_ypos(cmdbuf, ypos);

    int msk = a2 - 1;

    FontUA::reset_tileset(cmdbuf, a7);

    int row = a4;

    while (row < a6)
    {
        int v37 = 0;
        int col = a3;
        int v17 = row >> v33;

        if ( msk & row )
        {
            FontUA::set_yoff(cmdbuf, row & msk);

            row += a2 - (msk & row);
        }
        else
        {
            if ( a6 - row >= a2 )
            {
                row += a2;
            }
            else
            {
                FontUA::set_yheight(cmdbuf, a6 - row);

                row = a6;
            }
        }

        if ( col & msk )
        {
            int v37_4 = msk & col;

            int v21 = ffunc(yw, col >> v33, v17) & 0xFF;

            if ( v21 )
            {
                FontUA::set_xoff(cmdbuf, v37_4);
                FontUA::store_u8(cmdbuf, v21);

                v37 = 0;
            }
            else
            {
                v37 = a2 - v37_4;

                FontUA::add_xpos(cmdbuf, v37);
            }

            col += a2 - v37_4;
        }

        while ( col < a5 - a2 )
        {
            int v24 = ffunc(yw, col >> v33, v17) & 0xFF;

            if ( v24 )
            {
                FontUA::store_u8(cmdbuf, v24);

                v37 = 0;
            }
            else
            {
                if ( v37 <= 0 )
                {
                    v37 = a2;

                    FontUA::add_xpos(cmdbuf, v37);
                }
                else
                {
                    v37 += a2;

                    cmdbuf->pop_back();
                    cmdbuf->pop_back();
                    FontUA::store_s16(cmdbuf, v37);
                }
            }

            col += a2;
        }

        if ( a5 - col > 0 )
        {
            int v28 = ffunc(yw, col >> v33, v17) & 0xFF;
            if ( v28 )
            {
                FontUA::set_xwidth(cmdbuf, a5 - col);
                FontUA::store_u8(cmdbuf, v28);
            }
        }
        FontUA::next_line(cmdbuf);

    }
}

int sub_4F6048(NC_STACK_ypaworld *yw, int x, int y)
{
    if ( yw->IsSector( {x, y} ) )
    {
        cellArea &v4 = yw->_cells(x, y);

        if ( robo_map.MapViewMask & v4.view_mask )
        {
            if ( !v4.owner )
                return 8;
            else
                return v4.owner;
        }
    }

    return 0;
}

int sub_4F5FE0(NC_STACK_ypaworld *yw, int x, int y)
{
    if ( yw->IsSector( {x, y} ) )
    {
        cellArea &v6 = yw->_cells(x, y);

        if ( robo_map.MapViewMask & v6.view_mask )
        {
            // External sector map icons are drawn by yw_RenderExternalSectorMapIcons().
            const TSectorDesc &desc = yw->_secTypeArray[v6.type_id];
            const int zoom = robo_map.field_1EE;
            if ( zoom >= 0 && zoom < (int)desc.MapIcon.size() && !desc.MapIcon[zoom].empty() )
                return 0;
            return desc.GUIElementID;
        }
    }

    return 0;
}

int sub_4F5CEC(NC_STACK_ypaworld *yw, int x, int y)
{
    int v9 = x / 4;
    int v8 = x & 3;
    int v7 = y / 4;
    int v27 = y & 3;

    if ( !yw->IsSector( {v9, v7} ) )
        return 0;

    cellArea &v12 = yw->_cells(v9, v7);

    if ( !(robo_map.MapViewMask & v12.view_mask) )
        return 0;

    if ( v8 && v27 )
    {
        const size_t iconZoom = (size_t)std::max(0, robo_map.field_1EE - 2);
        if ( v12.SectorType == 1 )
        {
            TLego *v26 = &yw->_legoArray[ yw->GetLegoBld(&v12, 0, 0) ];
            if ( iconZoom < v26->MapIcon.size() && !v26->MapIcon[iconZoom].empty() )
                return 0;
            int v25 = (16 * (v27 - 1) + v8 - 1 + v26->GUIElementID) & 0xFF;
            return v25;
        }
        else
        {
            TLego *v26 = &yw->_legoArray[ yw->GetLegoBld(&v12, v8 - 1, 2 - (v27 - 1))  ];
            if ( iconZoom < v26->MapIcon.size() && !v26->MapIcon[iconZoom].empty() )
                return 0;
            return v26->GUIElementID;
        }
    }
    else
    {
        // OpenNeoUA: hide only the strategic-map grid/elevation-boundary layer.
        // LEGO terrain and building glyphs are returned by the branch above.
        return 0;
    }
}

// External .sector map icons (map_icon). Same cell layout as the glyph layers above:
// zoom 0/1 draw one icon per sector, zoom 2-4 one per building cell (border cell left
// empty), following the current damage state of each LEGO. Requires the map clip rect.
void yw_RenderExternalSectorMapIcons(NC_STACK_ypaworld *yw)
{
    if ( !yw || !yw->_externalSectors.mapIcons || robo_map.field_1EE < 0 || robo_map.field_1EE > 4 )
        return;

    const int zoom = robo_map.field_1EE;
    const int sectorPx = 4 << zoom;
    const int contentW = robo_map.w - robo_map.field_24C;
    const int contentH = robo_map.h - robo_map.field_250;
    // Match sb_0x4f6650__sub0 integer origin math exactly so custom icons stay locked to the tile grid.
    const int originX = (int)(robo_map.field_1D8 / robo_map.field_1E0 - (contentW / 2));
    const int originY = (int)(-robo_map.field_1DC / robo_map.field_1E4 - (contentH / 2));
    const int screenX = (robo_map.x + robo_map.field_244) - originX;
    const int screenY = (robo_map.y + robo_map.field_23C) - originY;

    auto draw = [&](const std::string &file, int left, int top, int size)
    {
        NC_STACK_bitmap *bitmap = StatusIconLoad(file, size, size);
        StatusIconRenderBitmap(yw, bitmap, left, top, size, 255);
    };

    const int firstX = std::max(0, originX / sectorPx - 1);
    const int firstY = std::max(0, originY / sectorPx - 1);
    const int lastX = std::min(yw->_mapSize.x - 1, (originX + contentW) / sectorPx + 1);
    const int lastY = std::min(yw->_mapSize.y - 1, (originY + contentH) / sectorPx + 1);
    for (int y = firstY; y <= lastY; ++y)
    {
        for (int x = firstX; x <= lastX; ++x)
        {
            if ( !yw->IsSector({x, y}) )
                continue;
            cellArea &cell = yw->_cells(x, y);
            if ( !(robo_map.MapViewMask & cell.view_mask) )
                continue;
            const TSectorDesc &desc = yw->_secTypeArray[cell.type_id];
            if ( zoom < 2 )
            {
                if ( !desc.MapIcon[zoom].empty() )
                    draw(desc.MapIcon[zoom], screenX + x * sectorPx, screenY + y * sectorPx, sectorPx);
                continue;
            }

            // Building cells k = 1..3 of the 4-cell sector strip, shifted by half a cell.
            const int cellPx = sectorPx / 4;
            const int left = screenX + x * sectorPx + cellPx - cellPx / 2;
            const int top = screenY + y * sectorPx + cellPx - cellPx / 2;
            const size_t iconZoom = zoom - 2;
            if ( cell.SectorType == 1 )
            {
                const TLego &lego = yw->_legoArray[yw->GetLegoBld(&cell, 0, 0)];
                if ( !lego.MapIcon[iconZoom].empty() )
                    draw(lego.MapIcon[iconZoom], left, top, cellPx * 3);
                continue;
            }
            for (int by = 0; by < 3; ++by)
                for (int bx = 0; bx < 3; ++bx)
                {
                    const TLego &lego = yw->_legoArray[yw->GetLegoBld(&cell, bx, by)];
                    if ( !lego.MapIcon[iconZoom].empty() )
                        draw(lego.MapIcon[iconZoom], left + bx * cellPx, top + (2 - by) * cellPx, cellPx);
                }
        }
    }
}

void sb_0x4f6650__sub0(NC_STACK_ypaworld *yw, CmdStream *cmdbuf, int xpos, int ypos, int w, int h)
{
    float v7 = robo_map.field_1D8 / robo_map.field_1E0;
    float v8 = -robo_map.field_1DC / robo_map.field_1E4;
    int v9 = v7 - (w / 2);
    int v23 = w + v9;
    int v10 = v8 - (h / 2);
    int v22 = h + v10;

    if ( robo_map.field_1EC & 2 )
        sub_4F6114(yw, 4 << robo_map.field_1EE, cmdbuf, v9, v10, v23, v22, robo_map.field_1EE + 50, sub_4F6048, xpos, ypos);

    if ( robo_map.field_1EC & 1 )
    {
        switch ( robo_map.field_1EE )
        {
        case 0:
            sub_4F6114(yw, 4, cmdbuf, v9, v10, v23, v22, 43, sub_4F5FE0, xpos, ypos);
            break;

        case 1:
            sub_4F6114(yw, 8, cmdbuf, v9, v10, v23, v22, 44, sub_4F5FE0, xpos, ypos);
            break;

        case 2:
            sub_4F6114(yw, 4, cmdbuf, v9 + 2, v10 + 2, v23 + 2, v22 + 2, 42, sub_4F5CEC, xpos, ypos);
            break;

        case 3:
            sub_4F6114(yw, 8, cmdbuf, v9 + 4, v10 + 4, v23 + 4, v22 + 4, 41, sub_4F5CEC, xpos, ypos);
            break;

        case 4:
            sub_4F6114(yw, 16, cmdbuf, v9 + 8, v10 + 8, v23 + 8, v22 + 8, 40, sub_4F5CEC, xpos, ypos);
            break;
        }
    }
}

void sb_0x4f6650(NC_STACK_ypaworld *yw, CmdStream *cmdbuf, int x, int y)
{
    sb_0x4f6650__sub0(yw, cmdbuf, x, y, robo_map.w - robo_map.field_24C, robo_map.h - robo_map.field_250);
    FontUA::set_end(cmdbuf);
}

void sub_4C1814(NC_STACK_ypaworld *yw, int a2, int a3)
{
    float v15 = yw->_mapSize.x * World::CVSectorLength;
    float v12 = yw->_mapSize.y * World::CVSectorLength;

    float v4 = a2 * robo_map.field_1E0;
    float v13 = v4 * 0.5;

    if ( v4 <= v15 )
    {
        if ( robo_map.field_1D8 - v13 >= 0.0 )
        {
            if ( robo_map.field_1D8 + v13 > v15 )
                robo_map.field_1D8 = v15 - v13;
        }
        else
        {
            robo_map.field_1D8 = v13;
        }
    }
    else
    {
        robo_map.field_1D8 = v15 * 0.5;
    }

    float v8 = a3 * robo_map.field_1E4;
    float v14 = v8 * 0.5;

    if ( v8 > v12 )
    {
        robo_map.field_1DC = -v12 * 0.5;
    }
    else
    {
        if ( robo_map.field_1DC + v14 > 0.0 )
        {
            robo_map.field_1DC = -v8 * 0.5;
        }
        else
        {
            if ( robo_map.field_1DC - v14 < -v12 )
                robo_map.field_1DC = -v12 + v14;
        }
    }
}

void  sb_0x451034__sub2(NC_STACK_ypaworld *yw)
{
    robo_map.t1_cmdbuf_1.reserve(256);
    robo_map.t1_cmdbuf_2.reserve(256);
    robo_map.t1_cmdbuf_3.reserve(32768);

    robo_map.flags = (GuiBase::FLAG_CLOSED | GuiBase::FLAG_WITH_CLOSE | GuiBase::FLAG_WITH_DRAGBAR);
    robo_map.field_228 = 8;
    robo_map.field_22C = yw->_guiTiles[10]->map[65].w;
    robo_map.field_230 = yw->_guiTiles[10]->h;
    robo_map.field_234 = 4;
    robo_map.field_238 = yw->_guiTiles[0]->map[113].w;
    robo_map.field_23C = yw->_fontH;
    robo_map.field_240 = yw->_fontHScrollH;
    robo_map.field_244 = yw->_guiTiles[12]->map[65].w;
    robo_map.field_248 = yw->_fontVBScrollW;
    robo_map.field_24C = robo_map.field_248 + robo_map.field_244;
    robo_map.field_250 = robo_map.field_240 + robo_map.field_23C;
    robo_map.field_210 = robo_map.field_248 + 7 * robo_map.field_22C + robo_map.field_244 + 8;
    robo_map.field_212 = robo_map.field_240 + robo_map.field_23C + 96;
    robo_map.field_214 = 32000;
    robo_map.field_216 = 32000;
    robo_map.x = 0;
    robo_map.y = yw->_upScreenBorder;
    robo_map.w = 2 * yw->_screenSize.x / 3;
    robo_map.h = 2 * yw->_screenSize.y / 3;
    robo_map.field_1EE = 4;
    robo_map.field_1EC = 7;
    robo_map.buttons.resize(20);

    robo_map.cmdCommands.reserve(512);
    robo_map.cmdInclude = {&robo_map.t1_cmdbuf_1, &robo_map.t1_cmdbuf_2, &robo_map.t1_cmdbuf_3};

    robo_map.preDraw = yw_RenderMapBackground;
    robo_map.postDraw = sb_0x4f8f64;

    if ( yw->_userRobo )
    {
        robo_map.field_1D8 = yw->_userRobo->_position.x;
        robo_map.field_1DC = yw->_userRobo->_position.z;
    }
    else
    {
        robo_map.field_1DC = -39000.0;
        robo_map.field_1D8 = 39000.0;
    }

    robo_map.field_1E4 = 18.75f;
    robo_map.field_1E0 = 18.75f;

    // Start each level with the map following the current viewer, including
    // when a saved interface state is restored.
    robo_map.field_1ED = 1;
    yw->_roboMapStatus.Data[1] = 1;
    yw->_vhclMapStatus.Data[1] = 1;
    robo_map.field_1E8 = 0;
    robo_map.markerMode = true;
    robo_map.markerDragIndex = -1;
    robo_map.zoomInFlashUntil = 0;
    robo_map.zoomOutFlashUntil = 0;
    robo_map.maximized = false;
    robo_map.restoreRectValid = false;
    robo_map.customMarkers.clear();
    robo_map.MapViewMask = cellArea::ViewMask(1);

    robo_map.field_254 = 0.45;
    robo_map.field_258 = 0;
    robo_map.field_25C = 0.95;
    robo_map.field_260 = 0.6;

    robo_map.field_208 = yw->_screenSize.x - robo_map.field_210;
    robo_map.field_20A = yw->_screenSize.y - yw->_downScreenBorder - robo_map.field_212;
    robo_map.field_20C = robo_map.field_210;
    robo_map.field_20E = robo_map.field_212;

    sub_4C157C(yw);
    sub_4C0C00(yw);
    sub_4C0FEC(yw);
    sub_4C1214(yw);
    MapRoboUpdateMapInt(yw);
    sub_4C1814(yw, robo_map.field_1CC - robo_map.field_244, robo_map.field_1D2);
}

void sub_4C32A8(NC_STACK_ypaworld *yw, TMFWinStatus *status)
{
    if ( status->Valid )
    {
        if ( status->Rect.y < yw->_upScreenBorder
                || status->Rect.x + status->Rect.w > yw->_screenSize.x
                || status->Rect.y + status->Rect.h > yw->_screenSize.y - yw->_downScreenBorder )
        {
            status->Valid = false;
        }
    }

    if ( status->Valid )
    {
        if ( yw->_roboMapStatus.Data[4] < yw->_upScreenBorder
                || yw->_roboMapStatus.Data[3] + yw->_roboMapStatus.Data[5] > yw->_screenSize.x
                || yw->_roboMapStatus.Data[6] + yw->_roboMapStatus.Data[4] > yw->_screenSize.y - yw->_downScreenBorder )
            status->Valid = false;
    }
}

void sub_4C1970(NC_STACK_ypaworld *yw, int a2)
{
    if ( a2 == 1 )
        robo_map.field_1EE++;
    else if ( a2 == 2 )
        robo_map.field_1EE--;

    if ( robo_map.field_1EE > 4 )
        robo_map.field_1EE = 4;
    else if ( robo_map.field_1EE < 1 )
        robo_map.field_1EE = 1;

    // The tactical map uses one live zoom across Host Station/vehicle contexts.
    // Keep both saved UI states aligned so save/load never revives a stale zoom.
    if ( yw )
    {
        yw->_roboMapStatus.Data[2] = robo_map.field_1EE;
        yw->_vhclMapStatus.Data[2] = robo_map.field_1EE;
    }

    switch ( robo_map.field_1EE )
    {
    case 0:
        robo_map.field_1E4 = 300.0f;
        robo_map.field_1E0 = 300.0f;
        break;

    case 1:
        robo_map.field_1E4 = 150.0f;
        robo_map.field_1E0 = 150.0f;
        break;

    case 2:
        robo_map.field_1E4 = 75.0f;
        robo_map.field_1E0 = 75.0f;
        break;

    case 3:
        robo_map.field_1E4 = 37.5f;
        robo_map.field_1E0 = 37.5f;
        break;

    case 4:
        robo_map.field_1E4 = 18.75f;
        robo_map.field_1E0 = 18.75f;
        break;
    }
}

int sb_0x451034__sub3(NC_STACK_ypaworld *yw)
{
    bzda = bzd();

    int v3 = yw->_screenSize.x - 11 * yw->_iconOrderW;
    bzda.field_8FC = v3 / 4;

    // OpenNeoUA default: keep the Genesis/Creation panel compact and anchored to
    // the left edge. nucleus.ini can still override all three geometry values.
    int configuredGenesisWidth = System::IniConf::UiGenesisListWidth.Get<int32_t>();
    if ( configuredGenesisWidth <= 0 )
        configuredGenesisWidth = System::IniConf::UiGenesisListDefaultWidth;
    bzda.field_900 = std::min(yw->_screenSize.x, std::max(60, configuredGenesisWidth));

    int configuredGenesisX = System::IniConf::UiGenesisListX.Get<int32_t>();
    if ( configuredGenesisX < 0 )
        configuredGenesisX = System::IniConf::UiGenesisListDefaultX;
    bzda.field_904 = std::min(configuredGenesisX, std::max(0, yw->_screenSize.x - bzda.field_900));

    // Preserve the legacy spacing inside the non-Genesis toolbar block, then
    // shift that whole block as one unit so its final Analyzer/Menu pair is
    // flush with the right edge. Render positions and click boxes share these
    // same absolute anchors below, avoiding the historical desync caused by
    // moving only the Genesis/create origin.
    bzda.field_908 = yw->_iconOrderW + bzda.field_8FC + bzda.field_8FC / 2;
    bzda.field_90C = 2 * yw->_iconOrderW + bzda.field_908 + bzda.field_8FC;
    bzda.field_910 = 5 * yw->_iconOrderW + bzda.field_90C + bzda.field_8FC;

    const int toolbarRight = bzda.field_910 + 2 * yw->_iconOrderW;
    const int toolbarShiftRight = std::max(0, yw->_screenSize.x - toolbarRight);
    bzda.field_908 += toolbarShiftRight;
    bzda.field_90C += toolbarShiftRight;
    bzda.field_910 += toolbarShiftRight;
    bzda.field_914 = 1;
    bzda.field_918 = 0;
    bzda.flags = 0;
    bzda.buttons.resize(12); // 11 = OpenNeoUA Special Abilities

    bzda.x = 0;
    bzda.y = yw->_screenSize.y - yw->_iconOrderH;
    bzda.w = yw->_screenSize.x;
    bzda.h = yw->_iconOrderH;

    for (int i = 0; i < 12; i++)
        bzda.buttons[i] = ButtonBox();

    bzda.cmdCommands.reserve(1088);
    bzda.field_1D8 = 0;

    sub_4C3A54(yw);

    bzda.field_8EC = 0;
    bzda.field_8F0 = 0;
    bzda.field_8F4 = 0;
    bzda.field_8F8 = 0;

    if ( bzda.field_1D4 & 1 )
    {
        if ( !(bzda.field_1D8 & 1) )
        {
            bzda.field_1D8 |= 1;
            Input::Engine.AddClickBoxFront(&bzda);
        }
    }

    GuiList::tInit args;
    args.resizeable = false;
    args.numEntries = 8;
    args.shownEntries = 8;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 16;

    int genesisListHeight = System::IniConf::UiGenesisListHeight.Get<int32_t>();
    if ( genesisListHeight <= 0 )
        genesisListHeight = System::IniConf::UiGenesisListDefaultHeight;

    const int usableHeight = std::max(1, genesisListHeight - 2 * yw->_fontBorderH);
    const int configuredRows = std::max(1, usableHeight / std::max(1, yw->_fontH));
    args.maxShownEntries = std::min(configuredRows, 64);
    args.shownEntries = std::min(args.shownEntries, args.maxShownEntries);

    args.withIcon = false;
    args.entryHeight = yw->_fontH;
    args.entryWidth = bzda.field_900;
    args.maxEntryWidth = std::max(1024, yw->_screenSize.x);
    args.enabled = true;
    args.vborder = yw->_fontBorderH;
    args.instantInput = true;
    args.keyboardInput = true;
    args.thinScrollbar = true;
    args.fillThinScrollbarGap = true;
    args.wheelScroll = true;
    // Genesis background opacity is data-driven. The OpenNeoUA runtime default is 220
    // when the nucleus.ini key is absent; explicit values still override it.
    int genesisListOpacity = System::IniConf::UiGenesisListOpacity.Get<int32_t>();
    genesisListOpacity = std::max(0, std::min(255, genesisListOpacity));
    args.backgroundOpacity = static_cast<uint8_t>(genesisListOpacity);

    if ( !gui_lstvw.Init(yw, args) )
        return 0;

    sub_4C32A8(yw, &yw->_roboMapStatus);
    if ( yw->_roboFinderStatus.Valid )
    {
        if ( yw->_roboFinderStatus.Rect.y < yw->_upScreenBorder
                || yw->_roboFinderStatus.Rect.x + yw->_roboFinderStatus.Rect.w > yw->_screenSize.x
                || yw->_roboFinderStatus.Rect.h + yw->_roboFinderStatus.Rect.y > yw->_screenSize.y - yw->_downScreenBorder )
        {
            yw->_roboFinderStatus.Valid = false;
        }
    }

    sub_4C32A8(yw, &yw->_vhclMapStatus);
    if ( yw->_vhclFinderStatus.Valid )
    {
        if ( yw->_vhclFinderStatus.Rect.y < yw->_upScreenBorder
                || yw->_vhclFinderStatus.Rect.w + yw->_vhclFinderStatus.Rect.x > yw->_screenSize.x
                || yw->_vhclFinderStatus.Rect.h + yw->_vhclFinderStatus.Rect.y > yw->_screenSize.y - yw->_downScreenBorder )
        {
            yw->_vhclFinderStatus.Valid = false;
        }
    }

    if ( !yw->_roboMapStatus.Data[5] || !yw->_roboMapStatus.Data[6] )
        yw->_roboMapStatus.Valid = false;

    if ( !yw->_vhclMapStatus.Data[5] || !yw->_vhclMapStatus.Data[6] )
        yw->_vhclMapStatus.Valid = false;

    if ( yw->_roboMapStatus.Valid )
    {
        if ( yw->_roboMapStatus.IsOpen )
        {
            yw->GuiWinOpen(&robo_map);
            yw->GuiWinToFront(&robo_map);
        }
        else
            yw->GuiWinClose(&robo_map);

        robo_map.x = yw->_roboMapStatus.Rect.x;
        robo_map.y = yw->_roboMapStatus.Rect.y;
        robo_map.w = yw->_roboMapStatus.Rect.w;
        robo_map.h = yw->_roboMapStatus.Rect.h;
        robo_map.field_1EC = yw->_roboMapStatus.Data[0];
        robo_map.field_1ED = yw->_roboMapStatus.Data[1];
        robo_map.field_1EE = std::max(0, std::min((int)yw->_roboMapStatus.Data[2], 4)); // Zoom levels 0..4.
        robo_map.field_208 = yw->_roboMapStatus.Data[3];
        robo_map.field_20A = yw->_roboMapStatus.Data[4];
        robo_map.field_20C = yw->_roboMapStatus.Data[5];
        robo_map.field_20E = yw->_roboMapStatus.Data[6];

        sub_4C1970(yw, 0);
    }

    if ( yw->_roboFinderStatus.Valid )
    {
        if ( yw->_roboFinderStatus.IsOpen && !yw->IsSpectatorControlled() )
        {
            yw->GuiWinOpen(&squadron_manager);
            yw->GuiWinToFront(&squadron_manager);
        }
        else
            yw->GuiWinClose(&squadron_manager);

        yw_ApplySquadronManagerSavedRect(yw, yw->_roboFinderStatus.Rect);
    }

    return 1;
}
