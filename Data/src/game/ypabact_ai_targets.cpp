// AI target selection: air altitude config, bomber aim, enemy candidates, sector targets, forces ratio and formations.
#include <algorithm>
#include <limits>
#include <queue>
#include "game/ypabact_internal.h"
#include "game/ypabact_ai_parts.h"

float ypabact_GetAiMaxAltitudeAboveGround()
{
    static const float altitude = []()
    {
        float parsed = ypabact_ReadNonNegativeFloatIni(
            System::IniConf::GameAiMaxAltitudeAboveGround, 0.0f);
        if ( !isfinite(parsed) || parsed <= 0.0f )
            return 0.0f;

        return parsed;
    }();

    return altitude;
}

const TAiTargetRangeConfig &ypabact_GetAiTargetRangeConfig()
{
    static const TAiTargetRangeConfig config = []()
    {
        constexpr float VanillaRange = 1800.0f;
        constexpr float MaxRange = 2160.0f;

        float parsed = ypabact_ReadNonNegativeFloatIni(System::IniConf::GameAiTargetAcquisitionRange, 0.0f);
        if ( !isfinite(parsed) || parsed <= 0.0f )
            return TAiTargetRangeConfig{VanillaRange, false};

        return TAiTargetRangeConfig{std::min(parsed, MaxRange), true};
    }();

    return config;
}

void NC_STACK_ypabact::CopyWaypointsStuff( NC_STACK_ypabact *bact)
{
    if ( bact->_status_flg & BACT_STFLAG_WAYPOINT )
    {
        for (int i = 0; i < 32; i++)
            _waypoints[i] = bact->_waypoints[i];

        _status_flg |= BACT_STFLAG_WAYPOINT;

        if ( bact->_status_flg & BACT_STFLAG_WAYPOINTCCL )
            _status_flg |= BACT_STFLAG_WAYPOINTCCL;
        else
            _status_flg &= ~BACT_STFLAG_WAYPOINTCCL;

        _waypoints_count = bact->_waypoints_count;
        _current_waypoint = bact->_current_waypoint;
    }
}

bool NC_STACK_ypabact::ApplyAiMaxAltitudeAboveGround()
{
    const float maxAltitudeAboveGround = ypabact_GetAiMaxAltitudeAboveGround();
    if ( !_pSector || maxAltitudeAboveGround <= 0.0f )
        return false;

    const float altitudeAboveGround = _pSector->height - _position.y;
    if ( !isfinite(altitudeAboveGround) ||
         altitudeAboveGround < maxAltitudeAboveGround )
        return false;

    // Y grows downward in Urban Assault. At or above the configured ceiling,
    // replace every upward request with the vanilla mild downward intent.
    if ( _target_dir.y < 0.15f )
        _target_dir.y = 0.15f;

    return true;
}

namespace {
TAiAirConfig LoadAiAirConfig()
{
    TAiAirConfig config;
    const float extra = ypabact_ReadNonNegativeFloatIni(System::IniConf::GameAiBomberExtraAltitude, 0.0f);
    if ( isfinite(extra) && extra > 0.0f )
        config.bomberExtraAltitude = std::min(extra, 3000.0f);
    return config;
}

TAiAirConfig &AiAirConfigStorage()
{
    static TAiAirConfig config = LoadAiAirConfig();
    return config;
}

bool HasBombLikePrimaryWeapon(NC_STACK_ypabact *bact)
{
    int slots[4];
    const int count = ypabact_GetPrimaryWeaponSlots(bact, slots);
    const auto &protos = bact->getBACT_pWorld()->GetWeaponsProtos();
    for (int i = 0; i < count; ++i)
        if ( slots[i] >= 0 && (size_t)slots[i] < protos.size() && protos.at(slots[i]).IsDownwardOnly() )
            return true;
    return false;
}
}

const TAiAirConfig &ypabact_GetAiAirConfig()
{
    return AiAirConfigStorage();
}

void ypabact_ReloadAiAirConfig()
{
    AiAirConfigStorage() = LoadAiAirConfig();
}

