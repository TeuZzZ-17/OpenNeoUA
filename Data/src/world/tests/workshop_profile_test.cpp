// Workshop profile keys: upgrade levels and owned buildings in user.txt.
#include "game/yw.h"
#include "game/yw_internal.h"
#include "common/env.h"
#include "common/utils.h"
#include "system/inivals.h"
#include "world/parsers.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <algorithm>
#undef main

using Workshop::Stat;

int main()
{
    int checks = 0, failures = 0;
    auto check = [&](bool ok, const char *label) {
        ++checks;
        if ( !ok ) { ++failures; std::printf("FAIL %s\n", label); }
    };
    const char *fixtureDir = std::getenv("OPENNEOUA_RANGE_TEST_DIR");
    if ( !fixtureDir ) fixtureDir = ".";
    FSMgr::iDir::setBaseDir("");
    Common::Env.SetPrefix("save", fixtureDir);

    NC_STACK_ypaworld world;
    world._vhclProtos.resize(60);
    world._buildProtos.resize(40);
    UserData shell;
    shell.remoteMode = true; // skip callsign.def
    world._GameShell = &shell;
    Common::Env.SetPrefix("save", fixtureDir);

    {
        ScriptParser::HandlersList handlers{new World::Parsers::UserParser(&world)};
        ScriptParser::ParseStringList({"new_user", "end"}, handlers, 0);
    }
    check(world._workshopVehicleLevels.empty() && world._workshopBuildingLevels.empty() && world.GetWorkshopBuildings().empty(),
          "profile without new keys gives empty maps");
    check(world.GetWorkshopHost() == NC_STACK_ypaworld::WorkshopResistanceHost, "profile without host equips the Resistance Host Station");
    check(world.GetVehicleLevels(12).Get(Stat::Attack) == 0, "missing id reads as level 0");

    {
        ScriptParser::HandlersList handlers{new World::Parsers::UserParser(&world)};
        ScriptParser::ParseStringList({"new_user",
            "workshop_upgrade = 12|3|1|0|2|1|1|9",
            "workshop_upgrade = 13|7",
            "workshop_upgrade = abc|1",
            "workshop_upgrade = 999|1",
            "workshop_building_upgrade = 32|1|0|1|5",
            "workshop_building = 32",
            "workshop_building = 77",
            "end"}, handlers, 0);
    }
    const auto l12 = world.GetVehicleLevels(12);
    check(l12.Get(Stat::Attack) == 3 && l12.Get(Stat::Defense) == 1 && l12.Get(Stat::Speed) == 2 &&
          l12.Get(Stat::Radar) == 1 && l12.Get(Stat::Deploy) == 3,
          "id 12 reads every field");
    const auto l13 = world.GetVehicleLevels(13);
    check(l13.Get(Stat::Attack) == 3 && !l13.Get(Stat::Defense) && !l13.Get(Stat::Deploy), "out of range level is clamped, missing fields are 0");
    check(world.GetPlasmaCurrencyBank() > 0, "discarded legacy purchases are refunded");
    check(world._workshopVehicleLevels.size() == 2, "invalid ids are ignored");
    const auto b32 = world.GetBuildingLevels(32);
    check(b32.power == 0 && b32.defense == 1 && b32.radar == 1 && b32.placements == 3, "building levels read");
    check(world.GetWorkshopBuildings().count(32) && !world.GetWorkshopBuildings().count(77), "owned building read, invalid id ignored");

    world._workshopVehicleLevels[14] = Workshop::VehicleLevels();
    auto file = uaOpenFileAlloc("save:workshop-profile.txt", "w");
    check(file != nullptr, "open disposable output");
    if ( !file ) return 1;
    yw_write_workshop(&world, file.get());
    file.reset();
    std::ifstream written(std::string(fixtureDir) + "/workshop-profile.txt");
    const std::string text((std::istreambuf_iterator<char>(written)), {});
    check(text.find("workshop_unit_v2 = 12|3|1|2|1|3") != std::string::npos, "vehicle levels written");
    check(text.find("workshop_unit_v2 = 13|3|0|0|0|0") != std::string::npos, "clamped levels written");
    check(text.find("workshop_unit_v2 = 14|") == std::string::npos, "all-zero entries omitted");
    check(text.find("workshop_building_v2 = 32|0|1|0|1|3") != std::string::npos, "building levels written");
    check(text.find("workshop_building = 32") != std::string::npos, "owned building written");

    {
        ScriptParser::HandlersList handlers{new World::Parsers::UserParser(&world)};
        ScriptParser::ParseStringList({"new_user", "end"}, handlers, 0);
    }
    check(world._workshopVehicleLevels.empty() && world.GetWorkshopBuildings().empty(), "new profile scope resets the workshop");
    // Ownership only grows: Resistance (owner 1) bits join the profile and survive a level reset.
    world._vhclProtos[7].Index = 7; world._vhclProtos[7].model_id = BACT_TYPES_TANK;
    world._vhclProtos[7].disable_enable_bitmask = 1 << 1;
    world._vhclProtos[8].Index = 8; world._vhclProtos[8].model_id = BACT_TYPES_TANK;
    world._vhclProtos[8].disable_enable_bitmask = 1 << 3;
    world._vhclProtos[NC_STACK_ypaworld::WorkshopResistanceHost].Index = NC_STACK_ypaworld::WorkshopResistanceHost; world._vhclProtos[NC_STACK_ypaworld::WorkshopResistanceHost].model_id = BACT_TYPES_ROBO;
    world._vhclProtos[57].Index = 57; world._vhclProtos[57].model_id = BACT_TYPES_ROBO;
    world._vhclProtos[57].disable_enable_bitmask = 1 << 1;
    world._buildProtos[32].Index = 32; world._buildProtos[32].EnableMask = 1 << 1;
    world.WorkshopCollectOwned();
    check(world.GetWorkshopOwned().count(7) && !world.GetWorkshopOwned().count(8), "vehicle enabled for the Resistance becomes owned");
    check(!world.GetWorkshopOwned().count(57), "Host Stations are not collected from enable bits");
    check(world.GetWorkshopBuildings().count(32), "enabled building becomes owned");
    world._vhclProtos[7].disable_enable_bitmask = 0; world._buildProtos[32].EnableMask = 0;
    world.WorkshopCollectOwned();
    check(world.GetWorkshopOwned().count(7) && world.GetWorkshopBuildings().count(32), "a later level with fewer enables never removes ownership");
    const auto owned = world.WorkshopOwnedVehicles();
    check(!owned.empty() && owned.front() == NC_STACK_ypaworld::WorkshopResistanceHost && std::count(owned.begin(), owned.end(), 7) == 1, "Resistance Host Station is always owned and listed first");
    std::remove((std::string(fixtureDir) + "/workshop-profile.txt").c_str());
    System::IniConf::GamePlasmaCurrencyEnable.Value = true;
    world._vhclProtos[7].disable_enable_bitmask = 1 << 1;
    std::string fixture = "save:workshop-load.txt";
    auto writeFixture = [&](const char *contents) {
        std::unique_ptr<FSMgr::FileHandle> output(uaOpenFileAlloc(fixture, "w"));
        if (!output)
            return false;
        output->puts(contents);
        return output->FlushAndClose();
    };
    const auto flags = World::SDF_USER | World::SDF_PROTO;
    check(writeFixture("new_user\nworkshop_version = 2\nworkshop_owned = 8\n"
                       "workshop_unit_v2 = 8|2|0|0|0|0\nend\n") &&
          world.ParseSettingsFile(fixture, flags) &&
          world.GetWorkshopOwned() == std::set<int>{8} &&
          world.GetVehicleLevels(8).Get(Stat::Attack) == 2,
          "versioned profile restores only saved ownership and keeps the upgrade levels");
    check(writeFixture("new_user\nend\n") && world.ParseSettingsFile(fixture, flags) &&
          world.GetWorkshopOwned().count(7),
          "unversioned profile still imports the old Resistance roster");
    std::remove((std::string(fixtureDir) + "/workshop-load.txt").c_str());
    fixture = "save:settings.tmp";
    check(writeFixture("new_user\nworkshop_version = 2\nworkshop_owned = 8\nend\n") &&
          world.LoadSettings("settings.tmp", "probe", flags, false, false) &&
          world.GetWorkshopOwned().count(7) && world.GetWorkshopOwned().count(8),
          "mission rollback merges recently unlocked units into the saved roster");
    std::remove((std::string(fixtureDir) + "/settings.tmp").c_str());
    System::IniConf::GamePlasmaCurrencyEnable.Reset();
    world._GameShell = nullptr;
    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
