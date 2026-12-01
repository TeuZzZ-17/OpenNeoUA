#include "common/glyph_key.h"
// World helpers: base/level loading support, sky and miscellaneous ypaworld functions.
#include <inttypes.h>
#include <cctype>
#include <string.h>

#include "common/includes.h"
#include "system/movie.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "gui/lstvw.h"
#include "gui/font.h"
#include "gui/button.h"
#include "platform/windp.h"
#include "common/env.h"
#include "nucleus/loaders.h"
#include "nucleus/ilbm.h"
#include "system/inivals.h"
#include "common/utils.h"

extern GuiList stru_5C91D0;

int NC_STACK_ypaworld::yw_ScanLevels()
{
    int v2 = 1;
    if ( !sb_0x4e1a88(false) )
        v2 = 0;
    if ( !sb_0x4e1a88(true) )
        v2 = 0;
    return v2;
}

int loadTOD(NC_STACK_ypaworld *yw, const char *fname)
{
    int tod = 0;
    if ( yw->_GameShell )
    {
        std::string path = fmt::sprintf("save:%s/%s", yw->_GameShell->UserName, fname);

        // Optional per-profile tip-of-day state. New profiles create it after first read.
        if ( !uaFileExist(path) )
            return tod;

        FSMgr::FileHandle *fil = uaOpenFileAlloc(path, "r");

        if ( fil )
        {
            std::string lnbuf;
            if ( fil->ReadLine(&lnbuf) )
            {
                size_t pos = lnbuf.find_first_of("\n\r;");
                if (pos != std::string::npos)
                    lnbuf.erase(pos);

                tod = std::stol(lnbuf, 0, 0);
            }
            delete fil;
        }
    }
    return tod;
}

int writeTOD(NC_STACK_ypaworld *yw, const char *fname, int tod)
{
    int v6 = 0;
    if ( yw->_GameShell )
    {
        FSMgr::FileHandle *fil = uaOpenFileAlloc( fmt::sprintf("save:%s/%s", yw->_GameShell->UserName, fname), "w");

        if ( fil )
        {
            fil->printf("%d", tod);
            delete fil;
            v6 = 1;
        }
    }
    return v6;
}

void NC_STACK_ypaworld::GameShellBlitBkg(NC_STACK_bitmap *bitm)
{
    GFX::rstr_arg204 a4;
    a4.pbitm = bitm->GetBitmap();

    a4.float14 = Common::FRect(-1.0, -1.0, 1.0, 1.0);
    a4.float4 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

    GFX::Engine.raster_func202(&a4);
}

void NC_STACK_ypaworld::sub_4491A0(const std::string &movie_fname)
{
    std::string buf = correctSeparatorAndExt( Common::Env.ApplyPrefix( movie_fname ) );

    if ( System::IniConf::GfxMoviePlayer.Get<bool>() )
    {
        GFX::Engine.EndFrame();

        if ( _preferences & World::PREF_CDMUSICDISABLE )
                SFXEngine::SFXe.StopMusicTrack(false); // Stop music without reset track ID

        System::Movie.PlayMovie(buf, _GameShell->soundVolume);

        if ( _preferences & World::PREF_CDMUSICDISABLE )
            SFXEngine::SFXe.PlayMusicTrack();

        GFX::Engine.BeginFrame();
    }

    Input::Engine.QueryInput(&input_states);

    input_states.KbdLastHit = Input::KC_NONE;
    input_states.KbdLastDown = Input::KC_NONE;
    input_states.HotKeyID = -1;
}

void NC_STACK_ypaworld::FreeFillers()
{
    _fillersHorizontal.fill(nullptr);
    _fillersVertical.fill(nullptr);

    if ( _fillerSide )
    {
        _fillerSide->Delete();
        _fillerSide = nullptr;
    }

    if ( _fillerCross )
    {
        _fillerCross->Delete();
        _fillerCross = nullptr;
    }
}

void NC_STACK_ypaworld::FreeLegos()
{
    ClearExternalSectors();
    for (TLego &lego : _legoArray)
    {
        if (lego.CollisionSkelet)
            lego.CollisionSkelet->Delete();

        lego = TLego();
    }
}

void NC_STACK_ypaworld::FreeBriefDataSet()
{
    // External BASE families may reuse shared resources from the active SET.
    // Release them before the SET owner so no cached pointer crosses SETs.
    ClearSharedExternalBases();
    _vhclModels.clear();
    _attachedFXGeometryCache.clear();
    FreeLegos();
    FreeFillers();
    ClearOverrideModels();

    for (TSubSectorDesc &ssec : _subSectorArray)
        ssec = TSubSectorDesc();

    for (TSectorDesc &styp : _secTypeArray)
        styp = TSectorDesc();

    if ( _setData )
    {
        _setData->Delete();
        _setData = nullptr;
        _setId = 0;
    }
}

void NC_STACK_ypaworld::FreeBriefing()
{
    FreeBriefDataSet();

    _lvlTypeMap.Clear();

    _briefScreen.UnloadRes();
    _briefScreen.Stage = TBriefengScreen::STAGE_NONE;

    GuiWinClose(&stru_5C91D0);
    stru_5C91D0.Free();
}

static std::string yw_BriefingPlayAsOwnerName(int owner)
{
    switch (owner)
    {
    case 1:
        return Locale::Text::Advanced(Locale::ADV_RESIST);
    case 2:
        return Locale::Text::Advanced(Locale::ADV_SULG);
    case 3:
        return Locale::Text::Advanced(Locale::ADV_MYKO);
    case 4:
        return Locale::Text::Advanced(Locale::ADV_TAER);
    case 5:
        return Locale::Text::Advanced(Locale::ADV_BLKSCT);
    case 6:
        return Locale::Text::Advanced(Locale::ADV_GHOR);
    default:
        return Locale::Text::OpenUA(Locale::OUA_UNKNOWN);
    }
}

static bool yw_BriefingPlayAsOwnerValid(int owner)
{
    return owner >= 1 && owner <= 6;
}

void NC_STACK_ypaworld::BriefingInitPlayAsOwners()
{
    _briefScreen.PlayAsOwners.clear();
    _briefScreen.PlayAsSelectedIndex = 0;
    _briefScreen.PlayAsLevelID = _levelInfo.LevelID;

    if ( !System::IniConf::GamePlayAsOtherFactions.Get<bool>() )
        return;

    std::string ownersLog;

    for ( const MapRobo &robo : _briefScreen.Desc.Robos )
    {
        if ( !yw_BriefingPlayAsOwnerValid(robo.Owner) )
            continue;

        bool alreadyAdded = false;
        for ( int16_t owner : _briefScreen.PlayAsOwners )
        {
            if ( owner == robo.Owner )
            {
                alreadyAdded = true;
                break;
            }
        }

        if ( alreadyAdded )
            continue;

        if ( !ownersLog.empty() )
            ownersLog += ", ";

        ownersLog += fmt::sprintf("%d=%s", robo.Owner, yw_BriefingPlayAsOwnerName(robo.Owner));
        _briefScreen.PlayAsOwners.push_back(robo.Owner);
    }

    ypa_log_out("Play As: detected begin_robo owners: %s\n", ownersLog.empty() ? "<none>" : ownersLog.c_str());

    if ( !_briefScreen.Desc.Robos.empty() )
    {
        int firstOwner = _briefScreen.Desc.Robos[0].Owner;
        for ( size_t i = 0; i < _briefScreen.PlayAsOwners.size(); i++ )
        {
            if ( _briefScreen.PlayAsOwners[i] == firstOwner )
            {
                _briefScreen.PlayAsSelectedIndex = i;
                break;
            }
        }
    }
}

bool NC_STACK_ypaworld::BriefingHasPlayAsChoices() const
{
    return System::IniConf::GamePlayAsOtherFactions.Get<bool>() &&
           _briefScreen.PlayAsOwners.size() > 1;
}

int16_t NC_STACK_ypaworld::BriefingSelectedPlayAsOwner() const
{
    if ( _briefScreen.PlayAsOwners.empty() )
        return 0;

    int32_t idx = _briefScreen.PlayAsSelectedIndex;
    if ( idx < 0 || idx >= (int32_t)_briefScreen.PlayAsOwners.size() )
        idx = 0;

    return _briefScreen.PlayAsOwners[idx];
}

void NC_STACK_ypaworld::BriefingCyclePlayAsOwner()
{
    if ( !BriefingHasPlayAsChoices() )
        return;

    _briefScreen.PlayAsSelectedIndex++;
    if ( _briefScreen.PlayAsSelectedIndex >= (int32_t)_briefScreen.PlayAsOwners.size() )
        _briefScreen.PlayAsSelectedIndex = 0;

    int owner = BriefingSelectedPlayAsOwner();
    ypa_log_out("Play As: selected owner %d (%s)\n", owner, yw_BriefingPlayAsOwnerName(owner).c_str());
}