// Point that a bomber-class aircraft should fly above, or false when the feature does not apply.
// Only AI aircraft with a downward-only bomb or vertical laser qualify, and only against other
// aircraft or buildings: a ground unit target never changes the altitude. For a sector the point
// is the roof of the building (the terrain when nothing stands there), so the extra altitude
// is measured above the roof. The roof ray runs only when the caller asks for the point.
bool NC_STACK_ypabact::GetBomberAltitudeAim(vec3d *outPos)
{
    if ( ypabact_GetAiAirConfig().bomberExtraAltitude <= 0.0f || !_world ||
         !ypabact_IsAirVehicle(this) || (_oflags & BACT_OFLAG_USERINPT) )
        return false;

    // Same target choice as the AI layers: a secondary sector order hides the primary unit.
    const vec3d *aim = nullptr;
    NC_STACK_ypabact *target = nullptr;
    if ( _secndTtype == BACT_TGT_TYPE_UNIT )
        target = _secndT.pbact;
    else if ( _secndTtype == BACT_TGT_TYPE_CELL )
        aim = &_sencdTpos;
    else if ( _primTtype == BACT_TGT_TYPE_UNIT )
        target = _primT.pbact;
    else if ( _primTtype == BACT_TGT_TYPE_CELL )
        aim = &_primTpos;

    if ( target )
    {
        if ( target == this || target->_status == BACT_STATUS_DEAD || !ypabact_IsAirVehicle(target) )
            return false;
        aim = &target->_position;
    }

    if ( !aim )
        return false;

    // Far targets keep the level cruise, as in the vanilla AI (vertical part dropped beyond 2000).
    if ( (aim->XZ() - _position.XZ()).length() > 2000.0f )
        return false;

    if ( !HasBombLikePrimaryWeapon(this) )
        return false;

    if ( outPos )
    {
        *outPos = *aim;
        if ( !target )
        {
            // A building target is its roof, found with the same downward ray used to
            // place units on the surface: it hits the topmost polygon, or the terrain
            // when nothing stands there. World Y grows downward.
            ypaworld_arg136 roof;
            roof.stPos = vec3d(aim->x, -30000.0, aim->z);
            roof.vect = vec3d(0.0, 50000.0, 0.0);
            roof.flags = 0;
            TraceWorldCollision(&roof);
            if ( roof.isect )
                outPos->y = roof.isectPos.y;
        }
    }
    return true;
}

// Distance an AI aircraft keeps above the surface below it. Vanilla always uses _height,
// which would push a bomber back up to _height over the roof it is meant to fly just above.
// While it closes on its target, the distance shrinks to the extra altitude, never below
// two body radii.
float NC_STACK_ypabact::GetAiGroundClearance()
{
    const float extra = ypabact_GetAiAirConfig().bomberExtraAltitude;
    if ( extra > 0.0f && GetBomberAltitudeAim() )
        return std::min(_height, std::max(extra, 2.0f * _radius));

    return _height;
}

// Aims the climb or descent at a point game.ai_bomber_extra_altitude above the target, so the
// falling payload hits it from above. The slope is capped at 45 degrees, and at close range the
// cap stays large enough not to turn the flight into a vertical line.
void NC_STACK_ypabact::ApplyBomberAltitude()
{
    vec3d aim;
    if ( !GetBomberAltitudeAim(&aim) )
        return;

    const vec3d toTarget = aim - _position;
    const float limit = std::max((float)toTarget.XZ().length(), 600.0f);
    // World Y grows downward: a negative value means the aim point is above the aircraft.
    const float dy = std::max(-limit, std::min(limit, (float)(toTarget.y - ypabact_GetAiAirConfig().bomberExtraAltitude)));

    vec3d direction(toTarget.x, dy, toTarget.z);
    if ( direction.normalise() > 0.001f )
        _target_dir = direction;
}

bool NC_STACK_ypabact::HasVerticalPursuitTarget()
{
    if ( !_world )
        return false;

    NC_STACK_ypabact *userVehicle = _world->getYW_userVehicle();
    const int playerOwner = _world->_userRobo ? _world->_userRobo->_owner : (uint8_t)World::OWNER_0;
    const bool customAiAltitudeEnabled = ypabact_GetAiMaxAltitudeAboveGround() > 0.0f;
    const bool airTargetPursuit = GetAiVerticalForceMult() > 1.0f;

    auto isEligible = [userVehicle, playerOwner, customAiAltitudeEnabled, airTargetPursuit](NC_STACK_ypabact *target)
    {
        if ( !target )
            return false;

        // Preserve the vanilla Host Station/current-player exceptions and extend
        // them to the rest of the local player's force. Relinquishing direct
        // control must not make the same target suddenly lose vertical pursuit.
        // Above 1, ai_vertical_force_mult makes any airborne target count too.
        return target->_bact_type == BACT_TYPES_ROBO ||
               (airTargetPursuit && ypabact_IsAirVehicle(target)) ||
               target == userVehicle ||
               (customAiAltitudeEnabled &&
                playerOwner != World::OWNER_0 &&
                target->_owner == playerOwner);
    };

    if ( _secndTtype == BACT_TGT_TYPE_UNIT && isEligible(_secndT.pbact) )
        return true;

    // A bomber must be allowed to climb above its target.
    if ( GetBomberAltitudeAim() )
        return true;

    return _primTtype == BACT_TGT_TYPE_UNIT && isEligible(_primT.pbact);
}

