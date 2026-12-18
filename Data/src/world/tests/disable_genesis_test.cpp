// Vehicle disable_genesis: parser, factory copy and the instant creation phase.
#include "game/yw.h"
#include "game/ypatank.h"
#include "game/ypaflyer.h"
#include "game/ypagun.h"
#include "game/ypabact_internal.h"
#include "nucleus/base.h"
#include "../parsers.h"
#include <cstdio>
#include <algorithm>
#include <cmath>
#undef main

namespace {
int checks = 0, failures = 0;
void Check(bool value, const char *label) {
    ++checks;
    if (!value) { ++failures; std::printf("FAIL %s\n", label); }
}
struct WorldProbe : NC_STACK_ypaworld {
    WorldProbe() {
        _mapSize = Common::Point(8, 8); _cells.Resize(_mapSize);
        _vhclProtos.resize(256); _weaponProtos.resize(256);
        _buildProtos.resize(256); _roboProtos.resize(1);
    }
    void ypaworld_func180(yw_arg180 *) override {}
    bool flatGround = false; // the probe world has no terrain mesh of its own
    bool fixedGround = false; // terrain plane at groundY, hit only inside the ray
    float groundY = 0.0f;
    void ypaworld_func136(ypaworld_arg136 *arg) override {
        if (fixedGround) {
            arg->isect = groundY >= arg->stPos.y && groundY <= arg->stPos.y + arg->vect.y;
            arg->isectPos = vec3d(arg->stPos.x, groundY, arg->stPos.z);
            return;
        }
        if (!flatGround) { NC_STACK_ypaworld::ypaworld_func136(arg); return; }
        arg->isect = 1;
        arg->isectPos = vec3d(arg->stPos.x, arg->stPos.y + 20.0f, arg->stPos.z);
    }
    size_t ypaworld_func145(NC_STACK_ypabact *) override { return 0; }
};
bool Parse(WorldProbe &w, Engine::StringList lines) {
    ScriptParser::HandlersList handlers{new World::Parsers::VhclProtoParser(&w)};
    return ScriptParser::ParseStringList(lines, handlers, 0);
}
}

