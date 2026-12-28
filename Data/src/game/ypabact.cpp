// Core of NC_STACK_ypabact: construction, Init/Deinit, unit guns, target copy and parameters.
// The rest of the class lives in feature files next to this one:
//   AI and combat decisions ......... ypabact_ai.cpp
//   player control .................. ypabact_user.cpp
//   movement, collisions, crashes ... ypabact_physics.cpp
//   damage, death, plasma ... ypabact_damage.cpp
//   weapons (missiles, minigun) ..... ypabact_weapons.cpp
//   laser / artillery / kamikaze / carrier / radial shot / fire trigger area / projectile / recoil / status FX / camera / control:
//   ypabact_<feature>.cpp
// Shared helpers and constants are declared in ypabact_internal.h.
// Split from this file:
//   ypabact_update.cpp - Per-frame unit update and rendering
//   ypabact_lifecycle.cpp - Targets, subjects, state requests, renewal, creation/beaming time updates, sector visibility and network updates
//   ypabact_state.cpp - State machine (SetStateInternal), viewer switching and property setters/getters
//   shared declarations: ypabact_parts.h
#include "game/ypabact_internal.h"
#include "system/gametime.h"
#include "game/ypabact_parts.h"

int ypabact_id = 1;

double ypabact_GetArcGrenadeGravity(const World::TWeapProto &wproto)
{
    return std::isfinite(wproto.grenade_arc_gravity) &&
           wproto.grenade_arc_gravity > 0.0f
               ? std::min((double)wproto.grenade_arc_gravity, 1000.0)
               : 9.80665;
}

bool ypabact_TrySolveArcGrenadeDirection(
    const vec3d &launchPos, const vec3d &targetPos,
    const World::TWeapProto &wproto, vec3d *outDirection)
{
    if ( !outDirection ||
         !std::isfinite(launchPos.x) || !std::isfinite(launchPos.y) ||
         !std::isfinite(launchPos.z) || !std::isfinite(targetPos.x) ||
         !std::isfinite(targetPos.y) || !std::isfinite(targetPos.z) ||
         !std::isfinite(wproto.start_speed) || wproto.start_speed <= 0.0f )
    {
        return false;
    }

    const double speed = (double)wproto.start_speed;
    const double gravity = ypabact_GetArcGrenadeGravity(wproto);
    const double deltaX = (double)targetPos.x - launchPos.x;
    const double deltaZ = (double)targetPos.z - launchPos.z;
    const double horizontalWorld = std::sqrt(deltaX * deltaX + deltaZ * deltaZ);
    const double verticalUp = ((double)launchPos.y - targetPos.y) /
                              YPABACT_MISSILE_DISTANCE_SCALE;

    if ( horizontalWorld <= 0.001 )
    {
        if ( std::fabs(verticalUp) <= 0.001 )
            return false;

        const double maxUp = speed * speed / (2.0 * gravity);
        if ( verticalUp > maxUp )
            return false;

        *outDirection = vec3d::OY(-1.0f);
        return true;
    }

    const double horizontal = horizontalWorld /
                              YPABACT_MISSILE_DISTANCE_SCALE;
    const double speedSquared = speed * speed;
    const double discriminant =
        speedSquared * speedSquared -
        gravity * (gravity * horizontal * horizontal +
                   2.0 * verticalUp * speedSquared);
    const double tolerance =
        std::max(1.0, speedSquared * speedSquared) * 1.0e-10;

    if ( discriminant < -tolerance )
        return false;

    const double root = std::sqrt(std::max(0.0, discriminant));
    const double denominator = gravity * horizontal;
    if ( denominator <= 0.0 || !std::isfinite(denominator) )
        return false;

    const double lowAngle = std::atan((speedSquared - root) / denominator);
    const double highAngle = std::atan((speedSquared + root) / denominator);
    const double preferredDegrees =
        std::isfinite(wproto.grenade_arc_angle) &&
        wproto.grenade_arc_angle > 0.0f
            ? std::min((double)wproto.grenade_arc_angle, 89.0)
            : 0.0;
    const double preferred = preferredDegrees * C_PI_180;
    const double launchAngle =
        std::fabs(highAngle - preferred) < std::fabs(lowAngle - preferred)
            ? highAngle : lowAngle;

    const double horizontalCos = std::cos(launchAngle);
    const double horizontalSin = std::sin(launchAngle);
    vec3d direction((float)(deltaX / horizontalWorld * horizontalCos),
                    (float)-horizontalSin,
                    (float)(deltaZ / horizontalWorld * horizontalCos));

    if ( direction.normalise() <= 0.001f )
        return false;

    *outDirection = direction;
    return true;
}

bool ypabact_ComputeArcGrenadeGroundAim(
    NC_STACK_ypabact *bact, const World::TWeapProto &wproto,
    const vec3d &muzzle, const vec3d &aimDir, vec3d *outLaunchDir)
{
    if ( !bact || !bact->getBACT_pWorld() || !wproto.IsArcGrenade() ||
         !(wproto.start_speed > 0.0f) || !outLaunchDir )
        return false;

    vec3d aim = aimDir;
    if ( aim.normalise() <= 0.001f )
        return false;

    // Longest possible flight on flat ground (45 degrees): the ray never needs to
    // go much further than this, anything beyond is out of reach anyway.
    const double maxRange = (double)wproto.start_speed * wproto.start_speed /
                            ypabact_GetArcGrenadeGravity(wproto) *
                            YPABACT_MISSILE_DISTANCE_SCALE;

    ypaworld_arg136 trace;
    trace.stPos = muzzle;
    trace.vect = aim * (float)std::min(maxRange * 3.0 + 1000.0, 30000.0);
    trace.flags = 0;
    bact->getBACT_pWorld()->ypaworld_func149(&trace);

    if ( trace.isect &&
         ypabact_TrySolveArcGrenadeDirection(muzzle, trace.isectPos, wproto, outLaunchDir) )
        return true;

    // Sky or out of reach: 45 degrees along the heading of the aim.
    vec3d heading(aim.x, 0.0f, aim.z);
    if ( heading.normalise() <= 0.001f )
    {
        heading = vec3d(bact->_rotation.AxisZ().x, 0.0f, bact->_rotation.AxisZ().z);
        if ( heading.normalise() <= 0.001f )
            heading = vec3d::OZ(1.0f);
    }

    const float c45 = 0.70710678f;
    *outLaunchDir = heading * c45;
    outLaunchDir->y = -c45;
    return true;
}

float NC_STACK_ypabact::ReadPowerStationEnergyMultiplier()
{
    std::string value = System::IniConf::GamePowerStationEnergyMultiplier.Get<std::string>();
    if ( value.empty() || value.find(',') != std::string::npos )
        return 1.0f;

    try
    {
        size_t pos = 0;
        float multiplier = std::stof(value, &pos);
        if ( value.find_first_not_of(" \t\r\n", pos) != std::string::npos ||
             !isfinite(multiplier) || multiplier < 0.0f )
            return 1.0f;

        return multiplier;
    }
    catch (...)
    {
        return 1.0f;
    }
}

