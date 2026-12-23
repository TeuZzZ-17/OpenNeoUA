// Game shell: creation of the atmosphere, disk (save slots), language, about,
// database and network screens.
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

bool NC_STACK_ypaworld::CreateAtmosphereControls()
{
    // Layout: title, renderer notice, preset and atmosphere selectors side by side,
    // then the sliders in two columns of themed sections, the on/off options on
    // one row and the actions. Button ids stay those of the input handler.
    enum { SECTION_COLOR = -1, SECTION_LIGHTING = -2, SECTION_SKY_FOG = -3, SECTION_PERFORMANCE = -4 };
    constexpr int columnRows = 12;
    const std::array<std::array<int, columnRows>, 2> columns =
    {{
        {{SECTION_COLOR,
          UserData::ATMOPT_VISUAL_FILTER_STRENGTH, UserData::ATMOPT_ATMOSPHERE_STRENGTH,
          UserData::ATMOPT_EXPOSURE, UserData::ATMOPT_CONTRAST, UserData::ATMOPT_SATURATION,
          UserData::ATMOPT_VIGNETTE, UserData::ATMOPT_VHS_STRENGTH,
          SECTION_LIGHTING,
          UserData::ATMOPT_SHADOW_DISTANCE, UserData::ATMOPT_SHADOW_ANGLE, UserData::ATMOPT_BLOOM}},
        {{SECTION_SKY_FOG,
          UserData::ATMOPT_SKY_HORIZON_DISTANCE, UserData::ATMOPT_SKY_HEIGHT,
          UserData::ATMOPT_FOG_START, UserData::ATMOPT_FOG_LENGTH, UserData::ATMOPT_FOG_STRENGTH,
          UserData::ATMOPT_DARK_START, UserData::ATMOPT_DARK_LENGTH, UserData::ATMOPT_DARK_STRENGTH,
          SECTION_PERFORMANCE,
          UserData::ATMOPT_PARTICLE_LIMIT, UserData::ATMOPT_WORLD_UI_MAX_DISTANCE}}
    }};
    static_assert(2 * columnRows - 4 == UserData::ATMOPT_SLIDER_COUNT, "every slider has one place in the columns");

    constexpr int toggleCount = UserData::ATMOPT_COUNT - UserData::ATMOPT_SLIDER_COUNT;
    constexpr int toggleRows =
        (toggleCount + UserData::ATMOPT_TOGGLE_COLUMNS - 1) / UserData::ATMOPT_TOGGLE_COLUMNS;
    // Title, renderer, selectors, gap, columns, gap, toggles.
    constexpr int firstColumnRow = 4;
    constexpr int firstToggleRow = firstColumnRow + columnRows + 1;
    constexpr int optionRows = firstToggleRow + toggleRows;

    const int menuWidth = _screenSize.x * 0.9;
    const int posLeftPaddingX = (_screenSize.x - menuWidth) / 2;
    const int columnGap = 4 * buttonsSpace;
    const int columnWidth = (menuWidth - columnGap) / 2;
    const int labelWidth = (int)(columnWidth * 0.40f);
    const int valueWidth = (int)(columnWidth * 0.17f);
    const int sliderWidth = columnWidth - labelWidth - valueWidth - 2 * buttonsSpace;

    const int desiredRowHeight = _fontH + vertMenuSpace;
    const int neededHeight = (optionRows + 1) * desiredRowHeight + 2 * _fontH + 2 * buttonsSpace;
    const int pageTop = std::max(_fontH, std::min(scaledFontHeight, _screenSize.y - neededHeight));
    const int pageHeight = _screenSize.y - pageTop;
    const int maxButtonY = pageHeight - _fontH - buttonsSpace;

    // Rows shrink only when the screen is too short for the normal spacing.
    const int maxRowHeight = (maxButtonY - buttonsSpace) / (optionRows + 1);
    const int rowHeight = std::min(desiredRowHeight, std::max(maxRowHeight, _fontH * 4 / 5));
    const int buttonY = std::min(maxButtonY, std::max(bottomButtonsY, optionRows * rowHeight + buttonsSpace));

    _GameShell->atmosphere_button = Nucleus::CInit<NC_STACK_button>({
        {NC_STACK_button::BTN_ATT_X, (int32_t)posLeftPaddingX},
        {NC_STACK_button::BTN_ATT_Y, (int32_t)pageTop},
        {NC_STACK_button::BTN_ATT_W, (int32_t)(_screenSize.x - posLeftPaddingX)},
        {NC_STACK_button::BTN_ATT_H, (int32_t)pageHeight}});

    if (!_GameShell->atmosphere_button)
    {
        ypa_log_out("Unable to create Atmosphere-Button\n");
        return false;
    }

    std::array<std::string, UserData::ATMOPT_SLIDER_COUNT> labels;
    labels[UserData::ATMOPT_VISUAL_FILTER_STRENGTH] = Locale::Text::OpenUA(Locale::OUA_VISUAL_FILTER_STRENGTH);
    labels[UserData::ATMOPT_ATMOSPHERE_STRENGTH] = Locale::Text::OpenUA(Locale::OUA_ATMOSPHERE_STRENGTH);
    labels[UserData::ATMOPT_EXPOSURE] = Locale::Text::OpenUA(Locale::OUA_EXPOSURE);
    labels[UserData::ATMOPT_CONTRAST] = Locale::Text::OpenUA(Locale::OUA_CONTRAST);
    labels[UserData::ATMOPT_SATURATION] = Locale::Text::OpenUA(Locale::OUA_SATURATION);
    labels[UserData::ATMOPT_VIGNETTE] = Locale::Text::OpenUA(Locale::OUA_VIGNETTE);
    labels[UserData::ATMOPT_SKY_HORIZON_DISTANCE] = Locale::Text::OpenUA(Locale::OUA_SKY_HORIZON_DISTANCE);
    labels[UserData::ATMOPT_SKY_HEIGHT] = Locale::Text::OpenUA(Locale::OUA_SKY_HEIGHT);
    labels[UserData::ATMOPT_FOG_START] = Locale::Text::OpenUA(Locale::OUA_FOG_START);
    labels[UserData::ATMOPT_FOG_LENGTH] = Locale::Text::OpenUA(Locale::OUA_FOG_LENGTH);
    labels[UserData::ATMOPT_FOG_STRENGTH] = Locale::Text::OpenUA(Locale::OUA_FOG_STRENGTH);
    labels[UserData::ATMOPT_DARK_START] = Locale::Text::OpenUA(Locale::OUA_DARK_START);
    labels[UserData::ATMOPT_DARK_LENGTH] = Locale::Text::OpenUA(Locale::OUA_DARK_LENGTH);
    labels[UserData::ATMOPT_DARK_STRENGTH] = Locale::Text::OpenUA(Locale::OUA_DARK_STRENGTH);
    labels[UserData::ATMOPT_WORLD_UI_MAX_DISTANCE] = Locale::Text::OpenUA(Locale::OUA_WORLD_UI_MAX_DISTANCE);
    labels[UserData::ATMOPT_VHS_STRENGTH] = Locale::Text::OpenUA(Locale::OUA_VIDEO_FILTER_INTENSITY);
    labels[UserData::ATMOPT_PARTICLE_LIMIT] = Locale::Text::OpenUA(Locale::OUA_PARTICLE_LIMIT);
    labels[UserData::ATMOPT_SHADOW_DISTANCE] = Locale::Text::OpenUA(Locale::OUA_SHADOW_DISTANCE);
    labels[UserData::ATMOPT_SHADOW_ANGLE] = Locale::Text::OpenUA(Locale::OUA_SHADOW_ANGLE);
    labels[UserData::ATMOPT_BLOOM] = Locale::Text::OpenUA(Locale::OUA_BLOOM);

    const std::array<int, UserData::ATMOPT_SLIDER_COUNT> mins =
    {{0, 0, 25, 50, 0, 0,
      YW_SKY_HORIZON_DISTANCE_MIN / YW_SKY_HORIZON_DISTANCE_UI_STEP,
      YW_SKY_HEIGHT_MIN,
      0, 0, 0, 0, 0, 0, 100, 0, 0,
      YW_SHADOW_DISTANCE_MIN, YW_SHADOW_ANGLE_MIN, 0}};
    const std::array<int, UserData::ATMOPT_SLIDER_COUNT> maxs =
    {{100, 100, 200, 200, 200, 100,
      YW_SKY_HORIZON_DISTANCE_MAX / YW_SKY_HORIZON_DISTANCE_UI_STEP,
      YW_SKY_HEIGHT_MAX,
      10000, 10000, 100, 10000, 10000, 100, 20000, 100,
      YW_PARTICLE_LIMIT_UI_MAX, YW_SHADOW_DISTANCE_MAX, YW_SHADOW_ANGLE_MAX, 100}};

    // In ATMOPT order from ATMOPT_SLIDER_COUNT on.
    const std::array<std::string, toggleCount> toggleLabels =
    {{
        Locale::Text::OpenUA(Locale::OUA_ORIGINAL_VIDEO),
        Locale::Text::OpenUA(Locale::OUA_DYNAMIC_LIGHTS),
        Locale::Text::OpenUA(Locale::OUA_MIPMAPS),
        Locale::Text::OpenUA(Locale::OUA_ANTIALIASING)
    }};

    NC_STACK_button::button_64_arg btn;
    const auto addCaption = [&](int id, int x, int y, int width, const std::string &text, uint32_t flags,
                                int color) -> bool
    {
        btn.tileset_down = 16;
        btn.tileset_up = 16;
        btn.field_3A = 16;
        btn.button_type = NC_STACK_button::TYPE_CAPTION;
        btn.xpos = x;
        btn.ypos = y;
        btn.width = width;
        btn.caption = text;
        btn.caption2.clear();
        btn.downCode = 0;
        btn.upCode = 0;
        btn.pressedCode = 0;
        btn.button_id = id;
        btn.flags = flags;
        btn.txt_r = _iniColors[color].r;
        btn.txt_g = _iniColors[color].g;
        btn.txt_b = _iniColors[color].b;
        btn.field_34 = nullptr;
        return _GameShell->atmosphere_button->Add(&btn) != 0;
    };
    const auto addButton = [&](int id, int x, int y, int width, const std::string &text, int upCode) -> bool
    {
        btn.tileset_down = 19;
        btn.tileset_up = 18;
        btn.field_3A = 30;
        btn.button_type = NC_STACK_button::TYPE_BUTTON;
        btn.xpos = x;
        btn.ypos = y;
        btn.width = width;
        btn.caption = text;
        btn.caption2.clear();
        btn.downCode = 0;
        btn.upCode = upCode;
        btn.pressedCode = 0;
        btn.button_id = id;
        btn.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
        btn.txt_r = _iniColors[68].r;
        btn.txt_g = _iniColors[68].g;
        btn.txt_b = _iniColors[68].b;
        btn.field_34 = nullptr;
        return _GameShell->atmosphere_button->Add(&btn) != 0;
    };

    const uint32_t centred = NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
    const uint32_t boxed = NC_STACK_button::FLAG_BORDER | centred;
    const int columnX[2] = {0, columnWidth + columnGap};
    const int selectorWidth = columnWidth - labelWidth - buttonsSpace;

    if (!addCaption(1390, 0, 0, menuWidth, Locale::Text::OpenUA(Locale::OUA_ADVANCED_GRAPHICS_SETTINGS), centred, 60) ||
        !addCaption(1397, 0, rowHeight, menuWidth, RendererNotice(), centred, 68))
        return false;

    // Graphics preset (Data/Scripts/Graphic_Profiles/*.cfg, Custom in memory) and the
    // palette filter, saved with the sliders in OpenNeoUA.ini.
    if (!addCaption(1388, columnX[0], 2 * rowHeight, labelWidth, Locale::Text::OpenUA(Locale::OUA_GRAPHIC_PRESET),
                    NC_STACK_button::FLAG_TEXT, 60) ||
        !addButton(1389, columnX[0] + labelWidth + buttonsSpace, 2 * rowHeight, selectorWidth,
                   Locale::Text::OpenUA(Locale::OUA_CUSTOM), 1449) ||
        !addCaption(1391, columnX[1], 2 * rowHeight, labelWidth, Locale::Text::OpenUA(Locale::OUA_VISUAL_FILTER),
                    NC_STACK_button::FLAG_TEXT, 60) ||
        !addButton(1392, columnX[1] + labelWidth + buttonsSpace, 2 * rowHeight, selectorWidth,
                   Locale::Text::OpenUA(Locale::OUA_STANDARD), 1136))
        return false;

    for (int c = 0; c < 2; ++c)
    {
        for (int r = 0; r < columnRows; ++r)
        {
            const int option = columns[c][r];
            const int x = columnX[c];
            const int y = (firstColumnRow + r) * rowHeight;

            if (option < 0)
            {
                static const uint32_t sections[4] = {Locale::OUA_SECTION_COLOR, Locale::OUA_SECTION_LIGHTING,
                                                        Locale::OUA_SECTION_SKY_FOG, Locale::OUA_SECTION_PERFORMANCE};
                if (!addCaption(1393 - option - 1, x, y, columnWidth, Locale::Text::OpenUA(sections[-option - 1]),
                                boxed, 68))
                    return false;
                continue;
            }

            if (!addCaption(1500 + option, x, y, labelWidth, labels[option], NC_STACK_button::FLAG_TEXT, 60))
                return false;

            NC_STACK_button::Slider slider;
            slider.value = mins[option];
            slider.min = mins[option];
            slider.max = maxs[option];
            slider.field_6_ = 0;
            slider.field_8_ = 0;
            slider.pressPart = 0;
            slider.oldValue = slider.value;
            slider.scrDownX = 0;

            btn.tileset_down = 18;
            btn.tileset_up = 18;
            btn.field_3A = 30;
            btn.button_type = NC_STACK_button::TYPE_SLIDER;
            btn.xpos = x + labelWidth + buttonsSpace;
            btn.ypos = y;
            btn.width = sliderWidth;
            btn.caption = " ";
            btn.caption2.clear();
            btn.downCode = 0;
            btn.upCode = 0;
            btn.pressedCode = 0;
            btn.button_id = 1400 + option;
            btn.flags = 0;
            btn.field_34 = &slider;
            if (!_GameShell->atmosphere_button->Add(&btn))
                return false;

            if (!addCaption(1420 + option, x + labelWidth + sliderWidth + 2 * buttonsSpace, y, valueWidth, "0",
                            boxed, 60))
                return false;
        }
    }

    // Checkbox grid: checked sends 1600 + option, unchecked 1700 + option.
    const int cellWidth =
        (menuWidth - (UserData::ATMOPT_TOGGLE_COLUMNS - 1) * buttonsSpace) / UserData::ATMOPT_TOGGLE_COLUMNS;
    for (int t = 0; t < toggleCount; ++t)
    {
        const int option = UserData::ATMOPT_SLIDER_COUNT + t;
        const int x = (t % UserData::ATMOPT_TOGGLE_COLUMNS) * (cellWidth + buttonsSpace);
        const int y = (firstToggleRow + t / UserData::ATMOPT_TOGGLE_COLUMNS) * rowHeight;

        btn.tileset_down = 19;
        btn.tileset_up = 18;
        btn.field_3A = 30;
        btn.button_type = NC_STACK_button::TYPE_CHECKBX;
        btn.xpos = x;
        btn.ypos = y;
        btn.width = checkBoxWidth;
        btn.caption = "g";
        btn.caption2 = "g";
        btn.downCode = 1600 + option;
        btn.upCode = 1700 + option;
        btn.pressedCode = 0;
        btn.button_id = 1600 + option;
        btn.flags = 0;
        btn.field_34 = nullptr;
        if (!_GameShell->atmosphere_button->Add(&btn))
            return false;

        if (!addCaption(1500 + option, x + checkBoxWidth + buttonsSpace, y, cellWidth - checkBoxWidth - buttonsSpace,
                        toggleLabels[t], NC_STACK_button::FLAG_TEXT, 60))
            return false;
    }

    const int buttonWidth = (menuWidth - 2 * buttonsSpace) / 3;
    if (!addButton(1450, 0, buttonY, buttonWidth, Locale::Text::OpenUA(Locale::OUA_SAVE_SETTINGS), 1450) ||
        !addButton(1453, buttonWidth + buttonsSpace, buttonY, buttonWidth,
                   Locale::Text::OpenUA(Locale::OUA_SAVE_PRESET), 1453) ||
        !addButton(1452, 2 * (buttonWidth + buttonsSpace), buttonY, buttonWidth,
                   Locale::Text::Common(Locale::CMN_CANCEL), 1452))
        return false;

    _GameShell->atmosphere_button->HideScreen();
    return true;
}

