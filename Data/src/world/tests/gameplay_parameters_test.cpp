// Include this production unit to exercise its private Smart selector directly.
#include "game/ypabact.cpp"
#include "game/ypamissile.h"
#include "game/ypabact_internal.h"
#include "../parsers.h"
#include <cstdio>
#include <fstream>
#undef main

namespace {
int checks = 0, failures = 0;
void Check(bool ok, const char *name) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s\n", name); }
}
struct TestWorld : NC_STACK_ypaworld {
    TestWorld() {
        _mapSize = Common::Point(7, 7); _cells.Resize(_mapSize);
        _vhclProtos.resize(256); _weaponProtos.resize(256);
        _buildProtos.resize(256); _roboProtos.resize(1);
        for (int y=0; y<7; ++y) for (int x=0; x<7; ++x) {
            auto &cell = _cells(x,y);
            cell.CellId=Common::Point(x,y); cell.Flags=0; cell.SectorType=1;
            cell.buildings_health.At(0,0)=100;
        }
    }
    void ypaworld_func180(yw_arg180 *) override {}
};
struct Unit : NC_STACK_ypabact {
    void Bind(TestWorld &world, int owner, int id, const vec3d &position) {
        _world=&world; _owner=owner; _gid=id; _vehicleID=id;
        _position=position; _rotation=mat3x3::Ident();
        _bact_type=BACT_TYPES_BACT; _status=BACT_STATUS_NORMAL;
        _status_flg=0; _oflags=0; _energy=_energy_max=10000; _shield=0;
        _vp_normal=_vp_dead=_vp_genesis=nullptr; _soundcarrier.Resize(7);
        _cellRef=world.SectorAt(World::PositionToSectorID(position)).unitsList.push_back(this);
    }
    void ModifyEnergy(bact_arg84 *arg) override { _energy += arg->energy; }
    bool Debuffed() const { return _active_debuff.active; }
    bool HasDebuffShake() {
        return !_debuff_soundcarrier.Sounds.empty() && _debuff_soundcarrier.Sounds[0].IsShk();
    }
    const std::string &LastDebuffDescription() const { return _debuff_list.back().description; }
    size_t DebuffCount() const { return _debuff_list.size(); }
    float CombinedForceMalus() const { return _active_debuff.force_malus; }
    size_t BuffCount() const { return _buff_list.size(); }
    int BuffExpire(size_t i) const { return _buff_list[i].expire_time; }
};
struct Missile : NC_STACK_ypamissile {
    using NC_STACK_ypamissile::ApplyBlastToUnits;
    using NC_STACK_ypamissile::CalcEnergyForBact;
    using NC_STACK_ypamissile::ApplyBlastToBuildings;
    using NC_STACK_ypamissile::ApplyBlastToSectors;
    using NC_STACK_ypamissile::ApplyEnergyToBact;
    using NC_STACK_ypamissile::RememberDirectHitUnit;
    using NC_STACK_ypamissile::IsArtilleryAlly;
    using NC_STACK_ypamissile::GetAreaPushSkipReason;
    using NC_STACK_ypamissile::_mislDirectHitUnits;
    using NC_STACK_ypamissile::_isArtilleryShellProjectile;
    using NC_STACK_ypamissile::_mislBlastRadius;
    using NC_STACK_ypamissile::_mislBlastEnergy;
    int buildingHits=0, sectorHits=0, lastEnergy=0;
    void Bind(TestWorld &world, Unit &emitter, const vec3d &position) {
        _world=&world; _mislEmitter=&emitter; _position=position;
        _owner=emitter._owner; _vehicleID=1; _bact_type=BACT_TYPES_MISSLE;
        _oflags=0; _status_flg=0; SetPowerHeli(1000); SetPowerTank(1000);
        SetPowerFlyer(1000); SetPowerRobo(1000);
    }
    void ChangeSectorEnergy(yw_arg129 *arg) override {
        const auto &cell=_world->SectorAt(World::PositionToSectorID(arg->pos));
        if (cell.PurposeType==cellArea::PT_NONE) ++sectorHits; else ++buildingHits;
        lastEnergy=arg->field_10;
    }
};
bool Parse(TestWorld &world, const Engine::StringList &lines) {
    ScriptParser::HandlersList handlers {
        new World::Parsers::VhclProtoParser(&world),
        new World::Parsers::WeaponProtoParser(&world)
    };
    return ScriptParser::ParseStringList(lines, handlers, 0);
}

