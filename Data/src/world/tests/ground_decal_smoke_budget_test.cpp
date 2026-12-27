// Per-frame draw budget of ground decal smoke (gfx.ground_decal_effect_draw_limit).
#include <cstdio>
#include <limits>

#include "world/grounddecal_smoke.h"

namespace GDS = World::GroundDecalSmoke;

static int failures = 0;

static void Check(bool ok, const char *what)
{
    if ( !ok )
    {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

int main()
{
    const float all = std::numeric_limits<float>::max();

    std::vector<float> distances = {500.0f, 100.0f, 400.0f, 200.0f, 300.0f};
    Check(GDS::DrawRange(distances, 3) == 300.0f, "range reaches the third nearest");
    Check(GDS::DrawRange(distances, 5) == all, "within the budget everything is drawn");
    Check(GDS::DrawRange(distances, (size_t)std::numeric_limits<int32_t>::max()) == all, "no_limit draws everything");
    Check(GDS::DrawRange(distances, 0) == 0.0f, "0 draws nothing");
    std::vector<float> none;
    Check(GDS::DrawRange(none, 4) == all, "no smoke, no range");

    Check(GDS::DrawRangeFade(5000.0f, all) == 1.0f, "no range, no fade");
    Check(GDS::DrawRangeFade(100.0f, 1000.0f) == 1.0f, "near smoke is untouched");
    Check(GDS::DrawRangeFade(900.0f, 1000.0f) == 0.5f, "outer edge fades");
    Check(GDS::DrawRangeFade(1000.0f, 1000.0f) == 0.0f, "nothing at the range");
    Check(GDS::DrawRangeFade(10.0f, 0.0f) == 0.0f, "range 0 hides everything");

    if ( !failures )
        std::printf("ground decal smoke budget: OK\n");
    return failures ? 1 : 0;
}
