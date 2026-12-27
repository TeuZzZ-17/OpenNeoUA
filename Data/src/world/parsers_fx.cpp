// Script parsers for sound and visual FX blocks shared by vehicles, weapons
// and super items, plus the Buff/Debuff and ground decal profiles.
// Split from this file:
//   parsers_fx_effects.cpp - Ground decal smoke, particle FX and decal profile parsers
//   parsers_fx_chain.cpp - Chain FX block parser
//   shared declarations: parsers_fx_parts.h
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
TVhclSound *VhclProtoParser::GetSndFxByName(const std::string &sndname)
{
    struct SoundType
    {
        const std::string name;
        int id;
    };

    static const SoundType CmpVals[] = {
        {"normal",      0},
        {"fire",        1},
        {"wait",        2},
        {"genesis",     3},
        {"explode",     4},
        {"crashland",   5},
        {"crashvhcl",   6},
        {"goingdown",   7},
        {"cockpit",     8},
        {"beamin",      9},
        {"beamout",    10},
        {"build",      11},
        {"airexplode", 12},
        {"spawn",      TVhclProto::SND_SPAWN},
    };

    for (const SoundType &t : CmpVals)
    {
        if ( !StriCmp(sndname, t.name) )
            return &_vhcl->sndFX[t.id];
    }

    return nullptr;
}

bool FxParser::ParseExtSampleDef(ScriptParser::Parser &parser, TVhclSound *sndfx, const std::string &p2)
{
    // Vanilla key: "_" stays valid, "|" is the OpenNeoUA separator.
    Stok stok(p2, "_|");
    std::string pp1, pp2, pp3, pp4, pp5, pname;

    if ( !stok.GetNext(&pp1) || !stok.GetNext(&pp2) || !stok.GetNext(&pp3) || !stok.GetNext(&pp4) || !stok.GetNext(&pp5) || !stok.GetNext(&pname) )
        return false;

    sndfx->extS.emplace_back();
    sndfx->ExtSamples.emplace_back();

    sndfx->ExtSamples.back().Name = pname;

    TSampleParams &sndEx = sndfx->extS.back();
    sndEx.Sample = nullptr;
    sndEx.Loop = parser.stol(pp1, nullptr, 0);
    sndEx.Vol = parser.stol(pp2, nullptr, 0);
    sndEx.SampleRate = parser.stol(pp3, nullptr, 0);
    sndEx.Offset = parser.stol(pp4, nullptr, 0);
    sndEx.SampleCnt = parser.stol(pp5, nullptr, 0);

    return true;
}

