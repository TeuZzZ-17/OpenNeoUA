// How a Host Station plays that wants to win: the bots, see world/bot.h.
// The enemies of the campaign do none of this. Their levels are made for them as they are.
// What is here has beaten the same AI without it, on the multiplayer maps.

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>
#include "game/yparobo_internal.h"

// What the station remembers of every sector, in energy of units.
struct TStationMemory
{
    struct TSquad
    {
        int Target = -1;
        int Place = 0;
        float Energy = 0;
        bool Alive = false;
    };

    std::vector<float> Guns;                // guns and Host Stations it has seen there
    std::vector<float> Losses;              // squads that did not come back from there
    std::map<uint32_t, TSquad> Squads;      // where it has sent them, by command ID
    std::map<int, Common::Point> Stations;  // where it has last seen the other ones, by owner
    bool MustLeave = false;                 // a stronger one is near
    int Delay = 0;
};

namespace
{

constexpr int MEMORY_INTERVAL = 1000;           // ms
constexpr float LOSSES_FADE = 0.997f;           // half is forgotten after four minutes
constexpr int ROUTES = 4;                       // so many ways are tried for a squad
constexpr float STATION_DISTANCE = 4.0f;        // it goes no nearer to another station, in sectors
constexpr float STATION_ALARM = 3.0f;           // and leaves when a stronger one is as near as that

bool IsEnemy(const NC_STACK_ypabact *unit, int owner)
{
    return unit->_owner && unit->_owner != owner && unit->_status != BACT_STATUS_DEAD &&
           unit->_bact_type != BACT_TYPES_MISSLE && !unit->IsIgnoredByAI();
}

bool IsGun(const NC_STACK_ypabact *unit)
{
    return unit->_bact_type == BACT_TYPES_GUN;
}

float GetSquadEnergy(NC_STACK_ypabact *squad)
{
    bact_arg81 sum;
    sum.enrg_type = 1;
    sum.enrg_sum = 0;
    squad->GetSummary(&sum);
    return sum.enrg_sum;
}

}

// Without a power station it earns nothing at all.
bool NC_STACK_yparobo::NeedsPower() const
{
    return _world->_reloadRatioClamped[_owner] < 0.0001f;
}

void NC_STACK_yparobo::RememberOrder(const NC_STACK_ypabact *squad, const Common::Point &sc)
{
    if ( _roboMemory && _world->IsGamePlaySector(sc) )
        _roboMemory->Squads[squad->_commandID].Target = _world->SectorAt(sc).Id;
}

// Looks around once a second.
void NC_STACK_yparobo::AI_remember(update_msg *arg)
{
    if ( !_roboMemory )
    {
        _roboMemory = std::make_shared<TStationMemory>();
        _roboMemory->Guns.assign(_world->Sectors().size(), 0.0f);
        _roboMemory->Losses.assign(_world->Sectors().size(), 0.0f);
    }
    TStationMemory &memory = *_roboMemory;

    memory.Delay -= arg->frameTime;
    if ( memory.Delay > 0 )
        return;
    memory.Delay = MEMORY_INTERVAL;

    memory.MustLeave = false;
    for (const cellArea &cell : _world->Sectors())
    {
        if ( !cell.IsCanSee(_owner) )
            continue;

        for (auto it = memory.Stations.begin(); it != memory.Stations.end(); )
            it = it->second == cell.CellId ? memory.Stations.erase(it) : std::next(it);

        float guns = 0;
        for (const NC_STACK_ypabact *unit : cell.unitsList)
        {
            if ( !IsEnemy(unit, _owner) )
                continue;
            if ( IsGun(unit) )
                guns += 25000.0f;
            if ( unit->_bact_type != BACT_TYPES_ROBO )
                continue;

            guns += 60000.0f;
            memory.Stations[unit->_owner] = cell.CellId;
            if ( cell.CellId.LengthTo<float>(_cellId) <= STATION_ALARM && unit->_energy * 1.2f > _energy )
                memory.MustLeave = true;
        }
        memory.Guns[cell.Id] = guns;
    }

    // On its way it looks where it is going.
    if ( memory.MustLeave && _roboBuildingDuty == ROBOSTATE_CHANGEPLACE )
    {
        const Common::Point goal(_roboBuildingCellID % _wrldSectors.x, _roboBuildingCellID / _wrldSectors.x);
        if ( GetStationDistance(goal) < STATION_DISTANCE )
        {
            setTarget_msg stop;
            stop.tgt_type = BACT_TGT_TYPE_NONE;
            stop.priority = 0;
            SetTarget(&stop);

            _roboBuildingDuty = 0;
            _roboState &= ~ROBOSTATE_FOUNDPLACE;
            _roboPositionValue = 0;
            _roboPositionCellIndex = 0;
        }
    }

    for (float &loss : memory.Losses)
        loss *= LOSSES_FADE;

    for (auto &squad : memory.Squads)
        squad.second.Alive = false;
    for (NC_STACK_ypabact *squad : _kidList)
    {
        if ( IsGun(squad) || squad->_status == BACT_STATUS_DEAD || (squad->_status_flg & BACT_STFLAG_DEATH1) )
            continue;
        TStationMemory::TSquad &known = memory.Squads[squad->_commandID];
        known.Place = squad->_pSector->Id;
        known.Energy = std::max(known.Energy, GetSquadEnergy(squad));
        known.Alive = true;
    }
    for (auto it = memory.Squads.begin(); it != memory.Squads.end(); )
    {
        const TStationMemory::TSquad &squad = it->second;
        if ( squad.Alive )
        {
            ++it;
            continue;
        }
        memory.Losses[squad.Place] += squad.Energy;
        if ( squad.Target >= 0 && squad.Target != squad.Place )
            memory.Losses[squad.Target] += squad.Energy;
        it = memory.Squads.erase(it);
    }
}

