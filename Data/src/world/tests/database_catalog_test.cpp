#include "game/yw.h"
#include "game/yw_game_ui_internal.h"
#include "world/database_catalog.h"
#include "../parsers.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <functional>

#undef main
namespace {
int checks = 0, failures = 0;
void Check(bool ok, const char *label) { ++checks; if (!ok) { ++failures; std::printf("FAIL %s\n", label); } }
struct WorldProbe : NC_STACK_ypaworld {
    WorldProbe() { _vhclProtos.resize(8); _weaponProtos.resize(8); _buildProtos.resize(8); _roboProtos.resize(1); }
};
bool Parse(WorldProbe &world, Engine::StringList lines, int category) {
    ScriptParser::HandlersList handlers;
    if (category == World::Database::Vehicle) handlers.push_back(new World::Parsers::VhclProtoParser(&world));
    else if (category == World::Database::Building) handlers.push_back(new World::Parsers::BuildProtoParser(&world));
    else handlers.push_back(new World::Parsers::WeaponProtoParser(&world));
    return ScriptParser::ParseStringList(lines, handlers, 0);
}
const World::Database::Rating *Rating(const World::Database::Card &c, World::Database::Metric m) {
    const auto it = std::find_if(c.ratings.begin(), c.ratings.end(), [m](const auto &r) { return r.kind == m; });
    return it == c.ratings.end() ? nullptr : &*it;
}
void TestAuthoredParserFields() {
    WorldProbe w;
    Check(Parse(w, {"new_vehicle 1", "model = tank", "vehicle_description = Heavy probe", "purchase_cost = 12345", "shield = 16", "energy = 900", "radar = 4", "type_icon = A", "end"}, World::Database::Vehicle), "vehicle metadata parses");
    const auto &v = w._vhclProtos[1];
    Check(v.script_class == "tank" && v.description == "Heavy probe", "vehicle class and description persist");
    Check(v.purchase_cost == 12345 && v.shield_defined && v.energy_defined && v.radar_defined && v.type_icon_defined, "vehicle authored flags persist");
    Check(w._vhclProtos[1].map_direction, "map_direction defaults to yes");
    Check(Parse(w, {"new_vehicle 5", "model = tank", "map_direction = no", "end"}, World::Database::Vehicle) && !w._vhclProtos[5].map_direction, "map_direction = no parses");
    Check(Parse(w, {"new_building 2", "model = building", "building_description = Relay", "energy = 77", "type_icon = B", "end"}, World::Database::Building), "building metadata parses");
    Check(w._buildProtos[2].script_class == "building" && w._buildProtos[2].description == "Relay" && w._buildProtos[2].energy_defined, "building metadata persists");
    Check(!w._vhclProtos[1].upgrade_cost_defined && w._vhclProtos[1].upgrade_cost == -1 && w._buildProtos[2].max_placements == 0, "upgrade fields default to formula and no limit");
    Check(Parse(w, {"modify_vehicle 1", "upgrade_cost = 250", "end"}, 0) && w._vhclProtos[1].upgrade_cost == 250 && w._vhclProtos[1].upgrade_cost_defined, "vehicle upgrade_cost parses");
    Check(Parse(w, {"modify_vehicle 1", "upgrade_cost = -4", "end"}, 0) && !w._vhclProtos[1].upgrade_cost_defined, "negative upgrade_cost falls back to the formula");
    Check(Parse(w, {"modify_vehicle 1", "upgrade_cost = 0", "end"}, 0) && w._vhclProtos[1].upgrade_cost == 0 && w._vhclProtos[1].upgrade_cost_defined, "zero upgrade_cost is free");
    Check(Parse(w, {"new_building 2", "model = building", "upgrade_cost = 250", "max_placements = 3", "end"}, World::Database::Building) &&
          w._buildProtos[2].upgrade_cost == 250 && w._buildProtos[2].upgrade_cost_defined && w._buildProtos[2].max_placements == 3, "building upgrade fields parse");
    Check(Parse(w, {"new_building 2", "model = building", "upgrade_cost = bad", "max_placements = -2", "end"}, World::Database::Building) &&
          !w._buildProtos[2].upgrade_cost_defined && w._buildProtos[2].max_placements == 0, "invalid building upgrade fields fall back");
}
void TestCatalogEligibilityAndRatings() {
    WorldProbe w;
    auto &v = w._vhclProtos[1]; v.Index = 1; v.name = "Tank"; v.type_icon = 'A'; v.type_icon_defined = true; v.description = "desc"; v.script_class = "tank"; v.purchase_cost = 50; v.energy = 900; v.energy_defined = true; v.shield = 16; v.shield_defined = true; v.force = 10; v.airconst = 2; v.mass = 5; v.maxrot = 1; v.weapon = 1;
    auto &w1 = w._weaponProtos[1]; w1.energy = 100;
    auto &w2 = w._weaponProtos[2]; w2.energy = 25;
    v.extra_weapons[0] = 2;
    auto &hidden = w._vhclProtos[2]; hidden.Index = 2; hidden.type_icon = 'I'; hidden.type_icon_defined = true;
    auto &b = w._buildProtos[3]; b.Index = 3; b.TypeIcon = 'B'; b.type_icon_defined = true; b.Name = "Base"; b.Energy = 80; b.energy_defined = true;
    World::TBuildingProto::TGun gun; gun.VhclID = 1; b.Guns.push_back(gun); b.Guns.push_back(gun);
    World::Database::Catalog catalog; catalog.Build(w);
    Check(catalog.Entries(World::Database::Vehicle).size() == 1 && catalog.Entries(World::Database::Vehicle)[0] == 1, "catalog uses authored eligibility only");
    Check(catalog.Entries(World::Database::Building).size() == 1, "building eligibility uses authored icon");
    const auto card = catalog.Describe(w, World::Database::Vehicle, 1);
    const auto *attack = Rating(card, World::Database::Metric::Attack); const auto *defense = Rating(card, World::Database::Metric::Defense);
    Check(card.valid && card.description == "desc" && card.purchaseCost == 50 && attack && attack->value == 125, "vehicle card metadata and attack");
    Check(defense && defense->blocks == 2, "defense rounds 16 to two blocks");
    const auto building = catalog.Describe(w, World::Database::Building, 3);
    Check(building.valid && building.guns == 2 && building.weapons.size() == 2, "building counts repeated guns and linked weapons");
    Check(Rating(building,World::Database::Metric::Attack)->value==250,"building attack counts every mounted gun");
    Check(Rating(card,World::Database::Metric::Speed)->value==3,"speed uses the supplied formula and rounds the result");
    Check(catalog.Entries(World::Database::Weapon).empty(),"no standalone weapons category");
    for(int shield:{0,13,15,16,100})
    {
        v.shield=shield;
        const auto c=catalog.Describe(w,0,1);
        const int expected=shield==100?10:(shield==16?2:(shield==0?0:1));
        Check(Rating(c,World::Database::Metric::Defense)->blocks==expected,"defense block boundary");
    }
    Check(Parse(w,{"modify_vehicle 1","shield = 300","end"},0),"large shield does not abort parser");
    Check(!Rating(catalog.Describe(w,0,1),World::Database::Metric::Defense),"shield above 100 omitted before byte conversion");
    Check(Parse(w,{"modify_vehicle 1","purchase_cost = bad","end"},0)&&v.purchase_cost<0,"invalid purchase cost is omitted");
    Check(Parse(w,{"modify_vehicle 1","purchase_cost = 0","end"},0)&&v.purchase_cost==0,"zero purchase cost remains explicitly defined");
    Check(Parse(w,{"modify_vehicle 1","production_cost = 99","end"},0)&&v.purchase_cost==0,"production cost cannot change purchase cost");
    Check(catalog.Describe(w,0,1).versus.empty(),"implicit combat jobs do not invent VS rows");
    Check(Parse(w,{"modify_vehicle 1","job_fighttank = 7","job_fightplane = 11","spawn_count = 3","power = 40","end"},0),"optional metadata parses");
    const auto optional=catalog.Describe(w,0,1);
    Check(optional.versus.size()==1&&optional.versus[0].second==7,"only authored VS in range 1..10 shown");
    Check(optional.guardians==3&&optional.healingPower==40,"guardians and healing use authored values");
    World::TRoboGun mount;mount.robo_gun_type=3;
    auto &gunVehicle=w._vhclProtos[3];gunVehicle.Index=3;gunVehicle.weapon=1;
    v.unit_guns={mount,mount};
    World::TRoboGun cycle;cycle.robo_gun_type=1;gunVehicle.unit_guns={cycle};
    Check(Rating(catalog.Describe(w,0,1),World::Database::Metric::Attack)->value==325,"repeated mounts sum independently and cycles stop");
    gunVehicle.mgun_energy_set=true;gunVehicle.mgun_energy=30;
    Check(Rating(catalog.Describe(w,0,1),World::Database::Metric::Attack)->value==385,"standalone MGUN energy is counted for every mounted gun");
    v.airconst=0;
    Check(!Rating(catalog.Describe(w,0,1),World::Database::Metric::Speed),"invalid speed denominator omitted");
    v.type_icon=0;catalog.Build(w);
    Check(catalog.Entries(0).empty(),"null icon omitted");
    v.type_icon='A';v.type_icon_defined=false;catalog.Build(w);
    Check(catalog.Entries(0).empty(),"implicit icon omitted");
    Check(Parse(w,{"new_vehicle 1","model = tank","end"},0)&&!v.type_icon_defined&&v.purchase_cost<0&&v.description.empty(),"new definition resets optional metadata");

}
void TestScoreAndClassNames() {
    WorldProbe w;
    auto &low=w._vhclProtos[1];low.Index=1;low.type_icon='A';low.type_icon_defined=true;
    low.energy_defined=true;low.energy=100;low.shield_defined=true;low.shield=20;
    low.force=10;low.airconst=2;low.mass=5;low.maxrot=1;low.weapon=1;
    w._weaponProtos[1].energy=100;w._weaponProtos[2].energy=200;
    auto &high=w._vhclProtos[2];high=low;high.Index=2;high.energy=200;high.shield=40;high.force=20;high.weapon=2;
    auto &zero=w._vhclProtos[3];zero.Index=3;zero.type_icon='C';zero.type_icon_defined=true;zero.mass=0;zero.weapon=-1;
    auto &b=w._buildProtos[1];b.Index=1;b.TypeIcon='B';b.type_icon_defined=true;b.energy_defined=true;b.Energy=50;
    World::Database::Catalog catalog;catalog.Build(w);
    const auto weak=catalog.Describe(w,0,1),strong=catalog.Describe(w,0,2);
    Check(strong.score==10&&weak.score>=1&&weak.score<strong.score,"normalized score rewards stronger displayed attributes");
    Check(catalog.Describe(w,0,3).score==1,"zero strength still has the requested minimum one block");
    Check(catalog.Describe(w,2,1).score>=1&&catalog.Describe(w,2,1).score<=10,"buildings use the shared score scale");
    Check(catalog.Describe(w,0,7).score==0,"invalid cards have no score");
    for(const auto &item:std::vector<std::pair<std::string,std::string>>{{"kraftwerk","Power Station"},{"defcenter","Flak Station"},{"radar","Radar Station"},{"building","building"}})
    {b.script_class=item.first;Check(catalog.Describe(w,2,1).className==item.second&&b.script_class==item.first,"building class uses display alias without changing its model");}
    auto &support=w._buildProtos[2];support=b;support.Index=2;support.Power=100;support.radar_defined=true;support.radar=5;
    catalog.Build(w);
    Check(catalog.Describe(w,2,2).score>catalog.Describe(w,2,1).score,"power and radar contribute to score");
    WorldProbe empty;catalog.Build(empty);Check(catalog.Entries(0).empty(),"empty catalog resets score references safely");
}
void TestSustainedQuality() {
    WorldProbe w;
    auto &slow=w._vhclProtos[1];slow.Index=1;slow.type_icon='A';slow.type_icon_defined=true;
    slow.weapon=1;slow.num_weapons=1;slow.energy=1000;slow.energy_defined=true;
    auto &fast=w._vhclProtos[2];fast=slow;fast.Index=2;fast.weapon=2;
    w._weaponProtos[1].energy=w._weaponProtos[2].energy=1000;
    w._weaponProtos[1].shot_time=2000;w._weaponProtos[2].shot_time=100;
    World::Database::Catalog catalog;catalog.Build(w);
    Check(catalog.Describe(w,0,2).score>catalog.Describe(w,0,1).score,
          "sustained fire outranks equal damage with a long reload");
    auto baseline=catalog.Describe(w,0,1).score;
    slow.job_fighttank=10;slow.job_fighttank_defined=true;
    catalog.Build(w);
    Check(catalog.Describe(w,0,1).score==baseline,"AI preferences do not count as combat strength");
    const auto original=catalog.Describe(w,0,2).quality;
    fast.num_weapons=4;catalog.Build(w);
    Check(catalog.Describe(w,0,2).quality[0]>original[0],"projectile count contributes to sustained damage");
    w._weaponProtos[2].salve_shots=2;w._weaponProtos[2].salve_delay=10000;catalog.Build(w);
    Check(catalog.Describe(w,0,2).quality[0]<original[0],"long salve pauses reduce sustained damage");
    fast.shield=80;catalog.Build(w);
    Check(catalog.Describe(w,0,2).quality[1]>catalog.Describe(w,0,1).quality[1],
          "armor increases effective durability instead of adding an independent vote");
    fast.power=100;fast.power_radius_xyz=vec3d(1000,0,1000);catalog.Build(w);
    Check(catalog.Describe(w,0,2).quality[3]>0,"active mobile power contributes support");
    fast.power_radius_xyz=vec3d(0,0,0);catalog.Build(w);
    Check(catalog.Describe(w,0,2).quality[3]==0,"inactive mobile power does not earn a support bonus");
    fast.mgun_set=true;fast.mgun=-1;fast.gun_power=999999;catalog.Build(w);
    const auto withoutMgun=catalog.Describe(w,0,2).quality[0];
    fast.mgun_set=false;fast.mgun_shot_time=0;catalog.Build(w);
    Check(catalog.Describe(w,0,2).quality[0]==withoutMgun,"disabled MGUN does not gain phantom firepower");
    fast.mgun_shot_time=100;fast.mgun_energy_set=false;catalog.Build(w);
    const auto legacy=catalog.Describe(w,0,2).quality[0];
    // Same damage per second written as energy per shot at the same cadence.
    fast.mgun_energy_set=true;fast.mgun_energy=fast.gun_power*fast.mgun_shot_time/1000.0f;catalog.Build(w);
    Check(legacy>withoutMgun&&std::abs(catalog.Describe(w,0,2).quality[0]/legacy-1)<1e-4,
          "legacy continuous MGUN uses damage per second without multiplying it by cadence");
    fast.model_id=BACT_TYPES_GUN;fast.force=10000;fast.airconst=100;fast.mass=100;
    catalog.Build(w);
    Check(catalog.Describe(w,0,2).quality[2]==0,"stationary guns do not earn mobile vehicle speed");
}
void TestLifeTimeNtRange() {
    WorldProbe w;
    Check(Parse(w, {"new_weapon 1", "model = missile", "life_time = 3000~4000", "life_time_nt = 2200~1000", "end",
                    "new_weapon 2", "model = missile", "life_time_nt = 2200", "end",
                    "new_weapon 3", "model = missile", "life_time_nt = 100~200~300", "end",
                    "new_weapon 4", "model = missile", "end"}, World::Database::Weapon), "weapon life_time_nt forms parse");
    const auto &ranged = w._weaponProtos[1];
    Check(ranged.life_time_nt_min == 1000 && ranged.life_time_nt_max == 2200, "life_time_nt range is stored, reversed endpoints included");
    bool varies = false;
    for (int i = 0; i < 200; ++i) {
        const int roll = ranged.RollLifeTimeNt();
        Check(roll >= 1000 && roll <= 2200, "life_time_nt roll stays inside the range");
        varies = varies || roll != ranged.RollLifeTimeNt();
    }
    Check(varies, "life_time_nt rolls differ between projectiles");
    Check(w._weaponProtos[2].RollLifeTimeNt() == 2200, "single life_time_nt value stays fixed");
    Check(w._weaponProtos[3].RollLifeTimeNt() == 0, "malformed life_time_nt range disables the override");
    Check(w._weaponProtos[4].RollLifeTimeNt() == 0, "missing life_time_nt keeps the vanilla behavior");
    WorldProbe g;
    Check(Parse(g, {"new_weapon 1", "model = missile", "homing_time = 450", "end"}, World::Database::Weapon), "homing_time weapon parses");
    Check(g._weaponProtos[1].homing_time == 450, "homing_time is stored");
    Check(Parse(g, {"new_weapon 1", "model = missile", "homing_force = 4", "end"}, World::Database::Weapon), "homing_force weapon parses");
    Check(g._weaponProtos[1].homing_force == 4.0f, "homing_force is stored");
    Check(Parse(g, {"new_weapon 1", "model = missile", "homing_force = -3", "end"}, World::Database::Weapon) && g._weaponProtos[1].homing_force == 0.0f, "negative homing_force is disabled");
    Check(Parse(g, {"new_weapon 1", "model = missile", "homing_force = 999", "end"}, World::Database::Weapon) && g._weaponProtos[1].homing_force == 10.0f, "homing_force is clamped to 10");
    WorldProbe old;
    Check(!Parse(old, {"new_weapon 1", "model = missile", "guide_time = 450", "end"}, World::Database::Weapon), "old guide_time key is no longer accepted");
}
void TestDisplayEnergy() {
    World::TWeapProto weapon;
    weapon.energy = 100; weapon.blast_energy = 300; weapon.blast_radius = 400;
    Check(weapon.GetDisplayEnergy() == 300, "higher blast_energy is shown");
    weapon.blast_energy = 50;
    Check(weapon.GetDisplayEnergy() == 100, "higher energy is shown");
    weapon.blast_energy = 300; weapon.blast_radius = 0;
    Check(weapon.GetDisplayEnergy() == 100, "blast without radius is not shown");
    weapon.blast_radius = 400; weapon.blast_energy = 0;
    Check(weapon.GetDisplayEnergy() == 100, "missing blast_energy keeps energy");
    weapon.blast_energy = 300; weapon.blast_radius = std::nanf("");
    Check(weapon.GetDisplayEnergy() == 100, "invalid blast_radius is not shown");
}
// Duel mechanics that would otherwise change the score silently.
void TestDuelMechanics() {
    WorldProbe w;
    w._weaponProtos[1].energy=1000;w._weaponProtos[1].shot_time=1000;
    w._weaponProtos[2]=w._weaponProtos[1];w._weaponProtos[2]._weaponFlags=World::TWeapProto::WEAPON_FLAGS_BOMB;
    w._weaponProtos[3]=w._weaponProtos[1];
    auto &weak=w._weaponProtos[3].debuff;weak.valid=true;weak.duration=60000;weak.shield_malus=0.5f;
    auto unit=[&](int id,int weapon) {
        auto &v=w._vhclProtos[id];v.Index=id;v.type_icon='A';v.type_icon_defined=true;
        v.energy=1000;v.shield=50;v.weapon=weapon;v.combat_class=World::VEHICLE_COMBAT_CLASS_TANK;
        return std::ref(v);
    };
    unit(1,1);unit(2,1).get().combat_class=World::VEHICLE_COMBAT_CLASS_PLANE;
    unit(3,2);unit(4,1).get().kill_after_shot=1;unit(5,3);
    World::TVehicleBuffConfig shield;shield.valid=true;shield.invulnerable=true;
    unit(6,1).get().buffs.push_back(shield);
    World::Database::Catalog catalog;catalog.Build(w);
    const auto q=[&](int id){return catalog.Describe(w,0,id).quality;};
    Check(q(3)[0]<q(1)[0],"bombs never reach air units");
    Check(q(4)[0]<q(1)[0],"kill_after_shot strikes once");
    Check(q(5)[0]>q(1)[0],"a shield debuff raises the damage dealt");
    Check(q(6)[1]>q(1)[1],"an invulnerable buff outlasts every attacker");
    const int before=catalog.Describe(w,0,1).score;
    w._vhclProtos[1].purchase_cost=999999;catalog.Build(w);
    Check(catalog.Describe(w,0,1).score==before,"Workshop purchase cost never alters the score");
    unit(7,1).get().production_cost=99999;catalog.Build(w);
    Check(catalog.Describe(w,0,7).score==catalog.Describe(w,0,1).score,"production cost never alters the score");
}
void TestClusterDisplayEnergy() {
    WorldProbe w;
    auto &vehicle = w._vhclProtos[1];
    vehicle.Index = 1; vehicle.type_icon = 'A'; vehicle.type_icon_defined = true; vehicle.weapon = 1; vehicle.num_weapons = 1;
    auto &parent = w._weaponProtos[1];
    parent.energy = 20000; parent.blast_energy = 30000; parent.blast_radius = 150;
    parent.cluster.enable = true; parent.cluster.count = 20; parent.cluster.count_max = 30; parent.cluster.weapon_id = 2;
    auto &child = w._weaponProtos[2];
    child.energy = 15000; child.blast_energy = 5000; child.blast_radius = 85;
    Check(yw_BuildInfoWeaponDamageText(nullptr, &vehicle, &parent,
                                       parent.GetDisplayEnergy(&w._weaponProtos)) == "150x20-30",
          "HUD shows child damage and cluster count");
    World::Database::Catalog catalog; catalog.Build(w);
    Check(Rating(catalog.Describe(w, 0, 1), World::Database::Metric::Attack)->value == 15000,
          "cluster displays child damage instead of parent blast damage");
    child.blast_energy = 18000;
    Check(Rating(catalog.Describe(w, 0, 1), World::Database::Metric::Attack)->value == 18000,
          "cluster display uses the higher active child blast damage");
    parent.cluster.weapon_id = 99;
    Check(Rating(catalog.Describe(w, 0, 1), World::Database::Metric::Attack)->value == 30000,
          "invalid cluster weapon falls back to parent damage");
    parent.cluster.weapon_id = 2; parent.cluster.enable = false;
    Check(Rating(catalog.Describe(w, 0, 1), World::Database::Metric::Attack)->value == 30000,
          "inactive cluster keeps parent damage");
}
}

