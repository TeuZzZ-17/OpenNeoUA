// Smoke rising from ground decals: emitter list and billboard rendering.
#include <algorithm>
#include <cmath>
#include <limits>

#include "grounddecal_limit.h"
#include "grounddecal_smoke.h"
#include "../system/inivals.h"
#include "game/yw.h"
#include "world/horizon.h"

namespace
{

// Cap active decal effects at the global decal limit; 0 disables them.
// "no_limit" on the effect key is still capped by gfx.ground_decal_limit.
static int GroundDecalSmokeLimit()
{
    const int value = System::IniConf::GfxGroundDecalEffectLimit.Get<int32_t>();
    if ( value == std::numeric_limits<int32_t>::max() )
        return World::GroundDecalLimit();
    return std::max(0, std::min(value, World::GroundDecalLimit()));
}

static float GroundDecalSmokeClampUnit(float value)
{
    return std::max(0.0f, std::min(value, 1.0f));
}

constexpr size_t kMaxEntityParticleEmitters = 128;

static float ComputeModelUnitSize(NC_STACK_base *model)
{
    if ( !model )
        return 100.0f;

    float minX = 0.0f, maxX = 0.0f, minY = 0.0f, maxY = 0.0f;
    bool first = true;
    auto expand = [&](float x, float y)
    {
        if ( first )
        {
            minX = maxX = x;
            minY = maxY = y;
            first = false;
            return;
        }
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
        minY = std::min(minY, y);
        maxY = std::max(maxY, y);
    };

    if ( !model->Meshes.empty() )
    {
        for (const GFX::TVertex &v : model->Meshes.front().Vertexes)
            expand((float)v.Pos.x, (float)v.Pos.y);
    }
    else if ( NC_STACK_skeleton *skel = model->GetSkeleton() )
    {
        if ( UAskeleton::Data *data = skel->GetSkelet() )
        {
            for (const UAskeleton::Vertex &v : data->POO)
                expand((float)v.x, (float)v.y);
        }
    }

    if ( first )
        return 100.0f;
    return std::max(std::max(maxX - minX, maxY - minY), 0.001f);
}

// Rolls count, active time and retrigger of a new emitter (decal or unit).
// wholeLife: vehicle emitter without effect_active_time, active until stopped.
static bool GroundDecalSmokeInitEmitter(World::GroundDecalSmoke::Emitter &emitter,
                                        const World::TGroundDecalSmoke &smoke,
                                        const vec3d &pos, float radius, uint32_t seed,
                                        int32_t now, bool wholeLife)
{
    namespace GDS = World::GroundDecalSmoke;

    emitter.params = smoke;
    emitter.pos = pos;
    emitter.radius = radius;
    emitter.startTime = now;
    emitter.seed = seed;
    // Every emitter rolls its own puff count inside effect_count = min~max (rise only).
    const int span = smoke.count_max - smoke.count_min + 1;
    const int rolled = std::min(smoke.count_min + (int)(GDS::HashUnit(GDS::Hash(seed, 0x434e5452u, 0u)) * (float)span),
                                smoke.count_max);
    emitter.count = GDS::ScaledCount(rolled, radius, GDS::kMaxPuffs);
    emitter.duration = wholeLife ? GDS::kWholeLife
                                 : (int32_t)GDS::RangeFrom(GDS::Hash(seed, 0x53445552u, 0u),
                                                           (float)smoke.active_time_min,
                                                           (float)smoke.active_time_max);
    if ( emitter.duration <= 0 ||
         (smoke.mode == World::TGroundDecalSmoke::MODE_RISE && emitter.count <= 0) )
        return false;

    // The effect can restart for as long as its owner lives. One activation
    // never lasts longer than the retrigger interval.
    emitter.activeDuration = emitter.duration;
    emitter.retrigger = wholeLife ? 0 : GDS::RetriggerInterval(smoke, seed);
    if ( emitter.retrigger > 0 )
        emitter.duration = std::min(emitter.duration, emitter.retrigger);
    return true;
}

}

