// Workshop static rating: combat and strategic estimate computed from the prototypes only.
#include "world/workshop_rating.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace World { namespace Database { namespace StaticRating {
namespace {
constexpr double Window = 20.0;
constexpr double StrikeWindow = 8.0; // a single-use payload is not a repeating one-second DPS source
constexpr double ReferenceHP = 40000.0;
constexpr int MaxDepth = 8; // unit graph (mounts and summons)
constexpr int MaxClusterGenerations = 64; // analytical guard, independent of unit recursion
constexpr double Weights[TargetCount] = {0.15, 0.20, 0.05, 0.10, 0.05, 0.05, 0.05, 0.05, 0.20, 0.10};

double Pos(double x) { return std::isfinite(x) ? std::max(0.0, std::min(x, 1e15)) : 0.0; }
double Clip(double x, double max) { return std::min(max, Pos(x)); }
double UnitFraction(double x) { return Clip(x, 1.0); }
void Add(Damage &a, const Damage &b, double factor = 1)
{
    for (size_t i = 0; i < a.size(); ++i) a[i] = Pos(a[i] + b[i] * factor);
}
double Threat(const Damage &d)
{
    double mean = 0, peak = 0;
    for (size_t i = 0; i < d.size(); ++i) { mean += Pos(d[i]) * Weights[i]; peak = std::max(peak, Pos(d[i])); }
    return 0.8 * mean + 0.2 * peak; // account for physical reach and status eligibility, not class energy modifiers
}
// Use a straightforward piecewise logarithmic scale with a square-root lower segment.
double RateAxis(double x, double reference)
{
    const double ratio = Pos(x) / reference;
    if (ratio <= 1.0) return 5.0 * std::sqrt(ratio);
    return std::min(10.0, 5.0 + 2.5 * std::log2(ratio));
}

template <class T> bool Valid(const std::vector<T> &all, int id)
{
    return id > 0 && static_cast<size_t>(id) < all.size() && all[id].valid;
}
struct Effect { Damage load{}; double severity = 0, dot = 0, shieldMalus = 0; int stacks = 1;
    std::vector<int> deathSpawn; double deathCount = 0; };
struct Attack
{
    Damage damage{};
    Damage displacement{}; // nominal displacement per second on reference targets
    std::map<int, Effect> effects;
    double cost = 0;
    bool upgradeable = false;
};
void Merge(Attack &out, const Attack &in, double factor = 1)
{
    if (factor <= 0) return;
    Add(out.damage, in.damage, factor);
    Add(out.displacement, in.displacement, factor);
    out.cost = Pos(out.cost + in.cost * factor);
    out.upgradeable = out.upgradeable || (factor > 0 && in.upgradeable);
    for (const auto &entry : in.effects)
    {
        auto &e = out.effects[entry.first];
        Add(e.load, entry.second.load, factor);
        e.severity = std::max(e.severity, entry.second.severity);
        e.dot = std::max(e.dot, entry.second.dot);
        e.shieldMalus = std::max(e.shieldMalus, entry.second.shieldMalus);
        e.stacks = std::max(e.stacks, entry.second.stacks);
        if (entry.second.deathCount > e.deathCount)
        {
            e.deathCount = entry.second.deathCount;
            e.deathSpawn = entry.second.deathSpawn;
        }
    }
}
void Finish(Attack &attack, Raw &raw)
{
    raw.damage = attack.damage;
    Damage notControlled;
    notControlled.fill(1.0);
    Damage shieldRemaining;
    shieldRemaining.fill(1.0);
    for (const auto &entry : attack.effects)
    {
        const auto &e = entry.second;
        for (size_t i = 0; i < TargetCount; ++i)
        {
            // Refreshes and simultaneous hits cannot create unlimited uptime or stacks.
            const double uptime = std::min(1.0, e.load[i]);
            const double layers = std::min<double>(std::max(1, e.stacks), std::max(1.0, e.load[i]));
            const double severity = 1.0 - std::pow(1.0 - UnitFraction(e.severity), layers);
            notControlled[i] *= 1.0 - uptime * severity;
            shieldRemaining[i] *= 1.0 - uptime * UnitFraction(e.shieldMalus * layers);
            // DOT belongs to offense, not Control; percentages use a fixed reference target.
            raw.damage[i] = Pos(raw.damage[i] + uptime * e.dot * layers);
        }
    }
    Damage impairment;
    for (size_t i = 0; i < TargetCount; ++i)
    {
        // The reference target has 50% resistance, leaving a quarter of the
        // nominal displacement. Position disruption is control, not damage.
        const double pushControl = std::min(.35, attack.displacement[i] * .25 / 150.0);
        impairment[i] = 1.0 - notControlled[i] * (1.0 - pushControl);
        // Against a reference 50% shield, a 20% shield malus changes damage
        // taken from 50% to 60%. Periodic debuff damage is accounted for separately.
        raw.damage[i] = Pos(raw.damage[i] + attack.damage[i] * (1.0 - shieldRemaining[i]));
    }
    raw.control = UnitFraction(Threat(impairment));
    raw.attackUpgradeable = attack.upgradeable;
}

struct Evaluation { Raw raw; Attack attack; };

class Evaluator
{
public:
    explicit Evaluator(const Model &m, const std::map<int, Workshop::VehicleLevels> *levels = nullptr) : model(m), gunLevels(levels)
    {
        // Sample positive authored per-hit damage. Each weapon contributes once, not once per unit using it.
        for (const auto &w : model.weapons)
        {
            if (!w.valid || w.baseDamage <= 0) continue;
            ++attackSamples;
            if (!w.laser && !w.suicide && w.penetration <= 0) deflectableHits.push_back(w.baseDamage);
        }
        std::sort(deflectableHits.begin(), deflectableHits.end());
    }
    Raw Vehicle(int id, const Workshop::VehicleLevels &levels)
    {
        auto result = Evaluate(id, levels, 0);
        FinishWithOffspring(result.attack, result.raw);
        return result.raw;
    }
    Raw Building(int id, const Workshop::BuildingLevels &levels)
    {
        Raw raw;
        Attack attack;
        if (!Valid(model.buildings, id)) return raw;
        const auto &b = model.buildings[id];
        raw.power = Workshop::PowerValue(b.power, levels.Get(Workshop::Stat::Radar));
        raw.powerUpgradeable = b.power > 0 && b.power < 255;
        for (const auto &mount : b.mounts)
        {
            if (!Valid(model.units, mount.unit)) continue;
            const Evaluation child = Evaluate(mount.unit, levels.GunLevels(), 0);
            const Raw &gun = child.raw;
            Merge(attack, child.attack);
            raw.durability = Pos(raw.durability + gun.durability);
            raw.hasDefense = raw.hasDefense || gun.hasDefense;
            raw.radar = std::max(raw.radar, gun.radar);
            raw.power = std::max(raw.power, gun.power);
            raw.radarUpgradeable = raw.radarUpgradeable || gun.radarUpgradeable;
            raw.powerUpgradeable = raw.powerUpgradeable || gun.powerUpgradeable;
        }
        FinishWithOffspring(attack, raw);
        return raw;
    }
private:
    const Model &model;
    const std::map<int, Workshop::VehicleLevels> *gunLevels;
    size_t attackSamples = 0;
    std::vector<double> deflectableHits;
    std::vector<int> unitPath;
    int remainingNodes = 4096;

