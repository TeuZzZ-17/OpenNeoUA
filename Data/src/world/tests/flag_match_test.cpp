// The Capture the Flag rules of the PlayStation prototype (world/flagmatch.h). The
// numbers in the first test are the ones recorded from the prototype itself, on its
// first arena.
#include "world/flagmatch.h"

#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

namespace
{
unsigned checks = 0;
#define CHECK(expr) do { ++checks; if (!(expr)) throw std::runtime_error( \
    std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #expr); } while (false)

using World::FlagMatch;
using Event = World::FlagMatch::Event;

constexpr int Resistance = 1, Mykonian = 3, Taerkasten = 4, Ghorkov = 6;

FlagMatch Duel(int limit = FlagMatch::DefaultScoreLimit)
{
    FlagMatch m;
    m.Start(limit);
    CHECK(m.AddFlag(Resistance, 0xc5));
    CHECK(m.AddFlag(Ghorkov, 0x4c));
    return m;
}

void Recorded()
{
    FlagMatch m = Duel();
    CHECK(m.Shot(0xc5, 27, Ghorkov));
    CHECK(m.GetFlag(Resistance).carrier == 27 && m.GetFlag(Resistance).carrierOwner == Ghorkov);
    CHECK(m.Carries(27) && !m.Carries(26));

    // Along its way home, sector by sector.
    for (int32_t sector : {0xc5, 0xa6, 0x97, 0x88, 0x79, 0x6a, 0x5b})
    {
        m.CarrierAt(27, sector, 0x4c);
        CHECK(m.Score(Ghorkov) == 0);
    }
    m.CarrierAt(27, 0x4c, 0x4c);
    CHECK(m.Score(Ghorkov) == 1 && m.Score(Resistance) == 0);
    CHECK(!m.GetFlag(Resistance).carrier && !m.Carries(27));

    const auto events = m.TakeEvents();
    CHECK(events.size() == 2);
    CHECK(events[0].kind == Event::Taken && events[0].flagOwner == Resistance && events[0].byOwner == Ghorkov);
    CHECK(events[1].kind == Event::Captured && events[1].unit == 27);
    CHECK(m.TakeEvents().empty());

    // The other three thieves of that recording were shot down.
    for (uint32_t unit : {27u, 15u, 21u})
    {
        CHECK(m.Shot(0xc5, unit, Ghorkov));
        m.UnitLost(unit);
        CHECK(!m.GetFlag(Resistance).carrier);
    }
    CHECK(m.Score(Ghorkov) == 1);
}

void OnlyAnotherLivingFactionTakes()
{
    FlagMatch m = Duel();
    CHECK(m.Shot(0xc5, 5, Resistance));         // its own flag: the shot is spent, nothing is taken
    CHECK(m.Shot(0xc5, 0, Ghorkov));            // the shooter died while its shot was in the air
    CHECK(m.Shot(0xc5, 5, 0) && m.Shot(0xc5, 5, 8) && m.Shot(0xc5, 5, -1));
    CHECK(!m.GetFlag(Resistance).carrier);
    CHECK(!m.Shot(0xc6, 27, Ghorkov));          // the sector next to it is ordinary ground
    CHECK(!m.Shot(-1, 27, Ghorkov));
    CHECK(m.TakeEvents().empty());

    CHECK(m.Shot(0xc5, 27, Ghorkov));
    CHECK(m.Shot(0xc5, 28, Ghorkov));           // already gone, and the sector stays protected
    CHECK(m.GetFlag(Resistance).carrier == 27);
}

void OwnFlagNeedNotBeHome()
{
    FlagMatch m = Duel();
    m.Shot(0xc5, 27, Ghorkov);
    m.Shot(0x4c, 3, Resistance);
    m.CarrierAt(3, 0xc5, 0xc5);
    CHECK(m.Score(Resistance) == 1);
    m.CarrierAt(27, 0x4c, 0x4c);
    CHECK(m.Score(Ghorkov) == 1);
}

void HomeIsWhereTheHostStationIsNow()
{
    FlagMatch m = Duel();
    m.Shot(0x4c, 3, Resistance);
    m.CarrierAt(3, 0xc5, 0x90);                 // where the flag started; the Host Station has moved
    CHECK(m.Score(Resistance) == 0);
    m.CarrierAt(3, 0x90, 0x90);
    CHECK(m.Score(Resistance) == 1);

    m.Shot(0x4c, 3, Resistance);
    m.CarrierAt(3, -1, -1);                     // no Host Station left: nowhere to bring it
    CHECK(m.Score(Resistance) == 1 && m.GetFlag(Ghorkov).carrier == 3);
}

void OneUnitCanCarryTwo()
{
    FlagMatch m;
    m.Start();
    CHECK(m.AddFlag(Resistance, 10) && m.AddFlag(Mykonian, 20) && m.AddFlag(Taerkasten, 30));
    m.Shot(20, 7, Resistance);
    m.Shot(30, 7, Resistance);
    m.CarrierAt(7, 10, 10);
    CHECK(m.Score(Resistance) == 2);

    m.Shot(20, 7, Resistance);
    m.Shot(30, 7, Resistance);
    m.TakeEvents();
    m.UnitLost(7);
    CHECK(m.TakeEvents().size() == 2);
    CHECK(!m.GetFlag(Mykonian).carrier && !m.GetFlag(Taerkasten).carrier);
}

void FirstToTheLimitWins()
{
    FlagMatch m = Duel();
    CHECK(m.ScoreLimit() == 10);
    for (int i = 1; i <= 10; i++)
    {
        CHECK(!m.Over());
        m.Shot(0xc5, 27, Ghorkov);
        m.CarrierAt(27, 0x4c, 0x4c);
        CHECK(m.Score(Ghorkov) == i);
    }
    // The winner is the faction that got there, whoever is playing. The prototype
    // congratulates the player either way.
    CHECK(m.Over() && m.Winner() == Ghorkov);
    CHECK(m.TakeEvents().back().kind == Event::Won);

    m.Shot(0x4c, 3, Resistance);
    m.CarrierAt(3, 0xc5, 0xc5);
    m.Shot(0xc5, 27, Ghorkov);
    m.CarrierAt(27, 0x4c, 0x4c);
    CHECK(m.Score(Resistance) == 0 && m.Score(Ghorkov) == 10 && m.Winner() == Ghorkov);
    CHECK(m.TakeEvents().empty());

    m.Start(0);
    CHECK(m.ScoreLimit() == FlagMatch::DefaultScoreLimit && !m.Over() && m.Score(Ghorkov) == 0);
}

void Setup()
{
    FlagMatch m;
    CHECK(!m.Active() && !m.AddFlag(Resistance, 1) && !m.Shot(1, 2, 3) && !m.IsHome(1));
    m.CarrierAt(1, 1, 1);
    m.UnitLost(1);
    m.Start();
    CHECK(!m.AddFlag(0, 1) && !m.AddFlag(8, 1) && !m.AddFlag(-1, 1) && !m.AddFlag(1, -1));
    CHECK(m.AddFlag(1, 0) && !m.AddFlag(1, 5));
    CHECK(m.IsHome(0) && !m.IsEnemyHome(0, 1) && m.IsEnemyHome(0, 6));
    CHECK(m.AddFlag(6, 0));                     // two in one sector: one shot, one flag
    CHECK(m.IsEnemyHome(0, 1));
    m.Shot(0, 9, 3);
    CHECK(m.GetFlag(1).carrier == 9 && !m.GetFlag(6).carrier);
    m.Shot(0, 9, 3);
    CHECK(m.GetFlag(6).carrier == 9);
    CHECK(!m.GetFlag(0).inPlay && !m.GetFlag(99).inPlay && m.Score(99) == 0);
    m.Stop();
    CHECK(!m.Active() && !m.Carries(9));
}

// Whatever happens in whatever order: a flag is at home or on one living carrier of
// another faction, scores only rise, and by one capture at a time.
void Random()
{
    std::mt19937 random(1999);
    for (int round = 0; round < 200; round++)
    {
        FlagMatch m;
        m.Start(1 + random() % 5);
        const int owners[] = {1, 3, 4, 6};
        int32_t host[8];
        for (int o : owners)
            CHECK(m.AddFlag(o, host[o] = (int32_t)(random() % 40)));

        auto before = m.GetState();
        for (int step = 0; step < 400; step++)
        {
            const uint32_t unit = 1 + random() % 24;
            const int owner = owners[unit % 4];
            switch (random() % 4)
            {
            case 0: m.UnitLost(unit); break;
            case 1: host[owner] = random() % 40; break;
            case 2: m.Shot(random() % 40, unit, owner); break;
            default: m.CarrierAt(unit, random() % 3 ? host[owner] : (int32_t)(random() % 40), host[owner]); break;
            }

            const auto now = m.GetState();
            int gained = 0;
            for (int o = 0; o < FlagMatch::OwnerCount; o++)
            {
                CHECK(now.scores[o] >= before.scores[o]);
                gained += now.scores[o] - before.scores[o];
                const auto &f = now.flags[o];
                CHECK(f.home == before.flags[o].home);
                CHECK((f.carrier != 0) == (f.carrierOwner != 0));
                CHECK(!f.carrier || (f.inPlay && f.carrierOwner != o && f.carrierOwner == owners[f.carrier % 4]));
            }
            int captured = 0;
            for (const Event &e : m.TakeEvents())
                captured += e.kind == Event::Captured;
            CHECK(captured == gained);
            CHECK(!before.winner || (now.winner == before.winner && !gained));
            CHECK(!now.winner || now.scores[now.winner] >= now.scoreLimit);
            before = now;
        }
    }
}
}

int main()
{
    try
    {
        Recorded();
        OnlyAnotherLivingFactionTakes();
        OwnFlagNeedNotBeHome();
        HomeIsWhereTheHostStationIsNow();
        OneUnitCanCarryTwo();
        FirstToTheLimitWins();
        Setup();
        Random();
    }
    catch (const std::exception &e)
    {
        std::cerr << e.what() << "\n";
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