// energy_all scales every unit class on top of the per-class multipliers,
// without listing classes, so a future unit type is covered too.
void CheckEnergyAll()
{
    auto fixture = std::make_unique<TestWorld>();
    auto &world = *fixture;
    auto read = [&](const char *line) {
        Engine::StringList lines {"new_weapon 7", "model = missile", "energy = 1000"};
        if (line) lines.push_back(line);
        lines.push_back("end");
        Check(Parse(world, lines), "energy_all weapon parses");
        return world._weaponProtos[7].energy_all;
    };
    Check(read(nullptr) == 1.0f, "absent energy_all is neutral");
    Check(read("energy_all = 0.5") == 0.5f, "energy_all reads a multiplier");
    Check(read("energy_all = 0") == 0.0f, "energy_all accepts zero");
    Check(read("energy_all = -2") == 1.0f, "negative energy_all is ignored");
    Check(read("energy_all = 2x") == 1.0f, "malformed energy_all is ignored");
    Check(read("energy_all = inf") == 1.0f, "non-finite energy_all is ignored");

    Unit source, target;
    const vec3d launch = World::SectorIDToCenterPos3({2, 3});
    source.Bind(world, 1, 1, launch);
    target.Bind(world, 2, 2, World::SectorIDToCenterPos3({3, 3}));
    World::TWeapProto weapon = world._weaponProtos[7];
    weapon.energy_heli = 0.5f;
    weapon.energy_heli_defined = true;
    weapon.energy_tank = weapon.energy_flyer = weapon.energy_robo = 1.0f;
    // Every bact type, including ones without a class key and ones added later.
    for (int type = 0; type < 16; ++type)
    {
        target._bact_type = static_cast<decltype(target._bact_type)>(type);
        float plain = 0.0f, scaled = 0.0f;
        int plainHit = 0, scaledHit = 0;
        for (float all : {1.0f, 3.0f})
        {
            weapon.energy_all = all;
            Missile shell;
            shell.Bind(world, source, launch);
            shell.ConfigureSpecificEnergyMultipliers(weapon);
            shell.SetPowerHeli(500);
            const bool ok = ypabact_GetWeaponEnergyForTarget(weapon, &target, all == 1.0f ? &plain : &scaled, nullptr);
            Check(ok, "every unit type has an energy");
            (all == 1.0f ? plainHit : scaledHit) = shell.CalcEnergyForBact(&target, 1000);
        }
        Check(plain > 0 && scaled == plain * 3.0f, "laser and AI energy include energy_all");
        Check(plainHit > 0 && scaledHit == plainHit * 3, "projectile damage includes energy_all");
    }
}

