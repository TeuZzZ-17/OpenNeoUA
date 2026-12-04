// Energy and damage, death, plasma currency, elite medals, progressive fire rate and stun phases.
// Split from this file:
//   ypabact_energy.cpp - Progressive fire rate, energy changes and stun phases
//   ypabact_damage_fx.cpp - Destruction FX, chain FX triggers and dead-time update
//   shared declarations: ypabact_damage_parts.h
#include "game/ypabact_internal.h"
#include <algorithm>
#include "game/ypabact_damage_parts.h"

const ypabact_TEliteUnitConfig &ypabact_GetEliteUnitConfig()
{
    static const ypabact_TEliteUnitConfig config = []()
    {
        ypabact_TEliteUnitConfig result;

        World::TAuthoredScalar statBonus;
        if ( World::ParseAuthoredScalar(
                 System::IniConf::GameEliteUnitMaxStatBonus.Get<std::string>(), statBonus) &&
             statBonus.percent && std::isfinite(statBonus.value) && statBonus.value > 0.0f )
        {
            result.maxStatBonusPercent = std::min(statBonus.value, 100.0f);
        }

        const std::string medalsText =
            System::IniConf::GameEliteUnitMaxMedals.Get<std::string>();
        char *medalsTail = nullptr;
        const long medals = std::strtol(medalsText.c_str(), &medalsTail, 10);
        if ( medalsTail != medalsText.c_str() )
        {
            while ( *medalsTail == ' ' || *medalsTail == '\t' )
                ++medalsTail;
            if ( *medalsTail == '\0' && medals > 0 )
                result.maxMedals = (uint8_t)std::min(medals, 255L);
        }

        const std::string killsText = System::IniConf::GameEliteUnitKillsPerMedal.Get<std::string>();
        char *killsTail = nullptr;
        const long kills = std::strtol(killsText.c_str(), &killsTail, 10);
        if ( killsTail != killsText.c_str() )
        {
            while ( *killsTail == ' ' || *killsTail == '\t' ) ++killsTail;
            if ( *killsTail == '\0' && kills > 0 )
                result.killsPerMedal = (uint32_t)std::min(kills, 100000L);
        }

        char *glowTail = nullptr;
        const std::string glowText =
            System::IniConf::GameEliteUnitMaxGlowIntensity.Get<std::string>();
        const float glow = std::strtof(glowText.c_str(), &glowTail);
        if ( glowTail != glowText.c_str() && std::isfinite(glow) )
        {
            while ( *glowTail == ' ' || *glowTail == '\t' )
                ++glowTail;
            if ( *glowTail == '\0' )
                result.maxGlowIntensity = std::max(0.0f, std::min(glow, 1.0f));
        }

        World::TVisualTint tint;
        if ( World::ParseVisualTint(
                 System::IniConf::GameEliteUnitGlowTint.Get<std::string>(), &tint) )
        {
            result.glowTint = tint;
        }

        char *pulseTail = nullptr;
        const std::string pulseText =
            System::IniConf::GameEliteUnitGlowPulseSeconds.Get<std::string>();
        const float pulse = std::strtof(pulseText.c_str(), &pulseTail);
        if ( pulseTail != pulseText.c_str() && std::isfinite(pulse) )
        {
            while ( *pulseTail == ' ' || *pulseTail == '\t' )
                ++pulseTail;
            if ( *pulseTail == '\0' && pulse > 0.0f )
                result.glowPulseSeconds = std::min(pulse, 60.0f);
        }

        return result;
    }();

    return config;
}

float ypabact_SafeDamageMult(float mult)
{
    return mult >= 0.0 ? mult : 1.0;
}

bool ypabact_IsConfiguredAreaEffectTarget(const NC_STACK_ypabact *source,
                                                  const NC_STACK_ypabact *target)
{
    return source && target && source != target &&
           target->_bact_type != BACT_TYPES_MISSLE &&
           target->_energy > 0 && target->_energy_max > 0 &&
           target->_status != BACT_STATUS_DEAD &&
           target->_status != BACT_STATUS_CREATE &&
           target->_status != BACT_STATUS_BEAM &&
           !(target->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 |
                                    BACT_STFLAG_CLEAN | BACT_STFLAG_NORENDER));
}

void ypabact_ApplyConfiguredDamage(NC_STACK_ypabact *source,
                                          NC_STACK_ypabact *target,
                                          int rawDamage)
{
    if ( !source || !target || rawDamage <= 0 ||
         !ypabact_IsConfiguredAreaEffectTarget(source, target) )
        return;

    const int damage = target->CalcShieldedCustomDamage(rawDamage);
    if ( damage <= 0 )
        return;

    bact_arg84 damageArg;
    damageArg.energy = -damage;
    damageArg.unit = source;
    damageArg.killerOwner = source->_owner;
    damageArg.bypassAttackerDamageModifiers = true;
    target->ModifyEnergy(&damageArg);
}

