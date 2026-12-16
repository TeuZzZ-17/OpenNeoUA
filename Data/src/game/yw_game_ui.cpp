// In-game GUI core: shared GUI state and window creation (info log, exit menu, energy panel).
// The other GUI areas live next to it:
//   yw_ui_status_icons.cpp .. unit status icons and HP/shield bars
//   yw_ui_map_draw.cpp ...... tactical map drawing, map window and zoom
//   yw_ui_map.cpp ........... map toolbar, strategic map and map markers
//   yw_ui_panels.cpp ........ buy list, creation buttons, player panel, finder, energy bars
//   yw_ui_render.cpp ........ GUI render pass: messages, tech popup, cockpit info, radar
//   yw_ui_squadron.cpp ...... squadron manager
//   yw_ui_hud.cpp ........... HUD (radar, compass, lock markers, life bars, info panel, cursors)
//   yw_ui_orders.cpp ........ world selection, order feedback and unit selection by mouse
//   yw_ui_artillery.cpp ..... artillery shell map/HUD elements
//   yw_ui_windows.cpp ....... priority GUI windows, GUI list helpers and window management
//   yw_ui_voice.cpp ......... voice messages
// Shared helpers are declared in yw_game_ui_internal.h.
// Split from this file:
//   yw_game_ui_frame.cpp - Per-frame GUI update (ypaworld_func64__sub7) and the legacy input handlers
//   shared declarations: yw_game_ui_parts.h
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
#include "game/yw_game_ui_parts.h"

GuiBase *dword_5BAFAC = nullptr;
std::string dword_5BAF98;
int dword_5BAF9C;
GuiList lstvw2;
int dword_5BAFA0;
int dword_5BAFA4;
int dword_5BAFA8;
GuiList exit_menu;
int dword_5C8B78;
int dword_5C8B7C;
int dword_5C8B80;
int dword_5C8B84;
int dword_5C8B88;
squadMan squadron_manager;
yw_infolog info_log;
int dword_516510;
int dword_516514;
int dword_516518;
int dword_51651C;
float flt_5164F4 = 0.0;
float flt_516504 = 0.0;
float flt_51650C = 0.0;
float flt_516524;
float flt_51652C;
float flt_516528;
float flt_516530;
tehMap robo_map;
NC_STACK_ypaworld *dword_5BAA60; // For sort func
energPanel up_panel;
GuiList gui_lstvw;
bzd bzda;

////////////////////////////////////////
////////////////////////////////////////

void NC_STACK_ypaworld::sb_0x4c87fc(const std::string &a2, GuiBase *lstvw)
{
    GuiWinOpen(&lstvw2);
    GuiWinToFront(&lstvw2);

    dword_5BAF98 = a2;
    dword_5BAFAC = lstvw;
    dword_5BAF9C = 3;
}

void NC_STACK_ypaworld::sub_449DE8(const std::string &a2)
{
    // OpenNeoUA: legacy online help pages are obsolete/dead.
    // Keep this as a harmless compatibility stub for old callers/hotkeys.
    (void)a2;
    _helpURL.clear();
    _helpSavedURL.clear();
}

void sub_4C3A54(NC_STACK_ypaworld *yw)
{
    if ( yw->_userUnit )
    {
        if ( yw->_userUnit == yw->_userRobo || yw->_playerInHSGun )
        {
            bzda.field_1CC = 0x29;

            if ( bzda.field_8E0 )
            {
                bzda.field_1CC = 0x2B;

                if ( yw->_activeCmdrRemapIndex != -1 )
                    bzda.field_1CC = 0x2F;
            }

            if ( bzda.field_8E4 )
                bzda.field_1CC |= 0x10;

            if ( yw_SpecialAbilityButtonAvailable(yw) )
                bzda.field_1CC |= 0x40;

            bzda.field_1D4 = 1;
        }
        else
        {
            bzda.field_1D4 = 1;
            bzda.field_1CC = 41;
        }

        if ( yw->_userRobo->_status == BACT_STATUS_DEAD )
            bzda.field_1CC = 0;
    }
    else
    {
        bzda.field_1D4 = 0;
        bzda.field_1CC = 0;
    }

    bzda.field_1D0 &= bzda.field_1CC;
    bzda.field_1D8 &= bzda.field_1D4;

    if ( yw->IsSpectatorControlled() )
    {
        bzda.field_1CC |= 8;
        bzda.field_1D0 = 8;
    }
    else if ( !bzda.field_1D0 )
        bzda.field_1D0 = bzda.field_1CC & 1;
}

void sb_0x451034__sub8(NC_STACK_ypaworld *yw)
{
    up_panel = energPanel();

    TileMap *f30 = yw->_guiTiles[30];

    up_panel.field_1CC = f30->h;
    up_panel.field_1DC = f30->map[65].w;
    up_panel.flags = 0;
    up_panel.field_1D0 = up_panel.field_1DC + f30->map[84].w;
    up_panel.buttons.resize(4);

    int v8 = yw->_screenSize.x - 4 * (up_panel.field_1DC + f30->map[84].w);

    up_panel.field_1D8 = v8 / 4;
    up_panel.field_1D4 = v8 / 8;
    up_panel.field_1E0 = 2;
    up_panel.field_1E4 = up_panel.field_1D0 - up_panel.field_1DC - 4;

    up_panel.x = 0;
    up_panel.y = 0;
    up_panel.w = yw->_screenSize.x;
    up_panel.h = up_panel.field_1CC;

    for (int i = 0; i < 4; i++)
        up_panel.buttons[i] = ButtonBox(up_panel.field_1D4 + (up_panel.field_1D0 + up_panel.field_1D8) * i,    0,
                                        up_panel.field_1D0,   up_panel.field_1CC);

    up_panel.cmdCommands.reserve(512);

    Input::Engine.AddClickBoxFront(&up_panel);
}

