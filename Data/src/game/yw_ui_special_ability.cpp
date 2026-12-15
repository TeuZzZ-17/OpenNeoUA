// Special Abilities HUD: bottom bar button between Genesis and Map, a
// Genesis-style list (shares gui_lstvw with Genesis so only one is open in the
// exact same position), world and map targeting with the round area preview.
// Hidden while the feature is off, in network games or when the level gives
// the player no ability.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "common/includes.h"
#include "game/yw_internal.h"
#include "game/yw.h"
#include "game/yparobo.h"
#include "gui/font.h"
#include "system/inivals.h"
#include "game/yw_game_ui_internal.h"

namespace
{
constexpr int ABILITY_MODE = 0x40;
constexpr int ABILITY_BUTTON = 11;
constexpr int RING_SEGMENTS = 48;

// Ability ids in list order, rebuilt with the list every frame it is open.
std::vector<int32_t> g_listIds;

int PlayerOwner(NC_STACK_ypaworld *yw)
{
    return yw->_userRobo ? yw->_userRobo->_owner : 0;
}

std::string RowLabel(NC_STACK_ypaworld *yw, const World::TSpecialAbilityProfile &ability)
{
    std::string name = ability.name.empty() ? fmt::sprintf("#%d", ability.id) : ability.name;
    std::replace(name.begin(), name.end(), '_', ' ');

    const int32_t cooldown = yw->GetSpecialAbilityCooldown(PlayerOwner(yw), ability.id);
    if ( cooldown > 0 )
    {
        const int sec = (cooldown + 1023) / 1024;
        name += fmt::sprintf(" %02d:%02d", sec / 60, sec % 60);
    }
    return name;
}

bool CanAfford(NC_STACK_ypaworld *yw, const World::TSpecialAbilityProfile &ability)
{
    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo);
    return robo && (yw->IsDebugHostStationCheatEnabled() ||
                    robo->_roboEnergyLife >= yw->GetSpecialAbilityEnergyCost(ability));
}

void DisarmAbility(NC_STACK_ypaworld *yw)
{
    yw->_specialAbilityArmed = 0;
    yw->_specialAbilityTargetState = -1;
}

NC_STACK_bitmap *LoadAbilityIcon(const std::string &path, int width, int height)
{
    if ( path.empty() || !StatusIconResourceExists(path) )
        return nullptr;
    NC_STACK_bitmap *bitmap = StatusIconLoad(path, width, height);
    return bitmap && bitmap->GetBitmap() ? bitmap : nullptr;
}
}

bool yw_SpecialAbilityButtonAvailable(NC_STACK_ypaworld *yw)
{
    if ( !yw || !yw->_userRobo || !yw->_userUnit || yw->IsSpectatorControlled() ||
         yw->_userRobo->_status == BACT_STATUS_DEAD )
        return false;
    if ( yw->_userUnit != yw->_userRobo && !yw->_playerInHSGun )
        return false;
    return !yw->GetSpecialAbilitiesFor(PlayerOwner(yw)).empty();
}

void yw_ToggleSpecialAbilityMode(NC_STACK_ypaworld *yw)
{
    if ( bzda.field_1D0 == ABILITY_MODE )
    {
        bzda.field_1D0 = bzda.field_1CC & 1;
        yw->GuiWinClose(&gui_lstvw);
        DisarmAbility(yw);
        return;
    }

    if ( !(bzda.field_1CC & ABILITY_MODE) )
        return;

    bzda.field_1D0 = ABILITY_MODE;
    gui_lstvw.firstShownEntries = 0;
    yw->GuiWinOpen(&gui_lstvw);
    gui_lstvw.listFlags |= (GuiList::GLIST_FLAG_IN_SELECT | GuiList::GLIST_FLAG_NO_SCROLL);

    if ( !yw->FindSpecialAbility(yw->_specialAbilityArmed) )
    {
        const auto list = yw->GetSpecialAbilitiesFor(PlayerOwner(yw));
        yw->_specialAbilityArmed = list.empty() ? 0 : list.front()->id;
    }
}

