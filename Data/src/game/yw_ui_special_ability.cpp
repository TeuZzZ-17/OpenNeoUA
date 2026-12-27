// Special Abilities HUD: bottom bar button between Genesis and Map, a
// Genesis-style list (shares gui_lstvw with Genesis so only one is open in the
// exact same position), world and map targeting with the round area preview.
// Hidden while the feature is off, in network games or when the level gives
// the player no ability.
#include <algorithm>
#include <cmath>
#include <sstream>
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

// Ability ids in list order, rebuilt with the list every frame it is open.
std::vector<int32_t> g_listIds;

int PlayerOwner(NC_STACK_ypaworld *yw)
{
    return yw->_userRobo ? yw->_userRobo->_owner : 0;
}

std::string AbilityListOrder()
{
    if ( System::IniConf::UiAbilityListOrder.WasSet )
    {
        const std::string value = System::IniConf::UiAbilityListOrder.Get<std::string>();
        if ( !StriCmp(value, "energy") )
            return "energy";
        if ( !StriCmp(value, "alpha") || !StriCmp(value, "alphabetical") )
            return "alpha";
        if ( !StriCmp(value, "classic") )
            return "classic";
    }
    return !StriCmp(System::IniConf::UiGenesisListOrder.Get<std::string>(), "energy")
        ? "energy" : "classic";
}