void CheckArtilleryRules()
{
    struct DamageWorld : TestWorld {
        std::vector<vec3d> damagePositions;
        void ypaworld_func129(yw_arg129 *arg) override { damagePositions.push_back(arg->pos); }
    };
    auto fixture = std::make_unique<DamageWorld>();
    auto &world = *fixture;
    struct Shell : Missile {
        using NC_STACK_ypamissile::UpdateArtilleryShellBallistic;
        void SetState(setState_msg *) override {}
        void ChangeSectorEnergy(yw_arg129 *arg) override { NC_STACK_ypamissile::ChangeSectorEnergy(arg); }
    };

    Unit source, aircraft, host;
    const vec3d launch = World::SectorIDToCenterPos3({2, 3});
    const vec3d airborne = World::SectorIDToCenterPos3({3, 3}) - vec3d::OY(300);
    source.Bind(world, 1, 1, launch);
    aircraft.Bind(world, 2, 2, airborne);
    host.Bind(world, 2, 3, World::SectorIDToCenterPos3({5, 3}) - vec3d::OY(450));
    host._bact_type = BACT_TYPES_ROBO;
    auto &building = world.SectorAt({4, 3});
    auto &nearBuilding = world.SectorAt({4, 4});
    building.PurposeType = cellArea::PT_POWERSTATION;
    nearBuilding.PurposeType = cellArea::PT_BUILDINGS;
    building.owner = nearBuilding.owner = 2;
    building.AddToViewMask(1);
    nearBuilding.AddToViewMask(1);
    world.SectorAt({3, 3}).AddToViewMask(1);

    Check(Parse(world, {"new_weapon 1", "model = artillery_shell", "end"}), "artillery model parses");
    auto &weapon = world.GetWeaponsProtos()[1];
    weapon.artillery_shell_max_range = 4100;
    weapon.artillery_shell_min_range = 400;
    vec3d target;
    auto selects = [&](const vec3d &expected) {
        return ypabact_FindArtilleryShellTargetZone(&source, weapon, &target) && target == expected;
    };
    weapon.artillery_shell_requires_radar = 0;
    Check(selects(host._position), "farther host station outranks a building and aircraft");
    weapon.artillery_shell_requires_radar = 1;
    Check(selects(building.GetBuildingSlotCenter(0, 0)), "nearest visible functional building outranks an aircraft");
    NC_STACK_ypagun turret;
    turret._bact_type = BACT_TYPES_GUN;
    turret._status = BACT_STATUS_NORMAL;
    turret._status_flg = 0;
    turret._owner = building.owner;
    turret._position = building.GetBuildingSlotCenter(0, 0) + vec3d(75, -300, 0);
    turret._cellRef = building.unitsList.push_back(&turret);
    weapon.artillery_shell_airburst = 1;
    Check(selects(turret._position), "airburst uses the raised turret position above the building slot");
    weapon.artillery_shell_airburst = 0;
    Check(selects(building.GetBuildingSlotCenter(0, 0)), "ground burst still aims at the building slot");
    turret._cellRef.Detach();
    building.buildings_health.At(0, 0) = 0;
    Check(selects(nearBuilding.GetBuildingSlotCenter(0, 0)), "destroyed building is skipped");
    nearBuilding.owner = source._owner;
    Check(selects(airborne), "same-faction building is skipped and aircraft keeps world Y");
    weapon.artillery_shell_min_range = 1300;
    Check(!ypabact_FindArtilleryShellTargetZone(&source, weapon, &target), "minimum range rejects the aircraft");

    auto &impact = world.SectorAt({3, 3});
    impact.PurposeType = cellArea::PT_POWERSTATION;
    impact.owner = source._owner;
    aircraft._radius = 40;
    world._userRobo = &source;
    for (const bool vertical : {false, true})
    {
        Shell shell;
        aircraft._position = airborne - vec3d::OY(20);
        shell.Bind(world, source, launch);
        shell._status = BACT_STATUS_NORMAL;
        shell._wrldSize = vec2d(8400, -8400);
        shell._radius = 40;
        shell._energy = 5000;
        shell._pSector = &impact;
        shell.SetBlast(400, 5000, 0);
        const auto initialEnergy = aircraft._energy;
        const int flight = vertical
            ? shell.SetupArtilleryShellVerticalBarrage(launch, airborne, 0, 600, 1000, 0, 0, false)
            : shell.SetupArtilleryShell(launch, airborne, 600, 1000, false);
        update_msg tick{};
        tick.frameTime = flight - 100;
        shell.UpdateArtilleryShellBallistic(&tick);
        tick.frameTime = 100;
        shell.UpdateArtilleryShellBallistic(&tick);
        Check(aircraft._energy < initialEnergy, vertical
            ? "vertical airburst terminal contact deals direct damage"
            : "ballistic airburst terminal contact deals direct damage");
        Check(shell._position.y == airborne.y, "terminal contact preserves selected airburst Y in both modes");
        Check(world.damagePositions.empty(), "same-faction power station receives neither direct nor blast damage");
        aircraft._energy = initialEnergy;
    }

    Shell shell;
    shell.Bind(world, source, launch);
    shell.SetBlast(400, 5000, 0);
    shell._position = impact.GetBuildingSlotCenter(0, 0);
    yw_arg129 damage{};
    damage.pos = shell._position;
    damage.field_10 = 5000;
    damage.unit = &source;
    shell.ChangeSectorEnergy(&damage);
    shell.ApplyBlastToBuildings();
    Check(world.damagePositions.empty(), "a deflected artillery round still spares friendly functional buildings");
    impact.owner = 2;
    shell.ChangeSectorEnergy(&damage);
    shell.ApplyBlastToBuildings();
    Check(world.damagePositions.size() == 2, "enemy functional buildings take direct and blast damage");
    impact.owner = source._owner;
    impact.PurposeType = cellArea::PT_NONE;
    world.damagePositions.clear();
    shell.ChangeSectorEnergy(&damage);
    shell.ApplyBlastToSectors();
    Check(world.damagePositions.size() == 2, "friendly ordinary sectors still take direct and blast damage");
}