bool NC_STACK_ypabact::IsAnyKidWithoutSecondUnitTarget() const
{
    for ( NC_STACK_ypabact* node : _kidList )
    {
        if ( node->_secndTtype != BACT_TGT_TYPE_UNIT )
            return true;
    }
    return false;
}

// Highest ai_spread_target_chance (percent) among the unit's own weapons, 0 = off.
static float ypabact_GetSpreadTargetPercent(NC_STACK_ypabact *unit)
{
    const std::vector<World::TWeapProto> &weapons = unit->getBACT_pWorld()->GetWeaponsProtos();
    const int weaponIds[4] = { unit->_weapon, unit->_extra_weapons[0], unit->_extra_weapons[1], unit->_extra_weapons[2] };
    float percent = 0.0f;

    for ( int id : weaponIds )
    {
        if ( id > 0 && (size_t)id < weapons.size() )
            percent = std::max(percent, weapons[id].ai_spread_target_chance);
    }

    return percent;
}

// True if both units carry at least one same Weapon (main or extra).
static bool ypabact_SharesWeapon(const NC_STACK_ypabact *a, const NC_STACK_ypabact *b)
{
    const int idsA[4] = { a->_weapon, a->_extra_weapons[0], a->_extra_weapons[1], a->_extra_weapons[2] };
    const int idsB[4] = { b->_weapon, b->_extra_weapons[0], b->_extra_weapons[1], b->_extra_weapons[2] };

    for ( int idA : idsA )
    {
        if ( idA <= 0 )
            continue;

        for ( int idB : idsB )
        {
            if ( idA == idB )
                return true;
        }
    }

    return false;
}

// True if the unit carries a Weapon with delay_time_debuff_id (spore/parasite).
// max_stacks defaults to 1 when stack_max == 0.
bool ypabact_GetDelayDebuffRule(const NC_STACK_ypabact *unit,
                                int32_t *outProfileId,
                                int *outMaxStacks,
                                bool *outAllowHostStation)
{
    if ( !unit )
        return false;

    NC_STACK_ypaworld *world = const_cast<NC_STACK_ypabact *>(unit)->getBACT_pWorld();
    if ( !world )
        return false;

    const std::vector<World::TWeapProto> &weapons = world->GetWeaponsProtos();
    const int weaponIds[4] = {
        unit->_weapon,
        unit->_extra_weapons[0],
        unit->_extra_weapons[1],
        unit->_extra_weapons[2]
    };

    for ( int id : weaponIds )
    {
        if ( id <= 0 || (size_t)id >= weapons.size() )
            continue;

        const World::TWeaponDebuffConfig &cfg = weapons[id].delay_time_debuff;
        if ( !cfg.valid )
            continue;

        if ( outProfileId )
            *outProfileId = cfg.profile_id;
        if ( outMaxStacks )
            *outMaxStacks = std::max(1, cfg.stack_max);
        if ( outAllowHostStation )
            *outAllowHostStation = cfg.allow_on_host_station;
        return true;
    }

    return false;
}

