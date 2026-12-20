// Focused probe for ground unit smooth unstuck (tank & car), anti-spin, and Host Station support production.
#include "../collision_shape.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "game/ypatank.h"
#include "game/ypacar.h"
#include "game/yparobo.h"
#include "game/host_ai_timing.h"
#include "game/ypagun.h"
#include "game/ypamissile.h"
#include "game/ypaflyer.h"
#include "game/ypaufo.h"
#include "system/inivals.h"
#include "nucleus/skeleton.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>
#undef main

namespace
{
int checks = 0, failures = 0;
void Check(bool ok, const char *label)
{
    ++checks;
    if ( !ok )
    {
        ++failures;
        std::printf("FAIL: %s\n", label);
    }
}

Collision::Part BoxPart(const vec3d &c, double x, double y, double z)
{
    Collision::Part p;
    for (const auto &v : {vec3d(-x, -y, -z), vec3d(x, -y, -z), vec3d(x, y, -z), vec3d(-x, y, -z),
                          vec3d(-x, -y, z),  vec3d(x, -y, z),  vec3d(x, y, z),  vec3d(-x, y, z)})
        p.vertices.push_back(c + v);
    p.faces = {{{0, 2, 1}}, {{0, 3, 2}}, {{4, 5, 6}}, {{4, 6, 7}}, {{0, 1, 5}}, {{0, 5, 4}},
               {{3, 7, 6}}, {{3, 6, 2}}, {{0, 4, 7}}, {{0, 7, 3}}, {{1, 2, 6}}, {{1, 6, 5}}};
    return p;
}

std::shared_ptr<Collision::Shape> MakeBoxShape(double x, double y, double z, double tol = 0.25)
{
    auto s = std::make_shared<Collision::Shape>();
    s->parts.push_back(BoxPart(vec3d(0, 0, 0), x, y, z));
    s->tolerance = tol;
    std::string err;
    Check(Collision::Build(*s, &err), err.c_str());
    return s;
}

struct UnstuckWorld : NC_STACK_ypaworld
{
    NC_STACK_skeleton floorSkelData;
    UAskeleton::Data floorData;
    UAskeleton::Data sideData, crossData;
    NC_STACK_skeleton side, cross;
    TSubSectorDesc subsection;
    NC_STACK_skeleton wallSkelData;
    UAskeleton::Data wallData;
    bool hasWall = true;
    double wallZ = -2200.0;
    double wallHalfX = 160.0;
    double steepSlopeZ = 1e9; // if set < 0, terrain north of steepSlopeZ has normal.y < 0.6

    UnstuckWorld()
    {
        _mapSize = Common::Point(8, 8);
        _cells.Resize(_mapSize);
        for (auto &sector : _secTypeArray)
            for (int x = 0; x < 3; ++x)
                for (int y = 0; y < 3; ++y)
                    sector.SubSectors.At(x, y) = &subsection;

        for (int y = 0; y < _mapSize.y; ++y)
        {
            for (int x = 0; x < _mapSize.x; ++x)
            {
                cellArea &c = _cells.At(x, y);
                c.CellId = Common::Point(x, y);
                c.Id = y * _mapSize.x + x;
                c.owner = 1;
                c.height = 0.0;
                c.SectorType = 1;
            }
        }
        floorData.POO = {vec3d(-150, 0, -150), vec3d(-150, 0, 150),
                         vec3d(150, 0, 150), vec3d(150, 0, -150)};
        UAskeleton::Polygon g;
        g.num_vertices = 4;
        g.A = 0; g.B = 1; g.C = 0; g.D = 0;
        for (int i = 0; i < 4; ++i) g.v[i] = i;
        floorData.polygons = {g};
        floorSkelData._resData = &floorData;
        _legoArray[0].CollisionSkelet = &floorSkelData;
        _legoArray[0].UseCollisionSkelet = &floorSkelData;
        sideData = floorData;
        side._resData = &sideData;
        _fillerSide = &side;
        crossData.POO = floorData.POO;
        crossData.POO.push_back(vec3d(0, 0, 0));
        for (int i = 0; i < 4; ++i)
        {
            UAskeleton::Polygon tri;
            tri.num_vertices = 3;
            tri.v[0] = i; tri.v[1] = (i + 1) % 4; tri.v[2] = 4;
            crossData.polygons.push_back(tri);
        }
        cross._resData = &crossData;
        _fillerCross = &cross;

        wallData.POO = {vec3d(-wallHalfX, -200, 0), vec3d(-wallHalfX, 0, 0),
                        vec3d(wallHalfX, 0, 0), vec3d(wallHalfX, -200, 0)};
        UAskeleton::Polygon w;
        w.num_vertices = 4;
        w.A = 0; w.B = 0; w.C = -1; w.D = 0;
        for (int i = 0; i < 4; ++i) w.v[i] = i;
        wallData.polygons = {w};
        wallSkelData._resData = &wallData;

        _collisionScene.reset(new Collision::Scene(*this));
    }

    ~UnstuckWorld()
    {
        _collisionScene.reset();
        _legoArray[0].CollisionSkelet = nullptr;
        _legoArray[0].UseCollisionSkelet = nullptr;
        _fillerSide = nullptr;
        _fillerCross = nullptr;
    }

