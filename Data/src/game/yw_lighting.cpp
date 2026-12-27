// OpenNeoUA world lighting, render only (no effect on gameplay, saves or netplay):
//  - gfx.dynamic_lights: point lights of explosions, weapon fire, flying rockets,
//    host stations and power stations, added by the standard shader to the baked
//    shading of the world and the units;
//  - gfx.shadow_distance, gfx.shadow_angle, gfx.bloom:
//    switched on for the frame, drawn by GFXEngine (system/screenfx.h).
// Every option is off by default: with all of them off nothing here runs.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <vector>
#include "common/includes.h"
#include "game/yw.h"
#include "world/horizon.h"
#include "game/yw_internal.h"
#include "game/yw_game_impl.h"
#include "game/ypagun.h"
#include "system/inivals.h"

namespace
{

// At most this many flashes are kept; the oldest go first.
constexpr size_t FLASH_LIGHT_LIMIT = 64;

// Lit like the fire of a burning engine.
constexpr float ROCKET_LIGHT_RADIUS = 260.0f;
const std::array<float, 3> ROCKET_LIGHT_COLOR = {0.9f, 0.55f, 0.25f};

// Steady glow of the host stations and of the power stations (which pulse slowly).
const std::array<float, 3> HOST_LIGHT_COLOR = {0.55f, 0.5f, 0.42f};
constexpr float POWER_LIGHT_RADIUS = 900.0f;
constexpr float POWER_LIGHT_HEIGHT = 250.0f;   // above the ground of the sector
const std::array<float, 3> POWER_LIGHT_COLOR = {0.75f, 0.65f, 0.35f};

float ParseBloomStrength(const std::string &text)
{
    if (text.empty())
        return 0.0f;
    char *end = nullptr;
    const float value = std::strtof(text.c_str(), &end);
    if (end == text.c_str() || !std::isfinite(value))
        return 0.0f;
    return std::max(0.0f, std::min(1.0f, value));
}

bool IsGlowingRocket(NC_STACK_ypabact *bact)
{
    if ( !bact || bact->_bact_type != BACT_TYPES_MISSLE || bact->_status == BACT_STATUS_DEAD )
        return false;

    NC_STACK_ypamissile *missile = dynamic_cast<NC_STACK_ypamissile *>(bact);
    if ( !missile )
        return false;

    // Bombs and grenades have no engine.
    const int type = missile->GetMissileType();
    return type == NC_STACK_ypamissile::MISL_DIRECT ||
           type == NC_STACK_ypamissile::MISL_TARGETED ||
           type == NC_STACK_ypamissile::MISL_OBSAVOID;
}

bool IsLitHostStation(NC_STACK_ypabact *bact)
{
    return bact && bact->_bact_type == BACT_TYPES_ROBO && bact->_status != BACT_STATUS_DEAD &&
           !bact->IsInvisibleUnrevealed() && bact->_radius > 0.0f;
}

}

void NC_STACK_ypaworld::AddFlashLight(const vec3d &pos, float radius, float r, float g, float b, int32_t duration)
{
    if ( !System::IniConf::GfxDynamicLights.Get<bool>() || !pos.IsFinite() ||
         !std::isfinite(radius) || radius <= 0.0f || duration <= 0 )
        return;

    // Full: the flash nearest to its end makes room (not a long explosion for a muzzle flash).
    if ( _flashLights.size() >= FLASH_LIGHT_LIMIT )
    {
        const auto remaining = [this](const TFlashLight &light) { return light.start + light.duration - _timeStamp; };
        _flashLights.erase(std::min_element(_flashLights.begin(), _flashLights.end(),
                                            [&](const TFlashLight &a, const TFlashLight &b)
                                            { return remaining(a) < remaining(b); }));
    }

    TFlashLight light;
    light.pos = pos;
    light.radius = radius;
    light.r = r;
    light.g = g;
    light.b = b;
    light.start = _timeStamp;
    light.duration = duration;
    _flashLights.push_back(light);
}

