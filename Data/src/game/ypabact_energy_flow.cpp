// Regen/Drain: how many HP per second every continuous source gives or takes.
// The power formulas mirror the EnergyInteract functions; the shared math is game/energy_flow.h.
#include "game/ypabact_internal.h"
#include "system/inivals.h"

bool NC_STACK_ypabact::EnergyFlowDynamicEnabled()
{
    return System::IniConf::GameEnergyFlowDynamic.Get<bool>();
}

// Power stations and mobile generators, for every unit that is not a Host Station or a gun.
EnergyFlow::Rates NC_STACK_ypabact::GetPowerFlow()
{
    EnergyFlow::Rates rates;
    if ( !_world || !_pSector || _status == BACT_STATUS_DEAD || _energy_max <= 0 )
        return rates;

    yw_arg176 arg176;
    arg176.owner = _pSector->owner;
    _world->ypaworld_func176(&arg176);

    const float scale = ReadPowerStationEnergyMultiplier() * _energy_max / 7000.0f;
    const float regenMult = _active_debuff.active ? ypabact_DebuffMalusToMult(_active_debuff.regen_malus) : 1.0f;

    const float sectorRate = scale * _pSector->energy_power * arg176.field_4;
    if ( _owner == _pSector->owner )
        rates.Add(sectorRate * regenMult);
    else if ( !IsInvulnerableToDamage() )
        rates.Add(-sectorRate);

    const TMobilePowerInfluence mobile = _world->FindMobilePowerInfluenceForUnit(this);
    float mobileRate = scale * (mobile.AlliedEnergyPower - mobile.EnemyEnergyPower);
    if ( mobileRate > 0.0f )
        mobileRate *= regenMult;
    if ( mobileRate >= 0.0f || !IsInvulnerableToDamage() )
        rates.Add(mobileRate);

    return rates;
}

// Guns never regenerate: only an enemy mobile generator drains them.
EnergyFlow::Rates NC_STACK_ypagun::GetPowerFlow()
{
    EnergyFlow::Rates rates;
    if ( !_world || _status == BACT_STATUS_DEAD || _energy_max <= 0 || IsInvulnerableToDamage() )
        return rates;

    const TMobilePowerInfluence mobile = _world->FindMobilePowerInfluenceForUnit(this);
    rates.Add(-ReadPowerStationEnergyMultiplier() * _energy_max * mobile.EnemyEnergyPower / 40000.0f);
    return rates;
}

// Host Station: only its own sector. A gain counts every selected bar that still has room,
// a loss counts what leaves the main energy.
EnergyFlow::Rates NC_STACK_yparobo::GetPowerFlow()
{
    EnergyFlow::Rates rates;
    if ( !_world || !_pSector || _status == BACT_STATUS_DEAD || _energy_max <= 0 )
        return rates;

    yw_arg176 arg176;
    arg176.owner = _pSector->owner;
    _world->ypaworld_func176(&arg176);

    const float power = ReadPowerStationEnergyMultiplier() * _reload_const * _pSector->energy_power * arg176.field_4;
    const float regenMult = _active_debuff.active
        ? std::max(0.0f, 1.0f - std::min(_active_debuff.regen_malus, 1.0f)) : 1.0f;

    if ( !IsPlayerRobo() )
    {
        const float perSecond = power / 7000.0f;
        if ( _owner == _pSector->owner )
            rates.Add(perSecond * regenMult * 0.7f);
        else if ( !_world->IsDebugGlobalInvulnerabilityEnabled() )
            rates.Add(-perSecond);
        return rates;
    }

    if ( !_pSector->owner )
        return rates;

    float perSecond = power / 6000.0f;
    const bool drain = _pSector->owner != _owner;
    if ( !drain )
        perSecond *= regenMult;

    uint8_t fillMode = _roboFillMode;
    if ( _playerRoboAIBehaviorMoveActive && this == _world->getYW_userHostStation() )
        fillMode &= ~8;

    const int bars = ((fillMode & 1) || (drain && perSecond > 0.0f) ? 1 : 0) +
                     ((fillMode & 4) ? 1 : 0) + ((fillMode & 8) ? 1 : 0);
    if ( bars <= 0 )
        return rates;

    const float share = perSecond / bars;
    if ( drain )
    {
        rates.Add(-share);
        return rates;
    }

    if ( fillMode & 1 )
        rates.Add(share);
    if ( (fillMode & 4) && _roboEnergyLife < _energy_max )
        rates.Add(share);
    if ( (fillMode & 8) && _roboEnergyMove < _energy_max )
        rates.Add(share);

    return rates;
}

