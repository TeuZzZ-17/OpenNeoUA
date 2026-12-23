#ifndef OPENNEOUA_WORLD_FLAGMATCH_H
#define OPENNEOUA_WORLD_FLAGMATCH_H

// Capture the Flag by the rules of the cancelled PlayStation version of Urban
// Assault: the build of 14 May 1999, unchanged in the last one of 15 June 1999.
// Written from its behaviour, not from its code; what was seen, and in which build, is
// in https://github.com/CodaLilitari/OpenUrbanAssaultPSX.
// No engine types, so the test can run it alone.
//
//   - Every faction has one flag. Its home is the sector its Host Station starts in.
//   - A flag is taken with a shot: when one hits the ground of a flag's home sector,
//     the unit that fired it carries the flag, if it is alive and of another faction.
//     The sector itself takes no damage and cannot be conquered.
//   - A carrier scores in the sector its own Host Station stands in now. Its own
//     flag does not have to be at home.
//   - When the carrier is lost, the flag is home again at once.
//   - The first faction to reach the score limit wins.
//   - A destroyed faction's flag stays where it is and can still be taken.
//
// One deliberate difference: a flag's home sector is protected for the whole match.
// The prototype protects it only while the flag is there. An AI that conquers the
// empty sector then never goes for that flag again, because its planner skips
// sectors it already owns.

#include <array>
#include <cstdint>
#include <vector>

namespace World
{

class FlagMatch
{
public:
    static constexpr int OwnerCount = 8;    // factions are 1 to 7; 0 is nobody
    static constexpr int DefaultScoreLimit = 10;

    struct Flag
    {
        bool     inPlay = false;
        int32_t  home = -1;                 // sector index
        uint32_t carrier = 0;               // unit ID; 0 while the flag is at home
        uint8_t  carrierOwner = 0;
    };

    struct Event
    {
        enum Kind : uint8_t { Taken, Returned, Captured, Won };

        Kind     kind;
        uint8_t  flagOwner;                 // whose flag; 0 for Won
        uint8_t  byOwner;                   // who took, lost or captured it, or won
        uint32_t unit;
    };

    void Start(int scoreLimit = DefaultScoreLimit);
    void Stop();

    bool Active() const { return _active; }
    bool Over() const { return _winner != 0; }
    int Winner() const { return _winner; }
    int ScoreLimit() const { return _scoreLimit; }

    // False if the owner is not a faction, already has a flag, or home is negative.
    bool AddFlag(int owner, int32_t home);

    // A shot has hit the ground of `sector`. True if the sector is a flag's home and
    // so takes no damage, whether or not the shot took the flag. A shooter that no
    // longer exists or no longer lives has the ID 0.
    bool Shot(int32_t sector, uint32_t shooter, int shooterOwner);

    // Where a carrier is, and where its own Host Station is, right now.
    // A faction without a Host Station has hostSector -1.
    void CarrierAt(uint32_t unit, int32_t sector, int32_t hostSector);
    void UnitLost(uint32_t unit);

    const Flag &GetFlag(int owner) const { return _flags[Valid(owner) ? owner : 0]; }
    int Score(int owner) const { return Valid(owner) ? _scores[owner] : 0; }

    bool IsHome(int32_t sector) const;
    bool IsEnemyHome(int32_t sector, int owner) const;
    bool Carries(uint32_t unit) const;

    // What has happened since the last call, oldest first.
    std::vector<Event> TakeEvents();

    // For the network and for tests: a match is this and nothing else.
    struct State
    {
        bool active;
        int scoreLimit;
        int winner;
        std::array<Flag, OwnerCount> flags;
        std::array<int, OwnerCount> scores;
    };
    State GetState() const { return {_active, _scoreLimit, _winner, _flags, _scores}; }

private:
    static bool Valid(int owner) { return owner > 0 && owner < OwnerCount; }

    bool _active = false;
    int _scoreLimit = DefaultScoreLimit;
    int _winner = 0;
    std::array<Flag, OwnerCount> _flags{};
    std::array<int, OwnerCount> _scores{};
    std::vector<Event> _events;
};

}

#endif
