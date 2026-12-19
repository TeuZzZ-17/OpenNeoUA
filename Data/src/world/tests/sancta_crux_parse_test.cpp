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
            "sancta_crux = 1",
            "light_energy = 2000",
            "light_blast_radius = 650",
            "light_impacts = 3",
            "light_interval = 1250",
            "light_height = 1250",
            "light_robo_mult = 0.25",
            "end"}), "full Sancta Crux block parses");
        auto it = profiles.find(3);
        Check(it != profiles.end(), "ability 3 exists");
        if (it != profiles.end())
        {
            const auto &a = it->second;
            Check(a.sancta_crux, "sancta_crux enabled");
            Check(!a.spore_vortex && !a.laser_storm, "other ability modes stay off");
            Check(a.light_energy == 2000, "light_energy parsed");
            Check(Near(a.light_blast_radius, 650.0f), "light_blast_radius parsed");
            Check(a.light_impacts == 3, "light_impacts parsed");
            Check(a.light_interval == 1250, "light_interval parsed");
            Check(Near(a.light_height, 1250.0f), "light_height parsed");
            Check(Near(a.light_robo_mult, 0.25f), "light_robo_mult parsed");
            Check(a.laser_energy == 0 && a.laser_wave_min == 0, "laser fields untouched");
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
            "sancta_crux = 1",
            "light_energy = 2000",
            "light_blast_radius = 700",
            "light_impacts = 2",
            "light_interval = 500",
            "light_height = 1250",
            "light_robo_mult = 0.25",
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
            "snd_open_sample = sounds/new/Stoudson_2.wav",
            "snd_open_volume = 127",
            "snd_open_pitch = -1000",
            "snd_open_fade_inout = 0|600",
            "snd_loop_sample = sounds/rumpel1.WAV",
            "snd_loop_volume = 70",
            "snd_loop_pitch = -4500",
            "snd_loop_fade_inout = 2500|0",
            "snd_hit_sample = sounds/BRONBUMM.WAV",
            "snd_hit_volume = 118",
            "snd_hit_pitch = -1200~300",
            "snd_close_sample = sounds/new/Stoudson_1.wav",
            "snd_close_volume = 115",
            "snd_close_pitch = -2000",
            "pal_open_slot = 8",
            "pal_open_fade_inout = 120|1200",
            "pal_open_time = 2400",
            "pal_open_mag0 = 2",
            "pal_open_mag1 = 1",
            "pal_hit_slot = 8",
            "pal_hit_fade_inout = 0|450",
            "pal_hit_time = 700",
            "pal_hit_mag0 = 1",
            "pal_hit_mag1 = 0",
            "shk_hit_time = 420",
            "shk_hit_mag0 = 0.20",
            "shk_hit_mag1 = 0",
            "pal_close_slot = 8",
            "pal_close_mag0 = 1.5",
            "pal_close_mag1 = 0",
            "end"}), "shipped-style Sancta Crux block parses");
        const auto &a = profiles[3];
        Check(a.sancta_crux && a.ai_cast, "shipped flags parsed");
        Check(a.energy_cost == 1400 && a.cooldown == 240000 && a.countdown == 7000 &&
              a.duration == 14000 && Near(a.radius, 700.0f), "shipped base timings parsed");
        Check(a.light_energy == 2000 && Near(a.light_blast_radius, 700.0f) &&
              a.light_impacts == 2 && a.light_interval == 500 &&
              Near(a.light_height, 1250.0f) && Near(a.light_robo_mult, 0.25f),
              "shipped light values parsed");
        Check(a.ground_decal_id == 3, "ground decal id parsed");
        Check(a.ground_decal_size.defined && Near(a.ground_decal_size.size_min, 38.0f) &&
              Near(a.ground_decal_size.size_max, 72.0f), "ground decal size parsed");
        Check(a.crater.defined && !a.crater.invalid &&
              Near(a.crater.radius_min, 22.0f) && Near(a.crater.radius_max, 34.0f) &&
              Near(a.crater.depth_min, 18.0f) && Near(a.crater.depth_max, 28.0f) &&
              Near(a.crater.rim_min, 10.0f) && Near(a.crater.rim_max, 16.0f), "crater keys parsed");
        Check(a.hit_snd.MainSample.Name == "sounds/BRONBUMM.WAV", "hit sample parsed");
        Check(a.hit_snd.volume == 118, "hit volume parsed");
        Check(a.hit_snd.sndPrm.slot == 8, "hit palette slot parsed");
        Check(a.strike_snd.MainSample.Name.empty(), "strike sample remains empty when hit is set");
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
            "sancta_crux = 1",
            "end"}), "minimal Sancta Crux block parses");
        auto it = profiles.find(3);
        Check(it != profiles.end(), "minimal ability 3 exists");
        if (it != profiles.end())
        {
            const auto &a = it->second;
            Check(a.sancta_crux, "minimal flag on");
            Check(a.light_energy == 0, "light_energy defaults to 0");
            Check(Near(a.light_blast_radius, 0.0f), "light_blast_radius defaults to 0 (uses radius)");
            Check(a.light_impacts == 2, "light_impacts defaults to 2");
            Check(a.light_interval == 0, "light_interval defaults to 0 (engine default 500)");
            Check(Near(a.light_height, 0.0f), "light_height defaults to 0");
            Check(Near(a.light_robo_mult, 0.25f), "light_robo_mult default 0.25");
            Check(a.hit_snd.MainSample.Name.empty(), "hit sample defaults empty (uses strike fallback)");
        }
        std::map<int32_t, World::TSpecialAbilityProfile> off;
        Check(Parse(off, {
            "new_ability 4",
            "laser_storm = 1",
            "laser_energy = 7500",
            "light_energy = 9999",
            "end"}), "block with sancta crux off and light keys parses");
        auto offIt = off.find(4);
        Check(offIt != off.end() && !offIt->second.sancta_crux, "sancta_crux absent = off");
    }

    // Invalid and out-of-range values clamp / disable safely.
    {
        std::map<int32_t, World::TSpecialAbilityProfile> profiles;
        Check(Parse(profiles, {
            "new_ability 5",
            "sancta_crux = 1",
            "light_energy = -50",
            "light_blast_radius = -10",
            "light_impacts = 99",
            "light_interval = 5",
            "light_height = -999",
            "light_robo_mult = -1",
            "end"}), "clamping block parses");
        const auto &a = profiles[5];
        Check(a.light_energy == 0, "negative light_energy -> 0");
        Check(Near(a.light_blast_radius, 0.0f), "negative light_blast_radius -> 0 (uses radius)");
        Check(a.light_impacts == 8, "light_impacts clamps to 8");
        Check(a.light_interval == 100, "light_interval clamps to 100 ms");
        Check(Near(a.light_height, 0.0f), "negative light_height -> 0 default");
        Check(Near(a.light_robo_mult, 0.0f), "negative light_robo_mult -> 0");
    }

    // Ability Debuff link: numeric ID including 0, or a name resolved later.
    {
        std::map<int32_t, World::TSpecialAbilityProfile> profiles;
        Check(Parse(profiles, {
            "new_ability 11", "sancta_crux = 1", "debuff_id = 0", "end",
            "new_ability 12", "sancta_crux = 1", "debuff_id = Burning", "end",
            "new_ability 13", "sancta_crux = 1", "end"
        }), "ability debuff link blocks parse");
        Check(profiles[11].debuff_id == 0 && profiles[11].debuff_name.empty(),
              "numeric debuff_id 0 is valid and disables no profile");
        Check(profiles[12].debuff_id == -1 && profiles[12].debuff_name == "Burning",
              "named debuff_id stored as name");
        Check(profiles[13].debuff_id == -1 && profiles[13].debuff_name.empty(),
              "absent debuff_id disables the link");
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
              burn->second.tick_snd.MainSample.Name == "sounds/new/burning.wav",
              "shipped Burning profile parsed");

        std::map<int32_t, World::TSpecialAbilityProfile> abilities;
        ScriptParser::HandlersList abilityHandlers{
            new World::Parsers::SpecialAbilityProfileParser(&abilities)};
        Check(ScriptParser::ParseFile("data:scripts/SpecialAbilities.cfg", abilityHandlers,
                                      ScriptParser::FLAG_NO_SCOPE_SKIP),
              "shipped SpecialAbilities.cfg parses");
        Check(abilities[2].debuff_name == "Burning" && abilities[3].debuff_name == "Burning",
              "shipped Laser Storm and Sancta Crux link Burning");
    }
    {
        std::map<int32_t, World::TSpecialAbilityProfile> profiles;
        Check(Parse(profiles, {
            "new_ability 6",
            "sancta_crux = 1",
            "light_impacts = 0",
            "light_interval = 999999",
            "end"}), "large/zero block parses");
        const auto &a = profiles[6];
        Check(a.light_impacts == 0, "zero light_impacts accepted (no visual bursts)");
        Check(a.light_interval == 999999, "large interval accepted");
    }
    // Effect modes are exclusive: the last enabled mode wins, so runtime and
    // renderer always agree on which effect drives the cast.
    {
        std::map<int32_t, World::TSpecialAbilityProfile> profiles;
        Check(Parse(profiles, {
            "new_ability 8", "spore_vortex = 1", "sancta_crux = 1", "end",
            "new_ability 9", "sancta_crux = 1", "laser_storm = 1", "end",
            "new_ability 10", "laser_storm = 1", "sancta_crux = 1", "spore_vortex = 1", "end"
        }), "conflicting mode blocks parse");
        const auto &p8 = profiles[8];
        Check(p8.sancta_crux && !p8.spore_vortex && !p8.laser_storm, "later sancta_crux wins");
        const auto &p9 = profiles[9];
        Check(p9.laser_storm && !p9.sancta_crux && !p9.spore_vortex, "later laser_storm wins");
        const auto &p10 = profiles[10];
        Check(p10.spore_vortex && !p10.sancta_crux && !p10.laser_storm, "later spore_vortex wins");
    }

    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