float ypabact_ReadNonNegativeFloatIni(Common::Ini::Key &key, float dflt)
{
    std::string value = key.Get<std::string>();
    if ( value.empty() || value.find(',') != std::string::npos )
        return dflt;

    try
    {
        size_t pos = 0;
        float parsed = std::stof(value, &pos);
        if ( value.find_first_not_of(" \t\r\n", pos) != std::string::npos || parsed < 0.0f )
            return dflt;

        return parsed;
    }
    catch (...)
    {
        return dflt;
    }
}

bool ypabact_ReadAbsoluteOrPercentIni(Common::Ini::Key &key,
                                                World::TAbsoluteOrPercent *out,
                                                float maxPercent)
{
    if ( !out || !key.WasSet )
        return false;

    World::TAuthoredScalar parsed;
    if ( !World::ParseAuthoredScalar(key.Get<std::string>(), parsed) ||
         !std::isfinite(parsed.value) || parsed.value < 0.0f )
    {
        return false;
    }

    out->defined = true;
    out->percent = parsed.percent;
    out->value = parsed.percent ? std::min(parsed.value, maxPercent) : parsed.value;
    return true;
}

mat3x3 ypabact_BuildProjectileVisualTangent(const NC_STACK_ypabact *bact,
                                                   const vec3d &visualVelocityLocal)
{
    if ( !bact )
        return mat3x3::Ident();

    // Missile integration advances the physical center by speed * dt * 6.
    // Convert that world-space center velocity back into projectile-local space
    // and add the derivative of the render-only motion. The resulting vector is
    // the tangent of the rendered curve, never a gameplay velocity.
    const vec3d centerVelocityWorld = bact->_fly_dir * (bact->_fly_dir_length * 6.0);
    const vec3d centerVelocityLocal = bact->_rotation.Transform(centerVelocityWorld);
    vec3d tangent = centerVelocityLocal + visualVelocityLocal;

    const double tangentLength = tangent.length();
    if ( tangentLength <= 0.000001 )
        return mat3x3::Ident();
    tangent /= tangentLength;

    const vec3d forwardAxis(0.0, 0.0, 1.0);
    double alignment = forwardAxis.dot(tangent);
    alignment = std::max(-1.0, std::min(alignment, 1.0));

    vec3d axis = forwardAxis * tangent;
    const double axisLength = axis.length();
    if ( axisLength <= 0.000001 )
        return alignment < 0.0 ? mat3x3::RotateX(C_PI) : mat3x3::Ident();

    axis /= axisLength;
    return mat3x3::AxisAngle(axis, std::acos(alignment)).Transpose();
}

float ypabact_GetDamagedThresholdEnergy(const NC_STACK_ypabact *bact)
{
    if ( !bact || !bact->_damaged_fx.threshold.defined ||
         bact->_damaged_fx.threshold.value <= 0.0f )
        return 0.0f;

    if ( bact->_damaged_fx.threshold.percent )
    {
        if ( bact->_energy_max <= 0 )
            return 0.0f;
        return (float)bact->_energy_max *
               (std::min(bact->_damaged_fx.threshold.value, 100.0f) * 0.01f);
    }

    return bact->_damaged_fx.threshold.value;
}

bool NC_STACK_ypabact::ShouldHideFromStrategicUI() const
{
    if ( _isUnitGunChild || _isDummy )
        return true;

    if ( _bact_type != BACT_TYPES_GUN )
        return false;

    const NC_STACK_ypagun *gun = dynamic_cast<const NC_STACK_ypagun *>(this);
    return gun && (gun->_gunFlags & NC_STACK_ypagun::GUN_FLAGS_ROBO);
}

bool NC_STACK_ypabact::IsExposedModule() const
{
    if ( _isUnitGunChild && _parent && _parent != this )
    {
        for (const World::TRoboGun &unitGun : _parent->_unitGuns)
            if ( unitGun.gun_obj == this )
                return unitGun.showUi != 0;
        return false;
    }

    if ( _bact_type != BACT_TYPES_GUN || !_host_station || !IsRoboGunOf(_host_station) )
        return false;

    for (const World::TRoboGun &roboGun : _host_station->GetGuns())
        if ( roboGun.gun_obj == this )
            return roboGun.showUi != 0;

    return false;
}

bool ypabact_CanUseGameplayStatusMechanics(NC_STACK_ypabact *bact, bool allowCreate)
{
    // Gameplay status mechanics must not depend on strategic/UI visibility.
    // Some real gameplay actors, such as host/flak/attached gun objects, may be
    // intentionally hidden from strategic UI while still being valid damageable
    // actors. UI code can still filter them separately before rendering icons.
    // Direct-parent debuff inheritance is the intentional exception for CREATE:
    // freshly generated children must receive the inherited state during genesis.
    return bact &&
           bact->getBACT_pWorld() &&
           bact->_owner != World::OWNER_0 &&
           bact->_energy > 0 &&
           bact->_energy_max > 0 &&
           bact->_bact_type != BACT_TYPES_MISSLE &&
           bact->_status != BACT_STATUS_DEAD &&
           (allowCreate || bact->_status != BACT_STATUS_CREATE) &&
           bact->_status != BACT_STATUS_BEAM &&
           !(bact->_status_flg & (BACT_STFLAG_DEATH1 | BACT_STFLAG_DEATH2 | BACT_STFLAG_NORENDER));
}

NC_STACK_ypabact *ypabact_FindLiveBactByGid(World::RefBactList &list, int32_t gid)
{
    for (NC_STACK_ypabact *unit : list)
    {
        if ( unit->_gid == gid )
        {
            if ( unit->_kidRef.IsListType(World::BLIST_CACHE) || unit->_status == BACT_STATUS_DEAD )
                return nullptr;

            return unit;
        }

        NC_STACK_ypabact *kid = ypabact_FindLiveBactByGid(unit->_kidList, gid);
        if ( kid )
            return kid;
    }

    return nullptr;
}

