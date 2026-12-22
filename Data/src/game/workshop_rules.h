// Workshop upgrade rules: level limits, multipliers and Plasma costs.
#ifndef GAME_WORKSHOP_RULES_H_INCLUDED
#define GAME_WORKSHOP_RULES_H_INCLUDED

#include <array>
#include <algorithm>
#include <cstdint>
#include <string>

class NC_STACK_ypabact;

// Pure Workshop upgrade rules (Plasma single-player only): level limits, multipliers and costs.
namespace Workshop
{
enum class Stat { Attack, Defense, Speed, Radar, Deploy, Placements, Power, Count };

// Upgrades a single vehicle can receive in total, summed over all its stats.
constexpr int MaxUpgrades = 10;

int MaxLevel(Stat s);
int ClampLevel(Stat s, int level);
double Multiplier(int level);               // 1 + 0.08 * level, level clamped to 0..3
int ShieldValue(int base, int level);       // +1 percentage point per level, capped at 99
int DeployLimit(int base, int level);       // third purchase removes the limit
int PlacementLimit(int base, int level);
int PowerValue(int base, int level);
int64_t UpgradeCost(int64_t authoredCost, bool defined, double baseCost, double baseScore, double multiplier);
int64_t LegacyLevelCost(int64_t basePrice, int level);
double ParseCostMultiplier(const std::string &text);
bool ParseCost(const std::string &value, int64_t *out);            // non-negative integer cost; false = invalid

// Vehicle levels indexed by Stat (Placements unused): units, Host Stations and guns.
struct VehicleLevels
{
    std::array<uint8_t, static_cast<size_t>(Stat::Count)> v{};
    int Get(Stat s) const { return v[static_cast<int>(s)]; }
    void Set(Stat s, int level) { v[static_cast<int>(s)] = static_cast<uint8_t>(ClampLevel(s, level)); }
    bool Any() const { for (uint8_t l : v) if (l) return true; return false; }
    // Upgrades bought so far: every vehicle stat (the building-only ones never count).
    int Used() const
    {
        int n = 0;
        for (size_t i = 0; i < v.size(); ++i)
            if (i != static_cast<size_t>(Stat::Placements) && i != static_cast<size_t>(Stat::Power))
                n += v[i];
        return n;
    }
    int Left() const { return Used() >= MaxUpgrades ? 0 : MaxUpgrades - Used(); }
};

// Host guns have their own purchased levels; inherited and individual effects share the level-3 cap.
VehicleLevels CombineHostGunLevels(const VehicleLevels &parent, const VehicleLevels &gun);

struct BuildingLevels
{
    uint8_t defense = 0, radar = 0, placements = 0, attack = 0, power = 0;
    int Get(Stat s) const;
    void Set(Stat s, int level);
    int Used() const { return attack + defense + placements + std::max(radar, power); }
    int Left() const { return Used() >= MaxUpgrades ? 0 : MaxUpgrades - Used(); }
    bool Any() const { return Used() != 0; }
    VehicleLevels GunLevels() const;
};

void ApplyCombatLevels(NC_STACK_ypabact &unit, const VehicleLevels &levels);
}

#endif