void NC_STACK_ypaworld::FFeedback_Init()
{
    _ffTimeStamp = 0;
    _ffEffectType = -1;
    _ffPeriod = 0;
    _ffMagnitude = 0;
}

void create_info_log(NC_STACK_ypaworld *yw)
{
    info_log = yw_infolog();

    GuiList::tInit args;
    args.title = Locale::Text::WinName(Locale::WINNAME_LOG);
    args.resizeable = true;
    args.numEntries = 1;
    args.shownEntries = 6;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 24;
    args.minShownEntries = 3;
    args.withIcon = false;
    args.entryHeight = yw->_fontH;
    args.entryWidth = 200;
    args.maxEntryWidth = 32000;
    args.minEntryWidth = 2 * (5 * yw->_guiTiles[0]->map[48].w);
    args.enabled = true;
    args.vborder = yw->_fontBorderH;
    args.closeChar = 74;

    if ( info_log.Init(yw, args) )
    {
        if ( yw->_timeStamp )
        {
            std::string tmp = fmt::sprintf("<%02d:%02d:%02d>", (yw->_timeStamp >> 10) / 60 / 60 % 24, (yw->_timeStamp >> 10) / 60 % 60, (yw->_timeStamp >> 10) % 60);
            std::string tmp2 = Locale::Text::Common(Locale::CMN_MISNCONT);
            try
            {
                info_log.msgs[0].txt = fmt::sprintf(tmp2, tmp);
            }
            catch (const fmt::format_error &)
            {
                info_log.msgs[0].txt = tmp;
            }
        }
        else
        {
            info_log.msgs[0].txt = Locale::Text::Common(Locale::CMN_WELCOME);
        }

        info_log.msgs[0].field_4 = yw->_timeStamp + 1;
        info_log.field_255C = 0;
        info_log.field_2560 = yw->_timeStamp;
        info_log.field_2564 = 0;
        info_log.field_250 = 127;
        info_log.field_248 = 6 * yw->_guiTiles[0]->map[48].w + 2 * yw->_guiTiles[0]->map[58].w + 12;
    }
}

void create_exit_menu(NC_STACK_ypaworld *yw)
{
    dword_5C8B7C = (yw->_fontH / 2) + yw->_fontH;
    dword_5C8B84 = yw->_fontH / 4;

    int tmp = yw->_guiTiles[0]->GetWidth("WWWWWWW");

    GuiList::tInit args;
    args.title = Locale::Text::WinName(Locale::WINNAME_EXIT);
    args.resizeable = false;
    args.numEntries = 5;
    args.shownEntries = 5;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 5;
    args.minShownEntries = 5;
    args.withIcon = false;
    args.entryHeight = dword_5C8B7C;
    args.entryWidth = (2 * tmp + 16);
    args.enabled = true;
    args.vborder = yw->_fontBorderH;
    args.staticItems = true;
    args.closeChar = 85;
    args.factionAccentTitle = false;

    if ( exit_menu.Init(yw, args) )
    {
        int v5 = yw->_fontH + exit_menu.upperVborder + dword_5C8B84;

        dword_5C8B80 = 2 * yw->_guiTiles[0]->map[32].w + yw->_fontBorderW;
        dword_5C8B88 = exit_menu.entryWidth - 2 * dword_5C8B80;

        for (int i = 8; i < 13; i++)
        {
            exit_menu.buttons[i] = ButtonBox(dword_5C8B80, (i - 8) * dword_5C8B7C + v5,
                                             dword_5C8B88, yw->_fontH);
        }
    }
}

void sb_0x451034__sub5(NC_STACK_ypaworld *yw)
{
    int v2 = yw->_guiTiles[0]->GetWidth("WWWWWWW") * 3.5 + 16;

    GuiList::tInit args;
    args.title = " ";
    args.resizeable = false;
    args.numEntries = 3;
    args.shownEntries = 3;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 3;
    args.minShownEntries = 3;
    args.withIcon = false;
    args.entryHeight = yw->_fontH;
    args.entryWidth = v2;
    args.enabled = true;
    args.vborder = yw->_fontBorderH;
    args.staticItems = true;
    args.closeChar = 85;
    args.withHelp = false;

    if ( lstvw2.Init(yw, args) )
    {
        int v1 = yw->_fontH + lstvw2.upperVborder + 2 * lstvw2.entryHeight;

        dword_5BAFA8 = 2 * yw->_guiTiles[0]->map[32].w + yw->_fontBorderW;
        dword_5BAFA0 = (lstvw2.entryWidth - 2 * dword_5BAFA8) / 3;

        lstvw2.buttons.resize(10);

        lstvw2.buttons[8] = ButtonBox(dword_5BAFA8, v1, dword_5BAFA0, lstvw2.entryHeight);

        lstvw2.buttons[9] = ButtonBox(  lstvw2.entryWidth - dword_5BAFA8 - dword_5BAFA0,
                                        v1,
                                        dword_5BAFA0,
                                        lstvw2.entryHeight);

        dword_5BAFA4 = lstvw2.buttons[9].x - (dword_5BAFA0 + lstvw2.buttons[8].x);

        dword_5BAF9C = 0;
    }
}

