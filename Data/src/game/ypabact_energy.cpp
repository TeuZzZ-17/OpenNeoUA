// Progressive fire rate, energy changes and stun phases.
#include "game/ypabact_internal.h"
#include <algorithm>
#include "game/ypabact_damage_parts.h"

float ypabact_GetPlasmaDeathDurationMultiplier()
{
    static const float multiplier = []()
    {
        float parsed = ypabact_ReadNonNegativeFloatIni(
            System::IniConf::GamePlasmaDeathDurationMult, 1.0f);
        if ( !isfinite(parsed) || parsed <= 0.0f )
            return 1.0f;

        return parsed;
    }();

    return multiplier;
}

float ypabact_GetPlasmaDeathMagnetRadius()
{
    static const float radius = []()
    {
        const float parsed = ypabact_ReadNonNegativeFloatIni(
            System::IniConf::GamePlasmaDeathMagnetRadius, 0.0f);
        if ( !isfinite(parsed) || parsed <= 0.0f )
            return 0.0f;

        return parsed;
    }();

    return radius;
}

float ypabact_GetPlasmaDeathMagnetSpeed()
{
    static const float speed = []()
    {
        const float parsed = ypabact_ReadNonNegativeFloatIni(
            System::IniConf::GamePlasmaDeathMagnetSpeed, 0.0f);
        if ( !isfinite(parsed) || parsed <= 0.0f )
            return 0.0f;

        return parsed;
    }();

    return speed;
}

void NC_STACK_ypabact::UpdateProgressiveWeaponFireRate(update_msg *arg)
{
    if ( !arg || arg->frameTime <= 0 || _progressive_weapon_id < 0 || !_world ||
         !ypabact_IsValidWeaponId(this, _progressive_weapon_id) )
    {
        if ( _progressive_weapon_id >= 0 && (!_world || !ypabact_IsValidWeaponId(this, _progressive_weapon_id)) )
            ResetProgressiveWeaponFireRate();
        else
            _progressive_weapon_requested = false;
        return;
    }

    const World::TWeapProto &proto = _world->GetWeaponsProtos().at(_progressive_weapon_id);
    if ( !ypabact_HasProgressiveWeaponFireRate(this, proto) )
    {
        ResetProgressiveWeaponFireRate();
        return;
    }

    if ( !_progressive_weapon_requested )
    {
        // Releasing FIRE immediately restores the authored shot_time/shot_time_user.
        ResetProgressiveWeaponFireRate();
        return;
    }

    _progressive_weapon_overheat_active = false;

    const float previousLevel = std::max(0.0f, std::min(_progressive_weapon_level, 1.0f));
    _progressive_weapon_level = std::min(1.0f,
        previousLevel + (float)arg->frameTime / (float)proto.ramp_up_time);

    // Count only the part of this frame actually spent at the authored maximum
    // cadence. This keeps the overheat delay independent of frame rate.
    double timeAtMaxMs = 0.0;
    if ( previousLevel >= 1.0f )
    {
        timeAtMaxMs = (double)arg->frameTime;
    }
    else if ( _progressive_weapon_level >= 1.0f )
    {
        const double timeToMaxMs =
            (1.0 - (double)previousLevel) * (double)proto.ramp_up_time;
        timeAtMaxMs = std::max(0.0, (double)arg->frameTime - timeToMaxMs);
    }

    const World::TAbsoluteOrPercent &overheatDrain = proto.ramp_up_overheat_hp_drain;
    const bool overheatConfigured =
        proto.ramp_up_overheat_time > 0 &&
        overheatDrain.defined && std::isfinite(overheatDrain.value) &&
        overheatDrain.value > 0.0f;

    if ( overheatConfigured && timeAtMaxMs > 0.0 )
    {
        const double delayMs = (double)proto.ramp_up_overheat_time;
        double damageTimeMs = 0.0;

        if ( _progressive_weapon_overheat_elapsed_ms >= delayMs )
        {
            damageTimeMs = timeAtMaxMs;
        }
        else
        {
            const double remainingDelayMs =
                delayMs - _progressive_weapon_overheat_elapsed_ms;
            if ( timeAtMaxMs > remainingDelayMs )
                damageTimeMs = timeAtMaxMs - remainingDelayMs;

            _progressive_weapon_overheat_elapsed_ms = std::min(
                delayMs, _progressive_weapon_overheat_elapsed_ms + timeAtMaxMs);
        }

        // Show the icon only while this frame is actually inside the
        // self-damage phase, not while the overheat delay is still counting.
        _progressive_weapon_overheat_active = damageTimeMs > 0.0;

        if ( damageTimeMs > 0.0 && _energy > 0 && _energy_max > 0 )
        {
            double drainPerSecond = overheatDrain.percent
                ? (double)_energy_max * (double)overheatDrain.value / 100.0
                : (double)overheatDrain.value;

            if ( std::isfinite(drainPerSecond) && drainPerSecond > 0.0 )
            {
                _progressive_weapon_overheat_hp_drain_remainder +=
                    drainPerSecond * damageTimeMs / 1000.0;

                const int energyDrain = (int)std::min(
                    _progressive_weapon_overheat_hp_drain_remainder,
                    (double)std::numeric_limits<int>::max());
                if ( energyDrain > 0 )
                {
                    _progressive_weapon_overheat_hp_drain_remainder -= energyDrain;
                    _energy = energyDrain >= _energy ? 0 : _energy - energyDrain;
                }
            }
        }
    }

    _progressive_weapon_requested = false;
}

