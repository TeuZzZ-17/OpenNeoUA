// Level start: common loader, type/owner/height/building maps, robos, squads, buddies and tech upgrade buildings.
// ypaworld game logic core: level loading, maps, units creation, sector ownership and per-frame world updates.
// Areas split into their own files:
//   yw_spectator.cpp ....... spectator mode and follow camera
//   yw_superitem.cpp ....... super items (custom waves, detonation, front)
//   yw_mobile_power.cpp .... power stations, mobile power generators and sector energy
//   yw_fx.cpp .............. transient visuals, chain/decoration/atmospheric FX
//   yw_render.cpp .......... rendering of sectors, fillers, sky, transient VPs and the game view
//   yw_recorder.cpp ........ replay recorder
//   yw_debug.cpp ........... debug overlays and F1 info overlay
//   yw_artillery_markers.cpp artillery shell map markers
// Shared helpers are declared in yw_game_impl.h.
#include <cinttypes>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cctype>
#include <vector>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include "common/env.h"
#include "common/includes.h"
#include "game/yw_internal.h"
#include "game/yw.h"
#include "game/yw_net.h"
#include "platform/windp.h"
#include "nucleus/loaders.h"
#include "game/yparobo.h"
#include "gui/font.h"
#include "gui/uacommon.h"
#include "system/inivals.h"
#include "system/gametime.h"
#include "system/system.h"
#include "world/spin.h"
#include "common/crashdiag.h"
#include "game/yw_game_impl.h"
#include "world/collision_shape.h"
#include "game/ypatank.h"

