// AI fire volumes: parsing, launch selection and projectile-side compatibility.
#include "game/ypabact_internal.h"
#include "game/yw_internal.h"
#include "game/ypatank.h"
#include "game/ypacar.h"
#include "world/collision_shape.h"
#include "nucleus/sklt.h"
#include "../parsers.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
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
    bool testSphereWorld = false;
    int sphereWorldQueries = 0;
    WorldProbe() {
        _vhclModels.resize(256, &visual);
        _mapSize = Common::Point(8, 8); _cells.Resize(_mapSize);
        _vhclProtos.resize(256); _weaponProtos.resize(256);
        _buildProtos.resize(256); _roboProtos.resize(1);
    }
    // The fixture contains units but no terrain or building assets.
    void ypaworld_func136(ypaworld_arg136 *arg) override { arg->isect = false; }
    void ypaworld_func180(yw_arg180 *) override {}
    void ypaworld_func149(ypaworld_arg136 *arg) override { arg->isect = false; }
    void ypaworld_func137(ypaworld_arg137 *arg) override {
        ++sphereWorldQueries;
        arg->coll_count = 0;
        if (testSphereWorld && std::fabs(arg->pos.x - 2500) <= arg->radius &&
            std::fabs(arg->pos.z + 2250) <= arg->radius && arg->coll_max > 0) {
            arg->collisions[0].pos1 = vec3d(2500, arg->pos.y, -2250);
            arg->collisions[0].pos2 = vec3d(0, 0, -1);
            arg->coll_count = 1;
        }
    }
};
struct GroundProbe : WorldProbe {
    UAskeleton::Data floorData, sideData, crossData;
    NC_STACK_skeleton floor, side, cross;
    TSubSectorDesc subsection;
    GroundProbe() {
        for (auto &sector : _secTypeArray)
            for (int x = 0; x < 3; ++x) for (int y = 0; y < 3; ++y)
                sector.SubSectors.At(x, y) = &subsection;
        floorData.POO = {vec3d(-150,0,-150), vec3d(-150,0,150),
                         vec3d(150,0,150), vec3d(150,0,-150)};
        UAskeleton::Polygon face; face.num_vertices = 4;
        face.v[0]=0; face.v[1]=1; face.v[2]=2; face.v[3]=3; face.B=1;
        floorData.polygons.push_back(face); floor._resData = &floorData;
        _legoArray[0].CollisionSkelet = _legoArray[0].UseCollisionSkelet = &floor;
        sideData = floorData; side._resData = &sideData; _fillerSide = &side;
        crossData.POO = floorData.POO; crossData.POO.push_back(vec3d(0,0,0));
        for (int i = 0; i < 4; ++i) {
            UAskeleton::Polygon triangle; triangle.num_vertices = 3;
            triangle.v[0]=i; triangle.v[1]=(i+1)%4; triangle.v[2]=4;
            crossData.polygons.push_back(triangle);
        }
        cross._resData = &crossData; _fillerCross = &cross;
    }
    ~GroundProbe() {
        _legoArray[0].CollisionSkelet = _legoArray[0].UseCollisionSkelet = nullptr;
        _fillerSide = _fillerCross = nullptr;
    }
    void ypaworld_func137(ypaworld_arg137 *arg) override {
        NC_STACK_ypaworld::ypaworld_func137(arg);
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
    bool Debuffed() const { return _active_debuff.active; }
    void ModifyEnergy(bact_arg84 *arg) override {
        if (arg->energy < 0 && !arg->bypassAttackerDamageModifiers && arg->unit)
            arg->energy = arg->unit->GetEffectiveOutgoingEnergy(arg->energy);
        _energy += arg->energy;
    }
    void Bind(WorldProbe &w, int owner, int gid, const vec3d &pos) {
        _world = &w; _owner = owner; _gid = gid; _vehicleID = 0;
        _wrldSize = vec2d(9600, -9600);
        _position = _old_pos = pos; _rotation = mat3x3::Ident();
        _bact_type = BACT_TYPES_FLYER; _status = BACT_STATUS_NORMAL;
        _status_flg = 0; _oflags = 0; _radius = _viewer_radius = 30;
        _energy = _energy_max = 1000;
        _vp_normal = _vp_genesis = nullptr; _soundcarrier.Resize(7);
        _fire_pos = vec3d(0, 0, 0);
        _fire_x_mode = World::TVhclProto::FIRE_X_MODE_VANILLA; _fire_x_advanced = false;
        _fire_x_start = 0; _fire_x_step = 0; _fire_x_slots = 0; _fire_x_slot_index = 0;
        _fire_x_random_seeded = false; _fire_x_random_state = 0; _fire_x_random_order.clear();
        _cellId = World::PositionToSectorID(pos);
        _pSector = &w.SectorAt(_cellId);
        _cellRef = w.SectorAt(World::PositionToSectorID(pos)).unitsList.push_back(this);
    }
};

} // namespace
int main() {
    WorldProbe w;
    Check(ParseVehicles(w, {"new_vehicle 1", "model = plane", "num_targets = 3", "num_weapons = 4", "end",
                            "new_vehicle 2", "model = plane", "num_targets = -1", "end"}), "vehicle target capacity parsed");
    Check(w._vhclProtos[1].num_targets == 3 && w._vhclProtos[2].num_targets == 0, "target capacity default and invalid value");
    Check(ParseWeapons(w, {"new_weapon 1", "model = laser", "energy = 100", "laser_chain_energy_mult = 1.25",
                          "ai_fire_trigger_cone_forward_xyz = 90|90|1200", "end"}), "laser fixture parsed");
    auto &proto = w._weaponProtos[1];
    Check(Near(proto.laser_chain_energy_mult, 1.25f), "chain multiplier accepts amplification");
    Check(Near(ypabact_LaserNominalTickEnergy(proto, 0, 1.25f*1.25f), 156.25f), "chain amplification compounds");
    Unit shooter; shooter.Bind(w, 1, 101, vec3d(2400, -300, -2400));
    Unit enemy; enemy.Bind(w, 2, 102, shooter._position + vec3d(0, 0, 300));
    Unit other; other.Bind(w, 2, 103, shooter._position + vec3d(150, 0, 500));
    shooter._weapon = 1; shooter._num_weapons = 4;
    shooter._weapon_projectile_counts[0] = shooter._weapon_projectile_count_maxs[0] = 4;
    shooter._num_targets = 1; shooter._fire_pos = vec3d(30, 0, 10);
    bact_arg79 shot{}; shot.start_point = shooter._fire_pos; shot.tgType = BACT_TGT_TYPE_UNIT;
    shot.target.pbact = &enemy; shot.direction = vec3d(0, 0, 1);
    shooter.RequestLaserFire(1, &shot);
    Check(shooter._laser_requests.size() == 4, "num_weapons creates four beams");
    Check(Near(shooter._laser_requests[0].start, shooter._position+vec3d(-30,0,10)) &&
          Near(shooter._laser_requests[3].start, shooter._position+vec3d(30,0,10)), "beams span real fire positions");
    auto requests = shooter._laser_requests;
    ypabact_AddLaserMultiTargetRequests(&shooter, proto, &requests, 1200, false, false);
    Check(requests.size() == 4 && requests[0].target == &enemy && requests[3].target == &enemy,
          "one target concentrates every beam");
    shooter._num_targets = 2;
    ypabact_AddLaserMultiTargetRequests(&shooter, proto, &requests, 1200, false, false);
    Check(requests[0].target == &enemy && requests[1].target == &other && requests[2].target == &enemy &&
          requests[3].target == &other, "four beams distribute across two targets without changing origins");
    other._position = shooter._position+vec3d(2000,0,100);
    requests = shooter._laser_requests;
    ypabact_AddLaserMultiTargetRequests(&shooter, proto, &requests, 1200, false, false);
    Check(requests[1].target == &enemy && requests[3].target == &enemy, "missing secondary target reuses primary");
    other._position = shooter._position+vec3d(150,0,500);
    shooter._shield = enemy._shield = other._shield = 0;
    shooter._clock = 100;
    update_msg update{};
    shooter.UpdateLaser(&update);
    Check(shooter._laser_beams.size() == 4, "runtime updates all four muzzle beams");
    Check(enemy._energy == 800 && other._energy == 800, "two beams per target apply independent damage ticks");
    const auto sources = shooter._laser_muzzle_x;
    shooter._laser_requests.clear(); shooter._laser_active = true;
    shooter.RequestLaserFire(1, &shot);
    Check(shooter._laser_muzzle_x == sources, "held beams keep their chosen sources");
    shooter.StopLaser();
    shooter._fire_x_mode = World::TVhclProto::FIRE_X_MODE_SEQUENCE;
    shooter.RequestLaserFire(1, &shot);
    Check(shooter._laser_muzzle_x == std::vector<float>({-30,30,-30,30}), "laser reuses sequence fire_x");
    shooter.StopLaser();
    shooter._weapon_projectile_counts[1] = shooter._weapon_projectile_count_maxs[1] = 2;
    shooter.RequestLaserFire(1, &shot, 1);
    Check(shooter._laser_requests.size() == 2, "secondary slot uses its own num_weapons count");
    shooter.StopLaser();
    proto.ai_fire_trigger_cone_forward = vec3d(); proto.ai_fire_trigger_cone_vertical = vec3d(90,90,1200);
    shot.tgType = BACT_TGT_TYPE_DRCT; shot.direction = vec3d(0,0,1);
    shooter.RequestLaserFire(1, &shot);
    Check(Near(shooter._laser_requests[0].dir, vec3d(0,1,0)), "below volume selects world-down free fire");
    shooter.StopLaser();
    enemy._position = shooter._position + vec3d(0,300,0);
    other._position = shooter._position + vec3d(100,500,0);
    shot.tgType = BACT_TGT_TYPE_UNIT; shot.target.pbact = &enemy;
    shooter._clock = 200;
    shooter.RequestLaserFire(1, &shot);
    shooter.UpdateLaser(&update);
    Check(shooter._laser_beams.size() == 4 && shooter._laser_beams[0].target_gid == enemy._gid &&
          shooter._laser_beams[1].target_gid == other._gid, "downward beams share muzzle count and target distribution");
    shooter.StopLaser();
    proto.energy = 0; proto.debuff.valid = true; proto.debuff.duration = 1000;
    NC_STACK_ypabact::TLaserBeamRuntime beam;
    shooter._clock = 100;
    const int energy = enemy._energy;
    ypabact_ApplyLaserUnitTick(&shooter, proto, &enemy, beam, false, 1.0f);
    Check(enemy.Debuffed() && enemy._energy == energy, "zero-damage laser applies direct debuff");
    Unit armored; armored.Bind(w, 2, 105, enemy._position); armored._shield = 100;
    proto.energy = 100; beam = {};
    ypabact_ApplyLaserUnitTick(&shooter, proto, &armored, beam, false, 1.0f);
    Check(armored.Debuffed() && armored._energy == 1000, "full armor blocks damage but not eligible debuffs");
    Unit ally; ally.Bind(w, 1, 104, enemy._position); beam = {};
    ypabact_ApplyLaserUnitTick(&shooter, proto, &ally, beam, false, 1.0f);
    Check(!ally.Debuffed(), "AI debuff laser preserves allies");

    // Weapon spheres follow each repeated beam visual, including lateral offsets.
    auto sphereWorld = std::unique_ptr<WorldProbe>(new WorldProbe());
    Unit sphereShooter, sphereTarget;
    sphereShooter.Bind(*sphereWorld, 1, 201, vec3d(2400, -100, -2400));
    sphereTarget.Bind(*sphereWorld, 2, 202, vec3d(2500, -100, -2250));
    sphereTarget._radius = 2;
    World::TWeapProto sphereLaser;
    sphereLaser.radius = 0;
    sphereLaser.laser_spacing = 40;
    sphereLaser.coll.roboColls.resize(1);
    sphereLaser.coll.roboColls[0].coll_pos = vec3d(100, 0, 0);
    sphereLaser.coll.roboColls[0].robo_coll_radius = 2;
    TLaserUnitHit sphereHit;
    Check(ypabact_LaserHitscan(&sphereShooter, sphereLaser, sphereShooter._position,
                               vec3d(0, 0, 1), 400, &sphereHit) && sphereHit.target == &sphereTarget,
          "laser weapon sphere contacts target beside repeated beam segment");
    sphereTarget._position.z += 16.6667f;
    Check(!ypabact_LaserHitscan(&sphereShooter, sphereLaser, sphereShooter._position,
                                vec3d(0, 0, 1), 400, &sphereHit),
          "laser weapon sphere preserves gaps between repeated beam segments");
    sphereTarget._position = sphereShooter._position + vec3d(0, 0, 150);
    Check(!ypabact_LaserHitscan(&sphereShooter, sphereLaser, sphereShooter._position,
                                vec3d(0, 0, 1), 400, &sphereHit),
          "unconfigured legacy radius does not add a central laser sphere");
    sphereLaser.radius = 5;
    Check(!ypabact_LaserHitscan(&sphereShooter, sphereLaser, sphereShooter._position,
                                vec3d(0, 0, 1), 400, &sphereHit),
          "explicit legacy radius does not add a central laser sphere");
    sphereTarget._position = sphereShooter._position + vec3d(100, 0, 150);
    sphereLaser.coll.roboColls[0].robo_coll_radius = 0;
    Check(!ypabact_LaserHitscan(&sphereShooter, sphereLaser, sphereShooter._position,
                                vec3d(0, 0, 1), 400, &sphereHit),
          "zero-radius laser sphere does not collide");
    sphereLaser.coll.roboColls[0].robo_coll_radius = 2;
    auto shape = std::make_shared<Collision::Shape>();
    Collision::Part cube;
    for (const auto &v : {vec3d(-2,-2,-2), vec3d(2,-2,-2), vec3d(2,2,-2), vec3d(-2,2,-2),
                           vec3d(-2,-2,2), vec3d(2,-2,2), vec3d(2,2,2), vec3d(-2,2,2)})
        cube.vertices.push_back(v);
    cube.faces = {{{0,2,1}},{{0,3,2}},{{4,5,6}},{{4,6,7}},{{0,1,5}},{{0,5,4}},
                  {{3,7,6}},{{3,6,2}},{{0,4,7}},{{0,7,3}},{{1,2,6}},{{1,6,5}}};
    shape->parts.push_back(cube);
    Check(Collision::Build(*shape), "laser target collision shape fixture builds");
    sphereWorld->_collisionScene.reset(new Collision::Scene(*sphereWorld));
    sphereTarget._collisionShape = shape;
    sphereWorld->_collisionScene->UpdateActor(&sphereTarget);
    Check(ypabact_LaserHitscan(&sphereShooter, sphereLaser, sphereShooter._position,
                               vec3d(0, 0, 1), 400, &sphereHit) && sphereHit.target == &sphereTarget,
          "laser weapon sphere contacts target collision shape");
    sphereTarget._collisionShape.reset();
    sphereWorld->_collisionScene.reset();
    sphereLaser.vp_normal = 1;
    sphereLaser.life_time = 400;
    const float visualRange = ypabact_LaserRange(sphereLaser);
    ypabact_SpawnLaserBeamVisuals(&sphereShooter, sphereLaser, sphereShooter._position,
                                 sphereShooter._position + vec3d(0, 0, visualRange), false);
    Check(sphereWorld->_transientVPs.size() >= 3, "compound laser spawns repeated visual segments");
    if (sphereWorld->_transientVPs.size() >= 3) {
        auto visual = sphereWorld->_transientVPs.begin();
        const vec3d firstVisual = visual->pos;
        ++visual;
        const vec3d secondVisual = visual->pos;
        sphereTarget._position = firstVisual + vec3d(100, 0, 0);
        Check(ypabact_LaserHitscan(&sphereShooter, sphereLaser, sphereShooter._position,
                                   vec3d(0, 0, 1), visualRange, &sphereHit),
              "weapon sphere aligns with repeated visual position");
        sphereWorld->_transientVPs.clear();
        ypabact_SpawnLaserBeamVisuals(&sphereShooter, sphereLaser, sphereShooter._position,
                                     sphereShooter._position + vec3d(0, 0, visualRange * .5f), true);
        auto shortened = sphereWorld->_transientVPs.begin();
        bool stable = sphereWorld->_transientVPs.size() >= 2 && Near(shortened->pos, firstVisual);
        if (stable) { ++shortened; stable = Near(shortened->pos, secondVisual); }
        Check(stable, "collision and visual samples stay fixed when beam shortens");
    }
    sphereWorld->_transientVPs.clear();
    sphereTarget._disableCollision = true;
    sphereWorld->testSphereWorld = true;
    sphereLaser.life_time = 400;
    sphereLaser.coll.roboColls[0].robo_coll_radius = 15;
    sphereWorld->_weaponProtos[1] = sphereLaser;
    sphereWorld->_weaponProtos[1]._weaponFlags = World::TWeapProto::WEAPON_FLAGS_LASER;
    sphereShooter._laser_weapon = 1;
    sphereShooter._laser_fire_request = true;
    sphereShooter._laser_requests.resize(1);
    sphereShooter._laser_requests[0].start = sphereShooter._position;
    sphereShooter._laser_requests[0].dir = vec3d(0, 0, 1);
    sphereShooter.UpdateLaser(&update);
    Check(sphereWorld->sphereWorldQueries > 0 && sphereShooter._laser_beams[0].has_contact,
          "laser weapon sphere contacts terrain beside beam axis");
    auto groundWorld = std::unique_ptr<GroundProbe>(new GroundProbe());
    Unit groundShooter;
    groundShooter.Bind(*groundWorld, 1, 203, vec3d(2400, -4, -2400));
    groundWorld->_weaponProtos[1] = sphereLaser;
    groundWorld->_weaponProtos[1]._weaponFlags = World::TWeapProto::WEAPON_FLAGS_LASER;
    groundShooter._laser_weapon = 1;
    groundShooter._laser_fire_request = true;
    groundShooter._laser_requests.resize(1);
    groundShooter._laser_requests[0].start = groundShooter._position;
    groundShooter._laser_requests[0].dir = vec3d(0, 0, 1);
    groundShooter.UpdateLaser(&update);
    Check(groundShooter._laser_beams[0].has_contact,
          "laser weapon sphere contacts real terrain collision geometry");
    struct ThinWallProbe : WorldProbe {
        float wallZ = 0.0f;
        void ypaworld_func136(ypaworld_arg136 *arg) override {
            arg->isect = false;
            const float z0 = (float)arg->stPos.z;
            const float z1 = (float)(arg->stPos.z + arg->vect.z);
            if (z0 <= wallZ && z1 >= wallZ) {
                arg->isect = true;
                arg->isectPos = vec3d(arg->stPos.x, arg->stPos.y, wallZ);
            }
        }
    };
    auto wallWorld = std::unique_ptr<ThinWallProbe>(new ThinWallProbe());
    wallWorld->wallZ = 210.0f;
    Unit wallShooter;
    wallShooter.Bind(*wallWorld, 1, 204, vec3d(0, 0, 0));
    World::TWeapProto wallLaser;
    wallLaser.vp_normal = 1;
    wallLaser.life_time = 600;
    wallLaser.laser_spacing = 20;
    wallLaser.coll.roboColls.resize(3);
    for (int k = 0; k < 3; ++k) {
        wallLaser.coll.roboColls[k].coll_pos = vec3d(0, 0, 29.0 - k * 29.0);
        wallLaser.coll.roboColls[k].robo_coll_radius = 1.0f;
    }
    wallWorld->_weaponProtos[1] = wallLaser;
    wallWorld->_weaponProtos[1]._weaponFlags = World::TWeapProto::WEAPON_FLAGS_LASER;
    wallShooter._laser_weapon = 1;
    wallShooter._laser_fire_request = true;
    wallShooter._laser_requests.resize(1);
    wallShooter._laser_requests[0].start = wallShooter._position;
    wallShooter._laser_requests[0].dir = vec3d(0, 0, 1);
    wallShooter.UpdateLaser(&update);
    Check(!wallShooter._laser_beams.empty() && wallShooter._laser_beams[0].has_contact &&
          Near(wallShooter._laser_beams[0].end, vec3d(0, 0, 210)),
          "compound laser with small coll_radius hits thin wall via axis raycast");
    // energy_per_second replaces tick damage with a smooth per-frame drain.
    {
        WorldProbe rateWorld;
        Check(ParseWeapons(rateWorld, {
            "new_weapon 5", "model = laser", "energy = 100",
            "energy_per_second = 1000", "laser_energy_tick_time = 1000",
            "laser_energy_tick_time_user = 1000",
            "ai_fire_trigger_cone_forward_xyz = 90|90|1200", "end"}),
            "energy_per_second laser fixture parses");
        Unit rateShooter, rateTarget;
        rateShooter.Bind(rateWorld, 1, 301, vec3d(2400, -300, -2400));
        rateTarget.Bind(rateWorld, 2, 302, rateShooter._position + vec3d(0, 0, 300));
        rateShooter._weapon = 5;
        rateShooter._num_weapons = 1;
        rateShooter._weapon_projectile_counts[0] = rateShooter._weapon_projectile_count_maxs[0] = 1;
        rateShooter._num_targets = 1;
        rateShooter._fire_pos = vec3d(0, 0, 0);
        rateShooter._shield = rateTarget._shield = 0;
        bact_arg79 rateShot{};
        rateShot.start_point = rateShooter._fire_pos;
        rateShot.tgType = BACT_TGT_TYPE_UNIT;
        rateShot.target.pbact = &rateTarget;
        rateShot.direction = vec3d(0, 0, 1);
        update_msg frame{};
        frame.frameTime = 100;
        for (int i = 1; i <= 5; ++i) {
            rateShooter._clock = i * 100;
            rateShooter.RequestLaserFire(5, &rateShot);
            rateShooter.UpdateLaser(&frame);
        }
        Check(rateTarget._energy == 500,
              "energy_per_second laser drains every frame instead of one tick burst");

        // The ramp is a per-second growth: it follows contact time, not ticks.
        Check(ParseWeapons(rateWorld, {
            "new_weapon 7", "model = laser", "energy = 100",
            "energy_per_second = 1000", "laser_energy_tick_time = 1000",
            "laser_energy_tick_time_user = 1000",
            "laser_energy_increment_rate = 1000", "laser_max_energy = 1500",
            "ai_fire_trigger_cone_forward_xyz = 90|90|1200", "end"}),
            "ramping energy_per_second laser fixture parses");
        rateTarget._energy = 10000;
        rateShooter._laser_beams.clear();
        rateShooter._laser_active = false;
        rateShooter._weapon = 7;
        for (int i = 1; i <= 10; ++i) {
            rateShooter._clock = 1000 + i * 100;
            rateShooter.RequestLaserFire(7, &rateShot);
            rateShooter.UpdateLaser(&frame);
        }
        // 100+110+120+130+140 while growing, then 5 frames at the 150 cap.
        Check(rateTarget._energy == 8650,
              "energy_per_second laser ramps smoothly up to laser_max_energy per second");

        WorldProbe fractionWorld;
        Check(ParseWeapons(fractionWorld, {
            "new_weapon 6", "model = laser", "energy = 100",
            "energy_per_second = 50", "laser_energy_tick_time = 1000",
            "laser_energy_tick_time_user = 1000",
            "ai_fire_trigger_cone_forward_xyz = 90|90|1200", "end"}),
            "fractional energy_per_second laser fixture parses");
        Unit fractionShooter, fractionTarget;
        fractionShooter.Bind(fractionWorld, 1, 303, vec3d(2400, -300, -2400));
        fractionTarget.Bind(fractionWorld, 2, 304, fractionShooter._position + vec3d(0, 0, 300));
        fractionShooter._weapon = 6;
        fractionShooter._num_weapons = 1;
        fractionShooter._weapon_projectile_counts[0] = fractionShooter._weapon_projectile_count_maxs[0] = 1;
        fractionShooter._num_targets = 1;
        fractionShooter._fire_pos = vec3d(0, 0, 0);
        fractionShooter._upgradeAttack = 0.5f;
        fractionShooter._shield = fractionTarget._shield = 0;
        bact_arg79 fractionShot{};
        fractionShot.start_point = fractionShooter._fire_pos;
        fractionShot.tgType = BACT_TGT_TYPE_UNIT;
        fractionShot.target.pbact = &fractionTarget;
        fractionShot.direction = vec3d(0, 0, 1);
        frame.frameTime = 16;
        for (int i = 1; i <= 10; ++i) {
            fractionShooter._clock = i * 16;
            fractionShooter.RequestLaserFire(6, &fractionShot);
            fractionShooter.UpdateLaser(&frame);
        }
        Check(fractionTarget._energy == 996,
              "fractional energy_per_second applies attacker modifiers before sub-unit accumulation");
    }
    std::printf("CHECKS=%d FAILED=%d\n",checks,failures);
    return failures ? 1 : 0;
}
