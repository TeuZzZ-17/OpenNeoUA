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
#include "nucleus/loaders.h"
#include "nucleus/obj3d.h"
#include "game/ypaflyer.h"
#include "common/utils.h"
#include "nucleus/IFFile.h"
#include "world/gunrotation.h"
#include "game/yw_shell_menus.h"
#include "world/net_factions.h"
#include "game/yw_impl.h"
#include "game/model_preview.h"

void LayoutSaveLoadActionButtons(UserData *usr, bool deleteVisible)
{
    if ( !usr || !usr->p_YW || !usr->disk_button )
        return;

    const int menuWidth = (int)(usr->p_YW->_screenSize.x * 0.7);
    const int buttonWidth = (menuWidth - 4 * buttonsSpace) / 5;
    const int buttonStep = buttonWidth + buttonsSpace;
    const int firstX = deleteVisible ? 0 : buttonStep / 2;
    const int primaryIds[] = {1103, 1101, 1104, 1106}; // New, Load, Save, Back

    NC_STACK_button::button_arg76 layout;
    layout.ypos = -1;
    layout.width = (int16_t)buttonWidth;

    for (int index = 0; index < 4; index++)
    {
        layout.butID = primaryIds[index];
        layout.xpos = (int16_t)(firstX + index * buttonStep);
        usr->disk_button->setXYWidth(&layout);
    }

    layout.butID = 1102; // Delete occupies the fifth slot when available.
    layout.xpos = (int16_t)(4 * buttonStep);
    usr->disk_button->setXYWidth(&layout);
}

// Draws the turning vehicle or sector of the briefing object panel.
static void DrawBriefingPreview(NC_STACK_ypaworld *yw, int tilt, const vec3d &pos, baseRender_msg *arg)
{
    TBriefengScreen &brf = yw->_briefScreen;
    auto &object = brf.ViewingObject;
    if ( !object.Preview )
    {
        object.Preview = std::make_shared<ModelPreview>();
        if ( object.ObjType == TBriefObject::TYPE_SECTOR )
            object.Preview->SelectSector(*yw, object.ID);
        else
            object.Preview->Select(*yw, *yw, 0, object.ID);
    }

    // The angle comes from the accumulated time (vanilla speed: one degree
    // every 5 clock units), so the turn speed does not depend on the FPS.
    brf.ViewingObjectSpinTime = (brf.ViewingObjectSpinTime + std::max(0, arg->frameTime)) % (360 * 5);
    object.Preview->Render(*arg, pos, brf.ViewingObjectSpinTime / 5, tilt + 10, false, false);
}

// Places the briefing object in its panel: it flies in from far away during
// the first 500 ms (`elapsed`), then keeps turning.
void DrawBriefingObject(NC_STACK_ypaworld *yw, TBriefengScreen *brf, TInputState *struc, int elapsed)
{
    brf->ObjRenderParams.frameTime = struc->Period;
    brf->ObjRenderParams.globTime = brf->CurrTime;

    TF::TForm3D viewPoint;
    viewPoint.Scale = vec3d(1.0, 1.0, 1.0);
    viewPoint.SclRot = mat3x3::Ident();

    TF::Engine.SetViewPoint(&viewPoint);
    viewPoint.CalcGlobal();

    const TBriefObject &object = brf->ViewingObject;
    const bool isSector = object.ObjType == TBriefObject::TYPE_SECTOR;
    if ( !object || (!isSector && object.ObjType != TBriefObject::TYPE_VEHICLE) )
        return;

    const auto *building = isSector && object.BuildingID >= 0
        && (size_t)object.BuildingID < yw->_buildProtos.size()
        ? &yw->_buildProtos[object.BuildingID] : nullptr;
    const float buildingScale = building && building->briefing_size > 0.0f
        ? 100.0f / building->briefing_size : 1.0f;

    // Camera distance at the start and at the end of the fly-in.
    float farDistance = 9600.0f * buildingScale;
    float nearDistance = 3600.0f * buildingScale;
    if ( !isSector )
    {
        // Keep briefing framing independent of physical collision volumes.
        const float radius = yw->_vhclProtos[object.ID].BriefingRadius();
        nearDistance = radius * 7.0;
        farDistance = radius * 32.0;
    }

    float distance = nearDistance;
    int tilt = 0;
    if ( elapsed < 500 )
    {
        distance = farDistance + (nearDistance - farDistance) * elapsed / 500.0;
        tilt = -90 * elapsed / 500 + 90;
    }

    vec3d pos;
    pos.x = (brf->ViewingObjectRect.right + brf->ViewingObjectRect.left) / 2.0 * distance;
    pos.y = (brf->ViewingObjectRect.bottom + brf->ViewingObjectRect.top) / 2.0 * distance;
    pos.z = distance;

    // Size changes the camera distance. Scale the offset with it so the
    // projected model origin stays fixed when briefing_size changes.
    if ( !isSector )
    {
        const auto &proto = yw->_vhclProtos[object.ID];
        pos += proto.briefing_xyz * (proto.BriefingRadius() / std::max(.001f, proto.radius));
    }
    else if ( building )
        pos += building->briefing_xyz * buildingScale;

    DrawBriefingPreview(yw, tilt, pos, &brf->ObjRenderParams);
}

void ypaworld_func158__DrawVehicle(NC_STACK_ypaworld *yw, TBriefengScreen *brf, TInputState *struc)
{
    GFX::Engine.SetFBOBlending(1);
    GFX::Engine.BeginScene();

    brf->ObjRenderParams.frameTime = 1;
    brf->ObjRenderParams.globTime = 1;
    brf->ObjRenderParams.adeCount = 0;
    brf->ObjRenderParams.minZ = 17.0;
    brf->ObjRenderParams.maxZ = 32000.0;
    brf->ObjRenderParams.flags = 0;

    if (brf->ViewingObject)
    {
        int v7 = brf->CurrTime - brf->ViewingObjectStartTime;
        if (v7 > 50)
            DrawBriefingObject(yw, brf, struc, v7 - 50);
    }

    GFX::Engine.Rasterize();

    GFX::Engine.EndScene();
    GFX::Engine.SetFBOBlending(0);
}

void NC_STACK_ypaworld::listSaveDir(const std::string &saveDir)
{
    auto savedStatuses = _playersStats;
    auto savedCallsign = _GameShell->netPlayerName;
    auto savedMaxroboenrgy = _maxRoboEnergy;
    auto savedMaxreloadconst = _maxReloadConst;

    FSMgr::DirIter dir = uaOpenDir(saveDir);
    if ( dir )
    {
        FSMgr::iNode *dirNode;
        while ( dir.getNext(&dirNode) )
        {
            if ( dirNode->getType() == FSMgr::iNode::NTYPE_DIR )
            {
                if ( StriCmp(dirNode->getName(), ".") && StriCmp(dirNode->getName(), "..") )
                {
                    _GameShell->profiles.emplace_back();
                    ProfilesNode &profile = _GameShell->profiles.back();

                    profile.name = dirNode->getName();

                    ScriptParser::HandlersList hndls{
                        new World::Parsers::UserParser(this)
                    };
                    std::string buf = fmt::sprintf("%s/%s/user.txt\n", saveDir, dirNode->getName());

                    if ( !ScriptParser::ParseFile(buf, hndls,0) )
                        ypa_log_out("Warning, cannot parse %s for time scanning\n", buf.c_str());
                    profile.fraction = 1;
                    profile.totalElapsedTime = _playersStats[1].ElapsedTime;
                }
            }
        }
    }
    else
    {
        ypa_log_out("Unknown Game-Directory %s\n", saveDir.c_str());
    }

    _playersStats = savedStatuses;
    _maxReloadConst = savedMaxreloadconst;
    _maxRoboEnergy = savedMaxroboenrgy;
    _GameShell->netPlayerName = savedCallsign;
}