std::vector<MapRobo> NC_STACK_ypaworld::BriefingReorderRobosForPlayAs(const std::vector<MapRobo> &Robos) const
{
    if ( !System::IniConf::GamePlayAsOtherFactions.Get<bool>() )
        return Robos;

    if ( _briefScreen.PlayAsLevelID != _levelInfo.LevelID )
        return Robos;

    int owner = BriefingSelectedPlayAsOwner();

    if ( !yw_BriefingPlayAsOwnerValid(owner) || Robos.empty() )
        return Robos;

    ypa_log_out("Play As: start mission selected owner %d (%s)\n", owner, yw_BriefingPlayAsOwnerName(owner).c_str());

    size_t selectedIndex = Robos.size();
    for ( size_t i = 0; i < Robos.size(); i++ )
    {
        if ( Robos[i].Owner == owner )
        {
            selectedIndex = i;
            break;
        }
    }

    if ( selectedIndex == Robos.size() )
    {
        ypa_log_out("Play As: selected owner not found in runtime begin_robo list; vanilla order kept.\n");
        return Robos;
    }

    if ( selectedIndex == 0 )
    {
        ypa_log_out("Play As: runtime begin_robo order unchanged; selected owner is already first.\n");
        return Robos;
    }

    std::vector<MapRobo> reordered;
    reordered.reserve(Robos.size());
    reordered.push_back(Robos[selectedIndex]);

    for ( size_t i = 0; i < Robos.size(); i++ )
    {
        if ( i != selectedIndex )
            reordered.push_back(Robos[i]);
    }

    ypa_log_out("Play As: runtime begin_robo reorder moved owner %d from index %d to index 0.\n", owner, (int)selectedIndex);

    return reordered;
}

std::string NC_STACK_ypaworld::BriefingPlayAsButtonText() const
{
    int owner = BriefingSelectedPlayAsOwner();

    if (!yw_BriefingPlayAsOwnerValid(owner))
        return Locale::Text::OpenUA(Locale::OUA_PLAY_AS);

    return fmt::sprintf(Locale::Text::OpenUA(Locale::OUA_PLAY_AS_FORMAT),
                        yw_BriefingPlayAsOwnerName(owner));
}

void NC_STACK_ypaworld::FreeDebrief()
{
    _briefScreen.Clear();
    _briefScreen.Stage = TBriefengScreen::STAGE_NONE;

    _levelInfo.State = TLevelInfo::STATE_MENU;
    _missionMapStatusSnapshotValid = false;
}

bool NC_STACK_ypaworld::CanRestartCompletedMission() const
{
    return _missionMapStatusSnapshotValid &&
           !_gameWasNetGame &&
           _levelInfo.State == TLevelInfo::STATE_DEBRIEFING &&
           _missionMapStatusSnapshotLevel == _levelInfo.LevelID;
}

bool NC_STACK_ypaworld::RestartCompletedMission()
{
    if ( !CanRestartCompletedMission() || !_GameShell )
        return false;

    const int32_t levelID = _missionMapStatusSnapshotLevel;
    const uint64_t plasmaBank = _plasmaCurrencyBank;

    // Reuse the mission-start rollback already used by the abort/net paths so
    // buddies, upgrades, player totals and first-contact state return to their
    // exact pre-run values. Map-region statuses are not part of settings.tmp,
    // so restore only that one missing progression surface from our snapshot.
    const bool restored = LoadSettings("settings.tmp", _GameShell->UserName,
                       (World::SDF_BUDDY | World::SDF_PROTO | World::SDF_USER),
                       false);
    // Restarting from the victory screen keeps Plasma already earned by winning.
    _plasmaCurrencyBank = plasmaBank;
    if ( !restored )
    {
        ypa_log_out("Restart Mission: unable to restore pre-mission settings.\n");
        return false;
    }

    for ( size_t i = 0; i < _globalMapRegions.MapRegions.size(); i++ )
        _globalMapRegions.MapRegions[i].Status = _missionMapStatusSnapshot[i];

    // Restart is a new attempt, even if this region was already completed
    // before the run. Other regions keep their pre-run progression.
    _globalMapRegions.MapRegions[levelID].Status = TMapRegionInfo::STATUS_ENABLED;

    // DeleteLevel has already persisted the completed run. Replace that file
    // with the restored pre-run state before starting the level again.
    if ( !SaveSettings(_GameShell,
                       fmt::sprintf("%s/user.txt", _GameShell->UserName),
                       World::SDF_ALL) )
    {
        // Keep the restored in-memory state authoritative and continue into
        // the fresh start. ProcessMenuFrame performs the normal settings save once
        // more before loading the mission, avoiding an inconsistent debrief
        // where Complete Mission could act on an already-restored run.
        ypa_log_out("Restart Mission: restored progression could not be persisted yet; retrying on level start.\n");
    }

    _GameShell->envAction.action = EnvAction::ACTION_RESTART_MISSION;
    _GameShell->envAction.params[0] = levelID;
    _GameShell->envAction.params[1] = levelID;
    FreeDebrief();
    return true;
}

// Select map
void ypaworld_func158__sub4__sub1__sub0(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    float v3 = (float)inpt->ClickInf.move.ScreenPos.x / (float)yw->_screenSize.x;
    float v4 = (float)inpt->ClickInf.move.ScreenPos.y / (float)yw->_screenSize.y;

    if (v3 < 0.0)
        v3 = 0.0;
    if (v3 > 1.0)
        v3 = 1.0;

    if (v4 < 0.0)
        v4 = 0.0;
    if (v4 > 1.0)
        v4 = 1.0;

    int v6 = 0;
    size_t v7 = 0;

    if ( yw->_globalMapRegions.MaskImage )
    {
        if ( inpt->ClickInf.selected_btnID == -1 )
        {
            ResBitmap *a4 = yw->_globalMapRegions.MaskImage->GetBitmap();

            int xpos = a4->width * v3;
            int ypos = a4->height * v4;

            SDL_LockSurface(a4->swTex);
            v7 = ((uint8_t *)a4->swTex->pixels)[a4->swTex->pitch * ypos + xpos];
            SDL_UnlockSurface(a4->swTex);

            if ( v7 > 0 && v7 < 256 )
            {
                int v15 = yw->_globalMapRegions.MapRegions[v7].Status;
                if ( v15 != TMapRegionInfo::STATUS_NONE && v15 != TMapRegionInfo::STATUS_DISABLED && v15 != TMapRegionInfo::STATUS_NETWORK )
                    v6 = 1;
            }
        }
    }

    if ( v6 )
    {
        if ( v7 != yw->_globalMapRegions.SelectedRegion )
        {
            if ( yw->_GameShell )
                SFXEngine::SFXe.startSound(&yw->_GameShell->samples1_info, 8);
        }
        yw->_globalMapRegions.SelectedRegion = v7;
    }
    else
    {
        yw->_globalMapRegions.SelectedRegion = 0;
    }
}

void splashScreen_OutText(NC_STACK_ypaworld *yw, const std::string &txt, int x, int y)
{
    CmdStream cmdbuf;
    cmdbuf.reserve(2048);

    if ( !txt.empty() )
    {
        FontUA::select_tileset(&cmdbuf, 15);
        FontUA::set_xpos(&cmdbuf, x);
        FontUA::set_ypos(&cmdbuf, y);

        FontUA::set_txtColor(&cmdbuf, yw->_iniColors[13].r, yw->_iniColors[13].g, yw->_iniColors[13].b);

        Stok parse(txt, "\n\r");
        std::string line;
        while( parse.GetNext( &line ) )
        {
            FontUA::FormateClippedText(yw->_guiTiles[15], &cmdbuf, line, yw->_screenSize.x - x, ' ');

            FontUA::next_line(&cmdbuf);
        }

        FontUA::set_end(&cmdbuf);

        GFX::Engine.ProcessDrawSeq(cmdbuf);
    }
}

void NC_STACK_ypaworld::DrawMapRegionsTutorial()
{
    if ( _globalMapRegions.MenuImage && _globalMapRegions.MaskImage && _globalMapRegions.RolloverImage )
    {
        GFX::rstr_arg204 a4;
        a4.pbitm = _globalMapRegions.MenuImage->GetBitmap();

        a4.float4 = Common::FRect(-1.0, -1.0, 1.0, 1.0);
        a4.float14 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

        GFX::Engine.raster_func202(&a4);

        for (size_t i = 0; i < _globalMapRegions.MapRegions.size(); i++)
        {
            TMapRegionInfo &region = _globalMapRegions.MapRegions[i];

            if ( !region.Rect.IsEmpty() )
            {
                ResBitmap *v20 = nullptr;

                if ( region.Status == TMapRegionInfo::STATUS_ENABLED ||  region.Status == TMapRegionInfo::STATUS_COMPLETED)
                {
                    if ( i == _globalMapRegions.SelectedRegion )
                    {
                        v20 = _globalMapRegions.RolloverImage->GetBitmap();
                    }
                }

                if ( v20 )
                {
                    GFX::rstr_218_arg v17;
                    v17.bitm_intern = v20;
                    v17.bitm_intern2 = _globalMapRegions.MaskImage->GetBitmap();

                    v17.flg = i;
                    v17.rect2 = region.Rect;
                    v17.rect1 = v17.rect2;

                    GFX::Engine.raster_func218(&v17);
                }
            }
        }

        if ( _globalMapRegions.SelectedRegion )
        {
            CmdStream cmdBuff;
            cmdBuff.reserve(256);

            if ( _globalMapRegions.MapRegions[ _globalMapRegions.SelectedRegion ].Status != TMapRegionInfo::STATUS_NONE )
            {
                if ( !_globalMapRegions.MapRegions[ _globalMapRegions.SelectedRegion ].MapName.empty() )
                {
                    const std::string v12 = GetLevelName(_globalMapRegions.SelectedRegion);

                    FontUA::select_tileset(&cmdBuff, 15);
                    FontUA::set_xpos(&cmdBuff, 0);
                    FontUA::set_ypos(&cmdBuff, -(_fontH + _iconOrderH + 4) );
                    FontUA::set_txtColor(&cmdBuff, _iniColors[63].r, _iniColors[63].g, _iniColors[63].b);

                    FontUA::FormateCenteredSkipableItem(_guiTiles[15], &cmdBuff, v12, _screenSize.x);
                }
            }
            FontUA::set_end(&cmdBuff);

            GFX::Engine.ProcessDrawSeq(cmdBuff);
        }
    }

}