int NC_STACK_ypabact::GetEffectiveShotTime(int baseShotTime, bool minigun) const
{
    if ( baseShotTime <= 0 )
        return baseShotTime;

    float multiplier = 1.0f;

    // The Elite bonus increases fire rate, therefore its linear stat multiplier
    // divides the selected cooldown. This one helper is used after choosing the
    // exact shot_time/user or shared mgun_shot_time field and never mutates a proto.
    const float eliteStatMultiplier = GetEliteStatMultiplier();
    if ( eliteStatMultiplier > 0.0f )
        multiplier /= eliteStatMultiplier;

    // Workshop Attack Speed of a player unit (1.0 = vanilla).
    if ( _upgradeAttackSpeed > 0.0f )
        multiplier /= _upgradeAttackSpeed;

    // Damaged fire-rate maluses reuse the same damaged-state gate as the
    // existing force/maxrot/sound penalties. Authoring follows the established
    // negative-percent malus convention: e.g. -50% halves fire rate, therefore
    // doubles the selected cooldown. MGUN and normal Weapon timing remain
    // independently configurable and never mutate prototype shot_time values.
    if ( _damaged_fx_active )
    {
        const float malus = minigun
            ? _damaged_mgun_shot_time_malus
            : _damaged_shot_time_malus;
        const float fireRateMultiplier = ypabact_DebuffMalusToMult(malus);

        if ( fireRateMultiplier <= 0.0f )
            return std::numeric_limits<int>::max();

        multiplier /= fireRateMultiplier;
    }

    // Debuff cadence penalties deliberately reuse this same multiplier path.
    // Damaged + Debuff therefore compose deterministically instead of one
    // overwriting the other, while MGUN and normal Weapon timing stay separate.
    if ( _active_debuff.active )
    {
        const float malus = minigun
            ? _active_debuff.mgun_shot_time_malus
            : _active_debuff.shot_time_malus;
        const float fireRateMultiplier = ypabact_DebuffMalusToMult(malus);

        if ( fireRateMultiplier <= 0.0f )
            return std::numeric_limits<int>::max();

        multiplier /= fireRateMultiplier;
    }

    const double scaled = (double)baseShotTime * (double)multiplier;
    if ( !std::isfinite(scaled) ||
         scaled >= (double)std::numeric_limits<int>::max() )
    {
        return std::numeric_limits<int>::max();
    }

    return std::max(1, (int)floor(scaled + 0.5));
}

int NC_STACK_ypabact::GetEffectiveOutgoingEnergy(int baseDamage) const
{
    if ( baseDamage == 0 )
        return 0;

    float multiplier = GetEliteStatMultiplier() * _upgradeAttack; // Workshop Attack Power (1.0 = vanilla)

    // A Debuff with damage_malus lowers everything this unit deals, through the same single
    // choke point as the Elite bonus (units, missiles, lasers, MGUN, blast, buildings).
    if ( _active_debuff.active )
        multiplier *= ypabact_DebuffMalusToMult(_active_debuff.damage_malus);

    if ( multiplier == 1.0f )
        return baseDamage;

    int scaled = (int)((float)baseDamage * multiplier);
    // Never let truncation turn a real hit into zero damage. This helper accepts
    // both the negative ModifyEnergy convention and positive damage magnitudes.
    if ( scaled == 0 )
        scaled = baseDamage < 0 ? -1 : 1;
    return scaled;
}