    void FinishWithOffspring(Attack &attack, Raw &raw)
    {
        Finish(attack, raw);
        // Infection can create a fresh allied unit on the death of a victim.
        // Credit a single subsequent generation only. Recursive epidemics
        // depend on the actual battle, not the strength of the original unit.
        // The newest death-spawn debuff wins at runtime: don't add multiple
        // profiles as if all could spawn from the same victim.
        double best = -1, bestControl = 0;
        Damage bestDamage{};
        for (const auto &entry : attack.effects)
        {
            const auto &e = entry.second;
            if (e.deathSpawn.empty() || e.deathCount <= 0) continue;
            Damage chance{};
            for (size_t t = 0; t < TargetCount; ++t)
                chance[t] = UnitFraction(e.load[t]) *
                    (.25 + .75 * UnitFraction(raw.damage[t] * Window / ReferenceHP));
            // Fixed reference: at most one affected victim per encounter and
            // 35% of an encounter for the newly spawned ally to participate.
            const double weight = Threat(chance) * .35 * Clip(e.deathCount, 8);
            size_t valid = 0;
            for (int child : e.deathSpawn) if (Valid(model.units, child)) ++valid;
            if (!valid || weight <= 0) continue;
            Damage contribution{};
            double control = 0;
            for (int child : e.deathSpawn)
            {
                if (!Valid(model.units, child)) continue;
                auto offspring = Evaluate(child, {}, 0);
                Finish(offspring.attack, offspring.raw); // deliberately no further infection descendants
                Add(contribution, offspring.raw.damage, weight / valid);
                control += offspring.raw.control * weight / valid;
            }
            const double value = Threat(contribution) / ReferenceHP + control;
            if (value > best) { best = value; bestDamage = contribution; bestControl = control; }
        }
        Add(raw.damage, bestDamage);
        raw.control = 1.0 - (1.0 - raw.control) * (1.0 - UnitFraction(bestControl));
    }

