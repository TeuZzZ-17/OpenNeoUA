// HUD: radar, compass, weapon lock markers, unit life bars, info panel, cursors and plasma display.
// Split from this file:
//   yw_ui_hud_info.cpp - HUD info panel: vehicle name, reload and magazine bars, weapon damage text and effect icons
//   yw_ui_hud_markers.cpp - HUD markers: spy opacity, unit life bars, overlay cursors, weapon lock and target markers, radar
//   shared declarations: yw_ui_hud_parts.h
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
#include "game/database_session.h"
#include "system/inivals.h"
#include "game/yw_game_ui_internal.h"
#include "game/yw_ui_hud_parts.h"

bool yw_GetPlasmaCurrencyHudLayout(NC_STACK_ypaworld *yw,
                                           uint64_t value,
                                           TPlasmaCurrencyHudLayout *layout)
{
    if ( !yw || !layout || !yw->_guiTiles[PLASMA_CURRENCY_HUD_FONT] ||
         up_panel.field_1D8 <= 4 || up_panel.field_1CC <= 2 )
        return false;

    TileMap *font = yw->_guiTiles[PLASMA_CURRENCY_HUD_FONT];
    constexpr int itemGap = 2;
    const int gapWidth = up_panel.field_1D8;
    const int availableWidth = gapWidth - 4;
    const int iconSize = std::max(8, std::min(14, up_panel.field_1CC - 2));
    const std::string fullSuffix = std::to_string(value);

    int suffixWidth = font->GetWidth(fullSuffix);
    int contentWidth = iconSize + itemGap + suffixWidth;

    layout->suffix = fullSuffix;
    layout->showIcon = true;

    if ( contentWidth > availableWidth )
    {
        layout->suffix = std::to_string(value);
        suffixWidth = font->GetWidth(layout->suffix);
        layout->showIcon = false;
        contentWidth = suffixWidth;
    }

    const int step = up_panel.field_1D0 + up_panel.field_1D8;
    const int mainEnergyLeft = up_panel.x +
                               (up_panel.field_1D4 & 0xFFFF) + step;
    const int gapLeft = mainEnergyLeft + up_panel.field_1D0;
    const int contentLeft = gapLeft + (gapWidth - contentWidth) / 2;

    const int iconTop = up_panel.y + (up_panel.field_1CC - iconSize) / 2;
    const int iconCenterY = iconTop + iconSize / 2;
    layout->textY = iconCenterY - font->h / 2 - yw->_screenSize.y / 2;

    int nextLeft = contentLeft;

    if ( layout->showIcon )
    {
        layout->iconLeft = nextLeft;
        layout->iconTop = iconTop;
        layout->iconSize = iconSize;
        nextLeft += iconSize + itemGap;
    }

    layout->suffixX = nextLeft - yw->_screenSize.x / 2;
    return true;
}

void yw_RenderPlasmaCurrencyHud(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    if ( !yw || !cur || !yw->IsPlasmaCurrencyEnabled() )
        return;

    TPlasmaCurrencyHudLayout layout;
    if ( !yw_GetPlasmaCurrencyHudLayout(yw, yw->GetPlasmaCurrencyHudValue(), &layout) )
        return;

    SDL_Color color = yw_GetFactionUiTextColor(yw);
    FontUA::select_tileset(cur, PLASMA_CURRENCY_HUD_FONT);
    FontUA::set_opacity(cur, yw->GetPlasmaCurrencyHudOpacity());
    FontUA::set_txtColor(cur, color.r, color.g, color.b);
    FontUA::set_center_ypos(cur, layout.textY);

    FontUA::set_center_xpos(cur, layout.suffixX);
    cur->insert(cur->end(), layout.suffix.begin(), layout.suffix.end());

    FontUA::set_txtColor(cur, 255, 255, 255);
    FontUA::set_opacity(cur, 255);
}

void yw_RenderPlasmaCurrencyHudIcon(NC_STACK_ypaworld *yw)
{
    if ( !yw || !yw->IsPlasmaCurrencyEnabled() || !yw->_userRobo ||
         yw->_userRobo->_status == BACT_STATUS_DEAD || yw->IsSpectatorControlled() )
        return;

    TPlasmaCurrencyHudLayout layout;
    if ( !yw_GetPlasmaCurrencyHudLayout(yw, yw->GetPlasmaCurrencyHudValue(), &layout) ||
         !layout.showIcon )
        return;

    NC_STACK_bitmap *icon = StatusIconLoad(StatusIconPlasmaPath(yw),
                                           layout.iconSize, layout.iconSize);
    if ( icon && icon->GetBitmap() )
    {
        StatusIconRenderBitmap(yw, icon, layout.iconLeft, layout.iconTop,
                               layout.iconSize, yw->GetPlasmaCurrencyHudOpacity());
    }
}

