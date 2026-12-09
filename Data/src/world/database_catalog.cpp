#include "database_catalog.h"
#include "game/yw.h"
#include "world/protos.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace World { namespace Database {
namespace {

bool Valid(int id, size_t count) { return id >= 0 && static_cast<size_t>(id) < count; }

bool EligibleVehicle(const TVhclProto &p) { return p.Index >= 0 && p.type_icon_defined && p.type_icon != 0 && p.type_icon != static_cast<uint32_t>('I'); }
bool EligibleBuilding(const TBuildingProto &p) { return p.Index >= 0 && p.type_icon_defined && p.TypeIcon != 0 && p.TypeIcon != static_cast<uint32_t>('I'); }

void AddRating(Card &card, Metric kind, double value, int blocks = -1)
{
    if (std::isfinite(value)) card.ratings.push_back({kind, value, blocks});
}

void AddWeaponIds(const TVhclProto &v, std::vector<int> &out, size_t count,
                  const std::vector<TVhclProto> &vehicles, std::set<int> &visited)
{
    if (!visited.insert(static_cast<int>(&v - vehicles.data())).second) return;
    auto add = [&](int id) { if (Valid(id, count) && std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id); };
    add(v.weapon);
    for (int id : v.extra_weapons) if (id > 0) add(id);
    if (v.mgun_set) add(v.mgun);
    if (v.radial_shot_enable) add(v.radial_shot_weapon);
    if (v.orbiter_weapon > 0) add(v.orbiter_weapon); // OpenNeoUA Orbiter guardians
    auto mounts = [&](const std::vector<TRoboGun> &guns) {
        for (const TRoboGun &gun : guns)
            if (Valid(gun.robo_gun_type, vehicles.size()))
                AddWeaponIds(vehicles[static_cast<size_t>(gun.robo_gun_type)], out, count, vehicles, visited);
    };
    mounts(v.unit_guns);
    if (v.RoboProto) mounts(v.RoboProto->guns);
}

void AddMountedGuns(const TVhclProto &v, int &count)
{
    count += static_cast<int>(v.unit_guns.size());
    if (v.RoboProto) count += static_cast<int>(v.RoboProto->guns.size());
}

Workshop::VehicleLevels LevelsOf(const Overlay *o, int id)
{
    if (!o) return Workshop::VehicleLevels();
    const auto it = o->vehicles.find(id);
    return it != o->vehicles.end() ? it->second : Workshop::VehicleLevels();
}

double Mult(const Overlay *o, int id, Workshop::Stat s) { return o ? Workshop::Multiplier(LevelsOf(o, id).Get(s)) : 1.0; }

Workshop::BuildingLevels BuildingLevelsOf(const Overlay *o, int id)
{
    if (!o) return Workshop::BuildingLevels();
    const auto it = o->buildings.find(id);
    return it != o->buildings.end() ? it->second : Workshop::BuildingLevels();
}

// Mounted children of a vehicle (unit_guns, Host Station guns), recursively.
void ChildIds(const TVhclProto &v, const std::vector<TVhclProto> &vehicles, std::set<int> &visited, std::vector<int> &out)
{
    auto mounts = [&](const std::vector<TRoboGun> &guns) {
        for (const TRoboGun &gun : guns)
            if (gun.robo_gun_type > 0 && Valid(gun.robo_gun_type, vehicles.size()) && visited.insert(gun.robo_gun_type).second)
            {
                out.push_back(gun.robo_gun_type);
                ChildIds(vehicles[gun.robo_gun_type], vehicles, visited, out);
            }
    };
    mounts(v.unit_guns);
    if (v.RoboProto) mounts(v.RoboProto->guns);
}

int AttackForVehicle(int id, const std::vector<TVhclProto> &vehicles,
                     const std::vector<TWeapProto> &weapons, std::set<int> &stack, const Overlay *o = nullptr)
{
    if (!Valid(id, vehicles.size()) || !stack.insert(id).second) return 0;
    const TVhclProto &v = vehicles[static_cast<size_t>(id)];
    long long total = 0;
    auto addWeapon = [&](int wid) { if (Valid(wid, weapons.size())) total += weapons[static_cast<size_t>(wid)].GetDisplayEnergy(&weapons); };
    addWeapon(v.weapon);
    for (int wid : v.extra_weapons) if (wid > 0) addWeapon(wid);
    if (v.mgun_set&&Valid(v.mgun,weapons.size()))addWeapon(v.mgun);
    else if(v.mgun_energy_set)total+=std::max(0.0,(double)v.mgun_energy);
    if (v.radial_shot_enable) addWeapon(v.radial_shot_weapon);
    if (v.orbiter_weapon > 0) addWeapon(v.orbiter_weapon); // OpenNeoUA Orbiter guardians
    if (o) total = std::llround(total * Mult(o, id, Workshop::Stat::Attack));
    auto mounts = [&](const std::vector<TRoboGun> &guns) {
        for (const TRoboGun &gun : guns)
            if (Valid(gun.robo_gun_type, vehicles.size()))
                total += AttackForVehicle(gun.robo_gun_type, vehicles, weapons, stack, o);
    };
    mounts(v.unit_guns);
    if (v.RoboProto) mounts(v.RoboProto->guns);
    stack.erase(id);
    return total > 2147483647LL ? 2147483647 : static_cast<int>(std::max(0LL, total));
}

void AddVersus(Card &card, const TVhclProto &v)
{
    const std::pair<const char *, int> values[] = {
        {"tank", v.job_fighttank}, {"helicopter", v.job_fighthelicopter},
        {"flyer", v.job_fightflyer}, {"robo", v.job_fightrobo},
        {"plane", v.job_fightplane}, {"cruiser", v.job_fightcruiser},
        {"glider", v.job_fightglider}, {"zeppelin", v.job_fightzeppelin},
        {"ufo", v.job_fightufo}, {"car", v.job_fightcar}, {"gun", v.job_fightgun}
    };
    const bool defined[] = {v.job_fighttank_defined, v.job_fighthelicopter_defined,
        v.job_fightflyer_defined, v.job_fightrobo_defined, v.job_fightplane_defined,
        v.job_fightcruiser_defined, v.job_fightglider_defined, v.job_fightzeppelin_defined,
        v.job_fightufo_defined, v.job_fightcar_defined, v.job_fightgun_defined};
    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); ++i)
        if (defined[i] && values[i].second >= 1 && values[i].second <= 10)
            card.versus.push_back({values[i].first, values[i].second});
}

std::string DisplayClass(const std::string &name)
{
    if(!StriCmp(name,"robo"))return "Host Station";
    if(!StriCmp(name,"kraftwerk"))return "Power Station";
    if(!StriCmp(name,"defcenter"))return "Flak Station";
    if(!StriCmp(name,"radar"))return "Radar Station";
    return name;
}

