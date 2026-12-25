// Parser checks for the Taerkasten Sancta Crux special ability profile.
#include "game/yw.h"
#include "common/env.h"
#include "../parsers.h"
#include <cmath>
#include <cstdio>
#include <map>
#undef main

namespace
{
int checks = 0, failures = 0;
void Check(bool value, const char *label)
{
    ++checks;
    if (!value) { ++failures; std::printf("FAIL %s\n", label); }
}

bool Parse(std::map<int32_t, World::TSpecialAbilityProfile> &profiles,
           const Engine::StringList &lines)
{
    ScriptParser::HandlersList handlers{
        new World::Parsers::SpecialAbilityProfileParser(&profiles)};
    return ScriptParser::ParseStringList(
        const_cast<Engine::StringList &>(lines), handlers, ScriptParser::FLAG_NO_SCOPE_SKIP);
}

bool ParseDebuffs(std::map<int32_t, World::TWeaponDebuffConfig> &profiles,
                  const Engine::StringList &lines)
{
    ScriptParser::HandlersList handlers{
        new World::Parsers::DebuffProfileParser(&profiles)};
    Engine::StringList mutableLines = lines;
    return ScriptParser::ParseStringList(
        mutableLines, handlers, ScriptParser::FLAG_NO_SCOPE_SKIP);
}

bool Near(float a, float b)
{
    return std::fabs(a - b) < 0.0001f;
}
}

