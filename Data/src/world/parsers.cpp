// Script parsers: small value helpers (numbers, ranges, percentages, clamps)
// shared by every parsers_*.cpp file. Declared in parsers_internal.h.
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

static int ParsePlayerControlBonusPercent(Common::Ini::Key &key)
{
    TAuthoredScalar parsed;
    if ( !ParseAuthoredScalar(key.Get<std::string>(), parsed) ||
         !std::isfinite(parsed.value) || parsed.value < 0.0f )
        return DefaultPlayerControlBonusPercent;

    return (int)std::lround(std::min(parsed.value, 100.0f));
}

int PlayerControlShotTimeBonusPercent()
{
    return ParsePlayerControlBonusPercent(System::IniConf::GamePlayerControlShotTimeBonus);
}

int PlayerControlSalveDelayBonusPercent()
{
    return ParsePlayerControlBonusPercent(System::IniConf::GamePlayerControlSalveDelayBonus);
}

namespace Parsers
{

int ParsePositiveIntOrZero(const std::string &value)
{
    try
    {
        size_t parsed = 0;
        long long result = std::stoll(value, &parsed, 0);
        if ( parsed != value.size() || result <= 0 ||
             result > std::numeric_limits<int>::max() )
            return 0;

        return (int)result;
    }
    catch (...)
    {
        return 0;
    }
}

void ParseSoundPitchRange(const std::string &value, TVhclSound &sound)
{
    int minPitch = 0;
    int maxPitch = 0;

    if ( !World::ParseIntRangeValue(value, minPitch, maxPitch) )
    {
        minPitch = 0;
        maxPitch = 0;
    }

    sound.SetPitchRange(minPitch, maxPitch);
}

float ParseNonNegativeIniFloatOrZero(const std::string &value)
{
    if ( value.empty() )
        return 0.0f;

    errno = 0;
    char *end = nullptr;
    const char *begin = value.c_str();
    float parsed = std::strtof(begin, &end);
    if ( end == begin || errno == ERANGE || *end != '\0' ||
         !std::isfinite(parsed) || parsed < 0.0f )
        return 0.0f;

    return parsed;
}

bool ParseAbsoluteOrPercent(const std::string &value,
                            TAbsoluteOrPercent &out,
                            float maxPercent)
{
    TAuthoredScalar parsed;
    out.Clear();
    if ( !ParseAuthoredScalar(value, parsed) || parsed.value < 0.0f )
        return false;

    if ( parsed.percent )
        parsed.value = std::min(parsed.value, maxPercent);

    out.value = parsed.value;
    out.percent = parsed.percent;
    out.defined = true;
    return true;
}

float ParseMalusPercent(const std::string &value)
{
    TAuthoredScalar parsed;
    if ( !ParseAuthoredScalar(value, parsed) || !parsed.percent ||
         parsed.value > 0.0f )
        return 0.0f;

    const float signedPercent = std::max(-100.0f, parsed.value);
    return -signedPercent / 100.0f;
}

float ParseSignedPitchPercent(const std::string &value)
{
    TAuthoredScalar parsed;
    if ( !ParseAuthoredScalar(value, parsed) || !parsed.percent )
        return 1.0f;

    const float signedPercent = std::max(-100.0f, parsed.value);
    const float multiplier = 1.0f + signedPercent / 100.0f;
    return std::isfinite(multiplier) && multiplier >= 0.0f ? multiplier : 1.0f;
}

float ParseNormalizedOrPercent(const std::string &value)
{
    TAuthoredScalar parsed;
    if ( !ParseAuthoredScalar(value, parsed) )
        return 0.0f;

    if ( parsed.percent )
        return std::max(0.0f, std::min(parsed.value, 100.0f)) / 100.0f;

    return std::max(0.0f, std::min(parsed.value, 1.0f));
}

int ParseFactionIndex(const std::string &key, const std::string &value)
{
    int32_t faction = -1;
    if ( StrParseInt32(value, &faction) && faction >= 0 && faction < 8 )
        return faction;

    ypa_log_out("WARNING: %s ignored invalid faction '%s'; expected 0-7.\n", key.c_str(), value.c_str());
    return -1;
}

bool ParseSmartVPList(const std::string &value, std::vector<int16_t> &out)
{
    return ParsePositiveInt16ListValue(value, out);
}

float Clamp01(float value)
{
    if ( value < 0.0f )
        return 0.0f;

    if ( value > 1.0f )
        return 1.0f;

    return value;
}

float NonNegativeFiniteOrZero(float value)
{
    return std::isfinite(value) && value > 0.0f ? value : 0.0f;
}

bool ParseDeathSpawnParam(ScriptParser::Parser &parser,
                          const std::string &p1,
                          const std::string &p2,
                          TDeathSpawnConfig &out)
{
    if ( !StriCmp(p1, "at_death_spawn_vehicle") )
    {
        // "18" or "18|21": invalid or non-positive entries are skipped; repeating an id raises its odds.
        out.vehicles.clear();
        size_t start = 0;
        while ( start <= p2.size() )
        {
            size_t end = p2.find('|', start);
            if ( end == std::string::npos )
                end = p2.size();

            const long vehicleId = parser.stol(p2.substr(start, end - start), nullptr, 0);
            if ( vehicleId > 0 && vehicleId <= std::numeric_limits<int16_t>::max() )
                out.vehicles.push_back((int16_t)vehicleId);

            start = end + 1;
        }
    }
    else if ( !StriCmp(p1, "at_death_spawn_count") )
        out.count = std::max(1, std::min((int)parser.stol(p2, nullptr, 0), 8));
    else if ( !StriCmp(p1, "at_death_spawn_random_pos") )
        out.random_pos = NonNegativeFiniteOrZero(parser.stof(p2, nullptr));
    else if ( !StriCmp(p1, "at_death_spawn_instant") )
        out.instant = StrGetBool(p2);
    else if ( !StriCmp(p1, "at_death_spawn_immunity_time") )
        out.immunity_time = std::max(0, (int)parser.stol(p2, nullptr, 0));
    else if ( !StriCmp(p1, "at_death_spawn_units_eject_force") )
        out.eject_force = ClampPushIntensity(parser.stof(p2, nullptr));
    else
        return false;

    return true;
}

int NonNegativeFiniteMilliseconds(ScriptParser::Parser &parser,
                                  const std::string &value)
{
    double milliseconds = parser.stod(value, nullptr);
    if ( !std::isfinite(milliseconds) || milliseconds <= 0.0 )
        return 0;

    const double maximum = (double)std::numeric_limits<int>::max();
    if ( milliseconds >= maximum )
        return std::numeric_limits<int>::max();

    return (int)std::lround(milliseconds);
}

float ClampRecoilMultiplier(float value)
{
    if ( !(value >= 0.0f) )
        return 0.0f;

    if ( value > 10.0f )
        return 10.0f;

    return value;
}

float ClampProjectileVisualMotionRadius(float value)
{
    if ( !std::isfinite(value) || value <= 0.0f )
        return 0.0f;

    // Lateral visual radius in model/world units. The upper bound still permits
    // intentionally extreme motion while preventing malformed scripts from throwing
    // the VP arbitrarily far from its physical collision path.
    return std::min(value, 1000.0f);
}

void InitSoundFXDefaults(World::TVhclSound &snd, int defaultVolume)
{
    snd.volume = defaultVolume;
    snd.sndPrm.mag0 = 1.0;
    snd.sndPrm.time = 1000;
    snd.sndPrm_shk.mag0 = 0.0;
    snd.sndPrm_shk.time = 1000;
    snd.sndPrm_shk.mute = 0.02;
    snd.sndPrm_shk.pos.x = 0.2;
    snd.sndPrm_shk.pos.y = 0.2;
    snd.sndPrm_shk.pos.z = 0.2;
}

int ClampSectorPower(int power)
{
    if ( power < 0 )
        return 0;

    if ( power > 255 )
        return 255;

    return power;
}

bool IsUsableScriptText(const std::string &text)
{
    for (unsigned char ch : text)
    {
        if ( ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n' )
            return true;
    }

    return false;
}

void ParseFactionMaskBit(const std::string &key, const std::string &value, uint8_t &mask, bool enable)
{
    const int faction = ParseFactionIndex(key, value);
    if ( faction < 0 )
        return;

    if ( enable )
        mask |= 1 << faction;
    else
        mask &= ~(1 << faction);
}

std::string UnderscoresToSpaces(const std::string &value)
{
    std::string out = value;
    std::replace(out.begin(), out.end(), '_', ' ');
    return out;
}

void ParseProductionCost(ScriptParser::Parser &parser, const std::string &value, int &cost, bool &defined)
{
    const long parsed = parser.stol(value, nullptr, 0);
    cost = parsed > 0 ? (int)parsed : 0;
    defined = parsed >= 0;
}

void ParseUpgradeCost(ScriptParser::Parser &parser, int64_t &cost, bool &defined)
{
    defined = Workshop::ParseCost(parser.FullLineValue(), &cost);
    if ( !defined )
        cost = -1;
}

void ParseDefinedFloat(ScriptParser::Parser &parser, const std::string &value, float &out, bool &defined)
{
    out = parser.stof(value, nullptr);
    defined = true;
}

void LoadWireframe(NC_STACK_skeleton *&wireframe, const std::string &name)
{
    if ( wireframe )
        wireframe->Delete();

    wireframe = Nucleus::CInit<NC_STACK_sklt>({{NC_STACK_rsrc::RSRC_ATT_NAME, std::string(name)}});
}

int32_t ParseInt32IdOrMinusOne(ScriptParser::Parser &parser, const std::string &value)
{
    const long parsed = parser.stol(value, nullptr, 0);
    return parsed >= 0 && parsed <= std::numeric_limits<int32_t>::max() ? (int32_t)parsed : -1;
}

int ParseStolPositiveOrZero(ScriptParser::Parser &parser, const std::string &value)
{
    const int parsed = parser.stol(value, nullptr, 0);
    return parsed > 0 ? parsed : 0;
}

float ParseStofPositiveOrZero(ScriptParser::Parser &parser, const std::string &value)
{
    const float parsed = parser.stof(value, nullptr);
    return parsed > 0.0 ? parsed : 0.0;
}

bool ParseDestFX(ScriptParser::Parser &parser, const std::string &value, std::vector<DestFX> &out)
{
    // Vanilla key: "_" stays valid, "|" is the OpenNeoUA separator.
    Stok stok(value, " _|");
    std::string fx_type, pp1, pp2, pp3, pp4;
    if ( !(stok.GetNext(&fx_type) && stok.GetNext(&pp1) && stok.GetNext(&pp2)
           && stok.GetNext(&pp3) && stok.GetNext(&pp4)) )
        return false;

    out.emplace_back();
    DestFX &dfx = out.back();
    dfx.Type = DestFX::ParseTypeName(fx_type);
    if ( dfx.Type == DestFX::FX_NONE )
        return false;

    dfx.ModelID = parser.stol(pp1, nullptr, 0);
    dfx.Pos.x = parser.stof(pp2, nullptr);
    dfx.Pos.y = parser.stof(pp3, nullptr);
    dfx.Pos.z = parser.stof(pp4, nullptr);

    std::string pp5;
    if ( stok.GetNext(&pp5) )
        dfx.Accel = parser.stol(pp5, nullptr, 0) != 0;

    return true;
}

}
}
