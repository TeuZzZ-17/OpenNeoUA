// Vehicle, weapon and physical FX spawning from prototypes.
#include <cinttypes>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include "common/includes.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "nucleus/loaders.h"
#include "gui/button.h"
#include "nucleus/amesh.h"
#include "gui/font.h"
#include "game/yparobo.h"
#include "platform/windp.h"
#include "platform/wav.h"
#include "game/yw_net.h"
#include "gui/uacommon.h"
#include "gui/root.h"
#include "gui/uamsgbox.h"
#include "common/env.h"
#include "system/inivals.h"
#include "system/gametime.h"
#include "system/framepacer.h"
#include "system/system.h"
#include "locale/locale.h"
#include "common/utils.h"
#include "common/crashdiag.h"
#include "world/energyfx.h"
#include "world/tools.h"
#include "game/yw_impl.h"
#include "game/yw_parts.h"

NC_STACK_ypabact *NC_STACK_ypaworld::SpawnInlinePhysicalFX(
    const World::TChainFXConfig &config, const vec3d &pos,
    const mat3x3 &rot, const vec3d &launch, int16_t owner,
    NC_STACK_ypabact *deadWreck, const std::shared_ptr<World::TChainFXPhysical> &profile)
{
    const auto &physical = profile ? profile : config.physical_inline;
    if ( !physical )
        return nullptr;

    vec3d velocity = rot.Transform(launch);
    const double initialSpeed = velocity.length();
    if ( !std::isfinite(initialSpeed) )
        return nullptr;
    if ( initialSpeed > 0.001 )
    {
        const double impulse = (double)physical->force / (double)physical->mass;
        if ( !std::isfinite(impulse) )
            return nullptr;
        velocity += velocity / initialSpeed * impulse;
    }
    const double finalSpeed = velocity.length();
    if ( !std::isfinite(finalSpeed) )
        return nullptr;

    int16_t selectedVP = 0;
    int16_t selectedImpactVP = 0;
    if ( !physical->vp_models.empty() )
    {
        const int visualIndex = World::RandomIntRangeInclusive(
            0, (int)physical->vp_models.size() - 1);
        selectedVP = physical->vp_models[visualIndex];
        if ( physical->vp_impacts.size() == physical->vp_models.size() )
            selectedImpactVP = physical->vp_impacts[visualIndex];
    }
    else if ( physical->vp_impacts.size() == 1 )
        selectedImpactVP = physical->vp_impacts[0];

    NC_STACK_base *model = nullptr;
    if ( !physical->mesh3ds.empty() )
        model = GetSharedExternalMesh(physical->mesh3ds);
    if ( !model && !physical->base_model.empty() )
        model = GetSharedExternalBase(physical->base_model);
    if ( !model && selectedVP > 0 &&
         (size_t)selectedVP < _vhclModels.size() )
        model = _vhclModels[selectedVP];
    if ( !model )
        return nullptr;

    NC_STACK_ypabact *fragment = yw_createUnit(BACT_TYPES_FLYER);
    if ( !fragment )
        return nullptr;

    fragment->_inlinePhysicalFX = physical;
    fragment->_inlinePhysicalImpactDamageSpent = false;
    fragment->_inlinePhysicalLifetimeMs = World::RandomIntRangeInclusive(
        physical->lifetime_min, physical->lifetime_max);
    fragment->_owner = owner;
    fragment->_vehicleID = 0;
    fragment->_mass = physical->mass;
    fragment->_base_force = physical->force;
    fragment->_force = physical->force;
    fragment->_base_maxrot = physical->maxrot;
    fragment->_maxrot = physical->maxrot;
    fragment->_airconst = physical->airconst;
    fragment->_airconst_static = physical->airconst;
    fragment->_radius = physical->radius;
    fragment->_viewer_radius = physical->radius;
    // Dead-flight terrain contact still uses the legacy vertical clearance. Keep
    // its old minimum, but let larger authored fragment radii increase it.
    fragment->_overeofAuto = false;
    fragment->_overeofScript = false;
    fragment->_overeof = std::max(fragment->_overeof, physical->radius);
    // Inline fragments remain visual/world-physics only unless gameplay impact
    // damage is explicitly authored. This keeps existing fragments unchanged.
    fragment->setBACT_bactCollisions(physical->impact_energy > 0);
    fragment->_vp_normal = model;
    fragment->_vp_dead = model;
    fragment->_vp_megadeth = selectedImpactVP > 0 &&
                             (size_t)selectedImpactVP < _vhclModels.size() ?
        _vhclModels[selectedImpactVP] : nullptr;
    fragment->_vp_genesis = nullptr;
    fragment->_vp_scale = vec3d(physical->visual_scale,
                                 physical->visual_scale,
                                 physical->visual_scale);
    fragment->_vp_tint = physical->tint;
    fragment->_rotation = World::RandomFXRotation(rot, config.random_rotation);

    SFXEngine::SFXe.StopCarrier(&fragment->_soundcarrier);
    fragment->_soundcarrier.Clear();
    fragment->_soundcarrier.Resize(World::TVhclProto::SND_MAX);
    fragment->_soundFlags = 0;
    const int events[] = {World::TVhclProto::SND_NORMAL,
                          World::TVhclProto::SND_GODOWN,
                          World::TVhclProto::SND_EXPLODE};
    for (int event : events)
    {
        World::TVhclSound &definition = physical->sounds[event];
        definition.LoadSamples();
        TSoundSource &sound = fragment->_soundcarrier.Sounds[event];
        sound.Volume = definition.volume;
        definition.ConfigureSoundSource(sound);
        sound.SetLoop(World::TVhclProto::IsLoopingSnd(event));
        sound.PSample = definition.MainSample.Sample ?
            definition.MainSample.Sample->GetSampleData() : nullptr;
        sound.PPFx = definition.sndPrm.slot ? &definition.sndPrm : nullptr;
        sound.SetPFx(sound.PPFx != nullptr);
        sound.PShkFx = definition.sndPrm_shk.IsActive() ? &definition.sndPrm_shk : nullptr;
        sound.SetShk(sound.PShkFx != nullptr);
        sound.PFragments = definition.extS.empty() ? nullptr : &definition.extS;
        sound.SetFragmented(sound.PFragments != nullptr);
    }
    fragment->_volume = fragment->_soundcarrier.Sounds[World::TVhclProto::SND_NORMAL].Volume;

    bact_arg80 position;
    position.pos = pos;

    // A ground-destruction fragment can inherit a source position that already
    // touches the terrain. Give it only the clearance needed to start its authored
    // launch instead of letting the first dead-flight collision end it immediately.
    if ( config.trigger == World::TChainFXConfig::TRIGGER_DESTROYED )
    {
        const float clearance = std::max(fragment->_overeof, fragment->_radius);
        const float probeDistance = std::max(50.0f, clearance * 2.0f);

        ypaworld_arg136 ground = {};
        ground.stPos = position.pos - vec3d::OY(probeDistance);
        ground.vect = vec3d::OY(probeDistance * 2.0f);
        ground.flags = 0;
        ypaworld_func136(&ground);

        if ( ground.isect )
        {
            const float safeY = ground.isectPos.y - clearance - 1.0f;
            if ( position.pos.y > safeY &&
                 fabs(position.pos.y - ground.isectPos.y) <= probeDistance )
                position.pos.y = safeY;
        }
    }

    position.field_C = 0;
    fragment->SetPosition(&position);
    ypaworld_func134(fragment);

    setState_msg state;
    state.newStatus = BACT_STATUS_DEAD;
    state.setFlags = 0;
    state.unsetFlags = 0;
    fragment->SetStateInternal(&state);
    fragment->_status_flg |= BACT_STFLAG_DEATH1;
    fragment->_dead_time = fragment->_clock;
    SFXEngine::SFXe.startSound(&fragment->_soundcarrier,
                               World::TVhclProto::SND_NORMAL);
    fragment->_soundFlags |= 1;

    if ( finalSpeed > 0.001 )
    {
        fragment->_fly_dir_length = finalSpeed;
        fragment->_fly_dir = velocity / finalSpeed;
    }

    // OpenNeoUA follow_carcass: bind this fragment to the dying unit's wreck. The
    // wreck keeps its own fall and the fragment mirrors it. The guards keep live
    // shooters (weapon impact/detonate triggers) and wrecks that already landed
    // unbound. Any number of fragments can follow the same wreck.
    if ( physical->follow_carcass && deadWreck &&
         deadWreck != fragment &&
         deadWreck->_status == BACT_STATUS_DEAD &&
         !(deadWreck->_status_flg & (BACT_STFLAG_DEATH2 | BACT_STFLAG_LAND)) )
    {
        fragment->_carcassWreck = deadWreck;
        deadWreck->_carcassFragments.push_back(fragment);
    }

    return fragment;
}