void NC_STACK_ypaworld::RenderPlasmaCurrencyBank()
{
    if ( !IsPlasmaCurrencyEnabled() || !_guiTiles[15] )
        return;

    SDL_Surface *screen = GFX::Engine.Screen();
    if ( !screen )
        return;

    TileMap *font = _guiTiles[15];
    std::string amount = std::to_string(_plasmaCurrencyBank);
    for ( int i = (int)amount.size() - 3; i > 0; i -= 3 )
        amount.insert((size_t)i, " ");

    // Compact badge in the top-right corner: it stays clear of the selectable map.
    const int pad = std::max(4, font->h / 3);
    const int height = font->h + pad * 2;
    const int iconSize = height - 4;
    const int textWidth = std::max(GFX::Engine.MeasureScreenTextWidth(amount),
                                   GFX::Engine.MeasureScreenTextWidth("0 000")) + 2;
    const int notch = height / 3;
    const int width = std::min(_screenSize.x / 4, iconSize + textWidth + pad * 4 + notch);
    const int margin = std::max(pad, _screenSize.x / 80);
    const int left = _screenSize.x - margin - width;
    const int top = _GameShell&&_GameShell->EnvMode==ENVMODE_WORKSHOP?DatabaseLayout::For(*this,true).line+2:margin;

    SDL_Rect oldClip;
    SDL_GetSurfaceClipRect(screen, &oldClip);
    SDL_SetSurfaceClipRect(screen, nullptr);

    const Uint32 border = SDL_MapSurfaceRGB(screen, 47, 92, 104);
    const Uint32 body = SDL_MapSurfaceRGB(screen, 7, 18, 23);
    const Uint32 glow = SDL_MapSurfaceRGB(screen, 83, 184, 210);

    // Body with a chamfered lower-left corner, built from one-pixel rows.
    for ( int y = 0; y < height; y++ )
    {
        const int cut = (y >= height - notch) ? (notch - (height - 1 - y)) : 0;
        SDL_Rect row = {left + cut, top + y, width - cut, 1};
        const bool edge = (y == 0 || y == height - 1);
        SDL_FillSurfaceRect(screen, &row, edge ? border : body);
        SDL_Rect side = {left + cut, top + y, 1, 1};
        SDL_FillSurfaceRect(screen, &side, border);
        SDL_Rect right = {left + width - 1, top + y, 1, 1};
        SDL_FillSurfaceRect(screen, &right, border);
    }
    SDL_Rect strip = {left + notch, top + height - 2, width - notch - 1, 1};
    SDL_FillSurfaceRect(screen, &strip, glow);

    NC_STACK_bitmap *icon = StatusIconLoad(StatusIconPlasmaPath(this), iconSize, iconSize);
    if ( icon )
        StatusIconRenderBitmap(this, icon, left + pad, top + (height - iconSize) / 2, iconSize);

    const int textLeft = left + pad * 2 + iconSize;
    const int available = width - (textLeft - left) - pad;
    CmdStream text;
    FontUA::select_tileset(&text, 15);
    FontUA::set_xpos(&text, textLeft);
    FontUA::set_ypos(&text, top + pad);
    FontUA::set_txtColor(&text, 217, 241, 245);
    FontUA::FormateClippedText(font, &text, amount, available, ' ');
    FontUA::set_end(&text);
    GFX::Engine.ProcessDrawSeq(text);
    SDL_SetSurfaceClipRect(screen, &oldClip);
}

SDL_Color yw_GetNeutralSelectionShadowColor()
{
    return GFX::Engine.Color(55, 55, 50);
}

const SDL_Color *yw_GetFactionUiAccent(NC_STACK_ypaworld *yw, SDL_Color *accent)
{
    if (!yw || !accent || !yw->_userRobo ||
        yw->_userRobo->_owner < 1 || yw->_userRobo->_owner > 6)
    {
        return nullptr;
    }

    // Keep the Resistance on the original vanilla cyan/azure UI. Every other
    // faction uses the authoritative owner colour loaded from world.ini.
    if ( yw->_userRobo->_owner == World::OWNER_RESIST )
        return nullptr;

    *accent = yw->GetColor(yw->_userRobo->_owner);
    return accent;
}