    double Cadence(const Weapon &w, double speed) const
    {
        if (w.interval <= 0) return 0;
        double interval = Pos(w.interval);
        if (w.rampInterval > 0 && w.rampTime > 0 && w.rampInterval < interval)
        {
            const double ramp = std::min(Window, w.rampTime);
            interval = (ramp * (interval + w.rampInterval) * .5 + (Window - ramp) * w.rampInterval) / Window;
        }
        if (w.burstShots > 0 && w.burstDelay > 0)
            interval = ((w.burstShots - 1.0) * interval + w.burstDelay) / w.burstShots;
        // Laser damage ticks use their own runtime cadence, not normal weapon reload.
        return std::max(w.laser ? .001 : .02, interval / (w.laser ? 1.0 : speed));
    }
    Attack Payload(int id, double hits, double events, double damageMult, int generation,
                   bool childLocked = false, double laserMean = -1, double blastShare = 1)
    {
        Attack out;
        if (--remainingNodes < 0 || !Valid(model.weapons, id) || hits <= 0) return out;
        const auto &w = model.weapons[id];
        // TryClusterSplit uses the CURRENT weapon's generation limit. A root
        // may always split once (even generations=0); its children are then
        // locked if that limit was zero. Repeated IDs are legal.
        const bool splits = !childLocked && generation < MaxClusterGenerations &&
            (generation == 0 || (w.clusterGenerations > 0 && generation < w.clusterGenerations)) &&
            Valid(model.weapons, w.cluster) && w.clusterCount > 0;
        const bool replaces = splits && w.clusterReplacesParent;
        const double contactPush = w.directPush > 0 ? w.directPush : w.blastPush * blastShare;
        const double nearbyPush = w.blastPush * w.blastPushCoverage * blastShare;
        Damage connection{};
        const double area = .35 * UnitFraction(w.jumpRadius / 300.0);
        double chain = 0, power = 1;
        for (int j = 0; j < std::min(16, w.jumps); ++j)
        {
            power = Pos(power * Pos(w.jumpMultiplier));
            chain = Pos(chain + power * area);
        }
        for (size_t i = 0; i < TargetCount; ++i)
        {
            const double chance = UnitFraction(w.reach[i]);
            connection[i] = chance;
            const double direct = laserMean >= 0 ? Pos(laserMean) : Pos(w.direct);
            const double base = replaces ? 0.0 : direct * (1.0 + chain + .35 * Clip(w.penetration, 8)) + Pos(w.splash) * blastShare;
            out.damage[i] = Pos(base * chance * hits * damageMult * w.energyScale);
            if (!replaces && i != Gun)
                out.displacement[i] = Pos((contactPush + nearbyPush) * chance * hits);
        }
        out.cost = Pos(w.energyCost * events);
        if (!replaces)
            for (size_t i = 0; i < w.effects.size(); ++i)
            {
                const auto &status = w.effects[i];
                // Anonymous profiles must not collide with real IDs or with one another.
                const int key = status.id >= 0 ? status.id : -1 - id * 8 - static_cast<int>(i);
                auto &e = out.effects[key];
                for (size_t target = 0; target < TargetCount; ++target)
                    if (target != Host || status.hostAllowed)
                        e.load[target] = Pos(e.load[target] + hits * connection[target] * Pos(status.duration) * UnitFraction(status.hitShare) * (status.blast ? blastShare : 1.0));
                e.severity = std::max(e.severity, UnitFraction(status.severity));
                e.dot = std::max(e.dot, Pos(status.damage) / std::max(.02, Pos(status.tick)));
                e.shieldMalus = std::max(e.shieldMalus, UnitFraction(status.shieldMalus));
                e.stacks = std::max(e.stacks, std::min(16, status.stacks));
                if (status.deathCount > e.deathCount)
                {
                    e.deathSpawn = status.deathSpawn;
                    e.deathCount = status.deathCount;
                }
            }
        if (splits)
        {
            // A timed split can happen without the parent hitting anything.
            // A detonation split also occurs on terrain, so do not require a
            // direct parent hit; children use their own target-class reach.
            // Independently seeking children have a higher useful share.
            const double count = 1.0 + (w.clusterRetargets ? .75 : .5) *
                std::max(0.0, Clip(w.clusterCount, 64) - 1.0);
            Attack child = Payload(w.cluster, Pos(hits * count), 0, damageMult,
                                   generation + 1, w.clusterGenerations <= 0);
            Merge(out, child);
        }
        out.upgradeable = Threat(out.damage) > 0 || !out.effects.empty();
        return out;
    }
    Attack Primary(const Unit &u, double mult)
    {
        std::vector<Attack> options;
        // The runtime chooses one slot per event; a suicide carrier has one canonical payload.
        for (const auto &slot : u.primary)
            if (Valid(model.weapons, slot.weapon) && model.weapons[slot.weapon].suicide)
                return Payload(slot.weapon, 1.0 / StrikeWindow, 0, mult, 0);
        for (const auto &slot : u.primary)
        {
            if (!Valid(model.weapons, slot.weapon)) continue;
            const auto &w = model.weapons[slot.weapon];
            if (w.orbiter) continue;
            const double interval = Cadence(w, mult) * (w.laser ? 1.0 : u.buffShotTimeMultiplier);
            if (interval <= 0) continue;
            const double rate = u.disposable ? 1.0 / StrikeWindow :
                (1.0 - (w.laser ? 0.0 : UnitFraction(u.damagedFraction) * UnitFraction(u.damagedPrimary))) / interval;
            double laserMean = -1;
            if (w.laser && (w.laserIncrement > 0 || w.laserCap > 0))
            {
                // Average every tick of a capped arithmetic progression, not
                // min(cap, average): after reaching the cap the beam stays there.
                const double ticks = u.disposable ? 1.0 : std::max(1.0, std::floor(5.0 / interval));
                const double base = Pos(w.baseDamage), increment = Pos(w.laserIncrement);
                double uncapped = ticks;
                if (w.laserCap > 0)
                    uncapped = base >= w.laserCap ? 0 : increment > 0 ?
                        std::min(ticks, std::ceil((w.laserCap - base) / increment)) : ticks;
                laserMean = Pos((uncapped * base + increment * uncapped * (uncapped - 1) * .5 +
                    (ticks - uncapped) * Pos(w.laserCap)) / ticks);
            }
            options.push_back(Payload(slot.weapon, rate * Clip(slot.count, 255), rate, mult, 0, false, laserMean));
        }
        Attack out;
        if (options.empty()) return out;
        if (u.smart)
        {
            // Smart AI selects a weapon for its target, not all weapons at once.
            // Use the best expected damage per reach scenario; average statuses/cost conservatively.
            for (const auto &a : options)
            {
                Merge(out, a, 1.0 / options.size());
            }
            for (size_t i = 0; i < TargetCount; ++i)
                for (const auto &a : options) out.damage[i] = std::max(out.damage[i], a.damage[i]);
        }
        else
        {
            // Sequence/random: one slot is active at a time; normalize by the number of alternatives.
            for (const auto &a : options) Merge(out, a, 1.0 / options.size());
        }
        return out;
    }
    Evaluation Evaluate(int id, const Workshop::VehicleLevels &levels, int depth)
    {
        Evaluation result;
        Raw &raw = result.raw;
        if (--remainingNodes < 0 || depth >= MaxDepth || !Valid(model.units, id) ||
            std::find(unitPath.begin(), unitPath.end(), id) != unitPath.end()) return result;
        unitPath.push_back(id);
        const auto &u = model.units[id];
        using Workshop::Stat;
        const double attackMult = Workshop::Multiplier(levels.Get(Stat::Attack));
        const double defenseMult = Workshop::Multiplier(levels.Get(Stat::Defense));
        const double speedMult = Workshop::Multiplier(levels.Get(Stat::Speed));
        const int supportLevel = levels.Get(Stat::Radar);
        const int shield = Workshop::ShieldValue(static_cast<int>(Clip(u.shield, 255)), levels.Get(Stat::Defense));
        raw.hasDefense = u.hp > 0 || u.invulnerable;
        raw.fieldDefense = raw.hasDefense && u.mobile && !u.host;
        raw.durability = raw.hasDefense ? Pos(u.hp) * defenseMult / std::max(.01, 1.0 - shield / 100.0) : 0;
        // Buffs are bounded expected mitigation, not an infinite HP value or an unrelated support bonus.
        if (u.invulnerable || shield >= 100) raw.durability = std::max(raw.durability, ReferenceHP * 4.0);
        if (u.invisible) raw.durability *= 1.15;
        raw.durability /= 1.0 - 0.6 * UnitFraction(u.dodgeChance);
        // Modest stability credit for resisting forced movement, matching the
        // runtime squared attenuation. It does not change effective shields.
        const double pushTaken = 1.0 - UnitFraction(u.pushResistance);
        raw.durability *= 1.0 + .08 * (1.0 - pushTaken * pushTaken);
        // Recharge restores ONE charge per interval, not a full set. A deflection
        // only avoids a physical, non-penetrating hit within the authored threshold.
        // Beams and other attacks still hurt the hull. This is a conservative
        // expected bonus, capped at 25% of hull effective HP (not invulnerability).
        double returnedRate = 0, returnedDamage = 0;
        if (u.deflectCharges > 0 && attackSamples > 0 && !deflectableHits.empty())
        {
            const double charges = Clip(u.deflectCharges, 32) +
                (u.deflectRecharge > 0 ? std::min(32.0, Window / u.deflectRecharge) : 0);
            const auto end = u.deflectThreshold > 0 ?
                std::upper_bound(deflectableHits.begin(), deflectableHits.end(), u.deflectThreshold) : deflectableHits.end();
            const auto count = static_cast<size_t>(end - deflectableHits.begin());
            if (count > 0)
            {
                const double hit = deflectableHits[(count - 1) / 2];
                const double eligibleFraction = static_cast<double>(count) / attackSamples;
                const double benefit = charges * hit * eligibleFraction;
                const double mitigated = std::min(raw.durability * .25, benefit);
                raw.durability = Pos(raw.durability + mitigated);
                returnedRate = mitigated / std::max(1.0, hit) / Window;
                returnedDamage = hit;
            }
        }
        raw.mobile = u.mobile && u.force > 0 && u.mass > 0 && u.drag > 0;
        if (raw.mobile)
        {
            const double speed = Pos(u.force) * speedMult / u.drag;
            // The engine integrates (force - drag*velocity)/mass. Force/drag
            // is terminal speed, force/mass initial acceleration. Do not
            // multiply speed by the fraction reached after an arbitrary 2s:
            // low-drag aircraft were penalized for being fast but slow to settle.
            // Average horizontal and vertical acceleration for the agility estimate.
            const double acceleration = Pos(u.force) * speedMult / u.mass * ((1.0 + u.verticalForceMult) * .5);
            const double turn = Pos(u.turn) * speedMult;
            raw.speed = speed; raw.acceleration = acceleration; raw.turnRate = turn;
            raw.mobility = Pos(speed * (.70 + .20 * acceleration / (20.0 + acceleration) +
                                        .10 * turn / (1.0 + turn)));
        }
        raw.radar = Clip(std::max(0, u.radar) + supportLevel, 255);
        raw.radarUpgradeable = u.radar < 255;
        raw.power = Pos(Workshop::PowerValue(u.power, supportLevel) * u.powerCoverage);
        raw.powerUpgradeable = u.power > 0 && u.power < 255 && u.powerCoverage > 0;

        Attack attack = Primary(u, attackMult);
        const bool suicide = std::any_of(u.primary.begin(), u.primary.end(), [&](const Slot &s) {
            return Valid(model.weapons, s.weapon) && model.weapons[s.weapon].suicide;
        });
        const double activeFraction = (u.disposable || suicide) ? .35 : 1.0;
        const double mgunRate = u.mgunInterval > 0 ? attackMult *
            (1.0 - UnitFraction(u.damagedFraction) * UnitFraction(u.damagedMgun)) / std::max(.02, u.mgunInterval * u.buffShotTimeMultiplier) : 0;
        const double mgun = (u.mgunDamage > 0 ? Pos(u.mgunDamage) * mgunRate : Pos(u.mgunDps)) * attackMult * activeFraction;
        for (auto &value : attack.damage) value = Pos(value + mgun);
        attack.cost += Pos(u.mgunEnergyCost) * mgunRate * activeFraction;
        attack.upgradeable = attack.upgradeable || mgun > 0;
        if (u.radialWeapon > 0 && u.radialInterval > 0)
        {
            // A death-triggered burst happens once, not every radial interval.
            const double interval = u.radialAtDeath ? Window : std::max(.02, u.radialInterval / attackMult);
            Merge(attack, Payload(u.radialWeapon, Clip(u.radialCount, 255) / interval, 0, attackMult, 0),
                  u.radialAtDeath ? 1.0 : activeFraction);
        }
        if (u.orbiterWeapon > 0 && u.orbiterInterval > 0)
        {
            // Runtime: one strike is a conventional impact; multi-strike
            // siege passes hit both on entry and exit. Average integer range
            // endpoints rather than rounding up an average strike count.
            const int lo = std::max(1, std::min(64, u.orbiterStrikeMin > 0 ? u.orbiterStrikeMin : static_cast<int>(std::lround(Clip(u.orbiterStrikes, 64)))));
            const int hi = std::max(lo, std::min(64, u.orbiterStrikeMax > 0 ? u.orbiterStrikeMax : lo));
            double hits = 0, cascade = 0;
            for (int n = lo; n <= hi; ++n)
            {
                double sum = 0, multiplier = 1;
                for (int strike = 0; strike < n; ++strike)
                {
                    sum = Pos(sum + multiplier);
                    multiplier = Pos(multiplier * Pos(u.orbiterMultiplier));
                }
                const double passes = n == 1 ? 1.0 : 2.0;
                hits += passes * n / (hi - lo + 1);
                cascade = Pos(cascade + passes * sum / (hi - lo + 1));
            }
            double events = Clip(u.orbiterCount, 255) / std::max(.02, u.orbiterInterval);
            if (u.orbiterLaunchInterval > 0) events = std::min(events, 1.0 / u.orbiterLaunchInterval);
            Merge(attack, Payload(u.orbiterWeapon, events * hits, 0,
                                  attackMult * cascade / std::max(1.0, hits), 0, false, -1,
                                  1.0 / std::max(1.0, hits)), activeFraction);
        }
        // A unit cannot sustain more authored firing expenditure than its HP reservoir over the reference window.
        // No fictitious penalty is assigned to absent cost overrides.
        const double expense = attack.cost * Window; // authored firing cost bypasses the shield
        if (expense > 1.0)
        {
            Attack limited;
            Merge(limited, attack, 1.0 / expense);
            attack = std::move(limited);
        }
        // Returned shots are conditional on incoming eligible fire, not a
        // permanent extra weapon. Do not apply a parent Attack multiplier.
        if (returnedRate > 0 && (u.deflectReturns || u.deflectWeapon > 0))
        {
            const bool canUpgrade = attack.upgradeable;
            if (Valid(model.weapons, u.deflectWeapon))
            {
                const auto &w = model.weapons[u.deflectWeapon];
                if (!w.laser && !w.suicide && !w.orbiter && !w.artillery)
                    Merge(attack, Payload(u.deflectWeapon, returnedRate, 0, 1, 0));
            }
            else if (u.deflectReturns)
                for (auto &value : attack.damage) value = Pos(value + .5 * returnedRate * returnedDamage);
            attack.upgradeable = canUpgrade;
        }
        if (u.deathDamage > 0 && u.deathRadius > 0)
            for (auto &value : attack.damage) value = Pos(value + u.deathDamage * UnitFraction(u.deathRadius / 300.0) / Window);
        for (size_t target = 0; target < Gun; ++target)
            attack.displacement[target] += Pos(u.deathPush) / Window;

        for (const auto &mount : u.mounts)
        {
            if (!Valid(model.units, mount.unit)) continue;
            auto mountedLevels = levels;
            if (mount.hostGun)
            {
                Workshop::VehicleLevels personal;
                if (gunLevels) { auto it = gunLevels->find(mount.unit); if (it != gunLevels->end()) personal = it->second; }
                mountedLevels = Workshop::CombineHostGunLevels(levels, personal);
            }
            const Evaluation mounted = Evaluate(mount.unit, mountedLevels, depth + 1);
            const Raw &child = mounted.raw;
            Merge(attack, mounted.attack, activeFraction);
            // Only protective attachments add HP to the carrier's own survivability.
            if (mount.protects) raw.durability = Pos(raw.durability + child.durability);
            raw.radar = std::max(raw.radar, child.radar);
            raw.power = std::max(raw.power, child.power);
            raw.radarUpgradeable = raw.radarUpgradeable || child.radarUpgradeable;
            raw.powerUpgradeable = raw.powerUpgradeable || child.powerUpgradeable;
        }
        auto summoned = [&](const std::vector<int> &ids, double count, double fraction) {
            if (ids.empty() || count <= 0) return;
            // Children are separate vehicles. Parent upgrades do not magically raise their attack/HP.
            size_t candidates = 0;
            for (int child : ids) if (Valid(model.units, child)) ++candidates;
            if (!candidates) return;
            const double weight = Clip(count, 64) * fraction / candidates;
            for (const int childId : ids)
            {
                if (!Valid(model.units, childId)) continue;
                const Evaluation summoned = Evaluate(childId, {}, depth + 1);
                const Raw &child = summoned.raw;
                const bool canUpgrade = attack.upgradeable;
                Merge(attack, summoned.attack, weight);
                attack.upgradeable = canUpgrade;
                // Nearby summons provide limited screening; don't add their full HP to the carrier.
                raw.durability = Pos(raw.durability + child.durability * weight * .15);
                raw.power = std::max(raw.power, child.power * std::min(1.0, weight));
                raw.radar = std::max(raw.radar, child.radar * std::min(1.0, weight));
            }
        };
        if (u.spawnInterval > 0 && !u.spawn.empty())
        {
            const double arrivals = Clip(u.spawnCount, 8) * (1.0 + Window / u.spawnInterval);
            const double active = std::min(std::max(1.0, Clip(u.spawnCap, 64)), arrivals * .5);
            summoned(u.spawn, active, .65 * activeFraction);
        }
        summoned(u.deathSpawn, u.deathCount, .35);
        unitPath.pop_back();
        result.attack = std::move(attack);
        return result;
    }
};
}

