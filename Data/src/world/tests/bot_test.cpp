// Bots: the command line, and what a bot does in the lobby (world/bot.h).

#include "world/bot.h"
#include <cstdio>

namespace
{

int checks = 0, failures = 0;

void Check(bool ok, const char *what)
{
    checks++;
    if ( !ok )
    {
        failures++;
        std::printf("FAIL %s\n", what);
    }
}

constexpr uint32_t Resistance = 1u << 1, Sulgogars = 1u << 2, Mykonian = 1u << 3, Taerkasten = 1u << 4, Ghorkov = 1u << 6;

World::TBot Read(std::vector<std::string> args, std::string *problem = nullptr)
{
    args.insert(args.begin(), "OpenNeoUA_Engine");
    World::TBot bot;
    const std::string wrong = World::ReadBot(args, &bot);
    if ( problem )
        *problem = wrong;
    return bot;
}

// Presses the buttons until there is nothing left to press, as the lobby would.
World::TBotLobby Settle(const World::TBot &bot, World::TBotLobby lobby, int *clicks)
{
    const uint32_t offered = lobby.Offered;
    for (*clicks = 0; *clicks < 20; (*clicks)++)
    {
        lobby.Offered = lobby.Ready ? 0 : offered;
        const uint16_t code = World::BotLobbyButton(bot, lobby);
        if ( !code )
            break;
        if ( code == World::BOT_CODE_READY )
            lobby.Ready = true;
        else if ( code == World::BOT_CODE_NOT_READY )
            lobby.Ready = false;
        for (const World::TBotFaction &faction : World::BotFactions)
        {
            if ( faction.Code == code )
                lobby.Own = 1u << faction.Owner;
        }
    }
    return lobby;
}

}