    size_t GetSectorInfo(yw_130arg *arg) override
    {
        Common::Point id = World::PositionToSectorID(vec3d(arg->pos_x, 0, arg->pos_z));
        id.x = std::max(0, std::min(_mapSize.x - 1, id.x));
        id.y = std::max(0, std::min(_mapSize.y - 1, id.y));
        arg->CellId = id;
        arg->pcell = &_cells.At(id.x, id.y);
        return 1;
    }
    size_t ypaworld_func145(NC_STACK_ypabact *) override { return 1; }
    void ypaworld_func180(yw_arg180 *) override {}
    void ypaworld_func136(ypaworld_arg136 *arg) override
    {
        arg->isect = false;
        // Vertical ground ray
        if ( std::fabs(arg->vect.x) < 1e-4 && std::fabs(arg->vect.z) < 1e-4 && arg->vect.y > 1.0 )
        {
            const double y0 = arg->stPos.y;
            const double y1 = arg->stPos.y + arg->vect.y;
            if ( y0 <= 0.0 && y1 >= 0.0 )
            {
                arg->isect = true;
                arg->tVal = (0.0 - y0) / arg->vect.y;
                arg->isectPos = vec3d(arg->stPos.x, 0.0, arg->stPos.z);
                if ( arg->stPos.z >= steepSlopeZ && std::fabs(arg->stPos.x - 2400.0) <= 180.0 )
                {
                    wallData.polygons[0].B = 0.4; // steep slope (< 0.6)
                    arg->skel = &wallData;
                }
                else
                {
                    arg->skel = &floorData;
                }
                arg->polyID = 0;
            }
            return;
        }
        // Horizontal wall ray against the obstacle slab at z = wallZ, x in [2400 - wallHalfX, 2400 + wallHalfX]
        if ( hasWall && std::fabs(arg->vect.z) > 1e-6 )
        {
            const double t = (wallZ - arg->stPos.z) / arg->vect.z;
            if ( t >= 0.0 && t <= 1.0 )
            {
                const double hx = arg->stPos.x + arg->vect.x * t;
                if ( hx >= 2400.0 - wallHalfX && hx <= 2400.0 + wallHalfX )
                {
                    wallData.polygons[0].B = 0.0;
                    arg->isect = true;
                    arg->tVal = t;
                    arg->isectPos = arg->stPos + arg->vect * t;
                    arg->skel = &wallData;
                    arg->polyID = 0;
                }
            }
        }
    }
};

template <class Base>
struct GroundActor : Base
{
    void FightWithSect(bact_arg75 *) override {}
    void FightWithBact(bact_arg75 *) override {}
    int UnstuckPhase() const { return this->_groundUnstuckPhase; }
    int UnstuckLevel() const { return this->_groundUnstuckLevel; }
    uint8_t CollFlags() const { return this->_tankCollisionFlag; }
    void ForceStaleHillState()
    {
        this->_tankCollisionFlag = NC_STACK_ypatank::COLL_HILL_L;
        this->_tankCollisionWay = 0.0f;
        this->_tankCollisionAngle = 0.0f;
    }
    void Setup(UnstuckWorld &w, int gid, const vec3d &pos, const vec3d &tgt,
               const std::shared_ptr<Collision::Shape> &shape, int bactType)
    {
        this->_world = &w;
        this->_gid = gid;
        this->_owner = 1;
        this->_bact_type = bactType;
        this->_status = BACT_STATUS_NORMAL;
        this->_oflags = BACT_OFLAG_EXACTCOLL | BACT_OFLAG_BACTCOLL;
        this->_status_flg = BACT_STFLAG_LAND;
        this->_overeof = 13;
        this->_wrldSize = vec2d(9600, -9600);
        this->_mass = 10;
        this->_force = 100;
        this->_airconst = 2;
        this->_airconst_static = 2;
        this->_maxrot = 1.0f;
        this->_radius = shape ? shape->radius : 30.0f;
        this->_collisionShape = shape;
        this->_vp_normal = this->_vp_fire = this->_vp_wait = this->_vp_dead = nullptr;
        this->_vp_megadeth = this->_vp_genesis = nullptr;
        this->_soundcarrier.Resize(7);
        this->_rotation = mat3x3::Ident();
        this->_position = this->_old_pos = pos;
        this->_fly_dir = this->_rotation.AxisZ();
        this->_fly_dir_length = 0.0f;
        this->_thraction = 0.0f;
        this->_primTtype = BACT_TGT_TYPE_CELL;
        this->_primTpos = tgt;
        this->_primT.pcell = &w._cells.At(2, 2);
        this->_pSector = &w._cells.At(2, 2);
        this->_cellId = Common::Point(2, 2);
        this->_cellRef = this->_pSector->unitsList.push_back(this);
        this->_target_vec = tgt - pos;
    }
    void InitWall(UnstuckWorld &w, int gid, const vec3d &center, const std::shared_ptr<Collision::Shape> &shape)
    {
        this->_world = &w;
        this->_gid = gid;
        this->_owner = 0;
        this->_bact_type = BACT_TYPES_ROBO;
        this->_status = BACT_STATUS_NORMAL;
        this->_oflags = BACT_OFLAG_BACTCOLL;
        this->_position = this->_old_pos = center;
        this->_rotation = mat3x3::Ident();
        this->_collisionShape = shape;
        this->_radius = shape->radius;
        this->_soundcarrier.Resize(7);
        this->_pSector = &w._cells.At(2, 2);
        this->_cellRef = this->_pSector->unitsList.push_back(this);
        w._collisionScene->UpdateActor(this);
    }
    void InitUnit(NC_STACK_ypaworld *w, int vehicleId, int owner, int gid, const vec3d &pos, cellArea *cell)
    {
        this->_world = w;
        this->Renew();
        this->_vehicleID = vehicleId;
        this->_bact_type = w->GetVhclProtos()[vehicleId].model_id;
        this->_owner = owner;
        this->_gid = gid;
        this->_energy = this->_energy_max = w->GetVhclProtos()[vehicleId].energy;
        this->_position = this->_old_pos = pos;
        this->_wrldSize = vec2d(9600, -9600);
        this->_soundcarrier.Resize(17);
        this->_vp_normal = this->_vp_fire = this->_vp_wait = this->_vp_dead = nullptr;
        this->_vp_megadeth = this->_vp_genesis = nullptr;
        this->_pSector = cell;
        this->_cellId = cell->CellId;
        this->_cellRef = cell->unitsList.push_back(this);
        this->_status = BACT_STATUS_NORMAL;
    }
};

template <class ActorT>
void StepGround(ActorT &a, UnstuckWorld &w, int dtMs = 20, bool advanceClock = true)
{
    const vec3d oldPos = a._position;
    const mat3x3 oldRot = a._rotation;
    if ( advanceClock )
        w._timeStamp += dtMs;
    a._clock += dtMs;
    a.ResolveShapeMovement(oldPos, oldRot);
    update_msg u;
    u.gTime = w._timeStamp;
    u.frameTime = dtMs;
    a._target_vec = a._primTpos - a._position;
    a.AI_layer3(&u);
    a.ResolveShapeMovement(oldPos, oldRot, dtMs);
}

std::unique_ptr<GroundActor<NC_STACK_ypabact>> MakeWorldWall(UnstuckWorld &w, int gid, const vec3d &center, double hx, double hy, double hz)
{
    auto wallShape = MakeBoxShape(hx, hy, hz, 0.25);
    auto wall = std::make_unique<GroundActor<NC_STACK_ypabact>>();
    wall->InitWall(w, gid, center, wallShape);
    return wall;
}

void TestWallUnstuck(bool testCar)
{
    UnstuckWorld w;
    w.wallZ = -2200.0;
    w.wallHalfX = 160.0;
    auto wall = MakeWorldWall(w, 901, vec3d(2400.0, -50.0, -2170.0), 160.0, 50.0, 30.0);

    auto hull = MakeBoxShape(20.0, 13.0, 32.0, 0.25);
    const vec3d start(2400.0, -13.0, -2260.0);
    const vec3d target(2400.0, -13.0, -1600.0);

    double maxFrameStep = 0.0;
    double maxYawStep = 0.0;
    bool sawUnstuck = false;
    bool movedClearOfWall = false;

    auto runTest = [&](auto &unit)
    {
        for (int frame = 0; frame < 1000; ++frame)
        {
            const vec3d prevPos = unit._position;
            const vec2d prevFwd = unit._rotation.AxisZ().XZ();
            StepGround(unit, w, 20);
            const double step = (unit._position - prevPos).length();
            maxFrameStep = std::max(maxFrameStep, step);

            vec2d curFwd = unit._rotation.AxisZ().XZ();
            if ( prevFwd.length() > 1e-4 && curFwd.length() > 1e-4 )
            {
                const double d = std::max(-1.0, std::min(1.0, prevFwd.dot(curFwd) / (prevFwd.length() * curFwd.length())));
                maxYawStep = std::max(maxYawStep, (double)clp_acos((float)d));
            }

            if ( unit.UnstuckPhase() != 0 )
                sawUnstuck = true;
            if ( unit._position.z > -2100.0 )
            {
                movedClearOfWall = true;
                break;
            }
        }
    };

    if ( testCar )
    {
        GroundActor<NC_STACK_ypacar> car;
        car.Setup(w, 10, start, target, hull, BACT_TYPES_CAR);
        runTest(car);
    }
    else
    {
        GroundActor<NC_STACK_ypatank> tank;
        tank.Setup(w, 10, start, target, hull, BACT_TYPES_TANK);
        runTest(tank);
    }

    const char *kind = testCar ? "car" : "tank";
    std::printf("AVOID_WALL_%s sawUnstuck=%d escaped=%d maxStep=%.3f maxYaw=%.4f\n",
                kind, sawUnstuck, movedClearOfWall, maxFrameStep, maxYawStep);
    Check(!sawUnstuck, testCar ? "simple wall lets car use normal avoidance without unstuck"
                               : "simple wall lets tank use normal avoidance without unstuck");
    Check(movedClearOfWall, testCar ? "car smoothly drives around blocking wall" : "tank smoothly drives around blocking wall");
    Check(maxFrameStep < 8.0, testCar ? "car has zero micro-teleports" : "tank has zero micro-teleports");
    Check(maxYawStep <= 0.025, testCar ? "car has zero rotation snaps" : "tank has zero rotation snaps");
    w._collisionScene.reset();
}

void TestCornerUnstuck()
{
    // U-shaped pocket: front wall + left wall + right wall so normal forward avoidance cannot exit.
    UnstuckWorld w;
    w.wallZ = -2200.0;
    w.wallHalfX = 160.0;
    auto frontWall = MakeWorldWall(w, 910, vec3d(2400.0, -50.0, -2170.0), 160.0, 50.0, 30.0);
    auto leftWall  = MakeWorldWall(w, 911, vec3d(2340.0, -50.0, -2260.0), 20.0, 50.0, 90.0);
    auto rightWall = MakeWorldWall(w, 912, vec3d(2460.0, -50.0, -2260.0), 20.0, 50.0, 90.0);

    auto hull = MakeBoxShape(20.0, 13.0, 32.0, 0.25);
    GroundActor<NC_STACK_ypatank> tank;
    tank.Setup(w, 15, vec3d(2400.0, -13.0, -2260.0), vec3d(2400.0, -13.0, -1600.0), hull, BACT_TYPES_TANK);

    double maxFrameStep = 0.0;
    double maxYawStep = 0.0;
    bool sawUnstuck = false;
    bool backedOut = false;
    for (int frame = 0; frame < 1100; ++frame)
    {
        const vec3d prevPos = tank._position;
        const vec2d prevFwd = tank._rotation.AxisZ().XZ();
        StepGround(tank, w, 20);
        const double step = (tank._position - prevPos).length();
        if ( step > 8.0 )
            std::printf("  BIG_STEP frame=%d step=%.3f phase=%d prev=(%.2f,%.2f) cur=(%.2f,%.2f)\n",
                        frame, step, tank.UnstuckPhase(), prevPos.x, prevPos.z, tank._position.x, tank._position.z);
        maxFrameStep = std::max(maxFrameStep, step);
        vec2d curFwd = tank._rotation.AxisZ().XZ();
        if ( prevFwd.length() > 1e-4 && curFwd.length() > 1e-4 )
        {
            const double d = std::max(-1.0, std::min(1.0, prevFwd.dot(curFwd) / (prevFwd.length() * curFwd.length())));
            maxYawStep = std::max(maxYawStep, (double)clp_acos((float)d));
        }
        if ( tank.UnstuckPhase() != 0 )
            sawUnstuck = true;
        if ( tank._position.z < -2310.0 )
            backedOut = true;
    }

    std::printf("CORNER_UNSTUCK saw=%d backedOut=%d maxStep=%.3f maxYaw=%.4f finalZ=%.2f\n",
                sawUnstuck, backedOut, maxFrameStep, maxYawStep, tank._position.z);
    Check(sawUnstuck, "tank trapped in U-pocket triggers smooth unstuck");
    Check(backedOut, "tank smoothly backs out of U-pocket");
    Check(maxFrameStep < 8.0, "corner unstuck has zero micro-teleports");
    Check(maxYawStep <= 0.06, "corner unstuck has zero rotation snaps");
    w._collisionScene.reset();
}

void TestClusterUnravel()
{
    UnstuckWorld w;
    w.wallZ = -2150.0;
    w.wallHalfX = 240.0;
    auto wall = MakeWorldWall(w, 902, vec3d(2400.0, -50.0, -2120.0), 240.0, 50.0, 30.0);

    auto hull = MakeBoxShape(20.0, 13.0, 32.0, 0.25);
    const vec3d target(2400.0, -13.0, -1500.0);
    std::vector<std::unique_ptr<GroundActor<NC_STACK_ypatank>>> tanks;
    for (int i = 0; i < 3; ++i)
    {
        tanks.emplace_back(new GroundActor<NC_STACK_ypatank>);
        tanks.back()->Setup(w, 20 + i, vec3d(2400.0, -13.0, -2200.0 - i * 85.0), target, hull, BACT_TYPES_TANK);
    }

    double maxStep = 0.0;
    for (int frame = 0; frame < 1000; ++frame)
    {
        w._timeStamp += 20;
        for (auto &t : tanks)
        {
            const vec3d prev = t->_position;
            StepGround(*t, w, 20, false);
            maxStep = std::max(maxStep, (t->_position - prev).length());
        }
    }

    double minStartDist = 0.0;
    for (int i = 0; i < 3; ++i)
    {
        const double lateral = std::fabs(tanks[i]->_position.x - 2400.0);
        const double progressZ = tanks[i]->_position.z - (-2200.0 - i * 85.0);
        minStartDist = std::max(minStartDist, std::max(lateral, progressZ));
    }
    std::printf("CLUSTER maxStep=%.3f maxDisplacement=%.2f\n", maxStep, minStartDist);
    Check(maxStep < 8.0, "cluster unstuck never micro-teleports");
    Check(minStartDist > 100.0, "lined-up stuck tanks unravel and spread laterally");
    w._collisionScene.reset();
}

void TestSlopeAntiSpin()
{
    UnstuckWorld w;
    w.hasWall = false;
    w.steepSlopeZ = -2220.0;

    auto hull = MakeBoxShape(20.0, 13.0, 32.0, 0.25);
    GroundActor<NC_STACK_ypatank> tank;
    tank.Setup(w, 30, vec3d(2400.0, -13.0, -2230.0), vec3d(2400.0, -13.0, -1600.0), hull, BACT_TYPES_TANK);
    tank.ForceStaleHillState();

    double maxYawStep = 0.0;
    double minReverseZ = tank._position.z;
    bool triggeredUnstuck = false;
    for (int frame = 0; frame < 1000; ++frame)
    {
        const vec2d prevFwd = tank._rotation.AxisZ().XZ();
        StepGround(tank, w, 20);
        const vec2d curFwd = tank._rotation.AxisZ().XZ();
        if ( prevFwd.length() > 1e-4 && curFwd.length() > 1e-4 )
        {
            const double d = std::max(-1.0, std::min(1.0, prevFwd.dot(curFwd) / (prevFwd.length() * curFwd.length())));
            maxYawStep = std::max(maxYawStep, (double)clp_acos((float)d));
        }
        if ( tank.UnstuckPhase() != 0 )
        {
            triggeredUnstuck = true;
            minReverseZ = std::min(minReverseZ, tank._position.z);
        }
    }

    std::printf("SLOPE_ANTISPIN unstuck=%d maxYaw=%.4f minZ=%.2f finalZ=%.2f\n",
                triggeredUnstuck, maxYawStep, minReverseZ, tank._position.z);
    Check(maxYawStep <= 0.025, "stale hill state never causes a 180-deg spin snap");
    Check(triggeredUnstuck && minReverseZ < -2224.0 && tank._position.z > -2100.0,
          "tank on steep slope smoothly backs off and drives around without spinning");
    w._collisionScene.reset();
}

struct SupportRoboTestWorld : UnstuckWorld
{
    int createdCount = 0;
    std::vector<std::unique_ptr<NC_STACK_ypabact>> ownedUnits;

