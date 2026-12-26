// Verify that unit twist and flux move the physical body, not just the drawing,
// independently of movement and control, and hold their pose while the unit waits.
#include "../collision_shape.h"
#include "../parsers.h"
#include "../saveparsers.h"
#include "system/fsmgr.h"
#include "game/yw.h"
#include "game/yparobo.h"
#include "game/ypagun.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <SDL3/SDL.h>
#undef main

int yw_write_bact(NC_STACK_ypabact *bct, FSMgr::FileHandle *fil);
void ypabact_CopyCarcassTransform(NC_STACK_ypabact *dst, NC_STACK_ypabact *src);

namespace {
struct TestWorld : NC_STACK_ypaworld {
    cellArea cell;

    TestWorld() {
        _vhclProtos.resize(3);
        _roboProtos.resize(1);
    }

    size_t GetSectorInfo(yw_130arg *arg) override {
        arg->pcell = &cell;
        arg->CellId = Common::Point();
        return 1;
    }

    void ypaworld_func159(yw_arg159 *) override {}
};

struct TestUnit : NC_STACK_ypabact {
    explicit TestUnit(TestWorld &world) {
        _world = &world;
        _bact_type = BACT_TYPES_FLYER;
        _position = _old_pos = vec3d(5000, -100, -5000);
        _wrldSize = vec2d(100000, -100000);
        _rotation = mat3x3::Ident();
        _energy = _energy_max = 1000;
        _status = BACT_STATUS_NORMAL;
        _radius = 10;
    }

    bool moveThisFrame = false;
    void AI_layer1(update_msg *) override {
        if ( moveThisFrame )
            _position.x += 10;
    }
};

struct TestGun : NC_STACK_ypagun {
    explicit TestGun(TestWorld &world) {
        _world = &world;
        _bact_type = BACT_TYPES_GUN;
        _position = _old_pos = vec3d(5000, -100, -5000);
        _wrldSize = vec2d(100000, -100000);
        _rotation = mat3x3::Ident();
        _energy = _energy_max = 1000;
        _status = BACT_STATUS_NORMAL;
        _gunBasis = vec3d(0, 0, 1);
    }
};

struct BodyCapture : NC_STACK_base {
    vec3d renderedPosition;
    mat3x3 renderedRotation;
    size_t Render(baseRender_msg *, Instance *, bool) override {
        renderedPosition = TForm().Pos;
        renderedRotation = TForm().SclRot;
        return 1;
    }
};

struct TestRobo : NC_STACK_yparobo {
    explicit TestRobo(TestWorld &world) {
        _world = &world;
        _mass = 100.0f;
        _maxrot = 2.0f;
        _rotation = mat3x3::Ident();
    }

    void Move(move_msg *) override {}
    using NC_STACK_yparobo::wallow;
};

Collision::Part Box(const vec3d &c, double half) {
    Collision::Part p;
    for (auto v : {vec3d(-half,-half,-half), vec3d(half,-half,-half), vec3d(half,half,-half),
                   vec3d(-half,half,-half), vec3d(-half,-half,half), vec3d(half,-half,half),
                   vec3d(half,half,half), vec3d(-half,half,half)})
        p.vertices.push_back(c + v);
    p.faces = {{{0,2,1}}, {{0,3,2}}, {{4,5,6}}, {{4,6,7}}, {{0,1,5}}, {{0,5,4}},
               {{3,7,6}}, {{3,6,2}}, {{0,4,7}}, {{0,7,3}}, {{1,2,6}}, {{1,6,5}}};
    return p;
}

bool Near(const vec3d &a, const vec3d &b, double tolerance = 1e-3) {
    return (a - b).length() < tolerance;
}

struct SavedUnitParser : ScriptParser::DataHandler, World::Parsers::SaveBact {
    explicit SavedUnitParser(NC_STACK_ypabact &actor) : actor(actor) {}
    int Handle(ScriptParser::Parser &parser, const std::string &key,
               const std::string &value) override {
        if ( !StriCmp(key, "end") ) return ScriptParser::RESULT_SCOPE_END;
        return SaveBactParser(parser, &actor, key, value)
            ? ScriptParser::RESULT_OK : ScriptParser::RESULT_UNKNOWN;
    }
    bool IsScope(ScriptParser::Parser &, const std::string &word, const std::string &) override {
        return !StriCmp(word, "begin_probe");
    }
    NC_STACK_ypabact &actor;
};

// The body motion lines a save of this unit would contain, wrapped for the parser.
Engine::StringList SavedBodyLines(NC_STACK_ypabact &unit) {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "openneoua_unit_idle_motion.txt";
    {
        FSMgr::FileHandle file(path.string(), "w");
        yw_write_bact(&unit, &file);
    }
    Engine::StringList lines{"begin_probe"};
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);)
        if ( line.find("unit_body_") != std::string::npos )
            lines.push_back(line);
    lines.push_back("end");
    in.close();
    std::filesystem::remove(path);
    return lines;
}
}