void NC_STACK_ypaworld::PrepareFrameLighting()
{
    TF::TForm3D *view = TF::Engine.GetViewPoint();

    GFX::TFrameEffects effects;
    effects.BloomStrength = ParseBloomStrength(System::IniConf::GfxBloom.Get<std::string>());
    effects.Mipmaps = System::IniConf::GfxMipmaps.Get<bool>();
    effects.Antialias = System::IniConf::GfxAntialias.Get<bool>();
    if ( view )
    {
        const int32_t dist = std::max(YW_SHADOW_DISTANCE_MIN,
            std::min(YW_SHADOW_DISTANCE_MAX, System::IniConf::GfxShadowDistance.Get<int32_t>()));
        effects.ShadowDistance = (float)dist;
        int32_t angleDeg = System::IniConf::GfxShadowAngle.Get<int32_t>() % 360;
        if ( angleDeg < 0 )
            angleDeg += 360;
        const double rad = (double)angleDeg * 3.14159265358979323846 / 180.0;
        effects.ShadowDirection = vec3d::Normalise(
            vec3d(std::cos(rad) * 0.7106335201775948, 1.0, std::sin(rad) * 0.7106335201775948));
        effects.WorldToView = view->CalcSclRot;
        effects.ViewPos = view->CalcPos;
        if (_skyRender && _skyObject)
        {
            effects.HorizonRadius = GetEffectDrawDistance();
            effects.ShadowDistance = std::min(effects.ShadowDistance, effects.HorizonRadius);
        }
    }
    GFX::Engine.SetFrameEffects(effects);

    if ( !System::IniConf::GfxDynamicLights.Get<bool>() )
    {
        _flashLights.clear();
        return;
    }

    if ( !view )
        return;

    const float drawLimit = GetEffectDrawDistance();

    struct TCandidate
    {
        GFX::TPointLight light;
        float score = 0.0f;
    };
    std::vector<TCandidate> candidates;

    const auto consider = [&](const vec3d &pos, float radius, float r, float g, float b)
    {
        const vec3d relative = pos - view->CalcPos;
        const float distance = relative.length();
        if ( World::HorizonDistance(relative, distance, effects.HorizonRadius > 0 ? GFX::RFLAGS_ALPHA_FOG : 0) - radius > drawLimit )
            return;

        TCandidate candidate;
        candidate.light.ViewPos = vec3f(view->CalcSclRot.Transform(relative));
        candidate.light.Radius = radius;
        candidate.light.Color = GFX::TColorF(r, g, b, 1.0f);
        // Bright, big and near first.
        candidate.score = std::max(r, std::max(g, b)) * radius / std::max(distance, 50.0f);
        candidates.push_back(candidate);
    };

    // Flashes fade out over their life; a timestamp from another level is dropped.
    for (auto it = _flashLights.begin(); it != _flashLights.end(); )
    {
        const int32_t age = _timeStamp - it->start;
        if ( age < 0 || age >= it->duration )
        {
            it = _flashLights.erase(it);
            continue;
        }

        const float life = 1.0f - (float)age / (float)it->duration;
        consider(it->pos, it->radius * (0.8f + 0.2f * life), it->r * life, it->g * life, it->b * life);
        ++it;
    }

    const int sectors = std::min(_renderSectors - 1, YW_RENDER_SECTORS_MAX + 1);
    for (int j = 0; j < sectors; j++)
    {
        for (int i = 0; i < sectors; i++)
        {
            const TRenderingSector &sct = rendering_sectors[j][i];
            if ( !sct.dword4 || !sct.p_cell )
                continue;

            const cellArea *cell = sct.p_cell;
            if ( cell->PurposeType == cellArea::PT_POWERSTATION )
            {
                vec3d pos = World::SectorIDToCenterPos3(cell->CellId);
                pos.y = cell->height - POWER_LIGHT_HEIGHT;
                const float pulse = 0.85f + 0.15f * std::sin((float)_timeStamp * 0.002f);
                consider(pos, POWER_LIGHT_RADIUS, POWER_LIGHT_COLOR[0] * pulse,
                         POWER_LIGHT_COLOR[1] * pulse, POWER_LIGHT_COLOR[2] * pulse);
            }

            for (NC_STACK_ypabact *bact : cell->unitsList)
            {
                if ( IsGlowingRocket(bact) )
                    consider(bact->_position, ROCKET_LIGHT_RADIUS,
                             ROCKET_LIGHT_COLOR[0], ROCKET_LIGHT_COLOR[1], ROCKET_LIGHT_COLOR[2]);
                else if ( IsLitHostStation(bact) )
                    // From under the body, where its engines are.
                    consider(bact->_position + vec3d(0.0, bact->_radius * 0.5, 0.0),
                             std::max(600.0f, std::min(bact->_radius * 5.0f, 1500.0f)),
                             HOST_LIGHT_COLOR[0], HOST_LIGHT_COLOR[1], HOST_LIGHT_COLOR[2]);
            }
        }
    }

    const size_t keep = std::min(candidates.size(), (size_t)GFX::MAX_POINT_LIGHTS);
    std::partial_sort(candidates.begin(), candidates.begin() + keep, candidates.end(),
                      [](const TCandidate &a, const TCandidate &b) { return a.score > b.score; });

    std::vector<GFX::TPointLight> lights;
    lights.reserve(keep);
    for (size_t index = 0; index < keep; index++)
        lights.push_back(candidates[index].light);
    GFX::Engine.SetFrameLights(lights);
}
