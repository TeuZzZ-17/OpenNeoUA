// Bots in the engine: see world/bot.h.

#include <algorithm>
#include <SDL3/SDL.h>
#include "common/includes.h"
#include "common/env.h"
#include "common/log.h"
#include "common/utils.h"
#include "game/yw.h"
#include "game/yw_bot.h"
#include "game/yparobo.h"
#include "gui/button.h"
#include "platform/windp.h"
#include "system/sound.h"
#include "system/system.h"
#include "world/bot.h"

namespace
{

constexpr uint32_t BOT_JOIN_TIME = 5 * 60 * 1000;       // it gives up after that
constexpr uint32_t BOT_CLICK_TIME = 1000;               // between two buttons
constexpr int32_t BOT_LEAVE_TIME = 10 * 1024;           // it stays that long when all is over

// A share says how much a Host Station cares about something: it acts again after
// (100 - share) percent of game.timeline, which is ten minutes. FirstMove and FirstAttack
// are the milliseconds before it goes for anybody, or for a Host Station.
struct TBotSkill
{
    int Conquer;        // takes sectors
    int Defend;         // hunts intruders
    int Recon;
    int HostStations;
    int Power;
    int Radar;
    int Flak;
    int Relocate;
    int FirstMove;
    int FirstAttack;
    int OrderPause;     // how long a squad may stand around before it takes the next sector
};

const TBotSkill BotSkills[World::TBot::SKILL_COUNT] =
{
    {85, 82, 70, 60, 75, 20, 25, 40, 90000, 480000, 240000},
    {95, 95, 88, 82, 92, 35, 55, 70, 20000, 150000,   5000},
    {98, 98, 92, 88, 95, 40, 65, 80,  5000,  90000,   1500},
};

enum BOT_STAGE
{
    STAGE_START,
    STAGE_JOINING,
    STAGE_LOBBY,
    STAGE_MATCH
};

World::TBot bot;
BOT_STAGE stage = STAGE_START;
bool watched = false;
uint32_t nextClick = 0;
int32_t leaveTime = 0;

std::string BotFolder()
{
    return "env/" + bot.Name;
}

bool IsButtonEnabled(NC_STACK_button *screen, int widget)
{
    const int index = screen->GetIndexByID(widget);
    return index >= 0 && !(screen->field_d8[index].flags & NC_STACK_button::FLAG_DISABLED);
}

bool IsAlive(const NC_STACK_ypabact *unit)
{
    return unit->_status != BACT_STATUS_DEAD &&
           !(unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_CLEAN));
}

void Silence()
{
    SFXEngine::SFXe.setMasterVolume(0);
    SFXEngine::SFXe.SetMusicVolume(0);
}

// Gives the Host Station of this player to the station AI. It plays the enemies in the
// campaign too, but not as well (yparobo_ai_skilled.cpp).
void BeginMatch(NC_STACK_yparobo *station)
{
    const TBotSkill &ai = BotSkills[bot.Skill];

    station->setBACT_inputting(false);
    station->_roboState &= ~NC_STACK_yparobo::ROBOSTATE_PLAYERROBO;

    station->setROBO_epConquer(ai.Conquer);
    station->setROBO_epDefense(ai.Defend);
    station->setROBO_epReconnoitre(ai.Recon);
    station->setROBO_epRobo(ai.HostStations);
    station->setROBO_epPower(ai.Power);
    station->setROBO_epRadar(ai.Radar);
    station->setROBO_epSafety(ai.Flak);
    station->setROBO_epChangeplace(ai.Relocate);

    station->setROBO_conDelay(ai.FirstMove);
    station->setROBO_recDelay(ai.FirstMove);
    station->setROBO_radDelay(ai.FirstMove);
    station->setROBO_safDelay(ai.FirstMove);
    station->setROBO_cplDelay(ai.FirstMove);
    station->setROBO_robDelay(ai.FirstAttack);
    station->setROBO_defDelay(0);
    station->setROBO_powDelay(0);

    station->_roboSkilled = true;
    station->_roboOrderPause = ai.OrderPause;

    // What a person has for building at the start. The AI has another purse for that.
    station->_roboVehicleSpare = station->_roboEnergyLife;

    ypa_log_out("Bot: plays owner %d, skill %d\n", station->_owner, bot.Skill);
}

void UpdateMatch(NC_STACK_ypaworld *world)
{
    NC_STACK_yparobo *station = dynamic_cast<NC_STACK_yparobo *>(world->_userRobo);
    if ( !station )
        return;

    if ( stage != STAGE_MATCH )
    {
        stage = STAGE_MATCH;
        leaveTime = 0;
        Silence();
        BeginMatch(station);
    }

    // The window starts minimized. Nothing is drawn until somebody opens it to watch the bot.
    // Not every system says that a window which was made minimized is hidden.
    const System::WindowActivity activity = System::GetWindowActivity();
    if ( activity != System::WindowActivity::Unfocused )
        watched = activity == System::WindowActivity::Active;

    world->setYW_dontRender(!watched);
    if ( !watched )
        world->_transientVPs.clear();                   // effects only end when they are drawn

    bool enemies = false;
    for (const NC_STACK_ypabact *unit : world->_unitsList)
    {
        if ( unit->_bact_type == BACT_TYPES_ROBO && unit->_owner != station->_owner && IsAlive(unit) )
            enemies = true;
    }

    if ( IsAlive(station) && enemies && world->_netDriver->IsConnected() )
    {
        leaveTime = 0;
    }
    else if ( !leaveTime )
    {
        leaveTime = std::max(1, world->_timeStamp + BOT_LEAVE_TIME);
        ypa_log_out("Bot: %s\n", !IsAlive(station) ? "lost its Host Station" :
                                 enemies ? "lost the connection" : "is the last one");
    }
    else if ( world->_timeStamp > leaveTime && world->_levelInfo.State != TLevelInfo::STATE_ABORTED )
    {
        // As the exit menu does it.
        world->_levelInfo.State = TLevelInfo::STATE_ABORTED;
        world->NetSendExitMsg(1);
    }
}

