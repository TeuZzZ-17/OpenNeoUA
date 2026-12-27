// HUD info panel: vehicle name, reload and magazine bars, weapon damage text and effect icons.
#include <cinttypes>
#include <cstring>
#include <cmath>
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

void wis_color(NC_STACK_ypaworld *yw, float x1, float y1, float x2, float y2, SDL_Color *out1, SDL_Color *out2)
{
    float v7 = yw->_hud.field_86 * 2.0 + -1.5;

    float v18 = fabs(v7 - x1);
    float v17 = fabs(v7 - x2);

    if ( v18 > 0.5 )
        v18 = 0.5;

    if ( v17 > 0.5 )
        v17 = 0.5;

    float v8 = v18 * 2.0;
    int v9 = (yw->_hud.cl2_g - yw->_hud.cl1_g) * v8 + yw->_hud.cl1_g;
    int v10 = (yw->_hud.cl2_r - yw->_hud.cl1_r) * v8 + yw->_hud.cl1_r;
    int v11 = (yw->_hud.cl2_b - yw->_hud.cl1_b) * v8 + yw->_hud.cl1_b;

    *out1 = GFX::Engine.Color(v10, v9, v11);

    float v12 = 2.0 * v17;
    int v13 = (yw->_hud.cl2_g - yw->_hud.cl1_g) * v12 + yw->_hud.cl1_g;
    int v14 = (yw->_hud.cl2_r - yw->_hud.cl1_r) * v12 + yw->_hud.cl1_r;
    int v15 = (yw->_hud.cl2_b - yw->_hud.cl1_b) * v12 + yw->_hud.cl1_b;
    *out2 = GFX::Engine.Color(v13, v14, v15);
}

void yw_RenderVector2D(NC_STACK_ypaworld *yw, UAskeleton::Data *wire, float posX, float posY, float m00, float m01, float m10, float m11, float scaleX, float scaleY, SDL_Color coloooor, wis_color_func color_func, wis_color_func color_func2, bool aspectCorrection, const World::TVisualTint *wireframeTint)
{
    float CW = 1.0, CH = 1.0;

    if (aspectCorrection)
        GFX::Engine.getAspectCorrection(CW, CH, false);

    if ( wire )
    {
        GFX::Engine.raster_func217(ApplyWireframeTint(coloooor, wireframeTint));

        for (size_t i = 0; i < wire->POO.size(); i++)
        {
            float tmpx = wire->POO[i].x * 0.001;
            float tmpz = -wire->POO[i].z * 0.001;

            wire->tformedVertex[i].x = (tmpx * m00 + tmpz * m01) * scaleX * CW + posX;
            wire->tformedVertex[i].y = (tmpx * m10 + tmpz * m11) * scaleY * CH + posY;
        }

        for (size_t i = 0; i < wire->polygons.size(); i++)
        {
            UAskeleton::Polygon *poly = &wire->polygons[i];

            if (poly->num_vertices >= 2)
            {
                Common::FLine v29;
                v29.x1 = wire->tformedVertex[ poly->v[0] ].x;
                v29.y1 = wire->tformedVertex[ poly->v[0] ].y;
                v29.x2 = wire->tformedVertex[ poly->v[1] ].x;
                v29.y2 = wire->tformedVertex[ poly->v[1] ].y;

                if ( color_func )
                {
                    SDL_Color v32 = coloooor;
                    SDL_Color v31 = coloooor;

                    color_func(yw,  v29.x1 - posX,   v29.y1 - posY,   v29.x2 - posX,   v29.y2 - posY, &v32, &v31);

                    GFX::Engine.raster_func217(ApplyWireframeTint(v32, wireframeTint));
                }
                else if ( color_func2 )
                {
                    SDL_Color v34 = coloooor;
                    SDL_Color v33 = coloooor;

                    color_func2(yw, v29.x1, v29.y1, v29.x2, v29.y2, &v34, &v33);


                    GFX::Engine.raster_func217(ApplyWireframeTint(v34, wireframeTint));
                }

                GFX::Engine.raster_func200(v29);
            }
        }
    }
}

