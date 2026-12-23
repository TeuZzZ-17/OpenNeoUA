// Level deletion and teardown, damage hover targets, network messages and history events.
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
#include "game/yw_parts.h"

void NC_STACK_ypaworld::DeleteLevel()
{
    _collisionScene.reset();
    // Only victory banks this run, before the existing profile save and teardown.
    CommitPlasmaCurrency();
    _alternateFactionDebrief = IsPlayingAsOtherFaction();
    _missionMapStatusSnapshotValid = false;
    if ( _levelInfo.State == TLevelInfo::STATE_COMPLETED && !_isNetGame && !_alternateFactionDebrief )
    {
        for ( size_t i = 0; i < _globalMapRegions.MapRegions.size(); i++ )
            _missionMapStatusSnapshot[i] = _globalMapRegions.MapRegions[i].Status;

        _missionMapStatusSnapshotLevel = _levelInfo.LevelID;
        _missionMapStatusSnapshotValid = true;
    }

    if ( !_alternateFactionDebrief )
        EnableLevelPasses();

    if ( _levelInfo.State == TLevelInfo::STATE_COMPLETED )
    {
        _prepareDebrief = true;
        if ( _firstContactFaction && !_alternateFactionDebrief )
            _levelInfo.JodieFoster[ _firstContactFaction ] = 1;
    }
    else
    {
        _prepareDebrief = false;
    }

    if ( _levelInfo.State == TLevelInfo::STATE_COMPLETED && !_alternateFactionDebrief )
    {
        if ( _GameShell )
        {
            FSMgr::FileHandle *fil = uaOpenFileAlloc(fmt::sprintf("save:%s/sgisold.txt", _GameShell->UserName), "w");

            if ( fil )
                delete fil;

            if ( IsPlasmaCurrencyEnabled() )
                WorkshopCollectOwned();
            SaveSettings(_GameShell, fmt::sprintf("%s/user.txt", _GameShell->UserName), World::SDF_ALL);

            fil = uaOpenFileAlloc("env:user.def", "w");

            if ( fil )
            {
                fil->printf("%s", _GameShell->UserName.c_str());
                delete fil;
            }
        }
    }

    if ( _isNetGame )
    {
        if ( !_GameShell->sentAQ )
            NetSendExitMsg(0);

        _GameShell->ypaworld_func151__sub7();
        _GameShell->yw_netcleanup();

        _prepareDebrief = true;
        _gameWasNetGame = true;

        if ( _userUnit )
            _userOwnerIdWasInNetGame = _userUnit->_owner;
    }
    else
    {
        _userOwnerIdWasInNetGame = 0;
        _gameWasNetGame = false;
    }

    if ( _replayRecorder->do_record )
        recorder_stoprec(this);

    _screenShotSeq = false;
    _replayRecorder->do_record = 0;

    NC_STACK_bitmap *disk = loadDisk_screen(this);

    if ( disk )
    {
        draw_splashScreen(this, disk);
        disk->Delete();
    }

    //ypaworld_func151__sub5(this); Free map events
    _voiceMessage.Reset();

    SFXEngine::SFXe.setMasterVolume(audio_volume);

    GUI_Close();

    if ( _skyObject )
    {
        _skyObject->Delete();
        _skyObject = nullptr;
    }

    int plowner;
    if ( _userRobo )
        plowner = _userRobo->_owner;
    else
        plowner = 0;

    BeginLevelTeardown();

    while ( !_deadCacheList.empty() )
    {
        NC_STACK_ypabact *bct = _deadCacheList.front();

        if ( _gameWasNetGame )
        {
            if ( plowner != bct->_owner && bct->_bact_type == BACT_TYPES_ROBO )
                NetRemove(bct);
        }

        bct->Delete();
    }

    while ( !_unitsList.empty() )
    {
        NC_STACK_ypabact *bct = _unitsList.front();

        if ( _gameWasNetGame )
        {
            if ( plowner != bct->_owner && bct->_bact_type == BACT_TYPES_ROBO )
                NetRemove(bct);
        }

        bct->Delete();
    }

    // NetRemove can fill deadcache, so clean it again
    while ( !_deadCacheList.empty() )
        _deadCacheList.front()->Delete();

    _transientVPs.clear();
    _nextTransientVPId = 1;
    _damageHoverTargets.clear();
    ProtosFreeSounds();

    sb_0x44ac24(this);

    _powerStations.clear();
    _energyAccumMap.Clear();

    _lvlTypeMap.Clear();
    _lvlOwnMap.Clear();
    _lvlBuildingsMap.Clear();
    _lvlHeightMap.Clear();

    if ( _GameShell )
        _GameShell->samples1_info.Position = vec3d();

    // The multiplayer maps change the unit data.
    if ( _gameWasNetGame || _arena.Running )
    {
        LoadProtosScript(_initScriptFilePath);
    }

    _arena.Running = false;

    if ( _campaignProtos )
    {
        SwapMissionPrototypes(*_campaignProtos);
        _campaignProtos.reset();
    }

    EndLevelTeardown();
}