void DescribeVehicle(Card &card, const TVhclProto &v, const std::vector<TVhclProto> &vehicles,
                     const std::vector<TWeapProto> &weapons)
{
    card.valid = true; card.name = v.name; card.description = v.description;
    card.className = DisplayClass(v.script_class); card.icon = v.type_icon; card.purchaseCost = v.purchase_cost;
    card.productionCost = v.production_cost_defined ? v.production_cost : -1;
    std::set<int> attackStack;
    AddRating(card, Metric::Attack, AttackForVehicle(static_cast<int>(&v - vehicles.data()), vehicles, weapons, attackStack), -2);
    if (v.shield_defined && v.shield <= 100) AddRating(card, Metric::Defense, v.shield, static_cast<int>(std::floor(v.shield / 10.0 + 0.499999)));
    if (v.energy_defined && v.energy >= 0) AddRating(card, Metric::Health, v.energy, -2);
    const double den = static_cast<double>(v.airconst);
    const double rotDen = 1.0 + static_cast<double>(v.maxrot);
    if (v.model_id == BACT_TYPES_GUN)
        AddRating(card, Metric::Speed, 0.0, 0);
    else if (std::isfinite(v.force) && std::isfinite(v.airconst) && std::isfinite(v.mass) && std::isfinite(v.maxrot) &&
        v.airconst > 0.0 && v.mass > 0.0 && rotDen > 0.0)
        AddRating(card, Metric::Speed, std::round((v.force / den) * (1.0 - std::exp(-2.0 * v.airconst / v.mass)) *
                                      (0.8 + 0.4 * v.maxrot / rotDen)));
    std::set<int> visited; AddWeaponIds(v, card.weapons, weapons.size(), vehicles, visited);
    card.healingPower=std::max(0,v.power);
    card.guardians=v.spawn_count_defined?std::max(0,v.spawn_count):0;
    AddMountedGuns(v, card.guns); AddVersus(card, v);
}

void DescribeBuilding(Card &card, const TBuildingProto &b, const std::vector<TVhclProto> &vehicles,
                      const std::vector<TWeapProto> &weapons)
{
    card.valid = true; card.name = b.Name; card.description = b.description; card.className = DisplayClass(b.script_class);
    card.icon = b.TypeIcon; card.productionCost = b.production_cost_defined ? b.production_cost : -1;
    // Defense is shown for every building: the highest shield between the building and its mounted guns (flat line when none).
    {
        double shield=(b.shield>=0&&b.shield<=100)?b.shield:0.0;
        for(const TBuildingProto::TGun &gun:b.Guns)
        {
            if(!gun.VhclID)break;
            if(!Valid(gun.VhclID,vehicles.size()))continue;
            const TVhclProto &gv=vehicles[static_cast<size_t>(gun.VhclID)];
            if(gv.shield_defined&&gv.shield>=0&&gv.shield<=100)shield=std::max(shield,(double)gv.shield);
        }
        AddRating(card,Metric::Defense,shield,(int)std::floor(shield/10.0+0.499999));
    }
    if (b.energy_defined && b.Energy >= 0) AddRating(card, Metric::Health, b.Energy, -2);
    // The generated power is a bar of its own (0..255 on ten blocks), shown for every building: no power = flat line.
    AddRating(card,Metric::PowerProduction,std::max(0.0,(double)b.Power),b.Power>0?std::max(1,(int)std::floor(b.Power/25.5+0.499999)):0);
    for (const TBuildingProto::TGun &gun : b.Guns) {
        if (!gun.VhclID) break;
        ++card.guns;
        if (Valid(gun.VhclID, vehicles.size())) {
            const TVhclProto &v = vehicles[static_cast<size_t>(gun.VhclID)];
            std::set<int> stack; const size_t before = card.weapons.size(); AddWeaponIds(v, card.weapons, weapons.size(), vehicles, stack);
            (void)before;
        }
    }
    int attack = 0;
    for (const TBuildingProto::TGun &gun : b.Guns) {
        if (!gun.VhclID) break;
        if (Valid(gun.VhclID, vehicles.size())) {
            std::set<int> stack;
            attack += AttackForVehicle(gun.VhclID, vehicles, weapons, stack);
        }
    }
    AddRating(card, Metric::Attack, attack, -2);
}

Card RawCard(const NC_STACK_ypaworld &world,int category,int id)
{
    Card card;const auto &vehicles=world.GetVhclProtos();const auto &weapons=world.GetWeaponsProtos();const auto &buildings=world.GetBuildProtos();
    if(category==Vehicle&&Valid(id,vehicles.size())&&EligibleVehicle(vehicles[id]))DescribeVehicle(card,vehicles[id],vehicles,weapons);
    else if(category==Building&&Valid(id,buildings.size())&&EligibleBuilding(buildings[id]))DescribeBuilding(card,buildings[id],vehicles,weapons);
    return card;
}

double Positive(double value)
{
    return std::isfinite(value) ? std::max(0.0,value) : 0.0;
}

// ---------------------------------------------------------------------------
// Combat model of the Database score. Every unit fights one-on-one duels
// against every catalog vehicle and building with the engine damage rules.
// Each mechanic is one contribution:
//   weapons  cadence, salve, laser tick, artillery barrage, ramp-up, cluster,
//            class multipliers, shield, hit chance, reachable targets, chaos,
//            reach, blast splash, chain jumps, armor penetration, orbiters
//   vehicle  MGUN, radial shot, mounted guns, spawned units, kill_after_shot,
//            kamikaze, at-death blast and spawn, damaged maluses, firing cost
//   debuffs  damage over time, shield/damage/fire-rate maluses with stacks,
//            stun, mind control, death spawn, Host Station immunity
//   buffs    invulnerable, invisible, mimic disguise, deflect stacks,
//            recharge, energy threshold and reflection
//   team     debuffs that weaken a target for every ally (assist)
//   support  healing power, radar, building power (a separate role)
// A new combat parameter belongs in exactly one of these contributions.
// Absent values keep their vanilla defaults, so vanilla scripts score as is.
// ---------------------------------------------------------------------------
constexpr double kNeverRate=1.0/3600.0;   // slower than one kill per hour counts as never
constexpr double kInstantRate=1.0e6;
constexpr double kAreaShare=0.35;         // share of an extra unit near the target (blast, chain, penetration)
constexpr double kMobility=0.5;           // speed is a minor strategic edge, not firepower
constexpr double kKamikazeApproach=10000; // ms to reach the target before a single strike
constexpr double kEngagement=20000;       // ms of a typical duel: one-off stacks and ramps spread over it
constexpr double kFirstStrike=0.85;       // incoming damage left when enemies cannot see the unit at first
constexpr double kAfterlife=0.5;          // share of a duel that units spawned at a death still fight
constexpr double kDeathReach=600;         // at-death blast radius that surely reaches the killer
constexpr double kSupportCap=0.5;         // pure support at best matches a median fighter
constexpr double kStructureShare=0.25;    // razing bases (and facing their flak) is part of the war
constexpr double kTeam=1.0;               // allies sharing a target that a debuff weakens for them too
constexpr int kMaxDepth=4;                // mounts and spawns may reference each other

bool AirClass(VehicleCombatClass c)
{
    return c==VEHICLE_COMBAT_CLASS_HELI||c==VEHICLE_COMBAT_CLASS_PLANE||c==VEHICLE_COMBAT_CLASS_GLIDER||
           c==VEHICLE_COMBAT_CLASS_ZEPPELIN||c==VEHICLE_COMBAT_CLASS_UFO||c==VEHICLE_COMBAT_CLASS_CRUISER;
}

VehicleCombatClass ClassOf(const TVhclProto &v)
{
    if(v.combat_class!=VEHICLE_COMBAT_CLASS_UNKNOWN)return v.combat_class;
    switch(v.model_id)
    {
    case BACT_TYPES_BACT:return VEHICLE_COMBAT_CLASS_HELI;
    case BACT_TYPES_TANK:return VEHICLE_COMBAT_CLASS_TANK;
    case BACT_TYPES_UFO:return VEHICLE_COMBAT_CLASS_UFO;
    case BACT_TYPES_CAR:return VEHICLE_COMBAT_CLASS_CAR;
    case BACT_TYPES_ROBO:return VEHICLE_COMBAT_CLASS_ROBO;
    case BACT_TYPES_GUN:return VEHICLE_COMBAT_CLASS_GUN;
    case BACT_TYPES_FLYER:return VEHICLE_COMBAT_CLASS_PLANE;
    default:return VEHICLE_COMBAT_CLASS_UNKNOWN;
    }
}