void listLocaleDir(UserData *usr, const char *dirname)
{
    if (!usr)
        return;

    // OpenNeoUA supports only the English vanilla catalogue. Retail layouts may
    // call it LANGUAGE.DLL or ENGLISH.DLL, but both map to one ENGLISH entry.
    usr->default_lang_dll = nullptr;

    // Resolve individual files so repository Locale additions do not hide a legacy catalogue.
    const std::string prefix = dirname;
    const bool englishCatalogueFound = uaFileExist(prefix + "language.dll") ||
                                       uaFileExist(prefix + "english.dll");
    if (!englishCatalogueFound)
        ypa_log_out("No English language catalogue found in %s\n", dirname);

    if (englishCatalogueFound)
    {
        usr->lang_dlls.push_back("ENGLISH");
        usr->default_lang_dll = &usr->lang_dlls.back();
    }
}

void UserData::sub_46A7F8()
{
    disk_button->HideScreen();

    p_YW->GuiWinClose( &disk_listvw );

    if ( diskEnterFromMapSelect )
    {
        EnvMode = ENVMODE_SINGLEPLAY;
        sub_bar_button->ShowScreen();
    }
    else
    {
        EnvMode = ENVMODE_TITLE;
        titel_button->ShowScreen();
    }

    NC_STACK_button::button_66arg v3;
    v3.field_4 = 2;
    v3.butID = 1156;
    video_button->SetState(&v3);

    diskScreenMode = 0;
}

void NC_STACK_ypaworld::PlayIntroMovie()
{
    if ( !_movies[World::MOVIE_INTRO].empty() )
    {
        std::string buf = correctSeparatorAndExt( Common::Env.ApplyPrefix(_movies[World::MOVIE_INTRO]) );

        if ( System::IniConf::GfxMoviePlayer.Get<bool>() )
        {
            GFX::Engine.EndFrame();
            System::Movie.PlayMovie(buf, _GameShell->soundVolume);
            GFX::Engine.BeginFrame();
        }

        Input::Engine.QueryInput(&input_states);
        input_states.KbdLastHit = Input::KC_NONE;
        input_states.KbdLastDown = Input::KC_NONE;
        input_states.HotKeyID = -1;
    }
}

void ypaworld_func156__sub1(UserData *usr)
{
    usr->mapDescriptions.clear();

    for (size_t i = 0; i < usr->p_YW->_globalMapRegions.MapRegions.size(); i++)
    {
        if (usr->p_YW->_globalMapRegions.MapRegions[i].Status == TMapRegionInfo::STATUS_NETWORK)
            usr->mapDescriptions.push_back( UserData::TMapDescription(i, usr->p_YW->GetLevelName(i)) );
    }

    std::stable_sort(usr->mapDescriptions.begin(), usr->mapDescriptions.end(), UserData::TMapDescription::compare);
}

void UserData::GameShellUiOpenNetwork()
{
    titel_button->HideScreen();

    network_button->ShowScreen();

    EnvMode = ENVMODE_NETPLAY;

    p_YW->GuiWinClose( &network_listvw );
    p_YW->GuiWinOpen( &network_listvw );
}

void sb_0x46ca74__sub0(const std::string &a1, const std::string &a2)
{
    FSMgr::FileHandle *f1 = uaOpenFileAlloc(a1, "r");
    if ( f1 )
    {
        FSMgr::FileHandle *f2 = uaOpenFileAlloc(a2, "w");

        if ( f2 )
        {
            char v9[300];

            while ( f1->gets(v9, 299) )
                f2->puts(v9);

            delete f2;
        }

        delete f1;
    }
}

void  UserData::sb_0x46ca74()
{
    std::string oldsave;

    if ( diskListActiveElement )
    {
        if ( StriCmp(userNameDir, UserName) )
            sub_46D0F8(fmt::sprintf("save:%s", userNameDir));
    }
    else
    {
        profiles.emplace_back();
        ProfilesNode &profile = profiles.back();

        profile.name = userNameDir;
        InputConfig[World::INPUT_BIND_SWITCH_WEAPON] = UserData::TInputConf(World::INPUT_BIND_TYPE_BUTTON, 1, Input::KC_CTRL);
        InputConfig[World::INPUT_BIND_CYCLE_TARGET] = UserData::TInputConf(World::INPUT_BIND_TYPE_BUTTON, 6, Input::KC_TAB);
        InputConfig[World::INPUT_BIND_ALTERNATIVE_VIEW] = UserData::TInputConf(World::INPUT_BIND_TYPE_BUTTON, 7, Input::KC_F);
        InputConfig[World::INPUT_BIND_CAMFIRE] = UserData::TInputConf(World::INPUT_BIND_TYPE_BUTTON, 5, Input::KC_EXTRA7);
        InputConfig[World::INPUT_BIND_COCKPIT_CAMERA] = UserData::TInputConf(World::INPUT_BIND_TYPE_HOTKEY, 47, Input::KC_NONE);
        InputConfig[World::INPUT_BIND_SPRINT] = UserData::TInputConf(World::INPUT_BIND_TYPE_HOTKEY, 48, Input::KC_LSHIFT);
        InputConfig[World::INPUT_BIND_PLACE_MAP_MARKER] = UserData::TInputConf(World::INPUT_BIND_TYPE_HOTKEY, 49, Input::KC_R);
        InputConfig[World::INPUT_BIND_TOGGLE_UFO_SPY_UI] = UserData::TInputConf(World::INPUT_BIND_TYPE_HOTKEY, 52, Input::KC_SPACE);
        InputConfig[World::INPUT_BIND_MAP_FOCUS] = UserData::TInputConf(World::INPUT_BIND_TYPE_HOTKEY, 53, Input::KC_E);
        InputConfig[World::INPUT_BIND_HIDE_VEHICLE] = UserData::TInputConf(World::INPUT_BIND_TYPE_HOTKEY, 54, Input::KC_C);
        InputConfig[World::INPUT_BIND_ZOOMIN] = UserData::TInputConf(World::INPUT_BIND_TYPE_HOTKEY, 16, Input::KC_NUMPLUS);
        InputConfig[World::INPUT_BIND_ZOOMOUT] = UserData::TInputConf(World::INPUT_BIND_TYPE_HOTKEY, 17, Input::KC_NUMMINUS);

        std::string tmp = fmt::sprintf("save:%s", userNameDir);
        if ( !uaCreateDir(tmp) )
        {
            ypa_log_out("Unable to create directory %s\n", tmp.c_str());
            return;
        }

        disk_listvw.numEntries++;
        diskListActiveElement = disk_listvw.numEntries;
    }

    if ( ! p_YW->SaveSettings(this, fmt::sprintf("%s/user.txt", userNameDir), World::SDF_ALL) )
        ypa_log_out("Warning! Error while saving user data for %s\n", userNameDir.c_str());

    oldsave = fmt::sprintf("save:%s", UserName);

    if ( StriCmp(userNameDir, UserName) )
    {
        FSMgr::DirIter dir = uaOpenDir(oldsave);
        if ( dir )
        {
            FSMgr::iNode *a2a;
            while ( dir.getNext(&a2a) )
            {
                std::string tmp = a2a->getName();
                if ( a2a->getType() == FSMgr::iNode::NTYPE_FILE
                        && (tmp.rfind(".sgm") != std::string::npos
                            || tmp.rfind(".SGM") != std::string::npos
                            || tmp.rfind(".rst") != std::string::npos
                            || tmp.rfind(".RST") != std::string::npos
                            || tmp.rfind(".fin") != std::string::npos
                            || tmp.rfind(".FIN") != std::string::npos
                            || tmp.rfind(".def") != std::string::npos
                            || tmp.rfind(".DEF") != std::string::npos) )
                {
                    std::string v11 = fmt::sprintf("%s/%s", oldsave, tmp);
                    std::string v12 = fmt::sprintf("save:%s/%s", userNameDir, tmp);
                    sb_0x46ca74__sub0(v11.c_str(), v12.c_str());
                }
            }
        }
    }

    diskScreenMode = 0;
    UserName = userNameDir;

    disk_button->HideScreen();

    p_YW->GuiWinClose( &disk_listvw );

    if ( diskEnterFromMapSelect )
    {
        EnvMode = ENVMODE_SINGLEPLAY;

        sub_bar_button->ShowScreen();
    }
    else
    {
        EnvMode = ENVMODE_TITLE;

        titel_button->ShowScreen();
    }
}

