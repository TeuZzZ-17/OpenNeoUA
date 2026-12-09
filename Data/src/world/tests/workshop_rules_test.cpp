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
    check(std::fabs(Multiplier(3) - 1.15) < 1e-9, "three levels give +15%");
    check(Multiplier(0) == 1.0 && std::fabs(Multiplier(9) - 1.15) < 1e-9 && Multiplier(-2) == 1.0, "multiplier level is clamped to 0..3");
    check(ShieldValue(90, 3) == 99, "upgraded shield is capped at 99");
    check(ShieldValue(100, 3) == 100, "a base shield above 99 stays as authored");
    check(ShieldValue(40, 2) == 44, "shield scales by level");
    check(ShieldValue(0, 3) == 0, "no shield stays without shield");
    check(DeployLimit(5, 1) == 15 && DeployLimit(5, 8) == 85, "deploy levels add ten units each");
    check(DeployLimit(5, 9) == 0, "deploy level 9 removes the limit");
    check(DeployLimit(0, 4) == 0, "an unlimited unit stays unlimited");
    check(DeployLimit(5, 0) == 5, "deploy level 0 keeps the authored limit");
    check(PlacementLimit(2, 5) == 7 && PlacementLimit(2, 9) == 7, "placements add one per level up to five");
    check(PlacementLimit(0, 3) == 0, "no placement limit stays unlimited");
    check(UnitCost(-1, false, 4) == 400, "missing upgrade_cost uses 25 x score^2");
    check(UnitCost(-1, false, 0) == 25 && UnitCost(-1, false, 12) == 2500, "formula score is clamped to 1..10");
    check(UnitCost(0, true, 9) == 0, "upgrade_cost 0 is free");
    check(UnitCost(200, true, 9) == 200, "authored upgrade_cost wins");
    check(LevelCost(400, 3) == 1200, "level n costs N x n");
    check(MaxLevel(Stat::Radar) == 1 && MaxLevel(Stat::Attack) == 3 && MaxLevel(Stat::Deploy) == 9 && MaxLevel(Stat::Placements) == 5, "stat maxima");
    VehicleLevels v;
    check(v.v[0] == 0 && v.v.size() == 8, "vehicle levels default to zero");
    check(v.Used() == 0 && v.Left() == MaxUpgrades && MaxUpgrades == 10, "a fresh vehicle has all ten upgrades left");
    v.Set(Stat::Attack, 3); v.Set(Stat::Deploy, 9);
    check(v.Used() == 12 && v.Left() == 0, "upgrades left never go below zero");
    v.Set(Stat::Deploy, 4); v.Set(Stat::Placements, 5);
    check(v.Used() == 7 && v.Left() == 3, "building-only stats do not use vehicle upgrades");
    BuildingLevels b;
    check(b.energy == 0 && b.placements == 0 && !b.Any(), "building levels default to zero");
    b.Set(Stat::Placements, 9);
    check(b.placements == 5 && b.Get(Stat::Placements) == 5 && b.Any(), "placements level is clamped to five");
    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