int FxParser::ParseSndFX(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2)
{
    std::string val;
    Stok stok(p1, "_");
    stok.GetNext(&val);

    int sndTP;
    if ( !StriCmp(val, "snd") )
        sndTP = 0;
    else if ( !StriCmp(val, "pal") )
        sndTP = 1;
    else if ( !StriCmp(val, "shk") )
        sndTP = 2;
    else
        return ScriptParser::RESULT_UNKNOWN;

    stok.GetNext(&val);
    const std::string soundEvent = val;

    TVhclSound *sndfx = GetSndFxByName(val);
    if (!sndfx)
        return ScriptParser::RESULT_UNKNOWN;

    stok.GetNext(&val);

    std::string suffix;
    if ( stok.GetNext(&suffix) )
        val += "_" + suffix;

    switch (sndTP)
    {
        case 0:
        {
            if ( !StriCmp(val, "sample") )
            {
                // Accept canonical Data/... paths like begin_fx; legacy relative
                // paths (sounds/...) stay valid and the loader already uses data: as root.
                std::string normalized;
                if ( uaNormalizeDataAssetPath(p2, &normalized, true) )
                    sndfx->MainSample.Name = normalized.substr(5);
                else
                    sndfx->MainSample.Name = p2;
            }
            else if ( !StriCmp(val, "volume") )
                sndfx->volume = parser.stol(p2, nullptr, 0);
            else if ( !StriCmp(val, "pitch") )
            {
                if ( !StriCmp(soundEvent, "genesis") && !StriCmp(p2, "auto") )
                {
                    // Automatic Genesis pitch is opt-in. Missing pitch keeps the normal default.
                    sndfx->auto_pitch = true;
                    sndfx->SetPitchRange(0, 0);
                }
                else
                {
                    // An explicit numeric value or range overrides a previous "auto".
                    sndfx->auto_pitch = false;
                    ParseSoundPitchRange(p2, *sndfx);
                }
            }
            else if ( !StriCmp(val, "fade_inout") )
                ParseFadeInOut(parser, p1, p2, sndfx->fade_in, sndfx->fade_out);
            else if ( !StriCmp(val, "ext") )
            {
                if ( !ParseExtSampleDef(parser, sndfx, p2) )
                    return ScriptParser::RESULT_BAD_DATA;
            }
            else
                return ScriptParser::RESULT_UNKNOWN;
        }
        break;

        case 1:
        {
            if ( !StriCmp(val, "slot") )
                sndfx->sndPrm.slot = parser.stol(p2, nullptr, 0);
            else if ( !StriCmp(val, "mag0") )
                sndfx->sndPrm.mag0 = parser.stof(p2, nullptr);
            else if ( !StriCmp(val, "mag1") )
                sndfx->sndPrm.mag1 = parser.stof(p2, nullptr);
            else if ( !StriCmp(val, "time") )
                sndfx->sndPrm.time = parser.stol(p2, nullptr, 0);
            else if ( !StriCmp(val, "fade_inout") )
                ParseFadeInOut(parser, p1, p2, sndfx->sndPrm.fade_in, sndfx->sndPrm.fade_out);
            else
                return ScriptParser::RESULT_UNKNOWN;
        }
        break;

        case 2:
        {
            if ( !StriCmp(val, "slot") )
                sndfx->sndPrm_shk.ApplyLegacySlot(parser.stol(p2, nullptr, 0));
            else if ( !StriCmp(val, "mag0") )
                sndfx->sndPrm_shk.mag0 = parser.stof(p2, nullptr);
            else if ( !StriCmp(val, "mag1") )
                sndfx->sndPrm_shk.mag1 = parser.stof(p2, nullptr);
            else if ( !StriCmp(val, "time") )
                sndfx->sndPrm_shk.time = parser.stol(p2, nullptr, 0);
            else if ( !StriCmp(val, "fade_inout") )
                ParseFadeInOut(parser, p1, p2, sndfx->sndPrm_shk.fade_in, sndfx->sndPrm_shk.fade_out);
            else if ( !StriCmp(val, "mute") )
                sndfx->sndPrm_shk.mute = parser.stof(p2, nullptr);
            else if ( !StriCmp(val, "x") )
                sndfx->sndPrm_shk.pos.x = parser.stof(p2, nullptr);
            else if ( !StriCmp(val, "y") )
                sndfx->sndPrm_shk.pos.y = parser.stof(p2, nullptr);
            else if ( !StriCmp(val, "z") )
                sndfx->sndPrm_shk.pos.z = parser.stof(p2, nullptr);
            else
                return ScriptParser::RESULT_UNKNOWN;
        }
        break;

        default:
            return ScriptParser::RESULT_UNKNOWN;
    }

    return ScriptParser::RESULT_OK;
}

void ResetVehicleScaleFX(TVhclProto *vhcl)
{
    vhcl->scale_fx_p0 = 0.0;
    vhcl->scale_fx_p1 = 0.0;
    vhcl->scale_fx_p2 = 0.0;
    vhcl->scale_fx_p3 = 0;
    vhcl->scale_fx_pXX.fill(0);
}

float ParseVPScaleValue(ScriptParser::Parser &parser, const std::string &value)
{
    float scale = parser.stof(value, nullptr);
    return std::isfinite(scale) && scale > 0.0 ? scale : 1.0;
}

// Splits a compact "a|b|c" value (see World::SplitTupleValue). A wrong shape is
// logged and rejected, so the caller keeps the previous/default values.
bool ReadTuple(const std::string &key,
               const std::string &value,
               size_t count,
               std::string *parts)
{
    if ( World::SplitTupleValue(value, count, parts) )
        return true;

    ypa_log_out("WARNING: invalid %s '%s': expected %u values separated by '|'.\n",
                key.c_str(), value.c_str(), (unsigned)count);
    return false;
}

bool ParseFadeInOut(ScriptParser::Parser &parser,
                    const std::string &key,
                    const std::string &value,
                    int &fadeIn,
                    int &fadeOut)
{
    std::string fade[2];
    if ( !ReadTuple(key, value, 2, fade) )
        return false;

    fadeIn = std::max(0, (int)parser.stol(fade[0], nullptr, 0));
    fadeOut = std::max(0, (int)parser.stol(fade[1], nullptr, 0));
    return true;
}

