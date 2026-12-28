#pragma once

#include "world/protos.h"
#include <vector>

class NC_STACK_ypaworld;

namespace World
{
// Local visual state only. The gameplay clock drives both the wind and its loop.
struct WeatherSystem
{
    struct Particle
    {
        vec3d position, variation, velocity;
        float phase, size;
        float splash = 0;
        bool dust = false;
    };

    std::vector<Particle> particles;
    int32_t lastTime = -1;
    struct Surface
    {
        int x = 0, z = 0, stamp = -1;
        double height = 0;
    };
    std::vector<Surface> surfaces;
    std::vector<GFX::TMesh> batches;

    static double Wind(double seconds, float gust);
    void Step(NC_STACK_ypaworld &world, const TAtmosphericFXProfile &profile,
              const vec3d &camera, int32_t time);
};
}