void yw_RenderInfoVehicleWire(NC_STACK_ypaworld *yw, sklt_wis *wis, World::TVhclProto *vhcl, float a4, float a5, float a6, int owner)
{
    SDL_Color color_25 = yw->GetColor(25);
    SDL_Color color_34 = yw->GetColor(34);

    UAskeleton::Data *wairufureimu = nullptr;

    wis_color_func func = nullptr;

    if ( wis->field_72 )
        func = wis_color;

    if ( vhcl->wireframe )
        wairufureimu = vhcl->wireframe->GetSkelet();

    if ( wairufureimu )
    {
        float v15 = wis->field_92 * 6.0 * 0.8;

        float a9 = 0.1;

        if ( a6 < 1.4 )
            a9 = a6 * 0.1;

        yw->_hud.cl1_r = color_34.r;
        yw->_hud.cl1_g = color_34.g;
        yw->_hud.cl1_b = color_34.b;
        yw->_hud.cl2_r = color_25.r;
        yw->_hud.cl2_b = color_25.b;
        yw->_hud.cl2_g = color_25.g;

        yw_RenderVector2D(yw, wairufureimu, a4, a5, 1.0, 0.0, 0.0, 1.0, a9, v15, color_34, nullptr, func, true, &World::GetOwnerWireframeTint(owner));
    }
}

void yw_RenderInfoLifebar(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, NC_STACK_ypabact *bact, World::TVhclProto *vhcl, float xpos, float ypos)
{
    int a6a;
    int v10;

    if ( bact )
    {
        a6a = bact->_energy;
        v10 = bact->_energy_max;
    }
    else
    {
        v10 = vhcl->energy;
        a6a = vhcl->energy;
    }

    sub_4E4F80(yw, wis, cur, xpos, ypos, a6a, v10, 2, 6, Locale::Text::HUD(Locale::HUDSTR_EGY), fmt::sprintf("%d", (a6a + 99) / 100));
}

void yw_RenderInfoShieldbar(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, NC_STACK_ypabact *bact, World::TVhclProto *vhcl, float xpos, float ypos)
{
    int v10;

    if ( bact )
        v10 = (int)bact->GetEffectiveShield();
    else
        v10 = vhcl->shield;

    sub_4E4F80(yw, wis, cur, xpos, ypos, v10, 100, 1, 5,
               Locale::Text::HUD(Locale::HUDSTR_AMR), fmt::sprintf("%d%%", v10), 2);
}

static void yw_RenderInfoVehicleName(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur,
                                    const std::string &name, float xpos, float ypos, int frameOffsetY)
{
    int v29 = (yw->_screenSize.x / 2) * xpos;
    int v33 = (yw->_screenSize.y / 2) * ypos;

    float widthCorrection, heightCorrection;
    GFX::Engine.getAspectCorrection(widthCorrection, heightCorrection, false);
    const int v31 = yw->_screenSize.x * wis->field_8A * widthCorrection;

    SDL_Color v21 = yw->GetColor(25);
    SDL_Color a11 = yw->GetColor(34);

    wis_color_func a13;

    if ( wis->field_72 )
        a13 = wis_color;
    else
        a13 = nullptr;

    int wnd_xpos = 0;
    int wnd_xpos2 = 0;
    int wnd_ypos = 0;
    int wnd_ypos2 = 0;

    int wnd_vis = 0;

    if ( robo_map.IsOpen() )
    {
        wnd_xpos = robo_map.x - (yw->_screenSize.x / 2);
        wnd_xpos2 = robo_map.w + wnd_xpos;
        wnd_ypos = robo_map.y - (yw->_screenSize.y / 2);
        wnd_ypos2 = robo_map.h + wnd_ypos;

        wnd_vis = 1;
    }

    int v30 = v29 - (v31 / 2);
    int v34 = v33 - (yw->_fontH / 2);

    if ( !wnd_vis || v29 <= wnd_xpos || v29 >= wnd_xpos2 || v33 <= wnd_ypos || v33 >= wnd_ypos2 )
    {
        FontUA::select_tileset(cur, 15);

        FontUA::set_center_xpos(cur, v30);
        FontUA::set_center_ypos(cur, v34);

        // Owner tint belongs only to the rendered wireframe graphics.
        // Names keep the original high-contrast UI colour so dark tints do not
        // make vehicle or weapon labels unreadable over the 3D world.
        FontUA::set_txtColor(cur, yw->_iniColors[65].r,
                             yw->_iniColors[65].g,
                             yw->_iniColors[65].b);

        sub_451714_with_yoffset(yw->_guiTiles[15].get(), cur, name, v31, 32, 0);
    }

    if ( wis->sklts_intern[2] )
    {
        yw->_hud.cl1_r = a11.r;
        yw->_hud.cl1_g = a11.g;
        yw->_hud.cl1_b = a11.b;
        yw->_hud.cl2_r = v21.r;
        yw->_hud.cl2_b = v21.b;
        yw->_hud.cl2_g = v21.g;

        const float frameY = ypos + (1 + frameOffsetY) * 2.0f / yw->_screenSize.y;

        float a10 = wis->field_92 * 1.2;

        yw_RenderVector2D(yw, wis->sklts_intern[2], xpos, frameY, 1.0, 0.0, 0.0, 1.0, wis->field_8A, a10, a11, nullptr, a13, true);
    }
}

