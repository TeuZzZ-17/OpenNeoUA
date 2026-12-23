#include "flagmatch.h"

namespace World
{

void FlagMatch::Start(int scoreLimit)
{
    Stop();
    _active = true;
    _scoreLimit = scoreLimit > 0 ? scoreLimit : DefaultScoreLimit;
}

void FlagMatch::Stop()
{
    *this = FlagMatch();
}

bool FlagMatch::AddFlag(int owner, int32_t home)
{
    if ( !_active || !Valid(owner) || home < 0 || _flags[owner].inPlay )
        return false;

    _flags[owner].inPlay = true;
    _flags[owner].home = home;
    return true;
}

bool FlagMatch::Shot(int32_t sector, uint32_t shooter, int shooterOwner)
{
    if ( !_active || !IsHome(sector) )
        return false;

    // Two Host Stations could start in one sector. The first flag at home there is
    // the one a shot reaches, as in the prototype.
    for (int owner = 1; owner < OwnerCount; owner++)
    {
        Flag &flag = _flags[owner];

        if ( !flag.inPlay || flag.home != sector || flag.carrier )
            continue;

        if ( !Over() && shooter && Valid(shooterOwner) && shooterOwner != owner )
        {
            flag.carrier = shooter;
            flag.carrierOwner = shooterOwner;
            _events.push_back({Event::Taken, (uint8_t)owner, (uint8_t)shooterOwner, shooter});
        }
        break;
    }

    return true;
}

void FlagMatch::CarrierAt(uint32_t unit, int32_t sector, int32_t hostSector)
{
    if ( !_active || !unit || hostSector < 0 || sector != hostSector )
        return;

    for (int owner = 1; owner < OwnerCount; owner++)
    {
        Flag &flag = _flags[owner];

        if ( !flag.inPlay || flag.carrier != unit )
            continue;

        const uint8_t by = flag.carrierOwner;
        flag.carrier = 0;
        flag.carrierOwner = 0;

        // Once somebody has won, a flag still goes home but nothing counts.
        if ( Over() )
            continue;

        _scores[by]++;
        _events.push_back({Event::Captured, (uint8_t)owner, by, unit});

        if ( _scores[by] >= _scoreLimit )
        {
            _winner = by;
            _events.push_back({Event::Won, 0, by, unit});
        }
    }
}

void FlagMatch::UnitLost(uint32_t unit)
{
    if ( !_active || !unit )
        return;

    for (int owner = 1; owner < OwnerCount; owner++)
    {
        Flag &flag = _flags[owner];

        if ( !flag.inPlay || flag.carrier != unit )
            continue;

        _events.push_back({Event::Returned, (uint8_t)owner, flag.carrierOwner, unit});
        flag.carrier = 0;
        flag.carrierOwner = 0;
    }
}

bool FlagMatch::IsHome(int32_t sector) const
{
    return IsEnemyHome(sector, 0);
}

bool FlagMatch::IsEnemyHome(int32_t sector, int owner) const
{
    if ( !_active || sector < 0 )
        return false;

    for (int i = 1; i < OwnerCount; i++)
    {
        if ( i != owner && _flags[i].inPlay && _flags[i].home == sector )
            return true;
    }
    return false;
}

bool FlagMatch::Carries(uint32_t unit) const
{
    if ( !_active || !unit )
        return false;

    for (const Flag &flag : _flags)
    {
        if ( flag.inPlay && flag.carrier == unit )
            return true;
    }
    return false;
}

std::vector<FlagMatch::Event> FlagMatch::TakeEvents()
{
    std::vector<Event> events;
    events.swap(_events);
    return events;
}

}
