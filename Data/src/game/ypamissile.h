// NC_STACK_ypamissile: projectile unit (missiles, bombs, grenades) with its flight and blast behaviour.
#ifndef YMISSILE_H_INCLUDED
#define YMISSILE_H_INCLUDED

#include <array>
#include <deque>
#include <optional>
#include <vector>

#include "nucleus/nucleas.h"
#include "game/ypabact.h"
#include "world/orbiter_motion.h"

class NC_STACK_ypamissile: public NC_STACK_ypabact
{
protected:
    // Per-shot blast/push/armor-penetration state back to its defaults (shared by Init and Renew).
    void ResetRuntimeBlastState();

    // Bomb rotation speed
    const double BOMB_MIN_ANGLE = 0.001;

public:

    enum FLAG_MISL
    {
        FLAG_MISL_VIEW          = (1 << 0),
        FLAG_MISL_COUNTDELAY    = (1 << 1),
        FLAG_MISL_IGNOREBUILDS  = (1 << 2),
    };

    enum MISL_TYPE
    {
        MISL_BOMB       = 1, // Drop down
        MISL_DIRECT     = 2, // Simple missile
        MISL_TARGETED   = 3, // Targeted missile
        MISL_GRENADE    = 4, // Gravity affected
        MISL_OBSAVOID   = 5, // Obstacle avoiding
        MISL_INTERNAL   = 6, // Only for internal use
        MISL_ARC_GRENADE= 7, // OpenNeoUA: dedicated ballistic arc grenade
        MISL_ORBITER    = 8, // OpenNeoUA: guardian projectile (ypamissile_orbiter.cpp)
    };

public:
    size_t Init(IDVList &stak) override;
    size_t Deinit() override;
    size_t SetParameters(IDVList &stak) override;
    void AI_layer1(update_msg *arg) override;
    void AI_layer2(update_msg *arg) override;
    void AI_layer3(update_msg *arg) override;
    void User_layer(update_msg *arg) override;
    void Move(move_msg *arg) override;
    void Render(baseRender_msg *arg) override;
    void SetState(setState_msg *arg) override;
    void Renew() override;
    size_t SetStateInternal(setState_msg *arg) override;

    virtual void ResetViewing(); // Detach camera
    void ConfigureSuicideViewerReturn(const std::vector<int32_t> &squadGids, int32_t hostGid);
    virtual void Impact(); // Apply impulse to all in sector
    // Set on a missile fired by a Special Ability: the cast that takes over where it lands.
    uint32_t _abilityStrikeSerial = 0;
    // Where that missile left its craft: its trail never reaches further back.
    vec3d _abilityStrikeFrom;

    // OpenNeoUA custom artillery shell: arm this projectile as a ballistic barrage shell.
    // Once armed it follows a parametric arc (start->target) at the authored artillery
    // speed and force-impacts when the computed flight timer expires, reusing Impact()/blast/FX.
    int SetupArtilleryShell(const vec3d &startPos, const vec3d &targetPos,
                            float arcHeight, float shellSpeed, bool impactOnSurface);
    int SetupArtilleryShellVerticalBarrage(const vec3d &startPos, const vec3d &targetPos,
                                           int fallDelay, float fallHeight, float verticalSpeed,
                                           float spreadX, float spreadZ, bool impactOnSurface,
                                           const std::array<int, 2> &transferFade = {});
    virtual void DetonateAtContact(NC_STACK_ypabact *directHit);
    virtual void DetonateKamikazePayload(NC_STACK_ypabact *directHit);
    virtual void AlignMissile(float dtime = 0.0);
    virtual void AlignMissileByNormal(const vec3d &normal);
    void MakeImpactCrater(const ypaworld_arg136 &hit);
    void MakePendingWorldMark();
    bool HasImpactCrater() const;
    // This projectile's weapon proto (_vehicleID), or nullptr without a world/valid id.
    World::TWeapProto *GetWeaponProto() const;

    NC_STACK_ypamissile();
    ~NC_STACK_ypamissile() override {};

    const std::string ClassName() const override {
        return __ClassName;
    };