void sb_0x47f810(NC_STACK_ypaworld *yw)
{
    yw->_roboProtos.clear();
    yw->_buildProtos.clear();

    yw->_weaponProtos.clear();

    yw->_vhclProtos.clear();
}

void sub_44A1FC(NC_STACK_ypaworld *yw)
{
    int v2 = 0;

    if ( yw->_GameShell )
    {
        FSMgr::FileHandle *fil = nullptr;

        // Optional legacy level-index file. Modern builds scan level folders.
        if ( uaFileExist("env:levels.def") )
            fil = uaOpenFileAlloc("env:levels.def", "r");

        if ( fil )
        {
            std::string line;
            if ( fil->ReadLine(&line) )
            {
                Stok parse(line, "\t ,");
                std::string token;
                while( parse.GetNext(&token) )
                {
                    uint32_t tmp = std::stol(token, 0, 10);

                    if (tmp < 256)
                        yw->_globalMapRegions.MapRegions[tmp].Status = TMapRegionInfo::STATUS_ENABLED;
                }
            }

            v2 = 1;
            delete fil;
        }
    }

    if ( !v2 )
    {
        yw->_globalMapRegions.MapRegions[1].Status = TMapRegionInfo::STATUS_ENABLED;
        yw->_globalMapRegions.MapRegions[25].Status = TMapRegionInfo::STATUS_ENABLED;
        yw->_globalMapRegions.MapRegions[26].Status = TMapRegionInfo::STATUS_ENABLED;
        yw->_globalMapRegions.MapRegions[27].Status = TMapRegionInfo::STATUS_ENABLED;
    }
}

void UserData::sb_0x46cdf8()
{
    if ( ! p_YW->SaveSettings(this, fmt::sprintf("%s/user.txt", UserName), World::SDF_ALL) )
        ypa_log_out("Warning! Error while saving user data for %s\n", UserName.c_str());

    if ( diskListActiveElement )
    {
        sub_46D0F8(fmt::sprintf("save:%s", userNameDir));
    }
    else
    {
        profiles.emplace_back();
        ProfilesNode &profile = profiles.back();

        profile.name = userNameDir;

        std::string v10 = fmt::sprintf("save:%s", userNameDir);

        if ( !uaCreateDir(v10) )
        {
            ypa_log_out("Unable to create directory %s\n", v10.c_str());
            return;
        }

        UserName = userNameDir;
        disk_listvw.numEntries++;
        diskListActiveElement = disk_listvw.numEntries;
    }

    p_YW->_levelInfo.Buddies.clear();

    sb_0x47f810(p_YW);

    Common::DeleteAndNull(&p_YW->_script);

    if ( p_YW->ProtosInit() )
    {
        for (TMapRegionInfo &mp : p_YW->_globalMapRegions.MapRegions)
        {
            if ( mp.Status != TMapRegionInfo::STATUS_NONE && mp.Status != TMapRegionInfo::STATUS_NETWORK )
                mp.Status = TMapRegionInfo::STATUS_DISABLED;
        }

        sub_44A1FC(p_YW);

        p_YW->_maxRoboEnergy = 0;
        p_YW->_maxReloadConst = 0;

        p_YW->_playersStats.fill(World::TPlayerStatus());
        p_YW->_plasmaCurrencyBank = 0;
        p_YW->ResetWorkshopProfile();
        p_YW->WorkshopCollectOwned();
        p_YW->ResetPlasmaCurrencyRuntime();

        diskScreenMode = 0;

        p_YW->_beamEnergyCapacity = p_YW->_beamEnergyStart;

        p_YW->_levelInfo.JodieFoster.fill(0);

        sgmSaveExist = 0;

        disk_button->HideScreen();

        p_YW->GuiWinClose( &disk_listvw );

        EnvMode = ENVMODE_SINGLEPLAY;

        sub_bar_button->ShowScreen();
    }
    else
    {
        ypa_log_out("Warning, error while parsing prototypes\n");
    }
}

void UserData::sub_46D960()
{
    NC_STACK_button::button_66arg v4;
    v4.field_4 = 0;
    v4.butID = 1300;
    confirm_button->Disable(&v4);

    v4.butID = 1301;
    confirm_button->Disable(&v4);

    confirm_button->HideScreen();

    confirmMode = 0;
}