// Same lookup order as a real hit: fine class override, then legacy group.
double ClassMultiplier(const TWeapProto &w,VehicleCombatClass c)
{
    float specific=1;
    if(TryGetSpecificWeaponEnergy(w,c,&specific))return Positive(specific);
    switch(c)
    {
    case VEHICLE_COMBAT_CLASS_HELI:return w.energy_heli_defined?Positive(w.energy_heli):1.0;
    case VEHICLE_COMBAT_CLASS_TANK:case VEHICLE_COMBAT_CLASS_CAR:
        return w.energy_tank_defined?Positive(w.energy_tank):1.0;
    case VEHICLE_COMBAT_CLASS_PLANE:case VEHICLE_COMBAT_CLASS_GLIDER:case VEHICLE_COMBAT_CLASS_ZEPPELIN:
    case VEHICLE_COMBAT_CLASS_UFO:case VEHICLE_COMBAT_CLASS_CRUISER:
        return w.energy_flyer_defined?Positive(w.energy_flyer):1.0;
    case VEHICLE_COMBAT_CLASS_ROBO:return w.energy_robo_defined?Positive(w.energy_robo):1.0;
    default:return 1.0;
    }
}

// Expected share of shots that connect. Falling payloads never reach air units.
double HitChance(const TWeapProto &w,bool air)
{
    if(w.IsKamikaze())return air?0.5:0.9;
    // A vertical_bomb also climbs to air units above it, so it is not a falling payload.
    if(w.IsVerticalBomb())return 0.9;
    if(w.IsBombLike()||w.IsArtilleryShell())return air?0.0:(w.IsGuidedBomb()?0.9:0.7);
    const bool guided=(w._weaponFlags&TWeapProto::WEAPON_FLAG_TARGETED)!=0;
    double hit=guided?1.0:(w._weaponFlags&TWeapProto::WEAPON_FLAG_GRENADE)?(air?0.3:0.8):(air?0.6:0.85);
    // A wobbling unguided round wanders off its aim.
    if(!guided&&w.chaos_factor>0&&w.chaos_radius>0)hit*=250.0/(250.0+w.chaos_radius);
    return hit;
}

double DirectEnergy(const TWeapProto &w)
{
    const bool blast=!w.IsLaser()&&std::isfinite(w.blast_radius)&&w.blast_radius>0&&w.blast_energy>0;
    return w.energy>0?w.energy:(blast?w.blast_energy:0);
}

double HitDamage(const TWeapProto &w,VehicleCombatClass c)
{
    const bool blast=!w.IsLaser()&&std::isfinite(w.blast_radius)&&w.blast_radius>0&&w.blast_energy>0;
    // The direct target takes energy (blast only when energy is 0). Blast,
    // chain jumps and penetration also reach units standing near it.
    const double direct=DirectEnergy(w);
    double reached=blast?w.blast_energy*std::min(1.0,w.blast_radius/300.0):0.0;
    const bool chains=w.IsLaser()?w.laser_chain_allow!=0:w.chain.allow;
    const int jumps=std::min(16,w.IsLaser()?w.laser_chain_max_jumps:w.chain.max_jumps);
    const double factor=Positive(w.IsLaser()?w.laser_chain_energy_mult:w.chain.energy_mult);
    for(int j=1;chains&&j<=jumps;++j)reached+=direct*std::pow(factor,j);
    reached+=direct*std::max(0,w.armor_penetration_targets);
    return Positive(direct+kAreaShare*reached)*ClassMultiplier(w,c);
}

// Average milliseconds per firing event over a full cycle; 0 = cannot fire.
double Interval(const TWeapProto &w)
{
    double interval=std::max(1,w.shot_time);
    // Ramp-up: held fire speeds up toward its fastest cadence.
    if(!w.IsLaser()&&w.ramp_up_time>0&&w.ramp_up_max_shot_time>0)
    {
        const double ramp=std::min(kEngagement,(double)w.ramp_up_time);
        interval=(ramp*(interval+w.ramp_up_max_shot_time)*0.5+(kEngagement-ramp)*w.ramp_up_max_shot_time)/kEngagement;
    }
    if(w.salve_shots>0&&w.salve_delay>0)
        interval=((w.salve_shots-1.0)*interval+w.salve_delay)/w.salve_shots;
    if(w.IsLaser())interval=std::max(1,w.laser_energy_tick_time);
    if(w.IsArtilleryShell())
    {
        if(w.artillery_shell_barrage_shots<=0||w.artillery_shell_max_range<=0)return 0;
        interval=(Positive(w.artillery_shell_barrage_cooldown)+
                  (w.artillery_shell_barrage_shots-1.0)*Positive(w.artillery_shell_barrage_shot_time))/w.artillery_shell_barrage_shots;
    }
    return std::max(1.0,interval);
}

// Reach is a bounded edge (firing first), not a claim that every shot connects.
double ReachBonus(const TWeapProto &w)
{
    const double speed=w.start_speed>0?w.start_speed:(w.airconst>0?w.force/w.airconst:0);
    const double lifetime=w.life_time_max>0?(w.life_time_min+w.life_time_max)*0.5:w.life_time;
    double reach=Positive(speed)*Positive(lifetime)/1000.0;
    if(w.IsArtilleryShell())reach=Positive(w.artillery_shell_max_range);
    return 1.0+0.5*reach/(1200.0+reach);
}

struct Attack
{
    const TWeapProto *weapon=nullptr;  // nullptr = machine gun
    const TWeapProto *payload=nullptr; // cluster child, else the weapon itself
    double volleys=0;                  // payloads per second
    double events=0;                   // firing events per second (energy cost)
    double reach=1,scale=1,mgunDps=0;
    double hitGround=1,hitAir=1;
    bool deflectable=false;            // physical rounds; beams and machine guns pass Deflect
};

double Hit(const Attack &a,VehicleCombatClass c) { return AirClass(c)?a.hitAir:a.hitGround; }

double AttackDps(const Attack &a,VehicleCombatClass c)
{
    if(!a.weapon)return a.mgunDps;
    return a.volleys*Hit(a,c)*HitDamage(*a.payload,c)*a.reach*a.scale;
}

bool MakeAttack(const std::vector<TWeapProto> &weapons,int wid,double count,Attack &out,bool single=false)
{
    if(!Valid(wid,weapons.size()))return false;
    const auto &w=weapons[wid];
    if(w.IsOrbiter())return false; // orbiters fly from orbiter_weapon, never from a slot
    // A kamikaze payload strikes once, after closing in on the target.
    const double interval=w.IsKamikaze()||single?kKamikazeApproach:Interval(w);
    if(interval<=0)return false;
    out.weapon=out.payload=&w;
    out.events=1000.0/interval;
    out.volleys=Positive(count)*out.events;
    if(w.cluster.IsActive()&&Valid(w.cluster.weapon_id,weapons.size()))
    {
        int lo=1,hi=1;w.cluster.GetCountRange(lo,hi);
        out.payload=&weapons[w.cluster.weapon_id];out.volleys*=(lo+hi)*0.5;
    }
    out.reach=ReachBonus(w);
    // Guided children with cluster_target_radius each hunt their own enemy: the carrier's aim no longer limits them.
    const bool seekers=out.payload!=&w&&w.cluster.target_radius>0&&(out.payload->_weaponFlags&TWeapProto::WEAPON_FLAG_TARGETED)!=0;
    out.hitGround=seekers?HitChance(*out.payload,false):std::min(HitChance(w,false),HitChance(*out.payload,false));
    out.hitAir=seekers?HitChance(*out.payload,true):std::min(HitChance(w,true),HitChance(*out.payload,true));
    out.deflectable=!w.IsLaser();
    return true;
}