// How strong somebody has to be there: the guns in reach, what was lost there, and who is
// there now.
float NC_STACK_yparobo::GetDanger(const Common::Point &sc) const
{
    float danger = 0;
    for (int y = -1; y <= 1; y++)
    {
        for (int x = -1; x <= 1; x++)
        {
            const Common::Point near = sc + Common::Point(x, y);
            if ( !_world->IsGamePlaySector(near) )
                continue;
            const int id = _world->SectorAt(near).Id;
            danger += (_roboMemory->Guns[id] + _roboMemory->Losses[id]) * (x || y ? 0.7f : 1.0f);
        }
    }

    const cellArea &cell = _world->SectorAt(sc);
    if ( cell.IsCanSee(_owner) )
    {
        for (const NC_STACK_ypabact *unit : cell.unitsList)
        {
            if ( IsEnemy(unit, _owner) && !IsGun(unit) && unit->_bact_type != BACT_TYPES_ROBO )
                danger += unit->_energy;
        }
    }
    return danger;
}

// The same with the way there.
float NC_STACK_yparobo::GetDangerOnWay(const Common::Point &from, const Common::Point &to) const
{
    if ( !_roboMemory )
        return 0;

    float danger = GetDanger(to);
    const int steps = from.LengthTo<float>(to) * 2.0f;
    Common::Point last = to;
    for (int i = 1; i < steps; i++)
    {
        const Common::Point sc(from.x + (to.x - from.x) * i / steps, from.y + (to.y - from.y) * i / steps);
        if ( !(sc == last) && _world->IsGamePlaySector(sc) )
            danger = std::max(danger, 0.8f * GetDanger(sc));
        last = sc;
    }
    return danger;
}

// The energy of a squad that can take this sector, or 0 when any squad can.
int NC_STACK_yparobo::GetSquadFor(const Common::Point &sc) const
{
    const float danger = GetDangerOnWay(_cellId, sc);
    return danger > 8000.0f ? danger * 1.3f : 0;
}

// Every unit it has makes the next one 5 percent dearer (AllocForce).
bool NC_STACK_yparobo::CanAffordSquad(int energy)
{
    bact_arg81 units;
    units.enrg_type = 3;
    units.enrg_sum = 0;
    GetSummary(&units);
    return GetVehicleBudget(false) / (1.0f + 0.05f * (units.enrg_sum + 4)) >= energy;
}

// Sectors to the nearest Host Station of somebody else, as far as it knows.
float NC_STACK_yparobo::GetStationDistance(const Common::Point &sc) const
{
    float distance = 1000.0f;
    if ( _roboMemory )
    {
        for (const auto &station : _roboMemory->Stations)
            distance = std::min(distance, station.second.LengthTo<float>(sc));
    }
    return distance;
}

bool NC_STACK_yparobo::MustLeave() const
{
    return _roboMemory && _roboMemory->MustLeave;
}

// Where the station would rather be. What it earns there counts more than the neighbours. But
// it stays away from the other stations: their cannons need seconds for one that has spent
// most of its energy.
int NC_STACK_yparobo::RateNewPlace(const Common::Point &sc)
{
    const cellArea &cell = _world->SectorAt(sc);
    if ( sc == _cellId || cell.owner != _owner || !cell.IsCanSee(_owner) )
        return -1;

    const float distance = GetStationDistance(sc);
    if ( distance < STATION_DISTANCE && distance < GetStationDistance(_cellId) + 0.5f )
        return -1;

    // The power under the station, as far as its sectors can use it.
    const float share = _world->_reloadRatioClamped[_owner];
    const float now = _pSector->owner == _owner ? share * _pSector->energy_power : 0.0f;
    const float then = share * cell.energy_power;
    const float value = (sub_4F4E48(sc) + 6.0f * then) * (1.0f - _cellId.LengthTo<float>(sc) / 40.0f);

    if ( MustLeave() )
        return std::max(1.0f, value + (distance < STATION_DISTANCE ? 500.0f : 1000.0f));

    if ( then < now + 6.0f )
        return -1;
    return value > (sub_4F4E48(_cellId) + 6.0f * now) * 1.05f ? value : -1;
}