// Puts the per-unit state of the OpenNeoUA features (spawning, at-death effects, radial shot,
// artillery shell, laser, kamikaze) back to its defaults. Shared by the constructor, Init and Renew.
void NC_STACK_ypabact::ResetFeatureRuntimeState()
{
    _spawn_units = 0;
    _spawn_vehicle.clear();
    _spawn_interval = 5000;
    _spawn_trigger_radius = 0.0;
    _spawn_random_pos = 0.0;
    _spawn_offset = vec3d(0.0, 0.0, 0.0);
    _spawn_max_active = 0;
    _spawn_count = 1;
    _spawn_instant = 0;
    _spawn_last_time = 0;
    _at_death_spawn_units = 0;
    _at_death_spawn = World::TDeathSpawnConfig();
    _at_death_spawn_owner = -1;
    _at_death_spawn_done = false;
    _at_death_spawn_protection_end_time = 0;
    _at_death_spawn_restore_vulnerable = false;
    _at_death_push_force = 0.0f;
    _at_death_push_radius = 0.0f;
    _at_death_push_falloff = 0;
    _at_death_energy = 0;
    _at_death_energy_radius = 0.0f;
    _at_death_energy_falloff = 0;
    _carrier_spawn_root_gid = 0;
    _carrier_spawn_root_vehicle = 0;
    _carrier_spawned_gids.clear();
    _orbiter_weapon = 0;
    _orbiter_count = -1;
    _orbiter_next_spawn_time = 0;
    _orbiter_attack_gid = 0;
    _orbiter_next_launch_time = 0;
    _radial_shot_enable = 0;
    _radial_shot_weapon = 0;
    _radial_shot_trigger_radius = 0.0;
    _radial_shot_interval = 1000;
    _radial_shot_shots = 12;
    _radial_shot_vp_launch = -1;
    _radial_shot_3ds_launch.clear();
    _radial_shot_base_launch.clear();
    _radial_shot_fire_mode = 0;
    _radial_shot_sequence_delay = 100;
    _radial_shot_mode = 0;
    _radial_shot_horizontal_angle_set = false;
    _radial_shot_horizontal_angle_min = 0.0;
    _radial_shot_horizontal_angle_max = 360.0;
    _radial_shot_vertical_angle_set = false;
    _radial_shot_vertical_angle_min = -10.0;
    _radial_shot_vertical_angle_max = 45.0;
    _radial_shot_sequence_active = false;
    _radial_shot_sequence_shots_fired = 0;
    _radial_shot_next_shot_time = 0;
    _radial_shot_next_activation_time = 0;
    _radial_shot_at_death_done = false;
    _artillery_shell_barrage_active = false;
    _artillery_shell_shots_remaining = 0;
    _artillery_shell_next_shot_time = 0;
    _artillery_shell_next_activation_time = 0;
    _artillery_shell_next_scan_time = 0;
    _artillery_shell_target_center = vec3d(0.0, 0.0, 0.0);
    _artillery_shell_has_pending = false;
    _artillery_shell_pending_target = vec3d(0.0, 0.0, 0.0);
    StopLaser();
    _kamikaze_triggered = false;
    _kamikaze_ground_decals_handled = false;
    _destroyedCraterMade = false;
}