void ypabact_ApplyInlinePhysicalImpactDamage(NC_STACK_ypabact *fragment,
                                                     NC_STACK_ypabact *directTarget)
{
    NC_STACK_ypaworld *world = fragment ? fragment->getBACT_pWorld() : nullptr;
    if ( !fragment || !directTarget || !world ||
         world->_isNetGame || !fragment->_inlinePhysicalFX ||
         fragment->_inlinePhysicalImpactDamageSpent ||
         fragment->_inlinePhysicalFX->impact_energy <= 0 ||
         !ypabact_IsConfiguredAreaEffectTarget(fragment, directTarget) )
    {
        return;
    }

    // A physical fragment can deal gameplay damage only once. It may continue
    // bouncing visually afterwards, but repeated contact cannot become a damage loop.
    fragment->_inlinePhysicalImpactDamageSpent = true;

    const int rawDamage = fragment->_inlinePhysicalFX->impact_energy;
    ypabact_ApplyConfiguredDamage(fragment, directTarget, rawDamage);

    const float radius = fragment->_inlinePhysicalFX->impact_energy_radius;
    if ( !(radius > 0.0f) || !std::isfinite(radius) )
        return;

    const vec3d origin = fragment->_position;
    const float radiusSq = radius * radius;
    if ( !std::isfinite(radiusSq) )
        return;

    const int sectorRadius = (int)(radius / World::CVSectorLength) + 2;
    const Common::Point center = World::PositionToSectorID(origin);
    std::unordered_set<NC_STACK_ypabact *> visited;
    visited.insert(directTarget);

    for ( int y = center.y - sectorRadius; y <= center.y + sectorRadius; y++ )
    {
        for ( int x = center.x - sectorRadius; x <= center.x + sectorRadius; x++ )
        {
            const Common::Point cellId(x, y);
            if ( !world->IsSector(cellId) )
                continue;

            for ( NC_STACK_ypabact *target :
                  world->SectorAt(cellId).unitsList.safe_iter() )
            {
                if ( !ypabact_IsConfiguredAreaEffectTarget(fragment, target) ||
                     !visited.insert(target).second )
                {
                    continue;
                }

                const vec3d delta = target->_position - origin;
                const float distanceSq = delta.dot(delta);
                if ( !std::isfinite(distanceSq) || distanceSq > radiusSq )
                    continue;

                ypabact_ApplyConfiguredDamage(fragment, target, rawDamage);
            }
        }
    }
}

void ypabact_ApplyConfiguredAtDeathEffects(NC_STACK_ypabact *source)
{
    NC_STACK_ypaworld *world = source ? source->getBACT_pWorld() : nullptr;
    const bool hasPush = source && source->_at_death_push_force > 0.0f &&
                         source->_at_death_push_radius > 0.0f;
    const bool hasDamage = source && source->_at_death_energy > 0 &&
                           source->_at_death_energy_radius > 0.0f;
    if ( !world || world->_isNetGame || (!hasPush && !hasDamage) )
        return;

    const vec3d origin = source->_position;
    const float pushRadius = hasPush ? source->_at_death_push_radius : 0.0f;
    const float damageRadius = hasDamage ? source->_at_death_energy_radius : 0.0f;
    const float searchRadius = std::max(pushRadius, damageRadius);
    const float searchRadiusSq = searchRadius * searchRadius;
    if ( !isfinite(searchRadiusSq) )
        return;

    // F10 debug: preserve each configured at-death effect volume after the source disappears.
    if ( hasPush )
        world->DebugAddAtDeathSphere(origin, pushRadius);
    if ( hasDamage )
        world->DebugAddAtDeathSphere(origin, damageRadius);

    const float pushRadiusSq = pushRadius * pushRadius;
    const float damageRadiusSq = damageRadius * damageRadius;
    const int sectorRadius = (int)(searchRadius / World::CVSectorLength) + 2;
    const Common::Point center = World::PositionToSectorID(origin);
    std::unordered_set<NC_STACK_ypabact *> visited;

    for ( int y = center.y - sectorRadius; y <= center.y + sectorRadius; y++ )
    {
        for ( int x = center.x - sectorRadius; x <= center.x + sectorRadius; x++ )
        {
            const Common::Point cellId(x, y);
            if ( !world->IsSector(cellId) )
                continue;

            for ( NC_STACK_ypabact *target : world->SectorAt(cellId).unitsList.safe_iter() )
            {
                if ( !ypabact_IsConfiguredAreaEffectTarget(source, target) ||
                     !visited.insert(target).second )
                {
                    continue;
                }

                const vec3d delta = target->_position - origin;
                const float distanceSq = delta.dot(delta);
                if ( !isfinite(distanceSq) || distanceSq > searchRadiusSq )
                    continue;

                const float distance = distanceSq > 0.0f ? sqrtf(distanceSq) : 0.0f;

                if ( hasDamage && distanceSq <= damageRadiusSq )
                {
                    const float damageFalloff = World::BlastPushFalloffFactor(
                        distance, damageRadius, source->_at_death_energy_falloff != 0);
                    const int rawDamage = (int)ceilf(
                        (float)source->_at_death_energy * damageFalloff);
                    if ( rawDamage > 0 )
                        ypabact_ApplyConfiguredDamage(source, target, rawDamage);
                }

                if ( target->_energy <= 0 || target->_status == BACT_STATUS_DEAD )
                    continue;

                if ( hasPush && distanceSq <= pushRadiusSq &&
                     target->CanReceiveConfiguredPush() && distance > 0.001f )
                {
                    const float pushFalloff = World::BlastPushFalloffFactor(
                        distance, pushRadius, source->_at_death_push_falloff != 0);
                    const float appliedForce =
                        source->_at_death_push_force *
                        pushFalloff *
                        target->GetPushResistanceMultiplier();

                    if ( appliedForce > 0.0f )
                        target->ApplyConfiguredPush(delta / distance, appliedForce);
                }
            }
        }
    }
}