// The scripts say what a vehicle is good for (value). This adds what it can do and take for
// its price. The jobs are those of TestVehicle.
int NC_STACK_yparobo::RateVehicle(int vehicleID, int job, int value) const
{
    if ( value < 1 || job == 5 || job == 7 )                    // nothing, scouts, supports
        return value;

    const World::TVhclProto &vehicle = _world->GetVhclProtos().at(vehicleID);
    float damage = vehicle.gun_power * 0.5f;                    // a second, when it is near enough

    if ( vehicle.weapon != -1 )
    {
        const World::TWeapProto &weapon = _world->GetWeaponsProtos().at(vehicle.weapon);
        const float factor = job == 1 ? weapon.energy_robo :
                             job == 2 ? weapon.energy_tank :
                             job == 3 ? weapon.energy_flyer :
                             job == 4 ? weapon.energy_heli : 1.0f;
        const float pause = std::max(50, weapon.shot_time) / 1000.0f;
        const float rate = weapon.salve_shots > 1 ?
            weapon.salve_shots / ((weapon.salve_shots - 1) * pause + weapon.salve_delay / 1000.0f) : 1.0f / pause;
        damage += weapon.energy * factor * rate * std::max<int>(1, vehicle.num_weapons);
    }

    const float armour = vehicle.energy / std::max(0.05f, 1.0f - vehicle.shield / 100.0f);
    const float price = vehicle.GetProductionCost() + 5000.0f;  // and its time in the dock
    return value * 100.0f * std::sqrt(damage * armour) / price;
}

// How much a squad wants to go to that sector.
float NC_STACK_yparobo::RateNextSector(const NC_STACK_ypabact *squad, const cellArea &cell)
{
    const Common::Point &sc = cell.CellId;
    float value = 1000.0f / (squad->_cellId.LengthTo<float>(sc) + 1.0f) +
                  400.0f / (_cellId.LengthTo<float>(sc) + 1.0f);

    for (const Common::Point &d : NearDxy)
    {
        if ( _world->IsGamePlaySector(sc + d) && _world->SectorAt(sc + d).owner == _owner )
            value += 10.0f;
    }

    if ( cell.IsCanSee(_owner) )
    {
        if ( cell.PurposeType == cellArea::PT_BUILDINGS )
            value += 60.0f;
        else if ( cell.PurposeType == cellArea::PT_GATEOPENED )
            value += 100.0f;
        else if ( cell.PurposeType == cellArea::PT_POWERSTATION )
            value += 150.0f;
    }
    return value;
}

// A squad that has nothing to do goes and takes the next sector that is not too dangerous for
// it. Without this it waits until the station has a wish for it.
void NC_STACK_yparobo::AI_keepBusy(update_msg *arg)
{
    _roboOrderDelay -= arg->frameTime;
    if ( _roboOrderDelay > 0 )
        return;
    _roboOrderDelay = _roboOrderPause;

    for (NC_STACK_ypabact *squad : _kidList)
    {
        if ( IsGun(squad) || squad->_status != BACT_STATUS_IDLE ||
             (squad->_status_flg & (BACT_STFLAG_UNUSE | BACT_STFLAG_ESCAPE | BACT_STFLAG_WAYPOINT)) ||
             (_roboDockUser && squad->_commandID == _roboDockUser) ||
             _world->TestVehicle(squad->_vehicleID, 6, nullptr) < 1 )
            continue;

        std::vector<std::pair<float, Common::Point>> sectors;
        for (const cellArea &cell : _world->Sectors())
        {
            if ( cell.owner != _owner && _world->IsGamePlaySector(cell.CellId) )
                sectors.emplace_back(RateNextSector(squad, cell), cell.CellId);
        }
        std::sort(sectors.begin(), sectors.end(),
                  [](const auto &a, const auto &b) { return a.first > b.first; });

        const float energy = GetSquadEnergy(squad);
        int routes = 0;
        for (const auto &sector : sectors)
        {
            if ( CountSquadsOnTheirWay(sector.second) || GetDangerOnWay(squad->_cellId, sector.second) > energy * 1.5f )
                continue;

            const vec3d position = World::SectorIDToCenterPos3(sector.second);
            if ( sub_4A5A08(squad, position.x, position.z) )
            {
                squad->setBACT_aggression(60);
                RememberOrder(squad, sector.second);
                break;
            }
            if ( ++routes == ROUTES )
                break;
        }
    }
}