void NC_STACK_ypaworld::BeginLevelTeardown()
{
    _levelTeardownInProgress = true;
    _debugGameplaySlowMotion = false;
    _debugGameplayFastMotion = false;
    _debugGameplayFrozen = false;
    _debugHostStationCheat = false;
    _debugGlobalInvulnerability = false;
    ResetPlasmaCurrencyRuntime();
    StopAmbientLevelSound();
    ResetLocations();
    StopAtmosphericFXLoopSound();
    ClearAtmosphericFXRuntime();
    ClearMobilePowerFXRuntime();
    _atmosphericFXProfile = World::TAtmosphericFXProfile();
    ClearSuperItemRuntime();
    ClearSpecialAbilityRuntime();

    // NC_STACK_ypaworld is reused by restart/load/menu transitions. Invalidate
    // every mission-owned reference before the first BACT is destroyed so UI,
    // debug and delayed runtime state cannot observe the outgoing hierarchy.
    _particles.Clear();
    Common::DeleteAndNull(&_script);
    _transientVPs.clear();
    _nextTransientVPId = 1;
    ClearProceduralEnergyFX();
    ClearGroundDecals();
    ClearTerrainCraters();
    ArenaFreeModels();
    _damageHoverTargets.clear();
    _inBuildProcess.clear();
    _debugBlastRings.clear();
    ClearArtilleryShellMarkers();
    _artilleryShellManualGid = 0;
    _artilleryShellManualRadius = 0.0f;

    _hudMissileMultiLockTargets.clear();
    _cmdrsRemap.clear();
    _spectatorFollowTarget = nullptr;
    _lastMsgSender = nullptr;
    _viewerBact = nullptr;
    _userRobo = nullptr;
    _userUnit = nullptr;
    ResetPlayerSprint();
    _bactOnMouse = nullptr;
    _bactPrevClicked = nullptr;
    _cellOnMouse = nullptr;
    _guiDragElement = nullptr;
    _guiDragging = false;
    _guiDragDefaultMouse = false;
    _mouseGrabbed = false;
    _guiActFlags = 0;
    _doAction = World::DOACTION_0;
    _guiVisor = bact_hudi();
    _updateMessage = update_msg();

    _vehicleTakenControlTimestamp = 0;
    _vehicleTakenCommandId = 0;
    _activeCmdrID = 0;
    _activeCmdrRemapIndex = 0;
    _activeCmdrKidsCount = 0;
    _cmdrIdToSelect = -1;
    _makingWaypointsMode = false;
    _waypointCount = 0;
    _playerInHSGun = false;
    _upgradeId = 0;
    _upgradeTimeStamp = 0;
    _roboDeathTimeScaleEndTime = 0;
    _kamikazeFireTimeScaleDrainGid = 0;
    _kamikazeFireTimeScaleHpDrainRemainder = 0.0;
    _kamikazeFireInputWasHeld = false;
    System::GameClock.Reset(_timeStamp);
    _upgradeVehicleId = 0;
    _upgradeWeaponId = 0;
    _upgradeBuildId = 0;
    _upgradeMaxActiveVehicleId = 0;
    _gemUnlockSoundAttemptedPath.clear();
}

void NC_STACK_ypaworld::EndLevelTeardown()
{
    _levelTeardownInProgress = false;
}

bool NC_STACK_ypaworld::IsLevelTeardownInProgress() const
{
    return _levelTeardownInProgress;
}

void NC_STACK_ypaworld::ypaworld_func153(bact_hudi *arg)
{
    if ( !arg->field_18 )
        _hudMissileMultiLockTargets.clear();

    _guiVisor = *arg;
}

void NC_STACK_ypaworld::NoteUserDamageHover(NC_STACK_ypabact *attacker, NC_STACK_ypabact *target)
{
    if ( !attacker || !target || !_userUnit )
        return;

    // Fire from a Unit Gun/module mounted on the controlled unit counts as the
    // player's own fire, so its targets show the HP bar too.
    if ( (attacker != _userUnit && !attacker->IsMountedFamilyWith(_userUnit)) ||
         _userUnit != _viewerBact || !_userUnit->getBACT_inputting() )
        return;

    if ( target == attacker || target == _userUnit ||
         target->_bact_type == BACT_TYPES_MISSLE ||
         target->_status == BACT_STATUS_DEAD ||
         target->_status == BACT_STATUS_CREATE ||
         target->_status == BACT_STATUS_BEAM ||
         target->ShouldHideFromTargetUI() )
        return;

    int32_t hoverUntil = _timeStamp + 800;
    for (TDamageHoverTarget &hover : _damageHoverTargets)
    {
        if ( hover.target == target )
        {
            hover.until = hoverUntil;
            return;
        }
    }

    TDamageHoverTarget hover;
    hover.target = target;
    hover.until = hoverUntil;
    _damageHoverTargets.push_back(hover);
}

