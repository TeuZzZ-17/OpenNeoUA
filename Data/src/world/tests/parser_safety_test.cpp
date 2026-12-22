// Damaged or hostile scripts must be reported, never crash the parser or touch other prototypes.
#include <bits/stdc++.h>
#define protected public
#define private public
#include "game/yw.h"
#include "game/yw_internal.h"
#include "world/parsers.h"
#undef protected
#undef private
#undef main

namespace
{
int checks = 0, failures = 0;

void Check(bool ok, const std::string &label)
{
    ++checks;
    if ( !ok )
    {
        ++failures;
        std::printf("FAIL %s\n", label.c_str());
    }
}

struct WorldProbe : NC_STACK_ypaworld
{
    WorldProbe()
    {
        _vhclProtos.resize(8);
        _weaponProtos.resize(8);
        _buildProtos.resize(8);
        _roboProtos.resize(1);
    }
};

ScriptParser::HandlersList Handlers(WorldProbe &world)
{
    return {new World::Parsers::VhclProtoParser(&world), new World::Parsers::WeaponProtoParser(&world),
            new World::Parsers::BuildProtoParser(&world), new World::Parsers::LevelEnableParser(&world),
            new World::Parsers::LevelStatusParser(&world, false)};
}

bool Parse(WorldProbe &world, const Engine::StringList &lines)
{
    ScriptParser::HandlersList handlers = Handlers(world);
    return ScriptParser::ParseStringList(lines, handlers, ScriptParser::FLAG_NO_SCOPE_SKIP);
}
}

int main(int argc, char **argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    WorldProbe world;

    for (const char *scope : {"new_vehicle", "modify_vehicle", "new_weapon", "modify_weapon", "new_building", "modify_building"})
        for (const char *id : {"-1", "8", "70000"})
            Check(!Parse(world, {std::string(scope) + " " + id, "end"}), std::string(scope) + " refuses ID " + id);

    Check(Parse(world, {"new_vehicle 1", "model = tank", "enable = 1", "enable = 7", "enable = 34", "disable = -31", "end",
                        "new_weapon 1", "model = missile", "enable = 1", "enable = 7", "enable = 34", "disable = -31", "end",
                        "new_building 1", "model = kraftwerk", "enable = 1", "enable = 7", "enable = 34", "disable = -31", "end"}),
          "prototypes with a wrong faction number still load");
    Check(world._vhclProtos[1].disable_enable_bitmask == 130, "vehicle keeps only the legal factions");
    Check(world._weaponProtos[1].enable_mask == 130, "weapon keeps only the legal factions");
    Check(world._buildProtos[1].EnableMask == 130, "building keeps only the legal factions");

    Check(Parse(world, {"begin_enable 33", "vehicle = 2", "building = 2", "end"}), "begin_enable with a wrong faction is skipped");
    Check(world._vhclProtos[1].disable_enable_bitmask == 130 && world._vhclProtos[2].disable_enable_bitmask == 0,
          "wrong begin_enable leaves every vehicle alone");
    Check(Parse(world, {"begin_enable 7", "vehicle = 2", "building = 2", "end"}), "legal begin_enable loads");
    Check(world._vhclProtos[1].disable_enable_bitmask == 2 && world._vhclProtos[2].disable_enable_bitmask == 128,
          "legal begin_enable replaces the faction's list");

    for (const char *slot : {"-1", "2000000000"})
        Check(!Parse(world, {"modify_building 1", std::string("sbact_act = ") + slot, "sbact_vehicle = 3", "end"}),
              std::string("building gun slot refused: ") + slot);

    for (const char *id : {"-1", "8"})
        Check(!Parse(world, {"modify_building 1", "sbact_act = 0", std::string("sbact_vehicle = ") + id, "end"}),
              std::string("building gun vehicle refused: ") + id);
    Check(!Parse(world, {"modify_building 1", "sbact_vehicle = 3", "end"}), "a building block starts without a gun slot");

    Check(Parse(world, {"new_vehicle 4", "model = gun", "end"})
              && World::IsBuildingGunPrototype(world._vhclProtos, 4)
              && !World::IsBuildingGunPrototype(world._vhclProtos, 1)
              && !World::IsBuildingGunPrototype(world._vhclProtos, 0)
              && !World::IsBuildingGunPrototype(world._vhclProtos, -1)
              && !World::IsBuildingGunPrototype(world._vhclProtos, 8),
          "only gun prototypes can be mounted on a building");

    Check(Parse(world, {"new_vehicle 3", "model = robo", "robo_num_guns = 2", "robo_act_gun = 1", "robo_gun_type = 5",
                        "robo_act_gun = 9", "robo_gun_type = 6", "robo_act_gun = -4", "robo_gun_pos_x = 1", "end"}),
          "robo gun slots outside the list are ignored");

    world._globalMapRegions.MapRegions[8].Status = TMapRegionInfo::STATUS_ENABLED;
    for (const char *id : {"-1", "100000"})
        Check(Parse(world, {std::string("begin_levelstatus ") + id, "status = 3", "end"}), std::string("levelstatus skipped: ") + id);
    Check(Parse(world, {"begin_levelstatus 008", "status = 3", "end"}) && world._globalMapRegions.MapRegions[8].Status == 3,
          "legal levelstatus still applies");

    // Files: a zero byte at the start of a line and an include that calls itself.
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "openneoua_parser_safety";
    std::filesystem::create_directories(root);
    const std::string loop = (root / "loop.cfg").generic_string();
    std::ofstream(loop, std::ios::binary) << std::string("\0\n", 2) << "include " << loop << "\n";
    {
        ScriptParser::HandlersList handlers = Handlers(world);
        Check(!ScriptParser::ParseFile(loop, handlers, 0), "an include that calls itself ends with an error");
    }
    std::filesystem::remove(root / "loop.cfg");
    std::filesystem::remove(root);

    std::printf("parser_safety: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