    SupportRoboTestWorld()
    {
        hasWall = false;
        _vhclProtos.resize(4);

        // Proto 1: standard tank
        _vhclProtos[1].model_id = BACT_TYPES_TANK;
        _vhclProtos[1].energy = 10000;
        _vhclProtos[1].disable_enable_bitmask = 0xFF;
        _vhclProtos[1].job_conquer = 6;
        _vhclProtos[1].job_fighttank = 6;

        // Proto 2: mobile power support vehicle
        _vhclProtos[2].model_id = BACT_TYPES_TANK;
        _vhclProtos[2].energy = 10000;
        _vhclProtos[2].disable_enable_bitmask = 0xFF;
        _vhclProtos[2].power = 100;
        _vhclProtos[2].power_radius_xyz = vec3d(1500, 60, 1500);
        _vhclProtos[2].job_support = 6;

        for (int y = 0; y < _mapSize.y; ++y)
            for (int x = 0; x < _mapSize.x; ++x)
                _cells.At(x, y).owner = 2;
    }

    size_t GetSectorInfo(yw_130arg *arg) override
    {
        arg->CellId = Common::Point(2, 2);
        arg->pcell = &_cells.At(2, 2);
        return 1;
    }

    NC_STACK_ypabact *ypaworld_func146(ypaworld_arg146 *arg) override
    {
        ++createdCount;
        auto *u = new GroundActor<NC_STACK_ypabact>();
        u->InitUnit(this, arg->vehicle_id, 2, 500 + createdCount, arg->pos, &_cells.At(2, 2));
        _unitsList.push_back(u);
        ownedUnits.emplace_back(u);
        return u;
    }
};

struct TestRobo : NC_STACK_yparobo
{
    void InitRobo(SupportRoboTestWorld &w)
    {
        _world = &w;
        Renew();
        _gid = 1;
        _owner = 2;
        _bact_type = BACT_TYPES_ROBO;
        _status = BACT_STATUS_NORMAL;
        _energy_max = 100000;
        _energy = 70000; // 70% (< 90%, testing the old v27 block)
        _roboEpDefense = 50;
        _roboTimeScale = 600000;
        _roboSupportDelay = 0;
        _roboState = 0;
        _roboVehicleDuty = 0;
        _roboBuildingDuty = 0;
        _roboDockTime = 0;
        _roboDockUser = 0;
        _roboDockPos = vec3d(0, 0, 0);
        _roboNewAI = true;
        _wrldSectors = w._mapSize;
        _wrldSize = vec2d(7200, -7200);
        _soundcarrier.Resize(17);
        _position = _old_pos = vec3d(3000, 0, -3000);
        _rotation = mat3x3::Ident();
        _pSector = &w._cells.At(2, 2);
        _cellId = Common::Point(2, 2);
    }
    bool TryRelocation(int energy, bool danger, bool enabled)
    {
        _energy = energy;
        _roboNewAI = enabled;
        _roboState = ROBOSTATE_FOUNDPLACE | (danger ? ROBOSTATE_DANGER : 0);
        _roboEpDefense = 0;
        _roboEpChangePlace = 40;
        _roboPositionCellID = 3 + 2 * _wrldSectors.x;
        _roboPositionValue = 50;
        _roboPositionDelay = 60000;
        RunWish(16);
        return _roboBuildingDuty == ROBOSTATE_CHANGEPLACE;
    }
    int SupportDelay() const { return _roboSupportDelay; }
    void SetSupportDelay(int d) { _roboSupportDelay = d; }
    void SetDockBusy(bool busy)
    {
        if ( busy ) _roboState |= ROBOSTATE_DOCKINUSE;
        else _roboState &= ~ROBOSTATE_DOCKINUSE;
    }
    void ClearDock() { _roboState &= ~ROBOSTATE_DOCKINUSE; }
    void RunWish(int ms)
    {
        update_msg u;
        u.frameTime = ms;
        u.gTime = _clock + ms;
        AI_doWish(&u);
    }
};

void TestHostTiming()
{
    Check(HostAI::Cooldown(600000, 70) == 180000, "normal Host cooldown");
    Check(HostAI::Cooldown(30000000, 10) == 27000000, "long timeline does not wrap");
    Check(HostAI::Cooldown(-1, 25) == 0 && HostAI::Cooldown(600000, 101) == 0, "safe cooldown bounds");
    Check(HostAI::SafetyDivisor(101) == 10 && HostAI::SafetyDivisor(40) == 20, "safe flak divisor");
    Check(HostAI::Tick(INT_MIN, 20) == -INT_MAX && HostAI::Tick(10, 20) == -10, "safe wish age");
    SupportRoboTestWorld w;
    TestRobo robo;
    robo.InitRobo(w);
    Check(!robo.TryRelocation(44000, true, false), "legacy relocation unchanged");
    Check(!robo.TryRelocation(45000, true, true), "45 percent still waits");
    Check(!robo.TryRelocation(44000, false, true), "safe Host waits");
    Check(robo.TryRelocation(44000, true, true), "endangered Host can relocate during cooldown");
}

void TestSupportProduction()
{
    SupportRoboTestWorld w;
    TestRobo robo;
    robo.InitRobo(w);

    // 3 squads on own land
    std::vector<std::unique_ptr<GroundActor<NC_STACK_ypabact>>> squads;
    for (int i = 0; i < 3; ++i)
    {
        auto u = std::make_unique<GroundActor<NC_STACK_ypabact>>();
        u->InitUnit(&w, 1, 2, 100 + i, robo._position + vec3d(100 * (i + 1), 0, 0), &w._cells.At(2, 2));
        u->_host_station = &robo;
        u->_status = BACT_STATUS_IDLE; // also triggers v77 near Host Station!
        robo.AddSubject(u.get());
        squads.push_back(std::move(u));
    }

    // 1st support unit already exists and is IDLE (the exact state that blocked 2nd support!)
    auto sup1 = std::make_unique<GroundActor<NC_STACK_ypabact>>();
    sup1->InitUnit(&w, 2, 2, 200, vec3d(3800, 0, -3000), &w._cells.At(2, 2));
    sup1->_host_station = &robo;
    sup1->_status = BACT_STATUS_IDLE;
    sup1->_primTtype = BACT_TGT_TYPE_CELL;
    sup1->_primTpos = vec3d(3800, 0, -3000);
    robo.AddSubject(sup1.get());

    // Simulate dock busy while support delay ticks down
    robo.SetSupportDelay(5000);
    robo.SetDockBusy(true);
    robo.RunWish(5000);
    Check(robo.SupportDelay() == 0 && w.createdCount == 0,
          "support delay counts down even while dock is busy");

    // Now dock becomes free: should build a 2nd support unit without recalling sup1
    robo.ClearDock();
    robo.RunWish(20);
    Check(w.createdCount == 1,
          "Host Station produces 2nd support unit even with 1st support IDLE, <90% energy and nearby idle units");
    Check((sup1->_primTpos - vec3d(3800, 0, -3000)).length() < 1.0,
          "producing 2nd support unit does not recall existing 1st support unit");
    Check(robo.SupportDelay() > 0 && robo.SupportDelay() <= 60000,
          "support delay scales reasonably after building a support unit");

    // Advance past delay and produce 3rd support (now 3 supports for 3 squads)
    robo.ClearDock();
    robo.SetSupportDelay(0);
    robo.RunWish(20);
    Check(w.createdCount == 2,
          "Host Station produces 3rd support unit for the 3rd squad");

    // Finish CREATE on produced supports so IsActiveSupportUnit() is true
    for (auto &u : w.ownedUnits)
        u->_status = BACT_STATUS_NORMAL;

    // Now supports == 3 == squads: should NOT build a 4th and should NOT lock a long delay
    robo.ClearDock();
    robo.SetSupportDelay(0);
    robo.RunWish(20);
    Check(w.createdCount == 2 && robo.SupportDelay() == 0,
          "Host Station stops at 1 support per squad without locking long delay");
}
} // namespace