bool NC_STACK_ypaworld::CreateDiskControls()
{
    int menuWidth = _screenSize.x * 0.7;
    int posLeftPaddingX = (_screenSize.x - menuWidth) / 2;
    // OpenNeoUA: keep all Save/Load actions on one row. Back sits immediately
    // to the right of Save; Delete keeps its own final slot when enabled.
    const int diskActionButtonWidth = (menuWidth - 4 * buttonsSpace) / 5;
    const int diskActionButtonY = 7 * buttonsSpace + 15 * _fontH;

    GuiList::tInit args;
    args = GuiList::tInit();
    args.resizeable = false;
    args.numEntries = _GameShell->profiles.size();
    args.shownEntries = 10;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 10;
    args.withIcon = false;
    args.entryHeight = _fontH;
    args.entryWidth = menuWidth;
    args.enabled = true;
    args.vborder = _fontBorderH;
    args.instantInput = false;
    args.keyboardInput = true;

    args.wheelScroll = true;

    if ( !_GameShell->disk_listvw.Init(this, args) )
    {
        ypa_log_out("Unable to create disk-listview\n");
        return false;
    }

    _GameShell->disk_button = Nucleus::CInit<NC_STACK_button>( {
        {NC_STACK_button::BTN_ATT_X, (int32_t)posLeftPaddingX},
        {NC_STACK_button::BTN_ATT_Y, (int32_t)scaledFontHeight},
        {NC_STACK_button::BTN_ATT_W, (int32_t)(_screenSize.x - posLeftPaddingX)},
        {NC_STACK_button::BTN_ATT_H, (int32_t)(_screenSize.y - scaledFontHeight)}} );

    if ( !_GameShell->disk_button )
    {
        ypa_log_out("Unable to create disk-buttonobject\n");
        return false;
    }

    _GameShell->disk_listvw.x = posLeftPaddingX;
    _GameShell->disk_listvw.y = 4 * (vertMenuSpace + _fontH) + scaledFontHeight;

    _GameShell->userNameDir = _GameShell->UserName;

    _GameShell->userNameDirCursor = _GameShell->userNameDir.size();

    std::string v223 = _GameShell->userNameDir;

    if ( _GameShell->diskScreenMode )
        v223 += "h";

    int v70 = 0;
    NC_STACK_button::button_64_arg btn_64arg;

    v70 = 0;

    btn_64arg.tileset_down = 16;
    btn_64arg.tileset_up = 16;
    btn_64arg.field_3A = 16;
    btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;

    btn_64arg.xpos = 0;
    btn_64arg.ypos = 0;
    btn_64arg.width = menuWidth;
    btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_P_TITLE);
    btn_64arg.caption2.clear();
    btn_64arg.button_id = 1108;
    btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
    btn_64arg.txt_r = _iniColors[68].r;
    btn_64arg.txt_g = _iniColors[68].g;
    btn_64arg.txt_b = _iniColors[68].b;

    if ( _GameShell->disk_button->Add(&btn_64arg) )
    {
        btn_64arg.xpos = 0;
        btn_64arg.ypos = buttonsSpace + _fontH;
        btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_P_TXT2);
        btn_64arg.button_id = 1109;
        btn_64arg.caption2.clear();
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( _GameShell->disk_button->Add(&btn_64arg))
        {
            btn_64arg.xpos = 0;
            btn_64arg.ypos = 2 * (_fontH + buttonsSpace);
            btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_P_TXT3);
            btn_64arg.caption2.clear();
            btn_64arg.button_id = 1110;

            if ( _GameShell->disk_button->Add(&btn_64arg) )
            {
                btn_64arg.xpos = 0;
                btn_64arg.ypos = 3 * (buttonsSpace + _fontH);
                btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_P_TXT4);
                btn_64arg.caption2.clear();
                btn_64arg.button_id = 1111;

                if ( _GameShell->disk_button->Add(&btn_64arg) )
                {
                    btn_64arg.tileset_down = 17;
                    btn_64arg.tileset_up = 17;
                    btn_64arg.field_3A = 17;
                    btn_64arg.xpos = 0;
                    btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                    btn_64arg.width = menuWidth;
                    btn_64arg.caption2.clear();
                    btn_64arg.downCode = 0;
                    btn_64arg.upCode = 0;
                    btn_64arg.pressedCode = 0;
                    btn_64arg.caption = v223.c_str();
                    btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
                    btn_64arg.button_id = 1100;
                    btn_64arg.ypos = 6 * buttonsSpace + 14 * _fontH;

                    if ( _GameShell->disk_button->Add(&btn_64arg) )
                    {
                        btn_64arg.tileset_down = 19;
                        btn_64arg.tileset_up = 18;
                        btn_64arg.field_3A = 30;
                        btn_64arg.button_type = NC_STACK_button::TYPE_BUTTON;
                        btn_64arg.xpos = buttonsSpace + diskActionButtonWidth;
                        btn_64arg.ypos = diskActionButtonY;
                        btn_64arg.width = diskActionButtonWidth;
                        btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_P_LOAD);
                        btn_64arg.downCode = 1251;
                        btn_64arg.upCode = 1160;
                        btn_64arg.caption2.clear();
                        btn_64arg.pressedCode = 0;
                        btn_64arg.button_id = 1101;
                        btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
                        btn_64arg.txt_r = _iniColors[68].r;
                        btn_64arg.txt_g = _iniColors[68].g;
                        btn_64arg.txt_b = _iniColors[68].b;

                        if ( _GameShell->disk_button->Add(&btn_64arg) )
                        {
                            btn_64arg.xpos = 4 * (buttonsSpace + diskActionButtonWidth);
                            btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_P_DELETE);;
                            btn_64arg.caption2.clear();
                            btn_64arg.upCode = 1161;
                            btn_64arg.button_id = 1102;

                            if ( _GameShell->disk_button->Add(&btn_64arg) )
                            {
                                btn_64arg.xpos = 0;
                                btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_P_NEW);
                                btn_64arg.button_id = 1103;
                                btn_64arg.caption2.clear();
                                btn_64arg.upCode = 1162;

                                if ( _GameShell->disk_button->Add(&btn_64arg) )
                                {
                                    btn_64arg.xpos = 2 * (buttonsSpace + diskActionButtonWidth);
                                    btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_P_SAVE);
                                    btn_64arg.button_id = 1104;
                                    btn_64arg.caption2.clear();
                                    btn_64arg.upCode = 1163;

                                    if ( _GameShell->disk_button->Add(&btn_64arg) )
                                    {
                                        btn_64arg.xpos = 0;
                                        btn_64arg.ypos = bottomButtonsY;
                                        btn_64arg.width = button1LineWidth;
                                        btn_64arg.caption = Locale::Text::Common(Locale::CMN_OK);
                                        btn_64arg.caption2.clear();
                                        btn_64arg.downCode = 1251;
                                        btn_64arg.button_id = 1105;
                                        btn_64arg.pressedCode = 0;
                                        btn_64arg.upCode = 1164;

                                        if ( _GameShell->disk_button->Add(&btn_64arg) )
                                        {
                                            btn_64arg.ypos = bottomButtonsY;
                                            btn_64arg.width = button1LineWidth;
                                            btn_64arg.xpos = bottomThirdBtnPosX;
                                            btn_64arg.caption = Locale::Text::Common(Locale::CMN_HELP);
                                            btn_64arg.button_id = 1107;
                                            btn_64arg.caption2.clear();
                                            btn_64arg.upCode = 1250;

                                            if ( _GameShell->disk_button->Add(&btn_64arg) )
                                            {
                                                btn_64arg.ypos = diskActionButtonY;
                                                btn_64arg.width = diskActionButtonWidth;
                                                btn_64arg.xpos = 3 * (buttonsSpace + diskActionButtonWidth);
                                                btn_64arg.caption = Locale::Text::Common(Locale::CMN_CANCEL);
                                                btn_64arg.button_id = 1106;
                                                btn_64arg.caption2.clear();
                                                btn_64arg.upCode = 1165;

                                                if ( _GameShell->disk_button->Add(&btn_64arg) )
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

    if ( !v70 )
    {
        ypa_log_out("Unable to add button to disk-buttonobject\n");
        return false;
    }

        // OpenNeoUA: remove deprecated online-help button from Save/Load.
    _GameShell->disk_button->Remove(1107);

_GameShell->disk_button->HideScreen();
    NC_STACK_button::button_66arg v228;
    v228.field_4 = 0;
    v228.butID = 1105;
    _GameShell->disk_button->Disable(&v228);
    return true;
}

bool NC_STACK_ypaworld::CreateLocaleControls()
{
    int menuWidth = _screenSize.x * 0.7;
    int posLeftPaddingX = (_screenSize.x - menuWidth) / 2;

    GuiList::tInit args;
    args = GuiList::tInit();
    args.resizeable = false;
    args.numEntries = 10;
    args.shownEntries = 10;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 10;
    args.withIcon = false;
    args.entryHeight = _fontH;
    args.entryWidth = menuWidth - _fontVBScrollW;
    args.enabled = true;
    args.vborder = _fontBorderH;
    args.instantInput = false;
    args.keyboardInput = true;

    args.wheelScroll = true;

    if ( !_GameShell->local_listvw.Init(this, args) )
    {
        ypa_log_out("Unable to create local-listview\n");
        return false;
    }

    _GameShell->locale_button = Nucleus::CInit<NC_STACK_button>( {
        {NC_STACK_button::BTN_ATT_X, (int32_t)posLeftPaddingX},
        {NC_STACK_button::BTN_ATT_Y, (int32_t)scaledFontHeight},
        {NC_STACK_button::BTN_ATT_W, (int32_t)(_screenSize.x - posLeftPaddingX)},
        {NC_STACK_button::BTN_ATT_H, (int32_t)(_screenSize.y - scaledFontHeight)}} );

    if ( !_GameShell->locale_button )
    {
        ypa_log_out("Unable to create locale-buttonobject\n");
        return false;
    }

    _GameShell->local_listvw.x = posLeftPaddingX;
    _GameShell->local_listvw.y = 4 * (vertMenuSpace + _fontH) + scaledFontHeight;

    int v70 = 0;
    NC_STACK_button::button_64_arg btn_64arg;

    v70 = 0;
    btn_64arg.tileset_down = 16;
    btn_64arg.tileset_up = 16;
    btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
    btn_64arg.xpos = 0;
    btn_64arg.width = menuWidth;
    btn_64arg.field_3A = 30;
    btn_64arg.ypos = 0;
    btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_L_TITLE);
    btn_64arg.caption2.clear();
    btn_64arg.downCode = 0;
    btn_64arg.upCode = 0;
    btn_64arg.pressedCode = 0;
    btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
    btn_64arg.button_id = 1253;
    btn_64arg.txt_r = _iniColors[68].r;
    btn_64arg.txt_g = _iniColors[68].g;
    btn_64arg.txt_b = _iniColors[68].b;

    if ( _GameShell->locale_button->Add(&btn_64arg) )
    {
        btn_64arg.xpos = 0;
        btn_64arg.ypos = vertMenuSpace + _fontH;
        btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_L_TXT2);
        btn_64arg.caption2.clear();
        btn_64arg.button_id = 1254;
        btn_64arg.txt_r = _iniColors[60].r;
        btn_64arg.txt_g = _iniColors[60].g;
        btn_64arg.txt_b = _iniColors[60].b;

        if ( _GameShell->locale_button->Add(&btn_64arg) )
        {
            btn_64arg.xpos = 0;
            btn_64arg.ypos = 2 * (_fontH + vertMenuSpace);
            btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_L_TXT3);
            btn_64arg.caption2.clear();
            btn_64arg.button_id = 1255;

            if ( _GameShell->locale_button->Add(&btn_64arg) )
            {
                btn_64arg.xpos = 0;
                btn_64arg.ypos = 3 * (vertMenuSpace + _fontH);
                btn_64arg.caption = Locale::Text::Dialogs(Locale::DLG_L_TXT4);
                btn_64arg.caption2.clear();
                btn_64arg.button_id = 1256;

                if ( _GameShell->locale_button->Add(&btn_64arg) )
                {
                    btn_64arg.tileset_down = 19;
                    btn_64arg.tileset_up = 18;
                    btn_64arg.button_type = NC_STACK_button::TYPE_BUTTON;
                    btn_64arg.field_3A = 30;
                    btn_64arg.xpos = bottomCenteredFirstBtnPosX;
                    btn_64arg.ypos = bottomButtonsY;
                    btn_64arg.width = button1LineWidth;
                    btn_64arg.caption = Locale::Text::Common(Locale::CMN_OK);
                    btn_64arg.caption2.clear();
                    btn_64arg.downCode = 0;
                    btn_64arg.pressedCode = 0;
                    btn_64arg.upCode = 1300;
                    btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
                    btn_64arg.button_id = 1250;
                    btn_64arg.txt_r = _iniColors[68].r;
                    btn_64arg.txt_g = _iniColors[68].g;
                    btn_64arg.txt_b = _iniColors[68].b;

                    if ( _GameShell->locale_button->Add(&btn_64arg) )
                    {
                        btn_64arg.xpos = bottomThirdBtnPosX;
                        btn_64arg.ypos = bottomButtonsY;
                        btn_64arg.width = button1LineWidth;
                        btn_64arg.caption = Locale::Text::Common(Locale::CMN_HELP);
                        btn_64arg.button_id = 1252;
                        btn_64arg.caption2.clear();
                        btn_64arg.downCode = 0;
                        btn_64arg.upCode = 1250;
                        btn_64arg.pressedCode = 0;

                        if ( _GameShell->locale_button->Add(&btn_64arg) )
                        {
                            btn_64arg.xpos = bottomCenteredSecondBtnPosX;
                            btn_64arg.ypos = bottomButtonsY;
                            btn_64arg.width = button1LineWidth;
                            btn_64arg.caption = Locale::Text::Common(Locale::CMN_CANCEL);
                            btn_64arg.caption2.clear();
                            btn_64arg.downCode = 0;
                            btn_64arg.pressedCode = 0;
                            btn_64arg.upCode = 1301;
                            btn_64arg.button_id = 1251;

                            if ( _GameShell->locale_button->Add(&btn_64arg) )
                                v70 = 1;
                        }
                    }
                }
            }
        }
    }
    if ( !v70 )
    {
        ypa_log_out("Unable to add locale-button\n");
        return false;
    }

        // OpenNeoUA: remove deprecated online-help button from Language.
    _GameShell->locale_button->Remove(1252);

_GameShell->locale_button->HideScreen();
    return true;
}