void CheckDodgeChance()
{
    auto fixture = std::make_unique<TestWorld>();
    auto &world = *fixture;
    auto read = [&](const char *line) {
        Engine::StringList lines {"new_vehicle 9", "model = tank"};
        if (line) lines.push_back(line);
        lines.push_back("end");
        Check(Parse(world, lines), "dodge_chance vehicle parses");
        return world._vhclProtos[9].dodge_chance;
    };
    Check(read(nullptr) == 0.0f, "absent vehicle dodge_chance is zero");
    Check(read("dodge_chance = 25%") == 0.25f, "vehicle dodge_chance reads a percentage");
    Check(read("dodge_chance = 0.5") == 0.5f, "vehicle dodge_chance reads a fraction");
    Check(read("dodge_chance = 150%") == 1.0f, "vehicle dodge_chance caps at 100%");
    Check(read("dodge_chance = -10%") == 0.0f, "negative vehicle dodge_chance is zero");
    Check(read("dodge_chance = invalid") == 0.0f, "invalid vehicle dodge_chance is zero");

    Unit target;
    target.Bind(world, 1, 30, World::SectorIDToCenterPos3({2, 3}));
    target._dodgeChance = 0.25f;
    Check(target.GetDodgeChance() == 0.25f, "vehicle dodge_chance applies without buffs");
    World::TVehicleBuffConfig buff;
    buff.valid = true;
    buff.profile_id = 9;
    buff.dodge_chance = 0.10f;
    target.ApplyBuff(buff);
    Check(std::fabs(target.GetDodgeChance() - 0.35f) < 0.001f,
          "buff dodge_chance adds points to vehicle dodge_chance");
    buff.profile_id = 10;
    buff.dodge_chance = 0.90f;
    target.ApplyBuff(buff);
    Check(target.GetDodgeChance() == 1.0f, "vehicle and buff dodge_chance total caps at 100%");
}
}

