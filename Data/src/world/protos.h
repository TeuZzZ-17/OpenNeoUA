// Prototype structures of vehicles, weapons, buildings and robos (data read from the scripts).
#ifndef WORLD_PROTOS_H_INCLUDED
#define WORLD_PROTOS_H_INCLUDED

#include "../system/sound.h"
#include "nucleus/nucleas.h"
#include "platform/sample.h"
#include "nucleus/skeleton.h"
#include "speech.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <map>
#include <string>
#include <utility>

class NC_STACK_ypabact;

namespace World
{
struct TRoboProto;

constexpr int DefaultPlayerControlBonusPercent = 20;
int PlayerControlShotTimeBonusPercent();
int PlayerControlSalveDelayBonusPercent();

// OpenNeoUA custom: gameplay-facing Vehicle class used only by the extended
// energy/job systems. This deliberately does not add or alter BACT_TYPES, so
// physics, movement and legacy actor dispatch remain untouched.
enum VehicleCombatClass : uint8_t
{
    VEHICLE_COMBAT_CLASS_UNKNOWN = 0,
    VEHICLE_COMBAT_CLASS_HELI,
    VEHICLE_COMBAT_CLASS_TANK,
    VEHICLE_COMBAT_CLASS_PLANE,
    VEHICLE_COMBAT_CLASS_GLIDER,
    VEHICLE_COMBAT_CLASS_ZEPPELIN,
    VEHICLE_COMBAT_CLASS_UFO,
    VEHICLE_COMBAT_CLASS_CAR,
    VEHICLE_COMBAT_CLASS_ROBO,
    VEHICLE_COMBAT_CLASS_GUN,
    // Appended to preserve every existing combat-class numeric value.
    VEHICLE_COMBAT_CLASS_CRUISER,
    VEHICLE_COMBAT_CLASS_COUNT
};

// OpenNeoUA custom: RGBA visual tint for models, FX and global owner wireframes.
// RGB is a target hue: when it differs from white, renderers replace the source hue
// while preserving source intensity. Alpha remains multiplicative. Neutral default = no change.
struct TVisualTint
{
    float r = 1.0;
    float g = 1.0;
    float b = 1.0;
    float a = 1.0;

    bool IsNeutral() const
    {
        return r == 1.0 && g == 1.0 && b == 1.0 && a == 1.0;
    }

    bool IsFinite() const
    {
        return std::isfinite(r) && std::isfinite(g) && std::isfinite(b) && std::isfinite(a);
    }

    bool ColorizesRGB() const
    {
        return r != 1.0 || g != 1.0 || b != 1.0;
    }

    void Clamp()
    {
        auto cl = [](float v) -> float { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); };
        r = cl(r);
        g = cl(g);
        b = cl(b);
        a = cl(a);
    }

    // Target-hue composition shared by mimic/debuff tints: RGB replaces the
    // current hue (no contamination from authored colors), alpha multiplies.
    void ApplyTarget(const TVisualTint &target)
    {
        if ( target.IsNeutral() )
            return;
        if ( target.ColorizesRGB() )
        {
            r = target.r;
            g = target.g;
            b = target.b;
        }
        a *= target.a;
        Clamp();
    }
};

// OpenNeoUA custom: external visual paths for the legacy visual-state slots.
// Vehicle/Weapon prototypes keep one instance for 3DS and one for BASE paths;
// the numeric vp_* fields remain the vanilla-safe fallback.
struct TExternalVisualSet
{
    std::string normal;
    std::string fire;
    std::string dead;
    std::string wait;
    std::string megadeth;
    std::string genesis;
};

// Shared authored quantity for parameters that accept either an absolute value
// (for example 2000) or an explicit percentage (for example 5%). The parser
// owns syntax/range validation; runtime callers only consume the normalized
// representation.
struct TAbsoluteOrPercent
{
    float value = 0.0f;
    bool percent = false;
    bool defined = false;

    void Clear()
    {
        value = 0.0f;
        percent = false;
        defined = false;
    }
};

// OpenNeoUA custom: visual-only mesh tracer configuration for physical Weapons.
// Tracers sample the authoritative projectile path.
struct TWeaponTracerConfig
{
    bool enabled = false;
    TVisualTint tint;
    float size_z = 300.0f;
    float size_x = 3.0f;
    // Runtime dimensions/effects are independent from geometry. Tracer geometry
    // is authored externally through path_3ds; there is no procedural fallback.
    bool has_size_y = false;
    float size_y = 0.0f;
    vec3d pos = vec3d(0.0, 0.0, 0.0);

    // Required external geometry for visible tracers. The authoring prefix
    // exposes this as tracer_3ds. Canonical paths are Data-relative
    // (for example Data/Models/3ds/tracer_cross.3ds). Empty or
    // failed paths intentionally render no tracer.
    std::string path_3ds;

    bool has_tint_head = false;
    bool has_tint_tail = false;
    TVisualTint tint_head;
    TVisualTint tint_tail;

    // Endpoint size overrides are uniform across the transverse X/Y section.
    // Longitudinal extent remains owned exclusively by size_z. This preserves
    // continuous tracer geometry and avoids the gaps caused by scaling each
    // sampled segment's Z length independently.
    bool has_head_size = false;
    bool has_tail_size = false;
    float head_size = 0.0f;
    float tail_size = 0.0f;

    float glow_rate = 0.0f;
    float noise_rate = 0.0f;
    float pulse_rate = 0.0f;
    float pulse_speed = 0.0f;

    float ResolveSizeY() const
    {
        return has_size_y ? size_y : size_x;
    }

    float ResolveHeadSizeX() const
    {
        return has_head_size ? head_size : size_x;
    }

    float ResolveTailSizeX() const
    {
        return has_tail_size ? tail_size : size_x;
    }

    float ResolveHeadSizeY() const
    {
        return has_head_size ? head_size : ResolveSizeY();
    }

    float ResolveTailSizeY() const
    {
        return has_tail_size ? tail_size : ResolveSizeY();
    }

    TWeaponTracerConfig()
    {
        tint.r = 1.0f;
        tint.g = 210.0f / 255.0f;
        tint.b = 80.0f / 255.0f;
        tint.a = 180.0f / 255.0f;
    }
};

struct TChainFXVisual
{
    int16_t vp = 0;
    std::string mesh3ds;
    std::string basePath;
    bool has_tint = false;
    TVisualTint tint;
};

struct TChainFXPhysical;

// One new_field profile: a volume of floating models (VP, BASE or 3DS) around the viewer, a SuperItem
// fallout or a Mobile Power generator (rain of radiation, spores, snow, power aura...).
struct TAtmosphericFXProfile
{
    bool valid = false;
    int32_t profile_id = -1;
    std::string name;
    std::string loop_sound;
    int loop_sound_volume = 100;
    // Visual source: any of VP number, 3DS path, BASE path (3DS wins, then BASE, then VP).
    int vp = 0;
    std::string mesh3ds;
    std::string basePath;
    int count = 0;
    vec3d spawn_radius = vec3d(0.0, 0.0, 0.0);
    vec3d spawn_offset = vec3d(0.0, 0.0, 0.0);
    int lifetime_min = 0;
    int lifetime_max = 0;
    vec3d velocity = vec3d(0.0, 0.0, 0.0);
    vec3d velocity_random = vec3d(0.0, 0.0, 0.0);
    vec3d scale = vec3d(1.0, 1.0, 1.0);
    vec3d spin = vec3d(0.0, 0.0, 0.0);
    int fade_in = 0;
    int fade_out = 0;
    TVisualTint tint;
};

struct DestFX
{
    enum FXTYPES {
        FX_NONE = 0,
        FX_DEATH,    // "death"
        FX_MEGADETH, // "megadeth"
        FX_CREATE,   // "create"
        FX_BEAM      // "beam"
    };

    uint8_t Type = FX_NONE;
    int ModelID  = 0; // Model id. >= 0
    vec3d Pos;
    bool Accel   = false;

    static uint8_t ParseTypeName(const std::string &in);
};

// Effect settings of a new_decal profile. Sizes, speeds and spreads are percentages
// of the decal radius. effect_mode is mandatory: without a valid mode nothing is emitted.
struct TGroundDecalSmoke
{
    // GROUND_PULSE: short intermittent flashes around the decal (3DS, BASE or VP).
    // RISE: camera-facing puffs of the 3DS that climb away from the decal.
    enum Mode { MODE_NONE = 0, MODE_GROUND_PULSE, MODE_RISE };

    // Visual source and pulse timing.
    std::string mesh3ds;
    std::string base_model;
    Mode mode = MODE_NONE;
    uint32_t keys_seen = 0;     // One bit per effect_* key written, for the profile warnings.
    int pulse_interval_min = 900;
    int pulse_interval_max = 900;
    int pulse_vp = 0;
    int pulse_time = 120;
    float mesh_scale = 0.1f;
    bool enabled = false;
    int chance = 100;
    int active_time_min = 20000;
    int active_time_max = 25000;
    // 0 = the effect runs once for active_time. A positive min~max restarts
    // the whole effect every rolled interval for as long as the decal lives.
    int retrigger_min = 0;
    int retrigger_max = 0;
    int fade_in = 3000;
    int fade_out = 20000;
    int count_min = 10;         // Puffs at the same time for a decal of radius 50,
    int count_max = 30;         // rolled between the two for every decal.
    float size_min = 35.0f;
    float size_max = 50.0f;
    float growth = 3.3f;        // Final puff size divided by its initial size.
    float rise_speed = 25.0f;   // Percent of the radius per second.
    int puff_time_min = 4000;
    int puff_time_max = 7500;
    float drift = 35.0f;        // Sideways wind drift, percent of the rise.
    float spread = 35.0f;       // Start area, percent of the radius.
    float intensity = 120.0f;   // Opacity multiplier in percent.
    TVisualTint tint;

    TGroundDecalSmoke()
    {
        tint.r = tint.g = tint.b = 70.0f / 255.0f;
        tint.a = 150.0f / 255.0f;
    }
};

// Unified particle_fx_* configuration for Vehicles, Weapons and Buildings.
// Supports persistent, periodic and rise modes with 3DS -> BASE -> VP visual priority.
struct TParticleFXConfig
{
    enum Mode : uint8_t
    {
        MODE_NONE = 0,
        MODE_PERIODIC,
        MODE_PERSISTENT,
        MODE_RISE
    };

    Mode mode = MODE_NONE;
    bool enabled = false;
    uint32_t keys_seen = 0;

    // Visual source (priority: 3ds -> base -> vp)
    int16_t vp = 0;
    std::string mesh3ds;
    std::string basePath;

    // Common appearance & placement
    TVisualTint tint;
    bool has_tint = false;
    int fade_in = 0;
    int fade_out = 0;
    bool has_fade_inout = false;
    vec3d offset;
    TAbsoluteOrPercent random_max_offset;