    enum MISS_ATT
    {
        MISS_ATT_LAUNCHER = 0x80002000,
        MISS_ATT_TYPE = 0x80002002,
        MISS_ATT_LIFETIME = 0x80002004,
        MISS_ATT_DELAY = 0x80002005,
        MISS_ATT_DRIVETIME = 0x80002006,
        MISS_ATT_IGNOREBUILDS = 0x80002007,
        MISS_ATT_POW_HELI = 0x80002008,
        MISS_ATT_POW_TANK = 0x80002009,
        MISS_ATT_POW_FLYER = 0x8000200A,
        MISS_ATT_POW_ROBO = 0x8000200B,
        MISS_ATT_RAD_HELI = 0x8000200C,
        MISS_ATT_RAD_TANK = 0x8000200D,
        MISS_ATT_RAD_FLYER = 0x8000200E,
        MISS_ATT_RAD_ROBO = 0x8000200F,
        MISS_ATT_STHEIGHT = 0x80002010
    };

    void setBACT_viewer(bool) override;

    virtual void SetLauncherBact(NC_STACK_ypabact *);
    void ConfigureSpecificEnergyMultipliers(const World::TWeapProto &proto);
    virtual void SetMissileType(int);
    virtual void SetLifeTime(int);
    virtual void SetDelay(int);
    virtual void SetDriveTime(int);
    void SetGuidedBombDriveLimit(bool enabled) { _mislGuidedBombDriveLimit = enabled; }
    void SetVerticalBomb(bool enabled) { _mislVerticalBomb = enabled; }
    void SetHomingTime(int time);
    void SetHomingForce(float turnRate);
    void DisableHoming();
    void SetHomingExitDirection(const vec3d &dir) { _mislHomingExitDirection = dir; }
    int GetHomingTimeRemaining() const { return _mislHomingTimeRemaining; }
    float GetHomingForce() const { return _mislHomingForce; }
    virtual void SetIgnoreBuilds(int);
    virtual void SetPowerHeli(int);
    virtual void SetPowerTank(int);
    virtual void SetPowerFlyer(int);
    virtual void SetPowerRobo(int);
    virtual void SetRadiusHeli(float);
    virtual void SetRadiusTank(float);
    virtual void SetRadiusFlyer(float);
    virtual void SetRadiusRobo(float);
    virtual void SetBlast(float radius, int energy, int falloff);
    virtual void SetBlastPush(float push); // public continuous intensity 0..10
    virtual void SetDirectPush(float push);  // public continuous intensity 0..10
    virtual void SetArmorPenetrationTargets(int targets);
    virtual void SetStartHeight(float);
    // OpenNeoUA Arc Grenade: dedicated ballistic launch/runtime. The launch
    // method applies elevation once; the network method restores an already
    // resolved velocity without applying the angle twice.
    void SetupArcGrenadeLaunch(float angleDegrees, float gravity, float startSpeed);
    void SetupArcGrenadeVelocity(const vec3d &velocity, float gravity);
    void ConfigureSpawnedProjectileBase(NC_STACK_ypabact *launcher,
                                        NC_STACK_yparobo *hostStation,
                                        uint8_t owner,
                                        const vec3d &direction);
    virtual void SetClusterSpawnedChild(bool child);
    void ConfigureWeaponTracer(const World::TWeaponTracerConfig &config,
                               bool supported);
    void StartWeaponTracer();

    virtual NC_STACK_ypabact *GetLauncherBact();
    virtual int GetMissileType();
    virtual int GetLifeTime();
    virtual int GetDelay();
    virtual int GetDriveTime();
    virtual int GetIgnoreBuilds();
    virtual int GetPowerHeli();
    virtual int GetPowerTank();
    virtual int GetPowerFlyer();
    virtual int GetPowerRobo();
    virtual float GetRadiusHeli();
    virtual float GetRadiusTank();
    virtual float GetRadiusFlyer();
    virtual float GetRadiusRobo();
    virtual float GetStartHeight();

    vec3d CalcForceVector();
    bool TubeCollisionTest(bool applyDirectDamage = true, NC_STACK_ypabact **hitTarget = nullptr, bool *deflected = nullptr,
                           std::optional<vec3d> *visualContact = nullptr);
    void SetWeaponSoundEventsEnabled(bool enabled)
    { _weaponSoundEventsEnabled = enabled; }
    bool WeaponSoundEventsEnabled() const
    { return _weaponSoundEventsEnabled; }

