// Special Abilities: Host Station powers defined in Scripts/SpecialAbilities.cfg.
// Data only. The runtime lives in game/yw_special_ability.cpp and the HUD in
// game/yw_ui_special_ability.cpp; with game.special_abilities = no none of it runs.
#ifndef WORLD_SPECIAL_ABILITY_H_INCLUDED
#define WORLD_SPECIAL_ABILITY_H_INCLUDED

#include "protos.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace World
{

enum class SpecialAbilityMode
{
    Spawn,
    SporeVortex,
    LaserStorm,
    SanctaCrux,
    ElectricStorm,
    SignalHijack,
    AirRaid,
    ScrapRain
};

struct TSpecialAbilityProfile
{
    int32_t id = -1;            // new_ability <id>, 1..255
    std::string name;           // display name; underscores are shown as spaces
    std::string description;    // shown beside the ability list
    std::string icon;           // SVG/PNG under Graphics/Abilities, tinted with the owner colour
    std::string marker_path;    // SVG/PNG area marker (map and 3D), like artillery_shell_marker_path
    int faction = 0;           // native faction access, independent of level grants
    uint32_t enable_mask = 0;   // owners enabled by the level (begin_enable <owner> / ability = <id>)

    int energy_cost = 0;        // Host Station energy, in the units shown by the Genesis list
    int cooldown = 0;           // ms before the same Host Station can cast it again
    int countdown = 0;          // ms between cast and effect (announced to every side)
    int duration = 0;           // ms the effect stays open
    float radius = 0.0f;        // area of influence, world units

    bool ai_cast = false;       // AI Host Stations may cast it
    int32_t debuff_id = -1;     // optional new_debuff profile ID linked to this ability
    std::string debuff_name;    // optional new_debuff name when debuff_id is not numeric
    TWeaponDebuffConfig debuff; // resolved Debuff applied to enemies hit by the active rays
    int buff_id = -1;           // optional new_buff profile ID
    TVehicleBuffConfig buff;    // resolved Buff applied to allied units hit by an ability
    SpecialAbilityMode mode = SpecialAbilityMode::Spawn;
    int count_min = -1;        // -1 = mode default, 0 = no units, strikes or bursts
    int count_max = -1;
    int interval = 0;          // ms between waves, volleys or pulses
    int energy = 0;            // raw unit damage per strike or pulse
    // OpenNeoUA custom: continuous enemy unit energy drained per second while open
    // (same scale as energy; 0 = disabled).
    float energy_per_second = 0.0f;
    int energy_building = 0;    // raw structure damage per strike
    float blast_radius = 0.0f; // spherical splash around a strike
    float height = 0.0f;       // sky effect height above the impact area
    float host_damage_mult = 0.25f;

    // Name as shown in game: '_' stands for a space.
    std::string DisplayName() const
    {
        std::string text = name.empty() ? "#" + std::to_string(id) : name;
        std::replace(text.begin(), text.end(), '_', ' ');
        return text;
    }

    float AreaRadius() const { return radius > 0.0f ? radius : 700.0f; }
    float BlastRadius() const { return blast_radius > 0.0f ? blast_radius : 135.0f; }
    float EmitterHeight() const
    {
        if (height > 0.0f)
            return height;
        switch (mode)
        {
        case SpecialAbilityMode::LaserStorm: return 1350.0f;
        case SpecialAbilityMode::SanctaCrux:
        case SpecialAbilityMode::SignalHijack:
        case SpecialAbilityMode::AirRaid:
        case SpecialAbilityMode::ScrapRain:
        case SpecialAbilityMode::ElectricStorm: return 1250.0f;
        default: return 0.0f;
        }
    }

    vec3d EmitterPosition(const vec3d &target) const { return target - vec3d::OY(EmitterHeight()); }

    int PulseInterval() const
    {
        if (mode == SpecialAbilityMode::LaserStorm)
            return interval > 0 ? std::max(50, interval) : 120;
        if (mode == SpecialAbilityMode::SanctaCrux || mode == SpecialAbilityMode::ElectricStorm)
            return interval > 0 ? std::max(100, interval) : 500;
        if (mode == SpecialAbilityMode::AirRaid || mode == SpecialAbilityMode::ScrapRain)
            return interval > 0 ? std::max(100, interval) : 300;
        return interval > 0 ? std::max(100, interval) : 0;
    }

    int32_t ground_decal_id = -1;
    TDecalSizeOverride ground_decal_size;
    bool ground_decal_enable = false;
    TChainFXConfig ground_decal;
    TCraterConfig crater;

    // Units released by the spawn modes. Each wave picks from spawn_vehicles.
    std::vector<int16_t> spawn_vehicles;
    bool spawn_all_vehicles = false;
    int spawn_total = 0;
    int spawn_max_active = 0;   // live units of this effect at once, 0 = no cap
    float spawn_random_pos = 0.0f;
    bool spawn_instant = false;

    // Sound per phase: snd_<cast|open|loop|close|pulse>_*.
    TVhclSound cast_snd;
    TVhclSound open_snd;
    TVhclSound loop_snd;
    TVhclSound close_snd;
    TVhclSound pulse_snd;

    // Host Station voice: original speech clips by name (played from the
    // installed speech folder of the current language) or data paths, in order.
    std::vector<std::string> voice_cast;
    std::vector<std::string> voice_open;
    std::vector<std::string> voice_close;

    std::vector<TChainFXConfig> chain_fx; // begin_fx, triggers cast|open|pulse|close

    TSpecialAbilityProfile()
    {
        for (TVhclSound *snd : {&cast_snd, &open_snd, &loop_snd, &close_snd, &pulse_snd})
        {
            snd->volume = 120;
            snd->sndPrm.mag0 = 1.0;
            snd->sndPrm.time = 1000;
            // Shake stays off until the script gives a non-zero shk_<event>_mag0/mag1.
            snd->sndPrm_shk.time = 1000;
            snd->sndPrm_shk.mute = 0.02;
            snd->sndPrm_shk.pos.z = 1.0;
        }
    }

    bool EnabledFor(int owner) const
    {
        return owner > 0 && owner < 8 && (owner == faction || (enable_mask & (1u << owner)));
    }
};

constexpr int SPECIAL_ABILITY_ID_MAX = 255;
constexpr int SPORE_VORTEX_OPENING = 1250; // gameplay ticks before the first wave
constexpr int SANCTA_CRUX_OPENING = 450;   // ticks before the beam starts burning
constexpr int SIGNAL_HIJACK_SWEEP = 650;
constexpr int AIR_RAID_FLIGHT = 2400;      // ticks one craft needs between portal and patrol height
constexpr int AIR_RAID_STAGGER = 180;      // ticks between two craft through the portal
constexpr int AIR_RAID_CRAFT_MAX = 16;     // the last one is home before the closing tail ends
constexpr int CAPTURE_FLASH_LIFE = 750;    // ticks of the flash on each captured unit

}

#endif // WORLD_SPECIAL_ABILITY_H_INCLUDED