int NC_STACK_ypaworld::LevelCommonLoader(TLevelDescription *mapp, int levelID, int a5, bool playAsOtherFaction)
{
    if ( !mapp || levelID < 0 ||
            (size_t)levelID >= _globalMapRegions.MapRegions.size() )
        return 0;

    if ( playAsOtherFaction && !LoadAlternateMissionPrototypes() )
        return 0;
    _alternateFactionDebrief = false;

    StopAmbientLevelSound();
    ResetLocations();
    StopAtmosphericFXLoopSound();
    ClearMobilePowerFXRuntime();

    int ok = 0;

    *mapp = TLevelDescription();

    _gameplayStats.fill( World::TPlayerStatus() );

    _debugBlastRings.clear();
    ResetPlasmaCurrencyRuntime();
    _timeStamp = 0;
    _classicViewSelected = false; // every mission starts in the cockpit
    System::GameClock.Reset(_timeStamp);
    _msgTimestampHSReturn = 0;
    _msgTimestampEnemySector = 0;
    _msgTimestampGates = 0;
    _msgTimestampPSUnderAtk = 0;
    _framesElapsed = 0;

    _levelInfo.LevelID = levelID;
    _levelInfo.Mode = a5;
    _levelInfo.State = TLevelInfo::STATE_PLAYING;
    _levelInfo.OwnerMask = 0;
    _levelInfo.UserMask = 0;

    _cellOnMouse = nullptr;
    _bactOnMouse = nullptr;
    _damageHoverTargets.clear();
    _bactPrevClicked = nullptr;
    ClearArtilleryShellMarkers();
    _artilleryShellManualGid = 0;
    _artilleryShellManualRadius = 0.0f;
    _viewerBact = nullptr;
    _userRobo = nullptr;
    _buildingPlacements.clear();
    _userUnit = nullptr;
    _makingWaypointsMode = false;
    _gamePaused = false;
    _gamePausedTimeStamp = 0;
    _debugGameplaySlowMotionPercent = 0;
    _debugSpeedKey = Input::KC_NONE;
    _debugGameplayFrozen = false;
    _debugHostStationCheat = false;
    _debugGlobalInvulnerability = false;
    _joyIgnoreX = true;
    _joyIgnoreY = true;
    _joyIgnoreZ = false;
    _helpURL.clear();
    _prevUnitId = 0;
    _fireBtnIsDown = false;
    _fireBtnDownHappen = false;
    _playerHSDestroyed = false;
    _vehicleSectorRatio = 0;
    _beamEnergyCurrent = 0;
    _invulnerable = false;

    _levelInfo.Gates.clear();
    _levelInfo.SuperItems.clear();

    _techUpgrades.clear();

    _netEvent = TNetGameEvent();
    _countUnitsPerOwner.fill(0);

    _dbgTotalSquadCountMax = 0;
    _dbgTotalVehicleCountMax = 0;
    _dbgTotalFlakCountMax = 0;
    _dbgTotalWeaponCountMax = 0;
    _dbgTotalRoboCountMax = 0;

    _playerOwner = 0;

    /* Set hidden fractions to default world's*/
    _hiddenFractions = _worldHiddenFractions;

    const bool levelWindowed = _GameShell->IsWindowedFlag() || System::IniConf::GfxWindowed.Get<bool>();
    if ( _gfxMode != GFX::Engine.GetGfxMode() || levelWindowed != GFX::Engine.GetGfxMode().windowed )
    {
        GFX::Engine.SetResolution(_gfxMode, levelWindowed);

        GFX::Engine.setWDD_cursor( (_preferences & World::PREF_SOFTMOUSE) != 0 );

        const Common::Point physicalScreenSize = GFX::Engine.GetScreenSize();
        std::string fontStr = physicalScreenSize.x >= 512 ? Locale::Text::Font() : Locale::Text::SmallFont();
        fontStr = System::ResolveMenuFontDescr(fontStr);
        GFX::Engine.LoadFontByDescr(fontStr);
        Gui::UA::LoadFont(fontStr);
    }

    // Loading screens still use the real output resolution. The gameplay UI
    // switches to its 480-line logical canvas only after loading is complete.
    _screenSize = GFX::Engine.GetScreenSize();

    NC_STACK_bitmap *diskScreenImage = loadDisk_screen(this);

    if ( diskScreenImage )
        draw_splashScreen(this, diskScreenImage);


    std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:fonts");

    int v19 = load_fonts_and_icons();

    Common::Env.SetPrefix("rsrc", oldRsrc);

    if ( !v19 )
        return 0;

    int tod = loadTOD(this, "tod.def");

    int next_tod = tod + 1;

    if ( next_tod + 2490 > 2512 )
        next_tod = 0;

    writeTOD(this, "tod.def", next_tod);

    if ( diskScreenImage )
    {
        drawSplashScreenWithTOD(this, diskScreenImage, Locale::Text::ToD(tod, " "));
        diskScreenImage->Delete();
    }

    _screenSize = GFX::Engine.GetVirtualUIResolution();
    Input::Engine.SetPointerResolution(GFX::Engine.GetScreenSize(), _screenSize);
    Gui::Root::Instance.SetScreenSize(_screenSize);

    _profileFramesCount = 0;
    for (int i = 0; i < PFID_MAX; i++)
    {
        _profileVals[i] = 0;
        _profileMax[i] = 0;
        _profileMin[i] = 100000;
        _profileTotal[i] = 0;
    }

    _history.Clear();
    _historyLastIsTimeStamp = false;

    audio_volume = SFXEngine::SFXe.getMasterVolume();

    _voiceMessage.Reset();

    Common::Env.SetPrefix("rsrc", "data:");

    if ( sub_4DA41C(mapp, _globalMapRegions.MapRegions[_levelInfo.LevelID].MapDirectory) && mapp->IsOk() )
    {
        _script.reset();

        if (mapp->EventLoopID >= 1 && mapp->EventLoopID <= 3)
        {
            _script = std::make_unique<World::LuaEvents>(this);
            _script->LoadFile(fmt::sprintf("lesson%d.lua", mapp->EventLoopID));
            _script->CallInit(_timeStamp);
        }
        else if (!_luaScriptName.empty())
        {
            _script = std::make_unique<World::LuaEvents>(this);
            _script->LoadFile(_luaScriptName);
            _script->CallInit(_timeStamp);
        }

        _energyAccumMap.Clear();
        _nextPSForUpdate = 0;

        _inBuildProcess.clear();

        Common::Env.SetPrefix("rsrc", fmt::sprintf("data:set%d", mapp->SetID));

        sb_0x44ca90__sub2(this, mapp);

        if ( yw_LoadSet(mapp->SetID) )
        {
            if ( yw_loadSky(this, mapp->SkyStr) )
                ok = 1;
        }
    }

    FFeedback_Init();

    if ( ok )
    {
        GFX::Engine.SetLevelVisualFilter(mapp->FilterStr);
        StartAmbientLevelSound(*mapp);
        LoadAtmosphericFXProfile(*mapp);
    }
    else
    {
        ClearAtmosphericFXRuntime();
        ClearMobilePowerFXRuntime();
        _atmosphericFXProfile = World::TAtmosphericFXProfile();
    }

    return ok;
}