void TestNoFalseTrigger()
{
    UnstuckWorld w;
    w.hasWall = false;
    auto hull = MakeBoxShape(20.0, 13.0, 32.0, 0.25);

    // 1. Tank turning 180 degrees in open ground must NOT trigger unstuck
    GroundActor<NC_STACK_ypatank> turner;
    turner.Setup(w, 40, vec3d(2400.0, -13.0, -2400.0), vec3d(2400.0, -13.0, -3200.0), hull, BACT_TYPES_TANK);
    turner._maxrot = 0.5f; // slow turn (~6.3s for 180 deg)
    bool sawUnstuckTurning = false;
    for (int frame = 0; frame < 250; ++frame)
    {
        StepGround(turner, w, 20);
        if ( turner.UnstuckPhase() != 0 )
            sawUnstuckTurning = true;
    }
    Check(!sawUnstuckTurning, "slow 180-deg turn in open ground does not false-trigger unstuck");

    // 2. Tank in active combat hold must NOT trigger unstuck
    GroundActor<NC_STACK_ypatank> fighter;
    fighter.Setup(w, 41, vec3d(2400.0, -13.0, -2400.0), vec3d(2400.0, -13.0, -1600.0), hull, BACT_TYPES_TANK);
    fighter._status_flg |= BACT_STFLAG_ATTACK | BACT_STFLAG_FIGHT_P;
    bool sawUnstuckFighting = false;
    for (int frame = 0; frame < 300; ++frame)
    {
        StepGround(fighter, w, 20);
        if ( fighter.UnstuckPhase() != 0 )
            sawUnstuckFighting = true;
    }
    Check(!sawUnstuckFighting, "tank fighting in place does not false-trigger unstuck");
    w._collisionScene.reset();
}