Values Measurements(const Raw &raw)
{
    return {{Threat(raw.damage), raw.hasDefense ? raw.durability : -1.0,
             raw.mobile ? raw.mobility : -1.0, raw.radar, raw.power, raw.control}};
}

Values Rate(const Raw &raw)
{
    return {{RateAxis(Threat(raw.damage), 5000.0), raw.hasDefense ? RateAxis(raw.durability, ReferenceHP) : -1.0,
             raw.mobile ? RateAxis(raw.mobility, 100.0) : -1.0,
             RateAxis(raw.radar, 3.0), RateAxis(raw.power, 64.0), 10.0 * UnitFraction(raw.control)}};
}

double Score(const Values &v)
{
    // Strongest real role is decisive; missing roles don't punish specialists.
    const double a = Clip(v[Offense], 10), d = Clip(v[Defense], 10), m = Clip(v[Mobility], 10);
    const double r = Clip(v[Radar], 10), p = Clip(v[Power], 10), c = Clip(v[Control], 10);
    const double primary = std::max({a, d, r, p, c});
    const double combat = .70 * a + .20 * d + .10 * m;
    const double utility = .80 * std::max({r, p, c}) + .15 * d + .05 * m;
    // Role floor plus a small breadth bonus; no double counting of mounts as support.
    const double breadth = (a + d + r + p + c - primary) / 4.0;
    return std::min(10.0, std::max({combat, utility, .90 * primary}) + .12 * breadth + .05 * m);
}
namespace {
Scale::Anchors FitAnchors(std::vector<double> samples, bool defense = false)
{
    samples.erase(std::remove_if(samples.begin(), samples.end(), [](double x) {
        return !std::isfinite(x) || x <= 0;
    }), samples.end());
    if (samples.size() < 5) return {}; // tiny rosters cannot establish a useful distribution
    std::sort(samples.begin(), samples.end());
    auto quantile = [&](double q) {
        const double index = q * (samples.size() - 1);
        const size_t lo = static_cast<size_t>(index), hi = std::min(lo + 1, samples.size() - 1);
        return std::exp(std::log(samples[lo]) * (1.0 - (index - lo)) + std::log(samples[hi]) * (index - lo));
    };
    Scale::Anchors a;
    a.middle = quantile(.50);
    a.high = std::max(a.middle * 1.25, quantile(defense ? .80 : .90));
    a.elite = std::max(a.high * 1.25, quantile(defense ? .95 : .98));
    return a;
}
double Calibrate(double x, const Scale::Anchors &a, double fallback, bool defense = false)
{
    if (x <= 0) return x;
    if (a.middle <= 0) return fallback;
    if (x <= a.middle) return 5 * std::sqrt(x / a.middle);
    // Defense uses P80=7 and P95=9: the upper interval spans two blocks
    // rather than compressing heavy and super-heavy armor into the same rating.
    const double highRating = defense ? 7.0 : 8.0;
    if (x <= a.high) return 5 + (highRating - 5) * std::log(x / a.middle) / std::log(a.high / a.middle);
    return std::min(10.0, highRating + (9.0 - highRating) * std::log(x / a.high) / std::log(a.elite / a.high));
}
}
Scale Scale::Fit(const std::vector<Raw> &roster)
{
    Scale result;
    std::array<std::vector<double>, AxisCount> samples;
    std::array<std::vector<double>, 3> movementSamples;
    std::vector<double> fieldDefense;
    for (const auto &raw : roster)
    {
        const auto measures = Measurements(raw);
        for (Axis axis : {Offense, Defense, Mobility}) samples[axis].push_back(measures[axis]);
        if (raw.fieldDefense && raw.durability > 0) fieldDefense.push_back(raw.durability);
        if (raw.mobile)
        {
            movementSamples[0].push_back(raw.speed);
            movementSamples[1].push_back(raw.acceleration);
            movementSamples[2].push_back(raw.turnRate);
        }
    }
    for (Axis axis : {Offense, Defense, Mobility}) result.anchors[axis] = FitAnchors(samples[axis]);
    // Host Stations and grouped building guns are not the reference for a battlefield vehicle.
    // All entities are still scored on the same defense scale.
    result.anchors[Defense] = FitAnchors(fieldDefense.size() >= 5 ? fieldDefense : samples[Defense], true);
    for (size_t i = 0; i < result.movement.size(); ++i) result.movement[i] = FitAnchors(movementSamples[i]);
    return result;
}

