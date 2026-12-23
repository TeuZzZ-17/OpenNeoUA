// Game shell: creation of the video (options) controls.
#include <inttypes.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include "common/includes.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "nucleus/loaders.h"
#include "gui/button.h"
#include "nucleus/amesh.h"
#include "gui/font.h"
#include "game/yparobo.h"
#include "platform/windp.h"
#include "platform/wav.h"
#include "game/yw_net.h"
#include "gui/uacommon.h"
#include "gui/root.h"
#include "gui/uamsgbox.h"
#include "common/env.h"
#include "system/inivals.h"
#include "system/gametime.h"
#include "system/framepacer.h"
#include "system/system.h"
#include "locale/locale.h"
#include "common/utils.h"
#include "common/crashdiag.h"
#include "world/energyfx.h"
#include "world/tools.h"
#include "game/yw_impl.h"
#include "game/database_session.h"

//Controls creation methods
// Renderer in use, shown read-only in Options and in Advanced Graphics Settings.
std::string RendererNotice()
{
    std::string api = GFX::Engine.GpuApi();
    if ( !api.empty() )
        api[0] = (char)toupper((unsigned char)api[0]);
    std::string notice = "Renderer: " + api + " (SDL_GPU)  -  " + GFX::Engine.GpuRenderer();
    if ( GFX::Engine.GpuIsIntegrated() )
        notice += "  (integrated)";
    return notice;
}