void sb_0x451034__sub9(NC_STACK_ypaworld *yw)
{
    const std::array<std::string, 14> off_51825C
    {
        "wireless/bar.sklt",
        "wireless/compass.sklt",
        "wireless/frame.sklt",
        "wireless/arrow.sklt",
        "wireless/mgvis.sklt",
        "wireless/grenvis1.sklt",
        "wireless/rockvis1.sklt",
        "wireless/missvis1.sklt",
        "wireless/bombvis1.sklt",
        "wireless/grenvis2.sklt",
        "wireless/rockvis2.sklt",
        "wireless/missvis2.sklt",
        "wireless/bombvis2.sklt",
        "wireless/triangle.sklt"
    };

    sklt_wis *wis = &yw->_hud;

    *wis = sklt_wis();

    wis->field_0 = 1;

    Common::Env.SetPrefix("rsrc", "data:");

    for (int i = 0; i < 14; i++)
    {
        wis->sklts[i] = Nucleus::CInit<NC_STACK_sklt>({{NC_STACK_rsrc::RSRC_ATT_NAME, off_51825C.at(i)}});

        if ( wis->sklts[i] )
            wis->sklts_intern[i] = wis->sklts[i]->GetSkelet();
    }

    float CW, CH;
    GFX::Engine.getAspectCorrection(CW, CH, false);

    if ( yw->_screenSize.x >= 512 )
    {
        wis->field_9E = 8;
        wis->field_96 = 28;
        wis->field_92 = (float)yw->_guiTiles[0]->h / ((float)yw->_screenSize.y * CH);
        wis->field_8E = wis->field_92 * 14.0;
        wis->field_9A = 28;
    }
    else
    {
        wis->field_9E = 6;
        wis->field_96 = 18;
        wis->field_92 = (float)yw->_guiTiles[0]->h * 1.5 / ((float)yw->_screenSize.y * CH);
        wis->field_8E = wis->field_92 * 18.0;
        wis->field_9A = 18;
    }

    wis->field_72 = 0;
    wis->field_8A = (float)(yw->_guiTiles[51]->map[1].w * wis->field_9E + wis->field_9A + wis->field_96) / ((float)yw->_screenSize.x * CW);

    wis->field_72 = 1;
}

void sub_4DA874(NC_STACK_ypaworld *yw)
{
    exit_menu.Free();
}

void sub_46E16C(NC_STACK_ypaworld *yw)
{
    info_log.Free();
}

void sub_4C706C(NC_STACK_ypaworld *yw)
{
    squadron_manager.Free();
}

void sub_4C39A4(NC_STACK_ypaworld *yw)
{
    yw->GuiWinClose( &gui_lstvw );

    if ( bzda.field_1D8 & 1 )
    {
        bzda.field_1D8 &= 0xFFFFFFFE;
        Input::Engine.RemClickBox(&bzda);
    }

    gui_lstvw.Free();
}

void sub_4E1D24()
{
    Input::Engine.RemClickBox(&up_panel);
}

void sub_4E2B24(NC_STACK_ypaworld *yw)
{
    for (int i = 0; i < 14; i++)
    {
        if (yw->_hud.sklts[i])
        {
            yw->_hud.sklts[i]->Delete();
            yw->_hud.sklts[i] = nullptr;
            yw->_hud.sklts_intern[i] = nullptr;
        }
    }
}

void sub_4C8524(NC_STACK_ypaworld *yw)
{
    lstvw2.Free();
}

void NC_STACK_ypaworld::FFeedback_StopAll()
{
    Input::Engine.ForceFeedback(Input::FF_STATE_STOP, Input::FF_TYPE_ALL);
}

int sb_0x451034(NC_STACK_ypaworld *yw)
{
    if ( yw->_guiLoaded )
        return yw->_guiLoaded;

    if ( yw->IsSpectatorControlled() )
        yw->_ufoSpyUiEnabled = false;

    yw->_guiDragging = false;
    yw->_guiDragElement = nullptr;
    yw->_guiDragDefaultMouse = false;
    yw->_mouseCursorHidden = false;
    yw->_prevMousePos = Common::Point();
    yw->_bactPrevClicked = nullptr;
    yw_ResetWorldSelectionDrag(yw);
    yw->_moveOrderFeedbackActive = false;
    yw->_attackOrderFeedbacks.clear();

    sb_0x451034__sub9(yw);
    sb_0x451034__sub8(yw);
    sb_0x451034__sub2(yw);
    create_squad_man(yw);
    create_info_log(yw);
    create_exit_menu(yw);
    sb_0x451034__sub5(yw);
    sb_0x451034__sub6(yw);

    yw->ypaworld_func139(&robo_map);
    yw->ypaworld_func139(&squadron_manager);
    yw->ypaworld_func139(&info_log);
    yw->ypaworld_func139(&exit_menu);
    yw->ypaworld_func139(&lstvw2);
    yw->ypaworld_func139(&netgame_wnd);

    if ( !sb_0x451034__sub3(yw) )
    {
        yw->ypaworld_func140(&lstvw2);
        yw->ypaworld_func140(&exit_menu);
        yw->ypaworld_func140(&info_log);
        yw->ypaworld_func140(&squadron_manager);
        yw->ypaworld_func140(&robo_map);
        yw->ypaworld_func140(&netgame_wnd);

        sub_4DA874(yw);
        sub_46E16C(yw);
        sub_4C706C(yw);
        return 0;
    }

    yw->_guiLoaded = true;

    if ( yw->_preferences & World::PREF_CDMUSICDISABLE )
    {
        SFXEngine::SFXe.SetMusicTrack(yw->_levelInfo.MusicTrack, yw->_levelInfo.MusicTrackMinDelay, yw->_levelInfo.MusicTrackMaxDelay);
        SFXEngine::SFXe.PlayMusicTrack();
    }

    return 1;
}