NC_STACK_ypabact *ypabact_ResolveSessionKillCreditedUnit(NC_STACK_ypabact *victim)
{
    if ( !victim )
        return nullptr;

    NC_STACK_ypabact *candidate = victim->_killer;
    std::unordered_set<NC_STACK_ypabact *> visited;

    // Normalize attached components and Host Station Robo-Guns, then follow a
    // bounded chain through dying damage sources. This preserves the original
    // attacker for simultaneous chain kills instead of awarding only the first
    // directly destroyed unit.
    while ( candidate && candidate != victim && visited.insert(candidate).second )
    {
        if ( (candidate->_isUnitGunChild || candidate->_isDummy) &&
             candidate->_parent && candidate->_parent != candidate )
        {
            candidate = candidate->_parent;
            continue;
        }

        // Robo-Guns are weapons of the Host Station, not independent Elite
        // units. Normalize their kills to the owning Robo so Host Stations can
        // never gain medals, glow or stat bonuses through attached turrets.
        if ( candidate->_bact_type == BACT_TYPES_GUN )
        {
            NC_STACK_ypagun *gun = dynamic_cast<NC_STACK_ypagun *>(candidate);
            if ( gun && gun->IsRoboGun() && candidate->_host_station &&
                 candidate->_host_station != candidate )
            {
                candidate = candidate->_host_station;
                continue;
            }
        }

        const bool candidateIsDying =
            candidate->_status == BACT_STATUS_DEAD ||
            (candidate->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2));

        if ( candidateIsDying && candidate->_killer &&
             candidate->_killer != candidate )
        {
            candidate = candidate->_killer;
            continue;
        }

        return candidate;
    }

    return nullptr;
}

bool ypabact_HasGroundDecalSupport(NC_STACK_ypabact *unit)
{
    if ( !unit || !unit->getBACT_pWorld() )
        return false;

    // A crash Ground Decal is valid only when terrain is immediately below the
    // vehicle body. This also rejects death-state transitions that reach the
    // crash trigger while the vehicle is still airborne.
    const float bodyToGround =
        unit->getBACT_viewer() ? unit->_viewer_overeof : unit->_overeof;
    const float supportReach =
        std::max(100.0f, std::fabs(bodyToGround) + 50.0f);

    ypaworld_arg136 support;
    support.stPos = unit->_position;
    support.vect = vec3d::OY(supportReach);
    support.flags = 0;
    unit->getBACT_pWorld()->ypaworld_func136(&support);

    return support.isect &&
           std::isfinite(support.isectPos.y) &&
           support.isectPos.y >= unit->_position.y - 0.25f;
}

// OpenNeoUA custom: crater_radius / crater_depth of a vehicle dig the ground
// below the wreck, once, where the "destroyed" ground decal would go.
// SpawnTerrainCrater refuses roofs, walls and netgames; no terrain right below
// the body (still airborne) means no crater. Off unless both keys are set.
void NC_STACK_ypabact::MakeDestroyedCrater()
{
    if ( _destroyedCraterMade || !_craterConfig.defined || !_world || _world->_isNetGame ||
         _kamikaze_ground_decals_handled || !ypabact_HasGroundDecalSupport(this) )
        return;

    ypaworld_arg136 groundHit;
    groundHit.stPos = vec3d(_position.x, -30000.0, _position.z);
    groundHit.vect = vec3d(0.0, 50000.0, 0.0);
    groundHit.flags = 0;
    _world->ypaworld_func136(&groundHit);

    if ( groundHit.isect )
    {
        _destroyedCraterMade = true;
        _world->SpawnTerrainCrater(_craterConfig, groundHit);
    }
}

