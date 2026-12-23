// Per-frame GUI update (ypaworld_func64__sub7) and the legacy input handlers.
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

void ypaworld_func64__sub7__sub0__sub0__sub0(NC_STACK_ypaworld *yw, CmdStream *cur, int id)
{
    int v5 = id + info_log.field_254 + info_log.firstShownEntries;

    if ( v5 >= 64 )
        v5 -= 64;
    else if ( v5 < 0 )
        v5 += 64;

    FontUA::store_u8(cur, 123);

    FontUA::FormateClippedText(yw->_guiTiles[0], cur, info_log.msgs[v5].txt, info_log.entryWidth - 2 * yw->_fontBorderW, 32);

    FontUA::store_u8(cur, 125);
    FontUA::next_line(cur);
}

void ypaworld_func64__sub7__sub0__sub0(NC_STACK_ypaworld *yw)
{
    info_log.itemBlock.clear();

    info_log.ItemsPreLayout(yw, &info_log.itemBlock, 0, "{ }");

    for (int i = 0; i < info_log.shownEntries; i++ )
        ypaworld_func64__sub7__sub0__sub0__sub0(yw, &info_log.itemBlock, i);

    info_log.ItemsPostLayout(yw, &info_log.itemBlock, 0, "xyz");

    FontUA::set_end(&info_log.itemBlock);
}

void ypaworld_func64__sub7__sub0(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    if ( info_log.flags & (GuiBase::FLAG_CLOSED | GuiBase::FLAG_ICONIFED) )
    {
        info_log.InputHandle(yw, inpt);
    }
    else
    {
        info_log.InputHandle(yw, inpt);
        info_log.Formate(yw);
        ypaworld_func64__sub7__sub0__sub0(yw);
    }
}

GuiBase * ypaworld_func64__sub7__sub6__sub1()
{
    return dword_5BAFAC;
}

void sub_451714_with_yoffset(TileMap *, CmdStream *cur, const std::string &txt, int a2, uint8_t a4, int textYOffset)
{
    if ( a2 > 0 )
    {
        if ( textYOffset )
            FontUA::add_ypos(cur, textYOffset);

        FontUA::copy_position(cur);

        if ( textYOffset )
            FontUA::add_ypos(cur, -textYOffset);

        int v6 = a2;
        while (v6 > 0)
        {
            if ( v6 <= 255 )
                FontUA::op10(cur, v6);
            else
                FontUA::op10(cur, 255);

            FontUA::store_u8(cur, a4);

            v6 -= 255;
        }

        FontUA::add_txt(cur, a2, 4, txt);
    }
}

void sub_451714(TileMap *tiles, CmdStream *cur, const std::string &txt, int a2, uint8_t a4)
{
    sub_451714_with_yoffset(tiles, cur, txt, a2, a4, 0);
}

void sub_4DA8DC(NC_STACK_ypaworld *yw, CmdStream *cur, int a4, int a3, const std::string &a5)
{
    std::string v5 = a5;

    FontUA::set_yheight(cur, dword_5C8B84);

    FontUA::store_u8(cur, 123);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);

    FontUA::op17(cur, dword_5C8B80 + dword_5C8B88);
    FontUA::store_u8(cur, 32);

    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 125);

    FontUA::next_line(cur);

    FontUA::store_u8(cur, 123);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);

    int v11;

    if ( a4 )
        v11 = 4;
    else if ( a3 )
        v11 = 8;
    else
        v11 = 3;

    FontUA::select_tileset(cur, v11);
    FontUA::store_u8(cur, 98);

    if ( a4 )
        v5 = " ";

    if ( a3 )
    {
        FontUA::set_flag(cur, 0x10);
    }

    sub_451714(yw->_guiTiles[v11], cur, v5, dword_5C8B88 - 2 * yw->_fontBorderW, 32);

    FontUA::unset_flag(cur, 0x10);

    FontUA::store_u8(cur, 100);

    FontUA::select_tileset(cur, 0);

    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 125);

    FontUA::next_line(cur);

    FontUA::set_yheight(cur, dword_5C8B84);

    FontUA::store_u8(cur, 123);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);

    FontUA::op17(cur, dword_5C8B80 + dword_5C8B88);
    FontUA::store_u8(cur, 32);

    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 125);

    FontUA::next_line(cur);
}

void ypaworld_func64__sub7__sub6__sub3(NC_STACK_ypaworld *yw, int a2, int a4)
{
    exit_menu.itemBlock.clear();
    exit_menu.ItemsPreLayout(yw, &exit_menu.itemBlock, 0, "{ }");

    const SDL_Color boxTextColor = yw->GetFactionBoxTextColor();
    FontUA::set_txtColor(&exit_menu.itemBlock, boxTextColor.r,
                         boxTextColor.g, boxTextColor.b);

    sub_4DA8DC(yw, &exit_menu.itemBlock, a4 & 0x100, a2 & 0x100, Locale::Text::Common(Locale::CMN_EXITMISN));
    sub_4DA8DC(yw, &exit_menu.itemBlock, a4 & 0x200, a2 & 0x200, Locale::Text::Common(Locale::CMN_SAVE));
    sub_4DA8DC(yw, &exit_menu.itemBlock, a4 & 0x400, a2 & 0x400, Locale::Text::Common(Locale::CMN_LOAD));
    sub_4DA8DC(yw, &exit_menu.itemBlock, a4 & 0x800, a2 & 0x800, Locale::Text::Common(Locale::CMN_RESTART));
    sub_4DA8DC(yw, &exit_menu.itemBlock, a4 & 0x1000, a2 & 0x1000, Locale::Text::Common(Locale::CMN_QUITGAME));

    exit_menu.ItemsPostLayout(yw, &exit_menu.itemBlock, 0, "xyz");

    FontUA::set_end(&exit_menu.itemBlock);
}

