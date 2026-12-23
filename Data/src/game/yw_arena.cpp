// The arena modes in the engine: see world/arena.h.

#include <algorithm>
#include <vector>
#include "common/includes.h"
#include "game/yw.h"
#include "game/yparobo.h"

namespace
{

// How long the result stays on screen before the arena closes.
constexpr int32_t ARENA_END_DELAY = 10 * 1024;

// The multiplayer maps say nothing about how an AI should play them, because on the PC
// only people do. A share says how much a Host Station cares about something: it acts
// again after (100 - share) percent of game.timeline, which is ten minutes. FirstMove and
// FirstAttack are the milliseconds before it goes for anybody, or for a Host Station.
struct TArenaSkill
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
};

const TArenaSkill ArenaSkills[World::TArenaSetup::SKILL_COUNT] =
{
    {85, 82, 70, 60, 75, 20, 25,  0, 90000, 480000},
    {92, 92, 82, 75, 88, 30, 45, 10, 45000, 240000},
    {98, 98, 92, 88, 95, 40, 65, 20,  5000,  90000},
};

// The Host Station of a faction. The network game chooses it like this and ignores what
// the map says, so nobody ever noticed that a few maps say something else: The Race, for
// one, gives everybody the Resistance's. The prototype's own copy of that map is right.
int ArenaHostStation(const MapRobo &robo)
{
    switch ( robo.Owner )
    {
    case World::OWNER_RESIST:
        return 56;
    case World::OWNER_GHOR:
        return 57;
    case World::OWNER_MYKO:
        return 58;
    case World::OWNER_TAER:
        return 60;
    default:
        return robo.VhclID;
    }
}

bool ArenaAlive(const NC_STACK_ypabact *unit)
{
    return unit && unit->_status != BACT_STATUS_DEAD && unit->_status != BACT_STATUS_CREATE &&
           !(unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_CLEAN));
}

}

std::vector<MapRobo> NC_STACK_ypaworld::ArenaRobos(std::vector<MapRobo> robos) const
{
    // The first one is the player's.
    for (size_t i = 0; i < robos.size(); i++)
    {
        if ( robos[i].Owner == _arena.Setup.Owner )
        {
            std::rotate(robos.begin(), robos.begin() + i, robos.begin() + i + 1);
            break;
        }
    }

    const int skill = std::max(0, std::min(_arena.Setup.Skill, World::TArenaSetup::SKILL_COUNT - 1));
    const TArenaSkill &ai = ArenaSkills[skill];

    // The player's Host Station gets them too, for Spectator Mode.
    for (MapRobo &robo : robos)
    {
        robo.VhclID = ArenaHostStation(robo);

        robo.ConBudget = ai.Conquer;
        robo.DefBudget = ai.Defend;
        robo.RecBudget = ai.Recon;
        robo.RobBudget = ai.HostStations;
        robo.PowBudget = ai.Power;
        robo.RadBudget = ai.Radar;
        robo.SafBudget = ai.Flak;
        robo.CplBudget = ai.Relocate;

        robo.ConDelay = robo.RecDelay = robo.RadDelay = robo.SafDelay = ai.FirstMove;
        robo.RobDelay = robo.CplDelay = ai.FirstAttack;
        robo.DefDelay = robo.PowDelay = 0;
    }

    return robos;
}

bool NC_STACK_ypaworld::ArenaCreateLevel()
{
    const World::TArenaSetup setup = _arena.Setup;
    _arena = World::TArena();
    _arena.Setup = setup;
    _arena.Running = true;

    yw_arg161 level;
    level.lvlID = setup.LevelID;
    level.field_4 = 0;

    if ( !ypaworld_func161(&level) || !_userRobo )
    {
        _arena.Running = false;
        return false;
    }

    _arena.PlayerOwner = _userRobo->_owner;

    for ( NC_STACK_ypabact *unit : _unitsList )
    {
        const int owner = unit->_owner;
        if ( unit->_bact_type != BACT_TYPES_ROBO || owner < 1 || owner >= World::TArena::OwnerCount ||
             _arena.TookPart[owner] )
            continue;

        _arena.TookPart[owner] = true;

        ypa_log_out("Arena: owner %d, Host Station %d at sector %d %d\n",
                    owner, unit->_vehicleID, unit->_cellId.x, unit->_cellId.y);
    }

    ypa_log_out("Arena: level %d, skill %d, player is owner %d\n",
                setup.LevelID, setup.Skill, _arena.PlayerOwner);
    return true;
}

void NC_STACK_ypaworld::ArenaDecide(int winner)
{
    if ( _arena.Decided() )
        return;

    _arena.Winner = winner;
    _arena.EndTime = _timeStamp;
    ypa_log_out("Arena: %d decided, owner %d wins\n", _timeStamp, winner);
    ArenaLogScores();
}

void NC_STACK_ypaworld::ArenaLogScores() const
{
    for (int owner = 1; owner < World::TArena::OwnerCount; owner++)
    {
        if ( _arena.TookPart[owner] )
            ypa_log_out("Arena: %d score of owner %d: %d\n", _timeStamp, owner, _arena.Score(owner));
    }
}

void NC_STACK_ypaworld::ArenaUpdate()
{
    if ( !_arena.Running || !_userRobo )
        return;

    std::array<NC_STACK_ypabact *, World::TArena::OwnerCount> hosts{};
    int living = 0;
    int lastLiving = 0;

    for ( NC_STACK_ypabact *unit : _unitsList )
    {
        const int owner = unit->_owner;
        if ( unit->_bact_type == BACT_TYPES_ROBO && owner > 0 && owner < World::TArena::OwnerCount &&
             !hosts[owner] && ArenaAlive(unit) && unit->_pSector && unit->_energy > 0 )
        {
            hosts[owner] = unit;
            living++;
            lastLiving = owner;
        }
    }

    // Without a Host Station a player has lost, whoever else is left.
    if ( !hosts[_arena.PlayerOwner] )
        ArenaDecide(living == 1 ? lastLiving : 0);
    else if ( living < 2 )
        ArenaDecide(lastLiving);

    if ( _arena.Decided() && _timeStamp - _arena.EndTime >= ARENA_END_DELAY &&
         _levelInfo.State == TLevelInfo::STATE_PLAYING )
        _levelInfo.State = TLevelInfo::STATE_ABORTED;
}

void NC_STACK_ypaworld::ArenaUnitKilled(const NC_STACK_ypabact *unit)
{
    if ( !_arena.Running || _arena.Decided() || !unit->_killer || unit->_bact_type == BACT_TYPES_MISSLE )
        return;

    // A Host Station takes its units with it. Only the Host Station counts. It is still
    // called alive while they die, but it has no energy left.
    if ( unit->_bact_type != BACT_TYPES_ROBO && unit->_host_station &&
         (!ArenaAlive(unit->_host_station) || unit->_host_station->_energy <= 0) )
        return;

    const int by = unit->_killer->_owner;
    if ( by > 0 && by < World::TArena::OwnerCount && unit->_owner && unit->_owner != by )
        _arena.Kills[by]++;
}