void NC_STACK_ypabact::Die()
{
    if ( _status_flg & BACT_STFLAG_DEATH1 )
        return;

    ResetAlternativeView();

    CrashDiag::Breadcrumb("BACT_DEATH",
                          "begin ptr=%p gid=%d type=%d owner=%d status=%d flags=0x%x energy=%d killer_gid=%d killer_owner=%d parent_gid=%d host_gid=%d kids=%zu",
                          this, _gid, _bact_type, _owner, _status, _status_flg,
                          _energy, _killer ? _killer->_gid : 0, _killer_owner,
                          _parent ? _parent->_gid : 0,
                          _host_station ? _host_station->_gid : 0,
                          _kidList.size());

    // OpenNeoUA custom: lightweight single-player kill marks. Each victim death is
    // credited independently, including simultaneous chain kills, while attached
    // guns/dummies are normalized to their carrying unit. Friendly/self kills,
    // components and missiles never award marks.
    NC_STACK_ypabact *creditedKiller = ypabact_ResolveSessionKillCreditedUnit(this);
    const uint8_t creditedOwner = creditedKiller ? creditedKiller->_owner : (uint8_t)World::OWNER_0;

    if ( _world && !_world->_isNetGame && creditedKiller &&
         _owner != World::OWNER_0 && creditedOwner != World::OWNER_0 &&
         _owner != creditedOwner && creditedKiller != this &&
         _bact_type != BACT_TYPES_MISSLE && !_isUnitGunChild && !_isDummy &&
         creditedKiller->_bact_type != BACT_TYPES_MISSLE &&
         creditedKiller->CanUseSessionKillMarks() )
    {
        creditedKiller->AwardSessionKill(_bact_type == BACT_TYPES_ROBO);
    }

    if ( _isUnitGunChild )
        ypabact_SafeDetachControlFrom(this, _parent);

    // OpenNeoUA gfx.dynamic_lights (render only): the flash of the destroyed unit.
    // Projectiles flash in NC_STACK_ypamissile::Impact().
    if ( _world && _bact_type != BACT_TYPES_MISSLE && !_isDummy && std::isfinite(_radius) )
        _world->AddFlashLight(_position, std::max(450.0f, std::min(_radius * 6.0f, 1400.0f)),
                              2.0f, 1.1f, 0.45f, 700);

    // Before the Debuffs are cleared: the newest one with death_spawn_* decides what spawns.
    ypabact_ApplyDebuffDeathSpawn(this);
    ClearActiveDebuff();
    _carrier_spawned_gids.clear();
    CleanupUnitGuns(true, true);

    int maxy = _world->getYW_mapSizeY();
    int maxx = _world->getYW_mapSizeX();

    uamessage_dead deadMsg;
    deadMsg.msgID = UAMSG_DEAD;
    deadMsg.owner = _owner;
    deadMsg.id = _gid;
    deadMsg.newParent = 0;
    deadMsg.landed = 0;
    deadMsg.classID = _bact_type;

    if ( _killer )
        deadMsg.killer = _killer->_gid;
    else
        deadMsg.killer = 0;

    deadMsg.killerOwner = _killer_owner;

    NC_STACK_ypabact *deputy = nullptr;

    if (!_kidList.empty())
    {

        for (World::RefBactList::iterator it = _kidList.begin(); it != _kidList.end(); )
        {
            // Forward dereference iterator and next
            NC_STACK_ypabact *kid = *it;
            it++;

            if ( kid->_status == BACT_STATUS_DEAD )
            {
                if ( _parent )
                    _parent->AddSubject(kid);
                else
                    _world->ypaworld_func134(kid);

                kid->_status_flg |= BACT_STFLAG_NOMSG;
            }
            else
            {
                float kidLen = (kid->_position.XZ() - _position.XZ()).square();

                float deputyLen;

                if ( deputy )
                    deputyLen = (deputy->_position.XZ() - _position.XZ()).square();
                else
                    deputyLen = (POW2(maxx) + POW2(maxy)) * World::CVSectorLength * World::CVSectorLength;

                if ( kid->_bact_type == BACT_TYPES_UFO )
                    kidLen = (POW2(maxx) + POW2(maxy)) * World::CVSectorLength * World::CVSectorLength - 1000.0;

                if ( kidLen <= deputyLen )
                    deputy = kid;
            }
        }

        if ( deputy )
        {
            if ( _parent )
                _parent->AddSubject(deputy);
            else
                _world->ypaworld_func134(deputy);

            while ( !_kidList.empty() )
                deputy->AddSubject(_kidList.front());

            setTarget_msg arg67;
            arg67.tgt_pos = _primTpos;
            arg67.tgt.pbact = _primT.pbact;
            arg67.tgt_type = _primTtype;
            arg67.priority = 0;

            deputy->SetTarget(&arg67);

            deputy->CopyWaypointsStuff(this);

            deputy->_commandID = _commandID;
            deputy->_aggr = _aggr;

            if ( _world->_isNetGame )
            {
                if (_owner)
                    deadMsg.newParent = deputy->_gid;
            }
        }
        else
        {
            for(World::RefBactList::iterator kidXit = _kidList.begin(); kidXit != _kidList.end(); )
            {
                NC_STACK_ypabact *kidX = *kidXit;
                kidXit++;

                for ( World::RefBactList::iterator kidYit = kidX->_kidList.begin(); kidYit != kidX->_kidList.end(); )
                {
                    NC_STACK_ypabact *kidY = *kidYit;
                    kidYit++;

                    _world->ypaworld_func134(kidY);

                    if ( kidY->_status != BACT_STATUS_DEAD )
                        ypa_log_out("Scheisse, da hфngt noch ein Lebendiger unter der Leiche! owner %d, state %d, class %d\n", kidY->_owner, kidY->_status, _bact_type);
                }
                _world->ypaworld_func134(kidX);
            }
        }
    }

    NC_STACK_ypabact *v76 = _world->getYW_userHostStation();

    if ( !deputy && IsParentMyRobo()&& !(_status_flg & BACT_STFLAG_NOMSG) )
    {
        robo_arg134 v53;

        if ( v76 == _host_station )
        {
            if ( _bact_type == BACT_TYPES_GUN )
            {
                if ( _weapon != -1 || HasMinigun() )
                {
                    v53.field_14 = 80;
                    v53.field_4 = 31;
                }
                else
                {
                    v53.field_14 = 80;
                    v53.field_4 = 32;
                }

                v53.field_10 = 0;
                v53.field_C = 0;
                v53.field_8 = 0;
                v53.unit = this;

                _host_station->placeMessage(&v53);
            }
            else
            {
                if ( !(_status_flg & BACT_STFLAG_CLEAN) )
                {
                    v53.field_8 = _commandID;
                    v53.unit = this;
                    v53.field_10 = 0;
                    v53.field_14 = 44;
                    v53.field_C = 0;
                    v53.field_4 = 8;

                    _host_station->placeMessage(&v53);
                }
            }
        }
        else
        {
            if ( _killer && v76 == _killer->_host_station )
            {
                v53.field_4 = 5;
                v53.unit = _killer;
                v53.field_8 = _primT_cmdID;
                v53.field_10 = 0;
                v53.field_C = 0;
                v53.field_14 = 36;

                _host_station->placeMessage(&v53);
            }
        }

    }

    CleanAttackersTarget();

    if ( _parent )
    {
        for (World::MissileList::iterator it = _missiles_list.begin(); it != _missiles_list.end(); it = _missiles_list.erase(it))
        {
            NC_STACK_ypamissile *miss = *it;

            _parent->_missiles_list.push_back(miss);
            miss->SetLauncherBact( _parent );
        }
    }
    else
    {
        for (World::MissileList::iterator it = _missiles_list.begin(); it != _missiles_list.end(); it = _missiles_list.erase(it))
        {
            NC_STACK_ypamissile *miss = *it;

            miss->ResetViewing();

            setState_msg arg119;
            arg119.newStatus = BACT_STATUS_DEAD;
            arg119.unsetFlags = 0;
            arg119.setFlags = 0;
            miss->SetStateInternal(&arg119);

            setTarget_msg arg67;
            arg67.tgt_type = BACT_TGT_TYPE_NONE;
            arg67.priority = 0;
            miss->SetTarget(&arg67);

            miss->_parent = nullptr;

            _world->ypaworld_func144(miss);
        }
    }


    if ( _secndTtype == BACT_TGT_TYPE_UNIT )
        _secndT.pbact->DeleteAttacker(this, 1);

    if ( _primTtype == BACT_TGT_TYPE_UNIT )
        _primT.pbact->DeleteAttacker(this, 0);

    ypabact_ApplyConfiguredAtDeathEffects(this);
    ypabact_TrySpawnAtDeath(this);

    _secndTtype = BACT_TGT_TYPE_NONE;
    _primTtype = BACT_TGT_TYPE_NONE;

    ypabact_FireRadialShotAtDeath(this);

    _status = BACT_STATUS_DEAD;
    _commandID = 0;
    _status_flg |= BACT_STFLAG_DEATH1;
    _dead_time = _clock;

    if ( _status_flg & BACT_STFLAG_LAND )
    {
        if ( _vp_active == 1 || _vp_active == 6 )
        {
            setState_msg arg119;
            arg119.unsetFlags = 0;
            arg119.newStatus = BACT_STATUS_NOPE;
            arg119.setFlags = BACT_STFLAG_DEATH2;

            SetStateInternal(&arg119);

            if ( _world->_isNetGame )
            {
                if (_owner)
                    deadMsg.landed = 1;
            }
        }
    }

    if ( _oflags & BACT_OFLAG_USERINPT )
    {
        if ( !(_oflags & BACT_OFLAG_VIEWER) )
        {
            if ( _parent )
                setBACT_inputting(false);
        }
    }

    if ( _world->_isNetGame )
    {
        if ( _owner )
        {
            if ( _bact_type != BACT_TYPES_ROBO )
                _world->NetBroadcastMessage(&deadMsg, sizeof(deadMsg), true);
        }
    }

    if ( _owner )
    {
        if ( !(_status_flg & BACT_STFLAG_CLEAN) )
            _world->HistoryAktKill(this);
    }

    CrashDiag::Breadcrumb("BACT_DEATH",
                          "end ptr=%p gid=%d type=%d owner=%d status=%d flags=0x%x",
                          this, _gid, _bact_type, _owner, _status, _status_flg);
}

