// Native probe: smart effect falloff and mix limiter rules.
// Run from Data: python src/world/tests/run_native_probe.py src/world/tests/sound_fade_test.cpp
#include "game/yw.h"
#include <algorithm>
#include <cstdio>
#undef main

namespace
{
int failures = 0;
int checks = 0;

void Check(bool condition, const char *name)
{
    ++checks;
    if (!condition)
    {
        ++failures;
        std::printf("FAIL %s\n", name);
    }
}
}

int main()
{
    // Smart effect falloff curve checks: stronger power reaches farther, scale
    // scales reach proportionally, and the curve decays smoothly to 0.
    Check(World::ComputeSmartShakeFalloff(0.0f, 1.5f, 1.0f) == 1.0f, "smart shake full at origin");
    Check(World::ComputeSmartShakeFalloff(1200.0f, 1.5f, 1.0f) >
          World::ComputeSmartShakeFalloff(1200.0f, 0.5f, 1.0f), "stronger shake reaches farther");
    Check(World::ComputeSmartShakeFalloff(4500.0f, 1.5f, 1.0f) == 0.0f, "smart shake reaches 0 at max");
    Check(World::ComputeSmartShakeFalloff(4500.0f, 1.5f, 2.0f) > 0.0f, "smart scale extends shake reach");
    // shk_*_mute keeps its vanilla role: a higher value makes the shake local.
    Check(World::ComputeSmartShakeMuteScale(0.02f) == 1.0f, "default mute keeps smart reach");
    Check(World::ComputeSmartShakeMuteScale(0.0f) == 1.0f, "no mute keeps smart reach");
    Check(World::ComputeSmartShakeFalloff(1000.0f, 4.0f, World::ComputeSmartShakeMuteScale(1.0f)) * 4.0f < 0.1f,
          "mute 1 explosion barely shakes at 1000");
    Check(World::ComputeSmartShakeFalloff(500.0f, 4.0f, World::ComputeSmartShakeMuteScale(1.0f)) * 4.0f > 0.4f,
          "mute 1 explosion still shakes nearby");
    Check(World::ComputeSmartShakeFalloff(2400.0f, 4.0f, World::ComputeSmartShakeMuteScale(0.02f)) * 4.0f > 1.0f,
          "big explosion still shakes 2 sectors away");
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