static bool ParseBuffParam(ScriptParser::Parser &parser,
                           const std::string &p1,
                           const std::string &p2,
                           TVehicleBuffConfig &buff)
{
    if ( !StriCmp(p1, "name") )
        buff.name = p2;
    else if ( !StriCmp(p1, "description") )
        buff.description = parser.FullLineValue();
    else if ( !StriCmp(p1, "icon") )
        buff.icon = p2;
    else if ( !StriCmp(p1, "born_owner") )
        buff.born_owner = std::max(0, ParseFactionIndex(p1, p2));
    else if ( !StriCmp(p1, "hp_multiplier") )
        buff.hp_multiplier = std::clamp(ParseSignedPitchPercent(p2), 0.1f, 4.0f);
    else if ( !StriCmp(p1, "shield_multiplier") )
        buff.shield_multiplier = std::clamp(ParseSignedPitchPercent(p2), 0.1f, 4.0f);
    else if ( !StriCmp(p1, "force_multiplier") )
        buff.force_multiplier = std::clamp(ParseSignedPitchPercent(p2), 0.1f, 4.0f);
    else if ( !StriCmp(p1, "shot_time_multiplier") )
        buff.shot_time_multiplier = std::clamp(ParseSignedPitchPercent(p2), 0.1f, 4.0f);
    else if ( !StriCmp(p1, "dodge_chance") )
        buff.dodge_chance = ParseNormalizedOrPercent(p2);
    else if ( !StriCmp(p1, "invisible") )
        buff.invisible = StrGetBool(p2);
    else if ( !StriCmp(p1, "invisible_reveal_vp") )
    {
        const long vp = parser.stol(p2, nullptr, 0);
        buff.invisible_reveal_vp = vp > 0 && vp <= std::numeric_limits<int16_t>::max()
            ? (int16_t)vp
            : 0;
    }
    else if ( !StriCmp(p1, "invisible_reveal_3ds") )
        buff.invisible_reveal_3ds = p2;
    else if ( !StriCmp(p1, "invisible_reveal_base") )
        buff.invisible_reveal_base = p2;
    else if ( !StriCmp(p1, "invulnerable") )
        buff.invulnerable = StrGetBool(p2);
    else if ( !StriCmp(p1, "stacks") )
    {
        // Buff stacks are Deflect charges: each blocked round or blast spends one.
        const long value = parser.stol(p2, nullptr, 0);
        buff.deflect_charges = value > 0 ? (int)std::min<long>(value, 99) : 0;
    }
    else if ( !StriCmp(p1, "stacks_recharge_time") )
    {
        const long value = parser.stol(p2, nullptr, 0);
        buff.stacks_recharge_time = value > 0 ? (int)std::min<long>(value, 600000) : 0;
    }
    else if ( !StriCmp(p1, "deflect_to_enemy") )
        buff.deflect_to_enemy = StrGetBool(p2);
    else if ( !StriCmp(p1, "deflect_weapon") )
    {
        const long value = parser.stol(p2, nullptr, 0);
        buff.deflect_weapon = value > 0 ? (int)std::min<long>(value, std::numeric_limits<int>::max()) : 0;
    }
    else if ( !StriCmp(p1, "deflect_max_energy") )
    {
        const long value = parser.stol(p2, nullptr, 0);
        buff.deflect_max_energy = value > 0
            ? (int)std::min<long>(value, std::numeric_limits<int>::max())
            : 0;
    }
    else if ( !StriCmp(p1, "deflect_end_energy_reduction") )
    {
        TAuthoredScalar value;
        buff.deflect_end_energy_reduction = 0.0f;

        if ( ParseAuthoredScalar(p2, value) && value.percent && value.value >= 0.0f )
            buff.deflect_end_energy_reduction = std::min(value.value, 100.0f) / 100.0f;
        else
            ypa_log_out("WARNING: deflect_end_energy_reduction='%s' is invalid; expected an explicit percentage in range 0%%-100%%. Using 0%%.\n",
                        p2.c_str());
    }
    else if ( !StriCmp(p1, "deflect_vp") )
    {
        const long vp = parser.stol(p2, nullptr, 0);
        buff.deflect_vp = vp > 0 && vp <= std::numeric_limits<int16_t>::max()
            ? (int16_t)vp
            : 0;
    }
    else if ( !StriCmp(p1, "deflect_3ds") )
        buff.deflect_3ds = p2;
    else if ( !StriCmp(p1, "deflect_base") )
        buff.deflect_base = p2;
    else if ( !StriCmp(p1, "glow_intensity") )
    {
        const float value = parser.stof(p2, nullptr);
        buff.glow_intensity = std::isfinite(value)
            ? std::max(0.0f, std::min(value, 1.0f))
            : 0.0f;
    }
    else if ( ParseTintParam(parser, "glow_tint", p1, p2, buff.glow_tint, true) )
        return true;
    else if ( !StriCmp(p1, "glow_pulse_seconds") )
    {
        const float value = parser.stof(p2, nullptr);
        buff.glow_pulse_seconds = std::isfinite(value) && value > 0.0f
            ? std::min(value, 60.0f)
            : 0.0f;
    }
    else
        return false;

    return true;
}

