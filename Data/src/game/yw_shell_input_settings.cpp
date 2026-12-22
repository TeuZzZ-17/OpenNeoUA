// Game shell input: key configuration and settings screens. Called by yw_shell_input.cpp.
#include <inttypes.h>
#include <string.h>
#include <algorithm>
#include <iterator>
#include <cctype>
#include <cmath>
#include "common/includes.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "system/framepacer.h"
#include "gui/font.h"
#include "gui/button.h"
#include "game/yw_net.h"
#include "platform/windp.h"
#include <math.h>
#include "gui/uamsgbox.h"
#include "common/env.h"
#include "system/movie.h"
#include "system/inivals.h"
#include "system/system.h"
#include "nucleus/loaders.h"
#include "nucleus/obj3d.h"
#include "game/ypaflyer.h"
#include "common/utils.h"
#include "nucleus/IFFile.h"
#include "world/gunrotation.h"
#include "game/yw_shell_menus.h"
#include "game/model_preview.h"

// Key configuration screen.
void UserData::ShellInputKeyConfig()
{
    NC_STACK_button::button_66arg v410;

    if ( EnvMode == ENVMODE_INPUT )
    {
        if ( !keyCatchMode && Input->HotKeyID == 43 )
            p_YW->_helpURL = Locale::Text::Help(Locale::HELP_INPUTCONF);

        if ( Input->KbdLastHit != Input::KC_NONE )
        {
            if ( keyCatchMode )
            {
                input_listview.listFlags &= ~GuiList::GLIST_FLAG_KEYB_INPUT;

                if ( !Input::Engine.KeyTitle.at( Input->KbdLastHit ).empty() )
                {
                    const int16_t capturedKey = Input->KbdLastHit;
                    const bool positiveSlot = confFirstKey;

                    if ( InputKeyUsesOtherSlot(this, inpListActiveElement, positiveSlot, capturedKey) )
                    {
                        pendingInputTarget = inpListActiveElement;
                        pendingInputKeyCode = capturedKey;
                        pendingInputPositiveSlot = positiveSlot;

                        const std::string conflictNames =
                            InputKeyConflictNames(this, inpListActiveElement, positiveSlot, capturedKey);
                        ShowMenuMsgBox(
                            MENU_MSGBOX_INPUT_KEY_CONFLICT,
                            fmt::sprintf(Locale::Text::OpenUA(Locale::OUA_KEY_CONFLICT_FORMAT),
                                         Input::Engine.KeyTitle.at(capturedKey), conflictNames),
                            Locale::Text::OpenUA(Locale::OUA_KEY_CONFLICT_REASSIGN),
                            false);
                    }
                    else
                    {
                        ApplyCapturedInputKey(this, inpListActiveElement, positiveSlot, capturedKey);
                    }
                }
                Input->KbdLastHit = Input::KC_NONE;
            }
            else
            {
                input_listview.listFlags |= GuiList::GLIST_FLAG_KEYB_INPUT;

                if ( Input->KbdLastHit == Input::KC_BACKSPACE  || Input->KbdLastHit == Input::KC_DELETE)
                {
                    if (InputConfig[inpListActiveElement].Type != World::INPUT_BIND_TYPE_SLIDER)
                        InputConfig[inpListActiveElement].PKeyCode = 0;
                }
                else if ( Input->KbdLastHit == Input::KC_RETURN )
                {
                                

                    InputConfig[inpListActiveElement].SetFlags = (TInputConf::IF_FIRST | TInputConf::IF_SECOND);
                    keyCatchMode = true;
                    if ( InputConfig[inpListActiveElement].Type == World::INPUT_BIND_TYPE_SLIDER )
                        confFirstKey = false;
                }
                else if ( Input->KbdLastHit == Input::KC_ESCAPE )
                {
                    InputPageCancel();
                }
            }
        }
    }

    if ( InputConfig[inpListActiveElement].Type == World::INPUT_BIND_TYPE_SLIDER )
    {
        v410.field_4 = 0;
        v410.butID = 1056;
        button_input_button->Disable(&v410);
    }
    else
    {
        v410.field_4 = 0;
        v410.butID = 1056;
        button_input_button->Enable(&v410);
    }

    NC_STACK_button::ResCode r = button_input_button->ProcessWidgetsEvents(Input);

    if ( r )
    {

        if (r.code == 1050)
        {
            confJoystickEnabled = true;
            inputChangedParts |= ICHG_JOYSTICK;
        }
        else if (r.code == 1051)
        {
            confJoystickEnabled = false;
            inputChangedParts |= ICHG_JOYSTICK;
        }
        else if (r.code == 1052) // on OK press
        {
            if ( inputChangedParts & ICHG_JOYSTICK )
            {
                joystickEnabled = confJoystickEnabled;
                if ( confJoystickEnabled )
                    p_YW->_preferences &= ~World::PREF_JOYDISABLE;
                else
                    p_YW->_preferences |= World::PREF_JOYDISABLE;
            }

            if ( inputChangedParts & ICHG_ALTJOYSTICK )
            {
                altJoystickEnabled = confAltJoystickEnabled;
                if ( confAltJoystickEnabled )
                    p_YW->_preferences |= World::PREF_ALTJOYSTICK;
                else
                    p_YW->_preferences &= ~World::PREF_ALTJOYSTICK;
            }

            if ( inputChangedParts & ICHG_FORCEFEEDBACK )
            {
                if ( confFFEnabled )
                    p_YW->_preferences &= ~World::PREF_FFDISABLE;
                else
                    p_YW->_preferences |= World::PREF_FFDISABLE;
            }

            inputChangedParts = 0;
            sub_46D2B4();
            InputConfCopyToBackup();
            if ( !UserName.empty() )
                SaveSettings();

            button_input_button->HideScreen();

            titel_button->ShowScreen();

            p_YW->GuiWinClose( &input_listview );
            EnvMode = ENVMODE_TITLE;
        }
        else if (r.code == 1053)
        {
            ShowMenuMsgBox(MENU_MSGBOX_RESTORE_DEFAULT_KEYS,
                           Locale::Text::OpenUA(Locale::OUA_RESTORE_DEFAULT_KEYS_TITLE),
                           Locale::Text::OpenUA(Locale::OUA_RESTORE_DEFAULT_KEYS_TEXT), false);
        }
        else if (r.code == 1054)
        {
            InputPageCancel();
        }
        else if ( r.code == 1055 )
        {
            confFFEnabled = false;
            inputChangedParts |= ICHG_FORCEFEEDBACK;
        }
        else if ( r.code == 1056 )
        {
            confFFEnabled = true;
            inputChangedParts |= ICHG_FORCEFEEDBACK;
        }
        else if ( r.code == 1057 )
        {
            InputConfig[ inpListActiveElement ].PKeyCode = 0;
        }
        else if ( r.code == 1058 )
        {
            confAltJoystickEnabled = true;
            inputChangedParts |= ICHG_ALTJOYSTICK;
        }
        else if ( r.code == 1059 )
        {
            confAltJoystickEnabled = false;
            inputChangedParts |= ICHG_ALTJOYSTICK;
        }
        else if ( r.code == 1250 )
        {
            p_YW->_helpURL = Locale::Text::Help(Locale::HELP_INPUTCONF);
            keyCatchMode = false;
        }
    }

    if ( EnvMode == ENVMODE_INPUT )
    {
        input_listview.InputHandle(p_YW, Input);

        inpListActiveElement = InputBindingFromDisplayIndex(input_listview.selectedEntry);
        if ( inpListActiveElement <= 0 )
            inpListActiveElement = World::INPUT_BIND_PAUSE;

        if ( input_listview.listFlags & GuiList::GLIST_FLAG_IN_SELECT )
        {
            InputConfig[ inpListActiveElement ].SetFlags = 0;
            confFirstKey = true;
            keyCatchMode = false;
        }
        input_listview.Formate(p_YW);
    }
}