NC_STACK_ypabact::NC_STACK_ypabact()
: _kidList(this, GetKidRefNode, World::BLIST_KIDS)
{
    _wrldSize = vec2d();
    _wrldSectors = Common::Point();
    _bact_type = 0;
    _gid = 0;
    _vehicleID = 0;
    _mimic_disguise_vehicleID = 0;
    _bflags = 0;
    _commandID = 0;
    _host_station = nullptr;
    _isGenesisProduced = false;
    _genesisExitPending = false;
    _genesisGroundChecked = false;
    _parent = nullptr;

    _soundFlags = 0;
    _volume = 0;
    _pitch_max = 0.0;
    _energy = 0;
    _energy_max = 0;
    ResetBuffState();
    _invulnerable = false;
    _reload_const = 0;
    _shield = 0;
    _radar = 0;
    _owner = 0;
    _aggr = 0;
    _status = BACT_STATUS_NOPE;
    _status_flg = 0;
    _primTtype = 0;
    _secndTtype = 0;
    _primT_cmdID = 0;
    _secndT_cmdID = 0;
    _primT.pbact = nullptr;
    _secndT.pbact = nullptr;
    _adist_sector = 0.0;
    _adist_bact = 0.0;
    _sdist_sector = 0.0;
    _sdist_bact = 0.0;
    _ai_attack_range = 0.0f;
    _ai_retreat_start_range = 0.0f;
    _ai_retreat_stop_range = 0.0f;
    _unifiedAICombatDistance = false;
    _current_waypoint = 0;
    _waypoints_count = 0;
    _m_cmdID = 0;
    _m_owner = 0;
    _fe_cmdID = 0;
    _fe_time = 0;
    _mass = 0.0;
    _base_force = 0.0;
    _base_maxrot = 0.0;
    _force = 0.0;
    _airconst = 0.0;
    _airconst_static = 0.0;
    _maxrot = 0.0;
    _viewer_horiz_angle = 0.0;
    _viewer_vert_angle = 0.0;
    _viewer_max_up = 0.0;
    _viewer_max_down = 0.0;
    _viewer_max_side = 0.0;
    _thraction = 0.0;
    _fly_dir_length = 0.0;
    _groundBounceStart = -1;
    _fallDamageAirborne = false;
    _fallDamageConsumed = false;
    _recoilVisualStartOffset = vec3d(0.0, 0.0, 0.0);
    _recoilVisualPeakOffset = vec3d(0.0, 0.0, 0.0);
    _recoilVisualStartPitch = 0.0f;
    _recoilVisualPeakPitch = 0.0f;
    _recoilVisualPhaseStartTime = 0;
    _recoilVisualKickEndTime = 0;
    _recoilVisualHoldEndTime = 0;
    _recoilVisualReturnEndTime = 0;
    _recoilAiRecoveryEndTime = 0;
    _recoilPlayerRecoveryEndTime = 0;
    _recoilPushVel = vec3d(0.0, 0.0, 0.0);
    _height = 0.0;
    _player_max_altitude_above_ground = 0.0;
    _vp_scale = vec3d(1.0, 1.0, 1.0);
    _vp_tint = World::TVisualTint();
    _vp_rotation = vec3d(0.0, 0.0, 0.0);
    _vp_spin_strength = vec3d(0.0, 0.0, 0.0);
    _vp_trail_scale = vec3d(1.0, 1.0, 1.0);
    _vp_trail_tint = World::TVisualTint();
    _vp_trail_spin_strength = vec3d(0.0, 0.0, 0.0);
    ypabact_ResetDamagedFX(this);
    _particle_fx_next_time = 0;
    _particle_fx_persistent_id = 0;
    _particle_fx_emitter_id = 0;
    _damaged_force_malus = 0.0;
    _damaged_maxrot_malus = 0.0;
    _damaged_mgun_shot_time_malus = 0.0;
    _damaged_shot_time_malus = 0.0;
    _damaged_snd_pitch_multiplier = 1.0;
    _damaged_fx_active = false;
    ResetDebuffState();
    _debuff_soundcarrier.Clear();
    _player_launch_shake_carrier.Clear();
    _mgun_recoil_shake = TSndFxPosParam();
    _mgun_recoil_shake_carrier.Clear();
    _laser_launch_soundcarrier.Clear();
    _mimic_soundcarrier.Clear();

    _vp_active = 0;

    _vp_extra_mode = 0;

    _radius = 0.0;
    _viewer_radius = 0.0;
    _overeof = 0.0;
    _overeofAuto = false;
    _overeofScript = false;
    _viewer_overeof = 0.0;
    _cockpit_camera_offset = vec3d(0.0, 0.0, 0.0);
    _cockpit_camera_offset_defined = false;
    _cockpit_gun_camera_recoil = 0.0f;
    _mgun_decal_enable = false;
    _mgun_decal = World::TChainFXConfig();
    _clock = 0;
    _debugVisualTimeOffset = 0;
    _debugPlayerProjectile = false;
    _AI_time1 = 0;
    _AI_time2 = 0;
    _search_time1 = 0;
    _search_time2 = 0;
    _scale_time = 0;
    _brkfr_time = 0;
    _brkfr_time2 = 0;
    _newtarget_time = 0;
    _assess_time = 0;
    _waitCol_time = 0;
    _slider_time = 0;
    _dead_time = 0;
    _beam_time = 0;
    _energy_time = 0;
    _weapon = 0;
    _extra_weapons = {0, 0, 0};
    _weapon_player_switch_mode = World::TVhclProto::WEAPON_PLAYER_SWITCH_MODE_SEQUENCE;
    _weapon_ai_switch_mode = World::TVhclProto::WEAPON_AI_SWITCH_MODE_SEQUENCE;
    _weapon_slot_index = 0;
    _current_weapon_id = -1;
    _current_weapon_source_slot = 0;
    _userHomingPrimaryTargetGid = 0;
    _userHomingTargetCycleRequested = false;
    _alternativeViewActive = false;
    _weapon_flags = 0;
    _mgun = 0;
    _mgun_set = false;
    _mgun_shot_time = 0;
    _mgun_shot_time_user = 0;
    _workshopApplied = false;
    _workshopBuildingId = -1;
    _upgradeAttack = 1.0f;
    _upgradeAttackSpeed = 1.0f;
    _upgradeSupportLevel = 0;
    _mgun_vp_dead = 0;
    _mgun_vp_megadeth = 0;
    _mgun_3ds_dead.clear();
    _mgun_3ds_megadeth.clear();
    _mgun_base_dead.clear();
    _mgun_base_megadeth.clear();
    _mgun_energy = 0.0;
    _mgun_angle = 0.0;
    _mgun_energy_set = false;
    _mgun_cockpit_camera_recoil = 0.0f;
    _mgun_angle_set = false;
    _vehicle_fire_vp_end_time = 0;
    _weapon_spread_x = 0.0;
    _weapon_spread_y = 0.0;
    _weapon_spread_z = 0.0;
    _weapon_arc_x = 0.0;
    _weapon_arc_y = 0.0;
    _weapon_cone_xy = 0.0;
    _mgun_spread_x = 0.0;
    _mgun_spread_y = 0.0;
    _num_weapons = 0;
    _num_targets = 0;
    _mgun_fire_energy_cost = 0.0f;
    _mgun_fire_energy_cost_defined = false;
    _num_weapons_snd_events = 0;
    _weapon_projectile_counts = {0, 0, 0, 0};
    _weapon_projectile_count_maxs = {0, 0, 0, 0};
    _weapon_time = 0;
    ResetProgressiveWeaponFireRate();
    _fire_x_mode = World::TVhclProto::FIRE_X_MODE_VANILLA;
    _fire_x_start = 0.0;
    _fire_x_step = 0.0;
    _fire_x_slots = 0;
    _fire_x_advanced = false;
    _fire_x_slot_index = 0;
    _fire_x_random_seeded = false;
    _fire_x_random_state = 0;
    _fire_x_random_order.clear();
    _gun_angle = 0.0;
    _gun_angle_user = 0.0;
    _gun_leftright = 0.0;
    _gun_radius = 0.0;
    _gun_power = 0.0;
    _mgun_time = 0;
    _mgun_energy_cost_time = 0;
    _salve_counter = 0;
    _kill_after_shot = 0;
    _suicide_handoff_wait_fire_release = false;
    ResetFeatureRuntimeState();
    _gunDisplayName.clear();
    _unitGunsParentRotation = mat3x3::Ident();
    _unitGunsSpawned = false;
    _unitGunsHaveParentRotation = false;
    _isUnitGunChild = false;
    _unitGunNoSwitch = false;
    _isDummy = false;
    _collNodes = World::rbcolls();
    _manualCompoundBroadRadius = -1.0f;
    _heading_speed = 0.0;
    _killer = nullptr;
    _killer_owner = 0;
    _reb_count = 0;
    _atk_ret = 0;
    _lastFrmStamp = 0;
    _scale_start = 0.0;
    _scale_speed = 0.0;
    _scale_accel = 0.0;
    _scale_duration = 0;
    _scale_pos = 0;
    _scale_delay = 0;

    for (NC_STACK_base *& vp_fx : _vp_fx_models)
        vp_fx = nullptr;


    _oflags = 0;
    _yls_time = 0;

    _world = nullptr;
    _deinitInProgress = false;
}

NC_STACK_ypabact::~NC_STACK_ypabact() = default;