void NC_STACK_ypaworld::ypaworld_func64__sub7__sub6(TInputState *inpt)
{
    if ( exit_menu.IsClosed() )
    {
        if ( _levelInfo.State != TLevelInfo::STATE_PLAYING )
        {
            if ( _levelInfo.State == TLevelInfo::STATE_SAVE )
            {
                yw_arg159 v18;
                v18.unit = 0;
                v18.Priority = 10;
                v18.txt = Locale::Text::Feedback(Locale::FEEDBACK_GAMESAVED);
                v18.MsgID = 0;

                ypaworld_func159(&v18);
            }

            _levelInfo.State = TLevelInfo::STATE_PLAYING;
        }
    }
    else
    {
        if ( _levelInfo.State != TLevelInfo::STATE_PAUSED )
        {
            _levelInfo.State = TLevelInfo::STATE_PAUSED;

            if ( _GameShell )
            {
                _hasSGMSave = UserData::IsHasSGM(_GameShell->UserName, 0);

                if ( uaFileExist(MissionRestartSavePath()) )
                    _hasRSTSave = true;
                else
                    _hasRSTSave = false;
            }
        }
    }

    if ( ypaworld_func64__sub7__sub6__sub1() == &exit_menu )
    {
        int v7 = sub_4C885C();

        if ( v7 == 1 )
        {
            switch ( dword_5C8B78 )
            {
            case 8:
                _levelInfo.State = TLevelInfo::STATE_ABORTED;

                if ( _isNetGame )
                    NetSendExitMsg(1);

                break;

            case 9:
                _levelInfo.State = TLevelInfo::STATE_SAVE;
                break;

            case 10:
                _levelInfo.State = TLevelInfo::STATE_LOAD;
                break;

            case 11:
                _levelInfo.State = TLevelInfo::STATE_RESTART;
                break;

            case 14:
                _levelInfo.State = TLevelInfo::STATE_QUIT_GAME;

                if ( _isNetGame )
                    NetSendExitMsg(1);

                break;

            case 13:
                _helpURL = _helpSavedURL;
                _helpSavedURL.clear();
                break;

            default:
                break;
            }

            dword_5BAF9C = 0;
        }
        else if ( v7 == 2 )
        {
            dword_5BAF9C = 0;
        }
    }

    if ( exit_menu.IsClosed() )
    {
        exit_menu.InputHandle(this, inpt);
    }
    else
    {
        TClickBoxInf *winpt = &inpt->ClickInf;

        int a2 = 0;
        int a4 = 0;

        if ( !_hasSGMSave )
            a4 = 1024;

        if ( !_hasRSTSave )
            a4 |= 0x800;

        if ( _userUnit->_status == BACT_STATUS_DEAD )
            a4 |= 0x200;

        if ( _isNetGame )
            a4 |= 0xE00;

        // An arena can start over, but there is nothing to save or load.
        if ( _arena.Running )
            a4 = 0x600;

        if ( inpt->ClickInf.selected_btn == &exit_menu )
        {
            if ( _GameShell )
            {
                if ( inpt->ClickInf.selected_btnID >= 8 )
                {
                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                        SFXEngine::SFXe.startSound(&_GameShell->samples1_info, 3);
                }
            }

            switch ( inpt->ClickInf.selected_btnID )
            {
            case 7:
                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    sub_449DE8(Locale::Text::Help(Locale::HELP_GAMEMENU));

                SetShowingTooltip(Locale::TIP_ONLINEHELP);
                break;

            case 8:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    a2 |= 0x100;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    dword_5C8B78 = 8;

                    if ( sub_4C885C() != 3 )
                        GuiWinClose( &exit_menu );

                    sb_0x4c87fc( Locale::Text::Advanced(Locale::ADV_RLYEXIT) , &exit_menu);
                }
                break;

            case 9:
                if ( !(a4 & 0x200) )
                {
                    if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                        a2 |= 0x200;

                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    {
                        dword_5C8B78 = 9;

                        if ( sub_4C885C() != 3 )
                            GuiWinClose( &exit_menu );

                        sb_0x4c87fc( Locale::Text::Advanced(Locale::ADV_RLYSAVE) , &exit_menu);
                    }
                }
                break;

            case 10:
                if ( !(a4 & 0x400) )
                {
                    if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                        a2 |= 0x400;

                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    {
                        dword_5C8B78 = 10;

                        if ( sub_4C885C() != 3 )
                            GuiWinClose( &exit_menu );

                        sb_0x4c87fc( Locale::Text::Advanced(Locale::ADV_RLYLOAD) , &exit_menu);
                    }
                }
                break;

            case 11:
                if ( !(a4 & 0x800) )
                {
                    if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                        a2 |= 0x800;

                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                    {
                        dword_5C8B78 = 11;

                        if ( sub_4C885C() != 3 )
                            GuiWinClose( &exit_menu );

                        sb_0x4c87fc(Locale::Text::Advanced(Locale::ADV_RLYRESTART) , &exit_menu);
                    }
                }
                break;

            case 12:
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    a2 |= 0x1000;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    dword_5C8B78 = 14;

                    if ( sub_4C885C() != 3 )
                        GuiWinClose( &exit_menu );

                    sb_0x4c87fc(Locale::Text::Advanced(Locale::ADV_RLYQUITGAME), &exit_menu);
                }
                break;

            default:
                break;
            }
        }
        exit_menu.InputHandle(this, inpt);
        exit_menu.Formate(this);

        ypaworld_func64__sub7__sub6__sub3(this, a2, a4);
    }
}

