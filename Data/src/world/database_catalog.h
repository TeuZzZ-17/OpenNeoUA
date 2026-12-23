// Database/Workshop catalog: entries, unlock state and stats collected from the prototypes.
#ifndef WORLD_DATABASE_CATALOG_H
#define WORLD_DATABASE_CATALOG_H

#include <string>
#include <array>
#include <cstdint>
#include <vector>
#include <utility>
#include <memory>
#include <map>
#include "game/workshop_rules.h"
#include "world/workshop_rating.h"

class NC_STACK_ypaworld;
class NC_STACK_skeleton;

namespace World
{
namespace Database
{

enum Category
{
    Vehicle = 0,
    Weapon = 1,
    Building = 2
};

enum class Metric
{
    Attack,
    Defense,
    Agility,
    Radar,
    Power,
    Control
};

struct Rating
{
    Metric kind;
    int value = 0;
    int blocks = 0;
    int upgraded = 0; // Workshop blocks gained on top of the base blocks
    double precise = -1; // current rating before display rounding
    double basePrecise = -1;
};

// Workshop levels applied to a copy of the definitions (parent and mounted children).
struct Overlay
{
    std::map<int, Workshop::VehicleLevels> vehicles;
    std::map<int, Workshop::BuildingLevels> buildings;
};

struct Card
{
    bool valid = false;
    std::string name;
    std::string description;
    std::string className;
    uint32_t icon = 0;
    int64_t purchaseCost = -1;
    int productionCost = -1;
    int guns = 0;
    int healingPower = 0;
    int guardians = 0;
    int score = 0;
    int scoreUpgraded = 0; // Workshop score blocks gained on top of score
    bool scoreReady = false;
    bool hasOffense = false;
    int scoreValue = 0;
    double scoreExact = 0, scoreValueExact = 0;
    bool attackUpgradeable = false, radarUpgradeable = false, powerUpgradeable = false;
    // One purchase per runtime stat. True only when a further level improves an applicable rating.
    std::array<bool, static_cast<size_t>(Workshop::Stat::Count)> canImprove{};
    std::array<bool, StaticRating::AxisCount> canImproveAxis{};
    std::vector<std::pair<std::string, int>> versus;
    std::vector<Rating> ratings;
    std::vector<int> weapons;
    std::vector<NC_STACK_skeleton *> weaponWires;
};

// Shared label and case-insensitive ordering, with ID tie-break.
std::string EntryName(const NC_STACK_ypaworld &world, int category, int id);
bool EntryNameLess(const NC_STACK_ypaworld &world, int category, int a, int b);

class Catalog
{
public:
    void Build(NC_STACK_ypaworld &world);
    const std::vector<int> &Entries(int category) const;
    Card Describe(const NC_STACK_ypaworld &world, int category, int id, const Overlay *overlay = nullptr) const;
    double BaseScore(int category, int id) const;

private:
    struct Model;
    std::vector<int> entries_[3];
    std::shared_ptr<Model> model_;
};
}
}

#endif