bool NC_STACK_ypaworld::CreateAboutControls()
{
    auto *panel=Nucleus::CInit<NC_STACK_button>({
        {NC_STACK_button::BTN_ATT_X,(int32_t)0},{NC_STACK_button::BTN_ATT_Y,(int32_t)0},
        {NC_STACK_button::BTN_ATT_W,(int32_t)_screenSize.x},{NC_STACK_button::BTN_ATT_H,(int32_t)_screenSize.y}});
    _GameShell->about_button=panel;if(!panel)return false;
    panel->screen_width=_screenSize.x;panel->screen_height=_screenSize.y;
    const int line=std::max(12,_fontH+vertMenuSpace);
    const std::vector<std::string> credits={
        "OpenNeoUA",
        Locale::Text::OpenUA(Locale::OUA_ABOUT_SUMMARY),
        Locale::Text::OpenUA(Locale::OUA_ABOUT_BUILD)+": "+__DATE__+" "+__TIME__,
        "OpenNeoUA: TeuZzZ-17 and contributors",
        "UA_source / OpenUA: Marisa-Chan and contributors",
        "Urban Assault: TerraTools / Microsoft",
        " ",Locale::Text::OpenUA(Locale::OUA_ABOUT_CREDITS),
        "Bernd Beyreuther, Andre 'Floh' Weissflog, Andreas Flemming",
        "Stefan 'Metzel Hetzel' Karau, Sylvius Lack",
        "Dietmar 'Didi' Koebelin, Nico Nitsch, Steffen Priebus",
        "Stefan Warias, Henrik Volkening, Uta Kapp",
        " ",Locale::Text::OpenUA(Locale::OUA_ABOUT_THANKS),
        "Microsoft: Michael Lyons, Jonathan Sposato, Earnest Yuen",
        "Robert Birker, Andre 'Goetz' Blechschmidt, Jan Blechschmidt",
        "Stephan Bludau, Andre Kunth, Markus Lorenz, Dirk Mansbart",
        "GoldEd - dPaint - SAS/C"};
    for(size_t i=0;i<credits.size();++i)
    {
        NC_STACK_button::button_64_arg b;
        b.tileset_down=16;b.tileset_up=16;b.field_3A=16;
        b.button_type=NC_STACK_button::TYPE_CAPTION;b.xpos=8;b.ypos=(i+1)*line;
        b.width=_screenSize.x-16;b.caption=credits[i];b.caption2.clear();
        b.downCode=0;b.upCode=0;b.pressedCode=0;b.button_id=2300+i;
        b.flags=NC_STACK_button::FLAG_CENTER|NC_STACK_button::FLAG_TEXT;
        b.txt_r=_iniColors[68].r;b.txt_g=_iniColors[68].g;b.txt_b=_iniColors[68].b;
        if(!panel->Add(&b))return false;
    }
    NC_STACK_button::button_64_arg back;
    back.tileset_down=19;back.tileset_up=18;back.field_3A=30;
    back.button_type=NC_STACK_button::TYPE_BUTTON;back.xpos=_screenSize.x/3;
    back.ypos=_screenSize.y-_fontH;back.width=_screenSize.x/3;
    back.caption=Locale::Text::OpenUA(Locale::OUA_DB_BACK);back.caption2.clear();
    back.downCode=UIWidgets::ALL_DOWN;back.upCode=UIWidgets::ABOUT_UP_BACK;back.pressedCode=0;
    back.button_id=UIWidgets::ABOUT_BTN_BACK;
    back.flags=NC_STACK_button::FLAG_BORDER|NC_STACK_button::FLAG_CENTER|NC_STACK_button::FLAG_TEXT;
    back.txt_r=_iniColors[68].r;back.txt_g=_iniColors[68].g;back.txt_b=_iniColors[68].b;
    if(!panel->Add(&back))return false;
    panel->HideScreen();return true;
}