    // OpenNeoUA Orbiter (ypamissile_orbiter.cpp). The carrier spawns the projectile
    // with BeginOrbiterGuard() and launches it with LaunchOrbiter(): from then on it
    // flies as a classic projectile until it hits a unit (ContinueOrbiterSiege()).
    void BeginOrbiterGuard(NC_STACK_ypabact *carrier, const World::TWeapProto &proto, int slot, int slotCount);
    bool LaunchOrbiter(NC_STACK_ypabact *target);
    bool IsOrbiterAlive() const;    // guarding, flying or besieging, not yet spent
    bool IsOrbiterGuarding() const; // guarding and fully faded in: ready to attack
    bool IsOrbiterClassicFlight() const { return _orbiterState == ORBITER_FLIGHT; }
    int GetOrbiterSlot() const { return _orbiterSlot; }
    int32_t GetOrbiterAttackGid() const // enemy of a launched orbiter, 0 = none
    { return _orbiterState == ORBITER_FLIGHT || _orbiterState == ORBITER_SIEGE ? _orbiterTargetGid : 0; }
    void LeaveOrbiterFlight();      // a redirected or converted round is no longer the carrier's orbiter
    float GetRenderFadeAlpha() const override;
    float GetArtilleryTransferFadeAlpha() const;

protected:
    bool TryGetSpecificEnergyForTarget(NC_STACK_ypabact *bct, float *outEnergy) const;
    int CalcEnergyForBact(NC_STACK_ypabact *bct, int baseEnergy);
    int ApplyEnergyToBact(NC_STACK_ypabact *bct, int baseEnergy, float damageMultiplier = 1.0f, bool applyDebuff = true);
    bool IsArtilleryAlly(NC_STACK_ypabact *bct) const;
    void ApplyDirectHitToBact(NC_STACK_ypabact *bct, bool applyDamage = true, float damageMultiplier = 1.0f);
    bool TargetDodges(const NC_STACK_ypabact &target) const;
    bool HasConfiguredPush() const;
    void DeflectFromUnitCollision(NC_STACK_ypabact *target,
                                  const vec3d &targetCenter, float targetRadius,
                                  const vec3d &oldWeaponCenter, const vec3d &newWeaponCenter,
                                 float weaponRadius, const vec3d *surfaceNormal = nullptr);
    void ApplyDeflectExtras(NC_STACK_ypabact *deflector);
    bool ApplyDirectPushToBact(NC_STACK_ypabact *bct, vec3d *appliedDir = nullptr,
                               float *appliedStrength = nullptr, bool enqueue = true,
                               NC_STACK_ypabact *directionTarget = nullptr);
    const char *GetBlastEnergySkipReason(NC_STACK_ypabact *bct, bool allowFriendly) const;
    const char *GetAreaPushSkipReason(NC_STACK_ypabact *bct) const;
    bool CanCollideWithWeapon(NC_STACK_ypamissile *other);
    void DetonateWeaponCollision(NC_STACK_ypamissile *other);
    size_t SetStateInternal(setState_msg *arg, bool allowConfiguredEffects, bool playHitEffects = true,
                            const vec3d *visualContact = nullptr);
    bool IsDirectHitUnit(NC_STACK_ypabact *bct) const;
    void RememberDirectHitUnit(NC_STACK_ypabact *bct);
    bool IsDirectPushRecipient(NC_STACK_ypabact *bct) const;
    void RememberDirectPushRecipient(NC_STACK_ypabact *bct);
    bool IsArmorPenetratedTarget(NC_STACK_ypabact *bct) const;
    bool ShouldArmorPenetrateTarget(NC_STACK_ypabact *bct) const;
    void RememberArmorPenetratedTarget(NC_STACK_ypabact *bct);
    void ApplyArmorPenetrationUnitImpactFX(const vec3d *impactPosition);
    void ChangeSectorEnergy(yw_arg129 *arg) override;
    float GetBuildingBlastDistance(const vec3d &buildingCenter) const;
    bool GetBuildingSlotAtPosition(const vec3d &pos, Common::Point *cellId, int *bldX, int *bldY) const;
    const char *GetAreaBuildingSkipReason(const cellArea &cell, int bldX, int bldY) const;
    bool IsDirectHitBuilding(const Common::Point &cellId, int bldX, int bldY) const;
    void RememberDirectHitBuildingAt(const vec3d &pos);
    bool GetSectorSlotAtPosition(const vec3d &pos, Common::Point *cellId, int *bldX, int *bldY) const;
    const char *GetAreaSectorSkipReason(const cellArea &cell, int bldX, int bldY) const;
    bool IsDirectHitSector(const Common::Point &cellId, int bldX, int bldY) const;
    void RememberDirectHitSectorAt(const vec3d &pos);
    void ApplyBlastToUnits();
    void ApplyBlastToBuildings();
    void ApplyBlastToSectors();
    void AttachDelayedDetonationToTarget(NC_STACK_ypabact *target);
    NC_STACK_ypabact *FindAttachedTarget();
    void UpdateAttachedDetonationPosition();
    void ApplyAttachedDirectHitDamage();
    void SteerFlightDirectionToTarget(float dtime, float turnRate);
    void ApplyHomingForce(float dtime);
    void UpdateArcGrenadeBallistic(float dtime);
    bool TryClusterSplit(bool impactOrDetonation = false);
    bool CanChainToTarget(NC_STACK_ypabact *target, NC_STACK_ypabact *currentHit) const;
    NC_STACK_ypabact *FindNextChainTarget(NC_STACK_ypabact *currentHit) const;
    bool IsValidProjectileTarget(NC_STACK_ypabact *target, bool allowFriendly) const;
    std::vector<NC_STACK_ypabact *> CollectTargetsInRadius(const vec3d &center, float radius, NC_STACK_ypabact *exclude, bool allowFriendly) const;
    bool SpawnChainProjectile(const vec3d &originPos, float originRadius, NC_STACK_ypabact *nextTarget, int childEnergy);
    void TrySpawnChainProjectile(NC_STACK_ypabact *currentHit, int appliedDamage);
    void UpdatePendingChainJump(update_msg *arg);
    void RememberChainHit(NC_STACK_ypabact *target);
    bool IsChainHit(NC_STACK_ypabact *target) const;
    void UpdateArtilleryShellBallistic(update_msg *arg); // OpenNeoUA custom: ballistic shell flight + timed impact
    void ResetOrbiterState();
    void UpdateOrbiter(update_msg *arg);
    void UpdateOrbiterGuard(NC_STACK_ypabact *carrier, float dt);
    vec3d OrbiterGuardTarget(NC_STACK_ypabact *carrier) const;
    void OrbiterStrike(NC_STACK_ypabact *target, bool final, bool advance);
    void OrbiterExitHit(NC_STACK_ypabact *target, const vec3d &exitPoint, const vec3d &resumePos);
    void OrbiterDetonate();
    void OrbiterSurfacePass(NC_STACK_ypabact *target, const vec3d &before, bool wasDiving, World::Orbiter::SiegeEvent event);
    void KeepOrbiterAboveWorld();
    bool ContinueOrbiterSiege(NC_STACK_ypabact *target);
    bool BeginBoomerangReturn();
    void UpdateBoomerangReturn(update_msg *arg);
    void FinishBoomerangReturn(bool reachedEmitter);
    void ApplyBoomerangWorldImpact(const vec3d &position);
    vec3d GetWeaponTracerPosition() const;
    void UpdateWeaponTracer();
    void RenderWeaponTracer(baseRender_msg *arg);

