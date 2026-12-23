#ifndef OPENNEOUA_WORLD_ARENA_H
#define OPENNEOUA_WORLD_ARENA_H

// Arenas: the player against AI factions on the multiplayer maps, in Capture the Flag
// or Deathmatch, as in the cancelled PlayStation version of the game
// (https://github.com/CodaLilitari/OpenUrbanAssaultPSX).
//
// The engine side is game/yw_arena.cpp, what the player sees game/yw_arena_draw.cpp,
// the menu game/yw_arena_menu.cpp, the flag rules world/flagmatch.cpp. Nothing here has
// any effect while TArena::Running is false.

#include <array>
#include <cstdint>

#include "flagmatch.h"

namespace World
{

struct TArenaSetup
{
    enum MODE
    {
        MODE_CTF = 0,
        MODE_DEATHMATCH = 1,
        MODE_COUNT
    };

    enum SKILL
    {
        SKILL_EASY = 0,
        SKILL_NORMAL = 1,
        SKILL_HARD = 2,
        SKILL_COUNT
    };

    int Mode = MODE_CTF;
    int Skill = SKILL_NORMAL;
    int LevelID = 0;
    int Owner = 1;                              // the player's faction, if the map has it
    int ScoreLimit = FlagMatch::DefaultScoreLimit;
};

struct TArena
{
    static constexpr int OwnerCount = FlagMatch::OwnerCount;

    // Set in the menu; stays as it is from match to match.
    TArenaSetup Setup;

    // True from the moment the level starts loading until it is deleted.
    bool Running = false;

    FlagMatch Flags;
    std::array<vec2d, OwnerCount> FlagPos;      // where the flag stands in its home sector
    std::array<vec2d, OwnerCount> FlagWind;     // the way its cloth points there
    std::array<int, OwnerCount> Kills{};
    std::array<bool, OwnerCount> TookPart{};

    int PlayerOwner = 0;
    int Winner = 0;
    int32_t EndTime = -1;                       // when the match was decided, -1 before that
    int32_t OrderTime = 0;                      // when the AI's carriers were last looked at

    bool IsCTF() const { return Running && Setup.Mode == TArenaSetup::MODE_CTF; }
    bool Decided() const { return EndTime >= 0; }

    int Score(int owner) const
    {
        if ( owner < 0 || owner >= OwnerCount )
            return 0;
        return Setup.Mode == TArenaSetup::MODE_CTF ? Flags.Score(owner) : Kills[owner];
    }
};

}

#endif