bool NC_STACK_ypaworld::LoadTypeMap(const std::string &mapName)
{
    if ( _lvlTypeMap.IsNull() )
        _lvlTypeMap = World::LoadMapDataFromImage(mapName);

    if ( _lvlTypeMap.IsNull() )
        return false;

    SetMapSize(_lvlTypeMap.Size());

    for(int y = 0; y < _mapSize.y; y++)
    {
        for (int x = 0; x < _mapSize.x; x++)
        {
            cellArea &cell = _cells(x, y);
            const uint8_t sectorId = _lvlTypeMap(cell.CellId);
            Common::Point slot;
            if ( !SetCellSectorType(cell, sectorId, &slot) )
            {
                const int sectorType = _secTypeArray[sectorId].SectorType;
                ypa_log_out(
                    "LoadTypeMap: invalid SET sector descriptor: map='%s' cell=[%d,%d] sector_id=%u sector_type=%d slot=[%d,%d].\n",
                    mapName.c_str(), x, y, (unsigned)sectorId,
                    sectorType, slot.x, slot.y);
                CrashDiag::Breadcrumb(
                    "LEVEL_TYPEMAP_INVALID",
                    "map=%s cell=%d,%d sector_id=%u sector_type=%d slot=%d,%d",
                    mapName.c_str(), x, y, (unsigned)sectorId,
                    sectorType, slot.x, slot.y);
                return false;
            }
        }
    }
    return true;
}

bool NC_STACK_ypaworld::SetCellSectorType(cellArea &cell, uint8_t sectorId, Common::Point *badSlot)
{
    TSectorDesc *sectp = &_secTypeArray[sectorId];

    cell.type_id = sectorId;
    cell.SectorType = sectp->SectorType;
    cell.energy_power = 0;

    const int maxBuildingX = sectp->SectorType == 1 ? 1 : 3;
    const int maxBuildingY = sectp->SectorType == 1 ? 1 : 3;
    for (int bldY = 0; bldY < maxBuildingY; bldY++)
    {
        for (int bldX = 0; bldX < maxBuildingX; bldX++)
        {
            TSubSectorDesc *subSector = sectp->SubSectors.At(bldX, bldY);
            if ( !subSector )
            {
                if ( badSlot )
                    *badSlot = Common::Point(bldX, bldY);
                return false;
            }

            cell.buildings_health.At(bldX, bldY) = subSector->StartHealth;
        }
    }
    return true;
}

bool NC_STACK_ypaworld::LoadOwnerMap(const std::string &mapName)
{
    _countSectorsPerOwner.fill(0);

    if ( _lvlOwnMap.IsNull() )
        _lvlOwnMap = World::LoadMapDataFromImage(mapName);

    if ( _lvlOwnMap.IsNull() )
        return false;

    if ( _lvlOwnMap.Size() != _mapSize )
    {
        ypa_log_out("Mapsize mismatch %s: is [%d,%d], should be [%d,%d].\n", mapName.c_str(), _lvlOwnMap.Width(), _lvlOwnMap.Height(), _mapSize.x, _mapSize.y);
        _lvlOwnMap.Clear();
        return false;
    }


    for (uint32_t yy = 0; yy < _lvlOwnMap.Height(); yy++)
    {
        for (uint32_t xx = 0; xx < _lvlOwnMap.Width(); xx++)
        {
            Common::Point cellId(xx, yy);
            if ( IsGamePlaySector( cellId ) )
            {
                _cells(cellId).owner = _lvlOwnMap(cellId);
                _countSectorsPerOwner[ _lvlOwnMap(cellId) ]++;
            }
            else
            {
                _cells(cellId).owner = 0;
                _countSectorsPerOwner[ 0 ]++;
            }
        }
    }

    return true;
}

