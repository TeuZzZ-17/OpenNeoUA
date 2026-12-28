#include "game/yw_shell_menus.h"
#include "world/horizon.h"
#include "common/env.h"
#include <cstdio>
#undef main

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    FSMgr::iDir::setBaseDir(argv[1]);
    Common::Env.SetPrefix("data", "Data");
    int checks = 0, failures = 0;
    auto check = [&](bool ok, const char *what) {
        ++checks;
        if (!ok) { ++failures; std::printf("FAIL %s\n", what); }
    };
    const vec3d offset(0, 2500, 7600);
    check(World::HorizonDistance(offset, offset.length(), GFX::RFLAGS_ALPHA_FOG) == 7600,
          "UFO altitude does not hide a unit inside the horizontal horizon");
    check(World::HorizonDistance(offset, offset.length(), 0) > 7700,
          "without sky preserve the original 3D range");
    System::IniConf::Init();
    check(UserData::ReadMapBorderMode() == MAP_BORDER_CLASSIC, "missing map border keeps vanilla walls");
    check(System::IniConf::ReadFromNucleusIni(), "startup configuration loads");
    UserData user{};
    NC_STACK_button emptyControls;
    user.atmosphere_button = &emptyControls;
    user.confPaletteTheme = "Moonlight_City.pal";
    user.AtmosphereOptionsLoad();
    const auto startup = user.atmosphereValues;
    user.RefreshGraphicProfiles();
    user.DetectMatchingGraphicProfile();
    user.video_button = &emptyControls;
    user.ResetOptionsToDefaults();
    user.AtmosphereOptionsLoad(false);
    check(user.atmosphereValues == startup, "main options reset does not alter graphics profile settings");
    check(user.confMapBorderMode == MAP_BORDER_SOFT_FADE && user.confRetroCursors &&
          user.confMoviePlayer && user.confPlayerRoboAIBehavior &&
          !user.confSpectatorMode && !user.confPlayAsOtherFactions &&
          user.confInterfaceStyle == GFX::VirtualUIStyle::RETRO,
          "reset stages the screenshot checkboxes");
    check(user.confBlending == 1 && user.confMaxFps == 240 &&
          user.confMenuFont == "Xolonium Regular" && user.confGenesisListOrder == "energy" &&
          user.confFxNumber == 16 && user.confSoundVolume == 127 &&
          user.confMusicVolume == 60 && user.confAmbientSoundVolume == 100,
          "reset stages the screenshot buttons and sliders");
    check((user.confGFXFlags & World::GFX_FLAG_SKYRENDER) &&
          !(user.confGFXFlags & World::GFX_FLAG_WINDOWED) &&
          (user.confSoundFlags & World::SF_CDSOUND), "reset stages sky, fullscreen and music");
    check(OPTIONS_RESET_MAP_BORDER_MODE == MAP_BORDER_SOFT_FADE, "Reset Defaults fades the border walls");
    check(OPTIONS_RESET_WIDTH == 800 && OPTIONS_RESET_HEIGHT == 600, "reset resolution");
    check(OPTIONS_RESET_BLENDING == 1 && OPTIONS_RESET_MAX_FPS == 240, "reset blending and frame limit");
    check(std::string(OPTIONS_RESET_MENU_FONT) == "Xolonium Regular", "reset font");
    check(OPTIONS_RESET_MOVIE_PLAYER && OPTIONS_RESET_PLAYER_ROBO_AI &&
          OPTIONS_RESET_RETRO_INTERFACE && OPTIONS_RESET_RETRO_CURSORS &&
          !OPTIONS_RESET_SPECTATOR && !OPTIONS_RESET_PLAY_AS, "reset checkboxes");
    check(OPTIONS_RESET_FX_NUMBER == 16 && OPTIONS_RESET_SOUND_VOLUME == 127 &&
          OPTIONS_RESET_MUSIC_VOLUME == 60 && OPTIONS_RESET_AMBIENT_VOLUME == 100, "reset sliders");
    check(std::string(OPTIONS_RESET_GENESIS_LIST_ORDER) == "energy", "reset Genesis order");
    check(UserData::ReadMapBorderMode() == MAP_BORDER_SOFT_FADE, "startup fades the walls");
    check(Locale::Text::OpenUA(Locale::OUA_PRESET_SAVED) == "Preset saved", "English save confirmation");
    check(Locale::Text::OpenUA(Locale::OUA_HS_DEATH_SLOWMO) == "HS Death Slowdown", "compact HS Death Slowdown label");
    check(user.ApplyGraphicProfile({"OpenNeoUA", "Data/Scripts/Graphic_Profiles/OpenNeoUA.cfg"}),
          "OpenNeoUA graphic profile applies cleanly");
    check(System::IniConf::GfxShadowDistance.Get<int32_t>() == System::IniConf::GfxSkyDistance.Get<int32_t>() &&
          System::IniConf::GfxShadowDistance.Get<int32_t>() > 0,
          "OpenNeoUA starts shadows at the same horizon as unit silhouettes");
    check(user.atmosphereValues[UserData::ATMOPT_MAP_BORDER] == MAP_BORDER_SOFT_FADE &&
          UserData::ReadMapBorderMode() == MAP_BORDER_SOFT_FADE,
          "OpenNeoUA selects the soft fade");
    check(user.ApplyGraphicProfile({"Vanilla", "Data/Scripts/Graphic_Profiles/Vanilla.cfg"}),
          "Vanilla graphic profile applies cleanly");
    check(user.atmosphereValues[UserData::ATMOPT_MAP_BORDER] == MAP_BORDER_CLASSIC &&
          UserData::ReadMapBorderMode() == MAP_BORDER_CLASSIC &&
          System::IniConf::GfxShadowDistance.Get<int32_t>() == 0, "Vanilla disables border fade and sun shadows");
    check(user.atmosphereValues[UserData::ATMOPT_ATMOSPHERE_STRENGTH] == 0 &&
          user.atmosphereValues[UserData::ATMOPT_VHS_STRENGTH] == 0 &&
          !System::IniConf::GfxAtmosphereFx.Get<bool>() &&
          !System::IniConf::GfxHorizonFogEnable.Get<bool>() &&
          !System::IniConf::GfxHorizonDarkEnable.Get<bool>(),
          "Vanilla graphic profile turns off atmosphere, fog, dark and VHS passes");
    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
