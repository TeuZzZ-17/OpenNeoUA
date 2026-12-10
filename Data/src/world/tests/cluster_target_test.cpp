// Cluster targeting: cluster_target_radius makes every targeted-missile child engage its own
// enemy found around the split point. Absent/zero/invalid radius, non-missile children and
// an empty search area keep the vanilla behaviour (children inherit the parent's target or fly free).
// Production TryClusterSplit() runs against a small world of enemy, friendly and far units.
#include "game/yw.h"
#include "game/ypamissile.h"
#include "nucleus/base.h"
#include "../parsers.h"
#include <cmath>
#include <cstdio>
#include <iterator>
#include <map>
#undef main

// Keep the parser's modal error dialog out of this unattended probe.
extern "C" bool SDLCALL SDL_ShowSimpleMessageBox(SDL_MessageBoxFlags, const char *, const char *, SDL_Window *)
{
    return true;
}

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
};
bool Parse(WorldProbe &w, Engine::StringList lines) {
    ScriptParser::HandlersList handlers{new World::Parsers::WeaponProtoParser(&w)};
    return ScriptParser::ParseStringList(lines, handlers, 0);
}
struct Unit : NC_STACK_ypabact {
    void Bind(WorldProbe &w, const vec3d &pos, int owner, int gid) {
        _world = &w; _bact_type = BACT_TYPES_TANK; _status = BACT_STATUS_NORMAL;
        _status_flg = 0; _oflags = 0;
        _position = _old_pos = pos;
        _rotation = mat3x3::Ident(); _radius = _viewer_radius = 30;
        _gid = gid; _owner = owner; _energy = _energy_max = 100000;
        _vp_normal = _vp_genesis = nullptr; _soundcarrier.Resize(7);
        _pSector = &w.SectorAt(World::PositionToSectorID(_position));
        _cellRef = _pSector->unitsList.push_back(this);
    }
};
struct ParentProbe : NC_STACK_ypamissile {
    void Bind(WorldProbe &w, Unit &emitter, int weaponId, const vec3d &pos) {
        _world = &w; _vehicleID = weaponId; _owner = emitter._owner;
        _vp_normal = _vp_fire = _vp_wait = _vp_dead = _vp_megadeth = _vp_genesis = nullptr;
        _soundcarrier.Resize(7);
        _status = BACT_STATUS_NORMAL; _status_flg = 0;
        _position = _old_pos = pos;
        _rotation = mat3x3::Ident(); _fly_dir = vec3d(0, 0, 1);
        _target_dir = _target_vec = _fly_dir;
        _primTtype = BACT_TGT_TYPE_DRCT;
        _bact_type = BACT_TYPES_MISSLE;
        _fly_dir_length = 100; _force = 0; _mass = 1; _airconst = 1;
        _mislType = MISL_DIRECT; _mislLifeTime = 0; _mislDriveTime = 1000;
        _mislDelayTime = 0; _mislHomingTimeRemaining = -1;
        _cellId = World::PositionToSectorID(_position);
        _pSector = &w.SectorAt(_cellId);
        _cellRef = _pSector->unitsList.push_back(this);
        SetLauncherBact(&emitter);
    }
    bool Split() { return TryClusterSplit(true); }
    bool Done() const { return _mislClusterDone; }
    bool Ignores(NC_STACK_ypabact *b) const { return IsChainHit(b); }
    void Aim(const vec3d &d) { _fly_dir = _target_dir = _target_vec = d; _rotation.SetZ(d); }
    // Flies the projectile through the real AI_layer3 for one step (collision, impact, split).
    void Fly(int ms) {
        _radius = 20; _mislLifeTime = 5000; _mislDriveTime = 5000;
        update_msg frame{}; frame.frameTime = ms;
        AI_layer3(&frame);
    }
};

// Splits one parent of the given weapon and returns the spawned children.
std::vector<NC_STACK_ypamissile *> SplitParent(WorldProbe &w, Unit &emitter, int weapon, const vec3d &pos) {
    ParentProbe parent;
    parent.Bind(w, emitter, weapon, pos);
    const size_t before = emitter._missiles_list.size();
    bool split = parent.Split();
    std::vector<NC_STACK_ypamissile *> children;
    if (!split) return children;
    for (auto it = std::next(emitter._missiles_list.begin(), before); it != emitter._missiles_list.end(); ++it)
        children.push_back(*it);
    return children;
}
}