void yw_RenderInfoVehicleName(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur,
                              const std::string &name, float xpos, float ypos)
{
    yw_RenderInfoVehicleName(yw, wis, cur, name, xpos, ypos, 0);
}

void yw_RenderInfoWeaponName(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur,
                             const std::string &name, float xpos, float ypos)
{
    if ( !System::IniConf::UiWeaponName.Get<bool>() || name.empty() )
        return;

    yw_RenderInfoVehicleName(yw, wis, cur, name, xpos, ypos);
}

void yw_RenderInfoWeaponLikeWire(NC_STACK_ypaworld *yw, sklt_wis *wis,
                                        NC_STACK_skeleton *wireframe,
                                        const World::TVisualTint *wireframeTint,
                                        float xpos, float ypos, float scale)
{
    if ( !wireframe )
        return;

    UAskeleton::Data *wairufureimu = wireframe->GetSkelet();
    if ( !wairufureimu )
        return;

    wis_color_func func = wis->field_72 ? wis_color : nullptr;

    SDL_Color v9 = yw->GetColor(20);
    SDL_Color v10 = yw->GetColor(29);

    yw->_hud.cl1_r = v10.r;
    yw->_hud.cl1_g = v10.g;
    yw->_hud.cl1_b = v10.b;
    yw->_hud.cl2_r = v9.r;
    yw->_hud.cl2_b = v9.b;
    yw->_hud.cl2_g = v9.g;

    yw_RenderVector2D(yw, wairufureimu, xpos, ypos,
                      1.0, 0.0, 0.0, 1.0, 0.0415 * scale, 0.05 * scale,
                      v10, nullptr, func, true, wireframeTint);
}

void yw_RenderInfoWeaponWire(NC_STACK_ypaworld *yw, sklt_wis *wis, World::TWeapProto *wpn, float xpos, float ypos, int owner)
{
    if ( wpn )
        yw_RenderInfoWeaponLikeWire(yw, wis, wpn->wireframe, &World::GetOwnerWireframeTint(owner),
                                    xpos, ypos);
}

void yw_RenderInfoReloadbar(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, NC_STACK_ypabact *bact, World::TWeapProto *wpn, float xpos, float ypos)
{
    if ( wpn )
    {
        int v12;

        if ( bact )
        {

            bool laserLike = wpn->IsLaser();
            int v10 = laserLike ? wpn->laser_energy_tick_time_user : wpn->ShotTime(true);
            if ( v10 <= 0 )
                v10 = laserLike ? 150 : 1000;

            bool usingSalveDelay = false;
            if ( !laserLike && wpn->salve_shots )
            {
                if ( bact->_salve_counter >= wpn->salve_shots )
                {
                    v10 = bact->UpgradedInterval(wpn->SalveDelay(true));
                    usingSalveDelay = true;
                }
            }

            // The HUD must use the same effective cooldown as LaunchMissile().
            // salve_delay and laser tick timing intentionally keep their own
            // existing semantics.
            if ( !laserLike && !usingSalveDelay )
            {
                v10 = bact->GetProgressiveWeaponShotTime(*wpn, v10);
                v10 = bact->GetEffectiveShotTime(v10, false);
            }

            v12 = 100 * (bact->_clock - bact->_weapon_time) / std::max(1, v10);

            if ( v12 >= 100 )
                v12 = 100;
        }
        else
            v12 = 100;

        std::string txt2;

        if ( v12 == 100 )
            txt2 = Locale::Text::HUD(Locale::HUDSTR_OK);
        else
            txt2 = fmt::sprintf("%d%%", v12);

        sub_4E4F80(yw, wis, cur, xpos, ypos, v12, 100, 1, 3, Locale::Text::HUD(Locale::HUDSTR_RLD), txt2);
    }
}

bool yw_HasInfoMagazineBar(const World::TWeapProto *wpn)
{
    return wpn && !wpn->IsKamikaze() && wpn->salve_shots > 0 &&
           !wpn->IsLaser() && !wpn->IsArtilleryShell();
}