void NC_STACK_ypaworld::DrawMapRegions()
{
    if ( _globalMapRegions.MenuImage && _globalMapRegions.MaskImage && _globalMapRegions.RolloverImage && _globalMapRegions.FinishedImage && _globalMapRegions.EnabledImage )
    {
        GFX::rstr_arg204 a4;
        a4.pbitm = _globalMapRegions.MenuImage->GetBitmap();

        a4.float4 = Common::FRect(-1.0, -1.0, 1.0, 1.0);
        a4.float14 = Common::FRect(-1.0, -1.0, 1.0, 1.0);

        GFX::Engine.raster_func202(&a4);

        for (size_t i = 0; i < _globalMapRegions.MapRegions.size(); i++)
        {
            TMapRegionInfo &region = _globalMapRegions.MapRegions[i];

            if ( !region.Rect.IsEmpty() )
            {
                ResBitmap *v20 = nullptr;

                if ( region.Status == TMapRegionInfo::STATUS_ENABLED )
                {
                    if ( i == _globalMapRegions.SelectedRegion )
                    {
                        v20 = _globalMapRegions.RolloverImage->GetBitmap();
                    }
                    else
                    {
                        v20 = _globalMapRegions.EnabledImage->GetBitmap();
                    }
                }
                else if ( region.Status == TMapRegionInfo::STATUS_COMPLETED )
                {
                    v20 = _globalMapRegions.FinishedImage->GetBitmap();
                }

                if ( v20 )
                {
                    GFX::rstr_218_arg v17;
                    v17.bitm_intern = v20;
                    v17.bitm_intern2 = _globalMapRegions.MaskImage->GetBitmap();

                    v17.flg = i;
                    v17.rect2 = region.Rect;
                    v17.rect1 = v17.rect2;

                    GFX::Engine.raster_func218(&v17);
                }
            }
        }

        if ( _globalMapRegions.SelectedRegion )
        {
            CmdStream cmdBuff;
            cmdBuff.reserve(256);

            if ( _globalMapRegions.MapRegions[ _globalMapRegions.SelectedRegion ].Status != TMapRegionInfo::STATUS_NONE )
            {
                if ( !_globalMapRegions.MapRegions[ _globalMapRegions.SelectedRegion ].MapName.empty() )
                {
                    const std::string v12 = GetLevelName(_globalMapRegions.SelectedRegion);

                    FontUA::select_tileset(&cmdBuff, 15);
                    FontUA::set_xpos(&cmdBuff, 0);
                    FontUA::set_ypos(&cmdBuff, -(_fontH + _iconOrderH + 4) );
                    FontUA::set_txtColor(&cmdBuff, _iniColors[63].r, _iniColors[63].g, _iniColors[63].b);

                    FontUA::FormateCenteredSkipableItem(_guiTiles[15], &cmdBuff, v12, _screenSize.x);
                }
            }
            FontUA::set_end(&cmdBuff);

            GFX::Engine.ProcessDrawSeq(cmdBuff);
        }
        const std::string &v13 = Locale::Text::ToD(_tipOfDayId, " ");
        splashScreen_OutText(this, v13, _screenSize.x / 20, _screenSize.x / 20);
        RenderPlasmaCurrencyBank();
    }
}

int NC_STACK_ypaworld::ypaworld_func158__sub4__sub1__sub3__sub0()
{
    int lft = _screenSize.x * 0.575;
    int rght = _screenSize.x * 0.9734375;
    int top = _screenSize.y * 0.08958333333333329;
    int bottom = _screenSize.y * 0.9083333333333334;

    int v5 = (bottom - top) / _fontH;

    stru_5C91D0 = GuiList();

    GuiList::tInit args;
    args.numEntries = 1;
    args.shownEntries = v5;
    args.minShownEntries = v5;
    args.maxShownEntries = v5;
    args.withIcon = false;
    args.entryHeight = _fontH;
    args.entryWidth = (rght - lft);
    args.enabled = true;
    args.vborder = _fontBorderH;

    int result = stru_5C91D0.Init(this, args);

    if ( !result )
        return 0;

    stru_5C91D0.SetRect(this, lft, top);
    GuiWinOpen( &stru_5C91D0 );

    return 1;
}

bool NC_STACK_ypaworld::InitBriefing(int lvlid)
{
    _briefScreen.Clear();

    _briefScreen.SelectedObjID = -1;

    _particles.Clear();

    SFXEngine::SFXe.StopMusicTrack();

    if ( !ypaworld_func158__sub4__sub1__sub3__sub0() )
        return false;

    GFX::Engine.display_func271(nullptr);

    TLevelInfo backup = _levelInfo;

    _briefScreen.Stage = TBriefengScreen::STAGE_NONE;
    _briefScreen.TimerStatus = TBriefengScreen::TIMER_NORMAL;
    _briefScreen.CurrTime = 0;
    _briefScreen.TextTime = 0;

    _levelInfo.LevelID = lvlid;
    _levelInfo.State = TLevelInfo::STATE_BRIEFING;

    _techUpgrades.clear();

    _levelInfo.Gates.clear();

    Common::Env.SetPrefix("rsrc", "data:");

    TLevelDescription &mproto = _briefScreen.Desc;

    if ( !sub_4DA41C(&mproto, _globalMapRegions.MapRegions[ lvlid ].MapDirectory) )
        goto ON_ERR;

    if ( !_briefScreen.Desc.IsOk() )
        goto ON_ERR;

    BriefingInitPlayAsOwners();

    _briefScreen.BriefingText = mproto.BriefingText.empty()
        ? Locale::Text::MissionText(_levelInfo.LevelID, "<NO INFO AVAILABLE>")
        : mproto.BriefingText;

    if ( mproto.Mbmaps.empty() )
        goto ON_ERR;

    if ( _levelInfo.MovieStr.empty() || _briefScreen.Stage != TBriefengScreen::STAGE_NONE )
    {
        for ( const MapRobo &robo : mproto.Robos)
        {
            if ( !_levelInfo.JodieFoster[ robo.Owner ] )
            {
                int v19;

                switch ( robo.Owner )
                {
                case 2:
                    v19 = 7;
                    break;
                case 3:
                    v19 = 6;
                    break;
                case 4:
                    v19 = 5;
                    break;
                case 5:
                    v19 = 8;
                    break;
                case 6:
                    v19 = 4;
                    break;
                default:
                    v19 = -1;
                    break;
                }

                if ( v19 != -1 && !_movies[v19].empty() )
                {
                    _briefScreen.MovieStr = _movies[v19];

                    _firstContactFaction = robo.Owner;
                    _briefScreen.Stage = TBriefengScreen::STAGE_MOVIE;
                    break;
                }
            }
        }
    }
    else
    {
        _briefScreen.MovieStr = _levelInfo.MovieStr;
        _briefScreen.Stage = TBriefengScreen::STAGE_MOVIE;
    }

    Common::Env.SetPrefix("rsrc", "levels:");

    if ( _globalMapRegions.brief_map[0].PicName[0] )
        _briefScreen.BriefingMapImg = Utils::ProxyLoadImage( {
            {NC_STACK_rsrc::RSRC_ATT_NAME, _globalMapRegions.brief_map[0].PicName},
            {NC_STACK_bitmap::BMD_ATT_CONVCOLOR, (int32_t)1}} );

    Common::Env.SetPrefix("rsrc", "mbpix:");

    _briefScreen.MbmapImg = Utils::ProxyLoadImage( {
        {NC_STACK_rsrc::RSRC_ATT_NAME, mproto.Mbmaps[0].PicName},
        {NC_STACK_bitmap::BMD_ATT_CONVCOLOR, (int32_t)1}} );

    if ( !_briefScreen.MbmapImg )
        goto ON_ERR;

    if ( _lvlTypeMap.IsNull() )
        _lvlTypeMap = World::LoadMapDataFromImage(mproto.TypStr);

    if ( _lvlTypeMap.IsNull() )
    {
        Common::DeleteAndNull( &_briefScreen.MbmapImg );
        goto ON_ERR;
    }

    SetMapSize(_lvlTypeMap.Size());

    //Set transitions
    _briefScreen.ViewingObjectRect = Common::FRect(-0.98750001, 0.34999999, -0.003125, 0.85416669);

    if ( _briefScreen.Stage == TBriefengScreen::STAGE_NONE )
        _briefScreen.Stage = TBriefengScreen::STAGE_LOADED;

    FreeBriefDataSet();
    return true;

ON_ERR:
    GuiWinClose( &stru_5C91D0 );
    stru_5C91D0.Free();

    _levelInfo = backup;

    return false;
}