struct MissileProbe : NC_STACK_ypamissile
{
    void HitUnit(NC_STACK_ypaworld *w, NC_STACK_ypabact *target, const vec3d &pos, const vec3d &dir, float directPush)
    {
        _world = w;
        _position = pos;
        _fly_dir = dir;
        _fly_dir.normalise();
        _old_pos = _position - _fly_dir * 10.0;
        _mislDirectPush = directPush;
        _mislBlastPush = 0.0f;
        _mislBlastEnergy = 0;
        _energy = 100;
        _owner = 2;
        _mislEmitter = nullptr;
        ApplyDirectHitToBact(target, true, 1.0f);
    }

    void Blast(NC_STACK_ypaworld *w, const vec3d &pos, float force, float radius)
    {
        _world = w;
        _position = pos;
        _owner = 2;
        _mislBlastPush = force;
        _mislBlastRadius = radius;
        _mislBlastFalloff = 1;
        ApplyBlastToUnits();
    }
};

void TestGroundHitNoVerticalHop()
{
    UnstuckWorld w;
    w.hasWall = false;
    auto hull = MakeBoxShape(20.0, 13.0, 32.0, 0.25);

    GroundActor<NC_STACK_ypatank> tank;
    tank.Setup(w, 50, vec3d(2400.0, -13.0, -2400.0), vec3d(2400.0, -13.0, -2400.0), hull, BACT_TYPES_TANK);
    tank._energy = tank._energy_max = 100000;
    tank._status = BACT_STATUS_IDLE;
    tank._primTtype = BACT_TGT_TYPE_NONE;

    // 1. Direct hit from above-front with configured push
    MissileProbe shot;
    shot.HitUnit(&w, &tank, vec3d(2400.0, -50.0, -2440.0), vec3d(0.0, 0.7, 0.7), 4.0f);

    Check((tank._status_flg & BACT_STFLAG_LAND) != 0,
          "direct projectile hit on grounded tank preserves BACT_STFLAG_LAND");

    double maxDeltaY = 0.0;
    const double startX = tank._position.x;
    const double startZ = tank._position.z;
    for (int frame = 0; frame < 20; ++frame)
    {
        update_msg u;
        u.frameTime = 20;
        u.gTime = w._timeStamp + 20;
        tank.UpdateConfiguredPush(&u);
        maxDeltaY = std::max(maxDeltaY, std::fabs(tank._position.y - (-13.0)));
    }
    const double pushedXZ = std::hypot(tank._position.x - startX, tank._position.z - startZ);
    std::printf("HIT_PUSH pushedXZ=%.2f maxDeltaY=%.5f landed=%d\n",
                pushedXZ, maxDeltaY, (tank._status_flg & BACT_STFLAG_LAND) != 0);
    Check(pushedXZ > 5.0 && maxDeltaY < 0.01,
          "angled push moves grounded tank horizontally with zero vertical hop");

    // 2. Legacy ApplyImpulse from below the chassis center
    bact_arg83 imp;
    imp.pos = tank._position + vec3d(0.0, 13.0, -20.0);
    imp.pos2 = vec3d(0.0, -1.0, 1.0);
    imp.energ = 50000;
    imp.force = 200;
    imp.mass = 100;
    tank.ApplyImpulse(&imp);
    Check(std::fabs(tank._position.y - (-13.0)) < 0.01 && (tank._status_flg & BACT_STFLAG_LAND) != 0,
          "legacy ApplyImpulse on grounded tank causes zero vertical hop");
    w._collisionScene.reset();
}