bool NC_STACK_ypaworld::IsWorkshopPlayerOwner(int owner) const
{
    if ( _userRobo )
        return owner == _userRobo->_owner;
    // While the level builds its Host Stations the player is the first one.
    return owner >= 0 && owner < 8 && (_levelInfo.UserMask & (1 << owner)) != 0;
}

// Workshop upgrades, once, at the birth of a player unit (Plasma single-player only).
// Values stored on the unit are scaled; shared weapon prototypes stay intact and are
// read through the unit's own attack and attack speed factors.
void Workshop::ApplyCombatLevels(NC_STACK_ypabact &unit, const VehicleLevels &levels)
{
    const int defense = levels.Get(Stat::Defense);
    if ( defense )
    {
        const double multiplier = Multiplier(defense);
        auto scale = [multiplier](int energy) {
            return static_cast<int>(std::round(std::min<double>(INT32_MAX, energy * multiplier)));
        };
        unit._energy_max = scale(unit._energy_max);
        unit._energy = scale(unit._energy);
        unit._shield = static_cast<uint8_t>(ShieldValue(unit._shield, defense));
    }
    if ( levels.Get(Stat::Speed) )
    {
        const float multiplier = static_cast<float>(Multiplier(levels.Get(Stat::Speed)));
        unit._base_force *= multiplier;
        unit._base_maxrot *= multiplier;
        unit._force *= multiplier;
        unit._maxrot *= multiplier;
    }
    unit._upgradeSupportLevel = levels.Get(Stat::Radar);
    unit._radar = std::min(255, unit._radar + unit._upgradeSupportLevel);
    unit._upgradeAttack = static_cast<float>(Multiplier(levels.Get(Stat::Attack)));
    unit._upgradeAttackSpeed = unit._upgradeAttack;
}

void NC_STACK_ypaworld::ApplyWorkshopUpgrades(NC_STACK_ypabact *unit, int owner,
                                             const Workshop::VehicleLevels *inherited)
{
    if ( !unit )
        return;
    const int faction = owner < 0 ? unit->_owner : owner;
    unit->ApplyBirthBuffs(faction);
    if ( unit->_workshopApplied || (!_workshopBenchmark && !IsPlasmaCurrencyEnabled()) ||
         !IsWorkshopPlayerOwner(faction) )
        return;
    unit->_workshopApplied = true;
    Workshop::ApplyCombatLevels(*unit, inherited ? *inherited : GetVehicleLevels(unit->_vehicleID));
}

void NC_STACK_ypaworld::ApplyWorkshopMountedUpgrades(NC_STACK_ypabact *gun, const NC_STACK_ypabact &parent)
{
    auto levels = GetVehicleLevels(parent._vehicleID);
    if (gun && parent._bact_type == BACT_TYPES_ROBO)
        levels = Workshop::CombineHostGunLevels(levels, GetVehicleLevels(gun->_vehicleID));
    ApplyWorkshopUpgrades(gun, parent._owner, &levels);
}

void NC_STACK_ypaworld::ApplyWorkshopBuildingGunUpgrades(NC_STACK_ypabact *gun, int buildingId)
{
    if (!gun || buildingId <= 0 || static_cast<size_t>(buildingId) >= _buildProtos.size())
        return;
    gun->_workshopBuildingId = buildingId;
    const auto levels = GetBuildingLevels(buildingId).GunLevels();
    ApplyWorkshopUpgrades(gun, -1, &levels);
}

// max_placements: player only, not in network games; the Workshop adds one per level.
bool NC_STACK_ypaworld::IsBuildingPlacementLimitReached(int owner, int buildingId) const
{
    if ( _isNetGame || buildingId < 0 || buildingId >= (int)_buildProtos.size() || !IsWorkshopPlayerOwner(owner) )
        return false;
    const bool workshop = IsPlasmaCurrencyEnabled() && _workshopBuildings.count(buildingId);
    const int base = workshop ? 1 : _buildProtos[buildingId].max_placements;
    if ( base <= 0 )
        return false;
    const int limit = Workshop::PlacementLimit(base, workshop ? GetBuildingLevels(buildingId).placements : 0);
    const auto it = _buildingPlacements.find(buildingId);
    return it != _buildingPlacements.end() && it->second >= limit;
}