// Orbiter guardians: each sortie strikes several times with a damage cascade,
// then the orbiter respawns.
bool OrbiterAttack(const std::vector<TWeapProto> &weapons,int wid,Attack &out)
{
    if(!Valid(wid,weapons.size()))return false;
    const auto &w=weapons[wid];const auto &o=w.orbiter;
    const double strikes=std::max(1.0,(o.strike_count_min+o.strike_count_max)*0.5);
    double cascade=0;
    for(int n=1;n<=(int)std::lround(strikes)&&n<=64;++n)cascade+=std::pow(Positive(o.strike_energy_mult),n);
    const double cycle=(o.respawn_time_min+o.respawn_time_max)*0.5+(o.strike_first_delay_min+o.strike_first_delay_max)*0.5+
                       (strikes-1)*(o.strike_interval_min+o.strike_interval_max)*0.5;
    out.weapon=out.payload=&w;
    out.events=0; // carried by the vehicle: no firing cost
    out.volleys=std::max(1.0,(o.count_min+o.count_max)*0.5)*1000.0/std::max(1.0,cycle);
    out.scale=cascade;out.reach=ReachBonus(w);
    out.hitGround=out.hitAir=1.0; // guardians besiege the target they lock on
    out.deflectable=true;
    return true;
}

struct Fighter
{
    bool valid=false,structure=false;
    VehicleCombatClass cls=VEHICLE_COMBAT_CLASS_UNKNOWN;
    double hp=1,shield=0,speed=0,support=0;
    bool smart=false;
    bool suicide=false;                        // kill_after_shot or kamikaze: one strike, one target
    std::vector<Attack> primary;               // alternative slots sharing one firing channel
    std::vector<Attack> constant;              // MGUN, radial fire and orbiters run alongside
    std::vector<std::pair<int,double>> allies; // mounted guns and spawned units: vehicle id, weight
    double selfDrain=0;                        // own energy share spent per second by firing
    double deathEnergy=0;                      // at-death blast that reaches the killer
    bool invulnerable=false,unseen=false;      // buffs: immune, or invisible/disguised at first
    double deflectRate=0,deflectMax=0;         // rounds per second Deflect stops, energy threshold
    bool deflectReflect=false;
};

Fighter VehicleFighter(const TVhclProto &v,const std::vector<TVhclProto> &vehicles,const std::vector<TWeapProto> &weapons)
{
    Fighter f;f.valid=true;f.cls=ClassOf(v);
    f.hp=std::max(1.0,Positive(v.energy));f.shield=std::min(100.0,Positive(v.shield));
    f.smart=v.weapon_ai_switch_mode==TVhclProto::WEAPON_AI_SWITCH_MODE_SMART;
    f.suicide=v.kill_after_shot!=0;
    // Damaged maluses act for about the second half of a unit's life.
    const double damagedFire=1.0-0.5*std::min(1.0,Positive(v.damaged_shot_time_malus));
    const double damagedMgun=1.0-0.5*std::min(1.0,Positive(v.damaged_mgun_shot_time_malus));
    auto slot=[&](int wid,int source) {
        int lo=1,hi=1;v.GetWeaponProjectileCountRange(source,lo,hi);
        Attack a;
        if(!MakeAttack(weapons,wid,(lo+hi)*0.5,a,f.suicide))return;
        f.suicide=f.suicide||a.weapon->IsKamikaze();
        a.volleys*=damagedFire;a.events*=damagedFire;
        // Firing spends own energy: authored percent per event, else vanilla energy/300 per round.
        const auto &w=*a.weapon;
        double drain=w.weapon_energy_cost_defined?w.weapon_energy_cost/100.0*a.events:
                     v.model_id!=BACT_TYPES_GUN?(lo+hi)*0.5*a.events*Positive(w.energy)/300.0/f.hp:0.0;
        f.selfDrain+=drain;
        f.primary.push_back(a);
    };
    slot(v.weapon,0);
    for(size_t i=0;i<v.extra_weapons.size();++i)if(v.extra_weapons[i]>0)slot(v.extra_weapons[i],(int)i+1);
    if(!f.primary.empty())f.selfDrain/=f.primary.size(); // one slot fires at a time
    const bool hasMgun=v.mgun_set?Valid(v.mgun,weapons.size()):v.mgun_shot_time>0;
    if(hasMgun)
    {
        const int cadence=v.mgun_shot_time>0?v.mgun_shot_time:weapons[v.mgun].shot_time;
        // MGUN damage comes from the vehicle, not the referenced visual weapon.
        Attack a;a.mgunDps=damagedMgun*(v.mgun_energy_set?Positive(v.mgun_energy)*1000.0/std::max(1,cadence):Positive(v.gun_power));
        f.constant.push_back(a);
    }
    Attack radial;
    if(v.radial_shot_enable&&MakeAttack(weapons,v.radial_shot_weapon,1,radial))
    {
        const double shots=std::max(1,v.radial_shot_shots);
        const double cycle=std::max(1.0,std::max((double)v.radial_shot_interval,shots*Positive(v.radial_shot_sequence_delay)));
        // A ring spreads around the unit: only a few shells meet one target.
        radial.volleys*=std::min(shots,1.0+shots/8.0)*Interval(*radial.weapon)/cycle;
        f.constant.push_back(radial);
    }
    Attack orbiter;
    if(v.orbiter_weapon>0&&OrbiterAttack(weapons,v.orbiter_weapon,orbiter))f.constant.push_back(orbiter);
    auto mounts=[&](const std::vector<TRoboGun> &guns) {
        for(const auto &gun:guns)if(gun.robo_gun_type>0&&Valid(gun.robo_gun_type,vehicles.size()))
        {
            f.allies.push_back({gun.robo_gun_type,1.0});
            if(gun.protect)f.hp+=Positive(vehicles[gun.robo_gun_type].energy);
        }
    };
    mounts(v.unit_guns);if(v.RoboProto)mounts(v.RoboProto->guns);
    if(v.spawn_units&&v.spawn_count>0&&!v.spawn_vehicle.empty()&&v.spawn_interval>0)
    {
        // One random pick per spawn; the active cap bounds the squad.
        const double squad=v.spawn_max_active>0?v.spawn_max_active:v.spawn_count;
        for(const auto id:v.spawn_vehicle)if(Valid(id,vehicles.size()))
            f.allies.push_back({id,squad/v.spawn_vehicle.size()});
    }
    if(v.at_death_spawn_units&&!v.at_death_spawn.vehicles.empty())
    {
        // Units born at death keep fighting and soak part of the duel.
        const double each=kAfterlife*std::max(1,v.at_death_spawn.count)/v.at_death_spawn.vehicles.size();
        for(const auto id:v.at_death_spawn.vehicles)if(Valid(id,vehicles.size()))
        {
            f.allies.push_back({id,each});
            f.hp+=each*Positive(vehicles[id].energy);
        }
    }
    if(v.at_death_energy>0&&v.at_death_energy_radius>0)
        f.deathEnergy=v.at_death_energy*std::min(1.0,v.at_death_energy_radius/kDeathReach);
    for(const auto &buff:v.buffs)if(buff.valid)
    {
        f.invulnerable=f.invulnerable||buff.invulnerable;
        f.unseen=f.unseen||buff.invisible;
        if(buff.deflect_charges>0)
        {
            f.deflectRate+=buff.deflect_charges*1000.0/kEngagement+(buff.stacks_recharge_time>0?1000.0/buff.stacks_recharge_time:0.0);
            f.deflectMax=buff.deflect_max_energy>0?std::max(f.deflectMax,(double)buff.deflect_max_energy):f.deflectMax;
            f.deflectReflect=f.deflectReflect||buff.deflect_to_enemy;
        }
    }
    f.unseen=f.unseen||v.is_mimic;
    if(v.model_id!=BACT_TYPES_GUN&&v.airconst>0&&v.mass>0)
        f.speed=Positive(v.force/v.airconst*(1.0-std::exp(-2.0*v.airconst/v.mass))*
                         (0.8+0.4*Positive(v.maxrot)/(1.0+Positive(v.maxrot))))*
                (1.0-0.5*std::min(1.0,Positive(v.damaged_force_malus)));
    if(v.power>0&&v.power_radius_xyz.x>0&&v.power_radius_xyz.z>0)
        f.support+=v.power*std::sqrt(std::sqrt(v.power_radius_xyz.x*v.power_radius_xyz.z)/1200.0); // ellipse = circle of equal area
    f.support+=std::max(0,(int)v.radar-1)*25.0;
    return f;
}