struct FlyerActor : GroundActor<NC_STACK_ypaflyer>
{
    void FightWithSect(bact_arg75 *) override {}
    void FightWithBact(bact_arg75 *) override {}

    void SetupZeppelin(UnstuckWorld &w, const std::shared_ptr<Collision::Shape> &zeppHull)
    {
        _world = &w;
        Renew();
        _gid = 60;
        _owner = 1;
        _bact_type = BACT_TYPES_FLYER;
        _status = BACT_STATUS_NORMAL;
        _oflags = BACT_OFLAG_EXACTCOLL | BACT_OFLAG_BACTCOLL;
        _status_flg = 0;
        _mass = 100;
        _force = 3333;
        _airconst = _airconst_static = 570;
        _maxrot = 0.2f;
        _height = 350;
        _overeof = 97.2f;
        _radius = 100.0f;
        _flyerBoost = _mass * 9.80665;
        _wrldSize = vec2d(9600, -9600);
        _soundcarrier.Resize(17);
        _vp_normal = _vp_fire = _vp_wait = _vp_dead = nullptr;
        _vp_megadeth = _vp_genesis = nullptr;
        _collisionShape = zeppHull;
        _rotation = mat3x3::Ident();
        _position = _old_pos = vec3d(2400.0, -250.0, -2340.0);
        _fly_dir = _rotation.AxisZ();
        _fly_dir_length = 20.0f;
        _primTtype = BACT_TGT_TYPE_CELL;
        _primTpos = vec3d(2400.0, -250.0, -1600.0);
        _primT.pcell = &w._cells.At(2, 2);
        _pSector = &w._cells.At(2, 2);
        _cellId = Common::Point(2, 2);
        _cellRef = _pSector->unitsList.push_back(this);
    }
};