uint32_t sub_4C7134(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact)
{
    int protoId = ResolveUnitDisplayVehicleProtoId(yw, bact);
    uint32_t icon = protoId >= 0 ? yw->_vhclProtos[protoId].type_icon : 0;

    if ( !icon )
        icon = 65;

    return icon;
}

void sub_4C7950(NC_STACK_ypaworld *yw, CmdStream *cur, int a4, int a3)
{
    if ( a4 > 0 && a3 > 0 )
    {
        if ( a4 + squadron_manager.field_2CC < yw->_screenSize.x )
        {
            if ( a3 + yw->_fontH < yw->_screenSize.y )
            {
                FontUA::select_tileset(cur, 28);

                FontUA::set_center_xpos(cur, a4 - (yw->_screenSize.x / 2));
                FontUA::set_center_ypos(cur, a3 - (yw->_screenSize.y / 2));

                FontUA::set_opacity(cur, kSquadronManagerDragOpacity);
                FontUA::store_glyph(cur, sub_4C7134(yw, squadron_manager.field_2BC));
                FontUA::set_opacity(cur, 255);
            }
        }
    }
}

void ypaworld_func64__sub7__sub3__sub0__sub2(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    yw_StoreGuiListRowBackground(&squadron_manager, cur, 0,
                                 yw_GetSquadronManagerBackgroundFillWidth(yw));

    FontUA::next_line(cur);
}

void ypaworld_func64__sub7__sub3__sub0__sub1(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact, CmdStream *cur)
{
    const int blink = (yw->_timeStamp / 300) & 1;
    uint32_t icon = sub_4C7134(yw, bact);
    if ( bact == yw->_userUnit && blink )
        icon = 33;
    else if ( info_log.field_255C == bact->_gid
              && yw->_timeStamp - info_log.msgs[info_log.field_24C].field_4 < 10000
              && blink )
    {
        icon = 34;
    }
    const bool selected = yw_IsSquadronManagerRowSelected(yw, bact);
    const bool hovered = yw_IsSquadronManagerRowHovered(bact);
    const int rowTileset = hovered && !selected ? 9 : 0;
    const int rowOpacity = selected ? 0 : (hovered ? 208 : -1);

    yw_StoreGuiListRowBackground(&squadron_manager, cur, rowTileset,
                                 yw_GetSquadronManagerBackgroundFillWidth(yw),
                                 rowOpacity);
    FontUA::add_xpos(cur,
        -(squadron_manager.entryWidth - 2 * yw->_fontBorderW + 1
          + yw_GetSquadronManagerScrollbarGapFillWidth(yw)));

    FontUA::select_tileset(cur, 28);
    FontUA::store_glyph(cur, icon);

    // Keep the classic lifemeter visible for the Host Station as well.  The
    // 128..131 glyphs carry their own vertical offset and render above the
    // unit icon, matching the original Squadron Manager health indicator.
    FontUA::add_xpos(cur, -yw->_guiTiles[28]->Glyph(icon).w);
    FontUA::store_u8(cur, yw_GetSquadronManagerHealthGlyph(bact));

    FontUA::next_line(cur);
}

void ypaworld_func64__sub7__sub3__sub0__sub0(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact, CmdStream *cur)
{
    const bool selected = yw_IsSquadronManagerRowSelected(yw, bact);
    const bool hovered = yw_IsSquadronManagerRowHovered(bact);
    const int rowTileset = hovered && !selected ? 9 : 0;
    const int rowOpacity = selected ? 0 : (hovered ? 208 : -1);
    const int rowFillWidth = yw_GetSquadronManagerBackgroundFillWidth(yw);
    const int rowRewind = squadron_manager.entryWidth
                        - 2 * yw->_fontBorderW + 1
                        + yw_GetSquadronManagerScrollbarGapFillWidth(yw);

    yw_StoreGuiListRowBackground(&squadron_manager, cur, rowTileset,
                                 rowFillWidth, rowOpacity);

    FontUA::add_xpos(cur, -rowRewind);
    yw_RenderSquadronManagerSquadContent(yw, bact, cur, 255);

    FontUA::next_line(cur);
}