Values Scale::Rate(const Raw &raw) const
{
    Values values = StaticRating::Rate(raw);
    const auto measures = Measurements(raw);
    for (Axis axis : {Offense, Defense, Mobility})
        values[axis] = Calibrate(measures[axis], anchors[axis], values[axis], axis == Defense);
    if (raw.mobile && movement[0].middle > 0 && movement[1].middle > 0 && movement[2].middle > 0)
    {
        // Turning and acceleration are independent of terminal velocity. This is agility,
        // not just a slightly discounted top speed. Compare like quantities across the roster.
        values[Mobility] = .35 * Calibrate(raw.speed, movement[0], 0) +
                           .20 * Calibrate(raw.acceleration, movement[1], 0) +
                           .45 * Calibrate(raw.turnRate, movement[2], 0);
    }
    return values;
}

int Blocks(double value)
{
    if (value < 0) return -1;
    if (value == 0) return 0;
    return std::max(1, static_cast<int>(std::lround(Clip(value, 10))));
}
int Visible(double value) { return Blocks(value); }
bool Full(double value) { return Blocks(value) >= 10; }
bool Improves(Axis axis, const Raw &before, const Raw &after)
{
    const auto a = Measurements(before), b = Measurements(after);
    if (axis == Mobility && before.mobile && after.mobile)
        return after.speed > before.speed + 1e-8 || after.acceleration > before.acceleration + 1e-8 ||
               after.turnRate > before.turnRate + 1e-8 || b[axis] > a[axis] + 1e-8;
    return a[axis] >= 0 && b[axis] > a[axis] + 1e-8;
}
std::array<int, AxisCount> Progress(const Scale &scale, const Raw &base,
    const std::array<std::vector<Raw>, AxisCount> &steps)
{
    std::array<int, AxisCount> result{};
    const auto ratings = scale.Rate(base);
    for (size_t i = 0; i < AxisCount; ++i)
    {
        result[i] = Blocks(ratings[i]);
        const Raw *previous = &base;
        for (const auto &next : steps[i])
        {
            if (result[i] >= 0 && result[i] < 10 && Improves(static_cast<Axis>(i), *previous, next)) ++result[i];
            previous = &next;
        }
    }
    return result;
}
Raw Model::Vehicle(int id, const Workshop::VehicleLevels &levels, const std::map<int, Workshop::VehicleLevels> *gunLevels) const { return Evaluator(*this, gunLevels).Vehicle(id, levels); }
Raw Model::Building(int id, const Workshop::BuildingLevels &levels) const { return Evaluator(*this).Building(id, levels); }

} } }