void yw_RenderInfoMagazineBar(NC_STACK_ypaworld *yw, sklt_wis *wis,
                                     CmdStream *cur, NC_STACK_ypabact *bact,
                                     World::TWeapProto *wpn,
                                     float xpos, float ypos)
{
    // salve_shots belongs to the normal projectile firing path. Special
    // continuous/barrage payloads bypass that vanilla salve counter.
    if ( !yw_HasInfoMagazineBar(wpn) )
        return;

    int magazine = 100;

    if ( bact )
    {
        const int salveShots = std::max(1, wpn->salve_shots);

        if ( bact->_salve_counter >= salveShots )
        {
            // A completed salve is empty. salve_delay is the native refill
            // cooldown, so visualize that same timer filling the magazine
            // back to 100%. A zero delay means an instantaneous refill.
            if ( wpn->salve_delay > 0 )
            {
                const int elapsed = std::max(0, bact->_clock - bact->_weapon_time);
                magazine = 100 * elapsed / std::max(1, bact->UpgradedInterval(wpn->SalveDelay(true)));
                magazine = std::max(0, std::min(100, magazine));
            }
            else
            {
                magazine = 100;
            }
        }
        else
        {
            const int remaining = std::max(0, salveShots - bact->_salve_counter);
            magazine = 100 * remaining / salveShots;
            magazine = std::max(0, std::min(100, magazine));
        }
    }

    const std::string text = magazine == 100
        ? Locale::Text::HUD(Locale::HUDSTR_OK)
        : fmt::sprintf("%d%%", magazine);

    // Reuse the classic MAPMISC segmented Weapon bar renderer unchanged.
    // Tile 3 is the existing white segment; tile 5 is the existing grey
    // background segment. No new HUD style or drawing primitive is needed.
    sub_4E4F80(yw, wis, cur, xpos, ypos, magazine, 100, 3, 5,
               Locale::Text::OpenUA(Locale::OUA_HUD_MAG), text);
}

std::string yw_FormatInfoDamageRate(int effectiveEnergy)
{
    const double value = effectiveEnergy / 100.0;
    const double rounded = std::round(value);
    if ( std::fabs(value - rounded) < 0.005 )
        return fmt::sprintf("%d/s", (int)rounded);

    std::string text = fmt::sprintf("%.2f", value);
    while ( !text.empty() && text.back() == '0' )
        text.pop_back();
    if ( !text.empty() && text.back() == '.' )
        text.pop_back();
    return text + "/s";
}

std::string yw_BuildInfoWeaponDamageText(NC_STACK_ypabact *bact,
                                                    World::TVhclProto *vhcl,
                                                    World::TWeapProto *weap,
                                                    int effectiveEnergy,
                                                    const std::vector<World::TWeapProto> *weapons)
{
    if ( !weap )
        return std::string();

    std::string txt2;

    if ( weap->GetDisplayEnergyPerSecond(weapons) > 0.0f )
    {
        txt2 = yw_FormatInfoDamageRate(effectiveEnergy);
        if ( weap->IsLaser() && weap->laser_energy_increment_rate > 0.0f )
            txt2 += " +";

        int minWeaponCount = 1, maxWeaponCount = 1;
        if ( bact ) bact->GetCurrentWeaponProjectileCountRange(&minWeaponCount, &maxWeaponCount);
        else if ( vhcl ) vhcl->GetWeaponProjectileCountRange(0, minWeaponCount, maxWeaponCount);
        int minDisplayCount = minWeaponCount, maxDisplayCount = maxWeaponCount;
        weap->GetCombinedProjectileCountRange(
            minWeaponCount, maxWeaponCount, minDisplayCount, maxDisplayCount);
        if ( maxDisplayCount > 1 )
            txt2 += minDisplayCount == maxDisplayCount
                ? fmt::sprintf(" x%d", maxDisplayCount)
                : fmt::sprintf(" x%d-%d", minDisplayCount, maxDisplayCount);
    }
    else if ( weap->IsLaser() )
    {
        txt2 = fmt::sprintf("%d", effectiveEnergy / 100);

        if ( weap->laser_energy_increment_rate > 0.0f )
            txt2 += " +";

        int lo = 1, hi = 1;
        if ( bact ) bact->GetCurrentWeaponProjectileCountRange(&lo, &hi);
        else if ( vhcl ) vhcl->GetWeaponProjectileCountRange(0, lo, hi);
        if ( hi > 1 )
            txt2 += lo == hi ? fmt::sprintf(" x%d", hi) : fmt::sprintf(" x%d~%d", lo, hi);
    }
    else
    {
        txt2 = fmt::sprintf("%d", effectiveEnergy / 100);

        int minWeaponCount = 1;
        int maxWeaponCount = 1;
        if ( bact )
        {
            bact->GetCurrentWeaponProjectileCountRange(
                &minWeaponCount, &maxWeaponCount);
        }
        else if ( vhcl )
        {
            vhcl->GetWeaponProjectileCountRange(
                0, minWeaponCount, maxWeaponCount);
        }

        int minDisplayCount = minWeaponCount;
        int maxDisplayCount = maxWeaponCount;
        weap->GetCombinedProjectileCountRange(
            minWeaponCount, maxWeaponCount,
            minDisplayCount, maxDisplayCount);

        if ( maxDisplayCount > 1 )
        {
            if ( minDisplayCount == maxDisplayCount )
                txt2 += fmt::sprintf("x%d", maxDisplayCount);
            else
                txt2 += fmt::sprintf("x%d-%d", minDisplayCount,
                                     maxDisplayCount);
        }
    }

    return txt2;
}

