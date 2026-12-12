// Pure Workshop upgrade rules: limits, multipliers and costs.
#include "game/workshop_rules.h"
#include <cmath>
#include <cstdio>
#undef main

int main()
{
    using namespace Workshop;
    int checks = 0, failures = 0;
    auto check = [&](bool ok, const char *label) {
        ++checks;
        if (!ok) { ++failures; std::printf("FAIL %s\n", label); }
    };
    check(std::fabs(Multiplier(3) - 1.24) < 1e-9, "three levels give +24%");
    check(Multiplier(0) == 1.0 && std::fabs(Multiplier(9) - 1.24) < 1e-9 && Multiplier(-2) == 1.0, "multiplier level is clamped to 0..3");
    check(ShieldValue(98, 3) == 99, "upgraded shield is capped at 99");
    check(ShieldValue(100, 3) == 100, "a base shield above 99 stays as authored");
    check(ShieldValue(40, 2) == 42, "shield scales by level");
    check(ShieldValue(0, 3) == 3, "defense adds shield from zero");
    check(DeployLimit(5, 1) == 15 && DeployLimit(5, 2) == 25, "deploy levels add ten units each");
    check(DeployLimit(5, 3) == 0, "third deploy upgrade removes the limit");
    check(DeployLimit(0, 4) == 0, "an unlimited unit stays unlimited");
    check(DeployLimit(5, 0) == 5, "deploy level 0 keeps the authored limit");
    check(PlacementLimit(1, 3) == 4 && PlacementLimit(1, 9) == 4, "placements add one per level up to three");
    check(PlacementLimit(0, 3) == 0, "no placement limit stays unlimited");
    check(UpgradeCost(-1, false, 175, 4.25, 1.0) == 744, "automatic price uses the unrounded base score");
    check(UpgradeCost(-1, false, 200, 3.25, 1.5) == 975, "global multiplier changes automatic price");
    check(UpgradeCost(0, true, 250, 9.0, 3.0) == 0, "an explicit free upgrade wins");
    check(UpgradeCost(200, true, 250, 9.0, 3.0) == 200, "explicit prices bypass the global multiplier");
    check(ParseCostMultiplier("1.25") == 1.25 && ParseCostMultiplier("0") == 0.0 &&
          ParseCostMultiplier("-1") == 1.0 && ParseCostMultiplier("1.5x") == 1.0 &&
          ParseCostMultiplier("NaN") == 1.0, "valid and malformed INI multipliers");
    check(LegacyLevelCost(625, 3) == 1875, "old level pricing is retained for refunds");
    check(MaxLevel(Stat::Radar) == 3 && MaxLevel(Stat::Attack) == 3 && MaxLevel(Stat::Deploy) == 3 && MaxLevel(Stat::Placements) == 3, "stat maxima");
    VehicleLevels v;
    check(v.v[0] == 0 && v.v.size() == 7, "vehicle levels default to zero");
    check(v.Used() == 0 && v.Left() == MaxUpgrades && MaxUpgrades == 10, "a fresh vehicle has all ten upgrades left");
    v.Set(Stat::Attack, 3); v.Set(Stat::Defense, 3); v.Set(Stat::Radar, 2); v.Set(Stat::Deploy, 4);
    check(v.Used() == 11 && v.Left() == 0, "upgrades left never go below zero");
    v.Set(Stat::Radar, 0); v.Set(Stat::Defense, 0); v.Set(Stat::Placements, 5);
    check(v.Used() == 6 && v.Left() == 4, "building-only stats do not use vehicle upgrades");
    VehicleLevels parent, gun;
    parent.Set(Stat::Attack, 2); gun.Set(Stat::Attack, 2); gun.Set(Stat::Defense, 1);
    auto joined = CombineHostGunLevels(parent, gun);
    check(joined.Get(Stat::Attack)==3 && joined.Get(Stat::Defense)==1, "host and gun share capped effects");
    check(gun.Used()==3 && parent.Used()==2, "host and gun keep independent budgets");
    BuildingLevels b;
    check(b.power == 0 && b.placements == 0 && !b.Any(), "building levels default to zero");
    b.Set(Stat::Placements, 9);
    check(b.placements == 3 && b.Get(Stat::Placements) == 3 && b.Any(), "placements level is clamped to three");
    check(PowerValue(100, 3) == 124 && PowerValue(250, 1) == 255, "Power applies engine cap");
    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