size_t NC_STACK_ypabact::Init(IDVList &stak)
{
    if ( !NC_STACK_nucleus::Init(stak) )
        return 0;

    _attackersList.clear();
    _kidList.clear();
    _missiles_list.clear();

    _gid = ypabact_id;
    _bact_type = BACT_TYPES_BACT;
    _host_station = nullptr;
    _isGenesisProduced = false;
    _genesisExitPending = false;
    _genesisGroundChecked = false;
    _viewer_rotation = mat3x3::Ident();
    _fly_dir = vec3d(0.0, 0.0, 0.0);
    _fly_dir_length = 0;
    _recoilVisualStartOffset = vec3d(0.0, 0.0, 0.0);
    _recoilVisualPeakOffset = vec3d(0.0, 0.0, 0.0);
    _recoilVisualStartPitch = 0.0f;
    _recoilVisualPeakPitch = 0.0f;
    _recoilVisualPhaseStartTime = 0;
    _recoilVisualKickEndTime = 0;
    _recoilVisualHoldEndTime = 0;
    _recoilVisualReturnEndTime = 0;
    _recoilAiRecoveryEndTime = 0;
    _recoilPlayerRecoveryEndTime = 0;
    _recoilPushVel = vec3d(0.0, 0.0, 0.0);
    _deinitInProgress = false;
    _target_vec = vec3d(0.0, 0.0, 0.0);




    ypabact_id++;

    _rotation = _viewer_rotation;

    _mass = 400.0;
    _base_force = 5000.0;
    _base_maxrot = 0.5;
    _force = 5000.0;
    _airconst = 500.0;
    _maxrot = 0.5;
    _height = 150.0;
    _radius = 20.0;
    _viewer_radius = 40.0;
    _overeof = 10.0;
    _overeofAuto = false;
    _overeofScript = false;
    _viewer_overeof = 40.0;
    _cockpit_camera_offset = vec3d(0.0, 0.0, 0.0);
    _cockpit_camera_offset_defined = false;
    _cockpit_gun_camera_recoil = 0.0f;
    _mgun_decal_enable = false;
    _mgun_decal = World::TChainFXConfig();
    _energy = 10000;
    _shield = 0;
    _heading_speed = 0.7;
    _yls_time = 3000;
    _aggr = 50;
    _energy_max = 10000;
    _invulnerable = false;
    ypabact_ResetDamagedFX(this);
    _vp_scale = vec3d(1.0, 1.0, 1.0);
    _vp_tint = World::TVisualTint();
    _vp_rotation = vec3d(0.0, 0.0, 0.0);
    _vp_spin_strength = vec3d(0.0, 0.0, 0.0);
    _vp_trail_scale = vec3d(1.0, 1.0, 1.0);
    _vp_trail_tint = World::TVisualTint();
    _vp_trail_spin_strength = vec3d(0.0, 0.0, 0.0);
    _particle_fx_next_time = 0;
    _particle_fx_persistent_id = 0;
    _particle_fx_emitter_id = 0;
    _damaged_force_malus = 0.0;
    _damaged_maxrot_malus = 0.0;
    _damaged_mgun_shot_time_malus = 0.0;
    _damaged_shot_time_malus = 0.0;
    _damaged_snd_pitch_multiplier = 1.0;
    _damaged_fx_active = false;
    ResetDebuffState();
    _fire_x_slot_index = 0;
    _fire_x_random_seeded = false;
    _fire_x_random_state = 0;
    _fire_x_random_order.clear();
    _debuff_soundcarrier.Clear();
    _player_launch_shake_carrier.Clear();
    _mgun_recoil_shake = TSndFxPosParam();
    _mgun_recoil_shake_carrier.Clear();
    _laser_launch_soundcarrier.Clear();
    _mgun_soundcarrier.Clear();
    _mimic_soundcarrier.Clear();
    _mgun_sound_index = 0;
    _vehicle_fire_vp_end_time = 0;
    // The player limit is altitude above the current sector terrain and keeps
    // the vanilla 1600 default. The optional AI ceiling is read globally.
    _player_max_altitude_above_ground = ypabact_ReadPlayerMaxAltitudeAboveGround();
    _gun_radius = 5.0;
    _gun_power = 4000.0;
    ResetFeatureRuntimeState();
    _unitGuns.clear();
    _gunDisplayName.clear();
    _unitGunsParentRotation = mat3x3::Ident();
    _unitGunsSpawned = false;
    _unitGunsHaveParentRotation = false;
    _isUnitGunChild = false;
    _unitGunNoSwitch = false;
    _isDummy = false;
    _collNodes = World::rbcolls();
    _manualCompoundBroadRadius = -1.0f;
    _adist_sector = 800.0;
    _adist_bact = 650.0;
    _sdist_sector = 200.0;
    _sdist_bact = 100.0;
    _oflags = BACT_OFLAG_EXACTCOLL;

    _world = stak.Get<NC_STACK_ypaworld *>(BACT_ATT_WORLD, nullptr);// get ypaworld

    if ( _world )
    {
        for( auto& it : stak )
        {
            IDVPair &val = it.second;

            if ( !val.Skip )
            {
                switch (val.ID)
                {
                case BACT_ATT_VIEWER:
                {
                    uamessage_viewer viewMsg;

                    if ( val.Get<int32_t>() )
                    {
                        _world->ypaworld_func131(this); //Set current bact

                        _oflags |= BACT_OFLAG_VIEWER;

                        if ( _world->_isNetGame )
                            viewMsg.view = 1;

                        SFXEngine::SFXe.startSound(&_soundcarrier, 8);
                    }
                    else
                    {
                        _oflags &= ~BACT_OFLAG_VIEWER;

                        if ( _world->_isNetGame )
                            viewMsg.view = 0;

                        SFXEngine::SFXe.sub_424000(&_soundcarrier, 8);
                    }

                    if ( _world->_isNetGame ) // Network message send routine?
                    {
                        viewMsg.msgID = UAMSG_VIEWER;
                        viewMsg.owner = _owner;
                        viewMsg.classID = _bact_type;
                        viewMsg.id = _gid;

                        if ( viewMsg.classID == BACT_TYPES_MISSLE )
                        {
                            NC_STACK_ypamissile *miss = dynamic_cast<NC_STACK_ypamissile *>(this);
                            viewMsg.launcher = miss->GetLauncherBact()->_gid;
                        }

                        _world->NetBroadcastMessage(&viewMsg, sizeof(viewMsg), true);
                    }
                }
                break;

                case BACT_ATT_INPUTTING:
                    if ( val.Get<int32_t>() )
                    {
                        _oflags |= BACT_OFLAG_USERINPT;
                        _world->setYW_userVehicle(this);
                    }
                    else
                    {
                        _oflags &= ~BACT_OFLAG_USERINPT;
                    }
                    break;

                case BACT_ATT_EXACTCOLL:
                    setBACT_exactCollisions(val.Get<bool>());
                    break;

                case BACT_ATT_BACTCOLL:
                    setBACT_bactCollisions ( val.Get<bool>() );
                    break;

                case BACT_ATT_AIRCONST:
                    setBACT_airconst(val.Get<int32_t>());
                    break;

                case BACT_ATT_LANDINGONWAIT:
                    setBACT_landingOnWait ( val.Get<bool>() );
                    break;

                case BACT_ATT_YOURLS:
                    setBACT_yourLastSeconds(val.Get<int32_t>());
                    break;

                case BACT_ATT_VISPROT:
                    SetVP( val.Get<NC_STACK_base *>());
                    break;

                case BACT_ATT_AGGRESSION:
                    setBACT_aggression(val.Get<int32_t>());
                    break;

                case BACT_ATT_EXTRAVIEWER:
                    setBACT_extraViewer ( val.Get<bool>() );
                    break;

                case BACT_ATT_ALWAYSRENDER:
                    setBACT_alwaysRender ( val.Get<bool>() );
                    break;

                default:
                    break;
                }
            }
        }
    }

    _tForm.Pos = _position;

    _tForm.SclRot = _rotation;

    _status = BACT_STATUS_NORMAL;

    _wrldSectors = _world->GetMapSize();

    _wrldSize = World::SectorIDToPos2( _wrldSectors );

    return 1;
}