int main()
{
    // Full Sancta Crux block.
    {
        std::map<int32_t, World::TSpecialAbilityProfile> profiles;
        Check(Parse(profiles, {
            "new_ability 3",
            "name = Sancta_Crux",
            "mode = sancta_crux",
            "energy = 2000",
            "radius = 650",
            "count = 3",
            "interval = 1250",
            "height = 1250",
            "host_damage_mult = 0.25",
            "end"}), "full Sancta Crux block parses");
        auto it = profiles.find(3);
        Check(it != profiles.end(), "ability 3 exists");
        if (it != profiles.end())
        {
            const auto &a = it->second;
            Check(a.mode == World::SpecialAbilityMode::SanctaCrux, "sancta_crux enabled");
            Check(a.energy == 2000, "energy parsed");
            Check(Near(a.radius, 650.0f), "radius parsed");
            Check(a.count_max == 3, "count_max parsed");
            Check(a.interval == 1250, "interval parsed");
            Check(Near(a.height, 1250.0f), "height parsed");
            Check(Near(a.host_damage_mult, 0.25f), "host_damage_mult parsed");
        }
    }

    // Shipped configuration keys for ability 3 (sounds, palette, shake, craters, voices).
    {
        std::map<int32_t, World::TSpecialAbilityProfile> profiles;
        Check(Parse(profiles, {
            "new_ability 3",
            "name = Sancta_Crux",
            "icon = Graphics/Abilities/sancta_crux.svg",
            "marker_path = Data/Graphics/Map/Markers/ability_sancta_crux.svg",
            "energy_cost = 1400",
            "cooldown = 240000",
            "countdown = 7000",
            "duration = 14000",
            "radius = 700",
            "ai_cast = 1",
            "mode = sancta_crux",
            "energy = 2000",
            "count = 2",
            "interval = 500",
            "height = 1250",
            "host_damage_mult = 0.25",
            "ground_decal_id = 3",
            "ground_decal_size = 38~72",
            "crater_radius = 22~34",
            "crater_depth = 18~28",
            "crater_rim = 10~16",
            "voice_open = 21111",
            "voice_close = 21121",
            "snd_cast_sample = sounds/Stahlbr.WAV",
            "snd_cast_volume = 110",
            "snd_cast_pitch = -3500",
            "snd_open_sample = sounds/OpenNeoUA/Stoudson_2.wav",
            "snd_open_volume = 127",
            "snd_open_pitch = -1000",
            "snd_open_fade_inout = 0|600",
            "snd_loop_sample = sounds/rumpel1.WAV",
            "snd_loop_volume = 70",
            "snd_loop_pitch = -4500",
            "snd_loop_fade_inout = 2500|0",
            "snd_pulse_sample = sounds/BRONBUMM.WAV",
            "snd_pulse_volume = 118",
            "snd_pulse_pitch = -1200~300",
            "snd_close_sample = sounds/OpenNeoUA/Stoudson_1.wav",
            "snd_close_volume = 115",
            "snd_close_pitch = -2000",
            "end"}), "shipped-style Sancta Crux block parses");
        const auto &a = profiles[3];
        Check(a.mode == World::SpecialAbilityMode::SanctaCrux && a.ai_cast, "shipped flags parsed");
        Check(a.energy_cost == 1400 && a.cooldown == 240000 && a.countdown == 7000 &&
              a.duration == 14000 && Near(a.radius, 700.0f), "shipped base timings parsed");
        Check(a.energy == 2000 && Near(a.radius, 700.0f) &&
              a.count_max == 2 && a.interval == 500 &&
              Near(a.height, 1250.0f) && Near(a.host_damage_mult, 0.25f),
              "shipped light values parsed");
        Check(a.ground_decal_id == 3, "ground decal id parsed");
        Check(a.ground_decal_size.defined && Near(a.ground_decal_size.size_min, 38.0f) &&
              Near(a.ground_decal_size.size_max, 72.0f), "ground decal size parsed");
        Check(a.crater.defined && !a.crater.invalid &&
              Near(a.crater.radius_min, 22.0f) && Near(a.crater.radius_max, 34.0f) &&
              Near(a.crater.depth_min, 18.0f) && Near(a.crater.depth_max, 28.0f) &&
              Near(a.crater.rim_min, 10.0f) && Near(a.crater.rim_max, 16.0f), "crater keys parsed");
        Check(a.pulse_snd.MainSample.Name == "sounds/BRONBUMM.WAV", "hit sample parsed");
        Check(a.pulse_snd.volume == 118, "hit volume parsed");
        Check(a.voice_open.size() == 1 && a.voice_open[0] == "21111" &&
              a.voice_close.size() == 1 && a.voice_close[0] == "21121", "voices parsed");
        Check(a.icon == "Graphics/Abilities/sancta_crux.svg" &&
              a.marker_path == "Data/Graphics/Map/Markers/ability_sancta_crux.svg", "icon and marker parsed");
    }

    // Absent keys: feature off by default, light defaults safe.
    {
        std::map<int32_t, World::TSpecialAbilityProfile> profiles;
        Check(Parse(profiles, {
            "new_ability 3",
            "mode = sancta_crux",
            "end"}), "minimal Sancta Crux block parses");
        auto it = profiles.find(3);
        Check(it != profiles.end(), "minimal ability 3 exists");
        if (it != profiles.end())
        {
            const auto &a = it->second;
            Check(a.mode == World::SpecialAbilityMode::SanctaCrux, "minimal flag on");
            Check(a.energy == 0, "energy defaults to 0");
            Check(Near(a.radius, 0.0f), "radius defaults to 0 (uses radius)");
            Check(a.count_max == -1, "absent count uses mode default");
            Check(a.interval == 0, "interval defaults to 0 (engine default 500)");
            Check(Near(a.height, 0.0f), "height defaults to 0");
            Check(Near(a.host_damage_mult, 0.25f), "host_damage_mult default 0.25");
            Check(a.pulse_snd.MainSample.Name.empty(), "pulse sample defaults empty");
        }
        std::map<int32_t, World::TSpecialAbilityProfile> off;
        Check(Parse(off, {
            "new_ability 4",
            "mode = laser_storm",
            "energy = 7500",
            "count = 2~4",
            "end"}), "Laser Storm block parses shared values");
        auto offIt = off.find(4);
        Check(offIt != off.end() && offIt->second.mode == World::SpecialAbilityMode::LaserStorm &&
              offIt->second.count_min == 2 && offIt->second.count_max == 4, "Laser Storm uses shared count range");
    }

    // Invalid and out-of-range values clamp / disable safely.
    {
        std::map<int32_t, World::TSpecialAbilityProfile> profiles;
        Check(Parse(profiles, {
            "new_ability 5",
            "mode = sancta_crux",
            "energy = -50",
            "radius = -10",
            "count = 99",
            "interval = 5",
            "height = -999",
            "host_damage_mult = -1",
            "end"}), "clamping block parses");
        const auto &a = profiles[5];
        Check(a.energy == 0, "negative energy -> 0");
        Check(Near(a.radius, 0.0f), "negative radius -> 0 (uses radius)");
        Check(a.count_min == 64 && a.count_max == 64, "count range capped at parser limit");
        Check(a.PulseInterval() == 100, "interval clamps to 100 ms");
        Check(Near(a.height, 0.0f), "negative height -> 0 default");
        Check(Near(a.host_damage_mult, 0.0f), "negative host_damage_mult -> 0");
    }

    // Ability Debuff link: numeric ID including 0, or a name resolved later.
    {
        std::map<int32_t, World::TSpecialAbilityProfile> profiles;
        Check(Parse(profiles, {
            "new_ability 11", "mode = sancta_crux", "debuff_id = 0", "buff_id = 0", "end",
            "new_ability 12", "mode = sancta_crux", "debuff_id = Burning", "end",
            "new_ability 13", "mode = sancta_crux", "buff_id = 5", "buff_id = -1", "end",
            "new_ability 14", "buff_id = 5abc", "end",
            "new_ability 15", "buff_id = 2147483648", "end"
        }), "ability debuff link blocks parse");
        Check(profiles[11].debuff_id == 0 && profiles[11].debuff_name.empty(),
              "numeric debuff_id 0 is valid and disables no profile");
        Check(profiles[12].debuff_id == -1 && profiles[12].debuff_name == "Burning",
              "named debuff_id stored as name");
        Check(profiles[13].debuff_id == -1 && profiles[13].debuff_name.empty(),
              "absent debuff_id disables the link");
        Check(profiles[11].buff_id == 0 && profiles[12].buff_id == -1 &&
              profiles[13].buff_id == -1 && profiles[14].buff_id == -1 &&
              profiles[15].buff_id == -1, "buff link accepts 0 and rejects invalid IDs");
    }

    // Debuff base visual key is stored and optional.
    {
        std::map<int32_t, World::TWeaponDebuffConfig> debuffs;
        Check(ParseDebuffs(debuffs, {
            "new_debuff 9",
            "name = Burning",
            "base = Data/Models/Base/Experimental/Effects/Burning_Aura/Burning_Aura_Normal.BASE",
            "end",
            "new_debuff 10",
            "name = NoBase",
            "end"
        }), "debuff base blocks parse");
        Check(debuffs[9].valid && debuffs[9].name == "Burning" &&
              debuffs[9].meshBase == "Data/Models/Base/Experimental/Effects/Burning_Aura/Burning_Aura_Normal.BASE",
              "debuff base path parsed");
        Check(debuffs[10].meshBase.empty(), "debuff base defaults empty");
    }

    // Continuous energy drain rates on abilities and Debuffs.
    {
        std::map<int32_t, World::TSpecialAbilityProfile> profiles;
        Check(Parse(profiles, {
            "new_ability 30", "mode = laser_storm", "energy = 1000", "energy_per_second = 5000", "end",
            "new_ability 31", "mode = laser_storm", "energy_per_second = -2", "end",
            "new_ability 32", "mode = laser_storm", "end"
        }), "ability energy_per_second blocks parse");
        Check(Near(profiles[30].energy_per_second, 5000.0f),
              "ability energy_per_second parsed");
        Check(profiles[31].energy_per_second == 0.0f && profiles[32].energy_per_second == 0.0f,
              "invalid or missing ability energy_per_second disables continuous drain");
    }
    {
        std::map<int32_t, World::TWeaponDebuffConfig> debuffs;
        Check(ParseDebuffs(debuffs, {
            "new_debuff 30", "energy = 2500", "energy_per_second = 5000", "end",
            "new_debuff 31", "energy = 1%", "energy_per_second = 2%", "end",
            "new_debuff 32", "end"
        }), "debuff energy_per_second blocks parse");
        Check(debuffs[30].energy_per_second.defined && !debuffs[30].energy_per_second.percent &&
              Near(debuffs[30].energy_per_second.value, 5000.0f),
              "debuff fixed energy_per_second parsed");
        Check(debuffs[31].energy_per_second.defined && debuffs[31].energy_per_second.percent &&
              Near(debuffs[31].energy_per_second.value, 2.0f),
              "debuff percentage energy_per_second parsed");
        Check(!debuffs[32].energy_per_second.defined,
              "missing debuff energy_per_second stays disabled");
    }

    // Shipped scripts load together and link Burning to both ray abilities.
    {
        FSMgr::iDir::setBaseDir(".");
        Common::Env.SetPrefix("data", "Data");
        Common::Env.SetPrefix("rsrc", "data:");
        Common::Env.SetPrefix("scripts", "data:scripts");
        std::map<int32_t, World::TWeaponDebuffConfig> debuffs;
        ScriptParser::HandlersList debuffHandlers{
            new World::Parsers::DebuffProfileParser(&debuffs)};
        Check(ScriptParser::ParseFile("data:scripts/Debuffs.cfg", debuffHandlers,
                                      ScriptParser::FLAG_NO_SCOPE_SKIP),
              "shipped Debuffs.cfg parses");
        const auto burn = debuffs.find(9);
        Check(burn != debuffs.end() && burn->second.valid &&
              burn->second.name == "Burning" &&
              burn->second.icon == "Graphics/StatusIcons/OpenNeoUA/burning.svg" &&
              burn->second.meshBase == "Data/Models/Base/Experimental/Effects/Burning_Aura/Burning_Aura_Normal.BASE" &&
              burn->second.tick_snd.MainSample.Name == "sounds/OpenNeoUA/burning.wav",
              "shipped Burning profile parsed");

        std::map<int32_t, World::TSpecialAbilityProfile> abilities;
        ScriptParser::HandlersList abilityHandlers{
            new World::Parsers::SpecialAbilityProfileParser(&abilities)};
        Check(ScriptParser::ParseFile("data:scripts/SpecialAbilities.cfg", abilityHandlers,
                                      ScriptParser::FLAG_NO_SCOPE_SKIP),
              "shipped SpecialAbilities.cfg parses");
        Check(abilities[2].debuff_name == "Burning" && abilities[3].debuff_name == "Burning",
              "shipped Laser Storm and Sancta Crux link Burning");
        // Balance numbers belong to the script: check that they load, not their value.
        Check(abilities[1].mode == World::SpecialAbilityMode::SporeVortex &&
              abilities[1].count_min > 0 && abilities[1].count_max >= abilities[1].count_min &&
              abilities[1].spawn_max_active > 0 && abilities[1].spawn_total >= abilities[1].spawn_max_active,
              "shipped Spore Portal limits parsed");
        Check(abilities[2].mode == World::SpecialAbilityMode::LaserStorm &&
              abilities[2].count_min > 0 && abilities[2].count_max >= abilities[2].count_min &&
              abilities[2].ground_decal_id == 3 && abilities[2].energy_building > 0,
              "shipped Laser Storm count, decal and building damage parsed");
        Check(abilities[3].mode == World::SpecialAbilityMode::SanctaCrux &&
              abilities[3].interval > 0 && abilities[3].energy > 0 &&
              abilities[3].ground_decal_id == 8 && abilities[3].energy_building > 0,
              "shipped Sancta Crux burn rate, decal and damage parsed");
        Check(Near(abilities[1].EmitterHeight(), 320.0f) &&
              Near(abilities[1].EmitterPosition(vec3d(20, 50, 30)).y, -270.0f),
              "shipped portal uses shared height above the selected point");
        Check(abilities[4].mode == World::SpecialAbilityMode::ElectricStorm &&
              abilities[4].energy_building > 0 && abilities[4].BlastRadius() > 0.0f &&
              abilities[4].debuff_id == 4 && abilities[4].ground_decal_id == 2 &&
              abilities[4].buff_id == 5,
              "shipped Electric Storm shares strike parameters");
        Check(abilities[5].mode == World::SpecialAbilityMode::SignalHijack &&
              abilities[5].ai_cast && abilities[5].debuff_name == "Signal_Hijack",
              "shipped Signal Hijack links the conversion profile and enables AI");
        Check(abilities[6].mode == World::SpecialAbilityMode::AirRaid && abilities[6].ai_cast &&
              abilities[6].spawn_vehicles == std::vector<int16_t>{4} && abilities[6].spawn_total > 0 &&
              abilities[6].count_min > 0 && abilities[6].energy > 0 && abilities[6].energy_building > 0,
              "shipped Falcon Strike craft, volley and damage parsed");
        Check(abilities[7].mode == World::SpecialAbilityMode::ScrapRain && abilities[7].ai_cast &&
              abilities[7].spawn_vehicles.empty() && abilities[7].count_min > 0 && abilities[7].energy > 0 &&
              abilities[7].energy_building > 0,
              "shipped Scrap Rain draws from every vehicle and deals damage");
    }
    {
        std::map<int32_t, World::TSpecialAbilityProfile> profiles;
        Check(Parse(profiles, {
            "new_ability 6",
            "mode = sancta_crux",
            "count = 0",
            "interval = 999999",
            "end"}), "large/zero block parses");
        const auto &a = profiles[6];
        Check(a.count_max == 0, "zero count_max accepted");
        Check(a.interval == 999999, "large interval accepted");
    }
    // Effect modes are exclusive: the last mode value wins, so runtime and
    // renderer always agree on which effect drives the cast.
    {
        std::map<int32_t, World::TSpecialAbilityProfile> profiles;
        Check(Parse(profiles, {
            "new_ability 8", "mode = spore_vortex", "mode = sancta_crux", "end",
            "new_ability 9", "mode = sancta_crux", "mode = laser_storm", "end",
            "new_ability 10", "mode = laser_storm", "mode = sancta_crux", "mode = spore_vortex", "end"
        }), "conflicting mode blocks parse");
        const auto &p8 = profiles[8];
        Check(p8.mode == World::SpecialAbilityMode::SanctaCrux, "later sancta_crux wins");
        const auto &p9 = profiles[9];
        Check(p9.mode == World::SpecialAbilityMode::LaserStorm, "later laser_storm wins");
        const auto &p10 = profiles[10];
        Check(p10.mode == World::SpecialAbilityMode::SporeVortex, "later spore_vortex wins");
    }

    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
