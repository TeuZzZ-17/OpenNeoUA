// Probe: orbiter attack triggers. Without orbiter_trigger_radius only the weapon
// trigger (EngageOrbiters) starts an attack; with it, the nearest enemy in range does
// and the weapon trigger is ignored; one launched orbiter per enemy in range.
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
    TestActor<NC_STACK_ypamissile> orbiters[3];
    NC_STACK_ypamissile &orbiter = orbiters[0];

    // A first delay of 5000 keeps the attack pending, so its target can be read.
    explicit Scene(const char *triggerLine, int orbiterCount = 1, const char *firstDelay = "orbiter_strike_first_delay = 5000") {
        ScriptParser::HandlersList handlers{new World::Parsers::WeaponProtoParser(&world)};
        Check(ScriptParser::ParseStringList({"new_weapon 11", "model = orbiter", "orbiter_fade_in = 0",
                                             firstDelay, triggerLine, "end"},
                                            handlers, 0), "weapon fixture");
        carrier.Bind(world, 1, 1, vec3d(3000, -300, -3000));
        nearEnemy.Bind(world, 2, 2, vec3d(3600, -300, -3000));
        farEnemy.Bind(world, 2, 3, vec3d(3900, -300, -3000));
        outEnemy.Bind(world, 2, 4, vec3d(6000, -300, -3000));
        for (NC_STACK_ypabact *unit : {(NC_STACK_ypabact *)&carrier, (NC_STACK_ypabact *)&nearEnemy,
                                       (NC_STACK_ypabact *)&farEnemy, (NC_STACK_ypabact *)&outEnemy})
            unit->_kidRef = world._unitsList.push_back(unit);
        carrier._orbiter_weapon = 11;
        carrier._orbiter_count = orbiterCount;
        carrier._clock = 1000;
        for (int i = 0; i < orbiterCount; i++) {
            orbiters[i].Bind(world, 1, 5 + i, carrier._position);
            orbiters[i]._bact_type = BACT_TYPES_MISSLE;
            orbiters[i]._vehicleID = 11;
            orbiters[i].BeginOrbiterGuard(&carrier, world._weaponProtos[11], i, orbiterCount);
            carrier._missiles_list.push_back(&orbiters[i]);
        }
    }
    ~Scene() { carrier._missiles_list.clear(); world._unitsList.clear(); }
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

    {
        // Three ready orbiters, two enemies in range, no first delay, all at once:
        // one orbiter per enemy, the third waits; a spent one is replaced at once.
        Scene s("orbiter_trigger_radius = 1200", 3, "orbiter_strike_first_delay = 0");
        s.carrier.UpdateOrbiters(nullptr);
        auto load = [&](NC_STACK_ypabact &enemy) {
            int n = 0;
            for (auto &o : s.orbiters) n += o.GetOrbiterAttackGid() == enemy._gid;
            return n;
        };
        std::printf("split launch -> near %d far %d out %d\n", load(s.nearEnemy), load(s.farEnemy), load(s.outEnemy));
        Check(load(s.nearEnemy) == 1 && load(s.farEnemy) == 1, "split: one orbiter per enemy in range");
        Check(load(s.outEnemy) == 0, "split: no orbiter on the enemy out of range");
        Check(s.carrier._orbiter_attack_gid != 0, "split: the attack waits while enemies are in range");

        NC_STACK_ypamissile *spent = nullptr, *spare = nullptr;
        for (auto &o : s.orbiters) {
            if (o.GetOrbiterAttackGid() == s.nearEnemy._gid) spent = &o;
            if (o.IsOrbiterGuarding()) spare = &o;
        }
        Check(spent && spare, "split: a spare orbiter keeps guarding");
        if (spent && spare) {
            s.carrier._clock += 250;
            s.carrier.UpdateOrbiters(nullptr);
            Check(spare->IsOrbiterGuarding(), "split: no second orbiter on a covered enemy");
            spent->LeaveOrbiterFlight();
            s.carrier._clock += 250;
            s.carrier.UpdateOrbiters(nullptr);
            Check(spare->GetOrbiterAttackGid() == s.nearEnemy._gid, "split: the spare replaces the spent orbiter");
        }
    }
    {
        // Weapon mode keeps one target for all.
        Scene s("orbiter_count = 3", 3, "orbiter_strike_first_delay = 0");
        s.carrier.EngageOrbiters(&s.farEnemy);
        s.carrier.UpdateOrbiters(nullptr);
        Check(s.orbiters[0].GetOrbiterAttackGid() == s.farEnemy._gid &&
              s.orbiters[1].GetOrbiterAttackGid() == s.farEnemy._gid &&
              s.orbiters[2].GetOrbiterAttackGid() == s.farEnemy._gid, "weapon mode: one target for all");
    }

    std::printf("orbiter_trigger_test: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
