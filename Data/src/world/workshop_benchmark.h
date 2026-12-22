// Workshop benchmark: runs a unit in a throw-away world to measure offense, defense, agility and recovery.
#ifndef WORLD_WORKSHOP_BENCHMARK_H_INCLUDED
#define WORLD_WORKSHOP_BENCHMARK_H_INCLUDED

#include "game/workshop_rules.h"
#include <map>
#include <string>

class NC_STACK_ypaworld;

namespace World { namespace Database {

// Offense and agility increase with performance. Defense is measured in ms.
// Negative agility is inapplicable. Recovery is measured in engine energy units.
struct TrialResult
{
    double dps = 0, opening = 0, defense = 0, agility = -1;
    bool valid = false;
    double recovery = 0;
};

using TrialResults = std::map<int, TrialResult>;

// Deterministic, forced-hit damage per second over the chosen interval (default 20 s).
double MeasureOffense(const NC_STACK_ypaworld &definitions, int category, int id,
                      const Workshop::VehicleLevels &vehicle, const Workshop::BuildingLevels &building,
                      int durationMs = 20000);

TrialResult Benchmark(const NC_STACK_ypaworld &definitions, const NC_STACK_ypaworld &set,
                      int category, int id, const Workshop::VehicleLevels &vehicle,
                      const Workshop::BuildingLevels &building);

} }

#endif
