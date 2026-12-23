// The arena modes in the engine: see world/arena.h.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "common/includes.h"
#include "game/yw.h"
#include "game/yparobo.h"
#include "locale/locale.h"

namespace
{

// How long the result stays on screen before the arena closes.
constexpr int32_t ARENA_END_DELAY = 10 * 1024;
// How often a carrier's orders are checked.
constexpr int32_t ARENA_ORDER_INTERVAL = 2 * 1024;

// The multiplayer maps say nothing about how an AI should play them, because on the PC
// only people do. A share says how much a Host Station cares about something: it acts
// again after (100 - share) percent of game.timeline, which is ten minutes. FirstMove and
// FirstAttack are the milliseconds before it goes for anybody, or for a Host Station.
//
// Host Stations are attacked in Deathmatch only. With such attacks most of the matches
// between four factions end within five minutes, before anyone has captured a flag.
struct TArenaSkill
{
    int Conquer;        // takes sectors and goes for flags
    int Defend;         // hunts intruders and the thief of its own flag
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

// A flag needs somebody who can bring it home. In the prototype a gun takes it as well,
// and a Host Station whose guns reach the flag scores with every shot.
bool ArenaCanCarry(const NC_STACK_ypabact *unit)
{
    if ( !ArenaAlive(unit) || !unit->_pSector )
        return false;

    switch ( unit->_bact_type )
    {
    case BACT_TYPES_BACT:
    case BACT_TYPES_TANK:
    case BACT_TYPES_ZEPP:
    case BACT_TYPES_FLYER:
    case BACT_TYPES_UFO:
    case BACT_TYPES_CAR:
        return true;

    default:
        return false;
    }
}

}

// "Ghorkov" as in "the Ghorkov flag". The game's own name is "Ghorkovs".
std::string ArenaFactionWord(int owner)
{
    if ( owner < 1 || owner > 6 )
        return Locale::Text::OpenUA(Locale::OUA_UNKNOWN);
    return Locale::Text::OpenUA(Locale::OUA_ARENA_OF_RESISTANCE + owner - 1);
}

// ---------------------------------------------------------------- the match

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
        robo.RobBudget = _arena.Setup.Mode == World::TArenaSetup::MODE_CTF ? 0 : ai.HostStations;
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

    if ( setup.Mode == World::TArenaSetup::MODE_CTF )
        _arena.Flags.Start(setup.ScoreLimit);

    for ( NC_STACK_ypabact *unit : _unitsList )
    {
        const int owner = unit->_owner;
        if ( unit->_bact_type != BACT_TYPES_ROBO || owner < 1 || owner >= World::TArena::OwnerCount ||
             _arena.TookPart[owner] )
            continue;

        _arena.TookPart[owner] = true;

        if ( _arena.Flags.AddFlag(owner, unit->_pSector->Id) )
        {
            // An AI leaves alone the sectors it owns, and with them a flag. On a few maps
            // a Host Station starts on the ground of another faction.
            if ( unit->_pSector->owner != owner )
                CellSetOwner(unit->_pSector, owner);
        }

        // At a street corner of the sector, away from the Host Station, which would hide
        // it otherwise, and broadside to it.
        const vec2d center = World::SectorIDToCenterPos2(unit->_cellId);
        const vec2d side(unit->_position.x > center.x ? -1.0 : 1.0,
                         unit->_position.z > center.y ? -1.0 : 1.0);
        _arena.FlagPos[owner] = center + side * 150.0;
        _arena.FlagWind[owner] = vec2d(side.y, -side.x) * std::sqrt(0.5);

        ypa_log_out("Arena: owner %d, Host Station %d, flag home at sector %d %d\n",
                    owner, unit->_vehicleID, unit->_cellId.x, unit->_cellId.y);
    }

    _lvlPrimevalTypeMap = _lvlTypeMap;
    _lvlPrimevalOwnMap = _lvlOwnMap;

    ypa_log_out("Arena: level %d, mode %d, skill %d, player is owner %d, limit %d\n",
                setup.LevelID, setup.Mode, setup.Skill, _arena.PlayerOwner, setup.ScoreLimit);
    return true;
}