//Options OK
void UserData::sb_0x46aa8c()
{
    NC_STACK_ypaworld *yw = p_YW;

    bool forceChange = false;
    Common::Point resolution;

    if ( _settingsChangeOptions & 0x200 )
    {
        if ( confSoundFlags & World::SF_CDSOUND )
        {
            soundFlags |= World::SF_CDSOUND;
            yw->_preferences |= World::PREF_CDMUSICDISABLE;

            SFXEngine::SFXe.SetMusicIgnoreCommandsFlag(true);
            if ( shelltrack )
            {
                SFXEngine::SFXe.SetMusicTrack(shelltrack, shelltrack__adv.min_delay, shelltrack__adv.max_delay);
                SFXEngine::SFXe.PlayMusicTrack();
            }
        }
        else
        {
            soundFlags &= ~World::SF_CDSOUND;
            yw->_preferences &= ~World::PREF_CDMUSICDISABLE;

            SFXEngine::SFXe.StopMusicTrack();
            SFXEngine::SFXe.SetMusicIgnoreCommandsFlag(false);
        }

    }

    if ( _settingsChangeOptions & 2 )
    {
        if ( confSoundFlags & World::SF_INVERTLR )
        {
            soundFlags |= World::SF_INVERTLR;
            SFXEngine::SFXe.setReverseStereo(1);
        }
        else
        {
            soundFlags &= ~World::SF_INVERTLR;
            SFXEngine::SFXe.setReverseStereo(0);
        }
    }

    if ( _settingsChangeOptions & 0x10 )
    {
        if ( confGFXFlags & World::GFX_FLAG_FARVIEW )
        {
            GFXFlags |= World::GFX_FLAG_FARVIEW;
            p_YW->SetFarView(true);
        }
        else
        {
            GFXFlags &= ~World::GFX_FLAG_FARVIEW;
            p_YW->SetFarView(false);
        }
    }

    if ( _settingsChangeOptions & 8 )
    {
        if ( confGFXFlags & World::GFX_FLAG_SKYRENDER )
        {
            GFXFlags |= World::GFX_FLAG_SKYRENDER;
            yw->setYW_skyRender(1);
        }
        else
        {
            GFXFlags &= ~World::GFX_FLAG_SKYRENDER;
            yw->setYW_skyRender(0);
        }

    }

    if ( _settingsChangeOptions & 0x800 )
    {
        if ( confGFXFlags & World::GFX_FLAG_SOFTMOUSE )
        {
            GFXFlags |= World::GFX_FLAG_SOFTMOUSE;
            yw->_preferences |= World::PREF_SOFTMOUSE;
            GFX::Engine.setWDD_cursor(1);
        }
        else
        {
            GFXFlags &= ~World::GFX_FLAG_SOFTMOUSE;
            yw->_preferences &= ~World::PREF_SOFTMOUSE;
            GFX::Engine.setWDD_cursor(0);
        }

    }

    if ( _settingsChangeOptions & 0x20 )
    {
        enemyIndicator = confEnemyIndicator;

        if ( enemyIndicator )
            p_YW->_preferences |= World::PREF_ENEMYINDICATOR;
        else
            p_YW->_preferences &= ~World::PREF_ENEMYINDICATOR;
    }

    if ( _settingsChangeOptions & 0x40 )
    {
        fxnumber = confFxNumber;
        yw->_fxLimit = fxnumber;
    }

    if ( _settingsChangeOptions & 0x100 )
    {
        musicVolume = confMusicVolume;

        SFXEngine::SFXe.SetMusicVolume(confMusicVolume);
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_AMBIENT_VOLUME )
    {
        confAmbientSoundVolume = std::max<int16_t>(0, std::min<int16_t>(127, confAmbientSoundVolume));
        ambientSoundVolume = confAmbientSoundVolume;
        System::IniConf::GameAmbientSoundVolume.Value = std::to_string(ambientSoundVolume);

        if ( !SaveKeyToOpenNeoUAIni("game.ambient_sound_volume", std::to_string(ambientSoundVolume)) )
            ypa_log_out("WARNING: Could not save game.ambient_sound_volume to OpenNeoUA.ini\n");
    }

    if ( _settingsChangeOptions & 0x80 )
    {
        soundVolume = confSoundVolume;
        SFXEngine::SFXe.setMasterVolume(soundVolume);
    }

    if ( _settingsChangeOptions & 1 )
    {
        if ( _gfxMode != p_YW->_gfxMode && _gfxMode)
            p_YW->_gfxMode = _gfxMode;
    }

    if ( _settingsChangeOptions & 0x1000 )
    {
        if ( !conf3DGuid.empty() )
        {
            if ( StriCmp(conf3DGuid, win3d_guid) )
            {
                win3d_name = conf3DName;
                win3d_guid = conf3DGuid;

                GFX::Engine.SetDeviceByGUID(win3d_guid); //Save to file current gfx device

                p_YW->_gfxMode = Common::Point(GFX::DEFAULT_WIDTH, GFX::DEFAULT_HEIGHT);
                forceChange = true;
            }
        }
    }

    if ( _settingsChangeOptions & 4 )
    {
        if ( confGFXFlags & World::GFX_FLAG_16BITTEXTURE )
        {
            GFXFlags |= World::GFX_FLAG_16BITTEXTURE;
            GFX::Engine.setWDD_16bitTex(1);
        }
        else
        {
            GFXFlags &= ~World::GFX_FLAG_16BITTEXTURE;
            GFX::Engine.setWDD_16bitTex(0);
        }

        forceChange = true;
    }

    if ( _settingsChangeOptions & 0x400 )
    {
        const bool windowed = (confGFXFlags & World::GFX_FLAG_WINDOWED) != 0;
        if ( windowed )
            GFXFlags |= World::GFX_FLAG_WINDOWED;
        else
            GFXFlags &= ~World::GFX_FLAG_WINDOWED;

        System::IniConf::GfxWindowed.Value = windowed;
        if ( !SaveKeyToOpenNeoUAIni("gfx.windowed", windowed ? "yes" : "no") )
            ypa_log_out("WARNING: Could not save gfx.windowed to OpenNeoUA.ini\n");

        forceChange = true;
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_PALETTE_THEME )
    {
        // OpenNeoUA: apply & persist the selected fullscreen visual filter (Data/Filters/*.pal).
        paletteTheme = confPaletteTheme;
        System::IniConf::GfxVisualFilter.Value = PaletteThemeStorageValue(paletteTheme);
        SavePaletteThemeCache(paletteTheme);

        // Apply immediately so the change is visible without restarting.
        GFX::Engine.SetVisualFilter(PaletteThemeStorageValue(paletteTheme));

        if ( !SaveKeyToOpenNeoUAIni("gfx.palette_filter", PaletteThemeStorageValue(paletteTheme)) )
            ypa_log_out("WARNING: Could not save gfx.palette_filter to OpenNeoUA.ini\n");
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_PLAYER_ROBO_AI_BEHAVIOR )
    {
        System::IniConf::GameRoboPlayerAIBehavior.Value = confPlayerRoboAIBehavior;

        if ( !SaveKeyToOpenNeoUAIni("game.ai_robo_player_behavior", confPlayerRoboAIBehavior ? "yes" : "no") )
            ypa_log_out("WARNING: Could not save game.ai_robo_player_behavior to OpenNeoUA.ini\n");
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_SPECTATOR_MODE )
    {
        System::IniConf::GameSpectatorMode.Value = confSpectatorMode;

        if ( !SaveKeyToOpenNeoUAIni("game.spectator_mode", confSpectatorMode ? "yes" : "no") )
            ypa_log_out("WARNING: Could not save game.spectator_mode to OpenNeoUA.ini\n");
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_PLAY_AS_OTHER_FACTIONS )
    {
        System::IniConf::GamePlayAsOtherFactions.Value = confPlayAsOtherFactions;

        if ( !SaveKeyToOpenNeoUAIni("game.play_as_other_factions", confPlayAsOtherFactions ? "yes" : "no") )
            ypa_log_out("WARNING: Could not save game.play_as_other_factions to OpenNeoUA.ini\n");
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_BLENDING )
    {
        System::IniConf::GfxBlending.Value = (int32_t)confBlending;
        if ( !SaveKeyToOpenNeoUAIni("gfx.blending", std::to_string(confBlending)) )
            ypa_log_out("WARNING: Could not save gfx.blending to OpenNeoUA.ini\n");
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_MAXFPS )
    {
        confMaxFps = System::NormalizeFrameRateLimit(confMaxFps);
        System::IniConf::GfxMaxFps.Value = (int32_t)confMaxFps;
        System::Frames.SetFrameRateLimit(confMaxFps);
        if ( !SaveKeyToOpenNeoUAIni("gfx.maxfps", std::to_string(confMaxFps)) )
            ypa_log_out("WARNING: Could not save gfx.maxfps to OpenNeoUA.ini\n");
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_MOVIE_PLAYER )
    {
        System::IniConf::GfxMoviePlayer.Value = confMoviePlayer;
        if ( !SaveKeyToNucleusIni("gfx.movie_player", confMoviePlayer ? "yes" : "no") )
            ypa_log_out("WARNING: Could not save gfx.movie_player to nucleus.ini\n");
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_MENU_FONT )
    {
        // OpenNeoUA: persist menu font in the OpenNeoUA.ini custom layer used by
        // gfx.blending, but store it as a safe single token because font display
        // names contain spaces. Example on disk:
        //   ui.menu_font = Liberation_Mono_Regular
        // The menu still shows the decoded display name: Liberation Mono Regular.
        menuFont = NormalizeMenuFontName(confMenuFont);
        const std::string storedMenuFont = System::MenuFontStorageValue(menuFont);
        System::IniConf::UiMenuFont.Value = storedMenuFont;

        if ( !SaveKeyToOpenNeoUAIni("ui.menu_font", storedMenuFont) )
            ypa_log_out("WARNING: Could not save ui.menu_font to OpenNeoUA.ini\n");
        else
            ypa_log_out("OpenNeoUA: saved ui.menu_font = %s (%s) to OpenNeoUA.ini\n", menuFont.c_str(), storedMenuFont.c_str());
    }

    // Genesis order is a global OpenNeoUA setting, not a per-profile value.
    // Pressing OK always writes the normalized value so an empty legacy entry
    // is repaired and the choice cannot be replaced by USER.TXT on restart.
    confGenesisListOrder = NormalizeGenesisListOrder(confGenesisListOrder);
    // any-lite moves from non-const lvalues; pass a copy so the value saved
    // below is the same one installed in the runtime configuration.
    System::IniConf::UiGenesisListOrder.Value = std::string(confGenesisListOrder);
    if ( !SaveKeyToOpenNeoUAIni("ui.genesis_list_order", confGenesisListOrder) )
        ypa_log_out("WARNING: Could not save ui.genesis_list_order to OpenNeoUA.ini\n");

    if ( _settingsChangeOptions & SETTINGS_CHANGE_HIDE_MAP_BORDER_WALLS )
    {
        System::IniConf::GfxHideMapBorderWalls.Value = confHideMapBorderWalls;
        yw->SetHideMapBorderWalls(confHideMapBorderWalls);

        if ( !SaveKeyToOpenNeoUAIni("gfx.hide_map_border_walls", confHideMapBorderWalls ? "yes" : "no") )
            ypa_log_out("WARNING: Could not save gfx.hide_map_border_walls to OpenNeoUA.ini\n");
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_RETRO_CURSORS )
    {
        System::IniConf::UiRetroCursors.Value = confRetroCursors;
        GFX::Engine.LoadCursorSet(confRetroCursors);

        if ( !SaveKeyToOpenNeoUAIni("ui.retro_cursors", confRetroCursors ? "yes" : "no") )
            ypa_log_out("WARNING: Could not save ui.retro_cursors to OpenNeoUA.ini\n");
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_WEAPON_VS_WEAPON_COLLISION )
    {
        System::IniConf::GameWeaponVsWeaponCollision.Value = confWeaponVsWeaponCollision;

        if ( !SaveKeyToOpenNeoUAIni("game.weapon_vs_weapon_collision", confWeaponVsWeaponCollision ? "yes" : "no") )
            ypa_log_out("WARNING: Could not save game.weapon_vs_weapon_collision to OpenNeoUA.ini\n");
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_SPECIAL_ABILITIES )
    {
        System::IniConf::GameSpecialAbilities.Value = confSpecialAbilities;

        if ( !SaveKeyToOpenNeoUAIni("game.special_abilities", confSpecialAbilities ? "yes" : "no") )
            ypa_log_out("WARNING: Could not save game.special_abilities to OpenNeoUA.ini\n");
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_ROBO_DEATH_SLOWMO )
    {
        if ( confRoboDeathSlowMo )
        {
            if ( !yw_IsRoboDeathSlowMoEnabled() )
            {
                System::IniConf::GameRoboDeathTimeScale.Value = std::string("0.3");
                System::IniConf::GameRoboDeathTimeScaleDuration.Value = std::string("2000");

                if ( !SaveKeyToOpenNeoUAIni("game.robo_death_time_scale", "0.3") ||
                     !SaveKeyToOpenNeoUAIni("game.robo_death_time_scale_duration", "2000") )
                    ypa_log_out("WARNING: Could not save game.robo_death_time_scale* to OpenNeoUA.ini\n");
            }
        }
        else
        {
            System::IniConf::GameRoboDeathTimeScale.Value = std::string("1.0");
            System::IniConf::GameRoboDeathTimeScaleDuration.Value = std::string("0");

            if ( !SaveKeyToOpenNeoUAIni("game.robo_death_time_scale", "1.0") ||
                 !SaveKeyToOpenNeoUAIni("game.robo_death_time_scale_duration", "0") )
                ypa_log_out("WARNING: Could not save game.robo_death_time_scale* to OpenNeoUA.ini\n");
        }
    }

    if ( _settingsChangeOptions & SETTINGS_CHANGE_INTERFACE_STYLE )
    {
        interfaceStyle = confInterfaceStyle;
        GFX::Engine.SetVirtualUIStyle(interfaceStyle);

        const bool retroInterface = interfaceStyle == GFX::VirtualUIStyle::RETRO;
        System::IniConf::UiRetroInterface.Value = retroInterface;
        if ( !SaveKeyToOpenNeoUAIni("ui.retro_interface", retroInterface ? "yes" : "no") )
            ypa_log_out("WARNING: Could not save ui.retro_interface to OpenNeoUA.ini\n");
    }

    if ( forceChange )
    {
        yw->SetGameShellVideoMode( IsWindowedFlag() );

        int v24 = 0;
        for (const GFX::GfxMode &nod : GFX::GFXEngine::Instance.GetAvailableModes())
        {
            if ( yw->_gfxMode == nod )
            {
                _gfxModeIndex = v24;
                video_button->SetText(1156, nod.name);

                break;
            }

            v24++;
        }
    }

    bool settingsChanged = _settingsChangeOptions != 0;

    if ( settingsChanged && !UserName.empty() )
        SaveSettings();

    _settingsChangeOptions = 0;
    EnvMode = ENVMODE_TITLE;

    video_button->HideScreen();

    if ( video_listvw.IsOpen() )
        p_YW->GuiWinClose( &video_listvw );

    if ( d3d_listvw.IsOpen() )
        p_YW->GuiWinClose( &d3d_listvw );

    NC_STACK_button::button_66arg v38;
    v38.field_4 = 2;
    v38.butID = 1156;

    video_button->SetState(&v38);

    v38.butID = 1172;
    video_button->SetState(&v38);

    titel_button->ShowScreen();
}