Fighter BuildingFighter(const TBuildingProto &b,const std::vector<TVhclProto> &vehicles)
{
    Fighter f;f.valid=true;f.structure=true;
    f.hp=std::max(1.0,Positive(b.Energy));f.shield=std::min(100.0,Positive(b.shield));
    for(const auto &gun:b.Guns)
    {
        if(!gun.VhclID)break;
        if(Valid(gun.VhclID,vehicles.size()))f.allies.push_back({gun.VhclID,1.0});
    }
    f.support=Positive(b.Power)+std::max(0,b.radar-1)*25.0;
    return f;
}

// Everything one side throws at a target, before the target's own defenses.
struct Pressure
{
    double rounds=0,other=0;  // damage per second: deflectable rounds, beams/MGUN
    double hits=0;            // deflectable rounds per second that connect
    std::vector<std::pair<const TWeaponDebuffConfig *,double>> debuffs; // profile, applications per second
};

void Assess(const Fighter &f,const Fighter &target,const std::vector<Fighter> &all,int depth,double weight,Pressure &out)
{
    if(!f.valid||weight<=0)return;
    // Smart AI fires the best slot at each target; other modes rotate slots.
    size_t best=0;double bestDps=-1;
    for(size_t i=0;i<f.primary.size();++i)
    {
        const double d=AttackDps(f.primary[i],target.cls);
        if(d>bestDps){bestDps=d;best=i;}
    }
    auto add=[&](const Attack &a,double share) {
        share*=weight;
        if(share<=0)return;
        const double dps=AttackDps(a,target.cls)*share;
        const bool stopped=a.deflectable&&(target.deflectMax<=0||DirectEnergy(*a.payload)<=target.deflectMax);
        if(stopped){out.rounds+=dps;out.hits+=a.volleys*Hit(a,target.cls)*share;}
        else out.other+=dps;
        if(!a.weapon||target.structure)return;
        // The direct target carries debuff_id, else the blast debuff; the
        // delayed attachment rides on top.
        const double rate=a.volleys*Hit(a,target.cls)*share;
        const auto &p=*a.payload;
        if(p.debuff.valid)out.debuffs.push_back({&p.debuff,rate});
        else if(p.blast_debuff.valid)out.debuffs.push_back({&p.blast_debuff,rate});
        if(p.delay_time_debuff.valid)out.debuffs.push_back({&p.delay_time_debuff,rate});
    };
    for(size_t i=0;i<f.primary.size();++i)add(f.primary[i],f.smart?(i==best?1.0:0.0):1.0/f.primary.size());
    for(const auto &a:f.constant)add(a,1.0);
    if(depth<kMaxDepth)
        for(const auto &ally:f.allies)Assess(all[ally.first],target,all,depth+1,weight*ally.second,out);
}

// What a set of debuffs does to their target, averaged over the duel.
struct Affliction
{
    double shield=1;      // multiplier on the target shield
    double output=1;      // multiplier on the target's own damage
    double dot=0;         // share of the target destroyed per second by ticks (before shield)
    double conversion=0;  // targets converted per second by mind control
    std::vector<std::pair<int,double>> spawns; // units born when the target dies: id, weight
};

Affliction Afflict(const Pressure &p,const Fighter &target)
{
    Affliction a;
    if(target.structure)return a;
    const bool host=target.cls==VEHICLE_COMBAT_CLASS_ROBO;
    for(const auto &entry:p.debuffs)
    {
        const auto &d=*entry.first;
        if(host&&!d.allow_on_host_station)continue;
        const double duration=std::max(1,d.duration);
        const double covered=entry.second*duration/1000.0; // applications per duration
        const double up=std::min(1.0,covered);
        // Each re-hit adds a layer up to stacks; every malus is capped at -100%.
        const double layers=d.stack_max>0?std::max(1.0,std::min((double)d.stack_max,covered)):1.0;
        auto malus=[&](float m) { return 1.0-up*std::min(1.0,Positive(m)*layers); };
        a.shield*=malus(d.shield_malus);
        a.output*=malus(d.damage_malus)*malus(0.5f*(d.shot_time_malus+d.mgun_shot_time_malus));
        if(!host&&d.stun&&!d.stun_unit_fire)a.output*=1.0-up;
        if(!host&&d.mindcontrol){a.output*=1.0-up;a.conversion+=entry.second;}
        if(d.energy.defined&&d.energy.value>0)
        {
            const double tick=d.energy.percent?d.energy.value/100.0:d.energy.value/target.hp;
            a.dot+=up*tick*1000.0/std::max(1,d.tick_time>0?d.tick_time:1000);
        }
        if(!d.death_spawn.vehicles.empty())
            for(const auto id:d.death_spawn.vehicles)
                a.spawns.push_back({id,up*kAfterlife*std::max(1,d.death_spawn.count)/d.death_spawn.vehicles.size()});
    }
    return a;
}

// Share of the opponent destroyed per second, both ways, in one duel, and
// how much faster the rest of the army destroys that opponent while it
// carries this unit's debuffs (weaker shield, slower and weaker fire).
struct Exchange { double dealt=0,taken=0,assist=0; };

