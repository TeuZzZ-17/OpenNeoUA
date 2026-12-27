// Smoke rising from ground decals: stateless puff math. Parameters live in each begin_fx ground_decal block.
#ifndef WORLD_GROUNDDECAL_SMOKE_H_INCLUDED
#define WORLD_GROUNDDECAL_SMOKE_H_INCLUDED

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "building_piece.h"
#include "protos.h"
#include "common/vectors.h"
#include "common/matrix.h"

namespace World
{
namespace GroundDecalSmoke
{

// Where the unit of a vehicle particle_fx emitter was at one moment.
struct TrailSample
{
    int32_t time = 0;
    vec3d pos;
    mat3x3 rot = mat3x3::Ident(); // Same convention as NC_STACK_ypabact::_rotation.
};

constexpr size_t kTrailSamples = 64;
constexpr size_t kStartPoints = 64;
constexpr int32_t kWholeLife = 0x3fffffff; // Vehicle emitter without effect_active_time.
constexpr int32_t kUnitFeedTimeout = 1000; // Unit not seen for this long = emitter stops.

// Per-frame draw budget: how far from the camera the `keep` nearest decal
// emitters reach (max = all fit). Farther ones stay alive, just not drawn.
// Reorders `distances`.
inline float DrawRange(std::vector<float> &distances, size_t keep)
{
    if ( keep == 0 )
        return 0.0f;
    if ( distances.size() <= keep )
        return std::numeric_limits<float>::max();
    std::nth_element(distances.begin(), distances.begin() + (keep - 1), distances.end());
    return distances[keep - 1];
}

// Opacity inside that range: fades out on its outer fifth, so no plume pops off.
inline float DrawRangeFade(float distance, float range)
{
    if ( range == std::numeric_limits<float>::max() )
        return 1.0f;
    const float band = std::max(1.0f, range * 0.2f);
    return std::max(0.0f, std::min(1.0f, (range - distance) / band));
}

// What the world keeps for one smoking decal. Puffs are not stored: each one
// is recomputed from the age every frame (see Evaluate below).
struct Emitter
{
    TGroundDecalSmoke params;   // Copy of the block's smoke settings.
    vec3d pos;
    vec3d restPos; // Decal anchor before craters and dents.
    uint32_t surfaceVersion = 0;
    BuildingPiece building;
    float radius = 0.0f;
    int32_t startTime = 0;
    int32_t duration = 0;
    uint32_t seed = 0;
    int count = 0;
    int32_t activeDuration = 0; // Rolled effect_active_time, reused by every activation.
    int32_t retrigger = 0;      // Ms between activations; 0 = one activation only.
    int32_t endTime = 0;        // Decal end in world time; 0 = no end (permanent).
    int32_t meshCycle = -1;
    int32_t meshCycleStart = 0; // Start time of the current pulse interval.
    int32_t meshCycleLen = 0;   // Length of the current pulse interval; 0 = not rolled yet.

