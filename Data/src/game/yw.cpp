// ypaworld core: construction, Init/Deinit and the per-frame Process. The other areas live next to it:
//   yw_time_scale.cpp ..... gameplay time scale, kamikaze fire latch, render-sector limits
//   yw_sectors.cpp ........ sector state, building health, Wunderstein, sector accessors
//   yw_world_query.cpp .... ray/sphere intersections and sector queries (ypaworld_func136-150)
//   yw_spawn.cpp .......... vehicle/weapon/physical FX spawning from prototypes
//   yw_level_teardown.cpp . level deletion, damage hover targets, net messages, history
//   yw_accessors.cpp ...... world property setters/getters
//   yw_shell.cpp .......... game shell (menus), settings, input bindings, save/load entry points
//   yw_sprint.cpp ......... player sprint
//   yw_gem.cpp ............ gem unlock popup duration and map marker sound
//   yw_plasma.cpp ......... plasma currency
//   yw_atmosphere.cpp ..... atmospheric FX and profile audio
//   yw_protos.cpp ......... prototype scripts, super item profiles and display names
//   yw_attached_fx.cpp .... attached FX volumes and sampling
// Shared helpers are declared in yw_impl.h and yw_parts.h.
#include <cinttypes>
#include <cstring>
#include <cmath>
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

int vertMenuSpace;
int dword_5A50B2;
int dword_5A50B2_h;
int word_5A50AE;
int word_5A50BC;
int word_5A50BA;
int word_5A50BE;
int buttonsSpace;
int checkBoxWidth;
int dword_5A50B6;
int dword_5A50B6_h;
int scaledFontHeight;
int bottomButtonsY;
int button1LineWidth;
int bottomCenteredFirstBtnPosX;
int bottomCenteredSecondBtnPosX;
int bottomSecondBtnPosX;
int bottomThirdBtnPosX;
GuiList stru_5C91D0;
uint32_t bact_id = 0x10000;
uint32_t dword_5A7A80;
int PrevMouseX = 0;
int PrevMouseY = 0;

void NC_STACK_ypaworld::ApplyNucleusViewDistanceOverrides()
{
    yw_ApplyNucleusViewDistanceOverrides(this);
}

// Here and not in the header: World::LuaEvents is complete only in this file.
NC_STACK_ypaworld::~NC_STACK_ypaworld() = default;

NC_STACK_ypaworld::NC_STACK_ypaworld()
: _unitsList(this, NC_STACK_ypabact::GetKidRefNode, World::BLIST_UNITS)
, _deadCacheList(this, NC_STACK_ypabact::GetKidRefNode, World::BLIST_CACHE)
, _history(4096)
{
}

namespace World {
int AssignParser::Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2)
{
	if ( !StriCmp(p1, "end") )
	{
		return ScriptParser::RESULT_SCOPE_END;
	}
	else if ( !p1.empty() && !p2.empty() )
	{
		Common::Env.SetPrefix(p1, p2);
		ypa_log_out("parsing assign.txt: set assign %s to %s\n", p1.c_str(), p2.c_str());
		return ScriptParser::RESULT_OK;
	}
	else
	{
		return ScriptParser::RESULT_BAD_DATA;
	}

    return ScriptParser::RESULT_UNKNOWN;
}

bool ParseAssignFile(const std::string &file)
{
	ScriptParser::HandlersList hndls{
		AssignParser::MakeParser()
	};

	return ScriptParser::ParseFile(file, hndls, 0);
}
}

int yw_InitSceneRecorder(NC_STACK_ypaworld *yw)
{
    yw->_replayRecorder = std::make_unique<TGameRecorder>();
    return 1;
}

void yw_setInitScriptLoc(NC_STACK_ypaworld *yw)
{
    bool ok = false;
    FSMgr::FileHandlePtr fil;

    // Optional legacy override. Modern layouts use Data/Scripts/Startup.cfg.
    if ( uaFileExist("env:startup.def") )
        fil = uaOpenFileAlloc("env:startup.def", "r");

    if (fil)
    {
        std::string line;
        if ( fil->ReadLine(&line) )
        {
            size_t en = line.find_first_of("\n;");
            if (en != std::string::npos)
                line.erase(en);

            yw->_initScriptFilePath = line;
            ok = true;
        }
    }

    if (!ok)
    {
        // Prefer the modern Game Config, but keep original vanilla Data folders usable.
        if ( uaFileExist("data:scripts/Startup.cfg") )
            yw->_initScriptFilePath = "data:scripts/Startup.cfg";
        else
            yw->_initScriptFilePath = "data:scripts/startup.scr";
    }
}

