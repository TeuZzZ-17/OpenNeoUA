// NC_STACK_ypabact: base class of every unit (vehicle, weapon, gun, host station). The implementation is split
// over ypabact*.cpp.
#ifndef YBACT_H_INCLUDED
#define YBACT_H_INCLUDED

#include <cstdint>
#include <vector>

#include "nucleus/nucleas.h"
#include "system/gfx.h"
#include "nucleus/base.h"
#include "common/listnode.h"
#include "common/types.h"
#include "world/protos.h"
#include "world/collision_shape.h"
#include "game/energy_flow.h"

// !!!! if period is small, then this never happen
inline constexpr double BACT_MIN_ANGLE = 0.0002;

class NC_STACK_ypabact;
class NC_STACK_yparobo;
class NC_STACK_ypamissile;

class NC_STACK_ypaworld;

struct yw_arg129;
struct ypaworld_arg136;
struct ypaworld_arg137;

struct cellArea;

// Shared Arc Grenade fire-control solver. AI call sites use the same function
// for reachability and for the final per-muzzle launch vector.
bool ypabact_TrySolveArcGrenadeDirection(
    const vec3d &launchPos, const vec3d &targetPos,
    const World::TWeapProto &wproto, vec3d *outDirection);

// Player aim of an Arc Grenade. Casts a ray from the
// muzzle along aimDir and finds the launch direction that lands the shell on the
// terrain point it meets. Sky, or a point out of reach, gives the 45 degree
// maximum range along the same heading.
bool ypabact_ComputeArcGrenadeGroundAim(
    NC_STACK_ypabact *bact, const World::TWeapProto &wproto,
    const vec3d &muzzle, const vec3d &aimDir, vec3d *outLaunchDir);





enum EVPROTO_FLAG
{
    EVPROTO_FLAG_ACTIVE = 1,
    EVPROTO_FLAG_SCALE  = 2
};

struct extra_vproto
{
    float scale = 0.0;
    vec3d pos;
    mat3x3 rotate;
    int flags = 0;
    std::unique_ptr<NC_STACK_base::Instance> vp;

    // nullptr drops the shown model.
    void SetVP(NC_STACK_base *bas)
    {
        vp.reset();
        if (bas)
            vp = bas->GenRenderInstance();
    }
};

struct TActiveDebuffState
{
    bool active = false;
    bool allow_on_children = false;
    std::string name;
    std::string description;
    std::string icon;
    World::TAbsoluteOrPercent energy;
    World::TAbsoluteOrPercent energy_per_second;
    double energy_per_second_remainder = 0.0;
    int tick_time = 1000;
    int expire_time = 0;
    int next_tick_time = 0;
    bool stun = false;
    float stun_motion_level = 0.0f;
    bool stun_unit_fire = true;
    int stun_move_phase = 0;
    int stun_next_move_time = 0;
    bool stun_floor_close = false;
    int stun_next_floor_check_time = 0;
    float force_malus = 0.0f;
    float maxrot_malus = 0.0f;
    float shield_malus = 0.0f;
    float mgun_shot_time_malus = 0.0f;
    float shot_time_malus = 0.0f;
    float damage_malus = 0.0f; // outgoing damage
    float regen_malus = 0.0f;  // energy gained from power stations / allied generators
    float snd_pitch_multiplier = 1.0f;
    World::TVisualTint target_tint;
    std::vector<int16_t> vps;
    std::string mesh3ds;
    std::string meshBase;
    float visual_scale = 1.0f;
    World::TVisualTint tint;
    World::TAbsoluteOrPercent random_max_offset;
    World::TVisualTint vp_trail_tint;
    bool has_vp_trail_tint = false;
    World::TDeathSpawnConfig death_spawn;
    TSampleData *snd_sample = nullptr;
    int snd_volume = 120;
    int snd_pitch = 0;
    int32_t source_gid = 0;
    int16_t source_owner = 0;
    // stack_max: layers of the same profile hitting this unit (malus = per-layer value x layers)
    int32_t profile_id = -1;
    int stack_count = 0;
    int stack_max = 0;

    void Clear()
    {
        active = false;
        allow_on_children = false;
        name.clear();
        description.clear();
        icon.clear();
        energy.Clear();
        energy_per_second.Clear();
        energy_per_second_remainder = 0.0;
        tick_time = 1000;
        expire_time = 0;
        next_tick_time = 0;
        stun = false;
        stun_motion_level = 0.0f;
        stun_unit_fire = true;
        stun_move_phase = 0;
        stun_next_move_time = 0;
        stun_floor_close = false;
        stun_next_floor_check_time = 0;
        force_malus = 0.0f;
        maxrot_malus = 0.0f;
        shield_malus = 0.0f;
        mgun_shot_time_malus = 0.0f;
        shot_time_malus = 0.0f;
        damage_malus = 0.0f;
        regen_malus = 0.0f;
        snd_pitch_multiplier = 1.0f;
        target_tint = World::TVisualTint();
        vps.clear();
        mesh3ds.clear();
        meshBase.clear();
        visual_scale = 1.0f;
        tint = World::TVisualTint();
        random_max_offset.Clear();
        vp_trail_tint = World::TVisualTint();
        has_vp_trail_tint = false;
        death_spawn = World::TDeathSpawnConfig();
        snd_sample = nullptr;
        snd_volume = 120;
        snd_pitch = 0;
        source_gid = 0;
        source_owner = 0;
        profile_id = -1;
        stack_count = 0;
        stack_max = 0;
    }
};

// One Buff on a unit, one entry per profile (same rule as Debuffs). Vehicle-born Buffs are
// permanent; anything that applies a Buff later can give it a duration.
struct TActiveBuffState
{
    World::TVehicleBuffConfig config; // profile copy; config.deflect_charges = charges left
    int deflect_max = 0;              // Deflect charges (stacks) when full (save/load, "has Deflect")
    int expire_time = 0;              // 0 = permanent
    int next_recharge_time = 0;       // _clock of the next recharged stack; 0 = not scheduled
};

enum BACT_TGT_TYPE
{
    BACT_TGT_TYPE_NONE = 0,
    BACT_TGT_TYPE_CELL = 1,
    BACT_TGT_TYPE_UNIT = 2,
    BACT_TGT_TYPE_FRMT = 3,
    BACT_TGT_TYPE_DRCT = 4,
    BACT_TGT_TYPE_CELL_IND = 5,
    BACT_TGT_TYPE_UNIT_IND = 6
};

enum BACT_STATUS
{
    BACT_STATUS_NOPE = 0,
    BACT_STATUS_NORMAL = 1,
    BACT_STATUS_DEAD = 2,
    BACT_STATUS_IDLE = 3,
    BACT_STATUS_CREATE = 4,
    BACT_STATUS_BEAM = 5
};

enum BACT_STFLAG
{
    BACT_STFLAG_FIGHT_P     = 1, // Primary target fight
    BACT_STFLAG_FIGHT_S     = 2, // Secondary target fight
    BACT_STFLAG_FORMATION   = 4,
    BACT_STFLAG_PLAYER_ORDER = 8,    // Strategic order awaiting completion
    BACT_STFLAG_DODGE_LEFT  = 0x10,
    BACT_STFLAG_DODGE_RIGHT = 0x20,
    BACT_STFLAG_MOVE        = 0x40,
    BACT_STFLAG_UPWRD       = 0x80,
    BACT_STFLAG_FIRE        = 0x100,
    BACT_STFLAG_LAND        = 0x200,
    BACT_STFLAG_DEATH1      = 0x400,
    BACT_STFLAG_DEATH2      = 0x800,
    //BACT_STFLAG_AKKU        = 0x1000,  //Unused flag
    BACT_STFLAG_APPROACH    = 0x2000,
    BACT_STFLAG_ESCAPE      = 0x4000,
    BACT_STFLAG_XLEFT       = 0x8000,
    BACT_STFLAG_YUP         = 0x10000,
    BACT_STFLAG_BCRASH      = 0x20000,
    BACT_STFLAG_LCRASH      = 0x40000,
    BACT_STFLAG_UNUSE       = 0x80000,
    BACT_STFLAG_SCALE       = 0x100000,
    BACT_STFLAG_SHAKE       = 0x200000,
    BACT_STFLAG_NORENDER    = 0x400000,
    BACT_STFLAG_ISVIEW      = 0x800000,
    BACT_STFLAG_SEFFECT     = 0x1000000,
    BACT_STFLAG_CLEAN       = 0x2000000,
    BACT_STFLAG_WAYPOINT    = 0x4000000,
    BACT_STFLAG_WAYPOINTCCL = 0x8000000,
    BACT_STFLAG_NOMSG       = 0x10000000,
    BACT_STFLAG_DSETTED     = 0x20000000,
    BACT_STFLAG_ATTACK      = 0x40000000
};

enum BACT_OFLAG
{
    BACT_OFLAG_VIEWER     = 1,
    BACT_OFLAG_USERINPT   = 2,
    BACT_OFLAG_EXACTCOLL  = 4,
    BACT_OFLAG_BACTCOLL   = 8,
    BACT_OFLAG_LANDONWAIT = 0x10,
    BACT_OFLAG_EXTRAVIEW  = 0x20,
    BACT_OFLAG_ALWAYSREND = 0x40
};

union BactTarget
{
    NC_STACK_ypabact *pbact = nullptr;
    cellArea *pcell;
};




enum BACT_TYPES
{
    BACT_TYPES_NOPE = 0,
    BACT_TYPES_BACT = 1,
    BACT_TYPES_TANK = 2,
    BACT_TYPES_ROBO = 3,
    BACT_TYPES_MISSLE = 4,
    BACT_TYPES_ZEPP = 5,  //No real class
    BACT_TYPES_FLYER = 6,
    BACT_TYPES_UFO = 7,
    BACT_TYPES_CAR = 8,
    BACT_TYPES_GUN = 9
};