int NC_STACK_ypaworld::ypaworld_func158__sub4__sub1__sub5__sub0(TLevelDescription *mapproto, const std::string &filename)
{
    *mapproto = TLevelDescription();

    ScriptParser::HandlersList parsers
    {
        new World::Parsers::LevelDataParser(this, mapproto),
        new World::Parsers::LevelLocationParser(&mapproto->Locations),
        new World::Parsers::LevelBriefingTextParser(mapproto),
        new World::Parsers::LevelGatesParser(this),
        new World::Parsers::LevelMbMapParser(mapproto),
        new World::Parsers::LevelMapsParser(this, mapproto),
        new World::Parsers::LevelDebMapParser(mapproto),
        new World::Parsers::LevelSuperItemsParser(this),
    };

    return ScriptParser::ParseFile(filename, parsers, ScriptParser::FLAG_NO_INCLUDE);
}

bool NC_STACK_ypaworld::InitDebrief()
{
    const std::array<std::string, 4> vGfxName
    {
        "wireless/db_genes.sklt",
        "wireless/db_death.sklt",
        "wireless/db_death.sklt",
        "wireless/db_sec.sklt"
    };
    TBkgPicInfo *mapImg = nullptr;

    _briefScreen.Clear();

    _particles.Clear();

    if ( _lvlPrimevalOwnMap.IsNull() || _lvlPrimevalTypeMap.IsNull() )
        goto ON_ERR;

    _briefScreen.ZoomFromGate = _levelInfo.State == TLevelInfo::STATE_COMPLETED;

    GFX::Engine.raster_func210( Common::FRect(-1.0, -1.0, 1.0, 1.0) );

    _briefScreen.Stage = TBriefengScreen::STAGE_NONE;
    _briefScreen.TimerStatus = TBriefengScreen::TIMER_NORMAL;
    _briefScreen.CurrTime = 0;

    _levelInfo.State = TLevelInfo::STATE_DEBRIEFING;

    Common::Env.SetPrefix("rsrc", "data:");

    for (size_t i = 0; i < vGfxName.size(); i++)
        _briefScreen.VectorGfx[i] = Nucleus::CInit<NC_STACK_sklt>({{NC_STACK_rsrc::RSRC_ATT_NAME, vGfxName[i]}});

    _briefScreen.OwnMap = _lvlPrimevalOwnMap;
    _briefScreen.TypMap = _lvlPrimevalTypeMap;

    if ( !ypaworld_func158__sub4__sub1__sub5__sub0(&_briefScreen.Desc, _globalMapRegions.MapRegions[_levelInfo.LevelID].MapDirectory) )
        goto ON_ERR;

    if (_briefScreen.Desc.Dbmaps.empty())
    {
        if (!_briefScreen.Desc.Mbmaps.empty())
            mapImg = &_briefScreen.Desc.Mbmaps[0];
    }
    else
    {
        if (!_briefScreen.Desc.Dbmaps.empty())
            mapImg = &_briefScreen.Desc.Dbmaps[0];
    }

    if ( !mapImg || mapImg->PicName.empty() )
        goto ON_ERR;

    Common::Env.SetPrefix("rsrc", "levels:");

    if ( _globalMapRegions.debrief_map[0].PicName[0] )
        _briefScreen.BriefingMapImg = Utils::ProxyLoadImage( {
            {NC_STACK_rsrc::RSRC_ATT_NAME, _globalMapRegions.debrief_map[0].PicName},
            {NC_STACK_bitmap::BMD_ATT_CONVCOLOR, (int32_t)1}});

    Common::Env.SetPrefix("rsrc", "mbpix:");

    _briefScreen.MbmapImg = Utils::ProxyLoadImage( {
        {NC_STACK_rsrc::RSRC_ATT_NAME, mapImg->PicName},
        {NC_STACK_bitmap::BMD_ATT_CONVCOLOR, (int32_t)1}});
    if ( !_briefScreen.MbmapImg )
        goto ON_ERR;

    SetMapSize(_lvlTypeMap.Size());

    _briefScreen.Stage = TBriefengScreen::STAGE_LOADED;

    return true;

ON_ERR:
    FreeDebrief();
    return false;
}

void yw_calcPlayerScore(NC_STACK_ypaworld *yw)
{
    if ( !yw->_gameWasNetGame )
    {
        int last_time = 0;

        auto reader = yw->_history.GetReader();

        bool run = true;

        World::History::Instance HistDecoders;

        while (run && !reader.Eof())
        {
            World::History::Record *decoder = HistDecoders[ reader.ReadU8() ];
            if (decoder)
            {
                World::History::FillDecoderBStrm(decoder, &reader);

                switch(decoder->type)
                {
                case World::History::TYPE_FRAME:
                {
                    World::History::Frame *frm = static_cast<World::History::Frame *>(decoder);
                    last_time = frm->TimeStamp;
                }
                break;

                case World::History::TYPE_CONQ:
                case World::History::TYPE_VHCLKILL:
                case World::History::TYPE_VHCLCREATE:
                case World::History::TYPE_POWERST:
                case World::History::TYPE_UPGRADE:
                    decoder->AddScore(&yw->_playersStats);
                    break;

                case World::History::TYPE_PLASMA:
                    // Mission-local currency is visualized by the debrief
                    // timeline but never contributes to the legacy score.
                    break;

                default:
                    run = 0;
                    break;
                }
            }
            else
            {
                run = 0;
            }
        }

        for (int i = 0; i < 8; i++)
            yw->_playersStats[i].ElapsedTime += last_time;

    }
}

void NC_STACK_ypaworld::ypaworld_func158__sub4__sub1()
{
    if ( _levelInfo.State != TLevelInfo::STATE_COMPLETED && _levelInfo.State != TLevelInfo::STATE_ABORTED )
    {
        if ( _briefScreen.Stage )
        {
            if ( _levelInfo.State == TLevelInfo::STATE_BRIEFING )
            {
                if ( _GameShell->Input->KbdLastHit == Input::KC_RETURN )
                    _briefScreen.Stage = TBriefengScreen::STAGE_PLAYLEVEL;

                if ( _briefScreen.Stage == TBriefengScreen::STAGE_PLAYLEVEL )
                {
                    _GameShell->envAction.action = EnvAction::ACTION_PLAY;
                    _GameShell->envAction.params[0] = _levelInfo.LevelID;
                    _GameShell->envAction.params[1] = _levelInfo.LevelID;
                    FreeBriefing();
                }
                else if ( _briefScreen.Stage == TBriefengScreen::STAGE_CANCEL )
                {
                    FreeBriefing();
                    _levelInfo.State = TLevelInfo::STATE_MENU;
                }
                else
                {
                    ypaworld_func158__sub4__sub1__sub4(this, _GameShell, _GameShell->Input);
                }
            }
            else if ( _levelInfo.State == TLevelInfo::STATE_DEBRIEFING )
            {
                if ( _briefScreen.Stage == TBriefengScreen::STAGE_CANCEL )
                {
                    yw_calcPlayerScore(this);
                    FreeDebrief();
                }
                else
                {
                    yw_debriefUpdate(this, _GameShell->Input);
                }
            }
        }
        else
        {
            ypaworld_func158__sub4__sub1__sub0(this, _GameShell->Input);

            if ( _GameShell->EnvMode == ENVMODE_TUTORIAL )
                DrawMapRegionsTutorial();
            else
                DrawMapRegions();

            if ( _globalMapRegions.SelectedRegion )
            {
                if ( _GameShell->Input->ClickInf.flag & TClickBoxInf::FLAG_LM_DOWN )
                {
                    if ( _globalMapRegions.MapRegions[ _globalMapRegions.SelectedRegion ].Status == TMapRegionInfo::STATUS_COMPLETED )
                    {
                        _GameShell->envAction.action = EnvAction::ACTION_PLAY;
                        _GameShell->envAction.params[0] = _globalMapRegions.SelectedRegion;
                        _GameShell->envAction.params[1] = _globalMapRegions.SelectedRegion;
                    }
                    else
                    {
                        if ( !InitBriefing(_globalMapRegions.SelectedRegion) )// LOAD LEVEL INFO
                        {
                            _GameShell->envAction.action = EnvAction::ACTION_PLAY;
                            _GameShell->envAction.params[0] = _globalMapRegions.SelectedRegion;
                            _GameShell->envAction.params[1] = _globalMapRegions.SelectedRegion;
                        }
                    }
                }
                else if ( _GameShell->Input->ClickInf.flag & TClickBoxInf::FLAG_RM_DOWN )
                {
                    _GameShell->envAction.action = EnvAction::ACTION_PLAY;
                    _GameShell->envAction.params[0] = _globalMapRegions.SelectedRegion;
                    _GameShell->envAction.params[1] = _globalMapRegions.SelectedRegion;
                }
            }
        }
    }
    else
    {
        if ( _levelInfo.State == TLevelInfo::STATE_COMPLETED )
        {
            if ( _levelInfo.MovieWinStr[0] )
                sub_4491A0(_levelInfo.MovieWinStr);
        }

        if ( _levelInfo.State == TLevelInfo::STATE_ABORTED )
        {
            if ( _levelInfo.MovieLoseStr[0] )
            {
                if ( _playerHSDestroyed )
                    sub_4491A0(_levelInfo.MovieLoseStr);
            }
        }

        _briefScreen.Stage = TBriefengScreen::STAGE_NONE;
        _levelInfo.State = TLevelInfo::STATE_MENU;

        if ( _prepareDebrief )
            InitDebrief();
    }
}