size_t NC_STACK_ypaworld::Init(IDVList &stak)
{
    if ( !NC_STACK_nucleus::Init(stak) )
    {
        ypa_log_out("yw_main.c/OM_NEW: _supermethoda() failed!\n");
        return 0;
    }

    Common::Env.SetPrefix("rsrc", "mc2res");
    Common::Env.SetPrefix("data", "Data");
    Common::Env.SetPrefix("save", "Save");
    Common::Env.SetPrefix("help", "Help");
    Common::Env.SetPrefix("mov", "Data:mov");
    Common::Env.SetPrefix("levels", "Levels");
    Common::Env.SetPrefix("mbpix", "levels:mbpix");
    Common::Env.SetPrefix("locale", "locale");
    Common::Env.SetPrefix("scripts", "data:scripts");

    if ( !World::ParseAssignFile("env:assign.txt") )
        ypa_log_out("Warning, no env:assign.txt script.\n");

    yw_setInitScriptLoc(this);

    System::IniConf::ReadFromNucleusIni();
    Locale::Text::SetLangDefault();
    if (!ypaworld_func166("language")) // Auto-detect an original vanilla language catalogue.
    {
        ypa_log_out("ERROR: no readable original language DLL was found in Locale/.\n");
        Deinit();
        return 0;
    }


    _vhclModels.clear();
    _attachedFXGeometryCache.clear();
    ClearOverrideModels();

    if ( !ProtosInit() )
    {
        ypa_log_out("ERROR: couldn't initialize prototypes.\n");
        Deinit();
        return 0;
    }


    _screenSize = GFX::Engine.GetScreenSize();

    _unitsList.clear();
    _guiActive.clear();
    _deadCacheList.clear();
    _transientVPs.clear();
    _nextTransientVPId = 1;
    _proceduralEnergyFX.reserve(512);
    ClearGroundDecals();
    ClearTerrainCraters();
    _damageHoverTargets.clear();
    _fxLimit = 16;
    _renderSectors = yw_ClampRenderSectors(stak.Get<int32_t>(YW_ATT_VISSECTORS, 9));
    _normalVizLimit = stak.Get<int32_t>(YW_ATT_NORMVISLIMIT, 3100);
    _normalFadeLength = stak.Get<int32_t>(YW_ATT_FADELENGTH, 2100);
    _skyVizLimit = stak.Get<int32_t>(YW_ATT_SKYVISLIMIT, 4200);
    _skyFadeLength = stak.Get<int32_t>(YW_ATT_SKYFADELENGTH, 2400);
    _mapSize.x = stak.Get<int32_t>(YW_ATT_MAPMAX_X, 64);
    _mapSize.y = stak.Get<int32_t>(YW_ATT_MAPMAX_Y, 64);
    _skyHeight = stak.Get<int32_t>(YW_ATT_SKYHEIGHT, -550);
    _skyRender = stak.Get<bool>(YW_ATT_SKYRENDER, true);
    ApplyNucleusViewDistanceOverrides();
    _doEnergyRecalc = stak.Get<bool>(YW_ATT_DOENERGYRECALC, true);

    _buildDate = stak.Get<std::string>(YW_ATT_BUILD_DATE, "");

    for (char &chr : _buildDate)
    {
        chr = toupper(chr);
        if ( chr < ' ' || chr > 'Z' )
            chr = '*';
    }



    _buildHealthModelId[0] = 3;
    for (int i = 1; i <= 100; i++ )
        _buildHealthModelId[i] = 2;
    for (int i = 101; i <= 200; i++ )
        _buildHealthModelId[i] = 1;
    for (int i = 201; i < 256; i++ )
        _buildHealthModelId[i] = 0;

    for (int j = 0; j < 64; j++)
    {
        for (int i = 0; i < 64; i++)
        {
            _sqrtTable(j,i) = sqrt(j * j + i * i);
        }
    }

    _cells.Clear();

    if ( !yw_InitSceneRecorder(this) )
    {
        ypa_log_out("yw_main.c/OM_NEW: init scene recorder failed!\n");
        Deinit();
        return 0;
    }

    _shellGfxMode = Common::Point( GFX::DEFAULT_WIDTH, GFX::DEFAULT_HEIGHT );
    _gfxMode = Common::Point( GFX::DEFAULT_WIDTH, GFX::DEFAULT_HEIGHT );



    _shellDefaultRes = Common::Point(640, 480);
    _gameDefaultRes = Common::Point(640, 480);

    if ( !InitMapRegionsNet() )
    {
        ypa_log_out("yw_main.c/OM_NEW: yw_InitLevelNet() failed!\n");
        Deinit();
        return 0;
    }

    if ( !yw_InitNetwork(this) )
    {
        ypa_log_out("yw_main.c/OM_NEW: yw_InitNetwork() failed!\n");
        Deinit();
        return 0;
    }

    _doNotRender = false;

    UpdateGuiSettings();

    return 1;
}

size_t NC_STACK_ypaworld::Deinit()
{
    ResetLocations();
    StopAtmosphericFXLoopSound();
    ClearAtmosphericFXRuntime();
    ClearMobilePowerFXRuntime();
    _atmosphericFXProfile = World::TAtmosphericFXProfile();
    ClearSuperItemRuntime();
    ClearSpecialAbilityRuntime();
    for (World::TSuperItemProfile &profile : _superItemProfiles)
    {
        profile.debuff.tick_snd.ClearSounds();
        profile.detonate_snd.ClearSounds();
        profile.wave_snd.ClearSounds();
    }
    _superItemProfiles.clear();
    for (auto &entry : _specialAbilityDefs)
        entry.second.debuff.tick_snd.ClearSounds();
    _buffProfiles.clear();
    _debuffProfiles.clear();
    _decalProfiles.clear();
    _superItemDefs.clear();
    _specialAbilityDefs.clear();
    _fieldProfiles.clear();
    _atmosphericProfiles.clear();
    _debugBlastRings.clear();
    ClearProceduralEnergyFX();
    ClearGroundDecals();
    ClearTerrainCraters();
    // Transient instances may reference BASE objects owned by either external
    // visual cache. Destroy the instances before releasing those caches.
    _transientVPs.clear();
    _nextTransientVPId = 1;
    ClearSharedExternalBases();
    ClearSharedExternalMeshes();
    FreeGameDataCursors();
    dprintf("MAKE ME %s\n","ypaworld_func1");
    return NC_STACK_nucleus::Deinit();
}

void sub_445230(NC_STACK_ypaworld *yw)
{
    GFX::Engine.setViewZoom(1.0f);

    if ( yw->UpdateSpectatorFollowCamera(nullptr) )
        return;

    if ( yw->_viewerBact->getBACT_extraViewer() )
    {
        NC_STACK_ypabact *v4 = yw->_viewerBact;

        if ( v4->IsCockpitCameraActive() )
            yw->_viewerPosition = v4->GetCockpitCameraViewPosition();
        else
            yw->_viewerPosition = v4->_position + v4->_rotation.Transpose().Transform(v4->_viewer_position);

        yw->_viewerRotation = yw->_viewerBact->_viewer_rotation;
    }
    else
    {
        if ( yw->_viewerBact->IsCockpitCameraActive() )
            yw->_viewerPosition = yw->_viewerBact->GetCockpitCameraViewPosition();
        else
            yw->_viewerPosition = yw->_viewerBact->_position;

        yw->_viewerRotation = yw->_viewerBact->_rotation;
    }

    if ( yw->_viewerBact == yw->_userUnit && yw->_userUnit &&
         yw->_userUnit->IsAlternativeViewActive() )
    {
        yw->_viewerRotation = yw->_userUnit->GetAlternativeViewRotation();
    }

    if (yw->_viewerBact == yw->_userUnit && yw->_userUnit
            && yw->_userUnit->_bact_type == BACT_TYPES_UFO
            && yw->_userUnit->_status != BACT_STATUS_DEAD
            && !(yw->_userUnit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2))
            && yw->_userUnit->getBACT_inputting())
    {
        GFX::Engine.setViewZoom(yw->_userUnit->GetPlayerViewZoom());
    }
}