struct newMaster_msg
{
    NC_STACK_ypabact *bact = nullptr;
    World::RefBactList *list = nullptr;
};

struct bact_arg80
{
    vec3d pos;
    int field_C = 0;
};

struct setState_msg
{
    int newStatus = 0;
    int setFlags = 0;
    int unsetFlags = 0;

    setState_msg()
    {
        newStatus = 0;
        setFlags = 0;
        unsetFlags = 0;
    }
};

struct update_msg
{
    int gTime = 0;
    int frameTime = 0;
    TInputState *inpt = nullptr;
    int units_count = 0;
    int user_action = 0;
    int protoID = 0;
    NC_STACK_ypabact *selectBact = nullptr;
    cellArea *target_Sect = nullptr;
    vec3d target_point;
    NC_STACK_ypabact *target_Bact = nullptr;
    int energy = 0;
};

struct setTarget_msg
{
    uint8_t tgt_type = 0;
    uint32_t priority = 0;
    BactTarget tgt = {};
    vec3d tgt_pos;
};

struct bact_arg124
{
    vec2d from;
    vec2d to;
    int16_t steps_cnt = 0;
    int16_t field_12 = 0;
    vec3d waypoints[32];
};

struct bact_arg84
{
    int energy = 0;
    NC_STACK_ypabact *unit = nullptr;
    // Optional persistent owner attribution for delayed damage whose original
    // source actor may no longer be alive when the damage becomes lethal.
    // Zero preserves the legacy behavior of deriving the owner from unit.
    int16_t killerOwner = 0;
    // Fixed contact/environmental damage can opt out of attacker-side damage
    // multipliers while preserving the normal invulnerability/death/net path.
    bool bypassAttackerDamageModifiers = false;
};

struct bact_arg88
{
    vec3d pos1;
};

struct bact_arg94
{
    int field_0 = 0;
    vec3d pos1;
};

struct move_msg
{
    float field_0 = 0.0f;
    vec3d vec;
    int flag = 0;
};

struct bact_arg81
{
    int enrg_type = 0;
    int enrg_sum = 0;
};

struct bact_arg109
{
    int field_0 = 0;
    NC_STACK_ypabact *field_4 = nullptr;
};

struct bact_arg92
{
    vec3d pos;
    int energ1 = 0;
    int energ2 = 0;
    int field_14 = 0;
};

struct bact_hudi
{
    int field_0 = 0;
    int field_4 = 0;
    float field_8 = 0.0f;
    float field_C = 0.0f;
    float field_10 = 0.0f;
    float field_14 = 0.0f;
    NC_STACK_ypabact *field_18 = nullptr;

    bact_hudi()
    {
        field_0 = 0;
        field_4 = 0;
        field_8 = 0.0;
        field_C = 0.0;
        field_10 = 0.0;
        field_14 = 0.0;
        field_18 = nullptr;
    }
};

struct bact_arg105
{
    vec3d field_0;
    float field_C = 0.0f;
    int field_10 = 0;
};

struct bact_arg106
{
    int field_0 = 0;
    vec3d field_4;
    NC_STACK_ypabact *ret_bact = nullptr;
};

struct bact_arg79
{
    vec3d direction;
    vec3d start_point;
    int tgType = 0;
    BactTarget target = {};
    vec3d tgt_pos;
    int weapon = 0;
    int g_time = 0;
    int flags = 0;
    // Optional exact multi-weapon source slot selected before LaunchMissile().
    // -1 keeps the normal runtime resolver; 0..3 pins weapon/weapon_2/_3/_4.
    int weapon_source_slot = -1;
};

// OpenNeoUA custom: internal LaunchMissile() flag.  When the player is in
// first-person/viewer control and holds the handbrake while firing, weapon
// recoil is reduced without touching push_resistance, push or ApplyImpulse().
static const int BACT_ARG79_FLAG_RECOIL_BRAKE_HELD = 0x100;
static const int BACT_ARG79_FLAG_NO_AUTO_TARGETS = 0x200;
static const int BACT_ARG79_FLAG_AI_BALLISTIC_AIM = 0x400;

struct bact_arg75
{
    vec3d pos;
    BactTarget target = {};
    int prio = 0;
    float fperiod = 0.0f;
    int g_time = 0;
};

struct bact_arg110
{
    int tgType = 0;
    int priority = 0;
};

struct bact_arg86
{
    int field_one = 0;
    int field_two = 0;
};

struct bact_arg101
{
    vec3d pos;
    int unkn = 0;
    float radius = 0.0f;
    // Optional weapon selected by the AI before CheckFireAI(). -1 preserves
    // the legacy primary-weapon fallback for call sites that do not set it.
    int weapon = -1;
    // Exact world-space muzzle origin when the AI call site knows it. Arc
    // Grenade reachability falls back to the unit fire point when unavailable.
    vec3d launch_pos;
    bool has_launch_pos = false;
    // Optional unit target of a unit query (unkn 2). Aerial forward volumes
    // tilt down only toward ground targets; nullptr keeps the unit-target rules.
    NC_STACK_ypabact *target = nullptr;
    // Output of the AI fire volume test: the enemy inside the volume that made the
    // weapon fire when it is not the current target (nullptr otherwise).
    NC_STACK_ypabact *fire_trigger_area_target = nullptr;
};

// Shared world-space acquisition volume. The vertical cone stays vertical; forward shapes
// follow the muzzle axes. The local X interval covers all authored fire_x slots.
struct TFireTriggerArea
{
    World::TWeapProto::AIFireTriggerShape shape = World::TWeapProto::AI_TRIGGER_CONE_VERTICAL;
    vec3d top;          // fire point on the unit centre line (local X = 0)
    vec3d right;
    vec3d up;          // second cross-section axis; horizontal heading for the vertical cone
    vec3d forward;     // finite depth axis; world-down for the vertical cone
    float minX = 0.0f;  // extents along right: projectile X span plus half width
    float maxX = 0.0f;
    float depth = 0.0f;
    float deadZone = 0.0f;
    double coneX = 0.0; // tangents of the half angles
    double coneY = 0.0;
    bool bothWays = false; // vertical cone also reaches upward (vertical_bomb)
    bool IsVertical() const
    {
        return shape == World::TWeapProto::AI_TRIGGER_CONE_VERTICAL;
    }
};

struct bact_arg83
{
    int energ = 0;
    vec3d pos;
    vec3d pos2;
    float force = 0.0f;
    float mass = 0.0f;
};

struct TBactAttacker
{
	int type = 0; // primary / secondary
	NC_STACK_ypabact *attacker = nullptr;

    TBactAttacker(int t = 0, NC_STACK_ypabact *bact = nullptr)
    : type(t), attacker(bact) {};

    inline bool operator==(const TBactAttacker &b)
    {
        if (type != b.type)
            return false;

        if (attacker != b.attacker)
            return false;
        return true;
    }
};