    // Shared timing/count (periodic + rise)
    int count_min = 0;
    int count_max = 0;
    bool has_count = false;
    int duration_min = 0;
    int duration_max = 0;
    bool has_duration = false;

    // Periodic / Persistent transforms & VP trail controls
    int interval_min = 0;
    int interval_max = 0;
    vec3d scale = vec3d(1.0, 1.0, 1.0);
    vec3d spin = vec3d(0.0, 0.0, 0.0);
    vec3d vp_trail_scale = vec3d(1.0, 1.0, 1.0);
    int vp_trail_fade_in = 0;
    int vp_trail_fade_out = 0;
    TVisualTint vp_trail_tint;

    // Rise-specific controls
    int chance = 100;
    int active_time_min = 0; // 0 = whole entity life
    int active_time_max = 0;
    int retrigger_min = 0;
    int retrigger_max = 0;
    float size_min = 35.0f;
    float size_max = 50.0f;
    float growth = 3.3f;
    float rise_speed = 25.0f;
    float drift = 35.0f;
    float intensity = 120.0f;

    bool HasVisual() const
    {
        return vp > 0 || !mesh3ds.empty() || !basePath.empty();
    }

    TGroundDecalSmoke ToRiseSmokeParams() const
    {
        TGroundDecalSmoke smoke;
        smoke.enabled = enabled && mode == MODE_RISE;
        smoke.mode = mode == MODE_RISE ? TGroundDecalSmoke::MODE_RISE : TGroundDecalSmoke::MODE_NONE;
        smoke.mesh3ds = mesh3ds;
        smoke.base_model = basePath;
        smoke.pulse_vp = vp;
        smoke.chance = chance;
        smoke.active_time_min = active_time_min;
        smoke.active_time_max = active_time_max;
        smoke.retrigger_min = retrigger_min;
        smoke.retrigger_max = retrigger_max;
        if ( has_fade_inout )
        {
            smoke.fade_in = fade_in;
            smoke.fade_out = fade_out;
        }
        if ( has_count )
        {
            smoke.count_min = count_min;
            smoke.count_max = count_max;
        }
        if ( has_duration )
        {
            smoke.puff_time_min = std::max(200, duration_min);
            smoke.puff_time_max = std::max(smoke.puff_time_min, duration_max);
        }
        smoke.size_min = size_min;
        smoke.size_max = size_max;
        smoke.growth = growth;
        smoke.rise_speed = rise_speed;
        smoke.drift = drift;
        smoke.spread = 0.0f;
        smoke.intensity = intensity;
        if ( has_tint )
            smoke.tint = tint;
        return smoke;
    }
};

// Explicit decal diameter in world units, authored on the source.
struct TDecalSizeOverride
{
    bool defined = false;
    float size_min = 0.0f;
    float size_max = 0.0f;
};

// OpenNeoUA custom: terrain crater dug where a weapon hits the ground.
// crater_radius / crater_depth in world units, crater_rim in % of the depth;
// each one is a fixed value or "min~max". Off unless radius and depth are set.
struct TCraterConfig
{
    bool defined = false;
    bool invalid = false;   // One of the three keys was invalid: no crater at all.
    float radius_min = 0.0f;
    float radius_max = 0.0f;
    float depth_min = 0.0f;
    float depth_max = 0.0f;
    float rim_min = 20.0f;
    float rim_max = 20.0f;
};

struct TChainFXConfig
{
    enum Mode
    {
        MODE_VISUAL = 0,
        MODE_BRUCH,
        MODE_GROUND_DECAL
    };

    enum Trigger
    {
        TRIGGER_NONE = 0,
        TRIGGER_AIR_DESTROYED,
        TRIGGER_DESTROYED,
        TRIGGER_DETONATE,
        TRIGGER_IMPACT_WORLD,
        TRIGGER_LAUNCH,
        // Special Ability phases: cast = target marked, open = effect begins,
        // pulse = every spawn wave, close = effect ends.
        TRIGGER_ABILITY_CAST,
        TRIGGER_ABILITY_OPEN,
        TRIGGER_ABILITY_PULSE,
        TRIGGER_ABILITY_CLOSE
    };

    uint8_t mode = MODE_VISUAL;
    uint8_t trigger = TRIGGER_NONE;
    bool random_rotation = false;
    // Number of independent instances generated by one Chain FX block.
    // Missing count keeps legacy behaviour: exactly one instance.
    int count_min = 1;
    int count_max = 1;
    // Offset accepts a fixed value or a min~max range: equal ends mean fixed.
    // The range is rolled fresh for every generated Chain FX instance.
    vec3d offset_min = vec3d(0.0, 0.0, 0.0);
    vec3d offset_max = vec3d(0.0, 0.0, 0.0);
    // Shared 0-10 spin strength applied to every visual of the chain.
    vec3d spin = vec3d(0.0, 0.0, 0.0);
    float start_size = 1.0;
    float mid_size = 0.0;
    float end_size = 0.0;
    bool has_mid_size = false;
    int duration = 0;
    int fade_in = 0;
    int fade_out = 0;
    bool ground_decal_permanent = false;
    std::vector<TChainFXVisual> visuals;
    int bruch_id = 0;
    bool has_launch = false;
    std::shared_ptr<TChainFXPhysical> physical_inline;
    vec3d launch_min = vec3d(0.0, 0.0, 0.0);
    vec3d launch_max = vec3d(0.0, 0.0, 0.0);
    std::string ground_decal_texture;
    float ground_decal_size_min = 0.0f;
    float ground_decal_size_max = 0.0f;
    float ground_decal_stretch_x = 1.0f;
    float ground_decal_stretch_x_min = 1.0f;
    float ground_decal_stretch_x_max = 1.0f;
    float ground_decal_stretch_z = 1.0f;
    float ground_decal_stretch_z_min = 1.0f;
    float ground_decal_stretch_z_max = 1.0f;
    TVisualTint ground_decal_tint;
    bool ground_decal_random_rotation = false;
    float ground_decal_edge_fade = 0.0f;
    int ground_decal_edge_fade_min = -1;
    int ground_decal_edge_fade_max = -1;
    TGroundDecalSmoke ground_decal_smoke;
};

struct TRoboColl
{
    float robo_coll_radius = 0.0;
    vec3d coll_pos;
    vec3d field_10;
    bool debug_visible = true;
};

struct rbcolls
{
    int field_0 = 0;
    std::vector<TRoboColl> roboColls;
    bool modelBoundsValid = false;
    vec3d modelMin;
    vec3d modelMax;

    rbcolls() {};

    rbcolls(const rbcolls &b)
    {
        operator =(b);
    }

    rbcolls(rbcolls &&b) noexcept
    {
        field_0 = b.field_0;
        roboColls = std::move(b.roboColls);
        modelBoundsValid = b.modelBoundsValid;
        modelMin = b.modelMin;
        modelMax = b.modelMax;
    }

    rbcolls &operator=(const rbcolls &b)
    {
        field_0 = b.field_0;
        roboColls = b.roboColls;
        modelBoundsValid = b.modelBoundsValid;
        modelMin = b.modelMin;
        modelMax = b.modelMax;
        return *this;
    }
};

// Radius of the sphere that encloses the whole coll_* set around the unit
// origin. Returns -1 when the set has no usable sphere, so callers can tell
// "no compound collision" apart from a real zero-sized value.
// Spheres below the 0.01 radius threshold are ignored, matching the runtime
// collision code. Keep this as the single owner of the extent formula.
inline float CompoundCollisionExtent(const rbcolls &coll)
{
    float extent = -1.0f;
    for (const TRoboColl &sphere : coll.roboColls)
    {
        if ( sphere.robo_coll_radius <= 0.01f )
            continue;

        const float sphereExtent = sphere.coll_pos.length() + sphere.robo_coll_radius;
        if ( sphereExtent > extent )
            extent = sphereExtent;
    }
    return extent;
}

struct TVhclSound
{
    struct TSndSample
    {
        std::string Name;
        NC_STACK_sample *Sample = nullptr;

        void ClearLoaded()
        {
            if (Sample)
            {
                Sample->Delete();
                Sample = nullptr;
            }
        }

        ~TSndSample()
        {
            ClearLoaded();
        }
    };

    TSndSample MainSample;

    std::vector<TSndSample> ExtSamples;
    int16_t volume = 0;
    int pitch_min = 0;
    int pitch_max = 0;
    bool auto_pitch = false;
    int fade_in = 0;  // snd_<event>_fade_inout = in|out (ms); 0 = off
    int fade_out = 0;
    TSndFXParam sndPrm;
    TSndFxPosParam sndPrm_shk;
    std::vector<TSampleParams> extS;

    void SetPitchRange(int minPitch, int maxPitch);
    void ConfigureSoundSource(TSoundSource &sound) const;
    void LoadSamples();
    void ClearSounds();
};

// Owned by one Chain FX block and shared by its transient fragments. This keeps
// loaded samples and palette/shake parameters alive without a Vehicle ID.
struct TChainFXPhysical
{
    // VP choices are positional pairs. Each spawned fragment rolls one model
    // index and uses the impact VP at the same index when one is authored.
    std::vector<int16_t> vp_models;
    std::vector<int16_t> vp_impacts;
    std::string base_model;
    std::string mesh3ds;
    TVisualTint tint;
    float visual_scale = 1.0f;
    float mass = 0.0f;
    float airconst = 500.0f;
    float force = 0.0f;
    float maxrot = 0.0f;
    float radius = 0.0f;
    int impact_energy = 0; // One-shot shielded damage dealt on the fragment's first unit impact
    float impact_energy_radius = 0.0f; // 0 = direct target only; positive = additional 3D area damage
    int lifetime_min = 30000; // Maximum flight lifetime in ms; fixed value uses the same min/max
    int lifetime_max = 30000; // Inclusive per-fragment lifetime range
    // 1 = this fragment follows the destroyed unit's falling wreck (position and
    // rotation) until the wreck lands, then continues with its own physics.
    bool follow_carcass = false;
    std::array<TVhclSound, 8> sounds;
};

constexpr size_t ROBO_GUN_MAX_COUNT = 20;
constexpr size_t UNIT_COLL_MAX_COUNT = 256; // OpenNeoUA: parser safety cap for compound collision spheres

struct TDamagedFXConfig
{
    std::vector<int16_t> vps;
    std::vector<std::string> meshes3ds;
    std::vector<std::pair<float, float>> scales;
    TAbsoluteOrPercent threshold;
    int count_min = 0;
    int count_max = 0;
    int interval_min = 0;
    int interval_max = 0;
    TAbsoluteOrPercent random_max_offset;
    bool trail_only = false;
};

// OpenNeoUA custom: primitive per-Vehicle Buff profile. Generic presentation and
// positive-state flags live here; feature-specific settings use their own namespace.
// Deflect is the first dedicated gameplay module carried by this shared profile.
struct TVehicleBuffConfig
{
    // Internal runtime marker. It is set only when a Vehicle resolves a valid
    // buff_id to a new_buff profile; it is not an authored script parameter.
    bool valid = false;
    int32_t profile_id = -1;
    uint32_t revision = 0;
    std::string name;
    std::string description;
    std::string icon;