static bool ParseDebuffParam(ScriptParser::Parser &parser,
                             const std::string &p1,
                             const std::string &p2,
                             TWeaponDebuffConfig &debuff)
{
    if ( !StriCmp(p1, "allow_on_host_station") )
        debuff.allow_on_host_station = StrGetBool(p2);
    else if ( !StriCmp(p1, "allow_on_children") )
        debuff.allow_on_children = StrGetBool(p2);
    else if ( !StriCmp(p1, "stacks") )
    {
        // Debuff stacks: maximum layers of this profile on one unit.
        const long value = parser.stol(p2, nullptr, 0);
        debuff.stack_max = value >= 1 && value <= 99 ? (int)value : 0;
    }
    else if ( !StriCmp(p1, "name") )
        debuff.name = p2;
    else if ( !StriCmp(p1, "description") )
        debuff.description = parser.FullLineValue();
    else if ( !StriCmp(p1, "energy") )
        ParseAbsoluteOrPercent(p2, debuff.energy, 100.0f);
    else if ( !StriCmp(p1, "energy_per_second") )
        ParseAbsoluteOrPercent(p2, debuff.energy_per_second, 100.0f);
    else if ( !StriCmp(p1, "mindcontrol") )
        debuff.mindcontrol = StrGetBool(p2);
    else if ( !StriCmp(p1, "tick_time") )
    {
        int tickTime = parser.stol(p2, nullptr, 0);
        debuff.tick_time = tickTime > 0 ? tickTime : 1000;
        debuff.has_tick_time = true;
    }
    else if ( !StriCmp(p1, "duration") )
    {
        int duration = parser.stol(p2, nullptr, 0);
        debuff.duration = duration > 0 ? duration : 0;
    }
    else if ( !StriCmp(p1, "stun") )
        debuff.stun = StrGetBool(p2);
    else if ( !StriCmp(p1, "stun_motion_level") )
        debuff.stun_motion_level = ParseNormalizedOrPercent(p2);
    else if ( !StriCmp(p1, "stun_unit_fire") )
        debuff.stun_unit_fire = StrGetBool(p2);
    else if ( !StriCmp(p1, "force_malus") )
        debuff.force_malus = ParseMalusPercent(p2);
    else if ( !StriCmp(p1, "maxrot_malus") )
        debuff.maxrot_malus = ParseMalusPercent(p2);
    else if ( !StriCmp(p1, "shield_malus") )
        debuff.shield_malus = ParseMalusPercent(p2);
    else if ( !StriCmp(p1, "mgun_shot_time_malus") )
        debuff.mgun_shot_time_malus = ParseMalusPercent(p2);
    else if ( !StriCmp(p1, "shot_time_malus") )
        debuff.shot_time_malus = ParseMalusPercent(p2);
    else if ( !StriCmp(p1, "damage_malus") )
        debuff.damage_malus = ParseMalusPercent(p2);
    else if ( !StriCmp(p1, "regen_malus") )
        debuff.regen_malus = ParseMalusPercent(p2);
    else if ( !StriCmp(p1, "snd_pitch_malus") )
        debuff.snd_pitch_multiplier = ParseSignedPitchPercent(p2);
    else if ( ParseTintParam(parser, "target_tint", p1, p2,
                             debuff.target_tint, true) )
        return true;
    else if ( !StriCmp(p1, "vp") )
    {
        if ( !ParseSmartVPList(p2, debuff.vps) )
            debuff.vps.clear();
    }
    else if ( !StriCmp(p1, "3ds") )
        debuff.mesh3ds = p2;
    else if ( !StriCmp(p1, "base") )
        debuff.meshBase = p2;
    else if ( !StriCmp(p1, "scale") )
        debuff.visual_scale = ParseVPScaleValue(parser, p2);
    else if ( ParseTintParam(parser, "tint", p1, p2, debuff.tint) )
        return true;
    else if ( !StriCmp(p1, "random_max_offset") )
        ParseAbsoluteOrPercent(p2, debuff.random_max_offset, 100.0f);
    else if ( ParseTintParam(parser, "vp_trail_tint", p1, p2,
                             debuff.vp_trail_tint) )
    {
        debuff.has_vp_trail_tint = true;
        return true;
    }
    else if ( !StriCmp(p1, "icon") )
        debuff.icon = p2;
    else if ( ParseDeathSpawnParam(parser, p1, p2, debuff.death_spawn) )
        return true;
    else if ( !StriCmp(p1, "snd_sample") )
        debuff.tick_snd.MainSample.Name = p2;
    else if ( !StriCmp(p1, "snd_pitch") )
        ParseSoundPitchRange(p2, debuff.tick_snd);
    else if ( !StriCmp(p1, "snd_volume") )
        debuff.tick_snd.volume = parser.stol(p2, nullptr, 0);
    else if ( !StriCmp(p1, "snd_fade_inout") )
        ParseFadeInOut(parser, p1, p2, debuff.tick_snd.fade_in, debuff.tick_snd.fade_out);
    else if ( !StriCmp(p1, "pal_fade_inout") )
        ParseFadeInOut(parser, p1, p2, debuff.tick_snd.sndPrm.fade_in, debuff.tick_snd.sndPrm.fade_out);
    else if ( !StriCmp(p1, "shk_fade_inout") )
        ParseFadeInOut(parser, p1, p2, debuff.tick_snd.sndPrm_shk.fade_in, debuff.tick_snd.sndPrm_shk.fade_out);
    else if ( !StriCmp(p1, "pal_slot") )
        debuff.tick_snd.sndPrm.slot = parser.stol(p2, nullptr, 0);
    else if ( !StriCmp(p1, "pal_mag0") )
        debuff.tick_snd.sndPrm.mag0 = parser.stof(p2, nullptr);
    else if ( !StriCmp(p1, "pal_mag1") )
        debuff.tick_snd.sndPrm.mag1 = parser.stof(p2, nullptr);
    else if ( !StriCmp(p1, "pal_time") )
        debuff.tick_snd.sndPrm.time = parser.stol(p2, nullptr, 0);
    else if ( !StriCmp(p1, "shk_slot") )
        debuff.tick_snd.sndPrm_shk.ApplyLegacySlot(parser.stol(p2, nullptr, 0));
    else if ( !StriCmp(p1, "shk_mag0") )
        debuff.tick_snd.sndPrm_shk.mag0 = parser.stof(p2, nullptr);
    else if ( !StriCmp(p1, "shk_mag1") )
        debuff.tick_snd.sndPrm_shk.mag1 = parser.stof(p2, nullptr);
    else if ( !StriCmp(p1, "shk_time") )
        debuff.tick_snd.sndPrm_shk.time = parser.stol(p2, nullptr, 0);
    else if ( !StriCmp(p1, "shk_mute") )
        debuff.tick_snd.sndPrm_shk.mute = parser.stof(p2, nullptr);
    else
        return false;

    return true;
}