class NC_STACK_ypabact: public NC_STACK_nucleus
{
public:
    static constexpr double GenesisScaleBase = 0.1;
    static constexpr double GenesisScaleCurve = 0.9;
    // Genesis starts at 10% of the normal size and the scale below which the Genesis
    // spin stops speeding up (about where the vanilla curve began).
    static constexpr double GenesisMinScale = 0.1;
    static constexpr double GenesisSpinMinScale = 0.2;
    // Genesis scale-in: the vanilla curve stretched from GenesisMinScale when Genesis
    // starts (`total` ms) to its 1.1 peak, which collision placement expects.
    static double GenesisScale(int remaining, int total)
    {
        auto curve = [](double ms) { return GenesisScaleCurve / (ms / 1000.0 + GenesisScaleCurve) + GenesisScaleBase; };
        const double peak = curve(0.0);
        const double start = curve(total > remaining ? total : remaining);
        if ( peak - start < 1e-9 )
            return peak;
        const double scale = GenesisMinScale + (peak - GenesisMinScale) * (curve(remaining) - start) / (peak - start);
        return scale < GenesisMinScale ? GenesisMinScale : (scale > peak ? peak : scale);
    }
    enum TA
    {
        TA_CANCEL,
        TA_MOVE,
        TA_FIGHT,
        TA_IGNORE
    };
public:
    size_t Init(IDVList &stak) override;
    size_t Deinit() override;
    virtual size_t SetParameters(IDVList &stak);
    virtual void Update(update_msg *arg);
    virtual void Render(baseRender_msg *arg);
    virtual void SetTarget(setTarget_msg *arg);
    virtual void AI_layer1(update_msg *arg);
    virtual void AI_layer2(update_msg *arg);
    virtual void AI_layer3(update_msg *arg);
    virtual void User_layer(update_msg *arg);
    virtual void AddSubject(NC_STACK_ypabact *kid);
    virtual void SetNewMaster(newMaster_msg *arg);
    virtual void Move(move_msg *arg);
    virtual void FightWithBact(bact_arg75 *arg);
    virtual void FightWithSect(bact_arg75 *arg);
    bool ApplyUnifiedAICombatDistance(float distance, bool *startedRetreat = nullptr);
    virtual void Die();
    virtual void SetState(setState_msg *arg);
    virtual size_t LaunchMissile(bact_arg79 *arg);
    virtual size_t SetPosition(bact_arg80 *arg);
    virtual void GetSummary(bact_arg81 *arg);
    virtual void EnergyInteract(update_msg *arg);
    // Regen/Drain (game/energy_flow.h), rates in HP per second. GetPowerFlow = power stations
    // and mobile generators; GetEnergyFlow = every continuous source, for icon and particles.
    virtual EnergyFlow::Rates GetPowerFlow();
    EnergyFlow::Rates GetEnergyFlow();
    virtual bool IsEnergyFlowFull(float lossPerSecond) const;
    bool EnergyFlowDamageReaches();
    void MarkEnergyGain(float hpPerSecond); // instant refills (plasma)
    void MarkEnergyLoss(float hpPerSecond); // zones that damage while standing in them
    static bool EnergyFlowDynamicEnabled();
    virtual void BeforeSoundCarrierUpdate();
    void ClearPlayerSprintPitchExtra();
    void UpdateCarrierSpawn(update_msg *arg);
    bool CanUseCarrierSpawn();
    bool GetCarrierSpawnCountdown(float &progress, bool &waiting);
    void UpdateRadialShot(update_msg *arg);
    // OpenNeoUA Orbiter: keep guardian projectiles alive around this unit and
    // send them against an enemy unit this unit attacks (or, as player, hits), or
    // against the nearest enemy within orbiter_trigger_radius.
    void UpdateOrbiters(update_msg *arg);
    void EngageOrbiters(NC_STACK_ypabact *enemy);
    // Live enemy unit, horizontal distance; nullptr = none. With rank, the lowest
    // rank wins and distance breaks ties.
    NC_STACK_ypabact *FindNearestEnemy(float radius, int (*rank)(NC_STACK_ypabact *self, NC_STACK_ypabact *unit) = nullptr);
    // Render-only alpha multiplier (1 = opaque). Used by appearing orbiters.
    virtual float GetRenderFadeAlpha() const { return 1.0f; }
    void UpdateArtilleryShell(update_msg *arg); // OpenNeoUA custom: radar-guided artillery shell barrage AI
    bool StartArtilleryShellBarrage(const vec3d &targetCenter); // OpenNeoUA custom: begin a barrage at a point
    bool CanManualArtilleryShell(const vec3d &targetPos, int *outWeaponId, bool *outReadyNow = nullptr); // OpenNeoUA custom: manual-call validity (+ ready-now flag)
    void QueueManualArtilleryShell(const vec3d &targetPos); // OpenNeoUA custom: queue a manual strike during cooldown
    bool IsArtilleryShellPlatform(); // OpenNeoUA custom: true if any weapon slot is an artillery shell (blocks first-person entry)
    bool IsManualArtilleryShellPlatform(); // OpenNeoUA custom: artillery shell platform that opted into manual map-click control
    float GetArtilleryShellBarrageRadius(); // OpenNeoUA custom: bombardment zone radius of this unit's artillery shell (0 if none)
    std::string GetArtilleryShellMarkerPath(); // OpenNeoUA custom: SVG marker path authored by the artillery weapon
    float GetArtilleryShellReadinessRatio(); // OpenNeoUA custom: 0..1 cooldown readiness for UI bars
    void UpdateKamikaze(update_msg *arg, const vec3d *oldPosition = nullptr);
    bool GetKamikazeFireTimeScale(float *outScale, float *outHpDrainPerSecond);
    bool TriggerKamikazeDetonation(NC_STACK_ypabact *directHit);
    bool ApplyKamikazeRammingGuidance();
    bool GetKamikazeDebugSphere(float *outRadius);
    bool GetAIFireTriggerArea(const World::TWeapProto &wproto, TFireTriggerArea *out,
                             const vec3d *aimPos = nullptr, bool groundTarget = false); // false when no compatible AI fire volume is configured
    bool CheckAIFireTriggerArea(const World::TWeapProto &wproto, bact_arg101 *arg, size_t *outFire); // OpenNeoUA custom: false = no fire trigger area, legacy fire test applies
    bool ApplyAiMaxAltitudeAboveGround();
    bool HasVerticalPursuitTarget();
    bool GetBomberAltitudeAim(vec3d *outPos = nullptr); // OpenNeoUA custom: point an AI bomber aircraft flies above (game.ai_bomber_extra_altitude)
    void ApplyBomberAltitude();
    float GetAiGroundClearance(); // OpenNeoUA custom: distance kept above the surface below; _height unless a bomber is closing on its target
    // OpenNeoUA custom: continuous laser beam ("model = laser"). UpdateLaser drives the
    // static tick damage, beam state and serialized snd_normal playback each frame;
    // the firing paths only register a per-frame request via RequestLaserFire().
    void UpdateLaser(update_msg *arg);
    void RequestLaserFire(int weaponId, bact_arg79 *arg, int sourceSlot = 0);
    void StopLaser(); // disconnect: reset tick state, stop active snd_normal/snd_hit, hide beam
    // Default state of the per-unit OpenNeoUA feature fields (constructor, Init and Renew share it).
    void ResetFeatureRuntimeState();
    void UpdateDamageFX(update_msg *arg);
    const World::TParticleFXConfig *GetParticleFXConfig() const;
    void UpdateParticleFX(update_msg *arg);
    void UpdateEnergyStatusFX(update_msg *arg);
    float GetPushResistanceMultiplier() const;
    bool CanReceiveConfiguredPush() const;
    void QueueConfiguredPush(const vec3d &dir, float distance);
    void ApplyConfiguredPush(const vec3d &dir, float intensity);
    bool ApplyConfiguredAirImpulse(const vec3d &dir, float distance);
    mat3x3 GetConfiguredAirPushVisualRotation() const;
    void ApplyRecoil(const vec3d &dir, float recoil); // OpenNeoUA: physical Weapon recoil engine
    void UpdateConfiguredPush(update_msg *arg);
    void UpdateRecoilPush(update_msg *arg);      // integrate Weapon recoil push; render envelope is clock-driven
    void ApplyDebuff(World::TWeaponDebuffConfig &debuff, NC_STACK_ypabact *source, int16_t sourceOwner = 0);
    void InheritActiveDebuffFromParent(NC_STACK_ypabact *parent);
    // Every Buff of the parent also covers its children (mounted guns/modules, spawned and produced units).
    void InheritActiveBuffFromParent(NC_STACK_ypabact *parent);
    // Children get the parent's Buffs and Debuffs: the one call used wherever a child is attached or born.
    void InheritActiveStatusFromParent(NC_STACK_ypabact *parent)
    {
        InheritActiveBuffFromParent(parent);
        InheritActiveDebuffFromParent(parent);
    }
    void InheritSpawnOrders(NC_STACK_ypabact *parent);
    void UpdateActiveDebuff(update_msg *arg);
    void ClearActiveDebuff();
    void RebuildActiveDebuffAggregate();
    void ResetDebuffState() { _active_debuff.Clear(); _debuff_list.clear(); _debuff_sound_owner = -1; }
    bool IsActiveDebuffStunning(bool requireMovementLevel = true) const;
    bool IsActiveDebuffStunFireBlocked() const;
    float GetActiveDebuffStunTraction(float currentTraction, bool supportsReverse) const;
    void RunAIWithActiveDebuffStun(update_msg *arg);
    void UpdateActiveDebuffStunMoveIntent();
    void UpdateActiveDebuffStunFire(update_msg *arg);
    virtual void ApplyImpulse(bact_arg83 *arg);
    virtual void ModifyEnergy(bact_arg84 *arg);
    bool IsInvulnerableToDamage() const;
    // Buffs: _buff_list holds every Buff of the unit (one entry per profile, they never
    // replace each other). _buff is the combined view (total Deflect charges, any
    // invisible/invulnerable) rebuilt by RebuildActiveBuffAggregate(); never write it directly.
    void ApplyBuff(const World::TVehicleBuffConfig &buff, int duration = 0);
    void UpdateActiveBuff(update_msg *arg);
    void ApplyBirthBuffs(int owner);
    float GetDodgeChance() const { return std::clamp(_dodgeChance + _buff.dodge_chance, 0.0f, 1.0f); }
    float _dodgeChance = 0.0f;
    bool _birthBuffsApplied = false;
    void RebuildActiveBuffAggregate();
    void ResetBuffState() { _buff = World::TVehicleBuffConfig(); _buff_list.clear(); _buff_deflect_charges_max = 0; _dodgeChance = 0.0f; _birthBuffsApplied = false; }
    void SetBuffDeflectChargesRemaining(int remaining);
    // A Buff entry shows its icon and glow while something it provides is working: Deflect
    // with charges, invisibility while cloaked, invulnerability; a Buff with only a look is always on.
    bool IsBuffEntryActive(const TActiveBuffState &entry) const
    {
        const World::TVehicleBuffConfig &config = entry.config;
        if ( entry.deflect_max > 0 || config.invisible || config.invulnerable )
        {
            return config.deflect_charges > 0 ||
                   (config.invisible && _invisibleUnrevealed) ||
                   config.invulnerable;
        }

        return !config.name.empty() || !config.icon.empty() || config.glow_intensity > 0.0f;
    }
    bool HasActiveBuff() const
    {
        for ( const TActiveBuffState &entry : _buff_list )
        {
            if ( IsBuffEntryActive(entry) )
                return true;
        }

        return false;
    }
    bool HasDeflectBuff() const { return _buff.valid && _buff.deflect_charges > 0; }
    int GetBuffDeflectChargesRemaining() const { return _buff.deflect_charges; }
    bool CanBuffDeflectEnergy(int energy) const
    {
        return _buff.deflect_max_energy <= 0 || energy <= _buff.deflect_max_energy;
    }
    float GetBuffDeflectEndEnergyMultiplier() const
    {
        const float reduction = std::max(0.0f, std::min(_buff.deflect_end_energy_reduction, 1.0f));
        return 1.0f - reduction;
    }
    bool ConsumeBuffDeflectCharge();
    // Overload: the Deflect in use loses all its charges. all = true (laser) breaks every Deflect.
    void ClearBuffDeflectCharges(bool all = false);
    void SpawnBuffDeflectVisual(const vec3d &pos, const mat3x3 &rot);
    int GetEffectiveShotTime(int baseShotTime, bool minigun = false) const;
    void RegisterProgressiveWeaponFireRequest(int weaponId);
    void UpdateProgressiveWeaponFireRate(update_msg *arg);
    int GetProgressiveWeaponShotTime(const World::TWeapProto &proto, int fallbackShotTime);
    const std::string &GetProgressiveWeaponOverheatIcon();
    void ResetProgressiveWeaponFireRate();
    void PrepareSuicideControlHandoff();
    void ArmSuicideHandoffFireRelease() { _suicide_handoff_wait_fire_release = true; }
    float GetEffectiveOutgoingDamageMultiplier() const;
    int GetEffectiveOutgoingEnergy(int baseDamage) const;
    int UpgradedInterval(int ms) const; // Workshop attack speed on intervals outside GetEffectiveShotTime
    float GetEffectiveShield() const;
    float GetEffectiveShieldWithAdditionalMalus(float additionalMalus) const;
    float CalcShieldedActionEnergyCost(float rawCost) const;
    static float ReadPowerStationEnergyMultiplier();
    static int32_t GetEnergyDrainIntervalMs(Common::Ini::Key &key);
    int CalcShieldedCustomDamage(int rawDamage) const;
    virtual bool ypabact_func85(vec3d *arg);
    virtual size_t CrashOrLand(bact_arg86 *arg);
    void MaintainIdleGroundSupport(int frameTime);
    virtual size_t CollisionWithBact(int arg);
    bool CanRecoverPlasmaEnergyFrom(const NC_STACK_ypabact *source) const;
    bool CanCreditPlasmaCurrencyFrom(const NC_STACK_ypabact *source) const;
    bool CanCollectPlasmaFrom(const NC_STACK_ypabact *source) const;
    bool CollectPlasmaFrom(NC_STACK_ypabact *source);
    void HandleUnitCollisionContact(NC_STACK_ypabact *other, int frameTime);
    virtual void Recoil(bact_arg88 *arg);
    virtual void ypabact_func89(IDVPair *arg);
    virtual NC_STACK_ypabact *GetSectorTarget(Common::Point CellId, bool requireFresh = false) const;
    virtual void GetBestSectorPart(vec3d *arg);
    virtual void GetForcesRatio(bact_arg92 *arg);
    virtual void ypabact_func93(IDVPair *arg);
    virtual void GetFormationPosition(bact_arg94 *arg);
    virtual void ypabact_func95(IDVPair *arg);
    virtual void Renew();
    virtual void HandBrake(update_msg *arg);
    float GetHandBrakePower() const;
    void UpdateHandBrakeInput(bool pressed);
    void ReleaseHandBrake();
    void SmoothStabilizeUpright(float frameTime);
    virtual void ypabact_func98(IDVPair *arg);
    virtual void CreationTimeUpdate(update_msg *arg);
    void PlaceGenesisAboveTerrain();
    bool IgnoresGenesisHostCollision(const NC_STACK_ypabact *other) const;
    // True when both actors belong to the same mounted Unit Gun family: carrier and
    // its attached Gun/module, or two Guns/modules of the same carrier.
    bool IsMountedFamilyWith(const NC_STACK_ypabact *other) const;
    void UpdateGenesisHostExit();
    virtual size_t IsDestroyed();
    virtual size_t CheckFireAI(bact_arg101 *arg);
    virtual void MarkSectorsForView();
    virtual void ypabact_func103(IDVPair *arg);
    virtual void StuckFree(update_msg *arg);
    virtual size_t FireMinigun(bact_arg105 *arg);
    virtual size_t UserTargeting(bact_arg106 *arg);
    virtual void HandleVisChildrens(int *arg);
    virtual bool GetFightMotivation(float *arg);
    virtual void ReorganizeGroup(bact_arg109 *arg);
    virtual size_t TargetAssess(bact_arg110 *arg);
    virtual bool TestTargetSector(const NC_STACK_ypabact *) const { return true; };
    virtual void BeamingTimeUpdate(update_msg *arg);
    virtual void StartDestFXByType(uint8_t arg);
    virtual void CorrectPositionOnLand();
    virtual void CorrectPositionInLevelBox(void *);
    virtual void NetUpdate(update_msg *arg);
    virtual void ypabact_func117(update_msg *arg);
    virtual void Release();
    virtual size_t SetStateInternal(setState_msg *arg);
    virtual void ChangeSectorEnergy(yw_arg129 *arg);
    virtual void DeadTimeUpdate(update_msg *arg);
    int GetPlasmaDurationMs() const; // OpenNeoUA: vanilla plasma lifetime scaled only in single-player
    NC_STACK_ypabact *FindDeathPlasmaCollector(float radius) const;
    void UpdateDeathPlasmaMagnet(int frameTime); // OpenNeoUA: death-plasma attraction toward the nearest eligible collector
    virtual void ypabact_func122(update_msg *arg);
    virtual void ypabact_func123(update_msg *arg);
    virtual size_t PathFinder(bact_arg124 *arg);
    virtual size_t SetPath(bact_arg124 *arg);

