// Ground decal smoke, particle FX and decal profile parsers.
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
#include "world/parsers_fx_parts.h"

namespace World {
namespace Parsers {
// <prefix>_scale_xyz = x|y|z
bool ParseVPScaleParam(ScriptParser::Parser &parser,
                       const std::string &prefix,
                       const std::string &p1,
                       const std::string &p2,
                       vec3d &scale)
{
    const std::string keyPrefix = prefix.empty() ? std::string() : prefix + "_";

    if ( StriCmp(p1, keyPrefix + "scale_xyz") )
        return false;

    std::string axis[3];
    if ( ReadTuple(p1, p2, 3, axis) )
    {
        scale.x = ParseVPScaleValue(parser, axis[0]);
        scale.y = ParseVPScaleValue(parser, axis[1]);
        scale.z = ParseVPScaleValue(parser, axis[2]);
    }
    return true;
}

bool ParseBoundedIntegerParam(const std::string &paramName,
                              const std::string &p1,
                              const std::string &p2,
                              int minValue,
                              int maxValue,
                              int fallback,
                              int &value)
{
    if ( StriCmp(p1, paramName) )
        return false;

    size_t digit = 0;
    bool negative = false;
    if ( !p2.empty() && (p2[0] == '+' || p2[0] == '-') )
    {
        negative = p2[0] == '-';
        digit = 1;
    }

    bool valid = digit < p2.size();
    long parsed = 0;
    for (; valid && digit < p2.size(); digit++)
    {
        if ( p2[digit] < '0' || p2[digit] > '9' )
        {
            valid = false;
            break;
        }

        if ( parsed <= (long)maxValue + 1 )
            parsed = parsed * 10 + (p2[digit] - '0');
    }

    if ( !valid )
    {
        value = fallback;
        ypa_log_out("WARNING: invalid %s '%s', using %d\n",
                    paramName.c_str(), p2.c_str(), fallback);
        return true;
    }

    if ( negative )
        parsed = -parsed;
    value = (int)std::max((long)minValue, std::min(parsed, (long)maxValue));
    return true;
}

namespace {
enum DecalEffectKeyUse { EFFECT_KEY_BOTH, EFFECT_KEY_GROUND_PULSE, EFFECT_KEY_RISE };

struct DecalEffectKey
{
    const char *name;
    DecalEffectKeyUse use;
};

const DecalEffectKey kDecalEffectKeys[] = {
    {"effect_mode", EFFECT_KEY_BOTH},
    {"effect_3ds", EFFECT_KEY_BOTH},
    {"effect_scale", EFFECT_KEY_GROUND_PULSE},
    {"effect_active_time", EFFECT_KEY_BOTH},
    {"effect_retrigger_interval", EFFECT_KEY_BOTH},
    {"effect_chance", EFFECT_KEY_BOTH},
    {"effect_spread", EFFECT_KEY_BOTH},
    {"effect_tint", EFFECT_KEY_BOTH},
    {"effect_base", EFFECT_KEY_GROUND_PULSE},
    {"effect_vp", EFFECT_KEY_GROUND_PULSE},
    {"effect_pulse_interval", EFFECT_KEY_GROUND_PULSE},
    {"effect_pulse_time", EFFECT_KEY_GROUND_PULSE},
    {"effect_fade_inout", EFFECT_KEY_RISE},
    {"effect_count", EFFECT_KEY_RISE},
    {"effect_size", EFFECT_KEY_RISE},
    {"effect_growth", EFFECT_KEY_RISE},
    {"effect_rise_speed", EFFECT_KEY_RISE},
    {"effect_puff_time", EFFECT_KEY_RISE},
    {"effect_drift", EFFECT_KEY_RISE},
    {"effect_intensity", EFFECT_KEY_RISE},
};
const int kDecalEffectKeyCount = (int)(sizeof(kDecalEffectKeys) / sizeof(kDecalEffectKeys[0]));
}

// Parse the effect_* keys of a new_decal profile. Any key marks the profile as having an
// effect, but nothing is emitted until a valid effect_mode and a model are given.
// Invalid values use the relevant default.
static bool ParseGroundDecalSmokeParam(ScriptParser::Parser &parser,
                                       const std::string &p1,
                                       const std::string &p2,
                                       World::TGroundDecalSmoke &smoke)
{
    const World::TGroundDecalSmoke defaults;

    const auto readIntRange = [&](const char *key, int lo, int hi,
                                  int defMin, int defMax, int &outMin, int &outMax)
    {
        int first = 0;
        int second = 0;
        if ( !World::ParseIntRangeValue(p2, first, second) )
        {
            ypa_log_out("WARNING: invalid begin_fx %s '%s', using %d_%d\n",
                        key, p2.c_str(), defMin, defMax);
            outMin = defMin;
            outMax = defMax;
            return;
        }

        outMin = std::max(lo, std::min(first, hi));
        outMax = std::max(lo, std::min(second, hi));
    };

    const auto readFloat = [&](const char *key, float lo, float hi, float def, float &out)
    {
        size_t parsed = 0;
        const float value = parser.stof(p2, &parsed);
        if ( parsed != p2.size() || !std::isfinite(value) )
        {
            ypa_log_out("WARNING: invalid begin_fx %s '%s', using %.3f\n", key, p2.c_str(), def);
            out = def;
            return;
        }

        out = std::max(lo, std::min(value, hi));
    };

    if ( !StriCmp(p1, "effect_3ds") )
        smoke.mesh3ds = p2 == "0" ? std::string() : p2;
    else if ( !StriCmp(p1, "effect_base") )
        smoke.base_model = p2 == "0" ? std::string() : p2;
    else if ( !StriCmp(p1, "effect_mode") )
    {
        if ( !StriCmp(p2, "ground_pulse") )
            smoke.mode = World::TGroundDecalSmoke::MODE_GROUND_PULSE;
        else if ( !StriCmp(p2, "rise") )
            smoke.mode = World::TGroundDecalSmoke::MODE_RISE;
        else
        {
            smoke.mode = World::TGroundDecalSmoke::MODE_NONE;
            ypa_log_out("WARNING: invalid effect_mode '%s' (use ground_pulse or rise); effect disabled\n",
                        p2.c_str());
        }
    }
    else if ( ParseBoundedIntegerParam("effect_vp", p1, p2, 0, 65535, 0, smoke.pulse_vp) )
    {
    }
    else if ( !StriCmp(p1, "effect_scale") )
        readFloat("effect_scale", 0.001f, 10.0f, defaults.mesh_scale, smoke.mesh_scale);
    else if ( !StriCmp(p1, "effect_pulse_interval") )
        readIntRange("effect_pulse_interval", 200, 60000, defaults.pulse_interval_min, defaults.pulse_interval_max,
                     smoke.pulse_interval_min, smoke.pulse_interval_max);
    else if ( ParseBoundedIntegerParam("effect_pulse_time", p1, p2, 20, 1000,
                                      defaults.pulse_time, smoke.pulse_time) )
    {
    }
    else if ( ParseBoundedIntegerParam("effect_chance", p1, p2, 0, 100, defaults.chance, smoke.chance) )
    {
    }
    else if ( !StriCmp(p1, "effect_active_time") )
        readIntRange("effect_active_time", 0, 3600000, defaults.active_time_min, defaults.active_time_max,
                     smoke.active_time_min, smoke.active_time_max);
    else if ( !StriCmp(p1, "effect_retrigger_interval") )
        readIntRange("effect_retrigger_interval", 0, 3600000,
                     defaults.retrigger_min, defaults.retrigger_max,
                     smoke.retrigger_min, smoke.retrigger_max);
    else if ( !StriCmp(p1, "effect_fade_inout") )
    {
        std::string fade[2];
        if ( ReadTuple(p1, p2, 2, fade) )
        {
            ParseBoundedIntegerParam(p1, p1, fade[0], 0, 3600000, defaults.fade_in, smoke.fade_in);
            ParseBoundedIntegerParam(p1, p1, fade[1], 0, 3600000, defaults.fade_out, smoke.fade_out);
        }
    }
    else if ( !StriCmp(p1, "effect_count") )
        readIntRange("effect_count", 0, 50, defaults.count_min, defaults.count_max,
                     smoke.count_min, smoke.count_max);
    else if ( !StriCmp(p1, "effect_size") )
    {
        float first = 0.0f;
        float second = 0.0f;
        if ( World::ParseFloatRangeValue(p2, first, second) &&
             std::isfinite(first) && std::isfinite(second) && first > 0.0f && second > 0.0f )
        {
            smoke.size_min = std::max(0.5f, std::min(first, 200.0f));
            smoke.size_max = std::max(0.5f, std::min(second, 200.0f));
        }
        else
        {
            ypa_log_out("WARNING: invalid begin_fx effect_size '%s', using %.1f_%.1f\n",
                        p2.c_str(), defaults.size_min, defaults.size_max);
            smoke.size_min = defaults.size_min;
            smoke.size_max = defaults.size_max;
        }
    }
    else if ( !StriCmp(p1, "effect_growth") )
        readFloat("effect_growth", 1.0f, 10.0f, defaults.growth, smoke.growth);
    else if ( !StriCmp(p1, "effect_rise_speed") )
        readFloat("effect_rise_speed", 0.0f, 200.0f, defaults.rise_speed, smoke.rise_speed);
    else if ( !StriCmp(p1, "effect_puff_time") )
        readIntRange("effect_puff_time", 200, 60000, defaults.puff_time_min, defaults.puff_time_max,
                     smoke.puff_time_min, smoke.puff_time_max);
    else if ( !StriCmp(p1, "effect_drift") )
        readFloat("effect_drift", 0.0f, 300.0f, defaults.drift, smoke.drift);
    else if ( !StriCmp(p1, "effect_spread") )
        readFloat("effect_spread", 0.0f, 100.0f, defaults.spread, smoke.spread);
    else if ( !StriCmp(p1, "effect_intensity") )
        readFloat("effect_intensity", 0.0f, 300.0f, defaults.intensity, smoke.intensity);
    else if ( ParseTintParam(parser, "effect_tint", p1, p2, smoke.tint, true) )
    {
    }
    else
        return false;

    for (int i = 0; i < kDecalEffectKeyCount; ++i)
    {
        if ( !StriCmp(p1, kDecalEffectKeys[i].name) )
            smoke.keys_seen |= 1u << i;
    }

    smoke.enabled = true;
    return true;
}

// Unified particle_fx_* keys for Vehicles, Weapons and Buildings.
// Parses directly into config without per-line struct copies and tracks keys_seen.
bool ParseParticleFXParam(ScriptParser::Parser &parser,
                          const std::string &p1,
                          const std::string &p2,
                          World::TParticleFXConfig &config)
{
    static const std::string prefix = "particle_fx_";
    if ( p1.size() <= prefix.size() || StriCmp(p1.substr(0, prefix.size()), prefix) )
        return false;

    const std::string suffix = p1.substr(prefix.size());

    static const char *const kParticleFXSuffixes[] = {
        "mode", "3ds", "base", "vp",
        "tint", "fade_inout", "offset_xyz", "random_max_offset",
        "count", "duration", "interval",
        "scale_xyz", "spin_xyz",
        "vp_trail_tint", "vp_trail_scale_xyz", "vp_trail_fade_inout",
        "chance", "active_time", "retrigger_interval",
        "size", "growth", "rise_speed", "drift", "intensity"
    };
    constexpr int kParticleFXSuffixCount = (int)(sizeof(kParticleFXSuffixes) / sizeof(kParticleFXSuffixes[0]));

    const auto readIntRange = [&](int lo, int hi, int defMin, int defMax, int &outMin, int &outMax)
    {
        int first = 0;
        int second = 0;
        if ( !World::ParseIntRangeValue(p2, first, second) )
        {
            ypa_log_out("WARNING: invalid %s '%s', using %d~%d\n",
                        p1.c_str(), p2.c_str(), defMin, defMax);
            outMin = defMin;
            outMax = defMax;
            return;
        }
        outMin = std::max(lo, std::min(first, hi));
        outMax = std::max(lo, std::min(second, hi));
    };

    const auto readFloat = [&](float lo, float hi, float def, float &out)
    {
        size_t parsed = 0;
        const float value = parser.stof(p2, &parsed);
        if ( parsed != p2.size() || !std::isfinite(value) )
        {
            ypa_log_out("WARNING: invalid %s '%s', using %.3f\n", p1.c_str(), p2.c_str(), def);
            out = def;
            return;
        }
        out = std::max(lo, std::min(value, hi));
    };

    if ( !StriCmp(suffix, "mode") )
    {
        if ( !StriCmp(p2, "persistent") )
            config.mode = World::TParticleFXConfig::MODE_PERSISTENT;
        else if ( !StriCmp(p2, "periodic") )
            config.mode = World::TParticleFXConfig::MODE_PERIODIC;
        else if ( !StriCmp(p2, "rise") )
            config.mode = World::TParticleFXConfig::MODE_RISE;
        else
        {
            config.mode = World::TParticleFXConfig::MODE_NONE;
            ypa_log_out("WARNING: invalid particle_fx_mode '%s' (use persistent, periodic or rise); particle_fx disabled\n",
                        p2.c_str());
        }
    }
    else if ( !StriCmp(suffix, "3ds") )
        config.mesh3ds = (p2 == "0") ? std::string() : p2;
    else if ( !StriCmp(suffix, "base") )
        config.basePath = (p2 == "0") ? std::string() : p2;
    else if ( !StriCmp(suffix, "vp") )
    {
        int vp = 0;
        ParseBoundedIntegerParam("particle_fx_vp", p1, p2, 0, 32767, 0, vp);
        config.vp = (int16_t)vp;
    }
    else if ( ParseTintParam(parser, "particle_fx_tint", p1, p2, config.tint, true) )
        config.has_tint = true;
    else if ( !StriCmp(suffix, "fade_inout") )
    {
        std::string fade[2];
        if ( ReadTuple(p1, p2, 2, fade) )
        {
            config.fade_in = std::max(0, (int)parser.stol(fade[0], nullptr, 0));
            config.fade_out = std::max(0, (int)parser.stol(fade[1], nullptr, 0));
            config.has_fade_inout = true;
        }
    }
    else if ( !StriCmp(suffix, "offset_xyz") )
    {
        std::string axis[3];
        if ( ReadTuple(p1, p2, 3, axis) )
        {
            config.offset.x = parser.stof(axis[0], nullptr);
            config.offset.y = parser.stof(axis[1], nullptr);
            config.offset.z = parser.stof(axis[2], nullptr);
        }
    }
    else if ( !StriCmp(suffix, "random_max_offset") )
        ParseAbsoluteOrPercent(p2, config.random_max_offset, 100.0f);
    else if ( !StriCmp(suffix, "count") )
    {
        readIntRange(0, 50, 0, 0, config.count_min, config.count_max);
        config.has_count = true;
    }
    else if ( !StriCmp(suffix, "duration") )
    {
        readIntRange(1, 60000, 1000, 1000, config.duration_min, config.duration_max);
        config.has_duration = true;
    }
    else if ( !StriCmp(suffix, "interval") )
        readIntRange(0, 3600000, 0, 0, config.interval_min, config.interval_max);
    else if ( ParseVPScaleParam(parser, "particle_fx", p1, p2, config.scale) )
    {
    }
    else if ( ParseVPSpinParam(parser, "particle_fx", p1, p2, config.spin) )
    {
    }
    else if ( ParseTintParam(parser, "particle_fx_vp_trail_tint", p1, p2, config.vp_trail_tint) )
    {
    }
    else if ( ParseVPScaleParam(parser, "particle_fx_vp_trail", p1, p2, config.vp_trail_scale) )
    {
    }
    else if ( !StriCmp(suffix, "vp_trail_fade_inout") )
        ParseFadeInOut(parser, p1, p2, config.vp_trail_fade_in, config.vp_trail_fade_out);
    else if ( ParseBoundedIntegerParam("particle_fx_chance", p1, p2, 0, 100, 100, config.chance) )
    {
    }
    else if ( !StriCmp(suffix, "active_time") )
        readIntRange(0, 3600000, 0, 0, config.active_time_min, config.active_time_max);
    else if ( !StriCmp(suffix, "retrigger_interval") )
        readIntRange(0, 3600000, 0, 0, config.retrigger_min, config.retrigger_max);
    else if ( !StriCmp(suffix, "size") )
    {
        float first = 0.0f;
        float second = 0.0f;
        if ( World::ParseFloatRangeValue(p2, first, second) &&
             std::isfinite(first) && std::isfinite(second) && first > 0.0f && second > 0.0f )
        {
            config.size_min = std::max(0.5f, std::min(first, 200.0f));
            config.size_max = std::max(0.5f, std::min(second, 200.0f));
        }
        else
        {
            ypa_log_out("WARNING: invalid particle_fx_size '%s', using 35.0~50.0\n", p2.c_str());
            config.size_min = 35.0f;
            config.size_max = 50.0f;
        }
    }
    else if ( !StriCmp(suffix, "growth") )
        readFloat(1.0f, 10.0f, 3.3f, config.growth);
    else if ( !StriCmp(suffix, "rise_speed") )
        readFloat(0.0f, 200.0f, 25.0f, config.rise_speed);
    else if ( !StriCmp(suffix, "drift") )
        readFloat(0.0f, 300.0f, 35.0f, config.drift);
    else if ( !StriCmp(suffix, "intensity") )
        readFloat(0.0f, 300.0f, 120.0f, config.intensity);
    else
        return false;

    for (int i = 0; i < kParticleFXSuffixCount; ++i)
    {
        if ( !StriCmp(suffix, kParticleFXSuffixes[i]) )
            config.keys_seen |= 1u << i;
    }

    config.enabled = true;
    return true;
}

// OpenNeoUA: one axis of stretch_xz of a decal profile (fixed value or min~max, > 0).
static void ParseDecalStretch(const char *key, const std::string &value,
                              float &fixed, float &minValue, float &maxValue)
{
    float parsedMin = 1.0f;
    float parsedMax = 1.0f;
    if ( World::ParseFloatRangeValue(value, parsedMin, parsedMax) &&
         std::isfinite(parsedMin) && std::isfinite(parsedMax) &&
         parsedMin > 0.0f && parsedMax > 0.0f )
    {
        fixed = parsedMin;
        minValue = parsedMin;
        maxValue = parsedMax;
        return;
    }

    fixed = 1.0f;
    minValue = 1.0f;
    maxValue = 1.0f;
    ypa_log_out("WARNING: invalid new_decal %s '%s', using 1.0\n", key, value.c_str());
}

// Edge fade 0-10, fixed or a whole-number min~max range rolled per decal.
static void ParseDecalEdgeFade(ScriptParser::Parser &parser, const std::string &value,
                               World::TChainFXConfig &fx)
{
    fx.ground_decal_edge_fade = 0.0f;
    fx.ground_decal_edge_fade_min = -1;
    fx.ground_decal_edge_fade_max = -1;

    if ( value.find('~') != std::string::npos )
    {
        // Ranged edge fade uses whole 0..10 steps so textured decals reuse a small
        // bounded set of baked fade textures.
        int fadeMin = 0;
        int fadeMax = 0;
        if ( World::ParseIntRangeValue(value, fadeMin, fadeMax) )
        {
            fx.ground_decal_edge_fade_min = std::max(0, std::min(fadeMin, 10));
            fx.ground_decal_edge_fade_max = std::max(0, std::min(fadeMax, 10));
            fx.ground_decal_edge_fade = (float)fx.ground_decal_edge_fade_min;
        }
        else
            ypa_log_out("WARNING: invalid new_decal edge_fade range '%s', using 0\n", value.c_str());
        return;
    }

    size_t parsed = 0;
    const float number = parser.stof(value, &parsed);
    if ( parsed == value.size() && std::isfinite(number) )
        fx.ground_decal_edge_fade = std::max(0.0f, std::min(number, 10.0f));
}

// Manual diameter, in world units. Zero suppresses the decal.
static bool ParseDecalSizeRange(const std::string &value, float &minValue, float &maxValue)
{
    float parsedMin = 0.0f;
    float parsedMax = 0.0f;
    if ( !World::ParseFloatRangeValue(value, parsedMin, parsedMax) ||
         !std::isfinite(parsedMin) || !std::isfinite(parsedMax) ||
         parsedMin < 0.0f || parsedMax < 0.0f ||
         parsedMin > 12000.0f || parsedMax > 12000.0f )
        return false;

    minValue = std::min(parsedMin, parsedMax);
    maxValue = std::max(parsedMin, parsedMax);
    return true;
}

// Invalid values disable the decal without changing its linked profile.
bool ParseCraterParam(const std::string &p1, const std::string &p2, TCraterConfig &crater)
{
    const bool rim = !StriCmp(p1, "crater_rim");
    const bool radius = !StriCmp(p1, "crater_radius");
    if ( !rim && !radius && StriCmp(p1, "crater_depth") )
        return false;

    const float limit = rim ? 100.0f : 12000.0f;
    float minValue = 0.0f;
    float maxValue = 0.0f;
    const bool ok = World::ParseFloatRangeValue(p2, minValue, maxValue) &&
                    minValue >= 0.0f && maxValue <= limit && minValue <= maxValue;
    if ( !ok )
    {
        ypa_log_out("WARNING: invalid %s '%s'; crater disabled\n", p1.c_str(), p2.c_str());
        minValue = maxValue = 0.0f;
    }
    if ( rim )
    {
        crater.rim_min = minValue;
        crater.rim_max = maxValue;
    }
    else if ( radius )
    {
        crater.radius_min = minValue;
        crater.radius_max = maxValue;
    }
    else
    {
        crater.depth_min = minValue;
        crater.depth_max = maxValue;
    }
    crater.invalid = crater.invalid || !ok;
    crater.defined = !crater.invalid && crater.radius_max > 0.0f && crater.depth_max > 0.0f;
    return true;
}

void ParseDecalSizeOverride(const char *key, const std::string &value,
                            TDecalSizeOverride &out)
{
    float minValue = 0.0f;
    float maxValue = 0.0f;
    if ( ParseDecalSizeRange(value, minValue, maxValue) )
    {
        out.defined = true;
        out.size_min = minValue;
        out.size_max = maxValue;
        return;
    }

    out = TDecalSizeOverride();
    ypa_log_out("WARNING: invalid %s '%s'; decal disabled\n", key, value.c_str());
}

bool DecalProfileParser::IsScope(ScriptParser::Parser &parser,
                                 const std::string &word,
                                 const std::string &opt)
{
    if ( StriCmp(word, "new_decal") )
        return false;

    _active = false;
    _profileID = -1;

    if ( opt.empty() )
    {
        ypa_log_out("WARNING: new_decal requires a numeric id; profile ignored.\n");
        return true;
    }

    const long value = parser.stol(opt, nullptr, 0);
    if ( value < 0 || value > std::numeric_limits<int32_t>::max() )
    {
        ypa_log_out("WARNING: new_decal id '%s' is invalid; profile ignored.\n", opt.c_str());
        return true;
    }

    _profileID = (int32_t)value;
    _work = TGroundDecalProfile();
    _work.profile_id = _profileID;
    _work.fx.mode = TChainFXConfig::MODE_GROUND_DECAL;
    _durationValid = false;
    _fadeIn = 0;
    _fadeOut = 0;
    _active = true;
    return true;
}

// Explains in the log why a profile's effect does nothing or ignores some keys.
static void WarnDecalEffectProblems(int profileID, const World::TGroundDecalSmoke &smoke)
{
    if ( !smoke.enabled )
        return;

    const uint32_t modeBit = 1u; // effect_mode is the first table entry.
    if ( smoke.mode == World::TGroundDecalSmoke::MODE_NONE )
    {
        if ( !(smoke.keys_seen & modeBit) )
            ypa_log_out("WARNING: new_decal %d has effect_* keys but no effect_mode (ground_pulse or rise); effect disabled.\n",
                        profileID);
        return;
    }

    const bool pulse = smoke.mode == World::TGroundDecalSmoke::MODE_GROUND_PULSE;
    const DecalEffectKeyUse ignored = pulse ? EFFECT_KEY_RISE : EFFECT_KEY_GROUND_PULSE;
    for (int i = 0; i < kDecalEffectKeyCount; ++i)
    {
        if ( (smoke.keys_seen & (1u << i)) && kDecalEffectKeys[i].use == ignored )
            ypa_log_out("WARNING: new_decal %d: %s is ignored with effect_mode = %s.\n",
                        profileID, kDecalEffectKeys[i].name, pulse ? "ground_pulse" : "rise");
    }

    const bool hasModel = pulse ? (!smoke.mesh3ds.empty() || !smoke.base_model.empty() || smoke.pulse_vp > 0)
                                : !smoke.mesh3ds.empty();
    if ( !hasModel )
        ypa_log_out("WARNING: new_decal %d: effect_mode = %s needs %s; effect disabled.\n",
                    profileID, pulse ? "ground_pulse" : "rise",
                    pulse ? "effect_3ds, effect_base or effect_vp" : "effect_3ds");
}

void DecalProfileParser::Finish()
{
    TChainFXConfig &fx = _work.fx;

    if ( !_durationValid || (!fx.ground_decal_permanent && fx.duration <= 0) ||
         fx.ground_decal_tint.a <= 0.0f )
    {
        ypa_log_out("WARNING: new_decal %d needs a valid duration and a tint alpha above 0; profile ignored.\n",
                    _profileID);
        return;
    }

    WarnDecalEffectProblems(_profileID, fx.ground_decal_smoke);

    fx.ground_decal_random_rotation = fx.random_rotation;
    fx.fade_out = fx.ground_decal_permanent ? 0 : std::min(_fadeOut, fx.duration);
    fx.fade_in = fx.ground_decal_permanent ? _fadeIn : std::min(_fadeIn, fx.duration - fx.fade_out);

    if ( _profiles.find(_profileID) != _profiles.end() )
        ypa_log_out("WARNING: new_decal %d is defined more than once; replacing the previous profile.\n", _profileID);

    _work.valid = true;
    _profiles[_profileID] = _work;
}

int DecalProfileParser::Handle(ScriptParser::Parser &parser,
                               const std::string &p1,
                               const std::string &p2)
{
    if ( !StriCmp(p1, "end") )
    {
        if ( _active )
            Finish();
        _active = false;
        _profileID = -1;
        return ScriptParser::RESULT_SCOPE_END;
    }

    if ( !_active )
        return ScriptParser::RESULT_OK;

    TChainFXConfig &fx = _work.fx;

    if ( !StriCmp(p1, "name") )
        _work.name = p2;
    else if ( !StriCmp(p1, "texture") )
        fx.ground_decal_texture = p2;
    else if ( !StriCmp(p1, "stretch_xz") )
    {
        std::string axis[2];
        if ( ReadTuple(p1, p2, 2, axis) )
        {
            ParseDecalStretch("stretch_xz", axis[0], fx.ground_decal_stretch_x,
                              fx.ground_decal_stretch_x_min, fx.ground_decal_stretch_x_max);
            ParseDecalStretch("stretch_xz", axis[1], fx.ground_decal_stretch_z,
                              fx.ground_decal_stretch_z_min, fx.ground_decal_stretch_z_max);
        }
    }
    else if ( ParseTintParam(parser, "tint", p1, p2, fx.ground_decal_tint, true) )
    {
    }
    else if ( !StriCmp(p1, "random_rotation") )
        fx.random_rotation = StrGetBool(p2);
    else if ( !StriCmp(p1, "edge_fade") )
        ParseDecalEdgeFade(parser, p2, fx);
    else if ( !StriCmp(p1, "duration") )
    {
        if ( !StriCmp(p2, "permanent") )
        {
            fx.duration = 0;
            fx.ground_decal_permanent = true;
            _durationValid = true;
        }
        else
        {
            size_t parsed = 0;
            fx.duration = parser.stol(p2, &parsed, 0);
            fx.ground_decal_permanent = false;
            _durationValid = parsed == p2.size() && fx.duration > 0;
        }
    }
    else if ( !StriCmp(p1, "fade_inout") )
    {
        std::string fade[2];
        if ( ReadTuple(p1, p2, 2, fade) )
        {
            _fadeIn = NonNegativeFiniteMilliseconds(parser, fade[0]);
            _fadeOut = NonNegativeFiniteMilliseconds(parser, fade[1]);
        }
    }
    else if ( ParseGroundDecalSmokeParam(parser, p1, p2, fx.ground_decal_smoke) )
    {
    }
    else
        return ScriptParser::RESULT_UNKNOWN;

    return ScriptParser::RESULT_OK;
}

int ParseBruchEffectBlock(ScriptParser::Parser &parser, TVhclProto *profile)
{
    std::vector<TChainFXConfig> fields;
    const int result = ParseChainFXBlock(parser, &fields, CHAIN_FX_BRUCH);
    if ( result != ScriptParser::RESULT_OK )
        return result;
    if ( fields.empty() )
        return ScriptParser::RESULT_BAD_DATA;

    for (TChainFXConfig &part : fields)
    {
        if ( part.physical_inline )
        {
            profile->bruch_physics = std::move(part.physical_inline);
            continue;
        }

        profile->bruch_visual = std::make_shared<TChainFXConfig>(std::move(part));
    }
    return ScriptParser::RESULT_OK;
}

int ParseVehicleChainFXBlock(ScriptParser::Parser &parser, TVhclProto *vhcl)
{
    return ParseChainFXBlock(parser,
                             &vhcl->chain_fx,
                             CHAIN_FX_VEHICLE);
}

int ParseWeaponChainFXBlock(ScriptParser::Parser &parser, TWeapProto *wpn)
{
    return ParseChainFXBlock(parser,
                             &wpn->chain_fx,
                             CHAIN_FX_WEAPON);
}

int ParseSuperItemChainFXBlock(ScriptParser::Parser &parser, TSuperItemProfile *profile)
{
    return ParseChainFXBlock(parser,
                             &profile->detonate_chain_fx,
                             CHAIN_FX_SUPERITEM);
}

int ParseSpecialAbilityChainFXBlock(ScriptParser::Parser &parser, TSpecialAbilityProfile *profile)
{
    return ParseChainFXBlock(parser,
                             &profile->chain_fx,
                             CHAIN_FX_ABILITY);
}

bool IsMimicVehicleShellParam(const std::string &p1)
{
    return !StriCmp(p1, "model") ||
           !StriCmp(p1, "name") ||
           !StriCmp(p1, "type_icon") ||
           !StriCmp(p1, "mimic_energy_cost") ||
           !StriCmp(p1, "mimic_tint") ||
           !StriCmp(p1.substr(0, 12), "particle_fx_") ||
           !StriCmp(p1, "snd_mimic_sample") ||
           !StriCmp(p1, "snd_mimic_pitch") ||
           !StriCmp(p1, "snd_mimic_volume") ||
           !StriCmp(p1, "snd_mimic_fade_inout") ||
           !StriCmp(p1, "job_fightrobo") ||
           !StriCmp(p1, "job_fightflyer") ||
           !StriCmp(p1, "job_fighthelicopter") ||
           !StriCmp(p1, "job_fighttank") ||
           !StriCmp(p1, "job_fightplane") ||
           !StriCmp(p1, "job_fightcruiser") ||
           !StriCmp(p1, "job_fightglider") ||
           !StriCmp(p1, "job_fightzeppelin") ||
           !StriCmp(p1, "job_fightufo") ||
           !StriCmp(p1, "job_fightcar") ||
           !StriCmp(p1, "job_fightgun") ||
           !StriCmp(p1, "job_conquer") ||
           !StriCmp(p1, "job_reconnoitre") ||
           !StriCmp(p1, "job_support") ||
           !StriCmp(p1, "at_death_spawn_vehicle") ||
           !StriCmp(p1, "at_death_spawn_count") ||
           !StriCmp(p1, "at_death_spawn_random_pos") ||
           !StriCmp(p1, "at_death_spawn_instant") ||
           !StriCmp(p1, "at_death_spawn_immunity_time") ||
           !StriCmp(p1, "at_death_spawn_units_eject_force") ||
           !StriCmp(p1, "at_death_push_force") ||
           !StriCmp(p1, "at_death_push_radius") ||
           !StriCmp(p1, "at_death_push_falloff") ||
           !StriCmp(p1, "at_death_energy") ||
           !StriCmp(p1, "at_death_energy_radius") ||
           !StriCmp(p1, "at_death_energy_falloff");
}

float ParseFiniteCollisionFloat(ScriptParser::Parser &parser,
                                const std::string &value)
{
    float parsed = parser.stof(value, nullptr);
    return std::isfinite(parsed) ? parsed : 0.0f;
}

bool ParseCompoundCollisionParameter(
 ScriptParser::Parser &parser, const std::string &p1,
 const std::string &p2, rbcolls &coll, int32_t &collID)
{
    if ( !StriCmp(p1, "coll_num") )
    {
        int count = parser.stol(p2, nullptr, 0);
        count = std::max(0, std::min(count, (int)UNIT_COLL_MAX_COUNT));
        coll.roboColls.resize(count);
        if ( collID >= count )
            collID = count - 1;
        return true;
    }

    if ( !StriCmp(p1, "coll_act") )
    {
        collID = parser.stol(p2, nullptr, 0);
        collID = std::max(0, std::min(collID, (int)UNIT_COLL_MAX_COUNT - 1));
        if ( (size_t)collID >= coll.roboColls.size() )
            coll.roboColls.resize(collID + 1);
        return true;
    }

    if ( !StriCmp(p1, "coll_radius") || !StriCmp(p1, "coll_xyz") )
    {
        if ( collID < 0 || (size_t)collID >= coll.roboColls.size() )
            return true;

        TRoboColl &sphere = coll.roboColls.at(collID);
        if ( !StriCmp(p1, "coll_radius") )
        {
            sphere.robo_coll_radius = std::max(0.0f, ParseFiniteCollisionFloat(parser, p2));
            return true;
        }

        std::string pos[3];
        if ( ReadTuple(p1, p2, 3, pos) )
        {
            sphere.coll_pos.x = ParseFiniteCollisionFloat(parser, pos[0]);
            sphere.coll_pos.y = ParseFiniteCollisionFloat(parser, pos[1]);
            sphere.coll_pos.z = ParseFiniteCollisionFloat(parser, pos[2]);
        }
        return true;
    }

    return false;
}
}
}