float NC_STACK_ypaworld::GetUfoSpyUiRadius() const
{
    if ( !_userUnit || _userUnit->_bact_type != BACT_TYPES_UFO )
        return 0.0f;

    if ( _userUnit->_status == BACT_STATUS_DEAD ||
         (_userUnit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) )
        return 0.0f;

    const size_t vehicleId = _userUnit->_vehicleID;
    if ( vehicleId >= _vhclProtos.size() )
        return 0.0f;

    const World::TVhclProto &proto = _vhclProtos[vehicleId];
    if ( proto.model_id != BACT_TYPES_UFO || proto.spy_ui_radius <= 0.0f )
        return 0.0f;

    return proto.spy_ui_radius;
}

bool NC_STACK_ypaworld::IsUfoSpyUiControlContext() const
{
    return _GameShell &&
           _userRobo &&
           _userUnit &&
           _viewerBact &&
           !IsRoboMapOpen() &&
           _userUnit->_bact_type == BACT_TYPES_UFO &&
           (IsSpectatorControlled() ||
            (_viewerBact == _userUnit && _userUnit->getBACT_inputting())) &&
           GetUfoSpyUiRadius() > 0.0f;
}

void yw_UpdateUfoSpyUiToggle(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    if ( !yw || !inpt )
        return;

    const UserData::TInputConf &bind =
        yw->_GameShell->InputConfig[World::INPUT_BIND_TOGGLE_UFO_SPY_UI];
    const bool primaryDown =
        bind.PKeyCode > Input::KC_NONE && bind.PKeyCode < Input::KC_MAX &&
        Input::Engine.GetKeyState(bind.PKeyCode);
    const bool primaryPressed = primaryDown && !yw->_ufoSpyBindingIsDown;
    yw->_ufoSpyBindingIsDown = primaryDown;

    if ( !yw->IsUfoSpyUiControlContext() )
        return;

    const bool fixedShortcutPressed =
        (yw->_mouseGrabbed || yw->IsSpectatorControlled()) &&
        World::IsFixedInputShortcutPressed(inpt, World::INPUT_BIND_TOGGLE_UFO_SPY_UI);

    if ( !primaryPressed && !fixedShortcutPressed )
        return;

    yw->_ufoSpyUiEnabled = !yw->_ufoSpyUiEnabled;

    // The optional authored sound is shared by ON and OFF so one parameter
    // describes the complete toggle interaction. Empty/missing = silent.
    const size_t soundId = World::TVhclProto::SND_SPY_UI;
    if ( yw->_userUnit && yw->_userUnit->_soundcarrier.Sounds.size() > soundId )
    {
        TSoundSource &sound = yw->_userUnit->_soundcarrier.Sounds[soundId];
        if ( sound.PSample )
            SFXEngine::SFXe.startSound(&yw->_userUnit->_soundcarrier, soundId);
    }

    if ( primaryPressed )
        inpt->HotKeyID = -1;

    if ( fixedShortcutPressed )
    {
        // The UFO owns MMB while its Spy UI control is available. Consume the
        // physical edge so map/UI handlers later in the frame cannot observe
        // the same click. The toggle controls only the detailed HP/status layer;
        // lightweight faction arrows remain part of the default UFO sensor view.
        inpt->ClickInf.flag &= ~TClickBoxInf::FLAG_MM_DOWN;
    }
}

// OpenNeoUA: classic / cockpit view toggle. The binding is polled
// directly like Sprint/UFO Spy Mode, so it never claims a global HotKeyID slot
// and cannot fire a second hotkey through the shared input expression system.
void yw_UpdateViewToggle(NC_STACK_ypaworld *yw, TInputState *inpt)
{
    if ( !yw || !inpt || !yw->_GameShell )
        return;

    const UserData::TInputConf &bind =
        yw->_GameShell->InputConfig[World::INPUT_BIND_TOGGLE_VIEW];
    const bool keyDown =
        bind.Type == World::INPUT_BIND_TYPE_HOTKEY &&
        bind.PKeyCode > Input::KC_NONE && bind.PKeyCode < Input::KC_MAX &&
        Input::Engine.GetKeyState(bind.PKeyCode);
    const bool keyPressed = keyDown && !yw->_toggleViewBindingIsDown;
    yw->_toggleViewBindingIsDown = keyDown;

    if ( !keyPressed )
        return;

    // Only units with a cockpit have two views: elsewhere the key does nothing.
    NC_STACK_ypabact *unit = yw->_userUnit;
    if ( !unit || !unit->_cockpit_camera_offset_defined || unit->_alternativeViewActive ||
         !unit->IsCockpitCameraAvailable() )
        return;

    // One choice for the whole mission: it follows the player to every unit
    // with a cockpit.
    yw->_classicViewSelected = !yw->_classicViewSelected;

    yw_arg159 infoMsg;
    infoMsg.txt = Locale::Text::OpenUA(yw->_classicViewSelected ? Locale::OUA_COCKPIT_VIEW_OFF
                                                                : Locale::OUA_COCKPIT_VIEW_ON);
    infoMsg.unit = nullptr;
    infoMsg.Priority = 100;
    infoMsg.MsgID = 0;
    yw->ypaworld_func159(&infoMsg);
}