bool NC_STACK_ypaworld::LoadHightMap(const std::string &mapName)
{
    _borderWallTopReady = false;

    if ( _lvlHeightMap.IsNull() )
        _lvlHeightMap = World::LoadMapDataFromImage(mapName);

    if ( _lvlHeightMap.IsNull() )
        return false;

    if ( _lvlHeightMap.Size() != _mapSize )
    {
        ypa_log_out("Mapsize mismatch %s: is [%d,%d], should be [%d,%d].\n", mapName.c_str(), _lvlHeightMap.Width(), _lvlHeightMap.Height(), _mapSize.x, _mapSize.y);
        _lvlHeightMap.Clear();
        return false;
    }

    for (int y = 0; y < _mapSize.y; y++)
    {
        for (int x = 0; x < _mapSize.x; x++)
        {
            cellArea &cell = _cells(x, y);
            cell.height = (-100.0) * _lvlHeightMap( cell.CellId );
            cell.CenterPos = World::SectorIDToCenterPos3( cell.CellId );
            cell.CenterPos.y = cell.height;
        }
    }

    for (int y = 1; y < _mapSize.y; y++)
    {
        for (int x = 1; x < _mapSize.x; x++)
        {
            _cells(x, y).averg_height = (_cells(x    ,     y).height +
                                         _cells(x - 1,     y).height +
                                         _cells(x - 1, y - 1).height +
                                         _cells(x    , y - 1).height ) / 4.0;
        }
    }

    // The four vanilla RAND wall skeletons have a 2700-unit vertical span.
    // Their local ground stays at Y=0, so a per-cell Y scale can align only
    // the upper edge without moving the terrain strip at the map boundary.
    for (int y = 0; y < _mapSize.y; y++)
    {
        for (int x = 0; x < _mapSize.x; x++)
        {
            const bool corner = (x == 0 || x == _mapSize.x - 1) &&
                                (y == 0 || y == _mapSize.y - 1);
            const cellArea &cell = _cells(x, y);

            if ( !cell.IsBorder() || corner )
                continue;

            const float vanillaTopY = cell.height - World::CVMapBorderWallHeight;
            if ( !_borderWallTopReady || vanillaTopY < _borderWallTopY )
            {
                _borderWallTopY = vanillaTopY;
                _borderWallTopReady = true;
            }
        }
    }

    return true;
}

