// Native probe: snd_/pal_/shk_<event>_fade_inout of the shipped scripts and the parser rules.
// Run from Data: python src/world/tests/run_native_probe.py src/world/tests/sound_fade_test.cpp
#include "game/yw.h"
#include "common/env.h"
#include <cstdio>
#undef main

namespace
{
int failures = 0;
int checks = 0;
int soundsSeen = 0;
int palSeen = 0;
int shkSeen = 0;

void Check(bool condition, const char *name)
{
    ++checks;
    if (!condition)
    {
        ++failures;
        std::printf("FAIL %s\n", name);
    }
}

// Every active package of an event must carry the shipped 150|300 fade.
void CheckEvent(const World::TVhclSound &fx, const char *owner, int id, int event)
{
    char label[160];
    if ( fx.MainSample.Name.size() && fx.MainSample.Name != "0" )
    {
        ++soundsSeen;
        std::snprintf(label, sizeof(label), "%s %d event %d snd fade", owner, id, event);
        Check(fx.fade_in == 20 && fx.fade_out == 100, label);
    }
    if ( fx.sndPrm.slot > 0 )
    {
        ++palSeen;
        std::snprintf(label, sizeof(label), "%s %d event %d pal fade", owner, id, event);
        Check(fx.sndPrm.fade_in == 150 && fx.sndPrm.fade_out == 300, label);
    }
    if ( fx.sndPrm_shk.IsActive() )
    {
        ++shkSeen;
        std::snprintf(label, sizeof(label), "%s %d event %d shk fade", owner, id, event);
        Check(fx.sndPrm_shk.fade_in == 150 && fx.sndPrm_shk.fade_out == 300, label);
    }
}
}

int main()
{
    FSMgr::iDir::setBaseDir(".");
    Common::Env.SetPrefix("data", "Data");
    Common::Env.SetPrefix("rsrc", "data:");
    Common::Env.SetPrefix("scripts", "data:scripts");

    NC_STACK_ypaworld world;
    world._vhclProtos.resize(256);
    world._weaponProtos.resize(256);
    world._buildProtos.resize(256);
    world._roboProtos.resize(1);

    const bool loaded = world.LoadProtosScript("data:scripts/Startup.cfg");
    Check(loaded, "live Startup.cfg parsed");
    if (loaded)
    {
        const auto &vehicles = world.GetVhclProtos();
        for (size_t id = 0; id < vehicles.size(); ++id)
            // Events 13+ (handbrake, pickup, zoom step) come from Nucleus/ini, not from fx keys.
            for (size_t event = 0; event < vehicles[id].sndFX.size() && event < 13; ++event)
                CheckEvent(vehicles[id].sndFX[event], "vehicle", (int)id, (int)event);

        const auto &weapons = world.GetWeaponsProtos();
        for (size_t id = 0; id < weapons.size(); ++id)
        {
            for (size_t event = 0; event < weapons[id].sndFXes.size(); ++event)
                CheckEvent(weapons[id].sndFXes[event], "weapon", (int)id, (int)event);
            if ( weapons[id].shk_launch_player.IsActive() )
            {
                ++shkSeen;
                Check(weapons[id].shk_launch_player.fade_in == 150 &&
                      weapons[id].shk_launch_player.fade_out == 300, "player launch shake fade");
            }
        }

        for (size_t id = 0; id < world._buildProtos.size(); ++id)
            if ( world._buildProtos[id].genesis_effects_defined )
                CheckEvent(world._buildProtos[id].GenesisFX, "building", (int)id, 3);

        std::printf("events with fade: snd %d, pal %d, shk %d\n", soundsSeen, palSeen, shkSeen);
        Check(soundsSeen > 100 && palSeen > 50 && shkSeen > 50, "the shipped scripts define many fades");
    }

    // Smart effect falloff curve checks: stronger power reaches farther, scale
    // scales reach proportionally, and the curve decays smoothly to 0.
    Check(World::ComputeSmartShakeFalloff(0.0f, 1.5f, 1.0f) == 1.0f, "smart shake full at origin");
    Check(World::ComputeSmartShakeFalloff(1200.0f, 1.5f, 1.0f) >
          World::ComputeSmartShakeFalloff(1200.0f, 0.5f, 1.0f), "stronger shake reaches farther");
    Check(World::ComputeSmartShakeFalloff(4500.0f, 1.5f, 1.0f) == 0.0f, "smart shake reaches 0 at max");
    Check(World::ComputeSmartShakeFalloff(4500.0f, 1.5f, 2.0f) > 0.0f, "smart scale extends shake reach");
    Check(World::ComputeSmartPalFalloff(1200.0f, 2.0f, 1.0f) > 0.2f, "smart pal visible at 1 sector");
    Check(World::ComputeSmartPalFalloff(600.0f, 0.5f, 1.0f) > 0.05f, "small smart pal stays visible nearby");
    Check(World::ComputeSmartSoundFalloff(2400.0f, 250.0f, 1.0f) >
          World::ComputeSmartSoundFalloff(2400.0f, 80.0f, 1.0f), "louder sound reaches farther");
    Check(World::ComputeSmartSoundFalloff(10000.0f, 220.0f, 1.0f) == 0.0f, "host station volume 220 stops well before map edge");
    const float hs2Sectors = std::min(127.0f, 220.0f * World::ComputeSmartSoundFalloff(2400.0f, 220.0f, 1.0f));
    Check(hs2Sectors >= 35.0f && hs2Sectors <= 70.0f, "host station volume 220 stays audible at 2 sectors");
    Check(World::ClampSmartLoopSoundVolume(220) == 220, "loop volume below the cap is untouched");
    Check(World::ClampSmartLoopSoundVolume(1000) == 250, "vanilla host station loop volume 1000 capped to 250");
    const float vanillaHsLoop = (float)World::ClampSmartLoopSoundVolume(1000);
    Check(World::ComputeSmartSoundFalloff(10000.0f, vanillaHsLoop, 1.0f) == 0.0f,
          "capped vanilla host station loop stops before 10000");
    Check(World::ComputeSmartMixLimiterGain(1.0f, 1.0f) == 1.0f, "single sound untouched by soft limiter");
    const float crowdedGain = World::ComputeSmartMixLimiterGain(6.0f, 6.0f);
    Check(crowdedGain > 0.8f && crowdedGain < 1.0f, "small crowd only lightly compressed by soft limiter");
    const float hugeGain = World::ComputeSmartMixLimiterGain(33.5f, 22.35f);
    Check(hugeGain >= 0.5f && hugeGain < 0.6f, "huge battle mix never drops below the soft limiter floor");
    const float atkGain = World::SmoothMixGain(1.0f, 0.5f, 0.025f);
    const float relGain = World::SmoothMixGain(0.5f, 1.0f, 0.025f);
    Check(atkGain < 0.75f && relGain < 0.6f, "mix smoothing attacks fast and releases smoothly");

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