bool NC_STACK_ypabact::IsEnergyFlowFull(float lossPerSecond) const
{
    return EnergyFlow::IsFull(_energy, _energy_max, lossPerSecond);
}

bool NC_STACK_yparobo::IsEnergyFlowFull(float lossPerSecond) const
{
    if ( !NC_STACK_ypabact::IsEnergyFlowFull(lossPerSecond) )
        return false;

    // Full main energy still counts as Regen while the own sector refills a battery.
    const bool refilling = IsPlayerRobo() && _pSector && _pSector->owner == _owner && _pSector->energy_power > 0 &&
                           (((_roboFillMode & 4) && _roboEnergyLife < _energy_max) ||
                            ((_roboFillMode & 8) && _roboEnergyMove < _energy_max));
    return !refilling;
}

// False when damage over time stops before the unit's own HP.
bool NC_STACK_ypabact::EnergyFlowDamageReaches()
{
    if ( IsInvulnerableToDamage() )
        return false;

    if ( _world && (_oflags & BACT_OFLAG_VIEWER) && _world->getYW_invulnerable() )
        return false;

    // A protective Unit Gun takes the damage (see ModifyEnergy).
    if ( !_isDummy && !(_world && _world->_isNetGame) )
    {
        const NC_STACK_ypabact *guard = SelectProtectiveUnitGun(nullptr);
        if ( guard && guard != this )
            return false;
    }

    return true;
}

void NC_STACK_ypabact::MarkEnergyGain(float hpPerSecond)
{
    if ( _world )
        _energyGainMark.Set(hpPerSecond, _world->_timeStamp);
}

void NC_STACK_ypabact::MarkEnergyLoss(float hpPerSecond)
{
    if ( _world )
        _energyLossMark.Set(hpPerSecond, _world->_timeStamp);
}

EnergyFlow::Rates NC_STACK_ypabact::GetEnergyFlow()
{
    if ( !_world || _status == BACT_STATUS_DEAD || _energy_max <= 0 || _bact_type == BACT_TYPES_MISSLE )
        return EnergyFlow::Rates();

    EnergyFlow::Rates rates = GetPowerFlow();

    // Debuffs: same amounts as UpdateActiveDebuff.
    if ( !_debuff_list.empty() && EnergyFlowDamageReaches() )
    {
        for (const TActiveDebuffState &entry : _debuff_list)
        {
            if ( _clock >= entry.expire_time )
                continue;

            if ( entry.energy_per_second.defined && entry.energy_per_second.value > 0.0f )
            {
                const float raw = entry.energy_per_second.percent
                    ? _energy_max * entry.energy_per_second.value / 100.0f
                    : entry.energy_per_second.value;
                rates.Add(-CalcShieldedActionEnergyCost(raw));
            }
            else if ( entry.energy.defined && entry.energy.value > 0.0f && entry.tick_time > 0 )
            {
                const double raw = entry.energy.percent
                    ? (double)_energy_max * ((double)entry.energy.value / 100.0)
                    : (double)entry.energy.value;
                const int tick = CalcShieldedCustomDamage(
                    (int)std::ceil(std::min(raw, (double)std::numeric_limits<int>::max())));
                rates.Add(-(float)tick * 1000.0f / entry.tick_time);
            }
        }
    }

    rates.Add(-_world->GetPlayerSprintHpPerSecond(this));
    rates.Add(-_world->GetKamikazeFireHpPerSecond(this));

    const float gainMark = _energyGainMark.Get(_world->_timeStamp);
    rates.Add(gainMark);
    rates.Add(-_energyLossMark.Get(_world->_timeStamp));

    // A mark stands for HP that did arrive: it shows even if it filled the unit up.
    rates.full = gainMark <= 0.0f && IsEnergyFlowFull(rates.loss);
    return rates;
}
