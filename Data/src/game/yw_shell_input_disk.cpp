// Game shell input: save and load screen. Called by yw_shell_input.cpp.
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

// Save and load screen.
void UserData::ShellInputSaveLoad()
{
    NC_STACK_button::button_66arg v410;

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

    NC_STACK_button::ResCode r = disk_button->ProcessWidgetsEvents(Input);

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
}