std::vector<NC_STACK_ypabact *> NC_STACK_ypaworld::GetUserDamageHoverTargets()
{
    std::vector<NC_STACK_ypabact *> targets;

    for (auto it = _damageHoverTargets.begin(); it != _damageHoverTargets.end(); )
    {
        NC_STACK_ypabact *target = it->target;
        if ( !target ||
             _timeStamp > it->until ||
             target->_status == BACT_STATUS_DEAD ||
             target->_status == BACT_STATUS_CREATE ||
             target->_status == BACT_STATUS_BEAM ||
             target->ShouldHideFromTargetUI() )
        {
            it = _damageHoverTargets.erase(it);
            continue;
        }

        targets.push_back(target);
        ++it;
    }

    return targets;
}

void NC_STACK_ypaworld::ClearUserDamageHoverTarget(NC_STACK_ypabact *target)
{
    if ( !target )
        return;

    for (auto it = _damageHoverTargets.begin(); it != _damageHoverTargets.end(); )
    {
        if ( it->target == target )
            it = _damageHoverTargets.erase(it);
        else
            ++it;
    }
}

void NC_STACK_ypaworld::ypaworld_func176(yw_arg176 *arg)
{
    arg->field_4 = _reloadRatioClamped[arg->owner];
    arg->field_8 = _reloadRatioPositive[arg->owner];
}

void NC_STACK_ypaworld::ypaworld_func177(yw_arg177 *arg)
{
    //Reown sectors for new owner

    if ( !arg->field_4 ) //New owner
        return;

    if ( arg->bact == _userRobo && !FindAlliedHost(arg->bact) )
        _playerHSDestroyed = true;

    if ( _userRobo )
    {
        if ( _userRobo->_owner == arg->field_4 )
            _beamEnergyCapacity += _beamEnergyAdd;
    }

    for ( NC_STACK_ypabact* &unit : _unitsList )
    {
        if ( unit &&
             unit->_bact_type == BACT_TYPES_ROBO &&
             unit != arg->bact &&
             arg->bact->_owner == unit->_owner &&
             unit->_energy > 0 &&
             unit->_status != BACT_STATUS_DEAD &&
             !(unit->_status_flg &
               (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_CLEAN)) )
            return;
    }

    for (int i = 0; i < _mapSize.y; i++)
    {
        for (int j = 0; j < _mapSize.x; j++)
        {
            cellArea &v9 = _cells(j, i);

            // Capture the Flag: a flag's home stays with its faction to the end.
            if ( v9.owner == arg->bact->_owner && !ArenaIsFlagHome(Common::Point(j, i)) )
                CellSetOwner(&v9, arg->field_4);
        }
    }

    if ( !_userRobo )
        return;

    if ( _userRobo->_owner != arg->field_4 )
        return;

    for (int i = 0; i < _mapSize.y; i++)
    {
        for (int j = 0; j < _mapSize.x; j++)
        {
            cellArea &v15 = _cells(j, i);

            if ( v15.PurposeType == cellArea::PT_TECHUPGRADE && v15.owner == _userRobo->_owner )
            {

                if ( _isNetGame )
                    sub_47C29C(this, &v15, v15.PurposeIndex);
                else
                    yw_ActivateWunderstein(&v15, v15.PurposeIndex);

                HistoryEventAdd( World::History::Upgrade(j, i, v15.owner, _techUpgrades[ _upgradeId ].Type, _upgradeVehicleId, _upgradeWeaponId, _upgradeBuildId) );
            }

        }
    }
}

//179 method in yw_net