void NC_STACK_ypaworld::ArenaMessage(const std::string &text)
{
    yw_arg159 msg;
    msg.unit = NULL;
    msg.Priority = 90;
    msg.txt = text;
    msg.MsgID = 0;
    ypaworld_func159(&msg);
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

    if ( _arena.IsCTF() )
    {
        World::FlagMatch &flags = _arena.Flags;

        for (int owner = 1; owner < World::TArena::OwnerCount; owner++)
        {
            const World::FlagMatch::Flag flag = flags.GetFlag(owner);
            if ( !flag.carrier )
                continue;

            NC_STACK_ypabact *carrier = FindLiveBactByGid(flag.carrier);
            if ( !ArenaCanCarry(carrier) || carrier->_owner != flag.carrierOwner )
            {
                flags.UnitLost(flag.carrier);
                continue;
            }

            const NC_STACK_ypabact *host = hosts[flag.carrierOwner];
            flags.CarrierAt(flag.carrier, carrier->_pSector->Id, host ? host->_pSector->Id : -1);
        }

        for (const World::FlagMatch::Event &event : flags.TakeEvents())
            ArenaFlagEvent(event);

        if ( _timeStamp - _arena.OrderTime >= ARENA_ORDER_INTERVAL )
        {
            _arena.OrderTime = _timeStamp;
            ArenaCheckCarriers();
        }

        if ( flags.Over() )
            ArenaDecide(flags.Winner());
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

void NC_STACK_ypaworld::ArenaFlagEvent(const World::FlagMatch::Event &event)
{
    using Event = World::FlagMatch::Event;
    using Locale::Text;

    static const char *const names[] = {"taken", "returned", "captured", "won"};
    ypa_log_out("Arena: %d flag of owner %d %s by owner %d, unit %u, score %d\n", _timeStamp,
                event.flagOwner, names[event.kind], event.byOwner, event.unit,
                _arena.Flags.Score(event.byOwner));

    const bool mine = event.flagOwner == _arena.PlayerOwner;
    const bool me = event.byOwner == _arena.PlayerOwner;
    NC_STACK_ypabact *unit = FindLiveBactByGid(event.unit);

    switch ( event.kind )
    {
    case Event::Taken:
        if ( me )
            ArenaMessage(fmt::sprintf(Text::OpenUA(Locale::OUA_ARENA_YOU_TOOK), ArenaFactionWord(event.flagOwner)));
        else if ( mine )
            ArenaMessage(fmt::sprintf(Text::OpenUA(Locale::OUA_ARENA_YOURS_TAKEN), ArenaFactionWord(event.byOwner)));
        else
            ArenaMessage(fmt::sprintf(Text::OpenUA(Locale::OUA_ARENA_TAKEN), ArenaFactionWord(event.byOwner),
                                      ArenaFactionWord(event.flagOwner)));

        // The player gives their own orders.
        if ( !me || IsSpectatorControlled() )
            ArenaSendHome(unit);
        break;

    case Event::Returned:
        ArenaMessage(mine ? Text::OpenUA(Locale::OUA_ARENA_YOURS_BACK)
                          : fmt::sprintf(Text::OpenUA(Locale::OUA_ARENA_BACK), ArenaFactionWord(event.flagOwner)));
        break;

    case Event::Captured:
        if ( me )
            ArenaMessage(fmt::sprintf(Text::OpenUA(Locale::OUA_ARENA_YOU_SCORED), ArenaFactionWord(event.flagOwner)));
        else if ( mine )
            ArenaMessage(fmt::sprintf(Text::OpenUA(Locale::OUA_ARENA_SCORED_YOURS), ArenaFactionWord(event.byOwner)));
        else
            ArenaMessage(fmt::sprintf(Text::OpenUA(Locale::OUA_ARENA_SCORED), ArenaFactionWord(event.byOwner),
                                      ArenaFactionWord(event.flagOwner)));

        // Its job is done: the squad stops here and is free for the next one.
        if ( unit && (!me || IsSpectatorControlled()) && !_arena.Flags.Carries(event.unit) )
        {
            NC_STACK_ypabact *leader = ArenaLeaderOf(unit);
            leader->_status_flg &= ~(BACT_STFLAG_WAYPOINT | BACT_STFLAG_WAYPOINTCCL);
            leader->_waypoints_count = 0;

            setTarget_msg stop;
            stop.tgt_type = BACT_TGT_TYPE_CELL;
            stop.priority = 0;
            stop.tgt_pos = leader->_position;
            leader->SetTarget(&stop);
        }
        break;

    case Event::Won:
        break;
    }
}

// ---------------------------------------------------------------- what the engine asks

bool NC_STACK_ypaworld::ArenaGroundHit(const yw_arg129 *arg, const Common::Point &sector)
{
    if ( !_arena.IsCTF() || !IsSector(sector) )
        return false;

    const NC_STACK_ypabact *shooter = ArenaCanCarry(arg->unit) ? arg->unit : NULL;
    return _arena.Flags.Shot(_cells(sector).Id, shooter ? shooter->_gid : 0, shooter ? shooter->_owner : 0);
}

bool NC_STACK_ypaworld::ArenaIsFlagHome(const Common::Point &sector, int notOwner) const
{
    return _arena.IsCTF() && IsSector(sector) &&
           _arena.Flags.IsEnemyHome(sector.y * _mapSize.x + sector.x, notOwner);
}

NC_STACK_ypabact *NC_STACK_ypaworld::ArenaThiefOf(int owner)
{
    if ( !_arena.IsCTF() )
        return NULL;

    const uint32_t gid = _arena.Flags.GetFlag(owner).carrier;
    return gid ? FindLiveBactByGid(gid) : NULL;
}

bool NC_STACK_ypaworld::ArenaIsThiefOf(const NC_STACK_ypabact *unit, int owner) const
{
    return unit && _arena.IsCTF() && _arena.Flags.GetFlag(owner).carrier == (uint32_t)unit->_gid;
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

// ---------------------------------------------------------------- the AI's carriers

NC_STACK_ypabact *NC_STACK_ypaworld::ArenaLeaderOf(NC_STACK_ypabact *unit)
{
    while ( unit->_parent && unit->_parent != unit->_host_station &&
            unit->_parent->_bact_type != BACT_TYPES_ROBO )
        unit = unit->_parent;
    return unit;
}

// The whole squad goes, as in the prototype. Everybody drives to the middle of the
// sector the Host Station is in, because a unit that only follows the Host Station
// stops short of it, and that can be the sector next door.
void NC_STACK_ypaworld::ArenaSendHome(NC_STACK_ypabact *carrier)
{
    if ( !carrier || !carrier->_host_station || !ArenaAlive(carrier->_host_station) )
        return;

    NC_STACK_ypabact *leader = ArenaLeaderOf(carrier);
    if ( leader->_oflags & BACT_OFLAG_USERINPT )
        return;

    leader->ChangeEscapeFlag(false);
    leader->_status_flg &= ~(BACT_STFLAG_WAYPOINT | BACT_STFLAG_WAYPOINTCCL | BACT_STFLAG_UNUSE);
    leader->_waypoints_count = 0;
    leader->_m_cmdID = 0;
    leader->_m_owner = 0;

    setTarget_msg forget;
    forget.tgt_type = BACT_TGT_TYPE_NONE;
    forget.priority = 1;
    leader->SetTarget(&forget);
    for ( NC_STACK_ypabact *kid : leader->_kidList )
    {
        kid->_status_flg &= ~BACT_STFLAG_UNUSE;
        if ( ArenaAlive(kid) )
            kid->SetTarget(&forget);
    }

    // Below 50 a squad leaves alone whoever does not stand in its way.
    leader->setBACT_aggression(49);

    const vec2d home = World::SectorIDToCenterPos2(carrier->_host_station->_cellId);

    if ( leader->IsNeedsWaypoints() )
    {
        bact_arg124 path;
        path.steps_cnt = 32;
        path.from = leader->_position.XZ();
        path.to = home;
        path.field_12 = 1;
        if ( leader->SetPath(&path) )
            return;
    }

    setTarget_msg go;
    go.tgt_type = BACT_TGT_TYPE_CELL;
    go.priority = 0;
    go.tgt_pos = vec3d::X0Z(home);
    leader->SetTarget(&go);
}

// A squad can lose its way home: it arrives while the Host Station has moved on, or its
// leader dies and the next one stands still.
void NC_STACK_ypaworld::ArenaCheckCarriers()
{
    for (int owner = 1; owner < World::TArena::OwnerCount; owner++)
    {
        const World::FlagMatch::Flag &flag = _arena.Flags.GetFlag(owner);
        if ( !flag.carrier || (flag.carrierOwner == _arena.PlayerOwner && !IsSpectatorControlled()) )
            continue;

        NC_STACK_ypabact *carrier = FindLiveBactByGid(flag.carrier);
        if ( !carrier || !carrier->_host_station )
            continue;

        const vec2d home = World::SectorIDToCenterPos2(carrier->_host_station->_cellId);
        vec2d heading = carrier->_primTpos.XZ();
        if ( (carrier->_status_flg & BACT_STFLAG_WAYPOINT) && carrier->_waypoints_count > 0 )
            heading = carrier->_waypoints[carrier->_waypoints_count - 1].XZ();

        if ( carrier->_status == BACT_STATUS_IDLE || carrier->_primTtype != BACT_TGT_TYPE_CELL ||
             (heading - home).length() > 600.0 )
            ArenaSendHome(carrier);
    }
}
