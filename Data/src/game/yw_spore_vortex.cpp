// Special Ability visuals in the world: spore vortex, laser storm, Sancta Crux portal, electric storm.
#include "game/yw.h"
#include "world/horizon.h"
#include "game/ypabact_internal.h"
#include "game/yw_internal.h"
#include "game/ypamissile.h"
#include "game/yparobo.h"
#include "nucleus/base.h"
#include "nucleus/bitmap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace
{
using Cast = NC_STACK_ypaworld::TSpecialAbilityCast;
using GFX::TColorF;
using GFX::TMesh;

constexpr float TAU = 6.28318530718f;
constexpr float PORTAL_RADIUS = 345.0f;
constexpr float WAVE_SECONDS = 1.15f;
// Sancta Crux holy pyre, as fractions of the ability area radius.
constexpr float SANCTA_PYRE_RADIUS = 0.21f;
constexpr float SANCTA_PYRE_HEIGHT = 0.48f;
// Shared Black Sect crest radius for Scrap Rain, Signal Hijack and Phantom Muster:
// about 40% of the effect radius, so the emblem reads the same on all three.
constexpr float BLACK_SECT_CREST_SCALE = 0.40f;

float Smooth(float x)
{
    x = std::max(0.0f, std::min(x, 1.0f));
    return x * x * (3.0f - 2.0f * x);
}

vec3f Orbit(float angle, float radius, float height)
{
    const float x = radius * std::cos(angle);
    const float z = radius * std::sin(angle);
    // Bank the aperture in world space. Height is measured out of that plane.
    return vec3f(x, -height + 0.18f * x - 0.37f * z, z);
}

// Adjacent cross-sections share vertices.
void JoinRows(TMesh &mesh, GFX::IndexType row, int width)
{
    for (int i = 0; i + 1 < width; ++i)
    {
        const GFX::IndexType a = row + i - width;
        const GFX::IndexType b = a + 1;
        const GFX::IndexType c = row + i;
        const GFX::IndexType d = c + 1;
        mesh.Indixes.insert(mesh.Indixes.end(), {a, b, d, a, d, c});
    }
}

void BuildCore(TMesh &mesh, float size, float time, float opacity)
{
    constexpr int SECTORS = 80;
    constexpr int ROW_WIDTH = 6;
    const float radii[ROW_WIDTH] = {0.0f, 0.28f, 0.48f, 0.60f, 0.71f, 0.85f};
    const float depths[ROW_WIDTH] = {-0.20f, -0.17f, -0.10f, -0.03f, 0.01f, 0.01f};
    const float alpha[ROW_WIDTH] = {0.99f, 0.99f, 0.99f, 0.96f, 0.50f, 0.0f};
    for (int i = 0; i <= SECTORS; ++i)
    {
        const float angle = TAU * i / SECTORS;
        const float ripple = 1.0f + 0.021f * std::sin(5.0f * angle - 2.3f * time);
        const auto row = static_cast<GFX::IndexType>(mesh.Vertexes.size());
        for (int j = 0; j < ROW_WIDTH; ++j)
        {
            const auto point = Orbit(angle, size * radii[j] * ripple, size * depths[j]);
            mesh.Vertexes.emplace_back(point, tUtV{}, TColorF(0.003f, 0.007f, 0.009f, opacity * alpha[j]));
        }
        if ( i > 0 )
            JoinRows(mesh, row, ROW_WIDTH);
    }
}

struct Ribbon
{
    float angle;      // start angle
    float sweep;      // angular length
    float radius;
    float drift;      // change of radius along the ribbon
    float height;
    float lift;       // change of height along the ribbon
    float width;
    float light;
};

void DrawRibbon(TMesh &mesh, const Ribbon &r, float time, const TColorF &hue,
                int segments, bool closed = false)
{
    constexpr int ROW_WIDTH = 5;
    const float edges[ROW_WIDTH] = {-1.0f, -0.22f, 0.0f, 0.22f, 1.0f};
    const float glow[ROW_WIDTH] = {0.0f, 0.30f, 1.0f, 0.30f, 0.0f};
    const bool additive = GFX::Engine.can_destblend != 0;
    for (int i = 0; i <= segments; ++i)
    {
        const float u = static_cast<float>(i) / segments;
        const float angle = r.angle + u * r.sweep;
        const float envelope = closed ? 1.0f : std::max(0.0f, std::sin(3.14159265f * u));
        const float filament = 0.72f + 0.21f * std::sin(7.0f * angle - time * 5.2f)
                               + 0.07f * std::sin(19.0f * angle + time * 6.7f);
        const float radius = r.radius + u * r.drift + r.width * 0.31f * std::sin(5.0f * angle + time);
        const float height = r.height + u * r.lift + r.width * 0.24f * std::sin(4.0f * angle - time * 2.0f);
        const auto row = static_cast<GFX::IndexType>(mesh.Vertexes.size());
        for (int j = 0; j < ROW_WIDTH; ++j)
        {
            const float edge = edges[j] * r.width * envelope;
            const vec3f point = Orbit(angle, radius + edge, height + 0.30f * edge);
            const float light = r.light * envelope * filament * glow[j];
            const float colorLight = additive ? light : 1.0f;
            const float core = j == 2 ? light * colorLight * 0.34f : 0.0f;
            mesh.Vertexes.emplace_back(point, tUtV{},
                                       TColorF(hue.r * colorLight + core, hue.g * colorLight,
                                               hue.b * colorLight + core, light));
        }
        if ( i > 0 )
            JoinRows(mesh, row, ROW_WIDTH);
    }
}

void BuildLight(TMesh &mesh, float size, float time, float opacity, float waveAge, float collapse)
{
    const TColorF emerald(0.08f, 0.92f, 0.44f);
    const TColorF lime(0.41f, 1.0f, 0.10f);
    const TColorF jade(0.025f, 0.67f, 0.56f);
    const float flash = (1.0f - Smooth(waveAge / 0.48f)) * (1.0f - collapse);

    // Continuous photon ring at the lip, with counter-rotating split filaments.
    DrawRibbon(mesh, {time * 0.4f, TAU, size * 0.69f, 0, size * 0.045f, 0,
                      size * 0.17f, opacity * (0.65f + flash * 0.30f)}, time, emerald, 96, true);
    DrawRibbon(mesh, {-time * 0.85f, TAU, size * 0.78f, 0, 0, 0,
                      size * 0.11f, opacity * 0.38f}, time, jade, 72, true);

    // The bright accretion streams bend into the throat at different elevations.
    for (int i = 0; i < 7; ++i)
    {
        const float lane = static_cast<float>(i) / 7.0f;
        const float rhythm = 0.84f + 0.16f * std::sin(time * 2.8f + i * 2.1f);
        DrawRibbon(mesh, {lane * TAU + time * (1.7f + 2.4f * collapse), 2.1f + lane * 0.8f,
                          size * (1.0f + lane * 0.48f), -size * (0.55f + lane * 0.51f),
                          size * (0.03f + lane * 0.30f), -size * (0.19f + lane * 0.30f),
                          size * (0.055f + lane * 0.044f), opacity * rhythm * 0.79f},
                   time, i % 3 == 0 ? lime : emerald, 38);
    }

    // Broken arcs circulate above and below the mouth, making the opening
    // readable even at ground level when a single flat ring would disappear.
    for (int i = 0; i < 8; ++i)
    {
        const float side = i % 2 == 0 ? 1.0f : -1.0f;
        const float lift = size * side * (0.34f + 0.10f * std::sin(time * 2.0f + i));
        DrawRibbon(mesh, {i * 2.39996323f - time * 0.72f * side, 1.28f, size * 1.13f,
                          size * 0.12f, lift, -lift * 0.86f, size * 0.09f, opacity * 0.49f},
                   time, jade, 20);
    }

    // Short, independently phased sparks fall inward. During a wave a second
    // set races outward and up from the same aperture as the spawned units.
    for (int i = 0; i < 34; ++i)
    {
        const float lane = (i % 7) / 7.0f;
        const float clock = time * (0.48f + 0.19f * lane) + i * 0.618034f;
        const float age = clock - std::floor(clock);
        const float angle = i * 2.39996323f + time * 1.6f + age * 3.5f;
        const float radius = size * (1.54f - 0.99f * age);
        const float height = size * (lane - 0.48f) * (1.25f - age);
        DrawRibbon(mesh, {angle, 0.07f + 0.17f * age, radius, -size * 0.05f,
                          height, -height * 0.045f, size * (0.014f + lane * 0.015f),
                          opacity * std::sin(3.14159265f * age) * 0.76f}, time, lime, 5);
    }

    const float travel = Smooth(waveAge / WAVE_SECONDS);
    for (int i = 0; i < 19; ++i)
    {
        const float lane = (i % 7) / 7.0f;
        const float height = size * travel * (0.14f + lane * 0.58f);
        DrawRibbon(mesh, {i * 2.39996323f + time * 0.9f, 0.15f + lane * 0.20f,
                          size * (0.35f + travel * (0.9f + lane * 0.69f)), size * 0.13f,
                          height, -size * 0.13f, size * 0.034f,
                          opacity * (1.0f - travel) * (1.0f - collapse)}, time, emerald, 7);
    }

    // As the throat pinches shut, its last light travels outwards.
    DrawRibbon(mesh, {-time, TAU, size * 0.67f + PORTAL_RADIUS * 1.72f * collapse, 0, 0, 0,
                      PORTAL_RADIUS * 0.13f, opacity * std::sin(3.14159265f * collapse) * 0.6f},
               time, jade, 72, true);
}

void AddGlowRibbonPoint(TMesh &mesh, const vec3f &pos, const vec3f &perp, float halfWidth,
                        const TColorF &hue, float intensity, bool additive)
{
    constexpr int ROW_WIDTH = 5;
    const float edges[ROW_WIDTH] = {-1.0f, -0.25f, 0.0f, 0.25f, 1.0f};
    const float glow[ROW_WIDTH] = {0.0f, 0.35f, 1.0f, 0.35f, 0.0f};
    for (int j = 0; j < ROW_WIDTH; ++j)
    {
        const vec3f p = pos + perp * (edges[j] * halfWidth);
        const float a = std::max(0.0f, std::min(1.0f, intensity * glow[j]));
        const float colorLight = additive ? a : 1.0f;
        const float core = j == 2 ? a * colorLight * 0.45f : 0.0f;
        mesh.Vertexes.emplace_back(p, tUtV{},
                                   TColorF(std::min(1.0f, hue.r * colorLight + core),
                                           std::min(1.0f, hue.g * colorLight + core * 0.85f),
                                           std::min(1.0f, hue.b * colorLight + core * 0.65f),
                                           a));
    }
}

void AddBeamSegment(TMesh &mesh, const vec3f &p0, const vec3f &p1, float halfWidth,
                    const TColorF &hue, float alpha0, float alpha1, bool additive, int planes = 3)
{
    vec3f dir = p1 - p0;
    const float len = dir.normalise();
    if ( len <= 0.001f )
        return;

    vec3f ref = std::fabs(dir.y) < 0.92f ? vec3f(0.0f, 1.0f, 0.0f) : vec3f(1.0f, 0.0f, 0.0f);
    vec3f u = dir * ref;
    if ( u.normalise() <= 0.001f )
        return;
    vec3f v = dir * u;

    for (int p = 0; p < planes; ++p)
    {
        const float phi = (3.14159265f * p) / planes;
        const vec3f perp = u * std::cos(phi) + v * std::sin(phi);
        AddGlowRibbonPoint(mesh, p0, perp, halfWidth, hue, alpha0, additive);
        const auto row = static_cast<GFX::IndexType>(mesh.Vertexes.size());
        AddGlowRibbonPoint(mesh, p1, perp, halfWidth, hue, alpha1, additive);
        JoinRows(mesh, row, 5);
    }
}

void AddLaserRing(TMesh &mesh, const vec3f &center, float radius, float halfWidth,
                  int sides, float rotAngle, float tiltX, float tiltZ,
                  const TColorF &hue, float intensity, bool additive, float arcSkip = 0.0f)
{
    if ( radius <= 0.5f || halfWidth <= 0.1f || intensity <= 0.005f )
        return;

    for (int i = 0; i <= sides; ++i)
    {
        const float u = static_cast<float>(i) / sides;
        const float angle = rotAngle + u * TAU;
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        const vec3f radial(c, tiltX * c + tiltZ * s, s);
        const vec3f pos = center + vec3f(c * radius, (tiltX * c + tiltZ * s) * radius, s * radius);
        const float segMask = (arcSkip > 0.0f && (i % 2 == 1)) ? 0.25f : 1.0f;
        const auto row = static_cast<GFX::IndexType>(mesh.Vertexes.size());
        AddGlowRibbonPoint(mesh, pos, radial, halfWidth, hue, intensity * segMask, additive);
        if ( i > 0 )
            JoinRows(mesh, row, 5);
    }
}

void BuildLaserStormCore(TMesh &mesh, float zoneR, float skyH, float time, float opacity,
                         const TColorF &shade = TColorF(0.05f, 0.008f, 0.008f))
{
    constexpr int SECTORS = 48;
    constexpr int ROW_WIDTH = 5;
    const float radii[ROW_WIDTH] = {0.0f, 0.35f, 0.68f, 0.96f, 1.22f};
    const float heights[ROW_WIDTH] = {-skyH - 85.0f, -skyH - 65.0f, -skyH - 35.0f, -skyH - 12.0f, -skyH};
    const float alphas[ROW_WIDTH] = {0.80f, 0.72f, 0.48f, 0.20f, 0.0f};

    for (int i = 0; i <= SECTORS; ++i)
    {
        const float angle = TAU * i / SECTORS;
        const float ripple = 1.0f + 0.05f * std::sin(4.0f * angle - 2.1f * time)
                                  + 0.03f * std::cos(7.0f * angle + 1.5f * time);
        const auto row = static_cast<GFX::IndexType>(mesh.Vertexes.size());
        for (int j = 0; j < ROW_WIDTH; ++j)
        {
            const float r = zoneR * radii[j] * ripple;
            const vec3f pt(r * std::cos(angle), heights[j], r * std::sin(angle));
            mesh.Vertexes.emplace_back(pt, tUtV{}, TColorF(shade.r, shade.g, shade.b, opacity * alphas[j]));
        }
        if ( i > 0 )
            JoinRows(mesh, row, ROW_WIDTH);
    }
}

// Size of the Laser Storm sky lattice through its phases, shared by rings and crest.
float LaserStormSkyScale(const Cast &cast, float charge, float openAmt, float collapse)
{
    if ( cast.phase == Cast::PHASE_COUNTDOWN )
        return 0.35f + 0.65f * charge;
    return cast.phase == Cast::PHASE_OPEN ? 0.85f + 0.15f * openAmt : 1.0f - collapse * 0.7f;
}

void BuildLaserStormLight(TMesh &mesh, const Cast &cast,
                          float zoneR, float skyH, float time, float opacity,
                          float charge, float openAmt, float collapse, bool additive)
{
    const TColorF crimson(1.0f, 0.10f, 0.04f);
    const TColorF molten(1.0f, 0.42f, 0.08f);
    const TColorF scarlet(1.0f, 0.22f, 0.05f);
    const TColorF whiteHot(1.0f, 0.94f, 0.86f);

    const float skyScale = LaserStormSkyScale(cast, charge, openAmt, collapse);
    const float skyOpacity = opacity * (cast.phase == Cast::PHASE_COUNTDOWN ? (0.35f + 0.65f * charge) : 1.0f);

    const vec3f skyCenter(0.0f, -skyH, 0.0f);
    const float tiltA = 0.07f * std::sin(time * 1.4f);
    const float tiltB = 0.07f * std::cos(time * 1.1f);

    // Sky orbital ionization lattice: counter-rotating hexagonal & octagonal rings.
    AddLaserRing(mesh, skyCenter, zoneR * 0.36f * skyScale, 28.0f, 6, time * 1.35f,
                 tiltA, tiltB, molten, skyOpacity * 0.85f, additive);
    AddLaserRing(mesh, skyCenter + vec3f(0.0f, 18.0f, 0.0f), zoneR * 0.70f * skyScale, 36.0f, 8, -time * 0.90f,
                 -tiltB, tiltA, crimson, skyOpacity * 0.75f, additive);
    AddLaserRing(mesh, skyCenter + vec3f(0.0f, 34.0f, 0.0f), zoneR * 1.00f * skyScale, 42.0f, 12, time * 0.45f,
                 tiltA * 0.6f, -tiltB * 0.6f, scarlet, skyOpacity * 0.55f, additive, 1.0f);

    // Crackling jagged plasma arcs bridging across the orbital canopy.
    for (int i = 0; i < 12; ++i)
    {
        const float baseA = (TAU * i) / 12.0f + time * (i % 2 == 0 ? 0.55f : -0.45f);
        const float r0 = zoneR * 0.34f * skyScale;
        const float r1 = zoneR * 0.96f * skyScale;
        const float flicker = 0.45f + 0.55f * std::fabs(std::sin(time * 9.5f + i * 2.17f));
        const float arcAlpha = skyOpacity * flicker * (cast.phase == Cast::PHASE_OPEN ? 0.88f : 0.48f);

        vec3f prev(r0 * std::cos(baseA), -skyH + 8.0f, r0 * std::sin(baseA));
        constexpr int ARC_STEPS = 4;
        for (int s = 1; s <= ARC_STEPS; ++s)
        {
            const float u = static_cast<float>(s) / ARC_STEPS;
            const float ang = baseA + u * 0.65f * ((i % 2 == 0) ? 1.0f : -1.0f);
            const float r = r0 + (r1 - r0) * u;
            const float jag = s < ARC_STEPS ? std::sin(time * 18.0f + i * 3.7f + s * 2.3f) : 0.0f;
            const vec3f next(r * std::cos(ang) + jag * 42.0f,
                             -skyH + 8.0f + u * 26.0f + jag * 34.0f,
                             r * std::sin(ang) - jag * 36.0f);
            AddBeamSegment(mesh, prev, next, 12.0f, (i % 3 == 0) ? molten : crimson,
                           arcAlpha, arcAlpha * (1.0f - 0.2f * u), additive, 2);
            prev = next;
        }
    }

    // Ground tactical targeting matrix at ground level.
    const vec3f groundCenter(0.0f, -18.0f, 0.0f);
    if ( cast.phase == Cast::PHASE_COUNTDOWN )
    {
        const float lockR = zoneR * (0.95f - 0.68f * charge);
        AddLaserRing(mesh, groundCenter, zoneR, 18.0f, 48, 0.0f, 0.0f, 0.0f,
                     crimson, opacity * (0.35f + 0.30f * charge), additive, 1.0f);
        AddLaserRing(mesh, groundCenter, lockR, 24.0f, 6, time * 1.8f, 0.0f, 0.0f,
                     molten, opacity * (0.45f + 0.50f * charge), additive);

        // Four converging orbital designator beams sweeping inward onto the target lock.
        for (int i = 0; i < 4; ++i)
        {
            const float a = (TAU * i) / 4.0f + time * (1.1f + 2.2f * charge);
            const vec3f topPt(zoneR * 0.78f * std::cos(a), -skyH + 20.0f, zoneR * 0.78f * std::sin(a));
            const vec3f botPt(lockR * std::cos(a + 0.25f), -14.0f, lockR * std::sin(a + 0.25f));
            AddBeamSegment(mesh, topPt, botPt, 14.0f + 10.0f * charge, scarlet,
                           opacity * (0.28f + 0.45f * charge), opacity * (0.42f + 0.55f * charge), additive, 2);
        }
    }
    else if ( cast.phase == Cast::PHASE_OPEN )
    {
        const float pulseR = zoneR * (0.26f + 0.08f * std::sin(time * 6.0f));
        AddLaserRing(mesh, groundCenter, zoneR, 20.0f, 48, time * 0.35f, 0.0f, 0.0f,
                     crimson, opacity * 0.52f, additive, 1.0f);
        AddLaserRing(mesh, groundCenter, pulseR, 18.0f, 6, -time * 2.1f, 0.0f, 0.0f,
                     molten, opacity * 0.65f, additive);

        // Short vertical ion-rain tendrils crackling below the sky canopy.
        for (int i = 0; i < 16; ++i)
        {
            const float lane = static_cast<float>(i) / 16.0f;
            const float a = i * 2.39996323f + time * 0.8f;
            const float r = zoneR * (0.22f + 0.72f * lane);
            const float drop = 130.0f + 150.0f * std::fabs(std::sin(time * 5.2f + i * 1.7f));
            const float flicker = 0.35f + 0.65f * std::fabs(std::sin(time * 12.0f + i * 3.1f));
            const vec3f p0(r * std::cos(a), -skyH + 15.0f, r * std::sin(a));
            const vec3f p1(r * std::cos(a), -skyH + 15.0f + drop, r * std::sin(a));
            AddBeamSegment(mesh, p0, p1, 9.0f, crimson,
                           opacity * openAmt * flicker * 0.72f, 0.0f, additive, 2);
        }
    }
    else if ( collapse > 0.0f )
    {
        // Final radial plasma discharge expanding outward as the storm shuts down.
        AddLaserRing(mesh, skyCenter, zoneR * (0.60f + 1.45f * collapse), 48.0f * (1.0f - 0.5f * collapse),
                     48, -time, 0.0f, 0.0f, molten, opacity * std::sin(3.14159265f * collapse) * 0.85f, additive);
    }

    // Active laser storm strikes: blinding white-hot cores, crimson bloom columns, shockwaves & sparks.
    for (const Cast::TLaserStrike &strike : cast.laserStrikes)
    {
        if ( strike.life <= 0 )
            continue;
        const float t = std::max(0.0f, std::min(1.0f, static_cast<float>(strike.age) / strike.life));
        const vec3f localStart = strike.start - cast.pos;
        const vec3f localEnd = strike.end - cast.pos;

        // Instantaneous sky-to-ground slam in the first 7% of lifetime, then blazing fade.
        const float reachFrac = Smooth(t / 0.07f);
        const vec3f tip = localStart + (localEnd - localStart) * reachFrac;
        const float beamFade = t < 0.14f ? 1.0f : (1.0f - Smooth((t - 0.14f) / 0.86f));
        const float aBeam = opacity * beamFade;
        if ( aBeam <= 0.01f )
            continue;

        const float wBase = std::max(8.0f, strike.width);
        // Outer crimson bloom sheath.
        AddBeamSegment(mesh, localStart, tip, wBase * 2.15f * (1.0f - 0.40f * t),
                       crimson, aBeam * 0.62f, aBeam * 0.75f, additive, 3);
        // Mid molten orange-scarlet sheath.
        AddBeamSegment(mesh, localStart, tip, wBase * 1.05f * (1.0f - 0.35f * t),
                       molten, aBeam * 0.82f, aBeam * 0.95f, additive, 3);
        // Razor white-hot laser core.
        const float coreFade = t < 0.55f ? (1.0f - Smooth(t / 0.55f)) : 0.0f;
        if ( coreFade > 0.01f )
            AddBeamSegment(mesh, localStart, tip, wBase * 0.42f * (1.0f - 0.55f * t),
                           whiteHot, opacity * coreFade * 0.95f, opacity * coreFade, additive, 3);

        if ( reachFrac >= 0.95f )
        {
            // Expanding ground shockwave ring at impact point.
            const float shockR = 18.0f + 130.0f * Smooth(t);
            const float shockW = std::max(4.0f, 24.0f * (1.0f - t));
            AddLaserRing(mesh, localEnd - vec3f(0.0f, 10.0f, 0.0f), shockR, shockW, 20,
                         static_cast<float>(strike.seed % 19), 0.0f, 0.0f,
                         t < 0.3f ? whiteHot : molten, aBeam * 0.85f, additive);

            // Impact flash flare + 6 ballistic molten spark streaks.
            if ( t < 0.45f )
            {
                const float flareFade = 1.0f - Smooth(t / 0.45f);
                const vec3f flareTop = localEnd - vec3f(0.0f, 75.0f * (0.4f + 0.6f * flareFade), 0.0f);
                AddBeamSegment(mesh, flareTop, localEnd, wBase * 2.6f * flareFade,
                               whiteHot, 0.0f, opacity * flareFade, additive, 3);
            }

            const float sparkT = Smooth(t / 0.75f);
            if ( sparkT < 1.0f )
            {
                const float sparkAlpha = opacity * (1.0f - sparkT) * 0.9f;
                for (int k = 0; k < 6; ++k)
                {
                    const float sa = (TAU * k) / 6.0f + static_cast<float>(strike.seed % 31) * 0.21f;
                    const float dist = 12.0f + (95.0f + 25.0f * (k % 2)) * sparkT;
                    const float arcY = -12.0f - 110.0f * std::sin(3.14159265f * sparkT * 0.7f);
                    const vec3f sp0 = localEnd + vec3f(dist * 0.55f * std::cos(sa), arcY * 0.6f, dist * 0.55f * std::sin(sa));
                    const vec3f sp1 = localEnd + vec3f(dist * std::cos(sa), arcY, dist * std::sin(sa));
                    AddBeamSegment(mesh, sp0, sp1, 6.5f * (1.0f - 0.5f * sparkT),
                                   k % 2 == 0 ? molten : whiteHot, sparkAlpha * 0.35f, sparkAlpha, additive, 2);
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Sancta Crux: a gothic rose-window emblem in brass and iron and the broad
// beam of holy light that burns the whole target area below it.

constexpr float SANCTA_CRUX_PORTAL_RADIUS = 286.0f;

TColorF WithAlpha(const TColorF &c, float alpha)
{
    return TColorF(c.r, c.g, c.b, std::max(0.0f, std::min(1.0f, alpha)));
}

TColorF LightColor(const TColorF &hue, float alpha, bool additive)
{
    const float a = std::max(0.0f, std::min(1.0f, alpha));
    if ( additive )
        return TColorF(hue.r * a, hue.g * a, hue.b * a, a);
    return TColorF(hue.r, hue.g, hue.b, a);
}

void AddFlatTri(TMesh &mesh, const vec3f &a, const vec3f &b, const vec3f &c, const TColorF &color)
{
    const auto base = static_cast<GFX::IndexType>(mesh.Vertexes.size());
    mesh.Vertexes.emplace_back(a, tUtV{}, color);
    mesh.Vertexes.emplace_back(b, tUtV{}, color);
    mesh.Vertexes.emplace_back(c, tUtV{}, color);
    mesh.Indixes.insert(mesh.Indixes.end(), {base, base + 1, base + 2});
}

void AddFlatQuad(TMesh &mesh, const vec3f &a, const vec3f &b, const vec3f &c, const vec3f &d,
                 const TColorF &color)
{
    const auto base = static_cast<GFX::IndexType>(mesh.Vertexes.size());
    mesh.Vertexes.emplace_back(a, tUtV{}, color);
    mesh.Vertexes.emplace_back(b, tUtV{}, color);
    mesh.Vertexes.emplace_back(c, tUtV{}, color);
    mesh.Vertexes.emplace_back(d, tUtV{}, color);
    mesh.Indixes.insert(mesh.Indixes.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

void AddGradQuad(TMesh &mesh, const vec3f &a, const vec3f &b, const vec3f &c, const vec3f &d,
                 const TColorF &ca, const TColorF &cb, const TColorF &cc, const TColorF &cd)
{
    const auto base = static_cast<GFX::IndexType>(mesh.Vertexes.size());
    mesh.Vertexes.emplace_back(a, tUtV{}, ca);
    mesh.Vertexes.emplace_back(b, tUtV{}, cb);
    mesh.Vertexes.emplace_back(c, tUtV{}, cc);
    mesh.Vertexes.emplace_back(d, tUtV{}, cd);
    mesh.Indixes.insert(mesh.Indixes.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
}

void AddViewBand(TMesh &mesh, float r0, float r1, int sides, float rotation,
                 const TColorF &inner, const TColorF &outer)
{
    if ( r1 <= r0 || sides < 3 )
        return;
    for (int i = 0; i <= sides; ++i)
    {
        const float a = rotation + TAU * i / sides;
        const float c = std::cos(a), s = std::sin(a);
        const auto row = static_cast<GFX::IndexType>(mesh.Vertexes.size());
        mesh.Vertexes.emplace_back(vec3f(c * r0, s * r0, 0.0f), tUtV{}, inner);
        mesh.Vertexes.emplace_back(vec3f(c * r1, s * r1, 0.0f), tUtV{}, outer);
        if ( i > 0 )
            JoinRows(mesh, row, 2);
    }
}

void AddViewSectorQuad(TMesh &mesh, float angle, float halfA0, float halfA1,
                       float r0, float r1, const TColorF &color)
{
    const float a0 = angle - halfA0, a1 = angle + halfA0;
    const float b0 = angle - halfA1, b1 = angle + halfA1;
    AddFlatQuad(mesh,
                vec3f(std::cos(a0) * r0, std::sin(a0) * r0, 0.0f),
                vec3f(std::cos(a1) * r0, std::sin(a1) * r0, 0.0f),
                vec3f(std::cos(b1) * r1, std::sin(b1) * r1, 0.0f),
                vec3f(std::cos(b0) * r1, std::sin(b0) * r1, 0.0f), color);
}

void AddViewGlowPoint(TMesh &mesh, float x, float y, float px, float py,
                      const TColorF &hue, float intensity, bool additive)
{
    constexpr int ROW_WIDTH = 5;
    const float edges[ROW_WIDTH] = {-1.0f, -0.25f, 0.0f, 0.25f, 1.0f};
    const float glow[ROW_WIDTH] = {0.0f, 0.32f, 1.0f, 0.32f, 0.0f};
    for (int j = 0; j < ROW_WIDTH; ++j)
    {
        const float a = std::max(0.0f, std::min(1.0f, intensity * glow[j]));
        const float colorLight = additive ? a : 1.0f;
        const float core = j == 2 ? a * colorLight * 0.38f : 0.0f;
        mesh.Vertexes.emplace_back(vec3f(x + px * edges[j], y + py * edges[j], 0.0f), tUtV{},
                                   TColorF(std::min(1.0f, hue.r * colorLight + core),
                                           std::min(1.0f, hue.g * colorLight + core * 0.85f),
                                           std::min(1.0f, hue.b * colorLight + core * 0.62f), a));
    }
}

void AddViewGlowLine(TMesh &mesh, float x0, float y0, float x1, float y1, float halfWidth,
                     const TColorF &hue, float alpha0, float alpha1, bool additive)
{
    const float dx = x1 - x0, dy = y1 - y0;
    const float len = std::sqrt(dx * dx + dy * dy);
    if ( len <= 0.001f || halfWidth <= 0.05f || (alpha0 <= 0.003f && alpha1 <= 0.003f) )
        return;
    const float px = -dy / len * halfWidth;
    const float py = dx / len * halfWidth;
    AddViewGlowPoint(mesh, x0, y0, px, py, hue, alpha0, additive);
    const auto row = static_cast<GFX::IndexType>(mesh.Vertexes.size());
    AddViewGlowPoint(mesh, x1, y1, px, py, hue, alpha1, additive);
    JoinRows(mesh, row, 5);
}

void AddViewRing(TMesh &mesh, float radius, float halfWidth, int sides, float rotation,
                 const TColorF &hue, float intensity, bool additive, bool dashed = false)
{
    if ( radius <= 0.5f || halfWidth <= 0.05f || intensity <= 0.003f )
        return;
    for (int i = 0; i <= sides; ++i)
    {
        const float a = rotation + TAU * i / sides;
        const float c = std::cos(a), s = std::sin(a);
        const float mask = dashed && (i % 2 == 1) ? 0.24f : 1.0f;
        const auto row = static_cast<GFX::IndexType>(mesh.Vertexes.size());
        AddViewGlowPoint(mesh, c * radius, s * radius, c * halfWidth, s * halfWidth,
                         hue, intensity * mask, additive);
        if ( i > 0 )
            JoinRows(mesh, row, 5);
    }
}

void AddViewWedge(TMesh &mesh, float angle, float r0, float r1, float halfW0, float halfW1,
                  const TColorF &hue, float alpha, bool additive)
{
    if ( alpha <= 0.003f || r1 <= r0 + 0.5f )
        return;
    const float c = std::cos(angle), s = std::sin(angle);
    const float px = -s, py = c;
    const vec3f i0(c * r0 - px * halfW0, s * r0 - py * halfW0, 0.0f);
    const vec3f i1(c * r0 + px * halfW0, s * r0 + py * halfW0, 0.0f);
    const vec3f o0(c * r1 - px * halfW1, s * r1 - py * halfW1, 0.0f);
    const vec3f o1(c * r1 + px * halfW1, s * r1 + py * halfW1, 0.0f);
    const TColorF ci = LightColor(hue, alpha, additive);
    const TColorF co = LightColor(hue, 0.0f, additive);
    AddGradQuad(mesh, i0, o0, o1, i1, ci, co, co, ci);
}

// Stylized Taerkasten crest outline, centred in the rose window. The shape
// follows the official shield/cross emblem but is drawn as a clean glowing
// medal integrated with the portal instead of a pasted pixel icon.
constexpr int SANCTA_CREST_POINTS = 13;
void BuildSanctaCrestOutline(float R, vec3f out[SANCTA_CREST_POINTS], float scale = 1.0f)
{
    static const float pts[SANCTA_CREST_POINTS][2] = {
        {-0.31f, -0.40f}, {0.31f, -0.40f}, {0.35f, -0.34f}, {0.35f, 0.01f},
        {0.31f, 0.15f}, {0.25f, 0.26f}, {0.13f, 0.36f}, {0.0f, 0.43f},
        {-0.13f, 0.36f}, {-0.25f, 0.26f}, {-0.31f, 0.15f}, {-0.35f, 0.01f},
        {-0.35f, -0.34f}
    };
    const float cy = 0.015f;
    for (int i = 0; i < SANCTA_CREST_POINTS; ++i)
        out[i] = vec3f(pts[i][0] * R * scale, (cy + (pts[i][1] - cy) * scale) * R, 0.0f);
}

void AddViewPolygonFan(TMesh &mesh, const vec3f *pts, int count, const TColorF &color)
{
    if ( count < 3 )
        return;
    vec3f center(0.0f, 0.0f, 0.0f);
    for (int i = 0; i < count; ++i)
        center = center + pts[i];
    center = center * (1.0f / count);
    for (int i = 0; i < count; ++i)
        AddFlatTri(mesh, center, pts[i], pts[(i + 1) % count], color);
}

// Moves everything drawn in the view plane since `first` onto the plane through
// `origin` spanned by the two axes: flat on the sky, facing the camera, or just shifted.
void PlaceViewMesh(TMesh &mesh, size_t first, const vec3f &origin, const vec3f &xAxis, const vec3f &yAxis)
{
    for (size_t i = first; i < mesh.Vertexes.size(); ++i)
    {
        vec3f &pos = mesh.Vertexes[i].Pos;
        pos = origin + xAxis * pos.x + yAxis * pos.y;
    }
}

// Stylized Ghor crest, lying flat among the Laser Storm rings: a dark
// five-pointed star with glowing facets and a white-hot core.
constexpr int GHOR_STAR_POINTS = 10;
void BuildGhorCrest(TMesh &core, TMesh &light, float R, float height, float opacity,
                       float glow, float time, bool additive)
{
    const TColorF ember(1.0f, 0.20f, 0.05f);
    const TColorF molten(1.0f, 0.46f, 0.12f);
    const TColorF whiteHot(1.0f, 0.94f, 0.86f);
    const size_t coreFirst = core.Vertexes.size();
    const size_t lightFirst = light.Vertexes.size();

    vec3f outer[GHOR_STAR_POINTS], inner[GHOR_STAR_POINTS];
    for (int i = 0; i < GHOR_STAR_POINTS; ++i)
    {
        const float angle = TAU * i / GHOR_STAR_POINTS - TAU * 0.25f;
        const float r = R * (i % 2 == 0 ? 1.0f : 0.42f);
        outer[i] = vec3f(std::cos(angle) * r, std::sin(angle) * r, 0.0f);
        inner[i] = outer[i] * 0.80f;
    }
    AddViewPolygonFan(core, outer, GHOR_STAR_POINTS, WithAlpha(TColorF(0.13f, 0.012f, 0.010f), opacity * 0.92f));

    const float lit = opacity * glow;
    const vec3f center(0.0f, 0.0f, 0.0f);
    for (int i = 0; i < GHOR_STAR_POINTS; ++i)
    {
        const int n = (i + 1) % GHOR_STAR_POINTS;
        // Alternating facets give every arm its folded-metal look.
        AddFlatTri(light, center, inner[i], inner[n], LightColor(ember, lit * (i % 2 == 0 ? 0.34f : 0.12f), additive));
        AddViewGlowLine(light, outer[i].x, outer[i].y, outer[n].x, outer[n].y, R * 0.050f, ember,
                        lit * 0.40f, lit * 0.40f, additive);
        AddViewGlowLine(light, outer[i].x, outer[i].y, outer[n].x, outer[n].y, R * 0.018f, molten,
                        lit * 0.90f, lit * 0.90f, additive);
    }

    const float beat = lit * (0.86f + 0.14f * std::sin(time * 3.2f));
    AddViewBand(core, 0.0f, R * 0.27f, 32, 0.0f, WithAlpha(TColorF(0.05f, 0.008f, 0.008f), opacity * 0.95f),
                WithAlpha(TColorF(0.05f, 0.008f, 0.008f), opacity * 0.95f));
    AddViewBand(light, 0.0f, R * 0.19f, 32, 0.0f, LightColor(whiteHot, beat * 0.95f, additive),
                LightColor(molten, beat * 0.55f, additive));
    AddViewRing(light, R * 0.25f, R * 0.020f, 32, 0.0f, molten, lit * 0.85f, additive);

    // The glow hangs just below its dark base, on the side seen from the ground.
    const vec3f east(1.0f, 0.0f, 0.0f), north(0.0f, 0.0f, 1.0f);
    PlaceViewMesh(core, coreFirst, vec3f(0.0f, -height, 0.0f), east, north);
    PlaceViewMesh(light, lightFirst, vec3f(0.0f, 6.0f - height, 0.0f), east, north);
}

// One plate of a flat metal crest in the view plane, points relative to R: dark
// base, bevelled facets lit from the upper left and a double glowing outline.
void AddCrestPlate(TMesh &core, TMesh &light, const vec3f *shape, int count, float R, const TColorF &shade,
                   const TColorF &hue, const TColorF &edge, float opacity, float glow, bool additive)
{
    constexpr int MAX_POINTS = 16;
    vec3f outer[MAX_POINTS];
    vec3f center(0.0f, 0.0f, 0.0f);
    float area = 0.0f;
    count = std::min(count, MAX_POINTS);
    for (int i = 0; i < count; ++i)
    {
        const vec3f &next = shape[(i + 1) % count];
        outer[i] = shape[i] * R;
        center = center + outer[i] * (1.0f / count);
        area += shape[i].x * next.y - next.x * shape[i].y;
    }
    AddViewPolygonFan(core, outer, count, WithAlpha(shade, opacity * 0.80f));

    const float lit = opacity * glow;
    for (int i = 0; i < count; ++i)
    {
        const vec3f &a = outer[i], &b = outer[(i + 1) % count];
        vec3f normal(b.y - a.y, a.x - b.x, 0.0f);
        normal.normalise();
        const float facing = (normal.x * -0.50f + normal.y * 0.86f) * (area >= 0.0f ? 1.0f : -1.0f);
        AddFlatTri(light, center, center + (a - center) * 0.84f, center + (b - center) * 0.84f,
                   LightColor(hue, lit * (0.27f + 0.17f * facing), additive));
        AddViewGlowLine(light, a.x, a.y, b.x, b.y, R * 0.045f, hue, lit * 0.36f, lit * 0.36f, additive);
        AddViewGlowLine(light, a.x, a.y, b.x, b.y, R * 0.016f, edge, lit * 0.85f, lit * 0.85f, additive);
    }
}

// Lays a crest drawn in the view plane flat on the sky, slowly turning and never
// mirrored: `below` tells whether the camera looks up at it.
void PlaceSkyCrest(TMesh &core, size_t coreFirst, TMesh &light, size_t lightFirst, float turn, bool below)
{
    const float c = std::cos(turn), s = std::sin(turn);
    const float side = below ? -1.0f : 1.0f;
    const vec3f east(c, 0.0f, s), north(-s * side, 0.0f, c * side);
    PlaceViewMesh(core, coreFirst, vec3f(0.0f, side * -4.0f, 0.0f), east, north);
    PlaceViewMesh(light, lightFirst, vec3f(0.0f, side * -10.0f, 0.0f), east, north);
}

// Stylized Resistance crest: two blades and a spearhead over a split cup.
void BuildResistanceCrest(TMesh &core, TMesh &light, float R, float opacity, float glow,
                          float turn, bool below, bool additive)
{
    static const vec3f blade[] = {
        {-0.33f, 0.93f, 0.0f}, {-0.36f, 0.71f, 0.0f}, {-0.57f, 0.36f, 0.0f}, {-0.50f, -0.07f, 0.0f},
        {-0.96f, -0.07f, 0.0f}, {-0.96f, 0.36f, 0.0f}, {-0.71f, 0.71f, 0.0f}
    };
    static const vec3f cup[] = {
        {-0.96f, -0.31f, 0.0f}, {-0.36f, -0.31f, 0.0f}, {-0.29f, -0.50f, 0.0f}, {0.0f, -0.62f, 0.0f},
        {0.0f, -0.97f, 0.0f}, {-0.50f, -0.86f, 0.0f}, {-0.86f, -0.57f, 0.0f}
    };
    static const vec3f spear[] = {
        {0.0f, 1.0f, 0.0f}, {0.14f, 0.57f, 0.0f}, {0.16f, 0.28f, 0.0f}, {0.29f, -0.07f, 0.0f},
        {-0.29f, -0.07f, 0.0f}, {-0.16f, 0.28f, 0.0f}, {-0.14f, 0.57f, 0.0f}
    };
    const TColorF shade(0.012f, 0.045f, 0.13f);
    const TColorF azure(0.22f, 0.56f, 1.0f);
    const TColorF ice(0.72f, 0.90f, 1.0f);
    const size_t coreFirst = core.Vertexes.size();
    const size_t lightFirst = light.Vertexes.size();

    const auto addPlate = [&](const vec3f *shape, size_t count, bool mirror)
    {
        vec3f pts[8];
        for (size_t i = 0; i < count; ++i)
            pts[i] = vec3f(mirror ? -shape[i].x : shape[i].x, shape[i].y, 0.0f);
        AddCrestPlate(core, light, pts, static_cast<int>(count), R, shade, azure, ice, opacity, glow, additive);
    };
    addPlate(spear, std::size(spear), false);
    for (const bool mirror : {false, true})
    {
        addPlate(blade, std::size(blade), mirror);
        addPlate(cup, std::size(cup), mirror);
    }

    const size_t orb = light.Vertexes.size();
    AddViewBand(light, 0.0f, R * 0.13f, 28, 0.0f, LightColor(ice, opacity * glow * 0.90f, additive),
                LightColor(azure, opacity * glow * 0.45f, additive));
    AddViewRing(light, R * 0.16f, R * 0.018f, 28, 0.0f, ice, opacity * glow * 0.85f, additive);
    PlaceViewMesh(light, orb, vec3f(0.0f, R * -0.38f, 0.0f), vec3f(1.0f, 0.0f, 0.0f), vec3f(0.0f, 1.0f, 0.0f));
    PlaceSkyCrest(core, coreFirst, light, lightFirst, turn, below);
}

// Stylized Black Sect crest: the grey broken bolt.
void BuildBlackSectCrest(TMesh &core, TMesh &light, float R, float opacity, float glow,
                         float turn, bool below, bool additive)
{
    static const vec3f bolt[] = {
        {-0.22f, 0.95f, 0.0f}, {0.60f, 0.95f, 0.0f}, {0.40f, 0.50f, 0.0f}, {1.0f, 0.45f, 0.0f},
        {-0.47f, -0.97f, 0.0f}, {-0.70f, -0.88f, 0.0f}, {-0.25f, -0.22f, 0.0f}, {-0.93f, -0.08f, 0.0f},
        {-0.97f, 0.12f, 0.0f}
    };
    const size_t coreFirst = core.Vertexes.size();
    const size_t lightFirst = light.Vertexes.size();
    AddCrestPlate(core, light, bolt, static_cast<int>(std::size(bolt)), R, TColorF(0.035f, 0.030f, 0.045f),
                  TColorF(0.58f, 0.55f, 0.68f), TColorF(0.90f, 0.84f, 1.0f), opacity, glow, additive);
    PlaceSkyCrest(core, coreFirst, light, lightFirst, turn, below);
}

void AddHorizontalDisc(TMesh &mesh, const vec3f &center, float radius, int sides,
                       const TColorF &inner, const TColorF &outer)
{
    if ( radius <= 0.5f || sides < 3 )
        return;
    const auto base = static_cast<GFX::IndexType>(mesh.Vertexes.size());
    mesh.Vertexes.emplace_back(center, tUtV{}, inner);
    for (int i = 0; i <= sides; ++i)
    {
        const float angle = TAU * i / sides;
        mesh.Vertexes.emplace_back(center + vec3f(std::cos(angle) * radius, 0.0f, std::sin(angle) * radius),
                                   tUtV{}, outer);
    }
    for (int i = 0; i < sides; ++i)
        mesh.Indixes.insert(mesh.Indixes.end(),
                            {base, static_cast<GFX::IndexType>(base + 1 + i),
                             static_cast<GFX::IndexType>(base + 2 + i)});
}

void AddVioletArc(TMesh &mesh, const vec3f &start, const vec3f &end, uint32_t seed,
                  int segments, float bend, float width, float intensity, bool additive)
{
    if ( intensity <= 0.006f || width <= 0.05f )
        return;
    const TColorF glow(0.44f, 0.18f, 0.92f);
    const TColorF filament(0.74f, 0.42f, 1.0f);
    const TColorF core(0.96f, 0.88f, 1.0f);
    const vec3f span = end - start;
    const auto offset = [&seed]()
    {
        seed = seed * 1664525u + 1013904223u;
        return float(seed >> 16) / 32767.5f - 1.0f;
    };
    vec3f previous = start;
    for (int i = 1; i <= segments; ++i)
    {
        const float u = float(i) / segments;
        vec3f next = start + span * u;
        if ( i < segments )
        {
            const float taper = bend * std::sin(3.14159265f * u);
            next += vec3f(offset(), offset() * 0.42f, offset()) * taper;
        }
        AddBeamSegment(mesh, previous, next, width * 2.40f, glow,
                       intensity * 0.16f, intensity * 0.12f, additive, 2);
        AddBeamSegment(mesh, previous, next, width * 0.92f, filament,
                       intensity * 0.48f, intensity * 0.39f, additive, 2);
        AddBeamSegment(mesh, previous, next, width * 0.30f, core,
                       intensity, intensity * 0.86f, additive, 2);
        previous = next;
    }
}

// The sky gate of the air raid, centred on its emitter.
void BuildSkyGate(TMesh &core, TMesh &light, float R, float time, float opacity, float glow,
                  bool below, bool additive)
{
    const TColorF azure(0.16f, 0.50f, 1.0f);
    const TColorF steel(0.34f, 0.62f, 0.92f);
    const TColorF ice(0.70f, 0.90f, 1.0f);
    const vec3f center(0.0f, 0.0f, 0.0f);
    BuildLaserStormCore(core, R, 0.0f, time, opacity, TColorF(0.006f, 0.022f, 0.065f));

    const float tiltA = 0.05f * std::sin(time * 1.2f);
    const float tiltB = 0.05f * std::cos(time * 0.9f);
    const float lit = opacity * (0.45f + 0.55f * glow);
    AddLaserRing(light, center, R * 1.02f, R * 0.075f, 48, time * 0.35f, tiltA, tiltB, azure, lit * 0.80f, additive);
    AddLaserRing(light, center, R * 1.02f, R * 0.020f, 48, time * 0.35f, tiltA, tiltB, ice, lit * 0.90f, additive);
    AddLaserRing(light, vec3f(0.0f, 12.0f, 0.0f), R * 0.84f, R * 0.045f, 24, -time * 0.70f,
                 -tiltB, tiltA, steel, lit * 0.70f, additive, 1.0f);
    AddLaserRing(light, vec3f(0.0f, 22.0f, 0.0f), R * 1.20f, R * 0.035f, 36, time * 0.55f,
                 tiltB, -tiltA, azure, lit * 0.45f, additive, 1.0f);
    BuildResistanceCrest(core, light, R * 0.62f, opacity, 0.35f + 0.55f * glow, time * 0.22f, below, additive);
}

// Black Sect Scrap Rain: a torn violet storm mouth around the unchanged broken
// bolt crest, with swirling discharge, falling embers and gravity streaks.
void BuildScrapRainGate(TMesh &core, TMesh &light, float R, float time, float opacity, float glow,
                        bool below, bool additive)
{
    const TColorF shade(0.014f, 0.006f, 0.028f);
    const TColorF crown(0.040f, 0.016f, 0.072f);
    const TColorF violet(0.50f, 0.18f, 0.94f);
    const TColorF magenta(0.88f, 0.24f, 0.58f);
    const TColorF ember(1.00f, 0.52f, 0.18f);
    const TColorF ice(0.87f, 0.75f, 1.00f);
    const TColorF steel(0.42f, 0.36f, 0.58f);
    const vec3f center(0.0f, 0.0f, 0.0f);
    // R is the ability radius: the storm ring marks the whole drop area.
    BuildLaserStormCore(core, R * 0.80f, 0.0f, time, opacity, shade);

    // Ragged dark storm petals spill out around the mouth inside the ring.
    constexpr int CROWN_ARMS = 22;
    for (int i = 0; i < CROWN_ARMS; ++i)
    {
        const float f = float(i);
        const float base = f * TAU / CROWN_ARMS + 0.09f * std::sin(time * 0.45f + f * 1.7f);
        const float w0 = TAU / CROWN_ARMS * (0.34f + 0.10f * std::sin(f * 2.3f + time * 0.6f));
        const float w1 = w0 * (1.10f + 0.48f * std::sin(f * 1.3f + time * 0.31f));
        const float r0 = R * (0.72f + 0.09f * std::sin(f * 1.9f + time * 0.42f));
        const float r1 = R * (0.89f + 0.09f * std::sin(f * 2.7f + time * 0.35f));
        const float y0 = -26.0f + 12.0f * std::sin(f * 1.7f + time * 0.55f);
        const float y1 = 8.0f + 16.0f * std::cos(f * 1.3f - time * 0.40f);
        const vec3f inA(std::cos(base - w0) * r0, y0, std::sin(base - w0) * r0);
        const vec3f inB(std::cos(base + w0) * r0, y0, std::sin(base + w0) * r0);
        const vec3f outB(std::cos(base + w1) * r1, y1, std::sin(base + w1) * r1);
        const vec3f outA(std::cos(base - w1) * r1, y1, std::sin(base - w1) * r1);
        const TColorF inner = WithAlpha(crown, opacity * 0.52f);
        const TColorF outer = WithAlpha(crown, 0.0f);
        AddGradQuad(core, inA, inB, outB, outA, inner, inner, outer, outer);
    }

    const float tiltA = 0.045f * std::sin(time * 1.3f);
    const float tiltB = 0.045f * std::cos(time * 1.0f);
    const float lit = opacity * (0.44f + 0.56f * glow);
    // Outer lip of the bright ring ends exactly at R, the fall-area radius.
    AddLaserRing(light, center, R * 0.95f, R * 0.050f, 64, time * 0.42f, tiltA, tiltB, violet, lit * 0.76f, additive);
    AddLaserRing(light, center, R * 0.95f, R * 0.014f, 64, time * 0.42f, tiltA, tiltB, ice, lit * 0.90f, additive);
    AddLaserRing(light, vec3f(0.0f, 14.0f, 0.0f), R * 0.82f, R * 0.030f, 40, -time * 0.66f,
                 -tiltB, tiltA, magenta, lit * 0.62f, additive, 1.0f);
    AddLaserRing(light, vec3f(0.0f, 24.0f, 0.0f), R * 0.98f, R * 0.018f, 48, time * 0.53f,
                 tiltB * 0.8f, -tiltA * 0.8f, steel, lit * 0.38f, additive, 1.0f);

    // Counter-rotating plasma arms spiral from the rim toward the crest.
    constexpr int ARMS = 6;
    for (int i = 0; i < ARMS; ++i)
    {
        const float f = float(i);
        const float dir = (i % 2 == 0) ? 1.0f : -1.0f;
        const float start = f * 2.399963f + time * dir * (0.46f + 0.04f * float(i % 3));
        const float sweep = 1.75f + 0.38f * float(i % 4) / 3.0f;
        const float r0 = R * (0.94f - 0.04f * std::sin(f * 1.7f + time * 0.6f));
        const float r1 = R * (0.40f + 0.04f * std::cos(f * 2.3f - time * 0.4f));
        const float y0 = -6.0f + 13.0f * std::sin(f * 1.9f + time * 0.5f);
        const float y1 = 10.0f + 10.0f * std::cos(f * 1.4f - time * 0.45f);
        const TColorF hue = i % 3 == 0 ? magenta : (i % 3 == 1 ? violet : TColorF(0.70f, 0.34f, 1.0f));
        constexpr int STEPS = 14;
        vec3f prev;
        for (int s = 0; s <= STEPS; ++s)
        {
            const float u = float(s) / STEPS;
            const float angle = start + dir * sweep * u;
            const float radius = r0 + (r1 - r0) * u;
            const float y = y0 + (y1 - y0) * u + 13.0f * std::sin(3.14159265f * u);
            const vec3f point(std::cos(angle) * radius, y, std::sin(angle) * radius);
            if ( s > 0 )
            {
                const float mid = (s - 0.5f) / STEPS;
                const float envelope = std::sin(3.14159265f * mid);
                const float flicker = 0.74f + 0.20f * std::sin(time * 7.5f + f * 2.1f + mid * 5.0f)
                                          + 0.06f * std::sin(time * 15.0f + f + mid * 11.0f);
                const float intensity = lit * envelope * std::max(0.0f, flicker);
                const float width = R * (0.030f - 0.012f * mid);
                AddBeamSegment(light, prev, point, width * 2.0f, hue, intensity * 0.24f,
                               intensity * 0.24f, additive, 2);
                AddBeamSegment(light, prev, point, width * 0.52f, ice, intensity * 0.68f,
                               intensity * 0.68f, additive, 2);
            }
            prev = point;
        }
    }

    // Crackling violet discharges leap across the storm rim.
    const auto hash = [](uint32_t value)
    {
        value ^= value >> 16;
        value *= 2246822519u;
        value ^= value >> 13;
        value *= 3266489917u;
        value ^= value >> 16;
        return float(value & 0xFFFFu) / 65535.0f;
    };
    constexpr int BOLTS = 7;
    for (int i = 0; i < BOLTS; ++i)
    {
        const float f = float(i);
        const float cycle = time * (0.92f + 0.11f * float(i % 4)) + f * 0.371f;
        const float phase = cycle - std::floor(cycle);
        const float flash = Smooth(phase / 0.045f) * (1.0f - Smooth((phase - 0.10f) / 0.26f));
        const float alpha = lit * flash * (0.55f + 0.35f * glow);
        if ( alpha <= 0.008f )
            continue;
        const uint32_t seed = static_cast<uint32_t>(cycle * 977.0f) * 2246822519u
                            ^ (static_cast<uint32_t>(i) * 3266489917u) ^ 0x9E3779B9u;
        const float a0 = hash(seed) * TAU;
        const float a1 = a0 + (0.45f + 0.55f * hash(seed + 1u)) * (i % 2 ? -1.0f : 1.0f);
        const float r0 = R * (0.55f + 0.20f * hash(seed + 2u));
        const float r1 = R * (0.78f + 0.18f * hash(seed + 3u));
        const vec3f from(std::cos(a0) * r0, -22.0f + 18.0f * hash(seed + 4u), std::sin(a0) * r0);
        const vec3f to(std::cos(a1) * r1, 4.0f + 16.0f * hash(seed + 5u), std::sin(a1) * r1);
        AddVioletArc(light, from, to, seed, 5, R * 0.08f, R * 0.016f, alpha, additive);
    }

    // Gravity streaks pull down from the rim.
    for (int i = 0; i < 18; ++i)
    {
        const float f = float(i);
        const float lane = float(i % 9) / 8.0f;
        const float angle = f * 2.399963f + time * 0.74f;
        const float radius = R * (0.25f + 0.68f * lane);
        const float pulse = std::pow(std::max(0.0f, 0.5f + 0.5f * std::sin(time * (4.6f + 0.35f * float(i % 4)) + f * 1.7f)), 3.0f);
        if ( pulse <= 0.03f )
            continue;
        const float y0 = 8.0f + 11.0f * float(i % 3);
        const float drop = R * (0.11f + 0.17f * float(i % 5) / 4.0f) * (0.65f + 0.35f * pulse);
        const float dx = std::cos(angle), dz = std::sin(angle);
        const vec3f from(dx * radius, y0, dz * radius);
        const vec3f to(dx * (radius - 12.0f), y0 + drop, dz * (radius - 12.0f));
        AddBeamSegment(light, from, to, R * 0.007f + 2.0f, (i % 4 == 0) ? ember : violet,
                       lit * pulse * 0.50f, 0.0f, additive, 2);
    }

    // Embers and hot ash spiral down out of the torn mouth inside the ring.
    for (int i = 0; i < 30; ++i)
    {
        const float f = float(i);
        const float lane = float(i % 7) / 6.0f;
        const float clock = time * (0.58f + 0.22f * lane) + f * 0.618034f;
        const float age = clock - std::floor(clock);
        const float angle = f * 2.399963f + time * 1.25f + age * 2.2f * (i % 2 ? 1.0f : -1.0f);
        const float radius = R * (0.96f - 0.60f * age) * (0.90f + 0.10f * std::sin(f + time * 1.4f));
        const float y = -20.0f + age * R * (0.55f + 0.30f * lane) + 12.0f * std::sin(f * 2.1f + time * 1.8f);
        const float c = std::cos(angle), s = std::sin(angle);
        const vec3f head(c * radius, y, s * radius);
        const vec3f tail(c * (radius + R * 0.030f), y - 12.0f - 22.0f * (1.0f - age),
                         s * (radius + R * 0.030f));
        const float alpha = lit * std::sin(3.14159265f * age) * 0.78f;
        const TColorF hue = i % 3 == 0 ? ember : (i % 3 == 1 ? magenta : ice);
        AddBeamSegment(light, tail, head, R * 0.006f + 2.2f, hue, 0.0f, alpha, additive, 2);
    }

    // Faint violet cracks pulse across the throat around the crest.
    for (int i = 0; i < 8; ++i)
    {
        const float f = float(i);
        const float beat = 0.5f + 0.5f * std::sin(time * (2.6f + 0.30f * float(i % 3)) + f * 1.9f);
        const float alpha = lit * (0.12f + 0.20f * beat);
        if ( alpha <= 0.01f )
            continue;
        const float base = f * TAU / 8.0f + time * 0.09f + 0.22f * std::sin(f * 2.7f);
        vec3f prev;
        constexpr int CRACK_STEPS = 4;
        for (int s = 0; s <= CRACK_STEPS; ++s)
        {
            const float u = float(s) / CRACK_STEPS;
            const float angle = base + 0.28f * std::sin(f * 1.3f + u * 4.0f) * u;
            const float radius = R * (0.24f + 0.68f * u);
            const vec3f point(std::cos(angle) * radius,
                              -3.0f - 8.0f * u + 4.0f * std::sin(f * 1.1f + u * 5.0f),
                              std::sin(angle) * radius);
            if ( s > 0 )
            {
                const float fade = alpha * (1.0f - 0.45f * u);
                AddBeamSegment(light, prev, point, R * 0.004f + 1.5f, (i % 2) ? magenta : violet,
                               fade, fade, additive, 2);
            }
            prev = point;
        }
    }

    // The whole crest scales with the ring, so emblem and ring span the same area.
    BuildBlackSectCrest(core, light, R * BLACK_SECT_CREST_SCALE, opacity, 0.35f + 0.55f * glow,
                        time * 0.22f, below, additive);
}

// Point of a wreck's fall. The start, bend and end share their x/z, so the
// quadratic curve is a straight vertical drop with gravity-like acceleration.
vec3d MissilePoint(const Cast::TLaserStrike &strike, float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    const float r = 1.0f - t;
    return strike.start * (r * r) + strike.via * (2.0f * r * t) + strike.end * (t * t);
}

// A small dark rift above each target where its wreck enters the vertical fall.
void AddWreckDropRift(TMesh &core, TMesh &light, const vec3f &startLocal, float ringR,
                      float t, uint32_t seed, float time, float fade, bool additive)
{
    const float leave = 1.0f - Smooth(t * 0.85f);
    if ( fade <= 0.003f || leave <= 0.003f || ringR <= 1.0f )
        return;
    const TColorF shade(0.015f, 0.006f, 0.030f);
    const TColorF violet(0.54f, 0.20f, 0.94f);
    const TColorF magenta(0.90f, 0.26f, 0.58f);
    const TColorF ice(0.88f, 0.78f, 1.0f);
    AddHorizontalDisc(core, startLocal, ringR * 0.95f, 20, WithAlpha(shade, fade * leave * 0.78f),
                      WithAlpha(shade, 0.0f));
    const float spin = static_cast<float>(seed % 1024) * (TAU / 1024.0f) + time * 1.3f;
    const float pulse = 0.72f + 0.28f * std::sin(time * 9.0f + static_cast<float>(seed % 17));
    const float lit = fade * leave * pulse;
    AddLaserRing(light, startLocal + vec3f(0.0f, -6.0f, 0.0f), ringR, ringR * 0.10f, 20, spin,
                 0.0f, 0.0f, violet, lit * 0.85f, additive);
    AddLaserRing(light, startLocal + vec3f(0.0f, -8.0f, 0.0f), ringR * 0.62f, ringR * 0.045f, 14, -spin * 1.7f,
                 0.0f, 0.0f, ice, lit * 0.65f, additive, 1.0f);
    AddLaserRing(light, startLocal + vec3f(0.0f, -2.0f, 0.0f), ringR * 1.18f, ringR * 0.035f, 16, spin * 0.6f,
                 0.0f, 0.0f, magenta, lit * 0.42f, additive, 1.0f);
    for (int i = 0; i < 2; ++i)
    {
        const float a0 = spin + i * TAU / 2.0f;
        const float a1 = a0 + 0.55f + 0.25f * static_cast<float>((seed >> (i * 4)) & 3u) / 3.0f;
        const vec3f from = startLocal + vec3f(std::cos(a0) * ringR, -8.0f + 4.0f * i,
                                              std::sin(a0) * ringR);
        const vec3f to = startLocal + vec3f(std::cos(a1) * ringR * 0.72f, -14.0f,
                                            std::sin(a1) * ringR * 0.72f);
        AddVioletArc(light, from, to, seed + i * 131u, 3, ringR * 0.24f, ringR * 0.040f,
                     lit * 0.48f, additive);
    }
}

// Landing bursts of the scrap rain: expanding shockwave, fire, smoke and debris.
void BuildScrapImpacts(TMesh &core, TMesh &light, const Cast &cast, const vec3d &emitter,
                       float time, float farFade, bool additive)
{
    const TColorF ember(1.0f, 0.55f, 0.20f);
    const TColorF magenta(0.90f, 0.25f, 0.58f);
    const TColorF violet(0.54f, 0.20f, 0.94f);
    const TColorF smoke(0.12f, 0.08f, 0.15f);
    for (const auto &impact : cast.scrapImpacts)
    {
        if ( impact.life <= 0 )
            continue;
        const float t = std::clamp(static_cast<float>(impact.age) / impact.life, 0.0f, 1.0f);
        const float fade = (1.0f - Smooth(t)) * farFade;
        if ( fade <= 0.004f )
            continue;
        const vec3f local = impact.pos - emitter;
        const float ease = 1.0f - (1.0f - t) * (1.0f - t);
        const float radius = impact.radius;
        AddLaserRing(light, local + vec3f(0.0f, -8.0f, 0.0f), radius * (0.22f + 1.0f * ease),
                     std::max(2.0f, 15.0f * (1.0f - t)), 32, static_cast<float>(impact.seed % 19),
                     0.0f, 0.0f, t < 0.32f ? ember : magenta, fade * 0.88f, additive);
        AddLaserRing(light, local, radius * (0.16f + 0.70f * ease),
                     std::max(1.5f, 8.0f * (1.0f - t)), 24, -time * 1.4f,
                     0.0f, 0.0f, violet, fade * 0.56f, additive, 1.0f);
        const float plume = (95.0f + 135.0f * ease) * (1.0f - 0.30f * t);
        AddBeamSegment(light, local, local + vec3f(0.0f, -plume, 0.0f),
                       radius * 0.20f * (1.0f - 0.45f * t), ember, fade * 0.54f, 0.0f, additive, 2);
        AddBeamSegment(light, local + vec3f(0.0f, -18.0f, 0.0f),
                       local + vec3f(0.0f, -plume * 0.88f, 0.0f),
                       radius * 0.09f * (1.0f - 0.35f * t), violet, fade * 0.42f, 0.0f, additive, 2);
        AddBeamSegment(core, local + vec3f(0.0f, -12.0f, 0.0f),
                       local + vec3f(0.0f, -plume * 1.25f, 0.0f),
                       radius * 0.32f * (0.5f + 0.5f * ease), smoke, fade * 0.38f, 0.0f, false, 2);
        const float sparkT = Smooth(t * 1.05f);
        if ( sparkT >= 1.0f )
            continue;
        for (int k = 0; k < 10; ++k)
        {
            const uint32_t bits = (impact.seed + uint32_t(k) * 3266489917u) * 668265263u;
            const float angle = float(bits & 511u) * (TAU / 512.0f);
            const float reach = radius * (0.55f + 0.80f * float((bits >> 9) & 255u) / 255.0f) * sparkT;
            const float arc = radius * (0.35f + 0.55f * float((bits >> 17) & 127u) / 127.0f);
            const float height = -arc * 4.0f * sparkT * (1.0f - sparkT);
            const vec3f head(local.x + std::cos(angle) * reach, local.y + height,
                             local.z + std::sin(angle) * reach);
            const float trail = radius * 0.16f * (1.0f - 0.45f * sparkT);
            const vec3f tail = head - vec3f(std::cos(angle) * trail, trail * 0.30f, std::sin(angle) * trail);
            const TColorF hue = k % 3 == 0 ? ember : (k % 3 == 1 ? magenta : violet);
            const float alpha = fade * (1.0f - sparkT);
            AddBeamSegment(light, tail, head, std::max(2.2f, radius * 0.025f * (1.0f - 0.40f * sparkT)), hue,
                           alpha * 0.30f, alpha * 0.95f, additive, 2);
        }
    }
}

// One joint of a tapered limb; `first` starts a new limb.
struct Joint
{
    float x, y, halfWidth;
    bool first;
};

// Every limb is a tapered ribbon in three layers: a wide halo, the translucent
// flesh and a bright rib.
void AddViewLimbs(TMesh &mesh, const Joint *joints, size_t count, float R, const TColorF &halo,
                  const TColorF &flesh, const TColorF &rib, float fleshLight, float opacity, bool additive)
{
    enum Layer { HALO, FLESH, RIB, LAYER_COUNT };
    for (int layer = HALO; layer < LAYER_COUNT; ++layer)
    {
        for (size_t i = 0; i < count; ++i)
        {
            const Joint &at = joints[i];
            const Joint &from = at.first ? at : joints[i - 1];
            const Joint &to = i + 1 < count && !joints[i + 1].first ? joints[i + 1] : at;
            const float dx = to.x - from.x, dy = to.y - from.y;
            const float side = R / std::max(0.001f, std::sqrt(dx * dx + dy * dy));
            const vec3f pos(at.x * R, at.y * R, 0.0f), across(-dy * side, dx * side, 0.0f);
            const auto row = static_cast<GFX::IndexType>(mesh.Vertexes.size());
            int width = 5;
            if ( layer == FLESH )
            {
                width = 4;
                const TColorF full = LightColor(flesh, opacity * fleshLight, additive), edge = LightColor(flesh, 0.0f, additive);
                for (const float t : {-1.15f, -0.70f, 0.70f, 1.15f})
                    mesh.Vertexes.emplace_back(pos + across * (at.halfWidth * t), tUtV{}, std::fabs(t) > 1.0f ? edge : full);
            }
            else
            {
                const vec3f reach = across * (layer == HALO ? at.halfWidth + 0.09f : 0.012f + at.halfWidth * 0.22f);
                // The ribs fade where the flesh is thick: only limbs and outline stay sharp.
                const float ribLight = 0.50f * std::min(1.0f, 0.06f / at.halfWidth);
                AddViewGlowPoint(mesh, pos.x, pos.y, reach.x, reach.y, layer == HALO ? halo : rib,
                                 opacity * (layer == HALO ? 0.34f : ribLight), additive);
            }
            if ( !at.first )
                JoinRows(mesh, row, width);
        }
    }
}

// Stylized Sulgogar crest, floating in the dark throat of the Spore Portal: a
// steel-blue ring crossed by three teal blades that turn with the vortex.
// `viewer` is the camera seen from the portal: the crest is never read mirrored.
void BuildSulgogarCrest(TMesh &light, float size, float opacity, float time, const vec3f &viewer, bool additive)
{
    static const Joint blade[] = {
        {-0.96f, -1.25f, 0.040f, true}, {-0.78f, -1.16f, 0.140f, false}, {-0.62f, -0.97f, 0.190f, false},
        {-0.53f, -0.72f, 0.205f, false}, {-0.49f, -0.47f, 0.200f, false}, {-0.42f, -0.26f, 0.170f, false},
        {-0.30f, -0.10f, 0.115f, false}, {-0.16f, -0.02f, 0.030f, false}
    };
    constexpr int BLADES = 3;
    const TColorF steel(0.24f, 0.52f, 0.84f);
    const TColorF abyss(0.02f, 0.40f, 0.30f);
    const TColorF teal(0.16f, 0.90f, 0.60f);
    const TColorF foam(0.62f, 1.0f, 0.84f);
    const float R = size * 0.38f;
    const float lit = opacity * (0.92f + 0.08f * std::sin(time * 1.9f));
    const size_t start = light.Vertexes.size();

    AddViewRing(light, R, R * 0.20f, 64, 0.0f, steel, lit * 0.22f, additive);
    AddViewBand(light, R * 0.89f, R * 1.11f, 64, 0.0f, LightColor(steel, lit * 0.36f, additive),
                LightColor(steel, lit * 0.24f, additive));
    for (int i = 0; i < BLADES; ++i)
    {
        const float turn = TAU * i / BLADES;
        const float c = std::cos(turn), s = std::sin(turn);
        const size_t first = light.Vertexes.size();
        AddViewLimbs(light, blade, std::size(blade), R, abyss, teal, foam, 0.48f, lit * 0.85f, additive);
        PlaceViewMesh(light, first, vec3f(), vec3f(c, s, 0.0f), vec3f(-s, c, 0.0f));
    }

    // Same banked plane as Orbit().
    const bool below = viewer.y - 0.18f * viewer.x + 0.37f * viewer.z > 0.0f;
    const float c = std::cos(time * 0.22f), s = std::sin(time * 0.22f);
    const vec3f east(1.0f, 0.18f, 0.0f), north = vec3f(0.0f, -0.37f, 1.0f) * (below ? 1.0f : -1.0f);
    PlaceViewMesh(light, start, vec3f(), east * c + north * s, north * c - east * s);
}

// Stylized Mykonian emblem: the clawed creature glows inside the storm cloud
// like a hologram and always faces the camera, as the cloud puffs do.
void BuildMykonianCrest(TMesh &light, const mat3x3 &viewRot, const vec3f &center, float R,
                        float opacity, float time, bool additive)
{
    if ( opacity <= 0.003f )
        return;
    static const Joint joints[] = {
        // horn, brow and jaw
        {-0.35f, -1.01f, 0.006f, true}, {-0.49f, -0.76f, 0.047f, false}, {-0.66f, -0.57f, 0.071f, false}, {-0.86f, -0.41f, 0.076f, false},
        {-0.82f, -0.24f, 0.071f, false}, {-0.76f, -0.06f, 0.059f, false}, {-0.86f, 0.03f, 0.018f, false},
        // shell
        {-0.79f, -0.45f, 0.012f, true}, {-0.50f, -0.54f, 0.118f, false}, {-0.18f, -0.57f, 0.165f, false}, {0.12f, -0.55f, 0.153f, false},
        {0.29f, -0.39f, 0.118f, false}, {0.36f, -0.12f, 0.071f, false}, {0.45f, 0.17f, 0.012f, false},
        // back
        {-0.74f, -0.24f, 0.012f, true}, {-0.44f, -0.24f, 0.176f, false}, {-0.12f, -0.25f, 0.224f, false}, {0.16f, -0.23f, 0.176f, false},
        {0.31f, -0.08f, 0.018f, false},
        // chest
        {-0.77f, 0.02f, 0.012f, true}, {-0.50f, 0.10f, 0.200f, false}, {-0.18f, 0.12f, 0.247f, false}, {0.06f, 0.22f, 0.200f, false},
        {0.25f, 0.43f, 0.047f, false},
        // spine and middle leg
        {-0.04f, -0.41f, 0.018f, true}, {0.01f, -0.14f, 0.200f, false}, {-0.05f, 0.18f, 0.235f, false}, {-0.13f, 0.48f, 0.141f, false},
        {-0.13f, 0.71f, 0.094f, false}, {-0.11f, 1.02f, 0.006f, false},
        // front leg
        {-0.74f, -0.08f, 0.012f, true}, {-0.68f, 0.18f, 0.118f, false}, {-0.72f, 0.48f, 0.100f, false}, {-0.69f, 0.65f, 0.065f, false},
        {-0.57f, 0.84f, 0.006f, false},
        // front claw
        {-0.75f, 0.39f, 0.059f, true}, {-0.82f, 0.55f, 0.047f, false}, {-0.82f, 0.68f, 0.006f, false},
        // rear leg
        {0.01f, 0.25f, 0.018f, true}, {0.19f, 0.44f, 0.082f, false}, {0.29f, 0.62f, 0.065f, false}, {0.32f, 0.80f, 0.047f, false},
        {0.34f, 1.01f, 0.006f, false},
        // tail
        {0.16f, 0.38f, 0.018f, true}, {0.38f, 0.59f, 0.065f, false}, {0.56f, 0.65f, 0.053f, false}, {0.68f, 0.74f, 0.071f, false},
        {0.88f, 0.74f, 0.065f, false}, {1.06f, 0.66f, 0.047f, false}, {1.19f, 0.84f, 0.006f, false},
        // arm
        {0.31f, -0.35f, 0.024f, true}, {0.40f, -0.17f, 0.065f, false}, {0.51f, 0.04f, 0.041f, false}, {0.56f, 0.39f, 0.006f, false},
        // hook
        {0.40f, -0.18f, 0.035f, true}, {0.45f, -0.30f, 0.035f, false}, {0.56f, -0.31f, 0.006f, false}
    };
    const TColorF deep(0.08f, 0.16f, 1.0f);
    const TColorF azure(0.20f, 0.32f, 1.0f);
    const TColorF ice(0.68f, 0.80f, 1.0f);
    const size_t start = light.Vertexes.size();

    // Skull dome, drawn round the origin and then moved into the head.
    AddViewBand(light, 0.0f, R * 0.26f, 20, 0.0f, LightColor(ice, opacity * 0.85f, additive),
                LightColor(azure, 0.0f, additive));
    PlaceViewMesh(light, start, vec3f(-0.52f * R, -0.36f * R, 0.0f), vec3f(1.0f, 0.0f, 0.0f), vec3f(0.0f, 1.0f, 0.0f));

    AddViewLimbs(light, joints, std::size(joints), R, deep, azure, ice, 0.40f,
                 opacity * (0.90f + 0.10f * std::sin(time * 2.6f)), additive);
    PlaceViewMesh(light, start, center, viewRot.AxisX(), viewRot.AxisY());
}

// Open light cone from the emblem down onto the target area.
void AddLightCone(TMesh &mesh, const vec3f &top, float topR, const vec3f &bottom, float bottomR,
                  int sides, float rotation, const TColorF &hue, float topAlpha, float bottomAlpha,
                  bool additive)
{
    if ( sides < 3 || (topAlpha <= 0.002f && bottomAlpha <= 0.002f) )
        return;
    const TColorF ct = LightColor(hue, topAlpha, additive);
    const TColorF cb = LightColor(hue, bottomAlpha, additive);
    for (int i = 0; i < sides; ++i)
    {
        const float a0 = rotation + TAU * i / sides;
        const float a1 = rotation + TAU * (i + 1) / sides;
        const float c0 = std::cos(a0), s0 = std::sin(a0);
        const float c1 = std::cos(a1), s1 = std::sin(a1);
        const vec3f t0 = top + vec3f(c0 * topR, 0.0f, s0 * topR);
        const vec3f t1 = top + vec3f(c1 * topR, 0.0f, s1 * topR);
        const vec3f b0 = bottom + vec3f(c0 * bottomR, 0.0f, s0 * bottomR);
        const vec3f b1 = bottom + vec3f(c1 * bottomR, 0.0f, s1 * bottomR);
        AddGradQuad(mesh, t0, t1, b1, b0, ct, ct, cb, cb);
    }
}

void BuildSanctaCruxPortalCore(TMesh &mesh, float R, float time, float opacity,
                               float charge, float collapse)
{
    (void)collapse;
    const float c = std::max(0.0f, std::min(1.0f, charge));
    const TColorF iron(0.030f, 0.028f, 0.036f);
    const TColorF stone(0.10f, 0.085f, 0.075f);
    const TColorF stoneRib(0.17f, 0.14f, 0.105f);
    const TColorF brassDark(0.26f, 0.18f, 0.065f);

    // Recessed iron disc and stone bevel rings.
    AddViewBand(mesh, 0.0f, R * 0.92f, 64, 0.0f, WithAlpha(iron, opacity * 0.96f), WithAlpha(iron, opacity * 0.92f));
    AddViewBand(mesh, R * 0.20f, R * 0.27f, 48, 0.0f, WithAlpha(stone, opacity * 0.80f), WithAlpha(stoneRib, opacity * 0.90f));
    AddViewBand(mesh, R * 0.58f, R * 0.62f, 48, 0.0f, WithAlpha(stone, opacity * 0.55f), WithAlpha(stoneRib, opacity * 0.82f));

    // Stone rose tracery ribs.
    for (int i = 0; i < 12; ++i)
    {
        const float a = TAU * i / 12.0f + 0.015f * std::sin(time * 0.4f + i);
        AddViewSectorQuad(mesh, a, 0.024f, 0.038f, R * 0.28f, R * 0.90f, WithAlpha(stoneRib, opacity * 0.82f));
    }

    // Gothic points turning inward around the rim.
    for (int i = 0; i < 12; ++i)
    {
        const float a = TAU * i / 12.0f + TAU / 24.0f;
        const float baseR = R * 0.92f, tipR = R * 0.69f;
        AddFlatTri(mesh,
                   vec3f(std::cos(a - 0.105f) * baseR, std::sin(a - 0.105f) * baseR, 0.0f),
                   vec3f(std::cos(a + 0.105f) * baseR, std::sin(a + 0.105f) * baseR, 0.0f),
                   vec3f(std::cos(a) * tipR, std::sin(a) * tipR, 0.0f),
                   WithAlpha(stone, opacity * 0.78f));
    }

    // Outer stone rim and slow-turning brass gear ring with sixteen teeth.
    AddViewBand(mesh, R * 0.90f, R * 0.99f, 64, 0.0f, WithAlpha(stone, opacity * 0.96f), WithAlpha(stoneRib, opacity * 0.88f));
    const float gear = time * (0.12f + 0.53f * c);
    AddViewBand(mesh, R * 1.00f, R * 1.09f, 64, gear, WithAlpha(brassDark, opacity * 0.92f), WithAlpha(brassDark, opacity * 0.86f));
    for (int i = 0; i < 16; ++i)
        AddViewSectorQuad(mesh, gear + TAU * i / 16.0f, 0.070f, 0.050f, R * 1.08f, R * 1.19f,
                          WithAlpha(brassDark, opacity * 0.90f));

    // Stylized Taer shield base in the center of the rose window.
    vec3f crestOuter[SANCTA_CREST_POINTS], crestInner[SANCTA_CREST_POINTS];
    BuildSanctaCrestOutline(R, crestOuter, 1.0f);
    BuildSanctaCrestOutline(R, crestInner, 0.82f);
    AddViewPolygonFan(mesh, crestOuter, SANCTA_CREST_POINTS,
                      WithAlpha(TColorF(0.16f, 0.09f, 0.04f), opacity * 0.97f));
    AddViewPolygonFan(mesh, crestInner, SANCTA_CREST_POINTS,
                      WithAlpha(TColorF(0.022f, 0.018f, 0.026f), opacity * 0.97f));
}

void BuildSanctaCruxPortalLight(TMesh &mesh, float R, float time, float opacity,
                                float charge, float openFlash, float wavePulse,
                                float collapse, bool additive)
{
    const TColorF gold(1.0f, 0.78f, 0.30f);
    const TColorF ivory(1.0f, 0.96f, 0.82f);
    const TColorF amber(1.0f, 0.52f, 0.14f);
    const TColorF pale(0.98f, 0.88f, 0.56f);
    const float c = std::max(0.0f, std::min(1.0f, charge));
    const float flash = std::max(0.0f, std::min(1.0f, openFlash));
    const float pulse = std::max(0.0f, std::min(1.0f, wavePulse));
    const float live = std::max(0.0f, 1.0f - collapse);
    const float t = time;

    // Dry god-ray fan behind the wheel: stepped lengths, crisp edges, fade to tip.
    const float rayPower = opacity * live * (0.50f + 0.48f * c + 0.65f * flash + 0.25f * pulse);
    for (int i = 0; i < 24; ++i)
    {
        const float a = t * 0.075f + TAU * i / 24.0f;
        const float lane = (float)((i * 7) % 5) / 4.0f;
        const float len = R * (0.20f + 0.16f * lane + 0.24f * c + 0.44f * flash + 0.10f * pulse) *
                          (1.0f - 0.35f * collapse);
        const float flicker = 0.78f + 0.22f * std::sin(t * 2.1f + i * 1.9f);
        const float alpha = std::min(1.0f, rayPower * flicker * (0.62f + 0.20f * (i % 3)));
        const float r0 = R * 1.16f;
        AddViewWedge(mesh, a, r0, r0 + len * 1.10f, R * 0.040f, R * 0.005f, amber, alpha * 0.34f, additive);
        AddViewWedge(mesh, a, r0, r0 + len, R * 0.018f, R * 0.002f, i % 3 == 0 ? ivory : gold,
                     alpha * 0.72f, additive);
    }

    // Rose tracery rings, spokes and pointed glass arches kept outside the crest.
    const float ringA = opacity * live * (0.25f + 0.34f * c + 0.25f * flash + 0.30f * pulse);
    AddViewRing(mesh, R * 0.70f, R * 0.024f, 48, -t * 0.20f, gold, ringA * 0.95f, additive);
    AddViewRing(mesh, R * 0.81f, R * 0.016f, 48, t * 0.16f, amber, ringA * 0.72f, additive, true);
    AddViewRing(mesh, R * 0.90f, R * 0.020f, 64, -t * 0.11f, gold, ringA * 0.90f, additive);
    for (int i = 0; i < 12; ++i)
    {
        const float a = TAU * i / 12.0f;
        const float ca = std::cos(a), sa = std::sin(a);
        const float flick = 0.80f + 0.20f * std::sin(t * 2.6f + i * 2.3f);
        AddViewGlowLine(mesh, ca * R * 0.71f, sa * R * 0.71f, ca * R * 0.89f, sa * R * 0.89f,
                        R * 0.011f, gold, ringA * 0.65f * flick, ringA * 0.92f * flick, additive);
        const float aL = a - 0.105f, aR = a + 0.105f;
        const float tipR = R * 0.965f, baseR = R * 0.83f;
        const float archA = ringA * (0.55f + 0.25f * c) * flick;
        AddViewGlowLine(mesh, std::cos(aL) * baseR, std::sin(aL) * baseR,
                        ca * tipR, sa * tipR, R * 0.009f, ivory, archA * 0.75f, archA, additive);
        AddViewGlowLine(mesh, std::cos(aR) * baseR, std::sin(aR) * baseR,
                        ca * tipR, sa * tipR, R * 0.009f, ivory, archA * 0.75f, archA, additive);
    }

    // Rotating brass crown: winds up during countdown and keeps its speed once open.
    const float gear = t * (0.12f + 0.53f * c);
    const float rivetA = opacity * live * (0.42f + 0.42f * c + 0.25f * pulse);
    for (int i = 0; i < 16; ++i)
    {
        const float a = gear + TAU * i / 16.0f;
        const float cr = std::cos(a), sr = std::sin(a);
        const float rr = R * 1.045f;
        const float cx = cr * rr, cy = sr * rr;
        const float rv = R * (0.024f + 0.008f * std::sin(t * 3.1f + i));
        AddViewGlowLine(mesh, cx - cr * rv, cy - sr * rv, cx + cr * rv, cy + sr * rv,
                        R * 0.016f, gold, rivetA * 0.80f, rivetA * 0.80f, additive);
        AddViewGlowLine(mesh, cx + sr * rv, cy - cr * rv, cx - sr * rv, cy + cr * rv,
                        R * 0.010f, ivory, rivetA, rivetA, additive);
        const float glint = rivetA * (0.55f + 0.45f * std::sin(t * 4.0f + i * 2.7f));
        AddViewGlowLine(mesh, cr * R * 1.12f, sr * R * 1.12f, cr * R * 1.185f, sr * R * 1.185f,
                        R * 0.012f, pale, 0.0f, glint * 0.80f, additive);
    }

    // Stylized glowing Taer crest: bronze rim, copper/gold cross and ivory core
    // (the dark shield base lives in the core mesh).
    const float crestBoost = std::min(1.0f, 0.42f + 0.30f * c + 0.45f * flash + 0.34f * pulse);
    const float crestA = opacity * live * crestBoost;
    const TColorF copper(0.86f, 0.40f, 0.14f);
    vec3f crestOuter[SANCTA_CREST_POINTS], crestInner[SANCTA_CREST_POINTS];
    BuildSanctaCrestOutline(R, crestOuter, 1.0f);
    BuildSanctaCrestOutline(R, crestInner, 0.82f);
    for (int i = 0; i < SANCTA_CREST_POINTS; ++i)
    {
        const int n = (i + 1) % SANCTA_CREST_POINTS;
        AddViewGlowLine(mesh, crestOuter[i].x, crestOuter[i].y, crestOuter[n].x, crestOuter[n].y,
                        R * 0.020f, amber, crestA * 0.35f, crestA * 0.35f, additive);
        AddViewGlowLine(mesh, crestOuter[i].x, crestOuter[i].y, crestOuter[n].x, crestOuter[n].y,
                        R * 0.009f, gold, crestA * 0.85f, crestA * 0.85f, additive);
        AddViewGlowLine(mesh, crestInner[i].x, crestInner[i].y, crestInner[n].x, crestInner[n].y,
                        R * 0.005f, pale, crestA * 0.42f, crestA * 0.42f, additive);
    }
    const float topY = -R * 0.29f, bottomY = R * 0.31f;
    const float barY = -R * 0.10f, leftX = -R * 0.24f, rightX = R * 0.24f;
    AddViewGlowLine(mesh, 0.0f, topY - R * 0.03f, 0.0f, bottomY + R * 0.03f, R * 0.105f, amber,
                    crestA * 0.34f, crestA * 0.28f, additive);
    AddViewGlowLine(mesh, leftX - R * 0.03f, barY, rightX + R * 0.03f, barY, R * 0.100f, amber,
                    crestA * 0.28f, crestA * 0.34f, additive);
    AddViewGlowLine(mesh, 0.0f, topY, 0.0f, bottomY, R * 0.052f, copper, crestA * 0.86f, crestA * 0.78f, additive);
    AddViewGlowLine(mesh, leftX, barY, rightX, barY, R * 0.050f, copper, crestA * 0.78f, crestA * 0.86f, additive);
    AddViewGlowLine(mesh, 0.0f, topY + R * 0.02f, 0.0f, bottomY - R * 0.02f, R * 0.024f, gold,
                    crestA * 0.96f, crestA * 0.88f, additive);
    AddViewGlowLine(mesh, leftX + R * 0.02f, barY, rightX - R * 0.02f, barY, R * 0.024f, gold,
                    crestA * 0.88f, crestA * 0.96f, additive);
    AddViewGlowLine(mesh, 0.0f, topY + R * 0.05f, 0.0f, bottomY - R * 0.05f, R * 0.009f, ivory,
                    crestA * 0.95f, crestA * 0.85f, additive);
    const float cap = R * 0.042f;
    AddViewGlowLine(mesh, -cap, topY, cap, topY, R * 0.018f, pale, crestA * 0.80f, crestA * 0.80f, additive);
    AddViewGlowLine(mesh, -cap, bottomY, cap, bottomY, R * 0.018f, pale, crestA * 0.80f, crestA * 0.80f, additive);
    AddViewGlowLine(mesh, leftX, barY - cap, leftX, barY + cap, R * 0.018f, pale, crestA * 0.80f, crestA * 0.80f, additive);
    AddViewGlowLine(mesh, rightX, barY - cap, rightX, barY + cap, R * 0.018f, pale, crestA * 0.80f, crestA * 0.80f, additive);
    AddFlatQuad(mesh, vec3f(0.0f, R * 0.33f, 0.0f), vec3f(R * 0.035f, R * 0.37f, 0.0f),
                vec3f(0.0f, R * 0.42f, 0.0f), vec3f(-R * 0.035f, R * 0.37f, 0.0f),
                LightColor(gold, std::min(1.0f, crestA * 0.75f), additive));

    // Four short cardinal glints around the aureole.
    for (int i = 0; i < 4; ++i)
    {
        const float a = TAU * i / 4.0f;
        AddViewWedge(mesh, a, R * 0.70f, R * (0.80f + 0.03f * std::sin(t * 3.0f + i)), R * 0.032f, R * 0.003f,
                     i % 2 == 0 ? gold : ivory, crestA * 0.62f, additive);
    }

    // Aperture pulse around the crest when the light strikes.
    if ( pulse > 0.01f )
    {
        const float pr = R * (0.70f + 0.18f * (1.0f - pulse));
        AddViewRing(mesh, pr, R * 0.035f * (0.5f + 0.5f * pulse), 48, t * 0.7f, gold,
                    opacity * live * pulse * 0.85f, additive);
    }

    // Opening flash: expanding halo, eight long dry spikes and a thin horizontal flare.
    if ( flash > 0.01f )
    {
        const float fr = R * (0.68f + 1.35f * (1.0f - flash));
        AddViewRing(mesh, fr, R * 0.085f * flash, 64, 0.0f, ivory, opacity * flash * 0.95f, additive);
        for (int i = 0; i < 8; ++i)
        {
            const float a = TAU * i / 8.0f + 0.12f;
            AddViewWedge(mesh, a, R * 0.66f, R * (1.35f + 0.85f * flash), R * 0.050f * flash, R * 0.004f,
                         i % 2 == 0 ? ivory : gold, opacity * flash * 0.82f, additive);
        }
        const float streakW = R * 0.018f * (0.4f + 0.6f * flash);
        AddViewGlowLine(mesh, -R * 1.75f, 0.0f, R * 1.75f, 0.0f, streakW, ivory, 0.0f, opacity * flash * 0.75f, additive);
        AddViewGlowLine(mesh, -R * 1.75f, 0.0f, R * 1.75f, 0.0f, streakW, ivory, opacity * flash * 0.75f, 0.0f, additive);
    }

    // Collapse: last light expands outward as the wheel shuts.
    if ( collapse > 0.01f )
    {
        const float cr = R * (0.88f + 0.95f * collapse);
        AddViewRing(mesh, cr, R * 0.070f * (1.0f - 0.5f * collapse), 48, -t, gold,
                    opacity * std::sin(3.14159265f * collapse) * 0.65f, additive);
    }
}

// Lowers the part of a light mesh lying on the ground onto the terrain as it is
// now: a beam that digs a crater goes on burning at the bottom of it.
// The mesh is relative to anchor; only vertices this close to its plane move.
void DrapeLightOnTerrain(TMesh &mesh, NC_STACK_ypaworld &world, const vec3d &anchor, float radius)
{
    constexpr int RINGS = 14;
    constexpr int SECTORS = 48;
    constexpr float GROUND_BAND = 40.0f;
    if ( radius <= 1.0f || world.TerrainCraterRegionVersion(anchor, radius) == 0 )
        return;

    std::array<float, (RINGS + 1) * SECTORS> drop{};
    for (int r = 0; r <= RINGS; ++r)
        for (int s = 0; s < SECTORS; ++s)
        {
            const float a = TAU * s / SECTORS;
            const vec3d rest = anchor + vec3d(std::cos(a), 0.0, std::sin(a)) * (radius * r / RINGS);
            drop[r * SECTORS + s] = static_cast<float>(world.TerrainCraterSurfacePoint(rest).y - rest.y);
        }

    for (auto &vertex : mesh.Vertexes)
    {
        if ( std::fabs(vertex.Pos.y) > GROUND_BAND )
            continue;
        const float ring = std::min<float>(RINGS, std::hypot(vertex.Pos.x, vertex.Pos.z) / radius * RINGS);
        const int r0 = std::min(RINGS - 1, static_cast<int>(ring));
        const float turn = std::atan2(vertex.Pos.z, vertex.Pos.x) / TAU;
        const float sector = (turn < 0.0f ? turn + 1.0f : turn) * SECTORS;
        const int s0 = static_cast<int>(sector) % SECTORS;
        const int s1 = (s0 + 1) % SECTORS;
        const float fr = ring - r0, fs = sector - std::floor(sector);
        const float inner = drop[r0 * SECTORS + s0] * (1.0f - fs) + drop[r0 * SECTORS + s1] * fs;
        const float outer = drop[(r0 + 1) * SECTORS + s0] * (1.0f - fs) + drop[(r0 + 1) * SECTORS + s1] * fs;
        vertex.Pos.y += inner + (outer - inner) * fr;
    }
}

// Ground-level holy pyre at the centre of Sancta Crux: a burning ember bed and
// layered flame tongues that receive the central beam and the long light shafts.
void AddSanctaCruxGroundPyre(TMesh &mesh, float zoneR, float beam, float time, bool additive)
{
    const TColorF whiteHot(1.0f, 0.98f, 0.86f);
    const TColorF ivory(1.0f, 0.92f, 0.66f);
    const TColorF gold(1.0f, 0.72f, 0.22f);
    const TColorF amber(1.0f, 0.40f, 0.07f);
    const TColorF ember(1.0f, 0.24f, 0.04f);
    const float pyreR = zoneR * SANCTA_PYRE_RADIUS;
    const float pyreH = zoneR * SANCTA_PYRE_HEIGHT;
    const float baseY = -5.0f;
    const vec3f base(0.0f, baseY, 0.0f);

    // Ember bed: a warm pool, a hot inner core and two turning rings.
    AddLightCone(mesh, base, pyreR * 1.12f, base + vec3f(0.0f, 1.0f, 0.0f), pyreR * 0.86f,
                 48, time * 0.10f, amber, 0.0f, beam * 0.16f, additive);
    AddLightCone(mesh, base + vec3f(0.0f, 0.5f, 0.0f), pyreR * 0.88f,
                 base + vec3f(0.0f, 1.5f, 0.0f), pyreR * 0.10f,
                 40, -time * 0.08f, gold, beam * 0.17f, beam * 0.26f, additive);
    AddLightCone(mesh, base + vec3f(0.0f, 1.0f, 0.0f), pyreR * 0.42f,
                 base + vec3f(0.0f, 2.0f, 0.0f), pyreR * 0.06f,
                 32, time * 0.16f, ivory, beam * 0.20f, beam * 0.30f, additive);
    AddLaserRing(mesh, base + vec3f(0.0f, 2.0f, 0.0f), pyreR * 0.98f, 20.0f, 48,
                 time * 0.22f, 0.0f, 0.0f, gold, beam * 0.74f, additive, 1.0f);
    AddLaserRing(mesh, base + vec3f(0.0f, 3.0f, 0.0f), pyreR * 0.70f, 12.0f, 36,
                 -time * 0.38f, 0.0f, 0.0f, ivory, beam * 0.58f, additive, 1.0f);

    const auto tongue = [&](float angle, float baseRadius, float height, float width, float flare,
                            float swirl, float phase, const TColorF &outer, const TColorF &body,
                            const TColorF &core)
    {
        constexpr int POINTS = 5;
        const float flicker = 0.74f + 0.18f * std::sin(time * 8.7f + phase * 1.9f)
                                   + 0.08f * std::sin(time * 15.1f + phase * 0.7f);
        vec3f points[POINTS];
        for (int p = 0; p < POINTS; ++p)
        {
            const float s = float(p) / (POINTS - 1);
            const float curl = std::sin(time * 4.1f + phase * 1.7f + s * 4.6f) * (0.05f + 0.16f * s);
            const float a = angle + swirl * s + curl;
            const float r = baseRadius + flare * (0.28f * s + 0.72f * s * s)
                          + std::sin(time * 5.3f + phase * 2.3f + s * 5.2f) * flare * 0.14f * s;
            const float y = baseY - height * flicker * s
                          - 5.0f * s * std::sin(time * 7.1f + phase + s * 3.0f);
            points[p] = vec3f(std::cos(a) * r, y, std::sin(a) * r);
        }
        const auto envelope = [](float s)
        {
            return (1.0f - Smooth(s)) * (0.55f + 0.45f * Smooth(std::min(1.0f, s * 3.0f)));
        };
        for (int p = 0; p + 1 < POINTS; ++p)
        {
            const float s0 = float(p) / (POINTS - 1), s1 = float(p + 1) / (POINTS - 1);
            const float a0 = beam * flicker * envelope(s0);
            const float a1 = beam * flicker * envelope(s1);
            const float w0 = width * (1.0f - 0.70f * s0);
            const float w1 = width * (1.0f - 0.70f * s1);
            const float hw = 0.5f * (w0 + w1);
            AddBeamSegment(mesh, points[p], points[p + 1], hw * 2.15f, outer,
                           a0 * 0.20f, a1 * 0.20f, additive, 2);
            AddBeamSegment(mesh, points[p], points[p + 1], hw * 0.95f, body,
                           a0 * 0.50f, a1 * 0.50f, additive, 2);
            AddBeamSegment(mesh, points[p], points[p + 1], hw * 0.37f, core,
                           a0 * 0.78f, a1 * 0.78f, additive, 2);
        }
    };

    // Outer crown: low broad tongues flaring out from the ember bed.
    constexpr int OUTER_TONGUES = 18;
    for (int i = 0; i < OUTER_TONGUES; ++i)
    {
        const float f = float(i);
        const float lane = float(i % 3) / 2.0f;
        const float angle = TAU * f / OUTER_TONGUES + 0.24f * std::sin(f * 1.9f) + time * 0.10f;
        tongue(angle, pyreR * (0.78f + 0.18f * lane), pyreH * (0.34f + 0.16f * lane),
               pyreR * (0.105f + 0.025f * lane), pyreR * (0.24f + 0.20f * lane),
               (i % 2 == 0 ? 1.0f : -1.0f) * (0.10f + 0.10f * lane), f * 1.37f + 0.4f,
               i % 3 == 0 ? amber : ember, i % 3 == 1 ? gold : amber,
               i % 2 == 0 ? ivory : gold);
    }

    // Middle ring: the body of the bonfire.
    constexpr int MID_TONGUES = 12;
    for (int i = 0; i < MID_TONGUES; ++i)
    {
        const float f = float(i);
        const float lane = float(i % 4) / 3.0f;
        const float angle = TAU * f / MID_TONGUES + 0.35f * std::sin(f * 2.7f + 1.3f) - time * 0.15f;
        tongue(angle, pyreR * (0.38f + 0.26f * lane), pyreH * (0.62f + 0.24f * lane),
               pyreR * (0.145f + 0.030f * lane), pyreR * (0.08f + 0.15f * lane),
               (i % 2 == 0 ? 1.0f : -1.0f) * (0.12f + 0.18f * lane), f * 1.91f + 2.2f,
               amber, i % 3 == 0 ? gold : amber, i % 2 == 0 ? ivory : gold);
    }

    // Core: tall white-hot tongues wrapping the lower end of the central beam.
    constexpr int CORE_TONGUES = 7;
    for (int i = 0; i < CORE_TONGUES; ++i)
    {
        const float f = float(i);
        const float lane = f / (CORE_TONGUES - 1);
        const float angle = TAU * f / CORE_TONGUES + 0.20f * std::sin(f * 2.3f) + time * 0.22f;
        tongue(angle, pyreR * (0.08f + 0.16f * lane), pyreH * (0.84f + 0.16f * lane),
               pyreR * (0.17f + 0.03f * lane), pyreR * (0.02f + 0.08f * lane),
               (i % 2 == 0 ? 1.0f : -1.0f) * (0.18f + 0.20f * lane), f * 2.41f + 4.1f,
               gold, ivory, whiteHot);
    }
}

// Sacred fire wrapping the central Sancta Crux beam: dancing flame ribbons and
// rising embers that all end in the ground pyre.
void AddSanctaCruxHolyFire(TMesh &mesh, float skyH, float zoneR, float beam, float time, bool additive)
{
    const TColorF whiteHot(1.0f, 0.98f, 0.86f);
    const TColorF ivory(1.0f, 0.92f, 0.66f);
    const TColorF gold(1.0f, 0.72f, 0.22f);
    const TColorF amber(1.0f, 0.40f, 0.07f);
    const TColorF ember(1.0f, 0.24f, 0.04f);
    const float pyreH = zoneR * SANCTA_PYRE_HEIGHT;
    const float bottomY = -pyreH * 0.72f;
    const float topY = -skyH + 8.0f;

    // Flame ribbons twist around the whole beam and sink into the pyre crown.
    constexpr int TONGUES = 8;
    for (int i = 0; i < TONGUES; ++i)
    {
        const float f = float(i);
        const float dir = (i % 2 == 0) ? 1.0f : -1.0f;
        const float baseAngle = f * TAU / TONGUES + time * dir * 0.38f;
        const TColorF outerHue = i % 3 == 0 ? amber : (i % 3 == 1 ? gold : ember);
        constexpr int STEPS = 14;
        vec3f prev;
        for (int s = 0; s <= STEPS; ++s)
        {
            const float u = float(s) / STEPS;
            const float y = bottomY + (topY - bottomY) * u;
            const float wave = std::sin(time * 4.2f + u * 10.0f + f * 1.7f);
            const float wave2 = std::cos(time * 2.8f - u * 7.0f + f * 0.9f);
            const float radius = zoneR * (0.055f + 0.035f * std::sin(u * 8.0f - time * 5.0f + f * 2.3f))
                               * (1.25f - 0.55f * u);
            const float angle = baseAngle + dir * (0.55f * u * wave + 0.25f * wave2);
            const vec3f point(std::cos(angle) * radius, y, std::sin(angle) * radius);
            if ( s > 0 )
            {
                const float mid = (s - 0.5f) / STEPS;
                const float envelope = 0.55f + 0.45f * std::sin(3.14159265f * mid);
                const float flicker = 0.72f + 0.20f * std::sin(time * 9.0f + f * 2.1f + mid * 8.0f)
                                          + 0.08f * std::sin(time * 17.0f + f + mid * 13.0f);
                const float intensity = beam * envelope * std::max(0.0f, flicker);
                const float width = zoneR * (0.024f - 0.008f * mid);
                AddBeamSegment(mesh, prev, point, width * 2.20f, outerHue,
                               intensity * 0.16f, intensity * 0.16f, additive, 2);
                AddBeamSegment(mesh, prev, point, width * 0.90f, gold,
                               intensity * 0.30f, intensity * 0.30f, additive, 2);
                AddBeamSegment(mesh, prev, point, width * 0.38f, ivory,
                               intensity * 0.46f, intensity * 0.46f, additive, 2);
            }
            prev = point;
        }
    }

    // Bright embers rise through the sacred flame.
    for (int i = 0; i < 42; ++i)
    {
        const float f = float(i);
        const float lane = float(i % 7) / 6.0f;
        const float clock = time * (0.30f + 0.12f * lane) + f * 0.618034f;
        const float age = clock - std::floor(clock);
        const float angle = f * 2.399963f + time * 0.65f + age * 2.6f;
        const float radius = zoneR * (0.035f + 0.10f * std::fabs(std::sin(f * 1.9f + 0.4f)))
                           * (0.70f + 0.80f * age);
        const float y = bottomY - skyH * 0.85f * age - 10.0f * std::sin(f * 1.4f + time * 2.0f);
        const vec3f head(std::cos(angle) * radius, y, std::sin(angle) * radius);
        const float length = 14.0f + 22.0f * (1.0f - age);
        const vec3f tail = head + vec3f(0.0f, length, 0.0f);
        const float alpha = beam * std::sin(3.14159265f * age) * 0.72f;
        const TColorF hue = i % 3 == 0 ? whiteHot : (i % 3 == 1 ? gold : amber);
        AddBeamSegment(mesh, tail, head, 2.6f + 2.2f * (1.0f - age), hue, 0.0f, alpha, additive, 2);
    }
    AddSanctaCruxGroundPyre(mesh, zoneR, beam, time, additive);
}

void BuildSanctaCruxWorldLight(TMesh &mesh,
                               const World::TSpecialAbilityProfile &ability,
                               float beamPower, float wavePulse,
                               float opacity, float time, bool additive)
{
    const TColorF gold(1.0f, 0.78f, 0.30f);
    const TColorF ivory(1.0f, 0.96f, 0.82f);
    const TColorF amber(1.0f, 0.54f, 0.15f);
    const TColorF whiteHot(1.0f, 0.99f, 0.90f);

    const float skyH = ability.EmitterHeight();
    const float zoneR = ability.AreaRadius();
    const float pyreR = zoneR * SANCTA_PYRE_RADIUS;
    const float pyreH = zoneR * SANCTA_PYRE_HEIGHT;
    const vec3f sky(0.0f, -skyH, 0.0f);
    const vec3f ground(0.0f, -4.0f, 0.0f);
    const vec3f fireCore(0.0f, -pyreH * 0.48f, 0.0f);

    if ( beamPower > 0.001f && opacity > 0.001f )
    {
        const float pulse = std::max(0.0f, std::min(1.0f, wavePulse));
        const float beam = opacity * beamPower * (0.62f + 0.38f * pulse);

        // One faint curtain on the edge of the area: additive layers add up, so
        // the inside stays clear and the units under the beam remain readable.
        AddLightCone(mesh, sky, zoneR * 0.22f, ground, zoneR, 48, time * 0.10f, amber,
                     beam * 0.05f, beam * 0.11f, additive);
        AddLightCone(mesh, sky, zoneR * 0.12f, ground, zoneR * 0.62f, 40, -time * 0.14f, gold,
                     beam * 0.04f, beam * 0.05f, additive);
        // The slim bright core ends inside the holy pyre instead of touching the ground.
        AddBeamSegment(mesh, sky, fireCore, zoneR * 0.135f, amber, beam * 0.06f, beam * 0.04f, additive, 3);
        AddBeamSegment(mesh, sky, fireCore, zoneR * 0.070f, gold, beam * 0.16f, beam * 0.12f, additive, 3);
        AddBeamSegment(mesh, sky, fireCore, zoneR * 0.022f, ivory, beam * 0.55f, beam * 0.42f, additive, 3);
        AddBeamSegment(mesh, sky, fireCore, zoneR * 0.009f, whiteHot, beam * 0.42f, beam * 0.32f, additive, 3);
        AddSanctaCruxHolyFire(mesh, skyH, zoneR, beam, time, additive);
        // The lit ground is the same cone, flattened; in bands, to follow a crater.
        constexpr int BANDS = 10;
        for (int i = 0; i < BANDS; ++i)
        {
            const float in = static_cast<float>(i) / BANDS, out = static_cast<float>(i + 1) / BANDS;
            AddLightCone(mesh, ground, zoneR * in, ground, zoneR * out, 48, 0.0f, gold,
                         beam * (0.14f - 0.07f * in), beam * (0.14f - 0.07f * out), additive);
        }

        // Twelve long light shafts turning across the area, all ending in the pyre.
        for (int i = 0; i < 12; ++i)
        {
            const float a = time * (i % 2 == 0 ? 0.12f : -0.09f) + TAU * i / 12.0f;
            const float lane = ((i * 5) % 4) / 3.0f;
            const float r = pyreR * (0.12f + 0.44f * lane);
            const float y = ground.y - pyreH * (0.20f + 0.34f * lane
                              + 0.03f * std::sin(time * 2.4f + i * 1.7f));
            const vec3f hit(ground.x + std::cos(a) * r, y, ground.z + std::sin(a) * r);
            const vec3f start(sky.x + std::cos(a) * zoneR * 0.11f, sky.y,
                              sky.z + std::sin(a) * zoneR * 0.11f);
            const float shaftA = beam * (0.15f + 0.08f * std::sin(time * 3.0f + i * 1.9f));
            AddBeamSegment(mesh, start, hit, 12.0f,
                           i % 3 == 0 ? ivory : (i % 3 == 1 ? gold : amber),
                           shaftA * 0.45f, shaftA, additive, 2);
        }

        // Illuminated target area: perimeter, pulsing inner rings and radial spokes.
        AddLaserRing(mesh, ground, zoneR, 22.0f, 64, time * 0.15f, 0.0f, 0.0f,
                     gold, beam * 0.78f, additive);
        AddLaserRing(mesh, ground, zoneR * 0.64f, 14.0f, 48, -time * 0.22f, 0.0f, 0.0f,
                     amber, beam * 0.50f, additive, 1.0f);
        AddLaserRing(mesh, ground, zoneR * (0.28f + 0.10f * std::sin(time * 5.0f)), 10.0f, 32,
                     time * 0.45f, 0.0f, 0.0f, ivory, beam * 0.50f, additive);
        for (int i = 0; i < 12; ++i)
        {
            const float a = time * 0.10f + TAU * i / 12.0f;
            const vec3f dir(std::cos(a), 0.0f, std::sin(a));
            const vec3f from = ground + dir * 70.0f - vec3f(0.0f, 4.0f, 0.0f);
            const vec3f span = dir * (zoneR * 0.98f - 70.0f) + vec3f(0.0f, 2.0f, 0.0f);
            constexpr int STEPS = 8;
            for (int s = 0; s < STEPS; ++s)
            {
                const float u0 = static_cast<float>(s) / STEPS, u1 = static_cast<float>(s + 1) / STEPS;
                AddBeamSegment(mesh, from + span * u0, from + span * u1, 10.0f, i % 2 == 0 ? gold : amber,
                               beam * 0.14f * (1.0f - u0), beam * 0.14f * (1.0f - u1), additive, 2);
            }
        }
    }
}

void AddElectricArc(TMesh &mesh, const vec3f &start, const vec3f &end, uint32_t seed,
                    int segments, float bend, float width, float intensity, bool additive,
                    bool fork = false, float sparkAge = -1.0f, float sparkOpacity = 0.0f)
{
    const bool drawArc = intensity >= 0.008f;
    const bool drawSparks = sparkAge >= 0.0f && sparkAge < 390.0f && sparkOpacity >= 0.008f;
    if (!drawArc && !drawSparks)
        return;

    const int firstFork = 2 + int(seed % 3u);
    const int secondFork = segments - 2 - int((seed >> 8) % 4u);
    const TColorF glow(0.42f, 0.57f, 1.0f);
    const TColorF filament(0.72f, 0.82f, 1.0f);
    const TColorF core(0.91f, 0.97f, 1.0f);
    const vec3f span = end - start;
    const auto offset = [&seed]()
    {
        seed = seed * 1664525u + 1013904223u;
        return float(seed >> 16) / 32767.5f - 1.0f;
    };
    vec3f previous = start;
    for (int i = 1; i <= segments; ++i)
    {
        const float u = float(i) / segments;
        vec3f next = start + span * u;
        if (i < segments)
        {
            const float taper = bend * std::sin(C_PI * u);
            next += vec3f(offset(), offset() * 0.32f, offset()) * taper;
        }
        const float thin = width * (1.0f - 0.40f * u);
        if (drawArc)
        {
            AddBeamSegment(mesh, previous, next, thin * 2.45f, glow,
                           intensity * 0.12f, intensity * 0.09f, additive, 2);
            AddBeamSegment(mesh, previous, next, thin * 0.93f, filament,
                           intensity * 0.44f, intensity * 0.36f, additive, 2);
            AddBeamSegment(mesh, previous, next, thin * 0.30f, core,
                           intensity, intensity * 0.89f, additive, 2);
        }
        if (fork && (i == firstFork || i == secondFork))
        {
            const vec3f branch = next + vec3f(offset() * bend * 2.8f,
                span.y * (i == firstFork ? 0.29f : 0.12f) + offset() * bend * 0.42f, offset() * bend * 2.8f);
            AddElectricArc(mesh, next, branch, seed, 5, bend * 0.38f, thin * 0.53f,
                           intensity * 0.51f, additive);
        }
        if (drawSparks)
        {
            // Derive two sparks from each segment without perturbing the bolt's path.
            for (unsigned j = 0; j < 2; ++j)
            {
                const uint32_t bits = (seed ^ (uint32_t(i) * 2246822519u + j * 3266489917u)) * 668265263u;
                const float along = 0.12f + 0.75f * ((bits >> 9) & 255u) / 255.0f;
                const float age = sparkAge - 28.0f * (float(i - 1) + along) / segments
                                           - float((bits >> 17) & 31u);
                const float life = 150.0f + float((bits >> 22) & 127u) * 1.4f;
                if (age <= 0.0f || age >= life)
                    continue;

                const float progress = age / life;
                const float fade = sparkOpacity * Smooth(age / 17.0f) * (1.0f - Smooth(progress));
                const float angle = float(bits & 511u) * (TAU / 512.0f);
                const vec3f outward(std::cos(angle), 0.0f, std::sin(angle));
                const float spread = 38.0f + float((bits >> 3) & 63u);
                const vec3f spark = previous + (next - previous) * along
                                  + outward * (3.0f + spread * progress)
                                  + vec3f(0.0f, 27.0f * progress * progress, 0.0f);
                const vec3f tail = spark - outward * (8.0f + 11.0f * (1.0f - progress))
                                        - vec3f(0.0f, 4.0f + 13.0f * progress, 0.0f);
                const float size = (1.7f + float((bits >> 30) & 3u) * 0.42f) * (1.0f - 0.40f * progress);
                AddBeamSegment(mesh, tail, spark, size * 2.0f, glow, 0.0f, fade * 0.31f, additive, 2);
                AddBeamSegment(mesh, tail, spark, size, core, 0.0f, fade, additive, 2);
            }
        }
        previous = next;
    }
}

void BuildElectricCloud(TMesh &mesh, const mat3x3 &viewRot, float radius, float height,
                        float time, float scale, float opacity, float lightning)
{
    struct Puff
    {
        vec3f center;
        float width = 0.0f, height = 0.0f, angle = 0.0f, shade = 0.0f;
        int tile = 0;
    };
    std::array<Puff, 28> puffs;
    for (size_t i = 0; i < puffs.size(); ++i)
    {
        const float f = float(i);
        const bool upper = i < 10;
        const float orbit = f * 2.399963f + time * (upper ? 0.065f : -0.045f);
        const float drift = 0.55f + 0.45f * std::sin(1.7f * f + time * 0.22f);
        const float ring = radius * scale * ((upper ? 0.13f : 0.26f) + drift * 0.46f);
        const float y = -height + scale * ((upper ? -105.0f : 52.0f) + 52.0f * std::sin(f * 3.13f + time * 0.48f));
        puffs[i] = {viewRot.Transform(vec3f(ring * std::cos(orbit), y, ring * std::sin(orbit))),
                    radius * scale * (0.25f + 0.14f * drift),
                    radius * scale * ((upper ? 0.22f : 0.15f) + 0.09f * drift),
                    f * 1.047f + time * (i % 2 ? 0.05f : -0.04f),
                    (upper ? 0.91f : 0.60f) + drift * 0.20f, int(i % 4)};
    }
    std::sort(puffs.begin(), puffs.end(), [](const Puff &a, const Puff &b)
    {
        return a.center.z > b.center.z;
    });
    for (const Puff &p : puffs)
    {
        const float c = std::cos(p.angle), s = std::sin(p.angle);
        const auto first = static_cast<GFX::IndexType>(mesh.Vertexes.size());
        for (int j = 0; j < 4; ++j)
        {
            const bool right = j % 2 != 0, bottom = j >= 2;
            const float x = right ? p.width : -p.width;
            const float y = bottom ? p.height : -p.height;
            const vec3f point = p.center + vec3f(c * x - s * y, s * x + c * y, 0.0f);
            const float u = 0.5f * (p.tile % 2) + (right ? 0.496f : 0.004f);
            const float v = 0.5f * (p.tile / 2) + (bottom ? 0.496f : 0.004f);
            mesh.Vertexes.emplace_back(point, tUtV(u, v),
                TColorF(std::min(1.0f, p.shade + lightning * 0.26f),
                        std::min(1.0f, p.shade + lightning * 0.35f),
                        std::min(1.0f, p.shade + lightning * 0.30f),
                        opacity * (p.tile % 2 == 0 ? 0.69f : 0.60f)));
        }
        mesh.Indixes.insert(mesh.Indixes.end(), {first, first + 1, first + 2,
                                                first + 1, first + 3, first + 2});
    }
}

void BuildElectricStormLight(TMesh &mesh, const Cast &cast, const World::TSpecialAbilityProfile &ability,
                             float time, float charge, float form, float opacity, bool additive)
{
    const float radius = ability.AreaRadius() * form;
    const float height = ability.EmitterHeight();
    // Stagger the channels so the cloud keeps arcing between ground strikes.
    for (unsigned channel = 0; channel < 7; ++channel)
    {
        const float cycle = time * (1.65f + 0.13f * channel + 0.45f * charge)
                          + 0.37f * channel;
        const float phase = cycle - std::floor(cycle);
        const float envelope = Smooth(phase / 0.075f) * (1.0f - Smooth((phase - 0.16f) / 0.53f));
        const bool nearRim = channel >= 3;
        const float intensity = opacity * envelope * (nearRim ? 0.83f + charge * 0.17f
                                                             : 0.53f + charge * 0.41f);
        if (intensity < 0.008f)
            continue;

        const uint32_t seed = static_cast<uint32_t>(cycle) * 2246822519u
                            + cast.serial * 263u + channel * 3266489917u;
        const float angle = float((seed ^ (seed >> 16)) & 1023u) * (TAU / 1024.0f);
        const float turn = 0.81f + 0.31f * ((seed >> 20) & 3u);
        const float layer = (float(channel % 3) - 1.0f) * 66.0f * form;
        // Let some channels reach the exposed edge of the cloud.
        const float inner = radius * (nearRim ? 0.41f + 0.05f * (channel % 4)
                                              : 0.21f + 0.065f * (channel % 4));
        const float outer = radius * (nearRim ? 0.70f + 0.055f * (channel % 3)
                                              : 0.43f + 0.045f * (channel % 3));
        const vec3f start(inner * std::cos(angle), -height + layer - 28.0f * form,
                          inner * std::sin(angle));
        const vec3f end(outer * std::cos(angle + turn), -height + layer + 47.0f * form,
                        outer * std::sin(angle + turn));
        AddElectricArc(mesh, start, end, seed, 10, radius * 0.083f,
                       (nearRim ? 6.4f : 3.2f) + 2.5f * charge, intensity, additive, true);
    }

    constexpr float STRIKE_TRACE_MS = 47.0f;
    for (const auto &strike : cast.laserStrikes)
    {
        const float t = float(strike.age) / std::max(1, strike.life);
        const vec3f a = strike.start - cast.pos;
        const vec3f b = strike.end - cast.pos;
        const float reach = Smooth(strike.age / 28.0f);
        const float after = Smooth(strike.age / STRIKE_TRACE_MS);
        const float mainFlash = opacity * (1.0f - Smooth((t - 0.03f) / 0.29f));
        const float flicker = strike.age > STRIKE_TRACE_MS && strike.age < 240 &&
                              ((strike.age / 22 + strike.seed % 7) % 4 == 0) ? opacity * 0.32f : 0.0f;
        const float beam = std::max(mainFlash, flicker);
        AddElectricArc(mesh, a, a + (b - a) * reach, strike.seed, 18,
                       ability.BlastRadius() * 0.38f, strike.width, beam, additive, true,
                       static_cast<float>(strike.age), opacity);
        if (reach < 1.0f)
            continue;

        // Small crawling discharges keep the ground contact visible as the main arc fades.
        const float crawl = opacity * after * (1.0f - Smooth(t));
        const float tail = ability.BlastRadius() * (0.24f + 0.48f * Smooth(t));
        for (int i = 0; i < 4; ++i)
        {
            const float angle = float(strike.seed % 311u) + i * TAU / 4.0f + t * 0.29f;
            const vec3f tip = b + vec3f(tail * std::cos(angle), -18.0f - 13.0f * (i % 2), tail * std::sin(angle));
            AddElectricArc(mesh, b - vec3f(0, 5, 0), tip, strike.seed + i * 127u, 5,
                           tail * 0.24f, 2.8f, crawl * 0.64f, additive);
        }
        const float contact = opacity * (1.0f - Smooth((t - 0.08f) / 0.38f));
        AddBeamSegment(mesh, b - vec3f(0, 72.0f, 0), b, 12.0f,
                       TColorF(0.27f, 0.64f, 1.0f), 0.0f, contact * 0.65f, additive, 2);
    }
}

// Black Sect Phantom Muster: a high summoning field at the ability height,
// with the broken-bolt crest floating at its centre and spectral trails
// reaching all the way down the column.
void BuildPhantomMusterField(TMesh &core, TMesh &light, float R, float height,
                             float time, float opacity, float glow,
                             float pulse, float pulsePhase, float collapse, bool below, bool additive)
{
    const TColorF shade(0.022f, 0.010f, 0.052f);
    const TColorF mist(0.075f, 0.032f, 0.150f);
    const TColorF violet(0.52f, 0.18f, 0.95f);
    const TColorF magenta(0.86f, 0.26f, 0.72f);
    const TColorF lavender(0.78f, 0.58f, 1.00f);
    const TColorF ice(0.94f, 0.88f, 1.00f);
    const TColorF steel(0.38f, 0.32f, 0.58f);
    const float lit = opacity * (0.42f + 0.58f * glow);
    const float crestR = R * BLACK_SECT_CREST_SCALE;
    const float crestHeight = 38.0f + 8.0f * std::sin(time * 1.35f) + 16.0f * collapse;
    const float span = std::max(0.0f, height);

    AddHorizontalDisc(core, vec3f(0.0f, -6.0f, 0.0f), R * 0.98f, 56,
                      WithAlpha(shade, opacity * 0.34f), WithAlpha(shade, 0.0f));
    AddHorizontalDisc(core, vec3f(0.0f, -10.0f, 0.0f), R * 0.44f, 40,
                      WithAlpha(mist, opacity * 0.50f), WithAlpha(mist, 0.0f));

    // Slow dark mist petals turning under the summoning rings.
    constexpr int MIST_ARMS = 22;
    for (int i = 0; i < MIST_ARMS; ++i)
    {
        const float f = float(i);
        const float base = f * TAU / MIST_ARMS - time * 0.24f + 0.08f * std::sin(time * 0.5f + f * 1.7f);
        const float w0 = TAU / MIST_ARMS * (0.34f + 0.10f * std::sin(f * 2.3f + time * 0.55f));
        const float w1 = w0 * (1.15f + 0.45f * std::sin(f * 1.3f + time * 0.31f));
        const float r0 = R * (0.54f + 0.10f * std::sin(f * 1.9f + time * 0.42f));
        const float r1 = R * (0.92f + 0.08f * std::sin(f * 2.7f + time * 0.35f));
        const float y0 = -22.0f + 12.0f * std::sin(f * 1.7f + time * 0.55f);
        const float y1 = -7.0f + 9.0f * std::cos(f * 1.3f - time * 0.40f);
        const vec3f inA(std::cos(base - w0) * r0, y0, std::sin(base - w0) * r0);
        const vec3f inB(std::cos(base + w0) * r0, y0, std::sin(base + w0) * r0);
        const vec3f outB(std::cos(base + w1) * r1, y1, std::sin(base + w1) * r1);
        const vec3f outA(std::cos(base - w1) * r1, y1, std::sin(base - w1) * r1);
        const TColorF inner = WithAlpha(mist, opacity * (0.22f + 0.06f * pulse));
        const TColorF outer = WithAlpha(mist, 0.0f);
        AddGradQuad(core, inA, inB, outB, outA, inner, inner, outer, outer);
    }

    // Boundary ring floats at height and spans the full ability radius.
    const float tiltA = 0.030f * std::sin(time * 1.1f);
    const float tiltB = 0.030f * std::cos(time * 0.9f);
    AddLaserRing(light, vec3f(0.0f, -2.0f, 0.0f), R * 0.982f, R * 0.018f, 72, time * 0.16f,
                 tiltA, tiltB, violet, lit * 0.82f, additive);
    AddLaserRing(light, vec3f(0.0f, -2.0f, 0.0f), R * 0.982f, R * 0.006f, 72, time * 0.16f,
                 tiltA, tiltB, ice, lit * 0.92f, additive);
    AddLaserRing(light, vec3f(0.0f, -10.0f, 0.0f), R * 0.72f, R * 0.014f, 48, -time * 0.38f,
                 -tiltB, tiltA, magenta, lit * 0.58f, additive, 1.0f);
    AddLaserRing(light, vec3f(0.0f, -14.0f, 0.0f), R * 0.56f, R * 0.010f, 36, time * 0.30f,
                 tiltA, -tiltB, steel, lit * 0.42f, additive, 1.0f);
    AddLaserRing(light, vec3f(0.0f, -12.0f, 0.0f), R * 0.42f, R * 0.012f, 36, time * 0.48f,
                 0.0f, 0.0f, lavender, lit * 0.48f, additive, 1.0f);

    // Small broken-bolt runes circling inside the boundary ring.
    static const float rune[][2] = {
        {-0.36f, 0.55f}, {0.38f, 0.55f}, {0.16f, 0.12f}, {0.50f, 0.05f},
        {0.04f, -0.58f}, {-0.20f, -0.48f}, {-0.04f, -0.04f}, {-0.48f, 0.02f}
    };
    constexpr int RUNES = 10;
    for (int i = 0; i < RUNES; ++i)
    {
        const float angle = time * 0.11f + TAU * i / RUNES;
        const vec3f anchor(std::cos(angle) * R * 0.84f,
                           -18.0f + 5.0f * std::sin(time * 1.7f + i * 0.9f),
                           std::sin(angle) * R * 0.84f);
        const vec3f tangent(-std::sin(angle), 0.0f, std::cos(angle));
        const vec3f radial(std::cos(angle), 0.0f, std::sin(angle));
        const float scale = R * 0.065f * (0.85f + 0.15f * (1.0f - collapse));
        const float alpha = lit * (0.34f + 0.18f * std::sin(time * 2.6f + i * 1.7f)) * (0.62f + 0.38f * pulse);
        if ( alpha <= 0.01f )
            continue;
        const TColorF hue = (i % 2) ? lavender : ice;
        for (size_t s = 1; s < std::size(rune); ++s)
        {
            const vec3f from = anchor + tangent * (rune[s - 1][0] * scale) + radial * (rune[s - 1][1] * scale);
            const vec3f to = anchor + tangent * (rune[s][0] * scale) + radial * (rune[s][1] * scale);
            AddBeamSegment(light, from, to, scale * 0.11f, hue, alpha * 0.58f, alpha * 0.58f, additive, 2);
        }
    }

    // Souls spiral from the outer field inward and climb toward the crest.
    constexpr int ARMS = 6;
    for (int i = 0; i < ARMS; ++i)
    {
        const float f = float(i);
        const float dir = (i % 2 == 0) ? 1.0f : -1.0f;
        const float start = f * 2.399963f + time * dir * (0.48f + 0.04f * float(i % 3));
        const float sweep = 1.55f + 0.35f * float(i % 4) / 3.0f;
        const float r0 = R * (0.94f - 0.04f * std::sin(f * 1.7f + time * 0.6f));
        const float r1 = R * (0.14f + 0.04f * std::cos(f * 2.3f - time * 0.4f));
        const float y0 = -6.0f + 10.0f * std::sin(f * 1.9f + time * 0.5f);
        const float topY = -(108.0f + 24.0f * std::cos(f * 1.4f - time * 0.45f) + 22.0f * collapse);
        const TColorF hue = i % 3 == 0 ? magenta : (i % 3 == 1 ? violet : lavender);
        constexpr int STEPS = 14;
        vec3f prev;
        for (int s = 0; s <= STEPS; ++s)
        {
            const float u = float(s) / STEPS;
            const float angle = start + dir * sweep * u;
            const float radius = r0 + (r1 - r0) * u;
            const float y = y0 + (topY - y0) * Smooth(u);
            const vec3f point(std::cos(angle) * radius, y, std::sin(angle) * radius);
            if ( s > 0 )
            {
                const float mid = (s - 0.5f) / STEPS;
                const float envelope = std::sin(3.14159265f * mid);
                const float flicker = 0.72f + 0.20f * std::sin(time * 7.2f + f * 2.1f + mid * 5.0f)
                                          + 0.08f * std::sin(time * 15.0f + f + mid * 11.0f);
                const float intensity = lit * envelope * (0.62f + 0.38f * pulse) * std::max(0.0f, flicker);
                const float width = R * (0.018f - 0.007f * mid);
                AddBeamSegment(light, prev, point, width * 2.0f, hue, intensity * 0.22f,
                               intensity * 0.22f, additive, 2);
                AddBeamSegment(light, prev, point, width * 0.48f, ice, intensity * 0.62f,
                               intensity * 0.62f, additive, 2);
            }
            prev = point;
        }
    }

    // Ghost wisps climb through the whole height of the column.
    for (int i = 0; i < 30 && span > 1.0f; ++i)
    {
        const float f = float(i);
        const float lane = float(i % 6) / 5.0f;
        const float clock = time * (0.40f + 0.15f * lane) + f * 0.618034f;
        const float age = clock - std::floor(clock);
        const float angle = f * 2.399963f + time * 0.18f + 0.28f * std::sin(f * 1.3f + time * 0.6f);
        const float radius = R * (0.12f + 0.80f * std::fabs(std::sin(f * 1.93f + 0.4f)));
        const float y = span * (1.0f - age);
        const float len = std::min(std::max(24.0f, span * 0.22f), 96.0f);
        const float sway = std::sin(time * 2.1f + f * 1.9f) * R * 0.016f * (0.4f + age);
        const float side = std::cos(time * 1.7f + f) * R * 0.010f * age;
        const float c = std::cos(angle), s = std::sin(angle);
        const vec3f head(c * radius + sway, y, s * radius + side);
        const vec3f tail(c * (radius + R * 0.020f) + sway * 0.7f, std::min(span, y + len),
                         s * (radius + R * 0.020f) + side * 0.7f);
        const float alpha = lit * std::sin(3.14159265f * age) * 0.58f;
        const TColorF hue = i % 3 == 0 ? magenta : (i % 3 == 1 ? violet : lavender);
        AddBeamSegment(light, tail, head, R * 0.007f + 1.6f, hue, 0.0f, alpha, additive, 2);
    }

    // Motes drawn inward toward the crest.
    for (int i = 0; i < 20; ++i)
    {
        const float f = float(i);
        const float lane = float(i % 5) / 4.0f;
        const float clock = time * (0.50f + 0.16f * lane) + f * 0.618034f;
        const float age = clock - std::floor(clock);
        const float angle = f * 2.399963f + time * 0.75f + age * 2.4f;
        const float radius = R * (0.96f - 0.76f * age);
        const float lift = 22.0f + 74.0f * age + 18.0f * lane;
        const vec3f head(std::cos(angle) * radius, -16.0f - lift, std::sin(angle) * radius);
        const vec3f tangent(-std::sin(angle), 0.0f, std::cos(angle));
        const vec3f tail = head - tangent * (R * 0.025f * (0.5f + 0.5f * age)) + vec3f(0.0f, R * 0.018f, 0.0f);
        const float alpha = lit * std::sin(3.14159265f * age) * 0.55f;
        const TColorF hue = i % 3 == 0 ? ice : (i % 3 == 1 ? lavender : magenta);
        AddBeamSegment(light, tail, head, R * 0.006f + 1.4f, hue, 0.0f, alpha, additive, 2);
    }

    // Violet discharges crackle between the rings.
    const auto hash = [](uint32_t value)
    {
        value ^= value >> 16;
        value *= 2246822519u;
        value ^= value >> 13;
        value *= 3266489917u;
        value ^= value >> 16;
        return float(value & 0xFFFFu) / 65535.0f;
    };
    constexpr int BOLTS = 8;
    for (int i = 0; i < BOLTS; ++i)
    {
        const float f = float(i);
        const float cycle = time * (0.86f + 0.10f * float(i % 4)) + f * 0.371f;
        const float phase = cycle - std::floor(cycle);
        const float flash = Smooth(phase / 0.045f) * (1.0f - Smooth((phase - 0.10f) / 0.26f));
        const float alpha = lit * flash * (0.52f + 0.30f * glow) * (0.65f + 0.35f * pulse);
        if ( alpha <= 0.008f )
            continue;
        const uint32_t seed = static_cast<uint32_t>(cycle * 977.0f) * 2246822519u
                            ^ (static_cast<uint32_t>(i) * 3266489917u) ^ 0x9E3779B9u;
        const float a0 = hash(seed) * TAU;
        const float a1 = a0 + (0.45f + 0.55f * hash(seed + 1u)) * (i % 2 ? -1.0f : 1.0f);
        const float r0 = R * (0.48f + 0.20f * hash(seed + 2u));
        const float r1 = R * (0.76f + 0.18f * hash(seed + 3u));
        const vec3f from(std::cos(a0) * r0, -12.0f - 22.0f * hash(seed + 4u), std::sin(a0) * r0);
        const vec3f to(std::cos(a1) * r1, -12.0f - 22.0f * hash(seed + 5u), std::sin(a1) * r1);
        AddVioletArc(light, from, to, seed, 4, R * 0.075f, R * 0.014f, alpha, additive);
    }

    // Each successful wave sends a wide shockwave through the muster field.
    if ( pulse > 0.006f )
    {
        const float ease = 1.0f - (1.0f - pulsePhase) * (1.0f - pulsePhase);
        const float ringW = R * (0.026f * (1.0f - 0.55f * pulsePhase) + 0.006f);
        AddLaserRing(light, vec3f(0.0f, -4.0f, 0.0f), R * (0.18f + 0.84f * ease), ringW, 56, 0.0f,
                     0.0f, 0.0f, lavender, opacity * pulse * 0.78f, additive);
        AddLaserRing(light, vec3f(0.0f, -4.0f, 0.0f), R * (0.12f + 0.72f * ease), ringW * 0.55f, 40, 0.0f,
                     0.0f, 0.0f, ice, opacity * pulse * 0.58f, additive, 1.0f);
        AddLaserRing(light, vec3f(0.0f, -16.0f, 0.0f), R * (0.10f + 0.28f * ease),
                     5.0f * (1.0f - pulsePhase) + 2.0f, 20, time * 2.2f, 0.0f, 0.0f,
                     magenta, opacity * pulse * 0.60f, additive);
    }

    // Central spectral column spans the full height and rises above the crest.
    const float pillarH = 220.0f - 70.0f * collapse;
    if ( span > 1.0f )
    {
        AddBeamSegment(light, vec3f(0.0f, span, 0.0f), vec3f(0.0f, -4.0f, 0.0f), R * 0.038f, violet,
                       lit * 0.05f, lit * (0.26f + 0.22f * pulse), additive, 2);
        AddBeamSegment(light, vec3f(0.0f, span, 0.0f), vec3f(0.0f, -4.0f, 0.0f), R * 0.014f, ice,
                       0.0f, lit * (0.20f + 0.16f * pulse), additive, 2);
    }
    AddBeamSegment(light, vec3f(0.0f, -6.0f, 0.0f), vec3f(0.0f, -pillarH, 0.0f), R * 0.045f, violet,
                   lit * (0.28f + 0.26f * pulse), lit * 0.05f, additive, 2);
    AddBeamSegment(light, vec3f(0.0f, -12.0f, 0.0f), vec3f(0.0f, -pillarH * 0.82f, 0.0f), R * 0.018f, ice,
                   lit * (0.32f + 0.24f * pulse), 0.0f, additive, 2);

    // The Black Sect crest floats above the centre of the field.
    const size_t coreFirst = core.Vertexes.size();
    const size_t lightFirst = light.Vertexes.size();
    BuildBlackSectCrest(core, light, crestR, opacity,
                        std::min(1.15f, 0.42f + 0.50f * glow + 0.22f * pulse), time * 0.16f,
                        below, additive);
    for (size_t i = coreFirst; i < core.Vertexes.size(); ++i)
        core.Vertexes[i].Pos.y -= crestHeight;
    for (size_t i = lightFirst; i < light.Vertexes.size(); ++i)
        light.Vertexes[i].Pos.y -= crestHeight;
}

void QueueVortexMesh(TMesh &mesh, baseRender_msg &arg, const mat4x4 &transform, float distance,
                     bool additive, NC_STACK_bitmap *texture = nullptr)
{
    if ( mesh.Vertexes.empty() || mesh.Indixes.empty() )
        return;

    if (texture && (!texture->GetBitmap() || !GFX::Engine.AllocTexture(texture->GetBitmap())))
        return;

    GFX::Engine.MeshMakeVBO(&mesh);
    auto &node = GFX::Engine.AllocRenderNode();
    node = GFX::TRenderNode(GFX::TRenderNode::TYPE_MESH);
    node.Mesh = &mesh;
    node.Flags = GFX::RFLAGS_DISABLE_ZWRITE | GFX::RFLAGS_SMOOTH_COLOR | GFX::RFLAGS_TWO_SIDED |
                 (additive ? GFX::RFLAGS_LUMTRACY : GFX::RFLAGS_ALPHABLEND);
    if (texture)
    {
        node.Tex = texture->GetBitmap();
        node.Flags |= GFX::RFLAGS_TEXTURED;
    }
    node.Color = TColorF(1, 1, 1, 1);
    node.TForm = transform;
    node.Distance = distance;
    node.TimeStamp = arg.globTime;
    node.FrameTime = arg.frameTime;
    arg.adeCount += mesh.Indixes.size() / 3;
    GFX::Engine.QueueRenderMesh(&node);
}

// The upright column between the emitter and the ground, as three spheres. One
// sphere around all of a tall column also holds a camera with its back to it,
// and then the column is never skipped.
bool IsAbilityColumnVisible(const TF::TForm3D &view, const vec3d &emitter, const vec3d &ground, float radius)
{
    for ( const vec3d &center : {emitter, (emitter + ground) * 0.5, ground} )
        if ( GFX::Engine.IsViewSphereVisible(view.CalcSclRot.Transform(center - view.CalcPos), radius) )
            return true;
    return false;
}
}

void NC_STACK_ypaworld::RenderAirRaid(baseRender_msg *arg, TSpecialAbilityCast &cast,
                                     const World::TSpecialAbilityProfile &ability)
{
    const auto *view = TF::Engine.GetViewPoint();
    const float limit = GetEffectDrawDistance();
    const vec3d emitter = ability.EmitterPosition(cast.pos);
    const vec3d anchor = view->CalcSclRot.Transform(emitter - view->CalcPos);
    const float distance = anchor.length();
    const float range = World::HorizonDistance(emitter - view->CalcPos, distance, arg->flags);
    // The portal is up to a fifth wider than the area; the margin holds the craft.
    const float reach = ability.AreaRadius() * 1.2f + 400.0f;
    if ( range >= limit || !IsAbilityColumnVisible(*view, emitter, cast.pos, reach) )
        return;

    const int craftCount = GetAbilityCraftCount(ability);
    const float charge = Smooth(1.0f - static_cast<float>(cast.timer) / std::max(1, ability.countdown));
    float age = static_cast<float>(ability.countdown);
    float size = 1.0f, opacity = 1.0f, glow = 1.0f;
    if ( cast.phase == Cast::PHASE_COUNTDOWN )
    {
        age -= cast.timer;
        size = 0.25f + 0.75f * charge;
        opacity = Smooth(age / 550.0f) * (0.45f + 0.55f * charge);
        glow = charge * charge;
    }
    else if ( cast.phase == Cast::PHASE_OPEN )
        age += cast.timer;
    else
    {
        if ( cast.vortexCloseFrom < 0 )
            return;
        // The portal waits for the last craft, then slowly shuts.
        const float closingAge = static_cast<float>(Cast::CLOSING_TAIL - cast.timer);
        const float lastHome = static_cast<float>(std::max(0, craftCount - 1) * World::AIR_RAID_STAGGER +
                                                  World::AIR_RAID_FLIGHT);
        const float collapse = Smooth((closingAge - lastHome) / (static_cast<float>(Cast::CLOSING_TAIL) - 100.0f - lastHome));
        age += cast.vortexCloseFrom + closingAge;
        size = 1.0f - 0.92f * collapse;
        opacity = 1.0f - collapse * collapse;
        glow = 1.0f - 0.5f * collapse;
    }
    const float farFade = Smooth((limit - range) / std::max(1.0f, static_cast<float>(_normalFadeLength)));
    const float time = age / 1024.0f + cast.serial % 17;
    const bool additive = GFX::Engine.can_destblend != 0;

    for (TMesh *mesh : {&cast.vortexCore, &cast.vortexLight, &cast.worldLight})
    {
        mesh->Vertexes.clear();
        mesh->Indixes.clear();
    }
    const bool scrap = ability.mode == World::SpecialAbilityMode::ScrapRain;
    if ( opacity * farFade > 0.003f )
    {
        if ( scrap )
            BuildScrapRainGate(cast.vortexCore, cast.vortexLight, ability.AreaRadius() * size, time,
                               opacity * farFade, glow, view->CalcPos.y > emitter.y, additive);
        else
            BuildSkyGate(cast.vortexCore, cast.vortexLight, ability.AreaRadius() * 0.5f * size, time,
                         opacity * farFade, glow, view->CalcPos.y > emitter.y, additive);
    }

    const auto drawModel = [&](NC_STACK_base *model, const vec3d &pos, const mat3x3 &rot, const vec3d &scale)
    {
        if ( !model )
            return;
        model->TForm().Pos = pos;
        model->TForm().SclRot = rot.Transpose() * mat3x3::Scale(scale);
        model->Render(arg, nullptr);
    };

    const TColorF azure(0.30f, 0.62f, 1.0f);
    const TColorF fire(1.0f, 0.62f, 0.26f);
    const float inheritedFade = arg->vpFadeFactor;
    for (int i = 0; i < craftCount; ++i)
    {
        TAbilityCraftPose pose;
        const World::TVhclProto *proto = GetAbilityCraftProto(ability, i);
        if ( !proto || !GetAbilityCraftPose(ability, cast, i, &pose) )
            continue;
        const float shown = Smooth(pose.amount * 10.0f);
        arg->vpFadeFactor = inheritedFade * shown;
        drawModel(ResolveVisualModel(proto->vp_normal, proto->visual_3ds.normal, proto->visual_base.normal),
                  pose.pos, pose.rot, proto->visual_scale * pose.scale);
        const vec3f tail(pose.pos - pose.rot.AxisZ() * (proto->radius * 0.8f * pose.scale) - emitter);
        AddBeamSegment(cast.worldLight, tail, tail - vec3f(pose.rot.AxisZ()) * (150.0f * pose.scale),
                       9.0f * pose.scale, azure, 0.55f * shown * farFade, 0.0f, additive, 2);
    }
    arg->vpFadeFactor = inheritedFade;

    // Ribbon behind a raid missile or a falling wreck: `headColor` at the head, then `tail`.
    // `pointBack` gives the point `step` pieces behind the head, false past the start.
    const auto drawTrail = [&](TMesh &mesh, const vec3d &head, float width, const TColorF &headColor,
                               const TColorF &tail, const auto &pointBack, float strength, bool glow)
    {
        constexpr int TRAIL_STEPS = 7;
        vec3f from(head - emitter);
        for (int step = 1; step <= TRAIL_STEPS; ++step)
        {
            vec3d back;
            if ( !pointBack(step, &back) )
                break;
            const vec3f to(back - emitter);
            const float near = 1.0f - (step - 1.0f) / TRAIL_STEPS, far = 1.0f - static_cast<float>(step) / TRAIL_STEPS;
            AddBeamSegment(mesh, from, to, width * (1.0f + step * 0.25f), step < 3 ? headColor : tail,
                           near * strength * farFade, far * strength * farFade, glow, 2);
            from = to;
        }
    };

    // The raid missiles are real projectiles: only their trail is drawn here.
    if ( NC_STACK_yparobo *robo = ypabact_FindSpawnAtDeathOwnerRobo(this, cast.owner) )
    {
        for (const NC_STACK_ypamissile *missile : robo->_missiles_list)
        {
            if ( missile->_abilityStrikeSerial != cast.serial || missile->_status == BACT_STATUS_DEAD )
                continue;
            const float flown = static_cast<float>((missile->_position - missile->_abilityStrikeFrom).length());
            drawTrail(cast.worldLight, missile->_position, 7.0f, fire, azure, [&](int step, vec3d *back)
            {
                *back = missile->_position - missile->_fly_dir * (step * 40.0);
                return step * 40.0f <= flown;
            }, 0.75f, additive);
        }
    }

    // The falling wrecks of the scrap rain are not units: all of them is drawn here.
    const TColorF scrapSmoke(0.14f, 0.10f, 0.16f);
    const TColorF scrapFire(1.0f, 0.56f, 0.18f);
    const TColorF scrapMagenta(0.86f, 0.24f, 0.62f);
    const TColorF scrapViolet(0.54f, 0.20f, 0.94f);
    for (const Cast::TLaserStrike &strike : cast.laserStrikes)
    {
        const float t = std::min(1.0f, static_cast<float>(strike.age) / std::max(1, strike.life));
        const vec3d pos = MissilePoint(strike, t);
        // The charred wreck tumbles around its own random axis.
        const World::TVhclProto &wreck = _vhclProtos[strike.vehicle];
        const float turn = TAU * static_cast<float>(strike.seed % 1024) / 1024.0f;
        const float spin = turn + strike.age * (0.0022f + 0.0025f * static_cast<float>(strike.seed / 1024 % 32) / 32.0f);
        const float grown = Smooth(t * 5.0f);
        const float wreckRadius = std::clamp(static_cast<float>(wreck.radius), 18.0f, 120.0f);
        const vec3f startLocal = strike.start - emitter;
        const vec3f endLocal = strike.end - emitter;
        const float riftR = std::clamp(wreckRadius * 0.95f + 22.0f, 38.0f, 105.0f) * (0.55f + 0.45f * grown);

        AddWreckDropRift(cast.vortexCore, cast.worldLight, startLocal, riftR, t, strike.seed, time,
                         farFade * (0.62f + 0.38f * glow), additive);

        const auto pointBack = [&](int step, vec3d *back)
        {
            const float before = t - step * 0.05f;
            *back = MissilePoint(strike, before);
            return before > 0.0f;
        };
        const float width = std::clamp(wreckRadius * 0.62f, 13.0f, 42.0f) * grown;
        drawTrail(cast.vortexCore, pos, width * 1.85f, scrapSmoke, scrapSmoke, pointBack, 0.32f, false);
        drawTrail(cast.worldLight, pos, width, scrapFire, scrapMagenta, pointBack, 0.82f, additive);
        drawTrail(cast.worldLight, pos, width * 0.45f, TColorF(0.95f, 0.80f, 1.0f), scrapViolet,
                  pointBack, 0.48f, additive);

        const auto tint = arg->tint;
        arg->tint = GFX::TColorF(0.44f, 0.37f, 0.45f, 1.0f);
        drawModel(ResolveVisualModel(wreck.vp_normal, wreck.visual_3ds.normal, wreck.visual_base.normal), pos,
                  mat3x3::RotateY(turn) * mat3x3::RotateX(spin) * mat3x3::RotateZ(spin * 0.63f),
                  wreck.visual_scale * grown);
        arg->tint = tint;

        const vec3f posLocal = pos - emitter;
        AddBeamSegment(cast.worldLight, startLocal, posLocal, 3.5f, scrapViolet,
                       farFade * 0.10f, farFade * 0.04f, additive, 2);

        const float ringR = std::clamp(ability.BlastRadius() * 0.36f, 34.0f, 112.0f) * (0.48f + 0.52f * t);
        const vec3f mark = endLocal + vec3f(0.0f, -7.0f, 0.0f);
        const float markAlpha = farFade * (0.16f + 0.42f * t) * (1.0f - Smooth((t - 0.90f) / 0.10f));
        AddLaserRing(cast.worldLight, mark, ringR, 4.5f, 24, 0.4f + t * 1.8f,
                     0.0f, 0.0f, scrapViolet, markAlpha, additive, 1.0f);
        AddLaserRing(cast.worldLight, mark, ringR * 0.55f, 3.0f, 12, -t * 2.4f,
                     0.0f, 0.0f, scrapFire, markAlpha * 0.85f, additive);
    }
    if ( !cast.scrapImpacts.empty() )
        BuildScrapImpacts(cast.vortexCore, cast.worldLight, cast, emitter, time, farFade, additive);

    mat4x4 transform(view->CalcSclRot);
    transform.m03 = anchor.x;
    transform.m13 = anchor.y;
    transform.m23 = anchor.z;
    QueueVortexMesh(cast.vortexCore, *arg, transform, distance, false);
    QueueVortexMesh(cast.vortexLight, *arg, transform, distance, additive);
    QueueVortexMesh(cast.worldLight, *arg, transform, distance, additive);
}

void NC_STACK_ypaworld::RenderPhantomMuster(baseRender_msg *arg, TSpecialAbilityCast &cast,
                                            const World::TSpecialAbilityProfile &ability)
{
    const auto *view = TF::Engine.GetViewPoint();
    const float limit = GetEffectDrawDistance();
    const vec3d center = ability.EmitterPosition(cast.pos);
    const vec3d anchor = view->CalcSclRot.Transform(center - view->CalcPos);
    const float distance = anchor.length();
    const float range = World::HorizonDistance(center - view->CalcPos, distance, arg->flags);
    const float reach = ability.AreaRadius() + ability.EmitterHeight() + 420.0f;
    if ( range >= limit || !GFX::Engine.IsViewSphereVisible(anchor, reach) )
        return;

    float age = 0.0f;
    float opacity = 1.0f;
    float glow = 1.0f;
    float size = 1.0f;
    float pulse = 0.0f;
    float pulsePhase = 1.0f;
    float collapse = 0.0f;
    if ( cast.phase == Cast::PHASE_COUNTDOWN )
    {
        age = static_cast<float>(ability.countdown - cast.timer);
        const float charge = Smooth(1.0f - static_cast<float>(cast.timer) / std::max(1, ability.countdown));
        size = 0.28f + 0.72f * charge;
        opacity = Smooth(age / 520.0f) * (0.46f + 0.54f * charge);
        glow = 0.25f + 0.75f * charge;
    }
    else if ( cast.phase == Cast::PHASE_OPEN )
    {
        age = static_cast<float>(ability.countdown) + cast.timer;
        if ( cast.lastSpawnWave >= 0 )
        {
            pulsePhase = std::clamp(static_cast<float>(cast.timer - cast.lastSpawnWave) / 850.0f, 0.0f, 1.0f);
            pulse = 1.0f - Smooth(pulsePhase);
        }
        else
        {
            pulsePhase = std::clamp(static_cast<float>(cast.timer) / 420.0f, 0.0f, 1.0f);
            pulse = 1.0f - Smooth(pulsePhase);
        }
    }
    else
    {
        if ( cast.vortexCloseFrom < 0 )
            return;
        const float closingAge = static_cast<float>(Cast::CLOSING_TAIL - cast.timer);
        if ( closingAge >= 1500.0f )
            return;
        collapse = Smooth(closingAge / 1500.0f);
        age = static_cast<float>(ability.countdown) + cast.vortexCloseFrom + closingAge;
        size = 1.0f - 0.86f * collapse;
        opacity = 1.0f - collapse * collapse;
        glow = 1.0f - 0.45f * collapse;
    }
    const float farFade = Smooth((limit - range) / std::max(1.0f, static_cast<float>(_normalFadeLength)));
    opacity *= farFade;
    if ( opacity <= 0.002f )
        return;

    const float time = age / 1024.0f + static_cast<float>(cast.serial % 17);
    const bool additive = GFX::Engine.can_destblend != 0;
    const float R = ability.AreaRadius() * size;
    for (TMesh *mesh : {&cast.vortexCore, &cast.vortexLight, &cast.worldLight})
    {
        mesh->Vertexes.clear();
        mesh->Indixes.clear();
    }
    BuildPhantomMusterField(cast.vortexCore, cast.vortexLight, R, ability.EmitterHeight() * size,
                            time, opacity, glow, pulse, pulsePhase, collapse,
                            view->CalcPos.y > center.y, additive);

    // Phantom auras around the live recruits, wherever their spawn height is.
    const TColorF violet(0.54f, 0.22f, 0.92f);
    const TColorF lavender(0.78f, 0.58f, 1.0f);
    for (int32_t gid : cast.unitGids)
    {
        NC_STACK_ypabact *unit = FindLiveBactByGid(gid);
        if ( !unit || unit->_status == BACT_STATUS_DEAD )
            continue;
        const vec3f relative = unit->_position - center;
        const float haloR = 36.0f + 6.0f * std::sin(time * 4.2f + static_cast<float>(gid) * 0.7f);
        AddLaserRing(cast.worldLight, relative, haloR, 4.0f, 18,
                     time * 0.9f + static_cast<float>(gid), 0.0f, 0.0f, violet,
                     opacity * 0.34f, additive, 1.0f);
        AddBeamSegment(cast.worldLight, relative, relative + vec3f(0.0f, -58.0f, 0.0f), 4.5f, lavender,
                       opacity * 0.22f, 0.0f, additive, 2);
    }

    mat4x4 transform(view->CalcSclRot);
    transform.m03 = anchor.x;
    transform.m13 = anchor.y;
    transform.m23 = anchor.z;
    QueueVortexMesh(cast.vortexCore, *arg, transform, distance, false);
    QueueVortexMesh(cast.vortexLight, *arg, transform, distance, additive);
    QueueVortexMesh(cast.worldLight, *arg, transform, distance, additive);
}

void NC_STACK_ypaworld::RenderSpecialAbilityVortices(baseRender_msg *arg)
{
    const auto *view = TF::Engine.GetViewPoint();
    if ( !arg || !view || _specialAbilityCasts.empty() || !SpecialAbilitiesActive() )
        return;

    const float limit = GetEffectDrawDistance();
    for (Cast &cast : _specialAbilityCasts)
    {
        const auto *ability = FindSpecialAbility(cast.abilityId);
        if ( !ability )
            continue;

        if ( ability->mode == World::SpecialAbilityMode::SporeVortex )
        {
            const vec3d center = ability->EmitterPosition(cast.pos);
            const vec3d viewPos = view->CalcSclRot.Transform(center - view->CalcPos);
            const float distance = viewPos.length();
            const float range = World::HorizonDistance(center - view->CalcPos, distance, arg->flags);
            const float reach = PORTAL_RADIUS * 2.2f;
            if ( range >= limit || !GFX::Engine.IsViewSphereVisible(viewPos, reach) )
                continue;

            float size;
            float opacity;
            float collapse = 0.0f;
            float waveAge = WAVE_SECONDS;
            float age;
            if ( cast.phase == Cast::PHASE_COUNTDOWN )
            {
                age = ability->countdown - cast.timer;
                const float charge = Smooth(1.0f - static_cast<float>(cast.timer) / std::max(1, ability->countdown));
                size = 0.11f + 0.12f * charge;
                opacity = Smooth(age / 650.0f) * (0.37f + 0.31f * charge);
            }
            else if ( cast.phase == Cast::PHASE_OPEN )
            {
                age = static_cast<float>(ability->countdown) + cast.timer;
                const float opening = Smooth(static_cast<float>(cast.timer) / World::SPORE_VORTEX_OPENING);
                size = 0.23f + 0.77f * opening;
                opacity = 0.68f + 0.32f * opening;
                if ( cast.lastSpawnWave >= 0 )
                    waveAge = (cast.timer - cast.lastSpawnWave) / 1024.0f;
            }
            else
            {
                const float closingAge = Cast::CLOSING_TAIL - cast.timer;
                if ( cast.vortexCloseFrom < 0 || closingAge >= 1550.0f )
                    continue;
                collapse = Smooth(closingAge / 1550.0f);
                age = static_cast<float>(ability->countdown) + cast.vortexCloseFrom + closingAge;
                const float opening = Smooth(static_cast<float>(cast.vortexCloseFrom) / World::SPORE_VORTEX_OPENING);
                size = (0.23f + 0.77f * opening) * (1.0f - collapse);
                opacity = (0.68f + 0.32f * opening) * (1.0f - collapse * collapse);
            }
            // The portal lets the battle show through a little.
            opacity *= 0.8f * Smooth((limit - range) / std::max(1.0f, static_cast<float>(_normalFadeLength)));
            if ( opacity <= 0.0f )
                continue;

            const float time = age / 1024.0f + cast.serial % 17;
            const float radius = PORTAL_RADIUS * size;
            mat4x4 transform(view->CalcSclRot);
            transform.m03 = viewPos.x;
            transform.m13 = viewPos.y;
            transform.m23 = viewPos.z;

            // Same topology every frame, so the GPU buffers are reused until the cast expires.
            cast.vortexCore.Vertexes.clear();
            cast.vortexCore.Indixes.clear();
            BuildCore(cast.vortexCore, radius, time, opacity);
            cast.vortexLight.Vertexes.clear();
            cast.vortexLight.Indixes.clear();
            BuildLight(cast.vortexLight, radius, time, opacity, waveAge, collapse);
            BuildSulgogarCrest(cast.vortexLight, radius, opacity, time, vec3f(view->CalcPos - center),
                               GFX::Engine.can_destblend != 0);
            QueueVortexMesh(cast.vortexCore, *arg, transform, distance, false);
            QueueVortexMesh(cast.vortexLight, *arg, transform, distance, GFX::Engine.can_destblend != 0);
        }
        else if ( ability->mode == World::SpecialAbilityMode::LaserStorm ||
                  ability->mode == World::SpecialAbilityMode::ElectricStorm )
        {
            const float skyH = ability->EmitterHeight();
            const float zoneR = ability->AreaRadius();
            const vec3d cullCenter = cast.pos - vec3d::OY(skyH * 0.45f);
            const vec3d cullViewPos = view->CalcSclRot.Transform(cullCenter - view->CalcPos);
            const float distance = cullViewPos.length();
            const float range = World::HorizonDistance(cullCenter - view->CalcPos, distance, arg->flags);
            const float reach = std::max(zoneR, skyH) * 1.45f;
            if ( range >= limit || !GFX::Engine.IsViewSphereVisible(cullViewPos, reach) )
                continue;

            float charge = 0.0f;
            float openAmt = 0.0f;
            float collapse = 0.0f;
            float opacity = 0.0f;
            float age = 0.0f;
            if ( cast.phase == Cast::PHASE_COUNTDOWN )
            {
                age = static_cast<float>(ability->countdown - cast.timer);
                charge = Smooth(1.0f - static_cast<float>(cast.timer) / std::max(1, ability->countdown));
                opacity = Smooth(age / 550.0f) * (0.45f + 0.55f * charge);
            }
            else if ( cast.phase == Cast::PHASE_OPEN )
            {
                age = static_cast<float>(ability->countdown) + cast.timer;
                openAmt = Smooth(static_cast<float>(cast.timer) / 350.0f);
                opacity = 0.85f + 0.15f * openAmt;
            }
            else
            {
                const float closingAge = Cast::CLOSING_TAIL - cast.timer;
                if ( cast.vortexCloseFrom < 0 || closingAge >= 1600.0f )
                    continue;
                collapse = Smooth(closingAge / 1600.0f);
                age = static_cast<float>(ability->countdown) + cast.vortexCloseFrom + closingAge;
                opacity = 1.0f - collapse * collapse;
            }
            opacity *= Smooth((limit - range) / std::max(1.0f, static_cast<float>(_normalFadeLength)));
            if ( opacity <= 0.0f )
                continue;

            const vec3d anchorViewPos = view->CalcSclRot.Transform(cast.pos - view->CalcPos);
            const float time = age / 1024.0f + cast.serial % 17;
            mat4x4 transform(view->CalcSclRot);
            transform.m03 = anchorViewPos.x;
            transform.m13 = anchorViewPos.y;
            transform.m23 = anchorViewPos.z;

            const bool additive = GFX::Engine.can_destblend != 0;
            cast.vortexCore.Vertexes.clear();
            cast.vortexCore.Indixes.clear();
            cast.vortexLight.Vertexes.clear();
            cast.vortexLight.Indixes.clear();
            float lightDistance = distance;
            if (ability->mode == World::SpecialAbilityMode::ElectricStorm)
            {
                const float form = cast.phase == Cast::PHASE_COUNTDOWN ? 0.39f + 0.61f * charge
                                   : 1.0f - collapse * 0.31f;
                const int sincePulse = cast.timer - cast.lastSpawnWave;
                const float discharge = cast.phase == Cast::PHASE_OPEN && cast.lastSpawnWave >= 0
                    ? 1.0f - Smooth(sincePulse / 200.0f) : 0.0f;
                auto *cloud = LoadEffectTexture("Graphics/Abilities/Electric_Storm_Cloud.png");
                if (cloud)
                {
                    BuildElectricCloud(cast.vortexCore, view->CalcSclRot, zoneR, skyH, time, form, opacity, discharge);
                    const auto cloudView = view->CalcSclRot.Transform(ability->EmitterPosition(cast.pos) - view->CalcPos);
                    const float cloudDistance = cloudView.length();
                    QueueVortexMesh(cast.vortexCore, *arg, mat4x4(anchorViewPos), cloudDistance, false, cloud);
                    // Farther meshes are drawn first: keep the lights over their own cloud.
                    lightDistance = std::min(distance, cloudDistance - 1.0f);
                }
                BuildElectricStormLight(cast.vortexLight, cast, *ability, time, charge, form, opacity, additive);
                BuildMykonianCrest(cast.vortexLight, view->CalcSclRot, vec3f(0.0f, -skyH, 0.0f), zoneR * form * 0.42f,
                                   opacity * std::min(1.0f, 0.50f + 0.25f * (form - collapse) + 0.35f * discharge),
                                   time, additive);
            }
            else
            {
                BuildLaserStormCore(cast.vortexCore, zoneR, skyH, time, opacity);
                BuildLaserStormLight(cast.vortexLight, cast, zoneR, skyH, time, opacity,
                                     charge, openAmt, collapse, additive);
                BuildGhorCrest(cast.vortexCore, cast.vortexLight,
                                  zoneR * 0.62f * LaserStormSkyScale(cast, charge, openAmt, collapse),
                                  skyH - 44.0f, opacity,
                                  cast.phase == Cast::PHASE_COUNTDOWN ? 0.25f + 0.55f * charge : 0.80f, time, additive);
                QueueVortexMesh(cast.vortexCore, *arg, transform, distance, false);
            }
            QueueVortexMesh(cast.vortexLight, *arg, transform, lightDistance, additive);
        }
        else if ( ability->mode == World::SpecialAbilityMode::SignalHijack )
        {
            const float radius = ability->AreaRadius();
            const vec3d emitter = ability->EmitterPosition(cast.pos);
            const vec3d anchor = view->CalcSclRot.Transform(emitter - view->CalcPos);
            const float distance = anchor.length();
            const float range = World::HorizonDistance(emitter - view->CalcPos, distance, arg->flags);
            if ( range >= limit + ((arg->flags & GFX::RFLAGS_ALPHA_FOG) ? radius : 0.0f) || !GFX::Engine.IsViewSphereVisible(anchor, radius + ability->EmitterHeight()) )
                continue;

            const bool charging = cast.phase == Cast::PHASE_COUNTDOWN;
            const bool closing = cast.phase == Cast::PHASE_CLOSING;
            const float age = closing ? cast.vortexCloseFrom + Cast::CLOSING_TAIL - cast.timer : cast.timer;
            if ( closing && (cast.vortexCloseFrom < 0 || age > ability->duration + 520) )
                continue;
            const float charge = charging ? Smooth(1.0f - age / std::max(1, ability->countdown)) : 1.0f;
            const float wave = charging ? 0.0f : Smooth(age / World::SIGNAL_HIJACK_SWEEP);
            const float fade = charging ? 0.22f + 0.68f * charge :
                1.0f - Smooth((age - World::SIGNAL_HIJACK_SWEEP) / 1100.0f);
            const float spin = (charging ? ability->countdown - age : ability->countdown + age) * 0.002f;
            const bool additive = GFX::Engine.can_destblend != 0;
            const TColorF violet(0.65f, 0.20f, 1.0f, 1.0f);
            const TColorF mint(0.34f, 1.0f, 0.83f, 1.0f);
            auto &mesh = cast.vortexLight;
            mesh.Vertexes.clear();
            mesh.Indixes.clear();
            const vec3f origin(0.0f, 0.0f, 0.0f);
            cast.vortexCore.Vertexes.clear();
            cast.vortexCore.Indixes.clear();
            BuildBlackSectCrest(cast.vortexCore, mesh,
                                 radius * BLACK_SECT_CREST_SCALE * (0.55f + 0.45f * charge), fade,
                                0.45f + 0.40f * charge, spin * 0.11f, view->CalcPos.y > emitter.y, additive);
            if ( charging )
                AddLaserRing(mesh, origin, radius, 10.0f, 72, 0.0f, 0.0f, 0.0f,
                             violet, fade * 0.45f, additive, 1.0f);

            auto surfacePoint = [&](float angle, float ringRadius)
            {
                vec3f point(cosf(angle) * ringRadius, 0.0f, sinf(angle) * ringRadius);
                point.y = GetBareTerrainHeight(emitter.x + point.x, emitter.z + point.z, cast.pos.y)
                          - emitter.y - 36.0f;
                return point;
            };
            for (int i = 0; i < 3; ++i)
            {
                const float sweep = charging ? 0.26f + 0.64f * (1.0f - charge) :
                    std::max(0.0f, wave - i * 0.115f);
                const float rotation = spin * (i == 1 ? -1.0f : 1.0f);
                const auto &hue = i == 0 ? mint : violet;
                if ( charging )
                {
                    AddLaserRing(mesh, vec3f(0.0f, -i * 54.0f, 0.0f), radius * sweep,
                                 23.0f - i * 5.0f, i == 0 ? 72 : 24, rotation,
                                 0.0f, 0.0f, hue, fade, additive, i != 0);
                    continue;
                }

                const float descent = Smooth((age - i * 55.0f) /
                                             (World::SIGNAL_HIJACK_SWEEP - i * 55.0f));
                const float ringRadius = radius * (0.26f + 0.74f * sweep);
                const int sides = i == 0 ? 72 : 48;
                for (int segment = 0; segment <= sides; ++segment)
                {
                    const float angle = rotation + TAU * segment / sides;
                    auto point = surfacePoint(angle, ringRadius);
                    point.y = point.y * descent - i * 54.0f * (1.0f - descent);
                    const auto row = static_cast<GFX::IndexType>(mesh.Vertexes.size());
                    const float mask = i != 0 && segment % 2 ? 0.32f : 1.0f;
                    AddGlowRibbonPoint(mesh, point, vec3f(cosf(angle), 0.0f, sinf(angle)),
                                       23.0f - i * 5.0f, hue, fade * mask, additive);
                    if ( segment > 0 )
                        JoinRows(mesh, row, 5);
                }
            }
            if ( cast.lastSpawnWave >= 0 )
            {
                const float contact = Smooth((age - cast.lastSpawnWave) / 420.0f);
                const float glow = (1.0f - contact) * fade;
                for (int i = 0; i < 16 && glow > 0.01f; ++i)
                {
                    const auto point = surfacePoint(TAU * i / 16.0f, radius * (0.80f + 0.20f * contact));
                    AddBeamSegment(mesh, point, point - vec3f(0.0f, 105.0f + contact * 90.0f, 0.0f),
                                   12.0f, mint, glow, 0.0f, additive, 2);
                }
            }
            const float column = ability->EmitterHeight() * (0.25f + 0.75f * wave);
            AddBeamSegment(mesh, origin, vec3f(0.0f, column, 0.0f), 35.0f,
                           violet, fade, fade * 0.15f, additive);
            for (const auto &flash : cast.captureFlashes)
            {
                const auto offset = flash.pos - emitter;
                const vec3f pos(offset.x, offset.y - 20.0f, offset.z);
                const float t = std::clamp(float(flash.age) / World::CAPTURE_FLASH_LIFE, 0.0f, 1.0f);
                const float intensity = 1.0f - Smooth(t);
                AddLaserRing(mesh, pos, 24.0f + 100.0f * t, 14.0f, 12, -spin, 0.0f, 0.0f,
                             mint, intensity, additive);
                AddBeamSegment(mesh, pos, pos - vec3f(0.0f, 230.0f, 0.0f), 15.0f,
                               mint, intensity, 0.0f, additive, 2);
            }
            mat4x4 transform(view->CalcSclRot);
            transform.m03 = anchor.x;
            transform.m13 = anchor.y;
            transform.m23 = anchor.z;
            QueueVortexMesh(cast.vortexCore, *arg, transform, distance, false);
            if ( !mesh.Indixes.empty() )
                QueueVortexMesh(mesh, *arg, transform, distance, additive);
        }
        else if ( ability->mode == World::SpecialAbilityMode::Spawn && ability->spawn_all_vehicles &&
                  ability->faction == 5 )
            RenderPhantomMuster(arg, cast, *ability);
        else if ( ability->mode == World::SpecialAbilityMode::AirRaid ||
                  ability->mode == World::SpecialAbilityMode::ScrapRain )
            RenderAirRaid(arg, cast, *ability);
        else if ( ability->mode == World::SpecialAbilityMode::SanctaCrux )
        {
            const float skyH = ability->EmitterHeight();
            const float zoneR = ability->AreaRadius();
            const vec3d portalCenter = cast.pos - vec3d::OY(skyH);
            const vec3d cullCenter = cast.pos - vec3d::OY(skyH * 0.45f);
            const vec3d cullViewPos = view->CalcSclRot.Transform(cullCenter - view->CalcPos);
            const float distance = cullViewPos.length();
            const float range = World::HorizonDistance(cullCenter - view->CalcPos, distance, arg->flags);
            const float reach = std::max(zoneR, skyH + 320.0f) * 1.45f;
            if ( range >= limit || !GFX::Engine.IsViewSphereVisible(cullViewPos, reach) )
                continue;

            float charge = 0.0f;
            float openFlash = 0.0f;
            float wavePulse = 0.0f;
            float collapse = 0.0f;
            float portalOpacity = 1.0f;
            float portalScale = 1.0f;
            float beamPower = 0.0f;
            float age = 0.0f;
            if ( cast.phase == Cast::PHASE_COUNTDOWN )
            {
                age = static_cast<float>(ability->countdown - cast.timer);
                charge = Smooth(1.0f - static_cast<float>(cast.timer) / std::max(1, ability->countdown));
                portalScale = 0.20f + 0.66f * Smooth(charge);
                portalOpacity = Smooth(age / 480.0f) * (0.40f + 0.45f * charge);
            }
            else if ( cast.phase == Cast::PHASE_OPEN )
            {
                age = static_cast<float>(ability->countdown) + cast.timer;
                charge = 1.0f;
                const float opening = Smooth(static_cast<float>(cast.timer) / World::SANCTA_CRUX_OPENING);
                portalScale = 0.86f + 0.14f * opening;
                portalOpacity = 0.85f + 0.15f * opening;
                openFlash = 1.0f - Smooth(static_cast<float>(cast.timer) / 520.0f);
                beamPower = Smooth(static_cast<float>(cast.timer) / 320.0f);
                if ( cast.lastSpawnWave >= 0 )
                {
                    const float waveAge = static_cast<float>(cast.timer - cast.lastSpawnWave);
                    wavePulse = std::max(0.0f, 1.0f - Smooth(waveAge / 360.0f));
                }
            }
            else
            {
                const float closingAge = Cast::CLOSING_TAIL - cast.timer;
                if ( cast.vortexCloseFrom < 0 )
                    continue;
                collapse = Smooth(closingAge / 1750.0f);
                age = static_cast<float>(ability->countdown) + cast.vortexCloseFrom + closingAge;
                charge = 1.0f;
                const float opening = Smooth(static_cast<float>(cast.vortexCloseFrom) / World::SANCTA_CRUX_OPENING);
                portalScale = (0.86f + 0.14f * opening) * (1.0f - 0.55f * collapse);
                portalOpacity = closingAge >= 1750.0f ? 0.0f : (1.0f - collapse * collapse);
                beamPower = 1.0f - collapse;
            }
            const float distanceFade = Smooth((limit - range) / std::max(1.0f, static_cast<float>(_normalFadeLength)));
            portalOpacity *= distanceFade;
            const float worldOpacity = distanceFade;
            if ( portalOpacity <= 0.001f && beamPower * worldOpacity <= 0.001f )
                continue;

            const bool additive = GFX::Engine.can_destblend != 0;
            const float time = age / 1024.0f + cast.serial % 17;
            const float radius = SANCTA_CRUX_PORTAL_RADIUS * portalScale;
            const float portalDistance = view->CalcSclRot.Transform(portalCenter - view->CalcPos).length();

            // The emblem is a camera-facing billboard in view space; the burning
            // beam lives in world space over the target ground.
            const vec3d portalViewPos = view->CalcSclRot.Transform(portalCenter - view->CalcPos);
            mat4x4 portalTransform(mat3x3::Ident());
            portalTransform.m03 = portalViewPos.x;
            portalTransform.m13 = portalViewPos.y;
            portalTransform.m23 = portalViewPos.z;

            cast.vortexCore.Vertexes.clear();
            cast.vortexCore.Indixes.clear();
            cast.vortexLight.Vertexes.clear();
            cast.vortexLight.Indixes.clear();
            if ( portalOpacity > 0.001f )
            {
                BuildSanctaCruxPortalCore(cast.vortexCore, radius, time, portalOpacity, charge, collapse);
                BuildSanctaCruxPortalLight(cast.vortexLight, radius, time, portalOpacity, charge, openFlash,
                                           wavePulse, collapse, additive);
            }

            const vec3d anchorViewPos = view->CalcSclRot.Transform(cast.pos - view->CalcPos);
            mat4x4 worldTransform(view->CalcSclRot);
            worldTransform.m03 = anchorViewPos.x;
            worldTransform.m13 = anchorViewPos.y;
            worldTransform.m23 = anchorViewPos.z;

            cast.worldLight.Vertexes.clear();
            cast.worldLight.Indixes.clear();
            BuildSanctaCruxWorldLight(cast.worldLight, *ability, beamPower, wavePulse,
                                      worldOpacity, time, additive);
            DrapeLightOnTerrain(cast.worldLight, *this, cast.pos, ability->AreaRadius());

            QueueVortexMesh(cast.vortexCore, *arg, portalTransform, portalDistance, false);
            QueueVortexMesh(cast.vortexLight, *arg, portalTransform, portalDistance, additive);
            QueueVortexMesh(cast.worldLight, *arg, worldTransform, distance, additive);
        }
    }
}