size_t NC_STACK_ypabact::Deinit()
{
    CrashDiag::Breadcrumb("UNIT_DELETE", "gid=%d vehicle=%d owner=%d status=%d flags=0x%x",
                           _gid, _vehicleID, _owner, _status, _status_flg);
    if (_world && _world->_collisionScene) _world->_collisionScene->Forget(this);
    if (_world) std::erase(_world->_mobileGenerators, this);
    _deinitInProgress = true;
    SFXEngine::SFXe.StopCarrier(&_soundcarrier);
    SFXEngine::SFXe.StopCarrier(&_debuff_soundcarrier);
    SFXEngine::SFXe.StopCarrier(&_player_launch_shake_carrier);
    SFXEngine::SFXe.StopCarrier(&_mgun_recoil_shake_carrier);
    SFXEngine::SFXe.StopCarrier(&_laser_launch_soundcarrier);
    SFXEngine::SFXe.StopCarrier(&_laser_soundcarrier);
    SFXEngine::SFXe.StopCarrier(&_laser_hit_soundcarrier);
    SFXEngine::SFXe.StopCarrier(&_mgun_soundcarrier);
    SFXEngine::SFXe.StopCarrier(&_mimic_soundcarrier);
    ResetDebuffState();
    _fire_x_mode = World::TVhclProto::FIRE_X_MODE_VANILLA;
    _fire_x_start = 0.0;
    _fire_x_step = 0.0;
    _fire_x_slots = 0;
    _fire_x_advanced = false;
    _fire_x_slot_index = 0;
    _fire_x_random_seeded = false;
    _fire_x_random_state = 0;
    _fire_x_random_order.clear();

    _status_flg |= BACT_STFLAG_CLEAN;

    if ( !(_status_flg & BACT_STFLAG_DEATH1) )
    {
        if ( _world && _world->IsLevelTeardownInProgress() )
        {
            // Level teardown is destruction, not a gameplay death. DeleteLevel
            // already owns the whole hierarchy, so death hooks must not damage,
            // spawn, fire or reparent objects while its lists are being erased.
            _status = BACT_STATUS_DEAD;
            _status_flg |= BACT_STFLAG_DEATH1;
        }
        else
            Die();
    }

    if ( _pSector )
        _cellRef.Detach();

    _kidRef.Detach();

    // OpenNeoUA follow_carcass: a removed unit must never leave its trajectory
    // partner pointing at freed memory.
    ClearCarcassLink();

    CleanupUnitGuns(true);

    while (!_kidList.empty())
        _kidList.front()->Delete();

    while (!_missiles_list.empty())
    {
        _missiles_list.front()->Delete();
        _missiles_list.pop_front();
    }

    return NC_STACK_nucleus::Deinit();
}

void NC_STACK_ypabact::SetUnitGuns(const std::vector<World::TRoboGun> &guns)
{
    CleanupUnitGuns(true);

    _unitGuns = guns;

    for (World::TRoboGun &gun : _unitGuns)
        gun.gun_obj = nullptr;

    _unitGunsParentRotation = mat3x3::Ident();
    _unitGunsSpawned = _unitGuns.empty();
    _unitGunsHaveParentRotation = false;
    _overeofDirty = true;
}

void NC_STACK_ypabact::CleanupUnitGuns(bool releaseGuns, bool parentDying)
{
    for (World::TRoboGun &gun : _unitGuns)
    {
        NC_STACK_ypabact *gunObj = gun.gun_obj;
        gun.gun_obj = nullptr;

        if ( !gunObj )
            continue;

        NC_STACK_ypabact *fallback = parentDying ? _world->_userRobo : this;
        ypabact_SafeDetachControlFrom(gunObj, fallback);

        if ( (!_world || !_world->IsLevelTeardownInProgress()) &&
             !gunObj->IsDestroyed() && !(gunObj->_status_flg & BACT_STFLAG_DEATH1) )
        {
            gunObj->_killer = _killer;
            gunObj->Die();
        }

        if ( releaseGuns )
            gunObj->Release();
    }

    _unitGunsSpawned = false;
    _unitGunsHaveParentRotation = false;
}

void NC_STACK_ypabact::ClearUnitGunPointer(NC_STACK_ypabact *gunObj)
{
    for (World::TRoboGun &gun : _unitGuns)
    {
        if ( gun.gun_obj == gunObj )
        {
            gun.gun_obj = nullptr;
            _overeofDirty = true;
        }
    }
}