void TestAirHitUsesFlightPhysics()
{
    UnstuckWorld w;
    w.hasWall = false;
    FlyerActor flyer;
    flyer.SetupZeppelin(w, MakeBoxShape(30.0, 40.0, 85.0, 0.25));
    flyer._energy = flyer._energy_max = 100000;
    const vec3d start = flyer._position;
    const vec3d sideshot(1.0, 0.0, 0.0);
    MissileProbe shot;
    shot.HitUnit(&w, &flyer, start - sideshot * 30.0, sideshot, 1.0f);
    const vec3d velocity = flyer._fly_dir * flyer._fly_dir_length;
    Check(velocity.x > 5.0 && std::fabs(velocity.z - 20.0) < 0.001,
          "side hit adds to real flight velocity and preserves forward momentum");
    Check(std::fabs(flyer.GetConfiguredAirPushVisualRotation().AxisX().y) > 0.02 &&
          std::fabs(flyer._rotation.AxisX().y) < 0.001,
          "side hit rolls the aircraft model without steering the aircraft");

    update_msg update{};
    update.frameTime = 20;
    flyer.UpdateConfiguredPush(&update);
    Check((flyer._position - start).length() < 0.001,
          "flight impulse does not add a separate positional push");
    move_msg move{};
    move.field_0 = 0.02f;
    flyer.Move(&move);
    Check(flyer._position.x > start.x + 0.5,
          "normal aircraft movement integrates the hit");

    flyer._rotation = mat3x3::Ident();
    flyer._fly_dir = flyer._rotation.AxisZ();
    flyer._fly_dir_length = 20.0f;
    const vec3d blastOffset(60.0, -10.0, 0.0);
    MissileProbe blast;
    blast.Blast(&w, flyer._position - blastOffset, 1.0f, 120.0f);
    const vec3d blastVelocity = flyer._fly_dir * flyer._fly_dir_length;
    Check(blastVelocity.x > 5.0 && blastVelocity.x < velocity.x &&
          std::fabs(blastVelocity.y) < 0.001,
          "radial blast loses strength with distance and pushes sideways");

    w.GetVhclProtos().resize(2);
    flyer._vehicleID = 1;
    w.GetVhclProtos()[1].push_resistance = 1.0f;
    MissileProbe resistedBlast;
    resistedBlast.Blast(&w, flyer._position - blastOffset, 1.0f, 120.0f);
    Check((flyer._fly_dir * flyer._fly_dir_length - blastVelocity).length() < 0.001,
          "full resistance blocks a configured airborne blast");

    flyer._rotation = mat3x3::Ident();
    const vec3d frontShot(0.0, 0.0, -1.0);
    MissileProbe frontalHit;
    w.GetVhclProtos()[1].push_resistance = 0.5f;
    frontalHit.HitUnit(&w, &flyer, flyer._position - frontShot * 30.0, frontShot, 1.0f);
    const vec3d frontalVelocity = flyer._fly_dir * flyer._fly_dir_length;
    Check(frontalVelocity.z < blastVelocity.z &&
          std::fabs(flyer.GetConfiguredAirPushVisualRotation().AxisZ().y) > 0.02,
          "frontal hit slows forward flight and pitches the aircraft model");

    for (int i = 0; i < 10; ++i)
        flyer.ApplyConfiguredPush(sideshot, 10.0f);
    Check(flyer.GetConfiguredAirPushVisualRotation().AxisY().y >= std::cos(0.16) - 0.00001,
          "repeated impacts keep visual roll within its limit");
    for ( int f = 0; f < 60; ++f )
        flyer.UpdateConfiguredPush(&update);
    Check(std::fabs(flyer.GetConfiguredAirPushVisualRotation().AxisX().y) < 0.001,
          "visual roll settles once impacts stop");
    w._collisionScene.reset();
}

void TestWaspImpactResponse()
{
    UnstuckWorld w;
    w.hasWall = false;
    w.GetVhclProtos().resize(7);
    w.GetVhclProtos()[6].push_resistance = 0.15f;
    const vec3d origin(2400.0, -250.0, -2400.0);
    const vec3d target = origin + vec3d(0.0, 0.0, 600.0);

    auto travel = [&](int attack)
    {
        GroundActor<NC_STACK_ypabact> wasp;
        wasp.Setup(w, 70, origin, target, nullptr, BACT_TYPES_BACT);
        wasp._vehicleID = 6;
        wasp._mass = 400;
        wasp._force = 7000;
        wasp._airconst = wasp._airconst_static = 110;
        wasp._thraction = wasp._mass * 9.80665;
        wasp._energy = wasp._energy_max = 9000;
        wasp._invulnerable = true;
        wasp._status_flg = 0;
        MissileProbe shot;
        if ( attack == 1 )
            shot.HitUnit(&w, &wasp, origin - vec3d(15.0, -30.0, 0.0), vec3d(1.0, -2.0, 0.0), 1.75f);
        if ( attack == 2 )
            shot.Blast(&w, origin - vec3d(40.0, -20.0, 0.0), 1.50f, 90.0f);
        if ( attack == 3 )
            shot.HitUnit(&w, &wasp, origin - vec3d(30.0, 0.0, 0.0), vec3d(1.0, 0.0, 0.0), 0.66f);

        Check(wasp._energy == 9000, "invulnerable Wasp keeps its energy during impact");
        for ( int f = 0; f < 15; ++f )
            StepGround(wasp, w);
        const vec3d delta = wasp._position - origin;
        w._collisionScene->Forget(&wasp);
        wasp._cellRef.Detach();
        return delta;
    };

    const vec3d control = travel(0);
    const vec3d tiger = travel(1) - control;
    const vec3d splash = travel(2) - control;
    const vec3d tienYing = travel(3) - control;
    std::printf("WASP_300MS lateral tiger=%.2f splash=%.2f tienYing=%.2f\n", tiger.x, splash.x, tienYing.x);
    Check(tiger.x > 40.0 && std::fabs(tiger.y) < 10.0,
          "Tiger rocket pushes a flying Wasp laterally even when fired upwards");
    Check(splash.x > 10.0 && std::fabs(splash.y) < 8.0,
          "Tiger blast at half radius displaces a flying Wasp sideways");
    Check(tienYing.x > 7.0 && std::fabs(tienYing.y) < 5.0,
          "Tien Ying plasma noticeably deflects a Wasp during AI flight");

    GroundActor<NC_STACK_ypabact> landed;
    const vec3d pad(2400.0, -13.0, -2400.0);
    landed.Setup(w, 71, pad, pad, nullptr, BACT_TYPES_BACT);
    landed._vehicleID = 6;
    landed._energy = landed._energy_max = 9000;
    MissileProbe shot;
    shot.HitUnit(&w, &landed, pad + vec3d(-12.0, 20.0, 0.0), vec3d(1.0, -1.0, 0.0), 1.75f);
    update_msg update{};
    update.frameTime = 20;
    for ( int f = 0; f < 15; ++f )
        landed.UpdateConfiguredPush(&update);
    const vec3d slide = landed._position - pad;
    std::printf("LANDED_HELI_300MS lateral=%.2f height=%.2f landed=%d\n",
                slide.x, -slide.y, (landed._status_flg & BACT_STFLAG_LAND) != 0);
    Check((landed._status_flg & BACT_STFLAG_LAND) && slide.x > 40.0 && std::abs(slide.y) < 0.01,
          "direct hit slides a landed helicopter along its support");
    landed._cellRef.Detach();

    GroundActor<NC_STACK_ypaufo> viewer;
    viewer.Setup(w, 72, origin, target, nullptr, BACT_TYPES_UFO);
    viewer._status_flg = 0;
    viewer._oflags |= BACT_OFLAG_USERINPT | BACT_OFLAG_VIEWER;
    viewer._energy = viewer._energy_max = 9000;
    MissileProbe sideHit;
    sideHit.HitUnit(&w, &viewer, origin - vec3d(30.0, 0.0, 0.0), vec3d(1.0, 0.0, 0.0), 1.65f);
    Check((viewer._rotation.AxisY() - vec3d::OY(1.0)).length() < 0.001 &&
          (viewer.GetConfiguredAirPushVisualRotation().AxisY() - vec3d::OY(1.0)).length() < 0.001 &&
          viewer._fly_dir.x > 0.9,
          "side impact translates the Scout without turning its cockpit");
    w._collisionScene.reset();
}