bool NC_STACK_ypaworld::DebugSwitchToFactionUnit(NC_STACK_ypabact *target)
{
    if ( _isNetGame || !System::IniConf::IsGameNewDebugEnabled() ||
         IsSpectatorControlled() || !target || !_userRobo || !_userUnit ||
         target->_owner == World::OWNER_0 ||
         target->_owner == _userRobo->_owner ||
         target->_energy <= 0 ||
         (target->_status != BACT_STATUS_NORMAL && target->_status != BACT_STATUS_IDLE) ||
         (target->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_CLEAN)) ||
         target->IsArtilleryShellPlatform() )
        return false;

    NC_STACK_yparobo *newHost = target->_bact_type == BACT_TYPES_ROBO ?
        dynamic_cast<NC_STACK_yparobo *>(target) : target->_host_station;
    if ( !newHost )
    {
        // Some scripted vehicles are unassigned but their faction still has
        // a Host Station. Reuse that station rather than fabricating a new one.
        for ( NC_STACK_ypabact *unit : _unitsList )
        {
            if ( unit->_owner == target->_owner && unit->_bact_type == BACT_TYPES_ROBO )
            {
                newHost = dynamic_cast<NC_STACK_yparobo *>(unit);
                if ( newHost && newHost->_energy > 0 &&
                     (newHost->_status == BACT_STATUS_NORMAL || newHost->_status == BACT_STATUS_IDLE) )
                    break;
            }
            newHost = nullptr;
        }
    }
    if ( !newHost || newHost->_owner != target->_owner ||
         newHost->_energy <= 0 ||
         (newHost->_status != BACT_STATUS_NORMAL && newHost->_status != BACT_STATUS_IDLE) ||
         (newHost->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_CLEAN)) )
        return false;

    // The enemy must own a real Host Station: reusing that station also changes
    // the strategic commands, squad list and owner-dependent UI to this faction.
    NC_STACK_yparobo *oldHost = dynamic_cast<NC_STACK_yparobo *>(_userRobo);
    if ( _viewerBact )
    {
        _viewerBact->setBACT_viewer(false);
        _viewerBact->setBACT_inputting(false);
    }
    if ( _userUnit && _userUnit != _viewerBact )
        _userUnit->setBACT_inputting(false);
    if ( oldHost )
    {
        oldHost->setBACT_inputting(false);
        oldHost->_roboState &= ~NC_STACK_yparobo::ROBOSTATE_PLAYERROBO;
    }

    newHost->setBACT_inputting(true); // Sets the authoritative user Host and owner.
    target->setBACT_viewer(true);
    if ( target != newHost )
    {
        newHost->setBACT_inputting(false);
        target->setBACT_inputting(true);
    }

    _extraViewEnable = false;
    _extraViewNumber = -1;
    _playerInHSGun = false;
    _activeCmdrID = 0;
    _cmdrIdToSelect = -1;
    _activeCmdrRemapIndex = -1;
    _lastMsgSender = nullptr;
    _bactOnMouse = nullptr;
    _guiActFlags &= ~0x20;
    ResetPlayerSprint();
    // Close any stale squad/Genesis selection belonging to the previous side.
    extern GuiList gui_lstvw;
    extern GuiList lstvw2;
    GuiWinClose(&gui_lstvw);
    GuiWinClose(&lstvw2);
    sub_4C40AC();
    return _userUnit == target && _userRobo == newHost;
}

void NC_STACK_ypaworld::HandleDebugTimeHotkeys(TInputState *inpt, bool openUADebug, uint32_t realTime)
{
    if ( !inpt || !openUADebug || _isNetGame )
    {
        _debugSpeedKey = Input::KC_NONE;
        return;
    }

    const int16_t hit = inpt->KbdLastHit;
    const bool speedHit = hit == Input::KC_F2 || hit == Input::KC_F3;
    if ( speedHit || hit == Input::KC_F4 )
        inpt->HotKeyID = -1;

    int16_t key = hit == Input::KC_F4 ? hit : Input::KC_NONE;
    std::string message;
    if ( speedHit && _debugSpeedKey == Input::KC_NONE )
    {
        _debugSpeedKey = hit;
        _debugSpeedKeyStart = realTime;
        _debugSpeedResetDone = false;
    }

    if ( _debugSpeedKey != Input::KC_NONE )
    {
        if ( !_debugSpeedResetDone && realTime - _debugSpeedKeyStart >= 2000 )
        {
            _debugGameplaySlowMotionPercent = 0;
            _debugGameplayFastMotionPercent = 0;
            _debugSpeedResetDone = true;
            message = "Normal Speed 100%";
        }
        if ( !Input::Engine.GetKeyState(_debugSpeedKey) )
        {
            if ( !_debugSpeedResetDone && key == Input::KC_NONE )
                key = _debugSpeedKey;
            _debugSpeedKey = Input::KC_NONE;
        }
    }

    if ( key == Input::KC_F2 )
    {
        _debugGameplaySlowMotionPercent = _debugGameplaySlowMotionPercent == 0
            ? 80 : std::max(20, _debugGameplaySlowMotionPercent - 20);
        _debugGameplayFastMotionPercent = 0;
        message = fmt::sprintf("Slow Motion %d%% - Player 100%%", _debugGameplaySlowMotionPercent);
    }
    else if ( key == Input::KC_F3 )
    {
        _debugGameplayFastMotionPercent = std::min(1000, _debugGameplayFastMotionPercent + 200);
        _debugGameplaySlowMotionPercent = 0;
        message = fmt::sprintf("Fast Motion %d%%", _debugGameplayFastMotionPercent);
    }
    else if ( key == Input::KC_F4 )
    {
        _debugGameplayFrozen = !_debugGameplayFrozen;
        message = _debugGameplayFrozen ? "Game Time Frozen" : "Game Time Resumed";
    }

    if ( message.empty() )
        return;

    yw_arg159 infoMsg;
    infoMsg.txt = message;
    infoMsg.unit = nullptr;
    infoMsg.Priority = 100;
    infoMsg.MsgID = 0;
    ypaworld_func159(&infoMsg);
}