int main() {
    System::IniConf::Init();
    CheckEnergyAll();
    {
        std::map<int32_t, World::TVehicleBuffConfig> buffs;
        std::map<int32_t, World::TWeaponDebuffConfig> debuffs;
        ScriptParser::HandlersList handlers {
            new World::Parsers::BuffProfileParser(&buffs),
            new World::Parsers::DebuffProfileParser(&debuffs)
        };
        Check(ScriptParser::ParseStringList({
            "new_buff 1", "description = Adds 10% thrust. ; comment", "end",
            "new_debuff 1", "description = Drains HP over time.", "end",
            "new_buff 2", "name = Silent", "end",
            "new_debuff 2", "description =   ", "end"
        }, handlers, 0), "status description syntax");
        Check(buffs.at(1).description == "Adds 10% thrust." &&
              debuffs.at(1).description == "Drains HP over time.", "status descriptions preserve sentences");
        Check(buffs.at(2).description.empty() && debuffs.at(2).description.empty(),
              "missing and blank descriptions stay empty");
    }
    CheckArtilleryRules();
    CheckDodgeChance();
    TestWorld world;
    Check(Parse(world, {"new_weapon 1", "model = rocket", "energy = 100", "Blast_radius = 1500",
        "Blast_energy = 200", "Blast_Push = 3", "Blast_falloff = 1", "end"}), "shared blast parser");
    auto &weapon=world._weaponProtos[1];
    Check(weapon.blast_radius==1500 && weapon.blast_energy==200 && weapon.blast_push==3 && weapon.blast_falloff==1, "four blast values stored");
    Check(Parse(world, {"modify_weapon 1", "Blast_radius = nan", "Blast_energy = -50", "end"}), "invalid blast parser safe");
    Check(weapon.blast_radius==0 && weapon.blast_energy==0, "invalid blast disables energy and radius");
    Check(weapon.blast_debuff_id==0, "blast_debuff_id is disabled by default");
    Check(Parse(world, {"modify_weapon 1", "blast_debuff_id = 4", "end"}) && weapon.blast_debuff_id==4, "blast_debuff_id stored");
    Check(Parse(world, {"modify_weapon 1", "blast_debuff_id = -3", "end"}) && weapon.blast_debuff_id==0, "invalid blast_debuff_id disables it");
    Check(Parse(world, {"modify_weapon 1", "blast_debuff_id = shock", "debuff_id = Broken_Armor", "end"}) &&
          weapon.blast_debuff_name=="shock" && weapon.blast_debuff_id==0 &&
          weapon.debuff_name=="Broken_Armor" && weapon.debuff_id==-1, "debuff names stored");
    Check(Parse(world, {"modify_weapon 1", "blast_debuff_id = 4", "debuff_id = 0", "end"}) &&
          weapon.blast_debuff_name.empty() && weapon.blast_debuff_id==4 &&
          weapon.debuff_name.empty() && weapon.debuff_id==0, "an ID replaces a previous name");

    Check(Parse(world, {"modify_weapon 1", "ai_debuff_retarget_chance = 80%", "end"}) &&
          weapon.ai_debuff_retarget_chance == 80, "retarget probability parser");
    Check(Parse(world, {"modify_weapon 1", "ai_debuff_retarget_chance = 80", "end"}) &&
          weapon.ai_debuff_retarget_chance == 0, "retarget probability requires percent");

    const vec3d centre=World::SectorIDToCenterPos3(Common::Point(3,3));
    Unit source, enemy, ally, outside;
    source.Bind(world,1,1,centre+vec3d(50,0,0));
    enemy.Bind(world,2,2,centre+vec3d(100,0,0));
    ally.Bind(world,1,3,centre+vec3d(120,0,0));
    outside.Bind(world,2,4,centre+vec3d(1700,0,0));
    world._userRobo=&source; world._userUnit=&source;
    weapon.blast_debuff.valid=true; weapon.blast_debuff.duration=10000; weapon.blast_debuff.tick_time=1000;
    Missile missile; missile.Bind(world,source,centre); missile.SetBlast(1500,0,0);
    missile.ApplyBlastToUnits();
    Check(enemy.Debuffed() && !ally.Debuffed() && !source.Debuffed(), "blast_debuff reaches enemies only");
    Check(!outside.Debuffed(), "debuff respects radius");
    enemy.ClearActiveDebuff();
    World::TVehicleBuffConfig shield, ward, cloak;
    shield.valid=ward.valid=cloak.valid=true;
    shield.profile_id=1; shield.deflect_charges=2;
    ward.profile_id=2; ward.deflect_charges=1;
    cloak.profile_id=3; cloak.invulnerable=true;
    enemy.ApplyBuff(shield);
    missile.ApplyBlastToUnits();
    Check(!enemy.Debuffed() && enemy.GetBuffDeflectChargesRemaining()==1, "Deflect stops debuff-only blast once");
    enemy.ClearBuffDeflectCharges(true);
    missile.RememberDirectHitUnit(&enemy);
    missile.ApplyBlastToUnits();
    Check(enemy.Debuffed(), "direct target without debuff_id takes blast_debuff");
    enemy.ClearActiveDebuff();
    weapon.debuff.valid=true; weapon.debuff.duration=10000; weapon.debuff.tick_time=1000;
    missile.ApplyBlastToUnits();
    Check(!enemy.Debuffed(), "debuff_id replaces blast_debuff on the direct target");
    weapon.debuff.valid=false; weapon.blast_debuff.valid=false;

    // Debuffs of different profiles coexist; a re-hit only refreshes its own entry.
    enemy.ClearActiveDebuff();
    World::TWeaponDebuffConfig slow, burn;
    slow.valid=burn.valid=true; slow.duration=burn.duration=10000;
    slow.profile_id=1; burn.profile_id=2; slow.force_malus=0.5f; burn.force_malus=0.5f;
    slow.description = "Reduces thrust.";
    enemy.ApplyDebuff(slow,&source);
    Check(enemy.DebuffCount() == 1 && enemy.LastDebuffDescription() == slow.description,
          "active debuff keeps the profile description");
    Check(!enemy.HasDebuffShake(), "Debuff without shake parameters leaves camera shake disabled");
    burn.tick_snd.sndPrm_shk.ApplyLegacySlot(1);
    enemy.ApplyDebuff(burn,&source);
    Check(enemy.HasDebuffShake(), "Explicit legacy Debuff shake slot still enables shake");
    enemy.ApplyDebuff(slow,&source);
    Check(enemy.DebuffCount()==2 && std::fabs(enemy.CombinedForceMalus()-0.75f)<0.001f,
          "different Debuff profiles coexist and their maluses multiply");
    enemy.ClearActiveDebuff();
    Check(enemy.DebuffCount()==0 && !enemy.Debuffed(), "clearing removes every Debuff");

    // Reserve stack capacity while allies are still flying toward the target.
    weapon.debuff = slow;
    weapon.debuff.stack_max = 2;
    source._weapon = ally._weapon = 1;
    source._kill_after_shot = ally._kill_after_shot = 1;
    source._clock = ally._clock = enemy._clock = 100;
    enemy.ApplyDebuff(weapon.debuff, &source);
    setTarget_msg assigned;
    assigned.priority = 1;
    assigned.tgt_type = BACT_TGT_TYPE_UNIT;
    assigned.tgt.pbact = &enemy;
    ally.SetTarget(&assigned);
    Check(ypabact_GetDebuffTargetLoad(&source, &enemy) < 0, "ally assignment reserves the last stack");
    Check(ypabact_GetDebuffTargetLoad(&ally, &enemy) == 1, "assigned attacker can use its own stack");
    assigned.tgt_type = BACT_TGT_TYPE_NONE;
    ally.SetTarget(&assigned);
    Check(ypabact_GetDebuffTargetLoad(&source, &enemy) == 1, "canceling an attack frees a stack");
    assigned.tgt_type = BACT_TGT_TYPE_UNIT;
    assigned.tgt.pbact = &enemy;
    missile._status = BACT_STATUS_NORMAL;
    missile.SetTarget(&assigned);
    Check(ypabact_GetDebuffTargetLoad(&source, &enemy) < 0, "ballistic shot reserves a stack in flight");
    assigned.tgt_type = BACT_TGT_TYPE_NONE;
    missile.SetTarget(&assigned);
    Check(ypabact_GetDebuffTargetLoad(&source, &enemy) == 1, "losing the in-flight reservation frees a stack");
    source._cellId = World::PositionToSectorID(source._position);
    weapon.ai_debuff_retarget_chance = 100;
    Check(source.FindDebuffRetarget(&enemy) == &outside, "100% retarget goes to a fresh enemy");
    Check(source.FindDebuffRetarget(&enemy) == nullptr, "no second roll for the same target");
    weapon.ai_debuff_retarget_chance = 0;
    enemy.ApplyDebuff(weapon.debuff, &source);
    // A suicide unit has one debuff to give: it never spends it on a full target.
    Check(ypabact_GetDebuffTargetLoad(&source, &enemy) < 0, "direct debuff waits at maximum stacks");
    {
        // A laser with energy_per_second only still hurts a target whose debuff is full.
        const World::TWeapProto before = weapon;
        source._kill_after_shot = 0;
        weapon._weaponFlags = World::TWeapProto::WEAPON_FLAGS_LASER;
        weapon.energy = 0;
        Check(ypabact_GetDebuffTargetLoad(&source, &enemy) < 0, "laser without damage skips a full debuff");
        weapon.energy_per_second = 2000.0f;
        weapon.laser_energy_tick_time = 500;
        Check(weapon.GetDirectHitEnergy() == 1000.0f, "energy_per_second counts as one tick of direct energy");
        Check(ypabact_GetDebuffTargetLoad(&source, &enemy) == 2, "energy_per_second laser keeps a fully debuffed target");
        weapon = before;
        source._kill_after_shot = 1;
    }
    {
        const auto cell = World::PositionToSectorID(source._position);
        Check(source.GetSectorTarget(cell) == &outside, "suicide prefers an enemy without the debuff");
        outside._owner = source._owner;
        Check(source.GetSectorTarget(cell) == nullptr, "suicide leaves a lone fully debuffed enemy alone");
        outside._owner = enemy._owner;
    }
    source._kill_after_shot = 0;
    Check(ypabact_GetDebuffTargetLoad(&source, &enemy, &weapon, false) == 2,
          "direct damage remains available at launch with a full debuff");
    Check(source.GetSectorTarget(source._cellId) == &outside,
          "an equally ranked fresh target still takes priority");
    const int damage = weapon.energy;
    weapon.energy = 0;
    Check(ypabact_GetDebuffTargetLoad(&source, &enemy) < 0, "debuff alone waits for capacity");
    weapon.energy = damage;
    const float heli = weapon.energy_heli;
    weapon.energy_heli = 0;
    Check(ypabact_GetDebuffTargetLoad(&source, &enemy) < 0, "zero class damage cannot bypass saturation");
    weapon.energy_heli = heli;
    source._kill_after_shot = 1;
    weapon.delay_time_debuff = weapon.debuff;
    weapon.debuff.valid = false;
    Check(ypabact_GetDebuffTargetLoad(&source, &enemy) < 0, "delay debuff uses the same stack rule");
    assigned.priority = 0;
    assigned.tgt_type = BACT_TGT_TYPE_UNIT;
    assigned.tgt.pbact = &enemy;
    source.SetTarget(&assigned);
    source.setBACT_aggression(50);
    Check(ypabact_GetDebuffTargetLoad(&source, &enemy) == 0, "ordered attack bypasses stack saturation");
    Check(source.GetSectorTarget(source._cellId) == nullptr, "ordered attack takes precedence over autonomous search");
    assigned.tgt_type = BACT_TGT_TYPE_NONE;
    source.SetTarget(&assigned);
    assigned.priority = 1;
    weapon.delay_time_debuff.valid = false;
    Check(ypabact_GetDebuffTargetLoad(&source, &enemy) == 0, "damage-only suicide can keep attacking");
    enemy.ClearActiveDebuff();

    const auto searchCell = World::PositionToSectorID(source._position);
    Check(source.GetSectorTarget(searchCell) == &enemy, "nearest equally ranked enemy wins before assignments");
    assigned.tgt_type = BACT_TGT_TYPE_UNIT;
    assigned.tgt.pbact = &enemy;
    ally.SetTarget(&assigned);
    Check(source.GetSectorTarget(searchCell) == &outside, "damage-only suicide spreads before the first shot");
    outside._owner = source._owner;
    Check(source.GetSectorTarget(searchCell) == &enemy, "damage-only suicide keeps a lone enemy");
    outside._owner = enemy._owner;
    assigned.tgt_type = BACT_TGT_TYPE_NONE;
    ally.SetTarget(&assigned);

    // Buffs of different profiles coexist; Deflects are spent in order and nothing is lost.
    enemy.ResetBuffState();
    enemy.ApplyBuff(shield); enemy.ApplyBuff(ward); enemy.ApplyBuff(cloak); enemy.ApplyBuff(shield);
    Check(enemy.BuffCount()==3 && enemy.GetBuffDeflectChargesRemaining()==3 && enemy._invulnerable,
          "different Buff profiles coexist and Deflect charges add up");
    enemy.ConsumeBuffDeflectCharge(); enemy.ConsumeBuffDeflectCharge(); enemy.ConsumeBuffDeflectCharge();
    Check(!enemy.HasDeflectBuff() && enemy.BuffCount()==3 && enemy._invulnerable && enemy.HasActiveBuff(),
          "spent Deflects leave the other Buffs alone");
    enemy.SetBuffDeflectChargesRemaining(1);
    Check(enemy.GetBuffDeflectChargesRemaining()==1, "saved Deflect charges are restored");
    enemy.ResetBuffState(); enemy._invulnerable=false;

    // Children (mounted guns, spawned units) get every Buff of their parent.
    {
        Unit parent, child, bare;
        parent.Bind(world,1,40,centre+vec3d(0,0,3000));
        child.Bind(world,1,41,centre+vec3d(0,0,3050));
        bare.Bind(world,1,42,centre+vec3d(0,0,3100));
        bare.InheritActiveStatusFromParent(&child);
        Check(bare.BuffCount()==0, "parent without Buffs passes nothing");
        World::TVehicleBuffConfig glowShield, timed;
        glowShield.valid=timed.valid=true;
        glowShield.profile_id=7; glowShield.deflect_charges=2; glowShield.glow_intensity=1.0f;
        timed.profile_id=8; timed.invulnerable=true;
        parent._clock=1000; child._clock=200;
        parent.ApplyBuff(glowShield); parent.ApplyBuff(timed,5000);
        parent.ConsumeBuffDeflectCharge();
        child.InheritActiveStatusFromParent(&parent);
        Check(child.BuffCount()==2 && child.GetBuffDeflectChargesRemaining()==2 && child.HasActiveBuff() &&
              child._invulnerable, "child gets every parent Buff, Deflect full");
        Check(child.BuffExpire(0)==0 && child.BuffExpire(1)==200+5000,
              "permanent stays permanent, timed keeps the parent's remaining time");
        Check(parent.GetBuffDeflectChargesRemaining()==1, "parent Buffs untouched");
        Unit late; late.Bind(world,1,43,centre+vec3d(0,0,3150));
        parent._energy=0;
        late.InheritActiveStatusFromParent(&parent);
        Check(late.BuffCount()==0, "dead parent passes nothing");
    }

    enemy._owner=2; enemy._energy=10000; missile.SetBlast(1500,200,0);
    missile._energy=100; missile.ApplyBlastToUnits();
    Check(enemy._energy==10000, "direct target with energy takes no blast energy");
    missile._energy=0; missile.ApplyBlastToUnits();
    Check(enemy._energy==9800, "direct target without energy takes blast energy");
    missile._mislDirectHitUnits.clear(); enemy._energy=10000;
    missile.ApplyBlastToUnits();
    Check(enemy._energy==9800, "other targets take blast energy");
    missile._isArtilleryShellProjectile=true;
    Check(missile.IsArtilleryAlly(&ally) && !missile.IsArtilleryAlly(&enemy), "artillery recognises allies");
    Check(missile.GetAreaPushSkipReason(&ally) && !missile.GetAreaPushSkipReason(&enemy), "artillery never pushes allies");
    missile._isArtilleryShellProjectile=false;
    Check(!missile.GetAreaPushSkipReason(&ally), "other weapons keep their push rule");
    enemy._energy=10000;
    world._cells(3,3).PurposeType=cellArea::PT_POWERSTATION;
    world._cells(4,3).PurposeType=cellArea::PT_NONE;
    missile.ApplyBlastToBuildings(); missile.ApplyBlastToSectors();
    Check(missile.buildingHits>0 && missile.sectorHits>0 && missile.lastEnergy==200, "one blast energy reaches building and sector layers");

    Check(Parse(world, {"new_weapon 2", "model = rocket", "energy = 60", "energy_flyer = 3", "end"}), "second selectable weapon");
    source._weapon=1; source._extra_weapons={2};
    world._weaponProtos[1].energy=100; world._weaponProtos[1].energy_flyer=1;
    world._weaponProtos[2].energy=60; world._weaponProtos[2].energy_flyer=3;
    world._weaponProtos[2].energy_plane=4; world._weaponProtos[2].energy_plane_defined=true;
    enemy._bact_type=BACT_TYPES_FLYER;
    for (auto combat : {World::VEHICLE_COMBAT_CLASS_PLANE, World::VEHICLE_COMBAT_CLASS_GLIDER,
                       World::VEHICLE_COMBAT_CLASS_CRUISER, World::VEHICLE_COMBAT_CLASS_ZEPPELIN}) {
        world._vhclProtos[enemy._vehicleID].combat_class=combat;
        int slot=-1;
        for (int i=0; i<20; ++i) Check(ypabact_SelectSmartAIPrimaryWeaponSlot(&source,&enemy,&slot)==2,
            "Smart consistently chooses effective energy including class defaults");
    }
    System::IniConf::UiWireframeTintOwner1.Value=std::string("50|150|255|255");
    auto tint=World::GetOwnerWireframeTint(1);
    Check(tint.r==50/255.0f && tint.g==150/255.0f && tint.b==1, "owner wireframe tint");
    System::IniConf::UiWireframeTintOwner1.Value=std::string("0");
    Check(World::GetOwnerWireframeTint(1).IsNeutral(), "zero wireframe tint uses original colors");
    {
        std::ofstream ini("Data/Build/probes/owner_tints.ini");
        ini << "ui.wireframe_tints_owner_01 = 70|80|90|255\n";
        ini << "ui.wireframe_tints_owner_2 = 10|20|30|255\n";
        ini << "ui.wireframe_tints_owner_00 = 0\n";
        ini << "ui.wireframe_tints_owner_007 = 1|2|3|4\n";
        // Unprefixed names must not override the newly registered UI keys.
        ini << System::IniConf::UiWireframeTintOwner1.Name.substr(3) << " = 255|255|255|255\n";
        ini.close();
        FSMgr::iDir::setBaseDir(".");
        Check(System::IniConf::ReadFromIni("Data/Build/probes/owner_tints.ini"), "owner tint INI parsed");
        Check(World::GetOwnerWireframeTint(1).r==70/255.0f && World::GetOwnerWireframeTint(2).g==20/255.0f,
              "padded and unpadded owner names resolve the same global keys");
        Check(World::GetOwnerWireframeTint(0).IsNeutral() && World::GetOwnerWireframeTint(7).r==1/255.0f,
              "UI owner keys preserve zero default and padded owner seven");
    }
    std::printf("CHECKS %d FAILURES %d\n",checks,failures);
    return failures?1:0;
}