World::NetFactions::RosterCheck UserData::CheckNetLobbyRoster() const
{
    if (!p_YW || !p_YW->_netDriver || netLevelID <= 0 ||
        static_cast<size_t>(netLevelID) >= p_YW->_globalMapRegions.MapRegions.size())
        return {};

    const auto players = p_YW->_netDriver->GetPlayersData();
    if (players.empty() || players.size() > lobbyPlayers.size())
        return {};

    std::array<World::NetFactions::RosterEntry, World::CVMaxNetPlayers> entries{};
    for (size_t i = 0; i < players.size(); ++i)
    {
        const TDPPlayerData &player = players[i];
        if (static_cast<size_t>(player.Index) >= lobbyPlayers.size())
            return {};
        entries[i] = {static_cast<int>(player.Index),
                      player.IsItMe() ? SelectedFraction : lobbyPlayers[player.Index].NetFraction,
                      player.IsItMe() || lobbyPlayers[player.Index].Ready};
    }
    return World::NetFactions::CheckRoster(
        p_YW->_globalMapRegions.MapRegions[netLevelID].FractionsBits, entries.data(), players.size());
}

// The lobby has four rows for players, as in the original game, and two more on maps that
// have the Black Sect or the Sulgogars, or when that many players are there.
bool UserData::NetLobbyNeedsSixRows() const
{
    if (p_YW->_netDriver && p_YW->_netDriver->GetPlayerCount() > 4)
        return true;

    const auto &maps = p_YW->_globalMapRegions.MapRegions;
    return netLevelID > 0 && static_cast<size_t>(netLevelID) < maps.size() &&
           (maps[netLevelID].FractionsBits & (World::OWNER_BLACK_BIT | World::OWNER_SULG_BIT));
}

void UserData::sub_46DC1C()
{
    // Widget enablement was computed on an earlier frame. Re-read the roster
    // before broadcasting LOAD, including the one-player confirmation path.
    if (!isHost || !CheckNetLobbyRoster().CanStart())
    {
        netGameCanStart = false;
        log_netlog("Network launch deferred: roster or readiness changed.\n");
        return;
    }

    uamessage_load lvlMsg;
    lvlMsg.msgID = UAMSG_LOAD;
    lvlMsg.owner = 0;
    lvlMsg.level = netLevelID;

    p_YW->NetBroadcastMessage(&lvlMsg, sizeof(lvlMsg), true);

    p_YW->_netDriver->FlushBroadcastBuffer();

    envAction.action = EnvAction::ACTION_NETPLAY;
    envAction.params[0] = netLevelID;
    network_listvw.firstShownEntries = 0;
    envAction.params[1] = netLevelID;

    int v12 = 1;
    p_YW->_netDriver->LockSession(&v12);

    yw_NetPrintStartInfo();
}