// Settings screen and its graphics page.
void UserData::ShellInputSettings()
{
    NC_STACK_button::button_66arg v408;

    if ( EnvMode == ENVMODE_SETTINGS && atmospherePageActive )
    {
        if (Input->KbdLastHit == Input::KC_ESCAPE)
        {
            AtmosphereOptionsCancel();
        }
        else
        {
            NC_STACK_button::ResCode atmosphereResult = atmosphere_button->ProcessWidgetsEvents(Input);
            if (atmosphereResult)
            {

                if (atmosphereResult.code == 1450)
                    AtmosphereOptionsSave();
                else if (atmosphereResult.code == 1452)
                    AtmosphereOptionsCancel();
                else if (atmosphereResult.code == 1449)
                    CycleGraphicProfile();
                else if (atmosphereResult.code == 1453)
                {
                    AtmosphereOptionsApplyLive();
                    graphicPresetInput.clear();
                    ShowConfirmDialog(7, Locale::Text::OpenUA(Locale::OUA_PRESET_NAME), "_", 0);
                }
                else if (atmosphereResult.code == 1136)
                    CyclePaletteTheme();
                else if (atmosphereResult.code >= 1600 + ATMOPT_SLIDER_COUNT &&
                         atmosphereResult.code < 1600 + ATMOPT_COUNT)
                    SetAtmosphereToggle(atmosphereResult.code - 1600, true);
                else if (atmosphereResult.code >= 1700 + ATMOPT_SLIDER_COUNT &&
                         atmosphereResult.code < 1700 + ATMOPT_COUNT)
                    SetAtmosphereToggle(atmosphereResult.code - 1700, false);
            }

            if (atmospherePageActive)
                AtmosphereOptionsApplyLive();
        }
    }
    else if ( EnvMode == ENVMODE_SETTINGS )
    {
        if ( Input->KbdLastHit == Input::KC_RETURN )
        {
                        

            if ( video_listvw.IsClosed() && d3d_listvw.IsClosed() )
            {
                if ( _settingsChangeOptions & 1 && _gfxMode != p_YW->_gfxMode && _gfxMode )
                {
                    ShowConfirmDialog(5, Locale::Text::Dialogs(Locale::DLG_S_RESCHANGE)
                                , Locale::Text::Dialogs(Locale::DLG_S_RESWARN), 0);
                }
                else
                {
                    sb_0x46aa8c();
                }
            }

            if ( video_listvw.IsOpen() )
            {
                p_YW->GuiWinClose( &video_listvw );

                if ( video_listvw.IsClosed() )
                {
                    v408.butID = 1156;
                    v408.field_4 = 2;

                    video_button->SetState(&v408);
                }

                _settingsChangeOptions |= 1;
                sub_46C5F0();
            }

        }
        else if ( Input->KbdLastHit == Input::KC_ESCAPE )
        {
            sub_46A3C0();
            EnvMode = ENVMODE_TITLE;
        }
        if ( Input->HotKeyID == 43 )
            p_YW->_helpURL = Locale::Text::Help(Locale::HELP_SETTINGS);
    }


    NC_STACK_button::ResCode r = video_button->ProcessWidgetsEvents(Input);

    if ( r )
    {

        if ( r.code == 1100 )
        {
            p_YW->GuiWinOpen( &video_listvw );
            SFXEngine::SFXe.startSound(&samples1_info, 7);

            Input->ClickInf.flag &= ~TClickBoxInf::FLAG_LM_DOWN;
        }
        else if ( r.code == 1101 )
        {
            p_YW->GuiWinClose( &video_listvw );
        }
        else if ( r.code == 1102 )
        {
            _settingsChangeOptions |= 0x10;
            confGFXFlags |= World::GFX_FLAG_FARVIEW;
        }
        else if ( r.code == 1103 )
        {
            confGFXFlags &= ~World::GFX_FLAG_FARVIEW;
            _settingsChangeOptions |= 0x10;
        }
        else if ( r.code == 1106 )
        {
            _settingsChangeOptions |= 8;
            confGFXFlags |= World::GFX_FLAG_SKYRENDER;
        }
        else if ( r.code == 1107 )
        {
            confGFXFlags &= ~World::GFX_FLAG_SKYRENDER;
            _settingsChangeOptions |= 8;
        }
        else if ( r.code == 1108 )
        {
            _settingsChangeOptions |= 0x40;
        }
        else if ( r.code == 1111 )
        {
            _settingsChangeOptions |= 2;
            confSoundFlags &= ~World::SF_INVERTLR;
        }
        else if ( r.code == 1112 )
        {
            confSoundFlags |= World::SF_INVERTLR;
            _settingsChangeOptions |= 2;
        }
        else if ( r.code == 1113 )
        {
            confGFXFlags |= World::GFX_FLAG_16BITTEXTURE;
            _settingsChangeOptions |= 4;
        }
        else if ( r.code == 1114 )
        {
            confGFXFlags &= ~World::GFX_FLAG_16BITTEXTURE;
            _settingsChangeOptions |= 4;
        }
        else if ( r.code == 1115 )
        {
            SFXEngine::SFXe.startSound(&samples1_info, 0);
            _settingsChangeOptions |= 0x80;
        }
        else if ( r.code == 1117 )
        {
            SFXEngine::SFXe.sub_424000(&samples1_info, 0);
        }
        else if ( r.code == 1118 )
        {
            _settingsChangeOptions |= 0x100;
        }
        else if ( r.code == 1141 )
        {
            _settingsChangeOptions |= SETTINGS_CHANGE_AMBIENT_VOLUME;
        }
        // OpenNeoUA: modern graphics options
        else if ( r.code == 1320 ) // Advanced Graphics Settings page
        {
            ShowAtmosphereOptionsMenu();
        }
        else if ( r.code == 1321 ) // Reset main Options page to factory defaults
        {
            ResetOptionsToDefaults();
        }
        else if ( r.code == 1306 ) // Blending cycle
        {
            if ( !(_settingsChangeOptions & SETTINGS_CHANGE_BLENDING) )
                ShowMenuMsgBox(0, Locale::Text::OpenUA(Locale::OUA_RESTART_REQUIRED_TITLE), Locale::Text::OpenUA(Locale::OUA_RESTART_REQUIRED_TEXT), true);
            confBlending = CycleBlending(confBlending);
            video_button->SetText(1183, BlendingLabel(confBlending));
            _settingsChangeOptions |= SETTINGS_CHANGE_BLENDING;
        }
        else if ( r.code == 1312 ) // FPS Limit cycle
        {
            confMaxFps = System::CycleFrameRateLimit(confMaxFps);
            video_button->SetText(1187, std::to_string(confMaxFps));
            _settingsChangeOptions |= SETTINGS_CHANGE_MAXFPS;
        }
        else if ( r.code == 1313 ) // Genesis List Order cycle
        {
            confGenesisListOrder = CycleGenesisListOrder(confGenesisListOrder);
            video_button->SetText(1188, GenesisListOrderLabel(confGenesisListOrder));
        }
        else if ( r.code == 1307 ) // Intro Movies checkbox (checked)
        {
            confMoviePlayer = true;
            _settingsChangeOptions |= SETTINGS_CHANGE_MOVIE_PLAYER;
        }
        else if ( r.code == 1308 ) // Intro Movies checkbox (unchecked)
        {
            confMoviePlayer = false;
            _settingsChangeOptions |= SETTINGS_CHANGE_MOVIE_PLAYER;
        }
        else if ( r.code == 1311 ) // Menu Font cycle
        {
            bool alreadyWarnedForMenuFont = (_settingsChangeOptions & SETTINGS_CHANGE_MENU_FONT) != 0;
            std::string oldMenuFont = confMenuFont;
            CycleMenuFont();
            if ( (_settingsChangeOptions & SETTINGS_CHANGE_MENU_FONT) &&
                 !alreadyWarnedForMenuFont &&
                 StriCmp(oldMenuFont, confMenuFont) )
                ShowMenuMsgBox(0, Locale::Text::OpenUA(Locale::OUA_RESTART_REQUIRED_TITLE), Locale::Text::OpenUA(Locale::OUA_RESTART_REQUIRED_TEXT), true);
        }
        else if ( r.code == 1314 ) // Retro Interface checkbox (checked)
        {
            confInterfaceStyle = GFX::VirtualUIStyle::RETRO;
            _settingsChangeOptions |= SETTINGS_CHANGE_INTERFACE_STYLE;
        }
        else if ( r.code == 1315 ) // Retro Interface checkbox (unchecked)
        {
            confInterfaceStyle = GFX::VirtualUIStyle::SMOOTH;
            _settingsChangeOptions |= SETTINGS_CHANGE_INTERFACE_STYLE;
        }
        else if ( r.code == 1322 ) // Retro Cursors checkbox (checked)
        {
            confRetroCursors = true;
            _settingsChangeOptions |= SETTINGS_CHANGE_RETRO_CURSORS;
        }
        else if ( r.code == 1323 ) // Retro Cursors checkbox (unchecked)
        {
            confRetroCursors = false;
            _settingsChangeOptions |= SETTINGS_CHANGE_RETRO_CURSORS;
        }
        else if ( r.code == 1318 ) // Hide Map Border Walls checkbox (checked)
        {
            confHideMapBorderWalls = true;
            _settingsChangeOptions |= SETTINGS_CHANGE_HIDE_MAP_BORDER_WALLS;
        }
        else if ( r.code == 1319 ) // Hide Map Border Walls checkbox (unchecked)
        {
            confHideMapBorderWalls = false;
            _settingsChangeOptions |= SETTINGS_CHANGE_HIDE_MAP_BORDER_WALLS;
        }
        else if ( r.code == 1324 ) // Weapon Collision checkbox (checked)
        {
            confWeaponVsWeaponCollision = true;
            _settingsChangeOptions |= SETTINGS_CHANGE_WEAPON_VS_WEAPON_COLLISION;
        }
        else if ( r.code == 1325 ) // Weapon Collision checkbox (unchecked)
        {
            confWeaponVsWeaponCollision = false;
            _settingsChangeOptions |= SETTINGS_CHANGE_WEAPON_VS_WEAPON_COLLISION;
        }
        else if ( r.code == 1326 ) // Host Station Death Slow-Mo checkbox (checked)
        {
            confRoboDeathSlowMo = true;
            _settingsChangeOptions |= SETTINGS_CHANGE_ROBO_DEATH_SLOWMO;
        }
        else if ( r.code == 1327 ) // Host Station Death Slow-Mo checkbox (unchecked)
        {
            confRoboDeathSlowMo = false;
            _settingsChangeOptions |= SETTINGS_CHANGE_ROBO_DEATH_SLOWMO;
        }
        else if ( r.code == 1328 ) // Special Abilities checkbox (checked)
        {
            confSpecialAbilities = true;
            _settingsChangeOptions |= SETTINGS_CHANGE_SPECIAL_ABILITIES;
        }
        else if ( r.code == 1329 ) // Special Abilities checkbox (unchecked)
        {
            confSpecialAbilities = false;
            _settingsChangeOptions |= SETTINGS_CHANGE_SPECIAL_ABILITIES;
        }
        else if ( r.code == 1124 )
        {
            if ( (_settingsChangeOptions & 1) &&  _gfxMode != p_YW->_gfxMode && _gfxMode )
            {
                ShowConfirmDialog(5, Locale::Text::Dialogs(Locale::DLG_S_RESCHANGE)
                            , Locale::Text::Dialogs(Locale::DLG_S_RESWARN), 0);
            }
            else
            {
                sb_0x46aa8c();
            }
        }
        else if ( r.code == 1125 ) // Options CANCEL
        {
            sub_46A3C0();
        }
        else if ( r.code == 1126 )
        {
            confEnemyIndicator = true;
            _settingsChangeOptions |= 0x20;
        }
        else if ( r.code == 1127 )
        {
            confEnemyIndicator = false;
            _settingsChangeOptions |= 0x20;
        }
        else if ( r.code == 1128 )
        {
            _settingsChangeOptions |= 0x200;
            confSoundFlags |= World::SF_CDSOUND;
        }
        else if ( r.code == 1129 )
        {
            confSoundFlags &= ~World::SF_CDSOUND;
            _settingsChangeOptions |= 0x200;
        }
        else if ( r.code == 1130 )
        {
            _settingsChangeOptions |= 0x400;
            confGFXFlags |= World::GFX_FLAG_WINDOWED;
        }
        else if ( r.code == 1131 )
        {
            confGFXFlags &= ~World::GFX_FLAG_WINDOWED;
            _settingsChangeOptions |= 0x400;
        }
        else if ( r.code == 1132 )
        {
            _settingsChangeOptions |= 0x800;
            confGFXFlags |= World::GFX_FLAG_SOFTMOUSE;
        }
        else if ( r.code == 1133 )
        {
            confGFXFlags &= ~World::GFX_FLAG_SOFTMOUSE;
            _settingsChangeOptions |= 0x800;
        }
        else if ( r.code == 1134 )
        {
            p_YW->GuiWinOpen( &d3d_listvw );
            SFXEngine::SFXe.startSound(&samples1_info, 7);

            Input->ClickInf.flag &= ~TClickBoxInf::FLAG_LM_DOWN;
        }
        else if ( r.code == 1135 )
        {
            p_YW->GuiWinClose( &d3d_listvw );
        }
        else if ( r.code == 1136 )
        {
            CyclePaletteTheme();
        }
        else if ( r.code == 1137 )
        {
            confPlayerRoboAIBehavior = true;
            _settingsChangeOptions |= SETTINGS_CHANGE_PLAYER_ROBO_AI_BEHAVIOR;
        }
        else if ( r.code == 1138 )
        {
            confPlayerRoboAIBehavior = false;
            _settingsChangeOptions |= SETTINGS_CHANGE_PLAYER_ROBO_AI_BEHAVIOR;
        }
        else if ( r.code == 1139 )
        {
            confSpectatorMode = true;
            _settingsChangeOptions |= SETTINGS_CHANGE_SPECTATOR_MODE;
        }
        else if ( r.code == 1140 )
        {
            confSpectatorMode = false;
            _settingsChangeOptions |= SETTINGS_CHANGE_SPECTATOR_MODE;
        }
        else if ( r.code == 1316 )
        {
            confPlayAsOtherFactions = true;
            _settingsChangeOptions |= SETTINGS_CHANGE_PLAY_AS_OTHER_FACTIONS;
        }
        else if ( r.code == 1317 )
        {
            confPlayAsOtherFactions = false;
            _settingsChangeOptions |= SETTINGS_CHANGE_PLAY_AS_OTHER_FACTIONS;
        }
        else if ( r.code == 1250 )
            p_YW->_helpURL = Locale::Text::Help(Locale::HELP_SETTINGS);
    }

    if ( EnvMode == ENVMODE_SETTINGS && video_listvw.IsOpen() )
    {
        video_listvw.InputHandle(p_YW, Input);

        if ( video_listvw.listFlags & GuiList::GLIST_FLAG_SEL_DONE )
        {
            _settingsChangeOptions |= 1;

            if (!remoteMode)
                sub_46C5F0();
        }

        if ( video_listvw.IsClosed() )
        {
            v408.field_4 = 2;
            v408.butID = 1156;

            video_button->SetState(&v408);
        }

        video_listvw.Formate(p_YW);
    }

    if ( EnvMode == ENVMODE_SETTINGS && d3d_listvw.IsOpen() )
    {
        d3d_listvw.InputHandle(p_YW, Input);

        if ( d3d_listvw.listFlags & GuiList::GLIST_FLAG_SEL_DONE )
        {
            _settingsChangeOptions |= 0x1000;

            if (!remoteMode)
                UpdateSelected3DDevFromList();
        }

        if ( d3d_listvw.IsClosed() )
        {
            v408.field_4 = 2;
            v408.butID = 1172;

            video_button->SetState(&v408);
        }

        d3d_listvw.Formate(p_YW);
    }

    NC_STACK_button::Slider *v67 = video_button->GetSliderData(1159);

    video_button->SetText(1158, fmt::sprintf("%d", v67->value));
    confFxNumber = v67->value;

    v67 = video_button->GetSliderData(1152);

    video_button->SetText(1153, fmt::sprintf("%d", v67->value));
    confSoundVolume = v67->value;

    SFXEngine::SFXe.setMasterVolume(confSoundVolume);

    v67 = video_button->GetSliderData(1154);

    video_button->SetText(1155, fmt::sprintf("%d", v67->value));
    confMusicVolume = v67->value;

    SFXEngine::SFXe.SetMusicVolume(confMusicVolume);

    v67 = video_button->GetSliderData(1191);
    if ( v67 )
    {
        video_button->SetText(1192, fmt::sprintf("%d", v67->value));
        if ( confAmbientSoundVolume != v67->value )
            _settingsChangeOptions |= SETTINGS_CHANGE_AMBIENT_VOLUME;
        confAmbientSoundVolume = v67->value;
    }
}