void sub_4C8534(NC_STACK_ypaworld *yw, CmdStream *cur, const std::string &a2)
{
    FontUA::store_u8(cur, 123);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);

    sub_451714(yw->_guiTiles[0], cur, a2, lstvw2.entryWidth - 2 * dword_5BAFA8, 32);

    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 125);

    FontUA::next_line(cur);
}

void ypaworld_func64__sub7__sub4__sub0__sub0(NC_STACK_ypaworld *yw, CmdStream *cur, int a3)
{
    FontUA::store_u8(cur, 123);
    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);

    int v8;

    if ( a3 & 0x100 )
    {
        FontUA::set_flag(cur, 0x10);
        v8 = 8;
    }
    else
    {
        v8 = 3;
    }

    FontUA::select_tileset(cur, v8);

    FontUA::store_u8(cur, 98);

    sub_451714(yw->_guiTiles[v8], cur, Locale::Text::Common(Locale::CMN_OK), dword_5BAFA0 - 2 * yw->_fontBorderW, 32);

    FontUA::unset_flag(cur, 0x10);

    FontUA::store_u8(cur, 100);

    FontUA::select_tileset(cur, 0);

    FontUA::op10(cur, dword_5BAFA4);

    FontUA::store_u8(cur, 32);

    if ( a3 & 0x200 )
    {
        FontUA::set_flag(cur, 0x10);
        v8 = 8;
    }
    else
    {
        v8 = 3;
    }

    FontUA::select_tileset(cur, v8);

    FontUA::store_u8(cur, 98);

    sub_451714(yw->_guiTiles[v8], cur, Locale::Text::Common(Locale::CMN_CANCEL), dword_5BAFA0 - 2 * yw->_fontBorderW, 32);

    FontUA::unset_flag(cur, 0x10);

    FontUA::store_u8(cur, 100);

    FontUA::select_tileset(cur, 0);

    FontUA::store_u8(cur, 32);
    FontUA::store_u8(cur, 32);

    FontUA::store_u8(cur, 125);

    FontUA::next_line(cur);
}

void NC_STACK_ypaworld::ypaworld_func64__sub7__sub4__sub0(int a2)
{
    lstvw2.itemBlock.clear();
    lstvw2.ItemsPreLayout(this, &lstvw2.itemBlock, 0, "{ }");

    const SDL_Color boxTextColor = GetFactionBoxTextColor();
    FontUA::set_txtColor(&lstvw2.itemBlock, boxTextColor.r,
                         boxTextColor.g, boxTextColor.b);

    sub_4C8534(this, &lstvw2.itemBlock, dword_5BAF98);
    sub_4C8534(this, &lstvw2.itemBlock, " ");

    FontUA::set_txtColor(&lstvw2.itemBlock, boxTextColor.r,
                         boxTextColor.g, boxTextColor.b);

    ypaworld_func64__sub7__sub4__sub0__sub0(this, &lstvw2.itemBlock, a2);
    lstvw2.ItemsPostLayout(this, &lstvw2.itemBlock, 0, "xyz");

    FontUA::set_end(&lstvw2.itemBlock);
}