SDL_Color yw_GetFactionUiTextColor(NC_STACK_ypaworld *yw)
{
    if ( yw && yw->_userRobo && yw->_userRobo->_owner >= World::OWNER_RESIST &&
         yw->_userRobo->_owner <= World::OWNER_GHOR )
    {
        return yw->GetColor(yw->_userRobo->_owner);
    }

    return GFX::Engine.Color(210, 210, 195);
}

float yw_GetWorldUiMaxDistance()
{
    constexpr float DEFAULT_DISTANCE = 5700.0f;
    const std::string value = System::IniConf::GameWorldUiMaxDistance.Get<std::string>();

    if ( value.empty() || value.find(',') != std::string::npos )
        return DEFAULT_DISTANCE;

    try
    {
        size_t pos = 0;
        float distance = std::stof(value, &pos);
        if ( value.find_first_not_of(" \t\r\n", pos) != std::string::npos ||
             !isfinite(distance) || distance < 0.0f )
        {
            return DEFAULT_DISTANCE;
        }

        if (distance == 0.0f)
            return 0.0f;
        return std::max(100.0f, std::min(distance, 20000.0f));
    }
    catch (...)
    {
        return DEFAULT_DISTANCE;
    }
}

float yw_GetWorldUiFadeStart(float maxDistance)
{
    // Keep the configured value as the hard cutoff, but reserve a visible
    // transition band before it. A proportional band works at normal ranges,
    // while the clamps avoid an imperceptibly short fade at low values or an
    // excessively long translucent zone at very large OpenNeoUA distances.
    const float fadeLength = std::min(maxDistance,
                                      std::max(400.0f,
                                               std::min(maxDistance * 0.35f, 2500.0f)));
    return maxDistance - fadeLength;
}

uint8_t yw_GetWorldUiOpacity(NC_STACK_ypaworld *yw, const vec3d &worldPos)
{
    if (!yw)
        return 0;

    const float maxDistance = yw_GetWorldUiMaxDistance();
    if (maxDistance <= 0.0f)
        return 255;

    const float fadeStart = yw_GetWorldUiFadeStart(maxDistance);
    const float distance = (worldPos - yw->_viewerPosition).length();

    if (distance >= maxDistance)
        return 0;
    if (distance <= fadeStart)
        return 255;

    float ratio = (maxDistance - distance) / (maxDistance - fadeStart);
    ratio = std::max(0.0f, std::min(1.0f, ratio));
    // Smoothstep gives the same continuous curve in both directions: moving
    // away fades out, moving closer fades in, without a visible threshold pop.
    ratio = ratio * ratio * (3.0f - 2.0f * ratio);
    return (uint8_t)dround(ratio * 255.0f);
}

