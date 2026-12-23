// In-game user actions: build checks, mouse/selection handling (func64 sub21) and input dispatch (func64 sub1).
// In-game GUI core: shared GUI state, window creation (info log, exit menu,
// energy panel), per-frame window updates and the legacy input handlers.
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
#include <cinttypes>
#include <cstring>
#include <cmath>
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

int NC_STACK_ypaworld::UserActBuildCheck()
{
    if ( !(_guiActFlags & 0x10) || bzda.field_8F4 == -1 )
        return 1; // NO with no tip

    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);

    int a4 = robo->getROBO_battVehicle();

    if ( _updateMessage.energy > a4 )
        return 6; // TIP_NOENERGY

    if ( IsBuildingPlacementLimitReached(_userRobo->_owner, bzda.field_3DC[bzda.field_8F4]) )
        return 7; // TIP_UNITLIMIT (max_placements)

    if ( _cellOnMouse->owner && _cellOnMouse->owner != _userRobo->_owner )
        return 2; // TIP_NOTOWN

    Common::Point cellDist = _cellOnMouse->CellId.AbsDistance( _userRobo->_cellId );

    if ( cellDist.IsNull() )
        return 3; // TIP_BUILD_TOOCLOSE

    if ( cellDist.x > 1 || cellDist.y > 1 )
        return 4; // TIP_BUILD_TOOFAR

    if ( _cellOnMouse->PurposeType == cellArea::PT_CONSTRUCTING ||
         (!_allowMultiBuildLevel && IsAnyBuildingProcess(_playerOwner)) )
        return 5; // TIP_BUILD_INPROC

    if ( _cellOnMouse->PurposeType == cellArea::PT_TECHUPGRADE ||
         _cellOnMouse->PurposeType == cellArea::PT_GATECLOSED ||
         _cellOnMouse->PurposeType == cellArea::PT_GATEOPENED ||
         _cellOnMouse->PurposeType == cellArea::PT_STOUDSON ||
         (_cellOnMouse->PurposeType == cellArea::PT_TECHDEACTIVE && _isNetGame) )
        return 1; // NO with no tip

    return 0; // Can build
}

int NC_STACK_ypaworld::ypaworld_func64__sub21__sub3()
{
    if ( !(_guiActFlags & 0x10) )
        return 6;

    if ( !_cellOnMouse->IsCanSee(_userRobo->_owner) )
        return 3;

    if ( _cellOnMouse->PurposeType == cellArea::PT_CONSTRUCTING )
        return 6;

    float v5 = _cellMouseIsectPos.x - _userRobo->_position.x;
    float v6 = _cellMouseIsectPos.y - _userRobo->_position.y;
    float v8 = _cellMouseIsectPos.z - _userRobo->_position.z;

    float v15 = sqrt(POW2(v5) + POW2(v6) + POW2(v8));

    if ( v15 < 100.0 )
        return 4;

    int v18 = 0;

    NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);

    bool playerRoboAIBehavior = robo && robo->IsPlayerRoboAIBehavior();

    if ( playerRoboAIBehavior ||
         (_cellOnMouse->PurposeType != cellArea::PT_GATEOPENED && (_cellOnMouse->PurposeType != cellArea::PT_POWERSTATION || _cellOnMouse->owner != _userRobo->_owner)) )
    {
        v18 = (POW2(v15) / 230.4);
    }

    if ( IsDebugHostStationCheatEnabled() )
        v18 = 0;

    int a4 = robo->getROBO_battBeam();

    _updateMessage.energy = v18;

    int mobileEnergyCost = v18;
    if ( playerRoboAIBehavior )
        mobileEnergyCost = NC_STACK_yparobo::ScalePlayerMobileMoveEnergyCost(v18);

    if ( mobileEnergyCost > a4 )
        return 1;

    for ( NC_STACK_ypabact* &v11 : _cellOnMouse->unitsList )
    {
        if ( v11->_bact_type == BACT_TYPES_ROBO && v11->_status != BACT_STATUS_DEAD && v11->_owner != _userRobo->_owner )
            return 5;
    }

    float v20 = 100000.0;
    float v19 = -100000.0;

    ypaworld_arg136 arg136;
    arg136.vect.x = 0;
    arg136.vect.y = 50000.0;
    arg136.vect.z = 0;
    arg136.flags = 0;

    for (int j = -3; j <= 3; j++)
    {
        for (int i = -3; i <= 3; i++)
        {
            arg136.stPos.y = -25000.0;
            arg136.stPos.x = _cellMouseIsectPos.x - j * 57.14285714285715;
            arg136.stPos.z = _cellMouseIsectPos.z - i * 57.14285714285715;

            ypaworld_func136(&arg136);

            if ( arg136.isect )
            {
                if ( arg136.isectPos.y < v20 )
                    v20 = arg136.isectPos.y;

                if ( arg136.isectPos.y > v19 )
                    v19 = arg136.isectPos.y;
            }
        }
    }

    if ( abs(v19 - v20) > 800 )
        return 2;

    if ( _cellMouseIsectPos.x < 1500.0 || _cellMouseIsectPos.z > -1500.0 || _cellMouseIsectPos.x > _mapLength.x - 1500.0 || _cellMouseIsectPos.z < 1500.0 - _mapLength.y )
        return 2;

    _cellMouseIsectPos.y = v20 - _userRobo->_height;
    return 0;
}