    virtual bool IsHidden() const;
    virtual bool IsHiddenFor(uint8_t owner) const;
    bool ShouldHideFromStrategicUI() const;
    // Vehicle or Host Station module with unit_gun_show_ui: a target of its
    // own for the player (cursor, life bar, lock, attack orders, TAB).
    bool IsExposedModule() const;
    bool ShouldHideFromTargetUI() const { return ShouldHideFromStrategicUI() && !IsExposedModule(); }

    // OpenNeoUA Buff invisibility: stealth-until-first-attack.
    // IsInvisibleUnrevealed()  -> true while the unit is still cloaked (no render,
    //                             radar/map/UI, sound, decoration FX, AI targeting).
    // CanBeSeenByAIOrRadar()   -> shared AI filter for stealth, Spectator and New Debug F9.
    // RevealInvisibleOnAttack()-> permanently reveals this unit (and, for attached
    //                             unit-gun/dummy children, their carrier) the moment it
    //                             performs a real attack. No-op once revealed/normal.
    bool IsInvisibleUnrevealed() const { return _invisibleUnrevealed; }
    // Vehicle proto that drives behaviour, HUD and saves: the copied proto while a
    // model = mimic unit is disguised, otherwise the unit's own _vehicleID.
    uint8_t GetRuntimeVehicleID() const { return _mimic_disguise_vehicleID ? _mimic_disguise_vehicleID : _vehicleID; }
    bool IsIgnoredByAI() const;
    bool CanBeSeenByAIOrRadar() const { return !_invisibleUnrevealed && !IsIgnoredByAI(); }
    void RevealInvisibleOnAttack();
    bool IsCockpitCameraAvailable() const;
    bool IsCockpitCameraActive() const;
    bool IsPlayerFirstPersonCameraActive() const;
    vec3d GetBodyPosition() const;
    vec3d GetCockpitCameraPosition() const;
    vec3d GetCockpitCameraViewPosition() const;
    virtual float GetPlayerViewZoom() const { return 1.0f; }
    bool IsAlternativeViewAvailable();
    bool IsAlternativeViewActive() const { return _alternativeViewActive; }
    bool UsesDownwardAlternativeView();
    bool SetAlternativeViewActive(bool active);
    void ResetAlternativeView();
    vec3d GetAlternativeViewAimDirection() const;
    mat3x3 GetAlternativeViewRotation();
    bool HasMinigun() const;
    bool HasDirectFireLineOfSight(const vec3d &from, const vec3d &to) const;
    float ComputeAIEffectiveFireRange(const World::TWeapProto *w) const;
    bool IsPlayerTimeOwner() const;
    bool UsesDebugRealtime() const;
    int GetDebugFrameTime(int worldFrameTime) const;
    float GetMinigunRange() const;
    bool UsesVehicleMinigunTiming() const { return !_mgun_set && _mgun_shot_time > 0; }
    int GetMinigunShotTime(int frameDeltaMs) const;
    float GetRecoilForwardControlScale(const vec3d &forwardDir) const;
    // Energy shown by the HUD: per shot with mgun_energy, otherwise the vanilla gun_power.
    float GetMinigunEnergy() const { return _mgun_energy_set ? _mgun_energy : _gun_power; }
    float GetMinigunAngle() const { return _mgun_angle_set ? _mgun_angle : _gun_angle; }

    NC_STACK_ypabact();
    ~NC_STACK_ypabact() override;

    const std::string ClassName() const override {
        return __ClassName;
    };

    enum BACT_ATT
    {
        BACT_ATT_WORLD = 0x80001001,
        BACT_ATT_PTRANSFORM = 0x80001002,
        BACT_ATT_VIEWER = 0x80001004,       // bool
        BACT_ATT_INPUTTING = 0x80001005,    // bool
        BACT_ATT_EXACTCOLL = 0x80001006,    // bool
        BACT_ATT_BACTCOLL = 0x80001007,     // bool
        BACT_ATT_ATTACKLIST = 0x80001008,
        BACT_ATT_AIRCONST = 0x80001009,
        BACT_ATT_LANDINGONWAIT = 0x8000100A, // bool
        BACT_ATT_YOURLS = 0x8000100B,
        BACT_ATT_VISPROT = 0x8000100C,
        BACT_ATT_AGGRESSION = 0x8000100D,
        BACT_ATT_COLLNODES = 0x8000100E,
        //BACT_ATT_VPTRANSFORM = 0x8000100F,
        BACT_ATT_EXTRAVIEWER = 0x80001010,  // bool
        BACT_ATT_P_ATTACKNODE = 0x80001011,
        BACT_ATT_S_ATTACKNODE = 0x80001012,
        BACT_ATT_ALWAYSRENDER = 0x80001013  // bool
    };

    virtual void setBACT_viewer(bool);
    virtual void setBACT_inputting(bool);
    virtual void setBACT_exactCollisions(bool);
    virtual void setBACT_bactCollisions(bool);
    virtual void setBACT_airconst(int);
    virtual void setBACT_landingOnWait(bool);
    virtual void setBACT_yourLastSeconds(int);
    virtual void SetVP(NC_STACK_base *vp);