// Total load of a delay_time_debuff profile on an enemy: active stacks on the
// target + allied units already targeting it + own unattached in-flight spores.
int ypabact_CountDelayDebuffLoad(const NC_STACK_ypabact *unit,
                                 const NC_STACK_ypabact *enemy,
                                 int32_t profileId)
{
    if ( !unit || !enemy )
        return 0;

    int load = 0;
    for ( const TActiveDebuffState &active : enemy->_debuff_list )
    {
        if ( active.profile_id == profileId && active.expire_time > unit->_clock )
            load += std::max(1, active.stack_count);
    }

    for ( const TBactAttacker &ainf : enemy->_attackersList )
    {
        const NC_STACK_ypabact *ally = ainf.attacker;
        if ( ainf.type != 1 || !ally || ally == unit || ally->_owner != unit->_owner )
            continue;

        const bool targetingEnemy =
            (ally->_secndTtype == BACT_TGT_TYPE_UNIT && ally->_secndT.pbact == enemy) ||
            (ally->_primTtype == BACT_TGT_TYPE_UNIT && ally->_primT.pbact == enemy);
        if ( !targetingEnemy )
            continue;

        int32_t allyProfile = -1;
        int allyMax = 0;
        if ( ypabact_GetDelayDebuffRule(ally, &allyProfile, &allyMax) && allyProfile == profileId )
            load++;
    }

    for ( NC_STACK_ypamissile *misl : unit->_missiles_list )
    {
        if ( !misl || misl->IsCountingDelay() ||
             misl->_status == BACT_STATUS_DEAD )
            continue;

        if ( misl->_primTtype == BACT_TGT_TYPE_UNIT && misl->_primT.pbact == enemy )
        {
            const World::TWeapProto *wproto = misl->GetWeaponProto();
            if ( wproto && wproto->delay_time_debuff.valid &&
                 wproto->delay_time_debuff.profile_id == profileId )
                load++;
        }
    }

    return load;
}

// ai_spread_target_chance load of an enemy: allies with a same Weapon that already picked it as
// their own target.
static int ypabact_GetSpreadLoad(const NC_STACK_ypabact *unit, const NC_STACK_ypabact *enemy)
{
    int load = 0;

    for ( const TBactAttacker &ainf : enemy->_attackersList )
    {
        const NC_STACK_ypabact *ally = ainf.attacker;

        if ( ainf.type == 1 && ally != unit && ally->_owner == unit->_owner &&
             ally->_secndTtype == BACT_TGT_TYPE_UNIT && ally->_secndT.pbact == enemy &&
             ypabact_SharesWeapon(unit, ally) )
            load++;
    }

    return load;
}