int NC_STACK_ypaworld::ypaworld_func64__sub21__sub4(TInputState *arg, int a3)
{
    const bool waypointInputHeld =
        arg->Buttons.Is(4) && !IsPlayerSprintInputHeld();

    if ( !_makingWaypointsMode && waypointInputHeld )
    {
        _makingWaypointsMode = true;
        _waypointCount = 0;
        return a3;
    }

    if ( _makingWaypointsMode && !waypointInputHeld )
    {
        _makingWaypointsMode = false;
        return a3;
    }

    if ( _makingWaypointsMode   &&   a3 == World::DOACTION_2 &&   arg->ClickInf.flag & TClickBoxInf::FLAG_LM_DOWN )
    {
        if ( _waypointCount )
        {
            if ( (_firstWaypointPosition.XZ() - _cellMouseIsectPos.XZ()).length() < 100.0 )
            {
                _waypointCount++;
                return World::DOACTION_WP_CYCLE;
            }

            _waypointCount++;

            return World::DOACTION_WP_ADD;
        }
        else
        {
            _firstWaypointPosition = _cellMouseIsectPos;

            _waypointCount++;

            return World::DOACTION_WP_BEGIN;
        }
    }

    return a3;
}

bool NC_STACK_ypaworld::ypaworld_func64__sub21__sub6(TClickBoxInf *winp)
{
    if ( winp->flag & TClickBoxInf::FLAG_DBL_CLICK
            && _bactPrevClicked
            && Common::ABS(winp->move.ScreenPos.x - _prevMousePos.x) < 4
            && Common::ABS(winp->move.ScreenPos.y - _prevMousePos.y) < 4 )
    {
        _prevMousePos = Common::Point();

        _bactOnMouse = _bactPrevClicked;
        _bactPrevClicked = nullptr;

        _guiActFlags |= 0x20;

        return true;
    }
    else
    {
        if ( (winp->flag & TClickBoxInf::FLAG_LM_DOWN)   &&   _guiActFlags & 0x20   &&   _userRobo->_owner == _bactOnMouse->_owner )
        {
            _bactPrevClicked = _bactOnMouse;
            _prevMousePos = winp->move.ScreenPos;
        }
        else if ( winp->flag & TClickBoxInf::FLAG_LM_DOWN )
        {
            if ( !(_guiActFlags & 0x20) )
            {
                _bactPrevClicked = nullptr;
                _prevMousePos = Common::Point();
            }
        }
    }
    return false;
}

void NC_STACK_ypaworld::ypaworld_func64__sub21__sub1__sub0(TInputState *arg)
{
    _guiActFlags = 0;

    TClickBoxInf *winp = &arg->ClickInf;

    if ( arg->ClickInf.flag & TClickBoxInf::FLAG_OK )
    {
        if ( winp->selected_btn )
        {
            _guiActFlags |= 4;

            if ( winp->selected_btn == &robo_map )
            {
                if ( winp->selected_btnID == 17 )
                    _guiActFlags |= 8;
            }
            else if ( winp->selected_btn == &squadron_manager )
            {
                if ( winp->selected_btnID >= 8 && (int32_t)(squadron_manager.firstShownEntries + winp->selected_btnID - 8) < squadron_manager.numEntries )
                    _guiActFlags |= 0x40;
            }
        }

        if ( bzda.field_1D0 == 8 )
            _guiActFlags |= 2;
        else if ( bzda.field_1D0 == 1 || bzda.field_1D0 == 2 || bzda.field_1D0 == 4 || bzda.field_1D0 == 16 || bzda.field_1D0 == 32 || bzda.field_1D0 == 0x40 )
            _guiActFlags |= 0x83;
    }
}

void NC_STACK_ypaworld::ypaworld_func64__sub21__sub1__sub3__sub0(TClickBoxInf *winp)
{
    float v3 = (float)(winp->move.ScreenPos.x - (_screenSize.x / 2)) / (float)(_screenSize.x / 2);
    float v4 = (float)(winp->move.ScreenPos.y - (_screenSize.y / 2)) / (float)(_screenSize.y / 2);

    GFX::Engine.viewZoomCorrection(v3, v4, true);

    mat3x3 corrected = _viewerRotation;
    GFX::Engine.matrixAspectCorrection(corrected, true);

    float v16 = corrected.m00 * v3 + corrected.m10 * v4 + corrected.m20;
    float v17 = corrected.m01 * v3 + corrected.m11 * v4 + corrected.m21;
    float v18 = corrected.m02 * v3 + corrected.m12 * v4 + corrected.m22;

    float v14 = sqrt(POW2(v16) + POW2(v17) + POW2(v18));

    _mouseVector.x = v16 / v14;
    _mouseVector.y = v17 / v14;
    _mouseVector.z = v18 / v14;
}

void NC_STACK_ypaworld::ypaworld_func64__sub21__sub7()
{
    _updateMessage.energy = 0;

    if ( bzda.field_1D0 == 2 || bzda.field_1D0 == 4 )
    {
        if ( bzda.field_8EC != -1 )
        {
            const int id = bzda.field_2DC[bzda.field_8EC];
            _updateMessage.energy = dround(sub_4498F4() * (2 * _vhclProtos[id].GetProductionCost()));
        }
    }
    else if ( bzda.field_1D0 == 16 && bzda.field_8F4 != -1 )
    {
        const int id = bzda.field_3DC[bzda.field_8F4];
        _updateMessage.energy = dround(sub_4498F4() * _buildProtos[id].GetProductionCost());
    }

    // New Debug F11 keeps the normal authored prices visible in the Genesis
    // UI, but the actual player Host Station command is free. Zero the shared
    // action message here so affordability checks and the runtime use the same
    // authoritative cost instead of maintaining a parallel cheat path.
    if ( IsDebugHostStationCheatEnabled() )
        _updateMessage.energy = 0;
}

int sub_4D3C80(NC_STACK_ypaworld *yw)
{
    if ( !yw->_bactOnMouse )
        return 0;

    if ( yw->_bactOnMouse == yw->_userRobo )
        return 0;

    NC_STACK_ypabact *a4 = yw->_bactOnMouse;

    if ( !yw->_bactOnMouse || !yw->_bactOnMouse->_parent )
        return 0;

    if ( yw->_bactOnMouse->_parent != yw->_bactOnMouse->_host_station )
        a4 = yw->_bactOnMouse->_parent;

    if ( !a4 )
        return 0;

    yw->_bactOnMouse = a4;
    return 1;
}