void NC_STACK_ypaworld::CountBuildingPlacement(int owner, int buildingId)
{
    if ( !_isNetGame && IsWorkshopPlayerOwner(owner) )
        _buildingPlacements[buildingId]++;
}

NC_STACK_ypabact * NC_STACK_ypaworld::ypaworld_func146(ypaworld_arg146 *vhcl_id)
{
    if ( vhcl_id->vehicle_id <= 0 || (size_t)vhcl_id->vehicle_id >= _vhclProtos.size() )
        return nullptr;

    return SpawnVehiclePrototype(vhcl_id, _vhclProtos[vhcl_id->vehicle_id], false);
}

NC_STACK_ypabact *NC_STACK_ypaworld::SpawnBruchEffect(
    ypaworld_arg146 *request, const BruchEmission &emission, const World::TChainFXConfig &config)
{
    // Old inline blocks provide a local profile. Sector IDs and modern Chain FX
    // references both look up the profile in the same table.
    const auto effect = _bruchProtos.find(request->vehicle_id);
    if ( effect != _bruchProtos.end() )
    {
        const auto &visual = effect->second.bruch_visual;
        if ( visual )
        {
            World::TChainFXConfig playback = *visual;
            playback.random_rotation = config.random_rotation;
            SpawnChainFX(playback, emission.visualPosition, emission.visualRotation);
            // Keep the authored positional sound on the legacy carrier.
            const auto &sound = effect->second.sndFX[World::TVhclProto::SND_EXPLODE];
            if ( !effect->second.bruch_physics && sound.MainSample.Name.empty() )
                return nullptr;
        }
    }

    const auto &profile = effect == _bruchProtos.end() ?
        config.physical_inline : effect->second.bruch_physics;
    if ( profile )
        return SpawnInlinePhysicalFX(config, emission.position, emission.rotation,
                                     emission.launch, emission.owner, emission.wreck, profile);
    if ( effect != _bruchProtos.end() )
        return SpawnVehiclePrototype(request, effect->second, true);
    return ypaworld_func146(request);
}