void ypaworld_func64__sub7__sub3__sub0__sub3(NC_STACK_ypaworld *yw, CmdStream *cur)
{
    const uint8_t backgroundOpacity = squadron_manager.backgroundOpacity;

    // Fixed aggression footer.  It is rendered after all visible squad rows,
    // inside the extra lower border reserved by create_squad_man().
    yw_StoreGuiListRowBackground(&squadron_manager, cur, 0,
                                 yw_GetSquadronManagerBackgroundFillWidth(yw));
    FontUA::add_xpos(cur,
        -(squadron_manager.entryWidth - 2 * yw->_fontBorderW + 1
          + yw_GetSquadronManagerScrollbarGapFillWidth(yw)));

    const int aggressionOffset = squadron_manager.field_2DC - yw->_fontBorderW;
    if ( aggressionOffset > 0 )
        FontUA::add_xpos(cur, aggressionOffset);

    yw_RenderSquadronAggressionStrip(yw, cur);
    FontUA::next_line(cur);

    yw_SetGuiListBackgroundOpacity(cur, backgroundOpacity);

    FontUA::reset_tileset(cur, 28);

    FontUA::set_yoff(cur, yw->_guiTiles[28]->h - yw->_fontBorderH);

    FontUA::store_u8(cur, 38);

    FontUA::op17(cur, yw_GetSquadronManagerBackgroundFillWidth(yw));

    FontUA::store_u8(cur, 47);
    FontUA::store_u8(cur, 61);

    if ( backgroundOpacity != 255 )
        FontUA::set_opacity(cur, 255);
}

void ypaworld_func64__sub7__sub3__sub0(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    TClickBoxInf *winpt = &inpt->ClickInf;

    squadron_manager.itemBlock.clear();

    squadron_manager.ItemsPreLayout(yw, &squadron_manager.itemBlock, 0, "{ }");

    FontUA::select_tileset(&squadron_manager.itemBlock, 28);

    for (int i = 0; i < squadron_manager.shownEntries; i++)
    {
        NC_STACK_ypabact *v8 = squadron_manager.squads[i];

        if ( v8 )
        {
            if ( v8 == yw->_userRobo )
            {
                ypaworld_func64__sub7__sub3__sub0__sub1(yw, v8, &squadron_manager.itemBlock);
            }
            else
            {
                if ( v8->IsParentMyRobo() )
                    ypaworld_func64__sub7__sub3__sub0__sub0(yw, v8, &squadron_manager.itemBlock);
                else
                    ypaworld_func64__sub7__sub3__sub0__sub2(yw, &squadron_manager.itemBlock);
            }
        }
        else
        {
            ypaworld_func64__sub7__sub3__sub0__sub2(yw, &squadron_manager.itemBlock);
        }
    }

    ypaworld_func64__sub7__sub3__sub0__sub3(yw, &squadron_manager.itemBlock);

    if ( squadron_manager.field_2A8 & 1 )
    {
        if ( squadron_manager.field_2C8 != winpt->move.ScreenPos.x || squadron_manager.field_2CA != winpt->move.ScreenPos.y )
        {
            if ( squadron_manager.draggingWholeSquad )
            {
                yw_RenderSquadronManagerWholeSquadDragGhost(
                    yw, &squadron_manager.itemBlock,
                    squadron_manager.field_2C4, squadron_manager.field_2C6);
            }
            else
            {
                sub_4C7950(yw, &squadron_manager.itemBlock,
                           squadron_manager.field_2C4,
                           squadron_manager.field_2C6);

                if ( squadron_manager.field_2A8 & 2 )
                {
                    sub_4C7950(yw, &squadron_manager.itemBlock,
                               squadron_manager.field_2C4
                                   + squadron_manager.field_2CC / 4,
                               squadron_manager.field_2C6
                                   + (yw->_fontH / 4));
                }
            }
        }
    }

    FontUA::set_end(&squadron_manager.itemBlock);
}

void sub_4C707C(NC_STACK_ypaworld *yw)
{
    squadron_manager.squads.fill(nullptr);
    squadron_manager.squadRemapIndices.fill(-2);

    const int entryCount = (int)yw->_cmdrsRemap.size() + 1;
    if ( (size_t)(squadron_manager.firstShownEntries
                   + squadron_manager.shownEntries) >= (size_t)entryCount )
    {
        squadron_manager.firstShownEntries = entryCount
                                             - squadron_manager.shownEntries;
        if ( squadron_manager.firstShownEntries < 0 )
            squadron_manager.firstShownEntries = 0;
    }

    const int first = squadron_manager.firstShownEntries;
    for ( int i = 0; i < entryCount; i++ )
    {
        const int visibleIndex = i - first;
        if ( visibleIndex >= 0 && visibleIndex < squadron_manager.shownEntries )
        {
            squadron_manager.squads[visibleIndex] =
                i == 0 ? yw->_userRobo : yw->_cmdrsRemap[i - 1];
            squadron_manager.squadRemapIndices[visibleIndex] = i - 1;
        }
    }

    squadron_manager.numEntries = entryCount;
}

bool NC_STACK_ypaworld::ypaworld_func64__sub7__sub3__sub2()
{
    NC_STACK_ypabact *bct = _cmdrsRemap[squadron_manager.field_2B4];
    if ( !bct )
        return false;

    if ( bct == squadron_manager.field_2BC )
    {
        if (bct->_status != BACT_STATUS_DEAD && bct->_status != BACT_STATUS_CREATE && bct->_status != BACT_STATUS_BEAM && !bct->ShouldHideFromStrategicUI() )
            return true;
    }

    for ( NC_STACK_ypabact* &kid : bct->_kidList )
    {
        if ( kid == squadron_manager.field_2BC )
        {
            if ( kid->_status != BACT_STATUS_DEAD && kid->_status != BACT_STATUS_CREATE && kid->_status != BACT_STATUS_BEAM && !kid->ShouldHideFromStrategicUI() )
                return true;
        }
    }
    return false;
}

