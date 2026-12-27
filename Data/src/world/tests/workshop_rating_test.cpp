// Standalone regression test: no renderer or original game data needed.
#include "world/workshop_rating.h"
#include <cmath>
#include <cstdio>
#include <limits>
using namespace World::Database::StaticRating;
using Workshop::Stat;
int main()
{
    int checks=0, failures=0;
    auto check=[&](bool ok,const char *label){++checks;if(!ok){++failures;std::printf("FAIL %s\n",label);}};
    auto near=[](double a,double b){return std::abs(a-b)<1e-6;};
    Model m; m.units.resize(12);m.weapons.resize(9);m.buildings.resize(5);
    for(auto &u:m.units){u.valid=true;u.hp=20000;u.shield=50;}
    for(auto &w:m.weapons){w.valid=true;w.interval=1;w.reach.fill(1);w.direct=5000;w.baseDamage=5000;}
    auto &u=m.units[1];u.primary={{1,1}};u.mobile=true;u.force=10000;u.mass=100;u.drag=100;u.turn=1;u.radar=3;
    auto base=m.Vehicle(1);auto ratings=Rate(base);
    check(near(base.damage[Tank],5000)&&near(ratings[Offense],5),"reference DPS maps to 5");
    check(near(base.durability,40000)&&near(ratings[Defense],5),"shield-adjusted HP maps to 5");
    m.weapons[1].directPush = 150;
    m.weapons[1].blastPush = 100;
    m.weapons[1].blastPushCoverage = .1;
    u.pushResistance = .5;
    const auto knockback = m.Vehicle(1);
    check(knockback.control > 0 && near(knockback.damage[Tank], base.damage[Tank]),
          "configured push adds control without adding damage");
    check(knockback.durability > base.durability && Score(Rate(knockback)) > Score(ratings),
          "resistance and displacement contribute to the Workshop and Database score");
    m.weapons[1].directPush = m.weapons[1].blastPush = m.weapons[1].blastPushCoverage = 0;
    u.pushResistance = 0;
    check(near(ratings[Radar],5)&&ratings[Power]==0,"radar is not power");
    Workshop::VehicleLevels l;l.Set(Stat::Attack,1);l.Set(Stat::Defense,1);l.Set(Stat::Speed,1);l.Set(Stat::Radar,1);
    auto up=Rate(m.Vehicle(1,l));
    for(auto a:{Offense,Defense,Mobility,Radar})check(up[a]>ratings[a],"real upgraded rating increases");
    check(Score(up)>Score(ratings),"score recomputed after upgrade");
    u.verticalForceMult = 1.5;
    const auto vertical = m.Vehicle(1);
    check(near(vertical.speed, base.speed) && vertical.acceleration > base.acceleration &&
          Rate(vertical)[Mobility] > ratings[Mobility], "vertical response improves agility at the same top speed");
    u.verticalForceMult = 1;
    u.primary.push_back({2,1});check(near(m.Vehicle(1).damage[Tank],5000),"alternative slots are not simultaneous");
    m.weapons[2].direct=10000;m.weapons[2].reach[Heli]=0;u.smart=true;check(near(m.Vehicle(1).damage[Tank],10000),"smart weapon selection uses intrinsic damage");check(near(m.Vehicle(1).damage[Heli],5000),"smart selection still respects physical reach");u.smart=false;u.primary.resize(1);
    m.units[2].primary={{1,1}};u.mounts={{2,false},{2,false}};
    check(near(m.Vehicle(1).damage[Tank],15000),"two independent mounts count twice");
    check(near(m.Vehicle(1).durability,40000),"ordinary mounts do not add carrier HP");
    u.mounts[0].protects=true;check(near(m.Vehicle(1).durability,80000),"protective mount adds durability");u.mounts.clear();
    m.units[3].primary={{3,10}};m.weapons[3].suicide=true;m.weapons[3].direct=80000;m.weapons[3].interval=.001;
    check(near(m.Vehicle(3).damage[Tank],10000),"kamikaze is one strike, not repeated magazine");
    m.weapons[3].interval=100;check(near(m.Vehicle(3).damage[Tank],10000),"kamikaze ignores recurring reload");
    m.weapons[4].direct=0;m.weapons[4].effects={{4,5,1,1000,1,1,false}};m.units[4].primary={{4,1}};
    auto debuff=m.Vehicle(4);check(debuff.control>0&&debuff.control<1,"pure debuffer has control rating");
    check(near(debuff.damage[Tank],1000)&&debuff.damage[Host]==0,"DOT and Host immunity are respected");
    m.units[5].mounts={{4,false},{4,false}};auto duplicate=m.Vehicle(5);
    check(near(duplicate.damage[Tank],debuff.damage[Tank])&&near(duplicate.control,debuff.control),"same nonstacking profile cannot multiply DOT or uptime");
    Status armorBreak;
    armorBreak.id = 1;
    armorBreak.duration = .5;
    armorBreak.shieldMalus = .20;
    armorBreak.hostAllowed = false;
    m.weapons[1].effects.push_back(armorBreak);
    const auto partial = m.Vehicle(1);
    check(near(partial.damage[Tank], 5500) && near(partial.damage[Host], base.damage[Host]),
          "shield reduction increases offense with uptime and respects Host immunity");
    check(near(partial.control, base.control) && Score(Rate(partial)) > Score(ratings),
          "shield-only debuff contributes to score through offense");
    m.weapons[1].effects.front().duration = 9;
    check(near(m.Vehicle(1).damage[Tank], 6000), "frequent shield breaks reach full uptime");
    m.weapons[1].effects.front().stacks = 2;
    check(near(m.Vehicle(1).damage[Tank], 7000), "shield malus stacks up to its configured limit");
    m.weapons[1].effects.clear();
    m.units[6].spawn={2};m.units[6].spawnCount=1;m.units[6].spawnCap=3;m.units[6].spawnInterval=5;
    auto carrier=m.Vehicle(6);check(carrier.damage[Tank]>0&&!carrier.attackUpgradeable,"carrier gets child contribution without fake parent attack upgrade");
    check(near(m.Vehicle(6,l).damage[Tank],carrier.damage[Tank]),"spawned allies are independently upgraded");
    m.units[6].spawn={6};check(near(m.Vehicle(6).damage[Tank],0),"cyclic summons terminate");
    m.units[7].primary={{5,1}};m.weapons[5].cluster=1;m.weapons[5].clusterCount=3;m.weapons[5].clusterReplacesParent=true;
    check(near(m.Vehicle(7).damage[Tank],10000),"timed cluster replaces parent with bounded splash contribution");
    m.weapons[5].cluster=5;
    check(near(m.Vehicle(7).damage[Tank],10000),"zero generations still permits the root split, child retains damage");
    m.weapons[5].clusterGenerations=1;
    check(near(m.Vehicle(7).damage[Tank],10000),"self-referencing timed cluster with one generation retains leaf damage");
    m.weapons[5].clusterGenerations=2;
    check(near(m.Vehicle(7).damage[Tank],20000),"self-referencing timed cluster with two generations");
    m.weapons[5].clusterReplacesParent=false;
    check(near(m.Vehicle(7).damage[Tank],35000),"impact cluster retains direct damage at each generation");
    m.weapons[5].clusterReplacesParent=true;
    m.weapons[5].cluster=99;
    check(near(m.Vehicle(7).damage[Tank],5000),"invalid child leaves parent attack intact");
    m.weapons[5].cluster=1;m.weapons[1].cluster=5;m.weapons[1].clusterCount=3;m.weapons[1].clusterGenerations=2;m.weapons[1].clusterReplacesParent=true;
    check(near(m.Vehicle(7).damage[Tank],20000),"two-prototype loop uses generation limit not visited ID");
    m.weapons[5].clusterGenerations=0;
    check(near(m.Vehicle(7).damage[Tank],10000),"legacy root locks child even if child permits more generations");
    m.weapons[1].cluster=-1;
    m.weapons[5].clusterRetargets=true;
    check(near(m.Vehicle(7).damage[Tank],12500),"independently targeting cluster children have higher expected useful share");
    m.weapons[5].clusterRetargets=false;m.weapons[5].cluster=5;m.weapons[5].clusterGenerations=1;
    m.weapons[5].direct=0;m.weapons[5].effects={{21,5,1,1000,1,1,false}};
    check(m.Vehicle(7).control>0&&m.Vehicle(7).damage[Tank]>0,"terminal cluster debuff not discarded");
    m.weapons[5].direct=5000;m.weapons[5].effects.clear();
    m.weapons[5].clusterGenerations=1000000;
    check(std::isfinite(m.Vehicle(7).damage[Tank])&&m.Vehicle(7).damage[Tank]>0,"huge generation limit bounded without zeroing payload");
    m.weapons[5].clusterGenerations=1;
    check(m.Vehicle(7,l).damage[Tank]>m.Vehicle(7).damage[Tank],"cluster payload upgrades affect real capability");
    m.units[8].primary={{6,1}};m.weapons[6].burstShots=2;m.weapons[6].burstDelay=3;
    check(near(m.Vehicle(8).damage[Tank],2500),"burst interval includes cooldown");
    m.units[9].primary={{7,1}};m.weapons[7].laser=true;m.weapons[7].laserIncrement=1000;
    check(near(m.Vehicle(9).damage[Tank],7000),"progressive laser damage averaged over ticks");
    m.weapons[7].laserCap=6000;
    check(near(m.Vehicle(9).damage[Tank],5800),"laser cap applied per tick before averaging");
    m.weapons[7].baseDamage=0;m.weapons[7].direct=0;m.weapons[7].laserCap=2000;
    check(near(m.Vehicle(9).damage[Tank],1400),"zero initial laser damage can ramp up without class scaling");
    m.weapons[7].baseDamage=5000;m.weapons[7].direct=5000;m.weapons[7].laserCap=0;
    m.units[10].orbiterWeapon=8;m.units[10].orbiterCount=2;m.units[10].orbiterStrikes=3;m.units[10].orbiterInterval=10;m.units[10].orbiterMultiplier=1;
    check(near(m.Vehicle(10).damage[Tank],6000),"multi-strike orbiters count entry and exit hits");
    m.units[10].orbiterStrikeMin=1;m.units[10].orbiterStrikeMax=2;
    check(near(m.Vehicle(10).damage[Tank],2500),"orbiter random range averages single and double impact modes");
    m.units[10].orbiterLaunchInterval=10;
    check(near(m.Vehicle(10).damage[Tank],1250),"one-by-one launch cadence limits total sorties");
    m.units[10].orbiterLaunchInterval=0;m.units[10].orbiterStrikeMin=3;m.units[10].orbiterStrikeMax=3;
    m.weapons[8].splash=1000;
    check(near(m.Vehicle(10).damage[Tank],6200),"orbiter blast counts once per sortie, not once per pass");
    m.weapons[8].splash=0;
    m.units[10].orbiterMultiplier=2;
    check(near(m.Vehicle(10).damage[Tank],14000),"orbiter cascade advances per pass, not per hit");
    m.units[10].orbiterMultiplier=1;
    m.buildings[1].valid=true;m.buildings[1].power=64;
    auto power=Rate(m.Building(1));check(power[Power]==5&&power[Offense]==0&&power[Defense]<0,"pure generator has independent power, no invented gun HP");
    check(Score(power)>4,"generator earns useful specialist score");
    Workshop::BuildingLevels bl;bl.Set(Stat::Radar,1);
    check(Rate(m.Building(1,bl))[Power]>power[Power],"station upgrade changes power");
    m.buildings[2].valid=true;m.buildings[2].mounts={{2,false},{2,false}};
    check(near(m.Building(2).damage[Tank],10000)&&near(m.Building(2).durability,80000),"building sums actual mounted armament and HP");
    check(m.Building(2).power==0,"turrets do not inflate power");
    m.units[1].mounts={{2,false,true}};
    std::map<int,Workshop::VehicleLevels> personal; personal[2].Set(Stat::Attack,1);
    check(m.Vehicle(1,{},&personal).damage[Tank] > m.Vehicle(1).damage[Tank], "personal host gun levels increase host offense");
    m.units[1].mounts[0].hostGun=false;
    check(near(m.Vehicle(1,{},&personal).damage[Tank],m.Vehicle(1).damage[Tank]), "ordinary mounted guns retain inherited upgrades only");
    m.units[1].mounts.clear();
    auto plain=m.Vehicle(1).durability; m.units[1].deflectCharges=6; m.units[1].deflectThreshold=10000;
    m.units[1].deflectRecharge=4.5;
    check(m.Vehicle(1).durability>plain&&m.Vehicle(1).durability<=plain*1.25, "conditional deflect has bounded hull contribution");
    m.units[1].deflectThreshold=1;
    check(near(m.Vehicle(1).durability,plain), "over-threshold projectile roster cannot be deflected");
    m.units[1].deflectThreshold=10000;
    auto noReturn=m.Vehicle(1);
    m.units[1].deflectReturns=true;m.units[1].deflectWeapon=2;
    check(m.Vehicle(1).damage[Tank]>noReturn.damage[Tank],"deflect replacement weapon contributes conditional offense");
    m.units[1].deflectThreshold=1;
    check(near(m.Vehicle(1).damage[Tank],noReturn.damage[Tank]),"no eligible incoming projectile means no reflected offense");
    m.units[1].deflectCharges=0;m.units[1].deflectReturns=false;m.units[1].deflectWeapon=-1;
    auto noDodge=m.Vehicle(1).durability;m.units[1].dodgeChance=.25;
    check(m.Vehicle(1).durability>noDodge&&near(m.Vehicle(1).durability,noDodge/(1.0-0.6*.25)),
          "dodge chance raises effective durability");
    m.units[1].dodgeChance=0;
    m.units[1].damagedFraction=.5;m.units[1].damagedPrimary=.5;
    check(near(m.Vehicle(1).damage[Tank],3750),"damaged primary fire rate weighted by threshold");
    m.units[1].damagedFraction=0;
    m.weapons[1].energyCost=.1;
    const double highShield=m.Vehicle(1).damage[Tank];m.units[1].shield=0;
    check(near(highShield,2500)&&near(m.Vehicle(1).damage[Tank],highShield),"self firing expenditure bypasses shield");
    m.units[1].shield=50;m.weapons[1].energyCost=0;
    m.weapons[4].effects[0].deathSpawn={4};m.weapons[4].effects[0].deathCount=1;
    auto infection=m.Vehicle(4);
    check(infection.damage[Tank]>debuff.damage[Tank]&&std::isfinite(infection.damage[Tank]),"self-replicating infection credits one bounded offspring generation");
    m.weapons[4].effects[0].deathSpawn={999};
    check(near(m.Vehicle(4).damage[Tank],debuff.damage[Tank]),"invalid infection offspring has no contribution");
    m.weapons[4].effects[0].deathSpawn.clear();
    const auto fixed=Score(Rate(m.Vehicle(1)));m.units[11].hp=1e12; m.units[11].primary={{1,100}};
    check(near(Score(Rate(m.Vehicle(1))),fixed),"unrelated roster outlier cannot change base score");
    check(Workshop::UpgradeCost(-1,false,0,0,1)==1,"automatic upgrades cost at least one Plasma");
    check(Workshop::PowerValue(1,1)==2&&Workshop::PowerValue(1,3)==4,"low power increases at each level");
    check(Workshop::UpgradeCost(-1,false,100,4,.5)==200,"global half-price multiplier");
    check(Full(10)&&Full(9.9)&&!Full(9.4)&&Visible(5.04)==5&&Visible(7.9)==8,"integer display and cap agree");
    // The old fixed 20k DPS ceiling saturated strong rosters. Refit from positive
    // baseline samples and keep calibration independent of purchased levels.
    std::vector<Raw> roster;
    for(int i=1;i<=100;++i){Raw r;r.damage.fill(i*20000.0);r.hasDefense=true;r.durability=i*10000.0;roster.push_back(r);}
    auto scale=Scale::Fit(roster);
    int full=0;int last=0;
    for(const auto &r:roster){int v=Blocks(scale.Rate(r)[Offense]);full+=v==10;check(v>=last,"adaptive offense is monotonic");last=v;}
    check(full<=5&&Blocks(scale.Rate(roster[49])[Offense])==5,"large values no longer saturate offense");
    check(Blocks(scale.Rate(roster[89])[Offense])==8,"strong percentile maps to eight");
    std::vector<Raw> defenseRoster;
    for(int i=1;i<=100;++i){Raw r;r.hasDefense=true;r.fieldDefense=true;r.durability=i*10000.0;defenseRoster.push_back(r);}
    auto defenseScale=Scale::Fit(defenseRoster);
    for(int i=0;i<50;++i){Raw r;r.hasDefense=true;r.durability=1e10;defenseRoster.push_back(r);}
    auto withFortresses=Scale::Fit(defenseRoster);
    check(near(defenseScale.Rate(defenseRoster[49])[Defense],withFortresses.Rate(defenseRoster[49])[Defense]),"host/building pools do not skew field durability");
    check(Blocks(withFortresses.Rate(defenseRoster[79])[Defense])==7,"strong field armor scores seven, leaving headroom for elite armor");
    check(Blocks(withFortresses.Rate(defenseRoster[95])[Defense])>=9,"top field armor reaches elite tier");
    auto withOutlier=roster;Raw outlier;outlier.damage.fill(1e14);withOutlier.push_back(outlier);
    auto updated=Scale::Fit(withOutlier);
    check(std::abs(updated.Rate(roster[49])[Offense]-scale.Rate(roster[49])[Offense])<.25,"single extreme unit does not collapse median");
    check(Blocks(updated.Rate(outlier)[Offense])==10,"new extreme unit has exceptional rating");
    auto withZeros=roster;withZeros.resize(200);auto noPollution=Scale::Fit(withZeros);
    check(near(noPollution.Rate(roster[49])[Offense],scale.Rate(roster[49])[Offense]),"unarmed units do not dilute offense scale");
    auto doubled=roster;for(auto &r:doubled)for(auto &d:r.damage)d*=2;auto doubledScale=Scale::Fit(doubled);
    check(near(doubledScale.Rate(doubled[49])[Offense],scale.Rate(roster[49])[Offense]),"rebalance of entire roster adapts scale");
    std::vector<Raw> tied(40,roster[49]);auto tieScale=Scale::Fit(tied);
    check(Blocks(tieScale.Rate(tied[0])[Offense])==5,"identical units remain tied and do not saturate");
    std::array<std::vector<Raw>,AxisCount> steps;
    Raw r=roster[49];const int baseBlock=Blocks(scale.Rate(r)[Offense]);
    for(int i=1;i<=3;++i){auto next=r;next.damage.fill(r.damage[Tank]*(1+.001*i));steps[Offense].push_back(next);auto display=Progress(scale,r,steps);check(display[Offense]==baseBlock+i,"every purchased improvement gains exactly one block");check(display[Defense]==Blocks(scale.Rate(r)[Defense]),"unrelated axis unchanged");}
    steps[Offense].push_back(steps[Offense].back());check(Progress(scale,r,steps)[Offense]==baseBlock+3,"unchanged raw capability gains no block");
    Raw strong=outlier;strong.damage.fill(updated.anchors[Offense].elite);std::array<std::vector<Raw>,AxisCount> strongSteps;
    for(int i=1;i<=3;++i){Raw next=strong;next.damage.fill(strong.damage[Tank]*(1+i));strongSteps[Offense].push_back(next);}
    check(Blocks(updated.Rate(strong)[Offense])==9&&Progress(updated,strong,strongSteps)[Offense]==10,"one block at nine and hard cap thereafter");
    std::vector<Raw> moving;
    for(int i=1;i<=50;++i){Raw a;a.mobile=true;a.speed=10+i*2;a.acceleration=10+i;a.turnRate=.25+i*.04;a.mobility=a.speed;moving.push_back(a);}
    Raw agile=moving[24];agile.turnRate=5;auto moveScale=Scale::Fit(moving);
    check(moveScale.Rate(agile)[Mobility]>moveScale.Rate(moving[24])[Mobility]+1,"turn rate contributes independently to agility");
    Raw inert;check(moveScale.Rate(inert)[Mobility]<0,"immobile entries do not gain agility");
    for(int id=1;id<12;++id)for(int level=0;level<=3;++level){Workshop::VehicleLevels v;for(auto stat:{Stat::Attack,Stat::Defense,Stat::Speed,Stat::Radar})v.Set(stat,level);auto r=Rate(m.Vehicle(id,v));for(double value:r)check(std::isfinite(value)&&value>=-1&&value<=10,"finite bounded rating");check(std::isfinite(Score(r))&&Score(r)>=0&&Score(r)<=10,"finite bounded score");}
    m.units[11].primary.clear();m.units[11].radialWeapon=1;m.units[11].radialCount=10;m.units[11].radialInterval=1;m.units[11].radialAtDeath=true;
    check(near(m.Vehicle(11).damage[Tank],2500),"death-triggered radial burst occurs once in reference window");
    m.units[11].radialInterval=.01;check(near(m.Vehicle(11).damage[Tank],2500),"death burst does not scale with repeat interval");
    std::printf("workshop_rating_test: %d checks, %d failures\n",checks,failures);return failures?1:0;
}