NC_STACK_ypabact * NC_STACK_ypabact::GetEnemyCandidateInSector(const cellArea &cell, float *radius, char *job, int *spreadLoad) const
{
    NC_STACK_ypabact *lastSelectedUnit = nullptr;
    const TAiTargetRangeConfig &aiTargetRange = ypabact_GetAiTargetRangeConfig();

    const World::TVhclProto &proto = _world->GetVhclProtos().at( GetRuntimeVehicleID() );

    bool isDirectFireGun = false;
    const World::TWeapProto *gunWeapon = _world ? _world->FindWeaponProto(_weapon) : nullptr;
    if ( _bact_type == BACT_TYPES_GUN && gunWeapon )
    {
        isDirectFireGun = !gunWeapon->IsArcGrenade();
    }
    else if ( _bact_type == BACT_TYPES_GUN )
    {
        isDirectFireGun = true;
    }

    int32_t delayDebuffProfile = -1;
    int delayDebuffMaxStacks = 0;
    bool delayDebuffAllowRobo = false;
    const bool useDelayDebuffRule =
        !_world->_isNetGame &&
        ypabact_GetDelayDebuffRule(this, &delayDebuffProfile, &delayDebuffMaxStacks, &delayDebuffAllowRobo);

    for( NC_STACK_ypabact* cel_unit : cell.unitsList )
    {
        // Do not target missile, dead, or already-dying units
        if ( cel_unit->_bact_type == BACT_TYPES_MISSLE ||
             cel_unit->_status == BACT_STATUS_DEAD ||
             (cel_unit->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2)) )
            continue;

        // OpenNeoUA: dummy modules are armor/decoration, never independent AI targets
        if ( cel_unit->_isDummy )
            continue;

        // OpenNeoUA invisible: a still-cloaked stealth unit is never a voluntary AI target.
        // (It can still be caught by blast/crossfire damage, which uses separate predicates.)
        if ( !cel_unit->CanBeSeenByAIOrRadar() )
            continue;

        // Do not target same fraction unit or owner == 0
        if ( cel_unit->_owner == _owner || cel_unit->_owner == World::OWNER_0 )
            continue;

        int delayLoad = 0;
        if ( useDelayDebuffRule )
        {
            if ( cel_unit->_bact_type == BACT_TYPES_ROBO && !delayDebuffAllowRobo )
                continue;
            delayLoad = ypabact_CountDelayDebuffLoad(this, cel_unit, delayDebuffProfile);
            if ( delayLoad >= delayDebuffMaxStacks )
                continue;
        }

        int jobLevel;

        switch ( cel_unit->_bact_type )
        {
        case BACT_TYPES_BACT:
            jobLevel = proto.job_fighthelicopter;
            break;

        case BACT_TYPES_TANK:
        case BACT_TYPES_CAR:
            jobLevel = proto.job_fighttank;
            break;

        case BACT_TYPES_FLYER:
        case BACT_TYPES_UFO:
            jobLevel = proto.job_fightflyer;
            break;

        case BACT_TYPES_ROBO:
            jobLevel = proto.job_fightrobo;
            break;

        default:
            jobLevel = 5;
            break;
        }

        int specificJob = 0;
        if ( World::TryGetSpecificFightJob(
                 proto, World::ResolveVehicleCombatClass(cel_unit), &specificJob) )
            jobLevel = specificJob;

        if ( (cel_unit->_secndTtype == BACT_TGT_TYPE_UNIT && cel_unit->_secndT.pbact == this) ||
             (cel_unit->_primTtype == BACT_TGT_TYPE_UNIT && cel_unit->_primT.pbact == this) )
        {
            jobLevel = std::min(127, jobLevel + 20);
        }

        // do not target if job for this unit is less of previous
        if ( jobLevel < *job )
            continue;

        float radivs = (_position - cel_unit->_position).length();
        const bool enforceRange = !cel_unit->getBACT_viewer() || aiTargetRange.enforceViewerRange;

        if ( enforceRange && radivs > aiTargetRange.range )
            continue;

        // Only compare distance against the previous candidate of the same priority
        // so closer low-priority units never mask higher-priority targets in range.
        // OpenNeoUA ai_spread_target_chance: among equal priorities the least loaded enemy wins
        // first, distance only breaks ties.
        const int load = useDelayDebuffRule ? delayLoad
                                          : (spreadLoad ? ypabact_GetSpreadLoad(this, cel_unit) : 0);
        if ( jobLevel == *job )
        {
            if ( spreadLoad && load > *spreadLoad )
                continue;

            const bool lessLoaded = spreadLoad && load < *spreadLoad;
            if ( !lessLoaded && radivs > *radius && enforceRange )
                continue;
        }

        // If own unit is not gun or robo do additional checks for distance
        if ( _bact_type != BACT_TYPES_GUN && _bact_type != BACT_TYPES_ROBO )
        {
            vec3d ownTargetPos;
            const NC_STACK_ypabact *commandUnit = this;
            bool isLeader = true;

            // A detached or level-placed unit without a parent is a valid root.
            // Only real squad members inherit the commander's primary target.
            if ( !IsParentMyRobo() && _parent )
            {
                commandUnit = _parent;
                isLeader = false;
            }

            if ( commandUnit->_primTtype == BACT_TGT_TYPE_CELL )
            {
                ownTargetPos = commandUnit->_primTpos;
            }
            else if ( commandUnit->_primTtype == BACT_TGT_TYPE_UNIT )
            {
                ownTargetPos = commandUnit->_primT.pbact->_position;
            }
            else
            {
                ownTargetPos = _position;
            }

            // if primary/secondary squad target distance is more than 3 sector length
            // do additional check
            if ( (ownTargetPos.XZ() - _position.XZ()).length() > World::CVUnitFarSecDist )
            {
                int countOwnAttackers = 0;

                for ( const TBactAttacker &ainf : cel_unit->_attackersList )
                {
                    if ( ainf.attacker->_secndTtype == BACT_TGT_TYPE_UNIT &&
                         ainf.attacker->_secndT.pbact == cel_unit &&
                         ainf.attacker->_owner == _owner )
                        countOwnAttackers++;

                    if ( countOwnAttackers > 1 ) // if more than 1 do break already
                        break;
                }

                // If current unit already attacked by more than 1 another units - skip it
                if ( countOwnAttackers > 1 )
                    continue;

                // If we is leader and if some of us kids do not has second target unit
                // let's skip distant units for kids, while still defending against close threats
                if ( isLeader && IsAnyKidWithoutSecondUnitTarget() && radivs > World::CVSectorLength )
                    continue;
            }
        }

        // If test of sector below of unit is OK then make it current candidate
        // and do tests for next units in this sector
        if ( TestTargetSector(cel_unit) )
        {
            if ( isDirectFireGun && !HasDirectFireLineOfSight(GetBodyPosition(), cel_unit->_position) )
                continue;

            *radius = radivs;
            *job = jobLevel;
            if ( spreadLoad )
                *spreadLoad = load;
            lastSelectedUnit = cel_unit;
        }
    }

    return lastSelectedUnit;
}