int NC_STACK_ypaworld::sub_4DA41C(TLevelDescription *mapp, const std::string &fname)
{
    *mapp = TLevelDescription();
    ScriptParser::HandlersList parsers
    {
        new World::Parsers::LevelDataParser(this, mapp),
        new World::Parsers::LevelLocationParser(&mapp->Locations),
        new World::Parsers::LevelBriefingTextParser(mapp),
        new World::Parsers::MapRobosParser(mapp),
        new World::Parsers::LevelGemParser(this),
        new World::Parsers::LevelSquadParser(mapp),
        new World::Parsers::LevelGatesParser(this),
        new World::Parsers::LevelMbMapParser(mapp),
        new World::Parsers::VhclProtoParser(this),
        new World::Parsers::WeaponProtoParser(this),
        new World::Parsers::BuildProtoParser(this),
        new World::Parsers::LevelEnableParser(this),
        new World::Parsers::LevelMapsParser(this, mapp),
        new World::Parsers::LevelDebMapParser(mapp),
        new World::Parsers::LevelSuperItemsParser(this),
    };

    const bool parsed = ScriptParser::ParseFile(fname, parsers, ScriptParser::FLAG_NO_SCOPE_SKIP);
    if ( parsed ) {
        ResolveStatusProfileLinks();
        _locations=mapp->Locations;
    }
    return parsed;
}

void sub_4C4284(NC_STACK_ypaworld *yw, GuiList *lstvw, CmdStream *out, const std::string &txt)
{
    FontUA::store_u8(out, 123);
    FontUA::select_tileset(out, 9);

    FontUA::store_u8(out, 98);

    FontUA::set_txtColor(out, yw->_iniColors[62].r, yw->_iniColors[62].g, yw->_iniColors[62].b);

    FontUA::FormateClippedText(yw->_guiTiles[9], out, txt, lstvw->entryWidth - 4 * yw->_fontBorderW, 99);

    FontUA::store_u8(out, 100);

    FontUA::select_tileset(out, 0);

    FontUA::store_u8(out, 125);
    FontUA::next_line(out);
}

void sub_4C41DC(NC_STACK_ypaworld *yw, GuiList *lstvw, CmdStream *out, const std::string &txt)
{
    FontUA::store_u8(out, 123);

    FontUA::set_txtColor(out, yw->_iniColors[61].r, yw->_iniColors[61].g, yw->_iniColors[61].b);

    FontUA::FormateClippedText(yw->_guiTiles[0], out, txt, lstvw->entryWidth - 2 * yw->_fontBorderW, 32);

    FontUA::store_u8(out, 125);
    FontUA::next_line(out);
}

void ypaworld_func158__video_list_draw(NC_STACK_ypaworld *yw, UserData *usr)
{
    usr->video_listvw.itemBlock.clear();

    usr->video_listvw.SetRect(yw, -2, -2);

    usr->video_listvw.ItemsPreLayout(yw, &usr->video_listvw.itemBlock, 0, "uvw");

    int index = 0;
    for (const GFX::GfxMode &nod : GFX::GFXEngine::Instance.GetAvailableModes())
    {
        if ( index >= usr->video_listvw.firstShownEntries && index < usr->video_listvw.firstShownEntries + usr->video_listvw.shownEntries)
        {
            if ( usr->video_listvw.selectedEntry == index )
                sub_4C4284(yw, &usr->video_listvw, &usr->video_listvw.itemBlock, nod.name);
            else
                sub_4C41DC(yw, &usr->video_listvw, &usr->video_listvw.itemBlock, nod.name);
        }
        index++;
    }

    if ( index >= 4 )
        index = 4;

    usr->video_listvw.shownEntries = index;
    usr->video_listvw.ItemsPostLayout(yw, &usr->video_listvw.itemBlock, 0, "xyz");
    FontUA::set_end(&usr->video_listvw.itemBlock);

    GFX::Engine.ProcessDrawSeq(usr->video_listvw.cmdCommands, &usr->video_listvw.cmdInclude);
}

void ypaworld_func158__d3d_list_draw(NC_STACK_ypaworld *yw, UserData *usr)
{
    usr->d3d_listvw.itemBlock.clear();

    usr->d3d_listvw.SetRect(yw, -2, -2);

    usr->d3d_listvw.ItemsPreLayout(yw, &usr->d3d_listvw.itemBlock, 0, "uvw");

    const std::vector<GFX::TGFXDeviceInfo> &devices = GFX::Engine.GetDevices();

    usr->d3d_listvw.numEntries = devices.size();
    usr->d3d_listvw.shownEntries = MMIN(4, devices.size());
    int j = MMIN(usr->d3d_listvw.firstShownEntries + usr->d3d_listvw.shownEntries, usr->d3d_listvw.numEntries);

    for (int i = usr->d3d_listvw.firstShownEntries; i < j; i++)
    {
        const GFX::TGFXDeviceInfo &dev = devices.at(i);

        std::string name;

        if ( !StriCmp(dev.name, "software") )
            name = Locale::Text::Advanced(Locale::ADV_SOFTWARE);
        else
            name = dev.name;

        if ( usr->d3d_listvw.selectedEntry == i )
            sub_4C4284(yw, &usr->d3d_listvw, &usr->d3d_listvw.itemBlock, name);
        else
            sub_4C41DC(yw, &usr->d3d_listvw, &usr->d3d_listvw.itemBlock, name);
    }

    usr->d3d_listvw.ItemsPostLayout(yw, &usr->d3d_listvw.itemBlock, 0, "xyz");

    FontUA::set_end(&usr->d3d_listvw.itemBlock);

    GFX::Engine.ProcessDrawSeq(usr->d3d_listvw.cmdCommands, &usr->d3d_listvw.cmdInclude);
}

void sub_4DDF78(NC_STACK_ypaworld *yw, GuiList *lstvw, CmdStream *pos, int a3)
{
    for ( int i = 0; i < a3; i++ )
        sub_4C41DC(yw, lstvw, pos, " ");
}