// allA and allB resolve each side's mounted guns and spawned units.
Exchange Duel(const Fighter &a,const Fighter &b,const std::vector<Fighter> &allA,const std::vector<Fighter> &allB)
{
    Pressure pa,pb;Assess(a,b,allA,0,1.0,pa);Assess(b,a,allB,0,1.0,pb);
    const auto onB=Afflict(pa,b),onA=Afflict(pb,a);
    // from's pressure on to; mine = debuffs carried by from, theirs = on to.
    auto rate=[&](const Fighter &from,const Fighter &to,const Pressure &p,const Affliction &mine,const Affliction &theirs,
                  const std::vector<Fighter> &all) {
        if(to.invulnerable)return 0.0;
        double rounds=p.rounds;
        if(to.deflectRate>0&&p.hits>0)rounds*=1.0-std::min(1.0,to.deflectRate/p.hits);
        double extra=0;
        for(const auto &spawn:theirs.spawns)
            if(Valid(spawn.first,all.size()))
            {
                Pressure born;Assess(all[spawn.first],to,all,1,spawn.second,born);
                extra+=born.rounds+born.other;
            }
        const double armor=(100.0-to.shield*theirs.shield)/100.0;
        double r=((rounds+p.other)*mine.output+extra)*armor/to.hp+theirs.dot*armor+theirs.conversion;
        if(to.unseen)r*=kFirstStrike;
        // A unit that dies with its strike destroys at most one target per approach.
        if(from.suicide)r=std::min(r,1000.0/kKamikazeApproach);
        return std::min(kInstantRate,Positive(r));
    };
    Exchange e;
    e.dealt=rate(a,b,pa,onA,onB,allA);
    e.taken=rate(b,a,pb,onB,onA,allB);
    // Deflected rounds hurled back hurt their shooter.
    auto reflected=[&](const Fighter &deflector,const Fighter &shooter,const Pressure &p,const Affliction &onShooter) {
        if(!deflector.deflectReflect||deflector.deflectRate<=0||p.hits<=0||shooter.invulnerable)return 0.0;
        return std::min(1.0,deflector.deflectRate/p.hits)*p.rounds*(100.0-shooter.shield*onShooter.shield)/100.0/shooter.hp;
    };
    const double backToA=reflected(b,a,pa,onA),backToB=reflected(a,b,pb,onB);
    e.taken+=backToA;e.dealt+=backToB;
    // An at-death blast hits the killer.
    if(a.deathEnergy>0&&!b.invulnerable)e.dealt+=e.taken*std::min(1.0,a.deathEnergy*(100.0-b.shield)/100.0/b.hp);
    if(b.deathEnergy>0&&!a.invulnerable)e.taken+=e.dealt*std::min(1.0,b.deathEnergy*(100.0-a.shield)/100.0/a.hp);
    e.taken+=a.selfDrain; // firing spends own energy
    if(!b.invulnerable&&b.shield<100.0)
        e.assist=(100.0-b.shield*onB.shield)/(100.0-b.shield)-1.0+(1.0-onB.output);
    return e;
}

double Percentile(std::vector<double> values,double p)
{
    if(values.empty())return 0;
    std::sort(values.begin(),values.end());
    const double at=p*(values.size()-1);
    const size_t i=(size_t)at;
    return i+1<values.size()?values[i]+(values[i+1]-values[i])*(at-i):values.back();
}

// Blocks show a position within the page, not a proportion: one extreme
// value never squeezes the others. Zero means none; equal values share a rank.
int RankBlocks(double value,const std::vector<double> &page,int none)
{
    if(!(value>0))return none;
    double below=0,equal=0,count=0;
    for(const double other:page)if(other>0)
    {
        ++count;
        if(other<value*(1-1e-9))++below;else if(other<=value*(1+1e-9))++equal;
    }
    const double rank=count>1?(below+(equal-1)*0.5)/(count-1):1.0;
    return std::max(1,std::min(10,1+(int)std::lround(9*rank)));
}

// Robust 0..1 position: the 5th-95th percentile band keeps one extreme
// modded prototype from compressing every ordinary unit.
double Unit(double value,double lo,double hi)
{
    if(hi<=lo)return value>=hi?1.0:0.0;
    return std::max(0.0,std::min(1.0,(value-lo)/(hi-lo)));
}

// Shots per minute of a vehicle and its mounted guns: best primary slot, MGUN and radial ring.
double TreeShots(int id,const std::vector<TVhclProto> &vehicles,const std::vector<TWeapProto> &weapons,const Overlay *o,std::set<int> &stack)
{
    if(!Valid(id,vehicles.size())||!stack.insert(id).second)return 0;
    const TVhclProto &v=vehicles[id];
    double own=0;
    auto slot=[&](int wid) {
        if(!Valid(wid,weapons.size())||weapons[wid].IsOrbiter())return;
        const double interval=Interval(weapons[wid]);
        if(interval>0)own=std::max(own,60000.0/interval);
    };
    slot(v.weapon);
    for(int wid:v.extra_weapons)if(wid>0)slot(wid);
    const bool hasMgun=v.mgun_set?Valid(v.mgun,weapons.size()):v.mgun_shot_time>0;
    if(hasMgun)own+=60000.0/std::max(1,v.mgun_shot_time>0?v.mgun_shot_time:weapons[v.mgun].shot_time);
    if(v.radial_shot_enable&&Valid(v.radial_shot_weapon,weapons.size()))
    {
        const double shots=std::max(1,v.radial_shot_shots);
        own+=shots*60000.0/std::max(1.0,std::max((double)v.radial_shot_interval,shots*Positive(v.radial_shot_sequence_delay)));
    }
    double total=own*Mult(o,id,Workshop::Stat::AttackSpeed);
    auto mounts=[&](const std::vector<TRoboGun> &guns) {
        for(const auto &gun:guns)if(gun.robo_gun_type>0)total+=TreeShots(gun.robo_gun_type,vehicles,weapons,o,stack);
    };
    mounts(v.unit_guns);if(v.RoboProto)mounts(v.RoboProto->guns);
    stack.erase(id);
    return total;
}

// Own radar plus one sector with the Workshop radar level; children keep their own.
// Every vehicle but guns and UFOs has a base radar of 1 (the prototype default); guns and UFOs show only an authored radar.
int VehicleRadar(int id,const std::vector<TVhclProto> &vehicles,const Overlay *o)
{
    const auto &v=vehicles[id];
    const bool baseRadar=v.model_id!=BACT_TYPES_GUN&&v.model_id!=BACT_TYPES_UFO;
    const int radar=(v.radar_defined||baseRadar)?std::max(0,(int)v.radar):0;
    return radar>0?radar+LevelsOf(o,id).Get(Workshop::Stat::Radar):0;
}

int BuildingRadar(int id,const TBuildingProto &b,const Overlay *o)
{
    const int radar=b.radar_defined?std::max(0,b.radar):0;
    return radar>0?radar+BuildingLevelsOf(o,id).radar:0;
}

// Energy of a vehicle and every mounted gun (repeated mounts count each time); radar = the highest.
double TreeEnergy(int id,const std::vector<TVhclProto> &vehicles,const Overlay *o,std::set<int> &stack,int &radar)
{
    if(!Valid(id,vehicles.size())||!stack.insert(id).second)return 0;
    const TVhclProto &v=vehicles[id];
    double total=Positive(v.energy)*Mult(o,id,Workshop::Stat::Energy);
    radar=std::max(radar,VehicleRadar(id,vehicles,o));
    auto mounts=[&](const std::vector<TRoboGun> &guns) {
        for(const auto &gun:guns)if(gun.robo_gun_type>0)total+=TreeEnergy(gun.robo_gun_type,vehicles,o,stack,radar);
    };
    mounts(v.unit_guns);if(v.RoboProto)mounts(v.RoboProto->guns);
    stack.erase(id);
    return total;
}

struct TreeStats { double energy=0,shots=0; int radar=0; };

// Energy (shown only when the element defines it), shots per minute and radar of a whole tree.
TreeStats StatsOf(const NC_STACK_ypaworld &world,int category,int id,const Overlay *o)
{
    TreeStats t;const auto &vehicles=world.GetVhclProtos();const auto &weapons=world.GetWeaponsProtos();
    std::set<int> stack;
    if(category==Vehicle)
    {
        const double energy=TreeEnergy(id,vehicles,o,stack,t.radar);
        t.energy=vehicles[id].energy_defined?energy:0.0;
        t.shots=TreeShots(id,vehicles,weapons,o,stack);
        return t;
    }
    const auto &b=world.GetBuildProtos()[id];
    t.radar=BuildingRadar(id,b,o);
    double energy=Positive(b.Energy)*Workshop::Multiplier(BuildingLevelsOf(o,id).energy);
    for(const auto &gun:b.Guns)
    {
        if(!gun.VhclID)break;
        energy+=TreeEnergy(gun.VhclID,vehicles,o,stack,t.radar);
        t.shots+=TreeShots(gun.VhclID,vehicles,weapons,o,stack);
    }
    t.energy=b.energy_defined?energy:0.0;
    return t;
}