int main()
{
    SDL_setenv_unsafe("ALSOFT_DRIVERS", "null", 1);
    SFXEngine::SFXe.init();
    TestWorld world;
    TestUnit unit(world);
    TestGun gun(world);
    BodyCapture body;
    unit._vp_wait = unit._vp_normal = &body;
    unit.SetVP(&body);

    int failures = 0;
    const auto check = [&](bool ok, const char *description) {
        if ( !ok ) {
            std::printf("FAIL %s\n", description);
            ++failures;
        }
    };
    const auto parse = [&](Engine::StringList lines) {
        ScriptParser::HandlersList handlers{new World::Parsers::VhclProtoParser(&world)};
        return ScriptParser::ParseStringList(lines, handlers, 0);
    };
    check(parse({"new_vehicle 1", "model = tank", "end"}), "prototype parses");
    auto &proto = world._vhclProtos[1];
    check(proto.unit_twist_strength == 0.0f && proto.unit_flux_strength == 0.0f,
          "both parameters default off");
    check(Near(proto.visual_spin, vec3d(0, 0, 0)), "vehicle visual spin defaults off");
    check(parse({"modify_vehicle 1", "orientation_xyz = 12|-20|30", "spin_xyz = 0|2|10", "end"}) &&
          Near(proto.visual_rotation, vec3d(12, -20, 30)) && Near(proto.visual_spin, vec3d(0, 2, 10)),
          "vehicle parses fixed orientation and continuous spin independently");
    check(parse({"modify_vehicle 1", "unit_does_twist", "unit_does_flux", "end"}) &&
          proto.unit_twist_strength == 0.3f && proto.unit_flux_strength == 1.0f,
          "bare flags enable the expected strengths");

    // One sphere and one mounted gun ahead of the unit: both must orbit with the body.
    const vec3d sphereLocal(0, 0, 100);
    World::rbcolls colls;
    World::TRoboColl sphere;
    sphere.robo_coll_radius = 5;
    sphere.coll_pos = sphereLocal;
    colls.roboColls.push_back(sphere);
    unit.ApplyCompoundCollision(colls);

    const vec3d mountLocal(0, -64, 97);
    World::TRoboGun mount;
    mount.pos = mountLocal;
    mount.gun_obj = &gun;
    unit._unitGuns.push_back(mount);
    unit._unitGunsSpawned = true;
    unit._unitGunsHaveParentRotation = true;
    unit._unitGunsParentRotation = mat3x3::Ident();
    gun._isUnitGunChild = true;
    gun._parent = &unit;

    unit._unitTwistStrength = proto.unit_twist_strength;
    unit._unitFluxStrength = proto.unit_flux_strength;
    unit._base_maxrot = unit._maxrot = 2.0f;
    unit._unitFluxPhase = 2900; // one 100 ms tick reaches the top of the bob
    update_msg tick{};
    tick.frameTime = 100;
    baseRender_msg render{};
    std::vector<NC_STACK_ypabact::TCollisionSphereWorld> spheres;

    const auto sphereAt = [&](const vec3d &expected) {
        unit.GetCollisionSpheres(spheres, unit._position, unit._rotation, false);
        return spheres.size() == 1 && Near(spheres[0].center, expected);
    };

    unit.Update(&tick);
    unit.Render(&render);
    const mat3x3 turned = mat3x3::RotateY(-0.06); // local -> world after 100 ms
    const vec3d raised = unit._position + vec3d(0, -25, 0);
    check(unit._rotation.AxisZ() == mat3x3::Ident().AxisZ(),
          "twist never changes the heading used by commands");
    check(Near(body.renderedRotation.AxisZ(), turned.AxisZ(), 1e-5) &&
          Near(body.renderedPosition, unit._tForm.Pos) && Near(unit._tForm.Pos, raised),
          "the drawn body spins and bobs");
    check(Near(unit.GetBodyPosition(), raised), "flux raises the physical body");
    check(sphereAt(raised + turned.Transform(sphereLocal)),
          "collision spheres turn and bob with the body");
    check(Near(gun._position, raised + turned.Transform(mountLocal)),
          "mounted guns sit on the turned mount point");
    check(Near(gun._gunBasis, turned.Transform(vec3d(0, 0, 1)), 1e-5) &&
          Near(gun._rotation.AxisZ(), turned.Transform(vec3d(0, 0, 1)), 1e-5), // world -> local
          "mounted gun bases and arcs turn with the body");

    unit._cockpit_camera_offset = vec3d(0, -85, 20);
    check(Near(unit.GetCockpitCameraPosition(), raised + vec3d(0, -85, 20)),
          "the cockpit camera bobs but does not spin");

    unit._collisionShape = std::make_shared<Collision::Shape>();
    unit._collisionShape->parts = {Box(sphereLocal, 5)};
    std::string error;
    check(Collision::Build(*unit._collisionShape, &error), "test collision shape builds");
    {
        Collision::Scene scene(world);
        Collision::Contact contact;
        const vec3d hit = raised + turned.Transform(sphereLocal);
        check(scene.Trace(&unit, hit + vec3d(0, -100, 0), hit + vec3d(0, 100, 0), 0, &contact),
              "shots hit the collision shape where the body is");
        scene.Forget(&unit);
    }
    unit._collisionShape.reset();

    unit._oflags |= BACT_OFLAG_USERINPT;
    unit.moveThisFrame = true;
    unit._status_flg |= BACT_STFLAG_FIRE;
    const double startX = unit._position.x;
    unit.Update(&tick);
    check(unit._position.x > startX && unit._rotation.AxisZ() == mat3x3::Ident().AxisZ() &&
          Near(unit.GetBodyRotation().Transpose().AxisZ(), mat3x3::RotateY(-0.12).AxisZ(), 1e-5),
          "movement, control and fire do not interrupt the twist");
    unit._oflags &= ~BACT_OFLAG_USERINPT;
    unit._status_flg &= ~BACT_STFLAG_FIRE;
    unit.moveThisFrame = false;
    unit._base_maxrot = unit._maxrot = 0.0f;
    unit.Update(&tick);
    check(std::abs(unit._unitBodyTwist - 0.12) < 1e-5, "zero maxrot stops the twist");

    unit._base_maxrot = unit._maxrot = 2.0f;
    const auto heading = [&]() { return unit.GetBodyRotation().AxisZ(); };
    const auto lift = [&]() { return unit.GetBodyPosition().y - unit._position.y; };
    // Collisions and mounted guns must agree with whatever pose the body shows.
    const auto partsFollow = [&]() {
        const mat3x3 toWorld = unit.GetBodyRotation().Transpose();
        return sphereAt(unit.GetBodyPosition() + toWorld.Transform(sphereLocal)) &&
               Near(gun._position, unit.GetBodyPosition() + toWorld.Transform(mountLocal));
    };
    const auto moves = [&]() {
        const vec3d before = heading();
        const double y = lift();
        unit.Update(&tick);
        return !Near(heading(), before, 1e-5) && std::abs(lift() - y) > 1e-3;
    };
    // Five seconds without moving, still in the turned and raised pose it reached.
    const auto holds = [&]() {
        const vec3d before = heading();
        const double y = lift();
        for (int i = 0; i < 50; ++i)
            unit.Update(&tick);
        return Near(heading(), before, 1e-5) && std::abs(lift() - y) < 1e-5 &&
               !Near(before, unit._rotation.AxisZ(), 1e-5) && y < -1e-3;
    };
    // One ordinary step from the held pose: no jump.
    const auto resumes = [&]() {
        const vec3d before = heading();
        const double y = lift();
        unit.Update(&tick);
        const double step = std::abs(lift() - y);
        return Near(heading(), mat3x3::RotateY(-0.06).Transform(before), 1e-5) &&
               step > 1e-3 && step < 1.5 && partsFollow();
    };

    unit._status = BACT_STATUS_IDLE; // stopping, not yet on the ground
    check(moves(), "a unit coming down keeps spinning and bobbing until it touches down");

    unit._status_flg |= BACT_STFLAG_LAND;
    check(holds() && partsFollow(), "a unit waiting on the ground freezes in the pose it reached");
    unit._status = BACT_STATUS_NORMAL;
    unit._status_flg &= ~BACT_STFLAG_LAND;
    check(resumes(), "leaving wait resumes from the held pose");

    unit._vp_active = 6; // a landed player unit keeps NORMAL status with the wait model
    check(holds() && partsFollow(), "the wait model also freezes the pose");
    unit._vp_active = 1;
    check(resumes(), "leaving the wait model resumes from the held pose");

    // Turning is a command, spinning is only the body: neither pushes or brakes the other.
    const auto sameBody = [&](const mat3x3 &a, const mat3x3 &b) {
        return Near(a.AxisX(), b.AxisX(), 1e-5) && Near(a.AxisY(), b.AxisY(), 1e-5) &&
               Near(a.AxisZ(), b.AxisZ(), 1e-5);
    };
    const mat3x3 held = unit.GetBodyRotation();
    for (double turn : {0.5, -0.5}) {
        unit._rotation = mat3x3::RotateY(turn);
        unit.Render(&render);
        check(sameBody(unit.GetBodyRotation(), held) &&
              Near(body.renderedRotation.AxisZ(), held.Transpose().AxisZ(), 1e-5) &&
              sphereAt(unit.GetBodyPosition() + held.Transpose().Transform(sphereLocal)),
              "turning alone does not turn the spinning body");
    }
    for (double turn : {0.7, -0.7, 1.4, -1.4}) {
        const vec3d before = heading(); // taken before the command turns
        unit._rotation = mat3x3::RotateY(turn);
        unit.Update(&tick);
        check(Near(heading(), mat3x3::RotateY(-0.06).Transform(before), 1e-5) && partsFollow() &&
              Near(unit._rotation.AxisZ(), mat3x3::RotateY(turn).AxisZ(), 1e-5),
              "turning neither boosts nor brakes the spin, and the spin leaves commands alone");
    }
    const mat3x3 tilted = mat3x3::RotateX(0.3) * mat3x3::RotateZ(0.2) * mat3x3::RotateY(1.0);
    unit._rotation = tilted;
    const mat3x3 leaning = unit.GetBodyRotation();
    check(Near(leaning.AxisY(), tilted.AxisY(), 1e-5), "the spinning body keeps the unit's tilt");
    unit._rotation = mat3x3::RotateY(0.9) * tilted;
    check(sameBody(unit.GetBodyRotation(), leaning), "turning on a slope does not turn the body");
    unit._rotation = mat3x3::Ident();
    unit.Update(&tick);

    unit._status = BACT_STATUS_DEAD; // guns leave the map on death: only the body matters
    check(holds(), "a destroyed unit does not snap back to its command heading");
    const mat3x3 wreck = unit.GetBodyRotation();
    unit._rotation = mat3x3::RotateY(0.4); // vanilla death tumbling
    check(sameBody(unit.GetBodyRotation(), mat3x3::RotateY(0.4) * wreck),
          "a wreck still tumbles with its vanilla rotation");
    unit._rotation = mat3x3::Ident();
    unit._status = BACT_STATUS_NORMAL;

    const auto load = [&](NC_STACK_ypabact &target, const Engine::StringList &lines) {
        ScriptParser::HandlersList handlers{new SavedUnitParser(target)};
        return ScriptParser::ParseStringList(lines, handlers, 0);
    };
    {
        unit._unitFluxPhase = 2500;
        const Engine::StringList saved = SavedBodyLines(unit);
        TestUnit loaded(world);
        loaded._unitTwistStrength = unit._unitTwistStrength;
        loaded._unitFluxStrength = unit._unitFluxStrength;
        loaded._position = unit._position; // restored by the pos
        loaded._rotation = unit._rotation; // and matrix lines

        check(saved.size() == 4 && load(loaded, saved) &&
              sameBody(loaded.GetBodyRotation(), unit.GetBodyRotation()) &&
              Near(loaded.GetBodyPosition(), unit.GetBodyPosition()),
              "a saved game keeps the turned and raised pose");
        TestUnit plain(world);
        check(load(plain, saved) && sameBody(plain.GetBodyRotation(), mat3x3::Ident()) &&
              Near(plain.GetBodyPosition(), plain._position),
              "a saved pose is dropped when the unit no longer twists or bobs");
        check(SavedBodyLines(plain).size() == 2, "units without the switches add nothing to the save");

        TestUnit fragment(world);
        ypabact_CopyCarcassTransform(&fragment, &unit);
        check(Near(fragment.GetBodyPosition(), unit.GetBodyPosition()) &&
              sameBody(fragment.GetBodyRotation(), unit.GetBodyRotation()) &&
              Near(fragment._tForm.SclRot.AxisZ(), unit.GetBodyRotation().Transpose().AxisZ(), 1e-5),
              "a carcass fragment follows the wreck as it is drawn");
    }

    check(parse({"modify_vehicle 1", "unit_does_twist = 10", "unit_does_flux = 0.5", "end"}) &&
          proto.unit_twist_strength == 1.0f && proto.unit_flux_strength == 0.05f,
          "numeric unit intensities accept 10 and fractions");
    unit._unitTwistStrength = proto.unit_twist_strength;
    unit._unitFluxStrength = proto.unit_flux_strength;
    unit._unitTwistMode = NC_STACK_ypabact::BodyTwist::OFF;
    unit._unitBodyTwist = 0.0;
    unit._unitFluxPhase = 2900;
    unit.Update(&tick);
    check(Near(unit.GetBodyRotation().Transpose().AxisZ(), mat3x3::RotateY(-0.2).AxisZ(), 1e-5) &&
          std::abs(unit.GetBodyPosition().y - unit._position.y + 1.25) < 1e-5,
          "numeric values scale both unit motions");
    check(parse({"modify_vehicle 1", "unit_does_twist = 0", "unit_does_flux = invalid", "end"}) &&
          proto.unit_twist_strength == 0.0f && proto.unit_flux_strength == 0.0f,
          "zero and invalid values disable the switches");
    unit._unitGuns.clear();

    TestRobo robo(world);
    robo._roboYPos = -100.0f;
    tick.gTime = 1500;
    robo.wallow(&tick);
    check(std::abs(robo._position.y + 75.0) < 1e-5, "absent Robo flux keeps the classic player bob");

    check(parse({"new_vehicle 2", "model = robo", "robo_does_twist", "robo_does_flux", "end"}),
          "Robo bare flags parse");
    auto &roboParams = world._vhclProtos[2].initParams;
    robo.SetParameters(roboParams);
    check(robo._roboTwistStrength == 0.3f && robo._roboFluxStrength == 1.0f,
          "Robo flags keep legacy intensity");
    check(parse({"modify_vehicle 2", "robo_does_twist = 1", "robo_does_flux = 0.5", "end"}),
          "numeric Robo intensities parse");
    robo.SetParameters(roboParams);
    robo.AI_doMove(&tick);
    check((robo._rotation.AxisZ() - mat3x3::RotateY(0.02).AxisZ()).length() < 1e-5 &&
          std::abs(robo._roboFlotage - 100 * 0.991 * 9.80665) < 1e-3,
          "numeric values scale Robo AI turn and vertical acceleration");
    robo.wallow(&tick);
    check(std::abs(robo._position.y + 98.75) < 1e-5, "Robo bob scales to five percent");
    check(parse({"modify_vehicle 2", "robo_does_twist = 11", "robo_does_flux = 0", "end"}),
          "disabled Robo values parse");
    robo.SetParameters(roboParams);
    robo.wallow(&tick);
    check(robo._roboTwistStrength == 0.0f && robo._position.y == -100.0f,
          "zero and out-of-range values disable the Robo motions");
    std::printf("Unit idle motion: %d failures\n", failures);
    return failures != 0;
}
