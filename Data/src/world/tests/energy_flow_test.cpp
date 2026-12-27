// Probe for the Regen/Drain flow math (game/energy_flow.h).
#include <cmath>
#include <cstdio>
#include <limits>

#include "../../game/energy_flow.h"

#undef main

int main(int, char **)
{
    using namespace EnergyFlow;

    int checks = 0;
    int failures = 0;
    auto check = [&](bool ok, const char *label)
    {
        checks++;
        if ( !ok )
        {
            failures++;
            std::printf("FAIL: %s\n", label);
        }
    };

    const Thresholds def;
    auto eval = [&](float gain, float loss, bool full = false)
    {
        Rates r;
        r.Add(gain);
        r.Add(-loss);
        r.full = full;
        return Evaluate(r, 10000, def);
    };

    // Levels: percent of max HP per second (10000 HP -> 1% = 100 HP/s).
    check(eval(9.0f, 0).level == LEVEL_NONE, "below 0.1% shows nothing");
    check(eval(10.0f, 0).level == LEVEL_SLOW, "0.1% is slow");
    check(eval(99.0f, 0).level == LEVEL_SLOW, "below 1% is slow");
    check(eval(100.0f, 0).level == LEVEL_MEDIUM, "1% is medium");
    check(eval(299.0f, 0).level == LEVEL_MEDIUM, "below 3% is medium");
    check(eval(300.0f, 0).level == LEVEL_STRONG, "3% is strong");

    // Net balance, one direction only.
    check(eval(300.0f, 100.0f).direction == 1, "gain bigger than loss is Regen");
    check(eval(100.0f, 300.0f).direction == -1, "loss bigger than gain is Drain");
    check(eval(100.0f, 100.0f).direction == 0, "equal gain and loss show nothing");
    check(eval(100.0f, 300.0f).level == LEVEL_MEDIUM, "level follows the net balance");

    // Full unit: no Regen, but a real Drain still shows.
    check(eval(300.0f, 0, true).direction == 0, "full unit shows no Regen");
    check(eval(0, 300.0f, true).direction == -1, "full unit can still drain");
    check(IsFull(1000, 1000, 0), "max energy is full");
    check(!IsFull(999, 1000, 0), "one HP short is not full");
    check(IsFull(990, 1000, 5.0f), "a unit topped up against a small loss counts as full");
    check(!IsFull(980, 1000, 5.0f), "further down it is not full");

    Rates none;
    none.Add(std::numeric_limits<float>::quiet_NaN());
    none.Add(std::numeric_limits<float>::infinity());
    check(none.gain == 0.0f && none.loss == 0.0f, "non finite rates are ignored");
    Rates any;
    any.Add(50.0f);
    check(Evaluate(any, 0, def).direction == 0, "max energy 0 shows nothing");

    // Thresholds text.
    Thresholds t = ParseThresholds("2|5");
    check(t.medium == 2.0f && t.strong == 5.0f, "thresholds are read");
    for (const char *bad : {"", "2", "5|2", "a|b", "1|3|9", "-1|3", "1|3x", "nan|3"})
    {
        t = ParseThresholds(bad);
        check(t.medium == 1.0f && t.strong == 3.0f, "bad thresholds keep 1|3");
    }

    // Small doses: decimals survive, both signs.
    double rem = 0.0;
    int total = 0;
    for (int i = 0; i < 100; i++)
        total += Step(rem, 7.0f, 10);
    check(total >= 6 && total <= 7, "7 HP/s for one second gives about 7 HP");
    rem = 0.0;
    total = 0;
    for (int i = 0; i < 1000; i++)
        total += Step(rem, -7.0f, 10);
    check(total <= -69 && total >= -70, "7 HP/s drain for ten seconds takes about 70 HP");
    check(Step(rem, 100.0f, 0) == 0, "no time, no HP");

    // Marks from instant sources (plasma, ability zones).
    Mark mark;
    check(mark.Get(0) == 0.0f, "empty mark");
    mark.Set(10.0f, 1000);
    mark.Set(5.0f, 1000);
    check(mark.Get(1000) == 15.0f, "hits of the same instant add up");
    check(mark.Get(2999) == 15.0f, "held for two seconds");
    check(mark.Get(3000) == 0.0f, "then gone");
    mark.Set(4.0f, 1500);
    check(mark.Get(1600) == 4.0f, "a later hit replaces the rate");
    check(mark.Get(100) == 0.0f, "a mark from the future (new level) is ignored");

    check(IntervalScale(LEVEL_SLOW) == 2.0f && IntervalScale(LEVEL_MEDIUM) == 1.0f &&
          IntervalScale(LEVEL_STRONG) == 0.5f, "particle spacing per level");
    check(BlinkPhaseMs(LEVEL_NONE) == 0 && BlinkPhaseMs(LEVEL_SLOW) == 400 &&
          BlinkPhaseMs(LEVEL_MEDIUM) == 200 && BlinkPhaseMs(LEVEL_STRONG) == 100,
          "blink phase per level");

    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