int main() {
    WorldProbe w;
    Check(Parse(w, {"new_weapon 1", "model = rocket", "energy = 10000", "start_speed = 500", "cluster_count = 6", "cluster_weapon_id = 2",
                    "cluster_horizontal_angle = 0~360", "cluster_target_radius = 800", "end",
                    "new_weapon 2", "model = missile", "start_speed = 100", "end",
                    "new_weapon 3", "model = rocket", "cluster_count = 6", "cluster_weapon_id = 2",
                    "cluster_horizontal_angle = 0~360", "end",
                    "new_weapon 4", "model = rocket", "start_speed = 100", "end",
                    "new_weapon 5", "model = rocket", "cluster_count = 6", "cluster_weapon_id = 4",
                    "cluster_horizontal_angle = 0~360", "cluster_target_radius = 800", "end"}),
          "cluster weapons parse");
    Nucleus::ClassList.push_back(Nucleus::MakeClassDescr<NC_STACK_ypamissile>());

    // Parser: absent/zero/negative/invalid = off, valid value kept, capped at 5000.
    Check(w._weaponProtos[1].cluster.target_radius == 800.0f, "cluster_target_radius parses");
    Check(w._weaponProtos[3].cluster.target_radius == 0.0f, "absent cluster_target_radius is 0");
    for (const char *bad : {"-5", "nan", "inf", "junk", "", "0"}) {
        Parse(w, {"new_weapon 6", "model = rocket", "cluster_count = 2", "cluster_weapon_id = 2",
                  std::string("cluster_target_radius = ") + bad, "end"});
        Check(w._weaponProtos[6].cluster.target_radius == 0.0f, "invalid cluster_target_radius becomes 0");
    }
    Parse(w, {"new_weapon 6", "model = rocket", "cluster_count = 2", "cluster_weapon_id = 2",
              "cluster_target_radius = 99999", "end"});
    Check(w._weaponProtos[6].cluster.target_radius == 5000.0f, "cluster_target_radius is capped at 5000");

    // cluster_trigger_type: detonate = 0, time_<ms> = ms; anything else (and the retired key) = 0.
    {
        const std::pair<const char *, int> cases[] = {
            {"cluster_trigger_type = time_1000", 1000}, {"cluster_trigger_type = TIME_450", 450},
            {"cluster_trigger_type = detonate", 0}, {"cluster_trigger_type = time_", 0},
            {"cluster_trigger_type = time_0", 0}, {"cluster_trigger_type = time_-5", 0},
            {"cluster_trigger_type = time_12x", 0}, {"cluster_trigger_type = 1000", 0},
            {"cluster_trigger_type = junk", 0}, {"cluster_trigger_type = time_99999999999999", 0},
            {"cluster_trigger_time = 500", 0}};
        for (const auto &c : cases) {
            Parse(w, {"new_weapon 7", "model = rocket", "cluster_count = 2", "cluster_weapon_id = 2", c.first, "end"});
            Check(w._weaponProtos[7].cluster.trigger_time == c.second, c.first);
        }
    }

    // Pure picker: spreads over candidates, prefers the aligned one, handles empty input.
    {
        std::vector<int> load;
        Check(World::PickClusterChildTarget(vec3d(0, 0, 0), vec3d(0, 0, 1), {}, load) == -1,
              "no candidates gives -1");
        const std::vector<vec3d> cand = {vec3d(100, 0, 0), vec3d(-100, 0, 0)};
        std::vector<int> l2;
        int a = World::PickClusterChildTarget(vec3d(0, 0, 0), vec3d(1, 0, 0), cand, l2);
        int b = World::PickClusterChildTarget(vec3d(0, 0, 0), vec3d(1, 0, 0), cand, l2);
        int c = World::PickClusterChildTarget(vec3d(0, 0, 0), vec3d(1, 0, 0), cand, l2);
        Check(a == 0 && b == 1 && c == 0, "first pick is aligned, then load spreads, then alignment again");
        Check(l2[0] == 2 && l2[1] == 1, "picker records the load");
    }

    Unit emitter; emitter.Bind(w, vec3d(300, -300, -300), 1, 1);
    const vec3d center(2400, -300, -2400);
    Unit e1, e2, e3, farEnemy, friendly, deadEnemy;
    e1.Bind(w, center + vec3d(400, 0, 0), 2, 11);
    e2.Bind(w, center + vec3d(-400, 0, 0), 2, 12);
    e3.Bind(w, center + vec3d(0, 0, 500), 2, 13);
    farEnemy.Bind(w, center + vec3d(3000, 0, 0), 2, 14);
    friendly.Bind(w, center + vec3d(0, 0, -300), 1, 15);
    deadEnemy.Bind(w, center + vec3d(0, 0, 300), 2, 16);
    deadEnemy._status = BACT_STATUS_DEAD;

    // Radius set: 6 children over 3 valid enemies = 2 each; friendly, dead and far units are ignored.
    {
        auto kids = SplitParent(w, emitter, 1, center);
        Check(kids.size() == 6, "six cluster children spawn");
        std::map<NC_STACK_ypabact *, int> hits;
        bool allUnit = true;
        for (auto *k : kids) {
            if (k->_primTtype != BACT_TGT_TYPE_UNIT) { allUnit = false; continue; }
            hits[k->_primT.pbact]++;
        }
        Check(allUnit, "every missile child engages a unit");
        Check(hits.size() == 3 && hits[&e1] == 2 && hits[&e2] == 2 && hits[&e3] == 2,
              "children spread two per enemy");
        Check(!hits.count(&friendly) && !hits.count(&deadEnemy) && !hits.count(&farEnemy),
              "friendly, dead and out-of-radius units are not targeted");
    }

    // A cluster child's launch sample must survive an immediate impact.
    {
        auto kids = SplitParent(w, emitter, 1, center);
        Check(kids.size() >= 2, "cluster children for launch sound test");
        if (kids.size() >= 2) {
            TSampleData sample{};
            TSoundSource &launch = kids[0]->_soundcarrier.Sounds[World::TWeapProto::SND_LAUNCH];
            launch.PSample = &sample;
            SFXEngine::SFXe.startSound(&kids[0]->_soundcarrier, World::TWeapProto::SND_LAUNCH);
            launch.SetPFxEnable(true);
            launch.SetShkEnable(true);
            setState_msg death{};
            death.newStatus = BACT_STATUS_DEAD;
            kids[0]->SetState(&death);
            Check(launch.IsEnabled(), "cluster launch sample survives immediate impact");
            Check(!launch.IsPFxEnabled() && !launch.IsShkEnabled(), "launch palette and shake stop at impact");
            launch.SetEnabled(false);
            launch.PSample = nullptr;
            TSoundSource &groundLaunch = kids[1]->_soundcarrier.Sounds[World::TWeapProto::SND_LAUNCH];
            groundLaunch.PSample = &sample;
            SFXEngine::SFXe.startSound(&kids[1]->_soundcarrier, World::TWeapProto::SND_LAUNCH);
            setState_msg groundDeath{};
            groundDeath.setFlags = BACT_STFLAG_DEATH2;
            kids[1]->SetState(&groundDeath);
            Check(groundLaunch.IsEnabled(), "cluster launch sample survives ground impact");
            groundLaunch.SetEnabled(false);
            groundLaunch.PSample = nullptr;

            ParentProbe ordinary;
            ordinary.Bind(w, emitter, 1, center);
            TSoundSource &ordinaryLaunch = ordinary._soundcarrier.Sounds[World::TWeapProto::SND_LAUNCH];
            ordinaryLaunch.PSample = &sample;
            SFXEngine::SFXe.startSound(&ordinary._soundcarrier, World::TWeapProto::SND_LAUNCH);
            ordinary.SetState(&death);
            Check(!ordinaryLaunch.IsEnabled(), "ordinary projectile retains vanilla launch interruption");
            ordinaryLaunch.PSample = nullptr;
        }
    }

    // No radius: vanilla, a parent without a target gives free-flying children.
    {
        auto kids = SplitParent(w, emitter, 3, center);
        Check(kids.size() == 6, "six children spawn without radius");
        bool allFree = true;
        for (auto *k : kids) allFree = allFree && k->_primTtype == BACT_TGT_TYPE_DRCT;
        Check(allFree, "no cluster_target_radius keeps children free-flying");
    }

    // Radius set but the child is a plain rocket: children stay free-flying.
    {
        auto kids = SplitParent(w, emitter, 5, center);
        bool allFree = !kids.empty();
        for (auto *k : kids) allFree = allFree && k->_primTtype == BACT_TGT_TYPE_DRCT;
        Check(allFree, "non-missile children ignore cluster_target_radius");
    }

    // Radius set, nobody in range: free-flying.
    {
        auto kids = SplitParent(w, emitter, 1, center + vec3d(-2000, 0, 2000));
        bool allFree = !kids.empty();
        for (auto *k : kids) allFree = allFree && k->_primTtype == BACT_TGT_TYPE_DRCT;
        Check(allFree, "empty search area keeps children free-flying");
    }

    // Real flight: a bolt that flies into an enemy unit must still split (direct hit).
    {
        Unit victim; victim.Bind(w, vec3d(2400, -300, -2500), 2, 21);
        ParentProbe parent;
        parent.Bind(w, emitter, 1, vec3d(2400, -300, -2400));
        parent.Aim(vec3d(0, 0, -1));
        const size_t before = emitter._missiles_list.size();
        for (int i = 0; i < 200 && parent._status == BACT_STATUS_NORMAL; ++i) parent.Fly(10);
        std::printf("direct hit: status=%d children=%zu victimEnergy=%d z=%.1f done=%d\n", (int)parent._status, emitter._missiles_list.size() - before, (int)victim._energy, (double)parent._position.z, (int)parent.Done());
        Check(emitter._missiles_list.size() > before, "a direct hit on a unit splits the cluster");
        bool hitVictim = false, hitOthers = false;
        for (auto it = std::next(emitter._missiles_list.begin(), before); it != emitter._missiles_list.end(); ++it) {
            if ((*it)->_primTtype != BACT_TGT_TYPE_UNIT) continue;
            if ((*it)->_primT.pbact == &victim) hitVictim = true; else hitOthers = true;
        }
        bool victimBlocked = true;
        for (auto it = std::next(emitter._missiles_list.begin(), before); it != emitter._missiles_list.end(); ++it)
            victimBlocked = victimBlocked && static_cast<ParentProbe *>(*it)->Ignores(&victim);
        Check(victimBlocked, "children of a direct hit ignore the struck unit in collisions");
        Check(!hitVictim && hitOthers, "children of a direct hit go for other enemies, not the struck unit");
    }

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