int yw_GetInfoHudTextWidth(NC_STACK_ypaworld *yw,
                                  const std::string &text)
{
    if ( !yw || text.empty() )
        return 0;

    const int screenWidth = GFX::Engine.MeasureScreenTextWidth(text);
    if ( screenWidth > 0 )
        return screenWidth;

    return yw->_guiTiles[15].get() ? yw->_guiTiles[15]->GetWidth(text) : 0;
}

int yw_GetInfoWeaponEffectIcons(NC_STACK_ypaworld *yw,
                                       World::TVhclProto *vhcl,
                                       World::TWeapProto *weap,
                                       int iconSize,
                                       std::vector<NC_STACK_bitmap *> *bitmaps)
{
    if ( bitmaps )
        bitmaps->clear();

    if ( !yw || !weap )
        return 0;

    std::vector<std::string> paths;
    auto addIcon = [&](const std::string &value)
    {
        const std::string path = StrTrim(value);
        if ( path.empty() )
            return;
        for (const auto &existing : paths)
            if ( !StriCmp(existing, path) )
                return;
        paths.push_back(path);
    };

    // Weapon capability icons share the same DMG-row renderer as Debuff icons.
    // Keep the Debuff last so it remains closest to the damage value when both
    // are configured.
    if ( weap->armor_penetration_targets > 0 )
        addIcon(weap->armor_penetration_icon);

    auto addDebuffs = [&](const World::TWeapProto &weapon)
    {
        for (const auto *debuff : { &weapon.debuff, &weapon.delay_time_debuff, &weapon.blast_debuff })
            if ( debuff->valid )
                addIcon(debuff->icon);
    };
    const World::TWeapProto *current = weap;
    std::vector<const World::TWeapProto *> visited;
    int generation = 0;
    while ( current && std::find(visited.begin(), visited.end(), current) == visited.end() )
    {
        visited.push_back(current);
        addDebuffs(*current);
        const auto &cluster = current->cluster;
        if ( !cluster.IsActive() ||
             (generation > 0 && (cluster.generations <= 0 || generation + 1 > cluster.generations)) ||
             static_cast<size_t>(cluster.weapon_id) >= yw->_weaponProtos.size() )
            break;
        const auto *child = &yw->_weaponProtos[cluster.weapon_id];
        if ( !(child->_weaponFlags & 1) )
            break;
        current = child;
        ++generation;
        if ( cluster.generations <= 0 )
        {
            addDebuffs(*current);
            break;
        }
    }

    int iconCount = 0;
    for (const auto &path : paths)
    {
        NC_STACK_bitmap *bitmap = StatusIconLoad(path, iconSize, iconSize);
        if ( !bitmap || !bitmap->GetBitmap() )
            continue;

        if ( bitmaps )
            bitmaps->push_back(bitmap);
        ++iconCount;
    }

    return iconCount;
}

int yw_GetInfoWeaponIconSize(NC_STACK_ypaworld *yw)
{
    if ( !yw )
        return 14;

    return std::max(12, std::min(20, yw->_fontH));
}

namespace
{
constexpr int iconSpacing = 2;
constexpr int iconTextGap = 4;
constexpr int minWireAreaPixels = 8;

int InfoWeaponIconBlockWidth(int iconSize, int iconCount)
{
    return iconCount > 0 ? iconCount * iconSize + (iconCount - 1) * iconSpacing : 0;
}

int InfoDamageTextBudget(NC_STACK_ypaworld *yw, sklt_wis *wis, int iconBlockWidth)
{
    const int wireAreaWidth = yw->_guiTiles[51]->map[7].w * wis->field_9E;
    const int iconReserve = iconBlockWidth > 0 ? iconBlockWidth + iconTextGap : 0;
    return std::max(1, wireAreaWidth + wis->field_9A - minWireAreaPixels - iconReserve);
}
}