bool NC_STACK_ypaworld::CreateDatabaseControls()
{
    auto *panel=Nucleus::CInit<NC_STACK_button>({
        {NC_STACK_button::BTN_ATT_X,(int32_t)0},{NC_STACK_button::BTN_ATT_Y,(int32_t)0},
        {NC_STACK_button::BTN_ATT_W,(int32_t)_screenSize.x},{NC_STACK_button::BTN_ATT_H,(int32_t)_screenSize.y}});
    _GameShell->database_button=panel;if(!panel)return false;
    panel->screen_width=_screenSize.x;panel->screen_height=_screenSize.y;
    const auto l=DatabaseLayout::For(*this);
    auto add=[&](int id,int event,int x,int y,int width,const std::string &title,bool caption=false) {
        NC_STACK_button::button_64_arg b;
        b.tileset_down=caption?16:19;b.tileset_up=caption?16:18;b.field_3A=caption?16:30;
        b.button_type=caption?NC_STACK_button::TYPE_CAPTION:NC_STACK_button::TYPE_BUTTON;
        b.downCode=caption?0:UIWidgets::ALL_DOWN;b.upCode=event;b.pressedCode=0;
        b.xpos=x;b.ypos=y;b.width=width;b.caption=title;b.caption2.clear();b.button_id=id;
        b.flags=NC_STACK_button::FLAG_TEXT|(caption?0:NC_STACK_button::FLAG_BORDER|NC_STACK_button::FLAG_CENTER);
        b.txt_r=_iniColors[68].r;b.txt_g=_iniColors[68].g;b.txt_b=_iniColors[68].b;
        return panel->Add(&b)!=0;
    };
    // Two tabs: Units / Buildings in the Database, single Workshop bar in the Workshop.
    const int half=_screenSize.x/2;
    if(!add(UIWidgets::DB_BTN_UNITS,UIWidgets::DB_UP_UNITS,0,0,half,Locale::Text::OpenUA(Locale::OUA_DB_UNITS)))return false;
    if(!add(UIWidgets::DB_BTN_BUILDINGS,UIWidgets::DB_UP_BUILDINGS,half,0,_screenSize.x-half,Locale::Text::OpenUA(Locale::OUA_DB_BUILDINGS)))return false;
    if(!add(UIWidgets::DB_BTN_PURCHASE,UIWidgets::DB_UP_PURCHASE,0,3*l.line,l.listWidth,"Purchase"))return false;
    if(!add(UIWidgets::DB_LABEL_PAGE,0,0,l.line,l.listWidth," ",true))return false;
    for(int i=0;i<l.rows;++i)
        if(!add(DatabaseLayout::ListButton+i,DatabaseLayout::ListEvent+i,0,l.listTop+i*l.line,l.listWidth," "))return false;
    // Workshop upgrade buttons, placed on their stat lines when the page is filled.
    for(int i=0;i<DatabaseLayout::StatRows;++i)
        if(!add(DatabaseLayout::PlusButton+i,DatabaseLayout::PlusEvent+i,0,0,l.line+4,"+"))return false;
    const int nav[]={Locale::OUA_DB_PREV,Locale::OUA_DB_BACK,Locale::OUA_DB_NEXT};
    for(int i=0;i<3;++i)
        if(!add(UIWidgets::DB_BTN_PREV+i,UIWidgets::DB_UP_PREV+i,i*_screenSize.x/3,l.bottom,_screenSize.x/3,
            (i==0?"< ":"")+Locale::Text::OpenUA(nav[i])+(i==2?" >":"")))return false;
    panel->HideScreen();return true;
}