int NC_STACK_ypabact::UpgradedInterval(int ms) const
{
    if ( ms <= 0 || _upgradeAttackSpeed == 1.0f || _upgradeAttackSpeed <= 0.0f )
        return ms;
    return std::max(1, (int)floor(ms / _upgradeAttackSpeed + 0.5));
}

float NC_STACK_ypabact::GetEffectiveShieldWithAdditionalMalus(float additionalMalus) const
{
    float shield = (float)_shield;
    float mult = 1.0f;

    if ( _active_debuff.active )
        mult *= ypabact_DebuffMalusToMult(_active_debuff.shield_malus);

    mult *= ypabact_DebuffMalusToMult(additionalMalus);

    if ( mult < 0.0f )
        mult = 0.0f;

    const float eliteBonusPercent = GetEliteStatBonusPercent();
    const float baseEffectiveShield = shield * mult;
    float effectiveShield = baseEffectiveShield * GetEliteStatMultiplier();

    // Shield 100 is complete immunity in the existing damage formula. An Elite
    // bonus may improve defense but must not turn a previously vulnerable unit
    // invulnerable. Units already at 100+ before the medal remain unchanged.
    if ( eliteBonusPercent > 0.0f && baseEffectiveShield < 100.0f &&
         effectiveShield >= 100.0f )
        effectiveShield = 99.0f;

    return effectiveShield;
}

float NC_STACK_ypabact::GetEffectiveShield() const
{
    return GetEffectiveShieldWithAdditionalMalus(0.0f);
}

float NC_STACK_ypabact::CalcShieldedActionEnergyCost(float rawCost) const
{
    if ( !isfinite(rawCost) || rawCost <= 0.0f )
        return 0.0f;

    float shield = GetEffectiveShield();
    if ( !isfinite(shield) || shield <= 0.0f )
        shield = 0.0f;
    else if ( shield >= 100.0f )
        return 0.0f;

    return rawCost * (100.0f - shield) / 100.0f;
}

int32_t NC_STACK_ypabact::GetEnergyDrainIntervalMs(Common::Ini::Key &key)
{
    const std::string value = key.Get<std::string>();
    if ( value.empty() || value.find(',') != std::string::npos )
        return 0;

    try
    {
        size_t pos = 0;
        const long long parsed = std::stoll(value, &pos, 0);
        if ( value.find_first_not_of(" \t\r\n", pos) != std::string::npos || parsed < 0 )
            return 0;

        return (int32_t)std::min<long long>(parsed, 600000);
    }
    catch (...)
    {
        return 0;
    }
}

int NC_STACK_ypabact::CalcShieldedCustomDamage(int rawDamage) const
{
    if ( rawDamage <= 0 )
        return 0;

    float shield = GetEffectiveShield();
    if ( shield < 0.0f )
        shield = 0.0f;

    if ( shield >= 100.0f )
        return 0;

    int damage = (int)ceil((float)rawDamage * (100.0f - shield) / 100.0f);
    return damage > 0 ? damage : 0;
}

bool NC_STACK_ypabact::ConsumeBuffDeflectCharge()
{
    // Deflects are spent in the order the Buffs were applied.
    for ( TActiveBuffState &entry : _buff_list )
    {
        if ( entry.config.deflect_charges > 0 )
        {
            --entry.config.deflect_charges;
            RebuildActiveBuffAggregate();
            return true;
        }
    }

    return false;
}

void NC_STACK_ypabact::ClearBuffDeflectCharges(bool all)
{
    bool changed = false;

    for ( TActiveBuffState &entry : _buff_list )
    {
        if ( entry.config.deflect_charges > 0 )
        {
            entry.config.deflect_charges = 0;
            changed = true;

            if ( !all )
                break;
        }
    }

    if ( changed )
        RebuildActiveBuffAggregate();
}

void NC_STACK_ypabact::SpawnBuffDeflectVisual(const vec3d &pos, const mat3x3 &rot)
{
    if ( !_world || !_buff.valid )
        return;

    // Deflect event visual uses the shared transient loader: 3DS -> BASE -> VP.
    _world->SpawnTransientVisual(_buff.deflect_vp, _buff.deflect_3ds, _buff.deflect_base,
                                 pos, rot, 1000);
}