void ypaworld_func64__sub7__sub3__sub3(NC_STACK_ypaworld *yw, TClickBoxInf *winpt)
{
    if ( winpt->selected_btn != &squadron_manager
            || winpt->selected_btnID < 8
            || squadron_manager.numEntries <= (int32_t)(winpt->selected_btnID - 8 + squadron_manager.firstShownEntries)
            || squadron_manager.squads[ winpt->selected_btnID - 8 ] == 0
            || squadron_manager.squads[ winpt->selected_btnID - 8 ] == yw->_userRobo )
    {
        if ( squadron_manager.field_2A8 & 2 )
        {
            if ( squadron_manager.field_2BC->_host_station != squadron_manager.field_2BC->_parent )
            {
                NC_STACK_ypabact *v3 = nullptr;

                World::RefBactList *kidlist = squadron_manager.field_2BC->_kidRef.PList();
                if (kidlist)
                {
                    World::RefBactList::iterator it = squadron_manager.field_2BC->_kidRef;

                    while(it != kidlist->end())
                    {
                        NC_STACK_ypabact *itbact = *it;
                        it++;

                        bact_arg109 arg109;

                        if ( v3 )
                        {
                            arg109.field_4 = itbact;
                            arg109.field_0 = 4;
                        }
                        else
                        {
                            arg109.field_4 = nullptr;
                            arg109.field_0 = 3;

                            v3 = itbact;
                        }
                        v3->ReorganizeGroup(&arg109);
                    }
                }
            }
        }
        else
        {
            bact_arg109 arg109;
            arg109.field_4 = nullptr;
            arg109.field_0 = 3;

            squadron_manager.field_2BC->ReorganizeGroup(&arg109);
        }
        yw->_activeCmdrID = squadron_manager.field_2BC->_commandID;
        yw->sub_4C40AC();
        sub_4C707C(yw);
    }
    else
    {
        NC_STACK_ypabact *v6 = squadron_manager.squads[ winpt->selected_btnID - 8 ];
        int v7;
        if ( squadron_manager.field_2BC->IsParentMyRobo() )
            v7 = v6 == squadron_manager.field_2BC;
        else
            v7 = v6 == squadron_manager.field_2BC->_parent;

        if ( !v7 )
        {
            if ( squadron_manager.field_2A8 & 2 )
            {
                if ( squadron_manager.field_2BC->_host_station != squadron_manager.field_2BC->_parent )
                {
                    World::RefBactList *kidlist = squadron_manager.field_2BC->_kidRef.PList();
                    if (kidlist)
                    {
                        World::RefBactList::iterator it = squadron_manager.field_2BC->_kidRef;
                        while ( it != kidlist->end() )
                        {
                            NC_STACK_ypabact *itbact = *it;
                            it++;

                            bact_arg109 arg109;
                            arg109.field_0 = 1;
                            arg109.field_4 = v6;
                            itbact->ReorganizeGroup(&arg109);
                        }
                    }
                }
                else
                {
                    bact_arg109 arg109;
                    arg109.field_0 = 1;
                    arg109.field_4 = v6;
                    squadron_manager.field_2BC->ReorganizeGroup(&arg109);
                }
            }
            else
            {
                bact_arg109 arg109;

                if ( squadron_manager.field_2BC == yw->_userUnit )
                {
                    // Moving the directly controlled vehicle into another squad
                    // makes it that squad's commander. Reuse the existing
                    // ORG_BECOMECHIEF path so command ID, targets and members are
                    // transferred atomically instead of appending the player at
                    // the end of the destination list.
                    arg109.field_0 = 2;
                    arg109.field_4 = v6;
                    yw->_userUnit->ReorganizeGroup(&arg109);
                    v6 = yw->_userUnit;
                }
                else
                {
                    arg109.field_0 = 4;
                    arg109.field_4 = squadron_manager.field_2BC;
                    v6->ReorganizeGroup(&arg109);
                }
            }
            yw->_activeCmdrID = v6->_commandID;
            yw->sub_4C40AC();
            sub_4C707C(yw);
        }
    }
}

void NC_STACK_ypaworld::ypaworld_func64__sub7__sub3__sub4(NC_STACK_ypabact *bact)
{
    if ( bact->_status == BACT_STATUS_NORMAL )
    {
        if ( bact->_status_flg & BACT_STFLAG_ESCAPE )
            SetShowingTooltip(Locale::TIP_FINDER_ESCAPE);
        else if ( bact->_secndTtype )
            SetShowingTooltip(Locale::TIP_FINDER_FIGHTING);
        else if ( bact->_primTtype )
            SetShowingTooltip(Locale::TIP_FINDER_MOVE);
    }
    else if (bact->_status == BACT_STATUS_IDLE)
        SetShowingTooltip(Locale::TIP_FINDER_WAITORDER);
}