// Workshop: Attack Speed, Radar, mounted children and the upgraded card.
void TestWorkshopOverlay() {
    using World::Database::Metric;
    WorldProbe w;
    auto &tank=w._vhclProtos[1];tank.Index=1;tank.type_icon='A';tank.type_icon_defined=true;tank.model_id=BACT_TYPES_TANK;
    tank.energy_defined=true;tank.energy=500;tank.shield_defined=true;tank.shield=30;
    tank.force=10;tank.airconst=2;tank.mass=5;tank.maxrot=1;tank.weapon=1;
    World::TRoboGun mount;mount.robo_gun_type=4;tank.unit_guns.push_back(mount);
    auto &unarmed=w._vhclProtos[2];unarmed.Index=2;unarmed.type_icon='B';unarmed.type_icon_defined=true;unarmed.model_id=BACT_TYPES_TANK;
    unarmed.energy_defined=true;unarmed.energy=300;unarmed.weapon=-1;unarmed.force=10;unarmed.airconst=2;unarmed.mass=5;
    auto &other=w._vhclProtos[3];other=tank;other.Index=3;other.unit_guns.clear();other.energy=800;other.weapon=3;
    auto &gun=w._vhclProtos[4];gun.Index=4;gun.model_id=BACT_TYPES_GUN;gun.energy_defined=true;gun.energy=200;gun.weapon=2;
    gun.radar_defined=true;gun.radar=3;
    auto &weak=w._vhclProtos[5];weak=other;weak.Index=5;weak.type_icon='C';weak.energy=100;weak.weapon=3;
    w._weaponProtos[1].energy=100;w._weaponProtos[1].shot_time=1000;
    w._weaponProtos[2].energy=50;w._weaponProtos[2].shot_time=500;
    w._weaponProtos[3].energy=80;w._weaponProtos[3].shot_time=800;
    World::Database::Catalog catalog;catalog.Build(w);
    const auto base=catalog.Describe(w,0,1);
    const auto *speed=Rating(base,Metric::AttackSpeed);
    Check(speed&&std::fabs(speed->value-180.0)<1e-6&&speed->blocks>=1,"attack speed sums shots per minute of parent and mounted gun");
    const auto bare=catalog.Describe(w,0,2);
    Check(Rating(bare,Metric::Attack)&&Rating(bare,Metric::Attack)->blocks==0&&Rating(bare,Metric::AttackSpeed)&&Rating(bare,Metric::AttackSpeed)->blocks==0,
          "unarmed unit shows empty Attack and Attack Speed bars");
    Check(Rating(base,Metric::Health)&&Rating(base,Metric::Health)->value==700,"energy sums parent and mounted gun");
    Check(Rating(base,Metric::Radar)&&Rating(base,Metric::Radar)->value==3&&Rating(bare,Metric::Radar)&&Rating(bare,Metric::Radar)->blocks==0,"radar is the highest of the tree; an element without radar shows an empty bar");
    Check(catalog.BaseScore(0,1)==base.score&&base.scoreUpgraded==0,"base score is exposed and never glows");
    World::Database::Overlay childAttack;childAttack.vehicles[4].Set(Workshop::Stat::Attack,3);
    const auto up=catalog.Describe(w,0,1,&childAttack);
    const auto *attack=Rating(base,Metric::Attack),*upAttack=Rating(up,Metric::Attack);
    Check(attack&&upAttack&&upAttack->value>attack->value,"an upgraded child raises the parent's attack");
    Check(upAttack&&attack&&upAttack->upgraded==std::min(3,10-attack->blocks)&&upAttack->blocks==attack->blocks,"upgraded attack glows on top of the base blocks");
    Check(up.score==base.score&&up.scoreUpgraded>=0&&up.score+up.scoreUpgraded>=base.score,"upgraded score never drops");
    World::Database::Overlay defense;defense.vehicles[1].Set(Workshop::Stat::Defense,3);
    const auto armored=catalog.Describe(w,0,1,&defense);
    const auto *d0=Rating(base,Metric::Defense),*d1=Rating(armored,Metric::Defense);
    Check(d0&&d1&&d1->value==35&&d1->upgraded==std::min(3,10-d0->blocks),"defense upgrade scales shield and glows");
    World::Database::Overlay deploy;deploy.vehicles[1].Set(Workshop::Stat::Deploy,9);
    const auto limits=catalog.Describe(w,0,1,&deploy);
    Check(limits.score==base.score&&limits.scoreUpgraded==0,"deploy stays out of the score");
    World::Database::Overlay strong;
    for(int id:{1,4})for(auto s:{Workshop::Stat::Attack,Workshop::Stat::Defense,Workshop::Stat::Energy,Workshop::Stat::Speed,Workshop::Stat::AttackSpeed})
        strong.vehicles[id].Set(s,3);
    const auto maxed=catalog.Describe(w,0,1,&strong);
    Check(maxed.score+maxed.scoreUpgraded>=up.score+up.scoreUpgraded,"more upgrades never lower the score");
    Check(Rating(maxed,Metric::AttackSpeed)->value>speed->value,"attack speed upgrade raises shots per minute");
    // Gun Speed is always zero and never modifies the gun's Score.
    w._vhclProtos[4].type_icon='G';w._vhclProtos[4].type_icon_defined=true;
    World::Database::Catalog gunCatalogBase;gunCatalogBase.Build(w);
    const int gunScoreBase=gunCatalogBase.BaseScore(0,4);
    w._vhclProtos[4].force=500;w._vhclProtos[4].airconst=2;w._vhclProtos[4].mass=5;w._vhclProtos[4].maxrot=1;
    World::Database::Catalog gunCatalog;gunCatalog.Build(w);
    const auto gunCard=gunCatalog.Describe(w,0,4);
    Check(Rating(gunCard,Metric::Speed)&&Rating(gunCard,Metric::Speed)->value==0&&Rating(gunCard,Metric::Speed)->blocks==0,
          "gun Speed stays zero regardless of force");
    Check(gunCard.score==gunScoreBase,"gun Score ignores Speed");
}

int main() {
    TestWorkshopOverlay();
    TestDisplayEnergy();
    TestClusterDisplayEnergy();
    TestLifeTimeNtRange();
    TestAuthoredParserFields();
    TestCatalogEligibilityAndRatings();
    TestScoreAndClassNames();
    TestSustainedQuality();
    TestDuelMechanics();
    std::printf("database_catalog_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
