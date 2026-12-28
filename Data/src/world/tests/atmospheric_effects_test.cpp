#include "game/yw.h"
#include "world/parsers.h"
#undef main

struct WeatherWorld : NC_STACK_ypaworld
{
    int rays = 0;
    void ypaworld_func136(ypaworld_arg136 *ray) override
    {
        ++rays;
        ray->isect = true;
        ray->isectPos = vec3d(ray->stPos.x, 0, ray->stPos.z);
    }
};

int main()
{
    std::map<int32_t, World::TAtmosphericFXProfile> fields, effects;
    ScriptParser::HandlersList handlers{new World::Parsers::AtmosphericFXProfileParser(&fields, &effects)};
    if (!ScriptParser::ParseStringList({
        "new_field 3", "vp = 7", "count = 600", "end",
        "new_atmospheric_effect 3", "weather = rain", "count = 9000", "3ds = rain.3ds",
        "spawn_radius_xyz = 140|80|140", "velocity_xyz = 5|80|1", "gust = 4", "end",
        "new_atmospheric_effect 4", "weather = invalid", "count = 20", "vp = 1", "end",
        "new_atmospheric_effect 5", "loop_sound = sounds/test.wav", "end",
        "new_atmospheric_effect 6", "weather = sand", "count = 0", "end"
    }, handlers, ScriptParser::FLAG_NO_SCOPE_SKIP))
        return 1;
    if (fields.size() != 1 || fields.at(3).count != 512 || effects.size() != 2 ||
        effects.at(3).count != 8192 || effects.at(3).gust != 2 || !effects.at(5).valid)
        return 2;
    WeatherWorld world;
    TLevelDescription level;
    auto readLevel = [&](const Engine::StringList &lines) {
        ScriptParser::HandlersList parsers{new World::Parsers::LevelDataParser(&world, &level)};
        return ScriptParser::ParseStringList(lines, parsers, ScriptParser::FLAG_NO_SCOPE_SKIP);
    };
    if (!readLevel({"begin_level", "atmospheric_effect_id = 3", "end"}) || level.AtmosphericEffectId != 3 ||
        !readLevel({"begin_level", "end"}) || level.AtmosphericEffectId != -1 ||
        !readLevel({"begin_level", "atmospheric_effect_id = 3bad", "end"}) || level.AtmosphericEffectId != -1)
        return 3;

    // Rain on a flat roof. Re-rendering a paused frame must not advance the drops.
    auto &profile = effects.at(3);
    profile.count = 512;
    const vec3d camera(1000, -30, -1000);
    int splashes = 0;
    for (int time = 0; time <= 3200; time += 16)
    {
        world.rays = 0;
        world._weather.Step(world, profile, camera, time);
        if (world.rays > (time ? 24 : 96))
            return 4;
        for (const auto &p : world._weather.particles)
        {
            if (std::abs(p.position.x - camera.x) > 140.001 || std::abs(p.position.z - camera.z) > 140.001 ||
                std::abs(p.position.y - camera.y) > 80.001 || !std::isfinite(p.position.y))
                return 5;
            splashes += p.splash > 0;
        }
    }
    const auto position = world._weather.particles.front().position;
    world._weather.Step(world, profile, camera, 3200);
    if (!splashes || (world._weather.particles.front().position - position).length() != 0)
        return 6;

    for (const auto kind : {"wind", "spores"})
    {
        if (!ScriptParser::ParseStringList({"new_atmospheric_effect 7", std::string("weather = ") + kind,
            "vp = 1", "count = 128", "spawn_radius_xyz = 100|80|100", "velocity_xyz = 3|110|4", "end"},
            handlers, ScriptParser::FLAG_NO_SCOPE_SKIP) || effects.at(7).weather == World::Weather::None)
            return 11;
        world.ClearAtmosphericFXRuntime();
        for (int time = 0; time < 1700; time += 17)
            world._weather.Step(world, effects.at(7), camera, time);
    }

    // A SuperItem activates after the viewer crosses the expanding wave.
    ScriptParser::HandlersList items{new World::Parsers::SuperItemProfileParser(&world._superItemDefs)};
    if (!ScriptParser::ParseStringList({"new_superitem 1", "fallout_atmospheric_effect_id = 1", "end"}, items, 0) ||
        world._superItemDefs.at(1).fallout_atmospheric_effect_id != 1)
        return 7;
    world._levelInfo.SuperItems.resize(1);
    auto &item = world._levelInfo.SuperItems[0];
    item.CellId = Common::Point(1,1);
    item.State = TMapSuperItem::STATE_TRIGGED;
    item.Type = TMapSuperItem::TYPE_BOMB;
    item.CustomProfileIndex = 0;
    item.CurrentRadius = 100;
    world._superItemProfiles.resize(1);
    world._superItemProfiles[0].valid = true;
    world._superItemFalloutAtmosphericFXProfiles.resize(1);
    world._superItemFalloutAtmosphericFXProfiles[0].valid = true;
    world._viewerPosition = World::SectorIDToCenterPos3(item.CellId) + vec3d(300,0,0);
    world.UpdateSuperItemFalloutAtmosphericFX();
    if (world._superItemFalloutActive.at(0))
        return 8;
    item.CurrentRadius = 500;
    world.UpdateSuperItemFalloutAtmosphericFX();
    if (!world._superItemFalloutActive.at(0))
        return 9;
    world.ClearAtmosphericFXRuntime();
    if (!world._weather.particles.empty() || !world._weather.surfaces.empty())
        return 10;
    std::printf("Profiles, levels, fallout, recycling, pause and cleanup OK. Splash frames: %d\n", splashes);
    return 0;
}