bool NC_STACK_ypabact::IsInvulnerableToDamage() const
{
    if ( _invulnerable )
        return true;

    // Projectiles must retain their normal lifetime and impact/destruction
    // path. The F9 debug feature protects gameplay units, not missiles.
    if ( _bact_type == BACT_TYPES_MISSLE )
        return false;

    return _world && _world->IsDebugGlobalInvulnerabilityEnabled();
}

void NC_STACK_ypabact::ModifyEnergy(bact_arg84 *arg)
{
    // OpenNeoUA attacker modifiers share this single final-damage choke point.
    // Clone malus and the per-instance kill-mark bonus are folded into one value,
    // applied exactly once to direct weapons, missiles, lasers, MGUN and blast.
    // Healing, environmental bypasses and shared weapon prototypes stay untouched.
    if ( arg->energy < 0 && !arg->bypassAttackerDamageModifiers && arg->unit )
        arg->energy = arg->unit->GetEffectiveOutgoingEnergy(arg->energy);

    // Invulnerable units (debug dummies) ignore every hit.
    if ( IsInvulnerableToDamage() && arg->energy < 0 )
        return;

    if (_world && (_oflags & BACT_OFLAG_VIEWER))
    {
        if (_world->getYW_invulnerable() && arg->energy > -1000000)
            return;
    }

    bool isNetGame = false;
    if (_world && _world->_isNetGame)
        isNetGame = true;

    // ---- OpenNeoUA: protective Unit Gun/module damage absorption (single-player only) ----
    // Route incoming damage to an active protective attachment before it
    // reaches the parent. If the module survives, the parent takes nothing; if
    // the hit destroys the module, only the leftover passes through. Net games
    // keep vanilla routing to avoid desync.
    if ( arg->energy < 0 && !_isDummy && !isNetGame )
    {
        NC_STACK_ypabact *prot = SelectProtectiveUnitGun(arg->unit);
        if ( prot && prot != this )
        {
            int incoming = -arg->energy;   // positive damage amount
            int moduleHP = prot->_energy; // remaining module health

            if ( incoming <= moduleHP )
            {
                // Module absorbs the whole hit; parent untouched.
                bact_arg84 dmgArg;
                dmgArg.energy = arg->energy;
                dmgArg.unit   = arg->unit;
                dmgArg.killerOwner = arg->killerOwner;
                dmgArg.bypassAttackerDamageModifiers = arg->bypassAttackerDamageModifiers;
                prot->ModifyEnergy(&dmgArg);
                return;
            }

            // Module is destroyed; only the leftover damage passes to the parent.
            bact_arg84 dmgArg;
            dmgArg.energy = -moduleHP;
            dmgArg.unit   = arg->unit;
            dmgArg.killerOwner = arg->killerOwner;
            dmgArg.bypassAttackerDamageModifiers = arg->bypassAttackerDamageModifiers;
            prot->ModifyEnergy(&dmgArg);

            arg->energy += moduleHP;       // reduce parent damage by absorbed part
            if ( arg->energy >= 0 )
                return;
        }
    }

    bool friendlyFire = false;
    if (!arg->unit || _owner == arg->unit->_owner)
        friendlyFire = true;

    if ( isNetGame && friendlyFire == false )
    {
        uamessage_vhclEnergy vhclEnrgy;
        vhclEnrgy.msgID = UAMSG_VHCLENERGY;
        vhclEnrgy.owner = _owner;
        vhclEnrgy.id = _gid;
        vhclEnrgy.energy = arg->energy;

        if ( arg->unit )
        {
            vhclEnrgy.killer = arg->unit->_gid;
            vhclEnrgy.killerOwner = arg->unit->_owner;
        }
        else
        {
            vhclEnrgy.killer = 0;
            vhclEnrgy.killerOwner = 0;
        }

        _world->NetBroadcastMessage(&vhclEnrgy, sizeof(vhclEnrgy), true);
    }
    else
    {
        // Keep the last real enemy faction that damaged this unit. A later
        // lethal hit from an ally (for example a friendly collision) must not
        // transfer a Host Station's sectors back to its defeated faction.
        const int16_t damageOwner = arg->killerOwner
                                  ? arg->killerOwner
                                  : (arg->unit ? arg->unit->_owner : (uint8_t)World::OWNER_0);
        if ( arg->energy < 0 && damageOwner > World::OWNER_0 && damageOwner != _owner )
            _killer_owner = damageOwner;

        if ( arg->energy < 0 && _world )
        {
            _world->NoteUserDamageHover(arg->unit, this);
        }

        const bool hostileHit = arg->energy < 0 && damageOwner > World::OWNER_0 && damageOwner != _owner &&
                                _status != BACT_STATUS_DEAD && _energy > 0;
        if ( hostileHit && _world && _energy_max > 0 )
            _world->NoteSupportHeat(this, (float)std::min(-arg->energy, _energy) / (float)_energy_max);

        _energy += arg->energy;

        if ( _energy <= 0 )
        {
            if ( hostileHit && _world )
                _world->NoteSupportHeat(this, 3.0f);

            // Hostile damage has already refreshed _killer_owner above. Keep
            // that attribution when the final hit is friendly or ownerless.
            if ( _killer_owner == _owner )
                _killer_owner = World::OWNER_0;

            _killer = arg->unit;
            _status_flg &= ~BACT_STFLAG_LAND;

            setState_msg v16;
            v16.newStatus = BACT_STATUS_DEAD;
            v16.unsetFlags = 0;
            v16.setFlags = 0;

            SetState(&v16);

            Die();
        }
    }
}

