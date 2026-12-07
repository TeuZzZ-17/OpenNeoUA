// Probe: orbiter attack triggers. Without orbiter_trigger_radius only the weapon
// trigger (EngageOrbiters) starts an attack; with it, the nearest enemy in range does
// and the weapon trigger is ignored.
// Run from Data: python src/world/tests/run_native_probe.py src/world/tests/orbiter_trigger_test.cpp
#include "game/ypabact_internal.h"
#include "game/yw_internal.h"
#include "game/ypamissile.h"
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

template<class Actor> struct TestActor : Actor {
    void Bind(WorldProbe &w, int owner, int gid, const vec3d &pos) {
        this->_world = &w; this->_owner = owner; this->_gid = gid;
        this->_position = this->_old_pos = pos; this->_rotation = mat3x3::Ident();
        this->_bact_type = BACT_TYPES_FLYER; this->_status = BACT_STATUS_NORMAL;
        this->_status_flg = 0; this->_radius = 30;
        this->_energy = this->_energy_max = 1000;
        this->_cellId = World::PositionToSectorID(pos);
        this->_pSector = &w.SectorAt(this->_cellId);
        this->_cellRef = w.SectorAt(this->_cellId).unitsList.push_back(this);
    }
};

struct Scene {
    WorldProbe world;
    TestActor<NC_STACK_ypabact> carrier, nearEnemy, farEnemy, outEnemy;
    TestActor<NC_STACK_ypamissile> orbiter;

    explicit Scene(const char *triggerLine) {
        ScriptParser::HandlersList handlers{new World::Parsers::WeaponProtoParser(&world)};
        // The first delay keeps the attack pending, so its target can be read.
        Check(ScriptParser::ParseStringList({"new_weapon 11", "model = orbiter", "orbiter_fade_in = 0",
                                             "orbiter_strike_first_delay = 5000", triggerLine, "end"},
                                            handlers, 0), "weapon fixture");
        carrier.Bind(world, 1, 1, vec3d(3000, -300, -3000));
        nearEnemy.Bind(world, 2, 2, vec3d(3600, -300, -3000));
        farEnemy.Bind(world, 2, 3, vec3d(3900, -300, -3000));
        outEnemy.Bind(world, 2, 4, vec3d(6000, -300, -3000));
        carrier._orbiter_weapon = 11;
        carrier._orbiter_count = 1;
        carrier._clock = 1000;
        orbiter.Bind(world, 1, 5, carrier._position);
        orbiter.BeginOrbiterGuard(&carrier, world._weaponProtos[11], 0, 1);
        carrier._missiles_list.push_back(&orbiter);
    }
    ~Scene() { carrier._missiles_list.clear(); }
};
}

int main() {
    {
        Scene s("orbiter_count = 1");
        Check(s.orbiter.IsOrbiterGuarding(), "orbiter is ready");
        s.carrier.UpdateOrbiters(nullptr);
        Check(s.carrier._orbiter_attack_gid == 0, "weapon mode: an enemy in range alone starts nothing");
        s.carrier.EngageOrbiters(&s.farEnemy);
        Check(s.carrier._orbiter_attack_gid == s.farEnemy._gid, "weapon mode: firing starts the attack");
    }
    {
        Scene s("orbiter_trigger_radius = 1200");
        s.carrier.EngageOrbiters(&s.farEnemy);
        Check(s.carrier._orbiter_attack_gid == 0, "radius mode: firing is ignored");
        s.carrier.UpdateOrbiters(nullptr);
        std::printf("radius mode attack -> gid %d\n", s.carrier._orbiter_attack_gid);
        Check(s.carrier._orbiter_attack_gid == s.nearEnemy._gid, "radius mode: nearest enemy in range attacked");
    }
    {
        Scene s("orbiter_trigger_radius = 400");
        s.carrier.UpdateOrbiters(nullptr);
        Check(s.carrier._orbiter_attack_gid == 0, "radius mode: no enemy in range, no attack");
    }

    std::printf("orbiter_trigger_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