bool NC_STACK_ypaworld::yw_createRobos(const std::vector<MapRobo> &Robos)
{
    if ( _levelInfo.Mode != 1 )
    {
        _levelInfo.OwnerMask = 0;
        int firstOwner = Robos.empty() ? 0 : Robos[0].Owner;
        _levelInfo.UserMask = (firstOwner >= 0 && firstOwner < (int)World::CVFractionsCount) ? (1 << firstOwner) : 0;

        if(IsPlasmaCurrencyEnabled())
            for(int id:_workshopOwned)
                if(id>=0&&id<(int)_vhclProtos.size()&&_vhclProtos[id].Index>=0&&
                   _vhclProtos[id].model_id!=BACT_TYPES_ROBO)
                    _vhclProtos[id].disable_enable_bitmask|=_levelInfo.UserMask;
        if(IsPlasmaCurrencyEnabled())
            for(int id:_workshopBuildings)
                if(id>=0&&id<(int)_buildProtos.size()&&_buildProtos[id].Index>=0)
                    _buildProtos[id].EnableMask|=_levelInfo.UserMask;
        bool first = true;

        for ( const MapRobo &roboInf : Robos)
        {
            ypaworld_arg136 v14;
            v14.stPos = vec3d::X0Z(roboInf.Pos) - vec3d::OY(30000.0);
            v14.vect = vec3d::OY(50000.0);
            v14.flags = 0;

            ypaworld_arg146 v15;
            v15.vehicle_id = roboInf.VhclID;
            if(first&&IsPlasmaCurrencyEnabled()&&(_workshopHost==WorkshopResistanceHost||_workshopOwned.count(_workshopHost))&&
               _workshopHost>=0&&_workshopHost<(int)_vhclProtos.size()&&
               _vhclProtos[_workshopHost].Index>=0&&_vhclProtos[_workshopHost].model_id==BACT_TYPES_ROBO)
                v15.vehicle_id=_workshopHost;
            v15.pos = roboInf.Pos;

            ypaworld_func136(&v14);

            if ( v14.isect )
                v15.pos.y += v14.isectPos.y;

            NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>( ypaworld_func146(&v15) );

            if ( robo )
            {
                int v20 = 0;

                ypaworld_func134(robo);

                int v12;

                if ( !first )
                {
                    v12 = roboInf.Energy;
                }
                else
                {
                    v12 = roboInf.Energy / 4;

                    if ( !IsPlayingAsOtherFaction() && v12 < _maxRoboEnergy )
                    {
                        v12 = _maxRoboEnergy;
                        v20 = _maxReloadConst;
                    }

                }

                robo->_owner = roboInf.Owner;
                robo->_energy = v12;
                robo->_energy_max = v12;
                // Workshop: the final Host energy is scaled, so batteries and reload_const follow.
                ApplyWorkshopUpgrades(robo);
                v12 = robo->_energy_max;
                for ( World::TRoboGun &gun : robo->_roboGuns )
                    ApplyWorkshopMountedUpgrades(gun.gun_obj, *robo);

                if ( !v20 )
                {
                    if ( roboInf.ReloadConst )
                        v20 = roboInf.ReloadConst;
                    else
                        v20 = robo->_energy_max;
                }

                robo->_reload_const = v20;

                robo->setBACT_bactCollisions(true);
                robo->setROBO_fillMode(15);
                robo->setROBO_battVehicle(v12);
                robo->setROBO_battBeam(v12);

                _levelInfo.OwnerMask |= 1 << roboInf.Owner;

                robo->setROBO_epConquer(roboInf.ConBudget);
                robo->setROBO_epDefense(roboInf.DefBudget);
                robo->setROBO_epRadar(roboInf.RadBudget);
                robo->setROBO_epPower(roboInf.PowBudget);
                robo->setROBO_epSafety(roboInf.SafBudget);
                robo->setROBO_epChangeplace(roboInf.CplBudget);
                robo->setROBO_epRobo(roboInf.RobBudget);
                robo->setROBO_epReconnoitre(roboInf.RecBudget);
                robo->setROBO_viewAngle(roboInf.ViewAngle);
                robo->setROBO_safDelay(roboInf.SafDelay);
                robo->setROBO_powDelay(roboInf.PowDelay);
                robo->setROBO_cplDelay(roboInf.CplDelay);
                robo->setROBO_radDelay(roboInf.RadDelay);
                robo->setROBO_defDelay(roboInf.DefDelay);
                robo->setROBO_conDelay(roboInf.ConDelay);
                robo->setROBO_recDelay(roboInf.RecDelay);
                robo->setROBO_robDelay(roboInf.RobDelay);

                if ( first )
                {
                    robo->setBACT_viewer(true);
                    robo->setBACT_inputting(true);
                }
            }

            first = false;
        }
    }
    return true;
}

