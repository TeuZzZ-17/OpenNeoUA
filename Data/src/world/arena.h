#ifndef OPENNEOUA_WORLD_ARENA_H
#define OPENNEOUA_WORLD_ARENA_H

// Arenas: the player against AI factions on the multiplayer maps, as in the cancelled
// PlayStation version of the game (https://github.com/CodaLilitari/OpenUrbanAssaultPSX).
// The last Host Station wins.
//
// The engine side is game/yw_arena.cpp, what the player sees game/yw_arena_draw.cpp,
// the menu game/yw_arena_menu.cpp. Nothing here has any effect while TArena::Running
// is false.

#include <array>
#include <cstdint>

namespace World
{

struct TArenaSetup
{
    enum SKILL
    {
        SKILL_EASY = 0,
        SKILL_NORMAL = 1,
        SKILL_HARD = 2,
        SKILL_COUNT
    };

    int Skill = SKILL_NORMAL;
    int LevelID = 0;
    int Owner = 1;                              // the player's faction, if the map has it
};

struct TArena
{
    static constexpr int OwnerCount = 8;        // factions are 1 to 7; 0 is nobody

    // Set in the menu; stays as it is from match to match.
    TArenaSetup Setup;

    // True from the moment the level starts loading until it is deleted.
    bool Running = false;

    std::array<int, OwnerCount> Kills{};
    std::array<bool, OwnerCount> TookPart{};

    int PlayerOwner = 0;
    int Winner = 0;
    int32_t EndTime = -1;                       // when the match was decided, -1 before that

    bool Decided() const { return EndTime >= 0; }

    int Score(int owner) const
    {
        return owner >= 0 && owner < OwnerCount ? Kills[owner] : 0;
    }
};

}

#endif
