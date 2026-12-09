#ifndef GAME_WORKSHOP_RULES_H_INCLUDED
#define GAME_WORKSHOP_RULES_H_INCLUDED

#include <array>
#include <cstdint>
#include <string>

// Pure Workshop upgrade rules (Plasma single-player only): level limits, multipliers and costs.
namespace Workshop
{
enum class Stat { Attack, Defense, Energy, Speed, AttackSpeed, Radar, Deploy, Placements, Count };

// Upgrades a single vehicle can receive in total, summed over all its stats.
constexpr int MaxUpgrades = 10;

int MaxLevel(Stat s);
int ClampLevel(Stat s, int level);
double Multiplier(int level);               // 1 + 0.05 * level, level clamped to 0..3
int ShieldValue(int base, int level);       // min(99, round(base * mult)); a base above 99 stays as authored
int DeployLimit(int base, int level);       // base <= 0 -> base; level >= 9 -> 0 (unlimited); else base + 10 * level
int PlacementLimit(int base, int level);    // base <= 0 -> 0 (no limit); else base + level
int64_t UnitCost(int64_t upgradeCost, bool defined, int baseScore); // N: authored cost, or 25 * score^2
int64_t LevelCost(int64_t n, int nextLevel);                        // N * nextLevel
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
            if (i != static_cast<size_t>(Stat::Placements) && i != static_cast<size_t>(Stat::Count))
                n += v[i];
        return n;
    }
    int Left() const { return Used() >= MaxUpgrades ? 0 : MaxUpgrades - Used(); }
};

struct BuildingLevels
{
    uint8_t energy = 0, defense = 0, radar = 0, placements = 0;
    int Get(Stat s) const;
    void Set(Stat s, int level);
    bool Any() const { return energy || defense || radar || placements; }
};
}

#endif