size_t NC_STACK_ypaworld::Process(base_64arg *arg)
{
    CrashDiag::SetPhase("WorldPreprocess");
    extern GuiList gui_lstvw; //In yw_game_ui.cpp
    extern GuiList lstvw2; //In yw_game_ui.cpp
    extern bool SPEED_DOWN_NET; //In yw_net.cpp

    if ( (gui_lstvw.IsClosed() && lstvw2.IsClosed())
            || (arg->field_8->KbdLastHit != Input::KC_RETURN && arg->field_8->KbdLastHit != Input::KC_ESCAPE) )
    {
        _kbdLastKeyHit = Input::KC_NONE;
    }
    else
    {
        _kbdLastKeyHit = arg->field_8->KbdLastHit;
        arg->field_8->KbdLastHit = Input::KC_NONE;
        arg->field_8->KbdLastDown = Input::KC_NONE;
        arg->field_8->HotKeyID = -1;
    }

    if ( !ypaworld_func64__sub4(this, arg) )
    {
        uint32_t v92 = profiler_begin();

        _netChatSystem = false;

        if ( _screenShotSeq )
        {
            arg->TimeStamp -= arg->DTime;
            arg->field_8->Period = 40;
            arg->DTime = 40;
            arg->TimeStamp += arg->DTime;
        }

        bool openUADebug = System::IniConf::IsGameNewDebugEnabled();
        if ( !openUADebug )
        {
            _debugGameplaySlowMotionPercent = 0;
            _debugGameplayFastMotionPercent = 0;
            _debugGameplayFrozen = false;
            _debugHostStationCheat = false;
            _debugGlobalInvulnerability = false;
            _debugInfoEnabled = false;
        }

        HandleDebugTimeHotkeys(arg->field_8, openUADebug, arg->TimeStamp);

        const int32_t unscaledFrameTime = arg->DTime;
        const int32_t realFrameTimeStamp = arg->TimeStamp;

        yw_UpdateKamikazeFireLatch(this, arg->field_8);
        const float gameplayTimeScale = yw_GetActiveGameplayTimeScale(this);
        const bool gameplayFrozen = !_isNetGame && openUADebug && _debugGameplayFrozen;
        const bool forceAllTimeScaled = !_isNetGame && openUADebug &&
                                        (_debugGameplaySlowMotionPercent || _debugGameplayFastMotionPercent || _debugGameplayFrozen);

        // One master clock now owns every local in-game time consumer.  From
        // this point on, DTime, input Period and TimeStamp are the virtual game
        // domain; platform/network time stays outside this scope.
        arg->DTime = System::GameClock.BeginFrame(realFrameTimeStamp, unscaledFrameTime,
                                                   _timeStamp, gameplayTimeScale,
                                                   gameplayFrozen, forceAllTimeScaled,
                                                   !_isNetGame&&openUADebug&&_debugGameplaySlowMotionPercent);
        _timeStamp = System::GameClock.Time();
        arg->TimeStamp = System::GameClock.VisualTime();
        if ( arg->field_8 )
            arg->field_8->Period = arg->DTime;

        Gui::Root::Instance.TimersUpdate(arg->DTime);

        // Audio pitch and sound-effect clocks consume the same master time.
        // F2 keeps the controlled actor and its projectiles at real speed.
        // F3/F4 remain global; authored source opt-outs cannot bypass them.
        SFXEngine::SFXe.SetTimeScale(gameplayFrozen ? 0.0f : gameplayTimeScale,
                                     forceAllTimeScaled);
        yw_UpdateKamikazeFireTimeScaleHpDrain(this, arg->DTime);

        if ( _userUnit )
        {
            if ( _framesElapsed == 1 )
            {
                _viewerPosition = _userUnit->_position;
                _viewerRotation = _userUnit->_rotation;
            }

            vec3d a3 = _userUnit->_fly_dir * _userUnit->_fly_dir_length;

            SFXEngine::SFXe.sub_423EFC(arg->DTime, _viewerPosition, a3, _viewerRotation);
        }

        if ( _framesElapsed == 1 )
        {
            yw_arg159 arg159;
            arg159.unit = _userRobo;
            arg159.Priority = 128;
            arg159.MsgID = 41;

            ypaworld_func159(&arg159);
        }

        ypaworld_func64__sub6(this);
        ypaworld_func64__sub2(this);

        if ( !_doNotRender )
        {
            ypaworld_func64__sub1(arg->field_8); //Precompute input (add mouse turn)

            yw_UpdateUfoSpyUiToggle(this, arg->field_8);
            yw_UpdateViewToggle(this, arg->field_8);

            TClickBoxInf *winp = &arg->field_8->ClickInf;

            if ( _mouseCursorHidden )
            {
                if ( winp->move.ScreenPos != _mouseCursorHidePos )
                    _mouseCursorHidden = false;
            }
            else
            {
                if ( arg->field_8->KbdLastHit != Input::KC_NONE )
                {
                    if ( arg->field_8->KbdLastHit != Input::KC_LMB &&
                         arg->field_8->KbdLastHit != Input::KC_RMB &&
                         arg->field_8->KbdLastHit != Input::KC_MMB &&
                         arg->field_8->KbdLastHit != Input::KC_CTRL &&
                         !(arg->field_8->Buttons.Is(4)) )
                    {
                        _mouseCursorHidden = true;
                        _mouseCursorHidePos = winp->move.ScreenPos;
                    }
                }
            }
        }

        if ( openUADebug && arg->field_8 )
        {
            // Overlay toggles run during drawing; consume their bindings before gameplay UI.
            if ( arg->field_8->KbdLastHit == Input::KC_F9 ||
                 arg->field_8->KbdLastHit == Input::KC_F10 )
                arg->field_8->HotKeyID = -1;

            // F1: F3-style information overlay (GPU, refresh rate, FPS, position...).
            // Consume the binding only while game.new.debug is enabled.
            if ( arg->field_8->KbdLastHit == Input::KC_F1 )
            {
                arg->field_8->HotKeyID = -1;
                _debugInfoEnabled = !_debugInfoEnabled;

                yw_arg159 infoMsg;
                infoMsg.txt = _debugInfoEnabled ? "Debug Info ON" : "Debug Info OFF";
                infoMsg.unit = nullptr;
                infoMsg.Priority = 100;
                infoMsg.MsgID = 0;
                ypaworld_func159(&infoMsg);
            }

            // F5 destroys vehicles and guns; F6/F7 only handle vehicles.
            // Attached non-vehicle, non-gun objects resolve to their carrier,
            // matching the existing debug behavior without introducing a
            // second selection path.
            auto isDebugVehicleTarget = [](const NC_STACK_ypabact *unit)
            {
                if ( !unit ||
                     (unit->_status != BACT_STATUS_NORMAL && unit->_status != BACT_STATUS_IDLE) ||
                     unit->_energy <= 0 ||
                     (unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_CLEAN)) )
                    return false;

                switch ( unit->_bact_type )
                {
                case BACT_TYPES_BACT:
                case BACT_TYPES_TANK:
                case BACT_TYPES_ZEPP:
                case BACT_TYPES_FLYER:
                case BACT_TYPES_UFO:
                case BACT_TYPES_CAR:
                case BACT_TYPES_ROBO:
                    return true;

                default:
                    return false;
                }
            };

            auto resolveDebugSelectedVehicle = [&]() -> NC_STACK_ypabact *
            {
                NC_STACK_ypabact *selectedVehicle = _bactOnMouse;
                if ( selectedVehicle && !isDebugVehicleTarget(selectedVehicle) &&
                     selectedVehicle->_parent && selectedVehicle->_parent != selectedVehicle->_host_station )
                    selectedVehicle = selectedVehicle->_parent;

                return isDebugVehicleTarget(selectedVehicle) ? selectedVehicle : nullptr;
            };

            // F5 target: any live vehicle plus any live gun, of any gun kind.
            // A gun under the mouse is destroyed directly instead of promoting
            // to its carrier, otherwise guns on buildings or vehicles could
            // never be selected on their own.
            auto isDebugDestroyTarget = [&](const NC_STACK_ypabact *unit)
            {
                if ( isDebugVehicleTarget(unit) )
                    return true;

                if ( !unit ||
                     (unit->_status != BACT_STATUS_NORMAL && unit->_status != BACT_STATUS_IDLE) ||
                     unit->_energy <= 0 ||
                     (unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_CLEAN)) )
                    return false;

                return unit->_bact_type == BACT_TYPES_GUN;
            };

            auto resolveDebugDestroyTarget = [&]() -> NC_STACK_ypabact *
            {
                NC_STACK_ypabact *selectedTarget = _bactOnMouse;
                if ( selectedTarget && !isDebugDestroyTarget(selectedTarget) &&
                     selectedTarget->_parent && selectedTarget->_parent != selectedTarget->_host_station )
                    selectedTarget = selectedTarget->_parent;

                return isDebugDestroyTarget(selectedTarget) ? selectedTarget : nullptr;
            };

            // F6/F7: toggle invulnerability or AI exclusion on an allied vehicle.
            // When the mouse is not currently pointing at another unit, use the
            // vehicle directly controlled by the player instead.
            // Consume the vanilla binding only while New Debug owns the key.
            if ( arg->field_8->KbdLastHit == Input::KC_F6 ||
                 arg->field_8->KbdLastHit == Input::KC_F7 )
            {
                arg->field_8->HotKeyID = -1;
                const bool ignoreAI = arg->field_8->KbdLastHit == Input::KC_F7;

                NC_STACK_ypabact *selectedVehicle = nullptr;
                if ( _guiActFlags & 0x20 )
                    selectedVehicle = resolveDebugSelectedVehicle();
                else if ( isDebugVehicleTarget(_userUnit) )
                    selectedVehicle = _userUnit;

                const bool validAlliedVehicle = selectedVehicle && _userRobo &&
                                                selectedVehicle->_owner == _userRobo->_owner;
                if ( validAlliedVehicle )
                {
                    if ( ignoreAI )
                        selectedVehicle->_debugIgnoredByAI = !selectedVehicle->_debugIgnoredByAI;
                    else
                        selectedVehicle->_invulnerable = !selectedVehicle->_invulnerable;
                }

                yw_arg159 infoMsg;
                infoMsg.txt = validAlliedVehicle ?
                              (ignoreAI ?
                               (selectedVehicle->_debugIgnoredByAI ? "Vehicle Ignored by Enemies" : "Vehicle Visible to Enemies") :
                               (selectedVehicle->_invulnerable ?
                               "Vehicle Invulnerable" :
                               "Vehicle Vulnerable")) :
                              "No Allied Vehicle Selected";
                infoMsg.unit = nullptr;
                infoMsg.Priority = 100;
                infoMsg.MsgID = 0;
                ypaworld_func159(&infoMsg);
            }

            // F8: runtime-only global unit invulnerability. Handle it before
            // simulation so the toggle applies to damage in the same frame.
            if ( arg->field_8->KbdLastHit == Input::KC_F8 )
            {
                _debugGlobalInvulnerability = !_debugGlobalInvulnerability;

                yw_arg159 infoMsg;
                infoMsg.txt = _debugGlobalInvulnerability ?
                              "Global Invulnerability ON" :
                              "Global Invulnerability OFF";
                infoMsg.unit = nullptr;
                infoMsg.Priority = 100;
                infoMsg.MsgID = 0;
                ypaworld_func159(&infoMsg);
            }

            // F5: one-shot destruction of the selected vehicle or gun. Consume
            // the vanilla binding only
            // while the OpenNeoUA debug mode is active.
            if ( arg->field_8->KbdLastHit == Input::KC_F5 )
            {
                arg->field_8->HotKeyID = -1;

                NC_STACK_ypabact *selectedVehicle = resolveDebugDestroyTarget();
                const bool destroyed = selectedVehicle != nullptr;
                if ( destroyed )
                {
                    selectedVehicle->_killer = nullptr;
                    selectedVehicle->_killer_owner = 0;
                    selectedVehicle->_energy = 0;

                    setState_msg deathState;
                    deathState.unsetFlags = 0;

                    // Match the normal lethal-damage transition for tanks and
                    // cars: their death state is DEATH2, which emits the
                    // begin_fx trigger "destroyed". Vehicles and guns of any
                    // other kind use DEAD, same as normal lethal damage.
                    // Keep this as a direct internal transition so F5 remains
                    // a forced debug kill even while global invulnerability
                    // (F8) is enabled.
                    if ( selectedVehicle->_bact_type == BACT_TYPES_TANK ||
                         selectedVehicle->_bact_type == BACT_TYPES_CAR )
                    {
                        deathState.newStatus = BACT_STATUS_NOPE;
                        deathState.setFlags = BACT_STFLAG_DEATH2;
                    }
                    else
                    {
                        deathState.newStatus = BACT_STATUS_DEAD;
                        deathState.setFlags = 0;
                    }

                    selectedVehicle->SetStateInternal(&deathState);
                    selectedVehicle->Die();
                    _bactOnMouse = nullptr;
                }

                yw_arg159 infoMsg;
                infoMsg.txt = destroyed ?
                              "Target Destroyed" :
                              "No Vehicle or Gun Selected";
                infoMsg.unit = nullptr;
                infoMsg.Priority = 100;
                infoMsg.MsgID = 0;
                ypaworld_func159(&infoMsg);
            }

            // F12: take control of the hovered enemy's faction and unit.
            // A missing enemy Host Station leaves the player's side unchanged.
            if ( arg->field_8->KbdLastHit == Input::KC_F12 )
            {
                arg->field_8->HotKeyID = -1;
                NC_STACK_ypabact *target = (_guiActFlags & 0x20) ? resolveDebugDestroyTarget() : nullptr;
                const bool changed = DebugSwitchToFactionUnit(target);

                yw_arg159 infoMsg;
                infoMsg.txt = changed ? "Enemy Faction Control Acquired" :
                              "Select Enemy Unit With Living Host Station";
                infoMsg.unit = nullptr;
                infoMsg.Priority = 100;
                infoMsg.MsgID = 0;
                ypaworld_func159(&infoMsg);
            }

            // F11: player Host Station economy cheat. The three Host batteries
            // stay full, Host actions are free and the production cap is bypassed.
            if ( arg->field_8->KbdLastHit == Input::KC_F11 )
            {
                arg->field_8->HotKeyID = -1;
                _debugHostStationCheat = !_debugHostStationCheat;
                CrashDiag::Breadcrumb("DEBUG", "host_station_cheat=%s production_limit_bypass=%s",
                                       _debugHostStationCheat ? "yes" : "no",
                                       _debugHostStationCheat ? "yes" : "no");
                yw_ApplyDebugHostStationResources(this);

                yw_arg159 infoMsg;
                infoMsg.txt = _debugHostStationCheat ?
                              "Host Station Cheat ON" :
                              "Host Station Cheat OFF";
                infoMsg.unit = nullptr;
                infoMsg.Priority = 100;
                infoMsg.MsgID = 0;
                ypaworld_func159(&infoMsg);
            }
        }

        yw_ApplyDebugHostStationResources(this);

        _frameTime = arg->DTime;
        _framesElapsed++;

        _updateMessage.user_action = World::DOACTION_0;
        _updateMessage.gTime = _timeStamp;
        _updateMessage.frameTime = arg->DTime;
        _updateMessage.units_count = 0;
        _updateMessage.inpt = arg->field_8;
        // Sprint follows the controlled actor's F2 exception; the shared world
        // update remains scaled for every other unit.
        UpdatePlayerSprint(_updateMessage.inpt, gameplayFrozen ? 0 :
            (_userUnit?_userUnit->GetDebugFrameTime(_updateMessage.frameTime):_updateMessage.frameTime));
        _FPS = System::Frames.MeasuredFps();
        _profileVals[PFID_FPS] = _FPS;

        if ( !gameplayFrozen )
            HistoryEventAdd(World::History::Frame(_timeStamp));

        uint32_t v22 = profiler_begin();

        if ( _isNetGame && !gameplayFrozen )
            yw_NetMsgHndlLoop(this);

        if ( !_isNetGame || _levelInfo.State != TLevelInfo::STATE_ABORTED )
        {
            _profileVals[PFID_NETTIME] = profiler_end(v22);

            uint32_t v23 = profiler_begin();

            CrashDiag::SetPhase("WorldVisibility");
            for (cellArea &cell : _cells)
            {
                cell.view_mask = cellArea::ViewMask(cell.owner);
                cell.UnhideMask = 0;
            }

            for (NC_STACK_ypabact* &unit : _unitsList)
                unit->MarkSectorsForView();

            _profileVals[PFID_MARKTIME] = profiler_end(v23);

            if ( !_doNotRender )
            {
                GFX::Engine.BeginFrame();
            }

            // Spectator Follow input is handled during the GUI input pass,
            // immediately after the tactical map. This lets an open map consume
            // the shared wheel/+/- controls first while the controlled Spectator
            // UFO keeps its normal class-level input for the later User_layer.

            if ( !gameplayFrozen )
            {
                CrashDiag::SetPhase("WorldSimulationPre");
                ypaworld_func64__sub15(this);
                ypaworld_func64__sub16(this);
                ypaworld_func64__sub17(this);
            }

            sub_4C40AC();

            if ( !gameplayFrozen )
            {
                ypaworld_func64__sub9(this);
                ypaworld_func64__sub19();
                BuildingConstructUpdate(arg->DTime);
                BuildingParticleFXUpdate();
                UpdateAtmosphericFX();
                UpdateSpecialAbilities();
            }

            if ( !_doNotRender )
            {
                CrashDiag::SetPhase("WorldGuiPrecompute");
                uint32_t v33 = profiler_begin();

                ypaworld_func64__sub8(this);
                ypaworld_func64__sub7(arg->field_8);

                sub_445230(this);

                ypaworld_func64__sub14(this);
                ypaworld_func64__sub21(arg->field_8);

                _profileVals[PFID_GUITIME] = profiler_end(v33);
            }

            if ( _doEnergyRecalc && !gameplayFrozen )
                DoSectorsEnergyRecalc();

            if ( _replayRecorder->do_record && !gameplayFrozen )
                recorder_update_time(this, arg->DTime);

            _guiVisor.field_0 = 0;
            _guiVisor.field_4 = 0;

            _ownerOldCellUserUnit = _userUnit->_pSector->owner;

            uint32_t v37 = profiler_begin();

            // Do user commands before any unit state can be changed. Spectator Mode
            // keeps the original faction under AI control, so do not consume the
            // observer UFO's class-level hotkeys as Robo/squad commands here.
            if (!gameplayFrozen && _userRobo && !IsSpectatorControlled())
            {
                if (_userRobo->_bact_type == BACT_TYPES_ROBO)
                {
                    if ( _debugHostStationCheat )
                        _updateMessage.energy = 0;
                    (static_cast<NC_STACK_yparobo *>(_userRobo))->HandleUserCommands(&_updateMessage);
                }
            }

            CrashDiag::UpdateWorldState(_levelInfo.LevelID,
                                        _updateMessage.units_count,
                                        _userRobo ? _userRobo->_gid : 0,
                                        _userUnit ? _userUnit->_gid : 0,
                                        _viewerBact ? _viewerBact->_gid : 0);
            CrashDiag::SetPhase("WorldUnitUpdate");

            if ( !gameplayFrozen )
            {
                for ( NC_STACK_ypabact *unit : SnapshotBacts(_unitsList) )
                {
                    CrashDiag::SetActiveBact(unit, unit->_gid, unit->_bact_type,
                                                unit->_owner, unit->_status,
                                                unit->_status_flg, unit->_energy, unit->_vehicleID,
                                                unit->_position.x, unit->_position.y, unit->_position.z);
                    if (_isNetGame && unit != _userRobo && unit->_bact_type == BACT_TYPES_ROBO)
                        unit->NetUpdate(&_updateMessage);
                    else
                        unit->Update(&_updateMessage);

                    CrashDiag::ClearActiveBact();
                    _updateMessage.units_count++;
                }
            }

            CrashDiag::ClearActiveBact();
            yw_ApplyDebugHostStationResources(this);
            CrashDiag::UpdateWorldState(_levelInfo.LevelID,
                                        _updateMessage.units_count,
                                        _userRobo ? _userRobo->_gid : 0,
                                        _userUnit ? _userUnit->_gid : 0,
                                        _viewerBact ? _viewerBact->_gid : 0);
            _profileVals[PFID_UPDATETIME] = profiler_end(v37);

            CrashDiag::SetPhase("WorldPostUpdate");
            sub_445230(this);

            uint32_t v41 = profiler_begin();

            if ( _isNetGame && !gameplayFrozen )
            {
                if ( arg->DTime == 1 )
                    _netFlushTimer -= 20;
                else
                    _netFlushTimer -= arg->DTime;

                if ( _netFlushTimer <= 0 )
                {

                    uint32_t v44 = _netDriver->FlushBroadcastBuffer();

                    _GameShell->netsend_count += v44;

                    if ( !_GameShell->net_packet_min || v44 < _GameShell->net_packet_min )
                        _GameShell->net_packet_min = v44;

                    if ( v44 > _GameShell->net_packet_max )
                        _GameShell->net_packet_max = v44;

                    if ( v44 )
                        _GameShell->net_packet_cnt++;

                    if ( SPEED_DOWN_NET )
                        _netFlushTimer = 1500;
                    else
                        _netFlushTimer = _GameShell->flush_time_norm;
                }
            }
            _profileVals[PFID_NETTIME] += profiler_end(v41);

            if ( _userUnit )
            {
                if ( _GameShell )
                {
                    _GameShell->samples1_info.Position = _userUnit->_position;
                    _GameShell->samples1_info.Vector = _userUnit->_fly_dir * _userUnit->_fly_dir_length;
                    SFXEngine::SFXe.UpdateSoundCarrier(&_GameShell->samples1_info);
                }
            }

            UpdateAtmosphericFXLoopSound();
            if (!gameplayFrozen) UpdateLocations();

            //ypaworld_func64__sub22(this); // scene events

            if (_script && !gameplayFrozen)
            {
                CrashDiag::SetPhase("WorldScriptUpdate");
                _script->CallUpdate(_timeStamp, arg->DTime);
            }

            if ( !gameplayFrozen )
            {
                CrashDiag::SetPhase("WorldVoiceUpdate");
                VoiceMessageUpdate(); // update sound messages
            }

            const mat3x3 &v57 = SFXEngine::SFXe.sb_0x424c74();
            TF::TForm3D *v58 = TF::Engine.GetViewPoint();

            v58->SclRot = v57 * v58->SclRot;

            if ( _replayRecorder->do_record && !gameplayFrozen )
                recorder_write_frame();

            ypaworld_func64__sub3(this);

            if ( !_doNotRender )
            {
                uint32_t v62 = profiler_begin();

                if ( _userUnit->_cellId ) // if cell is not 0,0
                {
                    CrashDiag::SetPhase("WorldRender3D");
                    RenderGame(arg, 0);

                    GFX::Engine.BeginVirtualUI(_screenSize);

                    CrashDiag::SetPhase("WorldRenderUI");
                    uint32_t uiRenderStart = profiler_begin();
                    sb_0x4d7c08__sub0(this);
                    _profileVals[PFID_NEWGUITIME] = profiler_end(uiRenderStart);

                    if ( _isNetGame )
                        yw_NetDrawStats(this);
                }
                else
                {
                    GFX::Engine.BeginVirtualUI(_screenSize);
                }

                debug_info_draw(arg->field_8);

                // Map/Squadron Manager only occlude gameplay UI inside their
                // own rectangles. Finalize them after every ordinary overlay
                // so the overlap can be cleared without globally hiding HUD.
                RenderLocationTitle();
                yw_FinalizePriorityGameplayUi(this);

                GFX::Engine.EndVirtualUI();

                GFX::Engine.EndFrame();

                _profileVals[PFID_RENDERTIME] = profiler_end(v62);
            }

            CrashDiag::SetPhase("WorldFrameFinalize");
            FFeedback_Update(); // Do vibrate joystick

            sb_0x447720(this, arg->field_8); // Snaps/ start/stop recording

            _profileVals[PFID_FRAMETIME] = profiler_end(v92);
            _profileVals[PFID_POLYGONS] = _polysDraw;

            ProfileCalcValues();

            if ( !_doNotRender )
            {
                if ( _netChatSystem )
                {
                    _doNotRender = true;

                    dprintf("MAKE ME %s (multiplayer part Messaging)\n", "ypaworld_func64");

//
//
//
//
//
                    _doNotRender = false;
//
                }
            }

            // OpenNeoUA: legacy online help pages are obsolete/dead.
            // Clear pending help URLs instead of launching an external browser.
            if ( !_helpURL.empty() )
                _helpURL.clear();

            // ProcessNextFrame owns the platform timestamp. All in-game code
            // above saw the virtual timestamp; restore the external clock now.
            arg->TimeStamp = realFrameTimeStamp;

        }
    }

    return 1;
}