int main()
{
    using World::TBot;
    std::string wrong;

    TBot bot = Read({});
    Check(bot.Owner == 0, "without -bot this is no bot");
    bot = Read({"-join", "10.0.0.7", "-name", "Igor"}, &wrong);
    Check(bot.Owner == 0 && wrong.empty(), "-join and -name alone make no bot");

    bot = Read({"-bot", "Ghorkov"}, &wrong);
    Check(wrong.empty() && bot.Owner == 6 && bot.Skill == TBot::SKILL_NORMAL, "a faction alone");
    Check(bot.Name == "Bot-Ghorkov" && bot.Address == "127.0.0.1", "name and address nobody asked for");

    bot = Read({"-join", "10.0.0.7", "-bot", "MYKONIAN:Hard", "-name", "Igor_2"}, &wrong);
    Check(wrong.empty() && bot.Owner == 3 && bot.Skill == TBot::SKILL_HARD, "any case");
    Check(bot.Name == "Igor_2" && bot.Address == "10.0.0.7", "name and address before and after -bot");

    for (const World::TBotFaction &faction : World::BotFactions)
    {
        bot = Read({"-bot", std::string(faction.Name) + ":easy"}, &wrong);
        Check(wrong.empty() && bot.Owner == faction.Owner && bot.Skill == TBot::SKILL_EASY, faction.Name);
        Check(bot.Name.size() <= 20, "its name fits into the lobby");
    }

    for (const std::vector<std::string> &args : std::vector<std::vector<std::string>>{
             {"-bot"}, {"-bot", ""}, {"-bot", "Ghor"}, {"-bot", "Ghorkovs"}, {"-bot", ":hard"},
             {"-bot", "Ghorkov:"}, {"-bot", "Ghorkov:harder"}, {"-bot", "-join"},
             {"-bot", "Ghorkov", "-join"}, {"-bot", "Ghorkov", "-name", ""},
             {"-bot", "Ghorkov", "-name", "two words"}, {"-bot", "Ghorkov", "-name", "../Save"},
             {"-bot", "Ghorkov", "-name", "ABCDEFGHIJKLMNOPQRSTU"}} )
    {
        bot = Read(args, &wrong);
        Check(!wrong.empty() && bot.Owner == 0, args.back().c_str());
    }

    // The lobby.
    int clicks = 0;
    const World::TBot wantsGhorkov = Read({"-bot", "Ghorkov"});

    World::TBotLobby lobby;
    lobby.Offered = Resistance | Ghorkov | Mykonian | Taerkasten;
    lobby.Own = Resistance;
    lobby.MayBeReady = true;

    World::TBotLobby end = Settle(wantsGhorkov, lobby, &clicks);
    Check(end.Own == Ghorkov && end.Ready && clicks == 2, "takes what it wants and is ready");

    lobby.Taken = Ghorkov;
    end = Settle(wantsGhorkov, lobby, &clicks);
    Check(end.Own == Resistance && end.Ready && clicks == 1, "keeps its own if somebody has the other one");

    lobby.Taken = Ghorkov | Resistance;
    end = Settle(wantsGhorkov, lobby, &clicks);
    Check(end.Own == Mykonian && end.Ready && clicks == 2, "takes the first free one");

    lobby.Offered = Resistance | Taerkasten;
    lobby.Own = Ghorkov;
    lobby.Taken = 0;
    end = Settle(wantsGhorkov, lobby, &clicks);
    Check(end.Own == Resistance && end.Ready, "the map does not have what it wants");

    lobby.Taken = Resistance | Taerkasten;
    end = Settle(wantsGhorkov, lobby, &clicks);
    Check(!end.Ready && clicks == 0, "nothing is free: it waits");

    lobby.Offered = Resistance | Ghorkov | Mykonian | Taerkasten;
    lobby.Taken = Resistance;
    lobby.Own = Ghorkov;
    lobby.MayBeReady = false;
    end = Settle(wantsGhorkov, lobby, &clicks);
    Check(!end.Ready && end.Own == Ghorkov && clicks == 0, "not ready before everybody has said hello");

    // Somebody takes the faction of a bot that is ready.
    lobby.MayBeReady = true;
    lobby.Ready = true;
    lobby.Taken = Resistance | Ghorkov;
    end = Settle(wantsGhorkov, lobby, &clicks);
    Check(end.Own == Mykonian && end.Ready && clicks == 3, "gives way, takes another one, is ready again");

    lobby.Taken = Resistance;
    end = Settle(wantsGhorkov, lobby, &clicks);
    Check(end.Own == Ghorkov && end.Ready && clicks == 0, "ready and nobody in the way: nothing to do");

    // A lobby without a button for the faction it wants.
    const World::TBot wantsSulgogars = Read({"-bot", "Sulgogars"});
    lobby = World::TBotLobby();
    lobby.Offered = Resistance | Ghorkov;
    lobby.Own = Resistance;
    lobby.MayBeReady = true;
    end = Settle(wantsSulgogars, lobby, &clicks);
    Check(end.Own == Resistance && end.Ready, "no button for the faction it wants");
    lobby.Offered |= Sulgogars;
    end = Settle(wantsSulgogars, lobby, &clicks);
    Check(end.Own == Sulgogars && end.Ready, "with the button");

    // Bots that come in together have been given each other's factions.
    Check(World::BotWish("Bot-Ghorkov") == 6 && World::BotWish("Bot-Sulgogars") == 2, "what a bot would like");
    Check(!World::BotWish("Igor") && !World::BotWish("Bot-Ghorkov2") && !World::BotWish(""), "no bot");

    lobby = World::TBotLobby();
    lobby.Offered = Resistance | Ghorkov;
    lobby.Own = Resistance;
    lobby.Spare = Ghorkov;
    lobby.MayBeReady = true;
    end = Settle(wantsGhorkov, lobby, &clicks);
    Check(end.Own == Ghorkov && !end.Ready && clicks == 1, "takes it from a bot that does not want it, and waits until that one is gone");
    lobby.Taken = Ghorkov;
    end = Settle(wantsGhorkov, lobby, &clicks);
    Check(end.Own == Resistance && end.Ready, "but not when a person is there, too");

    bool settled = true, content = true;
    uint32_t random = 1;
    const auto Random = [&random](int n) { random = random * 1103515245u + 12345u; return (int)(random >> 16) % n; };
    for (int lobbies = 0; lobbies < 2000; lobbies++)
    {
        struct TPlayer { TBot Bot; World::TBotLobby Lobby; };
        std::vector<TPlayer> players;

        // A map, and players with one of its factions each. A third of them are people.
        uint32_t map = 0, people = 0;
        std::vector<int> factions = {1, 2, 3, 4, 5, 6}, wishes = {0, 1, 2, 3, 4, 5};
        for (int i = 5; i > 0; i--)
        {
            std::swap(factions[i], factions[Random(i + 1)]);
            std::swap(wishes[i], wishes[Random(i + 1)]);
        }
        factions.resize(2 + Random(5));
        for (int faction : factions)
            map |= 1u << faction;
        for (size_t i = 0; i < factions.size(); i++)
        {
            TPlayer player;
            if ( Random(3) )
                player.Bot = Read({"-bot", World::BotFactions[wishes[i]].Name});
            else
                people |= 1u << factions[i];
            player.Lobby.Own = 1u << factions[i];
            player.Lobby.MayBeReady = true;
            players.push_back(player);
        }

        for (int click = 0; click < 300; click++)
        {
            TPlayer &me = players[Random((int)players.size())];
            if ( !me.Bot.Owner )
                continue;
            me.Lobby.Offered = me.Lobby.Ready ? 0 : map;
            me.Lobby.Taken = me.Lobby.Spare = 0;
            for (const TPlayer &other : players)
            {
                if ( &other == &me )
                    continue;
                const int wish = World::BotWish(other.Bot.Name);
                (wish && other.Lobby.Own != 1u << wish ? me.Lobby.Spare : me.Lobby.Taken) |= other.Lobby.Own;
            }
            const uint16_t code = World::BotLobbyButton(me.Bot, me.Lobby);
            if ( code == World::BOT_CODE_READY || code == World::BOT_CODE_NOT_READY )
                me.Lobby.Ready = code == World::BOT_CODE_READY;
            for (const World::TBotFaction &faction : World::BotFactions)
            {
                if ( faction.Code == code )
                    me.Lobby.Own = 1u << faction.Owner;
            }
        }

        uint32_t owned = 0;
        for (const TPlayer &player : players)
        {
            settled = settled && !(owned & player.Lobby.Own) && (player.Lobby.Ready || !player.Bot.Owner);
            owned |= player.Lobby.Own;
            const uint32_t wish = 1u << player.Bot.Owner;
            content = content && (!player.Bot.Owner || !(map & wish) || people & wish || player.Lobby.Own == wish);
        }
    }
    Check(settled, "everybody has a faction of his own, and every bot is ready");
    Check(content, "every bot has the faction it would like, unless a person has it");

    std::printf("bot_test: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
