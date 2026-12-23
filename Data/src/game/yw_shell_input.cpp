// Game shell (menus) input handling: UserData::GameShellUiHandleInput.
// Game shell menus: save/load, language, about, network entry, sounds and the big shell input handler (GameShellUiHandleInput).
// Related areas live in yw_options.cpp (options, atmosphere and graphic profiles), yw_database.cpp (the database screen)
// and yw_input_config.cpp (key configuration). Shared helpers: yw_shell_menus.h.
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
#include "world/net_factions.h"
#include "nucleus/loaders.h"
#include "nucleus/obj3d.h"
#include "game/ypaflyer.h"
#include "common/utils.h"
#include "nucleus/IFFile.h"
#include "world/gunrotation.h"
#include "game/yw_shell_menus.h"
#include "game/model_preview.h"

void UserData::GameShellUiHandleInput()
{
    int v3 = 0;

    if ( _menuMsgBox )
    {
        Gui::UAMessageBox *menuBox = _menuMsgBox->GetMsgBox();

        if ( !_menuMsgBox->IsEnabled() && menuBox->Result != 0 )
        {
            const uint8_t result = menuBox->Result;
            const int msgBoxCode = _menuMsgBoxCode;
            menuBox->Result = 0;
            _menuMsgBoxCode = 0;

            if ( msgBoxCode == MENU_MSGBOX_RESTORE_DEFAULT_KEYS )
            {
                if ( result == 1 )
                    InputConfigRestoreDefault();
            }
            else if ( msgBoxCode == MENU_MSGBOX_INPUT_KEY_CONFLICT )
            {
                if ( result == 1 &&
                     pendingInputTarget > 0 && pendingInputTarget < World::INPUT_BIND_MAX &&
                     pendingInputKeyCode != Input::KC_NONE )
                {
                    ClearInputKeyConflicts(this, pendingInputTarget,
                                           pendingInputPositiveSlot, pendingInputKeyCode);
                    ApplyCapturedInputKey(this, pendingInputTarget,
                                          pendingInputPositiveSlot, pendingInputKeyCode);
                }

                // Cancel leaves key-capture active on the same slot so the player
                // can immediately choose a different key. No binding is changed.
                ClearPendingInputKey(this);
                Input->ClickInf.flag = 0;
                Input->KbdLastHit = Input::KC_NONE;
                Input->KbdLastDown = Input::KC_NONE;
                Input->chr = 0;
                Input->HotKeyID = -1;
                return;
            }
        }

        // The classic menu message box is modal for the old settings UI.
        // Do not let the click that confirms/cancels also activate controls
        // underneath it.
        if ( _menuMsgBox->IsEnabled() )
            return;
    }

    if ( Input->ClickInf.flag & TClickBoxInf::FLAG_BTN_DOWN )
        SFXEngine::SFXe.startSound(&samples1_info, 3);

    if ( netSelMode != NETSCREEN_MODE_SELECT )
        yw_HandleNetMsg(p_YW);

    if ( netSelMode == NETSCREEN_SESSION_SELECT )
    {
        if ( p_YW->_netDriver->GetProvType() == 4 )
        {
            if ( modemAskSession )
            {
                if ( Input->KbdLastHit == Input::KC_SPACE )
                {
                    GFX::Engine.windd_func320(nullptr);
                    p_YW->_netDriver->EnumSessions(nullptr);
                    GFX::Engine.windd_func321(nullptr);
                }
            }
        }
        else if ( p_YW->_netDriver->GetProvType() != 3 || Input->KbdLastHit == Input::KC_SPACE )
        {
            p_YW->_netDriver->EnumSessions(nullptr);
        }
    }

    NC_STACK_button::button_66arg v408;
    NC_STACK_button::button_66arg v410;

    v410.field_4 = 0;
    v410.butID = 1015;
    sub_bar_button->Disable(&v410);
    v410.butID = 1011;
    sub_bar_button->Disable(&v410);
    v410.butID = 1019;
    sub_bar_button->Disable(&v410);
    v410.butID = 1014;
    sub_bar_button->Disable(&v410);
    v410.butID = 1013;
    sub_bar_button->Disable(&v410);
    v410.butID = 1020;
    sub_bar_button->Disable(&v410);
    v410.butID = 1027;
    sub_bar_button->Disable(&v410);

    v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_INPUT_SETTINGS;
    titel_button->Disable(&v410);
    v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_OPTIONS;
    titel_button->Disable(&v410);
    v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_SAVE_LOAD;
    titel_button->Disable(&v410);
    v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_ABOUT;
    titel_button->Disable(&v410);
    v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_QUIT;
    titel_button->Disable(&v410);
    v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_SINGLE_PLAYER;
    titel_button->Disable(&v410);
    v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_HELP;
    titel_button->Disable(&v410);
    v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_MULTIPLAYER;
    titel_button->Disable(&v410);

    NC_STACK_button::button_arg76 v393;
    v393.ypos = -1;
    v393.width = -1;
    v393.butID = 1014;
    v393.xpos = 0;
    sub_bar_button->setXYWidth(&v393);

    v393.butID = 1019;
    v393.xpos = p_YW->_screenSize.x - dword_5A50B6_h;
    sub_bar_button->setXYWidth(&v393);

    v393.butID = 1011;
    v393.xpos = buttonsSpace + dword_5A50B6_h;
    sub_bar_button->setXYWidth(&v393);

    sub_bar_button->SetText(1019,  Locale::Text::GlobMap(Locale::GLOBMAP_GOBACK));

    if ( p_YW->_levelInfo.State != TLevelInfo::STATE_MENU )
    {
        if ( p_YW->_levelInfo.State != TLevelInfo::STATE_DEBRIEFING && !GameIsOver )
        {
            v410.butID = 1014;
            sub_bar_button->Enable(&v410);

            v393.butID = 1014;
            v393.xpos = p_YW->_screenSize.x - dword_5A50B6_h;
            sub_bar_button->setXYWidth(&v393);

            v393.butID = 1019;
            v393.xpos = 0;
            sub_bar_button->setXYWidth(&v393);

            sub_bar_button->SetText(1019,
                                    p_YW->_levelInfo.State == TLevelInfo::STATE_BRIEFING
                                        ? Locale::Text::OpenUA(Locale::OUA_QUIT_MISSION)
                                        : Locale::Text::Advanced(Locale::ADV_BACK));
        }

        if ( p_YW->_levelInfo.State == TLevelInfo::STATE_DEBRIEFING )
        {
            v410.butID = 1011;
            sub_bar_button->Enable(&v410);

            v393.butID = 1011;
            v393.xpos = 0;
            sub_bar_button->setXYWidth(&v393);

            sub_bar_button->SetText(1011, Locale::Text::OpenUA(Locale::OUA_REPLAY_BRIEFING));
            sub_bar_button->SetText(1019, Locale::Text::OpenUA(Locale::OUA_COMPLETE_MISSION));

            if ( p_YW->CanRestartCompletedMission() )
            {
                int restartWidth = p_YW->_screenSize.x * 0.36;

                v410.butID = 1027;
                sub_bar_button->Enable(&v410);

                v393.butID = 1027;
                v393.xpos = (p_YW->_screenSize.x - restartWidth) / 2;
                v393.width = restartWidth;
                sub_bar_button->setXYWidth(&v393);
                sub_bar_button->SetText(1027, Locale::Text::OpenUA(Locale::OUA_RESTART_MISSION));
            }
        }

        v410.butID = 1019;
        sub_bar_button->Enable(&v410);

        if ( p_YW->_levelInfo.State == TLevelInfo::STATE_BRIEFING && p_YW->BriefingHasPlayAsChoices() )
        {
            int playAsWidth = p_YW->_screenSize.x * 0.36;

            v410.butID = 1027;
            sub_bar_button->Enable(&v410);

            v393.butID = 1027;
            v393.xpos = (p_YW->_screenSize.x - playAsWidth) / 2;
            v393.width = playAsWidth;
            sub_bar_button->setXYWidth(&v393);
            sub_bar_button->SetText(1027, p_YW->BriefingPlayAsButtonText());
        }

        button_input_button->HideScreen();
        video_button->HideScreen();
        disk_button->HideScreen();
        locale_button->HideScreen();
        network_button->HideScreen();

        p_YW->GuiWinClose( &input_listview );
        p_YW->GuiWinClose( &video_listvw );
        p_YW->GuiWinClose( &disk_listvw );
        p_YW->GuiWinClose( &local_listvw );
        p_YW->GuiWinClose( &network_listvw );
    }
    else if ( EnvMode == ENVMODE_TITLE )
    {
        v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_INPUT_SETTINGS;
        titel_button->Enable(&v410);

        v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_OPTIONS;
        titel_button->Enable(&v410);

        v410.butID = 1001;
        titel_button->Enable(&v410);

        v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_ABOUT;
        titel_button->Enable(&v410);

        v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_QUIT;
        titel_button->Enable(&v410);

        v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_HELP;
        titel_button->Enable(&v410);

        v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_SINGLE_PLAYER;
        titel_button->Enable(&v410);

        v410.butID = UIWidgets::MAIN_MENU_WIDGET_IDS::BTN_MULTIPLAYER;
        titel_button->Enable(&v410);
    }
    else if ( EnvMode == ENVMODE_SINGLEPLAY || EnvMode == ENVMODE_TUTORIAL )
    {
        if ( !sgmSaveExist )
        {
            if ( IsHasSGM(UserName, 0) )
                sgmSaveExist = 1;
            else
                sgmSaveExist = 2; // No, and We check it, so do not check it twice
        }

        if ( sgmSaveExist == 1 )
        {
            v410.butID = 1015;
            sub_bar_button->Enable(&v410);
        }

        v410.butID = 1019;
        sub_bar_button->Enable(&v410);

        v410.butID = 1020;
        sub_bar_button->Enable(&v410);
    }

    if ( confirmMode )
        v3 = 1;

    const bool presetDialog = confirmMode == 7 || confirmMode == 8 || confirmMode == 9;
    if (presetDialog)
        HandleGraphicPresetDialog(Input);
    NC_STACK_button::ResCode r = presetDialog
        ? NC_STACK_button::ResCode() : confirm_button->ProcessWidgetsEvents(Input);

    if ( r )
    {

        if ( r.code == 1350 ) // OK
        {
            switch ( confirmMode )
            {
            case 1:
            {
                sgmSaveExist = 0;
                p_YW->_isNetGame = false;

                sub_bar_button->HideScreen();

                envAction.action = EnvAction::ACTION_LOAD;
                envAction.params[0] = 0;
            }
            break;

            case 2:
                sub_46DC1C();
                break;
            case 3:
                sb_0x46ca74();
                break;
            case 4:
                sub_46D960();
                break;
            case 5:
                sb_0x46aa8c();
                break;
            case 6:
                sb_0x46cdf8();
                break;
            default:
                break;
            }
            sub_46D960();
        }
        else if ( r.code == 1351 ) // Cancel
        {
            if ( confirmMode == 3 || confirmMode == 6 )
                diskScreenMode = 0;

            sub_46D960();
        }
    }

    if ( confirmMode && !presetDialog )
    {
        if ( Input->HotKeyID == 24 )
        {
            if ( confirmMode == 3 || confirmMode == 6 )
                diskScreenMode = 0;
            sub_46D960();
        }
        if ( Input->KbdLastHit == Input::KC_RETURN )
        {
            
            switch ( confirmMode )
            {
            case 1:
            {
                sgmSaveExist = 0;
                p_YW->_isNetGame = false;
                sub_bar_button->HideScreen();
                envAction.action = EnvAction::ACTION_LOAD;
                envAction.params[0] = 0;
            }
            break;
            case 2:
                sub_46DC1C();
                break;
            case 3:
                sb_0x46ca74();
                break;
            case 4:
                sub_46D960();
                break;
            case 5:
                sb_0x46aa8c();
                break;
            case 6:
                sb_0x46cdf8();
                break;
            default:
                break;
            }
            sub_46D960();
        }
    }

    if ( v3 )
    {
        Input->ClickInf.flag = 0;
        Input->KbdLastHit = Input::KC_NONE;
        Input->KbdLastDown = Input::KC_NONE;
        Input->chr = 0;
        Input->HotKeyID = -1;
    }

    if ( EnvMode == ENVMODE_TITLE && Input->HotKeyID == 43 )
        p_YW->_helpURL = Locale::Text::Help(Locale::HELP_MAIN);

    r = titel_button->ProcessWidgetsEvents(Input);

    if ( r )
    {

        if ( r.code == UIWidgets::MAIN_MENU_EVENT_IDS::BTN_SAVE_LOAD_UP )
        {
            ShowSaveLoadMenu();
            diskEnterFromMapSelect = false;
        }
        else if ( r.code == UIWidgets::MAIN_MENU_EVENT_IDS::BTN_OPTIONS_UP )
        {
            ShowOptionsMenu();
        }
        else if ( r.code == UIWidgets::MAIN_MENU_EVENT_IDS::BTN_INPUT_SETTINGS_UP )
        {
            ShowInputSettings();
        }
        else if ( r.code == UIWidgets::MAIN_MENU_EVENT_IDS::BTN_ABOUT_UP )
        {
            ShowAbout();
        }
        else if ( r.code == UIWidgets::MAIN_MENU_EVENT_IDS::BTN_QUIT_UP )
        {
            titel_button->HideScreen();

            envAction.action = EnvAction::ACTION_QUIT;
            SFXEngine::SFXe.startSound(&samples1_info, 4);
        }
        else if ( r.code == UIWidgets::MAIN_MENU_EVENT_IDS::BTN_MULTIPLAYER_UP )
        {
            GameShellUiOpenNetwork();
        }
        else if ( r.code == UIWidgets::MAIN_MENU_EVENT_IDS::BTN_SINGLE_PLAYER_UP )
        {
            sub_bar_button->ShowScreen();

            titel_button->HideScreen();

            EnvMode = ENVMODE_SINGLEPLAY;
        }
        else if ( r.code == UIWidgets::MAIN_MENU_EVENT_IDS::BTN_HELP_UP )
        {
            ShowDatabaseMenu();
        }
        else if(r.code==UIWidgets::BTN_WORKSHOP_UP)
        {
            ShowWorkshopMenu();
        }
    }

    if ((EnvMode==ENVMODE_DATABASE||EnvMode==ENVMODE_WORKSHOP)&&database_button)
        HandleDatabaseInput();

    if ( (EnvMode == ENVMODE_SINGLEPLAY || EnvMode == ENVMODE_TUTORIAL) && Input->HotKeyID == 24 )
    {
        if ( p_YW->_levelInfo.State != TLevelInfo::STATE_MENU )
        {
            sub_4EDCD8(p_YW);
            if ( p_YW->_preferences & World::PREF_CDMUSICDISABLE )
            {
                SFXEngine::SFXe.StopMusicTrack();
                if ( shelltrack )
                {
                    SFXEngine::SFXe.SetMusicTrack(shelltrack, shelltrack__adv.min_delay, shelltrack__adv.max_delay);
                    SFXEngine::SFXe.PlayMusicTrack();
                }
            }
            if ( returnToTitle )
                yw_returnToTitle();
        }
        else
        {
            sub_bar_button->HideScreen();

            titel_button->ShowScreen();

            EnvMode = ENVMODE_TITLE;
        }
    }

    r = sub_bar_button->ProcessWidgetsEvents(Input);

    if ( r )
    {
        switch ( r.code )
        {
        case 1013:
            if ( p_YW->_levelInfo.State != TLevelInfo::STATE_MENU )
            {
                sub_4EDCD8(p_YW);
                if ( p_YW->_preferences & World::PREF_CDMUSICDISABLE )
                {
                    SFXEngine::SFXe.StopMusicTrack();
                    if ( shelltrack )
                    {
                        SFXEngine::SFXe.SetMusicTrack(shelltrack, shelltrack__adv.min_delay, shelltrack__adv.max_delay);
                        SFXEngine::SFXe.PlayMusicTrack();
                    }
                }
                if ( returnToTitle )
                    yw_returnToTitle();
            }
            else
            {
                sub_bar_button->HideScreen();

                titel_button->ShowScreen();

                EnvMode = ENVMODE_TITLE;
            }
            break;

        case 1019:
        {
            sgmSaveExist = 0;
            p_YW->_isNetGame = false;

            sub_bar_button->HideScreen();

            ypaworld_func158__sub0__sub9(p_YW);
        }
        break;

        case 1021:
            if ( ypaworld_func158__sub0__sub7() )
            {
                ShowConfirmDialog(1, Locale::Text::Advanced(Locale::ADV_WANTTOLOAD)
                            , Locale::Text::Advanced(Locale::ADV_DISCARDPROGRESS), 0);
            }
            else
            {
                ShowConfirmDialog(1, Locale::Text::Advanced(Locale::ADV_RLYLOAD)
                            , Locale::Text::Advanced(Locale::ADV_2440), 0);
            }
            break;

        case 1016:
            ShowInputSettings2(p_YW);
            break;

        case 1020:
            ShowInputSettings1(p_YW);
            break;

        case 1027:
            if ( p_YW->_levelInfo.State == TLevelInfo::STATE_DEBRIEFING )
            {
                if ( p_YW->RestartCompletedMission() )
                    sub_bar_button->HideScreen();
            }
            else
            {
                p_YW->BriefingCyclePlayAsOwner();
                sub_bar_button->SetText(1027, p_YW->BriefingPlayAsButtonText());
            }
            break;

        case 1026:
            ShowSaveLoadMenu();
            diskEnterFromMapSelect = true;
            break;

        default:
            break;
        }
    }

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

    r = button_input_button->ProcessWidgetsEvents(Input);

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


    r = video_button->ProcessWidgetsEvents(Input);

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


    if ( EnvMode == ENVMODE_SELPLAYER ) //Load/Save
    {
        if ( Input->KbdLastHit != Input::KC_NONE || Input->chr )
        {
            if ( diskScreenMode )
            {
                if ( Input->KbdLastHit == Input::KC_BACKSPACE )
                {
                    if ( userNameDirCursor > 0 )
                    {
                        userNameDir.erase( userNameDirCursor - 1, 1 );
                        userNameDirCursor--;
                    }
                }
                else if ( Input->KbdLastHit == Input::KC_RETURN )
                {
                                

                    switch ( diskScreenMode )
                    {
                    case 1:
                        if ( diskListActiveElement )
                        {
                            ShowConfirmDialog(3, Locale::Text::Advanced(Locale::ADV_WANTOVERWRITE)
                                        , Locale::Text::Advanced(Locale::ADV_EXISTSAVEDGAME), 0);
                        }
                        else if (userNameDir.size() > 0)
                        {
                            sb_0x46ca74();
                        }
                        break;

                    case 2:
                        sub_46C914();
                        break;

                    case 3:
                        if ( diskListActiveElement )
                        {
                            ShowConfirmDialog(6, Locale::Text::Advanced(Locale::ADV_WANTOVERWRITE)
                                        , Locale::Text::Advanced(Locale::ADV_EXISTSAVEDGAME), 0);
                        }
                        else if (userNameDir.size() > 0)
                        {
                            sb_0x46cdf8();
                        }
                        break;

                    case 4:
                        sub_46C748();
                        break;

                    default:
                        break;
                    }
                }
                else if ( Input->KbdLastHit == Input::KC_ESCAPE )
                {
                    diskScreenMode = 0;
                }
                else if ( Input->KbdLastHit == Input::KC_LEFT )
                {
                    if ( userNameDirCursor > 0 )
                        userNameDirCursor--;
                }
                else if ( Input->KbdLastHit == Input::KC_RIGHT )
                {
                    if ( userNameDirCursor < (int)userNameDir.size() )
                        userNameDirCursor++;
                }
                else if ( Input->KbdLastHit == Input::KC_DELETE )
                {
                    if ( userNameDirCursor < (int)userNameDir.size() )
                        userNameDir.erase(userNameDirCursor, 1);
                }

                if ( userNameDir.size() < 32 )
                {
                    if ( Input->chr >= ' ' )
                    {
                        if ( ypaworld_func158__sub0__sub6(Input->chr) )
                        {
                            userNameDir.insert(userNameDirCursor, 1, Input->chr);
                            userNameDirCursor++;
                        }
                    }
                }
            }
            else
            {
                if ( Input->KbdLastHit == Input::KC_ESCAPE )
                    sub_46A7F8();

                if ( Input->HotKeyID == 43 )
                    p_YW->_helpURL = Locale::Text::Help(Locale::HELP_SAVEGAME);

            }

            if ( diskListActiveElement )
                disk_listvw.PosOnSelected(diskListActiveElement - 1);
        }
    }


    diskListActiveElement = 0;
    int v108 = 1;

    for ( ProfileList::iterator it = profiles.begin(); it != profiles.end(); it++)
    {
        if ( !StriCmp(it->name, userNameDir) )
        {
            diskListActiveElement = v108;
            break;
        }
        v108++;
    }

    r = disk_button->ProcessWidgetsEvents(Input);

    if ( r )
    {

        if ( r.code == 103 )
        {
            sub_46A7F8();
        }
        else if ( r.code == 1160 )
        {
            diskScreenMode = 2;

            if ( !diskListActiveElement )
            {
                userNameDir = Locale::Text::Dialogs(Locale::DLG_P_UNNAMED);
            }

            userNameDirCursor = userNameDir.size();

            disk_button->SetText(1100, userNameDir + 'h');
        }
        else if ( r.code == 1161 )
        {
            diskScreenMode = 4;
            if ( !diskListActiveElement )
            {
                userNameDir = Locale::Text::Dialogs(Locale::DLG_P_UNNAMED);
            }

            userNameDirCursor = userNameDir.size();

            disk_button->SetText(1100, userNameDir + 'h');
        }
        else if ( r.code == 1162 )
        {
            diskScreenMode = 3;

            std::string tmp = Locale::Text::Dialogs(Locale::DLG_P_UNNAMED);

            int maxN = 0;

            for (ProfileList::iterator it = profiles.begin(); it != profiles.end(); it++)
            {
                if ( !StriCmp(tmp, it->name.substr(0, tmp.size())) )
                {
                    int n = std::stoi( it->name.substr(tmp.size()) );

                    if ( n > maxN )
                        maxN = n;
                }
            }

            userNameDir = fmt::sprintf("%s%d", tmp, maxN + 1);

            userNameDirCursor = userNameDir.size();

            disk_button->SetText(1100, userNameDir + 'h');
        }
        else if ( r.code == 1163 )
        {
            diskScreenMode = 1;
            if ( !diskListActiveElement )
            {
                userNameDir = Locale::Text::Dialogs(Locale::DLG_P_UNNAMED);
            }

            userNameDirCursor = userNameDir.size();

            disk_button->SetText(1100, userNameDir + 'h');
        }
        else if ( r.code == 1164)
        {
            switch ( diskScreenMode )
            {
            case 1:
                if ( diskListActiveElement )
                {
                    ShowConfirmDialog(3, Locale::Text::Advanced(Locale::ADV_WANTOVERWRITE)
                                , Locale::Text::Advanced(Locale::ADV_EXISTSAVEDGAME), 0);
                }
                else
                {
                    sb_0x46ca74();
                }
                break;
            case 2:
                sub_46C914();
                break;
            case 3:
                if ( diskListActiveElement )
                {
                    ShowConfirmDialog(6, Locale::Text::Advanced(Locale::ADV_WANTOVERWRITE)
                                , Locale::Text::Advanced(Locale::ADV_EXISTSAVEDGAME), 0);
                }
                else
                {
                    sb_0x46cdf8();
                }
                break;
            case 4:
                sub_46C748();
                break;
            default:
                break;
            }
        }
        else if (r.code == 1165)
        {
            if ( diskScreenMode )
            {
                diskScreenMode = 0;
            }
            else
                sub_46A7F8();
        }
        else if (r.code == 1250)
        {
            p_YW->_helpURL = Locale::Text::Help(Locale::HELP_SAVEGAME);
            diskScreenMode = 0;
        }
    }

    if ( EnvMode == ENVMODE_SELPLAYER ) // Multiplayer
    {
        disk_listvw.InputHandle(p_YW, Input);

        if ( disk_listvw.listFlags & GuiList::GLIST_FLAG_IN_SELECT || Input->KbdLastHit == Input::KC_UP || Input->KbdLastHit == Input::KC_DOWN )
        {
            diskListActiveElement = disk_listvw.selectedEntry + 1;

            if ( diskListActiveElement < 1 )
                diskListActiveElement = 1;

            if ( diskListActiveElement > disk_listvw.numEntries  )
                diskListActiveElement = disk_listvw.numEntries;


            ProfileList::iterator it = profiles.begin();

            for (int i = 0; i < diskListActiveElement - 1; i++) // check field_1612 - 1
            {
                if ( it == profiles.end() )
                {
                    diskListActiveElement = 0;
                    break;
                }

                it++;
            }

            if (it != profiles.end())
            {
                userNameDir = it->name;
                userNameDirCursor = userNameDir.size();
            }
        }
        disk_listvw.Formate(p_YW);
    }

    if ( diskScreenMode )
    {
        v410.butID = 1105;
        disk_button->Enable(&v410);

        v410.field_4 = 0;
        v410.butID = 1104;
        disk_button->Disable(&v410);

        v410.butID = 1101;
        disk_button->Disable(&v410);

        v410.butID = 1102;
        disk_button->Disable(&v410);

        v410.butID = 1103;
        disk_button->Disable(&v410);

        v410.butID = 1100;
        disk_button->Disable(&v410);

        if ( diskScreenMode == 4 )
        {
            v410.field_4 = 0;
            v410.butID = 1105;

            if ( !diskListActiveElement || !StriCmp(userNameDir, UserName) )
                disk_button->Disable(&v410);
            else
                disk_button->Enable(&v410);
        }

        if ( diskScreenMode == 2 && !diskListActiveElement )
        {
            v410.field_4 = 0;
            v410.butID = 1105;
            disk_button->Disable(&v410);
        }

        if ( diskScreenMode == 1 || diskScreenMode == 3 )
        {
            v410.butID = 1100;
            disk_button->Enable(&v410);
        }

        std::string tmp = userNameDir;
        tmp.insert(userNameDirCursor, 1, '_');

        disk_button->SetText(1100, tmp);
    }
    else
    {
        v410.field_4 = 0;
        v410.butID = 1105;
        disk_button->Disable(&v410);

        v410.butID = 1104;
        disk_button->Enable(&v410);

        v410.butID = 1101;
        disk_button->Enable(&v410);

        v410.butID = 1103;
        disk_button->Enable(&v410);

        v410.butID = 1100;
        disk_button->Disable(&v410);

        v410.butID = 1102;
        const bool deleteVisible = StriCmp(userNameDir, UserName) != 0;
        if ( !deleteVisible )
            disk_button->Disable(&v410);
        else
            disk_button->Enable(&v410);

        // Keep the visible row centered: four buttons for UserAll/current
        // profile, five buttons when Delete is actually available.
        LayoutSaveLoadActionButtons(this, deleteVisible);
        disk_button->SetText(1100, userNameDir);
    }

    if ( EnvMode == ENVMODE_SELLOCALE )
    {

        if ( Input->KbdLastHit == Input::KC_RETURN )
        {
                        

            sub_46B0E0();
        }
        else if ( Input->KbdLastHit == Input::KC_ESCAPE )
        {
            ExitFromLanguageMenu();
        }

        if ( Input->HotKeyID == 43 )
            p_YW->_helpURL = Locale::Text::Help(Locale::HELP_LOCALE);
    }


    r = locale_button->ProcessWidgetsEvents(Input);

    if (r)
    {

        if ( r.code == 103 )
        {
            ExitFromLanguageMenu();
        }
        else if ( r.code == 1250 )
        {
            p_YW->_helpURL = Locale::Text::Help(Locale::HELP_LOCALE);
        }
        else if ( r.code == 1300 )
        {
            sub_46B0E0();
        }
        else if ( r.code == 1301 )
        {
            ExitFromLanguageMenu();
        }
    }

    if ( EnvMode == ENVMODE_SELLOCALE ) //Locale
    {
        local_listvw.InputHandle(p_YW, Input);

        if ( local_listvw.listFlags & GuiList::GLIST_FLAG_IN_SELECT )
        {
            Engine::StringList::iterator it = std::next(lang_dlls.begin(), local_listvw.selectedEntry);

            prev_lang = &(*it);
        }

        local_listvw.Formate(p_YW);
    }

    if ( EnvMode == ENVMODE_ABOUT )
    {
        const auto aboutEvent=about_button->ProcessWidgetsEvents(Input);
        if ( (aboutEvent&&aboutEvent.code==UIWidgets::ABOUT_UP_BACK) ||
             Input->KbdLastHit == Input::KC_RETURN || Input->KbdLastHit == Input::KC_ESCAPE )
        {
            EnvMode = ENVMODE_TITLE;

            about_button->HideScreen();

            titel_button->ShowScreen();
        }
    }

    if ( EnvMode == ENVMODE_TITLE )
    {
        if ( aboutDlgKeyCount && GlobalTime - aboutDlgLastKeyTime >= 700 )
        {
            aboutDlgKeyCount = 0;
        }
        else
        {
            switch ( aboutDlgKeyCount )
            {
            case 0:
                if ( p_YW->sub_449678(Input, Input::KC_A) ) // VK_A
                {
                    aboutDlgLastKeyTime = GlobalTime;
                    aboutDlgKeyCount++;
                }
                else
                {
                    if ( Input->KbdLastHit != Input::KC_NONE )
                        aboutDlgKeyCount = 0;
                }
                break;

            case 1:
                if ( p_YW->sub_449678(Input, Input::KC_M) )
                {
                    aboutDlgLastKeyTime = GlobalTime;
                    aboutDlgKeyCount++;
                }
                else
                {
                    if ( Input->KbdLastHit != Input::KC_NONE )
                        aboutDlgKeyCount = 0;
                }
                break;

            case 2:
                if ( p_YW->sub_449678(Input, Input::KC_O) )
                {
                    aboutDlgLastKeyTime = GlobalTime;
                    aboutDlgKeyCount++;
                }
                else
                {
                    if ( Input->KbdLastHit != Input::KC_NONE )
                        aboutDlgKeyCount = 0;
                }
                break;

            case 3:
                if ( p_YW->sub_449678(Input, Input::KC_K) )
                {
                    ShowAbout();
                    SFXEngine::SFXe.startSound(&samples1_info, World::SOUND_ID_SECRET);
                }
                else
                {
                    if ( Input->KbdLastHit != Input::KC_NONE )
                        aboutDlgKeyCount = 0;
                }
                break;
            default:
                break;
            }
        }
    }
    else
    {
        aboutDlgKeyCount = 0;
    }

    switch ( netSelMode )
    {
    case NETSCREEN_MODE_SELECT:
        nInputMode = 0;
        network_listvw.maxShownEntries = 12;
        netListY = 3 * (p_YW->_fontH + vertMenuSpace);
        break;
    case NETSCREEN_SESSION_SELECT:
        nInputMode = 0;
        network_listvw.maxShownEntries = 12;
        netListY = 3 * (p_YW->_fontH + vertMenuSpace);
        break;
    case NETSCREEN_CHOOSE_MAP:
        nInputMode = 0;
        network_listvw.maxShownEntries = 12;
        netListY = 3 * (p_YW->_fontH + vertMenuSpace);
        break;
    case NETSCREEN_ENTER_NAME:
        network_listvw.maxShownEntries = 12;
        nInputMode = 1;
        break;
    case NETSCREEN_ENTER_IP:
        network_listvw.maxShownEntries = 12;
        nInputMode = 1;
        break;
    case NETSCREEN_INSESSION:
        nInputMode = 1;
        if ( NetLobbyNeedsSixRows() )
        {
            network_listvw.maxShownEntries = 3;
            netListY = 10 * (p_YW->_fontH + vertMenuSpace);
        }
        else
        {
            network_listvw.maxShownEntries = 6;
            netListY = p_YW->_fontH * 9.5 + 2 * vertMenuSpace;
        }
        break;
    default:
        break;
    }

    uamessage_fraction fracMsg;

    r = network_button->ProcessWidgetsEvents(Input);

    if ( r )
    {

        if ( r.code == 1204 || r.code == 1205 || r.code == 1206 || r.code == 1207 || r.code == 1260 || r.code == 1261 )
        {
            fracMsg.msgID = UAMSG_FRACTION;
            fracMsg.owner = 0;
        }

        if ( r.code == 103 || r.code == 1202 )
        {
            ExitFromNetworkToMain();
        }
        else if ( r.code == 1204 )
        {
            fracMsg.freefrac = SelectedFraction;
            FreeFraction |= SelectedFraction;
            fracMsg.newfrac = World::OWNER_RESIST_BIT;
            SelectedFraction = World::OWNER_RESIST_BIT;
            FreeFraction &= ~World::OWNER_RESIST_BIT;

            p_YW->NetBroadcastMessage(&fracMsg, sizeof(fracMsg), true);
        }
        else if ( r.code == 1205 )
        {
            fracMsg.freefrac = SelectedFraction;
            FreeFraction |= SelectedFraction;
            fracMsg.newfrac = World::OWNER_GHOR_BIT;
            FreeFraction &= ~World::OWNER_GHOR_BIT;
            SelectedFraction = World::OWNER_GHOR_BIT;

            p_YW->NetBroadcastMessage(&fracMsg, sizeof(fracMsg), true);
        }
        else if ( r.code == 1206 )
        {
            fracMsg.freefrac = SelectedFraction;
            FreeFraction |= SelectedFraction;
            fracMsg.newfrac = World::OWNER_MYKO_BIT;
            SelectedFraction = World::OWNER_MYKO_BIT;
            FreeFraction &= ~World::OWNER_MYKO_BIT;

            p_YW->NetBroadcastMessage(&fracMsg, sizeof(fracMsg), true);
        }
        else if ( r.code == 1207 )
        {
            fracMsg.freefrac = SelectedFraction;
            FreeFraction |= SelectedFraction;
            fracMsg.newfrac = World::OWNER_TAER_BIT;
            SelectedFraction = World::OWNER_TAER_BIT;
            FreeFraction &= ~World::OWNER_TAER_BIT;

            p_YW->NetBroadcastMessage(&fracMsg, sizeof(fracMsg), true);
        }

        else if ( (r.code == 1260 || r.code == 1261) && netSelMode == NETSCREEN_INSESSION &&
                  netLevelID > 0 && netLevelID < 256 && (isHost || !rdyStart) )
        {
            const uint32_t selected = r.code == 1260 ? World::OWNER_BLACK_BIT : World::OWNER_SULG_BIT;
            if (World::NetFactions::IsAvailable(selected, p_YW->_globalMapRegions.MapRegions[netLevelID].FractionsBits))
            {
                fracMsg.freefrac = SelectedFraction;
                FreeFraction |= SelectedFraction;
                fracMsg.newfrac = selected;
                SelectedFraction = selected;
                FreeFraction &= ~selected;
                p_YW->NetBroadcastMessage(&fracMsg, sizeof(fracMsg), true);
            }
        }

        switch ( netSelMode )
        {
        case NETSCREEN_MODE_SELECT:
            if ( r.code == 1200 )
            {
                yw_NetOKProvider();
            }
            else if ( r.code == 1250 )
            {
                p_YW->_helpURL = Locale::Text::Help(Locale::HELP_NETSELPROV);
            }
            break;

        case NETSCREEN_SESSION_SELECT:
            if ( r.code == 1200 )
            {
                yw_JoinNetGame();
            }
            else if ( r.code == 1201 )
            {
                isHost = true;
                netSel = -1;
                network_listvw.firstShownEntries = 0;
                netSelMode = NETSCREEN_CHOOSE_MAP;
            }
            else if ( r.code == 1250 )
            {
                p_YW->_helpURL = Locale::Text::Help(Locale::HELP_NETSELSESS);
            }
            break;

        case NETSCREEN_ENTER_IP:
            if ( r.code == 1200 ){
                if ( !netName.empty() )
                {
                    std::string ip = netName;
                    netName = "";
                    ConnectToServer(ip);
                }
                else
                {
                    netName = "127.0.0.1";
                    netNameCurPos = netName.size();
                }
            }
            break;

        case NETSCREEN_ENTER_NAME:
            if ( r.code == 1200 )
            {
                if ( !netName.empty() )
                {
                    netPlayerName = netName;
                    netName = "";
                }
                p_YW->_netDriver->SetWantedName(netPlayerName);
                switch ( p_YW->_netDriver->GetMode() )
                {
                    case 1:
                        isHost = true;
                        netSel = -1;
                        network_listvw.firstShownEntries = 0;
                        netSelMode = NETSCREEN_CHOOSE_MAP;
                        p_YW->GuiWinOpen( &network_listvw );
                        break;

                    case 2:
                    {
                        netSelMode = NETSCREEN_ENTER_IP;
                        netName = "";
                        netNameCurPos = 0;
                    }
                        break;

                    default:
                        break;
                }
            }
            else if ( r.code == 1201 )
            {
//                    windd_dlgBox v339;
//                    memset(&v339, 0, sizeof(windd_dlgBox));
//
//
//
            }
            else if ( r.code == 1250 )
            {
                p_YW->_helpURL = Locale::Text::Help(Locale::HELP_NETNAME);
            }
            break;

        case NETSCREEN_CHOOSE_MAP:
            if ( r.code == 1200 )
            {
                AfterMapChoose();
            }
            else if ( r.code == 1250 )
            {
                p_YW->_helpURL = Locale::Text::Help(Locale::HELP_NETSELLVL);
            }
            break;

        case NETSCREEN_INSESSION:
            if ( r.code == 1200 )
            {
                if ( isHost )
                {
                    std::string v425;
                    std::string v425_1;

                    if ( p_YW->_netDriver->GetPlayerCount() <= 1 )
                    {
                        ShowConfirmDialog(2, Locale::Text::Advanced(Locale::ADV_WANTSTART)
                                    , Locale::Text::Advanced(Locale::ADV_NETALONE), 0);
                    }
                    else
                    {
                        sub_46DC1C();
                    }
                }
            }
            else if ( r.code == 1203 )
            {
                if ( isHost )
                {
                    netSel = -1;
                    network_listvw.firstShownEntries = 0;
                    msgBuffers.clear();
                    lastSender.clear();
                    netName = "";
                    netSelMode = NETSCREEN_CHOOSE_MAP;
                }
            }
            else if ( r.code == 1208 )
            {
                uamessage_ready rdyMsg;

                rdyStart = true;

                int myIndex = p_YW->_netDriver->GetMyIndex();

                if (myIndex >= 0)
                    lobbyPlayers[myIndex].Ready = true;

                rdyMsg.msgID = UAMSG_READY;
                rdyMsg.owner = 0;
                rdyMsg.rdy = 1;

                p_YW->NetBroadcastMessage(&rdyMsg, sizeof(rdyMsg), true);

                p_YW->_netDriver->FlushBroadcastBuffer();
            }
            else if ( r.code == 1209 )
            {
                uamessage_ready rdyMsg;

                rdyStart = false;

                int myIndex = p_YW->_netDriver->GetMyIndex();

                if (myIndex >= 0)
                    lobbyPlayers[myIndex].Ready = false;

                rdyMsg.msgID = UAMSG_READY;
                rdyMsg.owner = 0;
                rdyMsg.rdy = 0;

                p_YW->NetBroadcastMessage(&rdyMsg, sizeof(rdyMsg), true);

                p_YW->_netDriver->FlushBroadcastBuffer();
            }
            else if ( r.code == 1210 )
            {
//                    windd_dlgBox v316;
//                    memset(&v316, 0, sizeof(windd_dlgBox));
//
//
//

                if ( !netName.empty() )
                {
                    uamessage_message msgMsg;
                    msgMsg.msgID = UAMSG_MESSAGE;
                    msgMsg.owner = 0;

                    strncpy(msgMsg.message, netName.c_str(), sizeof(msgMsg.message) - 1); // Always NUL-terminated.
                    msgMsg.message[sizeof(msgMsg.message) - 1] = 0;

                    p_YW->NetBroadcastMessage(&msgMsg, sizeof(msgMsg), true);

                    sub_4D0C24(p_YW, netPlayerName, msgMsg.message);

                    netName = "";
                    netNameCurPos = 0;

                    int v223 = strtol(msgMsg.message, nullptr, 0);
                    if ( v223 > 0 )
                        sub_4D9550(p_YW, v223);
                }
            }
            else if ( r.code == 1250 )
            {
                p_YW->_helpURL = Locale::Text::Help(Locale::HELP_NETSTRTSCR);
            }
            break;
        default:
            break;
        }
    }

    if ( EnvMode == ENVMODE_NETPLAY )
    {
        int a4 = network_button->getBTN_y();

        network_listvw.y = netListY + a4;

        network_listvw.InputHandle(p_YW, Input);

        if ( (network_listvw.listFlags & GuiList::GLIST_FLAG_IN_SELECT) || Input->KbdLastHit == Input::KC_UP || Input->KbdLastHit == Input::KC_DOWN )
        {
            netSel = network_listvw.selectedEntry;

            switch ( netSelMode )
            {
            case NETSCREEN_MODE_SELECT:
            case NETSCREEN_SESSION_SELECT:
                nInputMode = 0;
                break;
            case NETSCREEN_CHOOSE_MAP:
            {
                uint32_t playerCount = p_YW->_netDriver->GetPlayerCount();

                int filteredID = 0;

                for (const UserData::TMapDescription &desc : mapDescriptions)
                {
                    if ( playerCount <= 1 || playerCount <= p_YW->_globalMapRegions.MapRegions.at( desc.id ).RoboCount)
                    {
                        if ( filteredID == netSel )
                        {
                            netLevelName = desc.pstring;
                            netLevelID = desc.id;
                            break;
                        }

                        filteredID++;
                    }
                }
            }
            break;

            default:
                break;
            }

            netNameCurPos = netName.size();
        }

        network_listvw.Formate(p_YW);
    }

    if ( EnvMode == ENVMODE_NETPLAY )
    {
        if ( Input->KbdLastHit != Input::KC_NONE || Input->chr || Input->HotKeyID >= 0 )
        {
            if ( nInputMode )
            {

                uint32_t v233;

                if ( netSelMode == NETSCREEN_ENTER_NAME )
                    v233 = 32;
                else
                    v233 = 38;

                if ( netName.size() < v233 )
                {
                    if ( Input->chr > ' ' && Input->chr != '*' )
                    {
                        if (netNameCurPos <= (int)netName.size())
                        {
                            netName.insert(netNameCurPos, 1, Input->chr);
                            netNameCurPos++;
                        }
                    }
                }

                if ( Input->KbdLastHit == Input::KC_BACKSPACE && netNameCurPos > 0 )
                {
                    if (netNameCurPos > 0 && (int)netName.size() >= netNameCurPos)
                    {
                        netName.erase(netNameCurPos - 1, 1);
                        netNameCurPos--;
                    }
                }
                else if ( Input->KbdLastHit == Input::KC_LEFT )
                {
                    if ( netNameCurPos > 0 )
                        netNameCurPos--;
                }
                else if ( Input->KbdLastHit == Input::KC_RIGHT )
                {
                    if ( netNameCurPos < (int)netName.size() )
                        netNameCurPos++;
                }
                else if ( Input->KbdLastHit == Input::KC_DELETE && netNameCurPos < (int)netName.size() )
                {
                    if ( netNameCurPos < (int)netName.size() )
                        netName.erase(netNameCurPos, 1);
                }
            }

            if ( Input->KbdLastHit == Input::KC_RETURN )
            {
                switch ( netSelMode )
                {
                case NETSCREEN_MODE_SELECT:
                    yw_NetOKProvider();
                    break;

                case NETSCREEN_SESSION_SELECT:
                    if ( network_listvw.numEntries )
                    {
                        yw_JoinNetGame();
                    }
                    else
                    {
                        isHost = true;
                        netSel = -1;
                        netSelMode = NETSCREEN_CHOOSE_MAP;
                        network_listvw.firstShownEntries = 0;
                    }
                    break;

                case NETSCREEN_ENTER_NAME:
                    if ( !netName.empty() )
                    {
                        netPlayerName = netName;
                        netName = "";

                        p_YW->_netDriver->SetWantedName(netPlayerName);
                        switch ( p_YW->_netDriver->GetMode() )
                        {
                            case 1:
                                isHost = true;
                                netSel = -1;
                                network_listvw.firstShownEntries = 0;
                                netSelMode = NETSCREEN_CHOOSE_MAP;
                                p_YW->GuiWinOpen( &network_listvw );
                                break;

                            case 2:
                            {
                                netSelMode = NETSCREEN_ENTER_IP;
                                netName = "";
                                netNameCurPos = 0;
                            }
                                break;

                            default:
                                break;
                        }
                    }
                    break;

                case NETSCREEN_ENTER_IP:
                    {
                        if ( !netName.empty() )
                        {
                            std::string ip = netName;
                            netName = "";
                            ConnectToServer(ip);
                        }
                        else
                        {
                            netName = "127.0.0.1";
                            netNameCurPos = netName.size();
                        }
                    }
                    break;

                case NETSCREEN_CHOOSE_MAP:
                    AfterMapChoose();
                    break;
                case NETSCREEN_INSESSION:
                    if ( !netName.empty() )
                    {
                        uamessage_message msgMsg;
                        msgMsg.msgID = UAMSG_MESSAGE;
                        msgMsg.owner = 0;

                        strncpy(msgMsg.message, netName.c_str(), sizeof(msgMsg.message) - 1); // Always NUL-terminated.
                        msgMsg.message[sizeof(msgMsg.message) - 1] = 0;

                        p_YW->NetBroadcastMessage(&msgMsg, sizeof(msgMsg), true);

                        sub_4D0C24(p_YW, netPlayerName, msgMsg.message);
                        netName.clear();
                        netNameCurPos = 0;

                        int v271 = strtol(msgMsg.message, nullptr, 0);
                        if ( v271 > 0 )
                            sub_4D9550(p_YW, v271);
                    }
                    break;
                default:
                    break;
                }
            }
            else if ( Input->KbdLastHit == Input::KC_ESCAPE )
            {
                ExitFromNetworkToMain();
            }

            if ( Input->HotKeyID == 43 && !nInputMode )
            {
                switch ( netSelMode )
                {
                case NETSCREEN_MODE_SELECT:
                    p_YW->_helpURL = Locale::Text::Help(Locale::HELP_NETSELPROV);
                    break;
                case NETSCREEN_SESSION_SELECT:
                    p_YW->_helpURL = Locale::Text::Help(Locale::HELP_NETSELSESS);
                    break;
                case NETSCREEN_ENTER_NAME:
                    p_YW->_helpURL = Locale::Text::Help(Locale::HELP_NETNAME);
                    break;
                case NETSCREEN_CHOOSE_MAP:
                    p_YW->_helpURL = Locale::Text::Help(Locale::HELP_NETSELLVL);
                    break;
                case NETSCREEN_INSESSION:
                    p_YW->_helpURL = Locale::Text::Help(Locale::HELP_NETSTRTSCR);
                    break;
                default:
                    break;
                }
            }

            if ( netSelMode == NETSCREEN_ENTER_IP && Input->KbdLastHit == Input::KC_V && Input::Engine.GetKeyState(Input::KC_CTRL) )
            {
                char * clpbrd = SDL_GetClipboardText();
                if (clpbrd)
                {
                    IPaddress tmp;
                    if (Net::ResolveHost(&tmp, clpbrd, 0))
                    {
                        netName = clpbrd;
                        netNameCurPos = netName.size();
                    }
                    SDL_free(clpbrd);
                }
            }

            if ( netSel != -1 ){
                network_listvw.PosOnSelected(netSel);
            }

            Input->KbdLastHit = Input::KC_NONE;
        }
    }

    if ( isHost )
    {
        if ( netSelMode == NETSCREEN_INSESSION && envAction.action != EnvAction::ACTION_NETPLAY )
        {
            if ( p_YW->_netDriver->GetPlayerCount()   <   p_YW->_globalMapRegions.MapRegions[ netLevelID ].RoboCount )
            {
                if ( blocked )
                {
                    int v357 = 0;
                    p_YW->_netDriver->LockSession(&v357);

                    blocked = false;
                }
            }
            else if ( !blocked )
            {
                int v357 = 1;
                p_YW->_netDriver->LockSession(&v357);

                blocked = true;
            }
        }
    }

    v410.butID = 1201;
    network_button->Enable(&v410);

    v410.butID = 1205;
    network_button->Disable(&v410);

    v410.butID = UIWidgets::NETWORK_MENU_WIDGET_IDS::BTN_CREATE_SESSTION;
    network_button->Disable(&v410);

    v410.butID = 1203;
    network_button->Enable(&v410);

    v410.butID = 1225;
    network_button->Disable(&v410);

    v410.butID = 1226;
    network_button->Disable(&v410);

    v410.butID = 1227;
    network_button->Disable(&v410);

    network_button->SetText(1201, Locale::Text::Common(Locale::CMN_OK));

    v410.butID = 1220;
    network_button->Disable(&v410);

    v410.butID = 1230;
    network_button->Disable(&v410);

    v410.butID = 1235;
    network_button->Disable(&v410);

    v410.butID = 1206;
    network_button->Disable(&v410);

    v410.butID = 1207;
    network_button->Disable(&v410);

    v410.butID = 1208;
    network_button->Disable(&v410);

    v410.butID = 1209;
    network_button->Disable(&v410);

    v410.butID = 1219;
    network_button->Disable(&v410);

    v410.butID = 1221;
    network_button->Disable(&v410);

    v410.field_4 = 0;
    v410.butID = 1210;
    network_button->Disable(&v410);

    v410.butID = 1211;
    network_button->Disable(&v410);

    v410.butID = 1212;
    network_button->Disable(&v410);

    v410.butID = 1213;
    network_button->Disable(&v410);

    v410.butID = 1214;
    network_button->Disable(&v410);

    v410.butID = 1215;
    network_button->Disable(&v410);

    v410.butID = 1216;
    network_button->Disable(&v410);

    v410.butID = 1217;
    network_button->Disable(&v410);

    for (int id : {1231, 1232, 1233, 1234})
    {
        v410.butID = id;
        network_button->Disable(&v410);
    }

    if ( (netSelMode != NETSCREEN_SESSION_SELECT || p_YW->_netDriver->GetProvType() != 3)
            && (netSelMode != NETSCREEN_SESSION_SELECT || modemAskSession != 1 || p_YW->_netDriver->GetProvType() != 4)
            && netSelMode != NETSCREEN_MODE_SELECT )
    {
        v410.butID = 1228;
        network_button->Disable(&v410);
    }
    else
    {
        std::string v280;

        if ( netSelMode != NETSCREEN_MODE_SELECT )
        {
            v280 = Locale::Text::Advanced(Locale::ADV_REFRESHSESS);
        }
        else
        {
            if ( !p_YW->_netTcpAddress.empty() )
            {
                v280 = fmt::sprintf("%s  %s",  Locale::Text::Advanced(Locale::ADV_YOURIP) , p_YW->_netTcpAddress);
            }
            else
                v280 = " ";
        }

        network_button->SetText(1228, v280);

        v410.butID = 1228;
        network_button->Enable(&v410);
    }

    if ( !nInputMode && (netSelMode != NETSCREEN_ENTER_NAME || netSelMode != NETSCREEN_ENTER_IP) )
    {
        v410.butID = UIWidgets::NETWORK_MENU_WIDGET_IDS::TXTBOX;
        network_button->Disable(&v410);
    }
    else
    {
        v410.butID = UIWidgets::NETWORK_MENU_WIDGET_IDS::TXTBOX;
        network_button->Enable(&v410);

        v393.xpos = -1;
        v393.butID = UIWidgets::NETWORK_MENU_WIDGET_IDS::TXTBOX;

        if ( netSelMode == NETSCREEN_ENTER_NAME || netSelMode == NETSCREEN_ENTER_IP)
        {
            v393.width = dword_5A50B6;
            v393.ypos = 3 * (vertMenuSpace + p_YW->_fontH);
        }
        else
        {
            v393.width = dword_5A50B6 * 0.8;
            v393.ypos = 14 * (vertMenuSpace + p_YW->_fontH);
        }

        network_button->setXYWidth(&v393);

        std::string tmp = netName;
        if (tmp.size() >= (size_t)netNameCurPos)
            tmp.insert(netNameCurPos, 1, '_');

        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXTBOX, tmp);
    }

    v393.xpos = -1;
    v393.width = -1;
    v393.butID = UIWidgets::NETWORK_MENU_WIDGET_IDS::BTN_CREATE_SESSTION;

    if ( netSelMode == 2 )
    {
        v393.ypos = 4 * (vertMenuSpace + p_YW->_fontH);
    }
    else
    {
        v393.ypos = (vertMenuSpace + p_YW->_fontH) * 15.2;
    }

    network_button->setXYWidth(&v393);

    switch ( netSelMode )
    {
    case NETSCREEN_MODE_SELECT:
        v410.field_4 = 0;
        v410.butID = 1205;

        network_button->Disable(&v410);

        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_TITLE, Locale::Text::Netdlg(Locale::NETDLG_SELPROV));

        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE1, Locale::Text::Netdlg(Locale::NETDLG_TXT2));

        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE2, Locale::Text::Netdlg(Locale::NETDLG_TXT3));
        break;

    case NETSCREEN_SESSION_SELECT:
    {
        if ( p_YW->_netDriver->GetProvType() != 4 || !modemAskSession )
        {
            network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::BTN_CREATE_SESSTION, Locale::Text::Netdlg(Locale::NETDLG_NEW));

            v410.butID = UIWidgets::NETWORK_MENU_WIDGET_IDS::BTN_CREATE_SESSTION;
            network_button->Enable(&v410);
        }

        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_TITLE, Locale::Text::Netdlg(Locale::NETDLG_SELSESS));

        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE1, Locale::Text::Netdlg(Locale::NETDLG_TXT5));

        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE2, Locale::Text::Netdlg(Locale::NETDLG_TXT6));

        windp_getNameMsg msg;
        msg.id = 0;

        if ( p_YW->_netDriver->GetSessionName(&msg) )
        {
            network_button->SetText(1201, Locale::Text::Netdlg(Locale::NETDLG_JOIN));
        }
        else if ( p_YW->_netDriver->GetProvType() != 4 || modemAskSession )
        {
            v410.butID = 1201;
            network_button->Disable(&v410);
        }
        else
        {
            network_button->SetText(1201, Locale::Text::Netdlg(Locale::NETDLG_CONNECT));
        }
    }
    break;

    case NETSCREEN_ENTER_NAME:
        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_TITLE, Locale::Text::Netdlg(Locale::NETDLG_ENTERPL));
        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE1, Locale::Text::Netdlg(Locale::NETDLG_TXT11));
        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE2, Locale::Text::Netdlg(Locale::NETDLG_TXT12));
        break;

    case NETSCREEN_ENTER_IP:
        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_TITLE, Locale::Text::OpenUA(Locale::OUA_NETWORK_SERVER_ADDRESS));
        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE1, Locale::Text::OpenUA(Locale::OUA_NETWORK_ENTER_SERVER_IP));
        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE2, " ");
        break;

    case NETSCREEN_CHOOSE_MAP:
        if ( remoteMode )
        {
            v410.butID = 1205;
            network_button->Disable(&v410);
        }

        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_TITLE, Locale::Text::Netdlg(Locale::NETDLG_SELLVL));

        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE1, Locale::Text::Netdlg(Locale::NETDLG_TXT8));

        network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE2, Locale::Text::Netdlg(Locale::NETDLG_TXT9));
        break;

    case NETSCREEN_INSESSION:
        v410.butID = 1225;
        network_button->Enable(&v410);

        network_button->SetText(1225, Locale::Text::Netdlg(Locale::NETDLG_SEND));

        v410.butID = 1226;
        network_button->Enable(&v410);

        v410.butID = 1227;
        network_button->Enable(&v410);

        if ( netLevelID )
            network_button->SetText(1226, netLevelName);
        else
            network_button->SetText(1226, " ");

        if ( isHost )
        {  // Change map
            v410.butID = 1205;
        }

        if ( rdyStart )
        {
            if ( !isHost )
            {
                v410.butID = 1205;
                network_button->Disable(&v410);
            }
        }

        v410.butID = 1220;
        network_button->Enable(&v410);

        if ( netLevelID > 0 && netLevelID < 256 )
        {

            if ( !isHost && rdyStart )
            {
                v410.butID = 1220;
                network_button->Disable(&v410);
            }
            else
            {
                const bool blackSect = p_YW->_globalMapRegions.MapRegions[ netLevelID ].IsFraction(World::OWNER_BLACK);
                const bool sulgogars = p_YW->_globalMapRegions.MapRegions[ netLevelID ].IsFraction(World::OWNER_SULG);

                // The buttons of the two take the place of the line "Choose your faction".
                if ( blackSect || sulgogars )
                {
                    v410.butID = 1220;
                    network_button->Disable(&v410);
                }

                if ( blackSect )
                {
                    v410.butID = 1235;
                    network_button->Enable(&v410);
                }

                if ( sulgogars )
                {
                    v410.butID = 1230;
                    network_button->Enable(&v410);
                }

                v410.butID = 1206;
                if ( p_YW->_globalMapRegions.MapRegions[ netLevelID ].IsFraction(World::OWNER_RESIST) )
                    network_button->Enable(&v410);
                else
                    network_button->Disable(&v410);

                v410.butID = 1207;
                if ( p_YW->_globalMapRegions.MapRegions[ netLevelID ].IsFraction(World::OWNER_GHOR) )
                    network_button->Enable(&v410);
                else
                    network_button->Disable(&v410);

                v410.butID = 1208;
                if ( p_YW->_globalMapRegions.MapRegions[ netLevelID ].IsFraction(World::OWNER_MYKO) )
                    network_button->Enable(&v410);
                else
                    network_button->Disable(&v410);

                v410.butID = 1209;
                if ( p_YW->_globalMapRegions.MapRegions[ netLevelID ].IsFraction(World::OWNER_TAER) )
                    network_button->Enable(&v410);
                else
                    network_button->Disable(&v410);
            }

            v408.butID = 0;

            switch ( SelectedFraction )
            {
            case World::OWNER_RESIST_BIT:
                v408.butID = 1206;
                break;
            case World::OWNER_GHOR_BIT:
                v408.butID = 1207;
                break;
                case World::OWNER_MYKO_BIT:
                v408.butID = 1208;
                break;
            case World::OWNER_TAER_BIT:
                v408.butID = 1209;
                break;
            case World::OWNER_BLACK_BIT:
                v408.butID = 1235;
                break;
            case World::OWNER_SULG_BIT:
                v408.butID = 1230;
                break;

            default:
                break;
            }

            if ( v408.butID )
            {
                v408.field_4 = 1;
                network_button->SetState(&v408);
            }
        }

        {
            const auto roster = CheckNetLobbyRoster();
            netGameCanStart = roster.CanStart();
            for (size_t slot = 0; slot < lobbyPlayers.size(); ++slot)
                lobbyPlayers[slot].IsTrouble = (roster.ConflictingSlots & (1u << slot)) != 0;
        }

        isWelcmd = true;
        for ( TDPPlayerData &p : p_YW->_netDriver->GetPlayersData() )
        {
            if (static_cast<size_t>(p.Index) >= lobbyPlayers.size())
            {
                netGameCanStart = false;
                isWelcmd = false;
                continue;
            }
            if ( !p.IsItMe() )
            {
                if ( !lobbyPlayers[p.Index].Welcomed )
                    isWelcmd = false;
            }
        }

        if ( isHost )
        {
            network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_TITLE, Locale::Text::Netdlg(Locale::NETDLG_STARTOR));

            network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE1, Locale::Text::Netdlg(Locale::NETDLG_TXT14));

            network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE2, Locale::Text::Netdlg(Locale::NETDLG_TXT15));

            network_button->SetText(1201, Locale::Text::Netdlg(Locale::NETDLG_START));

            if ( !netGameCanStart )
            {
                v410.field_4 = 0;
                v410.butID = 1201;
                network_button->Disable(&v410);
            }
        }
        else
        {
            network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_TITLE, Locale::Text::Netdlg(Locale::NETDLG_WAITOR));

            network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE1, Locale::Text::Netdlg(Locale::NETDLG_TXT17));

            network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXT_MENU_DESCR_LINE2, Locale::Text::Netdlg(Locale::NETDLG_TXT18));

            if ( isWelcmd )
            {
                v410.butID = 1219;
                network_button->Enable(&v410);

                v410.butID = 1221;
                network_button->Enable(&v410);
            }

            v410.butID = 1201;
            network_button->Disable(&v410);
        }
        v410.butID = 1210;
        network_button->Enable(&v410);

        v410.butID = 1211;
        network_button->Enable(&v410);

        v410.butID = 1212;
        network_button->Enable(&v410);

        v410.butID = 1213;
        network_button->Enable(&v410);

        v410.butID = 1214;
        network_button->Enable(&v410);

        v410.butID = 1215;
        network_button->Enable(&v410);

        v410.butID = 1216;
        network_button->Enable(&v410);

        v410.butID = 1217;
        network_button->Enable(&v410);

        if ( NetLobbyNeedsSixRows() )
        {
            for (int id : {1231, 1232, 1233, 1234})
            {
                v410.butID = id;
                network_button->Enable(&v410);
            }
        }

        for (size_t i = 0; i < World::CVMaxNetPlayers; i++)
        {
            int v370;
            TDPPlayerData pData;
            bool v304 = p_YW->_netDriver->GetPlayerData(i, &pData);

            std::string name = " ";
            int btID;

            switch ( i )
            {
            case 0:
                v370 = 1214;
                btID = 1210;
                if ( v304 )
                    name = pData.name;
                break;

            case 1:
                v370 = 1215;
                btID = 1211;
                if ( v304 )
                    name = pData.name;
                break;

            case 2:
                v370 = 1216;
                btID = 1212;
                if ( v304 )
                    name = pData.name;
                break;

            case 3:
                v370 = 1217;
                btID = 1213;
                if ( v304 )
                    name = pData.name;
                break;

            case 4:
                v370 = 1233;
                btID = 1231;
                if ( v304 ) name = pData.name;
                break;
            case 5:
                v370 = 1234;
                btID = 1232;
                if ( v304 ) name = pData.name;
                break;
            default:
                continue;
            }

            if ( v304 && (pData.IsItMe() ? SelectedFraction : lobbyPlayers[pData.Index].NetFraction) == World::OWNER_BLACK_BIT )
                name += " [Black Sect]";
            if ( v304 && (pData.IsItMe() ? SelectedFraction : lobbyPlayers[pData.Index].NetFraction) == World::OWNER_SULG_BIT )
                name += " [Sulgogars]";
            network_button->SetText(btID, name);

            std::string v339("     "); // 5 spaces

            if ( v304 )
            {
                int v305;

                if ( pData.IsItMe() )
                {
                    v305 = SelectedFraction;
                }
                else
                {
                    v305 = lobbyPlayers[pData.Index].NetFraction;
                }

                switch ( v305 )
                {
                case World::OWNER_RESIST_BIT:
                    v339[0] = 'P';
                    break;
                case World::OWNER_GHOR_BIT:
                    v339[0] = 'R';
                    break;
                case World::OWNER_MYKO_BIT:
                    v339[0] = 'T';
                    break;
                case World::OWNER_TAER_BIT:
                    v339[0] = 'V';
                    break;
                default:
                    break;
                }
                if ( lobbyPlayers[pData.Index].IsTrouble && ((GlobalTime / 300) & 1) )
                    v339[1] = 'f';

                if ( lobbyPlayers[pData.Index].Ready )
                    v339[2] = 'h';
            }

            network_button->SetText(v370, v339);
        }
        break;

    default:
        break;
    }

}
