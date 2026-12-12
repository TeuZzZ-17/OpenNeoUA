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

void QueueVortexMesh(TMesh &mesh, baseRender_msg &arg, const mat4x4 &transform, float distance,
                     bool additive)
{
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
        if ( !ability || !ability->spore_vortex )
            continue;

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
}