int UserData::ypaworld_func158__sub0__sub7()
{
    FSMgr::FileHandle *fl = uaOpenFileAlloc(fmt::sprintf("save:%s/sgisold.txt",UserName), "r");
    if ( !fl )
        return 0;

    delete fl;
    return 1;
}

void UserData::ShowSaveLoadMenu()
{
    titel_button->HideScreen();

    // UserAll/current profile cannot be deleted, so center the four visible
    // primary actions as one group when the menu first opens.
    LayoutSaveLoadActionButtons(this, false);
    disk_button->ShowScreen();

    EnvMode = ENVMODE_SELPLAYER;

    for( ProfileList::iterator it = profiles.begin(); it != profiles.end(); it++ )
    {
        if ( !StriCmp(it->name, UserName))
        {
            it->totalElapsedTime = p_YW->_playersStats[1].ElapsedTime;
            break;
        }
    }
    p_YW->GuiWinClose( &disk_listvw );
    p_YW->GuiWinOpen( &disk_listvw );
}

void sub_4D9550(NC_STACK_ypaworld *yw, int arg)
{
    UserData *usr = yw->_GameShell;

    std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:");

    std::string wavName;
    if ( usr->default_lang_dll )
        wavName = fmt::sprintf("sounds/speech/%s/9%d.wav", *usr->default_lang_dll, arg);
    else
        wavName = fmt::sprintf("sounds/speech/language/9%d.wav", arg);

    if ( !uaFileExist(std::string("rsrc:") + wavName) )
        wavName = fmt::sprintf("sounds/speech/language/9%d.wav", arg);

    NC_STACK_sample *&pSmpl = usr->samples1.at(World::SOUND_ID_CHAT);

    if ( pSmpl )
    {
        SFXEngine::SFXe.sub_424000(&usr->samples1_info, World::SOUND_ID_CHAT);
        SFXEngine::SFXe.ForceStopSource(&usr->samples1_info, World::SOUND_ID_CHAT);
        pSmpl->Delete();
        pSmpl = nullptr;
    }

    pSmpl = Nucleus::CInit<NC_STACK_wav>({{NC_STACK_rsrc::RSRC_ATT_NAME, wavName}});
    if ( pSmpl )
    {
        TSoundSource &pSnd = usr->samples1_info.Sounds.at(World::SOUND_ID_CHAT);
        pSnd.Volume = 500;
        pSnd.Pitch = 0;
        pSnd.PSample = pSmpl->GetSampleData();

        SFXEngine::SFXe.startSound(&usr->samples1_info, World::SOUND_ID_CHAT);
    }

    Common::Env.SetPrefix("rsrc", oldRsrc);
}

void sub_4D0C24(NC_STACK_ypaworld *yw, const std::string &a1, const std::string &a2)
{
    UserData *usr = yw->_GameShell;

    if ( StriCmp(a1, usr->lastSender) )
    {
        if ( usr->msgBuffers.size() )
            usr->msgBuffers.pop_front();

        usr->msgBuffers.push_back( fmt::sprintf("> %s:", a1));
        usr->lastSender = a1;
    }

    if ( usr->msgBuffers.size() >= 31 )
        usr->msgBuffers.pop_front();

    usr->msgBuffers.push_back( a2 );

    if ( usr->netSelMode == UserData::NETSCREEN_INSESSION )
    {
        int v22 = usr->msgBuffers.size() - 6;

        if ( v22 < 0 )
            v22 = 0;

        yw->_GameShell->network_listvw.firstShownEntries = v22;

        yw->_GameShell->network_listvw.numEntries = yw->_GameShell->msgBuffers.size();

        int v24;

        if ( usr->network_listvw.numEntries >= 6 )
            v24 = 6;
        else
            v24 = usr->network_listvw.numEntries;

        yw->_GameShell->network_listvw.shownEntries = v24;
    }
}

void UserData::yw_returnToTitle()
{
    yw_calcPlayerScore(p_YW);
    p_YW->FreeDebrief();

    sub_bar_button->HideScreen();

    titel_button->ShowScreen();

    EnvMode = ENVMODE_TITLE;
    returnToTitle = false;
}

void sub_4EDCD8(NC_STACK_ypaworld *yw)
{
    yw->_briefScreen.Stage = TBriefengScreen::STAGE_CANCEL;
}

void UserData::ShowMenuMsgBox(int code, const std::string &txt1, const std::string &txt2, bool okOnly)
{
    _menuMsgBoxCode = code;

    Gui::UAMessageBox *bx = _menuMsgBox->GetMsgBox();
    bx->SetInform(okOnly);
    bx->Result = 0;
    bx->SetTexts(txt1, txt2);

    _menuMsgBox->ToFront();
    _menuMsgBox->SetEnable(true);
}

void UserData::ShowConfirmDialog( int a2, const std::string &txt1, const std::string &txt2, int a5)
{
    confirmMode = a2;

    const SDL_Color boxTextColor = p_YW->GetFactionBoxTextColor();
    for ( int buttonId = 1300; buttonId <= 1303; ++buttonId )
        confirm_button->SetTextColor(buttonId, boxTextColor.r,
                                     boxTextColor.g, boxTextColor.b);

    NC_STACK_button::button_66arg v12;
    v12.butID = 1300;
    confirm_button->Enable(&v12);

    NC_STACK_button::button_arg76 v10;

    if ( a5 )
    {
        v12.butID = 1301;
        v12.field_4 = 0;
        confirm_button->Disable(&v12);

        v10.butID = 1300;
        v10.xpos = p_YW->_screenSize.x * 0.4375;
        v10.ypos = -1;
        v10.width = -1;
        confirm_button->setXYWidth(&v10);
    }
    else
    {
        v12.butID = 1301;
        confirm_button->Enable(&v12);

        v10.butID = 1300;
        v10.xpos = p_YW->_screenSize.x * 0.25;
        v10.ypos = -1;
        v10.width = -1;
        confirm_button->setXYWidth(&v10);

        v10.butID = 1301;
        v10.xpos = p_YW->_screenSize.x * 0.625;
        confirm_button->setXYWidth(&v10);
    }

    confirm_button->SetText(1302, txt1);

    if ( !txt2.empty() )
        confirm_button->SetText(1303, txt2);
    else
        confirm_button->SetText(1303, " ");

    confirm_button->ShowScreen();
}

void ypaworld_func158__sub0__sub9(NC_STACK_ypaworld *yw)
{
    yw->_briefScreen.Stage = TBriefengScreen::STAGE_PLAYLEVEL;
}

void UserData::sub_46C5F0()
{
    if ( video_listvw.selectedEntry != _gfxModeIndex)
    {
        _gfxModeIndex = video_listvw.selectedEntry;

        _gfxMode = GFX::GFXEngine::Instance.GetAvailableModes().at(_gfxModeIndex);
        video_button->SetText(1156, _gfxMode.name);
    }
}