bool NC_STACK_ypaworld::SpawnGroundDecalSmoke(const World::TGroundDecalSmoke &smoke,
                                              const vec3d &pos, float radius, uint32_t seed,
                                              int32_t decalEndTime, World::BuildingPiece building)
{
    namespace GDS = World::GroundDecalSmoke;

    const int limit = GroundDecalSmokeLimit();
    if ( !smoke.enabled || limit <= 0 || smoke.chance <= 0 ||
         smoke.mode == World::TGroundDecalSmoke::MODE_NONE ||
         !pos.IsFinite() || !std::isfinite(radius) || radius <= 0.0f )
        return false;

    // The effect always needs an authored model: 3DS, BASE or VP.
    const bool hasModel = !smoke.mesh3ds.empty() || !smoke.base_model.empty() || smoke.pulse_vp > 0;
    if ( !hasModel )
        return false;

    // Not every decal smokes: the roll is stable for a given decal.
    if ( GDS::HashUnit(GDS::Hash(seed, 0x43484e43u, 0u)) * 100.0f >= (float)smoke.chance )
        return false;

    GDS::Emitter emitter;
    if ( !GroundDecalSmokeInitEmitter(emitter, smoke, pos, radius, seed, _timeStamp, false) )
        return false;
    emitter.building = building;
    emitter.restPos = pos;
    emitter.endTime = decalEndTime;

    _groundDecalSmoke.erase(
        std::remove_if(_groundDecalSmoke.begin(), _groundDecalSmoke.end(),
                       [this](const GDS::Emitter &old)
                       {
                           return GDS::EmitterExpired(old, _timeStamp);
                       }),
        _groundDecalSmoke.end());

    // The oldest smoking decal stops first when the limit is reached.
    while ( _groundDecalSmoke.size() >= (size_t)limit )
        _groundDecalSmoke.erase(_groundDecalSmoke.begin());

    _groundDecalSmoke.push_back(emitter);
    return true;
}

World::GroundDecalSmoke::Emitter *NC_STACK_ypaworld::FindEntityParticleFX(int32_t emitterId)
{
    if ( emitterId <= 0 )
        return nullptr;

    for (World::GroundDecalSmoke::Emitter &emitter : _unitParticleFX)
    {
        if ( emitter.id == emitterId && !emitter.stopped )
            return &emitter;
    }
    return nullptr;
}

void NC_STACK_ypaworld::StopEntityParticleFX(int32_t emitterId)
{
    if ( World::GroundDecalSmoke::Emitter *emitter = FindEntityParticleFX(emitterId) )
        World::GroundDecalSmoke::StopEmitter(*emitter, _timeStamp);
}