    // OpenNeoUA follow_carcass: clears the fragment/wreck trajectory binding on
    // both ends so a removed unit never leaves a dangling pointer behind.
    void ClearCarcassLink();
    virtual void setBACT_aggression(int);
    virtual void setBACT_extraViewer(bool);
    virtual void setBACT_alwaysRender(bool);

    NC_STACK_ypabact * GetEnemyCandidateInSector(const cellArea &cell, float *radius, char *job, std::pair<int, int> *spreadLoad, bool requireFresh, bool spreadAttacks, int *priorityTier) const;
    NC_STACK_ypabact *FindDebuffRetarget(NC_STACK_ypabact *current);

    virtual NC_STACK_ypaworld *getBACT_pWorld()
    { return _world; }
    const NC_STACK_ypaworld *getBACT_pWorld() const
    { return _world; }

    int GetCurrentWeaponId();
    int GetHUDWeaponId(); // UI-only fallback: shows mounted Kamikaze payload without making it fireable/selectable.
    int GetCurrentWeaponProjectileCount();
    void GetCurrentWeaponProjectileCountRange(int *outMin, int *outMax);
    bool RequestHomingTargetCycle();
    bool CycleControlledWeapon();
    static constexpr float USER_GROUND_AIM_MIN = -0.3f;
    static constexpr float USER_GROUND_AIM_MAX = 0.8f;
    vec3d GetUserWeaponAimDirection() const;
    void GetPrimaryWeaponElevationLimits(double *minPitch, double *maxPitch, bool applyScope = true) const;
    virtual bool IsPrimaryWeaponElevationAllowed(const vec3d &direction, bool useNativeLimits = false) const;
    bool IsPlayerPrimaryWeaponElevationAllowed() const;
    bool IsPlayerPrimaryWeaponBlockedByAntiAir(const World::TWeapProto *weaponOverride = nullptr) const;

    virtual TF::TForm3D *getBACT_pTransform()
    { return &_tForm; }

    virtual bool getBACT_viewer() const
    { return (_oflags & BACT_OFLAG_VIEWER) != 0; }

    virtual bool getBACT_inputting() const
    { return (_oflags & BACT_OFLAG_USERINPT) != 0; }

    bool CollisionsDisabled() const { return _disableCollision; }
    bool _disableCollision = false;
    // Copied from the Vehicle proto: 0 = vanilla, 1 = no creation or death genesis, 2 = no death genesis only.
    uint8_t _disable_genesis = 0;
    bool _air_dead = false;
    float _vertical_force_mult = 1.0f;
    float GetVerticalForceMult() const
    {
        if (!std::isfinite(_vertical_force_mult) || _vertical_force_mult <= 0.0f)
            return 1.0f;
        return _vertical_force_mult > 5.0f ? 5.0f : _vertical_force_mult;
    }
    bool DisableCreationGenesis() const
    {
        return _disable_genesis == World::TVhclProto::DISABLE_GENESIS_ALL ||
               _disable_genesis == World::TVhclProto::DISABLE_GENESIS_AT_BIRTH;
    }
    bool DisableDeathGenesis() const
    {
        return _disable_genesis == World::TVhclProto::DISABLE_GENESIS_ALL ||
               _disable_genesis == World::TVhclProto::DISABLE_GENESIS_AT_DEATH;
    }
    float _building_time = -1.0f;
    int GetCreationTime(int vanillaTime) const
    {
        if (!std::isfinite(_building_time) || _building_time < 0.0f || _building_time > 100.0f)
            return vanillaTime;
        if (DisableCreationGenesis()) return 0;
        return (int)std::lround(_building_time * 1000.0f);
    }
    void TraceWorldCollision(ypaworld_arg136 *query, bool exact = false);
    void QueryWorldCollisions(ypaworld_arg137 *query);

    virtual bool getBACT_exactCollisions() const
    { return !CollisionsDisabled() && (_oflags & BACT_OFLAG_EXACTCOLL) != 0; }

    virtual bool getBACT_bactCollisions() const
    { return !CollisionsDisabled() && (_oflags & BACT_OFLAG_BACTCOLL) != 0; }

    virtual bool getBACT_landingOnWait() const
    { return (_oflags & BACT_OFLAG_LANDONWAIT) != 0; }

    virtual int getBACT_yourLastSeconds() const
    { return _yls_time; }

    virtual NC_STACK_base *GetVP()
    {
        if (_current_vp)
            return _current_vp->Bas;

        return nullptr;
    }

    // OpenNeoUA custom: returns the active render-only projectile motion offset
    // and local rotation delta. Chaos takes priority over Spiral when both are
    // configured. Attached visual effects reuse this exact transform without
    // touching gameplay position or collision.
    bool GetProjectileVisualMotionDelta(vec3d *worldOffset, mat3x3 *renderRotationDelta) const;
    void FreezeProjectileVisualMotion();
    void ResetProjectileVisualMotionFreeze();

    virtual int getBACT_aggression() const
    { return _aggr; }

    virtual World::rbcolls *getBACT_collNodes()
    { return _collNodes.roboColls.empty() ? nullptr : &_collNodes; } // OpenNeoUA: universal compound spheres

    bool HasManualCompoundCollision() const
    {
        // Robo/Host Station keeps its dedicated vanilla robo_coll_* volume set.
        // The yparobo override does not expose the base vehicle _collNodes.
        return _bact_type != BACT_TYPES_ROBO &&
               _manualCompoundCollision && !_collNodes.roboColls.empty();
    }

    bool UsesLegacyRadiusCollision() const
    { return !HasManualCompoundCollision(); }

    struct TCollisionSphereWorld
    {
        vec3d center;
        float radius = 0.0f;
        bool legacy = false;
    };

    void ApplyCompoundCollision(const World::rbcolls &coll);
    void GetCollisionSpheres(std::vector<TCollisionSphereWorld> &out,
                             const vec3d &position, const mat3x3 &rotation,
                             bool useViewerSemantics = false, bool applyBodyMotion = true);

    virtual float getBACT_collPadding() const
    { return 0.0f; }

    float GetCollisionBroadRadius();

    bool GetUnitCollisionContact(NC_STACK_ypabact *other, vec3d *selfCenter,
                                 vec3d *otherCenter, float *penetration);
    bool ResolveGenesisCompoundOverlap(int frameTime);
    bool HasCollisionShape() const { return _collisionShape && _collisionShape->impl; }
    void SyncActiveCollisionShape();
    std::shared_ptr<Collision::Shape> _collisionShape;
    std::shared_ptr<Collision::Shape> _collisionShapeNormal;
    std::shared_ptr<Collision::Shape> _collisionShapeWait;
    int _shapeCollisionDamageStamp = -1;
    int _shapeCollisionResponseStamp = -1;
    void ResolveShapeMovement(const vec3d &oldPosition, const mat3x3 &oldRotation, int frameTime = 0);
    void GetShapeWorldContact(ypaworld_arg137 *contacts);
    virtual void HandleShapeWorldCollision(const Collision::Contact &contact);
    virtual size_t HandleShapeUnitContact(const Collision::Contact &contact, int frameTime);

    virtual bool getBACT_extraViewer() const
    { return (_oflags & BACT_OFLAG_EXTRAVIEW) != 0; }

    virtual bool getBACT_alwaysRender() const
    { return (_oflags & BACT_OFLAG_ALWAYSREND) != 0; }


    void ChangeEscapeFlag(bool escape);

    virtual bool IsGroundUnit() const { return false; };
    virtual bool IsGroundUnstuckActive() const { return false; };
    virtual void UpdateGroundVisualPose(float dtime) {}
    mat3x3 GetGroundVisualRotation() const;

    bool IsNeedsWaypoints() const;
    bool IsAnyKidWithoutSecondUnitTarget() const;

    void sub_4843BC(NC_STACK_ypabact *bact2, int a3);
    void sub_493480(NC_STACK_ypabact *bact2, int mode);
    void StartDestFX(const World::DestFX &fx, const vec3d *impactPos = nullptr,
                     const mat3x3 *impactRot = nullptr, bool randomRotation = false,
                     const World::TChainFXConfig &chain = {});
    bool StartChainFXByTrigger(uint8_t trigger, const ypaworld_arg136 *worldHit = nullptr,
                               const std::vector<World::TChainFXConfig> *fxOverride = nullptr,
                               const vec3d *impactPos = nullptr, const mat3x3 *impactRot = nullptr,
                               const vec3d *visualContact = nullptr);

    void DoTargetWaypoint();
    void FixSectorFall();
    void FixBeyondTheWorld();
    void CleanAttackersTarget();
    void SetUnitGuns(const std::vector<World::TRoboGun> &guns);
    virtual void UpdateUnitGuns(update_msg *arg);
    void CleanupUnitGuns(bool releaseGuns, bool parentDying = false);
    void ClearUnitGunPointer(NC_STACK_ypabact *gun);
    float ComputeAutoOvereof();
    void EnableAutoOvereof(float base);
    void UpdateAutoOvereof(int frameTime);
    NC_STACK_ypabact *SelectProtectiveUnitGun(NC_STACK_ypabact *attacker);
    // True for a gun/module mounted on the Host Station `host`.
    bool IsRoboGunOf(const NC_STACK_ypabact *host) const;

    void DeleteAttacker(NC_STACK_ypabact *bact, int tgtType);
    void AddAttacker(NC_STACK_ypabact *bact, int tgtType);

    void CopyTargetOf(NC_STACK_ypabact *commander);
    bool HasActivePlayerOrder() const;

    bool IsParentMyRobo() const;