// The menus. Returns false when there is nothing left to do here.
bool UpdateMenu(NC_STACK_ypaworld *world)
{
    UserData *shell = world->_GameShell;

    if ( stage == STAGE_MATCH )
        return false;

    if ( stage == STAGE_LOBBY )
    {
        if ( shell->EnvMode == ENVMODE_NETPLAY && world->_netDriver->IsConnected() )
            return true;

        ypa_log_out("Bot: the lobby is closed\n");
        return false;
    }

    // Nobody is there to read why joining failed.
    if ( shell->_menuMsgBox && shell->_menuMsgBox->IsEnabled() )
        shell->_menuMsgBox->SetEnable(false);

    if ( SDL_GetTicks() > BOT_JOIN_TIME )
    {
        ypa_log_out("Bot: could not join %s\n", bot.Address.c_str());
        return false;
    }

    if ( shell->EnvMode == ENVMODE_TITLE )
        shell->GameShellUiOpenNetwork();
    else if ( shell->EnvMode == ENVMODE_NETPLAY && shell->netSelMode == UserData::NETSCREEN_INSESSION )
        stage = STAGE_LOBBY;

    return true;
}

}

namespace Bot
{

bool Init()
{
    const std::string problem = World::ReadBot(System::GetCmdLineArray(), &bot);
    if ( !problem.empty() )
    {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "OpenNeoUA", problem.c_str(), nullptr);
        return false;
    }

    if ( bot.Owner )
    {
        uaCreateDir(BotFolder());
        yw_SetLogFolder(BotFolder());
    }
    return true;
}

bool Update(NC_STACK_ypaworld *world)
{
    if ( !bot.Owner )
        return true;

    if ( stage == STAGE_START )
    {
        stage = STAGE_JOINING;

        // The profile has been read, and it belongs to the player. From now on the bot
        // writes into a folder of its own.
        Common::Env.SetPrefix("env", BotFolder());
        Common::Env.SetPrefix("save", BotFolder());

        SDL_SetWindowTitle(System::GetWindow(), (bot.Name + " - OpenNeoUA").c_str());
        Silence();
        ypa_log_out("Bot: joins %s as %s\n", bot.Address.c_str(), bot.Name.c_str());
    }

    if ( world->_GameShell->HasInited )
        return UpdateMenu(world);

    if ( !world->_isNetGame )
        return true;
    if ( world->_isNetGameStarted )
        UpdateMatch(world);
    else if ( !world->_netDriver->IsConnected() )   // while it waits for the others to load
        return false;
    return true;
}

uint16_t NetworkButton(UserData *shell)
{
    const uint32_t now = SDL_GetTicks();
    if ( !bot.Owner || now < nextClick || shell->EnvMode != ENVMODE_NETPLAY )
        return 0;

    NC_STACK_windp *driver = shell->p_YW->_netDriver;

    // Two bots never press at the same time, or they could both take the same faction again
    // and again.
    nextClick = now + BOT_CLICK_TIME + 150 * std::max(0, (int)driver->GetMyIndex());

    switch ( shell->netSelMode )
    {
    case UserData::NETSCREEN_MODE_SELECT:
        shell->netSel = 1;                              // join
        return World::BOT_CODE_OK;

    case UserData::NETSCREEN_ENTER_NAME:
        shell->netName = bot.Name;
        return World::BOT_CODE_OK;

    case UserData::NETSCREEN_ENTER_IP:                  // and again, until somebody is there
        shell->netName = bot.Address;
        return World::BOT_CODE_OK;

    case UserData::NETSCREEN_INSESSION:
    {
        World::TBotLobby lobby;
        lobby.Own = shell->SelectedFraction;
        lobby.Ready = shell->rdyStart;
        lobby.MayBeReady = shell->isWelcmd;

        for (const World::TBotFaction &faction : World::BotFactions)
        {
            if ( IsButtonEnabled(shell->network_button, faction.Widget) )
                lobby.Offered |= 1u << faction.Owner;
        }
        for (const TDPPlayerData &player : driver->GetPlayersData())
        {
            if ( player.IsItMe() )
                continue;

            const uint32_t faction = shell->lobbyPlayers[player.Index].NetFraction;
            const int wish = World::BotWish(player.name);
            if ( wish && faction != 1u << wish )
                lobby.Spare |= faction;
            else
                lobby.Taken |= faction;
        }
        return World::BotLobbyButton(bot, lobby);
    }

    default:
        return 0;
    }
}

}