bool BuffProfileParser::IsScope(ScriptParser::Parser &parser,
                                const std::string &word,
                                const std::string &opt)
{
    if ( StriCmp(word, "new_buff") )
        return false;

    _profile = nullptr;
    _profileID = -1;

    if ( opt.empty() )
    {
        ypa_log_out("WARNING: new_buff requires a numeric id; profile ignored.\n");
        return true;
    }

    const long value = parser.stol(opt, nullptr, 0);
    if ( value < 0 || value > std::numeric_limits<int32_t>::max() )
    {
        ypa_log_out("WARNING: new_buff id '%s' is invalid; profile ignored.\n", opt.c_str());
        return true;
    }

    _profileID = (int32_t)value;
    uint32_t revision = 1;
    auto oldProfile = _profiles.find(_profileID);
    if ( oldProfile != _profiles.end() )
    {
        revision = oldProfile->second.revision + 1;
        ypa_log_out("WARNING: new_buff %d is defined more than once; replacing the previous profile.\n", _profileID);
    }

    TVehicleBuffConfig profile;
    profile.valid = true;
    profile.profile_id = _profileID;
    profile.revision = revision;
    _profiles[_profileID] = profile;
    _profile = &_profiles[_profileID];
    return true;
}

int BuffProfileParser::Handle(ScriptParser::Parser &parser,
                              const std::string &p1,
                              const std::string &p2)
{
    if ( !StriCmp(p1, "end") )
    {
        _profile = nullptr;
        _profileID = -1;
        return ScriptParser::RESULT_SCOPE_END;
    }

    if ( !_profile )
        return ScriptParser::RESULT_OK;

    return ParseBuffParam(parser, p1, p2, *_profile)
        ? ScriptParser::RESULT_OK
        : ScriptParser::RESULT_UNKNOWN;
}