    // Support role (ypabact_ai_support.cpp): job_support > 0 with a live mobile power
    // generator, owned by an AI Host Station. It escorts allied squads on own land.
    NC_STACK_ypabact *GetLiveSupportGenerator();
    bool IsActiveSupportUnit();
    void UpdateSupportAI();
    bool SupportAllowsEnemyTarget(NC_STACK_ypabact *enemy);

    void CopyWaypointsStuff(NC_STACK_ypabact *bact);

    World::RefBactList &GetKidList() { return _kidList; }

    // static methods for return correspond for reflist  kid ref node
    static World::RefBactList::Node& GetCellRefNode(NC_STACK_ypabact *&bact)
    {
        return bact->_cellRef;
    }

    static World::RefBactList::Node& GetKidRefNode(NC_STACK_ypabact *&bact)
    {
        return bact->_kidRef;
    }

protected:
    void SetKidsPath(int beginWp);

    //Data
public:
    static constexpr const char * __ClassName = "ypabact.class";
public:

    World::RefBactList::Node _cellRef;

    Common::Point _cellId;
    cellArea *_pSector = nullptr;

    vec2d _wrldSize;

    Common::Point _wrldSectors;

    int _bact_type = 0;
    uint32_t _gid = 0; // global bact id
    uint8_t _vehicleID = 0; // vehicle id, from scr files
    std::shared_ptr<World::TChainFXPhysical> _inlinePhysicalFX;
    bool _inlinePhysicalImpactDamageSpent = false;
    bool _inlinePhysicalExplodeFXStarted = false;
    int _inlinePhysicalLifetimeMs = 0;
    // OpenNeoUA follow_carcass: fragment/wreck trajectory binding. The wreck
    // falls on its own and the fragments mirror it. _carcassWreck is set on each
    // fragment, _carcassFragments lists them on the wreck. Links are always
    // cleared together.
    NC_STACK_ypabact *_carcassWreck = nullptr;
    std::vector<NC_STACK_ypabact *> _carcassFragments;
    uint8_t _mimic_disguise_vehicleID = 0; // OpenNeoUA: copied proto for model = mimic runtime behavior
    uint8_t _bflags = 0;
    uint32_t _commandID = 0;
    NC_STACK_yparobo *_host_station = nullptr; // parent robo?
    bool _isGenesisProduced = false;
    bool _genesisExitPending = false; // Own-host collision starts only after leaving the production footprint.
    bool _genesisGroundChecked = false; // Derived placement check; rebuilt after loading or renewal.
    NC_STACK_ypabact *_parent = nullptr;
    World::RefBactList _kidList;
    World::RefBactList::Node _kidRef;
    TSndCarrier _soundcarrier;
    int _soundFlags = 0;
    int _volume = 0;
    float _pitch_max = 0.0f;
    int _playerSprintPitchExtra = 0;
    int _energy = 0;
    int _energy_max = 0;
    std::vector<TActiveBuffState> _buff_list;
    World::TVehicleBuffConfig _buff;
    int _buff_deflect_charges_max = 0; // total Deflect charges of all Buffs when applied
    bool _invulnerable = false;
    bool _debugIgnoredByAI = false; // Runtime-only New Debug F9 toggle; never saved.
    bool _debugPlayerProjectile = false; // Runtime-only ownership captured when a projectile is fired.
    int32_t _debugVisualTimeOffset = 0; // Extra actor ticks preserve animation continuity across F2 toggles.
    int _reload_const = 0;
    uint8_t _shield = 0;
    uint8_t _radar = 0; // num sectors view
    bool _workshopApplied = false;    // Workshop upgrades already applied at birth
    int _workshopBuildingId = -1;
    float _upgradeAttack = 1.0f;      // Workshop damage factor of this unit (shared weapon protos stay intact)
    float _upgradeAttackSpeed = 1.0f; // Workshop fire-rate factor of this unit
    int _upgradeSupportLevel = 0;
    uint8_t _owner = 0;
    uint8_t _aggr = 0;
    uint8_t _status = 0;
    int _status_flg = 0; //Additional status flags
    uint8_t _primTtype = 0;
    uint8_t _secndTtype = 0;
    uint32_t _primT_cmdID = 0;
    uint32_t _secndT_cmdID = 0;
    BactTarget _primT = {};
    vec3d _primTpos;
    BactTarget _secndT = {};
    vec3d _sencdTpos;

    float _adist_sector = 0.0f;
    float _adist_bact = 0.0f;
    float _sdist_sector = 0.0f;
    float _sdist_bact = 0.0f;
    float _ai_attack_range = 0.0f;
    float _ai_retreat_start_range = 0.0f;
    float _ai_retreat_stop_range = 0.0f;
    bool _unifiedAICombatDistance = false;
    vec3d _waypoints[32]; //waypoints
    int16_t _current_waypoint = 0;
    int16_t _waypoints_count = 0;
    bool _spawnSeparationPending = false;
    int _m_cmdID = 0;
    uint8_t _m_owner = 0;
    uint32_t _fe_cmdID = 0; // found enemy group ID
    int _fe_time = 0; //
    float _mass = 0.0f;
    float _base_force = 0.0f;
    float _base_maxrot = 0.0f;
    float _force = 0.0f;
    float _airconst = 0.0f;
    float _airconst_static = 0.0f;
    float _maxrot = 0.0f;
    float _unitTwistStrength = 0.0f;
    float _unitFluxStrength = 0.0f;
    // unit_does_twist / unit_does_flux move the physical body (collisions, mounts,
    // muzzles, drawing) and never _rotation, which stays the command rotation.
    enum class BodyTwist : uint8_t {
        OFF,     // never spun: the body is the command rotation
        HEADING, // _unitBodyTwist is a world heading: turning cannot move it
        OFFSET   // wreck: added to the command rotation, so it still tumbles
    };
    BodyTwist _unitTwistMode = BodyTwist::OFF;
    double _unitBodyTwist = 0.0;
    int _unitFluxPhase = 0; // ms into the 6 s bob, held while the unit waits
    void UpdateUnitBodyMotion(int frameTime);
    bool IsUnitBodyMotionActive() const;
    float GetUnitBodyFluxOffset() const;
    // _position raised by unit_does_flux: where the physical body currently is.
    vec3d GetBodyOrigin() const { return _position + vec3d(0.0, GetUnitBodyFluxOffset(), 0.0); }
    mat3x3 GetBodyRotation() const; // world -> local, like _rotation
    double GetUnitBodyHeading() const; // the heading the body shows, for saved games
    // A command rotation as the body wears it: same tilt, heading from the twist.
    mat3x3 ApplyBodyTwist(const mat3x3 &basis) const;

    vec3d _viewer_position;
    mat3x3 _viewer_rotation;
    float _viewer_horiz_angle = 0.0f;
    float _viewer_vert_angle = 0.0f;
    float _viewer_max_up = 0.0f;
    float _viewer_max_down = 0.0f;
    float _viewer_max_side = 0.0f;

    float _thraction = 0.0f;
    vec3d _fly_dir;
    float _fly_dir_length = 0.0f;
    // OpenNeoUA: custom percentage fall damage is armed only after a real
    // airborne interval, and consumed once before stable ground contact.
    bool _fallDamageAirborne = false;
    bool _fallDamageConsumed = false;
    int _groundBounceStart = -1;
    bool _handbrakeHeld = false;
    float _heliLandingVisualOffsetY = 0.0f; // OpenNeoUA: render/camera-only smoothing of the vanilla heli ground snap
    bool _groundVisualPoseActive = false;
    float _groundVisualOffsetY = 0.0f;
    double _groundVisualLastPhysY = 0.0;
    vec3d _groundVisualLastPos;
    vec3d _groundVisualUp = vec3d::OY(1.0);
    // OpenNeoUA: presentation envelope for Weapon recoil.
    // The logical position remains authoritative for attached guns; only the
    // presentation offset returns to zero after kick/hold/return.
    vec3d _recoilVisualStartOffset = vec3d(0.0, 0.0, 0.0);
    vec3d _recoilVisualPeakOffset = vec3d(0.0, 0.0, 0.0);
    float _recoilVisualStartPitch = 0.0f;
    float _recoilVisualPeakPitch = 0.0f;
    int _recoilVisualPhaseStartTime = 0;
    int _recoilVisualKickEndTime = 0;
    int _recoilVisualHoldEndTime = 0;
    int _recoilVisualReturnEndTime = 0;
    int _recoilAiRecoveryEndTime = 0; // OpenNeoUA: short AI tank forward-thrust pause after fake recoil
    int _recoilPlayerRecoveryEndTime = 0; // OpenNeoUA: short player tank window for dynamic recoil-vs-thrust composition
    vec3d _recoilPushVel = vec3d(0.0, 0.0, 0.0);
    vec3d _blastPushVel = vec3d(0.0, 0.0, 0.0);
    vec3d _configuredAirPushTilt = vec3d(0.0, 0.0, 0.0);

    vec3d _position; //Current pos
    vec3d _old_pos; //Prev pos
    vec3d _target_vec; //Vector to target
    vec3d _target_dir; //Target 1-vector direction
    mat3x3 _rotation;