void ypaworld_func158__network_list_draw(NC_STACK_ypaworld *yw, UserData *usr)
{
    const std::array<std::string, 2> connNames
    { "Host the game"
    , "Connect to game"};

    bool slct = false;

    usr->network_listvw.itemBlock.clear();

    usr->network_listvw.SetRect(yw, -2, -2);

    usr->network_listvw.ItemsPreLayout(yw, &usr->network_listvw.itemBlock, 0, "uvw");

    int cnt = -1;

    std::string str1;
    std::string str2;
    std::string str3;
    std::string str4;

    std::string connTp;

    int i = 0;

    for(;; i++)
    {
        bool brk = true;
        str1 = "";
        str2 = "";
        str3 = "";
        str4 = "";

        switch(usr->netSelMode)
        {
        case 0: //provider
        {
            if (i < 2)
            {
                str1 = connNames[i];
                brk = false;

                if (usr->netSel == -1 && i == 0)
                {
                    usr->netName = str1;
                    usr->network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXTBOX, usr->netName);
                    usr->netSel = 0;
                }
            }
            else
                str1 = "----";
        }
        break;

        case 1: //sessions
        {
            windp_getNameMsg msg;
            msg.id = i;
            if ( yw->_netDriver->GetSessionName(&msg) )
            {
                size_t j;
                for (j = 0; (uint8_t)msg.name[j] >= ' ' && msg.name[j] != '|'; j++ )
                    str1 += msg.name[j];

                int lvlid = std::stoi(str1);

                str1 = yw->GetLevelName(lvlid);

                if (msg.name[j] == 0)
                    str4 = "";
                else
                {
                    for (j = j + 1; (uint8_t)msg.name[j] >= ' '; j++ )
                        str4 += msg.name[j];
                }

                brk = false;

                if (usr->netSel == -1 && i == 0)
                {
                    str1 = msg.name;

                    for (j = 0; j < str1.length(); j++)
                    {
                        if (str1[j] == '|')
                        {
                            str1[j] = 0;
                            break;
                        }
                    }

                    lvlid = std::stoi(str1);

                    usr->netName = yw->_globalMapRegions.MapRegions[ lvlid ].MapName;

                    usr->network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXTBOX, usr->netName);

                    usr->netSel = 0;
                }
            }
            else
                str1 = "----";
        }
        break;

        case UserData::NETSCREEN_CHOOSE_MAP: //level
            if ( i < (int)usr->mapDescriptions.size() )
            {
                TMapRegionInfo &lvl = yw->_globalMapRegions.MapRegions[ usr->mapDescriptions[i].id ];

                if ( lvl.RoboCount < yw->_netDriver->GetPlayerCount() )
                    continue;

                str1 = usr->mapDescriptions[i].pstring;

                brk = false;

                str2 = fmt::sprintf("%d X %d", lvl.MapSize.x, lvl.MapSize.y);

                cnt++;

                if ( usr->netSel == cnt )
                {
                    slct = true;

                    if ( lvl.IsFraction(World::OWNER_RESIST) )
                        str3 = "1";

                    if ( lvl.IsFraction(World::OWNER_GHOR) )
                        str3 += "2";

                    if ( lvl.IsFraction(World::OWNER_MYKO) )
                        str3 += "3";

                    if ( lvl.IsFraction(World::OWNER_TAER) )
                        str3 += "4";

                    if ( lvl.SlowConnection )
                        connTp = "Y";
                    else
                        connTp = "j";
                }
                else
                {
                    slct = false;

                    if ( lvl.IsFraction(World::OWNER_RESIST) )
                        str3 = "5";

                    if ( lvl.IsFraction(World::OWNER_GHOR) )
                        str3 += "6";

                    if ( lvl.IsFraction(World::OWNER_MYKO) )
                        str3 += "7";

                    if ( lvl.IsFraction(World::OWNER_TAER) )
                        str3 += "8";

                    if ( lvl.SlowConnection )
                        connTp = "X";
                    else
                        connTp = "k";
                }

                if ( usr->netSel == -1 && cnt == 0)
                {
                    usr->netName = usr->mapDescriptions[ i ].pstring;

                    usr->network_button->SetText(UIWidgets::NETWORK_MENU_WIDGET_IDS::TXTBOX, usr->netName);

                    usr->netLevelName = usr->mapDescriptions[ i ].pstring;
                    usr->netLevelID = usr->mapDescriptions[ i ].id;
                    usr->netSel = 0;
                }
            }
            break;

        case 2:
        case 4:
            if ( i < (int)usr->msgBuffers.size() )
            {
                str1 = usr->msgBuffers[ i ];
                brk = false;
            }
            break;

        default:
            break;
        }

        if (brk)
            break;

        if (usr->netSelMode == UserData::NETSCREEN_CHOOSE_MAP)
        {
            int tmp = i;
            i = cnt;
            cnt = tmp;
        }

        if (usr->network_listvw.firstShownEntries <= i && (usr->network_listvw.firstShownEntries + usr->network_listvw.shownEntries) > i)
        {
            FontUA::ColumnItem items[6];

            uint8_t fontID;
            uint8_t spaceChar;
            uint8_t prefixChar;
            uint8_t postfixChar;

            if ( usr->netSel != i || usr->netSelMode == UserData::NETSCREEN_INSESSION || usr->netSelMode == UserData::NETSCREEN_ENTER_NAME )
            {
                fontID = 0;
                spaceChar = 102;
                prefixChar = 102;
                postfixChar = 102;
            }
            else
            {
                fontID = 9;
                prefixChar = 98;
                spaceChar = 99;
                postfixChar = 100;
            }

            int wdth = usr->network_listvw.entryWidth - 2 * yw->_fontBorderW;
            int itemsCount = 0;

            switch(usr->netSelMode)
            {
            case UserData::NETSCREEN_MODE_SELECT:
                items[0].fontID = fontID;
                items[0].spaceChar = spaceChar;
                items[0].prefixChar = prefixChar;
                items[0].postfixChar = postfixChar;
                items[0].txt = str1;
                items[0].flags = 0x27;
                items[0].width = wdth;
                itemsCount = 1;
                break;

            case UserData::NETSCREEN_SESSION_SELECT:
                items[0].fontID = fontID;
                items[0].spaceChar = spaceChar;
                items[0].prefixChar = prefixChar;
                items[0].postfixChar = postfixChar;
                items[0].txt = str4;
                items[0].width = wdth * 0.5;
                items[0].flags = 0x25;

                items[1].fontID = fontID;
                items[1].spaceChar = spaceChar;
                items[1].prefixChar = prefixChar;
                items[1].postfixChar = postfixChar;
                items[1].txt = " ";
                items[1].width = 10;
                items[1].flags = 0x24;

                items[2].fontID = fontID;
                items[2].spaceChar = spaceChar;
                items[2].prefixChar = prefixChar;
                items[2].postfixChar = postfixChar;
                items[2].txt = str1;
                items[2].flags = 0x26;
                items[2].width = wdth - (items[0].width + items[1].width);

                itemsCount = 3;
                break;

            case UserData::NETSCREEN_CHOOSE_MAP:
            {
                TileMap *tiles = GFX::Engine.GetTileset(8);

                items[0].txt = connTp;
                items[0].width = tiles->map[80].w;
                items[0].fontID = 8;
                items[0].spaceChar = (slct == false) + 106;
                items[0].prefixChar = prefixChar;
                items[0].postfixChar = postfixChar;
                items[0].flags = 4;

                items[1].txt = str1;
                items[1].fontID = fontID;
                items[1].spaceChar = spaceChar;
                items[1].prefixChar = prefixChar;
                items[1].postfixChar = postfixChar;
                items[1].width = floor(0.6 * wdth);
                items[1].flags = 0x25;

                items[2].fontID = fontID;
                items[2].spaceChar = spaceChar;
                items[2].prefixChar = prefixChar;
                items[2].txt = str2;
                items[2].postfixChar = postfixChar;
                items[2].width = floor(0.15 * wdth);
                items[2].flags = 0x24;

                items[3].txt = str3;
                items[3].width = 4 * tiles->map[80].w + 6;
                items[3].fontID = 9;

                if ( slct )
                    items[3].spaceChar = spaceChar;
                else
                    items[3].spaceChar = 57;

                items[3].postfixChar = postfixChar;
                items[3].flags = 4;
                items[3].prefixChar = prefixChar;

                items[4].fontID = fontID;
                items[4].txt = " ";
                items[4].spaceChar = spaceChar;
                items[4].prefixChar = prefixChar;
                items[4].postfixChar = postfixChar;
                items[4].width = (wdth - items[0].width - items[1].width - items[2].width - items[3].width);
                items[4].flags = 6;

                itemsCount = 5;
            }
            break;

            case UserData::NETSCREEN_ENTER_NAME:
            case UserData::NETSCREEN_INSESSION:
                items[0].width = usr->network_listvw.entryWidth - 2 * usr->p_YW->_fontBorderW;
                items[0].fontID = fontID;
                items[0].spaceChar = spaceChar;
                items[0].prefixChar = prefixChar;
                items[0].postfixChar = postfixChar;
                items[0].txt = str1;
                items[0].flags = 0x27;
                itemsCount = 1;
                break;

            default:
                break;
            }

            FontUA::select_tileset(&usr->network_listvw.itemBlock, 0);
            FontUA::store_u8(&usr->network_listvw.itemBlock, 123);

            if ( usr->netSel != i || usr->netSelMode == UserData::NETSCREEN_INSESSION || usr->netSelMode == UserData::NETSCREEN_ENTER_NAME )
                FontUA::set_txtColor(&usr->network_listvw.itemBlock, yw->_iniColors[61].r, yw->_iniColors[61].g, yw->_iniColors[61].b );
            else
                FontUA::set_txtColor(&usr->network_listvw.itemBlock, yw->_iniColors[62].r, yw->_iniColors[62].g, yw->_iniColors[62].b );

            FontUA::FormateColumnItem(yw, &usr->network_listvw.itemBlock, itemsCount, items);

            FontUA::select_tileset(&usr->network_listvw.itemBlock, 0);
            FontUA::store_u8(&usr->network_listvw.itemBlock, 125);
            FontUA::next_line(&usr->network_listvw.itemBlock);
        }

        if (usr->netSelMode == UserData::NETSCREEN_CHOOSE_MAP)
        {
            int tmp = i;
            i = cnt;
            cnt = tmp;
        }
    }

    if ( usr->netSelMode == UserData::NETSCREEN_CHOOSE_MAP)
        i = cnt + 1;

    if (usr->network_listvw.maxShownEntries < i)
        usr->network_listvw.shownEntries = usr->network_listvw.maxShownEntries;
    else
        usr->network_listvw.shownEntries = i;

    if ( usr->network_listvw.maxShownEntries > usr->network_listvw.shownEntries )
        sub_4DDF78(yw, &usr->network_listvw, &usr->network_listvw.itemBlock, usr->network_listvw.maxShownEntries - usr->network_listvw.shownEntries);

    usr->network_listvw.numEntries = i;

    usr->network_listvw.ItemsPostLayout(yw, &usr->network_listvw.itemBlock, 0, "xyz");
    FontUA::set_end(&usr->network_listvw.itemBlock);

    GFX::Engine.ProcessDrawSeq(usr->network_listvw.cmdCommands, &usr->network_listvw.cmdInclude);
}