bool DebuffProfileParser::IsScope(ScriptParser::Parser &parser,
                                  const std::string &word,
                                  const std::string &opt)
{
    if ( StriCmp(word, "new_debuff") )
        return false;

    _profile = nullptr;
    _profileID = -1;

    if ( opt.empty() )
    {
        ypa_log_out("WARNING: new_debuff requires a numeric id; profile ignored.\n");
        return true;
    }

    const long value = parser.stol(opt, nullptr, 0);
    if ( value < 0 || value > std::numeric_limits<int32_t>::max() )
    {
        ypa_log_out("WARNING: new_debuff id '%s' is invalid; profile ignored.\n", opt.c_str());
        return true;
    }

    _profileID = (int32_t)value;
    uint32_t revision = 1;
    auto oldProfile = _profiles.find(_profileID);
    if ( oldProfile != _profiles.end() )
    {
        revision = oldProfile->second.revision + 1;
        ypa_log_out("WARNING: new_debuff %d is defined more than once; replacing the previous profile.\n", _profileID);
    }

    TWeaponDebuffConfig profile;
    profile.valid = true;
    profile.profile_id = _profileID;
    profile.revision = revision;
    _profiles[_profileID] = profile;
    _profile = &_profiles[_profileID];
    return true;
}

int DebuffProfileParser::Handle(ScriptParser::Parser &parser,
                                const std::string &p1,
                                const std::string &p2)
{
    if ( !StriCmp(p1, "end") )
    {
        _profile = nullptr;
        _profileID = -1;
        return ScriptParser::RESULT_SCOPE_END;
    }

    if ( !_profile )
        return ScriptParser::RESULT_OK;

    return ParseDebuffParam(parser, p1, p2, *_profile)
        ? ScriptParser::RESULT_OK
        : ScriptParser::RESULT_UNKNOWN;
}

bool ParseVPSpinParam(ScriptParser::Parser &parser,
                      const std::string &prefix,
                      const std::string &p1,
                      const std::string &p2,
                      vec3d &spin)
{
    const std::string keyPrefix = prefix.empty() ? std::string() : prefix + "_";

    if ( StriCmp(p1, keyPrefix + "spin_xyz") )
        return false;

    std::string axis[3];
    if ( ReadTuple(p1, p2, 3, axis) )
    {
        spin.x = Spin::ClampStrength(parser.stof(axis[0], nullptr));
        spin.y = Spin::ClampStrength(parser.stof(axis[1], nullptr));
        spin.z = Spin::ClampStrength(parser.stof(axis[2], nullptr));
    }
    return true;
}

float ParseBuildingTime(const std::string &value)
{
    // Unlike Parser::stof, malformed optional data must not open a modal dialog.
    char *end = nullptr;
    errno = 0;
    const float seconds = std::strtof(value.c_str(), &end);
    if (end == value.c_str() || end != value.c_str() + value.size() ||
        errno == ERANGE || !std::isfinite(seconds) || seconds < 0.0f || seconds > 100.0f)
        return -1.0f;
    return seconds;
}

float ParseFiniteFloatOrFallback(ScriptParser::Parser &parser,
                                 const std::string &value,
                                 float fallback)
{
    size_t parsed = 0;
    float result = parser.stof(value, &parsed);
    if ( parsed != value.size() || !std::isfinite(result) )
        return fallback;

    return result;
}

bool ParseVPRotationParam(ScriptParser::Parser &parser,
                          const std::string &prefix,
                          const std::string &p1,
                          const std::string &p2,
                          vec3d &rotation)
{
    const std::string keyPrefix = prefix.empty() ? std::string() : prefix + "_";

    if ( StriCmp(p1, keyPrefix + "orientation_xyz") )
        return false;

    std::string axis[3];
    if ( ReadTuple(p1, p2, 3, axis) )
    {
        rotation.x = ParseFiniteFloatOrFallback(parser, axis[0], 0.0f);
        rotation.y = ParseFiniteFloatOrFallback(parser, axis[1], 0.0f);
        rotation.z = ParseFiniteFloatOrFallback(parser, axis[2], 0.0f);
    }
    return true;
}

bool ParseExternalVisualParam(const std::string &p1,
                              const std::string &p2,
                              const std::string &prefix,
                              World::TExternalVisualSet &visuals)
{
    if ( !StriCmp(p1, prefix + "_normal") )
        visuals.normal = p2;
    else if ( !StriCmp(p1, prefix + "_fire") )
        visuals.fire = p2;
    else if ( !StriCmp(p1, prefix + "_megadeth") )
        visuals.megadeth = p2;
    else if ( !StriCmp(p1, prefix + "_wait") )
        visuals.wait = p2;
    else if ( !StriCmp(p1, prefix + "_dead") )
        visuals.dead = p2;
    else if ( !StriCmp(p1, prefix + "_genesis") )
        visuals.genesis = p2;
    else
        return false;

    return true;
}

