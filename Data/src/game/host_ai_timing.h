// Host station AI timers: delay ranges and ranking of the ready tasks.
#pragma once

#include <algorithm>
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
}