int NC_STACK_ypabact::GetPlasmaDurationMs() const
{
    int vanillaDuration = (int)((float)_energy_max * 0.7f);
    if ( vanillaDuration < 10000 )
        vanillaDuration = 10000;
    if ( vanillaDuration > 25000 )
        vanillaDuration = 25000;

    if ( !_world || _world->_isNetGame )
        return vanillaDuration;

    const double scaledDuration =
        (double)vanillaDuration * (double)ypabact_GetPlasmaDeathDurationMultiplier();
    if ( !std::isfinite(scaledDuration) || scaledDuration <= 0.0 )
        return vanillaDuration;
    if ( scaledDuration >= (double)std::numeric_limits<int>::max() )
        return std::numeric_limits<int>::max();

    return std::max(1, (int)scaledDuration);
}

NC_STACK_ypabact *NC_STACK_ypabact::FindDeathPlasmaCollector(float radius) const
{
    const vec3d plasmaPos = _vp_extra[0].pos;

    // The closest eligible collector wins. The player-controlled unit has no
    // priority over a friendly AI unit that is closer to the residue.
    NC_STACK_ypabact *collector = nullptr;
    float nearestSquare = radius * radius;

    NC_STACK_ypabact *playerUnit = _world->getYW_userVehicle();
    if ( playerUnit && playerUnit != this && playerUnit->getBACT_inputting() &&
         playerUnit->CanCollectPlasmaFrom(this) )
    {
        const float distanceSquare =
            (playerUnit->_position - plasmaPos).square();
        if ( isfinite(distanceSquare) && distanceSquare <= nearestSquare )
        {
            nearestSquare = distanceSquare;
            collector = playerUnit;
        }
    }

    // Plasma and units live in 1200-unit sector cells. Scan only the cells
    // touched by the magnet radius instead of every unit on the map.
    // The map bound also keeps an oversized configured radius from turning
    // the cell search into an unbounded loop.
    const Common::Point center = World::PositionToSectorID(plasmaPos);
    const Common::Point mapSize = _world->Sectors().Size();
    const int maxReach = std::max(mapSize.x, mapSize.y);
    const float reachCells = std::ceil(
        std::min(radius / World::CVSectorLength, (float)maxReach));
    const int reach = std::max(1, (int)reachCells);

    for ( int dy = -reach; dy <= reach; ++dy )
    {
        for ( int dx = -reach; dx <= reach; ++dx )
        {
            const Common::Point cell(center.x + dx, center.y + dy);
            if ( !_world->IsSector(cell) )
                continue;

            for ( NC_STACK_ypabact *unit : _world->SectorAt(cell).unitsList )
            {
                if ( !unit || unit == this || !unit->CanCollectPlasmaFrom(this) )
                    continue;

                const float distanceSquare = (unit->_position - plasmaPos).square();
                if ( !isfinite(distanceSquare) || distanceSquare > nearestSquare ||
                     (collector && distanceSquare == nearestSquare && unit->_gid >= collector->_gid) )
                    continue;

                nearestSquare = distanceSquare;
                collector = unit;
            }
        }
    }

    return collector;
}