void NC_STACK_ypabact::UpdateUnitGuns(update_msg *)
{
    if ( _unitGuns.empty() || _isUnitGunChild || !_world )
        return;

    if ( _status == BACT_STATUS_DEAD || (_status_flg & BACT_STFLAG_DEATH1) )
    {
        CleanupUnitGuns(true);
        return;
    }

    // Mounts follow the physical body, unit_does_twist / unit_does_flux included.
    mat3x3 parentRotation = GetBodyRotation().Transpose();
    const vec3d parentOrigin = GetBodyOrigin();
    mat3x3 parentRotationDelta = mat3x3::Ident();
    bool applyParentRotationDelta = false;

    if ( !_unitGunsHaveParentRotation )
    {
        _unitGunsParentRotation = parentRotation;
        _unitGunsHaveParentRotation = true;
    }
    else
    {
        parentRotationDelta = parentRotation * _unitGunsParentRotation.Transpose();
        applyParentRotationDelta = true;
        _unitGunsParentRotation = parentRotation;
    }

    if ( !_unitGunsSpawned )
    {
        _unitGunsSpawned = true;
        _overeofDirty = true;

        for (World::TRoboGun &gun : _unitGuns)
        {
            if ( !gun.robo_gun_type )
                continue;

            ypaworld_arg146 gunReq;
            gunReq.vehicle_id = gun.robo_gun_type;
            gunReq.pos = parentOrigin + parentRotation.Transform(gun.pos);
            gunReq.skip_unit_guns = true;

            NC_STACK_ypabact *gunObj = _world->ypaworld_func146(&gunReq);
            gun.gun_obj = gunObj;
            // Mounted unit guns take the carrier's owner for the Workshop check.
            _world->ApplyWorkshopMountedUpgrades(gunObj, *this);

            if ( gunObj )
            {
                // Establish attachment identity before evaluating semantic gun_type
                // behavior (notably legacy dummy, which is fully passive only when
                // mounted as a Unit Gun/Module).
                gunObj->_isUnitGunChild = true;
                gunObj->_unitGunNoSwitch = gun.noSwitch == 1;

                if ( NC_STACK_ypagun *attachedGun = dynamic_cast<NC_STACK_ypagun *>(gunObj) )
                {
                    attachedGun->ApplyMountAngles(gun);
                    attachedGun->ypagun_func128(parentRotation.Transform(gun.dir), false);
                    attachedGun->setGUN_roboGun(1);

                    // gun_type comes from the referenced vehicle prototype.
                    // Dummy stays excluded from voluntary AI targeting; radar
                    // and power are passive but remain normal damageable targets.
                    gunObj->_isDummy = attachedGun->getGUN_fireType() == NC_STACK_ypagun::GUN_TYPE_DUMMY ||
                                       attachedGun->IsSpawner();

                    if ( attachedGun->IsPassiveModule() )
                    {
                        gunObj->_aggr = 0;
                        gunObj->setBACT_bactCollisions(false);
                    }
                }

                gunObj->_owner = _owner;
                // A Mimic tints everything mounted on it with its own mimic_tint.
                if ( _mimic_disguise_vehicleID && _vehicleID < _world->_vhclProtos.size() )
                    gunObj->_vp_tint.ApplyTarget(_world->_vhclProtos[_vehicleID].mimic_tint);
                gunObj->InheritActiveStatusFromParent(this);
                gunObj->_commandID = dword_5B1128++;
                gunObj->_host_station = nullptr;
                if ( !gunObj->_isDummy &&
                     (!dynamic_cast<NC_STACK_ypagun *>(gunObj) ||
                      !dynamic_cast<NC_STACK_ypagun *>(gunObj)->IsPassiveModule()) )
                    gunObj->_aggr = 60;
                gunObj->_gunDisplayName = gun.robo_gun_name;
                // OpenNeoUA invisible: attached guns inherit the carrier's current stealth
                // state so the whole unit cloaks/reveals as one.
                gunObj->_invisibleUnrevealed = _invisibleUnrevealed;

                if ( _world->_isNetGame )
                {
                    gunObj->_gid |= gunObj->_owner << 24;
                    gunObj->_commandID |= gunObj->_owner << 24;
                }

                AddSubject(gunObj);

                // Born with the carrier: only enter Genesis when the carrier itself
                // is actively creating in Genesis. Instant spawns (F11 cheat,
                // disable_genesis, spawn_instant) and pre-placed units keep NORMAL.
                if ( _status == BACT_STATUS_CREATE && !DisableCreationGenesis() && _scale_time > 0 )
                {
                    setState_msg createState;
                    createState.setFlags = 0;
                    createState.unsetFlags = 0;
                    createState.newStatus = BACT_STATUS_CREATE;
                    gunObj->SetState(&createState);
                    gunObj->_scale_time = std::max(1, _scale_time);
                }
            }
            else
            {
                ypa_log_out("Unable to create Unit-Gun\n");
            }
        }
    }

    for (World::TRoboGun &gun : _unitGuns)
    {
        NC_STACK_ypabact *gunObj = gun.gun_obj;

        if ( !gunObj )
            continue;

        if ( gunObj->IsDestroyed() || (gunObj->_status_flg & BACT_STFLAG_DEATH1) )
        {
            gun.gun_obj = nullptr;
            _overeofDirty = true;
            continue;
        }

        // A mounted gun is born with its carrier: while the carrier is in Genesis the gun
        // shares its remaining time and scale. Its body (collision) stays on the real mount
        // point like the carrier's full-size shape; only the drawing uses the scaled one (Update).
        const bool carrierGenesis = _status == BACT_STATUS_CREATE && gunObj->_status == BACT_STATUS_CREATE;
        if ( carrierGenesis )
        {
            gunObj->_scale_time = std::max(1, _scale_time);
            gunObj->_scale = _scale;
            // The gun's own CREATE update never sets the flag, and without it the
            // renderer ignores _scale: the gun would show full size on a tiny carrier.
            gunObj->_status_flg |= BACT_STFLAG_SCALE;
        }

        bact_arg80 posArg;
        posArg.pos = parentOrigin + parentRotation.Transform(gun.pos);
        posArg.field_C = 4;

        gunObj->_owner = _owner;
        gunObj->SetPosition(&posArg);

        if ( applyParentRotationDelta )
        {
            if ( NC_STACK_ypagun *attachedGun = dynamic_cast<NC_STACK_ypagun *>(gunObj) )
            {
                attachedGun->_rotation.SetX(parentRotationDelta.Transform(attachedGun->_rotation.AxisX()));
                attachedGun->_rotation.SetY(parentRotationDelta.Transform(attachedGun->_rotation.AxisY()));
                attachedGun->_rotation.SetZ(parentRotationDelta.Transform(attachedGun->_rotation.AxisZ()));
                attachedGun->_gunBasis = parentRotationDelta.Transform(attachedGun->_gunBasis);
                attachedGun->_gunRott = parentRotationDelta.Transform(attachedGun->_gunRott);
            }
        }

        // Passive modules skip ypagun::User_layer(), so preserve the old dummy
        // attachment camera behavior by keeping their extra-view orientation in sync.
        if ( NC_STACK_ypagun *attachedGun = dynamic_cast<NC_STACK_ypagun *>(gunObj) )
        {
            if ( attachedGun->IsPassiveModule() )
                gunObj->_viewer_rotation = gunObj->_rotation;
        }
    }
}

bool NC_STACK_ypabact::IsRoboGunOf(const NC_STACK_ypabact *host) const
{
    if ( !host || _bact_type != BACT_TYPES_GUN || host->_bact_type != BACT_TYPES_ROBO || _parent != host )
        return false;

    const NC_STACK_ypagun *gun = dynamic_cast<const NC_STACK_ypagun *>(this);
    return gun && const_cast<NC_STACK_ypagun *>(gun)->IsRoboGun();
}

// Pick the active protective mounted Gun/module to absorb an incoming hit.
// Prefer the one closest to the attacker; fall back to the first active one.
// Host Stations use their native _roboGuns list; ordinary carriers use
// _unitGuns. The parser aliases unit_* to the Robo list for model = robo, so
// no second attachment runtime is created on Host Stations.
NC_STACK_ypabact *NC_STACK_ypabact::SelectProtectiveUnitGun(NC_STACK_ypabact *attacker)
{
    NC_STACK_ypabact *best = nullptr;
    NC_STACK_ypabact *firstActive = nullptr;
    float bestDist = 0.0;
    bool haveAttacker = (attacker != nullptr);
    vec3d srcPos;

    if ( haveAttacker )
        srcPos = attacker->_position;

    auto considerGuns = [&](std::vector<World::TRoboGun> &guns)
    {
        for (World::TRoboGun &gun : guns)
        {
            if ( !gun.protect )
                continue;

            NC_STACK_ypabact *gunObj = gun.gun_obj;
            if ( !gunObj ||
                 gunObj->CollisionsDisabled() ||
                 gunObj->IsDestroyed() ||
                 (gunObj->_status_flg & BACT_STFLAG_DEATH1) ||
                 gunObj->_status == BACT_STATUS_DEAD ||
                 gunObj->_energy <= 0 )
                continue;

            if ( !firstActive )
                firstActive = gunObj;

            if ( haveAttacker )
            {
                float d = (gunObj->_position - srcPos).length();
                if ( !best || d < bestDist )
                {
                    best = gunObj;
                    bestDist = d;
                }
            }
        }
    };

    if ( _bact_type == BACT_TYPES_ROBO )
    {
        NC_STACK_yparobo *robo = dynamic_cast<NC_STACK_yparobo *>(this);
        if ( robo )
            considerGuns(robo->GetGuns());
    }
    else
    {
        considerGuns(_unitGuns);
    }

    return (haveAttacker && best) ? best : firstActive;
}

