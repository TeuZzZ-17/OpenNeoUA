// Player Control bonuses: configurable shot_time/salve_delay reduction and explicit shot_time_user override.
#include "system/inivals.h"
#include "world/protos.h"
#include <cstdio>
#include <string>

int main()
{
    int checks = 0, failures = 0;
    auto check = [&](bool ok, const char *label) {
        ++checks;
        if (!ok) { ++failures; std::printf("FAIL %s\n", label); }
    };

    World::TWeapProto weapon;
    weapon.shot_time = 1000;
    weapon.shot_time_user = -1;
    weapon.salve_delay = 2000;

    check(weapon.ShotTime(true) == 800, "default shot_time bonus is 20%");
    check(weapon.ShotTime(false) == 1000, "AI shot_time is unchanged");
    check(weapon.SalveDelay(true) == 1600, "default salve_delay bonus is 20%");
    check(weapon.SalveDelay(false) == 2000, "AI salve_delay is unchanged");

    weapon.shot_time_user = 400;
    check(weapon.ShotTime(true) == 400, "explicit shot_time_user overrides the bonus");
    weapon.shot_time_user = 0;
    check(weapon.ShotTime(true) == 0, "explicit zero shot_time_user is kept");

    System::IniConf::GamePlayerControlShotTimeBonus.Value = std::string("30%");
    System::IniConf::GamePlayerControlSalveDelayBonus.Value = std::string("10%");
    weapon.shot_time_user = -1;
    check(World::PlayerControlShotTimeBonusPercent() == 30, "shot_time key is read");
    check(World::PlayerControlSalveDelayBonusPercent() == 10, "salve_delay key is read independently");
    check(weapon.ShotTime(true) == 700, "configured shot_time bonus applies");
    check(weapon.SalveDelay(true) == 1800, "configured salve_delay bonus applies");
    weapon.shot_time_user = 400;
    check(weapon.ShotTime(true) == 400, "shot_time_user still overrides a configured bonus");

    System::IniConf::GamePlayerControlShotTimeBonus.Value = std::string("0%");
    System::IniConf::GamePlayerControlSalveDelayBonus.Value = std::string("0%");
    weapon.shot_time_user = -1;
    check(weapon.ShotTime(true) == 1000 && weapon.SalveDelay(true) == 2000, "zero disables both bonuses");

    System::IniConf::GamePlayerControlShotTimeBonus.Value = std::string("invalid");
    System::IniConf::GamePlayerControlSalveDelayBonus.Value = std::string("-10%");
    check(weapon.ShotTime(true) == 800 && weapon.SalveDelay(true) == 1600, "invalid values fall back to 20%");

    System::IniConf::GamePlayerControlShotTimeBonus.Value = std::string("150%");
    check(World::PlayerControlShotTimeBonusPercent() == 100, "values above 100% clamp");
    check(weapon.ShotTime(true) == 0, "100% reduction reaches zero interval");

    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