void ypaworld_func158__locale_list_draw(NC_STACK_ypaworld *yw, UserData *usr)
{
    usr->local_listvw.itemBlock.clear();

    usr->local_listvw.SetRect(yw, -2, -2);

    usr->local_listvw.ItemsPreLayout(yw, &usr->local_listvw.itemBlock, 0, "uvw");

    int v5 = 0;
    for( const auto &x : usr->lang_dlls )
    {
        if ( v5 >= usr->local_listvw.firstShownEntries && v5 < usr->local_listvw.shownEntries + usr->local_listvw.firstShownEntries)
        {
            if ( v5 == usr->local_listvw.selectedEntry )
                sub_4C4284(yw, &usr->local_listvw, &usr->local_listvw.itemBlock, x);
            else
                sub_4C41DC(yw, &usr->local_listvw, &usr->local_listvw.itemBlock, x);
        }

        v5++;
    }

    if ( v5 > 10 )
        usr->local_listvw.shownEntries = 10;
    else
        usr->local_listvw.shownEntries = v5;

    usr->local_listvw.numEntries = usr->local_listvw.shownEntries;

    if ( usr->local_listvw.shownEntries < 10 )
        sub_4DDF78(yw, &usr->local_listvw, &usr->local_listvw.itemBlock, 10 - usr->local_listvw.shownEntries);

    usr->local_listvw.ItemsPostLayout(yw, &usr->local_listvw.itemBlock, 0, "xyz");

    FontUA::set_end(&usr->local_listvw.itemBlock);

    GFX::Engine.ProcessDrawSeq(usr->local_listvw.cmdCommands, &usr->local_listvw.cmdInclude);
}

void ypaworld_func158__saveload_list_draw(NC_STACK_ypaworld *yw, UserData *usr)
{
    usr->disk_listvw.itemBlock.clear();

    usr->disk_listvw.SetRect(yw, -2, -2);

    usr->disk_listvw.ItemsPreLayout(yw, &usr->disk_listvw.itemBlock, 0, "uvw");

    int v54 = 0;

    for ( ProfileList::iterator it = usr->profiles.begin(); it != usr->profiles.end(); it++ )
    {
        if ( v54 >= usr->disk_listvw.firstShownEntries && v54 < usr->disk_listvw.shownEntries + usr->disk_listvw.firstShownEntries )
        {
            FontUA::ColumnItem v31[2];

            int v8, v9, v45, v44;

            if ( v54 + 1 == usr->diskListActiveElement )
            {
                v8 = 9;
                v9 = 99;
                v45 = 98;
                v44 = 100;
            }
            else
            {
                v8 = 0;
                v9 = 102;
                v45 = 102;
                v44 = 102;
            }

            int v37 = usr->disk_listvw.entryWidth - 2 * usr->p_YW->_fontBorderW;

            v31[0].fontID = v8;
            v31[0].spaceChar = v9;
            v31[0].flags = 37;
            v31[0].width = (v37 * 0.75);
            v31[0].prefixChar = v45;
            v31[0].postfixChar = 0;
            v31[0].txt = it->name;

            v31[1].fontID = v8;
            v31[1].spaceChar = v9;
            v31[1].txt = fmt::sprintf("%02d:%02d:%02d", (it->totalElapsedTime / 1000) / 3600, (it->totalElapsedTime / 1000) % 3600 / 60, (it->totalElapsedTime / 1000) % 3600 % 60 );
            v31[1].width = v37 - (v37 * 0.75);
            v31[1].prefixChar = 0;
            v31[1].flags = 38;
            v31[1].postfixChar = v44;

            FontUA::select_tileset(&usr->disk_listvw.itemBlock, 0);

            FontUA::store_u8(&usr->disk_listvw.itemBlock, 123);

            if ( !StriCmp(it->name, usr->UserName) )
            {
                FontUA::set_txtColor(&usr->disk_listvw.itemBlock, yw->_iniColors[2].r, yw->_iniColors[2].g, yw->_iniColors[2].b);
            }
            else
            {
                if ( v54 + 1 == usr->diskListActiveElement )
                {
                    FontUA::set_txtColor(&usr->disk_listvw.itemBlock, yw->_iniColors[62].r, yw->_iniColors[62].g, yw->_iniColors[62].b);
                }
                else
                {
                    FontUA::set_txtColor(&usr->disk_listvw.itemBlock, yw->_iniColors[61].r, yw->_iniColors[61].g, yw->_iniColors[61].b);
                }
            }

            FormateColumnItem(yw, &usr->disk_listvw.itemBlock, 2, v31);

            FontUA::select_tileset(&usr->disk_listvw.itemBlock, 0);

            FontUA::store_u8(&usr->disk_listvw.itemBlock, 125);

            FontUA::next_line(&usr->disk_listvw.itemBlock);
        }

        v54++;
    }

    if ( v54 <= 10 )
    {
        usr->disk_listvw.shownEntries = v54;

        for (int i = 0; i < 10 - v54; i++)
        {
            sub_4C41DC(yw, &usr->disk_listvw, &usr->disk_listvw.itemBlock, " ");
        }
    }

    usr->disk_listvw.numEntries = v54;
    usr->disk_listvw.ItemsPostLayout(yw, &usr->disk_listvw.itemBlock, 0, "xyz");

    FontUA::set_end(&usr->disk_listvw.itemBlock);

    GFX::Engine.ProcessDrawSeq(usr->disk_listvw.cmdCommands, &usr->disk_listvw.cmdInclude);
}

void sb_0x4dee74__sub0(UserData *usr, int x1, int y1, int w, int h)
{
    CmdStream buf;
    buf.reserve(300);

    FontUA::select_tileset(&buf, 0);

    FontUA::set_center_xpos(&buf, x1 - usr->p_YW->_screenSize.x / 2);
    FontUA::set_center_ypos(&buf, y1 - usr->p_YW->_screenSize.y / 2);

    int v9 = 1;

    int v6 = h;

    TileMap *v7 = GFX::Engine.GetTileset(0);

    while ( v6 > v7->h )
    {
        if ( v9 )
            FontUA::store_u8(&buf, 117);
        else
            FontUA::store_u8(&buf, 123);

        FontUA::op17(&buf, w);

        if ( v9 )
            FontUA::store_u8(&buf, 118);
        else
            FontUA::store_u8(&buf, 123);

        if ( v9 )
            FontUA::store_u8(&buf, 119);
        else
            FontUA::store_u8(&buf, 125);

        FontUA::next_line(&buf);

        v9 = 0;

        v6 -= v7->h;
    }

    FontUA::set_yoff(&buf, v7->h - 1);

    FontUA::store_u8(&buf, 120);

    FontUA::op17(&buf, w);

    FontUA::store_u8(&buf, 121);
    FontUA::store_u8(&buf, 122);

    FontUA::set_end(&buf);

    GFX::Engine.ProcessDrawSeq(buf);
}

void ypaworld_func158__confirm_draw(UserData *usr)
{
    NC_STACK_ypaworld *yw = usr->p_YW;

    if ( usr->confirmMode )
    {
        int v4 = yw->_screenSize.y * 0.21875;
        int v6 = yw->_screenSize.x * 0.53125;
        int v7 = yw->_screenSize.y * 0.3854166666666667;
        int v8 = yw->_screenSize.x * 0.234375;

        sb_0x4dee74__sub0(usr, v8, v7, v6, v4);

        usr->confirm_button->Draw();
    }
}

void ypaworld_func158__sub3(NC_STACK_ypaworld *yw, UserData *usr)
{
    switch ( usr->EnvMode )
    {
    case ENVMODE_TITLE:
        usr->titel_button->Draw();
        break;

    case ENVMODE_INPUT:
        usr->button_input_button->Draw();
        yw_draw_input_list(yw, usr);
        break;

    case ENVMODE_SETTINGS:
        if ( usr->atmospherePageActive && usr->atmosphere_button )
        {
            usr->atmosphere_button->Draw();
        }
        else
        {
            usr->video_button->Draw();

            if ( usr->video_listvw.IsOpen() )
                ypaworld_func158__video_list_draw(yw, usr);

            if ( usr->d3d_listvw.IsOpen() )
                ypaworld_func158__d3d_list_draw(yw, usr);
        }
        break;

    case ENVMODE_TUTORIAL:
    case ENVMODE_SINGLEPLAY:
        usr->sub_bar_button->Draw();
        break;

    case ENVMODE_NETPLAY:
        usr->network_button->Draw();

        if ( usr->netSelMode != UserData::NETSCREEN_ENTER_NAME && usr->netSelMode != UserData::NETSCREEN_ENTER_IP)
            ypaworld_func158__network_list_draw(yw, usr);
        break;

    case ENVMODE_SELLOCALE:
        usr->locale_button->Draw();
        ypaworld_func158__locale_list_draw(yw, usr);
        break;

    case ENVMODE_ABOUT:
        usr->about_button->Draw();
        break;

    case ENVMODE_DATABASE:
    case ENVMODE_WORKSHOP:
        if ( usr->database_button )
        {
            usr->database_button->Draw();
            usr->RenderDatabaseEntryMedia();
        }
        break;

    case ENVMODE_SELPLAYER:
        usr->disk_button->Draw();
        ypaworld_func158__saveload_list_draw(yw, usr);
        break;

    default:
        break;
    }
    ypaworld_func158__confirm_draw(usr);
}

