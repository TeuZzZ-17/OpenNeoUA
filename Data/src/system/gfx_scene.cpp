// GFXEngine: 3D scene rendering: horizon fog, meshes, projected decals, sun shadows, bloom and rasterization.
// GFXEngine: rendering back end (SDL_GPU, see gpu.h), render nodes, textures, 2D drawing.
#include "../fmtlib/printf.h"
// Extended unit-icon keys retain the original 256-entry font table.
#include "common/glyph_key.h"

#include <queue>

#include "gfx.h"
#include "common/utils.h"
#include "common/env.h"
#include "common/common.h"
#include "common/ini.h"
#include "../gui/root.h"
#include "nucleus/bitmap.h"
#include "nucleus/ilbm.h"
#include "nucleus/loaders.h"
#include "common/log.h"
#include "gui/font.h"
#include "inivals.h"
#include "gametime.h"
#include "framepacer.h"
#include "world/locations.h"
#include "world/consts.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <utility>

namespace GFX
{
struct HorizonFogConfig
{
    bool FogEnable = true;
    bool FogStartOverride = false;
    bool FogLengthOverride = false;
    float FogStart = 0.0f;
    float FogLength = 0.0f;
    float FogStrength = 0.8f;
    TColorF FogColor = TColorF(150.0f / 255.0f, 155.0f / 255.0f, 160.0f / 255.0f, 1.0f);

