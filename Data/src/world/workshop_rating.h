// Workshop static rating: combat and strategic estimate computed from the prototypes only.
#ifndef WORLD_WORKSHOP_RATING_H_INCLUDED
#define WORLD_WORKSHOP_RATING_H_INCLUDED

#include <array>
#include <map>
#include <vector>
#include "game/workshop_rules.h"

// A deterministic, asset-independent estimate of combat and strategic capability.
// This layer deliberately knows nothing about NC_STACK, SDL, SETs, AI or prices.
namespace World { namespace Database { namespace StaticRating {

enum Axis { Offense, Defense, Mobility, Radar, Power, Control, AxisCount };
using Values = std::array<double, AxisCount>;
// Ground/air mix is fixed rather than determined by the installed roster.
enum Target { Heli, Tank, Car, Plane, Glider, Zeppelin, Ufo, Cruiser, Host, Gun, TargetCount };
using Damage = std::array<double, TargetCount>;

struct Status
{
    int id = -1;
    double duration = 0, tick = 1, damage = 0, severity = 0; // seconds, energy per tick, fractional impairment
    int stacks = 1;
    bool hostAllowed = true;
    std::vector<int> deathSpawn{};
    double deathCount = 0;
    double hitShare = 1;
    bool blast = false;
    double shieldMalus = 0;
};
struct Weapon
{
    bool valid = false, suicide = false, laser = false, orbiter = false, artillery = false;
    double direct = 0, splash = 0; // intrinsic per-hit damage, never scaled by target class
    double directPush = 0, blastPush = 0, blastPushCoverage = 0; // nominal distances and nearby target share
    double energyScale = 1; // energy_all: real power against every target
    Damage reach{}; // expected fraction connecting in each reference scenario
    double interval = 0, rampInterval = 0, rampTime = 0, burstDelay = 0;
    int burstShots = 0;
    double baseDamage = 0, laserIncrement = 0, laserCap = 0;
    int cluster = -1, clusterGenerations = 0;
    double clusterCount = 0;
    bool clusterRetargets = false;
    bool clusterReplacesParent = false;
    int jumps = 0;
    double jumpMultiplier = 1, jumpRadius = 0, penetration = 0;
    double energyCost = 0; // explicit fraction of maximum HP per firing event
    std::vector<Status> effects;
};
struct Slot { int weapon = -1; double count = 1; };
struct Mount { int unit = -1; bool protects = false; bool hostGun = false; };
struct Unit
{
    bool valid = false, mobile = false, invulnerable = false, invisible = false;
    bool disposable = false, smart = false, host = false;
    double hp = 0, shield = 0, force = 0, mass = 0, drag = 0, turn = 0;
    double dodgeChance = 0, buffShotTimeMultiplier = 1;
    double verticalForceMult = 1;
    double damagedFraction = 0, damagedPrimary = 0, damagedMgun = 0;
    int radar = 0, power = 0;
    double powerCoverage = 0; // effective area factor; zero for no operational generator
    double deflectCharges = 0, deflectRecharge = 0, deflectThreshold = 0;
    std::vector<Slot> primary;
    double mgunDps = 0, mgunDamage = 0, mgunInterval = 0, mgunEnergyCost = 0;
    int radialWeapon = -1, orbiterWeapon = -1;
    bool radialAtDeath = false;
    double radialCount = 0, radialInterval = 0, orbiterCount = 0, orbiterStrikes = 0;
    double orbiterInterval = 0, orbiterMultiplier = 1;
    int orbiterStrikeMin = 0, orbiterStrikeMax = 0;
    double orbiterLaunchInterval = 0;
    bool deflectReturns = false;
    int deflectWeapon = -1;
    std::vector<Mount> mounts;
    std::vector<int> spawn, deathSpawn;
    double spawnCount = 0, spawnCap = 0, spawnInterval = 0, deathCount = 0;
    double deathDamage = 0, deathRadius = 0;
    double pushResistance = 0, deathPush = 0;
};
struct Structure
{
    bool valid = false;
    int power = 0;
    std::vector<Mount> mounts;
};
struct Raw
{
    Damage damage{};  // expected reference DPS (not an actual duel)
    double durability = 0, mobility = 0, radar = 0, power = 0, control = 0;
    double speed = 0, acceleration = 0, turnRate = 0;
    bool fieldDefense = false;
    bool hasDefense = false, mobile = false, attackUpgradeable = false, radarUpgradeable = false, powerUpgradeable = false;
};

// Default fixed references are available for standalone estimates. The catalog fits
// offense, defense and mobility on its unmodified visible roster, once per load.
// Unknown/non-applicable metrics are -1; zero is a known absence of capability.
Values Rate(const Raw &raw);
// Extract raw axis values; -1 denotes a non-applicable metric.
Values Measurements(const Raw &raw);
struct Scale
{
    struct Anchors { double middle = 0, high = 0, elite = 0; };
    std::array<Anchors, AxisCount> anchors{};
    std::array<Anchors, 3> movement{};
    static Scale Fit(const std::vector<Raw> &roster);
    Values Rate(const Raw &raw) const;
};
// Each purchased level earns one displayed block only if it improves the measured axis.
bool Improves(Axis axis, const Raw &before, const Raw &after);
std::array<int, AxisCount> Progress(const Scale &scale, const Raw &base,
    const std::array<std::vector<Raw>, AxisCount> &steps);
double Score(const Values &values);
int Blocks(double value);
int Visible(double value); // integer, same value as the filled bar
bool Full(double value);

class Model
{
public:
    std::vector<Weapon> weapons;
    std::vector<Unit> units;
    std::vector<Structure> buildings;
    Raw Vehicle(int id, const Workshop::VehicleLevels &levels = {},
                const std::map<int, Workshop::VehicleLevels> *gunLevels = nullptr) const;
    Raw Building(int id, const Workshop::BuildingLevels &levels = {}) const;
};

} } }
#endif