int32_t NC_STACK_ypaworld::GetGameplayRenderTimeStamp() const
{
    return System::GameClock.IsActive() ? System::GameClock.VisualTime() : _timeStamp;
}

void NC_STACK_ypaworld::StartRoboDeathTimeScale(const NC_STACK_ypabact *destroyedRobo)
{
    if ( _isNetGame || !destroyedRobo )
        return;

    const TimedGameplayScaleProfile profile = yw_GetRoboDeathScaleProfile();
    if ( profile.scale >= 1.0f || profile.durationMs == 0 )
        return;

    const float maxDistance = yw_ReadNonNegativeDistance(
        System::IniConf::GameRoboDeathTimeScaleMaxDistance, 0.0f);
    if ( maxDistance > 0.0f )
    {
        if ( !_userUnit )
            return;

        const float dx = destroyedRobo->_position.x - _userUnit->_position.x;
        const float dz = destroyedRobo->_position.z - _userUnit->_position.z;
        if ( dx * dx + dz * dz > maxDistance * maxDistance )
            return;
    }

    const int32_t now = _timeStamp;
    const int32_t requestedEnd = now + (int32_t)profile.durationMs;

    // Repeated qualifying Host Station deaths refresh/extend the one shared
    // event instead of creating parallel timers. The controller itself lives
    // in the master gameplay-time domain too: F4 stretches its duration and
    // F4 freezes it together with the world instead of letting a wall clock
    // expire the effect behind a paused/slowed simulation.
    if ( !HasActiveRoboDeathTimeScale() || requestedEnd > _roboDeathTimeScaleEndTime )
        _roboDeathTimeScaleEndTime = requestedEnd;
}

bool NC_STACK_ypaworld::HasActiveRoboDeathTimeScale() const
{
    return _roboDeathTimeScaleEndTime != 0 &&
           _roboDeathTimeScaleEndTime > _timeStamp;
}