void NC_STACK_ypaworld::ypaworld_func64__sub21__sub5(int arg)
{
    if ( IsSpectatorControlled() && arg != World::DOACTION_0 )
        return;

    switch ( arg )
    {
    case World::DOACTION_8:
        if ( _bactOnMouse->_bact_type != BACT_TYPES_GUN && _bactOnMouse != _userRobo )
        {
            // Resolve the clicked unit's squad commander without replacing the
            // actual world-space hover target. sub_4D3C80() mutates _bactOnMouse
            // to the commander, which makes the HP bar flash on the leader for
            // this frame before the next mouse raycast restores the clicked member.
            NC_STACK_ypabact *squadCommander = sub_4D3C3C(_bactOnMouse);
            if ( squadCommander )
            {
                _activeCmdrID = squadCommander->_commandID;
                sub_4C40AC();
            }
        }

        if ( _userRobo != _bactOnMouse )
            bzda.field_1D0 = bzda.field_1CC & 1;
        else
            bzda.field_1D0 = bzda.field_1CC & 0x20;
        break;

    case World::DOACTION_2:
        if (_activeCmdrRemapIndex >= 0)
        {
            NC_STACK_ypabact *orderedSquad = _cmdrsRemap[_activeCmdrRemapIndex];
            _updateMessage.user_action = World::DOACTION_2;
            _updateMessage.selectBact = orderedSquad;

            if ( _guiActFlags & 0x10 )
            {
                _updateMessage.target_Sect = _cellOnMouse;
                _updateMessage.target_point = _cellMouseIsectPos;
                _updateMessage.target_Bact = nullptr;

                if ( _cellOnMouse )
                {
                    // The move marker confirms the player's click, not sector
                    // ownership, fog state or distance from the ordered squad.
                    // Any valid world intersection accepted as a move order
                    // must therefore display the canonical move-order marker.
                    _moveOrderFeedbackActive = true;
                    _moveOrderFeedbackPos = _cellMouseIsectPos;
                    _moveOrderFeedbackStartTime = _timeStamp;
                }

                if ( orderedSquad )
                    yw_ClearAttackOrderFeedback(this, orderedSquad->_commandID,
                                                orderedSquad->_owner);
            }
            else
            {
                _updateMessage.target_Sect = nullptr;
                _updateMessage.target_Bact = _bactOnMouse;

                // OpenNeoUA custom: show a short animated feedback only for an
                // explicit attack order on an enemy unit. Sector attacks and
                // friendly-unit clicks do not use this marker.
                if ( _bactOnMouse &&
                     orderedSquad &&
                     _bactOnMouse != _userRobo &&
                     _bactOnMouse->_owner != _userRobo->_owner &&
                     _bactOnMouse->_status != BACT_STATUS_CREATE &&
                     _bactOnMouse->_status != BACT_STATUS_BEAM &&
                     _bactOnMouse->_status != BACT_STATUS_DEAD )
                {
                    yw_SetAttackOrderFeedback(this, orderedSquad, _bactOnMouse);
                }
                else if ( orderedSquad )
                {
                    yw_ClearAttackOrderFeedback(this, orderedSquad->_commandID,
                                                orderedSquad->_owner);
                }
            }

            bzda.field_1D0 = bzda.field_1CC & 1;
        }
        break;

    case World::DOACTION_WP_BEGIN:
    case World::DOACTION_WP_ADD:
    case World::DOACTION_WP_CYCLE:
        if (_activeCmdrRemapIndex >= 0)
        {
            _updateMessage.user_action = arg;
            _updateMessage.selectBact = _cmdrsRemap[_activeCmdrRemapIndex];

            if ( _guiActFlags & 0x30 )
            {
                _updateMessage.target_Sect = _cellOnMouse;
                _updateMessage.target_point = _cellMouseIsectPos;
                _updateMessage.target_Bact = nullptr;
            }
        }
        break;

    case World::DOACTION_ADD_UNIT1:
        _updateMessage.user_action = World::DOACTION_ADD_UNIT1;
        _updateMessage.protoID = bzda.field_2DC[bzda.field_8EC];
        _updateMessage.target_point = _mouseVector * _mouseSelDistance + _viewerPosition;

        bzda.field_1D0 = 4;

        _activeCmdrRemapIndex = -1;
        _activeCmdrID = 0;
        break;

    case World::DOACTION_ADD_UNIT2:
        if (_activeCmdrRemapIndex >= 0)
        {
            _updateMessage.user_action = World::DOACTION_ADD_UNIT2;
            _updateMessage.selectBact = _cmdrsRemap[_activeCmdrRemapIndex];

            _updateMessage.protoID = bzda.field_2DC[bzda.field_8EC];
            _updateMessage.target_point = _mouseVector * _mouseSelDistance + _viewerPosition;
        }
        break;

    case World::DOACTION_5:
        sb_0x4c66f8(this, _bactOnMouse, _viewerBact);

        if ( _bactOnMouse->_bact_type != BACT_TYPES_GUN && _bactOnMouse != _userRobo )
        {
            if ( sub_4D3C80(this) )
            {
                _activeCmdrID = _bactOnMouse->_commandID;
                sub_4C40AC();
            }
        }
        break;

    case World::DOACTION_6:
        _updateMessage.user_action = World::DOACTION_6;
        _updateMessage.protoID = bzda.field_3DC[bzda.field_8F4];
        _updateMessage.target_Sect = _cellOnMouse;
        _updateMessage.target_point = _cellMouseIsectPos;
        _updateMessage.target_Bact = nullptr;
        bzda.field_1D0 = bzda.field_1CC & 1;
        break;

    case World::DOACTION_10:
        _updateMessage.user_action = World::DOACTION_10;
        _updateMessage.target_Sect = _cellOnMouse;
        _updateMessage.target_point = _cellMouseIsectPos;
        _updateMessage.target_Bact = nullptr;
        bzda.field_1D0 = 1;
        break;

    case World::DOACTION_ABILITY:
        CastArmedSpecialAbility();
        break;

    case World::DOACTION_19:
        // OpenNeoUA custom: refuse to cycle the viewer into an artillery shell platform.
        if ( _bactOnMouse && _bactOnMouse->IsArtilleryShellPlatform() )
            break;
        _viewerBact->setBACT_viewer(false);
        _viewerBact->setBACT_inputting(false);
        _bactOnMouse->setBACT_viewer(true);
        break;

    default:
        return;
    }
}