    int born_owner = 0;
    float hp_multiplier = 1.0f;
    float shield_multiplier = 1.0f;
    float force_multiplier = 1.0f;
    float shot_time_multiplier = 1.0f;
    float dodge_chance = 0.0f;

    bool invisible = false;
    int16_t invisible_reveal_vp = 0;
    std::string invisible_reveal_3ds;
    std::string invisible_reveal_base;
    bool invulnerable = false;

    int deflect_charges = 0;
    int deflect_max_energy = 0;
    float deflect_end_energy_reduction = 0.0f;
    int16_t deflect_vp = 0;
    std::string deflect_3ds;
    std::string deflect_base;

    // stacks: deflect_charges is the authored `stacks` value (charges left at runtime).
    int stacks_recharge_time = 0;    // ms to get one stack back up to `stacks`; 0 = no recharge
    bool deflect_to_enemy = false;   // hurl the deflected round at an enemy instead of bouncing it
    int deflect_weapon = 0;          // turn the deflected round into this Weapon's projectile; 0 = keep it

    float glow_intensity = 0.0f;
    TVisualTint glow_tint;
    float glow_pulse_seconds = 0.0f;
};

// at_death_spawn_*: what a unit spawns when it dies. Same keys in Vehicles and Debuffs; a Debuff's
// config (newest one carried) replaces the unit's own.
struct TDeathSpawnConfig
{
    std::vector<int16_t> vehicles; // one picked at random per spawned unit; empty = off
    int count = 1;
    float random_pos = 0.0f;
    bool instant = false;
    int immunity_time = 0;
    float eject_force = 0.0f;
};

struct TWeaponDebuffConfig
{
    // Internal runtime marker. It is set only when a Weapon/SuperItem resolves
    // a valid debuff_id to a new_debuff profile; it is not script-authored.
    bool valid = false;
    int32_t profile_id = -1;
    uint32_t revision = 0;
    bool allow_on_host_station = false;
    bool allow_on_children = false;
    // Max layers: each re-hit by this profile adds one layer of every malus. 0 = no stacking.
    int stack_max = 0;
    std::string name;
    std::string description;
    std::string icon;
    TAbsoluteOrPercent energy;
    // OpenNeoUA custom: continuous energy drained per second while active.
    TAbsoluteOrPercent energy_per_second;
    bool mindcontrol = false;
    int tick_time = 1000;
    bool has_tick_time = false;
    int duration = 5000;
    bool stun = false;
    float stun_motion_level = 0.0f;
    bool stun_unit_fire = true;
    float force_malus = 0.0;
    float maxrot_malus = 0.0;
    float shield_malus = 0.0;
    float mgun_shot_time_malus = 0.0;
    float shot_time_malus = 0.0;
    float damage_malus = 0.0;
    float regen_malus = 0.0;
    float snd_pitch_multiplier = 1.0;
    TVisualTint target_tint;
    std::vector<int16_t> vps;
    std::string mesh3ds;
    std::string meshBase;
    float visual_scale = 1.0;
    TVisualTint tint;
    TAbsoluteOrPercent random_max_offset;
    TVisualTint vp_trail_tint;
    bool has_vp_trail_tint = false;
    TDeathSpawnConfig death_spawn;
    TVhclSound tick_snd;

    TWeaponDebuffConfig()
    {
        tick_snd.volume = 120;
        tick_snd.sndPrm.mag0 = 1.0;
        tick_snd.sndPrm.time = 1000;
        tick_snd.sndPrm_shk.time = 1000;
        tick_snd.sndPrm_shk.mute = 0.02;
        tick_snd.sndPrm_shk.pos.x = 0.2;
        tick_snd.sndPrm_shk.pos.y = 0.2;
        tick_snd.sndPrm_shk.pos.z = 0.2;
    }
};

struct TSuperItemProfile
{
    int32_t profile_id = -1; // new_superitem <id>
    std::string name; // Optional display name; underscores are shown as spaces.
    bool valid = false;

    int wave_vp = 0;
    std::string wave_3ds;
    std::string wave_base;
    int32_t fallout_field_id = -1; // new_field profile activated locally behind the propagated wave
    vec3d wave_axis_scale = vec3d(1.0, 1.0, 1.0);
    TVisualTint wave_tint;
    float wave_start_speed = 0.0f;
    float wave_end_speed = 0.0f;
    float wave_speed_ramp_time = 0.0f;
    bool has_wave_start_speed = false;
    bool has_wave_end_speed = false;
    bool has_wave_speed_ramp_time = false;
    float push_force = 0.0f; // shared configured push intensity, 0..10
    float push_radius = 0.0f;
    int push_falloff = 0;
    float wave_push_force = 0.0f; // shared configured push intensity, 0..10
    int fade_in = 0;
    int fade_out = 0;

    int wave_unit_energy = 0;
    int wave_building_total_destruction = 0; // explicit authored percentage 0..100
    int debuff_id = -1;
    TWeaponDebuffConfig debuff;
    TVhclSound detonate_snd;
    TVhclSound wave_snd;
    std::vector<TChainFXConfig> detonate_chain_fx;

    TSuperItemProfile()
    {
        detonate_snd.volume = 120;
        detonate_snd.sndPrm.mag0 = 1.0;
        detonate_snd.sndPrm.time = 1000;
        detonate_snd.sndPrm_shk.mag0 = 1.0;
        detonate_snd.sndPrm_shk.time = 1000;
        detonate_snd.sndPrm_shk.mute = 0.02;
        detonate_snd.sndPrm_shk.pos.z = 1.0;

        wave_snd.volume = 120;
        wave_snd.sndPrm.mag0 = 1.0;
        wave_snd.sndPrm.time = 1000;
        wave_snd.sndPrm_shk.mag0 = 1.0;
        wave_snd.sndPrm_shk.time = 1000;
        wave_snd.sndPrm_shk.mute = 0.02;
        wave_snd.sndPrm_shk.pos.z = 1.0;
    }
};

struct TWeaponClusterConfig
{
    enum { MAX_COUNT = 64 };

    bool enable = false;
    int generations = 0;
    // count remains the scalar/lower endpoint for source compatibility.
    // count_max is equal to count for a fixed authored value.
    int count = 0;
    int count_max = 0;
    void GetCountRange(int &minCount, int &maxCount) const;
    // True when the cluster can really spawn children (enabled, count and child weapon set).
    bool IsActive() const { return enable && count > 0 && weapon_id > 0; }
    // AI Smart only: a lone enemy in the fire volume still counts as a group when
    // another enemy stands within this radius of it. 0 = only enemies inside the volume count.
    float ai_group_radius = 0.0f;
    // Targeted-missile children each engage their own enemy found within this radius of the
    // split point. 0 = off: children inherit the parent's target as before.
    float target_radius = 0.0f;
    int16_t weapon_id = 0;
    int trigger_time = 0;
    bool horizontal_angle_set = false;
    float horizontal_angle_min = 0.0f;
    float horizontal_angle_max = 0.0f;
    bool vertical_angle_set = false;
    float vertical_angle_min = 0.0f;
    float vertical_angle_max = 0.0f;
    float spread_x = 0.0;
    float spread_y = 0.0;
    int16_t vp = 0;
    std::string mesh3ds;
    std::string basePath;
    TVhclSound snd;
};

struct TWeaponChainConfig
{
    bool allow = false;
    int max_jumps = 0;
    float radius = 0.0;
    float energy_mult = 1.0;
    int jump_delay = 0;
};

// OpenNeoUA Orbiter ("model = orbiter"): guardian projectiles that wait around their
// carrier, are launched as classic projectiles when the carrier fires its primary
// weapon at an enemy, and (with more than one strike) besiege the unit they hit,
// passing through it until the last strike detonates. Every *_min/*_max pair comes
// from a fixed value or "min~max" and is rolled at use time. Values are sanitized
// by the parser.
struct TWeaponOrbiterConfig
{
    enum { STRIKE_ALL_AT_ONCE = 0, STRIKE_ONE_BY_ONE = 1 };

    int count_min = 1;               // live orbiters kept around the carrier
    int count_max = 1;
    int respawn_time_min = 4000;     // ms before a missing orbiter is replaced
    int respawn_time_max = 4000;
    int fade_in = 800;               // ms of alpha fade when an orbiter appears
    float guard_radius_min = 0.0f;   // 0 = automatic from the carrier size
    float guard_radius_max = 0.0f;
    // Guard motion 0..10; both < 0 (absent) = the classic free orbit.
    float guard_speed = -1.0f;
    float guard_chaos = -1.0f;
    float siege_radius_min = 0.0f;   // 0 = automatic from the target size
    float siege_radius_max = 0.0f;
    int strike_mode = STRIKE_ALL_AT_ONCE;
    int strike_first_delay_min = 0;  // ms from the trigger to the (first) launch
    int strike_first_delay_max = 0;
    int strike_count_min = 3;        // passes through the target; the last one detonates
    int strike_count_max = 3;
    int strike_interval_min = 900;   // ms of dance between two strikes
    int strike_interval_max = 900;
    float strike_energy_mult = 1.0f; // damage of strike N = energy * mult^N (cascade)
    // > 0: attacks start on the nearest enemy within this radius instead of on
    // primary-weapon fire; 0 = weapon trigger.
    float trigger_radius = 0.0f;

    bool HasRingGuard() const { return guard_speed >= 0.0f || guard_chaos >= 0.0f; }
};

struct TRoboGun
{
    vec3d pos;
    vec3d dir;
    NC_STACK_ypabact *gun_obj = nullptr;
    std::string robo_gun_name;
    uint8_t robo_gun_type = 0;
    int protect = 0; // OpenNeoUA: optional damage-sponge attachment, unified attachment protection
    int noSwitch = 0; // OpenNeoUA: 1 = the player cannot cycle (F6/button) from the carrier into this gun
    int showUi = 0; // OpenNeoUA: 1 = the module is a target of its own (cursor, life bar, lock, TAB, attack orders)
    int sideAngle = -1;
    int upAngle = -1;
    int downAngle = -1;

    TRoboGun()
    {}

    TRoboGun(const TRoboGun &b)
    {
        operator =(b);
    }

    TRoboGun(TRoboGun &&b) noexcept
    {
        pos = b.pos;
        dir = b.dir;
        gun_obj = b.gun_obj;
        robo_gun_name = std::move(b.robo_gun_name);
        robo_gun_type = b.robo_gun_type;
        protect = b.protect;
        noSwitch = b.noSwitch;
        showUi = b.showUi;
        sideAngle = b.sideAngle;
        upAngle = b.upAngle;
        downAngle = b.downAngle;
    }

