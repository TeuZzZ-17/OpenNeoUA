// Probe: the player's lock must reach a Host Station module on the roof, not only the station.
#include "game/yw.h"
#include "game/ypaflyer.h"
#include "game/ypagun.h"
#include "game/yparobo.h"
#include "../parsers.h"
#include <cstdio>
#undef main

namespace {
struct TestWorld : NC_STACK_ypaworld {
    cellArea targetCell;
    size_t GetSectorInfo(yw_130arg *arg) override {
        arg->pcell = &targetCell;
        arg->CellId = Common::Point(0, 0);
        return 1;
    }
    void ypaworld_func149(ypaworld_arg136 *arg) override { arg->isect = false; }
};
int checks = 0, failures = 0;
void Check(bool value, const char *name) {
    ++checks;
    if (!value) { ++failures; std::printf("FAIL %s\n", name); }
}
template<class Actor> struct TestActor : Actor { void BindWorld(NC_STACK_ypaworld &w) { this->_world = &w; } };
template<class Actor> void Live(Actor &a, TestWorld &w, int type, int owner, vec3d pos, float radius) {
    a.BindWorld(w);
    a._vehicleID = 1;
    a._bact_type = type;
    a._rotation = mat3x3::Ident();
    a._status = BACT_STATUS_NORMAL;
    a._status_flg = 0;
    a._owner = owner;
    a._energy = a._energy_max = 1000;
    a._position = a._old_pos = pos;
    a._radius = radius;
    a._cellRef = w.targetCell.unitsList.push_back(&a);
}
}

int main() {
    TestWorld world;
    world._vhclProtos.resize(256);
    {
        ScriptParser::HandlersList handlers{new World::Parsers::VhclProtoParser(&world)};
        Check(ScriptParser::ParseStringList({"new_vehicle 1", "model = tank", "end"}, handlers, 0), "parser fixture");
    }
    world.GetWeaponsProtos().resize(2);
    world.GetWeaponsProtos()[1]._weaponFlags = World::TWeapProto::WEAPON_FLAGS_MISSILE;

    TestActor<NC_STACK_yparobo> queen;
    TestActor<NC_STACK_ypaflyer> player;
    TestActor<NC_STACK_ypagun> module;
    Live(queen, world, BACT_TYPES_ROBO, 2, vec3d(0, 0, 1000), 25); // Queen in game: radius 25
    Live(module, world, BACT_TYPES_GUN, 2, vec3d(0, -274, 1000), 138);
    module.setGUN_roboGun(1);
    module._parent = &queen;
    module._host_station = &queen;
    queen._roboGuns.resize(1);
    queen._roboGuns[0].gun_obj = &module;
    queen._roboGuns[0].protect = 1;
    Check(module.ShouldHideFromTargetUI(), "protect alone keeps the module hidden from the target UI");
    queen._roboGuns[0].showUi = 1;
    Check(!module.ShouldHideFromTargetUI(), "unit_gun_show_ui shows the module to the target UI");
    queen._roboGuns[0].showUi = 0;
    queen._roboGuns[0].protect = 0;
    Check(module.ShouldHideFromTargetUI(), "plain robo gun stays hidden from the target UI");
    queen._roboGuns[0].protect = 1;
    queen._roboGuns[0].showUi = 1;

    // Vehicle module: hidden by default, shown only with unit_gun_show_ui.
    {
        TestActor<NC_STACK_ypaflyer> carrier;
        TestActor<NC_STACK_ypagun> vehicleModule;
        vehicleModule._bact_type = BACT_TYPES_GUN;
        vehicleModule._isUnitGunChild = true;
        vehicleModule._parent = &carrier;
        carrier._unitGuns.resize(1);
        carrier._unitGuns[0].gun_obj = &vehicleModule;
        carrier._unitGuns[0].protect = 1;
        Check(vehicleModule.ShouldHideFromTargetUI(), "vehicle module stays hidden without unit_gun_show_ui");
        carrier._unitGuns[0].showUi = 1;
        Check(!vehicleModule.ShouldHideFromTargetUI(), "unit_gun_show_ui shows a vehicle module");
        Check(vehicleModule.ShouldHideFromStrategicUI(), "shown vehicle module stays off the strategic UI");
        carrier._unitGuns.clear();
    }
    module._shield = 75;

    Live(player, world, BACT_TYPES_FLYER, 1, vec3d(0, -150, 0), 20);
    player._weapon = player._current_weapon_id = 1;
    player._oflags = BACT_OFLAG_USERINPT;

    // Aim at the roof module: slightly up from a flyer below roof height.
    bact_arg106 t{};
    t.field_0 = 5;
    t.field_4 = vec3d::Normalise(vec3d(0, -124, 1000));
    Check(player.UserTargeting(&t) == 1, "roof aim acquires a lock");
    std::printf("roof aim -> %s\n", t.ret_bact == &module ? "module" : t.ret_bact == &queen ? "queen" : "none");
    Check(t.ret_bact == &module, "roof aim locks the module");

    // Aim at the station's belly: the station keeps the lock.
    player._userHomingPrimaryTargetGid = 0;
    t.field_4 = vec3d::Normalise(vec3d(0, 300, 1000));
    player.UserTargeting(&t);
    std::printf("belly aim -> %s\n", t.ret_bact == &module ? "module" : t.ret_bact == &queen ? "queen" : "none");
    Check(t.ret_bact == &queen, "belly aim keeps the station");

    // Station held by a manual (Cycle Target) lock: aiming through the module moves the lock.
    queen._gid = 777;
    auto queenRef = world._unitsList.push_back(&queen);
    player._userHomingPrimaryTargetGid = 777;
    t.field_4 = vec3d::Normalise(vec3d(0, -124, 1000));
    player.UserTargeting(&t);
    std::printf("manual station lock + roof aim -> %s\n", t.ret_bact == &module ? "module" : t.ret_bact == &queen ? "queen" : "none");
    Check(t.ret_bact == &module, "roof aim overrides a manual station lock");
    t.field_4 = vec3d::Normalise(vec3d(0, 300, 1000));
    player.UserTargeting(&t);
    Check(t.ret_bact == &queen, "manual station lock holds off the module");
    queenRef.Detach();

    // Mouse hover (ypaworld_func150): the module sphere sits inside the station sphere.
    world._mapSize = Common::Point(8, 8);
    world._cells.Resize(world._mapSize);
    queen._position = vec3d(3000, 0, -4000);
    module._position = vec3d(3000, -274, -4000);
    auto &cellUnits = world._cells(2, 3).unitsList;
    auto qRef = cellUnits.push_back(&queen);
    auto mRef = cellUnits.push_back(&module);
    const vec3d eye(3000, -600, -2000);
    auto Hover = [&](vec3d at) {
        yw_arg150 a{};
        a.pos = eye;
        a.field_18 = vec3d::Normalise(at - eye) * 5000.0;
        a.unit = &player;
        world.ypaworld_func150(&a);
        return a.field_24;
    };
    NC_STACK_ypabact *hit = Hover(module._position);
    std::printf("hover roof -> %s\n", hit == &module ? "module" : hit == &queen ? "queen" : "none");
    Check(hit == &module, "mouse over the roof module selects the module");
    hit = Hover(queen._position);
    std::printf("hover belly -> %s\n", hit == &module ? "module" : hit == &queen ? "queen" : "none");
    Check(hit == &queen, "mouse over the belly selects the station");
    qRef.Detach();
    mRef.Detach();

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