    float _height = 0.0f;
    float _player_max_altitude_above_ground = 0.0f;
    vec3d _scale;
    vec3d _vp_scale = vec3d(1.0, 1.0, 1.0);
    World::TVisualTint _vp_tint; // OpenNeoUA custom: main visual RGBA target hue/alpha
    vec3d _vp_rotation = vec3d(0.0, 0.0, 0.0);
    vec3d _vp_spin_strength = vec3d(0.0, 0.0, 0.0);
    float _chaos_factor = 0.0f;   // OpenNeoUA: smooth random target changes/s
    float _chaos_radius = 0.0f;   // OpenNeoUA: maximum lateral erratic deviation
    bool _projectile_visual_motion_frozen = false;
    vec3d _projectile_visual_frozen_offset = vec3d(0.0, 0.0, 0.0);
    mat3x3 _projectile_visual_frozen_rotation = mat3x3::Ident();
    vec3d _vp_trail_scale = vec3d(1.0, 1.0, 1.0);
    World::TVisualTint _vp_trail_tint; // OpenNeoUA custom: weapon embedded particle/trail target hue/alpha
    vec3d _vp_trail_spin_strength = vec3d(0.0, 0.0, 0.0);
    NC_STACK_base *_vp_normal = nullptr;
    NC_STACK_base *_vp_fire = nullptr;
    NC_STACK_base *_vp_wait = nullptr;
    NC_STACK_base *_vp_dead = nullptr;
    NC_STACK_base *_vp_megadeth = nullptr;
    NC_STACK_base *_vp_genesis = nullptr;
    extra_vproto _spawn_visual;
    bool HasSpawningChild() const;
    // OpenNeoUA: snd/pal/shk_spawn_* loop runs while HasSpawningChild() is true.
    bool _spawn_sound_active = false;
    void UpdateSpawnStateSound();
    // OpenNeoUA: rearms the spawn-state visual's particle emitters each time
    // HasSpawningChild() turns true again, otherwise they only ever fire on
    // the very first spawn (see NC_STACK_base::Instance::RearmParticles).
    bool _spawn_particles_active = false;
    void UpdateSpawnStateParticles();
    World::TDamagedFXConfig _damaged_fx;
    int32_t _damaged_fx_next_time = 0;
    int32_t _particle_fx_next_time = 0;
    int32_t _particle_fx_persistent_id = 0;
    int32_t _particle_fx_emitter_id = 0;
    int32_t _regen_fx_next_time = 0;
    int32_t _drain_fx_next_time = 0;
    Common::Point _supportZone = Common::Point(-1, -1); // hot sector this support covers (-1 = none)
    bool _supportMoving = false;        // hysteresis: closing in on the anchor
    bool _supportHasAnchor = false;     // supporting an ally (false = waiting at the Host Station)
    vec3d _supportAnchor;               // where the generator should stay
    float _supportHoldRadius = 0.0f;    // half of the smaller power_radius_xyz X/Z axis
    int32_t _supportThinkTime = 0;      // next zone/ally re-evaluation
    int32_t _supportWanderTime = 0;
    int32_t _energy_visual_state_time = -1;
    uint8_t _energy_visual_state = 0;
    uint8_t _energy_visual_level = 0; // EnergyFlow::Level of the state above
    double _energyFlowRemainder = 0.0;
    EnergyFlow::Mark _energyGainMark;
    EnergyFlow::Mark _energyLossMark;
    float _damaged_force_malus = 0.0f;
    float _damaged_maxrot_malus = 0.0f;
    float _damaged_mgun_shot_time_malus = 0.0f;
    float _damaged_shot_time_malus = 0.0f;
    float _damaged_snd_pitch_multiplier = 0.0f;
    bool _damaged_fx_active = false;
    // Every Debuff on the unit, one entry per profile (a re-hit refreshes/stacks its entry).
    // Entries never replace each other. _active_debuff is the combined view of all of them
    // (maluses, stun, tint) rebuilt by RebuildActiveDebuffAggregate(); never write it directly.
    std::vector<TActiveDebuffState> _debuff_list;
    TActiveDebuffState _active_debuff;
    int32_t _debuff_sound_owner = -1; // profile_id whose sound currently owns the shared debuff channel
    TSndCarrier _debuff_soundcarrier;
    TSndCarrier _player_launch_shake_carrier; // OpenNeoUA custom: one local-player shake per successful weapon launch
    TSndFxPosParam _mgun_recoil_shake; // OpenNeoUA: first-person MGUN shake, scaled from mgun_cockpit_camera_recoil
    TSndCarrier _mgun_recoil_shake_carrier;
    TSndCarrier _laser_soundcarrier; // OpenNeoUA custom: ordered snd_normal playback while model=laser is firing
    TSndCarrier _laser_launch_soundcarrier; // OpenNeoUA custom: one non-overlapping snd_launch event per laser activation
    TSndCarrier _laser_hit_soundcarrier; // OpenNeoUA custom: serialized one-shot snd_hit while any laser beam is in contact
    TSndCarrier _mgun_soundcarrier; // OpenNeoUA custom: one-shot pulse sound for vehicle-controlled MG
    TSndCarrier _mimic_soundcarrier; // OpenNeoUA custom: persistent loop for model = mimic shell
    int _mgun_sound_index = 0;
    int _vehicle_fire_vp_end_time = 0;
    int _vp_active = 0;
    extra_vproto _vp_extra[3];
    int _vp_extra_mode = 0;
    std::vector<World::DestFX> _destroyFX;    // dest_fx
    std::vector<World::DestFX> _extDestroyFX; // ext_dest_fx
    std::vector<World::TChainFXConfig> _chainFX;
    float _radius = 0.0f;
    float _viewer_radius = 0.0f;
    float _overeof = 0.0f;
    float _viewer_overeof = 0.0f;
    // Automatic overeof (see ypabact_overeof.cpp).
    bool _overeofAuto = false;
    // The script wrote overeof: it also rules over the collision shape on the ground.
    bool _overeofScript = false;
    bool _overeofDirty = false;
    bool _overeofSnap = false;
    float _overeofBase = 0.0f;
    float _overeofTarget = 0.0f;
    vec3d _cockpit_camera_offset;
    bool _cockpit_camera_offset_defined = false;
    float _cockpit_gun_camera_recoil = 0.0f;
//

    TF::TForm3D _tForm;
    int _clock = 0;           // local time
    bool _deinitInProgress = false; // guards virtual death cascades during level teardown
    int _AI_time1 = 0;
    int _AI_time2 = 0;
    int _search_time1 = 0;
    int _search_time2 = 0;
    int _scale_time = 0;
    int _genesis_total_time = 0; // whole length of the running Genesis, where the scale-in starts from 0
    int _brkfr_time = 0;
    int _brkfr_time2 = 0;
    int _newtarget_time = 0;
    int _assess_time = 0;
    int _waitCol_time = 0; //Used in tank
    int _slider_time = 0;
    int _dead_time = 0;
    int _beam_time = 0;
    int _energy_time = 0;
    vec3d _mpos;
    int _weapon = 0;
    std::array<int16_t, 3> _extra_weapons = {};
    int _weapon_player_switch_mode = 0;
    int _weapon_ai_switch_mode = 0;
    int _weapon_slot_index = 0;
    int _current_weapon_id = 0;
    int _current_weapon_source_slot = 0;
    int32_t _userHomingPrimaryTargetGid = 0;
    bool _userHomingTargetCycleRequested = false;
    bool _alternativeViewActive = false;
    uint8_t _weapon_flags = 0;
    int _mgun = 0;
    bool _mgun_set = false;
    int _mgun_shot_time = 0;
    int _mgun_shot_time_user = 0;
    bool _mgun_decal_enable = false;
    World::TChainFXConfig _mgun_decal;
    int _mgun_vp_dead = 0;
    int _mgun_vp_megadeth = 0;
    std::string _mgun_3ds_dead;
    std::string _mgun_3ds_megadeth;
    std::string _mgun_base_dead;
    std::string _mgun_base_megadeth;
    float _mgun_energy = 0.0f;
    float _mgun_angle = 0.0f;
    bool _mgun_energy_set = false;
    float _mgun_cockpit_camera_recoil = 0.0f;
    bool _mgun_angle_set = false;
    float _weapon_spread_x = 0.0f;
    float _weapon_spread_y = 0.0f;
    float _weapon_spread_z = 0.0f;
    float _weapon_arc_x = 0.0f;
    float _weapon_arc_y = 0.0f;
    float _weapon_cone_xy = 0.0f;
    float _mgun_spread_x = 0.0f;
    float _mgun_spread_y = 0.0f;
    uint8_t _num_weapons = 0;
    uint8_t _num_targets = 0;
    float _mgun_fire_energy_cost = 0.0f;
    bool _mgun_fire_energy_cost_defined = false;
    uint8_t _num_weapons_snd_events = 0;
    std::array<uint8_t, 4> _weapon_projectile_counts = {};
    std::array<uint8_t, 4> _weapon_projectile_count_maxs = {};