//Options Cancel
void UserData::sub_46A3C0()
{
    _settingsChangeOptions = 0;
    EnvMode = ENVMODE_TITLE;
    confPaletteTheme = paletteTheme;
    confMenuFont = menuFont;
    confPlayerRoboAIBehavior = System::IniConf::GameRoboPlayerAIBehavior.Get<bool>();
    confSpectatorMode = System::IniConf::GameSpectatorMode.Get<bool>();
    confPlayAsOtherFactions = System::IniConf::GamePlayAsOtherFactions.Get<bool>();
    confHideMapBorderWalls = System::IniConf::GfxHideMapBorderWalls.Get<bool>();
    confRetroCursors = System::IniConf::UiRetroCursors.Get<bool>();
    confInterfaceStyle = interfaceStyle;
    confMaxFps = System::NormalizeFrameRateLimit(System::IniConf::GfxMaxFps.Get<int32_t>());
    confGenesisListOrder = NormalizeGenesisListOrder(System::IniConf::UiGenesisListOrder.Get<std::string>());
    confAmbientSoundVolume = ambientSoundVolume;

    int gfxId = GFX::GFXEngine::Instance.GetGfxModeIndex(p_YW->_gfxMode);

    if (gfxId < 0)
        gfxId = 0;

    video_listvw.selectedEntry = gfxId;
    _gfxModeIndex = gfxId;
    _gfxMode = p_YW->_gfxMode;

    video_button->SetText(1156, _gfxMode.name);
    UpdatePaletteThemeText();
    UpdateMenuFontText();

    video_button->SetText(1172, win3d_name);

    conf3DGuid = win3d_guid;
    conf3DName = win3d_name;

    NC_STACK_button::button_66arg v10;
    v10.butID = 1151;
    v10.field_4 = ((soundFlags & World::SF_INVERTLR) == 0) + 1;
    video_button->SetState(&v10);

    v10.field_4 = ((soundFlags & World::SF_CDSOUND) == 0) + 1;
    v10.butID = 1164;
    video_button->SetState(&v10);

    v10.butID = 1157;
    v10.field_4 = ((GFXFlags & World::GFX_FLAG_FARVIEW) == 0) + 1;
    video_button->SetState(&v10);

    v10.field_4 = ((GFXFlags & World::GFX_FLAG_SKYRENDER) == 0) + 1;
    v10.butID = 1160;
    video_button->SetState(&v10);

    v10.butID = 1150;
    v10.field_4 = ((GFXFlags & World::GFX_FLAG_16BITTEXTURE) == 0) + 1;
    video_button->SetState(&v10);

    v10.butID = 1166;
    v10.field_4 = (!IsWindowedFlag()) + 1;
    video_button->SetState(&v10);

    v10.butID = 1165;
    v10.field_4 = ((GFXFlags & World::GFX_FLAG_SOFTMOUSE) == 0) + 1;
    video_button->SetState(&v10);

    v10.field_4 = (enemyIndicator == 0) + 1;
    v10.butID = 1163;
    video_button->SetState(&v10);

    v10.field_4 = (!confPlayerRoboAIBehavior) + 1;
    v10.butID = 1174;
    video_button->SetState(&v10);

    v10.field_4 = (!confSpectatorMode) + 1;
    v10.butID = 1175;
    video_button->SetState(&v10);

    v10.field_4 = (!confPlayAsOtherFactions) + 1;
    v10.butID = 1190;
    video_button->SetState(&v10);

    // OpenNeoUA: reset modern graphics options to the saved/config values
    confBlending = System::IniConf::GfxBlending.Get<int32_t>();
    confMoviePlayer = System::IniConf::GfxMoviePlayer.Get<bool>();
    confMenuFont = menuFont;
    v10.field_4 = (!confMoviePlayer) + 1;
    v10.butID = 1184;
    video_button->SetState(&v10);
    v10.field_4 = (confInterfaceStyle == GFX::VirtualUIStyle::RETRO) ? 1 : 2;
    v10.butID = 1189;
    video_button->SetState(&v10);

    v10.butID = 1193;
    v10.field_4 = confHideMapBorderWalls ? 1 : 2;
    video_button->SetState(&v10);

    v10.butID = 1196;
    v10.field_4 = confRetroCursors ? 1 : 2;
    video_button->SetState(&v10);

    confWeaponVsWeaponCollision = System::IniConf::GameWeaponVsWeaponCollision.Get<bool>();
    v10.butID = 1197;
    v10.field_4 = confWeaponVsWeaponCollision ? 1 : 2;
    video_button->SetState(&v10);

    confRoboDeathSlowMo = yw_IsRoboDeathSlowMoEnabled();
    v10.butID = 1198;
    v10.field_4 = confRoboDeathSlowMo ? 1 : 2;
    video_button->SetState(&v10);

    confSpecialAbilities = System::IniConf::GameSpecialAbilities.Get<bool>();
    v10.butID = 1199;
    v10.field_4 = confSpecialAbilities ? 1 : 2;
    video_button->SetState(&v10);
    UpdateGfxOptionTexts();
    UpdateMenuFontText();
    UpdateGenesisListOrderText();

    NC_STACK_button::Slider *tmp = video_button->GetSliderData(1159);
    tmp->value = fxnumber;
    video_button->Refresh(1159);

    tmp = video_button->GetSliderData(1152);
    tmp->value = soundVolume;
    video_button->Refresh(1152);

    tmp = video_button->GetSliderData(1154);
    tmp->value = musicVolume;
    video_button->Refresh(1154);

    tmp = video_button->GetSliderData(1191);
    if ( tmp )
    {
        tmp->value = ambientSoundVolume;
        video_button->Refresh(1191);
        video_button->SetText(1192, std::to_string(ambientSoundVolume));
    }

    video_button->HideScreen();

    if ( video_listvw.IsOpen() )
        p_YW->GuiWinClose( &video_listvw );

    if ( d3d_listvw.IsOpen() )
        p_YW->GuiWinClose( &d3d_listvw );

    titel_button->ShowScreen();

    v10.field_4 = 2;
    v10.butID = 1156;
    video_button->SetState(&v10);

    v10.butID = 1172;
    video_button->SetState(&v10);
}

bool SaveIniKey(const std::string &iniPath, const std::string &key, const std::string &value)
{
    std::string saveValue = value;
    if (!StriCmp(key, "gfx.palette_filter_strength"))
        saveValue = VisualFilterStrengthStorageValue(VisualFilterStrengthPercentFromString(value, 25));

    const std::string newLine = key + " = " + saveValue;

    std::vector<std::string> lines;
    bool replaced = false;

    FSMgr::FileHandle *in = uaOpenFileAlloc(iniPath, "r");
    if (in)
    {
        std::string line;
        while (in->ReadLine(&line))
        {
            while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
                line.pop_back();

            std::string test = line;
            size_t comment = test.find_first_of(";");
            if (comment != std::string::npos)
                test.erase(comment);

            Stok tokens(test, "= \t");
            std::string token;
            if (tokens.GetNext(&token) && !StriCmp(token, key))
            {
                if (!replaced)
                    lines.push_back(newLine);
                replaced = true;
            }
            else
            {
                lines.push_back(line);
            }
        }

        delete in;
    }

    if (!replaced)
        lines.push_back(newLine);

    FSMgr::FileHandle *out = uaOpenFileAlloc(iniPath, "w");
    if (!out)
        return false;

    for (const std::string &line : lines)
        out->puts(line + "\n");

    delete out;
    return true;
}

bool RemoveIniKey(const std::string &iniPath, const std::string &key)
{
    FSMgr::FileHandle *in = uaOpenFileAlloc(iniPath, "r");
    if (!in)
        return true;

    std::vector<std::string> lines;
    std::string line;
    while (in->ReadLine(&line))
    {
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
            line.pop_back();

        std::string test = line;
        size_t comment = test.find_first_of(";");
        if (comment != std::string::npos)
            test.erase(comment);

        Stok tokens(test, "= \t");
        std::string token;
        if (tokens.GetNext(&token) && !StriCmp(token, key))
            continue;

        lines.push_back(line);
    }
    delete in;

    FSMgr::FileHandle *out = uaOpenFileAlloc(iniPath, "w");
    if (!out)
        return false;

    for (const std::string &kept : lines)
        out->puts(kept + "\n");
    delete out;
    return true;
}

void UserData::sub_46C914()
{
    if ( diskListActiveElement )
    {
        ProfileList::iterator it = profiles.begin();

        for (int i = 0; i < diskListActiveElement - 1; i++) // check usr->field_1612 - 1
            it++;

        EnvMode = ENVMODE_SINGLEPLAY;
        p_YW->LoadSettings(fmt::sprintf("%s/user.txt", it->name),
                           it->name,
                           World::SDF_ALL,
                           true);
        UserName = it->name;
        userNameDir = it->name;

        diskScreenMode = 0;
        sgmSaveExist = 0;

        disk_button->HideScreen();

        p_YW->GuiWinClose( &disk_listvw );

        sub_bar_button->ShowScreen();
    }
}

