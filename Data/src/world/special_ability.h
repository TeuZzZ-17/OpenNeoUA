// Special Abilities: Host Station powers defined in Scripts/SpecialAbilities.cfg.
// Data only. The runtime lives in game/yw_special_ability.cpp and the HUD in
// game/yw_ui_special_ability.cpp; with game.special_abilities = no none of it runs.
#ifndef WORLD_SPECIAL_ABILITY_H_INCLUDED
#define WORLD_SPECIAL_ABILITY_H_INCLUDED

#include "protos.h"

#include <cstdint>
#include <string>
#include <vector>

namespace World
{

constexpr int SANCTA_CRUX_DEFAULT_IMPACTS = 2;

struct TSpecialAbilityProfile
{
    int32_t id = -1;            // new_ability <id>, 1..255
    std::string name;           // display name; underscores are shown as spaces
    std::string icon;           // SVG/PNG under Graphics/Abilities, tinted with the owner colour
    std::string marker_path;    // SVG/PNG area marker (map and 3D), like artillery_shell_marker_path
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
    bool spore_vortex = false;  // native animated aperture at the spawn offset
    bool laser_storm = false;   // orbital ionization lattice + rapid sky laser strikes
    bool sancta_crux = false;   // gothic sky emblem + continuous area light

    // Sancta Crux parameters (active when sancta_crux = 1)
    int light_energy = 0;          // raw damage per pulse to each enemy unit and building in the area
    float light_blast_radius = 0.0f; // light damage/impact radius (0 = use radius)
    int light_impacts = SANCTA_CRUX_DEFAULT_IMPACTS; // visual impact bursts per pulse (0..8)
    int light_interval = 0;        // ms between pulses (min 100 ms)
    float light_height = 0.0f;     // emblem height above target ground (0 = default)
    float light_robo_mult = 0.25f; // damage multiplier vs Host Stations

    // Laser Storm parameters (active when laser_storm = 1)
    int laser_energy = 0;         // raw energy damage per strike
    float laser_blast_radius = 0.0f; // impact blast radius in world units
    int laser_wave_min = 0;       // strikes per volley (min..max)
    int laser_wave_max = 0;
    int laser_interval = 0;       // ms between volleys (min 50 ms)
    float laser_height = 0.0f;    // sky emitter height above target ground (0 = default)
    float laser_robo_mult = 0.25f; // damage multiplier vs Host Stations
    int32_t ground_decal_id = -1;
    TDecalSizeOverride ground_decal_size;
    bool ground_decal_enable = false;
    TChainFXConfig ground_decal;
    TCraterConfig crater;

    // Units released while open, same keys as a spawner vehicle. Every wave
    // (spawn_interval) releases spawn_count units picked at random from
    // spawn_vehicle; spawn_total caps the whole effect.
    std::vector<int16_t> spawn_vehicles;
    int spawn_wave_min = 0;
    int spawn_wave_max = 0;
    int spawn_total = 0;
    int spawn_interval = 0;     // ms between waves, also the pulse trigger rate
    int spawn_max_active = 0;   // live units of this effect at once, 0 = no cap
    float spawn_random_pos = 0.0f;
    vec3d spawn_offset = vec3d(0.0, 0.0, 0.0); // from the ground point of the target
    bool spawn_instant = false;

    // Sound, palette and shake per phase: snd/pal/shk_<cast|open|loop|close|hit|strike>_*.
    TVhclSound cast_snd;
    TVhclSound open_snd;
    TVhclSound loop_snd;
    TVhclSound close_snd;
    TVhclSound hit_snd;    // area pulse/impact; falls back to strike_snd when no sample is set
    TVhclSound strike_snd;

    // Host Station voice: original speech clips by name (played from the
    // installed speech folder of the current language) or data paths, in order.
    std::vector<std::string> voice_cast;
    std::vector<std::string> voice_open;
    std::vector<std::string> voice_close;

    std::vector<TChainFXConfig> chain_fx; // begin_fx, triggers cast|open|pulse|close

    TSpecialAbilityProfile()
    {
        for (TVhclSound *snd : {&cast_snd, &open_snd, &loop_snd, &close_snd, &hit_snd, &strike_snd})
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
        return owner > 0 && owner < 8 && (enable_mask & (1u << owner));
    }
};

constexpr int SPECIAL_ABILITY_ID_MAX = 255;
constexpr int SPORE_VORTEX_OPENING = 1250; // gameplay ticks before the first wave
constexpr int SANCTA_CRUX_OPENING = 450;   // ticks before the light starts striking
constexpr int SANCTA_CRUX_IMPACT_LIFE = 750; // ticks of each impact flash
constexpr int SANCTA_CRUX_DEFAULT_INTERVAL = 500;
constexpr float SANCTA_CRUX_DEFAULT_HEIGHT = 1250.0f;
constexpr float LASER_STORM_DEFAULT_HEIGHT = 1350.0f;

}

#endif // WORLD_SPECIAL_ABILITY_H_INCLUDED