    World::MissileList _missiles_list;
    int _weapon_time = 0;
    // OpenNeoUA: transient ramp-up state for optional normal/main Weapon cadence.
    // This state never affects MGUN timing and resets when continuous normal firing ends
    // (FIRE release, structural burst pause, weapon change or failed launch).
    int _progressive_weapon_id = -1;
    float _progressive_weapon_level = 0.0f; // 0 = shot_time/shot_time_user, 1 = ramp_up_max_shot_time
    bool _progressive_weapon_requested = false;
    bool _progressive_weapon_overheat_active = false;
    double _progressive_weapon_overheat_elapsed_ms = 0.0;
    double _progressive_weapon_overheat_hp_drain_remainder = 0.0;
    vec3d _fire_pos;
    int8_t _fire_x_mode = 0;
    float _fire_x_start = 0.0f;
    float _fire_x_step = 0.0f;
    int _fire_x_slots = 0;
    bool _fire_x_advanced = false;
    int _fire_x_slot_index = 0;
    bool _fire_x_random_seeded = false;
    uint32_t _fire_x_random_state = 0;
    std::vector<int> _fire_x_random_order;
    float _gun_angle = 0.0f;
    float _gun_angle_user = 0.0f;
    float _gun_leftright = 0.0f;
    float _gun_radius = 0.0f;
    float _gun_power = 0.0f;
    int _mgun_time = 0;
    int _mgun_energy_cost_time = 0;
    int _salve_counter = 0;
    int _kill_after_shot = 0;
    uint32_t _debuffRetargetGid = 0;
    // Transient player-input latch used only after a suicide handoff. It prevents
    // the same still-held FIRE press from cascading through newly controlled
    // squad members during the current/subsequent update frames.
    bool _suicide_handoff_wait_fire_release = false;
    int _spawn_units = 0;
    std::vector<int> _spawn_vehicle; // candidate ids, one picked at random per spawned unit
    int _spawn_interval = 0;
    float _spawn_trigger_radius = 0.0f;
    float _spawn_random_pos = 0.0f;
    vec3d _spawn_offset;
    int _spawn_max_active = 0;
    int _spawn_count = 0;
    int _spawn_instant = 0;
    int _spawn_last_time = 0;
    bool _spawn_waiting = true;
    int _at_death_spawn_units = 0;
    World::TDeathSpawnConfig _at_death_spawn; // the vehicle's own, or the one of a Debuff (set in Die())
    int16_t _at_death_spawn_owner = -1;       // side of a Debuff's spawn (who applied it); -1 = the dead unit's side
    bool _at_death_spawn_done = false;
    int _at_death_spawn_protection_end_time = 0;
    bool _at_death_spawn_restore_vulnerable = false;
    float _at_death_push_force = 0.0f;
    float _at_death_push_radius = 0.0f;
    int _at_death_push_falloff = 0;
    int _at_death_energy = 0;
    float _at_death_energy_radius = 0.0f;
    int _at_death_energy_falloff = 0;
    int _carrier_spawn_root_gid = 0;
    int _carrier_spawn_root_vehicle = 0;
    std::vector<int32_t> _carrier_spawned_gids;
    // OpenNeoUA Orbiter carrier state (ypabact_orbiter.cpp). The orbiters
    // themselves live in _missiles_list, so no separate pointer list is kept.
    int _orbiter_weapon = 0;
    int _orbiter_count = 0;           // rolled max live orbiters; -1 = not rolled yet
    int _orbiter_next_spawn_time = 0; // _clock of the next spawn; 0 = not scheduled
    int32_t _orbiter_attack_gid = 0;   // enemy of the running attack; 0 = none
    int _orbiter_next_launch_time = 0; // _clock of the next launch of the running attack
    int _radial_shot_enable = 0;
    int _radial_shot_weapon = 0;
    float _radial_shot_trigger_radius = 0.0f;
    int _radial_shot_interval = 0;
    int _radial_shot_shots = 0;
    int _radial_shot_vp_launch = 0;
    std::string _radial_shot_3ds_launch;
    std::string _radial_shot_base_launch;
    int _radial_shot_fire_mode = 0;
    int _radial_shot_sequence_delay = 0;
    int _radial_shot_mode = 0;
    bool _radial_shot_horizontal_angle_set = false;
    float _radial_shot_horizontal_angle_min = 0.0f;
    float _radial_shot_horizontal_angle_max = 0.0f;
    bool _radial_shot_vertical_angle_set = false;
    float _radial_shot_vertical_angle_min = 0.0f;
    float _radial_shot_vertical_angle_max = 0.0f;
    bool _radial_shot_sequence_active = false;
    int _radial_shot_sequence_shots_fired = 0;
    int _radial_shot_next_shot_time = 0;
    int _radial_shot_next_activation_time = 0;
    bool _radial_shot_at_death_done = false;
    // OpenNeoUA custom: artillery shell barrage runtime state (transient, not saved per instance)
    bool _artillery_shell_barrage_active = false;
    // Shots left in the CURRENT firing cycle. Once a barrage starts, its target is
    // immutable until this budget is spent; follow-up orders use the one pending slot.
    // Only a fresh barrage after cooldown refills the budget.
    int _artillery_shell_shots_remaining = 0;
    int _artillery_shell_next_shot_time = 0;
    int _artillery_shell_next_activation_time = 0;
    int _artillery_shell_next_scan_time = 0;
    vec3d _artillery_shell_target_center;
    // Single future artillery order queued while the current barrage is firing and/or
    // cooling down. It is shown with the disabled-grey ring and only becomes active
    // after the current barrage ends and the cooldown has elapsed.
    bool _artillery_shell_has_pending = false;
    vec3d _artillery_shell_pending_target;
    struct TLaserBeamRequest
    {
        NC_STACK_ypabact *target = nullptr;
        vec3d start;
        vec3d dir;
    };

    struct TLaserBeamRuntime
    {
        vec3d start;
        vec3d end;
        int32_t target_gid = 0;
        // True only when this frame's endpoint is a real unit/world contact.
        // Used by laser-only impact fade/audio; max-range endpoints remain false.
        bool has_contact = false;
        int energy_ticks = 0;
        int next_damage_time = 0;
        int next_fx_time = 0;
        // Fractional energy_per_second damage kept between frames.
        double dps_remainder = 0.0;
        double sector_remainder = 0.0;
        // Unbroken contact time on the current target: drives the energy_per_second ramp.
        int contact_ms = 0;

        void ResetContact()
        {
            energy_ticks = 0;
            next_damage_time = 0;
            next_fx_time = 0;
            dps_remainder = 0.0;
            sector_remainder = 0.0;
            contact_ms = 0;
        }

        // Laser crater trench (crater_*): last stamped ground point of the current trench.
        bool trail_active = false;
        vec3d trail_last;
    };

    // OpenNeoUA custom: laser beam runtime state (transient, per shooter/weapon/target;
    // never saved per instance). Supports num_weapons direct beams and chain
    // segments, while keeping the first beam in the legacy fields for older debug/UI paths.
    bool _laser_active = false;            // beam currently firing/visible
    bool _laser_fire_request = false;      // set by RequestLaserFire() each firing frame, consumed by UpdateLaser()
    int  _laser_weapon = -1;               // weapon id of the active/requested laser
    int32_t _laser_target_gid = 0;         // gid of the locked target (0 = none / ground)
    int _laser_energy_ticks = 0;           // connected damage ticks applied to the current target
    vec3d _laser_beam_start;               // world muzzle/fire point (for the beam visual)
    vec3d _laser_beam_end;                 // world contact point (target center)
    NC_STACK_ypabact *_laser_target = nullptr;  // requested target this frame (valid only within the firing frame)
    vec3d _laser_request_start;            // requested muzzle this frame
    vec3d _laser_request_dir;              // requested forward beam direction this frame (normalized)
    int _laser_next_damage_time = 0;       // next _clock at which static tick damage may apply
    int _laser_next_fx_time = 0;           // next _clock at which a throttled impact VP may spawn
    int _laser_next_beam_vp_time = 0;      // next _clock at which the VP beam body may be refreshed
    // Chosen once per continuous firing activation, shared with normal fire_x modes.
    std::vector<float> _laser_muzzle_x;
    int _laser_source_slot = 0;
    std::vector<TLaserBeamRequest> _laser_requests;
    std::vector<TLaserBeamRuntime> _laser_beams;
    bool _kamikaze_triggered = false;
    bool _kamikaze_ground_decals_handled = false;
    // OpenNeoUA custom: vehicle crater_* (copied from the proto), dug once when the wreck ends.
    World::TCraterConfig _craterConfig;
    bool _destroyedCraterMade = false;
    void MakeDestroyedCrater();
    std::vector<World::TRoboGun> _unitGuns;
    std::string _gunDisplayName;
    mat3x3 _unitGunsParentRotation;
    bool _unitGunsSpawned = false;
    bool _unitGunsHaveParentRotation = false;
    bool _isUnitGunChild = false;
    // Copied from unit_gun_no_switch when the Unit Gun is spawned: F6/button cycling skips it.
    bool _unitGunNoSwitch = false;
    // Runtime semantic for gun_type=dummy. This is intentionally not a second
    // attachment system; it only feeds existing AI/visibility filters.
    bool _isDummy = false;
    // OpenNeoUA custom: universal compound collision spheres for non-robo vehicles
    World::rbcolls _collNodes;
    bool _manualCompoundCollision = false;
    // Cached local-space extent for authored compound spheres. -1 means no usable sphere.
    float _manualCompoundBroadRadius = -1.0f;
    float _heading_speed = 0.0f;
    NC_STACK_ypabact *_killer = nullptr;
    int16_t _killer_owner = 0;
    int16_t _reb_count = 0;
    int _atk_ret = 0;
    uint32_t _lastFrmStamp = 0;
    mat3x3 _netDRot;
    mat3x3 _netRotation;
    vec3d _netDSpeed;
    float _scale_start = 0.0f;
    float _scale_speed = 0.0f;
    float _scale_accel = 0.0f;
    int _scale_duration = 0;
    int _scale_pos = 0;
    int _scale_delay = 0;
    NC_STACK_base *_vp_fx_models[32] = {};

    int _oflags = 0;
    NC_STACK_ypaworld *_yw = nullptr;
    std::unique_ptr<NC_STACK_base::Instance> _current_vp;
    std::list<TBactAttacker> _attackersList;
    int _yls_time = 0;

    bool _hidden = false;
    int8_t _unhideRadar = 0;

    // OpenNeoUA Buff: per-instance invisibility state. Seeded by buff_invisible and
    // cleared permanently by the first real attack. Gameplay/physics/control stay active.
    bool _invisibleUnrevealed = false;
    int16_t _buff_invisible_reveal_vp = 0;
    std::string _buff_invisible_reveal_3ds;
    std::string _buff_invisible_reveal_base;

protected:
    NC_STACK_ypaworld *_world = nullptr;
};

void sb_0x4874c4(NC_STACK_ypabact *bact, int a2, int a3, float a4);
bool ypabact_IsNewAiEnabled();
bool ypabact_CanWeaponTargetUnit(const World::TWeapProto &wproto, const NC_STACK_ypabact *target);

#endif // YBACT_H_INCLUDED