// One tree: the element and its mounted children (Host guns, unit_guns, building Guns).
struct Tree { std::vector<int> children; };

Tree TreeOf(const NC_STACK_ypaworld &world,int category,int id)
{
    Tree t;const auto &vehicles=world.GetVhclProtos();std::set<int> visited;
    if(category==Vehicle){visited.insert(id);ChildIds(vehicles[id],vehicles,visited,t.children);}
    else for(const auto &gun:world.GetBuildProtos()[id].Guns)
    {
        if(!gun.VhclID)break;
        if(Valid(gun.VhclID,vehicles.size())&&visited.insert(gun.VhclID).second)
        {t.children.push_back(gun.VhclID);ChildIds(vehicles[gun.VhclID],vehicles,visited,t.children);}
    }
    return t;
}

// Workshop levels on a duel fighter: own weapons, energy, shield, speed and radar.
void UpgradeFighter(Fighter &f,const Workshop::VehicleLevels &l,int radar)
{
    using Workshop::Stat;
    const double attack=Workshop::Multiplier(l.Get(Stat::Attack)),cadence=Workshop::Multiplier(l.Get(Stat::AttackSpeed));
    for(auto *list:{&f.primary,&f.constant})for(auto &a:*list)
    {
        if(a.weapon){a.scale*=attack;a.volleys*=cadence;}
        else a.mgunDps*=attack*cadence;
    }
    if(l.Get(Stat::Energy))f.hp*=Workshop::Multiplier(l.Get(Stat::Energy));
    if(l.Get(Stat::Defense))f.shield=std::min(100,Workshop::ShieldValue((int)std::lround(f.shield),l.Get(Stat::Defense)));
    if(l.Get(Stat::Speed))f.speed*=Workshop::Multiplier(l.Get(Stat::Speed));
    if(l.Get(Stat::Radar)&&radar>0)f.support+=25.0;
}

void UpgradeStructure(Fighter &f,const Workshop::BuildingLevels &l,int radar)
{
    if(l.energy)f.hp*=Workshop::Multiplier(l.energy);
    if(l.defense)f.shield=std::min(100,Workshop::ShieldValue((int)std::lround(f.shield),l.defense));
    if(l.radar&&radar>0)f.support+=25.0;
}

struct Scored { double combat=0,support=0,dealt=0; std::array<double,4> quality{}; };

// Mean exchange against every catalog vehicle (and the buildings, for vehicles).
// row = this side's precomputed duels; own = the side's allies; base = opponents.
Scored Evaluate(const Fighter &f,bool vehicle,const std::vector<int> &opponents,const std::vector<Fighter> &own,
                const std::vector<Fighter> &base,const std::vector<Fighter> &structures,const std::vector<double> &army,
                const std::vector<Exchange> *row)
{
    // Mean share of an opponent destroyed per second (own fire plus the
    // assist its debuffs give the army) and of itself destroyed by them.
    // Plain means keep specialists (bombers, flak) from being zeroed by
    // the targets they cannot reach. AI job preferences are ignored.
    double dealt=0,taken=0;
    for(size_t j=0;j<opponents.size();++j)
    {
        const Exchange e=row?(*row)[j]:Duel(f,base[opponents[j]],own,base);
        dealt+=e.dealt+kTeam*army[j]*e.assist;
        taken+=e.taken;
    }
    dealt/=std::max<size_t>(1,opponents.size());taken/=std::max<size_t>(1,opponents.size());
    // Vehicles also duel the buildings: bombers earn their purpose and
    // armed stations threaten whoever flies over them.
    if(vehicle&&!structures.empty())
    {
        double razed=0,hit=0;
        for(const auto &b:structures){const auto e=Duel(f,b,own,base);razed+=e.dealt;hit+=e.taken;}
        dealt=(1-kStructureShare)*dealt+kStructureShare*razed/structures.size();
        taken=(1-kStructureShare)*taken+kStructureShare*hit/structures.size();
    }
    const double offense=std::log(std::max(kNeverRate,dealt)),defense=-std::log(std::max(kNeverRate,taken));
    Scored s;
    s.combat=offense+defense+(vehicle?kMobility*std::log1p(f.speed/20.0):0.0);
    s.support=f.support;s.dealt=dealt>kNeverRate?dealt:0.0;
    s.quality={{std::exp(offense),std::exp(defense),f.speed,f.support}};
    return s;
}

} // namespace

struct Catalog::Model
{
    std::vector<Fighter> fighters,structures;
    std::vector<double> army;
    double cLo=0,cHi=0,sLo=0,sHi=0;
    std::vector<double> finals[3];
};

void Catalog::Build(NC_STACK_ypaworld &world)
{
    for (auto &v : entries_) v.clear();
    for (auto &r : results_) r.clear();
    const auto &vehicles = world.GetVhclProtos(); const auto &buildings = world.GetBuildProtos();
    const auto &weapons = world.GetWeaponsProtos();
    for (size_t i = 0; i < vehicles.size(); ++i) if (EligibleVehicle(vehicles[i])) entries_[Vehicle].push_back(static_cast<int>(i));
    for (size_t i = 0; i < buildings.size(); ++i) if (EligibleBuilding(buildings[i])) entries_[Building].push_back(static_cast<int>(i));
    // One shared scale for Database and Workshop; costs are not strength attributes.
    std::vector<Fighter> fighters(vehicles.size());
    for(size_t i=0;i<vehicles.size();++i)if(vehicles[i].Index>=0)fighters[i]=VehicleFighter(vehicles[i],vehicles,weapons);
    std::vector<Fighter> structures;
    for(int id:entries_[Building])structures.push_back(BuildingFighter(buildings[id],vehicles));
    struct Pending { int category,id; double combat,support; std::array<double,4> quality; double attack,energy,shots,radar; };
    std::vector<Pending> cards;
    const auto &opponents=entries_[Vehicle];
    // Every card duels every vehicle once; the grid also gives each vehicle
    // the mean rate at which the army destroys it, for the assist term.
    std::vector<const Fighter *> sides;std::vector<std::pair<int,int>> ids;
    for(int id:opponents){sides.push_back(&fighters[id]);ids.push_back({Vehicle,id});}
    for(size_t i=0;i<structures.size();++i){sides.push_back(&structures[i]);ids.push_back({Building,entries_[Building][i]});}
    std::vector<std::vector<Exchange>> grid(sides.size(),std::vector<Exchange>(opponents.size()));
    std::vector<double> army(opponents.size(),0.0);
    for(size_t i=0;i<sides.size();++i)for(size_t j=0;j<opponents.size();++j)
    {
        grid[i][j]=Duel(*sides[i],fighters[opponents[j]],fighters,fighters);
        if(ids[i].first==Vehicle)army[j]+=grid[i][j].dealt/opponents.size();
    }
    for(size_t i=0;i<sides.size();++i)
    {
        const int category=ids[i].first,id=ids[i].second;
        const Scored s=Evaluate(*sides[i],category==Vehicle,opponents,fighters,fighters,structures,army,&grid[i]);
        // Energy, Attack Speed and Radar describe the whole tree (element and mounted guns).
        const TreeStats t=StatsOf(world,category,id,nullptr);
        cards.push_back({category,id,s.combat,s.support,s.quality,s.dealt,t.energy,t.shots,(double)t.radar});
    }
    std::vector<double> combat,support;
    for(const auto &c:cards){combat.push_back(c.combat);if(c.support>0)support.push_back(std::log1p(c.support));}
    const double cLo=Percentile(combat,0.05),cHi=Percentile(combat,0.95);
    const double sLo=Percentile(support,0.05),sHi=Percentile(support,0.95);
    std::vector<double> finals;
    for(const auto &c:cards)
    {
        const double a=Unit(c.combat,cLo,cHi),s=c.support>0?kSupportCap*Unit(std::log1p(c.support),sLo,sHi):0.0;
        // Fighting and support are alternative roles; doing both earns a bonus.
        finals.push_back(std::max(a,s)+0.2*std::min(a,s));
    }
    // Every bar ranks its own page (Units, Buildings), so the whole 1..10
    // range is used. Attack is the duel offense (cadence, debuffs, ticks,
    // chains, assist), never the raw energy of one shot.
    auto model=std::make_shared<Model>();
    for(int category:{Vehicle,Building})
    {
        std::vector<double> score,attack,energy,speed,shots,radar;
        for(size_t i=0;i<cards.size();++i)if(cards[i].category==category)
        {
            score.push_back(finals[i]);attack.push_back(cards[i].attack);
            energy.push_back(cards[i].energy);speed.push_back(cards[i].quality[2]);
            shots.push_back(cards[i].shots);radar.push_back(cards[i].radar);
        }
        for(size_t i=0;i<cards.size();++i)if(cards[i].category==category)
        {
            Result r;r.quality=cards[i].quality;
            r.score=RankBlocks(finals[i],score,1);
            r.blocks={{RankBlocks(cards[i].attack,attack,0),RankBlocks(cards[i].energy,energy,0),
                       RankBlocks(cards[i].quality[2],speed,0),RankBlocks(cards[i].shots,shots,0),RankBlocks(cards[i].radar,radar,0)}};
            results_[category][cards[i].id]=r;
        }
        model->finals[category]=score;
    }
    model->fighters=std::move(fighters);model->structures=std::move(structures);model->army=std::move(army);
    model->cLo=cLo;model->cHi=cHi;model->sLo=sLo;model->sHi=sHi;
    model_=model;
}

