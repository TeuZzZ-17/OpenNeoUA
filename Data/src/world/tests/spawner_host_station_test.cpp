// Probe: units made by a gun_type = spawner belong to the owner's Host Station
// (commandable squad, normal aggression), whatever carries the spawner.
// Run from Data: python src/world/tests/run_native_probe.py src/world/tests/spawner_host_station_test.cpp
#include "game/ypabact_internal.h"
#include "game/yw_internal.h"
#include "game/ypagun.h"
#include "game/ypatank.h"
#include "game/yparobo.h"
#include "../parsers.h"
#include <cstdio>
#undef main

namespace {
int checks = 0, failures = 0;
void Check(bool value, const char *label) {
    ++checks;
    if (!value) { ++failures; std::printf("FAIL %s\n", label); }
}

struct WorldProbe : NC_STACK_ypaworld {
    NC_STACK_base visual;
    WorldProbe() {
        _vhclModels.resize(256, &visual);
        _mapSize = Common::Point(8, 8); _cells.Resize(_mapSize);
        _vhclProtos.resize(256); _weaponProtos.resize(256);
        _buildProtos.resize(256); _roboProtos.resize(1);
    }
    void ypaworld_func180(yw_arg180 *) override {}
    void ypaworld_func149(ypaworld_arg136 *arg) override { arg->isect = false; }
};

struct RoboProbe : NC_STACK_yparobo {
    void Bind(WorldProbe &w, int owner) {
        _world = &w; _owner = owner; _gid = 900 + owner; _vehicleID = 0;
        _bact_type = BACT_TYPES_ROBO; _status = BACT_STATUS_NORMAL; _status_flg = 0;
        _position = _old_pos = vec3d(2400, -100, -2400); _rotation = mat3x3::Ident();
        _host_station = this;
        _kidRef = w._unitsList.push_back(this);
    }
};

// A spawner gun as the engine leaves it for each kind of carrier.
NC_STACK_ypabact *MakeSpawner(WorldProbe &w, NC_STACK_ypabact *parent, NC_STACK_yparobo *host, int aggr) {
    ypaworld_arg146 req; req.vehicle_id = 95; req.pos = vec3d(2400, -100, -2400);
    NC_STACK_ypabact *gun = w.ypaworld_func146(&req);
    if (!gun) return nullptr;
    gun->_owner = 2;
    gun->_status = BACT_STATUS_NORMAL;
    gun->_host_station = host;
    gun->_aggr = aggr;
    gun->_spawn_instant = true;
    parent->AddSubject(gun);
    return gun;
}

void CheckSpawned(WorldProbe &w, NC_STACK_ypabact *spawner, RoboProbe &robo, const char *what, int aggr) {
    char label[160];
    NC_STACK_ypabact *unit = spawner ? ypabact_CreateCarrierSpawnedUnit(spawner, vec3d(2450, -100, -2400)) : nullptr;
    std::snprintf(label, sizeof label, "%s: unit created", what);
    Check(unit != nullptr, label);
    if (!unit) return;
    ypabact_AttachCarrierSpawnLeader(spawner, unit);
    std::printf("%s -> host %s, parent %s, aggr %d\n", what,
                unit->_host_station == &robo ? "robo" : unit->_host_station ? "other" : "none",
                unit->_parent == &robo ? "robo" : unit->_parent ? "other" : "none", unit->_aggr);
    std::snprintf(label, sizeof label, "%s: belongs to the Host Station", what);
    Check(unit->_host_station == &robo, label);
    std::snprintf(label, sizeof label, "%s: own squad under the Host Station", what);
    Check(unit->_parent == &robo, label);
    std::snprintf(label, sizeof label, "%s: expected aggression", what);
    Check(unit->_aggr == aggr, label);
}
}

int main() {
    Nucleus::ClassList.push_back(Nucleus::MakeClassDescr<NC_STACK_ypagun>());
    Nucleus::ClassList.push_back(Nucleus::MakeClassDescr<NC_STACK_ypatank>());
    WorldProbe world;
    {
        ScriptParser::HandlersList handlers{new World::Parsers::VhclProtoParser(&world)};
        Check(ScriptParser::ParseStringList({"new_vehicle 51", "model = tank", "end",
                                             "new_vehicle 60", "model = tank", "end",
                                             "new_vehicle 95", "model = gun", "gun_type = spawner",
                                             "spawn_vehicle = 51", "spawn_trigger_radius = 3000", "end"},
                                            handlers, 0), "parser fixture");
    }
    for (int id : {51, 60, 95})
        world._vhclProtos[id].disable_collision = true;

    RoboProbe robo;
    robo.Bind(world, 2);

    // Passive module without a Host Station link (aggression 0): gets the station and 60.
    CheckSpawned(world, MakeSpawner(world, &robo, nullptr, 0), robo, "unlinked module", 60);

    // Building gun: host = station, parent = station.
    // Building gun and Host Station robo gun: aggression passed on unchanged.
    CheckSpawned(world, MakeSpawner(world, &robo, &robo, 50), robo, "building spawner", 50);
    CheckSpawned(world, MakeSpawner(world, &robo, &robo, 60), robo, "station robo gun", 60);

    // Module on a squad vehicle: no host, aggression 0, parent = the vehicle.
    ypaworld_arg146 req; req.vehicle_id = 60; req.pos = vec3d(2500, -100, -2400);
    NC_STACK_ypabact *vehicle = world.ypaworld_func146(&req);
    Check(vehicle != nullptr, "carrier vehicle created");
    if (vehicle) {
        vehicle->_owner = 2;
        vehicle->_host_station = &robo;
        robo.AddSubject(vehicle);
        CheckSpawned(world, MakeSpawner(world, vehicle, nullptr, 0), robo, "vehicle module", 60);
    }

    std::printf("spawner_host_station_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
