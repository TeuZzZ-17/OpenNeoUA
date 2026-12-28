// Weather lives in world space. Only the recycling volume tracks the camera.
#include "game/yw.h"
#include "game/yw_internal.h"
#include <random>

using World::Weather;
using World::WeatherSystem;

double WeatherSystem::Wind(double t, float gust)
{
    return std::max(0.05, 1 + gust * (0.50 * std::sin(t * 0.79) +
        0.31 * std::sin(t * 1.73 + 2.8) + 0.19 * std::sin(t * 0.37 - 1.2)));
}

namespace
{
double Wrap(double x, double half)
{
    if (std::abs(x) <= half)
        return x;
    return x - std::floor((x + half) / (2 * half)) * (2 * half);
}

double Smooth(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

// How strongly a gust shows up in the wind's dust plumes. Light phases (low
// `wind`) pass through; heavy phases (up to ~2.25) are held back.
double BreezePlume(double wind)
{
    // TODO(human): shape the heavy phase. The default is a hard ceiling.
    return std::min(wind, 0.7);
}
}

void WeatherSystem::Step(NC_STACK_ypaworld &world, const World::TAtmosphericFXProfile &profile,
                         const vec3d &camera, int32_t time)
{
    const auto &r = profile.spawn_radius;
    const auto center = camera + profile.spawn_offset;
    const bool sand = profile.weather == Weather::Sand;
    const bool spores = profile.weather == Weather::Spores;
    const bool breeze = profile.weather == Weather::Wind;
    const bool snow = profile.weather == Weather::Snow || spores;
    const double t = time * 0.001;
    const double wind = Wind(t, profile.gust);
    const bool init = particles.size() != size_t(profile.count) || time < lastTime;
    if (!init && time == lastTime)
        return;
    const double dt = init ? 0 : std::min(0.15, (double(time) - lastTime) * 0.001);
    lastTime = time;

    // A private sequence keeps rendering independent of AI, shots and network state.
    constexpr int side = 32;
    if (init)
    {
        surfaces.assign(side * side, {});
        particles.assign(profile.count, {});
        std::minstd_rand rng(173);
        auto sample = [&]() { return double(rng()) / rng.max() * 2 - 1; };
        for (auto &p : particles)
        {
            p.position = center + vec3d(sample() * r.x, sample() * r.y, sample() * r.z);
            const auto &v = profile.velocity_random;
            p.variation = vec3d(sample() * v.x, sample() * v.y, sample() * v.z);
            p.phase = float(3.141593 * sample());
            p.size = float(0.95 + 0.48 * sample());
            p.dust = (sand || spores || breeze) && sample() < (breeze ? -0.30 : spores ? -0.90 : -0.73);
        }
    }

    // Sample the top of terrain and buildings on a sliding grid. Refresh damaged
    // roofs without firing a ray per drop. Missing samples rely on depth testing.
    int budget = init ? 96 : 24;
    const double spacing = std::max({r.x, r.z, 60.0}) / 15;
    for (auto &p : particles)
    {
        auto &pos = p.position;
        const double phase = p.phase + t * (1.3 + p.size);
        const double eddy = std::sin(0.019 * pos.x + 0.013 * pos.z - t * 1.4);
        p.velocity = profile.velocity + p.variation;
        p.velocity.x *= wind;
        p.velocity.z *= wind;
        if (snow)
        {
            p.velocity.x += 8 * std::sin(phase) + 6 * eddy;
            p.velocity.z += 6 * std::cos(phase * 0.83);
            p.velocity.y += 3 * std::cos(phase * 1.6);
        }
        else if (sand || breeze)
        {
            p.velocity.y += 18 * eddy * wind;
            p.velocity.z += 12 * std::sin(phase);
            if (p.dust)
                p.velocity *= 0.64;
        }

        if (p.splash > 0)
        {
            p.splash -= float(dt);
            if (p.splash > 0)
                continue;
            pos.y = center.y - r.y;
        }
        const double oldY = pos.y;
        pos += p.velocity * dt;
        pos.x = center.x + Wrap(pos.x - center.x, r.x);
        pos.z = center.z + Wrap(pos.z - center.z, r.z);
        pos.y = center.y + Wrap(pos.y - center.y, r.y);

        const int x = int(std::floor(pos.x / spacing));
        const int z = int(std::floor(pos.z / spacing));
        auto &cell = surfaces[(unsigned(z) % side) * side + unsigned(x) % side];
        const bool hit = cell.stamp >= 0 && cell.x == x && cell.z == z;
        if (budget && (!hit || time - cell.stamp > 1200))
        {
            --budget;
            ypaworld_arg136 ray{};
            ray.stPos = vec3d((x + 0.5) * spacing, -50000, (z + 0.5) * spacing);
            ray.vect = vec3d::OY(100000);
            world.ypaworld_func136(&ray);
            cell = {x, z, time, ray.isect ? ray.isectPos.y : 50000.0};
        }
        else if (!hit)
            continue;

        if (sand)
        {
            // Saltation. Gusts lift low grains in sheets, fine dust stays aloft.
            const double lift = (p.dust ? 55 : 9) * (1.15 + eddy) * wind;
            if (pos.y > cell.height - lift)
                pos.y -= (pos.y - cell.height + lift) * (1 - std::exp(-dt * 4));
            pos.y = std::min(pos.y, cell.height - 1.0);
            if (pos.y < center.y - r.y)
                pos.y = center.y - r.y;
        }
        else if (pos.y >= cell.height)
        {
            if (!snow && !breeze && oldY < cell.height && pos.y - cell.height < 30)
            {
                pos.y = cell.height - 0.6;
                p.splash = 0.105f;
            }
            else
            {
                // A newly sampled column may contain many buried particles.
                // Distribute them over the open air instead of dropping a single sheet.
                const double top = center.y - r.y;
                const double depth = std::max(0.0, cell.height - top);
                pos.y = top + (oldY >= cell.height ? (0.5 + 0.155 * p.phase) * depth : 0);
            }
        }
    }
}

void NC_STACK_ypaworld::RenderWeather(baseRender_msg &arg)
{
    const auto &profile = _atmosphericFXProfile;
    if (!profile.valid || profile.weather == Weather::None)
        return;
    auto *view = TF::Engine.GetViewPoint();
    if (!view)
        return;
    NC_STACK_base *model = nullptr;
    if (!profile.mesh3ds.empty())
        model = GetSharedExternalMesh(profile.mesh3ds);
    if (!model && !profile.basePath.empty())
        model = GetSharedExternalBase(profile.basePath);
    if (!model && profile.vp > 0 && size_t(profile.vp) < _vhclModels.size())
        model = _vhclModels[profile.vp];
    if (!model || model->Meshes.empty())
        return;

    _weather.Step(*this, profile, view->CalcPos, arg.globTime);
    const auto &radius = profile.spawn_radius;
    const double t = arg.globTime * 0.001;
    const double wind = WeatherSystem::Wind(t, profile.gust);
    const auto &color = profile.tint;
    const double reach = model->GetVisualReach() * std::max({profile.scale.x, profile.scale.y, profile.scale.z});
    const bool rain = profile.weather == Weather::Rain;
    const bool spores = profile.weather == Weather::Spores;
    const bool breeze = profile.weather == Weather::Wind;
    const bool snow = profile.weather == Weather::Snow || spores;

    // One dynamic batch per material. Reuse its buffers and keep the original
    // model's vertices, UV, diffuse color and alpha. Depth test against the world.
    _weather.batches.resize(model->Meshes.size());
    size_t index = 0;
    for (const auto &source : model->Meshes)
    {
        auto &mesh = _weather.batches[index++];
        mesh.Vertexes.clear();
        mesh.Indixes.clear();
        if (source.Vertexes.empty() || source.Indixes.empty())
            continue;
        for (const auto &p : _weather.particles)
        {
            const vec3d offset = p.position - view->CalcPos;
            const vec3d eye = view->CalcSclRot.Transform(offset);
            const double bound = reach * p.size * (p.dust ? 136 : (rain ? 3 : 2.6));
            if (eye.z <= GFX::Engine.GetProjectionNear() || !GFX::Engine.IsViewSphereVisible(eye, bound))
                continue;
            const auto local = offset - profile.spawn_offset;
            const double edge = std::max({std::abs(local.x) / radius.x, std::abs(local.y) / radius.y,
                                          std::abs(local.z) / radius.z});
            double alpha = color.a * Smooth((1 - edge) * 4) * Smooth((eye.z - 5) / (p.dust ? 80 : 24));
            if (alpha < 0.003)
                continue;

            double sx = p.size, sy = p.size, angle = 0, shade = 1;
            if (p.splash > 0)
            {
                const double age = 1 - p.splash / 0.105;
                sx *= 1.3 + age * 5;
                sy *= 0.16 * (1 - age);
                alpha *= 0.7 * (1 - age);
            }
            else if (rain)
            {
                const auto v = view->CalcSclRot.Transform(p.velocity);
                const double dx = v.x - v.z * eye.x / eye.z;
                const double dy = v.y - v.z * eye.y / eye.z;
                angle = std::atan2(-dx, dy);
                // Downpours: broad sheets of heavier rain drifting across the world.
                const double surge = Smooth(0.5 + 0.34 * std::sin(0.012 * p.position.x + 0.008 * p.position.z - t * 1.15)
                                                + 0.26 * std::sin(t * 0.27));
                sx *= 0.8;
                sy *= std::clamp(std::hypot(dx, dy) / 175, 0.08, 2.5) * (0.8 + 0.45 * surge);
                alpha *= 0.4 + 0.6 * surge;
            }
            else if (spores && !p.dust)
            {
                angle = p.phase + t * 0.44;
                const double pulse = std::sin(p.phase * 4 + t * 1.8);
                shade = 0.88 + 0.12 * pulse;
                alpha *= 0.73 + 0.27 * pulse;
                sx *= 0.85 + 0.14 * std::sin(angle);
            }
            else if (snow && !p.dust)
            {
                angle = p.phase + 0.9 * std::sin(t * 1.7 + p.phase);
                sx *= 0.68 + 0.32 * std::cos(t * 3 + p.phase);
            }
            else if (p.dust)
            {
                sx *= spores ? 21 : breeze ? 48 : 130;
                sy *= spores ? 16 : breeze ? 4 : 46;
                angle = 0.19 * std::sin(t * 0.8 + p.phase);
                // Suspended dust alternates between lit and shaded plumes.
                shade = 0.74 + 0.22 * std::cos(p.phase + t * 0.35);
                alpha *= breeze ? 0.28 * BreezePlume(wind) : (spores ? 0.10 : 0.22) * wind;
            }
            else
            {
                const auto v = view->CalcSclRot.Transform(p.velocity);
                angle = std::atan2(v.y, v.x);
                // Gusts must not turn wind grains into long streaks.
                sx *= std::clamp(std::hypot(v.x, v.y) / 75, 0.65, breeze ? 1.5 : 2.6);
                sy *= 0.56;
                shade = 0.58 + 0.32 * std::sin(p.phase);
            }
            const double c = std::cos(angle), s = std::sin(angle);
            const size_t start = mesh.Vertexes.size();
            if (start + source.Vertexes.size() > std::numeric_limits<GFX::IndexType>::max())
                break;
            for (const auto &v : source.Vertexes)
            {
                const double x = v.Pos.x * sx * profile.scale.x;
                const double y = v.Pos.y * sy * profile.scale.y;
                const vec3f pos(eye.x + c*x - s*y, eye.y + s*x + c*y, eye.z + v.Pos.z * p.size * profile.scale.z);
                mesh.Vertexes.emplace_back(pos, v.TexCoord,
                    GFX::TColorF(v.Color.r * color.r * shade, v.Color.g * color.g * shade,
                                 v.Color.b * color.b * shade, v.Color.a * alpha));
            }
            for (auto i : source.Indixes)
                mesh.Indixes.push_back(GFX::IndexType(start + i));
        }
        if (mesh.Indixes.empty())
            continue;
        if (source.Mat.Tex && !GFX::Engine.AllocTexture(source.Mat.Tex))
            continue;
        GFX::Engine.MeshMakeVBO(&mesh);
        auto &node = GFX::Engine.AllocRenderNode();
        node = GFX::TRenderNode(GFX::TRenderNode::TYPE_MESH);
        node.Mesh = &mesh;
        node.Flags = GFX::RFLAGS_DISABLE_ZWRITE | GFX::RFLAGS_ALPHABLEND | GFX::RFLAGS_SMOOTH_COLOR |
                     GFX::RFLAGS_TWO_SIDED | GFX::RFLAGS_NO_SHADOW_CAST;
        node.Tex = source.Mat.Tex;
        if (node.Tex)
            node.Flags |= GFX::RFLAGS_TEXTURED;
        node.Color = GFX::TColorF(1,1,1,1);
        node.Distance = radius.z * 0.5;
        node.TimeStamp = arg.globTime;
        node.FrameTime = arg.frameTime;
        arg.adeCount += mesh.Indixes.size() / 3;
        GFX::Engine.QueueRenderMesh(&node);
    }
}