void NC_STACK_ypaworld::ypaworld_func64__sub7__sub4(TInputState *inpt)
{
    if ( lstvw2.IsClosed() )
    {
        lstvw2.InputHandle(this, inpt);
    }
    else
    {
        TClickBoxInf *winpt = &inpt->ClickInf;

        int a1_1 = 0;

        if ( _kbdLastKeyHit == Input::KC_RETURN )
        {
            GuiWinClose( &lstvw2 );

            dword_5BAF9C = 1;

            inpt->KbdLastHit = Input::KC_NONE;
            inpt->KbdLastDown = Input::KC_NONE;
            inpt->HotKeyID = -1;
        }
        else if ( _kbdLastKeyHit == Input::KC_ESCAPE )
        {
            GuiWinClose( &lstvw2 );

            dword_5BAF9C = 2;

            inpt->KbdLastHit = Input::KC_NONE;
            inpt->KbdLastDown = Input::KC_NONE;
            inpt->HotKeyID = -1;
        }
        else if ( inpt->ClickInf.selected_btn == &lstvw2 )
        {
            if ( _GameShell )
            {
                if ( inpt->ClickInf.selected_btnID >= 8 )
                {
                    if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                        SFXEngine::SFXe.startSound(&_GameShell->samples1_info, 3);
                }
            }

            if ( winpt->selected_btnID == 8 )
            {
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    a1_1 = 0x100;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    GuiWinClose( &lstvw2 );
                    dword_5BAF9C = 1;
                }
            }
            else if ( winpt->selected_btnID == 9 )
            {
                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                    a1_1 = 0x200;

                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                {
                    GuiWinClose( &lstvw2 );
                    dword_5BAF9C = 2;
                }
            }
        }

        lstvw2.InputHandle(this, inpt);
        lstvw2.Formate(this);
        ypaworld_func64__sub7__sub4__sub0(a1_1);
    }
}

void NC_STACK_ypaworld::ypaworld_func64__sub7(TInputState *inpt)
{
    TClickBoxInf *winpt = &inpt->ClickInf;

    if ( _userUnit->_bact_type != BACT_TYPES_MISSLE )
    {
        if ( winpt->flag & TClickBoxInf::FLAG_OK )
        {
            for(GuiBaseList::iterator it = _guiActive.begin(); it != _guiActive.end(); it++)
            {
                GuiBase *llst = *it;

                if ( llst->flags & GuiBase::FLAG_WITH_ICON )
                {
                    if ( llst->flags & GuiBase::FLAG_ICONIFED )
                        llst->iconString[2] = 1;
                }

                if ( llst->flags & GuiBase::FLAG_WITH_CLOSE )
                {
                    if ( !( llst->flags & (GuiBase::FLAG_ICONIFED | GuiBase::FLAG_CLOSED) ) )
                        llst->flags &= ~GuiBase::FLAG_CLOSE_DOWN;
                }
            }

            if ( inpt->ClickInf.selected_btn )
            {
                GuiBase *v9 = (GuiBase *)inpt->ClickInf.selected_btn->pobject;
                if ( v9 )
                {
                    if ( v9->flags & 1 )
                    {
                        if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                            v9->iconString[2] = 2;

                        if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                        {
                            v9->flags &= 0xFFFFFFFE;

                            Input::Engine.RemClickBox(&v9->iconBox);
                            Input::Engine.AddClickBoxFront(v9);

                            v9->Attach(_guiActive);
                        }
                    }
                    else
                    {
                        if ( winpt->flag & TClickBoxInf::FLAG_LM_DOWN )
                        {
                            Input::Engine.RemClickBox(v9);
                            Input::Engine.AddClickBoxFront(v9);

                            v9->Attach(_guiActive);
                        }

                        if ( v9->flags & 0x10 )
                        {
                            if ( winpt->selected_btnID == 0)
                            {
                                if ( winpt->flag & (TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD) )
                                    v9->flags |= 0x40;

                                if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                                {
                                    if ( _GameShell )
                                        SFXEngine::SFXe.startSound(&_GameShell->samples1_info, 3);
                                }

                                if ( winpt->flag & TClickBoxInf::FLAG_BTN_UP )
                                {
                                    Input::Engine.RemClickBox(v9);

                                    if ( v9->flags & 4 )
                                    {
                                        Input::Engine.AddClickBoxFront(&v9->iconBox);

                                        v9->flags |= 1;
                                    }
                                    else
                                    {
                                        v9->flags |= 0x20;
                                    }

                                    v9->Attach(_guiActive);
                                }
                            }
                        }

                        if ( v9->flags & 8 )
                        {
                            if ( winpt->flag & TClickBoxInf::FLAG_BTN_DOWN )
                            {
                                if ( winpt->selected_btnID == 1 )
                                {
                                    _guiDragDefaultMouse = true;
                                    _guiDragElement = v9;
                                    _guiDragging = true;
                                    _guiDragPos.x = winpt->ldw_pos.BoxPos.x;
                                    _guiDragPos.y = winpt->ldw_pos.BoxPos.y;
                                }
                            }
                        }
                    }
                }
            }

            if ( _guiDragging )
            {
                if ( winpt->flag & TClickBoxInf::FLAG_LM_HOLD )
                {
                    const int rawX = winpt->move.ScreenPos.x - _guiDragPos.x;
                    const int rawY = winpt->move.ScreenPos.y - _guiDragPos.y;
                    int v13 = rawX;
                    int v15 = rawY;

                    if ( v13 >= 0 )
                    {
                        if ( _guiDragElement->w + v13 > _screenSize.x )
                            v13 = _screenSize.x - _guiDragElement->w;
                    }
                    else
                    {
                        v13 = 0;
                    }

                    if ( v15 >= _upScreenBorder )
                    {
                        if ( _guiDragElement->h + v15 > _screenSize.y - _downScreenBorder )
                            v15 = _screenSize.y - _downScreenBorder - _guiDragElement->h;
                    }
                    else
                    {
                        v15 = _upScreenBorder;
                    }

                    // Map/Squadron keep the mouse attached to the dragged title
                    // even after the window reaches a screen limit. Rebase the
                    // grab offset at the clamp so reversing direction moves the
                    // window immediately instead of crossing a dead zone first.
                    if ( _guiDragElement == &robo_map ||
                         _guiDragElement == &squadron_manager )
                    {
                        if ( v13 != rawX )
                            _guiDragPos.x = winpt->move.ScreenPos.x - v13;
                        if ( v15 != rawY )
                            _guiDragPos.y = winpt->move.ScreenPos.y - v15;
                    }

                    _guiDragElement->y = v15;
                    _guiDragElement->x = v13;

                    int16_t tmp = v13 - (_screenSize.x / 2);
                    _guiDragElement->cmdCommands[5] = (tmp >>  8) & 0xFF ;
                    _guiDragElement->cmdCommands[6] = tmp & 0xFF ;

                    tmp = v15 - (_screenSize.y / 2);
                    _guiDragElement->cmdCommands[9] = (tmp >>  8) & 0xFF ;
                    _guiDragElement->cmdCommands[10] = tmp & 0xFF ;
                }
            }

            if ( _guiDragging )
            {
                if ( !(winpt->flag & TClickBoxInf::FLAG_LM_HOLD) )
                {
                    _guiDragDefaultMouse = false;
                    _guiDragging = false;
                }
            }

            if ( _isNetGame )
                ypaworld_func64__sub7__sub5(this, inpt);

            ypaworld_func64__sub7__sub4(inpt);
            ypaworld_func64__sub7__sub6(inpt);
            RoboMap_InputHandle(this, inpt);
            SquadManager_InputHandle(inpt);
            ypaworld_func64__sub7__sub0(this, inpt);
            ypaworld_func64__sub7__sub7(this, inpt);
        }

        // The tactical map input handler runs first and consumes wheel/+/-
        // whenever the map is open. Spectator Follow then receives the same
        // contextual controls here. The controlled Spectator UFO keeps its
        // remaining class-level input for the normal User_layer below. Keeping
        // this call outside FLAG_OK also preserves distance interpolation on
        // frames without a click-box event.
        UpdateSpectatorFollowCamera(inpt);

        yw_WorldSelectionDragInput(this, inpt);
        ypaworld_func64__sub7__sub2(this, inpt);
        yw_SyncGameplayClickBoxOrder(this);
    }
    else
    {
        yw_ResetWorldSelectionDrag(this);
    }
}

