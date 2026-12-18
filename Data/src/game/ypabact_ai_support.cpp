// Support role AI: a unit with job_support > 0 and a live mobile power generator, owned by an
// AI Host Station, goes where its side is being hurt instead of following normal orders.
// Hostile damage and deaths of allied vehicles on own land heat their sector (halving every
// minute); the support picks the hottest own zone that still has allies and covers the group
// there with the most hurt units, standing on the side away from nearby enemies. With no such
// zone it covers groups anywhere on own land, and with no allies at all it waits around the
// Host Station. It never enters enemy land and leaves retreating to the escape logic.
// Distances come from power_radius_xyz: groups are allies within half of its smaller X/Z axis.
#include <stdlib.h>
#include <math.h>
#include <cmath>
#include <algorithm>
#include <vector>
#include "game/yw.h"
#include "game/ypabact.h"
#include "game/yparobo.h"

namespace
{

constexpr int kSupportHeatOwners = 8;
constexpr float kSupportHeatHalfLifeMs = 60000.0f;
constexpr float kSupportMinZoneHeat = 0.25f;      // below this a zone is cold
constexpr float kSupportZoneSwitchFactor = 1.5f;  // a new zone must be this much hotter
constexpr float kSupportTakenZoneFactor = 0.25f;  // zone near another support of the same side
constexpr int32_t kSupportThinkMs = 1000;
constexpr float kSupportDamageWeight = 3.0f;      // extra weight of an ally with no energy left
constexpr float kSupportKeepGroupFactor = 1.3f;   // the group already covered must be beaten by this much
constexpr float kSupportEnemyRadius = World::CVSectorLength * 2.0f; // enemies that push it back
constexpr float kSupportEnemyShift = 0.6f;        // share of the hold radius it backs off from them

bool ypabact_IsLiveSquadUnit(const NC_STACK_ypabact *unit)
{
    return unit &&
           unit->_status != BACT_STATUS_DEAD &&
           unit->_status != BACT_STATUS_CREATE &&
           unit->_status != BACT_STATUS_BEAM &&
           !(unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2));
}

bool ypabact_IsSupportableVehicle(const NC_STACK_ypabact *unit)
{
    return unit->_bact_type != BACT_TYPES_GUN && unit->_bact_type != BACT_TYPES_ROBO &&
           unit->_bact_type != BACT_TYPES_MISSLE;
}

bool ypabact_IsOwnSector(NC_STACK_ypaworld *world, const Common::Point &cell, int owner)
{
    return world->IsGamePlaySector(cell) && world->SectorAt(cell).owner == owner;
}

// Point where the support may stand for an ally: the ally itself on own land, otherwise the
// edge of the nearest own sector (it never enters enemy land). False = no own land nearby.
bool ypabact_SupportAnchorFor(NC_STACK_ypaworld *world, int owner, const vec3d &centre, vec3d *anchor)
{
    const Common::Point cell = World::PositionToSectorID(centre);
    if ( ypabact_IsOwnSector(world, cell, owner) )
    {
        *anchor = centre;
        return true;
    }

    Common::Point best(-1, -1);
    float bestDist = 1e9f;
    for (int dy = -2; dy <= 2; ++dy)
    {
        for (int dx = -2; dx <= 2; ++dx)
        {
            const Common::Point pt = cell + Common::Point(dx, dy);
            if ( !ypabact_IsOwnSector(world, pt, owner) )
                continue;
            const float d = (World::SectorIDToCenterPos3(pt).XZ() - centre.XZ()).length();
            if ( d < bestDist )
            {
                bestDist = d;
                best = pt;
            }
        }
    }
    if ( best.x < 0 )
        return false;

    const vec3d sectorCentre = World::SectorIDToCenterPos3(best);
    const double edge = World::CVSectorHalfLength * 0.9;
    *anchor = sectorCentre;
    anchor->x += std::max(-edge, std::min(edge, centre.x - sectorCentre.x));
    anchor->z += std::max(-edge, std::min(edge, centre.z - sectorCentre.z));
    return true;
}