    TRoboGun& operator=(const TRoboGun &b)
    {
        pos = b.pos;
        dir = b.dir;
        gun_obj = b.gun_obj;
        robo_gun_name = b.robo_gun_name;
        robo_gun_type = b.robo_gun_type;
        protect = b.protect;
        noSwitch = b.noSwitch;
        showUi = b.showUi;
        sideAngle = b.sideAngle;
        upAngle = b.upAngle;
        downAngle = b.downAngle;
        return *this;
    }
};

struct TVhclProto
{
    // Present only in Bruch entries that use the modern fragment fields.
    std::shared_ptr<TChainFXPhysical> bruch_physics;
    std::shared_ptr<TChainFXConfig> bruch_visual;
    enum WeaponPlayerSwitchMode
    {
        WEAPON_PLAYER_SWITCH_MODE_SEQUENCE = 0,
        WEAPON_PLAYER_SWITCH_MODE_RANDOM = 1,
        WEAPON_PLAYER_SWITCH_MODE_MANUAL = 2
    };

    enum WeaponAISwitchMode
    {
        WEAPON_AI_SWITCH_MODE_SEQUENCE = 0,
        WEAPON_AI_SWITCH_MODE_RANDOM = 1,
        WEAPON_AI_SWITCH_MODE_SMART = 2
    };

    enum FireXMode
    {
        FIRE_X_MODE_VANILLA = 0,
        FIRE_X_MODE_SEQUENCE = 1,
        FIRE_X_MODE_RANDOM = 2,
        FIRE_X_MODE_SALVE_SEQUENCE = 3,
        FIRE_X_MODE_SALVE_MIRROR = 4
    };

    enum { FIRE_X_MAX_SLOTS = 256 };

    enum
    {
        SND_NORMAL  = 0,
        SND_FIRE    = 1,
        SND_WAIT    = 2,
        SND_GENESIS = 3,
        SND_EXPLODE = 4,
        SND_CRSHLND = 5,
        SND_CRSHVHCL= 6,
        SND_GODOWN  = 7,
        SND_COCKPIT = 8,
        SND_BEAMIN  = 9,
        SND_BEAMOUT = 10,
        SND_BUILD   = 11,
        SND_AIREXPLODE = 12,
        SND_HANDBRAKE = 13,
        SND_PICKUP = 14,
        SND_SPY_UI = 15,
        SND_ZOOM_STEP = 16,
        SND_SPAWN = 17, // OpenNeoUA: loops while the spawn state (vp/base/3ds_spawn) is active

        SND_MAX     = 18
    };

    inline static bool IsLoopingSnd(int i)
    {
        switch (i)
        {
            default:
                return false;

            case SND_NORMAL:
            case SND_FIRE:
            case SND_WAIT:
            case SND_GENESIS:
            case SND_GODOWN:
            case SND_COCKPIT:
            case SND_SPAWN:
                return true;
        }
        return false;
    }

