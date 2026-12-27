// Script parser for weapon prototypes (new_weapon / modify_weapon).
#include "parsers.h"
#include "../fmtlib/core.h"
#include "../fmtlib/printf.h"
#include "game/yw.h"
#include "game/yparobo.h"
#include "game/ypaflyer.h"
#include "game/ypacar.h"
#include "common/glyph_key.h"
#include "common/log.h"
#include "common/utils.h"
#include "../system/inivals.h"
#include "spin.h"
#include "tools.h"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include "parsers_internal.h"

namespace World
{
namespace Parsers
{

// debuff_id and blast_debuff_id take a profile ID or a new_debuff name. Names start
// with a letter and are resolved with the Debuff links, after every script is read.
void ParseDebuffLink(ScriptParser::Parser &parser, const std::string &value,
                     int32_t firstValidId, int32_t disabledId,
                     int32_t &id, std::string &name)
{
    name.clear();
    const unsigned char first = value.empty() ? '0' : (unsigned char)value[0];
    if ( !std::isdigit(first) && first != '-' && first != '+' )
    {
        id = disabledId;
        name = value;
        return;
    }

    const long number = parser.stol(value, nullptr, 0);
    id = number >= firstValidId && number <= std::numeric_limits<int32_t>::max()
        ? (int32_t)number
        : disabledId;
}

// StatusIconLoad resolves from the Data root; accept both authored "Data/..."
// and Data-relative paths and keep the normalized Data-relative tail.
static void ParseWeaponDataRelativeIconPath(const std::string &value, std::string &out)
{
    std::string normalizedPath;
    if ( uaNormalizeDataAssetPath(value, &normalizedPath, true) &&
         normalizedPath.size() > 5 )
    {
        out = normalizedPath.substr(5);
    }
    else
        out.clear();
}

// OpenNeoUA Orbiter: one parser for every orbiter_* key. Range keys accept a
// fixed value or "min~max"; an invalid, out-of-range or empty value keeps the
// previous (default) value and logs a warning, so a typo never breaks the weapon.
bool ParseOrbiterParam(const std::string &p1, const std::string &p2,
                       TWeaponOrbiterConfig &orbiter)
{
    auto intRange = [&](const char *key, int lo, int hi, int &outMin, int &outMax) -> bool
    {
        if ( StriCmp(p1, key) )
            return false;
        int a = 0, b = 0;
        if ( ParseScriptIntRange(p2, a, b) && a >= lo && b <= hi )
        {
            outMin = a;
            outMax = b;
        }
        else
            ypa_log_out("WARNING: %s = %s is invalid (allowed %d..%d, value or min~max); previous value retained.\n",
                        key, p2.c_str(), lo, hi);
        return true;
    };

    // Radii: 0 (or a 0~0 range) means automatic size; otherwise 1..5000.
    auto radiusRange = [&](const char *key, float &outMin, float &outMax) -> bool
    {
        if ( StriCmp(p1, key) )
            return false;
        float a = 0.0f, b = 0.0f;
        if ( ParseScriptFloatRange(p2, a, b) &&
             ((a == 0.0f && b == 0.0f) || (a >= 1.0f && b <= 5000.0f)) )
        {
            outMin = a;
            outMax = b;
        }
        else
            ypa_log_out("WARNING: %s = %s is invalid (0 = automatic, or 1..5000, value or min~max); previous value retained.\n",
                        key, p2.c_str());
        return true;
    };

    // Guard motion levels: one value 0..10, decimals allowed.
    auto level = [&](const char *key, float &out) -> bool
    {
        if ( StriCmp(p1, key) )
            return false;
        float a = 0.0f, b = 0.0f;
        if ( ParseScriptFloatRange(p2, a, b) && a == b && a >= 0.0f && a <= 10.0f )
            out = a;
        else
            ypa_log_out("WARNING: %s = %s is invalid (0..10); previous value retained.\n", key, p2.c_str());
        return true;
    };

    if ( intRange("orbiter_count", 1, 16, orbiter.count_min, orbiter.count_max) ||
         intRange("orbiter_respawn_time", 100, 600000, orbiter.respawn_time_min, orbiter.respawn_time_max) ||
         intRange("orbiter_strike_first_delay", 0, 60000, orbiter.strike_first_delay_min, orbiter.strike_first_delay_max) ||
         intRange("orbiter_strike_count", 1, 20, orbiter.strike_count_min, orbiter.strike_count_max) ||
         intRange("orbiter_strike_interval", 100, 60000, orbiter.strike_interval_min, orbiter.strike_interval_max) ||
         radiusRange("orbiter_guard_radius", orbiter.guard_radius_min, orbiter.guard_radius_max) ||
         radiusRange("orbiter_siege_radius", orbiter.siege_radius_min, orbiter.siege_radius_max) ||
         level("orbiter_guard_speed", orbiter.guard_speed) ||
         level("orbiter_guard_chaos_factor", orbiter.guard_chaos) )
        return true;

    if ( !StriCmp(p1, "orbiter_strike_mode") )
    {
        if ( !StriCmp(p2, "all_at_once") )
            orbiter.strike_mode = TWeaponOrbiterConfig::STRIKE_ALL_AT_ONCE;
        else if ( !StriCmp(p2, "one_by_one") )
            orbiter.strike_mode = TWeaponOrbiterConfig::STRIKE_ONE_BY_ONE;
        else
            ypa_log_out("WARNING: orbiter_strike_mode = %s is invalid (all_at_once or one_by_one); previous value retained.\n",
                        p2.c_str());
        return true;
    }

    if ( !StriCmp(p1, "orbiter_fade_in") )
    {
        int a = 0, b = 0;
        if ( ParseScriptIntRange(p2, a, b) && a == b && a >= 0 && a <= 10000 )
            orbiter.fade_in = a;
        else
            ypa_log_out("WARNING: orbiter_fade_in = %s is invalid (0..10000 ms); previous value retained.\n", p2.c_str());
        return true;
    }

    if ( !StriCmp(p1, "orbiter_strike_energy_mult") )
    {
        float a = 0.0f, b = 0.0f;
        if ( ParseScriptFloatRange(p2, a, b) && a == b && a >= 0.05f && a <= 10.0f )
            orbiter.strike_energy_mult = a;
        else
            ypa_log_out("WARNING: orbiter_strike_energy_mult = %s is invalid (0.05..10); previous value retained.\n", p2.c_str());
        return true;
    }

    if ( !StriCmp(p1, "orbiter_trigger_radius") )
    {
        float a = 0.0f, b = 0.0f;
        if ( ParseScriptFloatRange(p2, a, b) && a == b && (a == 0.0f || (a >= 1.0f && a <= 20000.0f)) )
            orbiter.trigger_radius = a;
        else
            ypa_log_out("WARNING: orbiter_trigger_radius = %s is invalid (0 = off, or 1..20000); previous value retained.\n", p2.c_str());
        return true;
    }

    return false;
}

TVhclSound *WeaponProtoParser::GetSndFxByName(const std::string &sndname)
{
    if ( !StriCmp(sndname, "normal") )
        return &_wpn->sndFXes[TWeapProto::SND_NORMAL];
    else if ( !StriCmp(sndname, "launch") )
        return &_wpn->sndFXes[TWeapProto::SND_LAUNCH];
    else if ( !StriCmp(sndname, "hit") )
        return &_wpn->sndFXes[TWeapProto::SND_HIT];

    return nullptr;
}

bool WeaponProtoParser::IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt)
{
    _pendingArtilleryArcHeight = -1.0f;
    _pendingArtilleryVerticalHeight = -1.0f;
    if (!StriCmp(word, "new_weapon"))
    {
        _isModify = false;
        _collID = -1;
        _wpnID = parser.stol(opt, nullptr, 0);

        if ( _wpnID < 0 || (size_t)_wpnID >= _o._weaponProtos.size() )
        {
            ypa_log_out("WARNING: new_weapon ignored invalid prototype ID %d.\n", _wpnID);
            _wpn = nullptr;
            return false;
        }

        _wpn = &_o._weaponProtos[_wpnID];

        *_wpn = TWeapProto();

        _wpn->unitID = 4;
        _wpn->name.clear();
        _wpn->energy = 10000;
        _wpn->blast_energy = 0;
        _wpn->blast_falloff = 0;
        _wpn->blast_push = 0.0f;
        _wpn->push = 0.0f;
        _wpn->armor_penetration_targets = 0;
        _wpn->armor_penetration_icon.clear();
        _wpn->recoil = 0.0;
        _wpn->mass = 50.0;
        _wpn->force = 5000.0;
        _wpn->airconst = 50.0;
        _wpn->maxrot = 2.0;
        _wpn->radius = 20.0;
        _wpn->trigger_radius = 0.0;
        _wpn->blast_radius = 0.0;
        _wpn->overeof = 10.0;
        _wpn->vwr_radius = 20.0;
        _wpn->vwr_overeof = 20.0;
        _wpn->energy_heli = 1.0;
        _wpn->energy_tank = 1.0;
        _wpn->energy_flyer = 1.0;
        _wpn->energy_robo = 1.0;
        _wpn->energy_plane = 1.0;
        _wpn->energy_cruiser = 1.0;
        _wpn->energy_glider = 1.0;
        _wpn->energy_zeppelin = 1.0;
        _wpn->energy_ufo = 1.0;
        _wpn->energy_car = 1.0;
        _wpn->energy_gun = 1.0;
        _wpn->energy_all = 1.0;
        _wpn->radius_heli = 0;
        _wpn->radius_tank = 0;
        _wpn->radius_flyer = 0;
        _wpn->radius_robo = 0;
        _wpn->start_speed = 70.0;
        _wpn->grenade_arc_angle = 0.0f;
        _wpn->grenade_arc_gravity = 0.0f;
        _wpn->life_time = 20000;
        _wpn->life_time_min = 20000;
        _wpn->life_time_max = 20000;
        _wpn->life_time_nt = 0;
        _wpn->life_time_nt_min = 0;
        _wpn->life_time_nt_max = 0;
        _wpn->drive_time = 7000;
        _wpn->drive_time_explicit = false;
        _wpn->shot_time = 3000;
        _wpn->shot_time_user = -1;
        _wpn->ramp_up_time = 0;
        _wpn->ramp_up_max_shot_time = 0;
        _wpn->ramp_up_max_weapon_spread_x = 0.0f;
        _wpn->ramp_up_max_weapon_spread_y = 0.0f;
        _wpn->ramp_up_overheat_time = 0;
        _wpn->ramp_up_overheat_hp_drain.Clear();
        _wpn->ramp_up_overheat_icon.clear();
        _wpn->salve_delay = 0;
        _wpn->salve_shots = 0;
        _wpn->homing_time = 0;
        _wpn->homing_time_explicit = false;
        // OpenNeoUA custom: model = laser defaults (vanilla-safe / disabled by default)
        _wpn->laser_energy_tick_time = 250;
        _wpn->laser_energy_tick_time_user = 150;
        _wpn->laser_energy_increment_rate = 0.0;
        _wpn->laser_max_energy = 0.0;
        _wpn->laser_spacing = 40.0;
        _wpn->laser_chain_allow = 0;
        _wpn->laser_chain_max_jumps = 0;
        _wpn->laser_chain_radius = 0.0;
        _wpn->laser_chain_energy_mult = 1.0;
        _wpn->laser_fade_in = 0.0f;
        _wpn->laser_fade_out = 0.0f;
        _wpn->ai_fire_trigger_cone_forward = vec3d();
        _wpn->ai_fire_trigger_cone_vertical = vec3d();
        _wpn->ai_fire_trigger_forward_max_inclination = 0.0f;
        _wpn->ai_fire_trigger_dead_zone = 0.0f;
        _wpn->ai_debuff_retarget_chance = 0.0f;
        _wpn->fire_time_scale = 1.0f;
        _wpn->fire_time_scale_hp_drain.Clear();
        _wpn->snd_launch_at_muzzle = false;
        _wpn->vp_normal = 0;
        _wpn->vp_fire = 1;
        _wpn->vp_megadeth = 2;
        _wpn->vp_wait = 3;
        _wpn->vp_dead = 4;
        _wpn->vp_genesis = 5;
        _wpn->visual_3ds = TExternalVisualSet();
        _wpn->visual_base = TExternalVisualSet();
        _wpn->visual_scale = vec3d(1.0, 1.0, 1.0);
        _wpn->visual_rotation = vec3d(0.0, 0.0, 0.0);
        _wpn->visual_spin = vec3d(0.0, 0.0, 0.0);
        _wpn->collision_shape.clear();
        _wpn->chaos_factor = 0.0f;
        _wpn->chaos_radius = 0.0f;
        _wpn->visual_tint = TVisualTint();
        _wpn->vp_trail_scale = vec3d(1.0, 1.0, 1.0);
        _wpn->vp_trail_spin = vec3d(0.0, 0.0, 0.0);
        _wpn->vp_trail_tint = TVisualTint();
        _wpn->tracer = TWeaponTracerConfig();
        _wpn->type_icon = 65;
        _wpn->debuff_id = -1;
        _wpn->debuff_name.clear();
        _wpn->ground_decal_id = -1;
        _wpn->ground_decal_size = TDecalSizeOverride();
        _wpn->crater = TCraterConfig();
        _wpn->debuff = TWeaponDebuffConfig();
        _wpn->delay_time_debuff_id = 0;
        _wpn->delay_time_debuff = TWeaponDebuffConfig();
        _wpn->blast_debuff_id = 0;
        _wpn->blast_debuff_name.clear();
        _wpn->blast_debuff = TWeaponDebuffConfig();
        _wpn->cluster = TWeaponClusterConfig();
        InitSoundFXDefaults(_wpn->cluster.snd, 120);
        _wpn->chain = TWeaponChainConfig();

        for (TVhclSound &fx : _wpn->sndFXes)
            InitSoundFXDefaults(fx, 120);

        // OpenNeoUA custom: player-only launch shake defaults. Zero mag0 keeps
        // the feature disabled until authored; mute 0 makes the local feedback
        // independent from third-person camera distance.
        _wpn->shk_launch_player.mag0 = 0.0;
        _wpn->shk_launch_player.time = 1000;
        _wpn->shk_launch_player.mute = 0.0;
        _wpn->shk_launch_player.pos.x = 0.2;
        _wpn->shk_launch_player.pos.y = 0.2;
        _wpn->shk_launch_player.pos.z = 0.2;

        _wpn->initParams.clear();
        return true;
    }
    else if (!StriCmp(word, "modify_weapon"))
    {
        _collID = -1;
        _wpnID = parser.stol(opt, nullptr, 0);

        if ( _wpnID < 0 || (size_t)_wpnID >= _o._weaponProtos.size() )
        {
            ypa_log_out("WARNING: modify_weapon ignored invalid prototype ID %d.\n", _wpnID);
            _wpn = nullptr;
            _isModify = false;
            return false;
        }

        _wpn = &_o._weaponProtos[_wpnID];
        _isModify = true;

        _o._upgradeWeaponId = _wpnID;
        return true;
    }

    return false;
}

int WeaponProtoParser::Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2)
{
    if ( !StriCmp(p1.substr(0, 8), "cluster_") ||
         !StriCmp(p1.substr(0, 12), "pal_cluster_") ||
         !StriCmp(p1.substr(0, 12), "shk_cluster_") ||
         !StriCmp(p1.substr(0, 12), "snd_cluster_") )
        _wpn->cluster.enable = true;
    if ( !StriCmp(p1.substr(0, 6), "chain_") )
        _wpn->chain.allow = true;
    if ( !StriCmp(p1.substr(0, 12), "laser_chain_") )
        _wpn->laser_chain_allow = 1;

    if ( !StriCmp(p1, "end") )
    {
        if ( _wpn->IsLaser() && ! _wpn->HasAIFireTriggerArea() )
        {
            ypa_log_out("ERROR: weapon %d model = laser requires exactly one valid AI fire cone.\n", _wpnID);
            return ScriptParser::RESULT_BAD_DATA;
        }
        if ( !_wpn->HasAIFireTriggerArea() &&
             (_wpn->ai_fire_trigger_cone_forward.x > 0.0 || _wpn->ai_fire_trigger_cone_vertical.x > 0.0) )
            ypa_log_out("WARNING: weapon %d AI fire volume ignored: select one volume compatible with its weapon model. Existing fire control retained.\n", _wpnID);
        const bool vertical = _wpn->artillery_shell_mode == TWeapProto::ARTILLERY_SHELL_MODE_VERTICAL_BARRAGE;
        const float height = vertical ? _pendingArtilleryVerticalHeight : _pendingArtilleryArcHeight;
        if ( height >= 0.0f )
        {
            if ( vertical )
                _wpn->artillery_shell_vertical_height = height;
            else
                _wpn->artillery_shell_arc_height = height;
        }
        if ( (vertical ? _pendingArtilleryArcHeight : _pendingArtilleryVerticalHeight) >= 0.0f )
            ypa_log_out("WARNING: weapon %d %s ignored in %s mode.\n",
                        _wpnID, vertical ? "artillery_shell_arc_height" : "artillery_shell_vertical_height",
                        vertical ? "vertical_barrage" : "ballistic");
        return ScriptParser::RESULT_SCOPE_END;
    }

    if ( ParseCompoundCollisionParameter(parser, p1, p2, _wpn->coll, _collID) )
        return ScriptParser::RESULT_OK;

    if ( !StriCmp(p1, "disable_database") )
    {
        _wpn->disable_database = StrGetBool(p2);
        return ScriptParser::RESULT_OK;
    }
    if ( !StriCmp(p1, "disable_collision") )
    {
        _wpn->disable_collision = StrGetBool(p2);
        return ScriptParser::RESULT_OK;
    }
    if ( !StriCmp(p1, "weapon_use_vehicle_fire_state") )
    {
        _wpn->weapon_use_vehicle_fire_state = StrGetBool(p2);
        return ScriptParser::RESULT_OK;
    }
    if ( !StriCmp(p1, "collision_shape") )
    {
        _wpn->collision_shape.clear();
        if (p2.empty() || p2 == "0") return ScriptParser::RESULT_OK;
        if (!uaNormalizeDataAssetPath(p2, &_wpn->collision_shape, false))
            ypa_log_out("WARNING: invalid collision_shape %s; existing collision retained.\n", p2.c_str());
        return ScriptParser::RESULT_OK;
    }

    if ( !StriCmp(p1, "model") )
    {
        if ( !StriCmp(p2, "grenade") )
            _wpn->_weaponFlags = TWeapProto::WEAPON_FLAGS_GRENADE;
        else if ( !StriCmp(p2, "arc_grenade") )
            _wpn->_weaponFlags = TWeapProto::WEAPON_FLAGS_ARC_GRENADE;
        else if ( !StriCmp(p2, "rocket") )
            _wpn->_weaponFlags = TWeapProto::WEAPON_FLAGS_ROCKET;
        else if ( !StriCmp(p2, "missile") )
            _wpn->_weaponFlags = TWeapProto::WEAPON_FLAGS_MISSILE;
        else if ( !StriCmp(p2, "anti_air_missile") )
            _wpn->_weaponFlags = TWeapProto::WEAPON_FLAGS_ANTI_AIR_MISSILE;
        else if ( !StriCmp(p2, "vertical_bomb") )
            _wpn->_weaponFlags = TWeapProto::WEAPON_FLAGS_VERTICAL_BOMB;
        else if ( !StriCmp(p2, "artillery_shell") )
            _wpn->_weaponFlags = TWeapProto::WEAPON_FLAGS_ARTILLERY_SHELL;
        else if ( !StriCmp(p2, "laser") )
            _wpn->_weaponFlags = TWeapProto::WEAPON_FLAGS_LASER;
        else if ( !StriCmp(p2, "kamikaze") )
            _wpn->_weaponFlags = TWeapProto::WEAPON_FLAGS_KAMIKAZE;
        else if ( !StriCmp(p2, "orbiter") )
            _wpn->_weaponFlags = TWeapProto::WEAPON_FLAGS_ORBITER;
        else if ( !StriCmp(p2, "bomb") || !StriCmp(p2, "special") )
            _wpn->_weaponFlags = TWeapProto::WEAPON_FLAGS_BOMB;
        else
            return ScriptParser::RESULT_BAD_DATA;
    }
    else if ( !StriCmp(p1, "enable") )
    {
        const int faction = ParseFactionIndex(p1, p2);
        if ( faction >= 0 )
            _wpn->enable_mask |= 1 << faction;
    }
    else if ( !StriCmp(p1, "disable") )
    {
        const int faction = ParseFactionIndex(p1, p2);
        if ( faction >= 0 )
            _wpn->enable_mask &= ~(1 << faction);
    }
    else if ( !StriCmp(p1, "name") )
    {
        _wpn->name = p2;
        std::replace(_wpn->name.begin(), _wpn->name.end(), '_', ' ');
    }
    else if ( !StriCmp(p1, "energy") )
    {
        _wpn->energy = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "energy_per_second") )
    {
        _wpn->energy_per_second = ParseBoundedNonNegativeFiniteOrFallback(
            parser, p2, 100000000.0f, 0.0f);
    }
    else if ( !StriCmp(p1, "blast_energy") )
    {
        ParseBoundedIntegerParam("blast_energy", p1, p2, 0, 100000000, 0, _wpn->blast_energy);
    }

    else if ( !StriCmp(p1, "blast_falloff") )
    {
        _wpn->blast_falloff = StrGetBool(p2) ? 1 : 0;
    }
    else if ( !StriCmp(p1, "blast_push") )
    {
        _wpn->blast_push = ClampPushIntensity(parser.stof(p2, nullptr));
    }
    else if ( !StriCmp(p1, "push") )
    {
        _wpn->push = ClampPushIntensity(parser.stof(p2, nullptr));
    }
    else if ( !StriCmp(p1, "armor_penetration_targets") )
    {
        _wpn->armor_penetration_targets = std::max(parser.stol(p2, nullptr, 0), 0L);
    }
    else if ( !StriCmp(p1, "armor_penetration_icon") )
    {
        ParseWeaponDataRelativeIconPath(p2, _wpn->armor_penetration_icon);
    }
    else if ( !StriCmp(p1, "recoil") )
    {
        _wpn->recoil = ClampRecoilMultiplier(parser.stof(p2, nullptr));
    }
    else if ( !StriCmp(p1, "debuff_id") )
        ParseDebuffLink(parser, p2, 0, -1, _wpn->debuff_id, _wpn->debuff_name);
    else if ( !StriCmp(p1, "blast_debuff_id") )
        ParseDebuffLink(parser, p2, 1, 0, _wpn->blast_debuff_id, _wpn->blast_debuff_name);
    else if ( !StriCmp(p1, "ground_decal_size") )
        ParseDecalSizeOverride("ground_decal_size", p2, _wpn->ground_decal_size);
    else if ( ParseCraterParam(p1, p2, _wpn->crater) )
    {
        // OpenNeoUA custom: terrain crater (shared with vehicles).
    }
    else if ( !StriCmp(p1, "ground_decal_id") )
    {
        const long value = parser.stol(p2, nullptr, 0);
        _wpn->ground_decal_id = value >= 0 && value <= std::numeric_limits<int32_t>::max()
            ? (int32_t)value
            : -1;
    }
    else if ( !StriCmp(p1, "energy_heli") )
    {
        _wpn->energy_heli = parser.stof(p2, nullptr);
        _wpn->energy_heli_defined = true;
    }
    else if ( !StriCmp(p1, "energy_tank") )
    {
        _wpn->energy_tank = parser.stof(p2, nullptr);
        _wpn->energy_tank_defined = true;
    }
    else if ( !StriCmp(p1, "energy_flyer") )
    {
        _wpn->energy_flyer = parser.stof(p2, nullptr);
        _wpn->energy_flyer_defined = true;
    }
    else if ( !StriCmp(p1, "energy_robo") )
    {
        _wpn->energy_robo = parser.stof(p2, nullptr);
        _wpn->energy_robo_defined = true;
    }
    else if ( !StriCmp(p1, "energy_plane") )
    {
        _wpn->energy_plane = parser.stof(p2, nullptr);
        _wpn->energy_plane_defined = true;
    }
    else if ( !StriCmp(p1, "energy_cruiser") )
    {
        _wpn->energy_cruiser = parser.stof(p2, nullptr);
        _wpn->energy_cruiser_defined = true;
    }
    else if ( !StriCmp(p1, "energy_glider") )
    {
        _wpn->energy_glider = parser.stof(p2, nullptr);
        _wpn->energy_glider_defined = true;
    }
    else if ( !StriCmp(p1, "energy_zeppelin") )
    {
        _wpn->energy_zeppelin = parser.stof(p2, nullptr);
        _wpn->energy_zeppelin_defined = true;
    }
    else if ( !StriCmp(p1, "energy_ufo") )
    {
        _wpn->energy_ufo = parser.stof(p2, nullptr);
        _wpn->energy_ufo_defined = true;
    }
    else if ( !StriCmp(p1, "energy_car") )
    {
        _wpn->energy_car = parser.stof(p2, nullptr);
        _wpn->energy_car_defined = true;
    }
    else if ( !StriCmp(p1, "energy_gun") )
    {
        _wpn->energy_gun = parser.stof(p2, nullptr);
        _wpn->energy_gun_defined = true;
    }
    else if ( !StriCmp(p1, "energy_all") )
    {
        _wpn->energy_all = 1.0f;
        bool valid = false;
        try
        {
            size_t used = 0;
            const float value = std::stof(p2, &used);
            valid = used == p2.size() && std::isfinite(value) && value >= 0.0f;
            if ( valid )
                _wpn->energy_all = std::min(value, 1000.0f);
        }
        catch (const std::exception &) {}
        if ( !valid )
            ypa_log_out("WARNING: weapon %d energy_all='%s' is invalid; using 1.\n", _wpnID, p2.c_str());
    }
    else if ( !StriCmp(p1, "mass") )
    {
        _wpn->mass = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "force") )
    {
        _wpn->force = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "maxrot") )
    {
        _wpn->maxrot = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "airconst") )
    {
        _wpn->airconst = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "radius") )
    {
        _wpn->radius = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "trigger_radius") )
    {
        // Canonical model=kamikaze fuse value. Zero, absent, negative,
        // malformed and non-finite values all mean physical contact.
        _wpn->trigger_radius = NonNegativeFiniteOrZero(parser.stof(p2, nullptr));
    }
    else if ( !StriCmp(p1, "fire_time_scale") )
    {
        float scale = parser.stof(p2, nullptr);
        if ( !std::isfinite(scale) || scale <= 0.0f || scale >= 1.0f )
            _wpn->fire_time_scale = 1.0f;
        else
            _wpn->fire_time_scale = std::max(0.05f, scale);
    }
    else if ( !StriCmp(p1, "fire_time_scale_hp_drain") )
    {
        ParseAbsoluteOrPercent(p2, _wpn->fire_time_scale_hp_drain, 100.0f);
    }
    else if ( !StriCmp(p1, "snd_launch_at_muzzle") )
    {
        _wpn->snd_launch_at_muzzle = StrGetBool(p2);
    }
    else if ( !StriCmp(p1, "blast_radius") )
    {
        _wpn->blast_radius = ParseBoundedNonNegativeFiniteOrFallback(parser, p2, 12000.0f, 0.0f);
    }

    else if ( !StriCmp(p1, "radius_heli") )
    {
        _wpn->radius_heli = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "radius_tank") )
    {
        _wpn->radius_tank = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "radius_flyer") )
    {
        _wpn->radius_flyer = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "radius_robo") )
    {
        _wpn->radius_robo = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "overeof") )
    {
        _wpn->overeof = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "vwr_radius") )
    {
        _wpn->vwr_radius = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "vwr_overeof") )
    {
        _wpn->vwr_overeof = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "start_speed") )
    {
        _wpn->start_speed = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "grenade_arc_angle") )
    {
        // model = arc_grenade only: one-time launch elevation in degrees.
        _wpn->grenade_arc_angle = std::min(ParseNonNegativeIniFloatOrZero(p2), 89.0f);
    }
    else if ( !StriCmp(p1, "grenade_arc_gravity") )
    {
        // model = arc_grenade only: downward acceleration. Zero/absent/invalid
        // selects the engine-standard gravity in the runtime.
        _wpn->grenade_arc_gravity = std::min(ParseNonNegativeIniFloatOrZero(p2), 1000.0f);
    }
    else if ( !StriCmp(p1, "cluster_generations") )
    {
        int generations = parser.stol(p2, nullptr, 0);
        _wpn->cluster.generations = generations > 0 ? generations : 0;
    }
    else if ( !StriCmp(p1, "cluster_count") )
    {
        int countMin = 0;
        int countMax = 0;
        if ( World::ParsePositiveIntRangeValue(
                 p2, (int)TWeaponClusterConfig::MAX_COUNT,
                 countMin, countMax) )
        {
            _wpn->cluster.count = countMin;
            _wpn->cluster.count_max = countMax;
        }
        else
        {
            _wpn->cluster.count = 0;
            _wpn->cluster.count_max = 0;
        }
    }
    else if ( !StriCmp(p1, "cluster_weapon_id") )
    {
        int weaponId = parser.stol(p2, nullptr, 0);
        _wpn->cluster.weapon_id = weaponId > 0 ? weaponId : 0;
    }
    else if ( !StriCmp(p1, "cluster_trigger_type") )
    {
        // "detonate" = split on any detonation (0). "time_<ms>" = split mid-air after that many
        // milliseconds. Anything else is reported and counts as "detonate".
        _wpn->cluster.trigger_time = 0;
        if ( StriCmp(p2, "detonate") != 0 )
        {
            int triggerTime = 0;
            if ( p2.size() > 5 && !StriCmp(p2.substr(0, 5), "time_") &&
                 p2.find_first_not_of("0123456789", 5) == std::string::npos &&
                 p2.size() - 5 <= 9 )
                triggerTime = (int)std::stol(p2.substr(5));
            if ( triggerTime > 0 )
                _wpn->cluster.trigger_time = triggerTime;
            else
                ypa_log_out("WARNING: invalid cluster_trigger_type %s; the cluster splits on detonation.\n", p2.c_str());
        }
    }
    else if ( !StriCmp(p1, "cluster_horizontal_angle") )
    {
        float angleMin = 0.0f;
        float angleMax = 0.0f;
        _wpn->cluster.horizontal_angle_set =
            ParseScriptFloatRange(p2, angleMin, angleMax);
        _wpn->cluster.horizontal_angle_min =
            _wpn->cluster.horizontal_angle_set ? angleMin : 0.0f;
        _wpn->cluster.horizontal_angle_max =
            _wpn->cluster.horizontal_angle_set ? angleMax : 0.0f;
    }
    else if ( !StriCmp(p1, "cluster_vertical_angle") )
    {
        float angleMin = 0.0f;
        float angleMax = 0.0f;
        _wpn->cluster.vertical_angle_set =
            ParseScriptFloatRange(p2, angleMin, angleMax);
        _wpn->cluster.vertical_angle_min =
            _wpn->cluster.vertical_angle_set ? angleMin : 0.0f;
        _wpn->cluster.vertical_angle_max =
            _wpn->cluster.vertical_angle_set ? angleMax : 0.0f;
    }
    else if ( !StriCmp(p1, "cluster_spread_xy") )
    {
        std::string axis[2];
        if ( ReadTuple(p1, p2, 2, axis) )
        {
            float spreadX = parser.stof(axis[0], nullptr);
            float spreadY = parser.stof(axis[1], nullptr);
            _wpn->cluster.spread_x = spreadX > 0.0 ? spreadX : 0.0;
            _wpn->cluster.spread_y = spreadY > 0.0 ? spreadY : 0.0;
        }
    }
    else if ( !StriCmp(p1, "cluster_ai_group_radius") )
    {
        // Capped to keep the neighbour search within a few sectors.
        _wpn->cluster.ai_group_radius = std::min(ParseNonNegativeIniFloatOrZero(p2), 5000.0f);
    }
    else if ( !StriCmp(p1, "cluster_target_radius") )
    {
        // Same cap as cluster_ai_group_radius; absent, zero or invalid = off.
        _wpn->cluster.target_radius = std::min(ParseNonNegativeIniFloatOrZero(p2), 5000.0f);
    }
    else if ( !StriCmp(p1, "cluster_vp") )
    {
        int vp = parser.stol(p2, nullptr, 0);
        _wpn->cluster.vp = vp > 0 ? vp : 0;
    }
    else if ( !StriCmp(p1, "cluster_3ds") )
    {
        _wpn->cluster.mesh3ds = p2;
    }
    else if ( !StriCmp(p1, "cluster_base") )
    {
        _wpn->cluster.basePath = p2;
    }
    else if ( !StriCmp(p1, "snd_cluster_sample") )
    {
        _wpn->cluster.snd.MainSample.Name = p2;
    }
    else if ( !StriCmp(p1, "snd_cluster_pitch") )
    {
        ParseSoundPitchRange(p2, _wpn->cluster.snd);
    }
    else if ( !StriCmp(p1, "snd_cluster_volume") )
    {
        _wpn->cluster.snd.volume = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "snd_cluster_fade_inout") )
    {
        ParseFadeInOut(parser, p1, p2, _wpn->cluster.snd.fade_in, _wpn->cluster.snd.fade_out);
    }
    else if ( !StriCmp(p1, "pal_cluster_fade_inout") )
    {
        ParseFadeInOut(parser, p1, p2, _wpn->cluster.snd.sndPrm.fade_in, _wpn->cluster.snd.sndPrm.fade_out);
    }
    else if ( !StriCmp(p1, "shk_cluster_fade_inout") )
    {
        ParseFadeInOut(parser, p1, p2, _wpn->cluster.snd.sndPrm_shk.fade_in, _wpn->cluster.snd.sndPrm_shk.fade_out);
    }
    else if ( !StriCmp(p1, "pal_cluster_slot") )
    {
        _wpn->cluster.snd.sndPrm.slot = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "pal_cluster_mag0") )
    {
        _wpn->cluster.snd.sndPrm.mag0 = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "pal_cluster_mag1") )
    {
        _wpn->cluster.snd.sndPrm.mag1 = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "pal_cluster_time") )
    {
        _wpn->cluster.snd.sndPrm.time = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "shk_cluster_slot") )
    {
        _wpn->cluster.snd.sndPrm_shk.ApplyLegacySlot(parser.stol(p2, nullptr, 0));
    }
    else if ( !StriCmp(p1, "shk_cluster_mag0") )
    {
        _wpn->cluster.snd.sndPrm_shk.mag0 = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "shk_cluster_mag1") )
    {
        _wpn->cluster.snd.sndPrm_shk.mag1 = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "shk_cluster_time") )
    {
        _wpn->cluster.snd.sndPrm_shk.time = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "shk_cluster_mute") )
    {
        _wpn->cluster.snd.sndPrm_shk.mute = parser.stof(p2, nullptr);
    }
    else if ( !StriCmp(p1, "shk_cluster_xyz") )
    {
        std::string axis[3];
        if ( ReadTuple(p1, p2, 3, axis) )
        {
            _wpn->cluster.snd.sndPrm_shk.pos.x = parser.stof(axis[0], nullptr);
            _wpn->cluster.snd.sndPrm_shk.pos.y = parser.stof(axis[1], nullptr);
            _wpn->cluster.snd.sndPrm_shk.pos.z = parser.stof(axis[2], nullptr);
        }
    }
    else if ( !StriCmp(p1, "chain_max_jumps") )
    {
        int maxJumps = parser.stol(p2, nullptr, 0);
        _wpn->chain.max_jumps = maxJumps > 0 ? maxJumps : 0;
    }
    else if ( !StriCmp(p1, "chain_radius") )
    {
        float radius = parser.stof(p2, nullptr);
        _wpn->chain.radius = radius > 0.0 ? radius : 0.0;
    }
    else if ( !StriCmp(p1, "chain_energy_mult") )
    {
        float mult = parser.stof(p2, nullptr);
        _wpn->chain.energy_mult = mult > 0.0 ? mult : 0.0;
    }
    else if ( !StriCmp(p1, "chain_jump_delay") )
    {
        int delay = parser.stol(p2, nullptr, 0);
        _wpn->chain.jump_delay = delay > 0 ? delay : 0;
    }
    else if ( ParseOrbiterParam(p1, p2, _wpn->orbiter) )
    {
        // orbiter_* keys are fully handled (and validated) by ParseOrbiterParam().
    }
    else if ( !StriCmp(p1, "boomerang_return_mode") )
    {
        if ( !StriCmp(p2, "lifetime") )
            _wpn->boomerang_return_mode = TWeapProto::BOOMERANG_LIFETIME;
        else if ( !StriCmp(p2, "lifetime_or_impact") )
            _wpn->boomerang_return_mode = TWeapProto::BOOMERANG_LIFETIME_OR_IMPACT;
        else
            _wpn->boomerang_return_mode = TWeapProto::BOOMERANG_NONE;
    }
    else if ( !StriCmp(p1, "life_time") )
    {
        int minLifeTime = 0;
        int maxLifeTime = 0;
        if ( ParseScriptIntRange(p2, minLifeTime, maxLifeTime) )
        {
            _wpn->life_time = minLifeTime;
            _wpn->life_time_min = minLifeTime;
            _wpn->life_time_max = maxLifeTime;
        }
        else if ( p2.find('~') == std::string::npos )
        {
            _wpn->life_time = parser.stol(p2, nullptr, 0);
            _wpn->life_time_min = _wpn->life_time;
            _wpn->life_time_max = _wpn->life_time;
        }
        else
        {
            // Do not let stol() silently accept only the first endpoint of a
            // malformed range such as 2500~3000~3500.
            _wpn->life_time = 0;
            _wpn->life_time_min = 0;
            _wpn->life_time_max = 0;
        }
    }
    else if ( !StriCmp(p1, "life_time_nt") )
    {
        int minLifeTime = 0;
        int maxLifeTime = 0;
        if ( p2.find('~') != std::string::npos )
        {
            // Range min~max; a malformed range disables the override (0).
            if ( !ParseScriptIntRange(p2, minLifeTime, maxLifeTime) )
                minLifeTime = maxLifeTime = 0;
        }
        else
        {
            minLifeTime = maxLifeTime = parser.stol(p2, nullptr, 0);
        }
        _wpn->life_time_nt = minLifeTime;
        _wpn->life_time_nt_min = minLifeTime;
        _wpn->life_time_nt_max = maxLifeTime;
    }
    else if ( !StriCmp(p1, "drive_time") )
    {
        const int positiveTime = ParsePositiveIntOrZero(p2);
        if ( positiveTime > 0 )
            _wpn->drive_time = positiveTime;
        else
        {
            // Preserve legacy zero/negative values without opening a parser error
            // dialog for malformed or overflowing values.
            char *end = nullptr;
            errno = 0;
            const long value = std::strtol(p2.c_str(), &end, 0);
            _wpn->drive_time = errno == 0 && end != p2.c_str() && *end == '\0' && value <= 0
                ? (int)value : 0;
        }
        _wpn->drive_time_explicit = positiveTime > 0;
    }
    else if ( !StriCmp(p1, "delay_time") )
    {
        _wpn->delay_time = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "delay_time_debuff_id") )
    {
        const long value = parser.stol(p2, nullptr, 0);
        _wpn->delay_time_debuff_id = value > 0 && value <= std::numeric_limits<int32_t>::max()
            ? (int32_t)value
            : 0;
    }
    else if ( !StriCmp(p1, "shot_time") )
    {
        _wpn->shot_time = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "shot_time_user") )
    {
        _wpn->shot_time_user = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "weapon_energy_cost") )
    {
        TAuthoredScalar value;
        _wpn->weapon_energy_cost = 0.0f;
        _wpn->weapon_energy_cost_defined = false;

        if ( ParseAuthoredScalar(p2, value) && value.percent &&
             std::isfinite(value.value) && value.value >= 0.0f )
        {
            _wpn->weapon_energy_cost = std::min(value.value, 100.0f);
            _wpn->weapon_energy_cost_defined = true;
        }
        else
        {
            ypa_log_out("WARNING: weapon %d weapon_energy_cost='%s' is invalid; expected an explicit percentage in range 0%%-100%%. Falling back to legacy weapon energy drain.\n",
                        _wpnID, p2.c_str());
        }
    }
    else if ( !StriCmp(p1, "ai_debuff_retarget_chance") )
    {
        // Explicit percentage like weapon_energy_cost: a bare number is ambiguous.
        TAuthoredScalar value;
        _wpn->ai_debuff_retarget_chance = 0.0f;

        if ( ParseAuthoredScalar(p2, value) && value.percent &&
             std::isfinite(value.value) && value.value >= 0.0f )
            _wpn->ai_debuff_retarget_chance = std::min(value.value, 100.0f);
        else
            ypa_log_out("WARNING: weapon %d ai_debuff_retarget_chance='%s' is invalid; expected a percentage in range 0%%-100%%. Disabled.\n",
                        _wpnID, p2.c_str());
    }
    else if ( !StriCmp(p1, "ramp_up_time") )
    {
        _wpn->ramp_up_time = NonNegativeFiniteMilliseconds(parser, p2);
    }
    else if ( !StriCmp(p1, "ramp_up_max_shot_time") )
    {
        _wpn->ramp_up_max_shot_time = NonNegativeFiniteMilliseconds(parser, p2);
    }
    else if ( !StriCmp(p1, "ramp_up_max_weapon_spread_xy") )
    {
        std::string axis[2];
        if ( ReadTuple(p1, p2, 2, axis) )
        {
            _wpn->ramp_up_max_weapon_spread_x =
                NonNegativeFiniteOrZero(parser.stof(axis[0], nullptr));
            _wpn->ramp_up_max_weapon_spread_y =
                NonNegativeFiniteOrZero(parser.stof(axis[1], nullptr));
        }
    }
    else if ( !StriCmp(p1, "ramp_up_overheat_time") )
    {
        _wpn->ramp_up_overheat_time = NonNegativeFiniteMilliseconds(parser, p2);
    }
    else if ( !StriCmp(p1, "ramp_up_overheat_hp_drain") )
    {
        ParseAbsoluteOrPercent(p2, _wpn->ramp_up_overheat_hp_drain, 100.0f);
    }
    else if ( !StriCmp(p1, "ramp_up_overheat_icon") )
    {
        ParseWeaponDataRelativeIconPath(p2, _wpn->ramp_up_overheat_icon);
    }
    else if ( !StriCmp(p1, "shk_launch_player_slot") )
    {
        _wpn->shk_launch_player.ApplyLegacySlot(parser.stol(p2, nullptr, 0));
    }
    else if ( !StriCmp(p1, "shk_launch_player_time") )
    {
        const int time = parser.stol(p2, nullptr, 0);
        _wpn->shk_launch_player.time = time > 0 ? time : 0;
    }
    else if ( !StriCmp(p1, "shk_launch_player_mag0") )
    {
        const float mag = parser.stof(p2, nullptr);
        _wpn->shk_launch_player.mag0 = std::isfinite(mag) && mag >= 0.0f ? mag : 0.0f;
    }
    else if ( !StriCmp(p1, "shk_launch_player_mag1") )
    {
        const float mag = parser.stof(p2, nullptr);
        _wpn->shk_launch_player.mag1 = std::isfinite(mag) && mag >= 0.0f ? mag : 0.0f;
    }
    else if ( !StriCmp(p1, "shk_launch_player_fade_inout") )
    {
        ParseFadeInOut(parser, p1, p2, _wpn->shk_launch_player.fade_in, _wpn->shk_launch_player.fade_out);
    }
    else if ( !StriCmp(p1, "salve_shots") )
    {
        _wpn->salve_shots = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "salve_delay") )
    {
        _wpn->salve_delay = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "homing_time") )
    {
        const int positiveTime = ParsePositiveIntOrZero(p2);
        if ( positiveTime > 0 )
        {
            _wpn->homing_time = positiveTime;
            _wpn->homing_time_explicit = true;
        }
        else
        {
            char *end = nullptr;
            errno = 0;
            const long value = std::strtol(p2.c_str(), &end, 0);
            const bool exactZero =
                errno == 0 && end != p2.c_str() && *end == '\0' && value == 0;
            _wpn->homing_time = 0;
            _wpn->homing_time_explicit = exactZero;
        }
    }
    else if ( !StriCmp(p1, "homing_force") )
    {
        // Invalid, negative or zero values keep vanilla guidance; 10 rad/s is already close to an instant snap.
        const float force = parser.stof(p2, nullptr);
        _wpn->homing_force = (std::isfinite(force) && force > 0.0f) ? std::min(force, 10.0f) : 0.0f;
    }
    // ---- OpenNeoUA custom: model = laser parameters ----
    else if ( !StriCmp(p1, "laser_energy_tick_time") )
    {
        int tickTime = parser.stol(p2, nullptr, 0);
        _wpn->laser_energy_tick_time = tickTime > 0 ? tickTime : 250;
    }
    else if ( !StriCmp(p1, "laser_energy_tick_time_user") )
    {
        int tickTime = parser.stol(p2, nullptr, 0);
        _wpn->laser_energy_tick_time_user = tickTime > 0 ? tickTime : 150;
    }
    else if ( !StriCmp(p1, "laser_energy_increment_rate") )
    {
        float rate = parser.stof(p2, nullptr);
        _wpn->laser_energy_increment_rate = rate > 0.0 ? rate : 0.0;
    }
    else if ( !StriCmp(p1, "laser_max_energy") )
    {
        float maxEnergy = parser.stof(p2, nullptr);
        _wpn->laser_max_energy = maxEnergy > 0.0 ? maxEnergy : 0.0;
    }
    else if ( !StriCmp(p1, "laser_spacing") )
    {
        float spacing = parser.stof(p2, nullptr);
        if ( spacing <= 0.0 )
            spacing = 40.0;
        if ( spacing < 20.0 )
            spacing = 20.0;
        if ( spacing > 500.0 )
            spacing = 500.0;
        _wpn->laser_spacing = spacing;
    }
    else if ( !StriCmp(p1, "laser_fade_inout") )
    {
        _wpn->laser_fade_in = _wpn->laser_fade_out = 0.0f;
        std::string lengths[2];
        if ( ReadTuple(p1, p2, 2, lengths) )
        {
            float parsed[2] = {};
            bool valid = true;
            for (int i = 0; i < 2; ++i)
            {
                try
                {
                    size_t used = 0;
                    const float value = std::stof(lengths[i], &used);
                    if ( used != lengths[i].size() || !std::isfinite(value) || value < 0.0f )
                        valid = false;
                    else
                        parsed[i] = std::min(value, 50000.0f);
                }
                catch (const std::exception &) { valid = false; }
            }
            if ( valid )
            {
                _wpn->laser_fade_in = parsed[0];
                _wpn->laser_fade_out = parsed[1];
            }
        }
    }
    else if ( !StriCmp(p1, "laser_chain_max_jumps") )
    {
        int maxJumps = parser.stol(p2, nullptr, 0);
        _wpn->laser_chain_max_jumps = maxJumps > 0 ? maxJumps : 0;
    }
    else if ( !StriCmp(p1, "laser_chain_radius") )
    {
        float radius = parser.stof(p2, nullptr);
        _wpn->laser_chain_radius = radius > 0.0 ? radius : 0.0;
    }
    else if ( !StriCmp(p1, "laser_chain_energy_mult") )
    {
        float mult = parser.stof(p2, nullptr);
        _wpn->laser_chain_energy_mult = std::isfinite(mult) && mult > 0.0f ? mult : 1.0f;
    }
    else if ( !StriCmp(p1, "ai_fire_trigger_cone_forward_xyz") ||
              !StriCmp(p1, "ai_fire_trigger_cone_vertical_xyz") )
    {
        const bool coneVertical = !StriCmp(p1, "ai_fire_trigger_cone_vertical_xyz");
        vec3d &size = coneVertical ? _wpn->ai_fire_trigger_cone_vertical : _wpn->ai_fire_trigger_cone_forward;
        size = vec3d();
        if ( p2 == "0" )
            return ScriptParser::RESULT_OK;

        const int count = 3;
        std::string axis[3];
        bool valid = ReadTuple(p1, p2, count, axis);
        float values[3] = {};
        for (int i = 0; valid && i < count; ++i)
        {
            try
            {
                size_t used = 0;
                values[i] = std::stof(axis[i], &used);
                valid = used == axis[i].size() && std::isfinite(values[i]) && values[i] > 0.0f;
            }
            catch (const std::exception &) { valid = false; }
        }
        if ( values[0] >= 180.0f || values[1] >= 180.0f )
            valid = false;
        if ( valid )
            size = vec3d(values[0], values[1], values[2]);
        else
            ypa_log_out("WARNING: weapon %d %s='%s' is invalid; expected %d positive finite values (cone angles < 180). Volume disabled.\n",
                        _wpnID, p1.c_str(), p2.c_str(), count);
    }
    else if ( !StriCmp(p1, "ai_fire_trigger_forward_max_inclination") ||
              !StriCmp(p1, "ai_fire_trigger_dead_zone") )
    {
        const bool tilt = !StriCmp(p1, "ai_fire_trigger_forward_max_inclination");
        float &valueOut = tilt ? _wpn->ai_fire_trigger_forward_max_inclination : _wpn->ai_fire_trigger_dead_zone;
        valueOut = 0.0f;
        bool valid = false;
        try
        {
            size_t used = 0;
            const float value = std::stof(p2, &used);
            valid = used == p2.size() && std::isfinite(value) && value >= 0.0f &&
                    (tilt ? value < 90.0f : value <= 30000.0f);
            if ( valid )
                valueOut = value;
        }
        catch (const std::exception &) {}
        if ( !valid )
            ypa_log_out("WARNING: weapon %d %s='%s' is invalid; value disabled.\n",
                        _wpnID, p1.c_str(), p2.c_str());
    }
    else if ( !StriCmp(p1, "add_energy") )
    {
        _wpn->energy += parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "add_energy_heli") )
    {
        _wpn->energy_heli += parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "add_energy_tank") )
    {
        _wpn->energy_tank += parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "add_energy_flyer") )
    {
        _wpn->energy_flyer += parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "add_energy_Robo") )
    {
        _wpn->energy_robo += parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "add_energy_plane") )
    {
        if ( !_wpn->energy_plane_defined )
            _wpn->energy_plane = _wpn->energy_flyer;
        _wpn->energy_plane += parser.stol(p2, nullptr, 0);
        _wpn->energy_plane_defined = true;
    }
    else if ( !StriCmp(p1, "add_energy_cruiser") )
    {
        if ( !_wpn->energy_cruiser_defined )
            _wpn->energy_cruiser = _wpn->energy_flyer;
        _wpn->energy_cruiser += parser.stol(p2, nullptr, 0);
        _wpn->energy_cruiser_defined = true;
    }
    else if ( !StriCmp(p1, "add_energy_glider") )
    {
        if ( !_wpn->energy_glider_defined )
            _wpn->energy_glider = _wpn->energy_flyer;
        _wpn->energy_glider += parser.stol(p2, nullptr, 0);
        _wpn->energy_glider_defined = true;
    }
    else if ( !StriCmp(p1, "add_energy_zeppelin") )
    {
        if ( !_wpn->energy_zeppelin_defined )
            _wpn->energy_zeppelin = _wpn->energy_flyer;
        _wpn->energy_zeppelin += parser.stol(p2, nullptr, 0);
        _wpn->energy_zeppelin_defined = true;
    }
    else if ( !StriCmp(p1, "add_energy_ufo") )
    {
        if ( !_wpn->energy_ufo_defined )
            _wpn->energy_ufo = _wpn->energy_flyer;
        _wpn->energy_ufo += parser.stol(p2, nullptr, 0);
        _wpn->energy_ufo_defined = true;
    }
    else if ( !StriCmp(p1, "add_energy_car") )
    {
        if ( !_wpn->energy_car_defined )
            _wpn->energy_car = _wpn->energy_tank;
        _wpn->energy_car += parser.stol(p2, nullptr, 0);
        _wpn->energy_car_defined = true;
    }
    else if ( !StriCmp(p1, "add_energy_gun") )
    {
        if ( !_wpn->energy_gun_defined )
            _wpn->energy_gun = 1.0f;
        _wpn->energy_gun += parser.stol(p2, nullptr, 0);
        _wpn->energy_gun_defined = true;
    }
    else if ( !StriCmp(p1, "add_shot_time") )
    {
        _wpn->shot_time += parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "add_shot_time_user") )
    {
        _wpn->shot_time_user = std::max(0L, _wpn->ShotTime(true) + parser.stol(p2, nullptr, 0));
    }
    else if ( !StriCmp(p1, "vp_normal") )
    {
        _wpn->vp_normal = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "vp_fire") )
    {
        _wpn->vp_fire = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "vp_megadeth") )
    {
        _wpn->vp_megadeth = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "vp_wait") )
    {
        _wpn->vp_wait = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "vp_dead") )
    {
        _wpn->vp_dead = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "vp_genesis") )
    {
        _wpn->vp_genesis = parser.stol(p2, nullptr, 0);
    }
    else if ( ParseExternalVisualParam(p1, p2, "3ds", _wpn->visual_3ds) )
    {
    }
    else if ( ParseExternalVisualParam(p1, p2, "base", _wpn->visual_base) )
    {
    }
    else if ( ParseVPScaleParam(parser, "", p1, p2, _wpn->visual_scale) )
    {
    }
    else if ( ParseTintParam(parser, "tint", p1, p2, _wpn->visual_tint) )
    {
    }
    else if ( ParseVPRotationParam(parser, "", p1, p2, _wpn->visual_rotation) )
    {
    }
    else if ( ParseVPSpinParam(parser, "", p1, p2, _wpn->visual_spin) )
    {
    }
    else if ( !StriCmp(p1, "chaos_factor") )
    {
        _wpn->chaos_factor = (float)World::Spin::ClampStrength(parser.stof(p2, nullptr));
    }
    else if ( !StriCmp(p1, "chaos_radius") )
    {
        _wpn->chaos_radius = ClampProjectileVisualMotionRadius(parser.stof(p2, nullptr));
    }
    else if ( ParseVPScaleParam(parser, "vp_trail", p1, p2, _wpn->vp_trail_scale) )
    {
    }
    else if ( ParseVPSpinParam(parser, "vp_trail", p1, p2, _wpn->vp_trail_spin) )
    {
    }
    else if ( ParseTintParam(parser, "vp_trail_tint", p1, p2, _wpn->vp_trail_tint) )
    {
    }
    else if ( ParseTracerParam(parser, p1, p2, _wpn->tracer, "tracer_") )
    {
    }
    else if ( ParseParticleFXParam(parser, p1, p2, _wpn->particle_fx) )
    {
    }
    else if ( !StriCmp(p1, "type_icon") )
    {
        uint32_t glyph;
        if (GlyphKey::ParseTypeIcon(p2, glyph))
            _wpn->type_icon = glyph;
        else
            ypa_log_out("WARNING: invalid type_icon; previous icon retained.\n");
    }
    else if ( !StriCmp(p1, "wireframe") )
    {
        if ( _wpn->wireframe )
            _wpn->wireframe->Delete();

        _wpn->wireframe = Nucleus::CInit<NC_STACK_sklt>( {{NC_STACK_rsrc::RSRC_ATT_NAME, std::string(p2)}} );
    }
    else if ( !StriCmp(p1, "dest_fx") )
    {
        // Vanilla key: "_" stays valid, "|" is the OpenNeoUA separator.
        Stok stok(p2, " _|");
        std::string fx_type, pp1, pp2, pp3, pp4;

        if ( stok.GetNext(&fx_type) && stok.GetNext(&pp1) && stok.GetNext(&pp2) && stok.GetNext(&pp3) && stok.GetNext(&pp4) )
        {
            _wpn->dfx.emplace_back();
            DestFX &dfx = _wpn->dfx.back();
            dfx.Type = DestFX::ParseTypeName(fx_type);

            if (dfx.Type == DestFX::FX_NONE)
                return ScriptParser::RESULT_BAD_DATA;

            dfx.ModelID = parser.stol(pp1, nullptr, 0);
            dfx.Pos.x = parser.stof(pp2, nullptr);
            dfx.Pos.y = parser.stof(pp3, nullptr);
            dfx.Pos.z = parser.stof(pp4, nullptr);

            std::string pp5;
            if ( stok.GetNext(&pp5) )
            {
                if (parser.stol(pp5, nullptr, 0) != 0 )
                    dfx.Accel = true;
                else
                    dfx.Accel = false;
            }
        }
        else
            return ScriptParser::RESULT_BAD_DATA;
    }
    else if ( !StriCmp(p1, "ext_dest_fx") || !StriCmp(p1, "extended_dest_fx") )
    {
        // Vanilla key: "_" stays valid, "|" is the OpenNeoUA separator.
        Stok stok(p2, " _|");
        std::string fx_type, pp1, pp2, pp3, pp4;

        if ( stok.GetNext(&fx_type) && stok.GetNext(&pp1) && stok.GetNext(&pp2) && stok.GetNext(&pp3) && stok.GetNext(&pp4) )
        {
            _wpn->ExtDestroyFX.emplace_back();

            DestFX &dfx = _wpn->ExtDestroyFX.back();

            dfx.Type = DestFX::ParseTypeName(fx_type);

            if (dfx.Type == DestFX::FX_NONE)
                return ScriptParser::RESULT_BAD_DATA;

            dfx.ModelID = parser.stol(pp1, nullptr, 0);
            dfx.Pos.x = parser.stof(pp2, nullptr);
            dfx.Pos.y = parser.stof(pp3, nullptr);
            dfx.Pos.z = parser.stof(pp4, nullptr);

            std::string pp5;
            if ( stok.GetNext(&pp5) )
            {
                if (parser.stol(pp5, nullptr, 0) != 0 )
                    dfx.Accel = true;
                else
                    dfx.Accel = false;
            }
        }
        else
            return ScriptParser::RESULT_BAD_DATA;
    }
    else if ( !StriCmp(p1, "artillery_shell_mode") )
    {
        if ( !StriCmp(p2, "ballistic") )
            _wpn->artillery_shell_mode = TWeapProto::ARTILLERY_SHELL_MODE_BALLISTIC;
        else if ( !StriCmp(p2, "vertical_barrage") )
            _wpn->artillery_shell_mode = TWeapProto::ARTILLERY_SHELL_MODE_VERTICAL_BARRAGE;
        else
            return ScriptParser::RESULT_BAD_DATA;
    }
    else if ( !StriCmp(p1, "artillery_shell_fall_delay") )
    {
        int v = parser.stol(p2, nullptr, 0);
        _wpn->artillery_shell_fall_delay = v > 0 ? v : 0;
    }
    else if ( !StriCmp(p1, "artillery_shell_transfer_fade_inout") )
    {
        std::vector<int16_t> fade;
        _wpn->artillery_shell_transfer_fade_inout = {};
        if ( ParseNonNegativeInt16ListValue(p2, fade, 2) && fade.size() == 2 )
            _wpn->artillery_shell_transfer_fade_inout = {{fade[0], fade[1]}};
    }
    else if ( !StriCmp(p1, "artillery_shell_range_minmax") )
    {
        std::string range[2];
        if ( ReadTuple(p1, p2, 2, range) )
        {
            float minRange = parser.stof(range[0], nullptr);
            float maxRange = parser.stof(range[1], nullptr);
            _wpn->artillery_shell_min_range = minRange > 0.0 ? minRange : 0.0;
            _wpn->artillery_shell_max_range = maxRange > 0.0 ? maxRange : 0.0;
        }
    }
    else if ( !StriCmp(p1, "artillery_shell_requires_radar") )
    {
        _wpn->artillery_shell_requires_radar = StrGetBool(p2) ? 1 : 0;
    }
    else if ( !StriCmp(p1, "artillery_shell_manual_mode_only") )
    {
        _wpn->artillery_shell_manual_mode_only = StrGetBool(p2) ? 1 : 0;
    }
    else if ( !StriCmp(p1, "artillery_shell_barrage_radius") )
    {
        float v = parser.stof(p2, nullptr);
        _wpn->artillery_shell_barrage_radius = v > 0.0 ? v : 0.0;
    }
    else if ( !StriCmp(p1, "artillery_shell_barrage_shots") )
    {
        int v = parser.stol(p2, nullptr, 0);
        _wpn->artillery_shell_barrage_shots = v > 0 ? v : 0;
    }
    else if ( !StriCmp(p1, "artillery_shell_barrage_shot_time") )
    {
        _wpn->artillery_shell_barrage_shot_time = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "artillery_shell_barrage_cooldown") )
    {
        _wpn->artillery_shell_barrage_cooldown = parser.stol(p2, nullptr, 0);
    }
    else if ( !StriCmp(p1, "artillery_shell_arc_height") || !StriCmp(p1, "artillery_shell_vertical_height") )
    {
        const float v = parser.stof(p2, nullptr);
        float &height = !StriCmp(p1, "artillery_shell_arc_height")
            ? _pendingArtilleryArcHeight : _pendingArtilleryVerticalHeight;
        height = std::isfinite(v) && v > 0.0f ? v : 0.0f;
    }
    else if ( !StriCmp(p1, "artillery_shell_speed") )
    {
        float v = parser.stof(p2, nullptr);
        _wpn->artillery_shell_speed = v > 0.0 ? v : 0.0;
    }
    else if ( !StriCmp(p1, "artillery_shell_vertical_spread_xz") )
    {
        std::string axis[2];
        if ( ReadTuple(p1, p2, 2, axis) )
        {
            float x = parser.stof(axis[0], nullptr);
            float z = parser.stof(axis[1], nullptr);
            _wpn->artillery_shell_vertical_spread_x = (std::isfinite(x) && x > 0.0f) ? std::min(x, 45.0f) : 0.0f;
            _wpn->artillery_shell_vertical_spread_z = (std::isfinite(z) && z > 0.0f) ? std::min(z, 45.0f) : 0.0f;
        }
    }
    else if ( !StriCmp(p1, "artillery_shell_airburst") )
    {
        _wpn->artillery_shell_airburst = StrGetBool(p2) ? 1 : 0;
    }
    else if ( !StriCmp(p1, "artillery_shell_marker_path") )
    {
        // Author relative to Data/Graphics/Map/Markers. The UI loader draws
        // nothing for an empty, invalid or missing asset.
        _wpn->artillery_shell_marker_path = p2;
    }
    else if ( !StriCmp(p1, "begin_fx") )
    {
        return ParseWeaponChainFXBlock(parser, _wpn);
    }
    else
        return ParseSndFX(parser, p1, p2);

    return ScriptParser::RESULT_OK;
}

}
}