void NC_STACK_ypaworld::ypaworld_func180(yw_arg180 *arg)
{
    if ( _shellConfIsParsed )
    {
        if ( _preferences & (World::PREF_JOYDISABLE | World::PREF_FFDISABLE) )
            return;
    }

    switch ( arg->effects_type )
    {
    case 0:
        Input::Engine.ForceFeedback(Input::FF_STATE_START, Input::FF_TYPE_MISSILEFIRE);
        break;

    case 1:
        Input::Engine.ForceFeedback(Input::FF_STATE_START, Input::FF_TYPE_GRENADEFIRE);
        break;

    case 2:
        Input::Engine.ForceFeedback(Input::FF_STATE_START, Input::FF_TYPE_BOMBFIRE);
        break;

    case 3:
        Input::Engine.ForceFeedback(Input::FF_STATE_START, Input::FF_TYPE_MINIGUN);
        break;

    case 4:
        Input::Engine.ForceFeedback(Input::FF_STATE_STOP, Input::FF_TYPE_MINIGUN);
        break;

    case 5:
    {
        NC_STACK_ypabact *bct = _userUnit;
        Input::Engine.ForceFeedback(Input::FF_STATE_START, Input::FF_TYPE_COLLISION,
            arg->field_4, 0.0,
            (arg->field_C - bct->_position.z) * bct->_rotation.m02 + (arg->field_8 - bct->_position.x) * bct->_rotation.m00,
            -((arg->field_8 - bct->_position.x) * bct->_rotation.m20 + (arg->field_C - bct->_position.z) * bct->_rotation.m22));

    }
    break;

    default:
        break;
    }
}

bool NC_STACK_ypaworld::NetSendMessage(uamessage_base *data, size_t dataSize, const std::string &recvID, bool garantee)
{
    if (_GameShell->noSent)
        return false;

    return _netDriver->Send(data, dataSize, recvID, garantee);
}

bool NC_STACK_ypaworld::NetBroadcastMessage(uamessage_base *data, size_t dataSize, bool garantee)
{
    if (_GameShell->noSent)
        return false;

    if ( _GameShell->netPlayerOwner != 0 && data->msgID != UAMSG_VHCLENERGY )
        _GameShell->msgcount++;

    return _netDriver->Broadcast(data, dataSize, garantee);
}

int ypaworld_func183__sub0(int lvlID, const char *userName)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc( fmt::sprintf("save:%s/%d.fin", userName, lvlID) , "r");

    if ( !fil )
        return 0;

    delete fil;
    return 1;
}

// Advanced Create Level
size_t NC_STACK_ypaworld::ypaworld_func183(yw_arg161 *arg)
{
    if ( !arg || arg->lvlID < 0 ||
            (size_t)arg->lvlID >= _globalMapRegions.MapRegions.size() )
        return 0;

    int v6;

    if ( !arg->freshStart && !BriefingUsesAlternateFaction(arg->lvlID) &&
         _globalMapRegions.MapRegions[ arg->lvlID ].Status == TMapRegionInfo::STATUS_COMPLETED &&
         ypaworld_func183__sub0(arg->lvlID, _GameShell->UserName.c_str()) )
    {
        std::string savename = fmt::sprintf("save:%s/%d.fin", _GameShell->UserName, arg->lvlID);
        v6 = LoadGame(savename);

        if ( !v6 )
        {
            ypa_log_out("Warning: in YWM_ADVANCEDCREATELEVEL: YWM_LOADGAME of %s failed!\n", savename.c_str());
            return 0;
        }

        if ( _userRobo )
            _userRobo->_energy = _userRobo->_energy_max;
    }
    else
    {
        v6 = ypaworld_func161(arg);

        if ( !v6 )
            ypa_log_out("Warning: in YWM_ADVANCEDCREATELEVEL: YWM_CREATELEVEL %d failed!\n", arg->lvlID);
    }

    if ( v6 )
    {
        // Every fresh mission start, including replaying a completed mission,
        // begins at the second-closest tactical-map zoom.
        SetFreshLevelTacticalMapZoom();

        if ( !SaveGame(MissionRestartSavePath()) )
            ypa_log_out("Warning: could not create restart file for level %d, user %s.\n", _levelInfo.LevelID, _GameShell->UserName.c_str());
    }

    _lvlPrimevalTypeMap = _lvlTypeMap;
    _lvlPrimevalOwnMap = _lvlOwnMap;

    return v6;
}

void NC_STACK_ypaworld::HistoryEventAdd(const World::History::Record &arg)
{
    switch ( arg.type )
    {
    case World::History::TYPE_FRAME: // Do not write timestamp every frame, wait for any another data
        _historyLastIsTimeStamp = true;
        _historyLastFrame = static_cast<const World::History::Frame&>(arg);
        break;

    case World::History::TYPE_CONQ:
    case World::History::TYPE_VHCLKILL:
    case World::History::TYPE_VHCLCREATE:
    case World::History::TYPE_PLASMA:
    case World::History::TYPE_POWERST:
    case World::History::TYPE_UPGRADE:

        if (_historyLastIsTimeStamp) // If
            _history.Write(_historyLastFrame.MakeByteArray());

        _history.Write(arg.MakeByteArray());

        _historyLastIsTimeStamp = false;

        if (_GameShell && _GameShell->isHost )
            arg.AddScore(&_gameplayStats);
        break;

    default:
        break;
    }


}

void NC_STACK_ypaworld::ypaworld_func185(const void *arg)
{
    dprintf("MAKE ME %s\n","ypaworld_func185");
}