    int32_t Index = -1;
    int model_id = 0;
    std::string description;
    int64_t purchase_cost = -1;
    bool disable_database = false;
    int64_t upgrade_cost = -1;        // OpenNeoUA: Workshop cost of level 1; -1 = formula from the Score
    bool upgrade_cost_defined = false;
    std::string script_class;
    bool shield_defined = false;
    bool energy_defined = false;
    bool type_icon_defined = false;
    bool production_cost_defined = false;
    bool radar_defined = false;
    VehicleCombatClass combat_class = VEHICLE_COMBAT_CLASS_UNKNOWN;
    uint8_t disable_enable_bitmask = 0;
    int8_t weapon = 0;
    std::array<int16_t, 3> extra_weapons = {0, 0, 0};
    // OpenNeoUA custom: optional projectile-count overrides for weapon_2/_3/_4.
    // A zero value inherits the primary num_weapons count.
    std::array<int16_t, 3> extra_num_weapons = {0, 0, 0};
    // OpenNeoUA custom: inclusive min~max authoring for projectile counts.
    // The scalar fields above remain the legacy/lower-endpoint compatibility
    // values; zero on an extra slot still means "inherit primary".
    std::array<int16_t, 3> extra_num_weapons_min = {0, 0, 0};
    std::array<int16_t, 3> extra_num_weapons_max = {0, 0, 0};
    int weapon_player_switch_mode = WEAPON_PLAYER_SWITCH_MODE_SEQUENCE;
    int weapon_ai_switch_mode = WEAPON_AI_SWITCH_MODE_SEQUENCE;
    int field_4 = 0;
    int8_t mgun = 0;
    bool mgun_set = false;
    int mgun_shot_time = 0;
    // OpenNeoUA custom: optional player-only override for vehicle-level MGUN
    // cadence. Zero/unset inherits mgun_shot_time, preserving old data exactly.
    int mgun_shot_time_user = 0;
    float dodge_chance = 0.0f;
    bool mgun_decal_enable = false;
    TChainFXConfig mgun_decal;
    int16_t mgun_vp_dead = 0;
    int16_t mgun_vp_megadeth = 0;
    std::string mgun_3ds_dead;
    std::string mgun_3ds_megadeth;
    std::string mgun_base_dead;
    std::string mgun_base_megadeth;
    float mgun_energy = 0.0;
    float mgun_angle = 0.0;
    std::string mgun_name;
    bool mgun_energy_set = false;
    float mgun_cockpit_camera_recoil = 0.0f;
    bool mgun_angle_set = false;
    float weapon_spread_x = 0.0;
    float weapon_spread_y = 0.0;
    float weapon_spread_z = 0.0; // Bombs only: ground-plane forward/back spread.
    float weapon_arc_x = 0.0;
    float weapon_arc_y = 0.0;
    float weapon_cone_xy = 0.0;
    float mgun_spread_x = 0.0;
    float mgun_spread_y = 0.0;
    uint32_t type_icon = 0;
    // OpenNeoUA custom: no hides the map/minimap view triangle (direction) of
    // this vehicle, for static units like spawners. Default yes = vanilla.
    bool map_direction = true;
    std::string name;
    int16_t vp_normal = 0;
    int16_t vp_fire = 0;
    int16_t vp_dead = 0;
    int16_t vp_wait = 0;
    int16_t vp_megadeth = 0;
    int16_t vp_genesis = 0;
    int32_t vp_spawn = -1;
    std::string base_spawn;
    std::string model3ds_spawn;
    TExternalVisualSet visual_3ds;
    TExternalVisualSet visual_base;
    vec3d visual_scale = vec3d(1.0, 1.0, 1.0);
    vec3d visual_rotation = vec3d(0.0, 0.0, 0.0);
    vec3d visual_spin = vec3d(0.0, 0.0, 0.0);
    TVisualTint visual_tint; // OpenNeoUA custom: main model visual-only RGBA target hue/alpha
    TDamagedFXConfig damaged_fx;
    TParticleFXConfig particle_fx;
    int power = 0;
    // X/Z = horizontal ellipse in the generator frame (gameplay and FX); Y = how far the
    // FX column rises above the generator (the column always starts at the ground).
    vec3d power_radius_xyz = vec3d(0.0, 0.0, 0.0);
    int power_falloff = 1;
    int32_t power_field_id = -1; // new_field profile; its spawn radius/offset are ignored here
    // OpenNeoUA custom: fixed horizontal radius for automatic world-UI inspection
    // while directly controlling model = ufo. Independent from optical zoom.
    float spy_ui_radius = 0.0f;
    // OpenNeoUA custom: maximum number of 1.25x optical zoom-in steps for model = ufo.
    // -1 keeps the legacy OpenNeoUA zoom cap; 0 disables zoom for this vehicle.
    int zoom_steps = -1;
    float damaged_force_malus = 0.0;
    float damaged_maxrot_malus = 0.0;
    float damaged_mgun_shot_time_malus = 0.0;
    float damaged_shot_time_malus = 0.0;
    float damaged_snd_pitch_multiplier = 1.0;
    int spawn_units = 0;
    // spawn_vehicle = id|id|...: each spawned unit picks one entry at random. Empty = no spawn.
    std::vector<int16_t> spawn_vehicle;
    int spawn_interval = 5000;
    float spawn_trigger_radius = 0.0;
    float spawn_random_pos = 0.0;
    vec3d spawn_offset = vec3d(0.0, 0.0, 0.0);
    int spawn_max_active = 0;
    int spawn_count = 1;
    bool spawn_count_defined = false;
    int spawn_instant = 0;
    int at_death_spawn_units = 0;
    TDeathSpawnConfig at_death_spawn;
    // OpenNeoUA Orbiter: weapon id of a "model = orbiter" Weapon carried as
    // guardian projectiles. 0 = off (vanilla). Independent of weapon/mgun slots.
    int orbiter_weapon = 0;
    int radial_shot_enable = 0;
    int radial_shot_weapon = 0;
    float radial_shot_trigger_radius = 0.0;
    int radial_shot_interval = 1000;
    int radial_shot_shots = 12;
    int radial_shot_vp_launch = -1;
    std::string radial_shot_3ds_launch;
    std::string radial_shot_base_launch;
    int radial_shot_fire_mode = 0;
    int radial_shot_sequence_delay = 100;
    int radial_shot_mode = 0;
    bool radial_shot_horizontal_angle_set = false;
    float radial_shot_horizontal_angle_min = 0.0;
    float radial_shot_horizontal_angle_max = 360.0;
    bool radial_shot_vertical_angle_set = false;
    float radial_shot_vertical_angle_min = -10.0;
    float radial_shot_vertical_angle_max = 45.0;
    int max_active_at_once = 0;
    int ai_max_active_at_once = 0;
    std::vector<DestFX> dest_fx;      // dest_fx
    std::vector<DestFX>    ExtDestroyFX; // ext_dest_fx
    std::array<TVhclSound, SND_MAX> sndFX;
    int vo_type = 0;
    // An explicit event overrides the faction pack. Unconfigured data keeps vanilla.
    std::string speech_voicepack;
    float max_pitch = 0.0;
    int shield = 0;
    // OpenNeoUA custom: data-driven Buff links. buff_id lists reusable new_buff profiles
    // (a|b|c); the resolved copies live in `buffs`. Empty means no Buff.
    std::vector<int32_t> buff_ids;
    // OpenNeoUA custom: ground_decal_id / mgun_ground_decal_id link a reusable new_decal profile.
    // The resolved copies live in chain_fx (destruction decal) and mgun_decal.
    int ground_decal_id = -1;
    int mgun_ground_decal_id = -1;
    // ground_decal_size and MGUN equivalent: per-unit decal size.
    TDecalSizeOverride ground_decal_size;
    TDecalSizeOverride mgun_ground_decal_size;
    // OpenNeoUA custom: crater_radius / crater_depth / crater_rim dug where the
    // wreck ends on the ground (same moment as the "destroyed" ground decal).
    TCraterConfig crater;
    std::vector<TVehicleBuffConfig> buffs; // resolved from buff_ids; the unit is born with all of them
    bool HasInvisibleBuff() const
    {
        return std::any_of(buffs.begin(), buffs.end(),
                           [](const TVehicleBuffConfig &buff) { return buff.valid && buff.invisible; });
    }
    bool HasInvulnerableBuff() const
    {
        return std::any_of(buffs.begin(), buffs.end(),
                           [](const TVehicleBuffConfig &buff) { return buff.valid && buff.invulnerable; });
    }
    float building_time = -1.0f; // Seconds, 0..100; negative preserves vanilla timing and pitch.
    int energy = 0;
    int mimic_energy_cost = 0; // OpenNeoUA custom: current mimic shell production cost; 0 keeps vanilla energy-as-cost
    int mimic_energy_cost_min = 0;
    int mimic_energy_cost_max = 0;
    int production_cost = 0; // OpenNeoUA: displayed Genesis price; 0 keeps vanilla energy-as-cost
    int GetProductionCost() const
    {
        // Explicit price wins over mimic and energy. Stored as shown in the
        // list, converted to the internal energy scale (display x 50).
        if ( production_cost > 0 )
        {
            const long long internal = (long long)production_cost * 50LL;
            return internal > 2000000000LL ? 2000000000 : (int)internal;
        }
        return mimic_energy_cost > 0 ? mimic_energy_cost : energy;
    }
    int RollMimicProductionCost();
    int field_1D79 = 0;
    float adist_sector = 0.0;
    float adist_bact = 0.0;
    float sdist_sector = 0.0;
    float sdist_bact = 0.0;
    // OpenNeoUA: optional atomic combat-distance authoring. The bit mask records
    // presence, so malformed/partial new sets can fall back to the untouched
    // adist_*/sdist_* path instead of mixing old and new semantics.
    float ai_attack_range = 0.0f;
    float ai_retreat_start_range = 0.0f;
    float ai_retreat_stop_range = 0.0f;
    uint8_t ai_combat_distance_mask = 0;
    enum : uint8_t
    {
        AI_COMBAT_ATTACK_DEFINED = 1 << 0,
        AI_COMBAT_RETREAT_START_DEFINED = 1 << 1,
        AI_COMBAT_RETREAT_STOP_DEFINED = 1 << 2,
        AI_COMBAT_ALL_DEFINED = AI_COMBAT_ATTACK_DEFINED |
                                AI_COMBAT_RETREAT_START_DEFINED |
                                AI_COMBAT_RETREAT_STOP_DEFINED
    };
    bool HasValidUnifiedAICombatDistance() const
    {
        return ai_combat_distance_mask == AI_COMBAT_ALL_DEFINED &&
               std::isfinite(ai_attack_range) && ai_attack_range > 0.0f &&
               std::isfinite(ai_retreat_start_range) && ai_retreat_start_range >= 0.0f &&
               std::isfinite(ai_retreat_stop_range) &&
               ai_retreat_stop_range > ai_retreat_start_range &&
               ai_retreat_stop_range <= ai_attack_range;
    }
    int8_t radar = 0;
    float push_resistance = 0.0; // OpenNeoUA custom: target-side resistance to push / blast_push
    bool has_push_resistance = false; // true only when push_resistance is explicitly authored
    float at_death_push_force = 0.0f; // OpenNeoUA custom: 0..10 radial push intensity emitted on actual vehicle death
    float at_death_push_radius = 0.0f; // 3D radius used only by the at-death push effect
    int at_death_push_falloff = 0; // Linear distance falloff used only by the at-death push effect
    int at_death_energy = 0; // Shielded unit damage emitted on actual vehicle death; 0 disables it
    float at_death_energy_radius = 0.0f; // 3D radius used only by the at-death damage effect
    int at_death_energy_falloff = 0; // Linear distance falloff used only by the at-death damage effect
    float mass = 0.0;
    float force = 0.0;
    float airconst = 0.0;
    float maxrot = 0.0;
    // Tracks whether the script explicitly authored maxrot. gun_type = spawner
    // uses this to stay immobile unless maxrot was really present in the script,
    // instead of inheriting the vanilla default turret rotation speed.
    bool maxrot_defined = false;
    float unit_twist_strength = 0.0f;
    float unit_flux_strength = 0.0f;
    float height = 0.0;
    float radius = 0.0;
    // The briefing camera distance is proportional to the framing radius, so the
    // on-screen size is proportional to 1 / radius. briefing_size = 4000 / radius
    // makes a larger number mean a larger model.
    static constexpr float BRIEFING_SIZE_REFERENCE = 4000.0f;
    float briefing_size = 0.0f; // Optional briefing size; 0 uses the legacy radius.
    // Camera-axis offset used only by briefing/debriefing, never by physical geometry.
    vec3d briefing_xyz = vec3d();
    float BriefingRadius() const { return briefing_size > 0.0f ? BRIEFING_SIZE_REFERENCE / briefing_size : radius; }
    float overeof = 0.0;
    float vwr_radius = 0.0;
    float vwr_overeof = 0.0;
    // OpenNeoUA modern cockpit camera: per-vehicle offset only. Missing axes remain 0.
    vec3d cockpit_camera_offset = vec3d(0.0, 0.0, 0.0);
    bool cockpit_camera_offset_defined = false; // no key = classic view only
    // Player-only gun cockpit recoil multiplier. 0/absent keeps the current cockpit camera stable.
    float cockpit_gun_camera_recoil = 0.0f;
    // OpenNeoUA: hides this vehicle's own silhouette in cockpit camera view.
    // 0/absent keeps the body visible like the original cockpit view; the in-game
    // Hide Vehicle key flips the live copy on the player's unit without saving.
    bool cockpit_camera_hide_vehicle = false;
    float gun_angle = 0.0;
    // Inclusive reference range: -100 = full vanilla down travel, 100 = up.
    // Absent keeps vanilla. Reticle travel and MGUN remain unchanged.
    std::array<float, 2> scope_angle_min_max{{-100.0f, 100.0f}};
    bool scope_angle_min_max_set = false;
    float fire_x = 0.0;
    float fire_y = 0.0;
    float fire_z = 0.0;
    int8_t fire_x_mode = FIRE_X_MODE_VANILLA;
    float fire_x_start = 0.0;
    float fire_x_step = 0.0;
    int fire_x_slots = 0;
    bool fire_x_start_defined = false;
    bool fire_x_step_defined = false;
    bool fire_x_slots_defined = false;
    bool fire_x_advanced = false;
    int16_t num_targets = 0; // Vehicle target capacity; 0/1 concentrates compatible weapons.
    int16_t num_weapons = 0;
    int16_t num_weapons_min = 0;
    int16_t num_weapons_max = 0;
    // OpenNeoUA custom: optional per-Vehicle percentage of maximum energy charged
    // once per effective MGUN firing pulse. Presence is tracked separately so
    // 0% explicitly disables the legacy continuous MGUN drain while
    // missing/invalid preserves vanilla behavior.
    float mgun_fire_energy_cost = 0.0f;
    bool mgun_fire_energy_cost_defined = false;
    // 0/absent keeps the current unlimited per-projectile Weapon sound package.
    int16_t num_weapons_snd_events = 0;
    void GetWeaponProjectileCountRange(int sourceSlot, int &minCount, int &maxCount) const;
    float gun_power = 0.0;
    float gun_radius = 0.0;
    int kill_after_shot = 0;
    std::vector<TChainFXConfig> chain_fx;
    float scale_fx_p0 = 0.0;
    float scale_fx_p1 = 0.0;
    float scale_fx_p2 = 0.0;
    int scale_fx_p3 = 0;
    std::array<int16_t, 32> scale_fx_pXX = {};
    int8_t job_fighttank = 0;
    int8_t job_fighthelicopter = 0;
    int8_t job_fightflyer = 0;
    int8_t job_fightrobo = 0;
    int8_t job_fightplane = 0;
    int8_t job_fightcruiser = 0;
    int8_t job_fightglider = 0;
    int8_t job_fightzeppelin = 0;
    int8_t job_fightufo = 0;
    int8_t job_fightcar = 0;
    int8_t job_fightgun = 0;
    int8_t job_conquer = 0;
    int8_t job_reconnoitre = 0;
    // Support role: > 0 with a live mobile power generator turns the unit into an AI escort.
    int8_t job_support = 0;
    bool job_fighttank_defined = false;
    bool job_fighthelicopter_defined = false;
    bool job_fightflyer_defined = false;
    bool job_fightrobo_defined = false;
    bool job_fightplane_defined = false;
    bool job_fightcruiser_defined = false;
    bool job_fightglider_defined = false;
    bool job_fightzeppelin_defined = false;
    bool job_fightufo_defined = false;
    bool job_fightcar_defined = false;
    bool job_fightgun_defined = false;
    bool job_conquer_defined = false;
    bool job_reconnoitre_defined = false;
    bool job_support_defined = false;
    NC_STACK_skeleton *wireframe = nullptr;
    NC_STACK_skeleton *hud_wireframe = nullptr;
    NC_STACK_skeleton *mg_wireframe = nullptr;
    // OpenNeoUA custom: optional Weapon-style info wireframe for gun_type = mg.
    NC_STACK_skeleton *mgun_wireframe = nullptr;
    NC_STACK_skeleton *wpn_wireframe_1 = nullptr;
    NC_STACK_skeleton *wpn_wireframe_2 = nullptr;
    // OpenNeoUA custom: hide one lock marker while locked (shown when aiming only).
    IDVList initParams;

    bool hidden = false;
    int8_t unhideRadar = 0;

    TRoboProto *RoboProto = nullptr;
    std::vector<TRoboGun> unit_guns;

    int is_mimic = 0;                       // OpenNeoUA: model = mimic shell/disguise proto
    TVisualTint mimic_tint;                 // OpenNeoUA: model = mimic target hue/alpha composed with the copied visual tint
    TVhclSound snd_mimic;                   // OpenNeoUA: model = mimic persistent shell loop

    rbcolls coll;                           // OpenNeoUA: universal compound collision spheres (coll_*)
    bool disable_collision = false;         // Opt-in: no physical contacts for this actor.
    std::string collision_shape;            // Optional baked convex vehicle body (normal/default); absent keeps existing collisions.
    std::string collision_shape_wait;       // Optional baked convex vehicle body for wait/landed state; absent falls back to collision_shape.
    std::string collision_shape_fire;       // Optional baked convex vehicle body for fire state; absent falls back to collision_shape.
    // OpenNeoUA custom: 1 removes the Genesis of this Vehicle both when it is created
    // (plasma, scale-in, genesis sound) and when it dies (death plasma);
    // at_death removes only the death plasma, at_birth only the creation Genesis. Missing/0 = vanilla.
    enum DisableGenesisMode : uint8_t
    {
        DISABLE_GENESIS_NONE = 0,
        DISABLE_GENESIS_ALL = 1,
        DISABLE_GENESIS_AT_DEATH = 2,
        DISABLE_GENESIS_AT_BIRTH = 3,
    };
    uint8_t disable_genesis = DISABLE_GENESIS_NONE;
    // OpenNeoUA custom: 1 lets flying units (Flyer/UFO) die in mid-air without falling via CrashOrLand.
    bool air_dead = false;
    // OpenNeoUA custom: AI climb/descent multiplier for flying vehicles (1 = vanilla;
    // > 1 strengthens vertical movement and allows vertical pursuit of airborne targets;
    // < 1 slows climb/descent; 0/absent/invalid = 1).
    float vertical_force_mult = 1.0f;