// Heat of a 3x3 block of own sectors around cell; zones next to another support count less.
float ypabact_SupportZoneScore(NC_STACK_ypaworld *world, const Common::Point &cell, int owner,
                               const std::vector<Common::Point> &takenZones)
{
    if ( !ypabact_IsOwnSector(world, cell, owner) )
        return 0.0f;

    float score = 0.0f;
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            score += world->SupportHeatAt(cell + Common::Point(dx, dy), owner);

    for (const Common::Point &taken : takenZones)
    {
        if ( std::abs(taken.x - cell.x) <= 2 && std::abs(taken.y - cell.y) <= 2 )
        {
            score *= kSupportTakenZoneFactor;
            break;
        }
    }
    return score;
}

double ypabact_SupportRandom01()
{
    return (double)rand() / (double)RAND_MAX;
}

} // namespace

void NC_STACK_ypaworld::NoteSupportHeat(NC_STACK_ypabact *victim, float amount)
{
    if ( !victim || !(amount > 0.0f) || !std::isfinite(amount) || !ypabact_IsSupportableVehicle(victim) )
        return;

    const int owner = victim->_owner;
    cellArea *cell = victim->_pSector;
    if ( owner <= 0 || owner >= kSupportHeatOwners || !cell || cell->owner != owner ||
         !IsGamePlaySector(cell->CellId) )
        return;

    cell->supportHeat[owner] = SupportHeatAt(cell->CellId, owner) + amount;
    cell->supportHeatTime[owner] = _timeStamp;
}

float NC_STACK_ypaworld::SupportHeatAt(const Common::Point &cell, int owner)
{
    if ( owner <= 0 || owner >= kSupportHeatOwners || !IsGamePlaySector(cell) )
        return 0.0f;

    const cellArea &sector = SectorAt(cell);
    float heat = sector.supportHeat[owner];
    if ( heat <= 0.0f )
        return 0.0f;

    const int32_t elapsed = _timeStamp - sector.supportHeatTime[owner];
    if ( elapsed > 0 )
        heat *= exp2f(-(float)elapsed / kSupportHeatHalfLifeMs);
    return heat;
}

NC_STACK_ypabact *NC_STACK_ypabact::GetLiveSupportGenerator()
{
    if ( !_world )
        return nullptr;
    if ( _world->IsValidMobilePowerGenerator(this) )
        return this;
    for (World::TRoboGun &gun : _unitGuns)
    {
        if ( gun.gun_obj && _world->IsValidMobilePowerGenerator(gun.gun_obj) )
            return gun.gun_obj;
    }
    return nullptr;
}

bool NC_STACK_ypabact::IsActiveSupportUnit()
{
    if ( !_world || !_host_station || _host_station->IsPlayerRobo() ||
         (_oflags & BACT_OFLAG_USERINPT) || HasActivePlayerOrder() ||
         (_parent && _parent != _host_station && _parent->HasActivePlayerOrder()) ||
         !ypabact_IsSupportableVehicle(this) )
        return false;

    const World::TVhclProto *proto = _world->FindVhclProto(_vehicleID);
    return proto && proto->job_support > 0 && GetLiveSupportGenerator();
}

bool NC_STACK_ypabact::SupportAllowsEnemyTarget(NC_STACK_ypabact *enemy)
{
    if ( !enemy || !IsActiveSupportUnit() )
        return true;

    // Staying with the ally comes first: fight only near its anchor and only on own land.
    // Waiting at the Host Station it does not engage at all.
    if ( !_supportHasAnchor || !enemy->_pSector || enemy->_pSector->owner != _owner )
        return false;
    return (enemy->_position.XZ() - _supportAnchor.XZ()).length() <= _supportHoldRadius;
}

