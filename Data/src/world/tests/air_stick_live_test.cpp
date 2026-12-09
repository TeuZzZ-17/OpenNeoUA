// Live data probe: the modernized Air_Stick (vehicle 47) and its electric plate (weapon 73) with
// the homing, chain-jumping micro bolts (weapon 74) parse from the shipped scripts as designed,
// and every model and collision file they name exists.
#include "game/yw.h"
#include "common/env.h"
#include <cmath>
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

bool Exists(const std::string &path)
{
    FILE *file = path.empty() ? nullptr : std::fopen(path.c_str(), "rb");
    if ( file )
        std::fclose(file);
    return file != nullptr;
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

    if ( !world.LoadProtosScript("data:scripts/Startup.cfg") )
    {
        std::printf("FAIL live Startup.cfg parsed\n");
        return 1;
    }

    const auto &stick = world.GetVhclProtos()[47];
    Check(stick.name == "Air Stick" && stick.weapon == 73, "Air_Stick fires weapon 73");
    Check(stick.production_cost == 450 && std::fabs(stick.building_time - 4.5f) < 1e-4f,
          "Air_Stick costs 450 and builds in 4.5 s");
    Check(stick.max_active_at_once == 5, "Air_Stick is limited to 5 active units");
    Check(Exists(stick.collision_shape),
          "Air_Stick collision file exists");

    const auto &plate = world.GetWeaponsProtos()[73];
    Check(plate.name == "Bolt Relay" && plate.energy == 10000, "plate does 100 (10000 energy)");
    const auto &cl = plate.cluster;
    Check(cl.IsActive() && cl.weapon_id == 74 && cl.count == 3 && cl.count_max == 3,
          "plate bursts into 3 children of weapon 74");
    Check(cl.target_radius == 2000.0f && cl.trigger_time == 0, "burst on any detonation with 2000 target radius");
    Check(cl.horizontal_angle_set && cl.horizontal_angle_min == 0.0f && cl.horizontal_angle_max == 360.0f &&
          cl.vertical_angle_set && cl.vertical_angle_min == -90.0f && cl.vertical_angle_max == 90.0f,
          "children fan out in every direction");
    Check(plate.start_speed >= 500.0f && plate.life_time * plate.start_speed / 1000.0 >= 700.0,
          "plate reaches far before the life-time burst");
    Check(Exists(plate.visual_base.normal) && Exists(plate.collision_shape),
          "plate BASE and collision exist");

    const auto &bolt = world.GetWeaponsProtos()[74];
    Check(bolt.name == "Microbolt" && bolt.energy == 3000, "micro bolt does 30 (3000 energy)");
    Check((bolt._weaponFlags & World::TWeapProto::WEAPON_FLAG_TARGETED) != 0, "micro bolt is a targeted missile");
    Check(bolt.chain.allow && bolt.chain.max_jumps == 2 && bolt.chain.radius == 2000.0f &&
          bolt.chain.jump_delay == 150,
          "micro bolt jumps up to 2 times within 2000");
    Check(bolt.life_time * bolt.start_speed / 1000.0 >= 1500.0, "micro bolt can chase across 2000 units");
    Check(Exists(bolt.visual_base.normal) && Exists(bolt.collision_shape),
          "micro bolt BASE and collision exist");
    // Turn radius at top speed: 6*force/airconst world units per second over (airconst/mass + homing_force)
    // radians per second. A bolt that cannot turn inside a unit's size circles it instead of hitting it.
    {
        const double topSpeed = 6.0 * bolt.force / bolt.airconst;
        const double turnRate = bolt.airconst / bolt.mass + bolt.homing_force;
        std::printf("micro bolt turn radius %.0f\n", topSpeed / turnRate);
        Check(bolt.force > 0 && bolt.airconst > 0 && bolt.mass > 0 && topSpeed / turnRate <= 160.0,
              "micro bolt turns tight enough to hit a unit instead of circling it");
    }

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