bool ParseScriptIntRange(const std::string &value, int &minValue, int &maxValue)
{
    return World::ParseIntRangeValue(value, minValue, maxValue);
}

bool ParseScriptFloatRange(const std::string &value, float &minValue, float &maxValue)
{
    return World::ParseFloatRangeValue(value, minValue, maxValue);
}

bool ParseNumWeaponsRange(const std::string &value,
                          int &minCount,
                          int &maxCount)
{
    if ( !ParseScriptIntRange(value, minCount, maxCount) )
        return false;

    // Preserve the vanilla-compatible fixed zero value. Mixed zero ranges are
    // rejected instead of giving zero two different meanings inside one roll.
    if ( minCount == 0 && maxCount == 0 )
        return true;

    return minCount >= 1 && maxCount <= 255;
}

bool ParseMimicEnergyCostRange(const std::string &value,
                               int &minCost,
                               int &maxCost)
{
    if ( !ParseScriptIntRange(value, minCost, maxCost) )
        return false;

    if ( minCost == 0 && maxCost == 0 )
        return true;
    if ( minCost <= 0 || maxCost <= 0 )
        return false;

    return true;
}

// OpenNeoUA custom: parse "*_tint = R_G_B_A" (each component 0..255).
// Alpha is optional and defaults to 255. Out-of-range values are clamped.
// RGB is stored as a normalized target hue; alpha remains multiplicative.
// Neutral white/opaque default = no change.
bool ParseTintParam(ScriptParser::Parser &parser,
                    const std::string &paramName,
                    const std::string &p1,
                    const std::string &p2,
                    TVisualTint &tint,
                    bool invalidFallsBackToNeutral)
{
    if ( StriCmp(p1, paramName) )
        return false;

    std::vector<std::string> parts = Stok::Split(p2, "|");

    long comp[4] = {255, 255, 255, 255};

    if ( invalidFallsBackToNeutral )
    {
        bool valid = parts.size() == 3 || parts.size() == 4;
        for (size_t i = 0; valid && i < parts.size(); i++)
        {
            const std::string &part = parts[i];
            size_t digit = 0;
            bool negative = false;
            if ( !part.empty() && (part[0] == '+' || part[0] == '-') )
            {
                negative = part[0] == '-';
                digit = 1;
            }

            if ( digit >= part.size() )
            {
                valid = false;
                break;
            }

            long value = 0;
            for (; digit < part.size(); digit++)
            {
                if ( part[digit] < '0' || part[digit] > '9' )
                {
                    valid = false;
                    break;
                }

                // Values outside 0..255 are clamped below. Saturating here avoids
                // integer overflow and parser error popups for absurdly long input.
                if ( value <= 255 )
                    value = value * 10 + (part[digit] - '0');
            }

            comp[i] = negative ? -value : value;
        }

        if ( !valid )
        {
            tint = TVisualTint();
            ypa_log_out("WARNING: invalid %s '%s', using neutral 255|255|255|255\n",
                        paramName.c_str(), p2.c_str());
            return true;
        }
    }
    else
    {
        for (size_t i = 0; i < parts.size() && i < 4; i++)
            comp[i] = parser.stol(parts[i], nullptr, 10);
    }

    auto clamp255 = [](long v) -> float
    {
        if ( v < 0 )
            v = 0;
        if ( v > 255 )
            v = 255;
        return (float)v / 255.0f;
    };

    tint.r = clamp255(comp[0]);
    tint.g = clamp255(comp[1]);
    tint.b = clamp255(comp[2]);
    tint.a = clamp255(comp[3]);
    return true;
}

float ParseBoundedPositiveFiniteOrZero(ScriptParser::Parser &parser,
                                        const std::string &value,
                                        float maximum)
{
    size_t parsed = 0;
    const float result = parser.stof(value, &parsed);
    if ( parsed != value.size() || !std::isfinite(result) || result <= 0.0f )
        return 0.0f;

    return result > maximum ? maximum : result;
}

static double ParseBoundedFiniteOrZero(ScriptParser::Parser &parser,
                                       const std::string &value,
                                       double maximum)
{
    size_t parsed = 0;
    const double result = parser.stod(value, &parsed);
    if ( parsed != value.size() || !std::isfinite(result) )
        return 0.0;

    return std::max(-maximum, std::min(maximum, result));
}