void NC_STACK_ypabact::UpdateSupportAI()
{
    NC_STACK_ypabact *generator = GetLiveSupportGenerator();
    const World::TVhclProto *genProto = generator ? _world->FindVhclProto(generator->GetRuntimeVehicleID()) : nullptr;
    NC_STACK_yparobo *robo = _host_station;
    if ( !genProto || !robo )
        return;

    // A badly hurt support retreats to heal like any AI unit (AI_layer1 escape logic).
    if ( _status_flg & BACT_STFLAG_ESCAPE )
        return;

    _supportHoldRadius = 0.5f * std::min(genProto->power_radius_xyz.x, genProto->power_radius_xyz.z);

    // The generator, not the hull, has to reach the point (modules may hang off-centre).
    const vec3d genOffset = generator->_position - _position;
    setTarget_msg move;
    move.tgt_type = BACT_TGT_TYPE_CELL;
    move.priority = 0;

    if ( _clock >= _supportThinkTime )
    {
        _supportThinkTime = _clock + kSupportThinkMs;

        // Allies it could support; hurt ones weigh more (1 when full, up to 4 when nearly dead).
        struct SupportAlly
        {
            vec3d position;
            float weight;
        };
        std::vector<SupportAlly> allies;
        auto collect = [&](NC_STACK_ypabact *cand)
        {
            if ( cand == this || cand->_owner != _owner || !ypabact_IsLiveSquadUnit(cand) ||
                 !ypabact_IsSupportableVehicle(cand) || cand->_parent == this || cand->_energy_max <= 0 ||
                 cand->IsActiveSupportUnit() )
                return;
            vec3d anchor;
            if ( !ypabact_SupportAnchorFor(_world, _owner, cand->_position, &anchor) )
                return;
            const float health = std::max(0.0f, std::min(1.0f, (float)cand->_energy / (float)cand->_energy_max));
            allies.push_back({cand->_position, 1.0f + kSupportDamageWeight * (1.0f - health)});
        };
        for (NC_STACK_ypabact *commander : robo->GetKidList())
        {
            collect(commander);
            for (NC_STACK_ypabact *member : commander->GetKidList())
                collect(member);
        }

        const float zoneRadius = World::CVSectorLength * 1.5f;
        auto zoneHasAllies = [&](const Common::Point &zone)
        {
            const vec3d centre = World::SectorIDToCenterPos3(zone);
            for (const SupportAlly &ally : allies)
                if ( (ally.position.XZ() - centre.XZ()).length() <= zoneRadius )
                    return true;
            return false;
        };

        // Zones already covered by other supports of this side.
        std::vector<Common::Point> takenZones;
        for (NC_STACK_ypabact *other : robo->GetKidList())
        {
            if ( other != this && other->_supportZone.x >= 0 && other->IsActiveSupportUnit() )
                takenZones.push_back(other->_supportZone);
        }

        // Hottest own zone that still has allies to help; the current one is kept unless
        // another is clearly hotter. A hot zone without allies is ignored.
        float curScore = 0.0f;
        if ( _supportZone.x >= 0 && zoneHasAllies(_supportZone) )
            curScore = ypabact_SupportZoneScore(_world, _supportZone, _owner, takenZones);

        Common::Point bestZone(-1, -1);
        float bestScore = 0.0f;
        for (int y = 0; y < _world->_mapSize.y; ++y)
        {
            for (int x = 0; x < _world->_mapSize.x; ++x)
            {
                const Common::Point cell(x, y);
                if ( _world->SupportHeatAt(cell, _owner) <= 0.0f )
                    continue;
                const float score = ypabact_SupportZoneScore(_world, cell, _owner, takenZones);
                if ( score > bestScore && score >= kSupportMinZoneHeat && zoneHasAllies(cell) )
                {
                    bestScore = score;
                    bestZone = cell;
                }
            }
        }

        const Common::Point oldZone = _supportZone;
        const bool keepZone = curScore >= kSupportMinZoneHeat && bestScore <= curScore * kSupportZoneSwitchFactor;
        if ( !keepZone )
            _supportZone = bestZone;
        if ( _supportZone.x != oldZone.x || _supportZone.y != oldZone.y )
            _supportMoving = true;

        // Group to cover: every ally (inside the hot zone, if there is one) seeds a group of the
        // allies within reach of the generator. The group with the most hurt units wins, a bit
        // less when far away; the group already covered gets a bonus so it does not flip.
        const vec3d zoneCentre = _supportZone.x >= 0 ? World::SectorIDToCenterPos3(_supportZone) : vec3d();
        const float groupRadius = _supportHoldRadius;
        const bool wasAnchored = _supportHasAnchor;
        const vec3d oldAnchor = _supportAnchor;
        float bestValue = 0.0f;
        vec3d bestCentre;
        for (const SupportAlly &seed : allies)
        {
            if ( _supportZone.x >= 0 && (seed.position.XZ() - zoneCentre.XZ()).length() > zoneRadius )
                continue;

            vec3d weighted(0.0, 0.0, 0.0);
            float value = 0.0f;
            for (const SupportAlly &ally : allies)
            {
                if ( (ally.position.XZ() - seed.position.XZ()).length() > groupRadius )
                    continue;
                weighted += ally.position * (double)ally.weight;
                value += ally.weight;
            }
            const vec3d centre = weighted / (double)value;
            const float dist = (centre.XZ() - generator->_position.XZ()).length();
            value /= 1.0f + dist / (World::CVSectorLength * 4.0f);
            if ( wasAnchored && (centre.XZ() - oldAnchor.XZ()).length() <= groupRadius )
                value *= kSupportKeepGroupFactor;
            if ( value > bestValue )
            {
                bestValue = value;
                bestCentre = centre;
            }
        }

        _supportHasAnchor = false;
        if ( bestValue > 0.0f )
        {
            // Stand on the side of the group away from nearby enemies, still covering it.
            vec3d spot = bestCentre;
            vec2d away(0.0, 0.0);
            const Common::Point centreCell = World::PositionToSectorID(bestCentre);
            for (int dy = -2; dy <= 2; ++dy)
            {
                for (int dx = -2; dx <= 2; ++dx)
                {
                    const Common::Point cell = centreCell + Common::Point(dx, dy);
                    if ( !_world->IsGamePlaySector(cell) )
                        continue;
                    for (NC_STACK_ypabact *enemy : _world->SectorAt(cell).unitsList)
                    {
                        if ( enemy->_owner == _owner || enemy->_owner == World::OWNER_0 ||
                             enemy->_bact_type == BACT_TYPES_MISSLE || !ypabact_IsLiveSquadUnit(enemy) )
                            continue;
                        const vec2d offset = bestCentre.XZ() - enemy->_position.XZ();
                        const float d = offset.length();
                        if ( d > kSupportEnemyRadius )
                            continue;
                        // Closer enemies push harder.
                        away += offset / (double)std::max(d * d, 1.0f);
                    }
                }
            }
            if ( away.length() > 0.0 )
            {
                const vec2d dir = away / away.length();
                spot.x += dir.x * _supportHoldRadius * kSupportEnemyShift;
                spot.z += dir.y * _supportHoldRadius * kSupportEnemyShift;
            }

            _supportHasAnchor = ypabact_SupportAnchorFor(_world, _owner, spot, &_supportAnchor) ||
                                ypabact_SupportAnchorFor(_world, _owner, bestCentre, &_supportAnchor);
        }
        if ( wasAnchored && !_supportHasAnchor )
            _supportWanderTime = 0; // nobody left to support: back to the Host Station at once
    }

    if ( _supportHasAnchor )
    {
        _supportWanderTime = 0;

        const float dist = (generator->_position.XZ() - _supportAnchor.XZ()).length();
        if ( !_supportMoving && dist > _supportHoldRadius )
            _supportMoving = true;

        if ( _supportMoving )
        {
            if ( dist < _supportHoldRadius * 0.5f )
            {
                // Close enough: stop here instead of hovering back and forth.
                _supportMoving = false;
                move.tgt_pos = _position;
            }
            else
                move.tgt_pos = _supportAnchor - genOffset;
            SetTarget(&move);
        }
    }
    else
    {
        // Nobody to support: wait around the Host Station, outside its hull.
        _supportMoving = false;
        if ( _clock >= _supportWanderTime )
        {
            const float minRadius = std::max(robo->_radius, robo->_viewer_radius) +
                                    std::max(_radius, _viewer_radius);
            const float maxRadius = std::max(minRadius + 50.0f, _supportHoldRadius);
            const double angle = ypabact_SupportRandom01() * 6.28318530717958647692;
            const double radius = minRadius + ypabact_SupportRandom01() * (maxRadius - minRadius);
            move.tgt_pos = robo->_position + vec3d(cos(angle) * radius, 0.0, sin(angle) * radius) - genOffset;
            SetTarget(&move);
            _supportWanderTime = _clock + 10000 + rand() % 10000;
        }
    }

    // A fight that pulls it away from the ally it supports (or into enemy land) is dropped.
    if ( _secndTtype == BACT_TGT_TYPE_UNIT && !SupportAllowsEnemyTarget(_secndT.pbact) )
    {
        setTarget_msg drop;
        drop.tgt_type = BACT_TGT_TYPE_NONE;
        drop.priority = 1;
        SetTarget(&drop);
    }
}