void yw_SelectSpecialAbilityListEntry(NC_STACK_ypaworld *yw, int entry)
{
    if ( bzda.field_1D0 == ABILITY_MODE && entry >= 0 && entry < (int)g_listIds.size() )
        yw->_specialAbilityArmed = g_listIds[entry];
}

// Called with the bottom bar layout every frame: places the button in the gap
// between Genesis and Map and refreshes the shared list rows while active.
void yw_UpdateSpecialAbilityToolbar(NC_STACK_ypaworld *yw)
{
    if ( (int)bzda.buttons.size() <= ABILITY_BUTTON )
        return;

    const int gapLeft = bzda.field_904 + yw->_iconOrderW;
    const int gapWidth = bzda.field_908 - gapLeft;
    if ( !(bzda.field_1CC & ABILITY_MODE) || gapWidth < yw->_iconOrderW )
    {
        bzda.buttons[ABILITY_BUTTON] = ButtonBox();
        if ( bzda.field_1D0 == ABILITY_MODE )
            bzda.field_1D0 = bzda.field_1CC & 1;
    }
    else
        bzda.buttons[ABILITY_BUTTON] = ButtonBox(gapLeft + (gapWidth - yw->_iconOrderW) / 2, bzda.field_918,
                                                 yw->_iconOrderW, yw->_iconOrderH);

    if ( bzda.field_1D0 != ABILITY_MODE )
    {
        if ( yw->_specialAbilityArmed )
            DisarmAbility(yw);
        return;
    }

    if ( gui_lstvw.IsClosed() )
        return;

    const auto list = yw->GetSpecialAbilitiesFor(PlayerOwner(yw));
    if ( list.empty() )
    {
        bzda.field_1D0 = bzda.field_1CC & 1;
        yw->GuiWinClose(&gui_lstvw);
        DisarmAbility(yw);
        return;
    }

    g_listIds.clear();
    int selected = -1;
    for (const World::TSpecialAbilityProfile *ability : list)
    {
        if ( ability->id == yw->_specialAbilityArmed )
            selected = (int)g_listIds.size();
        g_listIds.push_back(ability->id);
    }
    if ( selected < 0 && !g_listIds.empty() )
    {
        selected = 0;
        yw->_specialAbilityArmed = g_listIds[0];
    }

    gui_lstvw.itemBlock.clear();
    Input::Engine.RemClickBox(&gui_lstvw);
    Input::Engine.AddClickBoxFront(&gui_lstvw);

    gui_lstvw.numEntries = (int)g_listIds.size();
    gui_lstvw.selectedEntry = selected;
    gui_lstvw.shownEntries = std::min((int)gui_lstvw.maxShownEntries, (int)gui_lstvw.numEntries);
    if ( gui_lstvw.firstShownEntries + gui_lstvw.shownEntries > gui_lstvw.numEntries )
        gui_lstvw.firstShownEntries = std::max(0, gui_lstvw.numEntries - gui_lstvw.shownEntries);

    gui_lstvw.SetRect(yw, -2, -2);
    const int desiredX = bzda.field_904 + bzda.x;
    gui_lstvw.x = std::max(0, std::min(desiredX, std::max(0, yw->_screenSize.x - gui_lstvw.w)));
    gui_lstvw.y = bzda.field_918 + bzda.y - gui_lstvw.h;

    gui_lstvw.ItemsPreLayout(yw, &gui_lstvw.itemBlock, 0, "uvw");
    for (int i = 0; i < gui_lstvw.shownEntries; i++)
    {
        const int index = i + gui_lstvw.firstShownEntries;
        const World::TSpecialAbilityProfile &ability = *list[index];
        const bool ready = yw->GetSpecialAbilityCooldown(PlayerOwner(yw), ability.id) <= 0 &&
                           CanAfford(yw, ability);
        buy_list_update_sub(yw, index == selected, &gui_lstvw, &gui_lstvw.itemBlock, 0,
                            RowLabel(yw, ability), ability.energy_cost, -1, !ready);
    }
    gui_lstvw.ItemsPostLayout(yw, &gui_lstvw.itemBlock, 0, "xyz");
    FontUA::set_end(&gui_lstvw.itemBlock);
}