std::string RowLabel(NC_STACK_ypaworld *yw, const World::TSpecialAbilityProfile &ability)
{
    std::string name = ability.DisplayName();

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

    // Ability aim and artillery aim exclude each other.
    yw->_artilleryShellManualGid = 0;
    yw->_artilleryShellManualRadius = 0.0f;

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
        bzda.buttons[ABILITY_BUTTON] = ButtonBox(gapLeft + (gapWidth - yw->_iconOrderW) / 4, bzda.field_918,
                                                 yw->_iconOrderW, yw->_iconOrderH);

    if ( bzda.field_1D0 != ABILITY_MODE )
    {
        if ( yw->_specialAbilityArmed )
            DisarmAbility(yw);
        return;
    }

    if ( gui_lstvw.IsClosed() )
        return;

    auto list = yw->GetSpecialAbilitiesFor(PlayerOwner(yw));
    if ( list.empty() )
    {
        bzda.field_1D0 = bzda.field_1CC & 1;
        yw->GuiWinClose(&gui_lstvw);
        DisarmAbility(yw);
        return;
    }

    const std::string order = AbilityListOrder();
    std::stable_sort(list.begin(), list.end(),
        [&order](const World::TSpecialAbilityProfile *a, const World::TSpecialAbilityProfile *b)
    {
        if ( order == "energy" )
            return a->energy_cost != b->energy_cost
                ? a->energy_cost < b->energy_cost : a->id < b->id;
        if ( order == "alpha" )
        {
            const int cmp = StriCmp(a->DisplayName(), b->DisplayName());
            return cmp != 0 ? cmp < 0 : a->id < b->id;
        }
        return a->id < b->id;
    });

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
    const int desiredX = yw_ApplyGenesisListSettings(yw, true) + bzda.x;
    gui_lstvw.shownEntries = std::min((int)gui_lstvw.maxShownEntries, (int)gui_lstvw.numEntries);
    if ( gui_lstvw.firstShownEntries + gui_lstvw.shownEntries > gui_lstvw.numEntries )
        gui_lstvw.firstShownEntries = std::max(0, gui_lstvw.numEntries - gui_lstvw.shownEntries);

    gui_lstvw.SetRect(yw, -2, -2);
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

// Picking an own artillery platform (3D or map) drops the armed ability, so the
// same click selects the platform instead of casting on it.
void yw_CancelSpecialAbilityOnArtilleryPick(NC_STACK_ypaworld *yw, const TInputState *arg)
{
    NC_STACK_ypabact *unit = yw->_bactOnMouse;
    if ( bzda.field_1D0 != ABILITY_MODE || !(arg->ClickInf.flag & TClickBoxInf::FLAG_LM_DOWN) ||
         yw->_isNetGame || !yw->_userRobo || !(yw->_guiActFlags & 0x20) || !unit ||
         unit->_owner != yw->_userRobo->_owner || !unit->IsManualArtilleryShellPlatform() ||
         ((yw->_guiActFlags & 4) && !(yw->_guiActFlags & 8)) )
        return;

    bzda.field_1D0 = bzda.field_1CC & 1;
    yw->GuiWinClose(&gui_lstvw);
    DisarmAbility(yw);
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

    const ButtonBox &box = bzda.buttons[ABILITY_BUTTON];
    if ( !box || !(bzda.field_1CC & ABILITY_MODE) )
        return;

    const int drawX = bzda.x + box.x;
    const int drawY = bzda.y + box.y;
    const int drawW = box.w;
    const int drawH = box.h;
    const uint8_t opacity = 255;

    const int owner = PlayerOwner(yw);
    const bool active = bzda.field_1D0 == ABILITY_MODE;

    yw_SetFullScreenUiClip(yw);

    // Owner-authored override first (Graphics/Abilities/<faction>_button[_active]),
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

    // Pixel art PNG at its native size: the nearest-neighbour blit scales it crisply like the
    // vanilla bar tiles (an SVG of 1px rects gets anti-aliased seams and looks translucent).
    NC_STACK_bitmap *shared = active ? LoadAbilityIcon("Graphics/Abilities/button_active.png", 0, 0) : nullptr;
    if ( !shared )
        shared = LoadAbilityIcon("Graphics/Abilities/button.png", 0, 0);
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
            ResBitmap tmp; // borrows the surfaces, owns nothing
            tmp.width = pbitm->width;
            tmp.height = pbitm->height;
            tmp.hwTex = pbitm->hwTex;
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

bool yw_DrawSpecialAbilityDescription(NC_STACK_ypaworld *yw, CmdStream *commands, int left)
{
    if ( bzda.field_1D0 != ABILITY_MODE )
        return false;
    // Same visibility as the Genesis VS info: only in Host Station robot
    // view, hidden while controlling one of its guns. Still consumes ability
    // mode so the VS info never appears there.
    if ( !yw_IsGenesisRoboView(yw) )
        return true;

    const auto *ability = yw->FindSpecialAbility(yw->_specialAbilityArmed);
    const auto *font = yw->_guiTiles[15].get();
    // Narrow vertical column at the right edge (about a quarter of the
    // screen wide): the long horizontal lines used to run into the central
    // cast tooltip text. The caller left edge is kept for signature
    // compatibility; the panel anchors to the right margin instead.
    (void)left;
    const int inset = yw_GetGenesisPanelTextInset(yw);
    const int panelRight = std::max(inset, yw->_screenSize.x - 12);
    const int panelWidth = std::min(yw->_screenSize.x / 4, panelRight);
    const int panelLeft = panelRight - panelWidth;
    const int textLeft = panelLeft + inset;
    const int width = panelWidth - 2 * inset;
    if ( !ability || ability->description.empty() || !font || yw->_fontH <= 0 || width <= 0 )
        return true;

    // Same right-hand details fascia as the VS info, up to twelve wrapped
    // rows (the screen height caps the count so the panel stays on screen).
    constexpr int absoluteMaxRows = 12;
    const int fitRows = yw->_fontH > 0
        ? (yw->_screenSize.y - yw->_downScreenBorder - yw->_upScreenBorder) / yw->_fontH - 1
        : 6;
    const int maxRows = std::min(absoluteMaxRows, std::max(1, fitRows));

    std::vector<std::string> lines;
    std::istringstream words(ability->description);
    std::string word;
    std::string row;
    for (int i = 0; i < maxRows; ++i)
    {
        while ( words >> word )
        {
            std::string next = row.empty() ? word : row + " " + word;
            if ( !row.empty() && std::max(font->GetWidth(next), GFX::Engine.MeasureScreenTextWidth(next)) > width )
                break;
            row = std::move(next);
            word.clear();
        }
        if ( row.empty() )
            break;
        if ( i == maxRows - 1 && !word.empty() )
            row += "...";
        lines.push_back(row);
        row = std::move(word);
    }
    if ( lines.empty() )
        return true;

    // Bottom-anchored on the actual wrapped rows, like the VS info panel:
    // short descriptions stay put, long ones grow upwards row by row.
    const int firstY = -(yw->_downScreenBorder + ((int)lines.size() + 1) * yw->_fontH);
    yw_DrawGenesisPanelBackground(yw, commands, panelLeft, firstY,
                                  panelWidth, (int)lines.size(),
                                  yw_GetGenesisPanelOpacity(System::IniConf::UiAbilityDescriptionOpacity));

    const SDL_Color color = yw_GetFactionUiTextColor(yw);
    FontUA::set_txtColor(commands, color.r, color.g, color.b);
    FontUA::select_tileset(commands, 15);

    int y = firstY;
    for (const std::string &line : lines)
    {
        FontUA::set_xpos(commands, textLeft);
        FontUA::set_ypos(commands, y);
        FontUA::copy_position(commands);
        FontUA::add_txt(commands, width, 1, line);
        y += yw->_fontH;
    }
    return true;
}

void yw_RenderSpecialAbilityHud(NC_STACK_ypaworld *yw)
{
    if ( !yw || !yw->SpecialAbilitiesActive() || !bzda.IsOpen() || (int)bzda.buttons.size() <= ABILITY_BUTTON )
        return;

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

    // Same cursor resolver as the artillery aim.
    if ( !yw_GetArtilleryShellMapCursorTarget(this, &_specialAbilityTarget) )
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
    vec3d target;
    float radius = 0.0f;
    SDL_Color color;
    std::string markerPath;
    if ( robo_map.IsOpen() && GetSpecialAbilityAimPreview(&target, &radius, &color, &markerPath) )
        yw_RenderArtilleryShellMarkerBitmap(this, target, radius, markerPath, color,
                                            yw_GetUiOwnerTintColor(this, _userRobo->_owner));
}

// Aim preview of the armed ability, shared by the map and the 3D view.
bool NC_STACK_ypaworld::GetSpecialAbilityAimPreview(vec3d *target, float *radius,
                                                    SDL_Color *color, std::string *markerPath)
{
    if ( !SpecialAbilitiesActive() || !bzda.IsOpen() || bzda.field_1D0 != ABILITY_MODE ||
         _specialAbilityTargetState < 0 || !_userRobo )
        return false;

    const World::TSpecialAbilityProfile *ability = FindSpecialAbility(_specialAbilityArmed);
    if ( !ability )
        return false;

    *target = _specialAbilityTarget;
    *radius = ability->AreaRadius();
    // Same for every faction: grey = not placed yet, red = cannot cast here.
    // Green is left to the area marker of a cast in progress.
    *color = _specialAbilityTargetState > 0 ? SDL_Color{128, 128, 128, 255} : SDL_Color{255, 48, 48, 255};
    *markerPath = ability->marker_path;
    return true;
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
