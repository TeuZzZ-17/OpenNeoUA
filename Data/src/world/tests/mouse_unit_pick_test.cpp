// Native regression for the real 3D mouse picker, without starting the game.
#include "game/yw.h"
#include "game/yw_game_ui_internal.h"
#include "game/ypatank.h"
#include "world/collision_shape.h"
#include <cmath>
#include <cstdio>
#include <limits>
#undef main

namespace {
int checks = 0, failures = 0;
void Check(bool ok, const char *name)
{
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL %s\n", name); }
}
struct Actor : NC_STACK_ypatank
{
    bool viewing = false;
    bool inputting = false;

    void setBACT_viewer(bool enabled) override { viewing = enabled; }
    void setBACT_inputting(bool enabled) override { inputting = enabled; }

    void Bind(NC_STACK_ypaworld &world, const vec3d &position, float radius)
    {
        _world = &world;
        _position = _old_pos = position;
        _rotation = mat3x3::Ident();
        _bact_type = BACT_TYPES_TANK;
        _status = BACT_STATUS_NORMAL;
        _vp_active = 0;
        _oflags = 0;
        _isUnitGunChild = false;
        _parent = nullptr;
        _isDummy = false;
        _disableCollision = false;
        _radius = radius;
        _cellRef = world._cells(World::PositionToSectorID(position)).unitsList.push_back(this);
    }
};
struct ClickWorld : NC_STACK_ypaworld
{
    void ypaworld_func159(yw_arg159 *) override {}
};
std::shared_ptr<Collision::Shape> OffsetBox(double offset)
{
    auto shape = std::make_shared<Collision::Shape>();
    Collision::Part p;
    for (auto v : {vec3d(-30,-20,-50), vec3d(30,-20,-50), vec3d(30,20,-50), vec3d(-30,20,-50),
                   vec3d(-30,-20,50), vec3d(30,-20,50), vec3d(30,20,50), vec3d(-30,20,50)})
        p.vertices.push_back(v + vec3d(offset,0,0));
    p.faces = {{{0,2,1}},{{0,3,2}},{{4,5,6}},{{4,6,7}},{{0,4,7}},{{0,7,3}},
               {{1,2,6}},{{1,6,5}},{{0,1,5}},{{0,5,4}},{{3,7,6}},{{3,6,2}}};
    shape->parts.push_back(p);
    std::string error;
    Check(Collision::Build(*shape, &error), "build real offset hull");
    return shape;
}
}