bool yw_CancelSpecialAbilityOnRmb(NC_STACK_ypaworld *yw, TInputState *arg)
{
    if ( bzda.field_1D0 != ABILITY_MODE || !(arg->ClickInf.flag & TClickBoxInf::FLAG_RM_DOWN) )
        return false;

    // RMB over the bar or the list stays a GUI click.
    if ( arg->ClickInf.selected_btn == &bzda || arg->ClickInf.selected_btn == &gui_lstvw )
        return false;

    bzda.field_1D0 = bzda.field_1CC & 1;
    yw->GuiWinClose(&gui_lstvw);
    DisarmAbility(yw);
    arg->ClickInf.flag &= ~TClickBoxInf::FLAG_RM_DOWN;
    return true;
}

void yw_RenderSpecialAbilityToolbarButton(NC_STACK_ypaworld *yw)
{
    if ( !yw || !yw->SpecialAbilitiesActive() || !bzda.IsOpen() ||
         (int)bzda.buttons.size() <= ABILITY_BUTTON || yw->IsSpectatorControlled() )
        return;

    const int gapLeft = bzda.field_904 + yw->_iconOrderW;
    const int gapWidth = bzda.field_908 - gapLeft;
    if ( gapWidth < yw->_iconOrderW || yw->GetSpecialAbilitiesFor(PlayerOwner(yw)).empty() )
        return;

    const ButtonBox &box = bzda.buttons[ABILITY_BUTTON];
    const bool enabled = (bool)box && (bzda.field_1CC & ABILITY_MODE) != 0;
    const int drawX = enabled ? (bzda.x + box.x) : (bzda.x + gapLeft + (gapWidth - yw->_iconOrderW) / 2);
    const int drawY = enabled ? (bzda.y + box.y) : (bzda.y + bzda.field_918);
    const int drawW = enabled ? box.w : yw->_iconOrderW;
    const int drawH = enabled ? box.h : yw->_iconOrderH;
    const uint8_t opacity = enabled ? 255 : 120;

    const int owner = PlayerOwner(yw);
    const bool active = enabled && bzda.field_1D0 == ABILITY_MODE;

    yw_SetFullScreenUiClip(yw);

    // Owner-authored override first (Graphics/Abilities/owner_<n>/button[_active]),
    // then the shared native-style button recolored with the faction's exact UI accent.
    YwLoadedUiBitmap ownerIcon = yw_LoadFactionToolbarIcon(owner, "Graphics/Abilities", "button",
                                                           active, std::min(drawW, drawH));
    if ( ownerIcon.bitmap && ownerIcon.bitmap->GetBitmap() )
    {
        ResBitmap *pbitm = ownerIcon.bitmap->GetBitmap();
        GFX::Engine.BlitPixelRect(pbitm,
                                  Common::Rect(0, 0, pbitm->width, pbitm->height),
                                  Common::Rect(drawX, drawY, drawX + drawW, drawY + drawH),
                                  opacity);
        return;
    }

    NC_STACK_bitmap *shared = active ? LoadAbilityIcon("Graphics/Abilities/button_active.svg", drawW, drawH) : nullptr;
    if ( !shared )
        shared = LoadAbilityIcon("Graphics/Abilities/button.svg", drawW, drawH);
    if ( !shared || !shared->GetBitmap() )
        return;

    ResBitmap *pbitm = shared->GetBitmap();
    SDL_Color accentColor;
    const SDL_Color *uiAccent = yw_GetFactionUiAccent(yw, &accentColor);
    if ( uiAccent && pbitm->swTex )
    {
        SDL_Surface *themed = GFX::Engine.GetUiAccentSurface(pbitm->swTex, *uiAccent, 21);
        if ( themed )
        {
            SDL_SetSurfaceBlendMode(themed, SDL_BLENDMODE_BLEND);
            ResBitmap tmp = *pbitm;
            tmp.swTex = themed;
            GFX::Engine.BlitPixelRect(&tmp,
                                      Common::Rect(0, 0, tmp.width, tmp.height),
                                      Common::Rect(drawX, drawY, drawX + drawW, drawY + drawH),
                                      opacity);
            return;
        }
    }

    GFX::Engine.BlitPixelRect(pbitm,
                              Common::Rect(0, 0, pbitm->width, pbitm->height),
                              Common::Rect(drawX, drawY, drawX + drawW, drawY + drawH),
                              opacity);
}

