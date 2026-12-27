#ifndef ENERGY_FLOW_H_INCLUDED
#define ENERGY_FLOW_H_INCLUDED

#include <cmath>
#include <cstdlib>
#include <string>

// Regen/Drain: math shared by the game (HP actually moved) and by the status icon.
// Rates are in HP per second.
namespace EnergyFlow
{

enum Level
{
    LEVEL_NONE = 0,
    LEVEL_SLOW,
    LEVEL_MEDIUM,
    LEVEL_STRONG
};

// Below this percent of max HP per second nothing is shown.
constexpr double MIN_PERCENT = 0.1;
// How long an instant source (plasma, ability zone) stays visible.
constexpr int MARK_HOLD_MS = 2000;

struct Rates
{
    float gain = 0.0f;
    float loss = 0.0f;
    bool full = false; // no room left: a positive balance changes nothing

    void Add(float hpPerSecond)
    {
        if ( !std::isfinite(hpPerSecond) )
            return;

        if ( hpPerSecond > 0.0f )
            gain += hpPerSecond;
        else
            loss -= hpPerSecond;
    }

    float Net() const { return gain - loss; }
};

struct Thresholds
{
    float medium = 1.0f; // percent of max HP per second
    float strong = 3.0f;
};

// "medium|strong". Anything else keeps the defaults.
inline Thresholds ParseThresholds(const std::string &text)
{
    const Thresholds def;
    const char *str = text.c_str();
    char *end = nullptr;

    const float medium = std::strtof(str, &end);
    if ( end == str || *end != '|' )
        return def;

    const char *second = end + 1;
    const float strong = std::strtof(second, &end);
    if ( end == second || *end != 0 )
        return def;

    if ( !std::isfinite(medium) || !std::isfinite(strong) || medium <= 0.0f || strong <= medium )
        return def;

    Thresholds result;
    result.medium = medium;
    result.strong = strong;
    return result;
}

struct State
{
    int direction = 0; // +1 Regen, -1 Drain, 0 nothing
    Level level = LEVEL_NONE;
};

inline State Evaluate(const Rates &rates, int maxEnergy, const Thresholds &thresholds)
{
    State state;
    const float net = rates.Net();

    if ( maxEnergy <= 0 || !std::isfinite(net) || net == 0.0f || (rates.full && net > 0.0f) )
        return state;

    const double percent = std::fabs((double)net) * 100.0 / maxEnergy;
    if ( percent < MIN_PERCENT )
        return state;

    state.direction = net > 0.0f ? 1 : -1;
    state.level = percent >= thresholds.strong ? LEVEL_STRONG
                : percent >= thresholds.medium ? LEVEL_MEDIUM
                : LEVEL_SLOW;
    return state;
}

// A unit that is topped up against a small loss sits a few HP under the maximum:
// treat it as full, so the icon never jumps between Regen and Drain.
inline bool IsFull(int energy, int maxEnergy, float lossPerSecond)
{
    return maxEnergy > 0 && energy + 2.0f * lossPerSecond >= maxEnergy;
}

// Whole HP (signed) to apply this frame; decimals stay in the remainder.
inline int Step(double &remainder, float hpPerSecond, int frameTimeMs)
{
    if ( frameTimeMs <= 0 || !std::isfinite(hpPerSecond) )
        return 0;

    remainder += (double)hpPerSecond * frameTimeMs / 1000.0;
    if ( !std::isfinite(remainder) || std::fabs(remainder) > 1.0e9 )
        remainder = 0.0;

    const int whole = (int)remainder;
    remainder -= whole;
    return whole;
}

struct Mark
{
    float rate = 0.0f;
    int stamp = -1;

    void Set(float hpPerSecond, int now)
    {
        if ( !std::isfinite(hpPerSecond) || hpPerSecond <= 0.0f )
            return;

        rate = (stamp == now) ? rate + hpPerSecond : hpPerSecond;
        stamp = now;
    }

    float Get(int now) const
    {
        if ( stamp < 0 || now < stamp || now - stamp >= MARK_HOLD_MS )
            return 0.0f;
        return rate;
    }
};

// Particle spawn interval multiplier.
inline float IntervalScale(Level level)
{
    switch ( level )
    {
    case LEVEL_SLOW:
        return 2.0f;
    case LEVEL_STRONG:
        return 0.5f;
    default:
        return 1.0f;
    }
}

// Duration of one blink phase of the Regen/Drain icon.
inline int BlinkPhaseMs(Level level)
{
    switch ( level )
    {
    case LEVEL_SLOW:
        return 400;
    case LEVEL_MEDIUM:
        return 200;
    case LEVEL_STRONG:
        return 100;
    default:
        return 0;
    }
}

}

#endif