void yw_RenderPlasmaCurrencyPopups(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    if ( !yw || !cur || !yw->IsPlasmaCurrencyEnabled() ||
         yw->_plasmaCurrencyPopups.empty() || !yw->_guiTiles[15] )
        return;

    constexpr uint32_t popupLifetimeMs = 1200;
    constexpr int popupItemGap = 2;
    const int iconSize = std::max(8, std::min(14, yw->_guiTiles[15]->h));
    NC_STACK_bitmap *icon = StatusIconLoad(StatusIconPlasmaPath(yw),
                                           iconSize, iconSize);
    const bool hasIcon = icon && icon->GetBitmap();

    for ( auto it = yw->_plasmaCurrencyPopups.begin();
          it != yw->_plasmaCurrencyPopups.end(); )
    {
        const uint32_t age = (uint32_t)(yw->_timeStamp - it->startTime);
        if ( age >= popupLifetimeMs )
        {
            it = yw->_plasmaCurrencyPopups.erase(it);
            continue;
        }

        Common::Point point;
        if ( !yw_ProjectWorldSelectionPoint(yw, it->worldPos, &point) )
        {
            ++it;
            continue;
        }

        const uint8_t distanceOpacity = yw_GetWorldUiOpacity(yw, it->worldPos);
        if ( distanceOpacity == 0 )
        {
            ++it;
            continue;
        }

        float ageOpacity = 1.0f;
        if ( age < 100 )
            ageOpacity = (float)age / 100.0f;
        else if ( age > 800 )
            ageOpacity = (float)(popupLifetimeMs - age) / 400.0f;

        const uint8_t opacity = (uint8_t)std::max(0, std::min(255,
            (int)std::floor((float)distanceOpacity * ageOpacity)));
        if ( opacity == 0 )
        {
            ++it;
            continue;
        }

        const std::string text = "+" + std::to_string(it->amount);
        const int textWidth = yw->_guiTiles[15]->GetWidth(text);
        const int contentWidth = textWidth +
                                 (hasIcon ? popupItemGap + iconSize : 0);
        const int contentLeft = point.x - contentWidth / 2;
        const int contentTop = point.y - yw->_guiTiles[15]->h -
                               (int)(age * 20 / popupLifetimeMs);

        SDL_Color color = yw_GetFactionUiTextColor(yw);
        color.a = opacity;
        FontUA::select_tileset(cur, 15);
        FontUA::set_opacity(cur, opacity);
        FontUA::set_txtColor(cur, color.r, color.g, color.b);
        FontUA::set_center_xpos(cur, contentLeft - yw->_screenSize.x / 2);
        FontUA::set_center_ypos(cur, contentTop - yw->_screenSize.y / 2);
        cur->insert(cur->end(), text.begin(), text.end());

        if ( hasIcon )
        {
            const int iconLeft = contentLeft + textWidth + popupItemGap;
            const int iconTop = contentTop + (yw->_guiTiles[15]->h - iconSize) / 2;
            StatusIconRenderBitmap(yw, icon, iconLeft, iconTop,
                                   iconSize, opacity);
        }

        FontUA::set_txtColor(cur, 255, 255, 255);
        FontUA::set_opacity(cur, 255);
        ++it;
    }
}

void wis_color2(NC_STACK_ypaworld *yw, float x1, float y1, float x2, float y2, SDL_Color *out1, SDL_Color *out2)
{
    float v7 = yw->_hud.field_86 * 6.28;

    float v24 = cos(v7);
    float v22 = sin(v7);

    float v23 = sqrt(POW2(x1) + POW2(y1));
    if ( v23 > 0.0 )
    {
        x1 /= v23;
        y1 /= v23;
    }

    float v21 = sqrt(POW2(x2) + POW2(y2));
    if ( v21 > 0.0 )
    {
        x2 /= v21;
        y2 /= v21;
    }

    float v12 = (v24 * x1 + v22 * y1 + 1.0) * 0.5;
    int v13 = (yw->_hud.cl2_r - yw->_hud.cl1_r) * v12 + yw->_hud.cl1_r;
    int v16 = (yw->_hud.cl2_b - yw->_hud.cl1_b) * v12 + yw->_hud.cl1_b;
    int v15 = (yw->_hud.cl2_g - yw->_hud.cl1_g) * v12 + yw->_hud.cl1_g;
    *out1 = GFX::Engine.Color(v13, v15, v16);

    float v17 = (v24 * x2 + v22 * y2 + 1.0) * 0.5;
    int v18 = (yw->_hud.cl2_g - yw->_hud.cl1_g) * v17 + yw->_hud.cl1_g;
    int v20 = (yw->_hud.cl2_r - yw->_hud.cl1_r) * v17 + yw->_hud.cl1_r;
    int v19 = (yw->_hud.cl2_b - yw->_hud.cl1_b) * v17 + yw->_hud.cl1_b;
    *out2 = GFX::Engine.Color(v20, v18, v19);
}