NC_STACK_ypabact * NC_STACK_ypabact::GetSectorTarget(Common::Point CellId) const
{
    NC_STACK_ypabact *enemy = nullptr;

    if ( _world->IsSector(CellId) )
    {
        const TAiTargetRangeConfig &aiTargetRange = ypabact_GetAiTargetRangeConfig();
        int32_t delayDebuffProfile = -1;
        int delayDebuffMaxStacks = 0;
        const bool useDelayDebuffRule =
            !_world->_isNetGame &&
            ypabact_GetDelayDebuffRule(this, &delayDebuffProfile, &delayDebuffMaxStacks);
        // One roll per search so a swarm mixes focus fire and spreading.
        const float spreadPercent = ypabact_GetSpreadTargetPercent(const_cast<NC_STACK_ypabact *>(this));
        // Not in multiplayer: the dice roll and the per-peer target state could desync AI choices.
        const bool spread = useDelayDebuffRule ||
                            (spreadPercent > 0.0f && !_world->_isNetGame &&
                             (spreadPercent >= 100.0f || World::RandomIntRangeInclusive(0, 9999) < (int)(spreadPercent * 100.0f)));
        int spreadLoad = std::numeric_limits<int>::max();

        float rad = aiTargetRange.range;
        char job = 0;

        // Vanilla scans only the current sector and its eight neighbours. That
        // fixed 3x3 window can miss units which are physically inside a custom
        // range when the seeker is close to a sector boundary. Keep the exact
        // vanilla window when the option is disabled; for an explicit positive
        // range, cover every sector that can contain a target inside that radius.
        const int sectorRadius = aiTargetRange.enforceViewerRange
                               ? std::max(1, (int)std::ceil(aiTargetRange.range / World::CVSectorLength))
                               : 1;

        for (int x = -sectorRadius; x <= sectorRadius; x++)
        {
            for (int y = -sectorRadius; y <= sectorRadius; y++)
            {
                Common::Point pt = CellId + Common::Point(x, y);
                if ( !_world->IsSector(pt) )
                    continue;

                NC_STACK_ypabact *unit = GetEnemyCandidateInSector(_world->SectorAt(pt), &rad, &job, spread ? &spreadLoad : nullptr);

                if ( unit ) enemy = unit;
            }
        }
    }
    return enemy;
}

void NC_STACK_ypabact::GetBestSectorPart(vec3d *arg)
{
    yw_130arg arg130;
    arg130.pos_x = arg->x;
    arg130.pos_z = arg->z;

    _world->GetSectorInfo(&arg130);

    vec2d ttmp = World::SectorIDToCenterPos2( arg130.CellId );

    arg->x = ttmp.x;
    arg->z = ttmp.y;

    if ( arg130.pcell->SectorType != 1 )
    {
        int v7 = 0;

        for (int y = 0; y < 3; y++)
        {
            for (int x = 0; x < 3; x++)
            {
                if ( arg130.pcell->buildings_health.At(x, y) > v7 )
                {
                    arg->z = 300.0 * (-1 + y) + ttmp.y;
                    arg->x = 300.0 * (-1 + x) + ttmp.x;

                    v7 = arg130.pcell->buildings_health.At(x, y);
                }
            }
        }
    }
}