    struct TWeaponTracerPoint
    {
        vec3d pos;
        int32_t time = 0;
    };

    struct TBuildingHitRef
    {
        Common::Point cellId;
        int bldX = 0;
        int bldY = 0;
    };
    std::vector<TBuildingHitRef> _boomerangReturnWorldHits;

    //Data
public:
    static constexpr const char * __ClassName = "ypamissile.class";
    bool IsCountingDelay() const { return (_mislFlags & FLAG_MISL_COUNTDELAY) != 0; }

protected:
    int _mislType = 0;
    NC_STACK_ypabact *_mislEmitter = nullptr;
    int _mislLifeTime   = 0;
    World::TWeapProto::BoomerangReturnMode _boomerangReturnMode = World::TWeapProto::BOOMERANG_NONE;
    bool _boomerangReturning = false;
    int _boomerangReturnElapsed = 0;
    int32_t _boomerangEmitterGid = 0;
    float _boomerangReturnSpeed = 0.0f;
    vec3d _boomerangFireLocal;
    std::vector<int32_t> _boomerangReturnHitGids;
    int _mislDriveTime  = 0;
    bool _mislGuidedBombDriveLimit = false;
    bool _mislVerticalBomb = false; // vertical_bomb: normal gravity, so it can climb to targets above
    vec3d _mislHomingExitDirection{};
    int _mislHomingTimeRemaining = -1; // -1: disabled; 0: guidance has expired
    float _mislHomingForce = 0.0f;     // extra turn speed (rad/s) toward the target; 0 = vanilla
    int _mislDelayTime  = 0;
    int _mislFlags      = 0;
    float _mislStartHeight  = 0.0;
    float _mislEnergyHeli   = 0.0;
    float _mislEnergyTank   = 0.0;
    float _mislEnergyFlyer  = 0.0;
    float _mislEnergyRobo   = 0.0;
    float _mislEnergyAll    = 1.0;
    // Fine-grained target multipliers are snapshotted at projectile creation,
    // matching the legacy energy_* copy semantics even if a GEM modifies the
    // Weapon prototype while this projectile is already in flight. Enum-indexed
    // storage reuses the shared class resolver instead of maintaining a second
    // class-to-field switch inside the missile runtime.
    std::array<float, World::VEHICLE_COMBAT_CLASS_COUNT> _mislSpecificEnergy = {};
    std::array<bool, World::VEHICLE_COMBAT_CLASS_COUNT> _mislSpecificEnergyDefined = {};
    float _mislRadiusHeli   = 0.0;
    float _mislRadiusTank   = 0.0;
    float _mislRadiusFlyer  = 0.0;
    float _mislRadiusRobo   = 0.0;
    float _mislBlastRadius    = 0.0;
    int _mislBlastEnergy      = 0;
    int _mislBlastFalloff          = 0;
    float _mislBlastPush       = 0.0f; // configured continuous intensity 0..10
    float _mislDirectPush        = 0.0f; // configured continuous intensity 0..10
    int _mislArmorPenetrationRemaining = 0;
    int _mislClusterAge          = 0;
    // Surface normal (pointing away from the ground) of the last terrain impact; clusters burst clear of it.
    bool _mislGroundNormalValid  = false;
    vec3d _mislGroundNormal      = vec3d(0.0, 0.0, 0.0);
    // One authoritative lifetime flag for the complete Weapon sound package.
    // Factory sets it before BACT_STATUS_NORMAL can start SND_NORMAL.
    bool _weaponSoundEventsEnabled = true;
    // Minimal previous transform state needed to sweep local compound spheres.
    mat3x3 _collisionOldRotation;
    bool _collisionOldRotationValid = false;
    int _mislClusterGeneration   = 0;
    bool _mislClusterDone        = false;
    bool _mislClusterChild       = false;
    int  _mislChainDepth         = 0;
    int  _mislChainEnergy        = 0;
    bool _mislChainSpawned       = false;
    bool _mislChainAllowFriendly = false;
    bool _mislChainPending       = false;
    int  _mislChainPendingElapsed = 0;
    int  _mislChainPendingDelay  = 0;
    int32_t _mislChainPendingTargetGid = 0;
    int  _mislChainPendingEnergy = 0;
    vec3d _mislChainPendingOrigin;
    float _mislChainPendingOriginRadius = 0.0;
    bool _mislAttachedToTarget   = false;
    int32_t _mislAttachTargetGid = 0;
    float _mislAttachedDamageMultiplier = 1.0f;
    vec3d _mislAttachOffset;
    vec3d _mislLastAttachedPosition;
    TSndCarrier _mislClusterSoundCarrier;
    // Stationary copy of SND_HIT used only while armor penetration keeps the
    // projectile moving, preventing missile velocity from Doppler-shifting impact audio.
    TSndCarrier _mislArmorPenetrationSoundCarrier;
    std::vector<int32_t> _mislChainHitGids;
    std::vector<int32_t> _mislArmorPenetratedGids;
    std::vector<int32_t> _mislDirectPushRecipientGids;
    std::vector<int32_t> _suicideViewerReturnGids;
    int32_t _suicideViewerHostGid = 0;
    std::vector<NC_STACK_ypabact *> _mislDirectHitUnits;
    std::vector<TBuildingHitRef> _mislDirectHitBuildings;
    std::vector<TBuildingHitRef> _mislDirectHitSectors;
    // OpenNeoUA Arc Grenade: explicit world-space ballistic velocity. +Y is
    // downward in Urban Assault, so positive gravity increases velocity.y.
    vec3d _arcGrenadeVelocity = vec3d(0.0, 0.0, 0.0);
    float _arcGrenadeGravity = 9.80665f;