int main()
{
    ClickWorld world;
    world._mapSize = Common::Point(8,8);
    world._cells.Resize(world._mapSize);
    world._collisionScene.reset(new Collision::Scene(world));
    Actor actor, other;
    actor.Bind(world, {1190,0,-2000}, 25);
    auto Pick = [&](double x, double z, double length = 4000, NC_STACK_ypabact *viewer = nullptr) {
        yw_arg150 a{};
        a.unit = viewer;
        a.pos = vec3d(x,0,z);
        a.field_18 = vec3d(0,0,-length);
        world.ypaworld_func150(&a);
        return a;
    };
    auto hit = Pick(1205,-500);
    Check(hit.field_24 == &actor && std::abs(hit.field_28 - 1480) < .02, "legacy sphere edge and exact entry in adjacent sector");
    Check(Pick(1220,-500).field_24 == nullptr, "legacy sphere miss");
    Check(Pick(1190,-500,1400).field_24 == nullptr, "finite ray range");
    Check(Pick(1215,-500).field_24 == &actor, "tangent ray");
    Check(Pick(1190,-500,1475).field_24 == &actor, "hit exactly at ray endpoint");
    Check(Pick(1190,-500,0).field_24 == nullptr, "zero ray");
    Check(Pick(1190,-500,std::numeric_limits<double>::quiet_NaN()).field_24 == nullptr, "nonfinite ray");
    Check(Pick(1190,-2000).field_28 == 0 && Pick(1190,-2000).field_24 == &actor, "origin inside sphere");
    Check(Pick(1190,-500,4000,&actor).field_24 == nullptr, "viewer excluded");

    yw_arg150 vertical{};
    vertical.pos = vec3d(1190,-100,-2000);
    vertical.field_18 = vec3d(0,200,0);
    world.ypaworld_func150(&vertical);
    Check(vertical.field_24 == &actor && std::abs(vertical.field_28 - 75) < .02, "vertical ray");
    actor._collisionShapeNormal = OffsetBox(150);
    actor._collisionShapeWait = OffsetBox(-150);
    actor.SyncActiveCollisionShape();
    hit = Pick(1340,-500);
    Check(hit.field_24 == &actor && std::abs(hit.field_28 - 1450) < .2, "real hull outside legacy radius and in adjacent sector");
    Check(Pick(1190,-500).field_24 == nullptr, "hull miss inside bounding sphere (no false selection)");
    actor._rotation = mat3x3::RotateY(3.141592653589793);
    Check(Pick(1040,-500).field_24 == &actor && Pick(1340,-500).field_24 == nullptr, "rotated hull");
    actor._rotation = mat3x3::Ident();
    actor._vp_active = 6;
    actor.SyncActiveCollisionShape();
    Check(Pick(1040,-500).field_24 == &actor && Pick(1340,-500).field_24 == nullptr, "current hull variant controls picking");
    actor._vp_active = 0;
    actor._collisionShape.reset();
    actor._collisionShapeNormal.reset();
    actor._collisionShapeWait.reset();

    World::rbcolls compound;
    World::TRoboColl sphere{};
    sphere.coll_pos = vec3d(150,0,0);
    sphere.robo_coll_radius = 30;
    compound.roboColls.push_back(sphere);
    actor.ApplyCompoundCollision(compound);
    Check(Pick(1340,-500).field_24 == &actor && Pick(1190,-500).field_24 == nullptr, "compound offset without implicit legacy sphere");
    actor._disableCollision = true;
    Check(Pick(1190,-500).field_24 == &actor, "collision-disabled unit remains selectable");
    actor._disableCollision = false;
    actor.ApplyCompoundCollision(World::rbcolls());

    other.Bind(world, {1205,0,-1980}, 25);
    // The farther centre can have a nearer surface. Both cross a cell boundary.
    other._radius = 10;
    actor._radius = 80;
    Check(Pick(1205,-500).field_24 == &actor, "nearest entry wins across sectors");
    actor._status = BACT_STATUS_CREATE;
    Check(Pick(1205,-500).field_24 == &other, "creating unit cannot steal click");
    other._bact_type = BACT_TYPES_MISSLE;
    Check(Pick(1205,-500).field_24 == nullptr, "projectile cannot steal click");
    other._bact_type = BACT_TYPES_TANK;
    other._status = BACT_STATUS_BEAM;
    Check(Pick(1205,-500).field_24 == nullptr, "beaming unit cannot steal click");

    Actor viewer;
    world._viewerBact = &viewer;
    actor._status = other._status = BACT_STATUS_NORMAL;
    actor._radius = 10;
    other._radius = 25;
    other._bact_type = BACT_TYPES_GUN;
    other._isUnitGunChild = true;
    other._parent = &actor;
    other._unitGunNoSwitch = true;
    Check(Pick(1205,-500).field_24 == &actor, "hidden no-switch mount anchors hover on the carrier");
    World::TRoboGun mount{};
    mount.gun_obj = &other;
    mount.showUi = 1;
    actor._unitGuns.push_back(mount);
    world._bactOnMouse = Pick(1205,-500).field_24;
    Check(world._bactOnMouse == &other, "exposed no-switch mount remains a distinct mouse target");
    world.ypaworld_func64__sub21__sub5(World::DOACTION_5);
    Check(actor.viewing && actor.inputting && !other.viewing && !other.inputting,
          "entering a no-switch gun transfers control to its carrier");
    Check(world._bactOnMouse == &other, "entering the carrier preserves the hovered gun");

    other._unitGunNoSwitch = false;
    world.ypaworld_func64__sub21__sub5(World::DOACTION_5);
    Check(other.viewing && other.inputting, "a regular mounted gun remains directly enterable");

    Check((yw_GetWorldUnitMarkerPosition(actor) - actor._position).length() < 1e-6,
          "unit without a hull uses its legacy marker origin");
    actor._collisionShape = OffsetBox(0);
    Check((yw_GetWorldUnitMarkerPosition(actor) - actor._position).length() < 1e-6,
          "a centered hull preserves the legacy marker origin");
    for (vec3d &vertex : actor._collisionShape->parts.front().vertices)
        vertex.y -= 20.000001;
    Check(Collision::Build(*actor._collisionShape), "build a hull touching the origin within export precision");
    Check((yw_GetWorldUnitMarkerPosition(actor) - actor._position).length() < 1e-6,
          "roundoff at the hull boundary preserves the legacy marker origin");
    for (vec3d &vertex : actor._collisionShape->parts.front().vertices)
        vertex.y -= 9.999999;
    Check(Collision::Build(*actor._collisionShape), "build a hull displaced above the origin like Static");
    const vec3d abovePivot(0, -30, 0);
    for (const mat3x3 &rotation : {mat3x3::Ident(), mat3x3::RotateX(0.65)})
    {
        actor._rotation = rotation;
        const vec3d expected = actor.GetBodyPosition() + rotation.Transpose().Transform(abovePivot);
        Check((yw_GetWorldUnitMarkerPosition(actor) - expected).length() < 1e-6,
              "marker follows the displaced hull through changes in vehicle orientation");
    }
    actor._rotation = mat3x3::Ident();
    world._screenSize = Common::Point(1280, 720);
    world._viewerPosition = actor._position - vec3d(0, 0, 350);
    for (const mat3x3 &view : {mat3x3::Ident(), mat3x3::RotateY(0.35) * mat3x3::RotateX(0.2)})
    {
        world._viewerRotation = view;
        Common::Point marker, hullCenter, origin;
        const vec3d center = actor.GetBodyPosition() + abovePivot;
        Check(yw_ProjectWorldSelectionPoint(&world, yw_GetWorldUnitMarkerPosition(actor), &marker) &&
              yw_ProjectWorldSelectionPoint(&world, center, &hullCenter) &&
              yw_ProjectWorldSelectionPoint(&world, actor._position, &origin) &&
              marker.x == hullCenter.x && marker.y == hullCenter.y &&
              marker.y != origin.y,
              "rotating the camera projects the world marker onto the hull instead of the origin");
    }

    other._cellRef.Detach();
    actor._cellRef.Detach();
    std::printf("mouse_unit_pick: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