void NC_STACK_ypabact::CopyTargetOf(NC_STACK_ypabact *unit)
{
    if ( unit->HasActivePlayerOrder() )
        _status_flg |= BACT_STFLAG_PLAYER_ORDER;
    else
        _status_flg &= ~BACT_STFLAG_PLAYER_ORDER;

    NC_STACK_ypabact *v6 = nullptr;

    _waypoints_count = 0;
    _m_cmdID = 0;
    _status_flg &= ~(BACT_STFLAG_WAYPOINT | BACT_STFLAG_WAYPOINTCCL);

    int tgType;
    vec2d wTo;

    const int waypointCapacity = sizeof(unit->_waypoints) / sizeof(unit->_waypoints[0]);
    const bool hasValidWaypoints = (unit->_status_flg & BACT_STFLAG_WAYPOINT) &&
                                   unit->_waypoints_count > 0 &&
                                   unit->_waypoints_count <= waypointCapacity;

    if ( hasValidWaypoints )
    {
        if ( !unit->_m_cmdID )
        {
            int v9 = unit->_waypoints_count - 1;

            wTo = unit->_waypoints[v9].XZ();

            tgType = BACT_TGT_TYPE_CELL;
        }
        else
        {
            v6 = _world->FindBactByCmdOwn(unit->_m_cmdID, unit->_m_owner);

            if ( v6 )
                tgType = BACT_TGT_TYPE_UNIT;
            else
                tgType = BACT_TGT_TYPE_NONE;
        }
    }
    else
    {
        if ( unit->_primTtype == BACT_TGT_TYPE_UNIT )
        {
            v6 = unit->_primT.pbact;
            tgType = BACT_TGT_TYPE_UNIT;
        }
        else if ( unit->_primTtype == BACT_TGT_TYPE_CELL )
        {
            wTo = unit->_primTpos.XZ();
            tgType = BACT_TGT_TYPE_CELL;
        }
        else
            tgType = BACT_TGT_TYPE_NONE;
    }

    if ( tgType == BACT_TGT_TYPE_NONE )
    {
        tgType = BACT_TGT_TYPE_UNIT;
        v6 = unit;
    }

    if ( _bact_type != BACT_TYPES_TANK && _bact_type != BACT_TYPES_CAR )
    {
        setTarget_msg arg67;
        arg67.tgt_type = tgType;
        arg67.priority = 0;

        if ( tgType == BACT_TGT_TYPE_UNIT )
        {
            arg67.tgt.pbact = v6;
        }
        else
        {
            arg67.tgt_pos.x = wTo.x;
            arg67.tgt_pos.z = wTo.y;
        }

        SetTarget(&arg67);
    }
    else
    {
        bact_arg124 arg125;

        if ( tgType == BACT_TGT_TYPE_UNIT )
        {
            arg125.to = v6->_position.XZ();
        }
        else
        {
            arg125.to = wTo;
        }

        arg125.steps_cnt = 32;
        arg125.from = _position.XZ();
        arg125.field_12 = 1;

        SetPath(&arg125);

        if ( tgType == BACT_TGT_TYPE_UNIT )
        {
            _m_cmdID = v6->_commandID;
            _m_owner = v6->_owner;
        }
    }
}

size_t NC_STACK_ypabact::SetParameters(IDVList &stak)
{
    for( auto& it : stak )
    {
        IDVPair &val = it.second;

        if ( !val.Skip )
        {
            switch (val.ID)
            {
            case BACT_ATT_VIEWER:
                setBACT_viewer(val.Get<bool>());
                break;

            case BACT_ATT_INPUTTING:
                setBACT_inputting(val.Get<bool>());
                break;

            case BACT_ATT_EXACTCOLL:
                setBACT_exactCollisions ( val.Get<bool>() );
                break;

            case BACT_ATT_BACTCOLL:
                setBACT_bactCollisions ( val.Get<bool>() );
                break;

            case BACT_ATT_AIRCONST:
                setBACT_airconst(val.Get<int32_t>());
                break;

            case BACT_ATT_LANDINGONWAIT:
                setBACT_landingOnWait ( val.Get<bool>() );
                break;

            case BACT_ATT_YOURLS:
                setBACT_yourLastSeconds(val.Get<int32_t>());
                break;

            case BACT_ATT_VISPROT:
                SetVP( val.Get<NC_STACK_base *>());
                break;

            case BACT_ATT_AGGRESSION:
                setBACT_aggression(val.Get<int32_t>());
                break;

            case BACT_ATT_EXTRAVIEWER:
                setBACT_extraViewer ( val.Get<bool>() );
                break;

            case BACT_ATT_ALWAYSRENDER:
                setBACT_alwaysRender ( val.Get<bool>() );
                break;

            default:
                break;
            }
        }
    }

    return 1;
}

void sub_481F94(NC_STACK_ypabact *bact)
{
    for (World::MissileList::iterator it = bact->_missiles_list.begin(); it != bact->_missiles_list.end(); )
    {
        NC_STACK_ypamissile *misl = *it;
        if ( misl->getBACT_yourLastSeconds() <= 0 )
        {
            setTarget_msg arg67;
            arg67.tgt_type = BACT_TGT_TYPE_NONE;
            arg67.priority = 0;

            misl->SetTarget(&arg67);

            misl->_parent = nullptr;

            misl->Release();

            it = bact->_missiles_list.erase(it);
        }
        else
            it++;
    }
}

bool NC_STACK_ypabact::IsPlayerTimeOwner() const
{
    if ( _debugPlayerProjectile )
        return true;
    if ( !_world )
        return false;
    if ( _world->getYW_userVehicle() == this )
        return true;
    return (_isUnitGunChild || _isDummy || _bact_type == BACT_TYPES_GUN) &&
           _parent && _parent != this && _parent->IsPlayerTimeOwner();
}

bool NC_STACK_ypabact::UsesDebugRealtime() const
{
    return _world && !_world->_isNetGame && System::IniConf::IsGameNewDebugEnabled() &&
           _world->IsDebugGameplaySlowMotionEnabled() && System::GameClock.IsActive() &&
           !System::GameClock.IsFrozen() && IsPlayerTimeOwner();
}

int NC_STACK_ypabact::GetDebugFrameTime(int worldFrameTime) const
{
    return UsesDebugRealtime() ? System::GameClock.RealDelta() : worldFrameTime;
}