    ~TVhclProto();
};

struct TWeapProto
{


    enum
    {
        SND_NORMAL = 0,
        SND_LAUNCH = 1,
        SND_HIT    = 2,

        SND_MAX    = 3
    };

    enum
    {
        WEAPON_FLAG_PROJECTILE = 1,
        WEAPON_FLAG_DIRECT = 2,
        WEAPON_FLAG_TARGETED = 4,
        WEAPON_FLAG_OBSAVOID = 8,
        WEAPON_FLAG_GRENADE = 16,
        WEAPON_FLAG_VERTICAL_BOMB = 32, // OpenNeoUA custom: bomb fired up or down (model = vertical_bomb)
        WEAPON_FLAG_ARTILLERY_SHELL = 64, // OpenNeoUA custom: radar-guided ballistic barrage
        WEAPON_FLAG_LASER = 128, // OpenNeoUA custom: continuous targeted beam weapon
        WEAPON_FLAG_KAMIKAZE = 512, // OpenNeoUA custom: carrier-mounted detonation payload
        WEAPON_FLAG_ARC_GRENADE = 1024, // OpenNeoUA custom: dedicated ballistic arc-grenade identity
        WEAPON_FLAG_ORBITER = 2048, // OpenNeoUA custom: guardian projectiles (model = orbiter)
        WEAPON_FLAG_ANTI_AIR = 4096, // OpenNeoUA custom: anti-air missile class (model = anti_air_missile)

        WEAPON_FLAGS_BOMB = WEAPON_FLAG_PROJECTILE,
        WEAPON_FLAGS_ROCKET = WEAPON_FLAG_PROJECTILE | WEAPON_FLAG_DIRECT,
        WEAPON_FLAGS_MISSILE = WEAPON_FLAG_PROJECTILE | WEAPON_FLAG_DIRECT | WEAPON_FLAG_TARGETED,
        WEAPON_FLAGS_ANTI_AIR_MISSILE = WEAPON_FLAGS_MISSILE | WEAPON_FLAG_ANTI_AIR,
        WEAPON_FLAGS_OBSAVOID = WEAPON_FLAG_PROJECTILE | WEAPON_FLAG_DIRECT | WEAPON_FLAG_OBSAVOID,
        WEAPON_FLAGS_GRENADE = WEAPON_FLAG_PROJECTILE | WEAPON_FLAG_GRENADE,
        WEAPON_FLAGS_ARC_GRENADE = WEAPON_FLAG_PROJECTILE | WEAPON_FLAG_GRENADE | WEAPON_FLAG_ARC_GRENADE,
        WEAPON_FLAGS_VERTICAL_BOMB = WEAPON_FLAG_PROJECTILE | WEAPON_FLAG_VERTICAL_BOMB,
        WEAPON_FLAGS_ARTILLERY_SHELL = WEAPON_FLAG_PROJECTILE | WEAPON_FLAG_ARTILLERY_SHELL,
        // Laser keeps PROJECTILE|DIRECT|TARGETED so the AI/aim/lock logic treats it
        // like a normal targeted weapon, but the LASER bit reroutes firing to the
        // continuous-beam path (UpdateLaser) instead of spawning a projectile.
        WEAPON_FLAGS_LASER = WEAPON_FLAG_PROJECTILE | WEAPON_FLAG_DIRECT | WEAPON_FLAG_TARGETED | WEAPON_FLAG_LASER,
        WEAPON_FLAGS_KAMIKAZE = WEAPON_FLAG_PROJECTILE | WEAPON_FLAG_KAMIKAZE,
        WEAPON_FLAGS_ORBITER = WEAPON_FLAG_PROJECTILE | WEAPON_FLAG_ORBITER
    };

    int8_t unitID = 0;
    uint8_t enable_mask = 0;
    int16_t _weaponFlags = 0;

    // OpenNeoUA custom: true only for weapons declared as "model = anti_air_missile".
    bool IsAntiAirMissile() const
    {
        return (_weaponFlags & WEAPON_FLAG_ANTI_AIR) != 0;
    }

    // Both guided/unguided missile models (missile and anti_air_missile).
    bool IsMissileClass() const
    {
        return _weaponFlags == WEAPON_FLAGS_MISSILE ||
               _weaponFlags == WEAPON_FLAGS_ANTI_AIR_MISSILE;
    }

    // Explicit homing_time = 0 disables target tracking for missile classes.
    bool HasDisabledHoming() const
    {
        return IsMissileClass() && homing_time_explicit && homing_time == 0;
    }

    // OpenNeoUA custom: Arc Grenade has a dedicated Weapon identity while
    // retaining the shared grenade bit for compatible grenade-family behavior.
    bool IsArcGrenade() const
    {
        return (_weaponFlags & WEAPON_FLAG_ARC_GRENADE) != 0;
    }

    // OpenNeoUA custom: true only for weapons declared as "model = vertical_bomb".
    bool IsVerticalBomb() const
    {
        return _weaponFlags == WEAPON_FLAGS_VERTICAL_BOMB;
    }

    // Both bomb models (bomb/special and vertical_bomb).
    bool IsBombClass() const
    {
        return _weaponFlags == WEAPON_FLAGS_BOMB || IsVerticalBomb();
    }

    // A bomb that picks and steers toward a target: a vertical_bomb always, a plain
    // bomb only when it authors homing_time or homing_force (vanilla bombs stay unguided).
    bool IsGuidedBomb() const
    {
        return IsVerticalBomb() || (IsBombClass() && (homing_time > 0 || homing_force > 0.0f));
    }

    // OpenNeoUA custom: true only for weapons declared as "model = artillery_shell".
    bool IsArtilleryShell() const
    {
        return (_weaponFlags & WEAPON_FLAG_ARTILLERY_SHELL) != 0;
    }

    // Ground decal and crater: an airburst artillery shell explodes at unit height and
    // never marks the ground, even if Deflect knocks it off course.
    bool LeavesGroundMarks() const
    {
        return !IsArtilleryShell() || !artillery_shell_airburst;
    }

    // OpenNeoUA custom: true only for weapons declared as "model = laser".
    bool IsLaser() const
    {
        return (_weaponFlags & WEAPON_FLAG_LASER) != 0;
    }

    // The downward fire volume selects bomber behavior for the one laser model.
    bool IsDownwardLaser() const
    {
        if ( !IsLaser() )
            return false;
        const AIFireTriggerShape shape = GetAIFireTriggerShape();
        return shape == AI_TRIGGER_CONE_VERTICAL;
    }

    // OpenNeoUA custom: true only for carrier payloads declared as
    // "model = kamikaze". They are mounted but never fired as projectiles.
    // OpenNeoUA custom: true only for "model = orbiter". Orbiters are spawned
    // by their carrier (orbiter_weapon), never fired from a weapon slot.
    bool IsOrbiter() const
    {
        return (_weaponFlags & WEAPON_FLAG_ORBITER) != 0;
    }

    bool IsKamikaze() const
    {
        return (_weaponFlags & WEAPON_FLAG_KAMIKAZE) != 0;
    }

    // OpenNeoUA custom: render-only projectile motion modifiers are available to
    // every physical projectile class. Continuous laser classes deliberately
    // remain excluded because they render beams instead of a travelling projectile VP.
    bool SupportsProjectileVisualMotion() const
    {
        return (_weaponFlags & WEAPON_FLAG_PROJECTILE) != 0 &&
               !IsLaser() && !IsKamikaze();
    }

    bool SupportsProjectileTracer() const
    {
        return (_weaponFlags & WEAPON_FLAG_PROJECTILE) != 0 &&
               !IsLaser() && !IsKamikaze();
    }

    // Shared bomb behavior: ground-plane spread, vertical fire volume, bomb fire control.
    bool IsBombLike() const
    {
        return IsBombClass() || IsDownwardLaser();
    }

    // Bomb-like weapons that can only drop: they send an AI aircraft above its target.
    // A vertical_bomb also fires upward. The player's downward view uses IsBombLike().
    bool IsDownwardOnly() const
    {
        return _weaponFlags == WEAPON_FLAGS_BOMB || IsDownwardLaser();
    }

    int GetFireControlFlags() const
    {
        // Arc Grenade and Anti-Air Missile keep the legacy fire-control semantics;
        // their dedicated identity bits are runtime-only and must not alter AI aim.
        return IsBombLike() ? 0 :
            (_weaponFlags & ~(WEAPON_FLAG_PROJECTILE | WEAPON_FLAG_ARC_GRENADE | WEAPON_FLAG_ANTI_AIR));
    }

    uint32_t type_icon = 0;
    std::string name;
    int16_t vp_normal = 0;
    int16_t vp_fire = 0;
    int16_t vp_dead = 0;
    int16_t vp_wait = 0;
    int16_t vp_megadeth = 0;
    int16_t vp_genesis = 0;
    TExternalVisualSet visual_3ds;
    TExternalVisualSet visual_base;
    vec3d visual_scale = vec3d(1.0, 1.0, 1.0);
    vec3d visual_rotation = vec3d(0.0, 0.0, 0.0);
    // Optional baked convex body of the projectile, generated by Studio. It
    // replaces the weapon's physical spheres for direct unit hits only; absent
    // keeps the existing collision.
    bool disable_collision = false;         // Opt-in: no physical contacts for this actor.
    bool disable_database = false;  // Hidden from the Database armament list; still counts for Score.
    std::string collision_shape;
    // OpenNeoUA custom: render-only erratic projectile motion. Factor controls
    // smooth random target changes per second (0..10), while radius bounds the
    // lateral deviation (0..1000). Physical movement and collision stay central.
    float chaos_factor = 0.0f;
    float chaos_radius = 0.0f;
    vec3d visual_spin = vec3d(0.0, 0.0, 0.0);
    TVisualTint visual_tint; // OpenNeoUA custom: main model visual-only RGBA target hue/alpha
    vec3d vp_trail_scale = vec3d(1.0, 1.0, 1.0);
    vec3d vp_trail_spin = vec3d(0.0, 0.0, 0.0);
    TVisualTint vp_trail_tint; // OpenNeoUA custom: weapon embedded particle/trail tint
    TWeaponTracerConfig tracer; // OpenNeoUA custom: external-mesh projectile tracer
    std::vector<DestFX> dfx;
    std::vector<DestFX> ExtDestroyFX; // ext_dest_fx
    std::array<TVhclSound, SND_MAX> sndFXes;
    // OpenNeoUA custom: local-player-only launch shake. When configured it replaces
    // the generic shk_launch shake for the directly controlled player weapon and
    // is fired once per successful LaunchMissile() call, regardless of num_weapons.
    TSndFxPosParam shk_launch_player;
    // OpenNeoUA custom: ground_decal_id links a reusable new_decal profile (impact decal);
    // the resolved copy lives in chain_fx.
    int ground_decal_id = -1;
    TDecalSizeOverride ground_decal_size; // ground_decal_size
    TCraterConfig crater; // crater_radius, crater_depth, crater_rim