void yw_RenderHUDCompass(NC_STACK_ypaworld *yw, sklt_wis *wis)
{
    float v90 = (yw->_timeStamp - wis->field_76) / 180.0;

    wis_color_func func = nullptr;

    if ( wis->field_72 )
        func = wis_color2;

    float xx = yw->_viewerRotation.m02;
    float yy = yw->_viewerRotation.m22;

    float v70 = sqrt( POW2(xx) + POW2(yy) );

    if ( v70 > 0.0 )
    {
        xx /= v70;
        yy /= v70;
    }

    SDL_Color v9 = yw->GetColor(21);
    SDL_Color v73 = yw->GetColor(30);

    float tx = yw->_userUnit->_parent->_position.x - yw->_userUnit->_position.x;
    float ty = yw->_userUnit->_parent->_position.z - yw->_userUnit->_position.z;

    float v13 = tx * yy + ty * xx;
    float v15 = tx * -xx + ty * yy;

    float v17 = sqrt( POW2(v13) + POW2(v15) );

    if ( v17 > 30.0 )
    {
        float v20 = v13 * (1.0 / v17);
        float v23 = v15 * (1.0 / v17);

        yw->_hud.cl1_r = v9.r;
        yw->_hud.cl1_g = v9.g;
        yw->_hud.cl1_b = v9.b;
        yw->_hud.cl2_r = v73.r;
        yw->_hud.cl2_b = v73.b;
        yw->_hud.cl2_g = v73.g;

        yw_RenderVector2D(yw, wis->sklts_intern[3], 0.7, 0.3, v23, -v20, v20, v23, 0.25, 0.3, v9, func, 0, true);
    }

    if ( yw->_userUnit->IsParentMyRobo() )
    {
        int v27 = 0;

        if ( yw->_userUnit->_primTtype == BACT_TGT_TYPE_CELL )
        {
            v27 = 1;
            ty = yw->_userUnit->_primTpos.z - yw->_userUnit->_position.z;
            tx = yw->_userUnit->_primTpos.x - yw->_userUnit->_position.x;
        }
        else if ( yw->_userUnit->_primTtype == BACT_TGT_TYPE_UNIT )
        {
            v27 = 1;
            tx = yw->_userUnit->_primT.pbact->_position.x - yw->_userUnit->_position.x;
            ty = yw->_userUnit->_primT.pbact->_position.z - yw->_userUnit->_position.z;
        }

        if ( v27 )
        {
            SDL_Color v31 = yw->GetColor(22);
            SDL_Color v74 = yw->GetColor(31);

            float v88 = tx * yy + ty * xx;
            float a8 = tx * -xx + ty * yy;

            float v36 = sqrt( POW2(v88) + POW2(a8) );

            if ( v36 > 30.0 )
            {
                float v40 = v88 * (1.0 / v36);
                float v42 = a8 * (1.0 / v36);

                yw->_hud.cl1_r = v31.r;
                yw->_hud.cl1_g = v31.g;
                yw->_hud.cl1_b = v31.b;
                yw->_hud.cl2_r = v74.r;
                yw->_hud.cl2_b = v74.b;
                yw->_hud.cl2_g = v74.g;

                yw_RenderVector2D(yw, wis->sklts_intern[3], 0.7, 0.3, v42, -v40, v40, v42, 0.25, 0.3, v31, func, 0, true);
            }
        }
    }

    if ( yw->_guiVisor.field_18 )
    {
        SDL_Color a11 = yw->GetColor(23);
        SDL_Color v50 = yw->GetColor(32);

        float v45 = yw->_guiVisor.field_18->_position.x - yw->_userUnit->_position.x;
        float v46 = yw->_guiVisor.field_18->_position.z - yw->_userUnit->_position.z;

        float v81 = v45 * yy + v46 * xx;
        float v79 = v45 * -xx + v46 * yy;


        float v52 = sqrt( POW2(v81) + POW2(v79) );

        if ( v52 > 30.0 )
        {
            float v55 = v81 * (1.0 / v52);
            float v58 = v79 * (1.0 / v52);

            yw->_hud.cl1_r = a11.r;
            yw->_hud.cl1_g = a11.g;
            yw->_hud.cl1_b = a11.b;
            yw->_hud.cl2_r = v50.r;
            yw->_hud.cl2_b = v50.b;
            yw->_hud.cl2_g = v50.g;

            yw_RenderVector2D(yw, wis->sklts_intern[3], 0.7, 0.3, v58, -v55, v55, v58, 0.25, 0.3, a11, func, 0, true);
        }
    }

    SDL_Color v60 = yw->GetColor(24);
    SDL_Color v75 = yw->GetColor(33);

    float v72 = 0.25;
    float v71 = 0.3;

    if ( v90 < 1.4 )
    {
        v71 = v90 * 0.3;
        v72 = v90 * 0.25;
    }

    yw->_hud.cl1_r = v60.r;
    yw->_hud.cl1_g = v60.g;
    yw->_hud.cl1_b = v60.b;
    yw->_hud.cl2_r = v75.r;
    yw->_hud.cl2_b = v75.b;
    yw->_hud.cl2_g = v75.g;

    yw_RenderVector2D(yw, wis->sklts_intern[1], 0.7, 0.3, yy, -xx, xx, yy, v72, v71, v60, func, 0, true);

    int v64;

    switch ( yw->_userUnit->_pSector->owner )
    {
    case 0:
        v64 = 0;
        break;

    case 1:
        v64 = 1;
        break;

    case 2:
        v64 = 2;
        break;

    case 3:
        v64 = 3;
        break;

    case 4:
        v64 = 4;
        break;

    case 5:
        v64 = 5;
        break;

    case 6:
        v64 = 6;
        break;

    case 7:
        v64 = 7;
        break;

    default:
        v64 = 0;
        break;
    }

    SDL_Color v65 = yw->GetColor(v64);

    yw->_hud.cl1_r = v65.r;
    yw->_hud.cl1_g = v65.g;
    yw->_hud.cl1_b = v65.b;
    yw->_hud.cl2_r = v65.r;
    yw->_hud.cl2_b = v65.b;
    yw->_hud.cl2_g = v65.g;

    yw_RenderVector2D(yw, wis->sklts_intern[2], 0.7, 0.3, yy, -xx, xx, yy, 0.07, 0.08, v65, func, 0, true);
}

