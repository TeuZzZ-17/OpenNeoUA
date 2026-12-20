// AI fire volumes: parsing, launch selection and projectile-side compatibility.
#include "game/ypabact_internal.h"
#include "game/yw_internal.h"
#include "game/ypatank.h"
#include "game/ypacar.h"
#include "system/inivals.h"
#include "../parsers.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <memory>
#undef main

namespace {
int checks = 0, failures = 0;
void Check(bool value, const char *label) {
    ++checks;
    if (!value) { ++failures; std::printf("FAIL %s\n", label); }
}
bool Near(const vec3d &a, const vec3d &b) { return (a - b).length() < 1e-3f; }
bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

struct WorldProbe : NC_STACK_ypaworld {
    NC_STACK_base visual;
    WorldProbe() {
        _vhclModels.resize(256, &visual);
        _mapSize = Common::Point(8, 8); _cells.Resize(_mapSize);
        _vhclProtos.resize(256); _weaponProtos.resize(256);
        _buildProtos.resize(256); _roboProtos.resize(1);
    }
    void ypaworld_func180(yw_arg180 *) override {}
    bool ridge = false;
    void ypaworld_func149(ypaworld_arg136 *arg) override {
        arg->isect = ridge;
        arg->tVal = 0.5f;
        arg->isectPos = arg->stPos + arg->vect * arg->tVal;
    }
};
bool ParseWeapons(WorldProbe &w, Engine::StringList lines) {
    ScriptParser::HandlersList handlers{new World::Parsers::WeaponProtoParser(&w)};
    return ScriptParser::ParseStringList(lines, handlers, 0);
}
bool ParseVehicles(WorldProbe &w, Engine::StringList lines) {
    ScriptParser::HandlersList handlers{new World::Parsers::VhclProtoParser(&w)};
    return ScriptParser::ParseStringList(lines, handlers, 0);
}
bool ParseBuildings(WorldProbe &w, Engine::StringList lines) {
    ScriptParser::HandlersList handlers{new World::Parsers::BuildProtoParser(&w)};
    return ScriptParser::ParseStringList(lines, handlers, 0);
}
struct Unit : NC_STACK_ypabact {
    void Bind(WorldProbe &w, int owner, int gid, const vec3d &pos) {
        _world = &w; _owner = owner; _gid = gid; _vehicleID = 0;
        _wrldSize = vec2d(9600, -9600);
        _position = _old_pos = pos; _rotation = mat3x3::Ident();
        _bact_type = BACT_TYPES_FLYER; _status = BACT_STATUS_NORMAL;
        _status_flg = 0; _oflags = 0; _radius = _viewer_radius = 30;
        _energy = _energy_max = 1000;
        _vp_normal = _vp_fire = _vp_wait = _vp_dead = _vp_megadeth = _vp_genesis = nullptr; _soundcarrier.Resize(7);
        _fire_pos = vec3d(0, 0, 0);
        _fire_x_mode = World::TVhclProto::FIRE_X_MODE_VANILLA; _fire_x_advanced = false;
        _fire_x_start = 0; _fire_x_step = 0; _fire_x_slots = 0; _fire_x_slot_index = 0;
        _fire_x_random_seeded = false; _fire_x_random_state = 0; _fire_x_random_order.clear();
        _cellId = World::PositionToSectorID(pos);
        _pSector = &w.SectorAt(_cellId);
        _cellRef = w.SectorAt(World::PositionToSectorID(pos)).unitsList.push_back(this);
    }
};
struct FightProbe : Unit {
    int launches = 0;
    size_t LaunchMissile(bact_arg79 *) override { ++launches; return 1; }
};
struct SectorFightProbe : FightProbe {
    bact_arg79 lastLaunch{};
    int minigunCalls = 0, minigunStops = 0;
    size_t FireMinigun(bact_arg105 *) override { ++minigunCalls; return 1; }
    void SetState(setState_msg *arg) override {
        if (arg->unsetFlags & BACT_STFLAG_FIRE) ++minigunStops;
        _status_flg = (_status_flg & ~arg->unsetFlags) | arg->setFlags;
    }
    // Isolate fire control from the map's building layout; keep the selected part fixed.
    void GetBestSectorPart(vec3d *) override {}
    size_t LaunchMissile(bact_arg79 *arg) override {
        lastLaunch = *arg;
        return FightProbe::LaunchMissile(arg);
    }
};
struct MgunWallWorld : WorldProbe {
    void ypaworld_func149(ypaworld_arg136 *arg) override {
        arg->isect = true; arg->tVal = 0.25f;
        arg->isectPos = arg->stPos + arg->vect*arg->tVal;
    }
    size_t ypaworld_func145(NC_STACK_ypabact *) override { return 0; }
};
struct MgunDamageProbe : Unit {
    int buildingDamageCalls = 0;
    void ChangeSectorEnergy(yw_arg129 *) override { ++buildingDamageCalls; }
};
struct TankProbe : NC_STACK_ypatank {
    using NC_STACK_ypatank::_tankExpectTgt;
    void Bind(WorldProbe &w) {
        _world = &w; _vehicleID = 0; _owner = 1;
        _position = vec3d(2400, 0, -2400); _rotation = mat3x3::Ident();
        _bact_type = BACT_TYPES_TANK; _oflags = _status_flg = 0;
        _status = BACT_STATUS_NORMAL; _fire_pos = vec3d();
        _primTtype = _secndTtype = BACT_TGT_TYPE_NONE;
        _weapon = 10; _mgun_set = true; _mgun = 1;
    }
};
struct CarProbe : NC_STACK_ypacar {
    void Bind(WorldProbe &w) { _world = &w; }
};
struct GunProbe : NC_STACK_ypagun {
    int launches = 0;
    int stateChanges = 0;
    bact_arg79 lastLaunch{};
    size_t LaunchMissile(bact_arg79 *arg) override {
        ++launches;
        lastLaunch = *arg;
        return 1;
    }
    void SetState(setState_msg *) override { ++stateChanges; }
    void Bind(WorldProbe &w, const World::TVhclProto &proto, int owner, int gid, const vec3d &pos) {
        _world = &w; _owner = owner; _gid = gid; _vehicleID = 20;
        _position = _old_pos = pos; _rotation = mat3x3::Ident();
        _bact_type = BACT_TYPES_GUN; _status = BACT_STATUS_NORMAL;
        _status_flg = 0; _oflags = 0; _radius = _viewer_radius = 30;
        _energy = _energy_max = 1000;
        _vp_normal = _vp_genesis = nullptr; _soundcarrier.Resize(7);
        _fire_pos = vec3d(0, 0, 0);
        _weapon = proto.weapon; _extra_weapons = proto.extra_weapons;
        _weapon_ai_switch_mode = proto.weapon_ai_switch_mode;
        _num_weapons = (uint8_t)proto.num_weapons_min;
        _weapon_projectile_counts[0] = (uint8_t)proto.num_weapons_min;
        _weapon_projectile_count_maxs[0] = (uint8_t)proto.num_weapons_max;
        for (size_t i = 0; i < proto.extra_num_weapons.size(); ++i) {
            const int minCount = proto.extra_num_weapons_min[i] > 0
                ? proto.extra_num_weapons_min[i] : proto.num_weapons_min;
            const int maxCount = proto.extra_num_weapons_max[i] > 0
                ? proto.extra_num_weapons_max[i] : proto.num_weapons_max;
            _weapon_projectile_counts[i + 1] = (uint8_t)minCount;
            _weapon_projectile_count_maxs[i + 1] = (uint8_t)maxCount;
        }
        _weapon_slot_index = 0;
        _gunType = GUN_TYPE_REAL; _gunFireTime = 600; _gunFireCount = 0;
        _gunRott = vec3d(0, 1, 0); _gunBasis = vec3d(0, 0, 1);
        _gunMaxUp = _gunMaxDown = C_PI_2; _gunMaxSide = C_PI;
        _cellRef = w.SectorAt(World::PositionToSectorID(pos)).unitsList.push_back(this);
    }
};

void TestVerticalCompatibility(WorldProbe &w, const World::TWeapProto *wp) {
    for (const char *invalid : {"30|0|1200", "30|-1|1200", "30|nan|1200", "30|inf|1200",
                                "30|90", "30|90|1200|1", "30|90|0", "180|90|1200"}) {
        Check(ParseWeapons(w, {"new_weapon 50", "model = bomb",
                               std::string("ai_fire_trigger_cone_vertical_xyz = ") + invalid, "end"}) &&
              w._weaponProtos[50].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE,
              "invalid or incomplete vertical cone preserves legacy behavior");
    }
    Check(ParseWeapons(w, {"modify_weapon 50", "ai_fire_trigger_cone_vertical_xyz = 30|90|1200", "end",
                           "modify_weapon 50", "ai_fire_trigger_cone_vertical_xyz = 0", "end"}) &&
          !w._weaponProtos[50].HasAIFireTriggerArea(), "single zero disables a previously valid vertical cone");
    const vec3d P(2400, -300, -2400);
    Unit shooter; shooter.Bind(w, 1, 1, P);
    shooter._fire_pos = vec3d(10, 5, 20);

    TFireTriggerArea box;
    Check(!shooter.GetAIFireTriggerArea(wp[7], &box), "absent volume keeps legacy test");
    Check(shooter.GetAIFireTriggerArea(wp[1], &box), "vertical cone built for bomb");
    const vec3d top = P + vec3d(0, 5, 20);
    Check(Near(box.top, top), "vertical cone top is the fire point");
    Check(Near(box.minX, -10) && Near(box.maxX, 10) && Near(box.depth, 1200), "vertical cone depth and fire_x span");
    Check(!box.bothWays, "a plain bomb only fires downward");
    Check(ypabact_FireTriggerAreaContains(box, top + vec3d(0, 500, 0), 0), "point below the fire point is inside");
    Check(!ypabact_FireTriggerAreaContains(box, top + vec3d(0, -1, 0), 0), "point above the fire point is outside");
    Check(ypabact_FireTriggerAreaContains(box, top + vec3d(60, 300, 100), 0), "point inside the cross section is inside");
    Check(!ypabact_FireTriggerAreaContains(box, top + vec3d(100, 300, 0), 0), "point past the lateral cone wall is outside");
    Check(!ypabact_FireTriggerAreaContains(box, top + vec3d(150, 300, 0), 55) &&
          ypabact_FireTriggerAreaContains(box, top + vec3d(150, 300, 0), 60),
          "sphere contact at the cone wall");
    Check(ypabact_FireTriggerAreaContains(box, top + vec3d(0, 1200, 0), 0) &&
          !ypabact_FireTriggerAreaContains(box, top + vec3d(0, 1200.1, 0), 0),
          "vertical cone has an inclusive finite vertical cap");
    Check(ypabact_FireTriggerAreaContains(box, top + vec3d(0, 1210, 0), 10) &&
          !ypabact_FireTriggerAreaContains(box, top + vec3d(0, 1210.1, 0), 10),
          "vertical cone tests sphere contact at its depth cap");

    Unit enemy; enemy.Bind(w, 2, 2, top + vec3d(0, 1211, 0)); enemy._radius = 10;
    bact_arg101 miss{}; miss.unkn = 1; miss.pos = top + vec3d(1000, 500, 0);
    size_t fire = 1;
    Check(shooter.CheckAIFireTriggerArea(wp[1], &miss, &fire) && fire == 0,
          "fallback does not acquire an enemy beyond the vertical cone depth");
    enemy._position.y -= 1;
    Check(shooter.CheckAIFireTriggerArea(wp[1], &miss, &fire) && fire == 1 &&
          miss.fire_trigger_area_target == &enemy, "fallback acquires enemy sphere touching the cap");
    const std::vector<NC_STACK_ypabact *> excluded;
    enemy._position = top + vec3d(0, 1200, 0);
    Check(ypabact_IsDownwardLaserMultiCandidate(&shooter, &enemy, false, top, 2000, box, excluded),
          "vertical laser secondary selection shares the finite cone geometry");
    enemy._position.y += 11;
    Check(!ypabact_IsDownwardLaserMultiCandidate(&shooter, &enemy, false, top, 2000, box, excluded),
          "vertical laser cannot select secondary targets beyond the cone cap");
    enemy._position = top + vec3d(0, 100, 0);
    Check(!ypabact_IsDownwardLaserMultiCandidate(&shooter, &enemy, false, top, 80, box, excluded),
          "secondary selection respects actual beam reach as well as volume depth");

    shooter._rotation = mat3x3::RotateY(C_PI_2);
    Check(shooter.GetAIFireTriggerArea(wp[1], &box), "vertical cone built after yaw");
    vec3d nose = shooter._rotation.AxisZ().X0Z(); nose.normalise();
    vec3d side = shooter._rotation.AxisX().X0Z(); side.normalise();
    Check(Near(box.up, nose) && Near(box.forward, vec3d(0, 1, 0)) && Near(box.right, side), "vertical cone follows heading");
    Check(ypabact_FireTriggerAreaContains(box, box.top + nose * 180 + vec3d(0, 300, 0), 0), "vertical cone contains point along nose");
    Check(!ypabact_FireTriggerAreaContains(box, box.top + side * 180 + vec3d(0, 300, 0), 0), "vertical cone excludes point along side");

    shooter._rotation = mat3x3::RotateX(0.5);
    Check(shooter.GetAIFireTriggerArea(wp[1], &box), "vertical cone built while pitched");
    Check(Near(box.up.y, 0) && Near(box.right.y, 0), "vertical cone remains vertical under pitch");
    Check(Near(box.top, P + shooter._rotation.Transpose().Transform(vec3d(0, 5, 20))), "vertical cone top follows pitched fire point");
}

void TestTankElevation() {
    WorldProbe w;
    Check(ParseWeapons(w, {"new_weapon 10", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 3.8|2.5|900", "end",
                           "new_weapon 11", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 20|10|900", "end",
                           "new_weapon 12", "model = rocket", "end",
                           "new_weapon 13", "model = laser", "life_time = 6000", "ai_fire_trigger_cone_forward_xyz = 3.8|2.5|900", "end",
                           "new_weapon 14", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 58.1|58.1|900", "end",
                           "new_weapon 15", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 170|170|900", "end",
                           "new_weapon 16", "model = missile", "ai_fire_trigger_cone_forward_xyz = 58.1|58.1|900", "end"}),
          "tank elevation weapon fixtures parsed");
    TankProbe tank; tank.Bind(w);
    Unit enemy; enemy.Bind(w, 2, 500, tank._position + vec3d(0, -300, 500));
    tank._primTtype = BACT_TGT_TYPE_UNIT; tank._primT.pbact = &enemy;
    const vec3d hullForward = tank._rotation.AxisZ();
    const vec3d mgunAim = ypabact_GetMinigunFireDir(&tank, hullForward);
    const float userAngle = tank._gun_angle_user;
    TFireTriggerArea box;
    bact_arg101 fire{}; fire.unkn = 2; fire.radius = 10; fire.pos = enemy._position;
    fire.weapon = 16;
    fire.target = &enemy;
    fire.launch_pos = tank._position;
    fire.has_launch_pos = true;
    w.ridge = true;
    System::IniConf::GameNewAI.Value = true;
    Check(!tank.CheckFireAI(&fire) && !tank._tankExpectTgt, "ridge blocks forward missile and releases movement");
    Unit flyer;
    auto sky = std::make_unique<WorldProbe>();
    sky->_weaponProtos[16] = w._weaponProtos[16];
    flyer.Bind(*sky,1,501,tank._position);
    Unit airTarget;
    airTarget.Bind(*sky,2,502,tank._position + vec3d(0,0,500));
    bact_arg101 airFire = fire;
    airFire.pos = airTarget._position;
    airFire.target = &airTarget;
    sky->ridge = true;
    Check(!flyer.CheckFireAI(&airFire), "forward missile cannot bypass terrain on a mobile flyer");
    sky->ridge = false;
    w.ridge = false;
    Check(flyer.CheckFireAI(&airFire), "mobile flyer can fire through clear air");
    Check(tank.CheckFireAI(&fire) && tank._tankExpectTgt, "clear shot resumes after moving");
    System::IniConf::GameNewAI.Value = false;
    w.ridge = true;
    Check(tank.CheckFireAI(&fire), "legacy trigger area unchanged");
    w.ridge = false;
    fire.target = nullptr;
    fire.has_launch_pos = false;
    for (int weapon : {10, 11}) {
        fire.weapon = weapon;
        Check(tank.GetAIFireTriggerArea(w._weaponProtos[weapon], &box) && box.forward.y < -0.4f &&
              ypabact_FireTriggerAreaContains(box, enemy._position, 0),
              "tank debug forward volume raises to the combat target before fire");
        Check(tank.CheckFireAI(&fire) == 1, "real tank AI acquires elevated enemy through box and cone");
        fire.pos = tank._position + vec3d(0, 100, 500);
        Check(tank.CheckFireAI(&fire) == 1, "tank fire query lowers to its exact point independently of the stored target");
        fire.pos = enemy._position;
        w._vhclProtos[0].scope_angle_min_max_set = true;
        w._vhclProtos[0].scope_angle_min_max = {{-10, 10}};
        Check(tank.CheckFireAI(&fire) == 0, "AI scope strictly blocks out-of-range units");
        fire.unkn = 1;
        Check(tank.CheckFireAI(&fire) == 0, "AI scope strictly blocks out-of-range sectors too");
        fire.unkn = 2;
        w._vhclProtos[0].scope_angle_min_max_set = false;
    }
    fire.weapon = 13;
    Check(tank.CheckFireAI(&fire) == 1, "laser fixture acquires the elevated enemy without a scope");
    w._vhclProtos[0].scope_angle_min_max_set = true;
    w._vhclProtos[0].scope_angle_min_max = {{-10, 10}};
    Check(tank.CheckFireAI(&fire) == 0, "AI laser keeps the scope as a fire gate");
    w._vhclProtos[0].scope_angle_min_max = {{15, 100}};
    fire.weapon = 10; fire.unkn = 1; fire.pos = tank._position + vec3d(0, 40, 600);
    Check(tank.CheckFireAI(&fire) == 0, "upward-only scope blocks sector points below the minimum pitch");
    fire.unkn = 2; fire.pos = enemy._position;
    w._vhclProtos[0].scope_angle_min_max_set = false;
    // Compare against the real player reticle rather than a copied angle formula.
    vec3d reticleLimits[2];
    tank._gun_angle_user = tank.USER_GROUND_AIM_MIN;
    reticleLimits[0] = tank.GetUserWeaponAimDirection(); reticleLimits[0].normalise();
    tank._gun_angle_user = tank.USER_GROUND_AIM_MAX;
    reticleLimits[1] = tank.GetUserWeaponAimDirection(); reticleLimits[1].normalise();
    tank._gun_angle_user = userAngle;
    for (int weapon : {10, 11, 14, 15, 16}) {
        fire.weapon = weapon;
        for (int end = 0; end < 2; ++end) {
            const double sign = end == 0 ? 1.0 : -1.0;
            for (double forward : {0.0, 0.01, 100.0}) {
                enemy._position = tank._position + vec3d(0, sign*600, forward);
                fire.pos = enemy._position;
                Check(tank.CheckFireAI(&fire) == 0,
                      "AI ground volumes reject vertical and near-vertical targets even with broad shapes and no authored scope");
                Check(tank.GetAIFireTriggerArea(w._weaponProtos[weapon], &box) && Near(box.forward, reticleLimits[end]),
                      "debug volume stops at the same upper/lower limit as the vanilla reticle");
                fire.unkn = 1;
                Check(tank.CheckFireAI(&fire) == 0, "sector targets cannot bypass the ground elevation limit");
                fire.unkn = 2;
            }
            enemy._position = tank._position + reticleLimits[end]*500;
            fire.pos = enemy._position;
            Check(tank.CheckFireAI(&fire) == 1, "AI ground forward volume accepts both inclusive reticle endpoints");
        }
    }
    w._vhclProtos[0].scope_angle_min_max_set = true;
    w._vhclProtos[0].scope_angle_min_max = {{-10, 10}};
    enemy._position = tank._position + vec3d(0, -600, 100);
    tank._gun_angle_user = tank.USER_GROUND_AIM_MAX*0.1f;
    vec3d restrictedAxis = tank.GetUserWeaponAimDirection(); restrictedAxis.normalise();
    tank._gun_angle_user = userAngle;
    Check(tank.GetAIFireTriggerArea(w._weaponProtos[13], &box) && Near(box.forward, restrictedAxis),
          "authored scope narrows the laser debug elevation as well as firing permission");
    Check(tank.GetAIFireTriggerArea(w._weaponProtos[10], &box) && Near(box.forward, restrictedAxis),
          "authored scope narrows AI projectile debug elevation too");
    w._vhclProtos[0].scope_angle_min_max_set = false;

    tank._weapon = 16;
    bact_arg79 shot{}; shot.weapon = 16; shot.weapon_source_slot = 0; shot.g_time = 1000;
    shot.tgType = BACT_TGT_TYPE_UNIT; shot.target.pbact = &enemy; shot.direction = enemy._position-tank._position;
    tank._weapon_time = 100; tank._energy = 1000;
    std::srand(123); const int expectedRandom = std::rand(); std::srand(123);
    Check(tank.LaunchMissile(&shot) == 0 && tank._weapon_time == 100 && tank._energy == 1000 &&
          std::rand() == expectedRandom, "direct launch cannot bypass elevation or consume cadence, energy or random values");
    auto targets = ypabact_CollectMissileMultiTargets(&tank, &shot, w._weaponProtos[16], 4);
    Check(targets.empty(), "missile multi-target cannot select a vertically unreachable primary target");
    World::TWeapProto legacyMissile = w._weaponProtos[16]; legacyMissile.ai_fire_trigger_cone_forward = vec3d();
    targets = ypabact_CollectMissileMultiTargets(&tank, &shot, legacyMissile, 4);
    Check(!targets.empty() && targets[0] == &enemy, "missile multi-target without a volume retains its legacy elevation rules");
    const std::vector<NC_STACK_ypabact *> excluded;
    vec3d laserAim = enemy._position-tank._position; laserAim.normalise();
    Check(ypabact_FindNearestLaserMultiTarget(&tank, tank._position, laserAim, 1000, false, excluded, true) == nullptr &&
          ypabact_FindNearestLaserMultiTarget(&tank, tank._position, laserAim, 1000, false, excluded) == &enemy,
          "laser secondary search enforces the bounded AI elevation only when requested by a forward volume");
    Check(ypabact_LaserAutoTarget(&tank, tank._position, laserAim, 1000, 0.4f, true) == nullptr &&
          ypabact_LaserAutoTarget(&tank, tank._position, laserAim, 1000, 0.4f) == &enemy,
          "AI laser auto-aim cannot acquire a target above its mechanical travel");
    CarProbe car; car.Bind(w); car._vehicleID = 0; car._bact_type = BACT_TYPES_CAR;
    car._position = tank._position; car._rotation = mat3x3::Ident(); car._oflags = 0; car._fire_pos = vec3d();
    fire.weapon = 10; fire.pos = enemy._position;
    Check(car.GetAIFireTriggerArea(w._weaponProtos[10], &box, &fire.pos) && Near(box.forward, reticleLimits[1]) &&
          car.CheckFireAI(&fire) == 0, "wheeled ground units share the bounded aim and cannot fire vertically");
    tank._rotation = mat3x3::RotateY(0.6)*mat3x3::RotateX(0.2)*mat3x3::RotateZ(0.1);
    enemy._position = tank._position + tank._rotation.Transpose().Transform(vec3d(0, -300, 500));
    vec3d raisedDirection = enemy._position - tank._position; raisedDirection.normalise();
    Check(tank.GetAIFireTriggerArea(w._weaponProtos[10], &box) &&
          Near(box.forward, raisedDirection) &&
          Near(box.right, tank._rotation.AxisX()), "tank elevation preserves hull yaw, pitch and roll without extra horizontal aim");
    tank._rotation = mat3x3::Ident();
    enemy._position = tank._position + vec3d(0, -300, 500);
    fire.pos = enemy._position;
    fire.weapon = 12;
    Check(tank.CheckFireAI(&fire) == 1 && !tank.GetAIFireTriggerArea(w._weaponProtos[12], &box),
          "tank without a volume retains its existing elevated-target firing test");
    tank._oflags = BACT_OFLAG_USERINPT;
    Check(tank.GetAIFireTriggerArea(w._weaponProtos[10], &box) && Near(box.forward, hullForward),
          "AI elevation does not change manually controlled weapon axes");
    tank._oflags = 0;
    tank._primTtype = BACT_TGT_TYPE_NONE;
    Check(tank.GetAIFireTriggerArea(w._weaponProtos[10], &box) && Near(box.forward, hullForward),
          "tank volume returns to hull elevation when its combat target is cleared");
    tank._primTtype = BACT_TGT_TYPE_UNIT;
    enemy._position = tank._position + vec3d(300, -300, 500);
    fire.pos = enemy._position; fire.weapon = 10;
    Check(tank.CheckFireAI(&fire) == 0, "vertical tank aim cannot rotate a narrow box sideways to accept an unaligned target");
    enemy._position = tank._position + vec3d(0, -200, 500);
    fire.pos = enemy._position; fire.weapon = 13;
    tank._laser_active = true; tank._laser_weapon = 13;
    Check(tank.CheckFireAI(&fire) == 1 && ypabact_ShouldPersistAILaserFire(&tank, 13, &fire, &enemy),
          "tank continuous laser acquisition and retention use the same raised axis");
    enemy._position = tank._position + vec3d(0, -600, 100); fire.pos = enemy._position;
    Check(tank.CheckFireAI(&fire) == 0 && !ypabact_ShouldPersistAILaserFire(&tank, 13, &fire, &enemy),
          "an already active laser stops when its target exceeds the vanilla reticle elevation");
    tank.GetAIFireTriggerArea(w._weaponProtos[10], &box);
    Check(Near(tank._rotation.AxisZ(), hullForward) && Near(tank._gun_angle_user, userAngle) &&
          Near(ypabact_GetMinigunFireDir(&tank, hullForward), mgunAim),
          "primary volume elevation never changes hull, player reticle or independent MGUN direction");
    fire.weapon = -1; tank._weapon = -1;
    fire.pos = tank._position + vec3d(0, -100, 500);
    const size_t vanillaMgun = tank.CheckFireAI(&fire);
    Check(vanillaMgun == 1, "MGUN-only tank still accepts its normal vanilla forward target");
    w._weaponProtos[10].ai_fire_trigger_cone_forward = vec3d();
    Check(tank.CheckFireAI(&fire) == vanillaMgun && tank.HasMinigun(),
          "MGUN-only fallback is identical with or without configured primary volumes");

    World::TVhclProto gunProto; gunProto.weapon = 14; gunProto.num_weapons_min = gunProto.num_weapons_max = 1;
    GunProbe gun; gun.Bind(w, gunProto, 1, 502, tank._position);
    gun._gunMaxUp = 0.4f; gun._gunMaxDown = 0.2f; gun._gunMaxSide = 0.3f;
    for (const vec3d &direction : {vec3d(0, -0.6, 1), vec3d(0, 0.4, 1), vec3d(0.6, 0, 1)}) {
        enemy._position = gun._position + direction*400;
        fire.pos = enemy._position; fire.weapon = 14;
        size_t fireAllowed = 1;
        Check(gun.CheckAIFireTriggerArea(w._weaponProtos[14], &fire, &fireAllowed) && fireAllowed == 0 &&
              !gun.TestTargetSector(&enemy), "wide turret volume cannot bypass native up, down or side stops");
    }
    enemy._position = gun._position + vec3d(0, -0.3, 1)*400;
    fire.pos = enemy._position;
    size_t fireAllowed = 0;
    Check(gun.CheckAIFireTriggerArea(w._weaponProtos[14], &fire, &fireAllowed) && fireAllowed == 1 &&
          gun.TestTargetSector(&enemy), "turret forward volume accepts targets within its existing mechanical stops");
    enemy._position = gun._position + vec3d(0, -0.1, 1)*4000;
    Check(gun.IsPrimaryWeaponElevationAllowed(enemy._position-gun._position, true) &&
          !gun.TestTargetSector(&enemy), "shared turret aim limits do not import its legacy target-search distance");
}

void TestDownwardCone(WorldProbe &w) {
    Check(ParseWeapons(w, {
        "new_weapon 22", "ai_fire_trigger_cone_vertical_xyz = 90|60|500", "model = bomb", "end",
        "new_weapon 23", "model = vertical_bomb", "ai_fire_trigger_cone_vertical_xyz = 90|60|500", "end",
        "new_weapon 24", "model = laser", "life_time = 2000",
        "ai_fire_trigger_cone_vertical_xyz = 90|60|500", "end",
        "new_weapon 25", "model = rocket", "ai_fire_trigger_cone_vertical_xyz = 90|60|500", "end",
        "new_weapon 26", "model = laser", "ai_fire_trigger_cone_vertical_xyz = 90|60|500", "end",
        "new_weapon 27", "model = bomb", "ai_fire_trigger_cone_forward_xyz = 53.1|53.1|200",
        "ai_fire_trigger_cone_vertical_xyz = 90|60|500", "end",
        "new_weapon 28", "model = bomb", "ai_fire_trigger_cone_vertical_xyz = 180|60|500", "end",
        "new_weapon 29", "model = bomb", "ai_fire_trigger_cone_vertical_xyz = 90|nan|500", "end",
        "new_weapon 30", "model = bomb", "ai_fire_trigger_cone_vertical_xyz = 0", "end"
    }), "downward-cone parser fixtures loaded");
    for (int weapon : {22, 23, 24, 26})
        Check(w._weaponProtos[weapon].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_CONE_VERTICAL,
              "bomb, vertical bomb and vertical laser accept the vertical cone");
    for (int weapon : {25, 27, 28, 29, 30})
        Check(!w._weaponProtos[weapon].HasAIFireTriggerArea(),
              "unsupported, conflicting, invalid or disabled downward cone retains legacy control");
    Check(ParseWeapons(w, {"modify_weapon 27", "ai_fire_trigger_cone_forward_xyz = 0", "end"}) &&
          w._weaponProtos[27].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_CONE_VERTICAL,
          "clearing the other volume allows switching to the vertical cone");

    Unit shooter; shooter.Bind(w, 1, 410, vec3d(2400, -500, -2400));
    shooter._fire_pos = vec3d(0, 5, 20);
    TFireTriggerArea area;
    const auto &weapon = w._weaponProtos[22];
    Check(shooter.GetAIFireTriggerArea(weapon, &area) && area.IsVertical(),
          "downward cone reuses the shared finite-cone representation");
    Check(Near(area.forward, vec3d(0, 1, 0)) && Near(area.depth, 500),
          "downward cone depth follows world-down rather than the nose");
    Check(ypabact_FireTriggerAreaContains(area, area.top + vec3d(0, 100, 0), 0),
          "point directly below the muzzle is inside the cone");
    Check(ypabact_FireTriggerAreaContains(area, area.top + area.forward*100 + area.right*60 + area.up*20, 0),
          "downward cone includes a point inside its elliptical cross section");
    Check(!ypabact_FireTriggerAreaContains(area, area.top + area.forward*100 + area.right*90 + area.up*50, 0),
          "downward cone excludes the rectangular corner outside its ellipse");
    Check(!ypabact_FireTriggerAreaContains(area, area.top - area.forward*0.01, 30),
          "enemy centre above the downward-cone origin does not trigger");
    Check(ypabact_FireTriggerAreaContains(area, area.top + area.forward*510, 10) &&
          !ypabact_FireTriggerAreaContains(area, area.top + area.forward*511, 10),
          "downward cone preserves sphere contact at its finite depth cap");
    shooter._rotation = mat3x3::RotateY(0.7)*mat3x3::RotateX(0.5)*mat3x3::RotateZ(0.3);
    Check(shooter.GetAIFireTriggerArea(weapon, &area) && Near(area.forward, vec3d(0, 1, 0)) &&
          Near(area.right.y, 0) && Near(area.up.y, 0), "yaw/pitch/roll never tilt the downward cone");
    Check(Near(area.top, shooter.GetBodyPosition() + shooter._rotation.Transpose().Transform(vec3d(0, 5, 20))),
          "tilted carrier still supplies the actual world-space muzzle origin");
    shooter._rotation = mat3x3::Ident();
    shooter.GetAIFireTriggerArea(weapon, &area);
    Unit enemy; enemy.Bind(w, 2, 411, area.top + area.forward*200 + area.right*20);
    bact_arg101 outside{}; outside.unkn = 1; outside.pos = area.top + area.right*1000;
    outside.launch_pos = area.top; outside.has_launch_pos = true;
    size_t fire = 0;
    Check(shooter.CheckAIFireTriggerArea(weapon, &outside, &fire) && fire == 1 &&
          outside.fire_trigger_area_target == &enemy, "downward cone finds an alternate enemy within its full volume");
    bact_arg79 shot{}; ypabact_AimAtFireTriggerAreaTarget(outside, &shot);
    Check(shot.tgType == BACT_TGT_TYPE_UNIT && shot.target.pbact == &enemy,
          "downward-cone fallback reaches the common launch target");

    const std::vector<NC_STACK_ypabact *> excluded;
    Check(ypabact_IsDownwardLaserMultiCandidate(&shooter, &enemy, false, area.top, 1000, area, excluded),
          "vertical laser accepts secondary targets through the shared downward cone");
    Check(ypabact_FindNearestDownwardLaserTarget(&shooter, area.top, 1000, area, false, excluded) == &enemy,
          "configured downward cone replaces the legacy laser trigger radius during target search");
    enemy._position = area.top + area.forward*600;
    Check(!ypabact_IsDownwardLaserMultiCandidate(&shooter, &enemy, false, area.top, 1000, area, excluded),
          "vertical laser does not select secondary targets past the cone cap");
    TFireTriggerArea wide = area; wide.coneX = 4;
    enemy._position = area.top + area.forward*100 + area.right*200;
    Check(!ypabact_IsDownwardLaserMultiCandidate(&shooter, &enemy, false, area.top, 150, wide, excluded),
          "downward-cone secondary target still respects the beam's physical reach");
    shooter._laser_active = true; shooter._laser_weapon = 24;
    bact_arg101 held{}; held.unkn = 1; held.pos = area.top + area.forward*100;
    Check(ypabact_ShouldPersistAILaserFire(&shooter, 24, &held, nullptr),
          "vertical laser remains active while its target is inside the downward cone");
    held.pos = area.top + area.forward*600;
    Check(!ypabact_ShouldPersistAILaserFire(&shooter, 24, &held, nullptr),
          "vertical laser releases when its target exits the downward cone");
}

// model = vertical_bomb: the vertical cone reaches up and down; a plain bomb only drops.
// Bombs with homing keys are guided like the vertical bomb; vanilla bombs are not.
void TestVerticalBomb() {
    WorldProbe w;
    Check(ParseWeapons(w, {
        "new_weapon 230", "model = vertical_bomb", "ai_fire_trigger_cone_vertical_xyz = 60|60|1000", "end",
        "new_weapon 231", "model = bomb", "ai_fire_trigger_cone_vertical_xyz = 60|60|1000", "end",
        "new_weapon 232", "model = bomb", "homing_force = 0.5", "end",
        "new_weapon 233", "model = bomb", "homing_time = 3000", "end",
        "new_weapon 234", "model = bomb", "force = 32000", "end",
        "new_weapon 235", "model = missile", "homing_force = 0.5", "end"}),
        "vertical bomb fixtures parsed");
    const auto &wp = w._weaponProtos;
    Check(wp[230].IsVerticalBomb() && wp[230].IsBombClass() && wp[230].IsBombLike(), "vertical_bomb is a bomb-class weapon");
    Check(!wp[230].IsDownwardOnly() && wp[231].IsDownwardOnly(), "only a plain bomb is downward-only");
    Check(wp[230].IsGuidedBomb(), "a vertical_bomb is always guided");
    Check(!wp[231].IsGuidedBomb() && !wp[234].IsGuidedBomb(), "a vanilla bomb stays unguided, even with force");
    Check(wp[232].IsGuidedBomb() && wp[233].IsGuidedBomb(), "a bomb with homing_force or homing_time is guided");
    Check(!wp[235].IsBombClass() && !wp[235].IsGuidedBomb(), "a missile is not a bomb");

    Unit shooter; shooter.Bind(w, 1, 1, vec3d(2400, -300, -2400));
    shooter._fire_pos = vec3d(0, 5, 20);
    TFireTriggerArea both, down;
    Check(shooter.GetAIFireTriggerArea(wp[230], &both) && both.bothWays && both.IsVertical(), "vertical bomb cone reaches both ways");
    Check(shooter.GetAIFireTriggerArea(wp[231], &down) && !down.bothWays, "plain bomb cone is downward only");
    const vec3d top = both.top;
    Check(ypabact_FireTriggerAreaContains(both, top + vec3d(0, 500, 0), 0), "vertical bomb: target below is inside");
    Check(ypabact_FireTriggerAreaContains(both, top + vec3d(0, -500, 0), 0), "vertical bomb: target above is inside");
    Check(!ypabact_FireTriggerAreaContains(down, top + vec3d(0, -500, 0), 0), "plain bomb: target above stays outside");
    Check(ypabact_FireTriggerAreaContains(both, top + vec3d(0, -1000, 0), 0) &&
          !ypabact_FireTriggerAreaContains(both, top + vec3d(0, -1000.1, 0), 0), "upward reach ends at the same finite depth");
    Check(ypabact_FireTriggerAreaContains(both, top + vec3d(100, -500, 0), 0) &&
          !ypabact_FireTriggerAreaContains(both, top + vec3d(400, -500, 0), 0), "the upward half keeps the cone cross section");

    Unit above; above.Bind(w, 2, 2, top + vec3d(0, -400, 0));
    bact_arg101 query{}; query.unkn = 1; query.pos = top + vec3d(2000, 0, 0);
    size_t fire = 0;
    Check(shooter.CheckAIFireTriggerArea(wp[230], &query, &fire) && fire == 1 && query.fire_trigger_area_target == &above,
          "vertical bomb acquires an enemy above the muzzle");
    fire = 1;
    Check(shooter.CheckAIFireTriggerArea(wp[231], &query, &fire) && fire == 0, "plain bomb ignores an enemy above the muzzle");
}

void TestFrontVolumes(WorldProbe &w, const World::TWeapProto *wp) {
    Unit shooter; shooter.Bind(w, 1, 30, vec3d(2400, 0, -2400));
    TFireTriggerArea box;
    Check(shooter.GetAIFireTriggerArea(wp[10], &box), "forward cone built from parsed shape");
    const vec3d top = box.top;
    Check(box.shape == World::TWeapProto::AI_TRIGGER_CONE_FORWARD &&
          Near(box.minX, 0) && Near(box.maxX, 0) && Near(box.depth, 500),
          "forward cone keeps the axial depth and a single muzzle point");
    const float wide = (float)box.coneX * 250.0f;
    Check(ypabact_FireTriggerAreaContains(box, top + box.forward * 250, 0), "forward cone contains axial centre");
    Check(ypabact_FireTriggerAreaContains(box, top + box.forward * 250 + box.right * (wide * 0.99f), 0), "forward cone includes its side slope");
    Check(!ypabact_FireTriggerAreaContains(box, top + box.forward * 250 + box.right * (wide * 1.01f), 0), "forward cone excludes point past side");
    Check(ypabact_FireTriggerAreaContains(box, top + box.forward * 510, 10), "sphere touching forward cone cap is inside");
    Check(!ypabact_FireTriggerAreaContains(box, top + box.forward * 510.1f, 10), "sphere beyond forward cone cap is outside");
    Check(!ypabact_FireTriggerAreaContains(box, top - box.forward * 0.01f, 10), "front-volume centre behind muzzle remains outside");

    shooter._rotation = mat3x3::RotateY(0.7f) * mat3x3::RotateX(0.4f) * mat3x3::RotateZ(0.3f);
    Check(shooter.GetAIFireTriggerArea(wp[10], &box), "forward cone built with yaw, pitch and roll");
    Check(Near(box.right, shooter._rotation.AxisX()) && Near(box.up, shooter._rotation.AxisY()) &&
          Near(box.forward, shooter._rotation.AxisZ()), "forward cone axes preserve full unit rotation");
    Check(ypabact_FireTriggerAreaContains(box, box.top + box.forward * 250 + box.up * 20, 0), "rotated forward cone contains along its local axes");
    Check(!ypabact_FireTriggerAreaContains(box, box.top + box.forward * 250 + box.right * (wide * 1.01f), 0), "rotated forward cone rejects local side overflow");

    shooter._rotation = mat3x3::Ident();
    Check(shooter.GetAIFireTriggerArea(wp[11], &box), "elliptic cone built from parsed shape");
    Check(box.shape == World::TWeapProto::AI_TRIGGER_CONE_FORWARD && Near(box.depth, 500), "cone stores axial depth");
    Check(Near((float)box.coneX, (float)std::tan(C_PI / 4.0)) &&
          Near((float)box.coneY, (float)std::tan(C_PI / 12.0)), "cone stores half-angle slopes from full degrees");
    const vec3d coneTop = box.top;
    const float z = 100.0f;
    const float edgeX = (float)box.coneX * z;
    const float edgeY = (float)box.coneY * z;
    Check(ypabact_FireTriggerAreaContains(box, coneTop, 0), "cone includes its apex");
    Check(ypabact_FireTriggerAreaContains(box, coneTop + box.forward * z + box.right * edgeX, 0), "cone includes horizontal ellipse boundary");
    Check(!ypabact_FireTriggerAreaContains(box, coneTop + box.forward * z + box.right * (edgeX * 1.01f), 0), "cone excludes point beyond horizontal boundary");
    Check(ypabact_FireTriggerAreaContains(box, coneTop + box.forward * z + box.up * edgeY * 0.65f + box.right * edgeX * 0.65f, 0), "cone includes anisotropic diagonal inside ellipse");
    Check(!ypabact_FireTriggerAreaContains(box, coneTop + box.forward * z + box.up * edgeY * 0.75f + box.right * edgeX * 0.75f, 0), "cone excludes anisotropic diagonal outside ellipse");
    Check(ypabact_FireTriggerAreaContains(box, coneTop + box.forward * 510, 10), "cone sphere touching cap is inside");
    Check(!ypabact_FireTriggerAreaContains(box, coneTop + box.forward * 510.1f, 10), "cone sphere beyond cap is outside");
    Check(!ypabact_FireTriggerAreaContains(box, coneTop - box.forward * 0.01f, 10), "cone excludes a centre behind the muzzle");
    const float sideTangent = (float)(box.coneX * z + 10.0 * std::sqrt(1.0 + box.coneX * box.coneX));
    Check(ypabact_FireTriggerAreaContains(box, coneTop + box.forward * z + box.right * sideTangent, 10), "cone sphere touching sloped side is inside");
    Check(!ypabact_FireTriggerAreaContains(box, coneTop + box.forward * z + box.right * (sideTangent + 0.3f), 10), "cone sphere beyond sloped side is outside");

    TFireTriggerArea capCorner = box;
    capCorner.shape = World::TWeapProto::AI_TRIGGER_CONE_FORWARD;
    capCorner.minX = capCorner.maxX = 0.0f;
    capCorner.coneX = capCorner.coneY = 1.0;
    capCorner.depth = 100.0f;
    const vec3d obliqueCapPoint = capCorner.top + capCorner.right * 300 +
                                  capCorner.up * 300 + capCorner.forward * 110;
    Check(!ypabact_FireTriggerAreaContains(capCorner, obliqueCapPoint, 320),
          "cone sphere near an oblique cap corner stays outside before true tangency");
    Check(ypabact_FireTriggerAreaContains(capCorner, obliqueCapPoint, 325),
          "cone sphere near an oblique cap corner includes true tangency");

    // Constructing and checking the volume must not advance salves, rack slots,
    // fire-X random state, projectile-count state or the global count RNG.
    struct FireXCase { int mode; bool advanced; float low; float high; };
    const FireXCase modes[] = {
        {World::TVhclProto::FIRE_X_MODE_VANILLA, false, -10, 10},
        {World::TVhclProto::FIRE_X_MODE_SEQUENCE, false, -10, 10},
        {World::TVhclProto::FIRE_X_MODE_RANDOM, false, -10, 10},
        {World::TVhclProto::FIRE_X_MODE_SEQUENCE, true, -30, 30},
        {World::TVhclProto::FIRE_X_MODE_RANDOM, true, -30, 30},
        {World::TVhclProto::FIRE_X_MODE_SALVE_SEQUENCE, false, -10, 10},
        {World::TVhclProto::FIRE_X_MODE_SALVE_MIRROR, false, -10, 10},
        {World::TVhclProto::FIRE_X_MODE_SALVE_SEQUENCE, true, -10, 10},
        {World::TVhclProto::FIRE_X_MODE_SALVE_MIRROR, true, -10, 10},
    };
    struct CountRange { int min; int max; };
    const CountRange counts[] = {{1, 1}, {2, 2}, {4, 4}, {4, 6}};
    struct ShapeCase { const World::TWeapProto *proto; float halfWidth; };
    const ShapeCase shapes[] = {
        {&wp[1], 0.0f},
        {&wp[10], 0.0f},
        {&wp[11], 0.0f},
        {&wp[22], 0.0f},
    };
    shooter._fire_pos.x = 10;
    shooter._fire_x_start = 30; shooter._fire_x_step = -20; shooter._fire_x_slots = 4;
    shooter._fire_x_slot_index = 2; shooter._fire_x_random_seeded = true;
    shooter._fire_x_random_state = 0x8badf00du; shooter._fire_x_random_order = {2, 0, 3, 1};
    shooter._weapon_slot_index = 2;
    std::srand(57311);
    const int nextRandom = std::rand();
    std::srand(57311);
    for (const FireXCase &mode : modes) {
        shooter._fire_x_mode = mode.mode; shooter._fire_x_advanced = mode.advanced;
        for (const CountRange &count : counts) {
            shooter._num_weapons = (uint8_t)count.min;
            shooter._weapon_projectile_counts.fill((uint8_t)count.min);
            shooter._weapon_projectile_count_maxs.fill((uint8_t)count.max);
            int minCount = 0, maxCount = 0;
            ypabact_GetWeaponProjectileCountRangeForSourceSlot(&shooter, 0, &minCount, &maxCount);
            Check(minCount == count.min && maxCount == count.max, "configured fixed or ranged count remains readable");
            for (const ShapeCase &shape : shapes) {
                TFireTriggerArea area;
                Check(shooter.GetAIFireTriggerArea(*shape.proto, &area), "fire-X trigger envelope builds for every shape");
                Check(Near(area.minX, mode.low - shape.halfWidth) &&
                      Near(area.maxX, mode.high + shape.halfWidth), "fire-X envelope covers the complete launch span");
                bact_arg101 probe;
                probe.unkn = 1;
                probe.pos = area.top + area.forward * 100;
                size_t shouldFire = 0;
                Check(shooter.CheckAIFireTriggerArea(*shape.proto, &probe, &shouldFire) && shouldFire == 1,
                      "all trigger shapes leave launch count selection to LaunchMissile");
                Check(shooter._fire_x_slot_index == 2 && shooter._fire_x_random_seeded &&
                      shooter._fire_x_random_state == 0x8badf00du &&
                      shooter._fire_x_random_order == std::vector<int>({2, 0, 3, 1}) &&
                      shooter._weapon_slot_index == 2, "trigger query does not consume fire-X or weapon slots");
                Check(shooter._weapon_projectile_counts[0] == count.min &&
                      shooter._weapon_projectile_count_maxs[0] == count.max && shooter._num_weapons == count.min,
                      "trigger query leaves fixed and ranged projectile-count state unchanged");
            }
        }
    }
    Check(std::rand() == nextRandom, "trigger queries do not consume the global projectile-count RNG");

    // A normal continuous laser uses the same front-volume test while held.
    Unit laser; laser.Bind(w, 1, 31, vec3d(2400, 0, -2400));
    laser._laser_active = true; laser._laser_weapon = 20;
    bact_arg101 held; held.unkn = 1; held.pos = laser._position + vec3d(20, 0, 100);
    Check(ypabact_ShouldPersistAILaserFire(&laser, 20, &held, nullptr), "active normal laser persists inside forward volume");
    held.pos = laser._position + vec3d(60, 0, 100);
    Check(!ypabact_ShouldPersistAILaserFire(&laser, 20, &held, nullptr), "active normal laser releases outside forward volume despite valid beam alignment");
}

void TestArcFallback() {
    WorldProbe w;
    Check(ParseWeapons(w, {"new_weapon 1", "model = arc_grenade", "start_speed = 10",
                           "ai_fire_trigger_cone_forward_xyz = 18.9|18.9|600", "end"}), "arc fallback weapon parsed");
    Unit shooter; shooter.Bind(w, 1, 1, vec3d(2400, 0, -2400));
    const World::TWeapProto &wp = w._weaponProtos[1];
    TFireTriggerArea box;
    Check(shooter.GetAIFireTriggerArea(wp, &box), "arc-grenade forward volume built");
    Unit primary; primary.Bind(w, 2, 2, box.top + box.forward * 500);
    Unit alternate; alternate.Bind(w, 2, 3, box.top + box.forward * 30);
    vec3d aim;
    Check(!ypabact_TrySolveArcGrenadeDirection(box.top, primary._position, wp, &aim), "primary inside volume is outside arc-grenade reach");
    Check(ypabact_TrySolveArcGrenadeDirection(box.top, alternate._position, wp, &aim), "alternate inside volume is arc-grenade reachable");

    bact_arg101 fireTest;
    fireTest.unkn = 2; fireTest.pos = primary._position; fireTest.radius = 0;
    fireTest.launch_pos = box.top; fireTest.has_launch_pos = true;
    size_t fire = 0;
    Check(shooter.CheckAIFireTriggerArea(wp, &fireTest, &fire) && fire == 1 &&
          fireTest.fire_trigger_area_target == &alternate,
          "unreachable primary yields to reachable enemy inside the volume");
    bact_arg79 shot;
    shot.tgType = BACT_TGT_TYPE_CELL; shot.direction = box.forward;
    ypabact_AimAtFireTriggerAreaTarget(fireTest, &shot);
    Check(shot.tgType == BACT_TGT_TYPE_UNIT && shot.target.pbact == &alternate,
          "arc fallback retargets the launched shot to the reachable enemy");

    WorldProbe edgeWorld;
    Check(ParseWeapons(edgeWorld, {"new_weapon 2", "model = arc_grenade", "start_speed = 10",
                                  "ai_fire_trigger_cone_forward_xyz = 118.1|18.9|600", "end"}),
          "wide arc-grenade volume parsed for muzzle-origin check");
    Unit edgeShooter; edgeShooter.Bind(edgeWorld, 1, 10, vec3d(2400, 0, -2400));
    const World::TWeapProto &wideProto = edgeWorld._weaponProtos[2];
    TFireTriggerArea wideBox;
    Check(edgeShooter.GetAIFireTriggerArea(wideProto, &wideBox), "wide arc-grenade volume built");
    Unit edgeTarget; edgeTarget.Bind(edgeWorld, 2, 11,
                                     wideBox.top + wideBox.right * 500 + wideBox.forward);
    Check(!ypabact_TrySolveArcGrenadeDirection(wideBox.top, edgeTarget._position, wideProto, &aim),
          "wide edge target is unreachable from the actual centre muzzle");
    bact_arg101 edgeTest{};
    edgeTest.unkn = 2; edgeTest.pos = edgeTarget._position; edgeTest.radius = 0;
    edgeTest.launch_pos = wideBox.top; edgeTest.has_launch_pos = true;
    fire = 0;
    Check(edgeShooter.CheckAIFireTriggerArea(wideProto, &edgeTest, &fire) && fire == 0,
          "box half-width does not invent an arc-grenade muzzle origin");
}

void TestTurretSlotsAndCadence() {
    WorldProbe w;
    Check(ParseWeapons(w, {"new_weapon 10", "ai_fire_trigger_cone_forward_xyz = 22.6|22.6|500", "model = rocket", "end",
                           "new_weapon 11", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 22.6|22.6|500", "end",
                           "new_weapon 12", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 22.6|22.6|500", "end",
                           "new_weapon 13", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 22.6|22.6|500", "end"}),
          "turret weapons parsed");
    Check(ParseVehicles(w, {"new_vehicle 20", "model = tank", "weapon = 10", "weapon_2 = 11",
                            "weapon_3 = 12", "weapon_4 = 13", "weapon_ai_switch_mode = sequence",
                            "num_weapons = 1~6", "num_weapons_2 = 2", "num_weapons_3 = 4",
                            "num_weapons_4 = 6", "end"}), "turret vehicle parsed");
    const World::TVhclProto &vehicle = w._vhclProtos[20];
    Check(vehicle.weapon == 10 && vehicle.extra_weapons[0] == 11 &&
          vehicle.extra_weapons[1] == 12 && vehicle.extra_weapons[2] == 13,
          "vehicle parser keeps weapon and weapon_2/3/4 slots");
    Check(vehicle.num_weapons_min == 1 && vehicle.num_weapons_max == 6 &&
          vehicle.extra_num_weapons_min[0] == 2 && vehicle.extra_num_weapons_max[0] == 2 &&
          vehicle.extra_num_weapons_min[1] == 4 && vehicle.extra_num_weapons_max[1] == 4 &&
          vehicle.extra_num_weapons_min[2] == 6 && vehicle.extra_num_weapons_max[2] == 6,
          "vehicle parser keeps fixed and ranged projectile counts per slot");

    GunProbe gun; gun.Bind(w, vehicle, 1, 100, vec3d(2400, 0, -2400));
    Unit enemy; enemy.Bind(w, 2, 101, gun._position + vec3d(0, 0, 100));
    std::srand(46721);
    const int nextRandom = std::rand();
    std::srand(46721);
    for (int sourceSlot = 1; sourceSlot <= 3; ++sourceSlot) {
        gun._weapon_slot_index = sourceSlot;
        gun._fire_x_mode = World::TVhclProto::FIRE_X_MODE_RANDOM;
        gun._fire_x_advanced = true; gun._fire_x_slots = 4;
        gun._fire_x_start = 40; gun._fire_x_step = -20;
        gun._fire_x_random_seeded = true; gun._fire_x_random_state = 0x13579bdfu;
        gun._fire_x_random_order = {1, 3, 0, 2};
        int countMin = 0, countMax = 0;
        ypabact_GetWeaponProjectileCountRangeForSourceSlot(&gun, sourceSlot, &countMin, &countMax);
        Check(countMin == sourceSlot * 2 && countMax == countMin,
              "secondary slot exposes its own projectile count");
        bact_arg75 fight{};
        fight.target.pbact = &enemy; fight.g_time = 16; fight.fperiod = 16.0f;
        gun.FightWithBact(&fight);
        Check(gun.launches == sourceSlot && gun.lastLaunch.weapon_source_slot == sourceSlot,
              "turret launch keeps exact weapon_2/3/4 source slot");
        Check(gun.lastLaunch.weapon == vehicle.weapon && gun.lastLaunch.target.pbact == &enemy &&
              (gun.lastLaunch.flags & BACT_ARG79_FLAG_AI_BALLISTIC_AIM),
              "turret launch keeps target and trigger-area ballistic aim");
        Check(gun._gunFireCount == gun._gunFireTime && gun.stateChanges == sourceSlot,
              "successful turret trigger launch starts its configured cadence");
        Check(gun._weapon_slot_index == sourceSlot && gun._fire_x_slot_index == 0 &&
              gun._fire_x_random_state == 0x13579bdfu &&
              gun._fire_x_random_order == std::vector<int>({1, 3, 0, 2}),
              "turret trigger does not consume rack or weapon selection slots");
    }
    Check(std::rand() == nextRandom, "turret trigger and intercepted launches do not roll projectile counts");

    enemy._position = gun._position + vec3d(0, 0, 600);
    gun._weapon_slot_index = 1; gun._gunFireCount = 0;
    bact_arg75 outside{};
    outside.target.pbact = &enemy; outside.g_time = 16; outside.fperiod = 16.0f;
    gun.FightWithBact(&outside);
    Check(gun.launches == 3 && gun._gunFireCount == 0, "turret fire gate blocks a target outside every configured volume");
}

struct LaunchScenario {
    int weapon = 0;
    int countMin = 1;
    int countMax = 1;
    int fireXMode = World::TVhclProto::FIRE_X_MODE_VANILLA;
    bool advancedRack = false;
    float arcX = 0.0f;
    float arcY = 0.0f;
    float coneXY = 0.0f;
    float spreadX = 0.0f;
    float spreadY = 0.0f;
    float spreadZ = 0.0f;
    bool playerInput = false;
    bool expectMultiTarget = false;
    std::vector<int> times;
};

struct ProjectileSnapshot {
    vec3d position;
    vec3d direction;
    float speed = 0.0f;
    int weapon = 0;
    int targetType = BACT_TGT_TYPE_NONE;
    int targetGid = 0;
    vec3d targetPosition;
};

struct LaunchSnapshot {
    std::vector<ProjectileSnapshot> projectiles;
    std::vector<int> launchReturns;
    std::vector<int> spawnedCounts;
    std::vector<bool> gateAccepted;
    int weaponTime = 0;
    int salveCounter = 0;
    int fireXSlot = 0;
    int weaponSlot = 0;
    int currentWeapon = 0;
    int currentWeaponSourceSlot = 0;
    int projectileCount = 0;
    int projectileCountMax = 0;
    uint32_t fireXRandomState = 0;
    bool fireXRandomSeeded = false;
    std::vector<int> fireXRandomOrder;
    int energy = 0;
    int nextGlobalRandom = 0;
};

void ResetLaunchState(Unit &launcher, const LaunchScenario &scenario) {
    launcher._weapon = scenario.weapon;
    launcher._extra_weapons.fill(0);
    launcher._weapon_ai_switch_mode = World::TVhclProto::WEAPON_AI_SWITCH_MODE_SEQUENCE;
    launcher._weapon_slot_index = 0;
    launcher._current_weapon_id = scenario.weapon;
    launcher._current_weapon_source_slot = 0;
    launcher._num_weapons = (uint8_t)scenario.countMin;
    launcher._weapon_projectile_counts.fill((uint8_t)scenario.countMin);
    launcher._weapon_projectile_count_maxs.fill((uint8_t)scenario.countMax);
    launcher._weapon_arc_x = scenario.arcX;
    launcher._weapon_arc_y = scenario.arcY;
    launcher._weapon_cone_xy = scenario.coneXY;
    launcher._weapon_spread_x = scenario.spreadX;
    launcher._weapon_spread_y = scenario.spreadY;
    launcher._weapon_spread_z = scenario.spreadZ;
    launcher._fire_pos = vec3d(20, 0, 0);
    launcher._fire_x_mode = scenario.fireXMode;
    launcher._fire_x_advanced = scenario.advancedRack;
    launcher._fire_x_start = -30;
    launcher._fire_x_step = 20;
    launcher._fire_x_slots = 4;
    launcher._fire_x_slot_index = 1;
    launcher._fire_x_random_seeded = true;
    launcher._fire_x_random_state = 0x8badf00du;
    launcher._fire_x_random_order = {2, 0, 3, 1};
    launcher._oflags = scenario.playerInput ? BACT_OFLAG_USERINPT : 0;
    launcher._weapon_time = 0;
    launcher._salve_counter = 0;
    launcher._energy = launcher._energy_max = 100000;
    launcher._progressive_weapon_id = -1;
    launcher._progressive_weapon_level = 0.0f;
    launcher._progressive_weapon_requested = false;
    launcher._progressive_weapon_overheat_active = false;
}

LaunchSnapshot RunLaunchSequence(WorldProbe &world, Unit &launcher, Unit &primary,
                                 const World::TWeapProto &weapon,
                                 const LaunchScenario &scenario, bool withGate) {
    ResetLaunchState(launcher, scenario);
        launcher._num_targets = scenario.expectMultiTarget ? 3 : 1;
    constexpr unsigned int seed = 915723;
    std::srand(seed);
    LaunchSnapshot result;
    for (int time : scenario.times) {
        bact_arg79 shot{};
        shot.direction = primary._position - launcher._position;
        if ( shot.direction.normalise() <= 0.001f )
            shot.direction = launcher._rotation.AxisZ();
        shot.start_point = vec3d(20, 0, 0);
        shot.tgType = BACT_TGT_TYPE_UNIT;
        shot.target.pbact = &primary;
        shot.tgt_pos = primary._position;
        shot.weapon = scenario.weapon;
        shot.weapon_source_slot = 0;
        shot.g_time = time;

        if ( withGate ) {
            bact_arg101 fireTest{};
            fireTest.unkn = 2;
            fireTest.pos = primary._position;
            fireTest.radius = primary._radius;
            fireTest.launch_pos = launcher._position + launcher._rotation.Transpose().Transform(
                vec3d(0, launcher._fire_pos.y, launcher._fire_pos.z));
            fireTest.has_launch_pos = true;
            size_t shouldFire = 0;
            const bool hasGate = launcher.CheckAIFireTriggerArea(weapon, &fireTest, &shouldFire);
            const bool accepted = hasGate && shouldFire != 0;
            result.gateAccepted.push_back(accepted);
            if ( !accepted ) {
                result.launchReturns.push_back(0);
                result.spawnedCounts.push_back(0);
                continue;
            }
            ypabact_AimAtFireTriggerAreaTarget(fireTest, &shot);
        }

        const size_t before = launcher._missiles_list.size();
        const size_t launchResult = launcher.LaunchMissile(&shot);
        result.launchReturns.push_back((int)launchResult);
        result.spawnedCounts.push_back((int)(launcher._missiles_list.size() - before));

        auto missile = launcher._missiles_list.begin();
        std::advance(missile, before);
        for (; missile != launcher._missiles_list.end(); ++missile) {
            NC_STACK_ypamissile *projectile = *missile;
            ProjectileSnapshot snapshot;
            snapshot.position = projectile->_position;
            snapshot.direction = projectile->_fly_dir;
            snapshot.speed = projectile->_fly_dir_length;
            snapshot.weapon = projectile->_vehicleID;
            snapshot.targetType = projectile->_primTtype;
            snapshot.targetGid = projectile->_primTtype == BACT_TGT_TYPE_UNIT && projectile->_primT.pbact
                ? projectile->_primT.pbact->_gid : 0;
            snapshot.targetPosition = projectile->_primTpos;
            result.projectiles.push_back(snapshot);
        }
    }

    result.weaponTime = launcher._weapon_time;
    result.salveCounter = launcher._salve_counter;
    result.fireXSlot = launcher._fire_x_slot_index;
    result.weaponSlot = launcher._weapon_slot_index;
    result.currentWeapon = launcher._current_weapon_id;
    result.currentWeaponSourceSlot = launcher._current_weapon_source_slot;
    result.projectileCount = launcher._weapon_projectile_counts[0];
    result.projectileCountMax = launcher._weapon_projectile_count_maxs[0];
    result.fireXRandomState = launcher._fire_x_random_state;
    result.fireXRandomSeeded = launcher._fire_x_random_seeded;
    result.fireXRandomOrder = launcher._fire_x_random_order;
    result.energy = (int)launcher._energy;
    result.nextGlobalRandom = std::rand();
    return result;
}

bool SameLaunchSnapshot(const LaunchSnapshot &a, const LaunchSnapshot &b) {
    if ( a.projectiles.size() != b.projectiles.size() ||
         a.launchReturns != b.launchReturns || a.spawnedCounts != b.spawnedCounts ||
         a.weaponTime != b.weaponTime || a.salveCounter != b.salveCounter ||
         a.fireXSlot != b.fireXSlot || a.weaponSlot != b.weaponSlot ||
         a.currentWeapon != b.currentWeapon ||
         a.currentWeaponSourceSlot != b.currentWeaponSourceSlot ||
         a.projectileCount != b.projectileCount ||
         a.projectileCountMax != b.projectileCountMax ||
         a.fireXRandomState != b.fireXRandomState ||
         a.fireXRandomSeeded != b.fireXRandomSeeded ||
         a.fireXRandomOrder != b.fireXRandomOrder ||
         a.energy != b.energy || a.nextGlobalRandom != b.nextGlobalRandom )
        return false;

    for (size_t i = 0; i < a.projectiles.size(); ++i) {
        const ProjectileSnapshot &x = a.projectiles[i];
        const ProjectileSnapshot &y = b.projectiles[i];
        if ( !Near(x.position, y.position) || !Near(x.direction, y.direction) ||
             !Near(x.speed, y.speed) || x.weapon != y.weapon ||
             x.targetType != y.targetType || x.targetGid != y.targetGid ||
             !Near(x.targetPosition, y.targetPosition) )
            return false;
    }
    return true;
}

void TestVanillaSectorMinigun() {
    WorldProbe world;
    Check(ParseWeapons(world, {"new_weapon 80", "model = rocket", "end"}), "sector MGUN fixture parses");
    for (bool secondary : {false, true}) {
        for (bool timed : {false, true}) {
            SectorFightProbe unit;
            unit.Bind(world, 1, 620, vec3d(4200, -100, -4200));
            const vec3d target = unit._position + vec3d(0, 100, 500);
            auto *cell = &world.SectorAt(World::PositionToSectorID(target));
            unit._primTtype = secondary ? BACT_TGT_TYPE_NONE : BACT_TGT_TYPE_CELL;
            unit._secndTtype = secondary ? BACT_TGT_TYPE_CELL : BACT_TGT_TYPE_NONE;
            unit._primT.pcell = secondary ? nullptr : cell; unit._secndT.pcell = secondary ? cell : nullptr;
            unit._primTpos = unit._sencdTpos = target;
            unit._height = 100; unit._weapon = 80;
            unit._mgun = 1; unit._mgun_set = !timed; unit._mgun_shot_time = timed ? 100 : 0;
            unit._mgun_energy_set = timed; unit._mgun_energy = 1000;
            unit._status_flg = BACT_STFLAG_FIRE; unit._aggr = 100;
            unit._clock = unit._assess_time = 1000; unit._atk_ret = NC_STACK_ypabact::TA_FIGHT;
            unit._adist_sector = 800; unit._sdist_sector = 100; unit._wrldSize = vec2d(9600, -9600);
            bact_arg75 fight{}; fight.target.pcell = cell; fight.pos = target; fight.g_time = 1000;
            Check(unit.HasMinigun(), "sector MGUN fixture has a usable mounted MGUN");
            unit.FightWithSect(&fight);
            Check(unit.minigunCalls == 0 && unit.minigunStops == 1 && !(unit._status_flg & BACT_STFLAG_FIRE),
                  "primary and secondary sector orders stop MGUN fire without reactivating legacy or timed MGUNs");
            Check(unit.launches == 1, "sector order retains primary weapon fire after stopping the MGUN");
        }
    }
    MgunWallWorld walls;
    MgunDamageProbe shooter;
    shooter.Bind(walls, 1, 621, vec3d(4200, -100, -4200));
    shooter._mgun = -1; shooter._mgun_set = false;
    shooter._mgun_shot_time = 100; shooter._mgun_decal_enable = false;
    shooter._mgun_spread_x = shooter._mgun_spread_y = 0;
    shooter._gun_power = shooter._mgun_energy = 100000;
    shooter._energy = shooter._energy_max = 1000000;
    int clock = 1000;
    for (bool player : {false, true}) {
        for (bool timed : {false, true}) {
            shooter._oflags = player ? BACT_OFLAG_USERINPT : 0;
            shooter._mgun_energy_set = timed;
            bact_arg105 shot{}; shot.field_0 = vec3d(0, 0, 1); shot.field_C = 1.0f; shot.field_10 = clock;
            clock += 1000;
            Check(shooter.FireMinigun(&shot) == 1 && shooter.buildingDamageCalls == 0,
                  "actual AI/manual MGUN world impacts cause no sector damage in continuous or timed fire");
        }
    }
}

void TestMinimumDepth() {
    WorldProbe w;
    Check(ParseWeapons(w, {
        "new_weapon 80", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000", "ai_fire_trigger_dead_zone = 150", "end",
        "new_weapon 81", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 40|40|1000", "ai_fire_trigger_dead_zone = 150", "end",
        "new_weapon 82", "model = vertical_bomb", "ai_fire_trigger_cone_vertical_xyz = 40|40|1000", "ai_fire_trigger_dead_zone = 150", "end",
        "new_weapon 83", "model = bomb", "ai_fire_trigger_cone_vertical_xyz = 40|40|1000", "ai_fire_trigger_dead_zone = 150", "end",
        "new_weapon 84", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000", "ai_fire_trigger_dead_zone = -1", "end",
        "new_weapon 85", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000", "ai_fire_trigger_dead_zone = 1200", "end"}),
        "minimum depth fixtures parse");
    Unit shooter; shooter.Bind(w, 1, 1, vec3d(2400, -300, -2400));
    for (int id : {80, 81, 82, 83}) {
        TFireTriggerArea area;
        Check(shooter.GetAIFireTriggerArea(w._weaponProtos[id], &area) && Near(area.deadZone, 150),
              "minimum depth applies to every shape and class");
        Check(!ypabact_FireTriggerAreaContains(area, area.top + area.forward * 100, 0),
              "point inside the near dead zone cannot trigger fire");
        Check(ypabact_FireTriggerAreaContains(area, area.top + area.forward * 150, 0),
              "near boundary starts the active volume");
        Check(ypabact_FireTriggerAreaContains(area, area.top + area.forward * 140, 10),
              "a unit touching the near boundary can trigger fire");
    }
    TFireTriggerArea area;
    Check(shooter.GetAIFireTriggerArea(w._weaponProtos[84], &area) && Near(area.deadZone, 0),
          "invalid minimum leaves the vanilla near boundary");
    Check(shooter.GetAIFireTriggerArea(w._weaponProtos[85], &area) && Near(area.deadZone, 0),
          "minimum beyond the far end cannot disable the volume");
}

// One max inclination key applies to either forward shape, in degrees from 0 to below 90.
void TestMaxInclinationParse() {
    WorldProbe w;
    Check(ParseWeapons(w, {
        "new_weapon 90", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000",
        "ai_fire_trigger_forward_max_inclination = 25", "end",
        "new_weapon 91", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 20|20|1000",
        "ai_fire_trigger_forward_max_inclination = 12.5", "end",
        "new_weapon 92", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 20|20|1000",
        "ai_fire_trigger_forward_max_inclination = 25", "end",
        "new_weapon 93", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000", "end",
        "new_weapon 94", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000",
        "ai_fire_trigger_forward_max_inclination = 0", "end",
        "new_weapon 95", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000",
        "ai_fire_trigger_forward_max_inclination = 90", "end",
        "new_weapon 96", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000",
        "ai_fire_trigger_forward_max_inclination = -5", "end",
        "new_weapon 97", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000",
        "ai_fire_trigger_forward_max_inclination = steep", "end",
        "new_weapon 98", "model = bomb", "ai_fire_trigger_cone_vertical_xyz = 30|30|1500",
        "ai_fire_trigger_forward_max_inclination = 25", "end"}),
        "max inclination fixtures parse");
    const auto &wp = w._weaponProtos;
    Check(Near(wp[90].GetAIFireTriggerMaxInclination(), 25.0f), "box forward volume reads its max inclination");
    Check(Near(wp[91].GetAIFireTriggerMaxInclination(), 12.5f), "cone forward volume reads its max inclination");
    Check(Near(wp[92].GetAIFireTriggerMaxInclination(), 25.0f), "the shared key applies to a cone volume");
    Check(Near(wp[93].GetAIFireTriggerMaxInclination(), 0.0f), "absent key: no tilt limit configured");
    for (int id : {94, 95, 96, 97})
        Check(Near(wp[id].GetAIFireTriggerMaxInclination(), 0.0f), "zero, 90 or more, negative or malformed value leaves the tilt off");
    Check(wp[95].HasAIFireTriggerArea(), "an invalid max inclination keeps the volume itself");
    Check(Near(wp[98].GetAIFireTriggerMaxInclination(), 0.0f), "vertical volumes never use a max inclination");
}

// Without a max_inclination on the weapon, aircraft volumes stay on the hull axes for every target.
void TestAirTiltAbsent() {
    WorldProbe world;
    Check(ParseWeapons(world, {"new_weapon 71", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000", "end",
                               "new_weapon 72", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 20|20|1000", "end"}),
          "absent-tilt fixtures parse");
    Unit aircraft;
    aircraft.Bind(world, 1, 620, vec3d(4200, -250, -4200));
    aircraft._height = 250;
    aircraft._primTtype = BACT_TGT_TYPE_CELL; aircraft._secndTtype = BACT_TGT_TYPE_NONE;
    aircraft._primTpos = aircraft._position + vec3d(0, 250, 700);
    TankProbe groundFoe; groundFoe.Bind(world); groundFoe._position = aircraft._primTpos;
    for (int type : {BACT_TYPES_BACT, BACT_TYPES_FLYER, BACT_TYPES_UFO}) {
        aircraft._bact_type = type;
        for (int weapon : {71, 72}) {
            TFireTriggerArea area;
            bact_arg101 fire{}; fire.weapon = weapon; fire.unkn = 1; fire.pos = aircraft._primTpos;
            Check(aircraft.GetAIFireTriggerArea(world._weaponProtos[weapon], &area, &fire.pos, true) &&
                  Near(area.forward, aircraft._rotation.AxisZ()),
                  "absent max inclination: aircraft volume stays on the hull axis");
            Check(aircraft.CheckFireAI(&fire) == 0, "absent max inclination: a sector far below the nose is outside the volume");
            fire.unkn = 2; fire.target = &groundFoe;
            Check(aircraft.CheckFireAI(&fire) == 0, "absent max inclination: a ground unit far below the nose is outside the volume");
        }
    }
}

// Aircraft never tilt the volume upward, even toward a ground target above them.
void TestAirTiltNeverUp() {
    WorldProbe world;
    Check(ParseWeapons(world, {"new_weapon 71", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000",
                               "ai_fire_trigger_forward_max_inclination = 25", "end"}),
          "never-up fixture parses");
    Unit aircraft;
    aircraft.Bind(world, 1, 620, vec3d(4200, -250, -4200));
    aircraft._height = 250;
    const vec3d above = aircraft._position + vec3d(0, -300, 700);
    for (int type : {BACT_TYPES_BACT, BACT_TYPES_FLYER, BACT_TYPES_UFO}) {
        aircraft._bact_type = type;
        TFireTriggerArea area;
        Check(aircraft.GetAIFireTriggerArea(world._weaponProtos[71], &area, &above, true) &&
              Near(area.forward, aircraft._rotation.AxisZ()) && !ypabact_FireTriggerAreaContains(area, above, 0),
              "aircraft volume stays on the hull axis toward a ground target above it");
    }
}

// The weapon max inclination does not apply to ground units: they follow only their native scope limits.
void TestTankTiltCap() {
    WorldProbe w;
    Check(ParseWeapons(w, {"new_weapon 10", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 3.8|2.5|900", "end",
                           "new_weapon 11", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 3.8|2.5|900",
                           "ai_fire_trigger_forward_max_inclination = 10", "end"}),
          "tank tilt-cap fixture parses");
    TankProbe tank; tank.Bind(w);
    Unit enemy; enemy.Bind(w, 2, 500, tank._position + vec3d(0, -300, 500));
    tank._primTtype = BACT_TGT_TYPE_UNIT; tank._primT.pbact = &enemy;
    TFireTriggerArea box;
    Check(tank.GetAIFireTriggerArea(w._weaponProtos[10], &box) && box.forward.y < -0.4f,
          "absent max inclination: ground unit volume follows only its native limits");
    Check(tank.GetAIFireTriggerArea(w._weaponProtos[11], &box) && box.forward.y < -0.4f,
          "max inclination is ignored by a ground unit");
}

void TestAirSectorElevation() {
    WorldProbe world;
    const char *BoxTilt = "ai_fire_trigger_forward_max_inclination = 25";
    const char *ConeTilt = "ai_fire_trigger_forward_max_inclination = 25";
    Check(ParseWeapons(world, {
        "new_weapon 70", "model = rocket", "end",
        "new_weapon 71", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000", BoxTilt, "end",
        "new_weapon 72", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 20|20|1000", ConeTilt, "end",
        "new_weapon 73", "model = missile", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000", BoxTilt, "end",
        "new_weapon 74", "model = missile", "ai_fire_trigger_cone_forward_xyz = 20|20|1000", ConeTilt, "end",
        "new_weapon 75", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 3|3|3000", BoxTilt, "end",
        "new_weapon 76", "model = laser", "life_time = 5000", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000", BoxTilt, "end",
        "new_weapon 77", "model = arc_grenade", "start_speed = 100", "grenade_arc_gravity = 35",
        "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000", BoxTilt, "end",
        "new_weapon 78", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 0", "end",
        "new_weapon 79", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 20|bad|1000", "end"
    }), "air-sector elevation fixtures parse");
    Unit aircraft;
    aircraft.Bind(world, 1, 610, vec3d(4200, -250, -4200));
    aircraft._height = 250;
    aircraft._primTtype = BACT_TGT_TYPE_CELL;
    aircraft._secndTtype = BACT_TGT_TYPE_NONE;
    aircraft._primTpos = aircraft._position + vec3d(0, 250, 700);
    bact_arg101 fire{};
    fire.unkn = 1; fire.pos = aircraft._primTpos;
    for (int type : {BACT_TYPES_BACT, BACT_TYPES_FLYER, BACT_TYPES_UFO}) {
        aircraft._bact_type = type;
        fire.weapon = 70;
        Check(aircraft.CheckFireAI(&fire) == 1,
              "vanilla helicopter and fixed-wing sector fire allows downward weapon aim without pitching the hull");
        for (int weapon : {78, 79}) {
            fire.weapon = weapon;
            Check(aircraft.CheckFireAI(&fire) == 1,
                  "zero or malformed aerial forward volumes preserve vanilla sector aiming");
        }
        for (int weapon : {71, 72, 73, 74, 76, 77}) {
            fire.weapon = weapon;
            Check(aircraft.CheckFireAI(&fire) == 1,
                  "forward box and cone retain vanilla aerial downward sector aim");
            TFireTriggerArea area;
            Check(aircraft.GetAIFireTriggerArea(world._weaponProtos[weapon], &area) &&
                  ypabact_FireTriggerAreaContains(area, fire.pos, 0),
                  "aerial debug volume follows the same sector elevation as the firing query");
            const vec3d originalForward = aircraft._rotation.AxisZ();
            fire.unkn = 2;
            Check(aircraft.CheckFireAI(&fire) == 0,
                  "unit queries without a ground target do not inherit the aerial elevation allowance");
            fire.unkn = 1;
            aircraft._laser_active = true; aircraft._laser_weapon = 76;
            if (weapon == 76)
                Check(ypabact_ShouldPersistAILaserFire(&aircraft, weapon, &fire, nullptr),
                      "aerial continuous-laser sector retention shares the acquisition elevation");
            Check(Near(aircraft._rotation.AxisZ(), originalForward),
                  "aerial sector elevation leaves the hull and its independent MGUN axes untouched");
        }

        for (int weapon : {71, 72}) {
            fire.weapon = weapon;
            for (const vec3d &offset : {vec3d(300, 250, 700), vec3d(0, 250, -700), vec3d(0, 250, 1100)}) {
                fire.pos = aircraft._position + offset;
                Check(aircraft.CheckFireAI(&fire) == 0,
                      "aerial sector elevation cannot bypass horizontal width, rear rejection or finite depth");
            }
        }
        fire.pos = aircraft._position + vec3d(0, 250, 1800);
        fire.weapon = 70;
        Check(aircraft.CheckFireAI(&fire) == 0, "unconfigured aerial sector fire retains its vanilla distance cap");
        fire.weapon = 75;
        Check(aircraft.CheckFireAI(&fire) == 1, "aerial sector pitch allowance does not import the vanilla range cap into configured depth");
        fire.pos = aircraft._primTpos;
        aircraft._height = 700;
        fire.weapon = 70;
        Check(aircraft.CheckFireAI(&fire) == 0,
              "unconfigured aerial sector fire keeps the vanilla 24-degree allowance");
        for (int weapon : {71, 72}) {
            fire.weapon = weapon;
            Check(aircraft.CheckFireAI(&fire) == 1,
                  "aerial sector volumes tilt to any point ahead, independently of the vanilla allowance");
        }
        aircraft._height = 250;
        fire.pos = aircraft._position + vec3d(0, 250, 450);
        for (int weapon : {71, 72}) {
            fire.weapon = weapon;
            Check(aircraft.CheckFireAI(&fire) == 1,
                  "aircraft fires at a sector point just beyond the vanilla 24-degree allowance");
        }
        fire.weapon = 70;
        Check(aircraft.CheckFireAI(&fire) == 0, "the same point stays outside the unconfigured vanilla allowance");
        fire.pos = aircraft._position + vec3d(0, 250, 60);
        for (int weapon : {71, 72}) {
            fire.weapon = weapon;
            Check(aircraft.CheckFireAI(&fire) == 0,
                  "aircraft almost above the sector does not fire down: the tilt stops at 25 degrees");
            TFireTriggerArea area;
            Check(aircraft.GetAIFireTriggerArea(world._weaponProtos[weapon], &area, &fire.pos, true) &&
                  std::fabs(area.forward.dot(aircraft._rotation.AxisZ()) - std::cos(25.0 * C_PI / 180.0)) < 1e-3,
                  "aerial ground tilt is clamped to 25 degrees below the nose");
        }
        fire.pos = aircraft._position + vec3d(0, 250, -60);
        for (int weapon : {71, 72}) {
            fire.weapon = weapon;
            Check(aircraft.CheckFireAI(&fire) == 0, "aerial sector volumes never tilt toward a point behind the nose");
        }
        fire.pos = aircraft._primTpos;
        {
            TankProbe groundFoe; groundFoe.Bind(world); groundFoe._position = fire.pos;
            Unit airFoe; airFoe._bact_type = BACT_TYPES_FLYER;
            bact_arg101 unitFire{}; unitFire.unkn = 2; unitFire.radius = 0; unitFire.pos = fire.pos;
            for (int weapon : {71, 72}) {
                unitFire.weapon = weapon;
                unitFire.target = &groundFoe;
                Check(aircraft.CheckFireAI(&unitFire) == 1, "aerial volumes tilt down toward a ground unit ahead");
                unitFire.target = &airFoe;
                Check(aircraft.CheckFireAI(&unitFire) == 0, "air unit targets keep the untilted forward volume");
            }
            const auto savedTarget = aircraft._primT;
            aircraft._primTtype = BACT_TGT_TYPE_UNIT; aircraft._primT.pbact = &groundFoe;
            TFireTriggerArea area;
            Check(aircraft.GetAIFireTriggerArea(world._weaponProtos[71], &area) &&
                  ypabact_FireTriggerAreaContains(area, groundFoe._position, 0),
                  "aerial debug volume tilts toward its ground unit target");
            aircraft._primTtype = BACT_TGT_TYPE_CELL; aircraft._primT = savedTarget;
        }

        aircraft._oflags = BACT_OFLAG_USERINPT;
        TFireTriggerArea area;
        Check(aircraft.GetAIFireTriggerArea(world._weaponProtos[71], &area) && Near(area.forward, aircraft._rotation.AxisZ()),
              "manual aerial volume orientation retains its original hull axes");
        aircraft._oflags = 0;
        aircraft._height = 450;
        aircraft._rotation = mat3x3::RotateY(0.4)*mat3x3::RotateX(-0.3)*mat3x3::RotateZ(0.1);
        fire.pos = aircraft._position + aircraft._rotation.Transpose().Transform(vec3d(0, 250, 700));
        aircraft._primTpos = fire.pos;
        fire.weapon = 70;
        Check(aircraft.CheckFireAI(&fire) == 1, "pitched and rolled aircraft fixture lies within vanilla sector aim allowance");
        for (int weapon : {71, 72}) {
            fire.weapon = weapon;
            Check(aircraft.CheckFireAI(&fire) == 1 && aircraft.GetAIFireTriggerArea(world._weaponProtos[weapon], &area) &&
                  Near(area.right, aircraft._rotation.AxisX()) && ypabact_FireTriggerAreaContains(area, fire.pos, 0),
                  "aerial sector elevation preserves yaw and roll while tilting only the weapon axis");
        }
        aircraft._height = 250; aircraft._rotation = mat3x3::Ident();
        aircraft._primTpos = aircraft._position + vec3d(0, 250, 700); fire.pos = aircraft._primTpos;

        SectorFightProbe legacy, configured, cone;
        for (auto *unit : {&legacy, &configured, &cone}) {
            unit->Bind(world, 1, 611, aircraft._position);
            unit->_bact_type = type;
            unit->_primTtype = BACT_TGT_TYPE_CELL; unit->_secndTtype = BACT_TGT_TYPE_NONE;
            unit->_primT.pcell = &world.SectorAt(World::PositionToSectorID(aircraft._primTpos));
            unit->_secndT.pcell = nullptr;
            unit->_primTpos = aircraft._primTpos;
            unit->_height = 250; unit->_aggr = 100;
            unit->_clock = unit->_assess_time = 1000; unit->_atk_ret = NC_STACK_ypabact::TA_FIGHT;
            unit->_unifiedAICombatDistance = true;
            unit->_ai_attack_range = 800; unit->_ai_retreat_start_range = 100; unit->_ai_retreat_stop_range = 220;
            unit->_wrldSize = vec2d(9600, -9600);
            unit->_fly_dir = vec3d(0, 0, 1);
        }
        legacy._weapon = 70; configured._weapon = 71; cone._weapon = 72;
        for (float distance : {700.f, 450.f, 99.f, 150.f, 219.f, 220.f, 700.f}) {
            for (auto *unit : {&legacy, &configured, &cone}) {
                unit->_position = unit->_primTpos - vec3d(0, 250, distance);
                bact_arg75 fight{}; fight.target.pcell = unit->_primT.pcell;
                fight.pos = unit->_primTpos; fight.g_time = 1000;
                unit->FightWithSect(&fight);
            }
            // ATTACK only reports whether the last shot was possible; movement uses APPROACH and target_vec.
            const int moveFlags = ~BACT_STFLAG_ATTACK;
            Check((legacy._status_flg & moveFlags) == (configured._status_flg & moveFlags) &&
                  Near(legacy._target_vec, configured._target_vec),
                  "sector fight keeps vanilla retreat/attack movement with forward box enabled");
            Check((legacy._status_flg & moveFlags) == (cone._status_flg & moveFlags) &&
                  Near(legacy._target_vec, cone._target_vec),
                  "sector fight keeps vanilla retreat/attack movement with forward cone enabled");
        }
        Check(legacy.launches == 2, "unconfigured sector fight fires only outside the vanilla close-range dead zone");
        Check(configured.launches == 3 && configured.lastLaunch.tgType == BACT_TGT_TYPE_CELL &&
              configured.lastLaunch.direction.y > 0.0f,
              "forward box also fires at mid range, but not steeply down from above the sector");
        Check(cone.launches == 3 && cone.lastLaunch.tgType == BACT_TGT_TYPE_CELL && cone.lastLaunch.direction.y > 0.0f,
              "forward cone also fires at mid range, but not steeply down from above the sector");
    }
}

void TestVolumeDistanceAndMovement() {
    WorldProbe world;
    Check(ParseWeapons(world, {
        "new_weapon 40", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 1.1|1.1|5000", "end",
        "new_weapon 41", "model = missile", "ai_fire_trigger_cone_forward_xyz = 30|20|5000", "end",
        "new_weapon 42", "model = laser", "life_time = 100", "ai_fire_trigger_cone_forward_xyz = 1.1|1.1|5000", "end",
        "new_weapon 43", "model = rocket", "end",
        "new_weapon 44", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 0", "end",
        "new_weapon 45", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 100|100|bad", "end",
        "new_weapon 46", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 1.1|1.1|5000",
        "ai_fire_trigger_cone_vertical_xyz = 30|20|5000", "end"}), "distance/movement fixtures parsed");
    FightProbe shooter; shooter.Bind(world, 1, 400, vec3d(2400, 0, -7200));
    Unit enemy; enemy.Bind(world, 2, 401, shooter._position + vec3d(0, 0, 4000));
    for (int weapon : {40, 41}) {
        bact_arg101 test{};
        test.unkn = 2; test.pos = enemy._position; test.radius = enemy._radius; test.weapon = weapon;
        Check(shooter.CheckFireAI(&test) == 1, "configured volume fires past the former 1200/2400 limits");
        test.pos = shooter._position + vec3d(700, 0, 0);
        Check(shooter.CheckFireAI(&test) == 1 && test.fire_trigger_area_target == &enemy,
              "full-depth sector scan finds an alternate enemy beyond the former search cap");
    }
    bact_arg101 laser{};
    laser.unkn = 2; laser.pos = enemy._position; laser.radius = 0; laser.weapon = 42;
    Check(shooter.CheckFireAI(&laser) == 0, "long trigger does not extend the laser's actual reach");
    laser.weapon = 43;
    Check(shooter.CheckFireAI(&laser) == 0, "absent volume preserves the legacy distance gate");

    shooter._weapon = 40; shooter._extra_weapons.fill(0);
    shooter._weapon_ai_switch_mode = World::TVhclProto::WEAPON_AI_SWITCH_MODE_SEQUENCE;
    shooter._weapon_slot_index = 0;
    shooter._primTtype = BACT_TGT_TYPE_UNIT; shooter._primT.pbact = &enemy;
    shooter._secndTtype = BACT_TGT_TYPE_NONE;
    shooter._unifiedAICombatDistance = true;
    shooter._ai_attack_range = 900; shooter._ai_retreat_start_range = 100; shooter._ai_retreat_stop_range = 600;
    shooter._wrldSize = vec2d(9600, -9600);
    shooter._clock = shooter._assess_time = 1000; shooter._atk_ret = NC_STACK_ypabact::TA_FIGHT;
    bact_arg75 fight{}; fight.target.pbact = &enemy; fight.g_time = 1000; fight.fperiod = 16;
    shooter.FightWithBact(&fight);
    Check(shooter.launches == 1 && !(shooter._status_flg & BACT_STFLAG_ATTACK),
          "volume authorizes fire beyond attack range while movement remains outside its attack band");
    enemy._position = shooter._position + vec3d(0, 0, 50);
    shooter.FightWithBact(&fight);
    Check(shooter.launches == 2 && (shooter._status_flg & BACT_STFLAG_APPROACH),
          "volume authorizes fire during the existing retreat maneuver");
    enemy._position = shooter._position + vec3d(0, 0, 400);
    shooter.FightWithBact(&fight);
    Check(shooter.launches == 3 && (shooter._status_flg & BACT_STFLAG_APPROACH),
          "retreat hysteresis changes movement without suppressing volume fire");
    enemy._position = shooter._position + vec3d(0, 0, 700);
    shooter.FightWithBact(&fight);
    Check(shooter.launches == 4 && !(shooter._status_flg & BACT_STFLAG_APPROACH) &&
          (shooter._status_flg & BACT_STFLAG_ATTACK), "normal re-attack after retreat remains intact");
    enemy._position = shooter._position + vec3d(0, 0, 4000);
    for (int weapon : {43, 44, 45, 46}) {
        shooter._weapon = weapon;
        shooter.FightWithBact(&fight);
        Check(shooter.launches == 4,
              "movement settings alone never enable long-range volume fire: absent/zero/invalid/conflicting volume");
    }
    enemy._position = shooter._position + vec3d(0, 0, 700);
    for (int weapon : {43, 44, 45, 46}) {
        const int before = shooter.launches;
        shooter._weapon = weapon;
        shooter.FightWithBact(&fight);
        Check(shooter.launches == before+1,
              "absent/zero/invalid/conflicting volume still permits the normal legacy shot");
    }
}

void TestDebugSegmentClipping() {
    const mat4x4f projection = mat4x4f::UAFrustum(1.0f, 10000.0f);
    Common::Line line;
    Check(yw_ProjectDebugSegment(vec3d(-5, 0, 2), vec3d(5, 0, 2), projection, 1, 320, 200, &line) &&
          line.x1 == 0 && line.x2 == 319 && line.y1 == 100 && line.y2 == 100,
          "debug edge crossing viewport survives with both endpoints off screen");
    SDL_Surface *surface = SDL_CreateSurface(320, 200, SDL_PIXELFORMAT_ARGB8888);
    Check(surface != nullptr, "offscreen debug drawing surface created");
    if ( surface ) {
        SDL_FillSurfaceRect(surface, nullptr, 0);
        GFX::GFXEngine::DrawLine(surface, line, 255, 150, 30);
        const uint32_t orange = SDL_MapSurfaceRGB(surface, 255, 150, 30);
        const uint32_t *pixels = (const uint32_t *)surface->pixels;
        const int row = 100*surface->pitch/4;
        Check(pixels[row] == orange && pixels[row+160] == orange && pixels[row+319] == orange,
              "production DrawLine draws the clipped edge through both screen borders");
        SDL_DestroySurface(surface);
    }
    Check(yw_ProjectDebugSegment(vec3d(0.1, 0, -2), vec3d(0.2, 0, 5), projection, 1, 320, 200, &line),
          "debug edge crossing near plane keeps its visible part");
    Check(yw_ProjectDebugSegment(vec3d(0.2, 0, 5), vec3d(0.1, 0, -2), projection, 1, 320, 200, &line),
          "near-plane clipping is independent of endpoint order");
    Check(!yw_ProjectDebugSegment(vec3d(0, 0, -5), vec3d(0, 0, 0.5), projection, 1, 320, 200, &line),
          "debug edge entirely behind near plane stays hidden");
    Check(!yw_ProjectDebugSegment(vec3d(-5, 0, 2), vec3d(-3, 0, 2), projection, 1, 320, 200, &line),
          "debug edge entirely outside one screen side stays hidden");
    Check(yw_ProjectDebugSegment(vec3d(0, -5, 2), vec3d(0, 5, 2), projection, 1, 320, 200, &line) &&
          line.y1 == 0 && line.y2 == 199, "debug edge clips correctly at top and bottom borders");
}

void TestRealLaunchGateParity() {
    WorldProbe world;
    Check(ParseWeapons(world, {
        "new_weapon 30", "model = rocket", "start_speed = 100",
        "ai_fire_trigger_cone_forward_xyz = 22.6|22.6|600", "shot_time = 100",
        "shot_time_user = 200", "salve_shots = 2", "salve_delay = 300", "end",
        "new_weapon 31", "model = rocket", "start_speed = 100",
        "ai_fire_trigger_cone_forward_xyz = 80|40|600", "end",
        "new_weapon 32", "model = missile", "start_speed = 100",
        "ai_fire_trigger_cone_forward_xyz = 80|40|600", "end",
        "new_weapon 33", "model = bomb", "homing_force = 1",
        "ai_fire_trigger_cone_vertical_xyz = 90|90|1200", "end",
        "new_weapon 34", "model = vertical_bomb",
        "ai_fire_trigger_cone_vertical_xyz = 80|60|600", "end"}),
        "real-launch fixture weapons parsed");
    Nucleus::ClassList.push_back(Nucleus::MakeClassDescr<NC_STACK_ypamissile>());

    std::vector<LaunchScenario> scenarios(9);
    scenarios[0].weapon = 30;
    scenarios[0].times = {1000};
    scenarios[1].weapon = 31; scenarios[1].countMin = scenarios[1].countMax = 2;
    scenarios[1].fireXMode = World::TVhclProto::FIRE_X_MODE_SEQUENCE;
    scenarios[1].advancedRack = true; scenarios[1].arcX = 8; scenarios[1].arcY = 5;
    scenarios[1].spreadX = 6; scenarios[1].spreadY = 4;
    scenarios[1].times = {1000};
    scenarios[2].weapon = 32; scenarios[2].countMin = 4; scenarios[2].countMax = 6;
    scenarios[2].fireXMode = World::TVhclProto::FIRE_X_MODE_RANDOM;
    scenarios[2].advancedRack = true; scenarios[2].coneXY = 0.25f;
    scenarios[2].spreadX = 8; scenarios[2].spreadY = 5;
    scenarios[2].expectMultiTarget = true; scenarios[2].times = {1000};
    scenarios[3].weapon = 33; scenarios[3].countMin = scenarios[3].countMax = 4;
    scenarios[3].fireXMode = World::TVhclProto::FIRE_X_MODE_SALVE_MIRROR;
    scenarios[3].spreadX = 8; scenarios[3].spreadZ = 8;
    scenarios[3].expectMultiTarget = true; scenarios[3].times = {1000};
    scenarios[4].weapon = 30; scenarios[4].times = {100, 200, 300, 400, 500, 600};
    scenarios[5] = scenarios[4]; scenarios[5].playerInput = true;
    scenarios[6] = scenarios[1]; scenarios[6].countMin = scenarios[6].countMax = 4;
    scenarios[6].spreadX = scenarios[6].spreadY = 0;
    scenarios[7] = scenarios[3]; scenarios[7].fireXMode = World::TVhclProto::FIRE_X_MODE_SALVE_SEQUENCE;
    scenarios[8] = scenarios[3]; scenarios[8].weapon = 34;

    int gid = 200;
    for (const LaunchScenario &scenario : scenarios) {
        Unit launcher; launcher.Bind(world, 1, gid++, vec3d(2400, 0, -2400));
        ResetLaunchState(launcher, scenario);
        launcher._num_targets = scenario.expectMultiTarget ? 3 : 1;
        const World::TWeapProto &weapon = world._weaponProtos[scenario.weapon];
        TFireTriggerArea area;
        Check(launcher.GetAIFireTriggerArea(weapon, &area), "real-launch weapon exposes its configured trigger shape");
        vec3d primaryPosition = area.top + area.forward * 100;
        Unit primary; primary.Bind(world, 2, gid++, primaryPosition);
        Unit alternate1; alternate1.Bind(world, 2, gid++, area.top + area.forward * 180 + area.right * 10);
        Unit alternate2; alternate2.Bind(world, 2, gid++, area.top + area.forward * 260 - area.right * 10);

        LaunchSnapshot gated = RunLaunchSequence(world, launcher, primary, weapon, scenario, true);
        LaunchSnapshot plain = RunLaunchSequence(world, launcher, primary, weapon, scenario, false);
        Check(gated.gateAccepted.size() == scenario.times.size() &&
              std::find(gated.gateAccepted.begin(), gated.gateAccepted.end(), false) == gated.gateAccepted.end(),
              "every real-launch gate query accepts the in-volume primary target");
        Check(SameLaunchSnapshot(gated, plain), "gate query leaves actual LaunchMissile results and state unchanged");

        if ( scenario.expectMultiTarget ) {
            std::vector<int> targetGids;
            for (const ProjectileSnapshot &projectile : gated.projectiles) {
                if ( projectile.targetGid &&
                     std::find(targetGids.begin(), targetGids.end(), projectile.targetGid) == targetGids.end() )
                    targetGids.push_back(projectile.targetGid);
            }
            Check(targetGids.size() >= 2, "real missile or guided-bomb salvo distributes to multiple live targets");
        }
        if ( scenario.weapon == 31 && scenario.countMin == 4 && scenario.arcX > 0.0f && scenario.arcY > 0.0f ) {
            bool hasHorizontalArc = false;
            bool hasVerticalArc = false;
            for (const ProjectileSnapshot &projectile : gated.projectiles) {
                hasHorizontalArc = hasHorizontalArc || std::fabs(projectile.direction.x) > 0.01f;
                hasVerticalArc = hasVerticalArc || std::fabs(projectile.direction.y) > 0.01f;
            }
            Check(hasHorizontalArc && hasVerticalArc,
                  "real four-projectile launch applies both weapon_arc_x and weapon_arc_y");
        }
        if ( scenario.fireXMode == World::TVhclProto::FIRE_X_MODE_SALVE_SEQUENCE )
            Check(gated.fireXSlot == 0, "real salve-sequence launch advances its side slot");
        if ( scenario.times.size() > 1 ) {
            const std::vector<int> expected = scenario.playerInput
                ? std::vector<int>({1, 0, 1, 0, 0, 1})
                : std::vector<int>({1, 1, 0, 0, 1, 1});
            Check(gated.launchReturns == expected, "real launch preserves shot_time, shot_time_user and salve_delay cadence");
            Check(gated.weaponTime == 600, "real cadence launch records the last permitted shot time");
            Check(gated.salveCounter == (scenario.playerInput ? 1 : 2),
                  "real cadence launch preserves salve counter across the structural pause");
        }
    }
}
}

void TestSmartClusterPriority() {
    WorldProbe w;
    // 60 hits harder; 61 is a weaker cluster weapon with a forward box; 62 is a cluster without a volume.
    Check(ParseWeapons(w, {
        "new_weapon 60", "model = rocket", "energy = 100", "energy_flyer = 1", "end",
        "new_weapon 61", "model = rocket", "energy = 10", "energy_flyer = 1",
        "cluster_count = 2", "cluster_weapon_id = 60", "ai_fire_trigger_cone_forward_xyz = 18.9|18.9|1200", "end",
        "new_weapon 62", "model = rocket", "energy = 10", "energy_flyer = 1",
        "cluster_count = 2", "cluster_weapon_id = 60", "end"}), "smart cluster fixtures parsed");

    const vec3d P(2400, -300, -2400);
    Unit shooter; shooter.Bind(w, 1, 1, P);
    shooter._primTtype = shooter._secndTtype = BACT_TGT_TYPE_NONE;
    shooter._weapon = 60; shooter._extra_weapons = {61};
    shooter._weapon_ai_switch_mode = World::TVhclProto::WEAPON_AI_SWITCH_MODE_SMART;
    Unit near1; near1.Bind(w, 2, 2, P + vec3d(0, 0, 500));
    int slot = -1;
    auto Pick = [&](NC_STACK_ypabact *target) {
        int picked = -1;
        for (int i = 0; i < 20; ++i) {
            const int now = ypabact_SelectSmartAIPrimaryWeaponSlot(&shooter, target, &slot);
            if (picked >= 0 && now != picked) return -2;
            picked = now;
        }
        return picked;
    };

    Check(Pick(&near1) == 60, "one enemy in the cluster volume keeps the strongest weapon");
    Unit near2; near2.Bind(w, 2, 3, P + vec3d(50, 0, 600));
    Check(Pick(&near1) == 61 && slot == 1, "two enemies in the cluster volume force the cluster weapon");
    Check(Pick(nullptr) == 61, "sector attack also prefers the cluster weapon when the volume is crowded");
    near2._position = P + vec3d(0, 0, 3000);
    Check(Pick(&near1) == 60, "second enemy outside the volume does not trigger the rule");
    near2._position = P + vec3d(50, 0, 600);
    near2._owner = 1;
    Check(Pick(&near1) == 60, "friendly units are not counted");
    near2._owner = 2;

    w._weaponProtos[61].cluster.enable = false;
    Check(Pick(&near1) == 60, "weapon without active cluster never gets the priority");
    w._weaponProtos[61].cluster.enable = true;
    shooter._extra_weapons = {62};
    Check(Pick(&near1) == 60, "cluster weapon without a fire volume never gets the priority");
    shooter._extra_weapons = {61};
    shooter._weapon_ai_switch_mode = World::TVhclProto::WEAPON_AI_SWITCH_MODE_SEQUENCE;
    Check(ypabact_SelectAIPrimaryWeaponSlot(&shooter, &near1, &slot) == 60, "rule belongs to smart only");

    // cluster_ai_group_radius: a lone enemy in the volume leads a group when a neighbour is close to it.
    shooter._weapon_ai_switch_mode = World::TVhclProto::WEAPON_AI_SWITCH_MODE_SMART;
    const vec3d side(400, 0, 0); // outside the +-200 wide volume, 400 from near1
    near2._position = near1._position + side;
    Check(Pick(&near1) == 60, "neighbour outside the volume is ignored without a group radius");
    for (const char *invalid : {"nan", "-5", "inf", "abc"}) {
        Check(ParseWeapons(w, {"modify_weapon 61", std::string("cluster_ai_group_radius = ") + invalid, "end"}) &&
              w._weaponProtos[61].cluster.ai_group_radius == 0.0f && Pick(&near1) == 60,
              "invalid group radius keeps the volume-only rule");
    }
    Check(ParseWeapons(w, {"modify_weapon 61", "cluster_ai_group_radius = 99999", "end"}) &&
          w._weaponProtos[61].cluster.ai_group_radius == 5000.0f, "group radius is capped");
    w._weaponProtos[61].cluster.ai_group_radius = 500;
    Check(Pick(&near1) == 61, "lone enemy with a neighbour inside the radius selects the cluster weapon");
    Check(Pick(nullptr) == 61, "sector attack uses the nearest enemy in the volume as group lead");
    near2._position = near1._position + side * 1.75f;
    Check(Pick(&near1) == 60, "neighbour beyond the radius does not form a group");
    near2._position = near1._position + side;
    near2._owner = 1;
    Check(Pick(&near1) == 60, "friendly neighbour does not form a group");
    near2._owner = 2;
    near1._position = P + vec3d(2000, 0, 500);
    near2._position = near1._position + vec3d(100, 0, 0);
    Check(Pick(&near1) == 60, "a group outside the volume does not trigger the cluster weapon");
    near1._position = P + vec3d(0, 0, 500);
    near2._position = near1._position + side;
    w._weaponProtos[61].cluster.enable = false;
    Check(Pick(&near1) == 60, "group radius never activates a weapon without a valid cluster");
    w._weaponProtos[61].cluster.enable = true;
}

void TestImplicitFeatureGroups() {
    WorldProbe w;
    Check(!ParseWeapons(w, {"new_weapon 207", "model = laser", "end"}),
          "laser without a fire volume is a script error");
    Check(!ParseWeapons(w, {"new_weapon 207", "model = laser", "ai_fire_trigger_cone_forward_xyz = 0", "end"}),
          "disabled laser volume is a script error");
    Check(!ParseWeapons(w, {"new_weapon 207", "model = laser", "ai_fire_trigger_cone_forward_xyz = 9.1|9.1|500",
                           "ai_fire_trigger_cone_vertical_xyz = 30|30|500", "end"}),
          "conflicting laser volumes are a script error");

    Check(ParseWeapons(w, {
        "new_weapon 200", "model = missile", "cluster_count = 2", "cluster_weapon_id = 1", "end",
        "new_weapon 201", "model = missile", "chain_max_jumps = 2", "chain_radius = 300", "end",
        "new_weapon 202", "model = laser", "laser_chain_max_jumps = 2", "laser_chain_radius = 300", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000", "end",
        "new_weapon 203", "model = missile", "tracer_3ds = Data/Models/3ds/Tracer.3ds", "tracer_size_xyz = 1|1|80", "end",
        "new_weapon 204", "model = laser", "laser_fade_inout = 100|200", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000", "end",
        "new_weapon 205", "model = laser", "ai_fire_trigger_cone_forward_xyz = 9.2|9.2|1000", "end",
        "new_weapon 206", "model = missile", "cluster_count = 2", "end"
    }), "implicit weapon fixtures parsed");
    Check(w._weaponProtos[200].cluster.enable, "cluster child definitions activate cluster");
    Check(w._weaponProtos[201].chain.allow, "chain child definitions activate chain");
    Check(w._weaponProtos[202].laser_chain_allow, "laser chain child definitions activate laser chain");
    Check(w._weaponProtos[203].tracer.enabled, "tracer child definitions activate tracer");
    Check(w._weaponProtos[204].laser_fade_in == 100 && w._weaponProtos[204].laser_fade_out == 200, "laser spatial fades parsed");
    Check(!w._weaponProtos[205].IsDownwardLaser(), "normal laser stays normal without vertical model");
    Check(w._weaponProtos[206].cluster.enable && w._weaponProtos[206].cluster.weapon_id == 0,
          "incomplete cluster requests activation but has no valid child weapon");

    Check(ParseVehicles(w, {
        "new_vehicle 200", "model = tank", "spawn_vehicle = 1", "spawn_interval = 5000", "end",
        "new_vehicle 201", "model = tank", "at_death_spawn_vehicle = 1", "end",
        "new_vehicle 202", "model = tank", "radial_shot_weapon = 1", "end"
    }), "implicit vehicle fixtures parsed");
    Check(w._vhclProtos[200].spawn_units, "vehicle spawn child definition activates spawn");
    Check(w._vhclProtos[201].at_death_spawn_units, "death spawn child definition activates spawn");
    Check(w._vhclProtos[202].radial_shot_enable, "radial shot child definition activates the system");
    Check(ParseVehicles(w, {"new_vehicle 203", "model = tank", "at_death_spawn_units_eject_force = 4", "end",
                            "new_vehicle 204", "model = tank", "at_death_spawn_units_eject_force = -3", "end",
                            "new_vehicle 205", "model = tank", "at_death_spawn_units_eject_force = 99", "end",
                            "new_vehicle 206", "model = tank", "at_death_spawn_units_eject_force = nan", "end"}),
          "spawn-at-death ejection force parses");
    Check(w._vhclProtos[203].at_death_spawn.eject_force == 4 && w._vhclProtos[204].at_death_spawn.eject_force == 0 &&
          w._vhclProtos[205].at_death_spawn.eject_force == 10 && w._vhclProtos[206].at_death_spawn.eject_force == 0,
          "ejection force clamps valid values and disables invalid input");

    Check(!ParseBuildings(w, {"new_building 200", "model = building", "spawn_vehicle = 1", "end"}),
          "removed building spawner parameter is rejected");
    Check(!ParseWeapons(w, {"new_weapon 207", "model = missile", "spiral_speed = 2", "end"}),
          "removed Spiral parameter is rejected");
    Check(ParseWeapons(w, {"new_weapon 208", "model = missile", "boomerang_return_mode = lifetime", "end",
                           "new_weapon 209", "model = missile", "boomerang_return_mode = lifetime_or_impact", "end"}),
          "boomerang return modes parse");
}

struct BoomerangWorld : WorldProbe {
    size_t ypaworld_func145(NC_STACK_ypabact *) override { return 0; }
};

struct BoomerangMissileProbe : NC_STACK_ypamissile {
    void Bind(BoomerangWorld &world, NC_STACK_ypabact &emitter, int weaponId) {
        _world = &world; _vehicleID = weaponId; _owner = emitter._owner;
        _vp_normal = _vp_fire = _vp_wait = _vp_dead = _vp_megadeth = _vp_genesis = nullptr;
        _soundcarrier.Resize(7);
        _status = BACT_STATUS_NORMAL; _status_flg = 0;
        _position = _old_pos = emitter._position;
        _rotation = mat3x3::Ident(); _fly_dir = vec3d(0, 0, 1);
        _target_dir = _target_vec = _fly_dir;
        _primTtype = BACT_TGT_TYPE_DRCT;
        _bact_type = BACT_TYPES_MISSLE;
        _fly_dir_length = 100; _force = 0; _mass = 1; _airconst = 1;
        _mislType = MISL_DIRECT; _mislLifeTime = 0; _mislDriveTime = 1000;
        _mislDelayTime = 0; _mislHomingTimeRemaining = -1;
        _cellId = World::PositionToSectorID(_position);
        _pSector = &world.SectorAt(_cellId);
        _cellRef = _pSector->unitsList.push_back(this);
        SetLauncherBact(&emitter);
        _position += vec3d(0, 0, 100);
        _old_pos = _position;
    }
    void PlaceAtReturnMuzzle(const NC_STACK_ypabact &emitter) {
        _position = emitter.GetBodyPosition() + emitter._rotation.Transpose().Transform(_boomerangFireLocal);
    }
    void PrepareGuidedBomb(int driveTime, bool limited) {
        _mislType = MISL_BOMB; _mislLifeTime = 8000; _mislDriveTime = driveTime;
        _mislGuidedBombDriveLimit = limited; _mislHomingTimeRemaining = -1;
        _force = 2500; _mass = 250; _airconst = 2;
        _primTtype = BACT_TGT_TYPE_CELL; _target_vec = vec3d(0, 0, 1000);
        _target_dir = vec3d(0, 0, 1);
    }
};

void TestBoomerangLifetimeReturn() {
    BoomerangWorld world;
    Check(ParseWeapons(world, {"new_weapon 208", "model = missile", "boomerang_return_mode = lifetime", "end"}),
          "boomerang runtime fixture parsed");
    Unit emitter;
    emitter.Bind(world, 1, 920, vec3d(2400, -500, -2400));
    emitter._bact_type = BACT_TYPES_TANK;
    emitter._kidRef = world._unitsList.push_back(&emitter);
    TSampleData hitSample;
    World::TVhclSound hitEffects;
    BoomerangMissileProbe missile;
    missile.Bind(world, emitter, 208);
    TSoundSource &hit = missile._soundcarrier.Sounds[World::TWeapProto::SND_HIT];
    hit.PSample = &hitSample;
    hit.PPFx = &hitEffects.sndPrm;
    hit.PShkFx = &hitEffects.sndPrm_shk;
    hit.SetPFx(true);
    hit.SetShk(true);
    update_msg frame{};
    frame.frameTime = 16;
    missile.AI_layer3(&frame);
    Check(missile._status == BACT_STATUS_NORMAL,
          "boomerang enters return instead of dying when lifetime ends");
    emitter._position.x += 200;
    missile.AI_layer3(&frame);
    Check(missile._fly_dir.x > 0, "return follows the moving emitter muzzle");
    emitter._status = BACT_STATUS_DEAD;
    missile.AI_layer3(&frame);
    Check(missile._status == BACT_STATUS_DEAD, "return ends when emitter dies");
    Check(!hit.IsEnabled() && !hit.IsPFxEnabled() && !hit.IsShkEnabled(),
          "cancelled return does not start hit effects");
    emitter._status = BACT_STATUS_NORMAL;
    BoomerangMissileProbe arrivedMissile;
    arrivedMissile.Bind(world, emitter, 208);
    arrivedMissile.setBACT_yourLastSeconds(3000);
    auto &arrivedHit = arrivedMissile._soundcarrier.Sounds[World::TWeapProto::SND_HIT];
    arrivedHit.PSample = &hitSample;
    arrivedHit.PPFx = &hitEffects.sndPrm;
    arrivedHit.PShkFx = &hitEffects.sndPrm_shk;
    arrivedHit.SetPFx(true);
    arrivedHit.SetShk(true);
    arrivedMissile.AI_layer3(&frame);
    Check(!arrivedHit.IsEnabled() && !arrivedHit.IsPFxEnabled() && !arrivedHit.IsShkEnabled(),
          "starting the return does not trigger hit effects");
    arrivedMissile.PlaceAtReturnMuzzle(emitter);
    arrivedMissile.AI_layer3(&frame);
    Check(arrivedMissile._status == BACT_STATUS_DEAD && arrivedMissile.getBACT_yourLastSeconds() > 0,
          "arrival retires the projectile and keeps its sound carrier alive");
    Check(arrivedHit.IsEnabled() && arrivedHit.IsPFxEnabled() && arrivedHit.IsShkEnabled(),
          "arrival starts hit sound, palette and shake");
    Check(ParseWeapons(world, {"new_weapon 209", "model = missile", "boomerang_return_mode = lifetime_or_impact", "end"}),
          "impact-return fixture parsed");
    BoomerangMissileProbe impactMissile;
    impactMissile.Bind(world, emitter, 209);
    impactMissile.SetLifeTime(1000);
    impactMissile._radius = 5;
    impactMissile._energy = 10;
    Unit enemy;
    enemy.Bind(world, 2, 940, impactMissile._position + vec3d(0, 0, 10));
    impactMissile.AI_layer3(&frame);
    impactMissile.AI_layer3(&frame);
    Check(impactMissile._status == BACT_STATUS_NORMAL && impactMissile._fly_dir.z < 0,
          "unit impact begins return before lifetime expires");

    Unit parent, child;
    parent.Bind(world, 1, 930, vec3d(2400, -500, -2400));
    child.Bind(world, 1, 931, vec3d(2400, -500, -2400));
    setTarget_msg order{};
    order.tgt_type = BACT_TGT_TYPE_CELL;
    order.tgt_pos = vec3d(3600, -500, -3600);
    parent.SetTarget(&order);
    parent._aggr = 77;
    parent._waypoints_count = 2; parent._current_waypoint = 1;
    parent._waypoints[1] = vec3d(4800, 0, -4800);
    parent._status_flg |= BACT_STFLAG_WAYPOINT;
    child.InheritSpawnOrders(&parent);
    Check(child._primTtype == BACT_TGT_TYPE_CELL && Near(child._primTpos, parent._primTpos) && child._aggr == 77,
          "spawn inherits primary command and aggression");
    Check(child._waypoints_count == 2 && child._current_waypoint == 1 && Near(child._waypoints[1], parent._waypoints[1]),
          "spawn inherits remaining waypoint route");
    child.setBACT_bactCollisions(true);
    const vec3d overlapped = child._position;
    Check(child.ResolveGenesisCompoundOverlap(18) && !Near(child._position, overlapped),
          "instant spawn reuses Genesis separation outside CREATE state");
    child._fly_dir = vec3d(0,0,1); child._fly_dir_length = 2;
    ypabact_ApplyEjectForce(&child, 0);
    Check(child._fly_dir_length == 2, "absent ejection preserves existing velocity");
}

void TestExpiredHomingFalls() {
    BoomerangWorld world;
    Unit emitter;
    emitter.Bind(world, 1, 970, vec3d(2400, -500, -2400));
    BoomerangMissileProbe projectile;
    projectile.Bind(world, emitter, 208);
    projectile.SetMissileType(NC_STACK_ypamissile::MISL_BOMB);
    projectile.SetLifeTime(8000);
    projectile.SetHomingTime(1);
    update_msg frame{};
    frame.frameTime = 16;
    projectile.AI_layer3(&frame);
    Check(projectile._fly_dir.y > 0, "expired homing continues falling under gravity");
    BoomerangMissileProbe missile;
    missile.Bind(world, emitter, 208);
    missile.SetMissileType(NC_STACK_ypamissile::MISL_TARGETED);
    missile.SetLifeTime(8000);
    missile.SetHomingTime(1);
    missile.AI_layer3(&frame);
    Check(missile._fly_dir.y > 0, "missile with expired homing continues falling under gravity");
}

void TestGuidedBombDriveLimit() {
    BoomerangWorld world;
    Check(ParseWeapons(world, {"new_weapon 208", "model = vertical_bomb", "drive_time = 1000", "end",
                              "new_weapon 209", "model = vertical_bomb", "end",
                              "new_weapon 210", "model = vertical_bomb", "drive_time = 0", "end",
                              "new_weapon 211", "model = vertical_bomb", "drive_time = invalid", "end"}),
          "guided bomb drive fixture parsed");
    Unit emitter;
    emitter.Bind(world, 1, 971, vec3d(2400, -500, -2400));
    BoomerangMissileProbe powered, expired, legacy, zero, invalid;
    powered.Bind(world, emitter, 208); powered.PrepareGuidedBomb(1000, world._weaponProtos[208].drive_time_explicit);
    expired.Bind(world, emitter, 208); expired.PrepareGuidedBomb(-1, world._weaponProtos[208].drive_time_explicit);
    legacy.Bind(world, emitter, 209); legacy.PrepareGuidedBomb(-1, world._weaponProtos[209].drive_time_explicit);
    zero.Bind(world, emitter, 210); zero.PrepareGuidedBomb(-1, world._weaponProtos[210].drive_time_explicit);
    invalid.Bind(world, emitter, 211); invalid.PrepareGuidedBomb(-1, world._weaponProtos[211].drive_time_explicit);
    update_msg frame{}; frame.frameTime = 16;
    powered.AI_layer3(&frame); expired.AI_layer3(&frame); legacy.AI_layer3(&frame); zero.AI_layer3(&frame); invalid.AI_layer3(&frame);
    Check(powered._fly_dir_length > expired._fly_dir_length,
          "guided bomb stops thrust after explicit drive time");
    Check(Near(powered._fly_dir_length, legacy._fly_dir_length),
          "guided bomb without explicit drive time retains thrust");
    Check(Near(powered._fly_dir_length, zero._fly_dir_length),
          "zero drive time keeps legacy guided bomb thrust");
    Check(Near(powered._fly_dir_length, invalid._fly_dir_length),
          "invalid drive time keeps legacy guided bomb thrust");
}

void TestVerticalBombWithoutTarget() {
    BoomerangWorld world;
    Unit emitter;
    emitter.Bind(world, 1, 972, vec3d(2400, -500, -2400));
    BoomerangMissileProbe vertical, ordinary, expiredHoming, expiredDrive, unpowered;
    vertical.Bind(world, emitter, 208);
    ordinary.Bind(world, emitter, 208);
    expiredHoming.Bind(world, emitter, 208);
    expiredDrive.Bind(world, emitter, 208);
    unpowered.Bind(world, emitter, 208);
    vertical.PrepareGuidedBomb(1000, false);
    ordinary.PrepareGuidedBomb(1000, false);
    expiredHoming.PrepareGuidedBomb(1000, false);
    expiredDrive.PrepareGuidedBomb(-1, true);
    unpowered.PrepareGuidedBomb(1000, false);
    vertical.SetVerticalBomb(true);
    expiredHoming.SetVerticalBomb(true);
    expiredDrive.SetVerticalBomb(true);
    unpowered.SetVerticalBomb(true);
    vertical._primTtype = ordinary._primTtype = BACT_TGT_TYPE_DRCT;
    expiredHoming._primTtype = expiredDrive._primTtype = BACT_TGT_TYPE_DRCT;
    unpowered._primTtype = BACT_TGT_TYPE_DRCT;
    vertical._fly_dir_length = ordinary._fly_dir_length = 0;
    expiredHoming._fly_dir_length = expiredDrive._fly_dir_length = 0;
    unpowered._fly_dir_length = 0;
    unpowered._force = 0;
    expiredHoming.SetHomingTime(1);
    update_msg frame{}; frame.frameTime = 16;
    vertical.AI_layer3(&frame);
    ordinary.AI_layer3(&frame);
    expiredHoming.AI_layer3(&frame);
    expiredDrive.AI_layer3(&frame);
    unpowered.AI_layer3(&frame);
    Check(vertical._fly_dir.y > 0 && vertical._fly_dir_length > unpowered._fly_dir_length,
          "vertical bomb without a target uses thrust downward");
    Check(ordinary._fly_dir_length > vertical._fly_dir_length,
          "ordinary bomb without a target keeps its normal gravity");
    Check(Near(vertical._fly_dir_length, expiredHoming._fly_dir_length),
          "vertical bomb without a target keeps thrust after homing expires");
    Check(Near(unpowered._fly_dir_length, expiredDrive._fly_dir_length),
          "vertical bomb without a target stops thrust after explicit drive time");
}

void TestSpawnerCountdown()
{
    auto world = std::make_unique<WorldProbe>();
    Check(ParseVehicles(*world, {"new_vehicle 200", "model = gun", "gun_type = spawner",
                                 "spawn_vehicle = 71", "spawn_interval = 8000",
                                 "spawn_trigger_radius = 3600", "end"}),
          "spawner gun type parses");
    auto &proto = world->_vhclProtos[200];
    const auto type = proto.initParams.Get<int32_t>(NC_STACK_ypagun::GUN_ATT_FIRETYPE, -1);
    Check(type == NC_STACK_ypagun::GUN_TYPE_SPAWNER, "spawner has a distinct gun type");

    auto gun = std::make_unique<GunProbe>();
    gun->Bind(*world, proto, 1, 10, vec3d(3000, -300, -3000));
    gun->setGUN_fireType(type);
    Check(gun->IsSpawner() && gun->IsPassiveModule(), "spawner is passive without spawn data");

    float progress = 0.0f;
    bool waiting = false;
    gun->_spawn_units = true;
    gun->_spawn_vehicle.clear();
    Check(!gun->GetCarrierSpawnCountdown(progress, waiting), "invalid spawn vehicle hides cooldown");
    gun->_spawn_vehicle.assign(proto.spawn_vehicle.begin(), proto.spawn_vehicle.end());
    gun->_spawn_trigger_radius = proto.spawn_trigger_radius;
    gun->_spawn_interval = proto.spawn_interval;
    gun->_spawn_last_time = 1000;
    gun->_clock = 1000;
    Check(gun->GetCarrierSpawnCountdown(progress, waiting) && Near(progress, 0.0f) && !waiting,
          "spawn cooldown starts empty");
    gun->_clock = 5000;
    Check(gun->GetCarrierSpawnCountdown(progress, waiting) && Near(progress, 0.5f) && !waiting,
          "spawn cooldown uses the configured interval");
    gun->_clock = 9000;
    gun->UpdateCarrierSpawn(nullptr);
    Check(gun->GetCarrierSpawnCountdown(progress, waiting) && Near(progress, 1.0f) && waiting,
          "elapsed cooldown is still waiting without nearby enemies");
    gun->_spawn_interval = 100;
    gun->_clock = 1500;
    Check(gun->GetCarrierSpawnCountdown(progress, waiting) && Near(progress, 0.5f) && !waiting,
          "cooldown observes the runtime minimum interval");
    gun->_status = BACT_STATUS_DEAD;
    Check(!gun->GetCarrierSpawnCountdown(progress, waiting), "dead spawners hide cooldown");
}

void TestSpawnVehicleList()
{
    auto world = std::make_unique<WorldProbe>();
    Check(ParseVehicles(*world, {"new_vehicle 230", "model = gun", "gun_type = spawner",
                                 "spawn_vehicle = 188|21|0|-3|75", "end",
                                 "new_vehicle 231", "model = gun", "gun_type = spawner",
                                 "spawn_vehicle = 71", "end",
                                 "new_vehicle 232", "model = gun", "gun_type = spawner",
                                 "spawn_vehicle = 0", "end"}),
          "spawn_vehicle list fixture parses");
    const auto &list = world->_vhclProtos[230].spawn_vehicle;
    Check(list.size() == 3 && list[0] == 188 && list[1] == 21 && list[2] == 75,
          "spawn_vehicle list skips invalid entries");
    Check(world->_vhclProtos[231].spawn_vehicle.size() == 1 && world->_vhclProtos[231].spawn_vehicle[0] == 71,
          "single spawn_vehicle keeps vanilla-style syntax");
    Check(world->_vhclProtos[232].spawn_vehicle.empty(), "zero spawn_vehicle disables spawning");
}

void TestSpawnerImmobileByDefault()
{
    Nucleus::ClassList.push_back(Nucleus::MakeClassDescr<NC_STACK_ypagun>());
    auto world = std::make_unique<WorldProbe>();
    Check(ParseVehicles(*world, {"new_vehicle 220", "model = gun", "gun_type = spawner",
                                 "spawn_vehicle = 71", "end",
                                 "new_vehicle 221", "model = gun", "gun_type = spawner",
                                 "maxrot = 0.4", "spawn_vehicle = 71", "end",
                                 "new_vehicle 222", "model = gun", "gun_type = radar", "end"}),
          "spawner maxrot fixture parses");
    world->_vhclProtos[220].disable_collision = true;
    world->_vhclProtos[221].disable_collision = true;
    world->_vhclProtos[222].disable_collision = true;

    ypaworld_arg146 req220; req220.vehicle_id = 220; req220.pos = vec3d(2400, -100, -2400);
    auto *spawner = world->ypaworld_func146(&req220);
    Check(spawner && Near(spawner->_maxrot, 0.0f) && Near(spawner->_base_maxrot, 0.0f),
          "spawner without maxrot stays immobile");

    ypaworld_arg146 req221; req221.vehicle_id = 221; req221.pos = vec3d(2500, -100, -2400);
    auto *explicitSpawner = world->ypaworld_func146(&req221);
    Check(explicitSpawner && Near(explicitSpawner->_maxrot, 0.4f),
          "spawner with explicit maxrot keeps the authored value");

    ypaworld_arg146 req222; req222.vehicle_id = 222; req222.pos = vec3d(2600, -100, -2400);
    auto *radar = world->ypaworld_func146(&req222);
    Check(radar && Near(radar->_maxrot, 0.8f),
          "radar without maxrot keeps the vanilla default rotation speed");
}

void TestMortarCountdown()
{
    auto world = std::make_unique<WorldProbe>();
    Check(ParseWeapons(*world, {"new_weapon 10", "model = artillery_shell",
                                "artillery_shell_barrage_cooldown = 14000", "end"}),
          "mortar cooldown parses");

    auto gun = std::make_unique<GunProbe>();
    world->_vhclProtos[200].weapon = 10;
    gun->Bind(*world, world->_vhclProtos[200], 1, 10, vec3d(3000, -300, -3000));
    gun->_clock = 1000;
    gun->_artillery_shell_barrage_active = true;
    gun->_artillery_shell_shots_remaining = 2;
    Check(gun->IsArtilleryShellPlatform() && Near(gun->GetArtilleryShellReadinessRatio(), 0.0f),
          "mortar readiness stays empty during the barrage");
    gun->_artillery_shell_barrage_active = false;
    gun->_artillery_shell_shots_remaining = 0;
    gun->_artillery_shell_next_activation_time = 15000;
    gun->_clock = 8000;
    Check(Near(gun->GetArtilleryShellReadinessRatio(), 0.5f),
          "mortar readiness fills over the cooldown after the last shot");
    gun->_clock = 15000;
    Check(Near(gun->GetArtilleryShellReadinessRatio(), 1.0f), "mortar readiness reaches full");
}

void TestSpawnVisual()
{
    // Heap objects: several probes on the stack overflow the default 2 MB stack.
    auto worldPtr = std::make_unique<WorldProbe>();
    WorldProbe &world = *worldPtr;
    Check(ParseVehicles(world, {"new_vehicle 200", "model = gun", "gun_type = dummy",
                                "spawn_vehicle = 71", "vp_spawn = 42",
                                "base_spawn = Data/test.BASE", "3ds_spawn = Data/test.3ds", "end"}),
          "vehicle spawn sources parse");
    const auto &proto = world._vhclProtos[200];
    Check(proto.vp_spawn == 42 && proto.base_spawn == "Data/test.BASE" &&
          proto.model3ds_spawn == "Data/test.3ds", "all spawn sources retained");

    auto parentPtr = std::make_unique<Unit>();
    auto firstPtr = std::make_unique<Unit>();
    auto secondPtr = std::make_unique<Unit>();
    Unit &parent = *parentPtr, &first = *firstPtr, &second = *secondPtr;
    parent.Bind(world, 1, 10, vec3d(3000, -300, -3000));
    first.Bind(world, 1, 11, vec3d(3100, -300, -3000));
    second.Bind(world, 1, 12, vec3d(3200, -300, -3000));
    first._kidRef = world._unitsList.push_back(&first);
    second._kidRef = world._unitsList.push_back(&second);
    parent._carrier_spawned_gids = {int32_t(first._gid), int32_t(second._gid)};
    first._status = second._status = BACT_STATUS_CREATE;
    first._scale_time = second._scale_time = 1000;
    Check(parent.HasSpawningChild(), "creating direct children show the spawn visual");
    first._status = BACT_STATUS_NORMAL;
    Check(parent.HasSpawningChild(), "spawn visual lasts until the last Genesis");
    second._disable_genesis = true;
    Check(!parent.HasSpawningChild(), "disabled Genesis does not keep the visual active");
    second._disable_genesis = false;
    parent._spawn_instant = true;
    Check(!parent.HasSpawningChild(), "instant spawner does not show the Genesis visual");
    parent._spawn_instant = false;
    parent._status = BACT_STATUS_DEAD;
    Check(!parent.HasSpawningChild(), "death takes priority over spawn");
    parent._status = BACT_STATUS_NORMAL;
    second._status = BACT_STATUS_NORMAL;
    Check(!parent.HasSpawningChild(), "completed Genesis clears the visual");
}

void TestSpawnStateSound()
{
    // Heap objects: several probes on the stack overflow the default 2 MB stack.
    auto worldPtr = std::make_unique<WorldProbe>();
    WorldProbe &world = *worldPtr;
    Check(ParseVehicles(world, {"new_vehicle 201", "model = gun", "gun_type = dummy",
                                "snd_spawn_sample = sounds/test.wav", "snd_spawn_volume = 90",
                                "snd_spawn_fade_inout = 150|300",
                                "pal_spawn_slot = 3", "pal_spawn_mag0 = 0.5", "pal_spawn_time = 400",
                                "shk_spawn_slot = 1", "shk_spawn_mag0 = 0.2", "shk_spawn_x = 0.3", "end",
                                "new_vehicle 202", "model = gun", "gun_type = dummy", "end"}),
          "snd/pal/shk_spawn keys parse");
    const World::TVhclSound &spawnFx = world._vhclProtos[201].sndFX[World::TVhclProto::SND_SPAWN];
    Check(spawnFx.MainSample.Name == "sounds/test.wav" && spawnFx.volume == 90 &&
          spawnFx.fade_in == 150 && spawnFx.fade_out == 300, "spawn sound fields retained");
    Check(spawnFx.sndPrm.slot == 3 && Near(spawnFx.sndPrm.mag0, 0.5f) && spawnFx.sndPrm.time == 400,
          "spawn palette fields retained");
    Check(spawnFx.sndPrm_shk.IsActive() && Near(spawnFx.sndPrm_shk.mag0, 0.2f) &&
          Near(spawnFx.sndPrm_shk.pos.x, 0.3f), "spawn shake fields retained");
    Check(World::TVhclProto::IsLoopingSnd(World::TVhclProto::SND_SPAWN),
          "spawn effects loop for the whole spawn state");
    const World::TVhclSound &plainFx = world._vhclProtos[202].sndFX[World::TVhclProto::SND_SPAWN];
    Check(plainFx.MainSample.Name.empty() && plainFx.sndPrm.slot == 0 && !plainFx.sndPrm_shk.IsActive(),
          "absent spawn keys leave the slot empty");

    auto parentPtr = std::make_unique<Unit>();
    auto childPtr = std::make_unique<Unit>();
    Unit &parent = *parentPtr;
    Unit &child = *childPtr;
    parent.Bind(world, 1, 20, vec3d(3000, -300, -3000));
    child.Bind(world, 1, 21, vec3d(3100, -300, -3000));
    child._kidRef = world._unitsList.push_back(&child);
    parent._carrier_spawned_gids = {int32_t(child._gid)};
    parent._soundcarrier.Resize(World::TVhclProto::SND_MAX);
    TSoundSource &spawnSnd = parent._soundcarrier.Sounds[World::TVhclProto::SND_SPAWN];
    World::TVhclSound fxCopy = spawnFx;
    spawnSnd.PPFx = &fxCopy.sndPrm;
    spawnSnd.SetPFx(true);
    spawnSnd.PShkFx = &fxCopy.sndPrm_shk;
    spawnSnd.SetShk(true);

    parent.UpdateSpawnStateSound();
    Check(!spawnSnd.IsPFxEnabled() && !spawnSnd.IsShkEnabled(), "no spawn effects without a Genesis child");
    child._status = BACT_STATUS_CREATE;
    child._scale_time = 1000;
    parent.UpdateSpawnStateSound();
    Check(spawnSnd.IsPFxEnabled() && spawnSnd.IsShkEnabled(), "spawn effects start with the spawn state");
    parent.UpdateSpawnStateSound();
    Check(spawnSnd.IsPFxEnabled() && spawnSnd.IsShkEnabled(), "spawn effects keep running during the state");
    child._status = BACT_STATUS_NORMAL;
    parent.UpdateSpawnStateSound();
    Check(!spawnSnd.IsPFxEnabled() && !spawnSnd.IsShkEnabled(), "spawn effects stop with the spawn state");
    child._status = BACT_STATUS_CREATE;
    parent.UpdateSpawnStateSound();
    parent._status = BACT_STATUS_DEAD;
    parent.UpdateSpawnStateSound();
    Check(!spawnSnd.IsPFxEnabled() && !spawnSnd.IsShkEnabled(), "death stops the spawn effects");
}
// scope_angle_min_max ground units: strict AI elevation gate on primary weapons
// (both units and sectors), without changing target selection priority. Run alone: --scope-priority.
void TestScopeTargetPriority() {
    WorldProbe w;
    w._vhclProtos[0].job_fighttank = 9;
    w._vhclProtos[0].job_fightflyer = 1;
    w._vhclProtos[0].scope_angle_min_max_set = true;
    w._vhclProtos[0].scope_angle_min_max = {{15, 100}};
    Check(ParseWeapons(w, {"new_weapon 10", "model = missile", "ai_fire_trigger_cone_forward_xyz = 58.1|58.1|900", "end"}),
          "scope priority weapon parsed");
    TankProbe tank; tank.Bind(w);
    tank._cellId = World::PositionToSectorID(tank._position);
    tank._pSector = &w.SectorAt(tank._cellId);
    Unit low; low.Bind(w, 2, 601, tank._position + vec3d(0, 0, 500));
    low._bact_type = BACT_TYPES_TANK;
    Unit high; high.Bind(w, 2, 602, tank._position + vec3d(0, -250, 700));

    Check(tank.GetSectorTarget(tank._cellId) == &low,
          "scope_angle_min_max does not alter normal tank job target priority");

    bact_arg101 fire{}; fire.unkn = 2; fire.radius = 10; fire.weapon = 10;
    high._owner = 1;
    fire.target = &low; fire.pos = low._position;
    Check(tank.CheckFireAI(&fire) == 0, "cannon stays silent on a unit below the scope");
    fire.unkn = 1; fire.target = nullptr;
    Check(tank.CheckFireAI(&fire) == 0, "sector points below the scope are also blocked for AI");
    fire.unkn = 2; fire.target = &low; fire.pos = low._position;
    fire.weapon = 0;
    Check(tank.CheckFireAI(&fire) == 1, "MGun fallback still fires below the scope");
    fire.weapon = 10;
    high._owner = 2;
    fire.unkn = 2; fire.target = &high; fire.pos = high._position;
    Check(tank.CheckFireAI(&fire) == 1 && !fire.fire_trigger_area_target, "cannon fires on a unit inside the scope");

    w._vhclProtos[0].scope_angle_min_max_set = false;
    Check(tank.GetSectorTarget(tank._cellId) == &low, "without a scope the job priority is unchanged");
    fire.target = &low; fire.pos = low._position;
    Check(tank.CheckFireAI(&fire) == 1, "without a scope the cannon fires on the level unit");
}

// model = anti_air_missile: parser, zero homing_time, AI target priority, fire blocks,
// MGun fallback, independent mounted turrets, multi-slot selection, and multi-target/TAB filter.
void TestAntiAirMissileBehavior() {
    Nucleus::ClassList.push_back(Nucleus::MakeClassDescr<NC_STACK_ypamissile>());
    WorldProbe w;
    Check(ParseWeapons(w, {
        "new_weapon 40", "model = anti_air_missile", "ai_fire_trigger_cone_forward_xyz = 58.1|58.1|900", "homing_time = 2000", "homing_force = 1.0", "end",
        "new_weapon 41", "model = anti_air_missile", "ai_fire_trigger_cone_forward_xyz = 58.1|58.1|900", "homing_time = 0", "homing_force = 0", "end",
        "new_weapon 42", "model = anti_air_missile", "homing_time = -5", "end",
        "new_weapon 43", "model = rocket", "energy = 2000", "end"
    }), "anti_air_missile fixtures parsed");
    const auto &wp = w._weaponProtos;
    Check(wp[40].IsAntiAirMissile() && wp[40].IsMissileClass() && !wp[40].HasDisabledHoming(),
          "anti_air_missile inherits missile class and homing");
    Check(wp[41].IsAntiAirMissile() && wp[41].HasDisabledHoming(),
          "explicit homing_time = 0 disables homing on anti_air_missile");
    Check(wp[42].IsAntiAirMissile() && !wp[42].HasDisabledHoming() && wp[42].homing_time == 0,
          "invalid negative homing_time preserves unlimited vanilla fallback");
    Check(!wp[43].IsAntiAirMissile() && wp[43].GetFireControlFlags() == (World::TWeapProto::WEAPON_FLAG_DIRECT),
          "non-AA weapon unaffected");
    Check(wp[40].GetFireControlFlags() == (World::TWeapProto::WEAPON_FLAG_DIRECT | World::TWeapProto::WEAPON_FLAG_TARGETED),
          "anti_air_missile keeps missile fire control flags");

    w._vhclProtos[0].job_fighttank = 10;
    w._vhclProtos[0].job_fightcar = 10;
    w._vhclProtos[0].job_fightrobo = 1;
    w._vhclProtos[0].job_fightflyer = 1;
    w._vhclProtos[0].job_fighthelicopter = 1;
    w._vhclProtos[0].scope_angle_min_max_set = false;
    w._vhclProtos[0].mgun_shot_time = 100;

    struct TankAIProbe : TankProbe {
        void AI_layer3(update_msg *) override {}
    } aaTank;
    aaTank.Bind(w);
    aaTank._old_pos = aaTank._position;
    aaTank._gid = 700;
    aaTank._wrldSize = vec2d(9600, -9600);
    aaTank._energy = aaTank._energy_max = 100000;
    aaTank._radius = aaTank._viewer_radius = 30;
    aaTank._vp_normal = aaTank._vp_fire = aaTank._vp_wait = aaTank._vp_dead = aaTank._vp_megadeth = aaTank._vp_genesis = nullptr;
    aaTank._soundcarrier.Resize(7);
    aaTank._num_weapons = 1;
    aaTank._weapon_projectile_counts.fill(1);
    aaTank._weapon_projectile_count_maxs.fill(1);
    aaTank._progressive_weapon_id = -1;
    aaTank._weapon = aaTank._current_weapon_id = 40;
    aaTank._current_weapon_source_slot = 0;
    aaTank._cellId = World::PositionToSectorID(aaTank._position);
    aaTank._pSector = &w.SectorAt(aaTank._cellId);
    aaTank._cellRef = w.SectorAt(aaTank._cellId).unitsList.push_back(&aaTank);
    aaTank._aggr = 80;
    aaTank._search_time1 = 0;

    Unit enemyTank; enemyTank.Bind(w, 2, 701, aaTank._position + vec3d(0, 0, 200));
    enemyTank._bact_type = BACT_TYPES_TANK;
    enemyTank._secndTtype = BACT_TGT_TYPE_UNIT;
    enemyTank._secndT.pbact = &aaTank; // +20 retaliation bonus

    Unit enemyCar; enemyCar.Bind(w, 2, 702, aaTank._position + vec3d(50, 0, 220));
    enemyCar._bact_type = BACT_TYPES_CAR;

    Unit enemyRobo; enemyRobo.Bind(w, 2, 703, aaTank._position + vec3d(0, 0, 450));
    enemyRobo._bact_type = BACT_TYPES_ROBO;

    Unit enemyGun; enemyGun.Bind(w, 2, 704, aaTank._position + vec3d(0, 0, 460));
    enemyGun._bact_type = BACT_TYPES_GUN;

    Unit enemyFlyer; enemyFlyer.Bind(w, 2, 705, aaTank._position + vec3d(0, -150, 600));
    enemyFlyer._bact_type = BACT_TYPES_FLYER;

    Check(aaTank.GetSectorTarget(aaTank._cellId) == &enemyFlyer,
          "anti_air_missile prioritizes distant low-job flyer over closer high-job tank/robo/gun");
    enemyFlyer._bact_type = BACT_TYPES_BACT;
    Check(aaTank.GetSectorTarget(aaTank._cellId) == &enemyFlyer,
          "anti_air_missile prioritizes helicopter over tank/car/robo/gun");
    enemyFlyer._bact_type = BACT_TYPES_UFO;
    Check(aaTank.GetSectorTarget(aaTank._cellId) == &enemyFlyer,
          "anti_air_missile prioritizes UFO over tank/car/robo/gun");

    enemyFlyer._owner = 1;
    enemyGun._owner = 1;
    Check(aaTank.GetSectorTarget(aaTank._cellId) == &enemyRobo,
          "without flyers, anti_air_missile prefers robo over ground tank/car");
    enemyRobo._owner = 1;
    enemyGun._owner = 2;
    Check(aaTank.GetSectorTarget(aaTank._cellId) == &enemyGun,
          "without flyers, anti_air_missile prefers gun over ground tank/car");
    enemyGun._owner = 1;
    Check(aaTank.GetSectorTarget(aaTank._cellId) == &enemyTank,
          "when only ground units exist, anti_air_missile falls back to targeting tank/car for MGun");

    // Mid-fight AI_layer2 upgrade: while fighting tank, incoming flyer immediately takes aggro.
    enemyFlyer._owner = 2;
    enemyFlyer._bact_type = BACT_TYPES_FLYER;
    aaTank._secndTtype = BACT_TGT_TYPE_UNIT;
    aaTank._secndT.pbact = &enemyTank;
    aaTank._clock = 5000;
    aaTank._AI_time2 = 0;
    aaTank._search_time1 = 0;
    update_msg upd{};
    upd.frameTime = 16;
    aaTank.NC_STACK_ypabact::AI_layer2(&upd);
    Check(aaTank._secndT.pbact == &enemyFlyer,
          "AI_layer2 immediately switches from ground tank to newly arrived flyer");

    // Tank shooting at AA tank cannot pull aggro away from a flyer.
    aaTank._clock = 10000;
    aaTank._AI_time2 = 0;
    aaTank._search_time1 = 0;
    enemyFlyer._position = aaTank._position + vec3d(0, -150, 1200);
    // Even if GetSectorTarget returned tank (e.g., flyer temporarily out of range/ignored),
    // verify the retaliation guard blocks downgrading from flyer to tank.
    enemyFlyer._owner = 1;
    aaTank._secndT.pbact = &enemyFlyer;
    aaTank.NC_STACK_ypabact::AI_layer2(&upd);
    Check(aaTank._secndT.pbact == &enemyFlyer,
          "retaliating tank does not pull aggro from higher-tier flyer");
    enemyFlyer._owner = 2;
    enemyFlyer._position = aaTank._position + vec3d(0, -150, 600);

    // Fire gates: CheckFireAI / CheckAIFireTriggerArea / LaunchMissile block primary on tank/car.
    bact_arg101 fire{};
    fire.unkn = 2;
    fire.radius = 20;
    fire.weapon = 40;
    fire.target = &enemyTank;
    fire.pos = enemyTank._position;
    enemyFlyer._owner = 1;
    enemyRobo._owner = 1;
    enemyGun._owner = 1;
    Check(aaTank.CheckFireAI(&fire) == 0,
          "anti_air_missile CheckFireAI blocks firing at ground tank when no valid AA target is in cone");
    fire.target = &enemyCar;
    fire.pos = enemyCar._position;
    Check(aaTank.CheckFireAI(&fire) == 0,
          "anti_air_missile CheckFireAI blocks firing at ground car");

    // MGun fallback still fires at tank/car!
    fire.weapon = 0;
    Check(aaTank.CheckFireAI(&fire) == 1,
          "MGun fallback fires normally at ground car/tank");
    fire.weapon = 40;

    // Trigger area still steals shot to a flyer inside the cone even while targeting a tank.
    enemyFlyer._owner = 2;
    fire.target = &enemyTank;
    fire.pos = enemyTank._position;
    Check(aaTank.CheckFireAI(&fire) == 1 && fire.fire_trigger_area_target == &enemyFlyer,
          "trigger area skips tank and acquires flyer inside the forward cone");

    // Sector attack (unkn = 1) allowed normally for anti_air_missile.
    fire.unkn = 1;
    fire.target = nullptr;
    fire.pos = aaTank._position + vec3d(0, 0, 500);
    Check(aaTank.CheckFireAI(&fire) == 1,
          "anti_air_missile attacks sectors normally");

    // Direct LaunchMissile blocked against tank/car, allowed against flyer/robo/gun/sector.
    bact_arg79 launch{};
    launch.weapon = 40;
    launch.g_time = 2000;
    launch.tgType = BACT_TGT_TYPE_UNIT;
    launch.target.pbact = &enemyTank;
    launch.direction = vec3d(0, 0, 1);
    const int preEnergy = aaTank._energy;
    Check(aaTank.LaunchMissile(&launch) == 0 && aaTank._energy == preEnergy && aaTank._missiles_list.empty(),
          "AI LaunchMissile blocks anti_air_missile against tank");
    launch.target.pbact = &enemyCar;
    Check(aaTank.LaunchMissile(&launch) == 0 && aaTank._energy == preEnergy,
          "AI LaunchMissile blocks anti_air_missile against car");
    launch.target.pbact = &enemyFlyer;
    Check(aaTank.LaunchMissile(&launch) != 0 && !aaTank._missiles_list.empty(),
          "AI LaunchMissile fires anti_air_missile at flyer");
    // Unguided anti_air_missile (homing_time = 0) creates missile with zero homing.
    aaTank._weapon_time = 0;
    launch.weapon = 41;
    launch.g_time = 5000;
    Check(aaTank.LaunchMissile(&launch) != 0,
          "unguided anti_air_missile launches at flyer");
    NC_STACK_ypamissile *unguided = dynamic_cast<NC_STACK_ypamissile *>(aaTank._missiles_list.back());
    Check(unguided && unguided->GetHomingTimeRemaining() == 0 && unguided->GetHomingForce() == 0.0f,
          "homing_time = 0 missile spawns with zero homing time and zero homing force");

    // Mounted turret with a normal weapon remains completely independent on an AA carrier.
    w._vhclProtos[20].weapon = 43; // rocket
    w._vhclProtos[20].job_fighttank = 10;
    GunProbe mountedTurret;
    mountedTurret.Bind(w, w._vhclProtos[20], 1, 801, aaTank._position);
    mountedTurret._parent = &aaTank;
    mountedTurret._isUnitGunChild = true;
    enemyFlyer._owner = 1;
    Check(mountedTurret.GetSectorTarget(aaTank._cellId) == &enemyTank,
          "mounted turret with normal weapon targets ground tank independently");
    bact_arg101 turretFire{};
    turretFire.unkn = 2;
    turretFire.radius = 20;
    turretFire.weapon = 43;
    turretFire.target = &enemyTank;
    turretFire.pos = enemyTank._position;
    Check(mountedTurret.CheckFireAI(&turretFire) == 1,
          "mounted turret fires its normal weapon at ground tank");

    // Standalone AA gun turret without MGun skips ground tank/car in target search.
    w._vhclProtos[21].weapon = 40;
    w._vhclProtos[21].mgun_shot_time = 0;
    w._vhclProtos[21].job_fighttank = 10;
    GunProbe aaGun;
    aaGun.Bind(w, w._vhclProtos[21], 1, 802, aaTank._position);
    aaGun._vehicleID = 21;
    aaGun._mgun_set = false;
    aaGun._mgun = -1;
    Check(aaGun.GetSectorTarget(aaTank._cellId) == nullptr,
          "standalone anti_air_missile turret without MGun ignores tank/car");

    // Multi-weapon carrier skips anti_air_missile slot when targeting a tank.
    aaTank._extra_weapons = {43};
    for (auto mode : {World::TVhclProto::WEAPON_AI_SWITCH_MODE_SEQUENCE,
                      World::TVhclProto::WEAPON_AI_SWITCH_MODE_RANDOM,
                      World::TVhclProto::WEAPON_AI_SWITCH_MODE_SMART}) {
        aaTank._weapon_ai_switch_mode = mode;
        int slot = -1;
        Check(ypabact_SelectAIPrimaryWeaponSlot(&aaTank, &enemyTank, &slot) == 43,
              "multi-weapon AI skips anti_air_missile slot against ground tank");
    }

    // Multi-target fan-out and TAB cycling exclude tank/car.
    enemyFlyer._owner = 2;
    aaTank._extra_weapons.fill(0);
    aaTank._weapon = aaTank._current_weapon_id = 40;
    aaTank._num_targets = 4;
    bact_arg79 multiArg{};
    multiArg.tgType = BACT_TGT_TYPE_DRCT;
    multiArg.direction = vec3d(0, 0, 1);
    auto multiTargets = ypabact_CollectMissileMultiTargets(&aaTank, &multiArg, wp[40], 4);
    bool hasForbidden = false, hasFlyer = false;
    for (NC_STACK_ypabact *t : multiTargets) {
        if (t == &enemyTank || t == &enemyCar) hasForbidden = true;
        if (t == &enemyFlyer) hasFlyer = true;
    }
    Check(!hasForbidden && hasFlyer,
          "anti_air_missile multi-target collects flyer and excludes tank/car");
    bact_arg106 cycleArg{};
    cycleArg.field_4 = vec3d(0, 0, 1);
    NC_STACK_ypabact *cycled = ypabact_SelectNextHomingCycleTarget(&aaTank, &cycleArg, wp[40], &enemyTank);
    Check(cycled == &enemyFlyer,
          "TAB target cycling skips tank/car and selects flyer");
    enemyRobo._owner = 2;
    NC_STACK_ypabact *firstCycle = ypabact_SelectNextHomingCycleTarget(&aaTank, &cycleArg, wp[40], nullptr);
    NC_STACK_ypabact *secondCycle = ypabact_SelectNextHomingCycleTarget(&aaTank, &cycleArg, wp[40], firstCycle);
    Check((firstCycle == &enemyFlyer || firstCycle == &enemyRobo) &&
          (secondCycle == &enemyFlyer || secondCycle == &enemyRobo) &&
          firstCycle != secondCycle,
          "TAB target cycling rotates only between valid AA targets (flyer and robo)");
}

int main(int argc, char **argv) {
    if (argc > 1 && std::string(argv[1]) == "--boomerang") {
        TestBoomerangLifetimeReturn();
        std::printf("CHECKS=%d FAILED=%d\n", checks, failures);
        return failures ? 1 : 0;
    }
    if (argc > 1 && std::string(argv[1]) == "--scope-priority") {
        TestScopeTargetPriority();
        TestAntiAirMissileBehavior();
        std::printf("CHECKS=%d FAILED=%d\n",checks,failures);
        return failures ? 1 : 0;
    }
    TestScopeTargetPriority();
    if (argc > 1 && std::string(argv[1]) == "--tank-elevation") {
        TestTankElevation();
        std::printf("CHECKS=%d FAILED=%d\n",checks,failures);
        return failures ? 1 : 0;
    }
    TestAntiAirMissileBehavior();
    TestSpawnVisual();
    TestSpawnerCountdown();
    TestSpawnVehicleList();
    TestSpawnerImmobileByDefault();
    TestMortarCountdown();
    TestSpawnStateSound();
    WorldProbe w;
    Check(ParseWeapons(w, {"new_weapon 1", "model = bomb", "ai_fire_trigger_cone_vertical_xyz = 30|90|1200", "end",
                           "new_weapon 2", "model = vertical_bomb", "ai_fire_trigger_cone_vertical_xyz = 100|120|50", "end",
                           "new_weapon 3", "model = rocket", "ai_fire_trigger_cone_vertical_xyz = 30|90|1200", "end",
                           "new_weapon 4", "model = bomb", "ai_fire_trigger_cone_vertical_xyz = 30", "end",
                           "new_weapon 5", "model = bomb", "ai_fire_trigger_cone_vertical_xyz = -1|90|100", "end",
                           "new_weapon 6", "model = bomb", "ai_fire_trigger_cone_vertical_xyz = nan|90|100", "end",
                           "new_weapon 7", "model = bomb", "end",
                           "new_weapon 8", "model = laser", "ai_fire_trigger_cone_vertical_xyz = 30|30|1200", "end",
                           "new_weapon 9", "model = laser", "ai_fire_trigger_cone_vertical_xyz = 30|30|1200", "end",
                           "new_weapon 10", "ai_fire_trigger_cone_forward_xyz = 22.6|11.4|500", "model = rocket", "end",
                           "new_weapon 11", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 90|30|500", "end",
                           "new_weapon 12", "model = bomb", "ai_fire_trigger_cone_forward_xyz = 22.6|11.4|500", "end",
                           "new_weapon 13", "model = artillery_shell", "ai_fire_trigger_cone_forward_xyz = 90|30|500", "end",
                           "new_weapon 14", "model = kamikaze", "ai_fire_trigger_cone_forward_xyz = 22.6|11.4|500", "end",
                           "new_weapon 15", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 22.6|11.4|500", "ai_fire_trigger_cone_vertical_xyz = 90|30|500", "end",
                           "new_weapon 16", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 22.6|11.4|500junk", "end",
                           "new_weapon 17", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 180|30|500", "end",
                           "new_weapon 18", "model = rocket", "ai_fire_trigger_cone_forward_xyz = 0", "end",
                           "new_weapon 19", "model = bomb", "ai_fire_trigger_cone_vertical_xyz = 30|90|1200tail", "end",
                           "new_weapon 20", "model = laser", "life_time = 2000", "ai_fire_trigger_cone_forward_xyz = 40|40|500", "end",
                           "new_weapon 21", "model = arc_grenade", "start_speed = 10", "ai_fire_trigger_cone_forward_xyz = 18.9|18.9|600", "end"}),
          "weapon parser fixtures loaded");
    const auto &wp = w._weaponProtos;
    Check(wp[1].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_CONE_VERTICAL && wp[1].ai_fire_trigger_cone_vertical.x == 30.0f &&
          wp[1].ai_fire_trigger_cone_vertical.z == 1200.0f, "bomb vertical cone parsed");
    Check(wp[2].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_CONE_VERTICAL, "vertical bomb accepts the vertical cone");
    Check(wp[3].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE, "rocket rejects the vertical cone");
    Check(wp[4].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE && wp[4].ai_fire_trigger_cone_vertical.x == 0,
          "malformed vertical tuple disables shape");
    Check(wp[5].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE && wp[5].ai_fire_trigger_cone_vertical.x == 0,
          "negative vertical dimension disables shape");
    Check(wp[6].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE, "non-finite vertical dimension disables shape");
    Check(wp[7].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE, "absent shape keeps legacy fire control");
    Check(wp[8].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_CONE_VERTICAL, "vertical laser accepts the vertical cone");
    Check(wp[9].IsDownwardLaser(), "laser vertical cone selects downward fire");
    Check(wp[10].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_CONE_FORWARD, "forward shape before model is accepted at block end");
    Check(wp[11].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_CONE_FORWARD, "cone shape after model is accepted");
    Check(wp[12].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE, "bomb rejects forward shape");
    Check(wp[13].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE, "artillery shell rejects front shape");
    Check(wp[14].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE, "kamikaze rejects front shape");
    Check(wp[15].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE, "two positive shapes conflict to legacy behavior");
    Check(wp[16].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE, "forward tuple with trailing text is invalid");
    Check(wp[17].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE, "cone angle at 180 degrees is invalid");
    Check(wp[18].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE, "single zero disables forward shape");
    Check(wp[19].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_NONE && wp[19].ai_fire_trigger_cone_vertical.x == 0,
          "vertical tuple with trailing text is invalid");
    Check(wp[20].GetAIFireTriggerShape() == World::TWeapProto::AI_TRIGGER_CONE_FORWARD, "normal laser accepts forward hold shape");

    TestVerticalCompatibility(w, wp.data());
    TestTankElevation();
    TestDownwardCone(w);
    TestVerticalBomb();
    TestImplicitFeatureGroups();
    TestSmartClusterPriority();
    TestBoomerangLifetimeReturn();
    TestExpiredHomingFalls();
    TestGuidedBombDriveLimit();
    TestVerticalBombWithoutTarget();
    TestFrontVolumes(w, wp.data());
    TestArcFallback();
    TestTurretSlotsAndCadence();
    TestRealLaunchGateParity();
    TestVanillaSectorMinigun();
    TestMaxInclinationParse();
    TestMinimumDepth();
    TestAirTiltAbsent();
    TestAirTiltNeverUp();
    TestTankTiltCap();
    TestAirSectorElevation();
    TestVolumeDistanceAndMovement();
    TestDebugSegmentClipping();

    std::printf("CHECKS=%d FAILED=%d\n", checks, failures);
    return failures ? 1 : 0;
}