    // OpenNeoUA custom: data-driven Debuff link. debuff_id resolves a reusable
    // new_debuff profile into this runtime copy; -1 means no Debuff.
    int debuff_id = -1;
    TWeaponDebuffConfig debuff;
    TWeaponClusterConfig cluster;
    // OpenNeoUA UI helper: combines the carrier num_weapons range with
    // this weapon's valid cluster_count range into one total min/max.
    // Gameplay rolls stay independent; this is only a compact readout.
    void GetCombinedProjectileCountRange(int carrierMinCount,
                                         int carrierMaxCount,
                                         int &minCount,
                                         int &maxCount) const;
    // UI damage uses the cluster child when available, otherwise this weapon.
    // Show the higher of direct and active blast energy. Gameplay is unchanged.
    int GetDisplayEnergy(const std::vector<TWeapProto> *weapons = nullptr) const;
    // OpenNeoUA custom: continuous damage rate shown in HUD/Database (0 = disabled).
    float GetDisplayEnergyPerSecond(const std::vector<TWeapProto> *weapons = nullptr) const;
    // Energy of one direct hit, for AI choices. A laser that drains energy_per_second
    // counts what it removes in one tick, so it compares with tick lasers.
    float GetDirectHitEnergy() const;
    // Laser damage as one AI tick, its growth per tick and its cap per tick, for
    // Database and Workshop: hides the per-tick / per-second script units.
    struct TLaserTickEnergy { double base = 0.0, increment = 0.0, cap = 0.0; };
    TLaserTickEnergy GetLaserTickEnergy() const;
    TWeaponChainConfig chain;
    TWeaponOrbiterConfig orbiter;
    TParticleFXConfig particle_fx;
    int energy = 0;
    // OpenNeoUA custom: continuous energy drained per second, same scale as energy.
    // 0 = disabled (legacy per-shot/tick energy).
    float energy_per_second = 0.0f;
    int blast_energy = 0;
    int blast_falloff = 0;
    float blast_push = 0.0f; // OpenNeoUA custom: radial push intensity, continuous 0..10
    // OpenNeoUA custom: 0..10 direct-hit single-target knockback. Same dispatcher as blast_push,
    // but only for the primary/direct-hit unit. If both push and blast_push are set,
    // the direct-hit unit receives only push; nearby units receive blast_push.
    float push = 0.0f;
    int armor_penetration_targets = 0; // OpenNeoUA custom: direct-hit unit penetrations before final impact
    std::string armor_penetration_icon; // OpenNeoUA custom: optional HUD capability icon
    float recoil = 0.0; // OpenNeoUA: physical Weapon recoil intensity 0..10
    int life_time = 0;
    enum BoomerangReturnMode
    {
        BOOMERANG_NONE = 0,
        BOOMERANG_LIFETIME = 1,
        BOOMERANG_LIFETIME_OR_IMPACT = 2
    };
    BoomerangReturnMode boomerang_return_mode = BOOMERANG_NONE;
    // OpenNeoUA: life_time accepts either a fixed value or an inclusive
    // min~max range. life_time remains the stable scalar/lower endpoint for
    // legacy consumers; projectiles resolve the range when they are created.
    int life_time_min = 0;
    int life_time_max = 0;
    // OpenNeoUA: life_time_nt (lifetime of projectiles fired without a unit target)
    // uses the same fixed value or min~max range as life_time. 0 = no override.
    int life_time_nt = 0;
    int life_time_nt_min = 0;
    int life_time_nt_max = 0;
    int drive_time = 0;
    bool drive_time_explicit = false;
    int delay_time = 0;
    // OpenNeoUA custom: optional Debuff applied immediately when a delayed
    // projectile successfully attaches to a unit. 0 means disabled.
    int delay_time_debuff_id = 0;
    TWeaponDebuffConfig delay_time_debuff;
    // OpenNeoUA custom: optional Debuff applied by the blast to enemies inside Blast_radius.
    // debuff_id stays on the direct target. 0 means disabled.
    int blast_debuff_id = 0;
    TWeaponDebuffConfig blast_debuff;
    // new_debuff names written in place of an ID. Links resolve them to the IDs above.
    std::string debuff_name;
    std::string blast_debuff_name;
    float adistSector = 0;
    float adistBact = 0;
    int shot_time = 0;
    int shot_time_user = -1;
    int ShotTime(bool playerControlled) const
    {
        if (!playerControlled)
            return shot_time;
        if (shot_time_user >= 0)
            return shot_time_user;
        return PlayerInterval(shot_time, true, PlayerControlShotTimeBonusPercent());
    }
    static int PlayerInterval(int interval, bool playerControlled, int bonusPercent)
    {
        if (!playerControlled || interval <= 0 || bonusPercent <= 0)
            return interval;
        const int keepPercent = std::max(0, 100 - std::min(bonusPercent, 100));
        return static_cast<int>((int64_t(interval) * keepPercent + 50) / 100);
    }
    // OpenNeoUA custom: optional per-Weapon percentage of maximum energy charged
    // once per successful normal Weapon firing event, regardless of num_weapons.
    // Presence is tracked separately so 0% can explicitly disable the legacy
    // per-projectile weapon drain while missing/invalid preserves vanilla behavior.
    float weapon_energy_cost = 0.0f;
    bool weapon_energy_cost_defined = false;
    // OpenNeoUA custom: optional ramp-up cadence for normal/main Weapons.
    // shot_time/shot_time_user remain the canonical starting cadence; while uninterrupted
    // normal Weapon fire is held, ramp_up_time interpolates toward ramp_up_max_shot_time.
    // Releasing FIRE or entering a structural firing pause/reset restores the base cadence.
    int ramp_up_time = 0;
    int ramp_up_max_shot_time = 0;
    float ramp_up_max_weapon_spread_x = 0.0f;
    float ramp_up_max_weapon_spread_y = 0.0f;
    // Optional self-overheat once the progressive cadence has remained at its
    // authored maximum long enough. The drain accepts fixed HP/sec or max-HP %/sec.
    int ramp_up_overheat_time = 0;
    TAbsoluteOrPercent ramp_up_overheat_hp_drain;
    std::string ramp_up_overheat_icon;
    int salve_shots = 0;
    int salve_delay = 0;
    int SalveDelay(bool playerControlled) const { return PlayerInterval(salve_delay, playerControlled, PlayerControlSalveDelayBonusPercent()); }
    int homing_time = 0; // ms of guidance for missile/anti_air_missile/bomb/vertical_bomb; explicit 0 on missiles disables tracking
    bool homing_time_explicit = false;
    // OpenNeoUA custom: extra turn speed (rad/s) toward a live target for missile/bomb/vertical_bomb,
    // active while guidance lasts. 0 = vanilla.
    float homing_force = 0.0f;
    // OpenNeoUA custom: shared continuous beam parameters for model = laser.
    // The fire volume selects beam direction. "energy" is static base damage per tick; the class
    // multipliers below (energy_heli/tank/flyer/robo) are applied like normal weapons.
    int   laser_energy_tick_time = 250;        // ms between damage ticks for AI/non-player fire
    int   laser_energy_tick_time_user = 150;   // ms between damage ticks for player-controlled fire
    float laser_energy_increment_rate = 0.0;   // extra base damage after each connected tick (per second with energy_per_second)
    float laser_max_energy = 0.0;              // max base damage per tick, or per second with energy_per_second (<=0 => no clamp)
    float laser_spacing = 40.0;             // visual-only distance between vp_normal beam instances
    int   laser_chain_allow = 0;               // 1 = primary laser hit may chain to nearby enemy units
    int   laser_chain_max_jumps = 0;           // max unit-to-unit chain segments after the primary hit
    float laser_chain_radius = 0.0;            // search radius around the last chained unit
    float laser_chain_energy_mult = 1.0;       // cumulative damage multiplier per chain jump
    float laser_fade_in = 0.0f;             // world units faded in from the muzzle; 0 disables
    float laser_fade_out = 0.0f;            // world units faded out toward contact; 0 disables
    // Optional AI acquisition cones: two full angles in degrees followed by axial depth.
    // The forward cone uses muzzle-local axes.
    vec3d ai_fire_trigger_cone_forward;
    // Vertical cone: lateral angle, fore-aft angle, vertical depth. Downward for bomb and
    // downward laser, up and down for vertical_bomb.
    vec3d ai_fire_trigger_cone_vertical;
    float ai_fire_trigger_forward_max_inclination = 0.0f;
    float ai_fire_trigger_dead_zone = 0.0f;
    // Percent chance (0..100) that an AI unit carrying this Weapon, picking a target on its own,
    // prefers the enemy fewest allies with the same Weapon already aim at. 0 = vanilla (disabled).
    float ai_debuff_retarget_chance = 0.0f;
    enum AIFireTriggerShape { AI_TRIGGER_NONE, AI_TRIGGER_CONE_FORWARD, AI_TRIGGER_CONE_VERTICAL };
    AIFireTriggerShape GetAIFireTriggerShape() const
    {
        const bool cone = ai_fire_trigger_cone_forward.x > 0.0f;
        const bool coneVertical = ai_fire_trigger_cone_vertical.x > 0.0f;
        // Ambiguous definitions keep the existing fire control. Do not silently
        // select one of two differently authored volumes.
        if ( (int)cone + (int)coneVertical != 1 )
            return AI_TRIGGER_NONE;
        if ( IsLaser() )
            return coneVertical ? AI_TRIGGER_CONE_VERTICAL : AI_TRIGGER_CONE_FORWARD;
        if ( IsBombClass() )
            return coneVertical ? AI_TRIGGER_CONE_VERTICAL : AI_TRIGGER_NONE;
        if ( !(_weaponFlags & WEAPON_FLAG_PROJECTILE) || IsKamikaze() || IsArtilleryShell() )
            return AI_TRIGGER_NONE;
        return cone ? AI_TRIGGER_CONE_FORWARD : AI_TRIGGER_NONE;
    }
    bool HasAIFireTriggerArea() const
    {
        return GetAIFireTriggerShape() != AI_TRIGGER_NONE;
    }
    // Maximum tilt in degrees of the active forward volume; 0 for the vertical cone or when not set.
    float GetAIFireTriggerMaxInclination() const
    {
        const AIFireTriggerShape shape = GetAIFireTriggerShape();
        return shape == AI_TRIGGER_CONE_FORWARD ? ai_fire_trigger_forward_max_inclination : 0.0f;
    }
    float energy_heli = 0.0;
    float energy_tank = 0.0;
    float energy_flyer = 0.0;
    float energy_robo = 0.0;
    float energy_plane = 0.0;
    float energy_cruiser = 0.0;
    float energy_glider = 0.0;
    float energy_zeppelin = 0.0;
    float energy_ufo = 0.0;
    float energy_car = 0.0;
    float energy_gun = 0.0;
    // OpenNeoUA: applied on top of every class multiplier, so it covers any unit type.
    float energy_all = 1.0f;
    bool energy_heli_defined = false;
    bool energy_tank_defined = false;
    bool energy_flyer_defined = false;
    bool energy_robo_defined = false;
    bool energy_plane_defined = false;
    bool energy_cruiser_defined = false;
    bool energy_glider_defined = false;
    bool energy_zeppelin_defined = false;
    bool energy_ufo_defined = false;
    bool energy_car_defined = false;
    bool energy_gun_defined = false;
    // Vanilla class-specific direct-hit radii. A zero value falls back to the
    // generic weapon radius, matching the original Urban Assault behaviour.
    float radius_heli = 0.0;
    float radius_tank = 0.0;
    float radius_flyer = 0.0;
    float radius_robo = 0.0;
    float mass = 0.0;
    float force = 0.0;
    float airconst = 0.0;
    float maxrot = 0.0;
    float heightStd = 0;
    // radius is direct projectile collision. blast has separate unit/building/sector values.
    // vp_scale never affects any gameplay radius.
    float radius = 0.0;
    // Keep the numeric Weapon default for compatibility/non-collision consumers,
    // while tracking whether the script actually authored radius. With coll_*,
    // this is what distinguishes compound-only from compound + legacy sphere.
    rbcolls coll;
    // OpenNeoUA custom, model = kamikaze only: true XYZ proximity fuse.
    // Zero means physical contact (effective carrier radius + target radius).
    float trigger_radius = 0.0;
    float fire_time_scale = 1.0f; // model=kamikaze/player: one FIRE press latches slowdown; 1.0 disables the sequence
    TAbsoluteOrPercent fire_time_scale_hp_drain; // absolute HP/sec or explicit max-HP percentage/sec; zero/absent disables it
    // Show the carrier Vehicle's fire visual when this Weapon fires. Missing/0 keeps vanilla behavior.
    bool weapon_use_vehicle_fire_state = false;
    // OpenNeoUA custom: 1 plays snd_launch from the shooter's fixed MGUN-style sound pool instead of
    // from the moving projectile, so fast bullets get no Doppler/pan drift. Missing/0 = vanilla.
    bool snd_launch_at_muzzle = false;
    float blast_radius = 0.0;
    float overeof = 0.0;
    float vwr_radius = 0.0;
    float vwr_overeof = 0.0;
    float start_speed = 0.0;
    // OpenNeoUA custom, model = arc_grenade only. The angle is applied once at
    // launch as an absolute elevation above the world horizontal plane. Gravity
    // is then applied every frame by the dedicated Arc Grenade runtime. A missing,
    // zero or invalid gravity uses the engine-standard 9.80665 fallback.
    // The player aims like a mortar: the shell lands where the crosshair meets the
    // terrain, so grenade_arc_angle only picks between the high and the low arc.
    float grenade_arc_angle = 0.0f;
    float grenade_arc_gravity = 0.0f;
    // OpenNeoUA custom: dedicated artillery shell barrage weapon ("model = artillery_shell").
    // All defaults are vanilla-safe: with artillery_shell_barrage_shots <= 0 / no max range,
    // an artillery shell weapon simply never fires.
    enum
    {
        ARTILLERY_SHELL_MODE_BALLISTIC = 0,
        ARTILLERY_SHELL_MODE_VERTICAL_BARRAGE = 1
    };
    int   artillery_shell_mode = ARTILLERY_SHELL_MODE_BALLISTIC; // ballistic arc, or vertical_barrage mortar-style ascent/fall
    int   artillery_shell_fall_delay = 0;           // vertical_barrage only: ms from launch before vertical descent may begin
    std::array<int, 2> artillery_shell_transfer_fade_inout{}; // ms: descent fade-in, ascent fade-out
    float artillery_shell_min_range = 0.0;          // min distance from artillery shell to target zone
    float artillery_shell_max_range = 0.0;          // max distance for manual fire and automatic target search (<=0 = disabled)
    int   artillery_shell_requires_radar = 1;       // 1 = target sector must be visible to the owner faction
    int   artillery_shell_manual_mode_only = 0;     // 1 = disable the auto AI; the artillery shell only fires via manual map-click
    float artillery_shell_barrage_radius = 0.0;     // bombardment zone radius (marker size)
    int   artillery_shell_barrage_shots = 0;        // shells per barrage (<=0 = no barrage)
    int   artillery_shell_barrage_shot_time = 250; // ms between shells in the same barrage
    int   artillery_shell_barrage_cooldown = 10000; // ms cooldown after a barrage ends
    float artillery_shell_arc_height = 2500.0;      // extra ballistic arc height (engine units)
    float artillery_shell_vertical_height = 2500.0; // vertical barrage ascent/descent height (engine units)
    float artillery_shell_speed = 0.0;              // artillery trajectory speed; <=0 keeps the legacy-safe internal timing fallback
    float artillery_shell_vertical_spread_x = 0.0;  // vertical_barrage only: random ascent tilt toward +/- world X, in degrees
    float artillery_shell_vertical_spread_z = 0.0;  // vertical_barrage only: random ascent tilt toward +/- world Z, in degrees
    int   artillery_shell_airburst = 1;             // 1 = explode at the target height; 0 = land on the real terrain height at the shell's own impact point
    std::string artillery_shell_marker_path; // SVG/PNG path relative to Data/Graphics/Map/Markers; empty/invalid/missing = no marker
    NC_STACK_skeleton *wireframe = nullptr;
    IDVList initParams;
    std::vector<TChainFXConfig> chain_fx;

