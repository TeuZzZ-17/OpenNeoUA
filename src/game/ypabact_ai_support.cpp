// Support role AI: a unit with job_support > 0 and a live mobile power generator, owned by an
// AI Host Station, escorts allied squads on its own land instead of following normal orders.
// Distances come from power_radius_xyz: the generator stays within half of its smaller X/Z
// axis from the squad (or from the Host Station while waiting), so allies get >= 50% healing.
#include <stdlib.h>
#include <math.h>
#include <algorithm>
#include "game/yw.h"
#include "game/ypabact.h"
#include "game/yparobo.h"

namespace
{

bool ypabact_IsLiveSquadUnit(const NC_STACK_ypabact *unit)
{
    return unit &&
           unit->_status != BACT_STATUS_DEAD &&
           unit->_status != BACT_STATUS_CREATE &&
           unit->_status != BACT_STATUS_BEAM &&
           !(unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2));
}

bool ypabact_IsOwnSector(NC_STACK_ypaworld *world, const Common::Point &cell, int owner)
{
    return world->IsGamePlaySector(cell) && world->SectorAt(cell).owner == owner;
}

// Centre of the squad: commander plus its live members.
vec3d ypabact_SquadCentre(NC_STACK_ypabact *commander, bool *damaged)
{
    vec3d sum = commander->_position;
    int count = 1;
    *damaged = commander->_energy < commander->_energy_max;
    for (NC_STACK_ypabact *kid : commander->GetKidList())
    {
        if ( !ypabact_IsLiveSquadUnit(kid) )
            continue;
        sum += kid->_position;
        ++count;
        if ( kid->_energy < kid->_energy_max )
            *damaged = true;
    }
    return sum / (double)count;
}

// Point where the support may wait for a squad: the squad centre on own land, otherwise the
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

} // namespace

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
         (_oflags & BACT_OFLAG_USERINPT) ||
         _bact_type == BACT_TYPES_GUN || _bact_type == BACT_TYPES_ROBO || _bact_type == BACT_TYPES_MISSLE )
        return false;

    const World::TVhclProto *proto = _world->FindVhclProto(_vehicleID);
    return proto && proto->job_support > 0 && GetLiveSupportGenerator();
}

bool NC_STACK_ypabact::SupportAllowsEnemyTarget(NC_STACK_ypabact *enemy)
{
    if ( !enemy || !IsActiveSupportUnit() )
        return true;

    // Staying with the squad comes first: fight only near it and only on own land.
    // Alone (waiting at the Host Station) it does not engage at all.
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

    _supportHoldRadius = 0.5f * std::min(genProto->power_radius_xyz.x, genProto->power_radius_xyz.z);

    // Keep the escorted squad while it lives on (or next to) own land.
    NC_STACK_ypabact *escort = nullptr;
    vec3d anchor;
    for (NC_STACK_ypabact *kid : robo->GetKidList())
    {
        if ( _supportEscortCmdID && kid->_commandID == _supportEscortCmdID && kid != this &&
             ypabact_IsLiveSquadUnit(kid) && kid->_owner == _owner )
        {
            bool damaged = false;
            if ( ypabact_SupportAnchorFor(_world, _owner, ypabact_SquadCentre(kid, &damaged), &anchor) )
                escort = kid;
            break;
        }
    }

    // Otherwise pick a new squad: damaged ones first, then the nearest. One support per squad.
    if ( !escort )
    {
        _supportEscortCmdID = 0;
        bool bestDamaged = false;
        float bestDist = 1e9f;
        for (NC_STACK_ypabact *cand : robo->GetKidList())
        {
            if ( cand == this || cand->_owner != _owner || !ypabact_IsLiveSquadUnit(cand) ||
                 cand->_bact_type == BACT_TYPES_GUN || cand->_bact_type == BACT_TYPES_ROBO ||
                 cand->_bact_type == BACT_TYPES_MISSLE || !cand->_pSector ||
                 cand->_pSector->owner != _owner || cand->IsActiveSupportUnit() )
                continue;

            bool taken = false;
            for (NC_STACK_ypabact *other : robo->GetKidList())
            {
                if ( other != this && other->_supportEscortCmdID == cand->_commandID && other->IsActiveSupportUnit() )
                {
                    taken = true;
                    break;
                }
            }
            if ( taken )
                continue;

            bool damaged = false;
            vec3d candAnchor;
            if ( !ypabact_SupportAnchorFor(_world, _owner, ypabact_SquadCentre(cand, &damaged), &candAnchor) )
                continue;

            const float dist = (candAnchor.XZ() - _position.XZ()).length();
            if ( (damaged && !bestDamaged) || (damaged == bestDamaged && dist < bestDist) )
            {
                escort = cand;
                anchor = candAnchor;
                bestDamaged = damaged;
                bestDist = dist;
            }
        }
        if ( escort )
        {
            _supportEscortCmdID = escort->_commandID;
            _supportMoving = true;
        }
    }

    // The generator, not the hull, has to reach the point (modules may hang off-centre).
    const vec3d genOffset = generator->_position - _position;
    setTarget_msg move;
    move.tgt_type = BACT_TGT_TYPE_CELL;
    move.priority = 0;

    if ( escort )
    {
        _supportHasAnchor = true;
        _supportAnchor = anchor;
        _supportWanderTime = 0;

        const float dist = (generator->_position.XZ() - anchor.XZ()).length();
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
                move.tgt_pos = anchor - genOffset;
            SetTarget(&move);
        }
    }
    else
    {
        // No squad to follow, or danger: wait around the Host Station, outside its hull.
        if ( _supportHasAnchor )
            _supportWanderTime = 0;
        _supportHasAnchor = false;
        _supportMoving = false;

        if ( _clock >= _supportWanderTime )
        {
            const float minRadius = std::max(robo->_radius, robo->_viewer_radius) +
                                    std::max(_radius, _viewer_radius);
            const float maxRadius = std::max(minRadius + 50.0f, _supportHoldRadius);
            const double angle = ((double)rand() / (double)RAND_MAX) * 6.28318530717958647692;
            const double radius = minRadius + ((double)rand() / (double)RAND_MAX) * (maxRadius - minRadius);
            move.tgt_pos = robo->_position + vec3d(cos(angle) * radius, 0.0, sin(angle) * radius) - genOffset;
            SetTarget(&move);
            _supportWanderTime = _clock + 10000 + rand() % 10000;
        }
    }

    // A fight that pulls it away from the squad (or into enemy land) is dropped.
    if ( _secndTtype == BACT_TGT_TYPE_UNIT && !SupportAllowsEnemyTarget(_secndT.pbact) )
    {
        setTarget_msg drop;
        drop.tgt_type = BACT_TGT_TYPE_NONE;
        drop.priority = 1;
        SetTarget(&drop);
    }
}