bool NC_STACK_ypaworld::CreateVideoControls()
{
    int menuWidth = _screenSize.x * 0.7;
    int posLeftPaddingX = (_screenSize.x - menuWidth) / 2;

    // This screen has 18 rows. Where the last one would touch the bottom
    // buttons (480 lines), they go one row lower here.
    const int rowHeight = _fontH + vertMenuSpace;
    const int optionsButtonsY = std::max(bottomButtonsY, 18 * rowHeight);

    int v261 = 0;
    int v3 = 0;

    const std::vector<GFX::TGFXDeviceInfo> &devices = GFX::Engine.GetDevices();

    for ( const GFX::TGFXDeviceInfo &dev : devices )
    {
        if ( dev.isCurrent )
        {
            _GameShell->win3d_guid = dev.guid ;

            if ( !StriCmp(dev.name, "software") )
                _GameShell->win3d_name = Locale::Text::Advanced(Locale::ADV_SOFTWARE);
            else
                _GameShell->win3d_name = dev.name;

            v3 = v261;
            break;
        }
        v261++;
    }

    int v294 = menuWidth - 3 * buttonsSpace - _fontVBScrollW;
    int v94 = (menuWidth - 3 * buttonsSpace - _fontVBScrollW) * 0.6;

    GuiList::tInit args;
    args = GuiList::tInit();
    args.resizeable = false;
    args.numEntries = GFX::GFXEngine::Instance.GetAvailableModes().size();
    args.shownEntries = 4;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 4;
    args.withIcon = false;
    args.entryHeight = _fontH;
    args.entryWidth = v94;
    args.enabled = true;
    args.vborder = _fontBorderH;
    args.instantInput = true;
    args.keyboardInput = true;

    args.wheelScroll = true;

    if ( !_GameShell->video_listvw.Init(this, args) )
    {
        ypa_log_out("Unable to create Game-Video-Menu\n");
        return false;
    }

    args = GuiList::tInit();
    args.resizeable = false;
    args.numEntries = devices.size();
    args.shownEntries = 4;
    args.firstShownEntry = 0;
    args.selectedEntry = v3;
    args.maxShownEntries = 4;
    args.withIcon = false;
    args.entryHeight = _fontH;
    args.entryWidth = v94;
    args.enabled = true;
    args.vborder = _fontBorderH;
    args.instantInput = true;
    args.keyboardInput = true;

    args.wheelScroll = true;

    if ( !_GameShell->d3d_listvw.Init(this, args) )
    {
        ypa_log_out("Unable to create D3D-Menu\n");
        return false;
    }

    _GameShell->video_button = Nucleus::CInit<NC_STACK_button>({
        {NC_STACK_button::BTN_ATT_X, (int32_t)posLeftPaddingX},
        {NC_STACK_button::BTN_ATT_Y, (int32_t)scaledFontHeight},
        {NC_STACK_button::BTN_ATT_W, (int32_t)(_screenSize.x - posLeftPaddingX)},
        {NC_STACK_button::BTN_ATT_H, (int32_t)(_screenSize.y - scaledFontHeight)}});

    if ( !_GameShell->video_button )
    {
        ypa_log_out("Unable to create Video-Button\n");
        return false;
    }

    int v98 = v294 * 0.4;
    int v99 = posLeftPaddingX + buttonsSpace + v98;

    _GameShell->video_listvw.x = v99;
    _GameShell->video_listvw.y = 3 * vertMenuSpace + 3 * _fontH + scaledFontHeight; // Opens below Interface Resolution (row 2).

    _GameShell->d3d_listvw.x = v99;
    _GameShell->d3d_listvw.y = 7 * vertMenuSpace + 7 * _fontH + scaledFontHeight;

    int v70 = 0;
    NC_STACK_button::button_64_arg btn_64arg;

    v70 = 0;

    // OpenNeoUA: read-only notice of the renderer in use, in the empty row above
    // Interface Resolution (the legacy title rows are hidden).
    {
        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = 0;
        btn_64arg.ypos = 0;
        btn_64arg.width = menuWidth;
        btn_64arg.caption = RendererNotice();
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.flags = NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
        btn_64arg.button_id = 2;
        btn_64arg.txt_r = _iniColors[68].r;
        btn_64arg.txt_g = _iniColors[68].g;
        btn_64arg.txt_b = _iniColors[68].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
            ypa_log_out("Unable to add renderer notice\n");
    }

    btn_64arg.tileset_down = 16;
    btn_64arg.tileset_up = 16;
    btn_64arg.field_3A = 16;
    btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
    btn_64arg.xpos = 0;
    btn_64arg.ypos = 0;
    btn_64arg.width = menuWidth;
    btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_TITLE);
    btn_64arg.caption2.clear();
    btn_64arg.downCode = 0;
    btn_64arg.upCode = 0;
    btn_64arg.pressedCode = 0;
    btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
    btn_64arg.button_id = 1168;
    btn_64arg.txt_r = _iniColors[68].r;
    btn_64arg.txt_g = _iniColors[68].g;
    btn_64arg.txt_b = _iniColors[68].b;

    if ( true ) // OpenNeoUA: legacy Options title hidden; the screen content is self-explanatory.
    {
        btn_64arg.xpos = 0;
        btn_64arg.ypos = vertMenuSpace + _fontH;
        btn_64arg.width = menuWidth;
        btn_64arg.caption.clear();
        btn_64arg.caption2.clear();
        btn_64arg.button_id = 1169;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( true ) // OpenNeoUA: legacy Options helper line hidden; Help button is removed.
        {
            btn_64arg.xpos = 0;
            btn_64arg.ypos = 2 * (_fontH + vertMenuSpace);
            btn_64arg.width = menuWidth;
            btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_TXT3);
            btn_64arg.button_id = 1170;
            btn_64arg.caption2.clear();

            if ( true ) // OpenNeoUA: legacy instruction line 2 hidden (mentioned the removed Direct3D selector)
            {
                btn_64arg.xpos = 0;
                btn_64arg.width = menuWidth;
                btn_64arg.ypos = 3 * (_fontH + vertMenuSpace);
                btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_TXT4);
                btn_64arg.caption2.clear();
                btn_64arg.button_id = 1171;

                if ( true ) // OpenNeoUA: legacy instruction line 3 hidden
                {
                    btn_64arg.tileset_down = 16;
                    btn_64arg.tileset_up = 16;
                    btn_64arg.field_3A = 16;
                    btn_64arg.xpos = 0;
                    btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                    btn_64arg.ypos = 2 * (_fontH + vertMenuSpace); // Interface Resolution appears above Blending.
                    btn_64arg.width = v98;
                    btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_INTERFACE_RESOLUTION);
                    btn_64arg.caption2.clear();
                    btn_64arg.downCode = 0;
                    btn_64arg.upCode = 0;
                    btn_64arg.pressedCode = 0;
                    btn_64arg.button_id = 2;
                    btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_TEXT;
                    btn_64arg.txt_r = _iniColors[60].r;
                    btn_64arg.txt_g = _iniColors[60].g;
                    btn_64arg.txt_b = _iniColors[60].b;

                    if ( _GameShell->video_button->Add(&btn_64arg) )
                    {
                        btn_64arg.tileset_down = 19;
                        btn_64arg.field_3A = 30;
                        btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                        btn_64arg.caption = _gfxMode.name;
                        btn_64arg.caption2.clear();
                        btn_64arg.pressedCode = 0;
                        btn_64arg.tileset_up = 18;
                        btn_64arg.downCode = 1100;
                        btn_64arg.button_id = 1156;
                        btn_64arg.xpos = buttonsSpace + v294 * 0.4;
                        btn_64arg.upCode = 1101;
                        btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
                        btn_64arg.width = v294 * 0.6;
                        btn_64arg.txt_r = _iniColors[68].r;
                        btn_64arg.txt_g = _iniColors[68].g;
                        btn_64arg.txt_b = _iniColors[68].b;

                        if ( _GameShell->video_button->Add(&btn_64arg) )
                        {
                            btn_64arg.tileset_down = 16;
                            btn_64arg.tileset_up = 16;
                            btn_64arg.field_3A = 16;
                            btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                            btn_64arg.xpos = 0;
                            btn_64arg.ypos = 2 * (3 * (vertMenuSpace + _fontH));
                            btn_64arg.width = v294 * 0.4;
                            btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_SEL3D);
                            btn_64arg.caption2.clear();
                            btn_64arg.downCode = 0;
                            btn_64arg.upCode = 0;
                            btn_64arg.pressedCode = 0;
                            btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_TEXT;
                            btn_64arg.button_id = 2;
                            btn_64arg.txt_r = _iniColors[60].r;
                            btn_64arg.txt_g = _iniColors[60].g;
                            btn_64arg.txt_b = _iniColors[60].b;

                            if ( true ) // OpenNeoUA: 3D device label hidden from Options UI (device still chosen from NUCLEUS.INI / auto)
                            {
                                btn_64arg.width = v294 * 0.6;
                                btn_64arg.tileset_down = 19;
                                btn_64arg.field_3A = 30;
                                btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                btn_64arg.downCode = 1134;
                                btn_64arg.upCode = 1135;
                                btn_64arg.tileset_up = 18;
                                btn_64arg.caption2.clear();
                                btn_64arg.pressedCode = 0;
                                btn_64arg.xpos = buttonsSpace + v294 * 0.4;
                                btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
                                btn_64arg.caption = _GameShell->win3d_name;
                                btn_64arg.button_id = 1172;
                                btn_64arg.txt_r = _iniColors[68].r;
                                btn_64arg.txt_g = _iniColors[68].g;
                                btn_64arg.txt_b = _iniColors[68].b;

                                if ( true ) // OpenNeoUA: 3D device selector hidden from Options UI (renderer = the SDL_GPU device in use)
                                {
                                    int v117 = dword_5A50B2 - 6 * buttonsSpace - 2 * checkBoxWidth;

                                    btn_64arg.tileset_down = 19;
                                    btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                    btn_64arg.tileset_up = 18;
                                    btn_64arg.field_3A = 30;
                                    btn_64arg.xpos = 0;
                                    btn_64arg.caption = "g";
                                    btn_64arg.caption2 = "g";
                                    btn_64arg.downCode = 1102;
                                    btn_64arg.width = checkBoxWidth;
                                    btn_64arg.upCode = 1103;
                                    btn_64arg.ypos = 6 * (vertMenuSpace + _fontH);
                                    btn_64arg.pressedCode = 0;
                                    btn_64arg.flags = 0;
                                    btn_64arg.button_id = 1157;

                                    if ( true ) // OpenNeoUA: Horizon Depth checkbox hidden (gfx FARVIEW still read from NUCLEUS.INI)
                                    {
                                        int v120 = v117 / 2;

                                        btn_64arg.tileset_down = 16;
                                        btn_64arg.tileset_up = 16;
                                        btn_64arg.field_3A = 16;
                                        btn_64arg.xpos = checkBoxWidth + buttonsSpace;
                                        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                        btn_64arg.width = v120;
                                        btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_FARVIEW);
                                        btn_64arg.caption2.clear();
                                        btn_64arg.downCode = 0;
                                        btn_64arg.upCode = 0;
                                        btn_64arg.pressedCode = 0;
                                        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
                                        btn_64arg.button_id = 2;
                                        btn_64arg.txt_r = _iniColors[60].r;
                                        btn_64arg.txt_g = _iniColors[60].g;
                                        btn_64arg.txt_b = _iniColors[60].b;

                                        if ( true ) // OpenNeoUA: Horizon Depth label hidden
                                        {
                                            btn_64arg.tileset_down = 19;
                                            btn_64arg.tileset_up = 18;
                                            btn_64arg.width = checkBoxWidth;
                                            btn_64arg.caption = "g";
                                            btn_64arg.caption2 = "g";
                                            btn_64arg.field_3A = 30;
                                            btn_64arg.upCode = 1107;
                                            btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                            btn_64arg.downCode = 1106;
                                            btn_64arg.xpos = 0; // OpenNeoUA repack: Sky -> left column, row 9
                                            btn_64arg.ypos = 9 * (vertMenuSpace + _fontH);
                                            btn_64arg.pressedCode = 0;
                                            btn_64arg.flags = 0;
                                            btn_64arg.button_id = 1160;

                                            if ( _GameShell->video_button->Add(&btn_64arg) )
                                            {
                                                btn_64arg.tileset_down = 16;
                                                btn_64arg.tileset_up = 16;
                                                btn_64arg.field_3A = 16;
                                                btn_64arg.width = v120;
                                                btn_64arg.xpos = checkBoxWidth + buttonsSpace; // OpenNeoUA repack: Sky label -> left column
                                                btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_SKY);
                                                btn_64arg.caption2.clear();
                                                btn_64arg.downCode = 0;
                                                btn_64arg.upCode = 0;
                                                btn_64arg.pressedCode = 0;
                                                btn_64arg.button_id = 2;
                                                btn_64arg.flags = NC_STACK_button::FLAG_TEXT;

                                                if ( _GameShell->video_button->Add(&btn_64arg) )
                                                {
                                                    btn_64arg.tileset_down = 19;
                                                    btn_64arg.tileset_up = 18;
                                                    btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                                    btn_64arg.xpos = 0;
                                                    btn_64arg.field_3A = 30;
                                                    btn_64arg.width = checkBoxWidth;
                                                    btn_64arg.caption = "g";
                                                    btn_64arg.caption2 = "g";
                                                    btn_64arg.pressedCode = 0;
                                                    btn_64arg.ypos = 7 * (_fontH + vertMenuSpace);
                                                    btn_64arg.downCode = 1132;
                                                    btn_64arg.upCode = 1133;
                                                    btn_64arg.button_id = 1165;
                                                    btn_64arg.flags = 0;

                                                    if ( true ) // OpenNeoUA: Software Cursor checkbox hidden (gfx SOFTMOUSE still read from NUCLEUS.INI)
                                                    {
                                                        btn_64arg.tileset_down = 16;
                                                        btn_64arg.tileset_up = 16;
                                                        btn_64arg.field_3A = 16;
                                                        btn_64arg.width = v120;
                                                        btn_64arg.xpos = checkBoxWidth + buttonsSpace;
                                                        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                        btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_SWMOUSE);
                                                        btn_64arg.caption2.clear();
                                                        btn_64arg.downCode = 0;
                                                        btn_64arg.upCode = 0;
                                                        btn_64arg.pressedCode = 0;
                                                        btn_64arg.button_id = 2;
                                                        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;

                                                        if ( true ) // OpenNeoUA: Software Cursor label hidden
                                                        {
                                                            btn_64arg.width = checkBoxWidth;
                                                            btn_64arg.tileset_down = 19;
                                                            btn_64arg.tileset_up = 18;
                                                            btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                                            btn_64arg.field_3A = 30;
                                                            btn_64arg.downCode = 1130;
                                                            btn_64arg.pressedCode = 0;
                                                            btn_64arg.flags = 0;
                                                            btn_64arg.caption = "g";
                                                            btn_64arg.caption2 = "g";
                                                            btn_64arg.upCode = 1131;
                                                            btn_64arg.button_id = 1166;
                                                            btn_64arg.xpos = 0; // OpenNeoUA repack: Windowed -> row 8
                                                            btn_64arg.ypos = 8 * (vertMenuSpace + _fontH);

                                                            if ( _GameShell->video_button->Add(&btn_64arg) )
                                                            {
                                                                btn_64arg.tileset_down = 16;
                                                                btn_64arg.tileset_up = 16;
                                                                btn_64arg.field_3A = 16;
                                                                btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                btn_64arg.xpos = checkBoxWidth + buttonsSpace;
                                                                btn_64arg.ypos = 8 * (vertMenuSpace + _fontH);
                                                                btn_64arg.width = v120;
                                                                btn_64arg.caption = Locale::Text::Advanced(Locale::ADV_WINDOWEDMODE);
                                                                btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
                                                                btn_64arg.caption2.clear();
                                                                btn_64arg.downCode = 0;
                                                                btn_64arg.upCode = 0;
                                                                btn_64arg.pressedCode = 0;
                                                                btn_64arg.button_id = 2;

                                                                if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                {
                                                                    btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                    btn_64arg.xpos = checkBoxWidth + buttonsSpace;
                                                                    btn_64arg.ypos = 7 * (vertMenuSpace + _fontH);
                                                                    btn_64arg.width = v120;
                                                                    btn_64arg.caption = Locale::Text::Advanced(Locale::ADV_USE16BIT);
                                                                    btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
                                                                    btn_64arg.caption2.clear();
                                                                    btn_64arg.downCode = 0;
                                                                    btn_64arg.upCode = 0;
                                                                    btn_64arg.pressedCode = 0;
                                                                    btn_64arg.button_id = 0;

                                                                    if ( true ) // OpenNeoUA: 16-Bit Textures label hidden (gfx 16BITTEXTURE still read from NUCLEUS.INI)
                                                                    {
                                                                        btn_64arg.width = checkBoxWidth;
                                                                        btn_64arg.tileset_down = 19;
                                                                        btn_64arg.tileset_up = 18;
                                                                        btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                                                        btn_64arg.pressedCode = 0;
                                                                        btn_64arg.flags = 0;
                                                                        btn_64arg.field_3A = 30;
                                                                        btn_64arg.xpos = 0;
                                                                        btn_64arg.button_id = 1150;
                                                                        btn_64arg.caption = "g";
                                                                        btn_64arg.caption2 = "g";
                                                                        btn_64arg.downCode = 1113;
                                                                        btn_64arg.upCode = 1114;

                                                                        if ( true ) // OpenNeoUA: 16-Bit Textures checkbox hidden
                                                                        {
                                                                            btn_64arg.tileset_down = 16;
                                                                            btn_64arg.tileset_up = 16;
                                                                            btn_64arg.field_3A = 16;
                                                                            btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                            btn_64arg.xpos = checkBoxWidth + buttonsSpace; // OpenNeoUA repack: Music label -> left column, row 10
                                                                            btn_64arg.ypos = 10 * (vertMenuSpace + _fontH);
                                                                            btn_64arg.width = v120;
                                                                            btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_ENCDAUD);
                                                                            btn_64arg.caption2.clear();
                                                                            btn_64arg.downCode = 0;
                                                                            btn_64arg.upCode = 0;
                                                                            btn_64arg.pressedCode = 0;
                                                                            btn_64arg.button_id = 0;
                                                                            btn_64arg.flags = NC_STACK_button::FLAG_TEXT;

                                                                            if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                            {
                                                                                btn_64arg.width = checkBoxWidth;
                                                                                btn_64arg.tileset_down = 19;
                                                                                btn_64arg.tileset_up = 18;
                                                                                btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                                                                btn_64arg.field_3A = 30;
                                                                                btn_64arg.downCode = 1128;
                                                                                btn_64arg.pressedCode = 0;
                                                                                btn_64arg.flags = 0;
                                                                                btn_64arg.caption = "g";
                                                                                btn_64arg.caption2 = "g";
                                                                                btn_64arg.upCode = 1129;
                                                                                btn_64arg.button_id = 1164;
                                                                                btn_64arg.xpos = 0; // OpenNeoUA repack: Music checkbox -> left column, row 11

                                                                                if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                {
                                                                                    btn_64arg.tileset_down = 19;
                                                                                    btn_64arg.field_3A = 30;
                                                                                    btn_64arg.tileset_up = 18;
                                                                                    btn_64arg.xpos = 0;
                                                                                    btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                                                                    btn_64arg.width = checkBoxWidth;
                                                                                    btn_64arg.caption = "g";
                                                                                    btn_64arg.caption2 = "g";
                                                                                    btn_64arg.ypos = 8 * (vertMenuSpace + _fontH);
                                                                                    btn_64arg.downCode = 1126;
                                                                                    btn_64arg.pressedCode = 0;
                                                                                    btn_64arg.button_id = 1163;
                                                                                    btn_64arg.upCode = 1127;
                                                                                    btn_64arg.flags = 0;

                                                                                    if ( true ) // OpenNeoUA: Enemy Indicators checkbox hidden (enemyIndicator still read from NUCLEUS.INI)
                                                                                    {
                                                                                        btn_64arg.tileset_down = 16;
                                                                                        btn_64arg.tileset_up = 16;
                                                                                        btn_64arg.field_3A = 16;
                                                                                        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                        btn_64arg.xpos = checkBoxWidth + buttonsSpace;
                                                                                        btn_64arg.width = v120 - checkBoxWidth;
                                                                                        btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_ENMYINDIC);
                                                                                        btn_64arg.caption2.clear();
                                                                                        btn_64arg.downCode = 0;
                                                                                        btn_64arg.upCode = 0;
                                                                                        btn_64arg.pressedCode = 0;
                                                                                        btn_64arg.button_id = 0;
                                                                                        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;

                                                                                        if ( true ) // OpenNeoUA: Enemy Indicators label hidden
                                                                                        {
                                                                                            btn_64arg.width = checkBoxWidth;
                                                                                            btn_64arg.tileset_down = 19;
                                                                                            btn_64arg.tileset_up = 18;
                                                                                            btn_64arg.field_3A = 30;
                                                                                            btn_64arg.xpos = 3 * buttonsSpace + checkBoxWidth + v120; // OpenNeoUA repack: Host Station AI -> right column, row 10
                                                                                            btn_64arg.ypos = 10 * (vertMenuSpace + _fontH);
                                                                                            btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                                                                            btn_64arg.pressedCode = 0;
                                                                                            btn_64arg.flags = 0;
                                                                                            btn_64arg.caption = "g";
                                                                                            btn_64arg.caption2 = "g";
                                                                                            btn_64arg.downCode = 1137;
                                                                                            btn_64arg.upCode = 1138;
                                                                                            btn_64arg.button_id = 1174;

                                                                                            if ( !_GameShell->video_button->Add(&btn_64arg) )
                                                                                            {
                                                                                                ypa_log_out("Unable to add player Host Station AI behavior checkbox\n");
                                                                                                return false;
                                                                                            }

                                                                                            btn_64arg.tileset_down = 16;
                                                                                            btn_64arg.tileset_up = 16;
                                                                                            btn_64arg.field_3A = 16;
                                                                                            btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                            btn_64arg.xpos = 4 * buttonsSpace + v120 + 2 * checkBoxWidth; // OpenNeoUA repack: Host Station AI label -> right column
                                                                                            btn_64arg.width = v120;
                                                                                            btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_HOSTSTATIONAI);
                                                                                            btn_64arg.caption2.clear();
                                                                                            btn_64arg.downCode = 0;
                                                                                            btn_64arg.upCode = 0;
                                                                                            btn_64arg.pressedCode = 0;
                                                                                            btn_64arg.button_id = 0;
                                                                                            btn_64arg.flags = NC_STACK_button::FLAG_TEXT;

                                                                                            if ( !_GameShell->video_button->Add(&btn_64arg) )
                                                                                            {
                                                                                                ypa_log_out("Unable to add player Host Station AI behavior label\n");
                                                                                                return false;
                                                                                            }

                                                                                            btn_64arg.width = checkBoxWidth;
                                                                                            btn_64arg.tileset_down = 19;
                                                                                            btn_64arg.tileset_up = 18;
                                                                                            btn_64arg.field_3A = 30;
                                                                                            btn_64arg.xpos = 0; // OpenNeoUA repack: Spectator Mode -> left column, row 11
                                                                                            btn_64arg.ypos = 11 * (vertMenuSpace + _fontH);
                                                                                            btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                                                                            btn_64arg.pressedCode = 0;
                                                                                            btn_64arg.flags = 0;
                                                                                            btn_64arg.caption = "g";
                                                                                            btn_64arg.caption2 = "g";
                                                                                            btn_64arg.downCode = 1139;
                                                                                            btn_64arg.upCode = 1140;
                                                                                            btn_64arg.button_id = 1175;

                                                                                            if ( !_GameShell->video_button->Add(&btn_64arg) )
                                                                                            {
                                                                                                ypa_log_out("Unable to add spectator mode checkbox\n");
                                                                                                return false;
                                                                                            }

                                                                                            btn_64arg.tileset_down = 16;
                                                                                            btn_64arg.tileset_up = 16;
                                                                                            btn_64arg.field_3A = 16;
                                                                                            btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                            btn_64arg.xpos = checkBoxWidth + buttonsSpace; // OpenNeoUA repack: Spectator Mode label -> left column
                                                                                            btn_64arg.width = v120;
                                                                                            btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_SPECTATORMODE);
                                                                                            btn_64arg.caption2.clear();
                                                                                            btn_64arg.downCode = 0;
                                                                                            btn_64arg.upCode = 0;
                                                                                            btn_64arg.pressedCode = 0;
                                                                                            btn_64arg.button_id = 1175;
                                                                                            btn_64arg.flags = NC_STACK_button::FLAG_TEXT;

                                                                                            if ( !_GameShell->video_button->Add(&btn_64arg) )
                                                                                            {
                                                                                                ypa_log_out("Unable to add spectator mode label\n");
                                                                                                return false;
                                                                                            }

                                                                                            // OpenNeoUA: profile-saved Retro Interface checkbox.
                                                                                            // Checked = Retro/nearest; unchecked = Smooth/linear.
                                                                                            // It shares row 13 with Spectator Mode and uses the free right column.
                                                                                            btn_64arg.width = checkBoxWidth;
                                                                                            btn_64arg.tileset_down = 19;
                                                                                            btn_64arg.tileset_up = 18;
                                                                                            btn_64arg.field_3A = 30;
                                                                                                    btn_64arg.xpos = 3 * buttonsSpace + checkBoxWidth + v120;
                                                                                                    btn_64arg.ypos = 8 * (vertMenuSpace + _fontH);
                                                                                            btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                                                                            btn_64arg.pressedCode = 0;
                                                                                            btn_64arg.flags = 0;
                                                                                            btn_64arg.caption = "g";
                                                                                            btn_64arg.caption2 = "g";
                                                                                            btn_64arg.downCode = 1314;
                                                                                            btn_64arg.upCode = 1315;
                                                                                            btn_64arg.button_id = 1189;

                                                                                            if ( !_GameShell->video_button->Add(&btn_64arg) )
                                                                                            {
                                                                                                ypa_log_out("Unable to add Retro Interface checkbox\n");
                                                                                                return false;
                                                                                            }

                                                                                            btn_64arg.tileset_down = 16;
                                                                                            btn_64arg.tileset_up = 16;
                                                                                            btn_64arg.field_3A = 16;
                                                                                            btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                            btn_64arg.xpos = 4 * buttonsSpace + v120 + 2 * checkBoxWidth;
                                                                                            btn_64arg.width = v120;
                                                                                            btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_RETRO_INTERFACE);
                                                                                            btn_64arg.caption2.clear();
                                                                                            btn_64arg.downCode = 0;
                                                                                            btn_64arg.upCode = 0;
                                                                                            btn_64arg.pressedCode = 0;
                                                                                            btn_64arg.button_id = 0;
                                                                                            btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
                                                                                            btn_64arg.txt_r = _iniColors[60].r;
                                                                                            btn_64arg.txt_g = _iniColors[60].g;
                                                                                            btn_64arg.txt_b = _iniColors[60].b;

                                                                                            if ( !_GameShell->video_button->Add(&btn_64arg) )
                                                                                            {
                                                                                                ypa_log_out("Unable to add Retro Interface label\n");
                                                                                                return false;
                                                                                            }

                                                                                            btn_64arg.ypos = 8 * (_fontH + vertMenuSpace);
                                                                                            btn_64arg.tileset_down = 16;
                                                                                            btn_64arg.tileset_up = 16;
                                                                                            btn_64arg.field_3A = 16;
                                                                                            btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                            btn_64arg.xpos = v120 + 2 * checkBoxWidth + 4 * buttonsSpace;
                                                                                            btn_64arg.width = v120;
                                                                                            btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_INVERT);
                                                                                            btn_64arg.caption2.clear();
                                                                                            btn_64arg.downCode = 0;
                                                                                            btn_64arg.upCode = 0;
                                                                                            btn_64arg.pressedCode = 0;
                                                                                            btn_64arg.button_id = 0;
                                                                                            btn_64arg.flags = NC_STACK_button::FLAG_TEXT;

                                                                                            if ( true ) // OpenNeoUA: Stereo Reverse label hidden (SF_INVERTLR still read from NUCLEUS.INI)
                                                                                            {
                                                                                                btn_64arg.width = checkBoxWidth;
                                                                                                btn_64arg.tileset_down = 19;
                                                                                                btn_64arg.tileset_up = 18;
                                                                                                btn_64arg.pressedCode = 0;
                                                                                                btn_64arg.flags = 0;
                                                                                                btn_64arg.caption = "g";
                                                                                                btn_64arg.caption2 = "g";
                                                                                                btn_64arg.field_3A = 30;
                                                                                                btn_64arg.button_id = 1151;
                                                                                                btn_64arg.xpos = 3 * buttonsSpace + checkBoxWidth + v120;
                                                                                                btn_64arg.downCode = 1112;
                                                                                                btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                                                                                btn_64arg.upCode = 1111;

                                                                                                if ( true ) // OpenNeoUA: Stereo Reverse checkbox hidden
                                                                                                {
                                                                                                    btn_64arg.tileset_down = 16;
                                                                                                    btn_64arg.tileset_up = 16;
                                                                                                    btn_64arg.field_3A = 16;
                                                                                                    btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                                    btn_64arg.xpos = 0;
                                                                                                btn_64arg.ypos = 13 * (vertMenuSpace + _fontH); // OpenNeoUA repack: Explosion Effects row 13
                                                                                                    btn_64arg.width = (dword_5A50B2 - 5 * buttonsSpace) * 0.3;
                                                                                                    btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_DESTRFX);
                                                                                                    btn_64arg.caption2.clear();
                                                                                                    btn_64arg.downCode = 0;
                                                                                                    btn_64arg.upCode = 0;
                                                                                                    btn_64arg.pressedCode = 0;
                                                                                                    btn_64arg.button_id = 2;
                                                                                                    btn_64arg.flags = NC_STACK_button::FLAG_TEXT;

                                                                                                    if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                                    {
                                                                                                        NC_STACK_button::Slider v225;

                                                                                                        v225.value = 8;
                                                                                                        v225.max = 16;
                                                                                                        v225.min = 0;

                                                                                                        btn_64arg.caption2.clear();
                                                                                                        btn_64arg.tileset_down = 18;
                                                                                                        btn_64arg.tileset_up = 18;
                                                                                                        btn_64arg.field_3A = 30;
                                                                                                        btn_64arg.button_type = NC_STACK_button::TYPE_SLIDER;
                                                                                                        btn_64arg.pressedCode = 1110;
                                                                                                        btn_64arg.button_id = 1159;
                                                                                                        btn_64arg.xpos = buttonsSpace + (dword_5A50B2 - 5 * buttonsSpace) * 0.3;
                                                                                                        btn_64arg.caption = " ";
                                                                                                        btn_64arg.downCode = 1108;
                                                                                                        btn_64arg.flags = 0;
                                                                                                        btn_64arg.field_34 = &v225;
                                                                                                        btn_64arg.upCode = 1109;
                                                                                                        btn_64arg.width = (dword_5A50B2 - 5 * buttonsSpace) * 0.55;

                                                                                                        if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                                        {
                                                                                                            btn_64arg.tileset_down = 16;
                                                                                                            btn_64arg.tileset_up = 16;
                                                                                                            btn_64arg.field_3A = 16;
                                                                                                            btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                                            btn_64arg.caption2.clear();
                                                                                                            btn_64arg.xpos = buttonsSpace + (dword_5A50B2 - 5 * buttonsSpace) * 0.85;
                                                                                                            btn_64arg.downCode = 0;
                                                                                                            btn_64arg.upCode = 0;
                                                                                                            btn_64arg.pressedCode = 0;
                                                                                                            btn_64arg.width = (dword_5A50B2 - 5 * buttonsSpace) * 0.15;
                                                                                                            btn_64arg.button_id = 1158;
                                                                                                            btn_64arg.caption = " 4";
                                                                                                            btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;

                                                                                                            if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                                            {
                                                                                                                btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                                                btn_64arg.xpos = 0;
                                                                                                                btn_64arg.ypos = 14 * (vertMenuSpace + _fontH); // OpenNeoUA repack: Sound Volume row 14
                                                                                                                btn_64arg.width = (dword_5A50B2 - 5 * buttonsSpace) * 0.3;
                                                                                                                btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_FXVOL);
                                                                                                                btn_64arg.caption2.clear();
                                                                                                                btn_64arg.downCode = 0;
                                                                                                                btn_64arg.upCode = 0;
                                                                                                                btn_64arg.pressedCode = 0;
                                                                                                                btn_64arg.button_id = 2;
                                                                                                                btn_64arg.flags = NC_STACK_button::FLAG_TEXT;

                                                                                                                if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                                                {
                                                                                                                    btn_64arg.width = (dword_5A50B2 - 5 * buttonsSpace) * 0.55;

                                                                                                                    v225.min = 1;
                                                                                                                    v225.max = 127;
                                                                                                                    v225.value = 100;

                                                                                                                    btn_64arg.field_3A = 30;
                                                                                                                    btn_64arg.tileset_down = 18;
                                                                                                                    btn_64arg.tileset_up = 18;
                                                                                                                    btn_64arg.button_type = NC_STACK_button::TYPE_SLIDER;
                                                                                                                    btn_64arg.caption2.clear();
                                                                                                                    btn_64arg.button_id = 1152;
                                                                                                                    btn_64arg.xpos = buttonsSpace + (dword_5A50B2 - 5 * buttonsSpace) * 0.3;
                                                                                                                    btn_64arg.caption = " ";
                                                                                                                    btn_64arg.downCode = 1115;
                                                                                                                    btn_64arg.upCode = 1117;
                                                                                                                    btn_64arg.field_34 = &v225;
                                                                                                                    btn_64arg.pressedCode = 1116;
                                                                                                                    btn_64arg.flags = 0;

                                                                                                                    if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                                                    {
                                                                                                                        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                                                        btn_64arg.tileset_down = 16;
                                                                                                                        btn_64arg.tileset_up = 16;
                                                                                                                        btn_64arg.field_3A = 16;
                                                                                                                        btn_64arg.caption = "4";
                                                                                                                        btn_64arg.button_id = 1153;
                                                                                                                        btn_64arg.caption2.clear();
                                                                                                                        btn_64arg.xpos = (2 * buttonsSpace) + (dword_5A50B2 - 5 * buttonsSpace) * 0.85;
                                                                                                                        btn_64arg.width = (dword_5A50B2 - 5 * buttonsSpace) * 0.15;
                                                                                                                        btn_64arg.downCode = 0;
                                                                                                                        btn_64arg.flags = NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
                                                                                                                        btn_64arg.upCode = 0;
                                                                                                                        btn_64arg.pressedCode = 0;

                                                                                                                        if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                                                        {
                                                                                                                            btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                                                            btn_64arg.xpos = 0;
                                                                                                                            btn_64arg.width = (dword_5A50B2 - 5 * buttonsSpace) * 0.3;
                                                                                                                            btn_64arg.ypos = 15 * (vertMenuSpace + _fontH); // OpenNeoUA repack: Music Volume row 15
                                                                                                                            btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_S_CDVOL);
                                                                                                                            btn_64arg.caption2.clear();
                                                                                                                            btn_64arg.downCode = 0;
                                                                                                                            btn_64arg.upCode = 0;
                                                                                                                            btn_64arg.pressedCode = 0;
                                                                                                                            btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
                                                                                                                            btn_64arg.button_id = 2;

                                                                                                                            if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                                                            {
                                                                                                                                btn_64arg.width = (dword_5A50B2 - 5 * buttonsSpace) * 0.55;
                                                                                                                                v225.min = 1;
                                                                                                                                v225.max = 127;
                                                                                                                                v225.value = 100;

                                                                                                                                btn_64arg.tileset_down = 18;
                                                                                                                                btn_64arg.tileset_up = 18;
                                                                                                                                btn_64arg.upCode = 1120;
                                                                                                                                btn_64arg.field_3A = 30;
                                                                                                                                btn_64arg.button_type = NC_STACK_button::TYPE_SLIDER;
                                                                                                                                btn_64arg.caption2.clear();
                                                                                                                                btn_64arg.downCode = 1118;
                                                                                                                                btn_64arg.xpos = buttonsSpace + (dword_5A50B2 - 5 * buttonsSpace) * 0.3;
                                                                                                                                btn_64arg.caption = " ";
                                                                                                                                btn_64arg.pressedCode = 1119;
                                                                                                                                btn_64arg.field_34 = &v225;
                                                                                                                                btn_64arg.flags = 0;
                                                                                                                                btn_64arg.button_id = 1154;

                                                                                                                                if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                                                                {
                                                                                                                                    btn_64arg.tileset_down = 16;
                                                                                                                                    btn_64arg.tileset_up = 16;
                                                                                                                                    btn_64arg.field_3A = 16;
                                                                                                                                    btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                                                                    btn_64arg.caption = "4";
                                                                                                                                    btn_64arg.caption2.clear();
                                                                                                                                    btn_64arg.downCode = 0;
                                                                                                                                    btn_64arg.upCode = 0;
                                                                                                                                    btn_64arg.pressedCode = 0;
                                                                                                                                    btn_64arg.xpos = (2 * buttonsSpace) + (dword_5A50B2 - 5 * buttonsSpace) * 0.85;
                                                                                                                                    btn_64arg.width = (dword_5A50B2 - 5 * buttonsSpace) * 0.15;
                                                                                                                                    btn_64arg.button_id = 1155;
                                                                                                                                    btn_64arg.flags = NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;

                                                                                                                                    if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                                                                    {
                                                                                                                                        btn_64arg.tileset_up = 18;
                                                                                                                                        btn_64arg.field_3A = 30;
                                                                                                                                        btn_64arg.button_type = NC_STACK_button::TYPE_BUTTON;
                                                                                                                                        const int optionsActionButtonWidth = (menuWidth - 3 * buttonsSpace) / 4;
                                                                                                                                        const int optionsActionButtonStep = optionsActionButtonWidth + buttonsSpace;

                                                                                                                                        btn_64arg.xpos = 0;
                                                                                                                                        btn_64arg.ypos = optionsButtonsY;
                                                                                                                                        btn_64arg.width = optionsActionButtonWidth;
                                                                                                                                        btn_64arg.tileset_down = 19;
                                                                                                                                        btn_64arg.caption = Locale::Text::Common(Locale::CMN_OK);
                                                                                                                                        btn_64arg.upCode = 1124;
                                                                                                                                        btn_64arg.caption2.clear();
                                                                                                                                        btn_64arg.downCode = 0;
                                                                                                                                        btn_64arg.pressedCode = 0;
                                                                                                                                        btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
                                                                                                                                        btn_64arg.button_id = 1161;
                                                                                                                                        btn_64arg.txt_r = _iniColors[68].r;
                                                                                                                                        btn_64arg.txt_g = _iniColors[68].g;
                                                                                                                                        btn_64arg.txt_b = _iniColors[68].b;

                                                                                                                                        if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                                                                        {
                                                                                                                                            btn_64arg.xpos = 2 * optionsActionButtonStep;
                                                                                                                                            btn_64arg.ypos = optionsButtonsY;
                                                                                                                                            btn_64arg.width = optionsActionButtonWidth;
                                                                                                                                            btn_64arg.caption = Locale::Text::Common(Locale::CMN_RESETDEF);
                                                                                                                                            btn_64arg.upCode = 1321;
                                                                                                                                            btn_64arg.caption2.clear();
                                                                                                                                            btn_64arg.downCode = 0;
                                                                                                                                            btn_64arg.pressedCode = 0;
                                                                                                                                            btn_64arg.button_id = 1194;

                                                                                                                                            if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                                                                            {
                                                                                                                                                btn_64arg.xpos = optionsActionButtonStep;
                                                                                                                                                btn_64arg.ypos = optionsButtonsY;
                                                                                                                                                btn_64arg.width = optionsActionButtonWidth;
                                                                                                                                                btn_64arg.caption = Locale::Text::Common(Locale::CMN_CANCEL);
                                                                                                                                                btn_64arg.upCode = 1125;
                                                                                                                                                btn_64arg.caption2.clear();
                                                                                                                                                btn_64arg.downCode = 0;
                                                                                                                                                btn_64arg.pressedCode = 0;
                                                                                                                                                btn_64arg.button_id = 1162;

                                                                                                                                                if ( _GameShell->video_button->Add(&btn_64arg) )
                                                                                                                                                {
                                                                                                                                                    v70 = 1;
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
                        }
                    }
                }
            }
        }
    }
    if ( !v70 )
    {
        ypa_log_out("Unable to add video-button\n");
        return false;
    }

    // OpenNeoUA: global mission ambience volume. This is intentionally placed
    // directly under the existing Music Volume row and persists to
    // game.ambient_sound_volume in Nucleus.ini.
    {
        NC_STACK_button::Slider ambientSlider;
        ambientSlider.min = 0;
        ambientSlider.max = 127;
        ambientSlider.value = 100;

        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = 0;
        btn_64arg.ypos = 16 * (vertMenuSpace + _fontH);
        btn_64arg.width = (dword_5A50B2 - 5 * buttonsSpace) * 0.3;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_AMBIENT_VOLUME);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 2;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Ambient Volume label\n");
            return false;
        }

        btn_64arg.tileset_down = 18;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_SLIDER;
        btn_64arg.xpos = buttonsSpace + (dword_5A50B2 - 5 * buttonsSpace) * 0.3;
        btn_64arg.width = (dword_5A50B2 - 5 * buttonsSpace) * 0.55;
        btn_64arg.caption = " ";
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 1141;
        btn_64arg.pressedCode = 1142;
        btn_64arg.upCode = 1143;
        btn_64arg.button_id = 1191;
        btn_64arg.flags = 0;
        btn_64arg.field_34 = &ambientSlider;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Ambient Volume slider\n");
            return false;
        }

        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = (2 * buttonsSpace) + (dword_5A50B2 - 5 * buttonsSpace) * 0.85;
        btn_64arg.width = (dword_5A50B2 - 5 * buttonsSpace) * 0.15;
        btn_64arg.caption = "100";
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1192;
        btn_64arg.flags = NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Ambient Volume value\n");
            return false;
        }
    }

    btn_64arg.tileset_down = 19;
    btn_64arg.tileset_up = 18;
    btn_64arg.field_3A = 30;
    btn_64arg.button_type = NC_STACK_button::TYPE_BUTTON;
    // OpenNeoUA: fourth compact bottom action after OK / Back / Reset Defaults.
    const int optionsActionButtonWidth = (menuWidth - 3 * buttonsSpace) / 4;
    const int optionsActionButtonStep = optionsActionButtonWidth + buttonsSpace;
    btn_64arg.xpos = 3 * optionsActionButtonStep;
    btn_64arg.ypos = optionsButtonsY;
    btn_64arg.width = optionsActionButtonWidth;
    btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_GRAPHIC_OPTIONS);
    btn_64arg.caption2.clear();
    btn_64arg.downCode = 0;
    btn_64arg.upCode = 1320;
    btn_64arg.pressedCode = 0;
    btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
    btn_64arg.button_id = 2;
    btn_64arg.txt_r = _iniColors[60].r;
    btn_64arg.txt_g = _iniColors[60].g;
    btn_64arg.txt_b = _iniColors[60].b;

    if ( !_GameShell->video_button->Add(&btn_64arg) )
    {
        ypa_log_out("Unable to add Graphic Options button\n");
        return false;
    }

    // --- Enable Play As checkbox (row 9, free right column) ---
    // Disabled by default: the briefing keeps the original Resistance-only
    // presentation until the player explicitly enables the optional selector.
    {
        int playAsAvailableWidth = dword_5A50B2 - 6 * buttonsSpace - 2 * checkBoxWidth;
        int playAsColumnWidth = playAsAvailableWidth / 2;

        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
        btn_64arg.xpos = 3 * buttonsSpace + checkBoxWidth + playAsColumnWidth;
        btn_64arg.ypos = 11 * (_fontH + vertMenuSpace);
        btn_64arg.width = checkBoxWidth;
        btn_64arg.caption = "g";
        btn_64arg.caption2 = "g";
        btn_64arg.downCode = 1316;
        btn_64arg.upCode = 1317;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1190;
        btn_64arg.flags = 0;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Enable Play As checkbox\n");
            return false;
        }

        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = 4 * buttonsSpace + playAsColumnWidth + 2 * checkBoxWidth;
        btn_64arg.ypos = 11 * (_fontH + vertMenuSpace);
        btn_64arg.width = playAsColumnWidth;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_ENABLE_PLAY_AS);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 0;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Enable Play As label\n");
            return false;
        }
    }

    // ===== OpenNeoUA: modern graphics options =====================================
    // Blending, menu font, frame limit and the remaining main-page controls.
    {
        // --- Blending label + cycle-button (row 4, left column) ---
        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = 0;
        btn_64arg.ypos = 3 * (_fontH + vertMenuSpace);
        btn_64arg.width = v98;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_BLENDING);
        btn_64arg.caption2.clear();
        btn_64arg.button_id = 2;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Blending label\n");
            return false;
        }

        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_BUTTON;
        btn_64arg.xpos = buttonsSpace + v294 * 0.4;
        btn_64arg.ypos = 3 * (_fontH + vertMenuSpace);
        btn_64arg.width = v294 * 0.6;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_DEFAULT);
        btn_64arg.caption2.clear();
        btn_64arg.upCode = 1306;
        btn_64arg.button_id = 1183;
        btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[68].r;
        btn_64arg.txt_g = _iniColors[68].g;
        btn_64arg.txt_b = _iniColors[68].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Blending button\n");
            return false;
        }

        // --- Menu Font cycle-button (row 5, left column) ---
        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = 0;
        btn_64arg.ypos = 4 * (_fontH + vertMenuSpace);
        btn_64arg.width = v98;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_MENU_FONT);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 2;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Menu Font label\n");
            return false;
        }

        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_BUTTON;
        btn_64arg.xpos = buttonsSpace + v294 * 0.4;
        btn_64arg.ypos = 4 * (_fontH + vertMenuSpace);
        btn_64arg.width = v294 * 0.6;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_DEFAULT);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 1311;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1186;
        btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[68].r;
        btn_64arg.txt_g = _iniColors[68].g;
        btn_64arg.txt_b = _iniColors[68].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Menu Font button\n");
            return false;
        }

    }

        // --- Intro Movies checkbox (row 9, right column) ---
    {
        int gv117 = dword_5A50B2 - 6 * buttonsSpace - 2 * checkBoxWidth;
        int gv120 = gv117 / 2;

        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
        btn_64arg.xpos = 3 * buttonsSpace + checkBoxWidth + gv120;
        btn_64arg.ypos = 9 * (_fontH + vertMenuSpace);
        btn_64arg.width = checkBoxWidth;
        btn_64arg.caption = "g";
        btn_64arg.caption2 = "g";
        btn_64arg.downCode = 1307;
        btn_64arg.upCode = 1308;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1184;
        btn_64arg.flags = 0;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Intro Movies checkbox\n");
            return false;
        }

        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = 4 * buttonsSpace + gv120 + 2 * checkBoxWidth;
        btn_64arg.width = gv120;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_INTRO_MOVIES);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 2;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Intro Movies label\n");
            return false;
        }
    }

    // --- FPS Limit cycle-button (row 6, below Menu Font) ---
    {
        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = 0;
        btn_64arg.ypos = 5 * (_fontH + vertMenuSpace);
        btn_64arg.width = v98;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_FPS_LIMIT);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 2;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add FPS Limit label\n");
            return false;
        }

        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_BUTTON;
        btn_64arg.xpos = buttonsSpace + v294 * 0.4;
        btn_64arg.ypos = 5 * (_fontH + vertMenuSpace);
        btn_64arg.width = v294 * 0.6;
        btn_64arg.caption = "60";
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 1312;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1187;
        btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[68].r;
        btn_64arg.txt_g = _iniColors[68].g;
        btn_64arg.txt_b = _iniColors[68].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add FPS Limit button\n");
            return false;
        }
    }

    // --- Genesis List Order cycle-button (row 7, below FPS Limit) ---
    {
        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = 0;
        btn_64arg.ypos = 6 * (_fontH + vertMenuSpace);
        btn_64arg.width = v98;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_GENESIS_LIST_ORDER);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 2;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Genesis List Order label\n");
            return false;
        }

        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_BUTTON;
        btn_64arg.xpos = buttonsSpace + v294 * 0.4;
        btn_64arg.ypos = 6 * (_fontH + vertMenuSpace);
        btn_64arg.width = v294 * 0.6;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_GENESIS_ORDER_ENERGY);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 1313;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1188;
        btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[68].r;
        btn_64arg.txt_g = _iniColors[68].g;
        btn_64arg.txt_b = _iniColors[68].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Genesis List Order button\n");
            return false;
        }
    }

    // ===== end OpenNeoUA modern graphics options ==================================

    // OpenNeoUA: visual-only map boundary wall toggle (left column, row 8).
    // Unchecked by default: vanilla RAND boundary walls remain visible.
    {
        const int availableWidth = dword_5A50B2 - 6 * buttonsSpace - 2 * checkBoxWidth;
        const int columnWidth = availableWidth / 2;

        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
        btn_64arg.xpos = 0;
        btn_64arg.ypos = 7 * (_fontH + vertMenuSpace);
        btn_64arg.width = checkBoxWidth;
        btn_64arg.caption = "g";
        btn_64arg.caption2 = "g";
        btn_64arg.downCode = 1318;
        btn_64arg.upCode = 1319;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1193;
        btn_64arg.flags = 0;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Hide Map Border Walls checkbox\n");
            return false;
        }

        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = checkBoxWidth + buttonsSpace;
        btn_64arg.ypos = 7 * (_fontH + vertMenuSpace);
        btn_64arg.width = columnWidth;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_HIDE_MAP_BORDER_WALLS);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 0;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Hide Map Border Walls label\n");
            return false;
        }
    }

    // OpenNeoUA: alpha mouse cursors toggle (right column, same row as Hide Map Border Walls).
    // Unchecked by default: the release cursors of Res stay in use.
    {
        const int availableWidth = dword_5A50B2 - 6 * buttonsSpace - 2 * checkBoxWidth;
        const int columnWidth = availableWidth / 2;

        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
        btn_64arg.xpos = 3 * buttonsSpace + checkBoxWidth + columnWidth;
        btn_64arg.ypos = 7 * (_fontH + vertMenuSpace);
        btn_64arg.width = checkBoxWidth;
        btn_64arg.caption = "g";
        btn_64arg.caption2 = "g";
        btn_64arg.downCode = 1322;
        btn_64arg.upCode = 1323;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1196;
        btn_64arg.flags = 0;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Retro Cursors checkbox\n");
            return false;
        }

        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = 4 * buttonsSpace + columnWidth + 2 * checkBoxWidth;
        btn_64arg.width = columnWidth;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_RETRO_CURSORS);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 0;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Retro Cursors label\n");
            return false;
        }
    }

    // OpenNeoUA: Weapon Collision (left) & Host Station Death Slow-Mo (right), row 12.
    {
        const int availableWidth = dword_5A50B2 - 6 * buttonsSpace - 2 * checkBoxWidth;
        const int columnWidth = availableWidth / 2;

        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
        btn_64arg.xpos = 0;
        btn_64arg.ypos = 12 * (_fontH + vertMenuSpace);
        btn_64arg.width = checkBoxWidth;
        btn_64arg.caption = "g";
        btn_64arg.caption2 = "g";
        btn_64arg.downCode = 1324;
        btn_64arg.upCode = 1325;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1197;
        btn_64arg.flags = 0;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Weapon Collision checkbox\n");
            return false;
        }

        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = checkBoxWidth + buttonsSpace;
        btn_64arg.width = columnWidth;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_WEAPON_COLLISION);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 0;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Weapon Collision label\n");
            return false;
        }

        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
        btn_64arg.xpos = 3 * buttonsSpace + checkBoxWidth + columnWidth;
        btn_64arg.width = checkBoxWidth;
        btn_64arg.caption = "g";
        btn_64arg.caption2 = "g";
        btn_64arg.downCode = 1326;
        btn_64arg.upCode = 1327;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1198;
        btn_64arg.flags = 0;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add HS Death Slow-Mo checkbox\n");
            return false;
        }

        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = 4 * buttonsSpace + columnWidth + 2 * checkBoxWidth;
        btn_64arg.width = columnWidth;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_HS_DEATH_SLOWMO);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 0;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add HS Death Slow-Mo label\n");
            return false;
        }
    }

    // OpenNeoUA: Special Abilities (left) & Faction Voices (right), row 17.
    {
        const int availableWidth = dword_5A50B2 - 6 * buttonsSpace - 2 * checkBoxWidth;
        const int columnWidth = availableWidth / 2;

        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
        btn_64arg.xpos = 0;
        btn_64arg.ypos = 17 * rowHeight;
        btn_64arg.width = checkBoxWidth;
        btn_64arg.caption = "g";
        btn_64arg.caption2 = "g";
        btn_64arg.downCode = 1328;
        btn_64arg.upCode = 1329;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1199;
        btn_64arg.flags = 0;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Special Abilities checkbox\n");
            return false;
        }

        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = checkBoxWidth + buttonsSpace;
        btn_64arg.width = columnWidth;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_SPECIAL_ABILITIES);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 0;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Special Abilities label\n");
            return false;
        }

        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.field_3A = 30;
        btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
        btn_64arg.xpos = 3 * buttonsSpace + checkBoxWidth + columnWidth;
        btn_64arg.width = checkBoxWidth;
        btn_64arg.caption = "g";
        btn_64arg.caption2 = "g";
        btn_64arg.downCode = 1330;
        btn_64arg.upCode = 1331;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1200;
        btn_64arg.flags = 0;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Faction Voices checkbox\n");
            return false;
        }

        btn_64arg.tileset_down = 16;
        btn_64arg.tileset_up = 16;
        btn_64arg.field_3A = 16;
        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
        btn_64arg.xpos = 4 * buttonsSpace + columnWidth + 2 * checkBoxWidth;
        btn_64arg.width = columnWidth;
        btn_64arg.caption = Locale::Text::OpenUA(Locale::OUA_FACTION_VOICES);
        btn_64arg.caption2.clear();
        btn_64arg.downCode = 0;
        btn_64arg.upCode = 0;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 0;
        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( !_GameShell->video_button->Add(&btn_64arg) )
        {
            ypa_log_out("Unable to add Faction Voices label\n");
            return false;
        }
    }

    _GameShell->UpdatePaletteThemeText();
    _GameShell->UpdateGfxOptionTexts();
    _GameShell->UpdateMenuFontText();

    NC_STACK_button::button_66arg v229;
    v229.butID = 1151;
    v229.field_4 = ((_GameShell->soundFlags & World::SF_INVERTLR) == 0) + 1;

    _GameShell->video_button->SetState(&v229);

_GameShell->video_button->HideScreen();
    return true;
}
