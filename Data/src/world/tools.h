// World helpers: absolute/percent values, ranges and tolerant script value readers.
#ifndef WORLD_TOOLS_H
#define WORLD_TOOLS_H

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "common/common.h"
#include "common/plane.h"
#include "common/vectors.h"
#include "common/matrix.h"
#include "nucleus/bitmap.h"
#include "consts.h"

namespace World {

// Shared authored scalar syntax used by modern OpenNeoUA parameters:
//   2000  -> absolute value
//   5%    -> percentage value
//   +20%  -> positive percentage adjustment
//   -20%  -> negative percentage adjustment
// The parser is deliberately strict and does not assign semantics beyond
// identifying whether the author supplied a percent sign. Callers keep their
// own range/default/fallback rules.
struct TAuthoredScalar
{
    float value = 0.0f;
    bool percent = false;
};

inline bool ParseAuthoredScalar(const std::string &text, TAuthoredScalar &out)
{
    if ( text.empty() )
        return false;

    const char *begin = text.c_str();
    while ( *begin == ' ' || *begin == '\t' || *begin == '\r' || *begin == '\n' )
        ++begin;
    if ( !*begin )
        return false;

    errno = 0;
    char *end = nullptr;
    float parsed = std::strtof(begin, &end);
    if ( end == begin || errno == ERANGE || !std::isfinite(parsed) )
        return false;

    while ( *end == ' ' || *end == '\t' || *end == '\r' || *end == '\n' )
        ++end;

    bool isPercent = false;
    if ( *end == '%' )
    {
        isPercent = true;
        ++end;
        while ( *end == ' ' || *end == '\t' || *end == '\r' || *end == '\n' )
            ++end;
    }

    if ( *end != '\0' )
        return false;

    out.value = parsed;
    out.percent = isPercent;
    return true;
}

// Shared int16 list parser for VP-style parameters such as "123|456|789".
// Callers choose whether zero is valid; negative and malformed entries are
// always rejected. maxItems <= 0 means no explicit limit.
inline bool ParseInt16ListValue(const std::string &text,
                                std::vector<int16_t> &out,
                                bool allowZero,
                                int maxItems = 0)
{
    out.clear();
    if ( text.empty() )
        return false;

    size_t start = 0;
    while ( start <= text.size() )
    {
        const size_t separator = text.find('|', start);
        const size_t end = separator == std::string::npos ? text.size() : separator;
        const std::string part = text.substr(start, end - start);
        if ( part.empty() )
        {
            out.clear();
            return false;
        }

        errno = 0;
        char *parseEnd = nullptr;
        const long value = std::strtol(part.c_str(), &parseEnd, 0);
        if ( parseEnd == part.c_str() || errno == ERANGE || *parseEnd != '\0' ||
             value < (allowZero ? 0 : 1) ||
             value > std::numeric_limits<int16_t>::max() )
        {
            out.clear();
            return false;
        }

        out.push_back((int16_t)value);
        if ( maxItems > 0 && (int)out.size() > maxItems )
        {
            out.clear();
            return false;
        }

        if ( separator == std::string::npos )
            break;
        start = separator + 1;
    }

    return !out.empty();
}

// Smart list syntax shared by VP-style parameters: "123|456|789". A single
// positive integer is also valid. Zero/negative/invalid entries are rejected
// instead of silently creating holes.
inline bool ParsePositiveInt16ListValue(const std::string &text,
                                        std::vector<int16_t> &out,
                                        int maxItems = 0)
{
    return ParseInt16ListValue(text, out, false, maxItems);
}

// Variant used by optional VP fields where 0 keeps its existing "disabled"
// meaning while still allowing an authored list.
inline bool ParseNonNegativeInt16ListValue(const std::string &text,
                                           std::vector<int16_t> &out,
                                           int maxItems = 0)
{
    return ParseInt16ListValue(text, out, true, maxItems);
}

// OpenNeoUA range syntax shared by script/config parameters authored as either
// a fixed "value" or an inclusive "min~max" range. The generic tokenizer is
// intentionally untouched; only callers that opt in get this syntax. Reversed
// endpoints are normalized automatically.
inline bool ParseIntRangeValue(const std::string &value, int &minValue, int &maxValue)
{
    auto parsePart = [](const std::string &part, int &out) -> bool
    {
        if ( part.empty() )
            return false;

        errno = 0;
        char *end = nullptr;
        const char *begin = part.c_str();
        long long parsed = std::strtoll(begin, &end, 0);
        if ( end == begin || errno == ERANGE || *end != '\0' ||
             parsed < std::numeric_limits<int>::min() ||
             parsed > std::numeric_limits<int>::max() )
            return false;

        out = (int)parsed;
        return true;
    };

    const size_t separator = value.find('~');
    if ( separator == std::string::npos )
    {
        int fixed = 0;
        if ( !parsePart(value, fixed) )
            return false;
        minValue = fixed;
        maxValue = fixed;
        return true;
    }

    if ( value.find('~', separator + 1) != std::string::npos )
        return false;

    int first = 0;
    int second = 0;
    if ( !parsePart(value.substr(0, separator), first) ||
         !parsePart(value.substr(separator + 1), second) )
        return false;

    minValue = std::min(first, second);
    maxValue = std::max(first, second);
    return true;
}

// Positive bounded specialization for authored count ranges. It deliberately
// delegates syntax and reversed-endpoint handling to ParseIntRangeValue().
inline bool ParsePositiveIntRangeValue(const std::string &value,
                                       int maxAllowed,
                                       int &minValue,
                                       int &maxValue)
{
    int parsedMin = 0;
    int parsedMax = 0;
    if ( maxAllowed <= 0 ||
         !ParseIntRangeValue(value, parsedMin, parsedMax) ||
         parsedMin <= 0 || parsedMax <= 0 )
    {
        minValue = 0;
        maxValue = 0;
        return false;
    }

    minValue = std::min(parsedMin, maxAllowed);
    maxValue = std::min(parsedMax, maxAllowed);
    return true;
}

// Float counterpart of ParseIntRangeValue(): fixed "value" or "min~max".
inline bool ParseFloatRangeValue(const std::string &value,
                                 float &minValue,
                                 float &maxValue)
{
    auto parsePart = [](const std::string &part, float &out) -> bool
    {
        if ( part.empty() )
            return false;

        errno = 0;
        char *end = nullptr;
        const char *begin = part.c_str();
        float parsed = std::strtof(begin, &end);
        if ( end == begin || errno == ERANGE || *end != '\0' || !std::isfinite(parsed) )
            return false;

        out = parsed;
        return true;
    };

    const size_t separator = value.find('~');
    if ( separator == std::string::npos )
    {
        float fixed = 0.0f;
        if ( !parsePart(value, fixed) )
            return false;
        minValue = fixed;
        maxValue = fixed;
        return true;
    }

    if ( value.find('~', separator + 1) != std::string::npos )
        return false;

    float first = 0.0f;
    float second = 0.0f;
    if ( !parsePart(value.substr(0, separator), first) ||
         !parsePart(value.substr(separator + 1), second) )
        return false;

    minValue = std::min(first, second);
    maxValue = std::max(first, second);
    return true;
}

// Splits a "min~max" range into its two text parts, for callers that parse each
// end with their own rules. Exactly one "~" with both ends present is required.
inline bool SplitRangeValue(const std::string &value, std::string *parts)
{
    if ( !parts )
        return false;

    const size_t separator = value.find('~');
    if ( separator == std::string::npos || separator == 0 ||
         separator + 1 >= value.size() || value.find('~', separator + 1) != std::string::npos )
        return false;

    parts[0] = value.substr(0, separator);
    parts[1] = value.substr(separator + 1);
    return true;
}

// Compact tuple syntax shared by the OpenNeoUA multi-value parameters
// (spin_xyz = x|y|z, fade_inout = in|out, ...).
// The text must hold exactly `count` non-empty parts separated by "|".
// Callers parse every part with their own rules, so the clamps and fallbacks
// of the former single-value parameters stay identical.
inline bool SplitTupleValue(const std::string &value, size_t count, std::string *parts)
{
    if ( count == 0 || !parts )
        return false;

    size_t start = 0;
    for (size_t i = 0; i < count; i++)
    {
        const bool last = i + 1 == count;
        const size_t separator = value.find('|', start);
        if ( last ? separator != std::string::npos : separator == std::string::npos )
            return false;

        parts[i] = value.substr(start, separator == std::string::npos ? std::string::npos : separator - start);
        if ( parts[i].empty() )
            return false;

        start = separator + 1;
    }

    return true;
}

// Shared inclusive integer roll for authored value/min~max ranges. Keeping the
// calculation here prevents each runtime feature from growing its own subtly
// different rand() endpoint handling.
inline int RandomIntRangeInclusive(int minValue, int maxValue)
{
    if ( maxValue < minValue )
        std::swap(minValue, maxValue);

    if ( minValue == maxValue )
        return minValue;

    const double randomPart = (double)rand() / ((double)RAND_MAX + 1.0);
    const int64_t range = (int64_t)maxValue - minValue;
    return minValue + (int)((range + 1) * randomPart);
}

// Shared inclusive double roll for authored value/min~max ranges. Fixed values
// return directly, so effects without an authored range never consume the
// shared rand() stream.
inline double RandomFloatRangeInclusive(double minValue, double maxValue)
{
    if ( maxValue < minValue )
        std::swap(minValue, maxValue);

    if ( minValue == maxValue )
        return minValue;

    const double randomPart = (double)rand() / ((double)RAND_MAX + 1.0);
    return minValue + randomPart * (maxValue - minValue);
}

// Random initial orientation for FX. Disabled effects preserve the RNG stream.
inline mat3x3 RandomFXRotation(const mat3x3 &rotation, bool enabled)
{
    if ( !enabled )
        return rotation;

    constexpr double FULL_TURN = 6.28318530717958647692;
    const double x = RandomFloatRangeInclusive(0.0, FULL_TURN);
    const double y = RandomFloatRangeInclusive(0.0, FULL_TURN);
    const double z = RandomFloatRangeInclusive(0.0, FULL_TURN);
    return rotation * mat3x3::RotateX(x) * mat3x3::RotateY(y) * mat3x3::RotateZ(z);
}

// Per-axis draw for authored vec3 value/min~max ranges (Chain FX offsets).
inline vec3d RandomVec3RangeInclusive(const vec3d &minValue, const vec3d &maxValue)
{
    return vec3d(RandomFloatRangeInclusive(minValue.x, maxValue.x),
                 RandomFloatRangeInclusive(minValue.y, maxValue.y),
                 RandomFloatRangeInclusive(minValue.z, maxValue.z));
}

// Shared yaw/pitch direction used by Radial Shot and Weapon Cluster.
// Authored angle ranges are sampled uniformly. Callers may instead request the
// existing evenly-spaced full-circle distribution by supplying a valid shot
// index/count and evenlyDistributeYaw=true.
inline vec3d ResolveYawPitchDirection(bool horizontalAngleSet,
                                      float horizontalMin,
                                      float horizontalMax,
                                      bool verticalAngleSet,
                                      float verticalMin,
                                      float verticalMax,
                                      int shotIndex = 0,
                                      int totalShots = 0,
                                      bool evenlyDistributeYaw = false)
{
    if ( horizontalMax < horizontalMin )
        std::swap(horizontalMin, horizontalMax);
    if ( verticalMax < verticalMin )
        std::swap(verticalMin, verticalMax);

    double yaw = 0.0;
    double pitch = 0.0;

    if ( evenlyDistributeYaw && totalShots > 0 )
    {
        yaw = (double)horizontalMin +
              ((double)shotIndex / (double)totalShots) * 360.0;
    }
    else if ( horizontalAngleSet )
    {
        const double randomPart = (double)rand() / (double)RAND_MAX;
        yaw = (double)horizontalMin +
              randomPart * ((double)horizontalMax - horizontalMin);
    }

    if ( verticalAngleSet )
    {
        const double randomPart = (double)rand() / (double)RAND_MAX;
        pitch = (double)verticalMin +
                randomPart * ((double)verticalMax - verticalMin);
    }

    const double degreesToRadians = 0.01745329251994329577;
    const double yawRad = yaw * degreesToRadians;
    const double pitchRad = pitch * degreesToRadians;
    const double horizontal = std::cos(pitchRad);

    return vec3d(std::sin(yawRad) * horizontal,
                 std::sin(pitchRad),
                 std::cos(yawRad) * horizontal);
}

inline vec3d ApplyDirectionalSpread(const mat3x3 &rotation,
                                    const vec3d &direction,
                                    float spreadX,
                                    float spreadY)
{
    if ( spreadX <= 0.0f && spreadY <= 0.0f )
        return direction;

    vec3d aimDir = direction;
    if ( aimDir.normalise() <= 0.001f )
        return direction;

    vec3d right = rotation.AxisX();
    right -= aimDir * right.dot(aimDir);

    if ( right.normalise() <= 0.001f )
    {
        const vec3d refAxis = std::fabs(aimDir.y) < 0.99f
                                  ? vec3d::OY(1.0f)
                                  : vec3d::OX(1.0f);
        right = refAxis * aimDir;
    }

    if ( right.normalise() <= 0.001f )
        return aimDir;

    vec3d up = aimDir * right;
    if ( up.normalise() <= 0.001f )
        return aimDir;

    float randomX = 0.0f;
    float randomY = 0.0f;

    if ( spreadX > 0.0f )
        randomX = (((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f) *
                  std::tan(spreadX * 0.01745329251994329577);
    if ( spreadY > 0.0f )
        randomY = (((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f) *
                  std::tan(spreadY * 0.01745329251994329577);

    aimDir += right * randomX + up * randomY;
    if ( aimDir.normalise() > 0.001f )
        return aimDir;

    return direction;
}

// Fixed launch speed used to turn the random X/Z angle of weapon_spread_xyz on a bomb
// into a push on the ground plane. Bombs leave the carrier at only 20% of its
// speed, so an angle alone would move a hovering or slow carrier's bombs by
// almost nothing.
constexpr float BOMB_SPREAD_REFERENCE_SPEED = 20.0f;

// Adds the random ground-plane push of a bomb's weapon_spread_xyz X (left/right
// of the carrier's heading) and Z (forward/back) to its launch velocity. The
// push is horizontal on purpose: it does not depend on the carrier's pitch,
// and the Y value plays no part in it.
// Same angle scale as ApplyDirectionalSpread: tan(spread) in [-1, 1] * speed.
inline vec3d ApplyBombSpreadKick(const vec3d &velocity,
                                 const mat3x3 &rotation,
                                 float spreadX,
                                 float spreadZ)
{
    const bool useX = std::isfinite(spreadX) && spreadX > 0.0f;
    const bool useZ = std::isfinite(spreadZ) && spreadZ > 0.0f;
    if ( !useX && !useZ )
        return velocity;

    // Horizontal heading axes of the carrier. When one is degenerate (carrier
    // pointing straight up/down or rolled 90 degrees) rebuild it from the other.
    vec3d right(rotation.AxisX().x, 0.0f, rotation.AxisX().z);
    vec3d forward(rotation.AxisZ().x, 0.0f, rotation.AxisZ().z);
    const bool hasRight = right.normalise() > 0.001f;
    const bool hasForward = forward.normalise() > 0.001f;
    if ( !hasRight && !hasForward )
    {
        right = vec3d::OX(1.0f);
        forward = vec3d::OZ(1.0f);
    }
    else if ( !hasRight )
        right = vec3d(forward.z, 0.0f, -forward.x);
    else if ( !hasForward )
        forward = vec3d(right.z, 0.0f, -right.x);

    const float maxDegrees = 89.0f;
    const double degreesToRadians = 0.01745329251994329577;
    vec3d push(0.0f, 0.0f, 0.0f);
    if ( useX )
        push += right * (float)((((double)rand() / (double)RAND_MAX) * 2.0 - 1.0) *
                                std::tan(std::min(spreadX, maxDegrees) * degreesToRadians));
    if ( useZ )
        push += forward * (float)((((double)rand() / (double)RAND_MAX) * 2.0 - 1.0) *
                                  std::tan(std::min(spreadZ, maxDegrees) * degreesToRadians));

    return velocity + push * BOMB_SPREAD_REFERENCE_SPEED;
}

inline bool IsWeaponClusterTriggerDue(int triggerTime,
                                      int elapsedTime,
                                      bool impactOrDetonation)
{
    if ( triggerTime <= 0 )
        return impactOrDetonation;

    return !impactOrDetonation && elapsedTime >= triggerTime;
}

// Chooses the candidate a cluster child engages. Candidates arrive nearest first. The
// least-engaged candidates are preferred so children spread over different enemies; among
// them the one best aligned with the child's launch direction wins (fewer U-turns), then
// the lowest index. Records the pick in load. Returns -1 when there are no candidates.
inline int PickClusterChildTarget(const vec3d &origin,
                                  const vec3d &childDir,
                                  const std::vector<vec3d> &candidatePos,
                                  std::vector<int> &load)
{
    if ( candidatePos.empty() )
        return -1;

    load.resize(candidatePos.size(), 0);

    vec3d dir = childDir;
    if ( dir.normalise() <= 0.001f )
        dir = vec3d::OZ(1.0f);

    int best = -1;
    float bestAlign = -2.0f;
    for ( size_t i = 0; i < candidatePos.size(); i++ )
    {
        if ( best >= 0 && load[i] > load[best] )
            continue;

        vec3d toTarget = candidatePos[i] - origin;
        float align = toTarget.normalise() > 0.001f ? toTarget.dot(dir) : 1.0f;

        if ( best < 0 || load[i] < load[best] || align > bestAlign )
        {
            best = (int)i;
            bestAlign = align;
        }
    }

    load[best]++;
    return best;
}

// Shared optional effect envelope. Fade-in and fade-out are part of the total
// duration. If their sum exceeds the total, both are reduced proportionally so
// their authored ratio remains deterministic. Invalid/negative fade values are
// treated as zero. A non-positive total supports fade-in only (useful for
// open-ended effects); fade-out requires a real end time.
inline float ComputeTemporalEnvelope(double elapsed, double totalDuration,
                                     double fadeIn, double fadeOut)
{
    if ( !std::isfinite(elapsed) || elapsed < 0.0 )
        elapsed = 0.0;

    if ( !std::isfinite(fadeIn) || fadeIn < 0.0 )
        fadeIn = 0.0;
    if ( !std::isfinite(fadeOut) || fadeOut < 0.0 )
        fadeOut = 0.0;

    if ( !std::isfinite(totalDuration) || totalDuration <= 0.0 )
    {
        if ( fadeIn <= 0.0 )
            return 1.0f;

        double factor = elapsed / fadeIn;
        if ( factor < 0.0 )
            return 0.0f;
        if ( factor > 1.0 )
            return 1.0f;
        return (float)factor;
    }

    const double fadeSum = fadeIn + fadeOut;
    if ( fadeSum > totalDuration && fadeSum > 0.0 )
    {
        const double scale = totalDuration / fadeSum;
        fadeIn *= scale;
        fadeOut *= scale;
    }

    double factor = 1.0;
    if ( fadeIn > 0.0 && elapsed < fadeIn )
        factor = elapsed / fadeIn;

    if ( fadeOut > 0.0 )
    {
        const double fadeOutStart = totalDuration - fadeOut;
        if ( elapsed > fadeOutStart )
            factor = std::min(factor, (totalDuration - elapsed) / fadeOut);
    }

    if ( factor < 0.0 )
        return 0.0f;
    if ( factor > 1.0 )
        return 1.0f;
    return (float)factor;
}

// Single VP fade path shared by transient visual effects. Callers provide the
// effect-local timeline; ordinary materials use the factor as alpha, while
// additive LUMTRACY materials use it as RGB intensity because One/One blending
// ignores source alpha. Scale, lifetime and gameplay state remain unchanged.
inline float ComputeVPFadeEnvelope(double elapsed, double totalDuration,
                                   double fadeIn, double fadeOut)
{
    return ComputeTemporalEnvelope(elapsed, totalDuration, fadeIn, fadeOut);
}

// Shared normalized linear spatial attenuation. Optional callers keep their
// exact legacy path when radius is absent/non-positive; configured callers get
// 100% at the source and exactly zero at/after the radius.
inline float ComputeSpatialFalloff(float distance, float radius)
{
    if ( !std::isfinite(radius) || radius <= 0.0f )
        return 1.0f;
    if ( !std::isfinite(distance) || distance >= radius )
        return 0.0f;
    if ( distance <= 0.0f )
        return 1.0f;

    const float factor = 1.0f - distance / radius;
    return factor < 0.0f ? 0.0f : (factor > 1.0f ? 1.0f : factor);
}

// Smooth windowed inverse-distance falloff for game.smart_effect_falloff:
// 1.0 within refDist, physical refDist/distance decay in the middle, and a
// C1-smooth (1 - u^2)^2 window that glides to exact 0 at maxDist with no step.
inline float ComputeSmartSpatialFalloff(float distance, float refDist, float maxDist)
{
    if ( !std::isfinite(maxDist) || maxDist <= 0.0f )
        return 0.0f;
    if ( !std::isfinite(distance) || distance >= maxDist )
        return 0.0f;
    if ( distance <= 0.0f || !std::isfinite(refDist) || refDist <= 0.0f )
        return distance <= 0.0f ? 1.0f : ComputeSpatialFalloff(distance, maxDist);
    if ( distance <= refDist )
        return 1.0f;
    if ( maxDist <= refDist )
        return 0.0f;

    const float inv = refDist / distance;
    const float u = (distance - refDist) / (maxDist - refDist);
    const float w = 1.0f - u * u;
    const float factor = inv * w * w;
    return factor < 0.0f ? 0.0f : (factor > 1.0f ? 1.0f : factor);
}

// Power-to-range smart falloff curves for SHK, PAL and SND.
// Stronger effects naturally reach farther; scale (game.smart_falloff_scale)
// multiplies both reference and maximum distances uniformly.
inline float ComputeSmartEffectMaxDistance(float power, float scale,
                                           float refBase, float maxBase)
{
    if ( !std::isfinite(power) || power <= 0.0f || !std::isfinite(scale) || scale <= 0.0f )
        return 0.0f;

    const float refDist = std::max(100.0f, refBase * power) * scale;
    return std::max(refDist * 2.0f, maxBase * power * scale);
}

inline float ComputeSmartEffectFalloff(float distance, float power, float scale,
                                       float refBase, float maxBase)
{
    if ( !std::isfinite(power) || power <= 0.0f || !std::isfinite(scale) || scale <= 0.0f )
        return 0.0f;

    const float refDist = std::max(100.0f, refBase * power) * scale;
    const float maxDist = std::max(refDist * 2.0f, maxBase * power * scale);
    return ComputeSmartSpatialFalloff(distance, refDist, maxDist);
}

inline float ComputeSmartShakeFalloff(float distance, float power, float scale)
{
    return ComputeSmartEffectFalloff(distance, power, scale, 250.0f, 3000.0f);
}

// Vanilla shk_*_mute makes a shake local. In smart mode it shortens (or, below
// the 0.02 default, extends) the reach instead of dividing the magnitude.
inline float ComputeSmartShakeMuteScale(float mute)
{
    if ( !std::isfinite(mute) || mute <= 0.0f )
        return 1.0f;
    return std::min(2.0f, std::pow(0.02f / mute, 0.6f));
}

inline float ComputeSmartPalFalloff(float distance, float power, float scale)
{
    return ComputeSmartEffectFalloff(distance, power, scale, 200.0f, 2000.0f);
}

inline float ComputeSmartSoundFalloff(float distance, float volume, float scale)
{
    return ComputeSmartEffectFalloff(distance, volume / 100.0f, scale, 250.0f, 4000.0f);
}

// Looping sounds play nonstop, so with smart falloff their volume (and with it
// their reach) is capped: vanilla host stations use 1000, which would cover the
// whole map at full volume. One-shot sounds keep their full volume.
constexpr int SMART_LOOP_SOUND_MAX_VOLUME = 250;

inline int ClampSmartLoopSoundVolume(int volume)
{
    return volume > SMART_LOOP_SOUND_MAX_VOLUME ? SMART_LOOP_SOUND_MAX_VOLUME : volume;
}

// Soft-knee bus limiter for overlapping world SFX channels: leaves a single
// loud sound untouched (1.0 up to threshold) and compresses crowded mixes smoothly.
inline float ComputeSmartMixLimiterGain(float linearSum, float squareSum)
{
    if ( !std::isfinite(linearSum) || !std::isfinite(squareSum) ||
         linearSum <= 0.0f || squareSum <= 0.0f )
        return 1.0f;

    const float rms = std::sqrt(squareSum);
    const float load = 0.85f * rms + 0.15f * linearSum;
    constexpr float threshold = 2.5f;
    if ( load <= threshold )
        return 1.0f;

    const float excess = load - threshold;
    const float targetOut = threshold + std::tanh(excess * 0.35f) * 1.5f;
    const float gain = targetOut / load;
    return gain < 0.5f ? 0.5f : (gain > 1.0f ? 1.0f : gain);
}

// Asymmetric attack/release smoothing so mix gain changes never click or pump.
inline float SmoothMixGain(float currentGain, float targetGain, float dtSec,
                           float attackSec = 0.025f, float releaseSec = 0.300f)
{
    if ( !std::isfinite(currentGain) )
        currentGain = 1.0f;
    if ( !std::isfinite(targetGain) )
        return currentGain;

    const float dt = (!std::isfinite(dtSec) || dtSec <= 0.0f) ? 0.016f
                   : (dtSec > 0.1f ? 0.1f : dtSec);
    const float tau = (targetGain < currentGain) ? attackSec : releaseSec;
    if ( tau <= 0.0f )
        return targetGain;

    const float alpha = 1.0f - std::exp(-dt / tau);
    return currentGain + (targetGain - currentGain) * alpha;
}

inline Common::Point PositionToSectorID(const vec3d &pos)
{ return Common::Point(pos.x / CVSectorLength, -pos.z / CVSectorLength); };

inline Common::Point PositionToSectorID(const vec2d &pos)
{ return Common::Point(pos.x / CVSectorLength, -pos.y / CVSectorLength); };

inline Common::Point PositionToSectorID(float x, float z)
{ return Common::Point(x / CVSectorLength, -z / CVSectorLength); };


inline vec3d SectorIDToPos3(const Common::Point &sec)
{ return vec3d((float)sec.x * CVSectorLength, 0.0, -((float)sec.y * CVSectorLength)); };

inline vec2d SectorIDToPos2(const Common::Point &sec)
{ return vec2d((float)sec.x * CVSectorLength, -((float)sec.y * CVSectorLength)); };


inline vec3d SectorIDToCenterPos3(const Common::Point &sec)
{ return vec3d((float)sec.x * CVSectorLength + CVSectorHalfLength, 0.0, -((float)sec.y * CVSectorLength + CVSectorHalfLength)); };

inline vec2d SectorIDToCenterPos2(const Common::Point &sec)
{ return vec2d((float)sec.x * CVSectorLength + CVSectorHalfLength, -((float)sec.y * CVSectorLength + CVSectorHalfLength)); };

// Shared radial push attenuation. This is the same linear shape historically
// used by blast_push when blast_falloff is enabled.
inline float BlastPushFalloffFactor(float distance, float radius, bool falloff)
{
    if ( radius <= 0.0f || distance > radius )
        return 0.0f;

    if ( !falloff )
        return 1.0f;

    return ComputeSpatialFalloff(distance, radius);
}

inline float ClampPushIntensity(float intensity)
{
    if ( !std::isfinite(intensity) || intensity <= 0.0f )
        return 0.0f;
    return std::min(intensity, 10.0f);
}

inline float ConfiguredPushDistance(float intensity)
{
    intensity = ClampPushIntensity(intensity);
    return 100.0f * intensity * intensity;
}


Common::PlaneBytes GetPlaneBytesFromBitmap(NC_STACK_bitmap *bitmap);
Common::PlaneBytes LoadMapDataFromImage(const std::string &fileName);


}

#endif