    bool DarkEnable = true;
    bool DarkStartOverride = false;
    bool DarkLengthOverride = false;
    float DarkStart = 0.0f;
    float DarkLength = 0.0f;
    float DarkStrength = 0.65f;
    TColorF DarkColor = TColorF(0.0, 0.0, 0.0, 1.0);
};

static HorizonFogConfig gHorizonFogConfig;

static float HorizonClamp01(float v)
{
    if (v < 0.0f)
        return 0.0f;
    if (v > 1.0f)
        return 1.0f;
    return v;
}

static bool HorizonParseFloat(std::string s, float *out)
{
    s = StrTrim(s);
    if (s.empty())
        return false;

    for (char &c : s)
    {
        if (c == ',')
            c = '.';
    }

    try
    {
        size_t pos = 0;
        float v = std::stof(s, &pos);
        size_t rest = s.find_first_not_of(" \t\r\n", pos);
        if (rest != std::string::npos)
            return false;

        *out = v;
        return true;
    }
    catch (...)
    {
        return false;
    }
}

static float HorizonReadStrength(const std::string &s, float fallback)
{
    float v = fallback;
    if (!HorizonParseFloat(s, &v))
        v = fallback;

    return HorizonClamp01(v);
}

static int HorizonClampColor(int v)
{
    if (v < 0)
        return 0;
    if (v > 255)
        return 255;
    return v;
}

static TColorF HorizonParseColor(std::string s, const TColorF &fallback)
{
    s = StrTrim(s);
    if (s.empty())
        return fallback;

    std::vector<std::string> parts = Stok::Split(s, "|, \t");
    if (parts.size() < 3)
        return fallback;

    try
    {
        int r = HorizonClampColor(std::stoi(parts[0]));
        int g = HorizonClampColor(std::stoi(parts[1]));
        int b = HorizonClampColor(std::stoi(parts[2]));

        return TColorF((float)r / 255.0f, (float)g / 255.0f, (float)b / 255.0f, 1.0f);
    }
    catch (...)
    {
        return fallback;
    }
}

static void HorizonLoadConfigFromIni()
{
    HorizonFogConfig cfg;

    cfg.FogEnable = System::IniConf::GfxHorizonFogEnable.Get<bool>();
    cfg.FogStartOverride = HorizonParseFloat(System::IniConf::GfxHorizonFogStart.Get<std::string>(), &cfg.FogStart);
    cfg.FogLengthOverride = HorizonParseFloat(System::IniConf::GfxHorizonFogLength.Get<std::string>(), &cfg.FogLength);
    cfg.FogStrength = HorizonReadStrength(System::IniConf::GfxHorizonFogStrength.Get<std::string>(), 0.8f);
    cfg.FogColor = HorizonParseColor(System::IniConf::GfxHorizonFogColor.Get<std::string>(), cfg.FogColor);

    cfg.DarkEnable = System::IniConf::GfxHorizonDarkEnable.Get<bool>();
    cfg.DarkStartOverride = HorizonParseFloat(System::IniConf::GfxHorizonDarkStart.Get<std::string>(), &cfg.DarkStart);
    cfg.DarkLengthOverride = HorizonParseFloat(System::IniConf::GfxHorizonDarkLength.Get<std::string>(), &cfg.DarkLength);
    cfg.DarkStrength = HorizonReadStrength(System::IniConf::GfxHorizonDarkStrength.Get<std::string>(), 0.65f);
    cfg.DarkColor = HorizonParseColor(System::IniConf::GfxHorizonDarkColor.Get<std::string>(), cfg.DarkColor);

    gHorizonFogConfig = cfg;
}

void GFXEngine::ReloadHorizonConfig()
{
    HorizonLoadConfigFromIni();
}

static float HorizonDefaultAlphaFogStart(float fogStart, float fogLength)
{
    // OpenNeoUA: push the transparent horizon mist farther away from the player.
    // This keeps the atmosphere visible only in the far band instead of in mid-range.
    return fogStart + fogLength * 0.46f;
}

static float HorizonDefaultAlphaFogLength(float fogLength)
{
    // Keep the distant dissolve gradual after moving it farther back.
    return fogLength * 0.90f;
}

static float HorizonAlphaFogStart(float fogStart, float fogLength)
{
    return gHorizonFogConfig.FogStartOverride
         ? gHorizonFogConfig.FogStart
         : HorizonDefaultAlphaFogStart(fogStart, fogLength);
}

static float HorizonAlphaFogLength(float fogLength)
{
    return gHorizonFogConfig.FogLengthOverride
         ? gHorizonFogConfig.FogLength
         : HorizonDefaultAlphaFogLength(fogLength);
}

static float HorizonDarkFogStart(float fogStart, float fogLength)
{
    // Keep the black matte aligned with the far alpha band: less near fog, darker horizon.
    return gHorizonFogConfig.DarkStartOverride
         ? gHorizonFogConfig.DarkStart
         : HorizonDefaultAlphaFogStart(fogStart, fogLength);
}

static float HorizonDarkFogLength(float fogLength)
{
    // Reach black faster inside the far band, so the edge reads as dark horizon
    // instead of bright sky-colored mist.
    return gHorizonFogConfig.DarkLengthOverride
         ? gHorizonFogConfig.DarkLength
         : HorizonDefaultAlphaFogLength(fogLength) * 0.22f;
}

static bool HorizonAlphaFogEnabled(float fogLength)
{
    return gHorizonFogConfig.FogEnable
        && gHorizonFogConfig.FogStrength > 0.0f
        && HorizonAlphaFogLength(fogLength) > 0.0f;
}

static bool HorizonDarkFogEnabled(float fogLength)
{
    return gHorizonFogConfig.DarkEnable
        && gHorizonFogConfig.DarkStrength > 0.0f
        && HorizonDarkFogLength(fogLength) > 0.0f;
}

// Fog of a node: the same result for meshes and for the decals painted on them.
void GFXEngine::ApplyFogStates(uint32_t flags, float fogStart, float fogLength)
{
    if ( (flags & RFLAGS_FOG) && !(flags & RFLAGS_SKY) )
    {
        _states.Fog = true;
        _states.FogStart = fogStart;
        _states.FogLength = fogLength;
        _states.FogStrength = 1.0f;
        _states.FogColor = TColorF(0.0, 0.0, 0.0, 1.0);
    }

    if ((flags & RFLAGS_ALPHA_FOG) && (flags & RFLAGS_FOG) && !(flags & RFLAGS_SKY) && fogLength > 0.0f)
    {
        const bool atmosphereFog = HorizonAlphaFogEnabled(fogLength);
        const bool darkFog = HorizonDarkFogEnabled(fogLength);

        _states.Fog = false;
        _states.AFog = (atmosphereFog || darkFog) ? 1 : 0;

        if (_states.AFog)
        {
            _states.AFogStart = HorizonAlphaFogStart(fogStart, fogLength);
            _states.AFogLength = HorizonAlphaFogLength(fogLength);
            _states.AFogStrength = atmosphereFog ? gHorizonFogConfig.FogStrength : 0.0f;
            _states.AFogColor = gHorizonFogConfig.FogColor;
        }

        if (darkFog)
        {
            _states.Fog = true;
            _states.FogStart = HorizonDarkFogStart(fogStart, fogLength);
            _states.FogLength = HorizonDarkFogLength(fogLength);
            _states.FogStrength = gHorizonFogConfig.DarkStrength;
            _states.FogColor = gHorizonFogConfig.DarkColor;
        }

        // Atmosphere V2 blends RGB and preserves the original alpha/depth.
        // Do not force transparent sorting/blending for opaque world geometry.
    }
}

void GFXEngine::RenderingMesh(TRenderNode *nod)
{
    if ( !_sceneBeginned )
        return;

    if (!nod)
        return;

    TMesh *mesh = nod->Mesh;

    if (!mesh || !mesh->gpuVertexBuf || !mesh->gpuIndexBuf)
        return;

    uint32_t flags = nod->Flags;

    _states.Shaded = false;
    _states.SrcBlend = GPU::Blend::One;
    _states.DstBlend = GPU::Blend::Zero;
    _states.AlphaBlend = false;
    _states.Zwrite = true;
    _states.Tex = 0;
    _states.LinearFilter = (_filter != 0);
    _states.Fog = false;
    _states.AlphaTest = false;
    _states.AFog = false;
    _states.Prog = _stdShaderProg;

    if ( flags & RFLAGS_TEXTURED )
    {
        if (nod->Tex)
            _states.Tex = nod->Tex->hwTex;
    }

    if ( flags & RFLAGS_SHADED )
    {
        _states.Shaded = true;
    }

    if ( flags & RFLAGS_LUMTRACY )
    {
        if ( !_zbuf_when_tracy )
            _states.Zwrite = false;

        if ( can_destblend )
        {
            _states.AlphaBlend = true;
            _states.SrcBlend = GPU::Blend::One;
            _states.DstBlend = GPU::Blend::One;
            _states.Shaded = false;
        }
        else if ( can_srcblend )
        {
            _states.AlphaBlend = true;
            _states.SrcBlend = GPU::Blend::SrcAlpha;
            _states.DstBlend = GPU::Blend::OneMinusSrcAlpha;
            _states.Shaded = false;
        }
        else if ( can_stippling )
        {
            _states.AlphaBlend = true;
            _states.SrcBlend = GPU::Blend::SrcAlpha;
            _states.DstBlend = GPU::Blend::OneMinusSrcAlpha;
            _states.Shaded = false;
        }
    }
    else if ( flags & RFLAGS_ZEROTRACY )
    {
        _states.AlphaTest = true;

        if ( _pixfmt->bytes_per_pixel != 1 )
        {
            _states.SrcBlend = GPU::Blend::SrcAlpha;
            _states.DstBlend = GPU::Blend::OneMinusSrcAlpha;
        }

        _states.AlphaBlend = true;
        _states.LinearFilter = false;
    }
    else if ( flags & RFLAGS_ALPHABLEND )
    {
        _states.AlphaBlend = true;
        _states.SrcBlend = GPU::Blend::SrcAlpha;
        _states.DstBlend = GPU::Blend::OneMinusSrcAlpha;
    }

    if (flags & RFLAGS_SKY)
        _states.Shaded = true;

    if (flags & RFLAGS_DISABLE_ZWRITE)
        _states.Zwrite = false;

    if (flags & RFLAGS_SMOOTH_COLOR)
        _states.Shaded = true;

    ApplyFogStates(flags, nod->FogStart, nod->FogLength);

    TColorF effectiveColorMul = nod->ColorMul;
    float vpFadeFactor = nod->VPFadeFactor;
    if ( !std::isfinite(vpFadeFactor) )
        vpFadeFactor = 1.0f;
    vpFadeFactor = std::max(0.0f, std::min(vpFadeFactor, 1.0f));

    // See RenderingMeshOld(): additive LUMTRACY ignores source alpha with
    // GPU::Blend::One/GPU::Blend::One, so only transient VP fades attenuate RGB in that path.
    if ( (flags & RFLAGS_LUMTRACY) && can_destblend && vpFadeFactor < 1.0f )
    {
        effectiveColorMul.r *= vpFadeFactor;
        effectiveColorMul.g *= vpFadeFactor;
        effectiveColorMul.b *= vpFadeFactor;
    }

    // OpenNeoUA custom VP tint: enable a local alpha blend when the tint lowers alpha.
    if ( effectiveColorMul.a < 1.0 && !_states.AlphaBlend )
    {
        _states.AlphaBlend = true;
        _states.SrcBlend = GPU::Blend::SrcAlpha;
        _states.DstBlend = GPU::Blend::OneMinusSrcAlpha;
    }

    SetRenderStates(0);

    SetModelViewMatrix(nod->TForm);

    // OpenNeoUA custom VP tint: the per-node colour multiplier of the shader.
    _stdParams.Colorize = nod->Colorize ? 1 : 0;
    _stdParams.ColorMul[0] = effectiveColorMul.r;
    _stdParams.ColorMul[1] = effectiveColorMul.g;
    _stdParams.ColorMul[2] = effectiveColorMul.b;
    _stdParams.ColorMul[3] = effectiveColorMul.a;

    // Point lights only on opaque and cut-out world surfaces: never on the sky, on the
    // transparent and additive layers (fire, smoke, particles) or on the 2D screen.
    const bool lit = _frameLightCount > 0 && nod->Type == TRenderNode::TYPE_MESH && !_shadowCasterPass &&
                     !(flags & (RFLAGS_SKY | RFLAGS_ALPHABLEND | RFLAGS_LUMTRACY));
    _stdParams.LightCount = lit ? _frameLightCount : 0;

    GPU::Streams streams;
    streams.buffer = mesh->gpuVertexBuf;
    streams.pos = offsetof(TVertex, Pos);
    streams.color = (flags & RFLAGS_COMPUTED_COLOR) ? offsetof(TVertex, ComputedColor) : offsetof(TVertex, Color);
    streams.uv = offsetof(TVertex, TexCoord);

    GPU::Layout layout = GPU::Layout::Mesh;
    if ( (flags & RFLAGS_TEXTURED) && (flags & RFLAGS_DYNAMIC_TEXTURE) && nod->coordsID >= 0 )
    {
        layout = GPU::Layout::MeshCachedUV;
        streams.uv = mesh->CoordsCache.at( nod->coordsID ).BufferPos;
    }

    GPU::DrawState state = StdDrawState(layout);
    // RAND models include opaque ground. Fade only the luminous wall, even
    // when the renderer falls back to source-alpha blending.
    const bool fadeBorder = (flags & RFLAGS_MAP_BORDER_FADE) && (flags & RFLAGS_LUMTRACY);
    if (fadeBorder)
    {
        state.depthWrite = false;
        _stdParams.BorderBlend = can_destblend ? 1 : 2;
        _stdParams.BorderRange = 3.0f * World::CVSectorLength;
        _stdParams.BorderHeight = World::CVMapBorderWallHeight;
    }
    if (flags & RFLAGS_TWO_SIDED)
        state.cullBack = false;
    if (flags & RFLAGS_NO_DEPTH_TEST)
        state.depthTest = false;
    if (_shadowCasterPass)
    {
        // Depth and the ground height under the caster, both faces: the sun sees the
        // meshes from any side.
        state.program = _shadowCasterProg;
        state.blend = false;
        state.depthTest = true;
        state.depthWrite = true;
        state.colorWrite = true;
        state.cullBack = false;
        _stdParams.ColorMul[0] = _shadowCasterGround;
    }

    // gfx.mipmaps: smooth filtering at a distance on opaque world surfaces only; cut-out
    // and transparent layers keep their edges (averaged alpha would grow halos).
    const bool mipmaps = _frameEffects.Mipmaps && !_shadowCasterPass &&
                         !(flags & (RFLAGS_ZEROTRACY | RFLAGS_LUMTRACY | RFLAGS_ALPHABLEND));
    const GPU::Sampler sampler = {_states.Tex, _states.LinearFilter, mipmaps};
    GPU::Draw(state, streams, mesh->gpuIndexBuf, sizeof(IndexType) == 2,
              (uint32_t)mesh->Indixes.size(), 0, &sampler, 1,
              &_stdParams, STD_VS_UNIFORM_BYTES, &_stdParams, sizeof(_stdParams));
    _stdParams.BorderBlend = 0;
}

void GFXEngine::RenderNode(TRenderNode *node)
{
    if (node && (node->Type == TRenderNode::TYPE_MESH ||
                 node->Type == TRenderNode::TYPE_PARTICLE ||
                 node->Type == TRenderNode::TYPE_SMOKE_PUFF))
        RenderingMesh(node);
}

void GFXEngine::RenderSmokePuffBatch(TRenderNode *const *nodes, size_t count)
{
    if (!_sceneBeginned || !nodes || count == 0)
        return;

    TRenderNode *first = nodes[0];
    if (!first || !first->Mesh)
        return;

    uint32_t flags = first->Flags;

    _states.Shaded = false;
    _states.SrcBlend = GPU::Blend::One;
    _states.DstBlend = GPU::Blend::Zero;
    _states.AlphaBlend = false;
    _states.Zwrite = true;
    _states.Tex = 0;
    _states.LinearFilter = (_filter != 0);
    _states.Fog = false;
    _states.AlphaTest = false;
    _states.AFog = false;
    _states.Prog = _stdShaderProg;

    if ((flags & RFLAGS_TEXTURED) && first->Tex)
        _states.Tex = first->Tex->hwTex;

    if (flags & RFLAGS_SHADED)
        _states.Shaded = true;

    if (flags & RFLAGS_LUMTRACY)
    {
        if (!_zbuf_when_tracy)
            _states.Zwrite = false;
        if (can_destblend)
        {
            _states.AlphaBlend = true;
            _states.SrcBlend = GPU::Blend::One;
            _states.DstBlend = GPU::Blend::One;
            _states.Shaded = false;
        }
        else if (can_srcblend || can_stippling)
        {
            _states.AlphaBlend = true;
            _states.SrcBlend = GPU::Blend::SrcAlpha;
            _states.DstBlend = GPU::Blend::OneMinusSrcAlpha;
            _states.Shaded = false;
        }
    }
    else if (flags & RFLAGS_ALPHABLEND)
    {
        _states.AlphaBlend = true;
        _states.SrcBlend = GPU::Blend::SrcAlpha;
        _states.DstBlend = GPU::Blend::OneMinusSrcAlpha;
    }

    if (flags & RFLAGS_DISABLE_ZWRITE)
        _states.Zwrite = false;

    ApplyFogStates(flags, first->FogStart, first->FogLength);

    if (!_states.AlphaBlend)
    {
        _states.AlphaBlend = true;
        _states.SrcBlend = GPU::Blend::SrcAlpha;
        _states.DstBlend = GPU::Blend::OneMinusSrcAlpha;
    }

    const uint32_t savedFlags = flags;
    _states.Shaded = false;
    SetRenderStates(0);
    // Use per-vertex Color (already baked) without Shader Colorize or ComputedColor.
    _stdParams.Flat = 0;
    _stdParams.Colorize = 0;
    _stdParams.ColorMul[0] = 1.0f;
    _stdParams.ColorMul[1] = 1.0f;
    _stdParams.ColorMul[2] = 1.0f;
    _stdParams.ColorMul[3] = 1.0f;
    _stdParams.LightCount = 0;
    SetModelViewMatrix(mat4x4(mat3x3::Ident()));

    size_t totalVerts = 0;
    for (size_t i = 0; i < count; ++i)
        totalVerts += nodes[i]->Mesh->Indixes.size();

    _smokeBatchVerts.clear();
    _smokeBatchVerts.reserve(totalVerts);

    const bool useComputed = (savedFlags & RFLAGS_COMPUTED_COLOR) != 0;
    for (size_t i = 0; i < count; ++i)
    {
        TRenderNode *node = nodes[i];
        TMesh *mesh = node->Mesh;
        const float scale = (float)node->TForm.m00;
        const float vx = (float)node->TForm.m03;
        const float vy = (float)node->TForm.m13;
        const float vz = (float)node->TForm.m23;
        const TColorF &mul = node->ColorMul;

        for (IndexType idx : mesh->Indixes)
        {
            TVertex v = mesh->Vertexes[idx];
            v.Pos = vec3f(v.Pos.x * scale + vx, v.Pos.y * scale + vy, v.Pos.z + vz);
            const TColorF &sc = useComputed ? v.ComputedColor : v.Color;
            if (node->Colorize)
            {
                const float intensity = std::max(sc.r, std::max(sc.g, sc.b));
                v.Color = TColorF(mul.r * intensity, mul.g * intensity, mul.b * intensity, sc.a * mul.a);
            }
            else
            {
                v.Color = TColorF(sc.r * mul.r, sc.g * mul.g, sc.b * mul.b, sc.a * mul.a);
            }
            _smokeBatchVerts.push_back(v);
        }
    }

    if (_smokeBatchVerts.empty())
        return;

    const uint32_t base = GPU::PushTransient(_smokeBatchVerts.data(),
                                             (uint32_t)(_smokeBatchVerts.size() * sizeof(TVertex)));
    GPU::Streams streams;
    streams.pos = base + offsetof(TVertex, Pos);
    streams.color = base + offsetof(TVertex, Color);
    streams.uv = base + offsetof(TVertex, TexCoord);

    GPU::DrawState state = StdDrawState(GPU::Layout::Mesh);
    const GPU::Sampler sampler = {_states.Tex, _states.LinearFilter, false};
    GPU::Draw(state, streams, 0, false, (uint32_t)_smokeBatchVerts.size(), 0, &sampler, 1,
              &_stdParams, STD_VS_UNIFORM_BYTES, &_stdParams, sizeof(_stdParams));
}

void GFXEngine::QueueRenderMesh(TRenderNode *nod)
{
    if (!nod)
        return;

    TMesh *mesh = nod->Mesh;
    if (!mesh)
        return;

    uint32_t flags = nod->Flags;

    if (flags & RFLAGS_SKY)
        _renderSkyBoxList.push_back(nod);
    else if (flags & RFLAGS_ZEROTRACY)
        _renderZeroTracyList.push_back(nod);
    else if (flags & (RFLAGS_ALPHABLEND | RFLAGS_LUMTRACY))
    {
        if (!(flags & RFLAGS_SHADOW_ONLY))
            _renderLumaTracyList.push_back(nod);
    }
    else
        _renderSolidList.push_back(nod);
}

void GFXEngine::SetDecalView(const mat3x3 &worldToView, uint32_t renderFlags,
                             float fogStart, float fogLength)
{
    _decalWorldToView = worldToView;
    _decalRenderFlags = renderFlags;
    _decalFogStart = fogStart;
    _decalFogLength = fogLength;
}

void GFXEngine::QueueRenderDecal(const TDecalDraw &decal)
{
    _renderDecalList.push_back(decal);
}

void GFXEngine::SetFrameLights(const std::vector<TPointLight> &lights)
{
    _frameLightCount = 0;
    for (const TPointLight &light : lights)
    {
        if (_frameLightCount >= MAX_POINT_LIGHTS)
            break;
        if (!std::isfinite(light.Radius) || light.Radius <= 0.0f)
            continue;

        float *pos = &_stdParams.LightPos[_frameLightCount * 4];
        float *color = &_stdParams.LightColor[_frameLightCount * 4];
        pos[0] = light.ViewPos.x;
        pos[1] = light.ViewPos.y;
        pos[2] = light.ViewPos.z;
        pos[3] = light.Radius;
        color[0] = light.Color.r;
        color[1] = light.Color.g;
        color[2] = light.Color.b;
        color[3] = 0.0f;
        _frameLightCount++;
    }
}

// Copies the depth drawn so far for the decal shader (world surfaces only) and,
// later in the frame, for the screen effects (with the units).
bool GFXEngine::EnsureDecalDepthTexture(const Common::Point &scrSz)
{
    if (scrSz.x <= 0 || scrSz.y <= 0)
        return false;

    return CopyCurrentDepth(&_decalDepthTex, &_decalDepthTexSize);
}

// Screen rectangle of the box around a decal. False when the box is off screen.
static bool DecalScreenRect(const TDecalDraw &decal, const mat3x3 &worldToView,
                            const mat4x4f &projection, float nearZ,
                            const Common::Point &scrSz, Common::Rect *out)
{
    const float reach = 0.5f * std::sqrt(decal.SizeT * decal.SizeT + decal.SizeB * decal.SizeB);
    const vec3d origin(decal.Origin.x, decal.Origin.y, decal.Origin.z);
    // The box is around the decal as it was painted: a dug surface under it is
    // drawn up to decal.Moved away from there.
    const vec3d t = vec3d(decal.AxisT.x, decal.AxisT.y, decal.AxisT.z) * (reach + decal.Moved);
    const vec3d b = vec3d(decal.AxisB.x, decal.AxisB.y, decal.AxisB.z) * (reach + decal.Moved);
    // Small decals still reach the surface when collision and visuals differ a
    // little: same height limit of the shader.
    const vec3d n = vec3d(decal.AxisN.x, decal.AxisN.y, decal.AxisN.z) *
                    (std::max(reach, 12.0f) + decal.Moved);

    float left = 2.0f, right = -2.0f, bottom = 2.0f, top = -2.0f;
    bool behind = false;
    bool front = false;
    vec3d corners[8];

    for (int corner = 0; corner < 8; ++corner)
    {
        const vec3d world = origin + t * ((corner & 1) ? 1.0 : -1.0)
                                   + b * ((corner & 2) ? 1.0 : -1.0)
                                   + n * ((corner & 4) ? 1.0 : -1.0);
        const vec3d view = worldToView.Transform(world);
        corners[corner] = view;
        if (view.z <= nearZ)
        {
            behind = true;
            continue;
        }

        front = true;
        const float x = projection.m00 * (float)view.x / (float)view.z;
        const float y = projection.m11 * (float)view.y / (float)view.z;
        left = std::min(left, x);
        right = std::max(right, x);
        bottom = std::min(bottom, y);
        top = std::max(top, y);
    }

    if (!front)
        return false;

    // A box crossing the camera plane: clip its 12 OBB edges against nearZ
    // instead of falling back to the full screen.
    if (behind)
    {
        const double clipZ = (double)nearZ + 0.001;
        for (int c = 0; c < 8; ++c)
        {
            for (int bit = 1; bit < 8; bit <<= 1)
            {
                if (c & bit)
                    continue;
                const vec3d &a = corners[c];
                const vec3d &bv = corners[c | bit];
                const bool aFront = a.z > nearZ;
                const bool bFront = bv.z > nearZ;
                if (aFront == bFront)
                    continue;
                const double denom = bv.z - a.z;
                if (std::fabs(denom) <= 1e-6)
                    continue;
                const double tEdge = (clipZ - a.z) / denom;
                const double ix = a.x + (bv.x - a.x) * tEdge;
                const double iy = a.y + (bv.y - a.y) * tEdge;
                const float x = projection.m00 * (float)ix / (float)clipZ;
                const float y = projection.m11 * (float)iy / (float)clipZ;
                left = std::min(left, x);
                right = std::max(right, x);
                bottom = std::min(bottom, y);
                top = std::max(top, y);
            }
        }
    }

    if (right <= -1.0f || left >= 1.0f || top <= -1.0f || bottom >= 1.0f)
        return false;

    const auto pixel = [](float ndc, int size)
    {
        return (std::max(-1.0f, std::min(ndc, 1.0f)) + 1.0f) * 0.5f * (float)size;
    };

    // Pixels with the origin at the top-left corner, like the scissor.
    out->left = (int)std::floor(pixel(left, scrSz.x));
    out->right = (int)std::ceil(pixel(right, scrSz.x));
    out->top = scrSz.y - (int)std::ceil(pixel(top, scrSz.y));
    out->bottom = scrSz.y - (int)std::floor(pixel(bottom, scrSz.y));
    return out->right > out->left && out->bottom > out->top;
}

// Inverse of the view rotation. The view may carry a scale, so no transpose.
static mat3x3 DecalInverse(const mat3x3 &m)
{
    const double c00 = m.m11 * m.m22 - m.m12 * m.m21;
    const double c01 = m.m12 * m.m20 - m.m10 * m.m22;
    const double c02 = m.m10 * m.m21 - m.m11 * m.m20;
    const double det = m.m00 * c00 + m.m01 * c01 + m.m02 * c02;
    const double inv = det != 0.0 ? 1.0 / det : 0.0;

    mat3x3 out;
    out.m00 = c00 * inv;
    out.m01 = (m.m02 * m.m21 - m.m01 * m.m22) * inv;
    out.m02 = (m.m01 * m.m12 - m.m02 * m.m11) * inv;
    out.m10 = c01 * inv;
    out.m11 = (m.m00 * m.m22 - m.m02 * m.m20) * inv;
    out.m12 = (m.m02 * m.m10 - m.m00 * m.m12) * inv;
    out.m20 = c02 * inv;
    out.m21 = (m.m01 * m.m20 - m.m00 * m.m21) * inv;
    out.m22 = (m.m00 * m.m11 - m.m01 * m.m10) * inv;
    return out;
}

// Pipeline states of the two decal draws, also used to build them ahead.
static GPU::DrawState DecalRestState(GPU::ProgramId program)
{
    GPU::DrawState state;
    state.program = program;
    state.layout = GPU::Layout::Rest;
    state.depthTest = true;
    state.depthWrite = false;
    // The same triangles were drawn by another program: a small pull toward the
    // camera keeps them in front of their own depth.
    state.depthBias = true;
    return state;
}

static GPU::DrawState DecalState(GPU::ProgramId program)
{
    GPU::DrawState state;
    state.program = program;
    state.blend = true;
    state.src = GPU::Blend::SrcAlpha;
    state.dst = GPU::Blend::OneMinusSrcAlpha;
    state.depthTest = false;
    state.depthWrite = false;
    return state;
}

// Draws the dug meshes of the frame (_decalDugList) once more into the rest
// texture: for each of their visible pixels, where its point was before the
// craters and dents, and the normal it had (see decalshader.h). The depth
// tested is the copy taken for the decals, so only what is really visible is
// written. False when nothing was written.
bool GFXEngine::DrawDecalRest(const Common::Point &scrSz, const float *viewToWorldColumns)
{
    if (_decalDugList.empty() || !_decalRestProg || !_decalDepthTex)
        return false;

    if (!_decalRestTex || _decalRestTexSize != _decalDepthTexSize)
    {
        GPU::DestroyTexture(_decalRestTex);
        // Full floats: the alpha carries a packed normal of 24 bits.
        _decalRestTex = GPU::CreateTexture(_decalDepthTexSize.x, _decalDepthTexSize.y, GPU::Format::RGBA32F,
                                           GPU::USAGE_SAMPLED | GPU::USAGE_TARGET);
        _decalRestTexSize = _decalDepthTexSize;
    }
    if (!_decalRestTex)
        return false;

    const GPU::TextureId sceneColor = GPU::CurrentColorTarget();
    const GPU::TextureId sceneDepth = GPU::CurrentDepthTarget();
    GPU::SetTarget(_decalRestTex, _decalDepthTex);
    GPU::Clear(true, false);

    TDecalRestParams params = {};
    std::memcpy(params.Proj, &_stdParams.Proj.m00, sizeof(params.Proj));
    for (int column = 0; column < 3; ++column)
        for (int row = 0; row < 3; ++row)
            params.ViewToWorld[column * 4 + row] = viewToWorldColumns[column * 3 + row];
    params.ViewToWorld[15] = 1.0f;

    const GPU::DrawState state = DecalRestState(_decalRestProg);

    for (TRenderNode *node : _decalDugList)
    {
        TMesh *mesh = node->Mesh;
        // Holes of a cut-out texture show what is behind: nothing is written there.
        const bool cut = (node->Flags & RFLAGS_ZEROTRACY) && node->Tex && node->Tex->hwTex;

        const mat4x4f view = mat4x4f(node->TForm).Transpose();
        std::memcpy(params.View, &view.m00, sizeof(params.View));
        params.Cut[0] = cut ? 1.0f : 0.0f;

        GPU::Streams streams;
        streams.buffer = mesh->gpuVertexBuf;
        streams.pos = offsetof(TVertex, Pos);
        streams.uv = offsetof(TVertex, TexCoord);
        streams.rest = mesh->RestBufferPos;

        const GPU::Sampler sampler = {cut ? node->Tex->hwTex : 0, false};
        GPU::Draw(state, streams, mesh->gpuIndexBuf, sizeof(IndexType) == 2,
                  (uint32_t)mesh->Indixes.size(), 0, &sampler, 1,
                  &params, sizeof(params), &params, sizeof(params));
    }

    GPU::SetTarget(sceneColor, sceneDepth);
    return true;
}

// Paints the queued decals over the world drawn so far. No unit is in the depth
// buffer yet, so they can never receive a decal.
// Paints the queued decals over the world drawn so far. No unit is in the depth
// buffer yet, so they can never receive a decal.
void GFXEngine::DrawDecalPass()
{
    if (_renderDecalList.empty())
        return;

    const Common::Point scrSz = System::GetResolution();
    if (!_decalProg || !EnsureDecalDepthTexture(scrSz))
    {
        _renderDecalList.clear();
        return;
    }

    const GfxStates saved = _states;

    const mat3x3 viewToWorld = DecalInverse(_decalWorldToView);
    const float viewToWorldColumns[9] = {
        (float)viewToWorld.m00, (float)viewToWorld.m10, (float)viewToWorld.m20,
        (float)viewToWorld.m01, (float)viewToWorld.m11, (float)viewToWorld.m21,
        (float)viewToWorld.m02, (float)viewToWorld.m12, (float)viewToWorld.m22};

    const bool restOn = DrawDecalRest(scrSz, viewToWorldColumns);

    _states.Fog = false;
    _states.AFog = 0;
    ApplyFogStates(_decalRenderFlags | RFLAGS_FOG, _decalFogStart, _decalFogLength);

    TDecalParams params = {};
    params.ScreenInv[0] = 1.0f / (float)_decalDepthTexSize.x;
    params.ScreenInv[1] = 1.0f / (float)_decalDepthTexSize.y;
    params.RestOn = restOn ? 1.0f : 0.0f;
    params.Project[0] = 1.0f / _frustum.m00;
    params.Project[1] = 1.0f / _frustum.m11;
    params.Project[2] = _frustum.m22;
    params.Project[3] = _frustum.m23;
    for (int column = 0; column < 3; ++column)
        for (int row = 0; row < 3; ++row)
            params.ViewToWorld[column * 4 + row] = viewToWorldColumns[column * 3 + row];
    const float fog[4] = {_states.Fog ? 1.0f : 0.0f, _states.FogStart, _states.FogLength, _states.FogStrength};
    const float alphaFog[4] = {(float)_states.AFog, _states.AFogStart, _states.AFogLength, _states.AFogStrength};
    std::memcpy(params.Fog, fog, sizeof(fog));
    std::memcpy(params.AlphaFog, alphaFog, sizeof(alphaFog));
    params.FogColor[0] = _states.FogColor.r;
    params.FogColor[1] = _states.FogColor.g;
    params.FogColor[2] = _states.FogColor.b;
    params.AtmosphereColor[0] = _states.AFogColor.r;
    params.AtmosphereColor[1] = _states.AFogColor.g;
    params.AtmosphereColor[2] = _states.AFogColor.b;

    const GPU::DrawState state = DecalState(_decalProg);

    static const std::array<TVertex, 4> quad = {
        GFX::TVertex( vec3f(-1.0,  1.0, 0.0), tUtV(0.0, 0.0) ),
        GFX::TVertex( vec3f(-1.0, -1.0, 0.0), tUtV(0.0, 0.0) ),
        GFX::TVertex( vec3f( 1.0, -1.0, 0.0), tUtV(0.0, 0.0) ),
        GFX::TVertex( vec3f( 1.0,  1.0, 0.0), tUtV(0.0, 0.0) )
    };
    // The quad never changes: once in the frame arena, only the draws repeat.
    const uint32_t base = GPU::PushTransient(quad.data(), sizeof(TVertex) * quad.size());
    GPU::Streams streams;
    streams.pos = base + offsetof(TVertex, Pos);
    streams.color = base + offsetof(TVertex, Color);
    streams.uv = base + offsetof(TVertex, TexCoord);

    // Oldest first: the newest impact ends on top.
    for (const TDecalDraw &decal : _renderDecalList)
    {
        if (decal.Tint.a <= 0.004f)
            continue;

        Common::Rect rect;
        if (!decal.Shape ||
            !DecalScreenRect(decal, _decalWorldToView, _frustum, _frustumNear, scrSz, &rect))
            continue;

        if ((rect.right - rect.left) < 2 || (rect.bottom - rect.top) < 2)
            continue;

        const GPU::Rect scissor = {rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top};
        GPU::SetScissor(&scissor);

        const GPU::TextureId image = decal.Tex ? decal.Tex->hwTex : 0;
        params.Textured = image ? 1.0f : 0.0f;
        params.Origin[0] = decal.Origin.x;
        params.Origin[1] = decal.Origin.y;
        params.Origin[2] = decal.Origin.z;
        params.AxisT[0] = decal.AxisT.x;
        params.AxisT[1] = decal.AxisT.y;
        params.AxisT[2] = decal.AxisT.z;
        params.AxisB[0] = decal.AxisB.x;
        params.AxisB[1] = decal.AxisB.y;
        params.AxisB[2] = decal.AxisB.z;
        params.AxisN[0] = decal.AxisN.x;
        params.AxisN[1] = decal.AxisN.y;
        params.AxisN[2] = decal.AxisN.z;
        params.Size[0] = decal.SizeT;
        params.Size[1] = decal.SizeB;
        params.EdgeFade = decal.EdgeFade;
        params.Colorize = decal.Colorize ? 1.0f : 0.0f;
        params.Tint[0] = decal.Tint.r;
        params.Tint[1] = decal.Tint.g;
        params.Tint[2] = decal.Tint.b;
        params.Tint[3] = decal.Tint.a;
        std::memcpy(params.Shape, decal.Shape, sizeof(params.Shape));

        const GPU::Sampler samplers[3] = {
            {image, _filter != 0},
            {_decalDepthTex, false},
            {restOn ? _decalRestTex : 0, false}};
        GPU::Draw(state, streams, GPU::QuadIndexBuffer(), true, 6, 0, samplers, 3,
                  nullptr, 0, &params, sizeof(params));
    }

    GPU::SetScissor(nullptr);
    _renderDecalList.clear();

    _states = saved;
    SetRenderStates(0);
}

}