NC_STACK_ypabact *NC_STACK_ypaworld::SpawnVehiclePrototype(ypaworld_arg146 *vhcl_id,
                                                       World::TVhclProto &requestedVhcl, bool bruch)
{
    int mimicDisguiseVehicleId = !bruch && requestedVhcl.is_mimic ?
        yw_SelectMimicVehicleID(_vhclProtos, vhcl_id->vehicle_id) :
        0;
    World::TVhclProto *spawnProto = mimicDisguiseVehicleId > 0 ?
        &_vhclProtos[mimicDisguiseVehicleId] :
        (requestedVhcl.is_mimic ? nullptr : &requestedVhcl);

    if ( !spawnProto )
        return nullptr;

    World::TVhclProto &vhcl = *spawnProto;
    World::TVhclProto &deathProto = requestedVhcl.is_mimic ? requestedVhcl : vhcl;

    NC_STACK_ypabact *bacto = yw_createUnit(vhcl.model_id);

    if ( bacto )
    {
        bacto->_energy = vhcl.energy;
        bacto->_energy_max = vhcl.energy;
        // Born Buffs are permanent entries; invulnerability and the invisibility seed
        // (cloaked until the first real attack) come from the same Buff list.
        bacto->ResetBuffState();
        bacto->_dodgeChance = vhcl.dodge_chance;
        for ( const World::TVehicleBuffConfig &bornBuff : vhcl.buffs )
            bacto->ApplyBuff(bornBuff);
        bacto->_shield = vhcl.shield;
        bacto->_mass = vhcl.mass;
        bacto->_base_force = vhcl.force;
        bacto->_base_maxrot = vhcl.maxrot;
        bacto->_force = vhcl.force;
        bacto->_maxrot = vhcl.maxrot;
        bacto->_unitTwistStrength = bruch ? 0.0f : vhcl.unit_twist_strength;
        bacto->_unitFluxStrength = bruch ? 0.0f : vhcl.unit_flux_strength;
        bacto->_height = vhcl.height;
        bacto->_radius = vhcl.radius;
        bacto->_viewer_radius = vhcl.vwr_radius;

        // OpenNeoUA: universal compound collision spheres. If the prototype defines
        // coll_* spheres, copy them so getBACT_collNodes() exposes them to the
        // existing narrow-phase collision/hit tests (same path Robo uses).
        //
        // Active compound spheres replace the legacy physical sphere.
        bacto->_disableCollision = vhcl.disable_collision;
        bacto->_disable_genesis = vhcl.disable_genesis;
        bacto->_air_dead = vhcl.air_dead;
        bacto->_vertical_force_mult = vhcl.vertical_force_mult;
        bacto->_building_time = vhcl.building_time;
        bacto->ApplyCompoundCollision(vhcl.coll);

        bacto->_overeof = vhcl.overeof;
        bacto->_overeofScript = vhcl.overeof_defined;
        bacto->_viewer_overeof = vhcl.vwr_overeof;
        bacto->_airconst = vhcl.airconst;
        bacto->_airconst_static = vhcl.airconst;
        bacto->_adist_sector = vhcl.adist_sector;
        bacto->_adist_bact = vhcl.adist_bact;
        bacto->_sdist_sector = vhcl.sdist_sector;
        bacto->_sdist_bact = vhcl.sdist_bact;
        bacto->_ai_attack_range = vhcl.ai_attack_range;
        bacto->_ai_retreat_start_range = vhcl.ai_retreat_start_range;
        bacto->_ai_retreat_stop_range = vhcl.ai_retreat_stop_range;
        bacto->_unifiedAICombatDistance = vhcl.HasValidUnifiedAICombatDistance();
        bacto->_radar = vhcl.radar;
        bacto->_gun_radius = vhcl.gun_radius;
        bacto->_gun_power = vhcl.gun_power;
        bacto->_pitch_max = vhcl.max_pitch;
        bacto->_vehicleID = bruch ? 0 : vhcl_id->vehicle_id;
        bacto->_mimic_disguise_vehicleID = mimicDisguiseVehicleId > 0 ? mimicDisguiseVehicleId : 0;
        bacto->_isDummy = false; // set by gun_type for BACT_TYPES_GUN
        // A Weapon ID outside the table (script typo, stale ID) means no primary weapon
        // instead of an out_of_range crash when the unit is created.
        int primaryWeapon = vhcl.weapon;
        if ( primaryWeapon != -1 && (primaryWeapon < 0 || (size_t)primaryWeapon >= _weaponProtos.size()) )
        {
            ypa_log_out("WARNING: vehicle %d: weapon = %d is not a valid Weapon ID; the unit has no primary weapon.\n",
                        (int)vhcl_id->vehicle_id, primaryWeapon);
            primaryWeapon = -1;
        }

        bacto->_weapon = primaryWeapon;
        bacto->_extra_weapons = vhcl.extra_weapons;
        bacto->_weapon_player_switch_mode = vhcl.weapon_player_switch_mode;
        bacto->_weapon_ai_switch_mode = vhcl.weapon_ai_switch_mode;
        bacto->_weapon_slot_index = 0;
        bacto->_current_weapon_id = primaryWeapon;
        bacto->_current_weapon_source_slot = 0;

        if ( primaryWeapon == -1 )
            bacto->_weapon_flags = 0;
        else
            bacto->_weapon_flags = _weaponProtos.at( primaryWeapon )._weaponFlags;

        bacto->_mgun = vhcl.mgun;
        bacto->_mgun_set = vhcl.mgun_set;
        bacto->_mgun_shot_time = vhcl.mgun_shot_time;
        bacto->_mgun_shot_time_user = vhcl.mgun_shot_time_user;
        bacto->_mgun_decal_enable = vhcl.mgun_decal_enable;
        bacto->_mgun_decal = vhcl.mgun_decal;
        bacto->_mgun_vp_dead = vhcl.mgun_vp_dead;
        bacto->_mgun_vp_megadeth = vhcl.mgun_vp_megadeth;
        bacto->_mgun_3ds_dead = vhcl.mgun_3ds_dead;
        bacto->_mgun_3ds_megadeth = vhcl.mgun_3ds_megadeth;
        bacto->_mgun_base_dead = vhcl.mgun_base_dead;
        bacto->_mgun_base_megadeth = vhcl.mgun_base_megadeth;
        bacto->_mgun_energy = vhcl.mgun_energy;
        bacto->_mgun_angle = vhcl.mgun_angle;
        bacto->_mgun_energy_set = vhcl.mgun_energy_set;
        bacto->_mgun_cockpit_camera_recoil = vhcl.mgun_cockpit_camera_recoil;
        bacto->_mgun_angle_set = vhcl.mgun_angle_set;
        bacto->_weapon_spread_x = vhcl.weapon_spread_x;
        bacto->_weapon_spread_y = vhcl.weapon_spread_y;
        bacto->_weapon_spread_z = vhcl.weapon_spread_z;
        bacto->_weapon_arc_x = vhcl.weapon_arc_x;
        bacto->_weapon_arc_y = vhcl.weapon_arc_y;
        bacto->_weapon_cone_xy = vhcl.weapon_cone_xy;
        bacto->_mgun_spread_x = vhcl.mgun_spread_x;
        bacto->_mgun_spread_y = vhcl.mgun_spread_y;
        bacto->_fire_pos.x = vhcl.fire_x;
        bacto->_fire_pos.y = vhcl.fire_y;
        bacto->_fire_pos.z = vhcl.fire_z;
        bacto->_fire_x_mode = vhcl.fire_x_mode;
        bacto->_fire_x_start = vhcl.fire_x_start;
        bacto->_fire_x_step = vhcl.fire_x_step;
        bacto->_fire_x_slots = vhcl.fire_x_slots;
        bacto->_fire_x_advanced = vhcl.fire_x_advanced;
        bacto->_cockpit_camera_offset = vhcl.cockpit_camera_offset;
        bacto->_cockpit_camera_offset_defined = vhcl.cockpit_camera_offset_defined;
        bacto->_cockpit_gun_camera_recoil = vhcl.cockpit_gun_camera_recoil;
        bacto->_gun_angle = vhcl.gun_angle;
        bacto->_gun_angle_user = vhcl.gun_angle;
        int primaryMin = 1;
        int primaryMax = 1;
        vhcl.GetWeaponProjectileCountRange(0, primaryMin, primaryMax);
        bacto->_num_weapons = (uint8_t)primaryMin;
        bacto->_num_targets = (uint8_t)vhcl.num_targets;
        bacto->_mgun_fire_energy_cost = vhcl.mgun_fire_energy_cost;
        bacto->_mgun_fire_energy_cost_defined = vhcl.mgun_fire_energy_cost_defined;
        bacto->_num_weapons_snd_events = (uint8_t)vhcl.num_weapons_snd_events;
        bacto->_weapon_projectile_counts[0] = (uint8_t)primaryMin;
        bacto->_weapon_projectile_count_maxs[0] = (uint8_t)primaryMax;
        for (size_t weaponSlot = 0; weaponSlot < vhcl.extra_num_weapons.size(); weaponSlot++)
        {
            int slotMin = 1;
            int slotMax = 1;
            vhcl.GetWeaponProjectileCountRange((int)weaponSlot + 1,
                                               slotMin, slotMax);
            bacto->_weapon_projectile_counts[weaponSlot + 1] = (uint8_t)slotMin;
            bacto->_weapon_projectile_count_maxs[weaponSlot + 1] = (uint8_t)slotMax;
        }
        bacto->_kill_after_shot = vhcl.kill_after_shot;
        bacto->_vp_normal = ResolveVisualModel(vhcl.vp_normal, vhcl.visual_3ds.normal, vhcl.visual_base.normal);
        bacto->_vp_fire = ResolveVisualModel(vhcl.vp_fire, vhcl.visual_3ds.fire, vhcl.visual_base.fire);

        // vp_dead is used exactly as authored: effect and invisible dead VPs
        // must not be replaced by the normal model.
        bacto->_vp_dead = ResolveVisualModel(vhcl.vp_dead, vhcl.visual_3ds.dead, vhcl.visual_base.dead);
        bacto->_vp_wait = ResolveVisualModel(vhcl.vp_wait, vhcl.visual_3ds.wait, vhcl.visual_base.wait);
        bacto->_vp_megadeth = ResolveVisualModel(vhcl.vp_megadeth, vhcl.visual_3ds.megadeth, vhcl.visual_base.megadeth);
        bacto->_vp_genesis = ResolveVisualModel(vhcl.vp_genesis, vhcl.visual_3ds.genesis, vhcl.visual_base.genesis);
        NC_STACK_base *spawnVisual = nullptr;
        if ( !vhcl.model3ds_spawn.empty() )
            spawnVisual = GetSharedExternalMesh(vhcl.model3ds_spawn);
        if ( !spawnVisual && !vhcl.base_spawn.empty() )
            spawnVisual = GetSharedExternalBase(vhcl.base_spawn);
        if ( !spawnVisual && vhcl.vp_spawn > 0 && size_t(vhcl.vp_spawn) < _vhclModels.size() )
            spawnVisual = _vhclModels[vhcl.vp_spawn];
        bacto->_spawn_visual.SetVP(spawnVisual);
        bacto->_vp_scale = vhcl.visual_scale;
        bacto->_vp_tint = vhcl.visual_tint;
        // Mimic RGB replaces the copied vehicle's hue; alpha stays multiplicative.
        if ( requestedVhcl.is_mimic )
            bacto->_vp_tint.ApplyTarget(requestedVhcl.mimic_tint);
        bacto->_vp_rotation = vhcl.visual_rotation;
        auto loadVhclShape = [&](const std::string &path, const char *keyName) -> std::shared_ptr<Collision::Shape>
        {
            if (path.empty())
                return nullptr;
            if (!_collisionScene) _collisionScene.reset(new Collision::Scene(*this));
            auto shape = _collisionScene->LoadShared(path);
            if (shape &&
                (shape->visualScale - vhcl.visual_scale).length() < 1e-5 &&
                (shape->visualRotation - vhcl.visual_rotation).length() < 1e-5)
                return shape;
            if (shape)
                ypa_log_out("WARNING: %s %s does not match the visual scale/rotation; regenerate in Studio. Existing collision retained.\n", keyName, path.c_str());
            return nullptr;
        };
        if (bacto->_bact_type == BACT_TYPES_TANK || bacto->_bact_type == BACT_TYPES_CAR ||
            bacto->_bact_type == BACT_TYPES_BACT || bacto->_bact_type == BACT_TYPES_FLYER ||
            bacto->_bact_type == BACT_TYPES_UFO || bacto->_bact_type == BACT_TYPES_GUN ||
            bacto->_bact_type == BACT_TYPES_ROBO)
        {
            bacto->_collisionShapeNormal = loadVhclShape(vhcl.collision_shape, "collision_shape_normal");
            if (bacto->_collisionShapeNormal)
                bacto->_collisionShapeWait = loadVhclShape(vhcl.collision_shape_wait, "collision_shape_wait");
            else if (!vhcl.collision_shape_wait.empty())
                ypa_log_out("WARNING: the Wait collision shape requires a valid collision_shape_normal.\n");
            bacto->SyncActiveCollisionShape();
        }
        // Without an authored overeof the collisions decide. Host Stations keep their own.
        if (!vhcl.overeof_defined && bacto->_bact_type != BACT_TYPES_ROBO)
            bacto->EnableAutoOvereof(vhcl.overeof);
        bacto->_vp_spin_strength = vhcl.visual_spin;
        bacto->_vp_trail_scale = vec3d(1.0, 1.0, 1.0);
        bacto->_vp_trail_tint = World::TVisualTint();
        bacto->_vp_trail_spin_strength = vec3d(0.0, 0.0, 0.0);
        bacto->_damaged_fx = vhcl.damaged_fx;
        bacto->_damaged_fx_next_time = 0;
        bacto->_particle_fx_next_time = 0;
        bacto->_particle_fx_persistent_id = 0;
        bacto->_particle_fx_emitter_id = 0;
        bacto->_damaged_force_malus = vhcl.damaged_force_malus;
        bacto->_damaged_maxrot_malus = vhcl.damaged_maxrot_malus;
        bacto->_damaged_mgun_shot_time_malus = vhcl.damaged_mgun_shot_time_malus;
        bacto->_damaged_shot_time_malus = vhcl.damaged_shot_time_malus;
        bacto->_damaged_snd_pitch_multiplier = vhcl.damaged_snd_pitch_multiplier;
        bacto->_damaged_fx_active = false;
        bacto->_spawn_units = vhcl.spawn_units;
        bacto->_spawn_vehicle.assign(vhcl.spawn_vehicle.begin(), vhcl.spawn_vehicle.end());
        bacto->_spawn_interval = vhcl.spawn_interval > 0 ? vhcl.spawn_interval : 5000;
        bacto->_spawn_trigger_radius = vhcl.spawn_trigger_radius > 0.0 ? vhcl.spawn_trigger_radius : 0.0;
        bacto->_spawn_random_pos = vhcl.spawn_random_pos > 0.0 ? vhcl.spawn_random_pos : 0.0;
        bacto->_spawn_offset = vhcl.spawn_offset;
        bacto->_spawn_max_active = vhcl.spawn_max_active > 0 ? vhcl.spawn_max_active : 0;
        bacto->_spawn_count = vhcl.spawn_count > 0 ? vhcl.spawn_count : 1;
        bacto->_spawn_instant = vhcl.spawn_instant ? 1 : 0;
        bacto->_spawn_last_time = 0;
        bacto->_spawn_waiting = true;
        bacto->_at_death_spawn_units = deathProto.at_death_spawn_units;
        bacto->_at_death_spawn = deathProto.at_death_spawn;
        bacto->_at_death_spawn_owner = -1;
        bacto->_at_death_spawn_done = false;
        bacto->_at_death_spawn_protection_end_time = 0;
        bacto->_at_death_spawn_restore_vulnerable = false;
        bacto->_at_death_push_force = deathProto.at_death_push_force > 0.0f
            ? deathProto.at_death_push_force : 0.0f;
        bacto->_at_death_push_radius = deathProto.at_death_push_radius > 0.0f
            ? deathProto.at_death_push_radius : 0.0f;
        bacto->_at_death_push_falloff = deathProto.at_death_push_falloff ? 1 : 0;
        bacto->_at_death_energy = deathProto.at_death_energy > 0
            ? deathProto.at_death_energy : 0;
        bacto->_at_death_energy_radius = deathProto.at_death_energy_radius > 0.0f
            ? deathProto.at_death_energy_radius : 0.0f;
        bacto->_at_death_energy_falloff = deathProto.at_death_energy_falloff ? 1 : 0;
        bacto->_carrier_spawn_root_gid = 0;
        bacto->_carrier_spawn_root_vehicle = 0;
        bacto->_carrier_spawned_gids.clear();
        bacto->_orbiter_weapon = vhcl.orbiter_weapon;
        bacto->_orbiter_count = -1;
        bacto->_orbiter_next_spawn_time = 0;
        bacto->_orbiter_attack_gid = 0;
        bacto->_orbiter_next_launch_time = 0;
        bacto->_radial_shot_enable = vhcl.radial_shot_enable;
        bacto->_radial_shot_weapon = vhcl.radial_shot_weapon;
        bacto->_radial_shot_trigger_radius = vhcl.radial_shot_trigger_radius > 0.0 ? vhcl.radial_shot_trigger_radius : 0.0;
        bacto->_radial_shot_interval = vhcl.radial_shot_interval > 0 ? vhcl.radial_shot_interval : 1000;
        bacto->_radial_shot_shots = vhcl.radial_shot_shots > 0 ? vhcl.radial_shot_shots : 1;
        bacto->_radial_shot_vp_launch = vhcl.radial_shot_vp_launch;
        bacto->_radial_shot_3ds_launch = vhcl.radial_shot_3ds_launch;
        bacto->_radial_shot_base_launch = vhcl.radial_shot_base_launch;
        bacto->_radial_shot_fire_mode = vhcl.radial_shot_fire_mode;
        bacto->_radial_shot_sequence_delay = vhcl.radial_shot_sequence_delay > 0 ? vhcl.radial_shot_sequence_delay : 100;
        bacto->_radial_shot_mode = vhcl.radial_shot_mode;
        bacto->_radial_shot_horizontal_angle_set = vhcl.radial_shot_horizontal_angle_set;
        bacto->_radial_shot_horizontal_angle_min = vhcl.radial_shot_horizontal_angle_min;
        bacto->_radial_shot_horizontal_angle_max = vhcl.radial_shot_horizontal_angle_max;
        if ( bacto->_radial_shot_horizontal_angle_min > bacto->_radial_shot_horizontal_angle_max )
            std::swap(bacto->_radial_shot_horizontal_angle_min, bacto->_radial_shot_horizontal_angle_max);
        bacto->_radial_shot_vertical_angle_set = vhcl.radial_shot_vertical_angle_set;
        bacto->_radial_shot_vertical_angle_min = vhcl.radial_shot_vertical_angle_min;
        bacto->_radial_shot_vertical_angle_max = vhcl.radial_shot_vertical_angle_max;
        if ( bacto->_radial_shot_vertical_angle_min > bacto->_radial_shot_vertical_angle_max )
            std::swap(bacto->_radial_shot_vertical_angle_min, bacto->_radial_shot_vertical_angle_max);
        bacto->_radial_shot_sequence_active = false;
        bacto->_radial_shot_sequence_shots_fired = 0;
        bacto->_radial_shot_next_shot_time = 0;
        bacto->_radial_shot_next_activation_time = 0;
        bacto->_radial_shot_at_death_done = false;
        bacto->_kamikaze_triggered = false;
        bacto->_kamikaze_ground_decals_handled = false;
        bacto->_destroyedCraterMade = false;
        bacto->_craterConfig = vhcl.crater;
        bacto->SetUnitGuns(vhcl_id->skip_unit_guns ? std::vector<World::TRoboGun>() : vhcl.unit_guns);

        bacto->_destroyFX = vhcl.dest_fx;
        bacto->_extDestroyFX = vhcl.ExtDestroyFX;
        bacto->_chainFX = vhcl.chain_fx;

        for (NC_STACK_base *& vp_fx : bacto->_vp_fx_models)
            vp_fx = nullptr;

        bacto->_scale_start = vhcl.scale_fx_p0;
        bacto->_scale_speed = vhcl.scale_fx_p1;
        bacto->_scale_accel = vhcl.scale_fx_p2;
        bacto->_scale_duration = vhcl.scale_fx_p3;
        bacto->_scale_pos = 0;

        bacto->_hidden = vhcl.hidden;
        bacto->_unhideRadar = vhcl.unhideRadar;

        for (size_t i = 0; i < vhcl.scale_fx_pXX.size(); ++i)
        {
            const int vp = vhcl.scale_fx_pXX[i];
            if ( vp <= 0 || static_cast<size_t>(vp) >= _vhclModels.size() )
                break;
            bacto->_vp_fx_models[i] = _vhclModels[vp];
            bacto->_status_flg |= BACT_STFLAG_SEFFECT;
        }

        bacto->_soundcarrier.Resize(vhcl.sndFX.size());

        for (World::TVhclSound &sfx : vhcl.sndFX)
            sfx.LoadSamples();

        for (size_t i = 0; i < vhcl.sndFX.size(); i++)
        {
            TSoundSource *smpl_inf = &bacto->_soundcarrier.Sounds[ i ];

            smpl_inf->Volume = vhcl.sndFX[i].volume;

            vhcl.sndFX[i].ConfigureSoundSource(*smpl_inf);

            if ( i == World::TVhclProto::SND_GENESIS && (vhcl.building_time >= 0.0f || vhcl.sndFX[i].auto_pitch) )
            {
                // Displayed vehicle cost is internal energy / 50. A second equals
                // legacy cost 100, with pitch capped at the cost-1000 reference.
                const int pitchEnergy = vhcl.building_time >= 0.0f
                    ? (int)std::lround(std::min(vhcl.building_time, 10.0f) * 5000.0f)
                    : vhcl.energy;
                const int genesisPitch = yw_GetAutomaticGenesisPitch(pitchEnergy);
                smpl_inf->ConfigurePitchRange(genesisPitch, genesisPitch);
            }

            smpl_inf->PriorityBias = (i == World::TVhclProto::SND_COCKPIT) ? 4096 : 0;

            if ( World::TVhclProto::IsLoopingSnd(i) )
                smpl_inf->SetLoop(true);

            if ( vhcl.sndFX[i].MainSample.Sample )
                smpl_inf->PSample = vhcl.sndFX[i].MainSample.Sample->GetSampleData();
            else
                smpl_inf->PSample = nullptr;

            if ( vhcl.sndFX[i].sndPrm.slot )
            {
                smpl_inf->PPFx = &vhcl.sndFX[i].sndPrm;
                smpl_inf->SetPFx(true);
            }
            else
            {
                smpl_inf->SetPFx(false);
            }

            if ( vhcl.sndFX[i].sndPrm_shk.IsActive() )
            {
                smpl_inf->PShkFx = &vhcl.sndFX[i].sndPrm_shk;
                smpl_inf->SetShk(true);
            }
            else
            {
                smpl_inf->SetShk(false);
            }

            if ( !vhcl.sndFX[i].extS.empty() )
            {
                smpl_inf->PFragments = &vhcl.sndFX[i].extS; //CHECK IT
                smpl_inf->SetFragmented(true);
            }
            else
            {
                smpl_inf->SetFragmented(false);
            }
        }

        // Pickup audio stays positional on the collecting unit. Nucleus.ini can
        // override its sample globally; empty or unloadable paths fall back to
        // the vanilla World.ini plasma sample.
        TSoundSource &pickup = bacto->_soundcarrier.Sounds[World::TVhclProto::SND_PICKUP];
        if ( !pickup.PSample && _GameShell &&
             World::SOUND_ID_PLASMA < _GameShell->samples1_info.Sounds.size() )
        {
            TSoundSource &legacyPickup =
                _GameShell->samples1_info.Sounds[World::SOUND_ID_PLASMA];
            pickup.PSample = legacyPickup.PSample;
        }

        bacto->_volume = bacto->_soundcarrier.Sounds[0].Volume;

        bacto->_mimic_soundcarrier.Clear();
        if ( requestedVhcl.is_mimic )
        {
            requestedVhcl.snd_mimic.LoadSamples();
            if ( requestedVhcl.snd_mimic.MainSample.Sample )
            {
                bacto->_mimic_soundcarrier.Resize(1);

                TSoundSource &snd = bacto->_mimic_soundcarrier.Sounds[0];
                snd.PSample = requestedVhcl.snd_mimic.MainSample.Sample->GetSampleData();
                snd.Volume = requestedVhcl.snd_mimic.volume;
                requestedVhcl.snd_mimic.ConfigureSoundSource(snd);
                snd.PriorityBias = 0;
                snd.SetLoop(true);
                snd.SetPFx(false);
                snd.SetShk(false);
                snd.SetFragmented(false);
            }
        }

        bacto->SetParameters(vhcl.initParams);

        // OpenNeoUA: gun_type = spawner defaults to immobile unless the script
        // explicitly authors maxrot; only an authored value opts it into the
        // vanilla turret rotation speed.
        if ( vhcl.model_id == BACT_TYPES_GUN && !vhcl.maxrot_defined &&
             static_cast<NC_STACK_ypagun *>(bacto)->IsSpawner() )
        {
            bacto->_maxrot = 0.0f;
            bacto->_base_maxrot = 0.0f;
        }

        bact_arg80 arg80;
        arg80.pos = vhcl_id->pos;
        arg80.field_C = 0;
        bacto->SetPosition(&arg80);

        setState_msg arg119;
        arg119.newStatus = BACT_STATUS_NORMAL;
        arg119.setFlags = 0;
        arg119.unsetFlags = 0;
        bacto->SetStateInternal(&arg119);
    }

    if (bacto)
        CrashDiag::Breadcrumb("UNIT_CREATE", "gid=%d vehicle=%d type=%d position=%.2f|%.2f|%.2f",
                               bacto->_gid, bacto->_vehicleID, bacto->_bact_type,
                               bacto->_position.x, bacto->_position.y, bacto->_position.z);
    if (_collisionScene) _collisionScene->UpdateActor(bacto);
    return bacto;
}