NC_STACK_ypabact * NC_STACK_ypaworld::GetLastMsgSender()
{
    if ( !info_log.field_255C )
        return nullptr;

    for (NC_STACK_ypabact *comm : _cmdrsRemap)
    {
        NC_STACK_ypabact *found = nullptr;

        if ( info_log.field_255C == comm->_gid )
        {
            found = comm;
        }
        else
        {
            for (NC_STACK_ypabact *bact : comm->_kidList)
            {
                if ( bact->_status != BACT_STATUS_DEAD &&
                     bact->_status != BACT_STATUS_CREATE &&
                     bact->_status != BACT_STATUS_BEAM &&
                     !bact->ShouldHideFromStrategicUI() &&
                     bact->_gid == info_log.field_255C )
                {
                    found = bact;
                    break;
                }
            }
        }

        if (found)
        {
            if ( (_timeStamp - info_log.field_2560) > 10000 )
                return nullptr;

            return found;
        }
    }

    return nullptr;
}

bool sub_4C3E34(NC_STACK_ypabact* const &a1, NC_STACK_ypabact* const &a2)
{
    return (a1->_commandID & 0xFFFFFF) < (a2->_commandID & 0xFFFFFF);
}

void NC_STACK_ypaworld::sub_4C40AC()
{
    _cmdrsRemap.clear();
    _cmdrsRemap.reserve(128);

    if ( IsSpectatorControlled() )
    {
        _activeCmdrID = 0;
        _activeCmdrRemapIndex = -1;
        _activeCmdrKidsCount = 0;
        _cmdrIdToSelect = -1;
        _lastMsgSender = GetLastMsgSender();
        return;
    }

    if ( _userRobo )
    {
        const auto appendSquads = [&](NC_STACK_ypabact *host) {
            for ( auto *unit : host->GetKidList() )
                if ( unit->_status != BACT_STATUS_DEAD && unit->_status != BACT_STATUS_BEAM &&
                     unit->_bact_type != BACT_TYPES_GUN )
                    _cmdrsRemap.push_back(unit);
        };
        appendSquads(_userRobo);
        for ( auto *host : _unitsList )
            if ( CanShareHostUnits(_userRobo, host) )
                appendSquads(host);
    }

    std::sort(_cmdrsRemap.begin(), _cmdrsRemap.end(), sub_4C3E34);

    if ( !_cmdrsRemap.empty() )
    {
        bool selected = false;
        if (_cmdrIdToSelect != -1)
        {
            for (size_t i = 0; i < _cmdrsRemap.size(); i++)
            {
                if (_cmdrIdToSelect == (int32_t)_cmdrsRemap[i]->_commandID)
                {
                    _activeCmdrRemapIndex = i;
                    _activeCmdrID = _cmdrIdToSelect;
                    selected = true;
                    break;
                }
            }
        }

        if (!selected)
        {
            if ( _activeCmdrID == 0 )
            {
                if ( bzda.field_1D0 & 6 )
                {
                    _activeCmdrID = _cmdrsRemap.back()->_commandID;
                    _activeCmdrRemapIndex = _cmdrsRemap.size() - 1;
                }
            }
            else
            {
                _activeCmdrRemapIndex = -1;

                for (size_t i = 0; i < _cmdrsRemap.size(); i++)
                {
                    if (_activeCmdrID == _cmdrsRemap[i]->_commandID)
                    {
                        _activeCmdrRemapIndex = i;
                        break;
                    }
                }
            }
        }
    }
    else
    {
        _activeCmdrRemapIndex = -1;
    }

    _cmdrIdToSelect = -1;

    if ( _activeCmdrRemapIndex == -1 )
    {
        _activeCmdrKidsCount = 0;
    }
    else
    {
        _activeCmdrKidsCount = 0;
        for ( NC_STACK_ypabact* &bact : _cmdrsRemap[ _activeCmdrRemapIndex ]->_kidList )
        {
            if (bact->_status != BACT_STATUS_DEAD && bact->_status != BACT_STATUS_BEAM && bact->_bact_type != BACT_TYPES_GUN)
                _activeCmdrKidsCount++;
        }
    }

    _lastMsgSender = GetLastMsgSender();
}