int ypabact_GetStunPhaseDuration(const NC_STACK_ypabact *bact, int phase)
{
    const bool ufo = bact->_bact_type == BACT_TYPES_UFO;
    const bool turning = phase == 0 || phase == 1;
    float baseDuration;

    if ( turning )
    {
        const float effectiveMaxRot = fabs(bact->_maxrot);
        baseDuration = effectiveMaxRot > 0.001f
                           ? C_2PI * 1000.0f / effectiveMaxRot
                           : 12000.0f;
    }
    else if ( ufo )
    {
        static const int ufoDurations[] = {0, 0, 1200, 1500, 1400, 1400};
        baseDuration = (float)ufoDurations[phase % 6];
    }
    else
    {
        static const int durations[] = {0, 0, 1200, 1500};
        baseDuration = (float)durations[phase & 3];
    }

    const float motionLevel =
        std::max(0.0f, std::min(bact->_active_debuff.stun_motion_level, 1.0f));
    return std::max(120, (int)(baseDuration * motionLevel + 0.5f));
}

int ypabact_GetNextStunPhase(const NC_STACK_ypabact *bact, int currentPhase)
{
    if ( bact->_bact_type != BACT_TYPES_UFO )
        return (currentPhase + 1) & 3;

    int nextPhase = rand() % 6;
    if ( nextPhase == currentPhase )
        nextPhase = (nextPhase + 1) % 6;
    return nextPhase;
}