NC_STACK_ypabact * NC_STACK_ypaworld::sub_4C7B0C(int sqid, int a3)
{
    NC_STACK_ypabact *v3 = squadron_manager.squads[sqid];

    if ( !v3 )
    {
        squadron_manager.field_2B0 = -1;
        squadron_manager.field_2AC = -1;
        return nullptr;
    }

    if ( v3 == _userRobo )
    {
        squadron_manager.field_2B0 = -1;
        squadron_manager.field_2AC = -1;
        return _userRobo;
    }

    squadron_manager.field_2B0 = -1;
    squadron_manager.field_2AC = squadron_manager.squadRemapIndices[sqid];
    if ( squadron_manager.field_2AC < 0
            || (size_t)squadron_manager.field_2AC >= _cmdrsRemap.size() )
    {
        squadron_manager.field_2AC = -1;
        return nullptr;
    }

    const std::vector<NC_STACK_ypabact *> displayUnits =
        yw_GetSquadronDisplayUnits(v3);
    const int unitSlotCount = yw_GetSquadronManagerUnitSlotCount(this);

    if ( a3 >= squadron_manager.field_2D0
            && a3 < squadron_manager.field_2D0 + squadron_manager.field_2CC )
        return v3;

    if ( a3 < squadron_manager.field_2D4 )
    {
        squadron_manager.field_2B0 = -1;
        squadron_manager.field_2AC = -1;
        return nullptr;
    }

    const int slot = 1 + (a3 - squadron_manager.field_2D4)
                         / std::max(1, squadron_manager.field_2CC);
    if ( slot < unitSlotCount && slot < (int)displayUnits.size() )
    {
        squadron_manager.field_2B0 = slot - 1;
        return displayUnits[slot];
    }

    squadron_manager.field_2B0 = -1;
    squadron_manager.field_2AC = -1;
    return nullptr;
}

int NC_STACK_ypaworld::ypaworld_func64__sub7__sub3__sub1(TClickBoxInf *winpt)
{
    squadron_manager.draggingWholeSquad = false;

    if ( winpt->selected_btnID < 8 )
        return 0;
    if ( bzda.field_1D0 & 8 )
        return 0;
    if ( (int32_t)(winpt->selected_btnID - 8 + squadron_manager.firstShownEntries) >= squadron_manager.numEntries )
        return 0;

    const int squadIndex = winpt->selected_btnID - 8;
    NC_STACK_ypabact *v5 = sub_4C7B0C(squadIndex, winpt->move.BtnPos.x);

    // The blank part after the visible unit icons is the drag handle for the
    // complete squad.
    // A normal LMB click still goes through the GuiList selection path; holding
    // LMB and moving starts the existing drag/drop flow.  The whole-group flag
    // makes the drop reuse ORG_NEWCHIEF so leader and members are absorbed by
    // the destination squad together.
    if ( !v5 && (winpt->flag & TClickBoxInf::FLAG_LM_DOWN)
            && yw_IsSquadronManagerWholeSquadDragArea(
                   this, squadIndex, winpt->move.BtnPos.x) )
    {
        v5 = squadron_manager.squads[squadIndex];
        squadron_manager.draggingWholeSquad = true;
        squadron_manager.field_2AC =
            squadron_manager.squadRemapIndices[squadIndex];
        squadron_manager.field_2B0 = -1;
    }

    if ( !v5 )
        return 0;

    if ( robo_map.IsOpen() )
    {
        if ( winpt->flag & TClickBoxInf::FLAG_RM_DOWN )
        {
            robo_map.field_1D8 = v5->_position.x;
            robo_map.field_1ED = 0;
            robo_map.field_1DC = v5->_position.z;

            sub_4C1814(this, robo_map.field_1CC - robo_map.field_244, robo_map.field_1D2);
        }
    }

    if ( v5 == _userRobo )
        return 0;

    if ( winpt->flag & TClickBoxInf::FLAG_LM_DOWN )
    {
        // The list rows are rebuilt before the generic DOACTION_8 handler runs.
        // Publish the new stable squad identity now so that buffer and overlay
        // agree in this same frame; the normal action path completes selection.
        NC_STACK_ypabact *squadCommander = sub_4D3C3C(v5);
        if ( squadCommander )
            _activeCmdrID = squadCommander->_commandID;
    }

    squadron_manager.field_2B4 = squadron_manager.field_2AC;
    squadron_manager.field_2B8 = squadron_manager.field_2B0;
    squadron_manager.field_2C8 = winpt->move.ScreenPos.x;
    squadron_manager.field_2BC = v5;

    if ( squadron_manager.draggingWholeSquad )
    {
        // The whole-squad ghost follows the pointer, not the row's original
        // icon column.  This keeps the dragged icons centered under the mouse
        // regardless of whether the Squadron Manager is compact or widened.
        const std::vector<NC_STACK_ypabact *> displayUnits =
            yw_GetSquadronDisplayUnits(v5);
        const int ghostWidth = std::max(1, (int)displayUnits.size())
                             * std::max(1, squadron_manager.field_2CC);
        squadron_manager.field_2C0 = -(ghostWidth / 2);
        squadron_manager.field_2C2 = -(std::max(1, _fontH) / 2);
    }
    else
    {
        if ( v5->IsParentMyRobo() )
        {
            squadron_manager.field_2C0 = -(winpt->move.BtnPos.x - squadron_manager.field_2D0);
        }
        else
        {
            const int relativeX = winpt->move.BtnPos.x - squadron_manager.field_2D4;
            squadron_manager.field_2C0 = -(relativeX
                                          % std::max(1, squadron_manager.field_2CC));
        }

        squadron_manager.field_2C2 = -winpt->move.BtnPos.y;
    }
    squadron_manager.field_2CA = winpt->move.ScreenPos.y;
    return 1;
}