void ypaworld_func64__sub14(NC_STACK_ypaworld *yw)
{
    if ( robo_map.IsOpen() )
    {
        sub_4C157C(yw);
        sub_4C1814(yw, robo_map.field_1CC - robo_map.field_244, robo_map.field_1D2);
        sub_4C0C00(yw);
        sub_4C0FEC(yw);
        sub_4C1214(yw);
        MapRoboUpdateMapInt(yw);
    }
}

void ypaworld_func64__sub8(NC_STACK_ypaworld *yw)
{
    if ( robo_map.IsOpen() )
    {
        if ( !(robo_map.field_1E8 & 0x16) && robo_map.field_1ED == 1 )
        {
            if ( yw->_viewerBact )
            {
                robo_map.field_1D8 = yw->_viewerBact->_position.x;
                robo_map.field_1DC = yw->_viewerBact->_position.z;

                sub_4C1814(yw, robo_map.field_1CC - robo_map.field_244, robo_map.field_1D2);
            }
        }
        robo_map.field_1E8 &= 0xFFFFFF1F;
    }
}

// OpenNeoUA: Genesis list order switch. Only an explicit energy value
// selects the Energy order; missing or unknown values keep vanilla.
bool yw_IsGenesisEnergyOrder()
{
    return !StriCmp(System::IniConf::UiGenesisListOrder.Get<std::string>(), "energy");
}

int sub_4C3C88(const void *a1, const void *a2)
{
    uint8_t aa1 = *(const uint8_t *)a1;
    uint8_t aa2 = *(const uint8_t *)a2;

    const World::TVhclProto &v4 = dword_5BAA60->_vhclProtos[aa1];
    const World::TVhclProto &v5 = dword_5BAA60->_vhclProtos[aa2];

    // OpenNeoUA: Genesis list order follows ui.genesis_list_order.
    // Energy sorts by final production cost only; missing or unknown
    // values keep the vanilla type-grouped order.
    if ( yw_IsGenesisEnergyOrder() )
    {
        // A Mimic re-rolls its cost after every build: sort it by the fixed
        // range minimum so the list (and the selected slot) never shifts.
        // Ties fall back to the ID because qsort is not stable.
        auto sortCost = [](const World::TVhclProto &p)
        {
            return p.is_mimic && p.mimic_energy_cost_min > 0 ? p.mimic_energy_cost_min
                                                             : p.GetProductionCost();
        };
        const int cost1 = sortCost(v4);
        const int cost2 = sortCost(v5);

        if ( cost1 != cost2 )
            return cost1 < cost2 ? -1 : 1;

        return aa1 < aa2 ? -1 : (aa1 > aa2 ? 1 : 0);
    }

    int v7, v8;

    switch ( v4.model_id )
    {
    case BACT_TYPES_BACT:
        v7 = 1;
        break;

    case BACT_TYPES_TANK:
    case BACT_TYPES_CAR:
        v7 = 0;
        break;

    case BACT_TYPES_ROBO:
        v7 = 5;
        break;

    case BACT_TYPES_FLYER:
        v7 = 2;
        break;

    case BACT_TYPES_UFO:
        v7 = 3;
        break;

    case BACT_TYPES_GUN:
        v7 = 4;
        break;

    case BACT_TYPES_MISSLE:
    case BACT_TYPES_ZEPP:
        v7 = 10;
        break;

    default:
        v7 = 0;
        break;
    }

    switch ( v5.model_id )
    {
    case BACT_TYPES_BACT:
        v8 = 1;
        break;

    case BACT_TYPES_TANK:
    case BACT_TYPES_CAR:
        v8 = 0;
        break;

    case BACT_TYPES_ROBO:
        v8 = 5;
        break;

    case BACT_TYPES_FLYER:
        v8 = 2;
        break;

    case BACT_TYPES_UFO:
        v8 = 3;
        break;

    case BACT_TYPES_GUN:
        v8 = 4;
        break;

    case BACT_TYPES_MISSLE:
    case BACT_TYPES_ZEPP:
        v8 = 10;
        break;

    default:
        v8 = 0;
        break;
    }

    if ( v7 < v8 )
        return -1;
    else if ( v7 > v8)
        return 1;
    else if ( v7 == v8 )
    {
        if ( v4.energy > v5.energy )
            return 1;
        else if (v4.energy < v5.energy)
            return -1;
    }

    return 0;
}