namespace GFX
{
namespace
{
constexpr int SUN_SHADOW_MAP_SIZE = 4096;

constexpr float SUN_SHADOW_FADE_SHARE = 0.2f;      // last part of the reach over which the shadows fade out

constexpr float SUN_SHADOW_DEPTH_RANGE = 6000.0f;  // half depth of the map when there are no casters
constexpr double SUN_SHADOW_DEPTH_MARGIN = 50.0;   // room around the casters' depth span
constexpr double SUN_SHADOW_UNKNOWN_REACH = 1000.0; // size assumed for a mesh without bounds
constexpr float SUN_SHADOW_NO_GROUND = 60000.0f;    // caster without a ground limit (below anything)
constexpr float SUN_GROUND_DROP_START = 100.0f;     // ground this far below the caster's ground starts losing the shadow
constexpr float SUN_GROUND_DROP_LENGTH = 200.0f;    // ...and has none past this much more

constexpr float SUN_SHADOW_STRENGTH = 0.42f;

constexpr float BLOOM_BLUR_STEP = 1.5f;            // quarter-size texels between blur taps

}

}

namespace GFX
{
// A texture of the given size and format, made again when either changes.
bool GFXEngine::EnsureEffectTexture(GPU::TextureId *texture, Common::Point *size, const Common::Point &want,
                                    GPU::Format format, uint32_t usage)
{
    if (want.x <= 0 || want.y <= 0)
        return false;

    GPU::Format current = format;
    if (!*texture || *size != want || !GPU::TextureFormatOf(*texture, &current) || current != format)
    {
        GPU::DestroyTexture(*texture);
        *texture = GPU::CreateTexture(want.x, want.y, format, usage);
        *size = want;
    }
    return *texture != 0;
}

// Copies the depth drawn so far into *texture, made at the size of the depth target.
bool GFXEngine::CopyCurrentDepth(GPU::TextureId *texture, Common::Point *size)
{
    const GPU::TextureId depth = GPU::CurrentDepthTarget();
    int w = 0, h = 0;
    if (!GPU::TextureSize(depth, &w, &h) ||
        !EnsureEffectTexture(texture, size, Common::Point(w, h), GPU::Format::Depth,
                             GPU::USAGE_SAMPLED | GPU::USAGE_TARGET))
        return false;

    GPU::CopyTexture(depth, *texture);
    return true;
}

// One quad over the whole current target. The target keeps its alpha.
void GFXEngine::DrawScreenQuad(GPU::ProgramId program, bool blend, GPU::Blend src, GPU::Blend dst,
                               const GPU::Sampler *samplers, uint32_t numSamplers,
                               const void *params, uint32_t paramsSize)
{
    static const std::array<TVertex, 4> quad = {
        GFX::TVertex( vec3f(-1.0,  1.0, 0.0), tUtV(0.0, 0.0) ),
        GFX::TVertex( vec3f(-1.0, -1.0, 0.0), tUtV(0.0, 0.0) ),
        GFX::TVertex( vec3f( 1.0, -1.0, 0.0), tUtV(0.0, 0.0) ),
        GFX::TVertex( vec3f( 1.0,  1.0, 0.0), tUtV(0.0, 0.0) )
    };
    const uint32_t base = GPU::PushTransient(quad.data(), sizeof(TVertex) * quad.size());
    GPU::Streams streams;
    streams.pos = base + offsetof(TVertex, Pos);
    streams.color = base + offsetof(TVertex, Color);
    streams.uv = base + offsetof(TVertex, TexCoord);

    GPU::DrawState state;
    state.program = program;
    state.blend = blend;
    state.src = src;
    state.dst = dst;
    state.depthTest = false;
    state.depthWrite = false;
    state.keepAlpha = true;

    GPU::Draw(state, streams, GPU::QuadIndexBuffer(), true, 6, 0, samplers, numSamplers,
              nullptr, 0, params, paramsSize);
}

// Depth of the opaque world and units seen from the sun, in a square map that
// follows the camera. The casters are the meshes of this frame's opaque lists.
void GFXEngine::DrawSunShadowCasters()
{
    _shadowMapReady = false;

    const vec3d sun = vec3d::Normalise(_frameEffects.ShadowDirection);
    if (!sun.IsFinite() || sun.length() < 0.5)
        return;

    // The map covers what lies within the shadow reach of the camera inside its
    // view: a circle a little ahead of the camera, as wide as the view needs.
    const double tanX = 1.0 / std::max(std::fabs((double)_frustum.m00), 0.01);
    const double tanY = 1.0 / std::max(std::fabs((double)_frustum.m11), 0.01);
    const double cosCorner = 1.0 / std::sqrt(1.0 + tanX * tanX + tanY * tanY);
    const double reachDistance = _frameEffects.ShadowDistance;
    if (!std::isfinite(reachDistance) || reachDistance <= 0.0)
        return;
    // A horizontal horizon stays centred on the camera even when looking
    // down. Keep its rim inside the shadow map's 15% soft border.
    const bool horizontal = _frameEffects.HorizonRadius > 0.0f;
    const double ahead = horizontal ? 0.0 : std::max(reachDistance * 0.5, std::min(reachDistance, reachDistance / (2.0 * cosCorner)));
    const double radius = horizontal ? reachDistance / 0.85 : std::max(ahead, std::sqrt(std::max(0.0, reachDistance * reachDistance + ahead * ahead -
                                                                  2.0 * ahead * reachDistance * cosCorner)));

    // Light axes fixed in the world, map centre moved in whole texels: the shadow
    // edges do not crawl while the camera moves or turns.
    const vec3d helper = std::fabs(sun.z) < 0.9 ? vec3d(0.0, 0.0, 1.0) : vec3d(1.0, 0.0, 0.0);
    const vec3d axisX = vec3d::Normalise(helper * sun);
    const vec3d axisY = sun * axisX;

    const mat3x3 viewToWorld = DecalInverse(_frameEffects.WorldToView);
    const mat3x3 worldToViewT = viewToWorld.Transpose();
    const vec3d viewPos = _frameEffects.ViewPos;
    const vec3d centre = viewPos + viewToWorld.Transform(vec3d(0.0, 0.0, ahead));

    const double texel = 2.0 * radius / SUN_SHADOW_MAP_SIZE;
    const double centreX = std::floor(axisX.dot(centre) / texel) * texel;
    const double centreY = std::floor(axisY.dot(centre) / texel) * texel;
    const double centreZ = sun.dot(centre);

    // Light coordinate of a camera-space point p: axis . (viewPos + viewToWorld p) - centre.
    const vec3d rowX = worldToViewT.Transform(axisX);
    const vec3d rowY = worldToViewT.Transform(axisY);
    const vec3d rowZ = worldToViewT.Transform(sun);
    const double offX = axisX.dot(viewPos) - centreX;
    const double offY = axisY.dot(viewPos) - centreY;
    const double offZ = sun.dot(viewPos) - centreZ;
    if (!rowX.IsFinite() || !rowY.IsFinite() || !rowZ.IsFinite() || !std::isfinite(offX + offY + offZ))
        return;

    // Casters inside the map square; their depth span along the light is measured
    // so no caster is cut by the map's near or far plane (a tall building cut there
    // cast only a thin slice of shadow when the camera looked down).
    _shadowCasters.clear();
    double nearZ = std::numeric_limits<double>::max();
    double farZ = -std::numeric_limits<double>::max();

    const auto collect = [&](TRenderNode *node)
    {
        if (!node || node->Type != TRenderNode::TYPE_MESH || !node->Mesh ||
            (node->Flags & (RFLAGS_SKY | RFLAGS_DISABLE_ZWRITE | RFLAGS_NO_SHADOW_CAST)))
            return;

        const TBoundBox &box = node->Mesh->BoundBox;
        const mat4x4 &tf = node->TForm;
        vec3d middle = tf.getTranslate();
        double reach = SUN_SHADOW_UNKNOWN_REACH;
        if (box.Inited)
        {
            middle = tf.Transform((box.Min + box.Max) * 0.5);
            const double scale = std::max(vec3d(tf.m00, tf.m10, tf.m20).length(),
                                 std::max(vec3d(tf.m01, tf.m11, tf.m21).length(),
                                          vec3d(tf.m02, tf.m12, tf.m22).length()));
            reach = (box.Max - box.Min).length() * 0.5 * scale;
        }
        if (!std::isfinite(reach) || !middle.IsFinite())
            return;

        // Skip what cannot reach the map.
        if (std::fabs(rowX.dot(middle) + offX) > radius + reach ||
            std::fabs(rowY.dot(middle) + offY) > radius + reach)
            return;
        const double z = rowZ.dot(middle) + offZ;
        if (!std::isfinite(z))
            return;
        nearZ = std::min(nearZ, z - reach);
        farZ = std::max(farZ, z + reach);
        _shadowCasters.push_back(node);
    };
    for (TRenderNode *node : _renderSolidList)
        collect(node);
    for (TRenderNode *node : _renderZeroTracyList)
        collect(node);

    double middleZ = 0.0;
    double halfZ = SUN_SHADOW_DEPTH_RANGE;
    if (!_shadowCasters.empty())
    {
        middleZ = (nearZ + farZ) * 0.5;
        halfZ = std::max((farZ - nearZ) * 0.5 + SUN_SHADOW_DEPTH_MARGIN, SUN_SHADOW_DEPTH_MARGIN);
    }

    const double scaleXY = 1.0 / radius;
    const double scaleZ = 1.0 / halfZ;
    _shadowMatrix = mat4x4f(rowX.x * scaleXY, rowX.y * scaleXY, rowX.z * scaleXY, offX * scaleXY,
                            rowY.x * scaleXY, rowY.y * scaleXY, rowY.z * scaleXY, offY * scaleXY,
                            rowZ.x * scaleZ, rowZ.y * scaleZ, rowZ.z * scaleZ, (offZ - middleZ) * scaleZ,
                            0.0, 0.0, 0.0, 1.0);

    const Common::Point mapSize(SUN_SHADOW_MAP_SIZE, SUN_SHADOW_MAP_SIZE);
    if (!EnsureEffectTexture(&_shadowMapTex, &_shadowMapSize, mapSize, GPU::Format::Depth,
                             GPU::USAGE_SAMPLED | GPU::USAGE_TARGET) ||
        !EnsureEffectTexture(&_shadowColorTex, &_shadowColorSize, mapSize, GPU::Format::R16F,
                             GPU::USAGE_SAMPLED | GPU::USAGE_TARGET))
        return;

    const GPU::TextureId sceneColor = GPU::CurrentColorTarget();
    const GPU::TextureId sceneDepth = GPU::CurrentDepthTarget();
    int vx = 0, vy = 0, vw = 0, vh = 0;
    GPU::GetViewport(&vx, &vy, &vw, &vh);
    const GfxStates saved = _states;

    GPU::SetTarget(_shadowColorTex, _shadowMapTex);
    GPU::SetViewport(0, 0, mapSize.x, mapSize.y);
    GPU::Clear(true, true);
    SetProjectionMatrix(_shadowMatrix);
    // Colour = height of the ground under each caster, from the camera (half floats
    // stay precise near it); units have no ground limit (lowest possible value).
    _shadowCasterPass = true;
    for (TRenderNode *node : _shadowCasters)
    {
        _shadowCasterGround = std::isfinite(node->ShadowGround)
                                  ? (float)(node->ShadowGround - viewPos.y)
                                  : SUN_SHADOW_NO_GROUND;
        RenderNode(node);
    }
    _shadowCasters.clear();
    _shadowCasterPass = false;
    SetProjectionMatrix(_frustum);
    GPU::SetTarget(sceneColor, sceneDepth);
    GPU::SetViewport(vx, vy, vw, vh);
    _states = saved;
    SetRenderStates(0);

    _shadowTexel = (float)texel;
    _shadowDepthRange = (float)halfZ;
    _shadowMapReady = true;
}

// Darkens what the sun cannot see (needs the depth copies of Rasterize()).
void GFXEngine::DrawSunShadowPass()
{
    if (!_shadowMapReady || !_sunShadowProg || !_decalDepthTex || !_skyDepthTex)
        return;

    vec3d sun = _frameEffects.WorldToView.Transform(vec3d::Normalise(_frameEffects.ShadowDirection));
    if (sun.normalise() <= 0.0 || !sun.IsFinite())
        return;

    TSunShadowParams params = {};
    params.Screen[0] = 1.0f / (float)_decalDepthTexSize.x;
    params.Screen[1] = 1.0f / (float)_decalDepthTexSize.y;
    params.Screen[2] = SUN_SHADOW_STRENGTH;
    params.Screen[3] = (float)_shadowMapSize.x;
    params.Project[0] = 1.0f / _frustum.m00;
    params.Project[1] = 1.0f / _frustum.m11;
    params.Project[2] = _frustum.m22;
    params.Project[3] = _frustum.m23;
    // At matching ranges the caster itself is revealed by the world clip.
    // A second fade on the ground would make the shadow appear late.
    const bool synced = _frameEffects.HorizonRadius > 0.0f && _frameEffects.ShadowDistance >= _frameEffects.HorizonRadius;
    const float fade = synced ? 0.0f : _frameEffects.ShadowDistance * SUN_SHADOW_FADE_SHARE;
    params.Fade[0] = _frameEffects.ShadowDistance - fade;
    params.Fade[1] = fade;
    params.Fade[2] = _shadowTexel;
    params.Fade[3] = 0.5f / _shadowDepthRange;
    if (_frameEffects.HorizonRadius > 0.0f && !synced)
    {
        std::copy_n(_stdParams.HorizonX, 3, params.HorizonX);
        std::copy_n(_stdParams.HorizonZ, 3, params.HorizonZ);
        const vec3d travel = vec3d::Normalise(_frameEffects.ShadowDirection) * (2.0 * _shadowDepthRange);
        params.HorizonX[3] = (float)travel.x;
        params.HorizonZ[3] = (float)travel.z;
    }
    params.Sun[0] = (float)sun.x;
    params.Sun[1] = (float)sun.y;
    params.Sun[2] = (float)sun.z;
    // Same upload as the projection matrix (SetProjectionMatrix): column-major for GLSL.
    const mat4x4f columns = _shadowMatrix.Transpose();
    static_assert(sizeof(columns) == sizeof(params.Shadow), "mat4x4f must be 16 floats");
    std::memcpy(params.Shadow, &columns, sizeof(params.Shadow));
    // World "down" in camera space: a point's height from the camera is dot(Down, p).
    const vec3d down = DecalInverse(_frameEffects.WorldToView).Transpose().Transform(vec3d(0.0, 1.0, 0.0));
    params.Down[0] = (float)down.x;
    params.Down[1] = (float)down.y;
    params.Down[2] = (float)down.z;
    params.Down[3] = SUN_GROUND_DROP_START;
    params.Sun[3] = SUN_GROUND_DROP_LENGTH;

    const GPU::Sampler samplers[4] = {{_decalDepthTex, false}, {_skyDepthTex, false}, {_shadowMapTex, false},
                                      {_shadowColorTex, false}};
    DrawScreenQuad(_sunShadowProg, true, GPU::Blend::SrcAlpha, GPU::Blend::OneMinusSrcAlpha,
                   samplers, 4, &params, sizeof(params));
}

// Glow of the light the additive layers added (_bloomBeforeTex holds the image
// before them): half size, quarter size, blurred, added back to the image.
void GFXEngine::DrawBloomPass()
{
    const Common::Point full = _bloomBeforeSize;
    const Common::Point half(std::max(1, full.x / 2), std::max(1, full.y / 2));
    const Common::Point quarter(std::max(1, half.x / 2), std::max(1, half.y / 2));
    const uint32_t usage = GPU::USAGE_SAMPLED | GPU::USAGE_TARGET;
    if (!_bloomBeforeTex ||
        !EnsureEffectTexture(&_bloomHalfTex, &_bloomHalfSize, half, GPU::Format::RGBA16F, usage) ||
        !EnsureEffectTexture(&_bloomQuarterTex[0], &_bloomQuarterSize[0], quarter, GPU::Format::RGBA16F, usage) ||
        !EnsureEffectTexture(&_bloomQuarterTex[1], &_bloomQuarterSize[1], quarter, GPU::Format::RGBA16F, usage))
        return;

    const GPU::TextureId sceneColor = GPU::CurrentColorTarget();
    const GPU::TextureId sceneDepth = GPU::CurrentDepthTarget();
    int vx = 0, vy = 0, vw = 0, vh = 0;
    GPU::GetViewport(&vx, &vy, &vw, &vh);

    TBloomParams params = {};
    const auto setParams = [this, &params](const Common::Point &target, const Common::Point &source,
                                     float stepX, float stepY)
    {
        params.Target[0] = 1.0f / (float)target.x;
        params.Target[1] = 1.0f / (float)target.y;
        params.Target[2] = _frameEffects.BloomStrength;
        params.Source[0] = 1.0f / (float)source.x;
        params.Source[1] = 1.0f / (float)source.y;
        params.Source[2] = stepX / (float)source.x;
        params.Source[3] = stepY / (float)source.y;
    };
    const auto pass = [&](GPU::TextureId target, const Common::Point &size, GPU::ProgramId program,
                          const GPU::Sampler *samplers, uint32_t numSamplers)
    {
        GPU::SetTarget(target, 0);
        GPU::SetViewport(0, 0, size.x, size.y);
        DrawScreenQuad(program, false, GPU::Blend::One, GPU::Blend::Zero, samplers, numSamplers,
                       &params, sizeof(params));
    };

    const GPU::Sampler prefilter[2] = {{sceneColor, true}, {_bloomBeforeTex, true}};
    setParams(half, full, 0.0f, 0.0f);
    pass(_bloomHalfTex, half, _bloomPrefilterProg, prefilter, 2);

    const GPU::Sampler down = {_bloomHalfTex, true};
    setParams(quarter, half, 0.0f, 0.0f);
    pass(_bloomQuarterTex[0], quarter, _bloomDownProg, &down, 1);

    const GPU::Sampler blurX = {_bloomQuarterTex[0], true};
    setParams(quarter, quarter, BLOOM_BLUR_STEP, 0.0f);
    pass(_bloomQuarterTex[1], quarter, _bloomBlurProg, &blurX, 1);

    const GPU::Sampler blurY = {_bloomQuarterTex[1], true};
    setParams(quarter, quarter, 0.0f, BLOOM_BLUR_STEP);
    pass(_bloomQuarterTex[0], quarter, _bloomBlurProg, &blurY, 1);

    GPU::SetTarget(sceneColor, sceneDepth);
    GPU::SetViewport(vx, vy, vw, vh);
    setParams(full, quarter, 0.0f, 0.0f);
    const GPU::Sampler compose[2] = {{_bloomQuarterTex[0], true}, {_bloomHalfTex, true}};
    DrawScreenQuad(_bloomComposeProg, true, GPU::Blend::One, GPU::Blend::One, compose, 2, &params, sizeof(params));
}

// FXAA over the whole current target, read from a copy of it.
void GFXEngine::DrawAntialiasPass()
{
    const GPU::TextureId scene = GPU::CurrentColorTarget();
    int w = 0, h = 0;
    GPU::Format format = GPU::Format::BGRA8;
    if (!GPU::TextureSize(scene, &w, &h) || !GPU::TextureFormatOf(scene, &format) ||
        !EnsureEffectTexture(&_antialiasSourceTex, &_antialiasSourceSize, Common::Point(w, h), format,
                             GPU::USAGE_SAMPLED))
        return;

    GPU::CopyTexture(scene, _antialiasSourceTex);

    TAntialiasParams params = {};
    params.Target[0] = 1.0f / (float)w;
    params.Target[1] = 1.0f / (float)h;
    const GPU::Sampler sampler = {_antialiasSourceTex, true};
    DrawScreenQuad(_antialiasProg, false, GPU::Blend::One, GPU::Blend::Zero, &sampler, 1, &params, sizeof(params));
}

void GFXEngine::Rasterize(uint32_t RasterEtapes)
{
    if (RasterEtapes & RASTER_SKY)
    {
        // OpenNeoUA: render the camera-following sky with its own extended
        // projection, then restore the unlocked world projection immediately.
        mat4x4f skyFrustum = mat4x4f::UAFrustum(_frustumNear, SKY_FAR_CLIP);
        skyFrustum.m00 *= _viewZoom;
        skyFrustum.m11 *= _viewZoom;
        SetProjectionMatrix(skyFrustum);

        std::stable_sort(_renderSkyBoxList.begin(), _renderSkyBoxList.end(),
                         TRenderNode::CompareSolid);

        for (size_t nodeIndex = 0; nodeIndex < _renderSkyBoxList.size(); nodeIndex++)
            RenderNode(_renderSkyBoxList[nodeIndex]);

        // The visible sky uses a much longer projection than world geometry, so
        // its depth values cannot safely be compared with the world's depth.
        // Render the same dome a second time with the normal world projection,
        // colour writes disabled and Z-write enabled. This restores the original
        // Urban Assault behaviour: the player-centered sky acts as a continuous
        // horizon mask, so already-prepared sectors are revealed smoothly instead
        // of popping in one whole sector at a time.
        SetProjectionMatrix(_frustum);
        _colorWrite = false;

        for (size_t nodeIndex = 0; nodeIndex < _renderSkyBoxList.size(); nodeIndex++)
        {
            TRenderNode *node = _renderSkyBoxList[nodeIndex];
            const uint32_t originalFlags = node->Flags;
            node->Flags &= ~RFLAGS_DISABLE_ZWRITE;
            RenderNode(node);
            node->Flags = originalFlags;
        }

        _colorWrite = true;
        _renderSkyBoxList.clear();

        // Every non-sky queue continues with the same normal world projection.
        SetProjectionMatrix(_frustum);
    }

    // Screen effects of the world frame (SetFrameEffects); other scenes have none.
    const bool worldPass = (RasterEtapes & RASTER_SOLID) && (RasterEtapes & RASTER_ZEROTR);
    if (_frameEffects.HorizonRadius > 0.0f)
    {
        const mat3x3 inv = DecalInverse(_frameEffects.WorldToView);
        _stdParams.HorizonX[0] = (float)inv.m00;
        _stdParams.HorizonX[1] = (float)inv.m01;
        _stdParams.HorizonX[2] = (float)inv.m02;
        _stdParams.HorizonZ[0] = (float)inv.m20;
        _stdParams.HorizonZ[1] = (float)inv.m21;
        _stdParams.HorizonZ[2] = (float)inv.m22;
    }
    const bool shadows = worldPass && _frameEffects.ShadowDistance > 0.0f && _sunShadowProg && _shadowCasterProg;
    const bool layersToo = worldPass && (RasterEtapes & RASTER_LUMATR);
    const bool bloom = layersToo && _frameEffects.BloomStrength > 0.0f && _bloomPrefilterProg && _bloomDownProg &&
                       _bloomBlurProg && _bloomComposeProg;

    // Where the sky is: the depth it left, before the world covers it.
    const bool skyMask = shadows && CopyCurrentDepth(&_skyDepthTex, &_skyDepthTexSize);

    if (RasterEtapes & RASTER_SOLID)
        std::stable_sort(_renderSolidList.begin(), _renderSolidList.end(),
                         TRenderNode::CompareSolid);

    if (RasterEtapes & RASTER_ZEROTR)
        std::stable_sort(_renderZeroTracyList.begin(), _renderZeroTracyList.end(),
                         TRenderNode::CompareSolid);

    _shadowMapReady = false;
    if (shadows && skyMask)
    {
        // The light projection changes gl_Position, not viewPosition.
        if (_frameEffects.HorizonRadius > 0.0f)
            _stdParams.HorizonX[3] = _frameEffects.ShadowDistance * _frameEffects.ShadowDistance;
        DrawSunShadowCasters();
    }

    // One camera-space horizon for every visible world draw, including
    // particles and batched smoke. Sky and sun depth use different views.
    _stdParams.HorizonX[3] = _frameEffects.HorizonRadius * _frameEffects.HorizonRadius;

    // Tint alpha makes a unit translucent, but the opaque lists are ordered by texture and
    // write depth: whatever they draw first would hide the world behind it. The sun shadows
    // above already took their casters, so the translucent nodes leave the lists now and are
    // drawn after the whole opaque world, far to near.
    _renderTintBlendList.clear();
    if (RasterEtapes & RASTER_SOLID)
        TRenderNode::ExtractTintTranslucent(_renderSolidList, _renderTintBlendList);
    if (RasterEtapes & RASTER_ZEROTR)
        TRenderNode::ExtractTintTranslucent(_renderZeroTracyList, _renderTintBlendList);

    // With decals in the frame the world goes first, then the decals, then
    // everything else: the depth buffer they read holds world surfaces only.
    size_t receiverSolids = 0;
    size_t receiverZeroTracy = 0;

    if (!_renderDecalList.empty() && (RasterEtapes & RASTER_SOLID) && (RasterEtapes & RASTER_ZEROTR))
    {
        const auto receives = [](const TRenderNode *node)
        {
            return !(node->Flags & RFLAGS_SHADOW_ONLY) && (node->Flags & RFLAGS_DECAL_RECEIVER) != 0;
        };

        receiverSolids = std::stable_partition(_renderSolidList.begin(), _renderSolidList.end(),
                                               receives) - _renderSolidList.begin();
        receiverZeroTracy = std::stable_partition(_renderZeroTracyList.begin(), _renderZeroTracyList.end(),
                                                  receives) - _renderZeroTracyList.begin();

        // Receivers dug by craters or dents also go in the rest pass of the decals.
        const auto drawReceiver = [this](TRenderNode *node)
        {
            RenderNode(node);
            if (node->Type == TRenderNode::TYPE_MESH && node->Mesh && !node->Mesh->Indixes.empty() &&
                node->Mesh->Rest.size() == node->Mesh->Vertexes.size())
                _decalDugList.push_back(node);
        };

        for (size_t nodeIndex = 0; nodeIndex < receiverSolids; nodeIndex++)
            drawReceiver(_renderSolidList[nodeIndex]);
        for (size_t nodeIndex = 0; nodeIndex < receiverZeroTracy; nodeIndex++)
            drawReceiver(_renderZeroTracyList[nodeIndex]);

        DrawDecalPass();
        _decalDugList.clear();
    }
    else
    {
        // The first decal of a level must not stall the frame it appears in.
        GPU::PreparePipeline(DecalState(_decalProg));
        GPU::PreparePipeline(DecalRestState(_decalRestProg), GPU::Format::RGBA32F, true);
    }

    if (RasterEtapes & RASTER_SOLID)
    {
        for (size_t nodeIndex = receiverSolids; nodeIndex < _renderSolidList.size(); nodeIndex++)
        {
            if (!(_renderSolidList[nodeIndex]->Flags & RFLAGS_SHADOW_ONLY))
                RenderNode(_renderSolidList[nodeIndex]);
        }
        _renderSolidList.clear();
    }

    if (RasterEtapes & RASTER_ZEROTR)
    {
        for (size_t nodeIndex = receiverZeroTracy; nodeIndex < _renderZeroTracyList.size(); nodeIndex++)
        {
            if (!(_renderZeroTracyList[nodeIndex]->Flags & RFLAGS_SHADOW_ONLY))
                RenderNode(_renderZeroTracyList[nodeIndex]);
        }
        _renderZeroTracyList.clear();
    }

    // Translucent-tint units over the finished opaque world.
    for (TRenderNode *node : _renderTintBlendList)
        RenderNode(node);
    _renderTintBlendList.clear();

    // The opaque world with its units is complete: one depth copy for the effects
    // below (the decals read their own copy, taken before the units).
    const bool worldDepth = shadows && EnsureDecalDepthTexture(System::GetResolution());
    if (worldDepth && skyMask)
    {
        // Under the transparent layers.
        if (_shadowMapReady)
            DrawSunShadowPass();
    }
    _shadowMapReady = false;

    if (RasterEtapes & RASTER_LUMATR)
    {
        std::stable_sort(_renderLumaTracyList.begin(), _renderLumaTracyList.end(),
                         TRenderNode::CompareTransparent);

        // The image before the additive layers: the bloom glows from what they add.
        bool bloomReady = false;
        if (bloom && !_renderLumaTracyList.empty())
        {
            const GPU::TextureId scene = GPU::CurrentColorTarget();
            int w = 0, h = 0;
            GPU::Format format = GPU::Format::BGRA8;
            if (GPU::TextureSize(scene, &w, &h) && GPU::TextureFormatOf(scene, &format) &&
                EnsureEffectTexture(&_bloomBeforeTex, &_bloomBeforeSize, Common::Point(w, h), format,
                                    GPU::USAGE_SAMPLED))
            {
                GPU::CopyTexture(scene, _bloomBeforeTex);
                bloomReady = true;
            }
        }

        for (size_t nodeIndex = 0; nodeIndex < _renderLumaTracyList.size(); )
        {
            TRenderNode *first = _renderLumaTracyList[nodeIndex];
            if (first && first->Type == TRenderNode::TYPE_SMOKE_PUFF && first->Mesh && !first->Mesh->Indixes.empty())
            {
                size_t batchEnd = nodeIndex + 1;
                size_t batchVerts = first->Mesh->Indixes.size();
                while (batchEnd < _renderLumaTracyList.size())
                {
                    TRenderNode *next = _renderLumaTracyList[batchEnd];
                    if (!next || next->Type != TRenderNode::TYPE_SMOKE_PUFF || !next->Mesh || next->Mesh->Indixes.empty() ||
                        next->Tex != first->Tex || next->Flags != first->Flags ||
                        next->FogStart != first->FogStart || next->FogLength != first->FogLength)
                        break;
                    if (batchVerts + next->Mesh->Indixes.size() > 16384)
                        break;
                    batchVerts += next->Mesh->Indixes.size();
                    ++batchEnd;
                }
                RenderSmokePuffBatch(&_renderLumaTracyList[nodeIndex], batchEnd - nodeIndex);
                nodeIndex = batchEnd;
            }
            else
            {
                RenderNode(first);
                ++nodeIndex;
            }
        }
        _renderLumaTracyList.clear();

        if (bloomReady)
            DrawBloomPass();
    }

    _stdParams.HorizonX[3] = 0.0f;
    // The world image is complete: FXAA before the 2D interface goes over it.
    if (layersToo && _frameEffects.Antialias && _antialiasProg)
        DrawAntialiasPass();
}

void GFXEngine::raster_func207(int id, TileMap *t)
{
    if (_tiles[id] != t)
        ClearUiAccentCache();

    _tiles[id] = t;
}

TileMap *GFXEngine::raster_func208(int id)
{
    return _tiles[id];
}

int GFXEngine::raster_func208(TileMap *t)
{
    if ( t )
    {
        for (int i = 0; i < 256; i++)
        {
            if (_tiles[i] == t)
                return i;
        }
    }
    return -1;
}

}