void sub_46D0F8(const std::string &path)
{
    FSMgr::DirIter dir = uaOpenDir(path);
    if ( dir )
    {
        FSMgr::iNode *v5;

        while ( dir.getNext(&v5) )
        {
            if ( v5->getType() == FSMgr::iNode::NTYPE_FILE || (v5->getName().compare(".") && v5->getName().compare("..")) )
                uaDeleteFile(fmt::sprintf("%s/%s", path, v5->getName()));
        }
    }
}

void UserData::sub_46C748()
{
    if ( diskListActiveElement )
    {
        if ( StriCmp(userNameDir, UserName) )
        {

            ProfileList::iterator it = profiles.begin();

            for (int i = 0; i < diskListActiveElement - 1; i++) // check usr->field_1612 - 1
                it++;

            ProfileList::iterator nextIt = std::next(it);

            bool HasElements;

            if ( nextIt != profiles.end() )
                HasElements = true;
            else
            {
                nextIt = std::prev(it);
                HasElements = false;
            }

            std::string a1 = fmt::sprintf("save:%s", it->name);

            sub_46D0F8(a1);

            uaDeleteDir(a1);

            profiles.erase(it);

            disk_listvw.numEntries--;
            if ( profiles.empty() )
            {
                diskListActiveElement = 0;
                userNameDir = "NEWUSER";
            }
            else
            {
                if ( !HasElements )
                    diskListActiveElement--;

                userNameDir = nextIt->name;
            }

            userNameDirCursor = userNameDir.size();

            if ( diskListActiveElement )
                disk_listvw.PosOnSelected(diskListActiveElement - 1);

            diskScreenMode = 0;

            disk_button->HideScreen();

            p_YW->GuiWinClose( &disk_listvw );

            if ( diskEnterFromMapSelect )
            {
                EnvMode = ENVMODE_SINGLEPLAY;
                sub_bar_button->ShowScreen();
            }
            else
            {
                EnvMode = ENVMODE_TITLE;
                titel_button->ShowScreen();
            }
        }
    }
}

void UserData::sub_46B0E0()
{
    Engine::StringList::iterator lang = std::next(lang_dlls.begin(), local_listvw.selectedEntry);

    prev_lang = &(*lang);

    if ( prev_lang != default_lang_dll )
    {
        if ( prev_lang )
        {
            default_lang_dll = prev_lang;
            p_YW->ReloadLanguage();
        }
    }

    EnvMode = ENVMODE_TITLE;

    prev_lang = default_lang_dll;

    locale_button->HideScreen();

    p_YW->GuiWinClose( &local_listvw );

    titel_button->ShowScreen();
}

void UserData::ExitFromLanguageMenu()
{
    EnvMode = ENVMODE_TITLE;

    prev_lang = default_lang_dll;

    locale_button->HideScreen();

    p_YW->GuiWinClose( &local_listvw );

    titel_button->ShowScreen();
}

int NC_STACK_ypaworld::sub_449678(TInputState *struc, int kkode)
{
    return struc->KbdLastHit == kkode && ( (struc->ClickInf.flag & TClickBoxInf::FLAG_RM_HOLD) || _easyCheatKeys );
}

void UserData::ShowAbout()
{
    titel_button->HideScreen();

    about_button->ShowScreen();

    EnvMode = ENVMODE_ABOUT;
}

int ypaworld_func158__sub0__sub6(char a1)
{
    if (a1 == '/' || a1 == '\\' || a1 == ':' || a1 == '*' || a1 == '?' || a1 == '"' || a1 == '<' || a1 == '>' || a1 == '|')
        return 0;

    return 1;
}

void UserData::ConnectToServer(std::string connStr){
    fmt::printf("Connectiong to: %s\n", connStr);
    if ( p_YW->_netDriver->Connect(connStr) )
    {
        if (p_YW->_netDriver->HasLobby())
        {
            netSelMode = NETSCREEN_SESSION_SELECT;
            netSel = -1;
            network_listvw.firstShownEntries = 0;

            p_YW->GuiWinOpen( &network_listvw );
        }
        else
        {
            JoinLobbyLessGame();
        }
    }
    else
    {
        uint32_t reason = Locale::OUA_NET_JOIN_NO_ANSWER;

        switch ( p_YW->_netDriver->_connectFailure )
        {
        case ZNDNet::CONNFAIL_ADDRESS:
            reason = Locale::OUA_NET_JOIN_ADDRESS;
            break;
        case ZNDNet::CONNFAIL_FULL:
            reason = Locale::OUA_NET_JOIN_FULL;
            break;
        case ZNDNet::CONNFAIL_NAME:
            reason = Locale::OUA_NET_JOIN_NAME;
            break;
        case ZNDNet::CONNFAIL_VERSION:
            reason = Locale::OUA_NET_JOIN_VERSION;
            break;
        case ZNDNet::CONNFAIL_DROPPED:
            reason = Locale::OUA_NET_JOIN_DROPPED;
            break;
        default:
            break;
        }

        // The callers emptied the field, but the address in it may only need a correction.
        netName = connStr;
        netNameCurPos = netName.size();

        ShowMenuMsgBox(0, fmt::sprintf(Locale::Text::OpenUA(Locale::OUA_NET_JOIN_FAILED), connStr),
                       Locale::Text::OpenUA(reason), true);
    }
}

bool UserData::LoadSample(int sampleID, const std::string &file)
{
    std::string rsrc = Common::Env.SetPrefix("rsrc", "data:");

    NC_STACK_wav *wav = Nucleus::CInit<NC_STACK_wav>({{NC_STACK_rsrc::RSRC_ATT_NAME, std::string(file)}});
    if ( !wav )
        return false;

    samples1[sampleID] = wav;
    samples1_info.Sounds[sampleID].PSample = wav->GetSampleData();

    if (sampleID == World::SOUND_ID_VOLUME ||
        sampleID == World::SOUND_ID_SLIDER ||
        sampleID == World::SOUND_ID_TEXTAPPEAR ||
        sampleID == World::SOUND_ID_TIMERCOUNT)
        samples1_info.Sounds[sampleID].SetLoop(true);

    Common::Env.SetPrefix("rsrc", rsrc);
    return true;
}

bool UserData::SaveBuildProtoState()
{
    return p_YW->SaveSettings(this, "settings.tmp", (World::SDF_BUDDY | World::SDF_PROTO | World::SDF_USER));
}

void UserData::SaveSettings()
{
    p_YW->SaveSettings(this, fmt::sprintf("%s/user.txt", UserName), World::SDF_ALL);

    FSMgr::FileHandle fil = uaOpenFile("env:user.def", "w");
    if ( fil.OK() )
        fil.write(UserName.c_str(), UserName.size());
}

bool UserData::ShellSoundsLoad()
{
    ScriptParser::HandlersList hndls {
        new World::Parsers::ShellSoundParser(this),
        new World::Parsers::ShellTracksParser(this),
    };

    // Current layout stores world.ini under data; env is kept as legacy fallback.
    if ( uaFileExist("data:world.ini") && ScriptParser::ParseFile("data:world.ini", hndls, 0) )
        return true;

    return uaFileExist("env:world.ini") && ScriptParser::ParseFile("env:world.ini", hndls, 0);
}

bool UserData::IsHasSGM(const std::string &username, int id)
{
    return uaFileExist( fmt::sprintf("save:%s/%d.sgm", username, id) );
}

bool UserData::IsHasRestartForLevel(const std::string &username, int id)
{
    return uaFileExist( fmt::sprintf("save:%s/%d.rst", username, id) );
}