bool NC_STACK_ypaworld::LoadBlgMap(const std::string &mapName)
{
    if ( _lvlBuildingsMap.IsNull() )
        _lvlBuildingsMap = World::LoadMapDataFromImage(mapName);

    if ( _lvlBuildingsMap.IsNull() )
        return false;

    if ( _lvlBuildingsMap.Size() != _mapSize )
    {
        ypa_log_out("Mapsize mismatch %s: is [%d,%d], should be [%d,%d].\n", mapName.c_str(), _lvlBuildingsMap.Width(), _lvlBuildingsMap.Height(), _mapSize.x, _mapSize.y);
        _lvlBuildingsMap.Clear();
        return false;
    }

    for ( int y = 0; y < _mapSize.y; y++)
    {
        for ( int x = 0; x < _mapSize.x; x++)
        {
            int blg = _lvlBuildingsMap(x, y);
            cellArea &cell = _cells(x, y);

            if (blg && cell.owner)
            {
                ypaworld_arg148 arg148;

                arg148.owner = cell.owner;
                arg148.blg_ID = blg;
                arg148.field_C = 1;
                arg148.field_18 = 0;
                arg148.CellId = cell.CellId;

                ypaworld_func148(&arg148);
            }
            else if ( blg && !cell.IsBorder() && !_buildProtos[blg].sector_file.empty() )
            {
                // typ_map cannot name the slot of an external sector (it changes with the set):
                // a neutral building with a .sector file shows that sector. Vanilla keeps typ_map.
                const uint8_t sectorId = _buildProtos[blg].SecType;
                if ( SetCellSectorType(cell, sectorId) )
                    _lvlTypeMap(cell.CellId) = sectorId;
                else
                    SetCellSectorType(cell, _lvlTypeMap(cell.CellId));
            }
        }
    }

    return true;
}

void NC_STACK_ypaworld::yw_InitSquads(const std::vector<MapSquad> &squads)
{
    if ( _levelInfo.Mode != 1 )
    {
        std::unique_ptr<Collision::Scene> localPlacementScene;
        Collision::Scene *placementScene = _collisionScene.get();
        if ( !placementScene )
        {
            localPlacementScene.reset(new Collision::Scene(*this));
            placementScene = localPlacementScene.get();
        }
        size_t i = 0;
        for ( const MapSquad &squad : squads )
        {
            NC_STACK_yparobo *robo = nullptr;

            // The player's faction may own a second Host Station (e.g. with
            // Play As): its level squads belong to the player's one. The unit
            // list is newest-first, so a plain search would pick the other.
            if ( _userRobo && _userRobo->_owner == squad.Owner )
                robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);

            if ( !robo )
            {
                for( NC_STACK_ypabact *unit : _unitsList )
                {
                    if ( unit->_bact_type == BACT_TYPES_ROBO && unit->_owner == squad.Owner)
                    {
                        robo = dynamic_cast<NC_STACK_yparobo *>(unit);
                        break;
                    }
                }
            }

            if ( !robo )
            {
                ypa_log_out("WARNING: yw_InitSquads(): no host robo for squad[%d], owner %d!\n", i, squad.Owner);
            }
            else
            {
                // yw_InitSquads runs after LoadBlgMap, so building geometry is
                // already available.  Capture this host's existing children so
                // only the freshly authored squad units are corrected; saved
                // units and unrelated runtime children keep their positions.
                std::set<NC_STACK_ypabact *> existingSquadUnits;
                const auto collectSquad = [&](const auto &visit,
                                              NC_STACK_ypabact *unit) -> void {
                    if ( !unit ) return;
                    existingSquadUnits.insert(unit);
                    for ( NC_STACK_ypabact *child : unit->GetKidList() )
                        visit(visit, child);
                };
                for ( NC_STACK_ypabact *child : robo->GetKidList() )
                    collectSquad(collectSquad, child);
                vec3d squadPos;

                ypaworld_arg136 arg136;
                arg136.stPos.x = squad.X;
                arg136.stPos.y = -50000.0;
                arg136.stPos.z = squad.Z;
                arg136.vect = vec3d::OY(100000.0);
                arg136.flags = 0;
                ypaworld_func136(&arg136);

                if ( arg136.isect )
                    squadPos = arg136.isectPos - vec3d::OY(50.0);
                else
                {
                    yw_130arg sect_info;
                    sect_info.pos_x = squad.X;
                    sect_info.pos_z = squad.Z;

                    if ( !GetSectorInfo(&sect_info) )
                    {
                        ypa_log_out("yw_InitSquads(): no valid position for squad[%d]!\n", i);
                        return;
                    }

                    squadPos.x = squad.X;
                    squadPos.y = sect_info.pcell->height;
                    squadPos.z = squad.Z;
                }
                // Create squad by robo method
                robo->MakeSquad( std::vector<int>(squad.Count, squad.VhclID), squadPos, squad.Useable); // yparobo_func133

                const auto placeFreshSquad = [&](const auto &visit,
                                                 NC_STACK_ypabact *unit) -> void {
                    if ( !unit ) return;
                    if ( !existingSquadUnits.count(unit) &&
                         (unit->_status == BACT_STATUS_NORMAL ||
                          unit->_status == BACT_STATUS_IDLE) &&
                         placementScene->PlaceAboveTerrain(unit) )
                    {
                        // An authored tank placed on a roof starts supported,
                        // using the ordinary ground controller rather than a fall.
                        if ( auto *tank=dynamic_cast<NC_STACK_ypatank *>(unit) )
                            if ( tank->AlignVehicleAI(0.0f,nullptr)==NC_STACK_ypatank::ALIGN_DONE )
                            {
                                unit->_status_flg|=BACT_STFLAG_LAND;
                                unit->_old_pos=unit->_position;
                                placementScene->ResetActorPose(unit);
                            }
                    }
                    for ( NC_STACK_ypabact *child : unit->GetKidList() )
                        visit(visit, child);
                };
                for ( NC_STACK_ypabact *child : robo->GetKidList() )
                {
                    placeFreshSquad(placeFreshSquad, child);
                }
            }

            i++;
        }
    }
}