void ypabact_AdvanceStunPhase(NC_STACK_ypabact *bact, int clock)
{
    TActiveDebuffState &debuff = bact->_active_debuff;

    if ( debuff.stun_next_move_time <= 0 )
    {
        if ( bact->_bact_type == BACT_TYPES_UFO )
            debuff.stun_move_phase = rand() % 6;
        else
            debuff.stun_move_phase = 0;

        debuff.stun_next_move_time =
            clock + ypabact_GetStunPhaseDuration(bact, debuff.stun_move_phase);
        return;
    }

    while ( clock >= debuff.stun_next_move_time )
    {
        debuff.stun_move_phase =
            ypabact_GetNextStunPhase(bact, debuff.stun_move_phase);
        debuff.stun_next_move_time +=
            ypabact_GetStunPhaseDuration(bact, debuff.stun_move_phase);
    }
}

vec3d ypabact_BuildStunIntent(const mat3x3 &rotation, bool verticalUnit,
                                          bool ufo, int phase)
{
    float forward = 0.0f;
    float side = 0.0f;
    float vertical = 0.0f;

    if ( ufo )
    {
        switch ( phase % 6 )
        {
        case 0: side = 1.0f; break;
        case 1: side = -1.0f; break;
        case 2: forward = -1.0f; break;
        case 3: forward = 1.0f; break;
        case 4: forward = 0.15f; vertical = -1.0f; break;
        default: forward = 0.15f; vertical = 1.0f; break;
        }
    }
    else
    {
        switch ( phase & 3 )
        {
        case 0: forward = 0.55f; side = 1.0f; vertical = verticalUnit ? -0.7f : 0.0f; break;
        case 1: forward = -0.55f; side = -1.0f; vertical = verticalUnit ? 0.7f : 0.0f; break;
        case 2: forward = -1.0f; side = 0.55f; vertical = verticalUnit ? 0.45f : 0.0f; break;
        default: forward = 1.0f; side = -0.55f; vertical = verticalUnit ? -0.45f : 0.0f; break;
        }
    }

    vec3d intent =
        rotation.AxisZ() * forward +
        rotation.AxisX() * side +
        vec3d::OY(vertical);
    if ( intent.normalise() <= 0.001f )
        intent = rotation.AxisZ();

    return intent;
}