void yw_RenderSpecialAbilityListIcons(NC_STACK_ypaworld *yw)
{
    if ( !yw || !yw->SpecialAbilitiesActive() || !bzda.IsOpen() ||
         bzda.field_1D0 != ABILITY_MODE || gui_lstvw.IsClosed() )
        return;

    yw_SetFullScreenUiClip(yw);

    const int size = std::max(4, std::min((int)squadron_manager.field_2CC, (int)gui_lstvw.entryHeight));
    int top = gui_lstvw.y + gui_lstvw.upperVborder;
    if ( gui_lstvw.listFlags & GuiList::GLIST_FLAG_WITH_TITLEBAR )
        top += yw->_fontH;
    const int left = gui_lstvw.x + yw->_guiTiles[0]->map[123].w +
                     (squadron_manager.field_2CC - size) / 2;

    for (int i = 0; i < gui_lstvw.shownEntries; i++)
    {
        const int index = i + gui_lstvw.firstShownEntries;
        if ( index < 0 || index >= (int)g_listIds.size() )
            break;

        const World::TSpecialAbilityProfile *ability = yw->FindSpecialAbility(g_listIds[index]);
        if ( !ability )
            continue;

        NC_STACK_bitmap *bitmap = LoadAbilityIcon(ability->icon, size, size);
        if ( !bitmap )
            continue;

        const bool ready = yw->GetSpecialAbilityCooldown(PlayerOwner(yw), ability->id) <= 0 &&
                           CanAfford(yw, *ability);
        StatusIconRenderBitmap(yw, bitmap, left, top + i * gui_lstvw.entryHeight +
                               (gui_lstvw.entryHeight - size) / 2, size, ready ? 255 : 110);
    }
}

// Round area under the cursor in the 3D view, drawn on the ground like the
// map marker: faction colour when the cast is valid, red otherwise.
void yw_RenderSpecialAbilityWorldRing(NC_STACK_ypaworld *yw)
{
    if ( !yw || !yw->SpecialAbilitiesActive() || !bzda.IsOpen() ||
         bzda.field_1D0 != ABILITY_MODE || yw->_specialAbilityTargetState < 0 ||
         (yw->_guiActFlags & 8) )
        return;

    const World::TSpecialAbilityProfile *ability = yw->FindSpecialAbility(yw->_specialAbilityArmed);
    if ( !ability || ability->radius <= 0.0f )
        return;

    const SDL_Color color = yw->_specialAbilityTargetState > 0
        ? yw->GetColor(PlayerOwner(yw))
        : SDL_Color{255, 48, 48, 255};

    yw_SetFullScreenUiClip(yw);
    GFX::Engine.raster_func217(color);

    const int halfW = yw->_screenSize.x / 2;
    const int halfH = yw->_screenSize.y / 2;
    const float pulse = 0.35f + 0.65f * (float)(yw->_timeStamp % 1200) / 1200.0f;
    const float radii[2] = {ability->radius, ability->radius * pulse};

    for (float radius : radii)
    {
        Common::Point prev;
        bool havePrev = false;
        for (int i = 0; i <= RING_SEGMENTS; i++)
        {
            const float angle = (float)i * 2.0f * C_PI / (float)RING_SEGMENTS;
            vec3d p = yw->_specialAbilityTarget;
            p.x += cosf(angle) * radius;
            p.z += sinf(angle) * radius;
            const Common::Point cellId = World::PositionToSectorID(p);
            p.y = (yw->IsSector(cellId) ? yw->SectorAt(cellId).height : yw->_specialAbilityTarget.y) - 8.0f;

            Common::Point cur;
            const bool visible = yw_ProjectWorldSelectionPoint(yw, p, &cur);
            if ( visible && havePrev )
                yw_DrawMapToolbarStroke(prev.x - halfW, prev.y - halfH, cur.x - halfW, cur.y - halfH, 2);
            prev = cur;
            havePrev = visible;
        }
    }
}