void NC_STACK_ypabact::UpdateDeathPlasmaMagnet(int frameTime)
{
    if ( !_world || _world->_isNetGame || frameTime <= 0 ||
         !(_vp_extra[0].flags & EVPROTO_FLAG_ACTIVE) || _scale_time <= 0 )
        return;

    const float radius = ypabact_GetPlasmaDeathMagnetRadius();
    const float speed = ypabact_GetPlasmaDeathMagnetSpeed();
    if ( radius <= 0.0f || speed <= 0.0f )
        return;

    const vec3d plasmaPos = _vp_extra[0].pos;
    NC_STACK_ypabact *collector = FindDeathPlasmaCollector(radius);

    if ( !collector )
        return;

    const vec3d offset = collector->_position - plasmaPos;
    const float distance = offset.length();
    if ( !isfinite(distance) || distance > radius )
        return;

    // Magnet pickup is gameplay logic, not physical collision. A precise
    // collision shape can leave the vehicle origin inside empty hull space, so
    // plasma that reaches the collector centre must be collected directly
    // instead of waiting for a shape contact that may never exist.
    if ( distance <= 0.001f )
    {
        collector->CollectPlasmaFrom(this);
        return;
    }

    const float step = speed * (float)frameTime * 0.001f;
    if ( !isfinite(step) || step <= 0.0f )
        return;

    const float travel = std::min(step, distance);
    const vec3d target = plasmaPos + offset * (travel / distance);

    bact_arg80 move;
    move.pos = target;
    move.field_C = 2;
    if ( NC_STACK_ypabact::SetPosition(&move) )
    {
        _vp_extra[0].pos = _position;

        // Complete the magnet interaction in the same frame that the plasma
        // reaches the collector. This keeps pickup independent from legacy,
        // compound and collision_shape geometry alike.
        if ( travel >= distance )
            collector->CollectPlasmaFrom(this);
    }
}

World::TAbsoluteOrPercent ypabact_GetPlasmaCurrencyGain()
{
    static const World::TAbsoluteOrPercent gain = []()
    {
        World::TAbsoluteOrPercent result;
        result.defined = true;
        result.percent = true;
        result.value = 100.0f;

        World::TAuthoredScalar parsed;
        if ( !World::ParseAuthoredScalar(System::IniConf::GamePlasmaCurrencyGain.Get<std::string>(), parsed) ||
             !std::isfinite(parsed.value) || parsed.value < 0.0f )
        {
            return result;
        }

        result.percent = parsed.percent;
        result.value = parsed.percent ? std::min(parsed.value, 100.0f) : parsed.value;
        return result;
    }();

    return gain;
}

uint64_t ypabact_CalculatePlasmaCurrencyValue(const NC_STACK_ypabact *source)
{
    if ( !source )
        return 0;

    const int energyMax = source->_energy_max;
    const int remainingTime = source->_scale_time;
    const int duration = source->GetPlasmaDurationMs();
    if ( energyMax <= 0 || remainingTime <= 0 || duration <= 0 )
        return 0;

    const double remainingFraction = (double)remainingTime / (double)duration;
    const double rawValue = (double)energyMax * remainingFraction;
    if ( !std::isfinite(remainingFraction) || !std::isfinite(rawValue) || rawValue <= 0.0 )
        return 0;

    const double clampedValue = std::min(rawValue, (double)energyMax);
    if ( clampedValue <= 0.0 )
        return 0;

    const World::TAbsoluteOrPercent gain = ypabact_GetPlasmaCurrencyGain();
    if ( gain.value <= 0.0f )
        return 0;

    const double creditedValue = gain.percent
        ? clampedValue * (double)gain.value / 100.0
        : (double)gain.value;
    if ( !std::isfinite(creditedValue) || creditedValue <= 0.0 )
        return 0;

    // Any still-valid residue with a positive gain percentage is worth at
    // least one currency point.  This prevents low percentages from rounding
    // a legitimate late pickup down to zero.
    return std::max<uint64_t>(1, (uint64_t)std::floor(creditedValue));
}