void NC_STACK_ypaworld::ypaworld_func64__sub21(TInputState *arg)
{
    // OpenNeoUA custom: while the white artillery targeting preview is active,
    // RMB is first and foremost "cancel artillery aiming". Do this before the
    // vanilla FLAG_OK/viewer gate so the map-marker RMB binding cannot swallow it.
    // The map and the 3D world accept artillery targeting; other GUI parts do not.
    const bool artillerySurface = (_guiActFlags & 8) || (!(_guiActFlags & 4) && !_mouseGrabbed);

    if ( _userRobo && !IsSpectatorControlled() &&
         bzda.field_1D0 == 1 &&
         artillerySurface &&
         _artilleryShellManualGid &&
         (arg->ClickInf.flag & TClickBoxInf::FLAG_RM_DOWN) )
    {
        _artilleryShellManualGid = 0;
        _artilleryShellManualRadius = 0.0f;
        arg->ClickInf.flag &= ~TClickBoxInf::FLAG_RM_DOWN;
        return;
    }

    // OpenNeoUA Special Abilities: RMB in the world or on the map disarms.
    _specialAbilityTargetState = -1;
    if ( !IsSpectatorControlled() && yw_CancelSpecialAbilityOnRmb(this, arg) )
        return;

    if ( _userRobo && (arg->ClickInf.flag & TClickBoxInf::FLAG_OK) && _viewerBact )
    {
        yw_MouseSelect(arg);
        ypaworld_func64__sub21__sub7();

        if ( !IsSpectatorControlled() && yw_TryAddClickedUnitToActiveSquad(this, arg) )
        {
            _bactPrevClicked = nullptr;
            _prevMousePos = Common::Point();
            arg->ClickInf.flag &= ~TClickBoxInf::FLAG_LM_DOWN;
            return;
        }

        if ( IsSpectatorControlled() &&
             (arg->ClickInf.flag & TClickBoxInf::FLAG_LM_DOWN) &&
             (_guiActFlags & 0x20) &&
             _bactOnMouse &&
             IsValidSpectatorFollowTarget(_bactOnMouse) )
        {
            SetSpectatorFollowTarget(_bactOnMouse);
            arg->ClickInf.flag &= ~TClickBoxInf::FLAG_LM_DOWN;
            return;
        }

        if ( !IsSpectatorControlled() )
            yw_CancelSpecialAbilityOnArtilleryPick(this, arg);

        if ( !IsSpectatorControlled() &&
             bzda.field_1D0 == 1 &&
             ((_guiActFlags & 8) || (!(_guiActFlags & 4) && !_mouseGrabbed)) &&
             (arg->ClickInf.flag & TClickBoxInf::FLAG_LM_DOWN) &&
             HandleArtilleryShellMapClick() )
        {
            arg->ClickInf.flag &= ~TClickBoxInf::FLAG_LM_DOWN;
            return;
        }

        int tooltip = 0;
        int mousePointer = 0;
        int doAction = World::DOACTION_0;

        if ( _mouseGrabbed )
        {
            mousePointer = -1;
        }
        else if ( _guiDragDefaultMouse || ((_guiActFlags & 4) && !(_guiActFlags & 0x48)) )
        {
            mousePointer = 0;
        }
        else if ( robo_map.field_1E8 & 0x200 )
        {
            mousePointer = 2;
        }
        else
        {

            // The tactical map always permits marker placement, so its neutral
            // cursor is Pointer rather than the blocking Cancel cursor.
            mousePointer = (_guiActFlags & 8) ? 0 : 1;
            doAction = World::DOACTION_0;

            if ( bzda.field_1D0 == 1 )
            {
                if ( !(_guiActFlags & 0x10) )
                {
                    if ( (_guiActFlags & 0x20) )
                    {
                        if ( _userRobo->_owner == _bactOnMouse->_owner )
                        {
                            doAction = World::DOACTION_8;
                            mousePointer = 2;
                            tooltip = Locale::TIP_DO_SELECT;
                        }
                        else if ( _activeCmdrRemapIndex != -1 )
                        {
                            doAction = World::DOACTION_2;
                            mousePointer = 3;
                            tooltip = Locale::TIP_DO_ATKVHCL;
                        }
                    }
                }
                else if ( _activeCmdrRemapIndex != -1 )
                {
                    if ( _userRobo->_owner == _cellOnMouse->owner && _cellOnMouse->IsCanSee(_userRobo->_owner) )
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 4;
                        tooltip = Locale::TIP_DO_MOVE;
                    }
                    else
                    {
                        doAction = World::DOACTION_2;
                        tooltip = Locale::TIP_DO_ATKSECTOR;
                        mousePointer = 3;
                    }
                }
            }
            else if ( bzda.field_1D0 == 2 )
            {
                if ( !(_guiActFlags & 8) )
                {
                    if ( (_guiActFlags & 0x20) && _userRobo->_owner == _bactOnMouse->_owner )
                    {
                        doAction = World::DOACTION_8;
                        mousePointer = 2;
                        tooltip = Locale::TIP_DO_SELECT;
                    }
                    else
                    {
                        switch ( sb_0x4d3d44(&arg->ClickInf) )
                        {
                        case 0:
                            doAction = World::DOACTION_ADD_UNIT1;
                            mousePointer = 6;
                            tooltip = Locale::TIP_DO_NEWSQUAD;
                            break;

                        case 1:
                            tooltip = Locale::TIP_ERR_NOROOM;
                            break;

                        case 2:
                            tooltip = Locale::TIP_ERR_NOENERGY;
                            break;

                        case 3:
                            tooltip = Locale::TIP_UNITLIMIT;
                            break;

                        default:
                            break;
                        }
                    }
                }
                else if ( _activeCmdrRemapIndex != -1 )
                {
                    if ( !(_guiActFlags & 0x10) )
                    {
                        if ( _guiActFlags & 0x20 )
                        {
                            if ( _userRobo->_owner == _bactOnMouse->_owner )
                            {
                                doAction = World::DOACTION_8;
                                mousePointer = 2;
                                tooltip = Locale::TIP_DO_SELECT;
                            }
                            else
                            {
                                doAction = World::DOACTION_2;
                                mousePointer = 3;
                                tooltip = Locale::TIP_DO_ATKVHCL;
                            }
                        }
                    }
                    else if ( _userRobo->_owner == _cellOnMouse->owner && _cellOnMouse->IsCanSee(_userRobo->_owner) )
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 4;
                        tooltip = Locale::TIP_DO_MOVE;
                    }
                    else
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 3;
                        tooltip = Locale::TIP_DO_ATKSECTOR;
                    }
                }
            }
            else if ( bzda.field_1D0 == 4 )
            {
                if ( !(_guiActFlags & 8) )
                {
                    if ( (_guiActFlags & 0x20) && _userRobo->_owner == _bactOnMouse->_owner )
                    {
                        doAction = World::DOACTION_8;
                        mousePointer = 2;
                        tooltip = Locale::TIP_DO_SELECT;
                    }
                    else if ( _activeCmdrRemapIndex != -1 )
                    {
                        switch ( sb_0x4d3d44(&arg->ClickInf) )
                        {
                        case 0:
                            doAction = World::DOACTION_ADD_UNIT2;
                            mousePointer = 7;
                            tooltip = Locale::TIP_DO_ADDSQUAD;
                            break;

                        case 1:
                            tooltip = Locale::TIP_ERR_NOROOM;
                            break;

                        case 2:
                            tooltip = Locale::TIP_ERR_NOENERGY;
                            break;

                        case 3:
                            tooltip = Locale::TIP_UNITLIMIT;
                            break;

                        default:
                            break;
                        }
                    }
                }
                else if ( _activeCmdrRemapIndex != -1 )
                {

                    if ( !(_guiActFlags & 0x10) )
                    {
                        if ( _guiActFlags & 0x20 )
                        {
                            if ( _userRobo->_owner == _bactOnMouse->_owner )
                            {
                                doAction = World::DOACTION_8;
                                mousePointer = 2;
                                tooltip = Locale::TIP_DO_SELECT;
                            }
                            else
                            {
                                doAction = World::DOACTION_2;
                                mousePointer = 3;
                                tooltip = Locale::TIP_DO_ATKVHCL;
                            }
                        }
                    }
                    else if ( _userRobo->_owner == _cellOnMouse->owner && _cellOnMouse->IsCanSee(_userRobo->_owner) )
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 4;
                        tooltip = Locale::TIP_DO_MOVE;
                    }
                    else
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 3;
                        tooltip = Locale::TIP_DO_ATKSECTOR;
                    }
                }
            }
            else if (bzda.field_1D0 == 8 )
            {
                if ( _guiActFlags & 0x20 )
                {
                    // OpenNeoUA custom: artillery shell platforms cannot be possessed, so show no
                    // "take control" cursor/tooltip when hovering one (it would wrongly
                    // suggest the player can enter it).
                    if ( _bactOnMouse->IsArtilleryShellPlatform() )
                    {
                        // leave mousePointer at its neutral value: no control prompt
                    }
                    else if ( !System::IniConf::IsGameNewDebugEnabled() &&
                              arg->KbdLastDown == Input::KC_F7 &&
                              (arg->ClickInf.flag & TClickBoxInf::FLAG_RM_HOLD) )
                    {
                        doAction = World::DOACTION_19;
                        mousePointer = 8;
                    }
                    else if ( _userRobo->_owner == _bactOnMouse->_owner )
                    {
                        doAction = World::DOACTION_5;
                        mousePointer = 8;
                        tooltip = Locale::TIP_DO_CONTROL;
                    }
                }
            }
            else if ( bzda.field_1D0 == 16 )
            {
                if ( _guiActFlags & 0x20 )
                {
                    if ( _userRobo->_owner == _bactOnMouse->_owner )
                    {
                        doAction = World::DOACTION_8;
                        mousePointer = 2;
                        tooltip = Locale::TIP_DO_SELECT;
                    }
                    else
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 3;
                        tooltip = Locale::TIP_DO_ATKVHCL;
                    }
                }
                else
                {
                    switch ( UserActBuildCheck() )
                    {
                    case 0:
                        doAction = World::DOACTION_6;
                        mousePointer = 10;
                        tooltip = Locale::TIP_DO_BUILD;
                        break;

                    case 7:
                        tooltip = Locale::TIP_UNITLIMIT;
                        break;

                    case 6:
                        tooltip = Locale::TIP_ERR_NOENERGY;
                        break;

                    case 2:
                        tooltip = Locale::TIP_ERR_NOTOWNED;
                        break;

                    case 3:
                        tooltip = Locale::TIP_ERR_BUILD_TOOCLOSE;
                        break;

                    case 4:
                        tooltip = Locale::TIP_ERR_BUILD_TOOFAR;
                        break;

                    case 5:
                        tooltip = Locale::TIP_ERR_BUILD_INPROC;
                        break;

                    default:
                        break;
                    }
                }
            }
            else if ( bzda.field_1D0 == 32 )
            {
                if ( _guiActFlags & 0x20 )
                {
                    if ( _userRobo->_owner == _bactOnMouse->_owner )
                    {
                        doAction = World::DOACTION_8;
                        mousePointer = 2;
                        tooltip = Locale::TIP_DO_SELECT;
                    }
                    else
                    {
                        doAction = World::DOACTION_2;
                        mousePointer = 3;
                        tooltip = Locale::TIP_DO_ATKVHCL;
                    }
                }
                else
                {
                    switch ( ypaworld_func64__sub21__sub3() )
                    {
                    case 0:
                        doAction = World::DOACTION_10;
                        mousePointer = 9;
                        tooltip = Locale::TIP_DO_TELEPORT;
                        break;

                    case 5:
                        tooltip = Locale::TIP_ERR_UNITSINSECTOR;
                        break;

                    case 1:
                        tooltip = Locale::TIP_ERR_NOENERGY;
                        break;

                    case 2:
                        tooltip = Locale::TIP_ERR_SECTORJAGGY;
                        break;

                    case 3:
                        tooltip = Locale::TIP_ERR_LOCUNKNOWN;
                        break;

                    default:
                        break;
                    }
                }
            }
            else if ( bzda.field_1D0 == 0x40 )
            {
                UpdateSpecialAbilityTargeting(mousePointer, tooltip, doAction);
            }

            if ( IsSpectatorControlled() )
            {
                doAction = World::DOACTION_0;

                if ( (_guiActFlags & 0x20) && IsValidSpectatorFollowTarget(_bactOnMouse) )
                {
                    mousePointer = 8;
                    tooltip = Locale::TIP_DO_CONTROL;
                }
                else
                {
                    mousePointer = 1;
                    tooltip = 0;
                }
            }

            // OpenNeoUA custom: artillery shell cursor feedback.
            //  - On the map and in the 3D world: a "target here" cursor while aiming a
            //    selected artillery shell, a "selectable" cursor when hovering a manual one.
            //  - In the 3D world an automatic one shows "can't enter" (no possession).
            if ( !IsSpectatorControlled() )
            {
                bool onMap = (_guiActFlags & 8) != 0;
                bool hoverOwnArtilleryShell = (_guiActFlags & 0x20) && _bactOnMouse &&
                                      _bactOnMouse->_owner == _userRobo->_owner &&
                                      _bactOnMouse->IsArtilleryShellPlatform();

                bool onWorld = !(_guiActFlags & 4) && (_guiActFlags & (0x10 | 0x20));

                if ( (onMap || onWorld) && _artilleryShellManualGid )
                {
                    mousePointer = 3;   // aiming the bombardment zone: "target here"
                    doAction = World::DOACTION_0;
                    tooltip = 0;
                }
                else if ( hoverOwnArtilleryShell &&
                          (onMap || (!_isNetGame && _bactOnMouse->IsManualArtilleryShellPlatform())) )
                {
                    mousePointer = 2;   // hovering our artillery shell: "selectable"
                    tooltip = 0;
                }
                else if ( hoverOwnArtilleryShell )
                {
                    mousePointer = 1;   // 3D world: can't be entered
                    tooltip = 0;
                }
            }

            const bool mouseOverMapMarker =
                arg->ClickInf.selected_btn == &robo_map &&
                arg->ClickInf.selected_btnID == 17 &&
                yw_FindRoboMapMarkerAt(arg->ClickInf.move.BtnPos) >= 0;
            if ( mouseOverMapMarker )
            {
                // A marker is always an annotation, never a move/attack target.
                // Pointer feedback matches LMB drag and RMB deletion.
                mousePointer = 0;
                doAction = World::DOACTION_0;
                tooltip = 0;
            }

            _doAction = ypaworld_func64__sub21__sub4(arg, doAction);
            int v18 = _doAction;

            if ( !IsSpectatorControlled() && ypaworld_func64__sub21__sub6(&arg->ClickInf) )
            {
                // OpenNeoUA custom: a double-click must never possess an artillery shell platform.
                if ( !_bactOnMouse || !_bactOnMouse->IsArtilleryShellPlatform() )
                {
                    v18 = World::DOACTION_5;
                    mousePointer = 8;
                    arg->ClickInf.flag |= TClickBoxInf::FLAG_LM_DOWN;
                }
            }

            if ( arg->ClickInf.flag & TClickBoxInf::FLAG_LM_DOWN )
                ypaworld_func64__sub21__sub5(v18);

            if ( (arg->ClickInf.flag & TClickBoxInf::FLAG_LM_HOLD) && v18 != World::DOACTION_0 )
                mousePointer = 0;
        }

        if ( _mouseCursorHidden )
            mousePointer = -1;

        GFX::displ_arg263 v19;

        if ( mousePointer == -1 )
            v19.bitm = nullptr;
        else if (_mousePointers[mousePointer])
            v19.bitm = _mousePointers[mousePointer]->GetBitmap();

        switch ( mousePointer )
        {
        case 0:
            v19.pointer_id = 1;
            break;

        case 1:
            v19.pointer_id = 2;
            break;

        case 2:
            v19.pointer_id = 3;
            break;

        case 3:
            v19.pointer_id = 4;
            break;

        case 4:
            v19.pointer_id = 5;
            break;

        case 5:
            v19.pointer_id = 6;
            break;

        case 6:
            v19.pointer_id = 7;
            break;

        case 7:
            v19.pointer_id = 8;
            break;

        case 8:
            v19.pointer_id = 9;
            break;

        case 9:
            v19.pointer_id = 10;
            break;

        case 10:
            v19.pointer_id = 11;
            break;

        default:
            v19.pointer_id = 0;
            break;
        }

        if ( squadron_manager.field_2A8 & 1 )
            v19.pointer_id = 1;

        GFX::Engine.SetCursor(v19.pointer_id, 0);

        if ( tooltip )
            SetShowingTooltip(tooltip);
    }
}

