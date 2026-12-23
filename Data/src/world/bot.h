#ifndef OPENNEOUA_WORLD_BOT_H
#define OPENNEOUA_WORLD_BOT_H

// A bot is a copy of the game that joins a network game by itself and plays one faction.
// To everybody else it is a player like any other.
//
//     OpenNeoUA_Engine -bot Ghorkov:hard -join 192.168.1.20
//
// Here is what works without the engine: the command line, and which button a bot presses
// in the lobby. The rest is in game/yw_bot.cpp.

#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

namespace World
{

struct TBotFaction
{
    int Owner;
    const char *Name;
    int Widget;                             // its button in the lobby
    uint16_t Code;                          // and what a click on it reports
};

// The last two have a button only where the lobby offers them.
constexpr TBotFaction BotFactions[] =
{
    {1, "Resistance", 1206, 1204},
    {6, "Ghorkov",    1207, 1205},
    {3, "Mykonian",   1208, 1206},
    {4, "Taerkasten", 1209, 1207},
    {5, "BlackSect",  1235, 1260},
    {2, "Sulgogars",  1230, 1261},
};

constexpr uint16_t BOT_CODE_OK = 1200;
constexpr uint16_t BOT_CODE_READY = 1208;
constexpr uint16_t BOT_CODE_NOT_READY = 1209;

struct TBot
{
    enum SKILL
    {
        SKILL_EASY = 0,
        SKILL_NORMAL = 1,
        SKILL_HARD = 2,
        SKILL_COUNT
    };

    int Owner = 0;                          // the faction it would like; 0: this is no bot
    int Skill = SKILL_NORMAL;
    std::string Name;                       // Bot-Ghorkov (BotName), unless there is a -name
    std::string Address = "127.0.0.1";      // where the game is
};

inline bool BotSameWord(const std::string &a, const char *b)
{
    size_t i = 0;
    for (; i < a.size() && b[i]; i++)
    {
        if ( std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i]) )
            return false;
    }
    return i == a.size() && !b[i];
}

inline std::string BotName(const TBotFaction &faction)
{
    return std::string("Bot-") + faction.Name;
}

// The faction that the player with this name would like if it is a bot, or 0. Nobody can tell
// a bot with a -name of its own.
inline int BotWish(const std::string &player)
{
    for (const TBotFaction &faction : BotFactions)
    {
        if ( player == BotName(faction) )
            return faction.Owner;
    }
    return 0;
}

// Reads the command line. Returns what is wrong with it, or nothing. Without -bot the bot
// has no owner.
inline std::string ReadBot(const std::vector<std::string> &args, TBot *bot)
{
    static const char *skills[TBot::SKILL_COUNT] = {"easy", "normal", "hard"};

    *bot = TBot();

    TBot read;
    bool isBot = false;

    for (size_t i = 1; i < args.size(); i++)
    {
        const std::string value = i + 1 < args.size() ? args[i + 1] : std::string();

        if ( args[i] == "-bot" )
        {
            isBot = true;

            const size_t colon = value.find(':');
            const std::string faction = value.substr(0, colon);

            for (const TBotFaction &known : BotFactions)
            {
                if ( BotSameWord(faction, known.Name) )
                {
                    read.Owner = known.Owner;
                    if ( read.Name.empty() )
                        read.Name = BotName(known);
                }
            }
            if ( !read.Owner )
                return "-bot needs a faction: Resistance, Ghorkov, Mykonian, Taerkasten, BlackSect or Sulgogars.";

            if ( colon != std::string::npos )
            {
                read.Skill = -1;
                for (int skill = 0; skill < TBot::SKILL_COUNT; skill++)
                {
                    if ( BotSameWord(value.substr(colon + 1), skills[skill]) )
                        read.Skill = skill;
                }
                if ( read.Skill < 0 )
                    return "A bot is easy, normal or hard, for example -bot Ghorkov:hard.";
            }
        }
        else if ( args[i] == "-join" )
        {
            if ( value.empty() )
                return "-join needs the address of the game.";
            read.Address = value;
        }
        else if ( args[i] == "-name" )
        {
            // The name is a folder too.
            if ( value.empty() || value.size() > 20 )
                return "-name needs a name of at most 20 letters.";
            for (char c : value)
            {
                if ( !std::isalnum((unsigned char)c) && c != '-' && c != '_' )
                    return "-name takes letters, digits, - and _ only.";
            }
            read.Name = value;
        }
    }

    if ( isBot )
        *bot = read;
    return std::string();
}

// What a bot sees in the lobby. The factions are bits: 1 << owner.
struct TBotLobby
{
    uint32_t Offered = 0;                   // have a button that can be pressed
    uint32_t Taken = 0;                     // belong to other players
    uint32_t Spare = 0;                     // belong to other bots that would like another one
    uint32_t Own = 0;
    bool Ready = false;
    bool MayBeReady = false;                // everybody has said hello
};

// The code of the button a bot presses now, or 0. It takes the faction it would like, or
// another one that is free, and says that it is ready. If somebody takes the bot's faction
// from it, the bot gives way. Bots that come in together are given each other's factions by
// the lobby; so they also take what they would like from a bot that would like another one.
inline uint16_t BotLobbyButton(const TBot &bot, const TBotLobby &lobby)
{
    if ( lobby.Ready )
        return lobby.Own & lobby.Taken ? BOT_CODE_NOT_READY : 0;

    const uint32_t others = lobby.Taken | lobby.Spare;

    const TBotFaction *choice = nullptr;
    for (const TBotFaction &faction : BotFactions)
    {
        const uint32_t bit = 1u << faction.Owner;
        if ( !(lobby.Offered & bit) )
            continue;

        if ( faction.Owner == bot.Owner && !(lobby.Taken & bit) )
        {
            choice = &faction;
            break;
        }
        if ( !(others & bit) && (!choice || bit == lobby.Own) )
            choice = &faction;
    }

    if ( !choice )
        return 0;
    if ( lobby.Own != 1u << choice->Owner )
        return choice->Code;
    return lobby.MayBeReady && !(lobby.Own & others) ? BOT_CODE_READY : 0;
}

}

#endif
