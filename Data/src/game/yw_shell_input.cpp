// Game shell (menus) input: the per-frame order of the screens, dialogs, title, lower bar, language, about.
// Settings: yw_shell_input_settings.cpp. Save/load: yw_shell_input_disk.cpp. Multiplayer: yw_shell_input_net.cpp.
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

// Result of the modal message box. True: the input of this frame is used up.
bool UserData::ShellInputMessageBox()
{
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
                return true;
            }
        }

        // The classic menu message box is modal for the old settings UI.
        // Do not let the click that confirms/cancels also activate controls
        // underneath it.
        if ( _menuMsgBox->IsEnabled() )
            return true;
    }

    return false;
}

// Click sound, network messages and session refresh.
void UserData::ShellInputCommon()
{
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
}

// Buttons of the title and lower bar that fit the current screen.
void UserData::ShellInputRefreshBars()
{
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
}

// Confirm dialogs; while one is open the screens below get no input.
void UserData::ShellInputConfirmDialog()
{
    int v3 = 0;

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
}

// Title screen buttons.
void UserData::ShellInputTitle()
{
    if ( EnvMode == ENVMODE_TITLE && Input->HotKeyID == 43 )
        p_YW->_helpURL = Locale::Text::Help(Locale::HELP_MAIN);

    NC_STACK_button::ResCode r = titel_button->ProcessWidgetsEvents(Input);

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
}

// Mission map, briefing and debriefing bar.
void UserData::ShellInputLowerBar()
{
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

    NC_STACK_button::ResCode r = sub_bar_button->ProcessWidgetsEvents(Input);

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
}

// Language screen.
void UserData::ShellInputLanguage()
{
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


    NC_STACK_button::ResCode r = locale_button->ProcessWidgetsEvents(Input);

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
}

// About screen and the typed word that opens it.
void UserData::ShellInputAbout()
{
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
}

// Runs every frame while a menu is open. Each step tests by itself whether its screen is the
// current one; a step may switch screen, so the order matters.
void UserData::GameShellUiHandleInput()
{
    if ( ShellInputMessageBox() )
        return;

    ShellInputCommon();
    ShellInputRefreshBars();
    ShellInputConfirmDialog();
    ShellInputTitle();

    if ( (EnvMode == ENVMODE_DATABASE || EnvMode == ENVMODE_WORKSHOP) && database_button )
        HandleDatabaseInput();

    ShellInputLowerBar();
    ShellInputKeyConfig();
    ShellInputSettings();
    ShellInputSaveLoad();
    ShellInputLanguage();
    ShellInputAbout();

    ShellInputNetButtons();
    ShellInputNetList();
    ShellInputNetKeyboard();
    ShellInputNetRefresh();
}