const std::vector<int> &Catalog::Entries(int category) const { static const std::vector<int> empty; return category >= Vehicle && category <= Building ? entries_[category] : empty; }

int Catalog::BaseScore(int category, int id) const
{
    if(category<Vehicle||category>Building)return 1;
    const auto found=results_[category].find(id);
    return found!=results_[category].end()?found->second.score:1;
}

Card Catalog::Describe(const NC_STACK_ypaworld &world, int category, int id, const Overlay *overlay) const
{
    using Workshop::Stat;
    Card card=RawCard(world,category,id);
    if(!card.valid)return card;
    card.score=1;
    const auto &vehicles=world.GetVhclProtos();const auto &weapons=world.GetWeaponsProtos();
    // Tree values (element and mounted guns), with the Workshop levels when an overlay is given.
    const TreeStats t=StatsOf(world,category,id,overlay);
    const Tree tree=TreeOf(world,category,id);
    // Highest level among the tree members that feed a stat; Defense and Speed are the element's own.
    auto treeLevel=[&](Stat s) {
        int level=category==Vehicle?LevelsOf(overlay,id).Get(s):BuildingLevelsOf(overlay,id).Get(s);
        for(int child:tree.children)level=std::max(level,LevelsOf(overlay,child).Get(s));
        return level;
    };
    auto ownLevel=[&](Stat s) { return category==Vehicle?LevelsOf(overlay,id).Get(s):BuildingLevelsOf(overlay,id).Get(s); };
    for(auto &rating:card.ratings)switch(rating.kind)
    {
    case Metric::Attack:
        if(category==Vehicle){std::set<int> stack;rating.value=AttackForVehicle(id,vehicles,weapons,stack,overlay);}
        else
        {
            double attack=0;
            for(const auto &gun:world.GetBuildProtos()[id].Guns)
            {if(!gun.VhclID)break;std::set<int> stack;attack+=AttackForVehicle(gun.VhclID,vehicles,weapons,stack,overlay);}
            rating.value=attack;
        }
        rating.upgraded=treeLevel(Stat::Attack);break;
    case Metric::Defense:
        rating.upgraded=ownLevel(Stat::Defense);
        rating.value=Workshop::ShieldValue((int)rating.value,rating.upgraded);break;
    case Metric::Health:rating.value=std::round(t.energy);rating.upgraded=treeLevel(Stat::Energy);break;
    case Metric::Speed:rating.upgraded=ownLevel(Stat::Speed);rating.value=std::round(rating.value*Workshop::Multiplier(rating.upgraded));break;
    case Metric::PowerProduction:
        rating.upgraded=0;break;
    default:break;
    }
    // Attack Speed is always shown (empty when unarmed); Radar only above 0.
    AddRating(card,Metric::AttackSpeed,std::round(t.shots*100.0)/100.0,-2);
    card.ratings.back().upgraded=treeLevel(Stat::AttackSpeed);
    AddRating(card,Metric::Radar,t.radar,-2);card.ratings.back().upgraded=treeLevel(Stat::Radar);
    // Fixed order, shared by Database and Workshop. Buildings show only their own stats.
    {
        const std::vector<Metric> order=category==Vehicle?
            std::vector<Metric>{Metric::Attack,Metric::AttackSpeed,Metric::Speed,Metric::Defense,Metric::Health,Metric::Radar}:
            std::vector<Metric>{Metric::Attack,Metric::AttackSpeed,Metric::Defense,Metric::Health,Metric::PowerProduction,Metric::Radar};
        std::vector<Rating> sorted;
        for(Metric kind:order)for(const auto &rating:card.ratings)if(rating.kind==kind){sorted.push_back(rating);break;}
        card.ratings=sorted;
    }
    const auto found=results_[category].find(id);
    if(found!=results_[category].end())
    {
        card.quality=found->second.quality;card.score=found->second.score;
        for(auto &rating:card.ratings)
        {
            const int slot=rating.kind==Metric::Attack?0:rating.kind==Metric::Health?1:rating.kind==Metric::Speed?2:
                           rating.kind==Metric::AttackSpeed?3:rating.kind==Metric::Radar?4:-1;
            if(slot>=0)rating.blocks=found->second.blocks[slot];
        }
    }
    for(auto &rating:card.ratings)
        rating.upgraded=rating.value>0?std::max(0,std::min(rating.upgraded,10-std::max(0,rating.blocks))):0;
    if(!overlay||!model_)return card;
    // Upgraded score: the same duels with the levels applied to this tree, ranked on the base page.
    const Model &m=*model_;
    std::vector<Fighter> own=m.fighters;
    for(const auto &e:overlay->vehicles)if(Valid(e.first,own.size())&&own[e.first].valid)
        UpgradeFighter(own[e.first],e.second,VehicleRadar(e.first,vehicles,nullptr));
    Fighter self;
    if(category==Vehicle){if(!Valid(id,own.size())||!own[id].valid)return card;self=own[id];}
    else
    {
        const auto &list=entries_[Building];const auto at=std::find(list.begin(),list.end(),id);
        if(at==list.end()||(size_t)(at-list.begin())>=m.structures.size())return card;
        self=m.structures[at-list.begin()];
        UpgradeStructure(self,BuildingLevelsOf(overlay,id),BuildingRadar(id,world.GetBuildProtos()[id],nullptr));
    }
    const Scored s=Evaluate(self,category==Vehicle,entries_[Vehicle],own,m.fighters,m.structures,m.army,nullptr);
    const double a=Unit(s.combat,m.cLo,m.cHi),sup=s.support>0?kSupportCap*Unit(std::log1p(s.support),m.sLo,m.sHi):0.0;
    const int upgraded=RankBlocks(std::max(a,sup)+0.2*std::min(a,sup),m.finals[category],1);
    card.scoreUpgraded=std::max(0,upgraded-card.score);
    return card;
}

}}