    // Entity particle_fx (unit/weapon/building): id > 0 for O(1)/handle lookup.
    // Mobile units (unitGid != 0) also keep a trail ring so puffs stay where born.
    int32_t id = 0;
    bool isEntityEmitter = false;
    vec3d localOffset;
    uint32_t unitGid = 0;
    bool stopped = false;
    int32_t lastFeedTime = 0;
    int32_t trailStep = 100;          // Ms between two stored samples.
    size_t trailHead = 0;             // Oldest sample once the ring is full.
    std::vector<TrailSample> trail;
    TrailSample live;                 // Unit position of the last feed.
    std::vector<vec3d> startPoints;   // Unit-local silhouette points.
    const void *cachedModel = nullptr;
    float cachedMeshUnit = 0.0f;
};

// One drawable smoke puff. pos is a world position (UA height grows towards -Y).
struct Puff
{
    vec3d pos;
    float size = 0.0f;
    float alpha = 0.0f;
    float phase = 0.0f;     // 0 = just born, 1 = about to disappear
    float shade = 1.0f;     // Brightness multiplier, differs from puff to puff.
    int32_t birthAge = 0;   // Emitter age when this puff cycle started.
    uint32_t seed = 0;      // Stable for one puff cycle.
};

constexpr float kPi = 3.14159265358979323846f;
constexpr float kGroundLift = 2.0f;      // Keeps puffs clear of the decal surface bias.
constexpr float kMinParticleSize = 1.0f;
constexpr int kMaxPuffs = 120;

inline uint32_t Hash(uint32_t seed, uint32_t a, uint32_t b)
{
    uint32_t h = seed ^ 0x9e3779b9u;
    h ^= a + 0x85ebca6bu + (h << 6) + (h >> 2);
    h ^= b + 0xc2b2ae35u + (h << 6) + (h >> 2);
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

inline float HashUnit(uint32_t h)
{
    return (float)(h & 0x00ffffffu) / 16777216.0f;
}

// Random value in [minValue, maxValue] taken from a hash.
inline float RangeFrom(uint32_t h, float minValue, float maxValue)
{
    return minValue + (maxValue - minValue) * HashUnit(h);
}

// Length in ms of the interval that starts pulse number `cycle`. A fixed
// effect_pulse_interval gives the same length every time; min~max rolls it per pulse.
inline int PulseInterval(const TGroundDecalSmoke &p, uint32_t seed, int cycle)
{
    if ( p.pulse_interval_max <= p.pulse_interval_min )
        return std::max(200, p.pulse_interval_min);
    return std::max(200, (int)RangeFrom(Hash(seed, (uint32_t)cycle, 0x494e5456u),
                                        (float)p.pulse_interval_min,
                                        (float)p.pulse_interval_max));
}

// Delay between two activations of the whole effect. 0 means one activation.
// A configured range is rolled once per decal, like effect_active_time.
inline int RetriggerInterval(const TGroundDecalSmoke &p, uint32_t seed)
{
    if ( p.retrigger_max <= 0 )
        return 0;
    const int low = std::max(0, p.retrigger_min);
    const int high = std::max(low, p.retrigger_max);
    if ( high <= low )
        return std::max(200, low);
    return std::max(200, (int)RangeFrom(Hash(seed, 0x52545247u, 0u),
                                        (float)low, (float)high));
}

// An emitter is removed only when it cannot activate again. With a retrigger
// interval it stays alive (possibly waiting) until the decal itself ends.
inline bool EmitterExpired(const Emitter &e, int32_t now)
{
    if ( e.retrigger > 0 && e.endTime != 0 && now >= e.endTime )
        return true;

    const int32_t age = now - e.startTime;
    if ( age < 0 )
        return true;
    if ( age < e.duration )
        return false;
    return e.retrigger <= 0;
}

// Life shape: linear fade-in, full strength, then a linear fade-out that ends
// exactly at `duration`. Because the number of active puffs follows this value,
// the smoke thins out piece by piece.
inline float Intensity(int32_t age, int32_t duration, int32_t fadeIn, int32_t fadeOut)
{
    if ( duration <= 0 || age < 0 || age >= duration )
        return 0.0f;

    const float up = fadeIn > 0 ? std::min(1.0f, (float)age / (float)fadeIn) : 1.0f;
    const float down = fadeOut > 0 ? std::min(1.0f, (float)(duration - age) / (float)fadeOut) : 1.0f;
    return up * down;
}

// Count is given for a decal of radius 50; bigger decals get more puffs.
inline int ScaledCount(int base, float radius, int cap)
{
    if ( base <= 0 || !std::isfinite(radius) || radius <= 0.0f )
        return 0;

    const float scale = std::max(0.5f, std::min(radius / 50.0f, 3.0f));
    return std::max(1, std::min((int)std::lround((float)base * scale), cap));
}

// A slot is one puff position that keeps restarting: its period is fixed, the
// place of every new cycle is re-rolled from the cycle number. Slots above the
// current intensity are off, which makes puffs disappear one by one.
// A puff starts near the middle of the decal, rises and drifts sideways with a
// per-decal wind direction, grows and fades out.
inline bool Evaluate(const Emitter &e, int slot, int32_t age, Puff *out, int activeCount = 0)
{
    const TGroundDecalSmoke &p = e.params;
    const int count = activeCount > 0 ? activeCount : e.count;
    const float intensity = Intensity(age, e.duration, p.fade_in, p.fade_out);
    const float gate = intensity * (float)count - (float)slot;
    if ( gate <= 0.0f )
        return false;

    const uint32_t slotHash = Hash(e.seed, (uint32_t)slot, 0x534d4f4bu);
    const float period = std::max(200.0f, RangeFrom(Hash(slotHash, 1u, 0u),
                                                    (float)p.puff_time_min,
                                                    (float)p.puff_time_max));
    const float t = (float)age + period * HashUnit(Hash(slotHash, 2u, 0u));
    const float cycles = t / period;
    const uint32_t cycle = (uint32_t)cycles;
    const float phase = cycles - (float)cycle;
    const uint32_t cycleHash = Hash(slotHash, cycle, 3u);

    const float angle = 2.0f * kPi * HashUnit(Hash(cycleHash, 4u, 0u));
    const float distance = std::sqrt(HashUnit(Hash(cycleHash, 5u, 0u))) *
                           p.spread * 0.01f * e.radius;
    const float baseSize = RangeFrom(Hash(cycleHash, 6u, 0u), p.size_min, p.size_max) *
                           0.01f * e.radius;

    const float windAngle = 2.0f * kPi * HashUnit(Hash(e.seed, 0x57494e44u, 0u));
    const float rise = p.rise_speed * 0.01f * e.radius * (phase * period * 0.001f);
    const float drift = rise * p.drift * 0.01f;

    const float size = std::max(kMinParticleSize,
                                baseSize * 0.6f * (1.0f + (p.growth - 1.0f) * phase));
    out->pos = e.pos + vec3d(std::cos(angle) * distance + std::cos(windAngle) * drift,
                             -(kGroundLift + 0.05f * e.radius + rise),
                             std::sin(angle) * distance + std::sin(windAngle) * drift);
    out->size = size;
    const float fadeInMs = std::min(200.0f, period * 0.12f);
    const float fadeIn = fadeInMs > 0.0f ? std::min(1.0f, (phase * period) / fadeInMs) : 1.0f;
    out->alpha = fadeIn * (1.0f - phase) * std::min(1.0f, gate);
    out->phase = phase;
    out->shade = 0.8f + 0.4f * HashUnit(Hash(cycleHash, 7u, 0u));
    out->birthAge = age - (int32_t)(phase * period);
    out->seed = cycleHash;
    return true;
}

// Ms between stored trail samples, so the ring covers the longest puff life.
inline int32_t TrailStep(const TGroundDecalSmoke &p)
{
    return std::max(50, std::min(p.puff_time_max / (int)(kTrailSamples - 8) + 1, 1000));
}

// Every feed updates the live sample; the ring stores one sample per trailStep.
inline void PushTrailSample(Emitter &e, const TrailSample &sample)
{
    e.live = sample;
    e.lastFeedTime = sample.time;
    e.pos = sample.pos; // Visibility test only; puffs use the trail.

    const size_t n = e.trail.size();
    if ( n > 0 && sample.time - e.trail[(e.trailHead + n - 1) % n].time < e.trailStep )
        return;

    if ( n < kTrailSamples )
        e.trail.push_back(sample);
    else
    {
        e.trail[e.trailHead] = sample;
        e.trailHead = (e.trailHead + 1) % kTrailSamples;
    }
}

// Unit position at world time t (interpolated) with the rotation of the nearest
// sample. Older than the ring = oldest sample; newer than the last feed = live.
inline TrailSample TrailAt(const Emitter &e, int32_t t)
{
    const size_t n = e.trail.size();
    TrailSample after = e.live;
    for (size_t i = n; i-- > 0; )
    {
        const TrailSample &before = e.trail[(e.trailHead + i) % n];
        if ( before.time <= t )
        {
            const int32_t span = after.time - before.time;
            const float k = span > 0 ? std::max(0.0f, std::min((float)(t - before.time) / (float)span, 1.0f)) : 1.0f;
            TrailSample out;
            out.time = t;
            out.pos = before.pos + (after.pos - before.pos) * k;
            out.rot = k < 0.5f ? before.rot : after.rot;
            return out;
        }
        after = before;
    }
    return after;
}

// World start of a puff of a vehicle emitter: the silhouette point picked by
// the puff seed, placed where the unit was at the puff's birth.
inline vec3d UnitPuffOrigin(const Emitter &e, const Puff &puff)
{
    const TrailSample at = TrailAt(e, e.startTime + puff.birthAge);
    const vec3d local = e.localOffset +
                        (e.startPoints.empty() ? vec3d(0.0, 0.0, 0.0)
                                               : e.startPoints[puff.seed % e.startPoints.size()]);
    return at.pos + at.rot.Transpose().Transform(local);
}

// Unit dead, hidden or gone: no new activation, puffs fade within fade_out.
inline void StopEmitter(Emitter &e, int32_t now)
{
    if ( e.stopped )
        return;
    e.stopped = true;
    e.retrigger = 0;
    const int32_t age = now - e.startTime;
    if ( age < e.duration )
        e.duration = std::min(e.duration, age + std::max(0, e.params.fade_out));
}

// Total distance covered by the unit's trail ring up to live.
inline float TrailSpanDistance(const Emitter &e)
{
    const size_t n = e.trail.size();
    if ( !e.unitGid || n < 2 )
        return 0.0f;

    float dist = 0.0f;
    vec3d prev = e.trail[e.trailHead % n].pos;
    for (size_t i = 1; i < n; ++i)
    {
        const vec3d &cur = e.trail[(e.trailHead + i) % n].pos;
        dist += (float)(cur - prev).length();
        prev = cur;
    }
    dist += (float)(e.live.pos - prev).length();
    return dist;
}

// Scale active puffs along a moving trail so density stays consistent with stationary units.
inline int EffectivePuffCount(const Emitter &e)
{
    if ( !e.unitGid || e.count <= 0 )
        return e.count;

    const float dist = TrailSpanDistance(e);
    const float refSpan = std::max(1.0f, e.radius * 4.0f);
    if ( dist <= refSpan )
        return e.count;

    const float mult = std::min(4.0f, 1.0f + (dist - refSpan) / (refSpan * 1.5f));
    return std::min(kMaxPuffs, (int)std::lround((float)e.count * mult));
}

}
}

#endif // WORLD_GROUNDDECAL_SMOKE_H_INCLUDED