void yw_RenderSpecialAbilityHud(NC_STACK_ypaworld *yw)
{
    if ( !yw || !yw->SpecialAbilitiesActive() || !bzda.IsOpen() || (int)bzda.buttons.size() <= ABILITY_BUTTON )
        return;

    yw_RenderSpecialAbilityWorldRing(yw);
    yw_RenderSpecialAbilityToolbarButton(yw);
    yw_RenderSpecialAbilityListIcons(yw);
}

void NC_STACK_ypaworld::UpdateSpecialAbilityTargeting(int &mousePointer, int &tooltip, int &doAction)
{
    _specialAbilityTargetState = -1;
    doAction = World::DOACTION_0;

    const World::TSpecialAbilityProfile *ability = FindSpecialAbility(_specialAbilityArmed);
    if ( !ability || !_userRobo )
    {
        mousePointer = 1;
        tooltip = Locale::TIP_GUI_ABILITIES;
        return;
    }

    if ( _guiActFlags & 0x10 )
        _specialAbilityTarget = _cellMouseIsectPos;
    else if ( (_guiActFlags & 0x20) && _bactOnMouse )
        _specialAbilityTarget = _bactOnMouse->_position;
    else
    {
        mousePointer = 1;
        return;
    }

    switch ( CanCastSpecialAbility(_userRobo->_owner, ability->id, _specialAbilityTarget) )
    {
    case ABILITY_CAST_OK:
        _specialAbilityTargetState = 1;
        doAction = World::DOACTION_ABILITY;
        mousePointer = 3;
        tooltip = Locale::TIP_DO_CASTABILITY;
        return;
    case ABILITY_CAST_NO_ENERGY:
        tooltip = Locale::TIP_ERR_NOENERGY;
        break;
    case ABILITY_CAST_DARK_SECTOR:
        tooltip = Locale::TIP_ERR_ABILITY_DARK;
        break;
    case ABILITY_CAST_COOLDOWN:
        tooltip = Locale::TIP_ERR_ABILITY_COOLDOWN;
        break;
    default:
        tooltip = Locale::TIP_ERR_LOCUNKNOWN;
        break;
    }
    _specialAbilityTargetState = 0;
    mousePointer = 1;
}

void NC_STACK_ypaworld::RenderSpecialAbilityMapPreview()
{
    if ( bzda.field_1D0 != ABILITY_MODE || !robo_map.IsOpen() || !_userRobo )
        return;

    const World::TSpecialAbilityProfile *ability = FindSpecialAbility(_specialAbilityArmed);
    if ( !ability || ability->radius <= 0.0f )
        return;

    vec3d target;
    if ( !yw_GetArtilleryShellMapCursorTarget(this, &target) )
        return;

    const SDL_Color color = CanCastSpecialAbility(_userRobo->_owner, ability->id, target) == ABILITY_CAST_OK
        ? GetColor(_userRobo->_owner)
        : SDL_Color{255, 48, 48, 255};
    yw_RenderArtilleryShellMarkerBitmap(this, target, ability->radius, ability->marker, color);
}

void NC_STACK_ypaworld::CastArmedSpecialAbility()
{
    if ( !_userRobo || !_specialAbilityArmed )
        return;

    if ( CastSpecialAbility(_userRobo->_owner, _specialAbilityArmed, _specialAbilityTarget) )
    {
        bzda.field_1D0 = bzda.field_1CC & 1;
        GuiWinClose(&gui_lstvw);
        DisarmAbility(this);
    }
}