void yw_RenderHUDVectorGFX(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    GFX::Engine.raster_func210( Common::FRect(-1.0, -1.0, 1.0, 1.0) );

    Common::Rect v7;

    if ( !robo_map.IsClosed() )
    {
        v7.left = robo_map.x - (yw->_screenSize.x / 2);
        v7.top = robo_map.y - (yw->_screenSize.y / 2);
        v7.right = robo_map.w + v7.left;
        v7.bottom = robo_map.h + v7.top;
    }

    GFX::Engine.raster_func221(v7);

    sklt_wis *wis = &yw->_hud;

    yw_RenderHUDCompass(yw, wis);

    GFX::Engine.raster_func221(Common::Rect());

    yw_RenderHUDTarget(yw, wis);

    GFX::Engine.raster_func221(v7);

    // Keep the complete left cockpit information cluster continuously visible.
    // The procedural HP bar changes tint with health but never adds a custom
    // pulse/blink; reticle, targeting and the vanilla HUD cadence stay untouched.
    yw_RenderHUDInfo(yw, wis, cur, -0.7, 0.3, yw->_userUnit, -1, 0x10);

    if ( robo_map.IsOpen() )
        GFX::Engine.raster_func221(Common::Rect());

    World::TVhclProto *cockpitProto =
        yw->_userUnit && yw->FindVhclProto(yw->_userUnit->_vehicleID)
            ? yw->FindVhclProto(yw->_userUnit->GetRuntimeVehicleID()) : nullptr;
    if ( cockpitProto )
    {
        constexpr float hudX = -0.7f;
        constexpr float hudY = 0.3f;
        StatusIconRenderCockpit(yw, wis, yw->_userUnit,
                                cockpitProto, hudX, hudY);

        const uint8_t killMarks = yw->_userUnit->GetSessionKillMarks();
        if ( killMarks > 0 )
        {
            constexpr int markGap = 2;
            constexpr int markHeight = 3;
            const float weaponNameY = hudY - wis->field_92 * 12.0f;
            const int weaponNameCenterX = (yw->_screenSize.x / 2) +
                                          (yw->_screenSize.x / 2) * hudX;
            const int weaponNameCenterY = (yw->_screenSize.y / 2) +
                                          (yw->_screenSize.y / 2) * weaponNameY;
            const int tipYScreen = weaponNameCenterY - yw->_fontH - markGap;
            if ( tipYScreen - markHeight >= 4 )
            {
                const int killMarkCenterX = weaponNameCenterX -
                                            yw->_screenSize.x / 2;
                const int tipY = tipYScreen - yw->_screenSize.y / 2;
                SDL_Color markerColor = yw->GetColor(yw->_userUnit->_owner);
                SDL_Color shadowColor = yw_GetNeutralSelectionShadowColor();

                yw_DrawWorldKillMarks(killMarkCenterX + 1, tipY + 1,
                                      killMarks, shadowColor);
                yw_DrawWorldKillMarks(killMarkCenterX, tipY,
                                      killMarks, markerColor);
            }
        }
    }
}