void sub_4C1FBC()
{
    ButtonBox &pMapInter = robo_map.buttons[17];

    int v0 = -(pMapInter.x + robo_map.x + (pMapInter.w / 2));
    int v3 = -(pMapInter.y + robo_map.y + (pMapInter.h / 2));
    flt_516524 = (float)(v0 + dword_516510) * robo_map.field_1E0 + robo_map.field_1D8;
    flt_51652C = (float)(v0 + dword_516518) * robo_map.field_1E0 + robo_map.field_1D8;
    flt_516528 = robo_map.field_1DC - (float)(v3 + dword_516514) * robo_map.field_1E4;
    flt_516530 = robo_map.field_1DC - (float)(v3 + dword_51651C) * robo_map.field_1E4;

    if ( flt_516524 > flt_51652C )
    {
        float v4 = flt_516524;
        flt_516524 = flt_51652C;
        flt_51652C = v4;
    }

    if ( flt_516528 > flt_516530 )
    {
        float v5 = flt_516528;
        flt_516528 = flt_516530;
        flt_516530 = v5;
    }
}

void ypaworld_func64__sub7__sub1__sub0(NC_STACK_ypaworld *yw)
{
    if ( yw && yw->IsSpectatorControlled() )
    {
        yw->_activeCmdrID = 0;
        yw->_activeCmdrRemapIndex = -1;
        yw->_activeCmdrKidsCount = 0;
        yw->_cmdrIdToSelect = -1;
        return;
    }

    int v8 = 0;

    int v22 = flt_516524 / World::CVSectorLength;
    int v6 = -flt_516530 / World::CVSectorLength;
    int v24 = flt_51652C / World::CVSectorLength;
    int v23 = -flt_516528 / World::CVSectorLength;

    if ( v22 >= yw->_mapSize.x )
        v22 = yw->_mapSize.x - 1;
    else if ( v22 < 1 )
        v22 = 1;

    if ( v24 >= yw->_mapSize.x )
        v24 = yw->_mapSize.x - 1;
    else if ( v24 < 1 )
        v24 = 1;

    if ( v6 >= yw->_mapSize.y )
        v6 = yw->_mapSize.y - 1;
    else if ( v6 < 1 )
        v6 = 1;

    if ( v23 >= yw->_mapSize.y )
        v23 = yw->_mapSize.y - 1;
    else if ( v23 < 1 )
        v23 = 1;

    NC_STACK_ypabact *v13 = nullptr;

    for (int i = v6; i <= v23; i++)
    {
        for (int j = v22; j <= v24; j++)
        {
            cellArea &cll = yw->_cells(j, i);

            if ( robo_map.MapViewMask & cll.view_mask )
            {
                for ( NC_STACK_ypabact* &bct : cll.unitsList )
                {
                    if ( bct->_owner == yw->_userRobo->_owner )
                    {
                        if ( bct->_position.x > flt_516524 && bct->_position.z > flt_516528 && bct->_position.x < flt_51652C && bct->_position.z < flt_516530 )
                        {
                            if ( bct->_bact_type != BACT_TYPES_MISSLE && bct->_bact_type != BACT_TYPES_GUN )
                            {
                                if ( bct->_status != BACT_STATUS_CREATE && bct->_status != BACT_STATUS_BEAM && bct->_status != BACT_STATUS_DEAD )
                                {

                                    if ( v13 )
                                    {
                                        if ( bct->_bact_type != BACT_TYPES_ROBO )
                                        {
                                            bact_arg109 arg109;
                                            arg109.field_4 = bct;
                                            arg109.field_0 = 4;

                                            v13->ReorganizeGroup(&arg109);

                                            v8 = 0;
                                        }
                                    }
                                    else
                                    {
                                        if ( bct->_bact_type == BACT_TYPES_ROBO )
                                        {
                                            if ( bct == yw->_userRobo )
                                                v8 = 1;
                                        }
                                        else
                                        {
                                            v13 = bct;

                                            bact_arg109 arg109;
                                            arg109.field_4 = nullptr;
                                            arg109.field_0 = 3;

                                            v13->ReorganizeGroup(&arg109);

                                            v8 = 0;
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

    if ( v8 )
        bzda.field_1D0 = bzda.field_1CC & 0x20;

    if ( v13 )
        yw->_activeCmdrID = v13->_commandID;

    yw->sub_4C40AC();
}

SDL_Color yw_GetFactionSelectionColor(NC_STACK_ypaworld *yw)
{
    if (yw && yw->_userRobo && yw->_userRobo->_owner >= 1 &&
        yw->_userRobo->_owner <= 6)
    {
        return yw->GetColor(yw->_userRobo->_owner);
    }

    return GFX::Engine.Color(210, 210, 195);
}

void NC_STACK_ypaworld::NetSendExitMsg(uint8_t normExit)
{
    uamessage_exit exMsg;
    exMsg.msgID = UAMSG_EXIT;
    exMsg.owner = _GameShell->netPlayerOwner;
    exMsg.norm = normExit;

    NetBroadcastMessage(&exMsg, sizeof(exMsg), true);

    _GameShell->sentAQ = false;
}