NC_STACK_ypamissile * NC_STACK_ypaworld::ypaworld_func147(ypaworld_arg146 *arg)
{
    if ( !arg || arg->vehicle_id >= _weaponProtos.size() )
        return nullptr;

    World::TWeapProto &wproto = _weaponProtos.at(arg->vehicle_id);

    if ( !(wproto._weaponFlags & 1) )
        return nullptr;

    NC_STACK_ypamissile *wobj = dynamic_cast<NC_STACK_ypamissile *>( yw_createUnit(wproto.unitID) );

    if ( !wobj )
        return nullptr;

    wobj->_energy = wproto.energy;
    wobj->_energy_max = wproto.energy;
    wobj->_shield = 0;
    wobj->_mass = wproto.mass;
    wobj->_force = wproto.force;
    wobj->_base_force = wproto.force;    // OpenNeoUA fix: ypabact_ApplyDamagedRuntime() recomputes
    wobj->_maxrot = wproto.maxrot;       // _force = _base_force * mult every frame, so missiles must seed
    wobj->_base_maxrot = wproto.maxrot;  // _base_force/_base_maxrot too, or they crawl at the 5000/0.5 defaults.
    wobj->_height = wproto.heightStd;
    wobj->_radius = wproto.radius;
    wobj->_disableCollision = wproto.disable_collision;
    wobj->ApplyCompoundCollision(wproto.coll);
    wobj->_viewer_radius = wproto.vwr_radius;
    wobj->_overeof = wproto.overeof;
    wobj->_viewer_overeof = wproto.vwr_overeof;
    wobj->_airconst = wproto.airconst;
    wobj->_airconst_static = wproto.airconst;
    wobj->_adist_sector = wproto.adistSector;
    wobj->_adist_bact = wproto.adistBact;
    wobj->_vehicleID = arg->vehicle_id;
    wobj->_weapon = 0;

    wobj->_vp_normal = ResolveVisualModel(wproto.vp_normal, wproto.visual_3ds.normal, wproto.visual_base.normal);
    wobj->_vp_fire = ResolveVisualModel(wproto.vp_fire, wproto.visual_3ds.fire, wproto.visual_base.fire);
    wobj->_vp_dead = ResolveVisualModel(wproto.vp_dead, wproto.visual_3ds.dead, wproto.visual_base.dead);
    wobj->_vp_wait = ResolveVisualModel(wproto.vp_wait, wproto.visual_3ds.wait, wproto.visual_base.wait);
    wobj->_vp_megadeth = ResolveVisualModel(wproto.vp_megadeth, wproto.visual_3ds.megadeth, wproto.visual_base.megadeth);
    wobj->_vp_genesis = ResolveVisualModel(wproto.vp_genesis, wproto.visual_3ds.genesis, wproto.visual_base.genesis);
    wobj->_vp_scale = wproto.visual_scale;
    wobj->_vp_tint = wproto.visual_tint;
    wobj->_vp_rotation = wproto.visual_rotation;
    wobj->_vp_spin_strength = wproto.visual_spin;
    if (!wproto.collision_shape.empty())
    {
        if (!_collisionScene) _collisionScene.reset(new Collision::Scene(*this));
        auto shape = _collisionScene->LoadShared(wproto.collision_shape);
        if (shape &&
            (shape->visualScale - wproto.visual_scale).length() < 1e-5 &&
            (shape->visualRotation - wproto.visual_rotation).length() < 1e-5)
        {
            // Also the Normal slot: SetVP() -> SyncActiveCollisionShape() re-selects from it.
            wobj->_collisionShapeNormal = shape;
            wobj->_collisionShape = shape;
        }
        else if (shape)
            ypa_log_out("WARNING: collision_shape %s does not match the visual scale/rotation; regenerate in Studio. Existing collision retained.\n", wproto.collision_shape.c_str());
    }
    const bool supportsProjectileVisualMotion = wproto.SupportsProjectileVisualMotion();
    wobj->_chaos_factor = supportsProjectileVisualMotion ? wproto.chaos_factor : 0.0f;
    wobj->_chaos_radius = supportsProjectileVisualMotion ? wproto.chaos_radius : 0.0f;
    wobj->ResetProjectileVisualMotionFreeze();
    wobj->_vp_trail_scale = wproto.vp_trail_scale;
    wobj->_vp_trail_tint = wproto.vp_trail_tint;
    wobj->_vp_trail_spin_strength = wproto.vp_trail_spin;
    wobj->ConfigureWeaponTracer(wproto.tracer,
                                wproto.SupportsProjectileTracer());

    wobj->_destroyFX = wproto.dfx;
    wobj->_extDestroyFX = wproto.ExtDestroyFX;
    wobj->_chainFX = wproto.chain_fx;
    wobj->_particle_fx_next_time = 0;
    wobj->_particle_fx_persistent_id = 0;
    wobj->_particle_fx_emitter_id = 0;

    int missileType;

    switch(wproto._weaponFlags)
    {
    case World::TWeapProto::WEAPON_FLAGS_BOMB:
    case World::TWeapProto::WEAPON_FLAGS_VERTICAL_BOMB:
        missileType = NC_STACK_ypamissile::MISL_BOMB;
        break;

    case World::TWeapProto::WEAPON_FLAGS_MISSILE:
    case World::TWeapProto::WEAPON_FLAGS_ANTI_AIR_MISSILE:
        missileType = NC_STACK_ypamissile::MISL_TARGETED;
        break;

    case World::TWeapProto::WEAPON_FLAGS_OBSAVOID:
        missileType = NC_STACK_ypamissile::MISL_OBSAVOID;
        break;

    case World::TWeapProto::WEAPON_FLAGS_GRENADE:
        missileType = NC_STACK_ypamissile::MISL_GRENADE;
        break;

    case World::TWeapProto::WEAPON_FLAGS_ARC_GRENADE:
        missileType = NC_STACK_ypamissile::MISL_ARC_GRENADE;
        break;

    case World::TWeapProto::WEAPON_FLAGS_ORBITER:
        missileType = NC_STACK_ypamissile::MISL_ORBITER;
        break;

    default:
        missileType = NC_STACK_ypamissile::MISL_DIRECT;
        break;
    }

    // Resolve an authored fixed lifetime or min~max range once per physical
    // projectile. The prototype keeps the range; the missile owns the result.
    wobj->SetLifeTime(wproto.RollLifeTime());
    wobj->SetDelay(wproto.delay_time);
    wobj->SetDriveTime(wproto.drive_time);
    wobj->SetGuidedBombDriveLimit(wproto.IsGuidedBomb() && wproto.drive_time_explicit);
    wobj->SetVerticalBomb(wproto.IsVerticalBomb());
    const bool canHome = wproto.IsMissileClass() || wproto.IsBombClass();
    if ( wproto.HasDisabledHoming() )
        wobj->DisableHoming();
    else
    {
        wobj->SetHomingTime(canHome ? wproto.homing_time : 0);
        wobj->SetHomingForce(canHome ? wproto.homing_force : 0.0f);
    }
    wobj->SetMissileType(missileType);
    wobj->SetPowerHeli(wproto.energy_heli * 1000.0);
    wobj->SetPowerTank(wproto.energy_tank * 1000.0);
    wobj->SetPowerFlyer(wproto.energy_flyer * 1000.0);
    wobj->SetPowerRobo(wproto.energy_robo * 1000.0);
    wobj->ConfigureSpecificEnergyMultipliers(wproto);
    wobj->SetRadiusHeli(wproto.radius_heli);
    wobj->SetRadiusTank(wproto.radius_tank);
    wobj->SetRadiusFlyer(wproto.radius_flyer);
    wobj->SetRadiusRobo(wproto.radius_robo);
    wobj->SetBlast(wproto.blast_radius, wproto.blast_energy, wproto.blast_falloff);
    wobj->SetBlastPush(wproto.blast_push);
    wobj->SetDirectPush(wproto.push);
    wobj->SetArmorPenetrationTargets(wproto.armor_penetration_targets);

    wobj->SetWeaponSoundEventsEnabled(arg->weapon_sound_events_enabled);
    wobj->_soundcarrier.Resize(wproto.sndFXes.size());

    if ( wobj->WeaponSoundEventsEnabled() )
    {
        for (World::TVhclSound &sfx : wproto.sndFXes)
            sfx.LoadSamples();

        for (size_t i = 0; i < wproto.sndFXes.size(); i++)
        {
            TSoundSource *v25 = &wobj->_soundcarrier.Sounds[i];

            v25->Volume = wproto.sndFXes[i].volume;
            wproto.sndFXes[i].ConfigureSoundSource(*v25);

            if ( i == 0 )
                v25->SetLoop(true);

            if ( wproto.sndFXes[i].MainSample.Sample )
                v25->PSample =
                    wproto.sndFXes[i].MainSample.Sample->GetSampleData();
            else
                v25->PSample = nullptr;

            if ( wproto.sndFXes[i].sndPrm.slot )
            {
                v25->SetPFx(true);
                v25->PPFx = &wproto.sndFXes[i].sndPrm;
            }
            else
            {
                v25->SetPFx(false);
            }

            if ( wproto.sndFXes[i].sndPrm_shk.IsActive() )
            {
                v25->SetShk(true);
                v25->PShkFx = &wproto.sndFXes[i].sndPrm_shk;
            }
            else
            {
                v25->SetShk(false);
            }

            if ( !wproto.sndFXes[i].extS.empty() )
            {
                v25->SetFragmented(true);
                v25->PFragments = &wproto.sndFXes[i].extS;
            }
            else
            {
                v25->SetFragmented(false);
            }
        }
    }

    // Debuff tick audio is a separate status-effect system, not one of the
    // projectile Weapon SND_NORMAL/SND_LAUNCH/SND_HIT packages.
    if ( wproto.debuff.valid )
        wproto.debuff.tick_snd.LoadSamples();
    if ( wproto.delay_time_debuff.valid )
        wproto.delay_time_debuff.tick_snd.LoadSamples();
    if ( wproto.blast_debuff.valid )
        wproto.blast_debuff.tick_snd.LoadSamples();

    wobj->SetParameters(wproto.initParams);

    bact_arg80 arg80;

    arg80.pos = arg->pos;
    arg80.field_C = 1;

    wobj->SetPosition(&arg80);

    setState_msg arg119;

    arg119.setFlags = 0;
    arg119.unsetFlags = 0;
    arg119.newStatus = BACT_STATUS_NORMAL;

    wobj->SetStateInternal(&arg119);

    return wobj;
}