bool NC_STACK_ypaworld::CreateNetworkControls()
{
    int posLeftPaddingX = (_screenSize.x * 0.3) / 2;

    GuiList::tInit args;
    args = GuiList::tInit();
    args.resizeable = false;
    args.numEntries = 12;
    args.shownEntries = 12;
    args.firstShownEntry = 0;
    args.selectedEntry = 0;
    args.maxShownEntries = 12;
    args.withIcon = false;
    args.entryHeight = _fontH;
    args.entryWidth = dword_5A50B2_h;
    args.enabled = true;
    args.vborder = _fontBorderH;
    args.instantInput = false;
    args.keyboardInput = true;

    args.wheelScroll = true;

    if ( !_GameShell->network_listvw.Init(this, args) )
    {
        ypa_log_out("Unable to create network-listview\n");
        return false;
    }

    int nypos = scaledFontHeight - _fontH;

    _GameShell->network_button = Nucleus::CInit<NC_STACK_button>( {
        {NC_STACK_button::BTN_ATT_X, (int32_t)posLeftPaddingX},
        {NC_STACK_button::BTN_ATT_Y, (int32_t)nypos},
        {NC_STACK_button::BTN_ATT_W, (int32_t)(_screenSize.x - posLeftPaddingX)},
        {NC_STACK_button::BTN_ATT_H, (int32_t)(_screenSize.y - nypos)}});
    if ( !_GameShell->network_button )
    {
        ypa_log_out("Unable to create network-buttonobject\n");
        return false;
    }

    _GameShell->netListY = 3 * (vertMenuSpace + _fontH) + nypos;

    _GameShell->network_listvw.x = posLeftPaddingX;
    _GameShell->network_listvw.y = _GameShell->netListY;

    int v70 = 0;
    NC_STACK_button::button_64_arg btn_64arg;

    btn_64arg.tileset_down = 17;
    btn_64arg.tileset_up = 17;
    btn_64arg.field_3A = 17;
    btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
    btn_64arg.xpos = 0;
    btn_64arg.caption = "???";
    btn_64arg.caption2.clear();
    btn_64arg.downCode = 0;
    btn_64arg.upCode = 0;
    btn_64arg.pressedCode = 0;
    btn_64arg.ypos = 14 * (vertMenuSpace + _fontH);
    btn_64arg.button_id = UIWidgets::NETWORK_MENU_WIDGET_IDS::TXTBOX;
    btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
    btn_64arg.width = dword_5A50B6 * 0.8;
    btn_64arg.txt_r = _iniColors[60].r;
    btn_64arg.txt_g = _iniColors[60].g;
    btn_64arg.txt_b = _iniColors[60].b;

    v70 = 0;

    if ( _GameShell->network_button->Add(&btn_64arg) )
    {
        btn_64arg.tileset_down = 19;
        btn_64arg.tileset_up = 18;
        btn_64arg.xpos = buttonsSpace + dword_5A50B6 * 0.8;
        btn_64arg.field_3A = 30;
        btn_64arg.width = dword_5A50B6 * 0.2 - buttonsSpace;
        btn_64arg.button_type = NC_STACK_button::TYPE_BUTTON;
        btn_64arg.caption = Locale::Text::Netdlg(Locale::NETDLG_SEND);
        btn_64arg.caption2.clear();
        btn_64arg.upCode = 1210;
        btn_64arg.pressedCode = 0;
        btn_64arg.button_id = 1225;
        btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
        btn_64arg.txt_r = _iniColors[68].r;
        btn_64arg.txt_g = _iniColors[68].g;
        btn_64arg.txt_b = _iniColors[68].b;

        if ( _GameShell->network_button->Add(&btn_64arg) )
        {
            int v284 = ((dword_5A50B6 - 3 * buttonsSpace) * 0.25 - 3 * buttonsSpace) * 0.25;

            TileMap *v198 = GFX::Engine.GetTileset(8);

            btn_64arg.tileset_down = 16;
            btn_64arg.tileset_up = 16;
            btn_64arg.field_3A = 16;
            btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
            btn_64arg.ypos = (15 * (vertMenuSpace + _fontH));
            btn_64arg.xpos = 0;
            btn_64arg.width = dword_5A50B6 * 0.4 - 2 * buttonsSpace;
            btn_64arg.caption = Locale::Text::Netdlg(Locale::NETDLG_SELRACE);
            btn_64arg.caption2.clear();
            btn_64arg.downCode = 0;
            btn_64arg.flags = NC_STACK_button::FLAG_TEXT | NC_STACK_button::FLAG_RALIGN;
            btn_64arg.button_id = 1220;
            btn_64arg.txt_r = _iniColors[60].r;
            btn_64arg.txt_g = _iniColors[60].g;
            btn_64arg.txt_b = _iniColors[60].b;

            if ( _GameShell->network_button->Add(&btn_64arg) )
            {
                // The Black Sect and the Sulgogars have no symbol in the font of the
                // original game, so these two buttons have their names.
                auto named = btn_64arg;
                named.tileset_down = 19;
                named.tileset_up = 18;
                named.field_3A = 30;
                named.button_type = NC_STACK_button::TYPE_RADIOBTN;
                named.flags = NC_STACK_button::FLAG_TEXT | NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER;
                named.width = dword_5A50B6 * 0.2 - 2 * buttonsSpace;
                named.caption = named.caption2 = "Black Sect";
                named.downCode = 1260;
                named.button_id = 1235;
                if (!_GameShell->network_button->Add(&named))
                    return false;

                named.xpos = dword_5A50B6 * 0.2;
                named.caption = named.caption2 = "Sulgogars";
                named.downCode = 1261;
                named.button_id = 1230;
                if (!_GameShell->network_button->Add(&named))
                    return false;

                btn_64arg.tileset_down = 8;
                btn_64arg.tileset_up = 8;
                btn_64arg.field_3A = 30;
                btn_64arg.button_type = 4;
                btn_64arg.xpos += btn_64arg.width + 2 * buttonsSpace;
                btn_64arg.width = v198->map[65].w;
                btn_64arg.caption = "A";
                btn_64arg.caption2 = "B";
                btn_64arg.button_id = 1206;
                btn_64arg.downCode = 1204;
                btn_64arg.flags = 0;

                if ( _GameShell->network_button->Add(&btn_64arg) )
                {
                    btn_64arg.caption = "C";
                    btn_64arg.caption2 = "D";
                    btn_64arg.downCode = 1205;
                    btn_64arg.button_id = 1207;
                    btn_64arg.xpos += v284 + buttonsSpace;

                    if ( _GameShell->network_button->Add(&btn_64arg) )
                    {
                        btn_64arg.caption = "E";
                        btn_64arg.caption2 = "F";
                        btn_64arg.downCode = 1206;
                        btn_64arg.button_id = 1208;
                        btn_64arg.xpos += v284 + buttonsSpace;

                        if ( _GameShell->network_button->Add(&btn_64arg) )
                        {
                            btn_64arg.caption = "G";
                            btn_64arg.caption2 = "H";
                            btn_64arg.downCode = 1207;
                            btn_64arg.button_id = 1209;
                            btn_64arg.xpos += v284 + buttonsSpace;

                            if ( _GameShell->network_button->Add(&btn_64arg) )
                            {
                                btn_64arg.tileset_down = 19;
                                btn_64arg.tileset_up = 18;
                                btn_64arg.field_3A = 30;
                                btn_64arg.button_type = NC_STACK_button::TYPE_BUTTON;
                                btn_64arg.xpos += v284 + 2 * buttonsSpace;
                                btn_64arg.width = dword_5A50B2_h - btn_64arg.xpos;
                                btn_64arg.caption = Locale::Text::Netdlg(Locale::NETDLG_BACK);
                                btn_64arg.caption2.clear();
                                btn_64arg.pressedCode = 0;
                                btn_64arg.button_id = 1205;
                                btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
                                btn_64arg.upCode = 1203;
                                btn_64arg.downCode = 1251;
                                btn_64arg.txt_r = _iniColors[68].r;
                                btn_64arg.txt_g = _iniColors[68].g;
                                btn_64arg.txt_b = _iniColors[68].b;

                                if ( _GameShell->network_button->Add(&btn_64arg) )
                                {
                                    btn_64arg.tileset_down = 16;
                                    btn_64arg.xpos = 0;
                                    btn_64arg.ypos = 0;
                                    btn_64arg.tileset_up = 16;
                                    btn_64arg.field_3A = 16;
                                    btn_64arg.width = dword_5A50B2_h;
                                    btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                    btn_64arg.caption = Locale::Text::Netdlg(Locale::NETDLG_SELPROV);
                                    btn_64arg.caption2.clear();
                                    btn_64arg.downCode = 0;
                                    btn_64arg.upCode = 0;
                                    btn_64arg.button_id = UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_TITLE;
                                    btn_64arg.pressedCode = 0;
                                    btn_64arg.flags = NC_STACK_button::FLAG_TEXT;

                                    if ( _GameShell->network_button->Add(&btn_64arg) )
                                    {
                                        btn_64arg.xpos = 0;
                                        btn_64arg.ypos = buttonsSpace + _fontH;
                                        btn_64arg.caption = Locale::Text::Netdlg(Locale::NETDLG_TXT2);
                                        btn_64arg.caption2.clear();
                                        btn_64arg.button_id = UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE1;
                                        btn_64arg.txt_r = _iniColors[60].r;
                                        btn_64arg.txt_g = _iniColors[60].g;
                                        btn_64arg.txt_b = _iniColors[60].b;

                                        if ( _GameShell->network_button->Add(&btn_64arg) )
                                        {
                                            btn_64arg.xpos = 0;
                                            btn_64arg.ypos = 2 * (_fontH + buttonsSpace);
                                            btn_64arg.caption = Locale::Text::Netdlg(Locale::NETDLG_TXT3);
                                            btn_64arg.caption2.clear();
                                            btn_64arg.button_id = UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE2;

                                            if ( _GameShell->network_button->Add(&btn_64arg) )
                                            {
                                                btn_64arg.tileset_down = 19;
                                                btn_64arg.tileset_up = 18;
                                                btn_64arg.button_type = NC_STACK_button::TYPE_BUTTON;
                                                btn_64arg.field_3A = 30;
                                                btn_64arg.xpos = dword_5A50B6 * 0.3;
                                                btn_64arg.ypos = (buttonsSpace + _fontH) * 15.2;
                                                btn_64arg.width = dword_5A50B6 * 0.4;
                                                btn_64arg.caption = Locale::Text::Netdlg(Locale::NETDLG_NEW);
                                                btn_64arg.button_id = UIWidgets::NETWORK_MENU_WIDGET_IDS::BTN_CREATE_SESSTION;
                                                btn_64arg.flags = NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER | NC_STACK_button::FLAG_TEXT;
                                                btn_64arg.downCode = 1251;
                                                btn_64arg.upCode = 1201;
                                                btn_64arg.caption2.clear();
                                                btn_64arg.pressedCode = 0;
                                                btn_64arg.txt_r = _iniColors[68].r;
                                                btn_64arg.txt_g = _iniColors[68].g;
                                                btn_64arg.txt_b = _iniColors[68].b;

                                                if ( _GameShell->network_button->Add(&btn_64arg) )
                                                {
                                                    btn_64arg.xpos = bottomCenteredFirstBtnPosX;
                                                    btn_64arg.ypos = bottomButtonsY + _fontH;
                                                    btn_64arg.width = button1LineWidth;
                                                    btn_64arg.caption = Locale::Text::Netdlg(Locale::NETDLG_NEXT);
                                                    btn_64arg.caption2.clear();
                                                    btn_64arg.pressedCode = 0;
                                                    btn_64arg.button_id = 1201;
                                                    btn_64arg.upCode = 1200;

                                                    if ( _GameShell->network_button->Add(&btn_64arg) )
                                                    {
                                                        btn_64arg.xpos = bottomThirdBtnPosX;
                                                        btn_64arg.ypos = bottomButtonsY + _fontH;
                                                        btn_64arg.width = button1LineWidth;
                                                        btn_64arg.caption = Locale::Text::Common(Locale::CMN_HELP);
                                                        btn_64arg.caption2.clear();
                                                        btn_64arg.upCode = 1250;
                                                        btn_64arg.pressedCode = 0;
                                                        btn_64arg.button_id = 1218;

                                                        if ( _GameShell->network_button->Add(&btn_64arg) )
                                                        {
                                                            btn_64arg.xpos = bottomCenteredSecondBtnPosX;
                                                            btn_64arg.ypos = bottomButtonsY + _fontH;
                                                            btn_64arg.width = button1LineWidth;
                                                            btn_64arg.caption = Locale::Text::Netdlg(Locale::NETDLG_CANCEL);
                                                            btn_64arg.caption2.clear();
                                                            btn_64arg.upCode = 1202;
                                                            btn_64arg.pressedCode = 0;
                                                            btn_64arg.button_id = 1203;

                                                            if ( _GameShell->network_button->Add(&btn_64arg) )
                                                            {
                                                                int v204;

                                                                if ( _screenSize.x < 512 )
                                                                    v204 = 6 * checkBoxWidth;
                                                                else
                                                                    v204 = 4 * checkBoxWidth;

                                                                btn_64arg.tileset_down = 16;
                                                                btn_64arg.tileset_up = 16;
                                                                btn_64arg.field_3A = 16;
                                                                btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                btn_64arg.xpos = v204 + checkBoxWidth;
                                                                btn_64arg.ypos = 4 * (_fontH + buttonsSpace);
                                                                btn_64arg.caption = " ";
                                                                btn_64arg.width = dword_5A50B2_h - v204 - checkBoxWidth;
                                                                btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
                                                                btn_64arg.caption2.clear();
                                                                btn_64arg.downCode = 0;
                                                                btn_64arg.upCode = 0;
                                                                btn_64arg.pressedCode = 0;
                                                                btn_64arg.button_id = 1210;
                                                                btn_64arg.txt_r = _iniColors[60].r;
                                                                btn_64arg.txt_g = _iniColors[60].g;
                                                                btn_64arg.txt_b = _iniColors[60].b;

                                                                if ( _GameShell->network_button->Add(&btn_64arg) )
                                                                {
                                                                    btn_64arg.ypos = 5 * (buttonsSpace + _fontH);
                                                                    btn_64arg.button_id = 1211;

                                                                    if ( _GameShell->network_button->Add(&btn_64arg) )
                                                                    {
                                                                        btn_64arg.ypos = 6 * (buttonsSpace + _fontH);
                                                                        btn_64arg.button_id = 1212;

                                                                        if ( _GameShell->network_button->Add(&btn_64arg) )
                                                                        {
                                                                            btn_64arg.ypos = 7 * (buttonsSpace + _fontH);
                                                                            btn_64arg.button_id = 1213;

                                                                            if ( _GameShell->network_button->Add(&btn_64arg) )
                                                                            {
                                                                                auto extraRow = btn_64arg;
                                                                                for (int row = 4; row < 6; ++row)
                                                                                {
                                                                                    extraRow.ypos = (4 + row) * (_fontH + buttonsSpace);
                                                                                    extraRow.button_id = 1231 + row - 4;
                                                                                    if (!_GameShell->network_button->Add(&extraRow))
                                                                                        return false;
                                                                                }

                                                                                btn_64arg.tileset_down = 8;
                                                                                btn_64arg.tileset_up = 8;
                                                                                btn_64arg.field_3A = 8;
                                                                                btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                btn_64arg.xpos = 0;
                                                                                btn_64arg.width = v204;
                                                                                btn_64arg.caption2.clear();
                                                                                btn_64arg.downCode = 0;
                                                                                btn_64arg.upCode = 0;
                                                                                btn_64arg.ypos = 4 * (_fontH + buttonsSpace);
                                                                                btn_64arg.pressedCode = 0;
                                                                                btn_64arg.caption = " ";
                                                                                btn_64arg.flags = 0;
                                                                                btn_64arg.button_id = 1214;
                                                                                btn_64arg.txt_r = _iniColors[60].r;
                                                                                btn_64arg.txt_g = _iniColors[60].g;
                                                                                btn_64arg.txt_b = _iniColors[60].b;

                                                                                if ( _GameShell->network_button->Add(&btn_64arg) )
                                                                                {
                                                                                    btn_64arg.ypos = 5 * (_fontH + buttonsSpace);
                                                                                    btn_64arg.button_id = 1215;

                                                                                    if ( _GameShell->network_button->Add(&btn_64arg) )
                                                                                    {
                                                                                        btn_64arg.ypos = 6 * (buttonsSpace + _fontH);
                                                                                        btn_64arg.button_id = 1216;

                                                                                        if ( _GameShell->network_button->Add(&btn_64arg) )
                                                                                        {
                                                                                            btn_64arg.ypos = 7 * (buttonsSpace + _fontH);
                                                                                            btn_64arg.button_id = 1217;

                                                                                            if ( _GameShell->network_button->Add(&btn_64arg) )
                                                                                            {
                                                                                                auto extraRow = btn_64arg;
                                                                                                for (int row = 4; row < 6; ++row)
                                                                                                {
                                                                                                    extraRow.ypos = (4 + row) * (_fontH + buttonsSpace);
                                                                                                    extraRow.button_id = 1233 + row - 4;
                                                                                                    if (!_GameShell->network_button->Add(&extraRow))
                                                                                                        return false;
                                                                                                }

                                                                                                btn_64arg.tileset_down = 19;
                                                                                                btn_64arg.tileset_up = 18;
                                                                                                btn_64arg.xpos = 0;
                                                                                                btn_64arg.field_3A = 30;
                                                                                                btn_64arg.button_type = NC_STACK_button::TYPE_CHECKBX;
                                                                                                btn_64arg.width = checkBoxWidth;
                                                                                                btn_64arg.caption = "g";
                                                                                                btn_64arg.caption2 = "g";
                                                                                                btn_64arg.pressedCode = 0;
                                                                                                btn_64arg.button_id = 1219;
                                                                                                btn_64arg.ypos = bottomButtonsY + _fontH;
                                                                                                btn_64arg.downCode = 1208;
                                                                                                btn_64arg.flags = 0;
                                                                                                btn_64arg.upCode = 1209;

                                                                                                if ( _GameShell->network_button->Add(&btn_64arg) )
                                                                                                {
                                                                                                    btn_64arg.tileset_down = 16;
                                                                                                    btn_64arg.tileset_up = 16;
                                                                                                    btn_64arg.field_3A = 16;
                                                                                                    btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                                    btn_64arg.xpos += buttonsSpace + checkBoxWidth;
                                                                                                    btn_64arg.width = button1LineWidth - checkBoxWidth - buttonsSpace;
                                                                                                    btn_64arg.caption = Locale::Text::Netdlg(Locale::NETDLG_READY);
                                                                                                    btn_64arg.caption2.clear();
                                                                                                    btn_64arg.downCode = 0;
                                                                                                    btn_64arg.upCode = 0;
                                                                                                    btn_64arg.pressedCode = 0;
                                                                                                    btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
                                                                                                    btn_64arg.button_id = 1221;

                                                                                                    if ( _GameShell->network_button->Add(&btn_64arg) )
                                                                                                    {
                                                                                                        btn_64arg.xpos = 0;
                                                                                                        btn_64arg.tileset_down = 16;
                                                                                                        btn_64arg.tileset_up = 16;
                                                                                                        btn_64arg.field_3A = 16;
                                                                                                        btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                                        btn_64arg.ypos = 3 * (_fontH + buttonsSpace);
                                                                                                        btn_64arg.width = dword_5A50B6 * 0.3;
                                                                                                        btn_64arg.caption = Locale::Text::Get(Locale::LBL_YOUPLAY, Locale::DefaultStrings::YouPlay);
                                                                                                        btn_64arg.caption2.clear();
                                                                                                        btn_64arg.downCode = 0;
                                                                                                        btn_64arg.upCode = 0;
                                                                                                        btn_64arg.pressedCode = 0;
                                                                                                        btn_64arg.button_id = 1227;
                                                                                                        btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
                                                                                                        btn_64arg.txt_r = _iniColors[68].r;
                                                                                                        btn_64arg.txt_g = _iniColors[68].g;
                                                                                                        btn_64arg.txt_b = _iniColors[68].b;

                                                                                                        if ( _GameShell->network_button->Add(&btn_64arg) )
                                                                                                        {
                                                                                                            btn_64arg.xpos = dword_5A50B6 * 0.3;
                                                                                                            btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                                            btn_64arg.width = dword_5A50B6 * 0.7;
                                                                                                            btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
                                                                                                            btn_64arg.button_id = 1226;
                                                                                                            btn_64arg.caption = "...";

                                                                                                            if ( _GameShell->network_button->Add(&btn_64arg) )
                                                                                                            {
                                                                                                                btn_64arg.tileset_down = 16;
                                                                                                                btn_64arg.tileset_up = 16;
                                                                                                                btn_64arg.field_3A = 16;
                                                                                                                btn_64arg.button_type = NC_STACK_button::TYPE_CAPTION;
                                                                                                                btn_64arg.xpos = 0;
                                                                                                                btn_64arg.ypos = (14 * (vertMenuSpace + _fontH));
                                                                                                                btn_64arg.width = dword_5A50B2_h;
                                                                                                                btn_64arg.caption = Locale::Text::Advanced(Locale::ADV_REFRESHSESS);
                                                                                                                btn_64arg.caption2.clear();
                                                                                                                btn_64arg.downCode = 0;
                                                                                                                btn_64arg.upCode = 0;
                                                                                                                btn_64arg.pressedCode = 0;
                                                                                                                btn_64arg.button_id = 1228;
                                                                                                                btn_64arg.flags = NC_STACK_button::FLAG_TEXT;
                                                                                                                btn_64arg.txt_r = _iniColors[60].r;
                                                                                                                btn_64arg.txt_g = _iniColors[60].g;
                                                                                                                btn_64arg.txt_b = _iniColors[60].b;

                                                                                                                if ( _GameShell->network_button->Add(&btn_64arg) )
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
    if ( !v70 )
    {
        ypa_log_out("Unable to add network-button\n");
        return false;
    }
    NC_STACK_button::button_66arg v228;
    v228.butID = 1210;
    v228.field_4 = 0;
    _GameShell->network_button->Disable(&v228);

    v228.butID = 1211;
    _GameShell->network_button->Disable(&v228);

    v228.butID = 1212;
    _GameShell->network_button->Disable(&v228);

    v228.butID = 1213;
    _GameShell->network_button->Disable(&v228);

    v228.butID = 1214;
    _GameShell->network_button->Disable(&v228);

    v228.butID = 1215;
    _GameShell->network_button->Disable(&v228);

    v228.butID = 1216;
    _GameShell->network_button->Disable(&v228);

    v228.butID = 1217;
    _GameShell->network_button->Disable(&v228);

        // OpenNeoUA: remove deprecated online-help button from Network.
    _GameShell->network_button->Remove(1218);

_GameShell->network_button->HideScreen();
    return true;
}