float ParseBoundedNonNegativeFiniteOrFallback(
    ScriptParser::Parser &parser, const std::string &value,
    float maximum, float fallback)
{
    size_t parsed = 0;
    const float result = parser.stof(value, &parsed);
    if ( parsed != value.size() || !std::isfinite(result) || result < 0.0f )
        return fallback;

    return result > maximum ? maximum : result;
}

static bool ParseTracerUniformSize(ScriptParser::Parser &parser,
                                       const std::string &value,
                                       float &result)
{
    // head_size / tail_size are single scalar endpoint overrides. They control
    // the transverse X/Y section uniformly; size_z remains the sole owner of
    // longitudinal tracer length so tapering cannot introduce gaps.
    const float size = ParseBoundedNonNegativeFiniteOrFallback(
        parser, value, 100.0f, -1.0f);
    if ( size < 0.0f )
        return false;

    result = size;
    return true;
}

bool ParseTracerParam(ScriptParser::Parser &parser,
                            const std::string &p1,
                            const std::string &p2,
                            World::TWeaponTracerConfig &config,
                            const std::string &prefix)
{
    if ( !StriCmp(p1.substr(0, prefix.size()), prefix) )
        config.enabled = true;

    const auto key = [&prefix](const char *suffix)
    {
        return prefix + suffix;
    };

    if ( ParseTintParam(parser, key("tint"), p1, p2, config.tint, true) )
        return true;

    if ( !StriCmp(p1, key("size_xyz")) )
    {
        std::string size[3];
        if ( ReadTuple(p1, p2, 3, size) )
        {
            config.size_x = ParseBoundedPositiveFiniteOrZero(parser, size[0], 100.0f);
            // A malformed Y inherits X.
            const float sizeY = ParseBoundedNonNegativeFiniteOrFallback(
                parser, size[1], 100.0f, -1.0f);
            config.has_size_y = sizeY >= 0.0f;
            config.size_y = config.has_size_y ? sizeY : 0.0f;
            config.size_z = ParseBoundedPositiveFiniteOrZero(parser, size[2], 6000.0f);
        }
        return true;
    }

    if ( !StriCmp(p1, key("pos_xyz")) )
    {
        std::string pos[3];
        if ( ReadTuple(p1, p2, 3, pos) )
        {
            config.pos.x = ParseBoundedFiniteOrZero(parser, pos[0], 6000.0);
            config.pos.y = ParseBoundedFiniteOrZero(parser, pos[1], 6000.0);
            config.pos.z = ParseBoundedFiniteOrZero(parser, pos[2], 6000.0);
        }
        return true;
    }

    if ( !StriCmp(p1, key("3ds")) )
    {
        config.path_3ds = p2;
        return true;
    }

    if ( ParseTintParam(parser, key("head_tint"), p1, p2, config.tint_head, true) )
    {
        config.has_tint_head = true;
        return true;
    }

    if ( ParseTintParam(parser, key("tail_tint"), p1, p2, config.tint_tail, true) )
    {
        config.has_tint_tail = true;
        return true;
    }

    if ( !StriCmp(p1, key("head_size")) )
    {
        float size = 0.0f;
        config.has_head_size = ParseTracerUniformSize(parser, p2, size);
        config.head_size = config.has_head_size ? size : 0.0f;
        return true;
    }

    if ( !StriCmp(p1, key("tail_size")) )
    {
        float size = 0.0f;
        config.has_tail_size = ParseTracerUniformSize(parser, p2, size);
        config.tail_size = config.has_tail_size ? size : 0.0f;
        return true;
    }

    if ( !StriCmp(p1, key("glow_rate")) )
    {
        config.glow_rate = ParseBoundedNonNegativeFiniteOrFallback(
            parser, p2, 10.0f, 0.0f);
        return true;
    }

    if ( !StriCmp(p1, key("noise_rate")) )
    {
        config.noise_rate = ParseBoundedNonNegativeFiniteOrFallback(
            parser, p2, 10.0f, 0.0f);
        return true;
    }

    if ( !StriCmp(p1, key("pulse_rate")) )
    {
        config.pulse_rate = ParseBoundedNonNegativeFiniteOrFallback(
            parser, p2, 10.0f, 0.0f);
        return true;
    }

    if ( !StriCmp(p1, key("pulse_speed")) )
    {
        config.pulse_speed = ParseBoundedNonNegativeFiniteOrFallback(
            parser, p2, 10.0f, 0.0f);
        return true;
    }

    return false;
}
}
}