void TestWeaselDefensiveVolley()
{
    UnstuckWorld w;
    w.hasWall = false;
    w.GetVhclProtos().resize(21);
    w.GetVhclProtos()[20].push_resistance = 0.30f;
    const vec3d origin(2600.0, -180.0, -2200.0);
    const vec3d weasel(2600.0, -13.0, -2700.0);

    auto advance = [&](int shots)
    {
        GroundActor<NC_STACK_ypabact> heli;
        heli.Setup(w, 73, origin, weasel, nullptr, BACT_TYPES_BACT);
        heli._vehicleID = 20;
        heli._mass = 400;
        heli._force = 5700;
        heli._maxrot = 0.9f;
        heli._airconst = heli._airconst_static = 110;
        heli._status_flg = 0;
        heli._energy = heli._energy_max = 18000;
        heli._rotation = mat3x3::RotateY(C_PI);
        heli._fly_dir = heli._rotation.AxisZ();
        heli._fly_dir_length = 22.0f;
        for ( int f = 0; f < 20; ++f )
        {
            if ( f % 5 == 0 && f / 5 < shots )
            {
                MissileProbe dart;
                vec3d dir = heli._position - weasel;
                dir.normalise();
                dart.HitUnit(&w, &heli, heli._position - dir * 30.0, dir, 1.25f);
            }
            StepGround(heli, w);
        }
        const double forwardProgress = origin.z - heli._position.z;
        w._collisionScene->Forget(&heli);
        heli._cellRef.Detach();
        return forwardProgress;
    };

    const double normal = advance(0);
    const double single = normal - advance(1);
    const double volley = normal - advance(3);
    std::printf("WEASEL_400MS ghargoil_approach=%.2f single_delay=%.2f volley_delay=%.2f\n",
                normal, single, volley);
    Check(single > 22.0 && single < normal, "one Weasel hit slows the approaching Ghargoil");
    Check(volley > normal + 10.0, "three Weasel hits drive the approaching Ghargoil back");
    w._collisionScene.reset();
}

void TestZeppelinWallNoTeleport()
{
    UnstuckWorld w;
    w.wallZ = -2200.0;
    w.wallHalfX = 220.0;
    auto wall = MakeWorldWall(w, 920, vec3d(2400.0, -250.0, -2160.0), 220.0, 250.0, 40.0);

    // Long airship hull like Zeppelin_normal.collision
    auto zeppHull = MakeBoxShape(30.0, 40.0, 85.0, 0.25);
    FlyerActor zepp;
    zepp.SetupZeppelin(w, zeppHull);

    double maxStep = 0.0;
    for (int frame = 0; frame < 500; ++frame)
    {
        w._frameTime = 20;
        w._timeStamp += 20;
        zepp._clock += 20;
        const vec3d prevPos = zepp._position;
        const mat3x3 prevRot = zepp._rotation;
        zepp.ResolveShapeMovement(prevPos, prevRot);
        update_msg u;
        u.gTime = w._timeStamp;
        u.frameTime = 20;
        zepp._target_vec = zepp._primTpos - zepp._position;
        zepp.AI_layer3(&u);
        zepp.ResolveShapeMovement(prevPos, prevRot, 20);
        const double step = (zepp._position - prevPos).length();
        maxStep = std::max(maxStep, step);
    }

    std::printf("ZEPPELIN_WALL maxStep=%.3f finalPos=(%.1f,%.1f,%.1f)\n",
                maxStep, zepp._position.x, zepp._position.y, zepp._position.z);
    Check(maxStep < 8.0, "long Zeppelin turning at building has zero sudden backward teleport");
    w._collisionScene.reset();
}

int main()
{
    System::IniConf::GameNewAI.Value = true;
    TestWallUnstuck(false);
    TestWallUnstuck(true);
    TestCornerUnstuck();
    TestClusterUnravel();
    TestSlopeAntiSpin();
    TestNoFalseTrigger();
    TestGroundHitNoVerticalHop();
    TestAirHitUsesFlightPhysics();
    TestWaspImpactResponse();
    TestWeaselDefensiveVolley();
    TestZeppelinWallNoTeleport();
    TestHostTiming();
    TestSupportProduction();
    std::printf("tank_unstuck_support_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