int main() {
    WorldProbe w;

    // Parser: StrGetBool enables creation+death (1, yes, true, on, non-zero numbers);
    // at_death disables death only; 0/false/off/no and non-boolean text keep vanilla.
    Check(Parse(w, {"new_vehicle 3", "model = tank", "end"}) &&
          w._vhclProtos[3].disable_genesis == World::TVhclProto::DISABLE_GENESIS_NONE,
          "absent keeps vanilla");
    for (const char *value : {"1", "yes", "true", "on", "2", "-1"}) {
        Check(Parse(w, {"modify_vehicle 3", std::string("disable_genesis = ") + value, "end"}) &&
              w._vhclProtos[3].disable_genesis == World::TVhclProto::DISABLE_GENESIS_ALL,
              "true boolean disables all");
    }
    Check(Parse(w, {"modify_vehicle 3", "disable_genesis = at_death", "end"}) &&
          w._vhclProtos[3].disable_genesis == World::TVhclProto::DISABLE_GENESIS_AT_DEATH,
          "at_death disables death only");
    Check(Parse(w, {"modify_vehicle 3", "disable_genesis = At_Birth", "end"}) &&
          w._vhclProtos[3].disable_genesis == World::TVhclProto::DISABLE_GENESIS_AT_BIRTH,
          "at_birth disables creation only");
    Check(Parse(w, {"modify_vehicle 3", "disable_genesis = 0", "end"}) &&
          w._vhclProtos[3].disable_genesis == World::TVhclProto::DISABLE_GENESIS_NONE,
          "0 restores");
    Check(Parse(w, {"modify_vehicle 3", "disable_genesis = AT_DEATH", "end"}) &&
          w._vhclProtos[3].disable_genesis == World::TVhclProto::DISABLE_GENESIS_AT_DEATH,
          "AT_DEATH is case-insensitive");
    for (const char *value : {"no", "false", "off", "abc", "maybe", ""}) {
        Check(Parse(w, {"modify_vehicle 3", std::string("disable_genesis = ") + value, "end"}) &&
              w._vhclProtos[3].disable_genesis == World::TVhclProto::DISABLE_GENESIS_NONE,
              "false or invalid value keeps vanilla");
    }

    // air_dead parser: only explicit 1 enables.
    Check(!w._vhclProtos[3].air_dead, "air_dead absent keeps vanilla");
    Check(Parse(w, {"modify_vehicle 3", "air_dead = 1", "end"}) && w._vhclProtos[3].air_dead,
          "air_dead = 1 enables");
    Check(Parse(w, {"modify_vehicle 3", "air_dead = 0", "end"}) && !w._vhclProtos[3].air_dead,
          "air_dead = 0 restores");

    // Factory: the live unit gets the switch.
    Nucleus::ClassList.push_back(Nucleus::MakeClassDescr<NC_STACK_ypatank>());
    Nucleus::ClassList.push_back(Nucleus::MakeClassDescr<NC_STACK_ypaflyer>());
    NC_STACK_base visual;
    NC_STACK_base explosion;
    w._vhclModels.resize(256, &visual);
    for (uint8_t mode : {World::TVhclProto::DISABLE_GENESIS_NONE,
                         World::TVhclProto::DISABLE_GENESIS_ALL,
                         World::TVhclProto::DISABLE_GENESIS_AT_DEATH,
                         World::TVhclProto::DISABLE_GENESIS_AT_BIRTH}) {
        auto &proto = w._vhclProtos[2]; proto.model_id = BACT_TYPES_TANK; proto.weapon = -1;
        proto.scale_fx_pXX.fill(0);
        proto.disable_genesis = mode;
        proto.disable_collision = true;   // the probe world has no terrain to collide with
        ypaworld_arg146 request; request.vehicle_id = 2; request.pos = vec3d(2400, -100, -2400);
        auto *spawned = w.ypaworld_func146(&request);
        Check(spawned && spawned->_disable_genesis == mode, "factory copies disable_genesis");
        if (spawned) {
            const bool expectNoCreation = (mode == World::TVhclProto::DISABLE_GENESIS_ALL ||
                                           mode == World::TVhclProto::DISABLE_GENESIS_AT_BIRTH);
            const bool expectNoDeath = (mode == World::TVhclProto::DISABLE_GENESIS_ALL ||
                                        mode == World::TVhclProto::DISABLE_GENESIS_AT_DEATH);
            Check(spawned->DisableCreationGenesis() == expectNoCreation, "creation genesis helper");
            Check(spawned->DisableDeathGenesis() == expectNoDeath, "death genesis helper");

            // Creation: only mode 1 ends creation on the first update; at_death and 0 keep it running.
            spawned->_status = BACT_STATUS_CREATE;
            spawned->_scale_time = 5000;
            update_msg tick; tick.frameTime = 20; tick.gTime = 20;
            spawned->CreationTimeUpdate(&tick);
            Check((spawned->_status == BACT_STATUS_NORMAL) == expectNoCreation,
                  "creation ends at once only when creation genesis is disabled");

            // Death: mode 1 and at_death skip death plasma; mode 0 starts death plasma.
            spawned->_status = BACT_STATUS_DEAD;
            spawned->_status_flg |= (BACT_STFLAG_LAND | BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2);
            spawned->_owner = 1;
            spawned->_vp_genesis = &visual;
            spawned->_yls_time = 0;
            spawned->DeadTimeUpdate(&tick);
            const bool plasmaStarted = (spawned->_vp_extra[0].flags & EVPROTO_FLAG_ACTIVE) != 0;
            Check(plasmaStarted == !expectNoDeath,
                  "death plasma starts only when death genesis is enabled");
            if (plasmaStarted)
                spawned->Delete();
        }
    }

    // air_dead: flying unit enters DEATH2 in mid-air without CrashOrLand; ground tank ignores air_dead.
    for (int modelId : {BACT_TYPES_FLYER, BACT_TYPES_TANK}) {
        auto &proto = w._vhclProtos[4]; proto.model_id = modelId; proto.weapon = -1;
        proto.scale_fx_pXX.fill(0);
        proto.air_dead = true;
        proto.disable_genesis = World::TVhclProto::DISABLE_GENESIS_AT_DEATH;
        proto.disable_collision = true;
        ypaworld_arg146 request; request.vehicle_id = 4; request.pos = vec3d(2400, -500, -2400);
        auto *spawned = w.ypaworld_func146(&request);
        Check(spawned && spawned->_air_dead, "factory copies air_dead");
        if (spawned) {
            spawned->_status = BACT_STATUS_DEAD;
            spawned->_status_flg = BACT_STFLAG_DEATH1;
            spawned->_owner = 1;
            spawned->_vp_genesis = &visual;
            spawned->_yls_time = 3000;
            update_msg tick; tick.frameTime = 20; tick.gTime = 20;
            spawned->DeadTimeUpdate(&tick);
            const bool isFlyer = (modelId == BACT_TYPES_FLYER);
            Check(((spawned->_status_flg & BACT_STFLAG_DEATH2) != 0) == isFlyer,
                  "air_dead triggers DEATH2 in mid-air only for flying units");
            Check(!isFlyer || (spawned->_vp_extra[0].flags & EVPROTO_FLAG_ACTIVE) == 0,
                  "air_dead + disable_genesis = at_death skips mid-air death plasma");
            spawned->Delete();
        }
    }

    // A mounted gun grows with its carrier during Genesis and is drawn at the carrier's scale.
    {
        Nucleus::ClassList.push_back(Nucleus::MakeClassDescr<NC_STACK_ypagun>());
        auto &carrierProto = w._vhclProtos[5]; carrierProto.model_id = BACT_TYPES_FLYER; carrierProto.weapon = -1;
        carrierProto.scale_fx_pXX.fill(0); carrierProto.disable_collision = true;
        auto &gunProto = w._vhclProtos[6]; gunProto.model_id = BACT_TYPES_GUN; gunProto.weapon = -1;
        gunProto.scale_fx_pXX.fill(0); gunProto.disable_collision = true;
        ypaworld_arg146 request; request.vehicle_id = 5; request.pos = vec3d(2400, -500, -2400);
        auto *carrier = w.ypaworld_func146(&request);
        request.vehicle_id = 6;
        auto *gun = w.ypaworld_func146(&request);
        Check(carrier && gun, "carrier and mounted gun spawn");
        if (carrier && gun) {
            gun->_isUnitGunChild = true;
            gun->_parent = carrier;
            World::TRoboGun mount; mount.pos = vec3d(0, 17, 58); mount.gun_obj = gun;
            carrier->_unitGuns.push_back(mount);
            setState_msg create{}; create.newStatus = BACT_STATUS_CREATE;
            carrier->SetState(&create); gun->SetState(&create);
            carrier->_scale_time = gun->_scale_time = 4000;
            update_msg tick; tick.frameTime = 20; tick.gTime = 20;
            carrier->CreationTimeUpdate(&tick);
            carrier->UpdateUnitGuns(&tick);
            Check(carrier->_scale.x < 0.5 && gun->_scale.x == carrier->_scale.x,
                  "mounted gun takes the carrier's Genesis scale");
            Check((carrier->_status_flg & BACT_STFLAG_SCALE) && (gun->_status_flg & BACT_STFLAG_SCALE),
                  "mounted gun is drawn scaled during the carrier's Genesis");
            tick.frameTime = 5000;
            static_cast<NC_STACK_ypagun *>(gun)->AI_layer3(&tick);
            Check(gun->_status == BACT_STATUS_NORMAL && !(gun->_status_flg & BACT_STFLAG_SCALE),
                  "mounted gun is drawn full size once its Genesis ends");
            carrier->_unitGuns.clear();
        }
    }

    // A module destroyed on its carrier (flying, landed or ground) explodes on the
    // mount at once (airexplode + DEATH2) instead of dropping off it.
    for (int carrierModel : {BACT_TYPES_FLYER, BACT_TYPES_TANK}) {
        auto &carrierProto = w._vhclProtos[5]; carrierProto.model_id = carrierModel;
        ypaworld_arg146 request; request.vehicle_id = 5; request.pos = vec3d(2400, -500, -2400);
        auto *carrier = w.ypaworld_func146(&request);
        request.vehicle_id = 6;
        auto *gun = w.ypaworld_func146(&request);
        Check(carrier && gun, "carrier and module spawn for the death check");
        if (!carrier || !gun) continue;
        gun->_isUnitGunChild = true;
        gun->_parent = carrier;
        Check(ypabact_IsMountedUnitGun(gun), "module is mounted on any carrier");
        carrier->_status_flg |= BACT_STFLAG_LAND;
        Check(ypabact_IsMountedUnitGun(gun), "module of a landed carrier stays mounted");
        carrier->_status_flg &= ~BACT_STFLAG_LAND;
        gun->_isUnitGunChild = false;
        Check(!ypabact_IsMountedUnitGun(gun), "only Unit Guns/Modules follow the carrier");
        gun->_isUnitGunChild = true;
        gun->_status = BACT_STATUS_DEAD;
        gun->_status_flg = BACT_STFLAG_DEATH1;
        gun->_dead_time = gun->_clock;
        gun->_vp_genesis = nullptr;
        gun->_yls_time = 60000; // keep the gun alive: it is checked again below
        update_msg tick; tick.frameTime = 20; tick.gTime = 20;
        gun->DeadTimeUpdate(&tick);
        Check((gun->_status_flg & BACT_STFLAG_DEATH2) != 0, "destroyed module explodes on its mount at once");

        // A Host Station gun is mounted too; a building gun drops and explodes on impact.
        auto *turret = static_cast<NC_STACK_ypagun *>(gun);
        // Right above the terrain, only an unmounted gun may mark it (decal, crater).
        w.flatGround = true;
        gun->_isUnitGunChild = false;
        turret->setGUN_roboGun(false);
        Check(ypabact_HasGroundDecalSupport(gun), "building gun leaves decals and craters");
        turret->setGUN_roboGun(true);
        Check(!ypabact_HasGroundDecalSupport(gun), "mounted gun leaves no decal or crater");
        w.flatGround = false;
        // A wreck with overeof 0 lands with its centre slightly under the surface:
        // that is still ground contact. Airborne or under a roof is not.
        w.fixedGround = true;
        gun->_isUnitGunChild = false;
        turret->setGUN_roboGun(false);
        w.groundY = gun->_position.y - 3.0f;
        Check(ypabact_HasGroundDecalSupport(gun), "wreck sunk into the ground still marks it");
        w.groundY = gun->_position.y + 40.0f;
        Check(ypabact_HasGroundDecalSupport(gun), "wreck right above the ground marks it");
        w.groundY = gun->_position.y + 5000.0f;
        Check(!ypabact_HasGroundDecalSupport(gun), "airborne wreck leaves no decal");
        w.groundY = gun->_position.y - 200.0f;
        Check(!ypabact_HasGroundDecalSupport(gun), "wreck under a roof leaves no decal");
        w.fixedGround = false;
        for (bool hostStation : {true, false}) {
            turret->setGUN_roboGun(hostStation);
            gun->_status_flg = BACT_STFLAG_DEATH1;
            gun->_dead_time = gun->_clock;
            gun->DeadTimeUpdate(&tick);
            Check(((gun->_status_flg & BACT_STFLAG_DEATH2) != 0) == hostStation,
                  "Host Station gun explodes at once, building gun falls first");
        }
        // A building gun shows vp_dead both when it is destroyed and when the
        // building under it collapses.
        turret->setGUN_roboGun(false);
        gun->_vp_normal = &visual;
        gun->_vp_dead = &explosion;
        auto shown = [gun]() { return gun->_current_vp ? gun->_current_vp->Bas : nullptr; };
        auto revive = [gun, &visual]() {
            gun->_status = BACT_STATUS_NORMAL;
            gun->_status_flg = 0;
            gun->_vp_active = 1;
            gun->SetVP(&visual);
        };
        setState_msg killed;
        killed.newStatus = BACT_STATUS_DEAD; killed.setFlags = 0; killed.unsetFlags = 0;
        revive();
        gun->SetState(&killed);
        Check(shown() == &explosion, "destroyed building gun shows vp_dead");
        revive();
        turret->DieFromLostSupport();
        Check(shown() == &explosion, "collapsed building gun shows vp_dead while falling");
        gun->_parent = nullptr;
    }
    w._vhclProtos[5].model_id = BACT_TYPES_FLYER;

    // Instant carrier spawn (F11 cheat, disable_genesis, spawn_instant) keeps mounted unit_gun in NORMAL too.
    {
        auto &carrierProto = w._vhclProtos[5];
        World::TRoboGun mount; mount.robo_gun_type = 6; mount.pos = vec3d(0, 17, 58);
        carrierProto.unit_guns.push_back(mount);
        ypaworld_arg146 request; request.vehicle_id = 5; request.pos = vec3d(2400, -500, -2400);
        auto *instantCarrier = w.ypaworld_func146(&request);
        Check(instantCarrier != nullptr, "instant carrier spawns with unit_gun");
        if (instantCarrier) {
            setState_msg create{}; create.newStatus = BACT_STATUS_CREATE;
            instantCarrier->SetState(&create);
            instantCarrier->_scale_time = 0;
            update_msg tick; tick.frameTime = 20; tick.gTime = 20;
            instantCarrier->CreationTimeUpdate(&tick);
            instantCarrier->UpdateUnitGuns(&tick);
            NC_STACK_ypabact *mounted = instantCarrier->_unitGuns.empty() ? nullptr : instantCarrier->_unitGuns[0].gun_obj;
            Check(instantCarrier->_status == BACT_STATUS_NORMAL && mounted && mounted->_status == BACT_STATUS_NORMAL,
                  "mounted gun skips Genesis when its carrier spawns instantaneously");
            instantCarrier->CleanupUnitGuns(true);
        }
        carrierProto.unit_guns.clear();
    }

    // Genesis grows from nothing: about 0 on the first frame, always rising, ending on the vanilla peak.
    for (int length : {1000, 8000, 30000}) {
        ypaworld_arg146 request; request.vehicle_id = 5; request.pos = vec3d(2400, -500, -2400);
        auto *unit = w.ypaworld_func146(&request);
        Check(unit != nullptr, "Genesis unit spawns");
        if (!unit) continue;
        setState_msg create{}; create.newStatus = BACT_STATUS_CREATE;
        unit->SetState(&create);
        unit->_scale_time = length;
        update_msg tick; tick.frameTime = 20; tick.gTime = 20;
        unit->CreationTimeUpdate(&tick);
        Check(unit->_scale.x >= NC_STACK_ypabact::GenesisMinScale && unit->_scale.x < 0.13,
              "Genesis starts at 10% size");
        double last = unit->_scale.x, maxTurn = 0;
        bool rising = true;
        while (unit->_status == BACT_STATUS_CREATE) {
            const vec3d axis = unit->_rotation.AxisZ();
            unit->CreationTimeUpdate(&tick);
            maxTurn = std::max(maxTurn, std::acos(std::min(1.0, std::max(-1.0, (double)axis.dot(unit->_rotation.AxisZ())))));
            if (unit->_status != BACT_STATUS_CREATE) break;
            rising = rising && unit->_scale.x >= last - 1e-9;
            last = unit->_scale.x;
        }
        Check(rising, "Genesis scale only grows");
        Check(last > 1.0 && last <= NC_STACK_ypabact::GenesisScaleBase + 1.0 + 1e-9,
              "Genesis still ends on the vanilla 1.1 peak");
        Check(maxTurn <= 2.5 / NC_STACK_ypabact::GenesisSpinMinScale * 0.02 + 1e-6,
              "Genesis spin stays bounded while the unit is tiny");
        Check(unit->_genesis_total_time == 0, "Genesis length is cleared when creation ends");
    }
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