static float InfoDamageWireX(NC_STACK_ypaworld *yw, sklt_wis *wis, float vanillaX,
                            int rightContentWidth)
{
    if ( !yw || !wis || !yw->_guiTiles[51] || yw->_screenSize.x <= 0 )
        return vanillaX;

    const int labelBarGap = std::max(2, yw->_guiTiles[51]->map[1].w / 2);
    const int wireAreaWidth = yw->_guiTiles[51]->map[7].w * wis->field_9E;

    // sub_4E4F80() keeps DMG and the right-aligned damage text on fixed authored
    // edges. Derive the wireframe position from those same edges instead of
    // nudging the vanilla centre by an estimated text overflow. This keeps the
    // wireframe geometrically centred in the space that is actually free.
    const int rowCenter = (yw->_screenSize.x / 2) * vanillaX;
    const int rowWidth = wis->field_96 + labelBarGap + wireAreaWidth +
                         wis->field_9A;
    const int rowLeft = rowCenter - rowWidth / 2;
    const int wireLeft = rowLeft + wis->field_96 + labelBarGap;
    const int authoredWireRight = wireLeft + wireAreaWidth;
    const int rowRight = rowLeft + rowWidth;

    // Long damage strings and the optional Debuff icon grow left from the fixed
    // right edge. They are allowed to reduce the free wireframe area, but never
    // move its right boundary outside the original authored Weapon slot.
    const int contentLeft = rowRight - rightContentWidth;
    const int wireRight = std::min(authoredWireRight, contentLeft);

    const int safeWireRight = std::max(wireLeft + minWireAreaPixels, wireRight);
    const int wireCenter = wireLeft + (safeWireRight - wireLeft) / 2;

    return 2.0f * static_cast<float>(wireCenter) /
           static_cast<float>(yw->_screenSize.x);
}

static void RenderInfoWeaponEffectIcons(NC_STACK_ypaworld *yw, sklt_wis *wis,
                                        const std::vector<NC_STACK_bitmap *> &bitmaps,
                                        int iconSize, int rightContentWidth,
                                        float xpos, float ypos)
{
    if ( bitmaps.empty() )
        return;

    const int labelBarGap = std::max(2, yw->_guiTiles[51]->map[1].w / 2);
    const int wireAreaWidth = yw->_guiTiles[51]->map[7].w * wis->field_9E;

    int rightEdge = (yw->_screenSize.x / 2) * xpos;
    rightEdge -= (wis->field_9A + wis->field_96 + labelBarGap +
                  wireAreaWidth) / 2;
    rightEdge += wis->field_96 + labelBarGap + wireAreaWidth +
                 wis->field_9A;

    const int iconLeft = rightEdge - rightContentWidth;
    const int centerY = (yw->_screenSize.y / 2) * ypos;
    const int screenLeft = iconLeft + yw->_screenSize.x / 2;
    const int screenTop = centerY + yw->_screenSize.y / 2 - iconSize / 2;

    for (size_t i = 0; i < bitmaps.size(); ++i)
    {
        StatusIconRenderBitmap(yw, bitmaps[i],
                               screenLeft + static_cast<int>(i) * (iconSize + iconSpacing),
                               screenTop, iconSize, 255);
    }
}

void yw_RenderInfoMgunReloadbar(NC_STACK_ypaworld *yw, sklt_wis *wis,
                                       CmdStream *cur, NC_STACK_ypabact *bact,
                                       World::TVhclProto *vhcl,
                                       float xpos, float ypos)
{
    if ( !vhcl || vhcl->mgun_shot_time <= 0 )
        return;

    int reload = 100;
    if ( bact )
    {
        const int shotTime = bact->GetMinigunShotTime(1);
        if ( shotTime <= 0 )
            return;

        reload = 100 * (bact->_clock - bact->_mgun_time) / shotTime;
        reload = std::max(0, std::min(100, reload));
    }

    const std::string text = reload == 100
        ? Locale::Text::HUD(Locale::HUDSTR_OK)
        : fmt::sprintf("%d%%", reload);

    sub_4E4F80(yw, wis, cur, xpos, ypos, reload, 100, 1, 3,
               Locale::Text::HUD(Locale::HUDSTR_RLD), text);
}

std::string yw_BuildInfoMgunDamageText(int effectivePower)
{
    return fmt::sprintf("%d", effectivePower / 100);
}