void ypabact_UpdateStunFloorSafety(NC_STACK_ypabact *bact)
{
    NC_STACK_ypaworld *world = bact ? bact->getBACT_pWorld() : nullptr;
    if ( !bact || !ypabact_IsAirVehicle(bact) || !world )
        return;

    TActiveDebuffState &debuff = bact->_active_debuff;

    if ( bact->_status_flg & BACT_STFLAG_LAND )
    {
        debuff.stun_floor_close = true;
    }
    else if ( debuff.stun_next_floor_check_time <= 0 ||
              bact->_clock >= debuff.stun_next_floor_check_time )
    {
        debuff.stun_next_floor_check_time = bact->_clock + 100;

        const float probeDistance =
            std::max(150.0f, std::max(bact->_height, bact->_radius * 2.0f));

        ypaworld_arg136 floorProbe = {};
        floorProbe.stPos = bact->_position;
        floorProbe.vect = vec3d::OY(probeDistance);
        floorProbe.flags = 0;

        world->ypaworld_func136(&floorProbe);

        const float safeClearance = std::max(50.0f, bact->_radius * 1.25f);
        debuff.stun_floor_close =
            floorProbe.isect && floorProbe.tVal * probeDistance <= safeClearance;
    }

    if ( debuff.stun_floor_close && bact->_target_dir.y > -0.35f )
    {
        bact->_target_dir.y = -0.35f;
        bact->_target_dir.normalise();
    }
}

void NC_STACK_ypabact::GetSummary(bact_arg81 *arg)
{
    for ( NC_STACK_ypabact* &node : _kidList )
        node->GetSummary(arg);

    if ( _status != BACT_STATUS_DEAD )
    {
        switch ( arg->enrg_type )
        {
        case 1:
            arg->enrg_sum += _energy;
            break;

        case 3:
            arg->enrg_sum++;
            break;

        case 2:
            arg->enrg_sum += _shield;
            break;

        case 4:
            arg->enrg_sum += _energy_max;
            break;

        case 5:
        {
            arg->enrg_sum += _attackersList.size();
        }
        break;

        default:
            break;
        }
    }
}

// Update bact energy
void NC_STACK_ypabact::EnergyInteract(update_msg *arg)
{
    if ( _status != BACT_STATUS_DEAD )
    {
        int v16 = _clock - _energy_time;

        if ( v16 >= 1500 )
        {
            _energy_time = _clock;

            yw_arg176 arg176;
            arg176.owner = _pSector->owner;

            _world->ypaworld_func176(&arg176);

            float v14 = v16 / 1000.0;

            const float powerEnergyMultiplier = ReadPowerStationEnergyMultiplier();
            float denerg = powerEnergyMultiplier * _energy_max * v14 * _pSector->energy_power * arg176.field_4 / 7000.0;

            // regen_malus (Debuff) lowers only what the unit gains; the drain of enemy power stays as it is.
            const float regenMult = _active_debuff.active ? ypabact_DebuffMalusToMult(_active_debuff.regen_malus) : 1.0f;

            if ( _owner == _pSector->owner )
                _energy += denerg * regenMult;
            else if ( !IsInvulnerableToDamage() )
                _energy -= denerg;

            TMobilePowerInfluence mobilePower = _world->FindMobilePowerInfluenceForUnit(this);
            // Same scale as a power station: power N at the generator = a station of power N in the sector.
            float mobileDelta = powerEnergyMultiplier * _energy_max * v14 * (mobilePower.AlliedEnergyPower - mobilePower.EnemyEnergyPower) / 7000.0;

            if ( mobileDelta > 0.0 )
                mobileDelta *= regenMult;

            if ( mobileDelta >= 0.0 || !IsInvulnerableToDamage() )
                _energy += mobileDelta;

            if ( _energy < 0 )
                _energy = 0;

            if ( _energy > _energy_max )
                _energy = _energy_max;
        }
    }
}

bool NC_STACK_ypabact::CanUseSessionKillMarks() const
{
    // UFO and Host Station classes are explicitly outside the unit medal system.
    // They may never acquire, display or benefit from session kill marks.
    return _bact_type != BACT_TYPES_UFO &&
           _bact_type != BACT_TYPES_ROBO;
}

uint8_t NC_STACK_ypabact::GetSessionKillMarks() const
{
    if ( !_world || _world->_isNetGame || !CanUseSessionKillMarks() )
        return 0;

    return std::min<uint8_t>(_sessionKillMarks, ypabact_GetEliteUnitConfig().maxMedals);
}