void NC_STACK_ypaworld::InitBuddies()
{
    if ( !IsPlayingAsOtherFaction() && !_levelInfo.Buddies.empty() )
    {
        int squad_sn = 0;

        std::vector<TMapBuddy> buds = _levelInfo.Buddies;
        while ( true )
        {
            std::vector<int> VhclIDS;
            int wrkID = -1;
            for (std::vector<TMapBuddy>::iterator it = buds.begin(); it != buds.end(); )
            {
                if (wrkID == -1 || wrkID == it->CommandID )
                {
                    wrkID = it->CommandID;
                    VhclIDS.push_back(it->Type);
                    it = buds.erase(it);
                }
                else
                    it++;
            }

            if ( wrkID == -1 )
                break;

            vec3d squadPos =    _userRobo->_position +
                                vec3d(  sin(squad_sn * 1.745) * 500.0,
                                        0.0,
                                        cos(squad_sn * 1.745) * 500.0 );

            ypaworld_arg136 arg136;
            arg136.stPos = squadPos.X0Z() + vec3d(0.5, -50000.0, 0.75);
            arg136.vect = vec3d::OY(100000.0);
            arg136.flags = 0;

            ypaworld_func136(&arg136);

            if ( arg136.isect )
                squadPos.y = arg136.isectPos.y + -100.0;

            NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(_userRobo);

            robo->MakeSquad(VhclIDS, squadPos, true); //robo 133 method

            squad_sn++;
        }
    }
}

void NC_STACK_ypaworld::yw_InitTechUpgradeBuildings()
{
    _upgradeTimeStamp = 0;
    _upgradeBuildId = 0;
    _upgradeMaxActiveVehicleId = 0;
    _upgradeAbilityId = 0;
    _upgradeVehicleId = 0;
    _upgradeWeaponId = 0;
    _upgradeId = -1;
    _gemUnlockSoundAttemptedPath.clear();

    for (size_t i = 0; i < _techUpgrades.size(); i++)
    {
        TMapGem &gem = _techUpgrades[i];
        cellArea &cell = _cells(gem.CellId);

        if (gem.BuildingID)
        {
            if ( cell.PurposeType != cellArea::PT_BUILDINGS || gem.BuildingID != cell.PurposeIndex )
            {
                ypaworld_arg148 arg148;
                arg148.owner = cell.owner;
                arg148.blg_ID = gem.BuildingID;
                arg148.CellId = gem.CellId;
                arg148.field_C = 1;
                arg148.field_18 = 0;

                ypaworld_func148(&arg148);
            }
        }

        cell.PurposeType = cellArea::PT_TECHUPGRADE;
        cell.PurposeIndex = i;
    }
}