bool NC_STACK_ypabact::CanRecoverPlasmaEnergyFrom(const NC_STACK_ypabact *source) const
{
    if ( !source || source == this || !_world ||
         _status == BACT_STATUS_DEAD ||
         (_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_CLEAN)) ||
         _energy >= _energy_max ||
         source->_status != BACT_STATUS_DEAD ||
         !(source->_vp_extra[0].flags & EVPROTO_FLAG_ACTIVE) ||
         source->_scale_time <= 0 )
        return false;

    if ( _oflags & BACT_OFLAG_USERINPT )
        return true;

    // Friendly AI plasma energy healing is opt-in and independent of Plasma currency.
    if ( !System::IniConf::GameAiPlasmaRecovery.Get<bool>() )
        return false;

    if ( _world->_isNetGame || source->_bact_type == BACT_TYPES_ROBO )
        return false;

    NC_STACK_ypabact *userHost = _world->getYW_userHostStation();
    return userHost && _owner > World::OWNER_0 && _owner == userHost->_owner;
}

bool NC_STACK_ypabact::CanCreditPlasmaCurrencyFrom(const NC_STACK_ypabact *source) const
{
    if ( !source || source == this || !_world || !_world->IsPlasmaCurrencyEnabled() ||
         _bact_type == BACT_TYPES_MISSLE ||
         _status == BACT_STATUS_DEAD ||
         (_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_CLEAN)) ||
         source->_status != BACT_STATUS_DEAD ||
         !(source->_vp_extra[0].flags & EVPROTO_FLAG_ACTIVE) ||
         source->_scale_time <= 0 ||
         ypabact_GetPlasmaCurrencyGain().value <= 0.0f )
        return false;

    const int playerOwner = _world->GetPlayerOwner();
    if ( playerOwner <= World::OWNER_0 || _owner != playerOwner )
        return false;

    // Currency is a property of collecting a valid enemy Plasma residue, not
    // of who delivered the killing blow.  Friendly/player-faction casualties
    // never generate Currency, but third-party and environment deaths remain
    // collectible when the residue belongs to an enemy faction.
    return source->_owner > World::OWNER_0 && source->_owner != playerOwner;
}

bool NC_STACK_ypabact::CanCollectPlasmaFrom(const NC_STACK_ypabact *source) const
{
    // The player can recover energy and credits. Owned AI units can collect
    // enemy residue for credits even at full energy, without healing.
    return CanRecoverPlasmaEnergyFrom(source) || CanCreditPlasmaCurrencyFrom(source);
}

bool NC_STACK_ypabact::CollectPlasmaFrom(NC_STACK_ypabact *source)
{
    const bool recoverEnergy = CanRecoverPlasmaEnergyFrom(source);
    const bool creditCurrency = CanCreditPlasmaCurrencyFrom(source);
    if ( !recoverEnergy && !creditCurrency )
        return false;

    // Physical contact obeys the same nearest-collector rule as attraction.
    if (_world->IsPlasmaCurrencyEnabled() && ypabact_GetPlasmaDeathMagnetRadius() > 0.0f &&
        ypabact_GetPlasmaDeathMagnetSpeed() > 0.0f)
    {
        NC_STACK_ypabact *nearest = source->FindDeathPlasmaCollector(ypabact_GetPlasmaDeathMagnetRadius());
        if (nearest && nearest != this) return false;
    }

    const uint64_t plasmaCurrencyValue =
        creditCurrency ? ypabact_CalculatePlasmaCurrencyValue(source) : 0;
    const vec3d plasmaPosition = source->_vp_extra[0].pos;

    if ( recoverEnergy )
        CollisionWithBact__sub0(this, source);
    if ( plasmaCurrencyValue > 0 )
        _world->AddPlasmaCurrency(plasmaCurrencyValue, plasmaPosition);
    source->_scale_time = -1;

    if ( _soundcarrier.Sounds.size() > World::TVhclProto::SND_PICKUP )
        SFXEngine::SFXe.startSound(&_soundcarrier, World::TVhclProto::SND_PICKUP);

    if ( _world->_isNetGame )
    {
        uamessage_endPlasma epMsg;
        epMsg.msgID = UAMSG_ENDPLASMA;
        epMsg.owner = source->_owner;
        epMsg.id = source->_gid;
        _world->NetBroadcastMessage(&epMsg, sizeof(epMsg), true);

        if ( source->_owner != _owner )
        {
            source->_vp_extra[0].flags = 0;
            source->_vp_extra[0].SetVP((NC_STACK_base::Instance *)nullptr);
        }
    }

    return true;
}

size_t NC_STACK_ypabact::IsDestroyed()
{
    return (GetVP() == _vp_dead || GetVP() == _vp_genesis || GetVP() == _vp_megadeth) && _status == BACT_STATUS_DEAD;
}