void NC_STACK_ypabact::AwardSessionKill(bool hostStation)
{
    if ( !_world || _world->_isNetGame || !CanUseSessionKillMarks() )
        return;
    const auto &config = ypabact_GetEliteUnitConfig();
    if ( hostStation )
    {
        _sessionKillMarks = config.maxMedals;
        _sessionKillsTowardMedal = 0;
    }
    else if ( _sessionKillMarks < config.maxMedals )
    {
        if ( ++_sessionKillsTowardMedal >= config.killsPerMedal )
        {
            ++_sessionKillMarks;
            _sessionKillsTowardMedal = 0;
        }
    }
}

float NC_STACK_ypabact::GetEliteMedalProgress() const
{
    const ypabact_TEliteUnitConfig &config = ypabact_GetEliteUnitConfig();
    const uint8_t medals = GetSessionKillMarks();
    if ( medals == 0 || config.maxMedals == 0 )
        return 0.0f;

    return std::min(1.0f, (float)medals / (float)config.maxMedals);
}

float NC_STACK_ypabact::GetEliteStatBonusPercent() const
{
    return ypabact_GetEliteUnitConfig().maxStatBonusPercent * GetEliteMedalProgress();
}

float NC_STACK_ypabact::GetEliteStatMultiplier() const
{
    return 1.0f + GetEliteStatBonusPercent() / 100.0f;
}

float NC_STACK_ypabact::GetEliteGlowIntensity() const
{
    return ypabact_GetEliteUnitConfig().maxGlowIntensity * GetEliteMedalProgress();
}

int ypabact_GetProgressiveWeaponBaseShotTime(const NC_STACK_ypabact *bact,
                                                       const World::TWeapProto &proto)
{
    if ( !bact )
        return 0;

    return (bact->_oflags & BACT_OFLAG_USERINPT) ? proto.shot_time_user : proto.shot_time;
}

bool ypabact_HasProgressiveWeaponFireRate(const NC_STACK_ypabact *bact,
                                                  const World::TWeapProto &proto)
{
    const int baseShotTime = ypabact_GetProgressiveWeaponBaseShotTime(bact, proto);
    return proto.ramp_up_time > 0 &&
           proto.ramp_up_max_shot_time > 0 &&
           baseShotTime > proto.ramp_up_max_shot_time;
}

void NC_STACK_ypabact::ResetProgressiveWeaponFireRate()
{
    _progressive_weapon_id = -1;
    _progressive_weapon_level = 0.0f;
    _progressive_weapon_requested = false;
    _progressive_weapon_overheat_active = false;
    _progressive_weapon_overheat_elapsed_ms = 0.0;
    _progressive_weapon_overheat_hp_drain_remainder = 0.0;
}

void NC_STACK_ypabact::RegisterProgressiveWeaponFireRequest(int weaponId)
{
    if ( !_world || !ypabact_IsValidWeaponId(this, weaponId) )
        return;

    const World::TWeapProto &proto = _world->GetWeaponsProtos().at(weaponId);
    if ( !ypabact_HasProgressiveWeaponFireRate(this, proto) )
        return;

    if ( _progressive_weapon_id != weaponId )
    {
        _progressive_weapon_id = weaponId;
        _progressive_weapon_level = 0.0f;
    }

    _progressive_weapon_requested = true;
}

int NC_STACK_ypabact::GetProgressiveWeaponShotTime(const World::TWeapProto &proto,
                                                    int fallbackShotTime)
{
    if ( !ypabact_HasProgressiveWeaponFireRate(this, proto) ||
         _progressive_weapon_id < 0 || !_world ||
         !ypabact_IsValidWeaponId(this, _progressive_weapon_id) ||
         &_world->GetWeaponsProtos().at(_progressive_weapon_id) != &proto )
    {
        return fallbackShotTime;
    }

    if ( fallbackShotTime <= proto.ramp_up_max_shot_time )
        return fallbackShotTime;

    const float level = std::max(0.0f, std::min(_progressive_weapon_level, 1.0f));
    const double slow = (double)fallbackShotTime;
    const double fast = (double)proto.ramp_up_max_shot_time;
    const double interpolated = slow + (fast - slow) * (double)level;

    if ( !std::isfinite(interpolated) )
        return fallbackShotTime;

    return std::max(1, (int)floor(interpolated + 0.5));
}

const std::string &NC_STACK_ypabact::GetProgressiveWeaponOverheatIcon()
{
    static const std::string emptyIcon;

    if ( !_progressive_weapon_overheat_active || _progressive_weapon_id < 0 ||
         !_world || !ypabact_IsValidWeaponId(this, _progressive_weapon_id) )
    {
        return emptyIcon;
    }

    return _world->GetWeaponsProtos().at(_progressive_weapon_id).ramp_up_overheat_icon;
}