void yw_freeTileSets(NC_STACK_ypaworld *yw)
{
    for ( auto &x : yw->_guiTiles )
    {
        delete x;
        x = nullptr;
    }
}

void NC_STACK_ypaworld::FreeGameDataCursors()
{
    GFX::displ_arg263 v5;
    v5.bitm = nullptr;
    v5.pointer_id = 0;

    GFX::Engine.SetCursor(v5.pointer_id, 0);

    for (NC_STACK_bitmap* &point : _mousePointers)
    {
        if ( point )
        {
            point->Delete();
            point = nullptr;
        }
    }
}

void sb_0x44ac24(NC_STACK_ypaworld *yw)
{
    yw->_vhclModels.clear();
    yw->_attachedFXGeometryCache.clear();

    yw->FreeLegos();

    yw->FreeFillers();

    yw->ClearOverrideModels();

    for (TSubSectorDesc &ssec : yw->_subSectorArray)
        ssec = TSubSectorDesc();

    for (TSectorDesc &styp : yw->_secTypeArray)
        styp = TSectorDesc();

    if ( yw->_beeBox )
    {
        yw->_beeBox->Delete();
        yw->_beeBox = nullptr;
    }

    if ( yw->_colsubSkeleton )
    {
        yw->_colsubSkeleton->Delete();
        yw->_colsubSkeleton = nullptr;
    }

    if ( yw->_colcompSkeleton )
    {
        yw->_colcompSkeleton->Delete();
        yw->_colcompSkeleton = nullptr;
    }

    if ( yw->_tracyBitmap )
    {
        yw->_tracyBitmap->Delete();
        yw->_tracyBitmap = nullptr;
    }

    if ( yw->_shadermpBitmap )
    {
        yw->_shadermpBitmap->Delete();
        yw->_shadermpBitmap = nullptr;
    }

    yw_freeTileSets(yw);
    yw->UpdateGuiSettings();

    if ( yw->_setData )
    {
        yw->ClearSharedExternalBases();
        yw->_setData->Delete();
        yw->_setData = nullptr;
        yw->_setId = 0;
    }
}

void UserData::clear()
{

    returnToTitle = false;

    for (NC_STACK_sample * &smpl : samples1)
        smpl = nullptr;

    sub_bar_button = nullptr;

    titel_button = nullptr;
    button_input_button = nullptr;

    inpListActiveElement = 0;
    confFirstKey = false;
    joystickEnabled = false;
    confJoystickEnabled = false;
    altJoystickEnabled = false;
    confAltJoystickEnabled = false;
    confFFEnabled = false;
    keyCatchMode = false;
    pendingInputTarget = -1;
    pendingInputKeyCode = 0;
    pendingInputPositiveSlot = true;

    inputChangedParts = 0;
    video_button = nullptr;
    game_default_res = 0;
    _gfxModeIndex = 0;
    win3d_guid.clear();
    win3d_name.clear();

    conf3DGuid.clear();
    conf3DName.clear();

    fxnumber = 0;
    confFxNumber = 0;
    GFXFlags = 0;
    confGFXFlags = 0;

    soundFlags = 0;

    confSoundFlags = 0;
    soundVolume = 0;
    confSoundVolume = 0;
    musicVolume = 0;
    confMusicVolume = 0;
    ambientSoundVolume = 0;
    confAmbientSoundVolume = 0;
    enemyIndicator = false;
    confEnemyIndicator = false;
    _settingsChangeOptions = 0;
    disk_button = nullptr;
    diskListActiveElement = 0;
    userNameDir.clear();
    diskScreenMode = 0;

    savedDataFlags = 0;

    diskEnterFromMapSelect = false;
    locale_button = nullptr;
    default_lang_dll = nullptr;
    prev_lang = nullptr;

    about_button = nullptr;
    aboutDlgLastKeyTime = 0;
    aboutDlgKeyCount = 0;
    ReleaseDatabasePreview();
    db_entry_tab = -1;
    db_entry_id = -1;

    network_button = nullptr;

    netListY = 0;

    netSelMode = NETSCREEN_MODE_SELECT;
    netSel = 0;
    nInputMode = 0;
    netName.clear();

    netNameCurPos = 0;
    netLevelID = 0;
    netLevelName.clear();

    netPlayerName.clear();

    netCRC = 0;
    takTime = 0;
    netPlayerOwner = 0;
    FreeFraction = 0;
    SelectedFraction = 0;
    netGameCanStart = false;
    isHost = false;
    modemAskSession = 0;

    msgcount = 0;
    isWelcmd = false;
    rdyStart = false;
    remoteMode = false;
    disconnected = false;
    blocked = false;
    problemTimer = 0;

    msgBuffers.clear();
    lastSender.clear();

    mapDescriptions.clear();

    noSent = false;
    sentAQ = false;
    netProblemOwner = 0;
    netProblemName.clear();
    netProblem = 0;
    netAllOk = 0;
    update_time_norm = 0;
    flush_time_norm = 0;
    kickTime = 0;
    latencyCheck = 0;
    netProblemCountDown = 0;
    netAllOkCountDown = 0;
    deadCheckTime = 0;
    sendScoreCountDown = 0;

    netPlayers.fill(TNetPlayerData());

    lobbyPlayers.fill(TNetPlayerLobbyData());

    confirm_button = nullptr;
    confirmMode = 0;

    for(std::string &str : InputConfigTitle)
        str.clear();

    for(TInputConf &cfg : InputConfig)
        cfg = TInputConf();

    sgmSaveExist = 0;
    shelltrack = 0;
    missiontrack = 0;
    loadingtrack = 0;
    debriefingtrack = 0;

    lastInputEvent = 0;

    netsend_count = 0;
    netrecv_count = 0;
    netrecv_time = 0;
    netsend_speed = 0;
    netrecv_speed = 0;
    netrecv_bpsMin = 0;
    netrecv_bpsMax = 0;
    netrecv_bpsAvr = 0;
    netsend_bpsMin = 0;
    netsend_bpsMax = 0;
    netsend_bpsAvr = 0;
    net_gcnt = 0;
    net_packet_size = 0;
    net_packet_min = 0;
    net_packet_max = 0;
    net_packet_cnt = 0;
    net_packet_avr = 0;
}

void NC_STACK_ypaworld::ClearOverrideModels()
{
    _attachedFXGeometryCache.clear();
    while(!_overrideModels.empty())
    {
        _overrideModels.front()->Delete();
        _overrideModels.pop_front();
    }
}

void NC_STACK_ypaworld::LoadOverrideModels()
{
    FSMgr::FileHandle fil = uaOpenFile("rsrc:scripts/override.lst", "r");
    if ( !fil.OK() )
        return;

    std::string line;
    while ( fil.ReadLine(&line) && !line.empty() )
    {
        size_t pos = line.find_first_of(";#\n\r");
        if ( pos != std::string::npos )
            line.erase(pos);

        if (line.empty())
            continue;

        std::vector<std::string> tokens = Stok::Split(line, " \t");

        if (tokens.size() < 3)
            continue;

        std::string basName = fmt::sprintf("rsrc:objects/%s", tokens[2]);

        IFFile::BeginExternalBaseResourceScope(uaSetDirectoryResolvedReadPath(basName));
        NC_STACK_base *model = Utils::ProxyLoadBase(basName);
        IFFile::EndExternalBaseResourceScope();

        if ( !model )
            continue;

        model->SetVizLimit(_normalVizLimit);
        model->SetFadeLength(_normalFadeLength);
        model->MakeVBO();

        uint32_t id = std::stoi(tokens[1]);
        bool assigned = false;

        if (!StriCmp(tokens[0], "vhcl"))
        {
            if (id < _vhclModels.size())
            {
                _vhclModels[id] = model;
                assigned = true;
            }
            else if (id == _vhclModels.size())
            {
                _vhclModels.push_back(model);
                assigned = true;
            }
        }
        else if (!StriCmp(tokens[0], "lego"))
        {
            if (id < _legoArray.size())
            {
                _legoArray[id].Base = model;
                _legoArray[id].OverrideName = tokens[2];
                model->SetStatic(true);
                assigned = true;
            }
        }
        else if (!StriCmp(tokens[0], "slurp"))
        {
            if (id < 6 * 6 * 2)
            {
                int32_t i = id / (6 * 6);
                id = id % (6 * 6);

                if (i == 0)
                    _fillersHorizontal(id / 6 , id % 6) = model;
                else if (i == 1)
                    _fillersVertical(id / 6 , id % 6) = model;
                assigned = true;
            }
        }
        if (assigned)
            _overrideModels.push_back(model);
        else
            model->Delete();
    }
}