void yw_RenderHUDInfo(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, float xpos, float ypos, NC_STACK_ypabact *bact, int vhclid, int flag)
{
    int v23 = 1;
    int v11 = 1;
    int v22 = 1;
    int v25 = 1;

    if ( flag & 1 )
        v23 = ((yw->_timeStamp / 200) & 1) != 0;

    if ( flag & 2 )
        v11 = ((yw->_timeStamp / 200) & 1) != 0;

    if ( flag & 4 )
        v22 = ((yw->_timeStamp / 200) & 1) != 0;

    if ( flag & 8 )
        v25 = ((yw->_timeStamp / 200) & 1) != 0;

    float a6a;

    if ( flag & 0x10 )
    {
        a6a = (yw->_timeStamp - wis->field_76 - 200) / 180.0;

        if ( a6a <= 0.0 )
            return;
    }
    else
    {
        a6a = 1.0;
    }

    if ( vhclid == -1 && bact )
        vhclid = ResolveUnitDisplayVehicleProtoId(yw, bact);

    if ( vhclid < 0 || (size_t)vhclid >= yw->_vhclProtos.size() )
        return;

    World::TVhclProto *vhcl = &yw->_vhclProtos[vhclid];


    World::TWeapProto *weap;
    int weaponId = vhcl->weapon;

    if ( bact )
        weaponId = bact->GetHUDWeaponId();

    if ( weaponId == -1 )
        weap = nullptr;
    else
        weap = &yw->_weaponProtos.at(weaponId);

    // Match the unit wireframe headroom to the optional MAG row. Without
    // that row the position remains the vanilla ypos anchor.
    const bool hasWeaponMagazine = yw_HasInfoMagazineBar(weap);

    if ( v25 )
        yw_RenderInfoVehicleWire(yw, wis, vhcl, xpos,
                                 ypos + (hasWeaponMagazine ? wis->field_92 : 0.0f), a6a, bact ? bact->_owner : (yw->_userRobo ? yw->_userRobo->_owner : 0));

    if ( v11 )
        yw_RenderInfoLifebar(yw, wis, cur, bact, vhcl, xpos,   wis->field_92 * 7.0 + ypos  );

    if ( v22 )
        yw_RenderInfoShieldbar(yw, wis, cur, bact, vhcl, xpos,   wis->field_92 * 9.0 + ypos  );

    if ( v25 )
    {
        float v15 = wis->field_92 * 12.0 + ypos;
        World::TVhclProto *nameVhcl = vhcl;
        if ( bact && bact->_vehicleID >= 0 && (size_t)bact->_vehicleID < yw->_vhclProtos.size() )
            nameVhcl = &yw->_vhclProtos[bact->_vehicleID];

        yw_RenderInfoVehicleName(yw, wis, cur,
                                 yw->ResolveGameplayVehicleName(bact, *nameVhcl),
                                 xpos, v15);
    }

    const bool showMgunWeaponInfo = yw_IsMgunWeaponInfoAvailable(bact, vhcl);
    int gunType = -1;
    if ( auto *gun = dynamic_cast<NC_STACK_ypagun *>(bact) )
        gunType = gun->getGUN_fireType();
    else if ( !bact && vhcl->model_id == BACT_TYPES_GUN )
        gunType = vhcl->initParams.Get<int32_t>(NC_STACK_ypagun::GUN_ATT_FIRETYPE, -1);
    // Legacy radar dishes use dummy guns with a range above the default sight radius.
    const bool isRadar = gunType == NC_STACK_ypagun::GUN_TYPE_RADAR ||
        (gunType == NC_STACK_ypagun::GUN_TYPE_DUMMY && vhcl->radar > 1);
    const bool isGenerator = gunType == NC_STACK_ypagun::GUN_TYPE_POWER ||
        (gunType == -1 && !showMgunWeaponInfo && !weap && bact && yw->IsValidMobilePowerGenerator(bact));

    if ( v23 && (isRadar || isGenerator) )
    {
        int value;
        if ( isRadar )
            value = bact ? bact->_radar : std::max(0, static_cast<int>(vhcl->radar));
        else
        {
            // Same power and upgrade as healing, before distance falloff.
            value = Workshop::PowerValue(vhcl->power, bact ? bact->_upgradeSupportLevel : 0);
        }

        yw_RenderInfoVehicleName(yw, wis, cur, fmt::sprintf("%s %d", isRadar ? "RDS" : "PWR", value),
                                 xpos, ypos - wis->field_92 * 7.0f, -2);
    }
    else if ( v23 && showMgunWeaponInfo )
    {
        yw_RenderInfoWeaponName(yw, wis, cur, vhcl->mgun_name, xpos,
                                ypos - wis->field_92 * 12.0);

        const int mgunBasePower = (int)(bact
            ? bact->GetMinigunEnergy()
            : (vhcl->mgun_energy_set ? vhcl->mgun_energy : vhcl->gun_power));
        const int mgunEffectivePower = bact
            ? bact->GetEffectiveOutgoingEnergy(mgunBasePower)
            : mgunBasePower;
        const std::string mgunDamageText = yw_BuildInfoMgunDamageText(mgunEffectivePower);
        const int textBudget = InfoDamageTextBudget(yw, wis, 0);
        const int textWidth = std::min(yw_GetInfoHudTextWidth(yw, mgunDamageText), textBudget);
        const float mgunWireX = InfoDamageWireX(yw, wis, xpos, textWidth);
        const float damageY = ypos - wis->field_92 * 9.0;

        yw_RenderInfoWeaponLikeWire(yw, wis, vhcl->mgun_wireframe,
                                    &World::GetOwnerWireframeTint(bact ? bact->_owner : 0), mgunWireX,
                                    damageY);
        yw_RenderInfoMgunReloadbar(yw, wis, cur, bact, vhcl, xpos,
                                   ypos - wis->field_92 * 7.0);
        sub_4E4F80(yw, wis, cur, xpos, damageY, mgunEffectivePower, 100, 7, 7,
                   Locale::Text::HUD(Locale::HUDSTR_EGY), mgunDamageText, 1 | 2, textBudget);
    }
    else if ( weap && v23 )
    {
        yw_RenderInfoWeaponName(yw, wis, cur,
                                yw->ResolveGameplayWeaponName(*weap), xpos,
                                ypos - wis->field_92 * 12.0);

        const float weaponRate = weap->GetDisplayEnergyPerSecond(&yw->_weaponProtos);
        const int weaponBaseEnergy = weaponRate > 0.0f
            ? (int)std::lround(weaponRate)
            : weap->GetDisplayEnergy(&yw->_weaponProtos);
        const int weaponEffectiveEnergy = bact
            ? bact->GetEffectiveOutgoingEnergy(weaponBaseEnergy)
            : weaponBaseEnergy;
        const std::string weaponDamageText = yw_BuildInfoWeaponDamageText(
            bact, vhcl, weap, weaponEffectiveEnergy, &yw->_weaponProtos);
        const int iconSize = yw_GetInfoWeaponIconSize(yw);
        std::vector<NC_STACK_bitmap *> icons;
        const int iconCount = yw_GetInfoWeaponEffectIcons(yw, vhcl, weap, iconSize, &icons);
        const int iconWidth = InfoWeaponIconBlockWidth(iconSize, iconCount);
        const int textBudget = InfoDamageTextBudget(yw, wis, iconWidth);
        const int textWidth = std::min(yw_GetInfoHudTextWidth(yw, weaponDamageText), textBudget);
        const int rightContentWidth = textWidth + iconWidth +
                                      (iconCount > 0 && !weaponDamageText.empty() ? iconTextGap : 0);
        const float weaponWireX = InfoDamageWireX(yw, wis, xpos, rightContentWidth);

        yw_RenderInfoWeaponWire(yw, wis, weap, weaponWireX,
                                ypos - wis->field_92 * 9.0, bact ? bact->_owner : (yw->_userRobo ? yw->_userRobo->_owner : 0));

        // A Kamikaze payload is not a normally fireable/cooldown weapon, so
        // keep its name/wireframe/DMG visible without inventing a fake RLD.
        if ( !weap->IsKamikaze() )
        {
            yw_RenderInfoReloadbar(yw, wis, cur, bact, weap, xpos,
                                   ypos - wis->field_92 * 7.0);
            yw_RenderInfoMagazineBar(yw, wis, cur, bact, weap, xpos,
                                     ypos - wis->field_92 * 5.0);
        }

        const float weaponDamageY = ypos - wis->field_92 * 9.0;
        // Show the actual current per-instance damage directly in DMG. Kill
        // marks stay runtime-only and never mutate shared weapon prototypes,
        // but the player readout now reflects the same effective value used by
        // the final damage choke point.
        sub_4E4F80(yw, wis, cur, xpos, weaponDamageY, weaponEffectiveEnergy, 100, 7, 7,
                   Locale::Text::HUD(Locale::HUDSTR_EGY), weaponDamageText, 1 | 2, textBudget);
        RenderInfoWeaponEffectIcons(yw, wis, icons, iconSize, rightContentWidth, xpos, weaponDamageY);
    }
}
