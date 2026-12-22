// Workshop upgrade rules: level limits, multipliers and Plasma costs.
#include "workshop_rules.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <locale>
#include <sstream>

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
    case Stat::Deploy: return 3;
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
    return 1.0 + 0.08 * Clamp(level, 0, 3);
}

int ShieldValue(int base, int level)
{
    if (base > 99)
        return base;
    return std::min(99, base + Clamp(level, 0, 3));
}

int DeployLimit(int base, int level)
{
    if (base <= 0)
        return base;
    level = ClampLevel(Stat::Deploy, level);
    return level == MaxLevel(Stat::Deploy) ? 0 :
        static_cast<int>(std::min<int64_t>(INT32_MAX, static_cast<int64_t>(base) + 10 * level));
}

int PlacementLimit(int base, int level)
{
    return base <= 0 ? 0 :
        static_cast<int>(std::min<int64_t>(INT32_MAX, static_cast<int64_t>(base) + ClampLevel(Stat::Placements, level)));
}

int PowerValue(int base, int level)
{
    if (level <= 0 || base <= 0 || base >= 255)
        return base;
    return std::min(255, std::max(base + Clamp(level, 0, 3), static_cast<int>(std::lround(base * Multiplier(level)))));
}

int64_t UpgradeCost(int64_t authoredCost, bool defined, double baseCost, double baseScore, double multiplier)
{
    if (defined && authoredCost >= 0)
        return authoredCost;
    if (!std::isfinite(multiplier) || multiplier < 0) multiplier = 1.0;
    if (multiplier == 0) return 0;
    if (!std::isfinite(baseScore)) baseScore = 0.5;
    if (!std::isfinite(baseCost)) baseCost = 1.0;
    const long double amount = static_cast<long double>(std::max(0.0, baseCost)) *
        std::max(0.5, std::min(baseScore, 10.0)) * multiplier;
    if (amount >= static_cast<long double>(std::numeric_limits<int64_t>::max()) - 0.5L)
        return std::numeric_limits<int64_t>::max();
    return std::max<int64_t>(1, static_cast<int64_t>(std::round(amount)));
}

double ParseCostMultiplier(const std::string &text)
{
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    double multiplier;
    if (!(input >> multiplier) || !std::isfinite(multiplier) || multiplier < 0)
        return 1.0;
    input >> std::ws;
    return input.eof() ? multiplier : 1.0;
}

int64_t LegacyLevelCost(int64_t n, int nextLevel)
{
    if (nextLevel <= 0 || n <= 0)
        return 0;
    return n > std::numeric_limits<int64_t>::max() / nextLevel ?
        std::numeric_limits<int64_t>::max() : n * nextLevel;
}

VehicleLevels CombineHostGunLevels(const VehicleLevels &parent, const VehicleLevels &gun)
{
    VehicleLevels combined;
    for (Stat s : {Stat::Attack, Stat::Defense, Stat::Radar})
        combined.Set(s, parent.Get(s) + gun.Get(s));
    return combined;
}

int BuildingLevels::Get(Stat s) const
{
    switch (s)
    {
    case Stat::Attack: return attack;
    case Stat::Power: return power;
    case Stat::Defense: return defense;
    case Stat::Radar: return std::max(radar, power);
    case Stat::Placements: return placements;
    default: return 0;
    }
}

void BuildingLevels::Set(Stat s, int level)
{
    const uint8_t l = static_cast<uint8_t>(ClampLevel(s, level));
    switch (s)
    {
    case Stat::Attack: attack = l; break;
    case Stat::Power: power = l; break;
    case Stat::Defense: defense = l; break;
    case Stat::Radar: radar = l; break;
    case Stat::Placements: placements = l; break;
    default: break;
    }
}

VehicleLevels BuildingLevels::GunLevels() const
{
    VehicleLevels levels;
    levels.Set(Stat::Attack, attack);
    levels.Set(Stat::Defense, defense);
    levels.Set(Stat::Radar, Get(Stat::Radar));
    return levels;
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