void ypaworld_func64__sub16(NC_STACK_ypaworld *yw)
{
    int v6 = 0;

    if ( yw->_userRobo )
        v6 = 1 << yw->_userRobo->_owner;

    int v3 = 0;
    int i = 0;
    for (World::TVhclProto &proto : yw->_vhclProtos)
    {
        if ( v6 & proto.disable_enable_bitmask )
        {
            bzda.field_2DC[v3] = i;
            v3++;
        }
        i++;
    }

    bzda.field_8E0 = v3;

    dword_5BAA60 = yw;

    qsort(bzda.field_2DC, v3, 1, sub_4C3C88);

    if ( !v3 )
    {
        bzda.field_8EC = -1;
    }
    else
    {
        if ( v3 == 1 )
        {
            bzda.field_8EC = 0;
        }
        else if ( v3 <= bzda.field_8EC )
        {
            bzda.field_8EC = v3 - 1;
        }
    }
}

int sub_4C3D6C(const void *a1, const void *a2)
{

    uint8_t aa1 = *(const uint8_t *)a1;
    uint8_t aa2 = *(const uint8_t *)a2;

    World::TBuildingProto *v3 = &dword_5BAA60->_buildProtos[aa1];
    World::TBuildingProto *v4 = &dword_5BAA60->_buildProtos[aa2];

    // OpenNeoUA: same ui.genesis_list_order switch as the vehicle list.
    if ( yw_IsGenesisEnergyOrder() )
    {
        const int cost1 = v3->GetProductionCost();
        const int cost2 = v4->GetProductionCost();

        if ( cost1 != cost2 )
            return cost1 < cost2 ? -1 : 1;

        // qsort is not stable: equal costs keep the ID order.
        return aa1 < aa2 ? -1 : (aa1 > aa2 ? 1 : 0);
    }

    int v6, v8;

    if ( v3->ModelID == 1 )
        v6 = 0;
    else if ( v3->ModelID == 2 )
        v6 = 2;
    else if ( v3->ModelID == 3 )
        v6 = 1;
    else
        v6 = 10;

    if ( v4->ModelID == 1 )
        v8 = 0;
    else if ( v4->ModelID == 2 )
        v8 = 2;
    else if ( v4->ModelID == 3 )
        v8 = 1;
    else
        v8 = 10;

    if ( v6 >= v8 )
    {
        if ( v6 <= v8 )
        {
            if ( v3->Energy >= v4->Energy )
                return v3->Energy > v4->Energy;
            else
                return -1;
        }
        else
        {
            return 1;
        }
    }
    else
    {
        return -1;
    }
    return 0;
}

void ypaworld_func64__sub17(NC_STACK_ypaworld *yw)
{
    int v6 = 0;

    if ( yw->_userRobo )
        v6 = 1 << yw->_userRobo->_owner;

    int v3 = 0;

    int i = 0;
    for (const World::TBuildingProto &proto : yw->_buildProtos)
    {
        if ( v6 & proto.EnableMask )
        {
            bzda.field_3DC[v3] = i;
            v3++;
        }
        i++;
    }

    bzda.field_8E4 = v3;

    dword_5BAA60 = yw;

    qsort(bzda.field_3DC, v3, 1, sub_4C3D6C);

    if ( !v3 )
    {
        bzda.field_8F4 = -1;
    }
    else
    {
        if ( v3 == 1 )
        {
            bzda.field_8F4 = 0;
        }
        else if ( v3 <= bzda.field_8F4 )
        {
            bzda.field_8F4 = v3 - 1;
        }
    }
}

void ypaworld_func64__sub15(NC_STACK_ypaworld *yw)
{
    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(yw->_userRobo);

    int v4 = 0;
    int i = 0;

    for(World::TRoboGun &gun : robo->GetGuns())
    {
        if ( gun.gun_obj )
        {
            bzda.field_1DC[v4] = i;

            if ( gun.gun_obj == yw->_userUnit )
                bzda.field_8F0 = v4;

            v4++;
        }
        i++;
    }

    bzda.field_8DC = v4;

    if ( !v4 )
    {
        bzda.field_8F0 = -1;
    }
    else
    {
        if ( v4 == 1 )
        {
            bzda.field_8F0 = 0;
        }
        else if ( v4 <= bzda.field_8F0 )
        {
            bzda.field_8F0 = v4 - 1;
        }
    }
}