    int RollLifeTime() const;
    int RollLifeTimeNt() const;
    ~TWeapProto();
};

// Parses "r|g|b|a" (0-255 integers, clamped). alphaOptional also accepts "r|g|b"
// with alpha 255. Returns false and leaves *out untouched on any malformed part.
bool ParseVisualTint(const std::string &text, TVisualTint *out, bool alphaOptional = false);
const TVisualTint &GetOwnerWireframeTint(int owner);

// Resolve the authored gameplay class of a runtime unit. Mimics use their
// current disguise prototype; invalid/untyped actors fall back to the legacy
// runtime BACT type where that mapping is unambiguous.
VehicleCombatClass ResolveVehicleCombatClass(const NC_STACK_ypabact *unit);

// True when the vehicle authors at least one fine-grained job_fight<class>.
bool HasSpecificFightJobs(const TVhclProto &proto);

// Building mounts are always driven as guns: any other prototype on them is skipped.
bool IsBuildingGunPrototype(const std::vector<TVhclProto> &vehicles, int id);

// Fine-grained job value for a combat class. A legacy-only vehicle returns
// false so callers keep the historical heli/tank/flyer grouping; a vehicle that
// authors any fine job gets 0 for every fine class it leaves out.
bool TryGetSpecificFightJob(const TVhclProto &proto,
                            VehicleCombatClass targetClass,
                            int *outValue);

// Return only a newly-authored fine-grained energy value. Legacy callers first
// resolve heli/tank/flyer/robo exactly as before, then use this as an override.
bool TryGetSpecificWeaponEnergy(const TWeapProto &proto,
                                VehicleCombatClass targetClass,
                                float *outValue);



struct TBuildingProto
{
    struct TGun
    {
        int32_t VhclID = 0;
        vec3d Pos;
        vec3d Dir;
    };

    int32_t Index = -1;
    bool disable_database = false;  // Hidden from Database and Workshop; still counts for Score.
    uint8_t SecType = 0;            // Active SET sector slot (resolved again on every SET load).
    std::string sector_file;        // OpenNeoUA: external .sector definition (Data/...); empty = vanilla.
    std::string description;
    std::string script_class;
    bool energy_defined = false;
    bool type_icon_defined = false;
    bool production_cost_defined = false;
    bool radar_defined = false;
    int radar = 0;
    int shield = -1;
    uint8_t EnableMask = 0;
    uint8_t ModelID = 0;
    uint8_t Power = 0;
    uint32_t TypeIcon = 0;
    std::string Name;
    float building_time = -1.0f; // Seconds to emerge and become operational; negative keeps vanilla.
    int Energy = 0;
    int production_cost = 0; // OpenNeoUA: displayed Genesis price; 0 keeps vanilla Energy-as-cost
    int64_t upgrade_cost = -1;        // OpenNeoUA: Workshop cost of level 1; -1 = formula from the Score
    bool upgrade_cost_defined = false;
    int max_placements = 0;           // OpenNeoUA: player placements per mission; 0 = no limit
    int GetProductionCost() const
    {
        // Explicit price wins over Energy. Stored as shown in the list,
        // converted to the internal energy scale (display x 100).
        if ( production_cost > 0 )
        {
            const long long internal = (long long)production_cost * 100LL;
            return internal > 2000000000LL ? 2000000000 : (int)internal;
        }
        return Energy;
    }
    // OpenNeoUA custom: render-only target hue/alpha for this building prototype.
    // Neutral by default, so missing tint keeps exact vanilla rendering.
    TVisualTint tint;
    TParticleFXConfig ParticleFX;
    TVhclSound SndFX;
    TVhclSound GenesisFX;
    bool genesis_sound_defined = false;
    bool genesis_effects_defined = false;
    float briefing_size = 0.0f;
    vec3d briefing_xyz;
    std::vector<TGun> Guns;

};

struct TRoboProto
{
    vec3d viewer;
    mat3x3 matrix;
    int field_30 = 0;
    int field_34 = 0;
    float robo_viewer_max_up = 0.0;
    float robo_viewer_max_down = 0.0;
    float robo_viewer_max_side = 0.0;
    std::vector<TRoboGun> guns;
    vec3d dock;
    rbcolls coll;

    TRoboProto()
    {}

    TRoboProto(const TRoboProto &b)
    {
        operator =(b);
    }

    TRoboProto(TRoboProto &&b) noexcept
    {
        viewer = b.viewer;
        matrix = b.matrix;
        field_30 = b.field_30;
        field_34 = b.field_34;
        robo_viewer_max_up = b.robo_viewer_max_up;
        robo_viewer_max_down = b.robo_viewer_max_down;
        robo_viewer_max_side = b.robo_viewer_max_side;
        guns = std::move(b.guns);
        dock = b.dock;
        coll = b.coll;
    }

    TRoboProto &operator=(const TRoboProto &b)
    {
        viewer = b.viewer;
        matrix = b.matrix;
        field_30 = b.field_30;
        field_34 = b.field_34;
        robo_viewer_max_up = b.robo_viewer_max_up;
        robo_viewer_max_down = b.robo_viewer_max_down;
        robo_viewer_max_side = b.robo_viewer_max_side;
        guns = b.guns;
        dock = b.dock;
        coll = b.coll;
        return *this;
    }
};

}

#endif