void NC_STACK_ypaworld::ypaworld_func64__sub1(TInputState *inpt)
{
    //Precompute input
    TClickBoxInf *winp = &inpt->ClickInf;

    inpt->Buttons.UnSet(31);
    inpt->HandBrakePressed = inpt->Buttons.Is(3);

    // model = ufo never owns the generic Stop/Hand Brake action. Spy Mode has
    // its own remappable binding (Space by default), while other classes keep
    // the existing brake behavior unchanged.
    const bool controlledUfo = _userUnit && _userUnit->_bact_type == BACT_TYPES_UFO;
    if ( controlledUfo )
    {
        inpt->Buttons.UnSet(3);
        inpt->HandBrakePressed = false;
    }

    const bool cycleTargetPressed = inpt->Buttons.Is(6);
    if ( cycleTargetPressed && !_cycleTargetBtnIsDown && _userUnit )
        _userUnit->RequestHomingTargetCycle();
    _cycleTargetBtnIsDown = cycleTargetPressed;

    const bool alternativeViewPressed = inpt->Buttons.Is(7);
    if ( _userUnit )
        _userUnit->SetAlternativeViewActive(alternativeViewPressed);

    // Switch Weapon is a remappable player action, so the configured physical
    // key is authoritative here. Keep the legacy Button[1] channel only as a
    // boot-time fallback when the user binding is not available yet.
    bool weaponSwitchPressed = false;
    if ( _GameShell &&
         World::INPUT_BIND_SWITCH_WEAPON < (int)_GameShell->InputConfig.size() )
    {
        const UserData::TInputConf &switchBind =
            _GameShell->InputConfig[World::INPUT_BIND_SWITCH_WEAPON];

        if ( switchBind.Type == World::INPUT_BIND_TYPE_BUTTON &&
             switchBind.PKeyCode > Input::KC_NONE &&
             switchBind.PKeyCode < Input::KC_MAX )
            weaponSwitchPressed = Input::Engine.GetKeyState(switchBind.PKeyCode);
    }
    else
    {
        weaponSwitchPressed = inpt->Buttons.Is(1);
    }

    // The fixed secondary shortcut comes from the shared input definition.
    // On an eligible UFO the same MMB edge belongs to UFO Spy Mode, so do
    // not also route the held button into Switch Weapon. Everywhere else the
    // existing MMB weapon shortcut remains unchanged.
    const bool ufoSpyOwnsFixedShortcut =
        _mouseGrabbed && IsUfoSpyUiControlContext() &&
        World::IsFixedInputShortcutHeld(World::INPUT_BIND_TOGGLE_UFO_SPY_UI);
    if ( _mouseGrabbed && !ufoSpyOwnsFixedShortcut &&
         World::IsFixedInputShortcutHeld(World::INPUT_BIND_SWITCH_WEAPON) )
    {
        weaponSwitchPressed = true;
    }

    if ( !weaponSwitchPressed )
    {
        _weaponSwitchBtnIsDown = false;
    }
    else if ( !_weaponSwitchBtnIsDown && _userUnit && _userUnit->CycleControlledWeapon() )
    {
        // Consume the press only after a real switch. A temporarily unavailable
        // switch can therefore succeed later without requiring an unrelated key.
        _weaponSwitchBtnIsDown = true;
    }

    int v38 = 0;

    if ( _timeStamp - _vehicleTakenControlTimestamp < 500 )
        inpt->Buttons.UnSet(0);

    if ( _timeStamp - _vehicleTakenControlTimestamp > 5000 )
        _invulnerable = false;

    if ( _shellConfIsParsed )
    {
        if ( _preferences & World::PREF_JOYDISABLE )
            v38 = 1;
    }

    _fireBtnDownHappen = false;

    if ( inpt->Buttons.Is(0) )
    {
        if ( !_fireBtnIsDown )
            _fireBtnDownHappen = true;

        _fireBtnIsDown = true;
    }
    else
    {
        _fireBtnIsDown = false;
    }

    if ( _userUnit->_status == BACT_STATUS_DEAD )
    {
        _mouseGrabbed = false;
    }
    else if ( winp->flag & TClickBoxInf::FLAG_RM_DOWN )
    {
        if ( _mouseGrabbed
                || winp->selected_btn == &robo_map
                || winp->selected_btn == &bzda
                || winp->selected_btn == &squadron_manager
                || (!(bzda.field_1D0 & 1) && _activeCmdrRemapIndex != -1) )
        {
            if ( _mouseGrabbed )
            {
                _mouseGrabbed = false;
            }
            else
            {
                if ( !IsSpectatorControlled() && winp->selected_btn != &robo_map && winp->selected_btn != &bzda && !(bzda.field_1D0 & 1) )
                    bzda.field_1D0 = bzda.field_1CC & 1;
            }
        }
        else
        {
            _mouseGrabbed = true;

            Input::Engine.ResetSlider(10);
            Input::Engine.ResetSlider(11);
        }
    }

    if ( _mouseGrabbed ) // If grabbed mouse
    {
        // Piu-piu mazafaka
        winp->selected_btnID = -1;
        winp->flag &= ~(TClickBoxInf::FLAG_BTN_DOWN | TClickBoxInf::FLAG_BTN_HOLD | TClickBoxInf::FLAG_BTN_UP);

        inpt->Sliders[0] += inpt->Sliders[10];
        inpt->Sliders[1] += inpt->Sliders[11];
        inpt->Sliders[3] += inpt->Sliders[10];
        inpt->Sliders[5] -= inpt->Sliders[11] * 1.5;

        if ( World::IsFixedInputShortcutHeld(World::INPUT_BIND_FIRE) )
            inpt->Buttons.Set(0);

    }

    if ( !v38 )
    {
        int v13 = _userUnit->_bact_type == BACT_TYPES_TANK || _userUnit->_bact_type == BACT_TYPES_CAR;
        int v34 = _userUnit->_bact_type == BACT_TYPES_ROBO;

        if ( !_framesElapsed )
        {
            _oldJoyX = inpt->Sliders[12];
            _oldJoyY = inpt->Sliders[13];
            _oldJoyZ = inpt->Sliders[14];
            _oldJoyHatX = inpt->Sliders[15];
            _oldJoyHatY = inpt->Sliders[16];
        }

        int v45 = fabs(_oldJoyX - inpt->Sliders[12]) >= 0.05;
        int v44 = fabs(_oldJoyY - inpt->Sliders[13]) >= 0.05;
        int v46 = fabs(_oldJoyZ - inpt->Sliders[14]) >= 0.05;
        int v43 = fabs(_oldJoyHatX - inpt->Sliders[15]) >= 0.05;
        int v47 = fabs(_oldJoyHatY - inpt->Sliders[16]) >= 0.05;

        if ( v45 || v44 || v46 || v43 || v47)
        {
            _oldJoyX = inpt->Sliders[12];
            _oldJoyY = inpt->Sliders[13];
            _oldJoyZ = inpt->Sliders[14];
            _oldJoyHatX = inpt->Sliders[15];
            _oldJoyHatY = inpt->Sliders[16];
        }

        if ( _joyIgnoreX )
        {
            if ( v45 )
                _joyIgnoreX = false;
        }
        else
        {
            if ( ( v13 && inpt->Sliders[3] != 0.0 ) || inpt->Sliders[0] != 0.0 )
                _joyIgnoreX = true;
        }

        if ( _joyIgnoreY )
        {
            if ( v44 || v43 || v47 )
                _joyIgnoreY = false;
        }
        else
        {
            if ( v13 )
            {
                if ( (_preferences & World::PREF_ALTJOYSTICK ) && inpt->Sliders[5] != 0.0 )
                    _joyIgnoreY = true;
                else if ( inpt->Sliders[4] != 0.0 )
                    _joyIgnoreY = true;
            }
            else if ( inpt->Sliders[1] != 0.0 )
                _joyIgnoreY = true;
        }

        if ( _joyIgnoreZ )
        {
            if ( v46 || v43 || v47 )
                _joyIgnoreZ = false;
        }
        else
        {
            if ( v13 )
            {
                if ( (_preferences & World::PREF_ALTJOYSTICK) && inpt->Sliders[4] != 0.0 )
                    _joyIgnoreZ = true;
            }
            else if ( !v34 && inpt->Sliders[2] != 0.0 )
                _joyIgnoreZ = true;
        }

        if ( inpt->ClickInf.flag & TClickBoxInf::FLAG_BTN_DOWN )
        {
            if ( !(v43 || v44 || v45 || v46 || v47) )
            {
                _joyIgnoreY = true;
                _joyIgnoreX = true;
            }
        }

        if ( _joyIgnoreX )
            inpt->Sliders[12] = 0;

        if ( _joyIgnoreY )
            inpt->Sliders[13] = 0;

        if ( _joyIgnoreZ )
            inpt->Sliders[14] = 0;

        if ( !_joyIgnoreX )
        {
            if ( v13 )
                inpt->Sliders[3] += inpt->Sliders[12];
            else
                inpt->Sliders[0] += inpt->Sliders[12];
        }

        if ( !_joyIgnoreY )
        {
            if ( v13 )
            {
                if ( _preferences & World::PREF_ALTJOYSTICK )
                {
                    if ( inpt->Sliders[16] != 0.0 )
                        inpt->Sliders[5] += inpt->Sliders[16];
                    else
                        inpt->Sliders[5] += inpt->Sliders[13] * 2.0;
                }
                else
                {

                    if ( fabs(inpt->Sliders[13]) < 0.3 )
                        inpt->Buttons.Set(3);
                    else
                        inpt->Sliders[4] += -inpt->Sliders[13];

                    inpt->Buttons.Set(31);
                }
            }
            else
            {
                inpt->Sliders[1] += inpt->Sliders[13];
            }
        }

        if ( !_joyIgnoreZ )
        {
            if ( v13 )
            {
                if ( _preferences & World::PREF_ALTJOYSTICK )
                {
                    if ( inpt->Sliders[4] != 0.0 )
                    {
                    }
                    else if ( fabs(inpt->Sliders[14]) < 0.3 )
                    {
                        inpt->Buttons.Set(3);
                    }
                    else
                        inpt->Sliders[4] += inpt->Sliders[14];

                    inpt->Buttons.Set(31);
                }
                else
                {
                    if ( inpt->Sliders[5] == 0.0 )
                        inpt->Sliders[5] += inpt->Sliders[16];
                }
            }
            else
            {
                if ( inpt->Sliders[2] == 0.0 )
                    inpt->Sliders[2] += inpt->Sliders[14];
            }
        }
        if ( inpt->Buttons.Is(16) )
            inpt->Buttons.Set(0);

        if ( inpt->Buttons.Is(17) )
            inpt->Buttons.Set(2);

        if ( inpt->Buttons.Is(18) )
            inpt->Buttons.Set(1);

        if ( inpt->Buttons.Is(19) )
        {
            inpt->Buttons.Set(3);
            inpt->HandBrakePressed = true;
        }
    }

    if ( _userUnit && _userUnit->_bact_type == BACT_TYPES_UFO )
    {
        // Synthetic joystick auto-brake must not reintroduce the removed UFO
        // handbrake after the explicit input was consumed above.
        inpt->Buttons.UnSet(3);
        inpt->HandBrakePressed = false;
    }
}