void ypaworld_func2__sub0__sub1(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact1, NC_STACK_ypabact *bact2)
{
    if ( bact2->_bact_type == BACT_TYPES_ROBO )
    {
        if ( yw->_roboMapStatus.Valid )
        {
            if ( yw->_roboMapStatus.IsOpen )
            {
                yw->GuiWinOpen( &robo_map );
                yw->GuiWinToFront( &robo_map );
            }
            else
                yw->GuiWinClose( &robo_map );

            robo_map.x = yw->_roboMapStatus.Rect.x;
            robo_map.y = yw->_roboMapStatus.Rect.y;
            robo_map.w = yw->_roboMapStatus.Rect.w;
            robo_map.h = yw->_roboMapStatus.Rect.h;
            robo_map.field_1EC = yw->_roboMapStatus.Data[0];
            robo_map.field_1ED = yw->_roboMapStatus.Data[1];
            robo_map.field_208 = yw->_roboMapStatus.Data[3];
            robo_map.field_20A = yw->_roboMapStatus.Data[4];
            robo_map.field_20C = yw->_roboMapStatus.Data[5];
            robo_map.field_20E = yw->_roboMapStatus.Data[6];

            sub_4C1970(yw, 0);
        }

        if ( yw->_roboFinderStatus.Valid )
        {
            if ( yw->_roboFinderStatus.IsOpen && !yw->IsSpectatorControlled() )
            {
                yw->GuiWinOpen( &squadron_manager );
                yw->GuiWinToFront( &squadron_manager );
            }
            else
                yw->GuiWinClose( &squadron_manager );

            yw_ApplySquadronManagerSavedRect(yw, yw->_roboFinderStatus.Rect);
        }
    }
    else if ( bact1->_bact_type == BACT_TYPES_ROBO )
    {
        if ( yw->_vhclMapStatus.Valid )
        {
            if ( yw->_vhclMapStatus.IsOpen )
            {
                yw->GuiWinOpen( &robo_map );
                yw->GuiWinToFront( &robo_map );
            }
            else
                yw->GuiWinClose( &robo_map );

            robo_map.x = yw->_vhclMapStatus.Rect.x;
            robo_map.y = yw->_vhclMapStatus.Rect.y;
            robo_map.w = yw->_vhclMapStatus.Rect.w;
            robo_map.h = yw->_vhclMapStatus.Rect.h;
            robo_map.field_1EC = yw->_vhclMapStatus.Data[0];
            robo_map.field_1ED = yw->_vhclMapStatus.Data[1];
            robo_map.field_208 = yw->_vhclMapStatus.Data[3];
            robo_map.field_20A = yw->_vhclMapStatus.Data[4];
            robo_map.field_20C = yw->_vhclMapStatus.Data[5];
            robo_map.field_20E = yw->_vhclMapStatus.Data[6];

            sub_4C1970(yw, 0);
        }

        if ( yw->_vhclFinderStatus.Valid )
        {
            if ( yw->_vhclFinderStatus.IsOpen && !yw->IsSpectatorControlled() )
            {
                yw->GuiWinOpen( &squadron_manager );
                yw->GuiWinToFront( &squadron_manager );
            }
            else
                yw->GuiWinClose( &squadron_manager );

            yw_ApplySquadronManagerSavedRect(yw, yw->_vhclFinderStatus.Rect);
        }
    }
    else if ( bact1->_status == BACT_STATUS_DEAD )
    {
        if ( yw->_vhclMapStatus.Valid )
        {
            if ( yw->_vhclMapStatus.IsOpen )
            {
                yw->GuiWinOpen( &robo_map );
                yw->GuiWinToFront( &robo_map );
            }
        }

        if ( yw->_vhclFinderStatus.Valid )
        {
            if ( yw->_vhclFinderStatus.IsOpen && !yw->IsSpectatorControlled() )
            {
                yw->GuiWinOpen( &squadron_manager );
                yw->GuiWinToFront( &squadron_manager );
            }
        }

        if ( bact2->_bact_type != BACT_TYPES_ROBO )
            yw->_invulnerable = 1;
    }

    if ( bact2->_bact_type != BACT_TYPES_ROBO )
        robo_map.field_1ED = 1;
}

int NC_STACK_ypaworld::sb_0x4d3d44(TClickBoxInf *winp)
{
    if ( _guiActFlags & 8 || bzda.field_8EC == -1 )
        return 4;

    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);

    int a4 = robo->getROBO_battVehicle();

    if ( _updateMessage.energy > a4 )
        return 2;

    const int vehicleId = bzda.field_2DC[bzda.field_8EC];
    if ( _userRobo && IsVehicleProductionLimitReached(_userRobo->_owner, vehicleId) )
        return 3;

    if ( !yw_MouseFindCreationPoint(winp) )
        return 1;

    if ( _isNetGame && !_levelUnitLimitType && _levelUnitLimit <= _countUnitsPerOwner[_userRobo->_owner] )
        return 3;

    return 0;
}
