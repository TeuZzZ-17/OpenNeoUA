#include "workshop_rules.h"
#include <algorithm>
#include <cmath>

namespace Workshop
{
namespace
{
int Clamp(int v, int lo, int hi) { return std::min(std::max(v, lo), hi); }
}

int MaxLevel(Stat s)
{
    switch (s)
    {
    case Stat::Radar: return 1;
    case Stat::Deploy: return 9;
    case Stat::Placements: return 5;
    case Stat::Count: return 0;
    default: return 3;
    }
}

int ClampLevel(Stat s, int level)
{
    return Clamp(level, 0, MaxLevel(s));
}

double Multiplier(int level)
{
    return 1.0 + 0.05 * Clamp(level, 0, 3);
}

int ShieldValue(int base, int level)
{
    if (base > 99)
        return base;
    return std::min(99, static_cast<int>(std::lround(base * Multiplier(level))));
}

double ProductionFactor(int level)
{
    return 1.0 - 0.05 * Clamp(level, 0, 3);
}

int DeployLimit(int base, int level)
{
    if (base <= 0)
        return base;
    level = Clamp(level, 0, 9);
    return level >= 9 ? 0 : base + 10 * level;
}

int PlacementLimit(int base, int level)
{
    return base <= 0 ? 0 : base + Clamp(level, 0, 5);
}

int64_t UnitCost(int64_t upgradeCost, bool defined, int baseScore)
{
    if (defined && upgradeCost >= 0)
        return upgradeCost;
    const int64_t score = Clamp(baseScore, 1, 10);
    return 25 * score * score;
}

int64_t LevelCost(int64_t n, int nextLevel)
{
    return n * std::max(nextLevel, 0);
}

int BuildingLevels::Get(Stat s) const
{
    switch (s)
    {
    case Stat::Energy: return energy;
    case Stat::Defense: return defense;
    case Stat::Radar: return radar;
    case Stat::Production: return production;
    case Stat::Placements: return placements;
    default: return 0;
    }
}

void BuildingLevels::Set(Stat s, int level)
{
    const uint8_t l = static_cast<uint8_t>(ClampLevel(s, level));
    switch (s)
    {
    case Stat::Energy: energy = l; break;
    case Stat::Defense: defense = l; break;
    case Stat::Radar: radar = l; break;
    case Stat::Production: production = l; break;
    case Stat::Placements: placements = l; break;
    default: break;
    }
}
}

namespace Workshop
{
bool ParseCost(const std::string &value, int64_t *out)
{
    if(value.empty()||value.find_first_not_of("0123456789")!=std::string::npos)
        return false;
    try { *out=std::stoll(value); }
    catch(const std::exception &) { return false; }
    return true;
}
}