    // OpenNeoUA custom artillery shell state (only meaningful when _isArtilleryShellProjectile).
    bool  _isArtilleryShellProjectile = false;
    vec3d _artilleryShellStartPos;
    vec3d _artilleryShellTargetPos;
    int   _artilleryShellElapsed    = 0;
    int   _artilleryShellFlightTime = 0;
    float _artilleryShellArcHeight  = 0.0;
    bool  _artilleryShellImpactOnSurface = false;
    // OpenNeoUA custom: a shot digs at most one terrain crater.
    bool  _impactCraterMade = false;
    // OpenNeoUA custom: a shot stuck on a surface for delay_time marks the ground only when
    // it detonates; this is the direction it flew, to find that surface again at the end.
    bool  _pendingWorldMark = false;
    vec3d _pendingWorldMarkDir;
    bool  _artilleryShellVerticalBarrage = false;
    bool  _artilleryShellVerticalTransferred = false;
    vec3d _artilleryShellVerticalApexOffset;
    int   _artilleryShellVerticalAscentTime = 0;
    int   _artilleryShellVerticalFallStartTime = 0;
    int   _artilleryShellVerticalDescentTime = 0;
    std::array<int, 2> _artilleryShellTransferFadeInOut{};
    // OpenNeoUA Orbiter state (meaningful only while _orbiterState != ORBITER_OFF).
    // FLIGHT = launched: the classic projectile path flies it until it hits a unit.
    enum OrbiterState { ORBITER_OFF = 0, ORBITER_GUARD, ORBITER_FLIGHT, ORBITER_SIEGE };
    int _orbiterState = ORBITER_OFF;
    int32_t _orbiterCarrierGid = 0;
    int32_t _orbiterTargetGid = 0;
    int _orbiterFadeIn = 0;
    int _orbiterFadeElapsed = 0;
    int _orbiterBaseEnergy = 0;
    int _orbiterStrikeIndex = 0;
    int _orbiterSiegeElapsed = 0;
    int _orbiterSiegeTimeLimit = 0;
    World::Orbiter::Rng _orbiterRng;
    World::Orbiter::Guard _orbiterGuard;
    World::Orbiter::Siege _orbiterSiege;
    bool _orbiterInside = false;      // the orbiter is inside the besieged unit's collision (entered, not yet left)
    bool _orbiterPassStruck = false;  // the current pass already struck at the entry surface
    bool _orbiterFinalPass = false;   // this pass is the last strike: it detonates where it leaves the surface
    bool _orbiterExiting = false;     // flying straight on through the body towards the exit surface
    float _orbiterExitTravel = 0.0f;  // distance flown since the last centre crossing (safety limit)
    int _orbiterSlot = 0;             // place on the guard ring (orbiter_guard_speed / chaos)
    int _orbiterSlotCount = 1;
    int _orbiterStrikeCount = 1;      // rolled at launch

    World::TWeaponTracerConfig _weaponTracer;
    bool _weaponTracerStarted = false;
    uint32_t _weaponTracerVisualSeed = 0;
    std::deque<TWeaponTracerPoint> _weaponTracerPoints;
};

#endif // YMISSILE_H_INCLUDED
