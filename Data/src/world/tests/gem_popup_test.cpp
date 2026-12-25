// Checks when the classic GEM popup is visible: vanilla 10 s lifetime and
// vehicle/weapon/building selection.
#include "game/yw.h"
#include "system/inivals.h"
#include "../parsers.h"
#include "locale/strid.h"
#include <cstdio>
#undef main
int main()
{
    int checks = 0, failures = 0;
    auto check = [&](bool ok, const char *what) { ++checks; if (!ok) { ++failures; std::printf("FAIL %s\n", what); } };

    // Data/Locale/OpenNeoUA.lng names these strings by number: a new entry goes at the end.
    check(Locale::OUA_RETRO_CURSORS == 3195, "locale ids already in OpenNeoUA.lng stay put");
    check(Locale::OUA_GEM_NEW_ABILITY == 3203, "New ability has its own locale id");

    NC_STACK_ypaworld world;
    world._vhclProtos.resize(4);
    world._vhclProtos[2].weapon = 3;

    int32_t vehicle = -1;

    world._upgradeId = 0;
    world._upgradeTimeStamp = 1000;
    world._upgradeVehicleId = 1;
    world._upgradeWeaponId = 0;
    world._upgradeBuildId = 0;

    world._timeStamp = 10999;
    check(world.IsGemPopupVisible(&vehicle) && vehicle == 1, "vehicle popup visible inside the vanilla 10000 ms");
    world._timeStamp = 11000;
    check(!world.IsGemPopupVisible(), "popup hidden after 10000 ms");

    world._timeStamp = 2000;
    world._upgradeId = -1;
    check(!world.IsGemPopupVisible(), "no popup without an unlocked GEM");
    world._upgradeId = 0;

    world._upgradeVehicleId = 0;
    check(!world.IsGemPopupVisible(), "nothing to show");

    world._upgradeWeaponId = 3;
    check(world.IsGemPopupVisible(&vehicle) && vehicle == 2, "weapon GEM shows the vehicle that fires it");
    world._upgradeWeaponId = 9;
    check(!world.IsGemPopupVisible(), "weapon without a vehicle");

    world._upgradeWeaponId = 0;
    world._upgradeBuildId = 5;
    check(world.IsGemPopupVisible(&vehicle) && vehicle == 0, "building GEM visible without vehicle");
    world._upgradeBuildId = 0;
    world._upgradeAbilityId = 2;
    check(world.IsGemPopupVisible(&vehicle) && vehicle == 0, "ability GEM visible without vehicle");
    world._upgradeAbilityId = 0;
    check(!world.IsGemPopupVisible(), "nothing to show again");

    // Popup anchor: vanilla -0.5 by default, valid values are clamped, invalid ones keep the default.
    check(world.GetGemPopupY() == -0.5f, "default popup position is vanilla");
    System::IniConf::GameGemUnlockPopupY.Value = std::string("-0.04");
    check(world.GetGemPopupY() == -0.04f, "authored popup position");
    System::IniConf::GameGemUnlockPopupY.Value = std::string("7");
    check(world.GetGemPopupY() == 1.0f, "popup position is clamped");
    System::IniConf::GameGemUnlockPopupY.Value = std::string("abc");
    check(world.GetGemPopupY() == -0.5f, "invalid popup position keeps vanilla");
    System::IniConf::GameGemUnlockPopupY.Value = std::string("-0.5");

    // Only a GEM that raises max_active_at_once marks its vehicle (its popup row blinks).
    {
        NC_STACK_ypaworld w2;
        w2._vhclProtos.resize(3);
        ScriptParser::HandlersList handlers;
        handlers += new World::Parsers::VhclProtoParser(&w2);
        const bool parsed = ScriptParser::ParseStringList(
            Engine::StringList{"new_vehicle 1", "max_active_at_once = 5", "end",
                               "modify_vehicle 1", "add_energy = 100", "end"},
            handlers, ScriptParser::FLAG_NO_SCOPE_SKIP);
        check(parsed && w2._upgradeMaxActiveVehicleId == 0, "other upgrades do not mark the limit");
        ScriptParser::ParseStringList(
            Engine::StringList{"modify_vehicle 1", "add_max_active_at_once = 2", "end"},
            handlers, ScriptParser::FLAG_NO_SCOPE_SKIP);
        check(w2._upgradeMaxActiveVehicleId == 1 && w2._vhclProtos[1].max_active_at_once == 7,
              "limit upgrade marks the vehicle");
    }

    // GEM actions: modify_ability gives or removes an existing special ability.
    {
        NC_STACK_ypaworld w3;
        auto parse = [&](const Engine::StringList &lines) {
            ScriptParser::HandlersList handlers{new World::Parsers::SpecialAbilityProfileParser(&w3._specialAbilityDefs)};
            return ScriptParser::ParseStringList(lines, handlers, ScriptParser::FLAG_NO_SCOPE_SKIP);
        };
        check(parse({"new_ability 2", "name = Laser_Storm", "energy_cost = 700", "enable = 3", "end"}),
              "ability parses");
        const auto &ability = w3._specialAbilityDefs[2];
        check(ability.DisplayName() == "Laser Storm", "display name without underscores");
        check(ability.enable_mask == (1u << 3), "enabled for its own faction");
        check(parse({"modify_ability 2", "enable = 1", "end"}), "GEM action parses");
        check(ability.enable_mask == ((1u << 3) | (1u << 1)) && ability.energy_cost == 700,
              "a GEM adds a faction and keeps everything else");
        check(parse({"modify_ability 2", "disable = 3", "end"}) && ability.enable_mask == (1u << 1),
              "a GEM can take it away");
        check(parse({"modify_ability 9", "enable = 1", "end", "modify_ability 0", "enable = 1", "end",
                     "modify_ability 2", "enable = nobody", "end"}),
              "unknown ability, id or faction never stop the script");
        check(w3._specialAbilityDefs.size() == 1 && ability.enable_mask == (1u << 1),
              "unknown ability, id or faction change nothing");
    }

    // The debriefing record keeps its old size: the ability uses the former padding byte.
    {
        World::History::Upgrade upgrade(1, 2, 1, 0, 0, 0, 0, 6);
        check(upgrade.lastAbility == 6 && World::History::Upgrade(1, 2, 1, 0, 0, 0, 0).lastAbility == 0,
              "history remembers the ability");
    }

    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