int32_t NC_STACK_ypaworld::StartUnitParticleFX(NC_STACK_ypabact *unit,
                                               const World::TParticleFXConfig &config)
{
    namespace GDS = World::GroundDecalSmoke;

    const World::TGroundDecalSmoke smoke = config.ToRiseSmokeParams();
    if ( !unit || !unit->_gid || !smoke.enabled || smoke.chance <= 0 ||
         smoke.mode != World::TGroundDecalSmoke::MODE_RISE || !config.HasVisual() ||
         !unit->_position.IsFinite() )
        return 0;

    _unitParticleFX.erase(
        std::remove_if(_unitParticleFX.begin(), _unitParticleFX.end(),
                       [this](const GDS::Emitter &old) { return GDS::EmitterExpired(old, _timeStamp); }),
        _unitParticleFX.end());
    if ( _unitParticleFX.size() >= kMaxEntityParticleEmitters )
        return 0;

    // Stable per unit: the chance roll and the puff pattern never flicker.
    const uint32_t seed = GDS::Hash(unit->_gid, 0x50465855u, 0u);
    if ( GDS::HashUnit(GDS::Hash(seed, 0x43484e43u, 0u)) * 100.0f >= (float)smoke.chance )
        return 0;

    // Sizes and speeds are percentages of the unit radius, as for a decal radius.
    const float radius = std::max(1.0f, (float)unit->_radius);
    GDS::Emitter emitter;
    if ( !GroundDecalSmokeInitEmitter(emitter, smoke, unit->_position, radius, seed, _timeStamp,
                                      smoke.active_time_max <= 0) )
        return 0;

    emitter.id = _nextParticleEmitterId++;
    if ( _nextParticleEmitterId <= 0 )
        _nextParticleEmitterId = 1;
    emitter.isEntityEmitter = true;
    emitter.localOffset = config.offset;

    // Start points come from the model the unit really shows (a Mimic's copy
    // included); absent random_max_offset = 100% silhouette; explicit <= 0 = exact offset.
    World::TAbsoluteOrPercent offset = config.random_max_offset;
    if ( !offset.defined )
    {
        offset.defined = true;
        offset.percent = true;
        offset.value = 100.0f;
    }
    if ( offset.value > 0.0f )
    {
        emitter.startPoints.reserve(GDS::kStartPoints);
        for (size_t i = 0; i < GDS::kStartPoints; ++i)
        {
            vec3d local(0.0, 0.0, 0.0);
            if ( !SampleAttachedFXLocalPosition(unit, offset, &local) )
            {
                if ( !offset.percent )
                {
                    local.x = (((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f) * offset.value;
                    local.y = (((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f) * offset.value;
                    local.z = (((float)rand() / (float)RAND_MAX) * 2.0f - 1.0f) * offset.value;
                }
                else
                    break;
            }
            emitter.startPoints.push_back(local);
        }
    }

    emitter.params.spread = 0.0f;
    emitter.unitGid = unit->_gid;
    emitter.trailStep = GDS::TrailStep(smoke);
    emitter.trail.reserve(GDS::kTrailSamples);
    GDS::TrailSample now;
    now.time = _timeStamp;
    now.pos = unit->_position;
    now.rot = unit->_rotation;
    GDS::PushTrailSample(emitter, now);

    const int32_t id = emitter.id;
    _unitParticleFX.push_back(std::move(emitter));
    return id;
}

int32_t NC_STACK_ypaworld::StartBuildingParticleFX(const vec3d &pos, float radius, uint32_t seed,
                                                   const World::TParticleFXConfig &config)
{
    namespace GDS = World::GroundDecalSmoke;

    const World::TGroundDecalSmoke smoke = config.ToRiseSmokeParams();
    if ( !smoke.enabled || smoke.chance <= 0 ||
         smoke.mode != World::TGroundDecalSmoke::MODE_RISE || !config.HasVisual() ||
         !pos.IsFinite() )
        return 0;

    _unitParticleFX.erase(
        std::remove_if(_unitParticleFX.begin(), _unitParticleFX.end(),
                       [this](const GDS::Emitter &old) { return GDS::EmitterExpired(old, _timeStamp); }),
        _unitParticleFX.end());
    if ( _unitParticleFX.size() >= kMaxEntityParticleEmitters )
        return 0;

    if ( GDS::HashUnit(GDS::Hash(seed, 0x43484e43u, 0u)) * 100.0f >= (float)smoke.chance )
        return 0;

    const float safeRadius = std::max(1.0f, radius);
    GDS::Emitter emitter;
    if ( !GroundDecalSmokeInitEmitter(emitter, smoke, pos + config.offset, safeRadius, seed, _timeStamp,
                                      smoke.active_time_max <= 0) )
        return 0;

    emitter.id = _nextParticleEmitterId++;
    if ( _nextParticleEmitterId <= 0 )
        _nextParticleEmitterId = 1;
    emitter.isEntityEmitter = true;
    if ( config.random_max_offset.defined )
    {
        if ( config.random_max_offset.value <= 0.0f )
            emitter.params.spread = 0.0f;
        else if ( config.random_max_offset.percent )
            emitter.params.spread = config.random_max_offset.value;
        else
            emitter.params.spread = (config.random_max_offset.value / safeRadius) * 100.0f;
    }
    else
        emitter.params.spread = 35.0f;

    const int32_t id = emitter.id;
    _unitParticleFX.push_back(std::move(emitter));
    return id;
}

void NC_STACK_ypaworld::RenderGroundDecalSmoke(baseRender_msg *arg)
{
    if ( !arg || (_groundDecalSmoke.empty() && _unitParticleFX.empty()) )
        return;

    TF::TForm3D *view = TF::Engine.GetViewPoint();
    if ( !view )
        return;

    namespace GDS = World::GroundDecalSmoke;

    // Puffs follow the visible-world limit and fade out inside the fade length, like every other effect.
    const float drawLimit = GetEffectDrawDistance();
    const float fadeLength = (float)std::max(0, _normalFadeLength);
    const float fadeStart = std::max(0.0f, drawLimit - fadeLength);
    const Common::Point scrSz = System::GetResolution();

    // Render a rise mesh facing the camera, with the puff's tint and opacity.
    const auto queueDisc = [&](GFX::TMesh *mesh, float meshUnit, const vec3d &worldPos,
                               float size, float red, float green, float blue, float alpha)
    {
        alpha = GroundDecalSmokeClampUnit(alpha);
        if ( size <= 0.01f || alpha <= 0.004f )
            return;

        const vec3d viewPos = view->CalcSclRot.Transform(worldPos - view->CalcPos);
        const float distance = viewPos.length();
        const float range = World::HorizonDistance(worldPos - view->CalcPos, distance, arg->flags);
        if ( range >= drawLimit )
            return;

        if ( !GFX::Engine.IsViewSphereVisible(viewPos, size * 0.5f) )
            return;
        if ( GFX::Engine.ProjectedPixelSize(size, (float)viewPos.z, scrSz.y) < 1.5f )
            return;

        alpha = GroundDecalSmokeClampUnit(alpha * World::ComputeSpatialFalloff(range - fadeStart, fadeLength));
        if ( alpha <= 0.004f )
            return;
        mat4x4 transform(mat3x3::Scale(vec3d(size / meshUnit, size / meshUnit, 1.0f)));
        transform.m03 = viewPos.x;
        transform.m13 = viewPos.y;
        transform.m23 = viewPos.z;

        const bool canBatch = mesh->Indixes.size() <= 192 && !(mesh->Mat.Flags & GFX::RFLAGS_DYNAMIC_TEXTURE);
        GFX::TRenderNode &render = GFX::Engine.AllocRenderNode();
        render = GFX::TRenderNode(canBatch ? GFX::TRenderNode::TYPE_SMOKE_PUFF : GFX::TRenderNode::TYPE_MESH);
        render.Mesh = mesh;
        render.Tex = mesh->Mat.Tex;
        render.Flags = mesh->Mat.Flags | arg->flags | GFX::RFLAGS_DISABLE_ZWRITE | GFX::RFLAGS_ALPHABLEND;
        render.Color = mesh->Mat.Color;
        render.ColorMul = GFX::TColorF(GroundDecalSmokeClampUnit(red),
                                        GroundDecalSmokeClampUnit(green),
                                        GroundDecalSmokeClampUnit(blue), alpha);
        render.Colorize = true;
        render.TForm = transform;
        render.Distance = distance;
        render.TimeStamp = arg->globTime;
        render.FrameTime = arg->frameTime;
        render.FogStart = fadeStart;
        render.FogLength = fadeLength;

        arg->adeCount += mesh->Indixes.size() / 3;
        GFX::Engine.QueueRenderMesh(&render);
    };

    const size_t drawBudget = (size_t)std::max<int32_t>(0,
        System::IniConf::GfxGroundDecalEffectDrawLimit.Get<int32_t>());
    _groundDecalSmokeDistances.clear();

    // Decal emitters and vehicle particle_fx emitters share the same puff path.
    const auto renderList = [&](std::vector<GDS::Emitter> &list)
    {
        for (auto it = list.begin(); it != list.end(); )
        {
            // A unit that stopped feeding (removed, recycled) ends its emitter.
            if ( it->unitGid && _timeStamp - it->lastFeedTime > GDS::kUnitFeedTimeout )
                GDS::StopEmitter(*it, _timeStamp);

            int32_t age = _timeStamp - it->startTime;
            if ( GDS::EmitterExpired(*it, _timeStamp) )
            {
                it = list.erase(it);
                continue;
            }
            if ( age >= it->duration )
            {
                // Waiting between two activations.
                if ( age < it->retrigger )
                {
                    ++it;
                    continue;
                }

                // Jump to the activation that contains the current time; a long
                // frame never replays every missed activation.
                it->startTime += (age / it->retrigger) * it->retrigger;
                it->duration = std::min(it->activeDuration, it->retrigger);
                it->meshCycle = -1;
                it->meshCycleStart = 0;
                it->meshCycleLen = 0;
                age = _timeStamp - it->startTime;
                if ( age >= it->duration )
                {
                    ++it;
                    continue;
                }
            }

            float margin = it->radius * 4.0f;
            if (&list == &_groundDecalSmoke)
            {
                // Long-lived plumes may still be visible with their source
                // off screen. Bound the same travel and growth as Evaluate.
                const auto &p = it->params;
                if (p.mode == World::TGroundDecalSmoke::MODE_RISE)
                {
                    const float rise = p.rise_speed * 0.01f * it->radius * (p.puff_time_max * 0.001f);
                    const float lateral = p.spread * 0.01f * it->radius + rise * p.drift * 0.01f;
                    const float size = p.size_max * 0.006f * it->radius * std::max(1.0f, p.growth);
                    margin = std::max(margin, std::hypot(lateral, rise + GDS::kGroundLift + 0.05f * it->radius)
                                              + std::max(GDS::kMinParticleSize, size));
                }
            }

            // Rising puffs climb well above the decal, so the visibility margin is
            // wider than the decal radius.
            const vec3d centerView = view->CalcSclRot.Transform(it->pos - view->CalcPos);
            const float centerDist = (float)centerView.length();
            if ( World::HorizonDistance(it->pos - view->CalcPos, centerDist, arg->flags) <= drawLimit + margin )
            {
                const float cullR = std::max(margin, 120.0f);
                if ( !GFX::Engine.IsViewSphereVisible(centerView, cullR) )
                {
                    ++it;
                    continue;
                }

                // Only decal plumes pile up with the match: unit effects are never budgeted.
                float budgetFade = 1.0f;
                if ( &list == &_groundDecalSmoke )
                {
                    _groundDecalSmokeDistances.push_back(centerDist);
                    budgetFade = GDS::DrawRangeFade(centerDist, _groundDecalSmokeDrawRange);
                    if ( budgetFade <= 0.0f )
                    {
                        ++it;
                        continue;
                    }
                }

                // The crater may be spawned after its decal, overlap another hit
                // or expire while smoke is still active. Sampling the dug surface
                // is costly, so only plumes about to be drawn do it.
                if ( &list == &_groundDecalSmoke )
                {
                    const uint32_t version = TerrainCraterRegionVersion(it->restPos, 0);
                    if ( version != it->surfaceVersion )
                    {
                        it->pos = TerrainCraterSurfacePoint(it->restPos);
                        it->surfaceVersion = version;
                    }
                }

                const World::TGroundDecalSmoke &params = it->params;
                const float gain = params.intensity * 0.01f * budgetFade;
                if ( params.mode == World::TGroundDecalSmoke::MODE_GROUND_PULSE )
                {
                    // Each pulse starts when the previous interval ends. The length is
                    // kept in the emitter because min~max rolls it for every pulse.
                    int cycle = std::max(it->meshCycle, 0);
                    if ( it->meshCycleLen <= 0 )
                        it->meshCycleLen = GDS::PulseInterval(params, it->seed, cycle);
                    while ( age >= it->meshCycleStart + it->meshCycleLen )
                    {
                        it->meshCycleStart += it->meshCycleLen;
                        it->meshCycleLen = GDS::PulseInterval(params, it->seed, ++cycle);
                    }
                    const int interval = it->meshCycleLen;
                    if ( cycle != it->meshCycle )
                    {
                        it->meshCycle = cycle;
                        const uint32_t hash = GDS::Hash(it->seed, cycle, 0x454c4543u);
                        const float angle = GDS::kPi * 2.0f * GDS::HashUnit(hash);
                        const float spread = params.spread * 0.01f * it->radius;
                        const vec3d pos = it->pos + vec3d(std::cos(angle) * spread,
                                                         -GDS::kGroundLift,
                                                         std::sin(angle) * spread);
                        const float size = params.mesh_scale * it->radius / 50.0f;
                        const int life = std::min(params.pulse_time, interval);
                        if ( SpawnTransientVisual(params.pulse_vp, params.mesh3ds, params.base_model,
                                                  pos, mat3x3::RotateZ(angle), life,
                                                  std::max(0.01f, size), params.tint,
                                                  vec3d(1.0, 1.0, 1.0), vec3d(),
                                                  TTransientVPParticleControls(), 10, life / 2) )
                            _transientVPs.back().decalBuilding = it->building;
                    }
                    ++it;
                    continue;
                }
                NC_STACK_base *model = ResolveVisualModel(params.pulse_vp, params.mesh3ds, params.base_model);
                if ( !model )
                {
                    ++it;
                    continue;
                }
                if ( it->cachedModel != model )
                {
                    it->cachedModel = model;
                    it->cachedMeshUnit = ComputeModelUnitSize(model);
                }
                const float meshUnit = it->cachedMeshUnit > 0.0f ? it->cachedMeshUnit : 100.0f;
                int activeCount = GDS::EffectivePuffCount(*it);
                if ( !it->isEntityEmitter && drawLimit > 0.0f && centerDist > drawLimit * 0.35f && activeCount > 2 )
                {
                    const float lodT = std::min(1.0f, (centerDist - drawLimit * 0.35f) / (drawLimit * 0.65f));
                    const int minCount = std::max(2, activeCount / 4);
                    activeCount = std::max(minCount, (int)std::lround((float)activeCount * (1.0f - 0.75f * lodT)));
                }
                GDS::Puff puff;

                if ( !model->Meshes.empty() )
                {
                    GFX::TMesh *plumeMesh = &model->Meshes.front();
                    for (int slot = 0; slot < activeCount; ++slot)
                    {
                        if ( !GDS::Evaluate(*it, slot, age, &puff, activeCount) )
                            continue;
                        if ( it->unitGid )
                            puff.pos = GDS::UnitPuffOrigin(*it, puff) + (puff.pos - it->pos);

                        const float shade = std::min(1.0f, (0.85f + 0.5f * puff.phase) * puff.shade);
                        queueDisc(plumeMesh, meshUnit, puff.pos, puff.size,
                                  params.tint.r * shade, params.tint.g * shade, params.tint.b * shade,
                                  params.tint.a * puff.alpha * gain);
                    }
                }
                else
                {
                    const TF::TForm3D savedTForm = model->TForm();
                    const GFX::TColorF savedTint = arg->tint;
                    const bool savedColorizeTint = arg->colorizeTint;
                    const float savedVPFade = arg->vpFadeFactor;

                    for (int slot = 0; slot < activeCount; ++slot)
                    {
                        if ( !GDS::Evaluate(*it, slot, age, &puff, activeCount) )
                            continue;
                        if ( it->unitGid )
                            puff.pos = GDS::UnitPuffOrigin(*it, puff) + (puff.pos - it->pos);

                        float alpha = GroundDecalSmokeClampUnit(params.tint.a * puff.alpha * gain);
                        if ( puff.size <= 0.01f || alpha <= 0.0f )
                            continue;

                        const vec3d viewPos = view->CalcSclRot.Transform(puff.pos - view->CalcPos);
                        const float distance = World::HorizonDistance(puff.pos - view->CalcPos, viewPos.length(), arg->flags);
                        if ( distance >= drawLimit )
                            continue;
                        alpha = GroundDecalSmokeClampUnit(alpha * World::ComputeSpatialFalloff(distance - fadeStart, fadeLength));
                        if ( alpha <= 0.0f )
                            continue;

                        const float shade = std::min(1.0f, (0.85f + 0.5f * puff.phase) * puff.shade);
                        const float s = puff.size / meshUnit;
                        model->TForm().Pos = puff.pos;
                        model->TForm().SclRot = mat3x3::Scale(vec3d(s, s, s));
                        arg->tint = GFX::TColorF(GroundDecalSmokeClampUnit(params.tint.r * shade),
                                                 GroundDecalSmokeClampUnit(params.tint.g * shade),
                                                 GroundDecalSmokeClampUnit(params.tint.b * shade),
                                                 alpha);
                        arg->colorizeTint = true;
                        arg->vpFadeFactor = alpha;
                        model->Render(arg, nullptr);
                    }

                    model->TForm() = savedTForm;
                    arg->tint = savedTint;
                    arg->colorizeTint = savedColorizeTint;
                    arg->vpFadeFactor = savedVPFade;
                }
            }

            ++it;
        }
    };

    renderList(_groundDecalSmoke);
    _groundDecalSmokeDrawRange = GDS::DrawRange(_groundDecalSmokeDistances, drawBudget);
    renderList(_unitParticleFX);
}

void NC_STACK_ypaworld::ClearGroundDecalSmoke()
{
    _groundDecalSmoke.clear();
    _unitParticleFX.clear();
    _groundDecalSmokeDrawRange = std::numeric_limits<float>::max();
}
