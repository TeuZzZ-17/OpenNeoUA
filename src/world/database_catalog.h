#ifndef WORLD_DATABASE_CATALOG_H
#define WORLD_DATABASE_CATALOG_H

#include <string>
#include <array>
#include <cstdint>
#include <vector>
#include <utility>
#include <memory>
#include <map>

class NC_STACK_ypaworld;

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
    Health,
    Speed
};

struct Rating
{
    Metric kind;
    double value;
    int blocks;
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
    int radarPower = 0;
    int score = 0;
    // Duel kill rate, duel survival time, mobility and active support.
    std::array<double,4> quality{};
    std::vector<std::pair<std::string, int>> versus;
    std::vector<Rating> ratings;
    std::vector<int> weapons;
};

class Catalog
{
public:
    void Build(NC_STACK_ypaworld &world);
    const std::vector<int> &Entries(int category) const;
    Card Describe(const NC_STACK_ypaworld &world, int category, int id) const;

private:
    // blocks: Attack, Energy, Speed ranked within the page; -1 = not ranked.
    struct Result { std::array<double,4> quality{}; int score = 1; std::array<int,3> blocks{{-1,-1,-1}}; };
    std::vector<int> entries_[3];
    std::map<int, Result> results_[3];
};
}
}

#endif
