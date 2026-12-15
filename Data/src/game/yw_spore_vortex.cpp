#include "game/yw.h"
#include "game/yw_internal.h"
#include "nucleus/base.h"

#include <algorithm>
#include <cmath>

namespace
{
using Cast = NC_STACK_ypaworld::TSpecialAbilityCast;
using GFX::TColorF;
using GFX::TMesh;

constexpr float TAU = 6.28318530718f;
constexpr float PORTAL_RADIUS = 345.0f;
constexpr float WAVE_SECONDS = 1.15f;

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

void BuildLaserStormCore(TMesh &mesh, float zoneR, float skyH, float time, float opacity)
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
            mesh.Vertexes.emplace_back(pt, tUtV{}, TColorF(0.05f, 0.008f, 0.008f, opacity * alphas[j]));
        }
        if ( i > 0 )
            JoinRows(mesh, row, ROW_WIDTH);
    }
}

void BuildLaserStormLight(TMesh &mesh, const Cast &cast, const World::TSpecialAbilityProfile &ability,
                          float zoneR, float skyH, float time, float opacity,
                          float charge, float openAmt, float collapse, bool additive)
{
    const TColorF crimson(1.0f, 0.10f, 0.04f);
    const TColorF molten(1.0f, 0.42f, 0.08f);
    const TColorF scarlet(1.0f, 0.22f, 0.05f);
    const TColorF whiteHot(1.0f, 0.94f, 0.86f);

    const float skyScale = cast.phase == Cast::PHASE_COUNTDOWN
        ? (0.35f + 0.65f * charge)
        : (cast.phase == Cast::PHASE_OPEN ? (0.85f + 0.15f * openAmt) : (1.0f - collapse * 0.7f));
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
    (void)ability;
}

void QueueVortexMesh(TMesh &mesh, baseRender_msg &arg, const mat4x4 &transform, float distance,
                     bool additive)
{
    if ( mesh.Vertexes.empty() || mesh.Indixes.empty() )
        return;

    GFX::Engine.MeshMakeVBO(&mesh);
    auto &node = GFX::Engine.AllocRenderNode();
    node = GFX::TRenderNode(GFX::TRenderNode::TYPE_MESH);
    node.Mesh = &mesh;
    node.Flags = GFX::RFLAGS_DISABLE_ZWRITE | GFX::RFLAGS_SMOOTH_COLOR | GFX::RFLAGS_TWO_SIDED |
                 (additive ? GFX::RFLAGS_LUMTRACY : GFX::RFLAGS_ALPHABLEND);
    node.Color = TColorF(1, 1, 1, 1);
    node.TForm = transform;
    node.Distance = distance;
    node.TimeStamp = arg.globTime;
    node.FrameTime = arg.frameTime;
    arg.adeCount += mesh.Indixes.size() / 3;
    GFX::Engine.QueueRenderMesh(&node);
}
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

        if ( ability->spore_vortex )
        {
            const vec3d center = cast.pos + ability->spawn_offset;
            const vec3d viewPos = view->CalcSclRot.Transform(center - view->CalcPos);
            const float distance = viewPos.length();
            const float reach = PORTAL_RADIUS * 2.2f;
            if ( distance >= limit || !GFX::Engine.IsViewSphereVisible(viewPos, reach) )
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
            opacity *= Smooth((limit - distance) / std::max(1.0f, static_cast<float>(_normalFadeLength)));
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
            QueueVortexMesh(cast.vortexCore, *arg, transform, distance, false);
            QueueVortexMesh(cast.vortexLight, *arg, transform, distance, GFX::Engine.can_destblend != 0);
        }
        else if ( ability->laser_storm )
        {
            const float skyH = ability->laser_height > 0.0f ? ability->laser_height : World::LASER_STORM_DEFAULT_HEIGHT;
            const float zoneR = ability->radius > 0.0f ? ability->radius : 700.0f;
            const vec3d cullCenter = cast.pos - vec3d::OY(skyH * 0.45f);
            const vec3d cullViewPos = view->CalcSclRot.Transform(cullCenter - view->CalcPos);
            const float distance = cullViewPos.length();
            const float reach = std::max(zoneR, skyH) * 1.45f;
            if ( distance >= limit || !GFX::Engine.IsViewSphereVisible(cullViewPos, reach) )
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
            opacity *= Smooth((limit - distance) / std::max(1.0f, static_cast<float>(_normalFadeLength)));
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
            BuildLaserStormCore(cast.vortexCore, zoneR, skyH, time, opacity);
            cast.vortexLight.Vertexes.clear();
            cast.vortexLight.Indixes.clear();
            BuildLaserStormLight(cast.vortexLight, cast, *ability, zoneR, skyH, time, opacity,
                                 charge, openAmt, collapse, additive);
            QueueVortexMesh(cast.vortexCore, *arg, transform, distance, false);
            QueueVortexMesh(cast.vortexLight, *arg, transform, distance, additive);
        }
    }
}