void NC_STACK_ypabact::GetForcesRatio(bact_arg92 *arg)
{
    yw_130arg arg130;

    arg->energ1 = 0;
    arg->energ2 = 0;

    if ( arg->field_14 & 1 )
    {
        arg130.pos_x = _position.x;
        arg130.pos_z = _position.z;
    }
    else
    {
        arg130.pos_x = arg->pos.x;
        arg130.pos_z = arg->pos.z;
    }

    if ( _world->GetSectorInfo(&arg130) )
    {
        cellArea *cell = arg130.pcell;
        Common::Point pt = cell->CellId;

        if ( arg130.CellId.x != 0 && arg130.CellId.y != 0 )
        {
            // left-up
            cellArea &tcell = _world->SectorAt(pt.x - 1, pt.y - 1);

            if ( tcell.IsCanSee(_owner) )
            {
                for (NC_STACK_ypabact* &cl_unit : tcell.unitsList)
                {
                    if ( cl_unit->_owner && (cl_unit->_owner == _owner || !cl_unit->IsIgnoredByAI()) )
                    {
                        if ( cl_unit->_status != BACT_STATUS_DEAD &&
                            (cl_unit->_bact_type != BACT_TYPES_ROBO || cl_unit->_owner != _owner) &&
                             cl_unit->_bact_type != BACT_TYPES_MISSLE )
                        {
                            if ( cl_unit->_owner == _owner )
                                arg->energ1 += cl_unit->_energy;
                            else
                                arg->energ2 += cl_unit->_energy;
                        }
                    }
                }
            }
        }

        if ( arg130.CellId.y )
        {
            // up
            cellArea &tcell = _world->SectorAt(pt.x, pt.y - 1);

            if ( tcell.IsCanSee(_owner) )
            {
                for (NC_STACK_ypabact* &cl_unit : tcell.unitsList)
                {
                    if ( cl_unit->_owner && (cl_unit->_owner == _owner || !cl_unit->IsIgnoredByAI()) )
                    {
                        if ( cl_unit->_status != BACT_STATUS_DEAD &&
                            (cl_unit->_bact_type != BACT_TYPES_ROBO || cl_unit->_owner != _owner) &&
                             cl_unit->_bact_type != BACT_TYPES_MISSLE )
                        {
                            if ( cl_unit->_owner == _owner )
                                arg->energ1 += cl_unit->_energy;
                            else
                                arg->energ2 += cl_unit->_energy;
                        }
                    }
                }
            }
        }

        if ( arg130.CellId.x < _wrldSectors.x - 1 && arg130.CellId.y )
        {
            // right-up
            cellArea &tcell = _world->SectorAt(pt.x + 1, pt.y - 1);

            if ( tcell.IsCanSee(_owner) )
            {
                for (NC_STACK_ypabact* &cl_unit : tcell.unitsList)
                {
                    if ( cl_unit->_owner && (cl_unit->_owner == _owner || !cl_unit->IsIgnoredByAI()) )
                    {
                        if ( cl_unit->_status != BACT_STATUS_DEAD &&
                            (cl_unit->_bact_type != BACT_TYPES_ROBO || cl_unit->_owner != _owner) &&
                             cl_unit->_bact_type != BACT_TYPES_MISSLE )
                        {
                            if ( cl_unit->_owner == _owner )
                                arg->energ1 += cl_unit->_energy;
                            else
                                arg->energ2 += cl_unit->_energy;
                        }
                    }
                }
            }
        }

        if ( arg130.CellId.x )
        {
            // left
            cellArea &tcell = _world->SectorAt(pt.x - 1, pt.y);

            if ( tcell.IsCanSee(_owner) )
            {
                for (NC_STACK_ypabact* &cl_unit : tcell.unitsList)
                {
                    if ( cl_unit->_owner && (cl_unit->_owner == _owner || !cl_unit->IsIgnoredByAI()) )
                    {
                        if ( cl_unit->_status != BACT_STATUS_DEAD &&
                            (cl_unit->_bact_type != BACT_TYPES_ROBO || cl_unit->_owner != _owner) &&
                             cl_unit->_bact_type != BACT_TYPES_MISSLE )
                        {
                            if ( cl_unit->_owner == _owner )
                                arg->energ1 += cl_unit->_energy;
                            else
                                arg->energ2 += cl_unit->_energy;
                        }
                    }
                }
            }
        }

        // center
        if ( cell->IsCanSee(_owner) )
        {
            for (NC_STACK_ypabact* &cl_unit : cell->unitsList)
                {
                    if ( cl_unit->_owner && (cl_unit->_owner == _owner || !cl_unit->IsIgnoredByAI()) )
                    {
                        if ( cl_unit->_status != BACT_STATUS_DEAD &&
                            (cl_unit->_bact_type != BACT_TYPES_ROBO || cl_unit->_owner != _owner) &&
                             cl_unit->_bact_type != BACT_TYPES_MISSLE )
                        {
                            if ( cl_unit->_owner == _owner )
                                arg->energ1 += cl_unit->_energy;
                            else
                                arg->energ2 += cl_unit->_energy;
                        }
                    }
                }
        }

        if ( arg130.CellId.x < _wrldSectors.x - 1 )
        {
            // right
            cellArea &tcell = _world->SectorAt(pt.x + 1, pt.y);

            if ( tcell.IsCanSee(_owner) )
            {
               for (NC_STACK_ypabact* &cl_unit : tcell.unitsList)
                {
                    if ( cl_unit->_owner && (cl_unit->_owner == _owner || !cl_unit->IsIgnoredByAI()) )
                    {
                        if ( cl_unit->_status != BACT_STATUS_DEAD &&
                            (cl_unit->_bact_type != BACT_TYPES_ROBO || cl_unit->_owner != _owner) &&
                             cl_unit->_bact_type != BACT_TYPES_MISSLE )
                        {
                            if ( cl_unit->_owner == _owner )
                                arg->energ1 += cl_unit->_energy;
                            else
                                arg->energ2 += cl_unit->_energy;
                        }
                    }
                }
            }
        }

        if ( arg130.CellId.x != 0 && arg130.CellId.y < _wrldSectors.y - 1 )
        {
            // left-down
            cellArea &tcell = _world->SectorAt(pt.x - 1, pt.y + 1);

            if ( tcell.IsCanSee(_owner) )
            {
                for (NC_STACK_ypabact* &cl_unit : tcell.unitsList)
                {
                    if ( cl_unit->_owner && (cl_unit->_owner == _owner || !cl_unit->IsIgnoredByAI()) )
                    {
                        if ( cl_unit->_status != BACT_STATUS_DEAD &&
                            (cl_unit->_bact_type != BACT_TYPES_ROBO || cl_unit->_owner != _owner) &&
                             cl_unit->_bact_type != BACT_TYPES_MISSLE )
                        {
                            if ( cl_unit->_owner == _owner )
                                arg->energ1 += cl_unit->_energy;
                            else
                                arg->energ2 += cl_unit->_energy;
                        }
                    }
                }
            }
        }

        if ( arg130.CellId.y < _wrldSectors.y - 1  )
        {
            // down
            cellArea &tcell = _world->SectorAt(pt.x, pt.y + 1);

            if ( tcell.IsCanSee(_owner) )
            {
                for (NC_STACK_ypabact* &cl_unit : tcell.unitsList)
                {
                    if ( cl_unit->_owner && (cl_unit->_owner == _owner || !cl_unit->IsIgnoredByAI()) )
                    {
                        if ( cl_unit->_status != BACT_STATUS_DEAD &&
                            (cl_unit->_bact_type != BACT_TYPES_ROBO || cl_unit->_owner != _owner) &&
                             cl_unit->_bact_type != BACT_TYPES_MISSLE )
                        {
                            if ( cl_unit->_owner == _owner )
                                arg->energ1 += cl_unit->_energy;
                            else
                                arg->energ2 += cl_unit->_energy;
                        }
                    }
                }
            }
        }

        if ( arg130.CellId.x < _wrldSectors.x - 1 && arg130.CellId.y < _wrldSectors.y - 1 )
        {
            // down-right
            cellArea &tcell = _world->SectorAt(pt.x + 1, pt.y + 1);

            if ( tcell.IsCanSee(_owner) )
            {
                for (NC_STACK_ypabact* &cl_unit : tcell.unitsList)
                {
                    if ( cl_unit->_owner && (cl_unit->_owner == _owner || !cl_unit->IsIgnoredByAI()) )
                    {
                        if ( cl_unit->_status != BACT_STATUS_DEAD &&
                            (cl_unit->_bact_type != BACT_TYPES_ROBO || cl_unit->_owner != _owner) &&
                             cl_unit->_bact_type != BACT_TYPES_MISSLE )
                        {
                            if ( cl_unit->_owner == _owner )
                                arg->energ1 += cl_unit->_energy;
                            else
                                arg->energ2 += cl_unit->_energy;
                        }
                    }
                }
            }
        }

        if ( !(arg->field_14 & 2) )
        {
            int v33 = 0;

            if ( cell->SectorType == 1 )
            {
                v33 = cell->buildings_health.At(0, 0);
            }
            else
            {
                for (auto helth : cell->buildings_health)
                    v33 += helth;

                v33 /= cell->buildings_health.size();
            }

            if ( cell->owner == _owner )
            {
                if ( arg->field_14 & 4 )
                    arg->energ1 += v33 * 120;
            }
            else
            {
                arg->energ2 += v33 * 120;
            }
        }
    }
}

void NC_STACK_ypabact::GetFormationPosition(bact_arg94 *arg)
{
    vec3d v2d = _rotation.AxisZ().X0Z();
    v2d.normalise();

    arg->pos1 = _position - v2d * ( (arg->field_0 / 3 + 1) * 150.0 );

    int v6 = arg->field_0 % 3;

    if ( v6 == 0 )
    {
        arg->pos1.x += 100.0 * v2d.z;
        arg->pos1.z += -100.0 * v2d.x;
    }
    else if ( v6 == 2 )
    {
        arg->pos1.x += -100.0 * v2d.z;
        arg->pos1.z += 100.0 * v2d.x;
    }

    // With y = 0
}
