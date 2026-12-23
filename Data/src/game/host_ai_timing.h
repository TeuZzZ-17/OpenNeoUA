// Host station AI rules without game state: timers, ranking of the ready tasks, target scores.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace HostAI
{
inline int Cooldown(int timeline, int budget)
{
    const int percent = 100 - std::max(0, std::min(100, budget));
    return int(int64_t(std::max(0, timeline)) * percent / 100);
}

// Negative delays rank ready tasks by waiting time. Keep their negation representable.
inline int Tick(int delay, int elapsed)
{
    return int(std::max<int64_t>(-std::numeric_limits<int>::max(), int64_t(delay) - std::max(0, elapsed)));
}

inline int SafetyDivisor(int budget)
{
    return budget > 0 ? 10 * (100 / std::min(100, budget)) : 10;
}

inline bool EmergencyMove(bool enabled, bool danger, int energy, int capacity)
{
    return enabled && danger && energy < int(capacity * 0.45f);
}

// Pause after an order that found no unit to send: long enough to save energy, far below a full pause.
constexpr int RetryDelay = 10000;

// A target scored while its delay is still running exists only because an emergency lifted the delay.
inline int Readiness(int delay)
{
    return delay > 0 ? std::numeric_limits<int>::max() - 1 : -delay;
}

// Ranking without game.new_ai: age of the target weighted by the level's budget.
inline int ClassicReadiness(int age, int budget)
{
    return int(std::max<int64_t>(1, int64_t(std::max(0, age)) * std::max(0, budget) / 100));
}

// Emergency orders never shorten a delay that is still running (level scripts set long opening ones).
inline int NextDelay(int current, bool sent, int timeline, int budget)
{
    const int pause = Cooldown(timeline, budget);
    return std::max(std::max(0, current), sent ? pause : std::min(pause, RetryDelay));
}

// Strongly held sectors lose value against weak ones, but always remain possible targets.
inline int ConquestValue(int value, int64_t defenders, int64_t strength)
{
    if ( value <= 0 || defenders <= 0 )
        return value;
    strength = std::max<int64_t>(1, strength);
    return int(std::max<int64_t>(1, value * strength / (strength + defenders)));
}

// Units sent against a mobile squad grow with the threat, within what the station can afford.
inline int DefenceForce(int wanted, int energy)
{
    return std::min(wanted, std::max(40000, std::min(120000, energy / 4)));
}

// Advantage of moving to another sector, -1 when it is not worth the trip.
// Bad sectors are accepted only when clearly better than the current one.
inline int PlaceGain(int current, int candidate, float distance)
{
    const float penalty = std::min(1.0f, std::max(0.0f, distance) * 0.8f / 91.0f);
    const int gain = int(float(candidate) - std::abs(float(candidate)) * penalty) - current;
    return gain >= (candidate > 0 ? 1 : 4) ? gain : -1;
}

// Keep some variety in production without sending clearly worse vehicles.
inline bool WorthyAlternative(int value, int best)
{
    return int64_t(value) * 10 >= int64_t(best) * 7;
}
}
