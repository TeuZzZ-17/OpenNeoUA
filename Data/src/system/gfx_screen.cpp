// GFXEngine: virtual UI resolution, screen/post quads, scene FBOs and VHS screen effect.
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

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace GFX
{
static int32_t GameplayAwareShaderTime()
{
    return System::GameClock.IsActive() ? System::GameClock.VisualTime()
                                        : (int32_t)SDL_GetTicks();
}

static int GameplayAwareShaderRandom()
{
    if ( !System::GameClock.IsActive() )
        return rand();

    // Visual noise is part of the rendered game domain too. Quantize to a
    // nominal ~60 Hz game-time tick so F4 slows changes and F6 freezes them.
    const uint32_t x = MixHash32((uint32_t)(System::GameClock.VisualTime() / 16));
    return (int)(x & 0x7fffffffU);
}

Common::Point GFXEngine::GetVirtualUIResolution() const
{
    if (_resolution.x <= 0 || _resolution.y <= 0)
        return Common::Point(640, 480);

    // Urban Assault's in-game interface was authored around a 480-line
    // canvas. Keep that visual size at modern resolutions while extending the
    // logical width to the current aspect ratio, so widescreen layouts reach
    // both edges without stretching the original 4:3 geometry.
    if (_resolution.y <= 480)
        return _resolution;

    const int logicalHeight = 480;
    const int logicalWidth = std::max(640,
                                      (_resolution.x * logicalHeight + _resolution.y / 2) /
                                      _resolution.y);
    return Common::Point(logicalWidth, logicalHeight);
}

void GFXEngine::BeginVirtualUI(const Common::Point &logicalSize)
{
    if (_virtualUiPass || logicalSize.x <= 0 || logicalSize.y <= 0 || !ScreenSurface)
        return;

    if (!VirtualUISurface ||
        VirtualUISurface->w != logicalSize.x ||
        VirtualUISurface->h != logicalSize.y ||
        VirtualUISurface->format != ScreenSurface->format)
    {
        if (VirtualUISurface)
            SDL_DestroySurface(VirtualUISurface);

        VirtualUISurface = SDL_CreateSurface(logicalSize.x, logicalSize.y, SDL_GetPixelFormatForMasks(SDL_BITSPERPIXEL(ScreenSurface->format), SDL_GetPixelFormatDetails(ScreenSurface->format)->Rmask, SDL_GetPixelFormatDetails(ScreenSurface->format)->Gmask, SDL_GetPixelFormatDetails(ScreenSurface->format)->Bmask, SDL_GetPixelFormatDetails(ScreenSurface->format)->Amask));
        if (!VirtualUISurface)
            return;

        SDL_SetSurfaceBlendMode(VirtualUISurface, SDL_BLENDMODE_BLEND);
    }

    SDL_FillSurfaceRect(VirtualUISurface, nullptr,
                 SDL_MapSurfaceRGBA(VirtualUISurface, 0, 0, 0, 0));

    _virtualUiSavedClip = _clip;
    _virtualUiSavedInverseClip = _inverseClip;
    _virtualUiSavedField54c = _field_54c;
    _virtualUiSavedField550 = _field_550;
    _virtualUiSavedField554 = _field_554;
    _virtualUiSavedField558 = _field_558;

    _virtualUiResolution = logicalSize;
    _virtualUiPending = false;
    _physicalHairlines.clear();
    _physicalHairlinePending = false;
    _virtualUiPass = true;

    _clip = logicalSize - Common::Point(1, 1);
    _inverseClip = Common::Rect();
    _field_54c = logicalSize.x / 2;
    _field_550 = logicalSize.y / 2;
    _field_554 = logicalSize.x / 2;
    _field_558 = logicalSize.y / 2;
}

void GFXEngine::EndVirtualUI()
{
    if (!_virtualUiPass)
        return;

    _virtualUiPass = false;

    _clip = _virtualUiSavedClip;
    _inverseClip = _virtualUiSavedInverseClip;
    _field_54c = _virtualUiSavedField54c;
    _field_550 = _virtualUiSavedField550;
    _field_554 = _virtualUiSavedField554;
    _field_558 = _virtualUiSavedField558;

    _virtualUiPending = VirtualUISurface != nullptr;
}

void GFXEngine::RecreateScreenSurface()
{
    if ( ScreenSurface )
        SDL_DestroySurface(ScreenSurface);

    ScreenSurface = SDL_CreateSurface(_resolution.x, _resolution.y, _pixfmt->format);

    GPU::DestroyTexture(screenTex);
    screenTex = GPU::CreateTexture(ScreenSurface->w, ScreenSurface->h, _texFormat, GPU::USAGE_SAMPLED);
}

// Two triangles with the current states and the standard shader uniforms.
void GFXEngine::DrawVtxQuad(const std::array<GFX::TVertex, 4> &vtx)
{
    // OpenNeoUA custom VP tint: screen/HUD/UI quads must never inherit a mesh tint.
    _stdParams.ColorMul[0] = 1.0;
    _stdParams.ColorMul[1] = 1.0;
    _stdParams.ColorMul[2] = 1.0;
    _stdParams.ColorMul[3] = 1.0;
    _stdParams.Colorize = 0;
    _stdParams.LightCount = 0;

    const uint32_t base = GPU::PushTransient(vtx.data(), sizeof(TVertex) * vtx.size());
    GPU::Streams streams;
    streams.pos = base + offsetof(TVertex, Pos);
    streams.color = base + offsetof(TVertex, Color);
    streams.uv = base + offsetof(TVertex, TexCoord);

    const GPU::Sampler sampler = {_states.Tex, _states.LinearFilter};
    GPU::Draw(StdDrawState(GPU::Layout::Mesh), streams, GPU::QuadIndexBuffer(), true, 6, 0, &sampler, 1,
              &_stdParams, STD_VS_UNIFORM_BYTES, &_stdParams, sizeof(_stdParams));
}

// Full-screen pass of a post program (see _postPrelude).
void GFXEngine::DrawPostQuad(GPU::ProgramId program, GPU::TextureId image, GPU::TextureId aux,
                             bool blend, GPU::Blend src, GPU::Blend dst, const TPostParams &params)
{
    if (!program)
        return;

    static const std::array<TVertex, 4> quad = {
        GFX::TVertex( vec3f(-1.0,  1.0, 0.0) ),
        GFX::TVertex( vec3f(-1.0, -1.0, 0.0) ),
        GFX::TVertex( vec3f( 1.0, -1.0, 0.0) ),
        GFX::TVertex( vec3f( 1.0,  1.0, 0.0) )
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

    const GPU::Sampler samplers[2] = {{image, true}, {aux, true}};
    GPU::Draw(state, streams, GPU::QuadIndexBuffer(), true, 6, 0, samplers, 2,
              nullptr, 0, &params, sizeof(params));
}

// Uniforms every post pass shares: palette flash, screen size, random and clock.
TPostParams GFXEngine::PostParamsBase(const Common::Point &scrSz) const
{
    TPostParams params = {};
    params.normclr[0] = _normClr.x;
    params.normclr[1] = _normClr.y;
    params.normclr[2] = _normClr.z;
    params.invclr[0] = _invClr.x;
    params.invclr[1] = _invClr.y;
    params.invclr[2] = _invClr.z;
    params.screenSize[0] = scrSz.x;
    params.screenSize[1] = scrSz.y;
    params.randval = GameplayAwareShaderRandom();
    params.millisecs = GameplayAwareShaderTime();
    params.vhsStrength = _vhsFilterStrength;
    return params;
}

void GFXEngine::DrawScreenSurface()
{
    GfxStates save = _states;

    Common::Point scrSz = System::GetResolution();
    GPU::SetViewport(0, 0, scrSz.x, scrSz.y);

    SetProjectionMatrix( mat4x4f() );
    SetModelViewMatrix( mat4x4f() );

    _states.DepthTest = false;
    _states.Zwrite = false;
    _states.AlphaBlend = true;
    _states.SrcBlend = GPU::Blend::SrcAlpha;
    _states.DstBlend = GPU::Blend::OneMinusSrcAlpha;
    _states.Tex = screenTex;
    _states.Prog = _stdShaderProg;
    _states.AlphaTest = false;
    _states.Shaded = true;
    _states.LinearFilter = true;

    SetRenderStates(0);

    SDL_LockSurface(ScreenSurface);
    GPU::UploadTexture(screenTex, ScreenSurface->pixels, ScreenSurface->pitch);
    SDL_UnlockSurface(ScreenSurface);

    static std::array<TVertex, 4> vtx = {
        GFX::TVertex( vec3f(-1.0,  1.0, 0.0), tUtV(0.0, 0.0) ),
        GFX::TVertex( vec3f(-1.0, -1.0, 0.0), tUtV(0.0, 1.0) ),
        GFX::TVertex( vec3f( 1.0, -1.0, 0.0), tUtV(1.0, 1.0) ),
        GFX::TVertex( vec3f( 1.0,  1.0, 0.0), tUtV(1.0, 0.0) )
    };

    DrawVtxQuad(vtx);

    _states = save;
}

void GFXEngine::DrawVirtualUISolidRect(float left, float top, float right, float bottom,
                                        const TColorF &color)
{
    if ( !_virtualUiPass || !VirtualUISurface ||
         color.a <= 0.0f || right <= left || bottom <= top )
    {
        return;
    }

    const int x0 = std::max(0, std::min((int)std::floor(left), VirtualUISurface->w));
    const int x1 = std::max(0, std::min((int)std::ceil(right), VirtualUISurface->w));
    const int y0 = std::max(0, std::min((int)std::floor(top), VirtualUISurface->h));
    const int y1 = std::max(0, std::min((int)std::ceil(bottom), VirtualUISurface->h));
    if ( x1 <= x0 || y1 <= y0 )
        return;

    const uint8_t r = (uint8_t)std::max(0, std::min(255, (int)std::lround(color.r * 255.0f)));
    const uint8_t g = (uint8_t)std::max(0, std::min(255, (int)std::lround(color.g * 255.0f)));
    const uint8_t b = (uint8_t)std::max(0, std::min(255, (int)std::lround(color.b * 255.0f)));
    const uint8_t a = (uint8_t)std::max(0, std::min(255, (int)std::lround(color.a * 255.0f)));
    if ( a == 0 )
        return;

    // DrawLine ignores zero-length lines, so a 1 px wide rect would vanish row by row.
    // A single pixel is filled directly; a 1 px wide column is one vertical (blended) line.
    if ( x1 - x0 == 1 )
    {
        if ( y1 - y0 == 1 )
        {
            SDL_Rect pixel = { x0, y0, 1, 1 };
            SDL_FillSurfaceRect(VirtualUISurface, &pixel, SDL_MapSurfaceRGBA(VirtualUISurface, r, g, b, a));
        }
        else
        {
            DrawLine(VirtualUISurface, Common::Line(x0, y0, x0, y1 - 1), r, g, b, a, true);
        }
        return;
    }

    for ( int y = y0; y < y1; ++y )
    {
        DrawLine(VirtualUISurface, Common::Line(x0, y, x1 - 1, y),
                 r, g, b, a, true);
    }
}

void GFXEngine::QueuePhysicalHairline(const Common::Line &logicalLine, SDL_Color color)
{
    if ( !_virtualUiPass || !VirtualUISurface ||
         _virtualUiResolution.x <= 0 || _virtualUiResolution.y <= 0 )
    {
        raster_func217(color);
        raster_func201(logicalLine);
        return;
    }

    // Same input space as raster_func201: relative to the screen centre,
    // while _clip is in absolute surface coordinates.
    Common::Line clipped(_field_54c + logicalLine.x1, _field_550 + logicalLine.y1,
                         _field_54c + logicalLine.x2, _field_550 + logicalLine.y2);
    if ( !clipped.ClipBy(_clip) )
        return;

    const double scaleX = (double)_resolution.x / (double)_virtualUiResolution.x;
    const double scaleY = (double)_resolution.y / (double)_virtualUiResolution.y;
    PhysicalHairline hairline;
    hairline.line = Common::Line(
        (int32_t)std::lround(clipped.x1 * scaleX),
        (int32_t)std::lround(clipped.y1 * scaleY),
        (int32_t)std::lround(clipped.x2 * scaleX),
        (int32_t)std::lround(clipped.y2 * scaleY));
    hairline.color = color;
    _physicalHairlines.push_back(hairline);
    _physicalHairlinePending = true;
}

void GFXEngine::DrawPhysicalHairlines()
{
    if ( !_physicalHairlinePending || !ScreenSurface || _physicalHairlines.empty() )
    {
        _physicalHairlines.clear();
        _physicalHairlinePending = false;
        return;
    }

    const Common::Point surfaceSize(_resolution.x, _resolution.y);
    if ( !physicalHairlineSurface ||
         physicalHairlineSurface->w != surfaceSize.x ||
         physicalHairlineSurface->h != surfaceSize.y ||
         physicalHairlineSurface->format != ScreenSurface->format )
    {
        if ( physicalHairlineSurface )
            SDL_DestroySurface(physicalHairlineSurface);

        physicalHairlineSurface = SDL_CreateSurface(
            surfaceSize.x, surfaceSize.y,
            SDL_GetPixelFormatForMasks(SDL_BITSPERPIXEL(ScreenSurface->format),
                                       SDL_GetPixelFormatDetails(ScreenSurface->format)->Rmask,
                                       SDL_GetPixelFormatDetails(ScreenSurface->format)->Gmask,
                                       SDL_GetPixelFormatDetails(ScreenSurface->format)->Bmask,
                                       SDL_GetPixelFormatDetails(ScreenSurface->format)->Amask));
        if ( !physicalHairlineSurface )
        {
            _physicalHairlines.clear();
            _physicalHairlinePending = false;
            return;
        }

        SDL_SetSurfaceBlendMode(physicalHairlineSurface, SDL_BLENDMODE_BLEND);
        _physicalHairlineTextureSize = Common::Point();
    }

    SDL_FillSurfaceRect(physicalHairlineSurface, nullptr,
                        SDL_MapSurfaceRGBA(physicalHairlineSurface, 0, 0, 0, 0));

    for ( const PhysicalHairline &hairline : _physicalHairlines )
    {
        DrawLine(physicalHairlineSurface, hairline.line,
                 hairline.color.r, hairline.color.g, hairline.color.b, hairline.color.a, true);
    }

    if ( !physicalHairlineTex || _physicalHairlineTextureSize != surfaceSize )
    {
        GPU::DestroyTexture(physicalHairlineTex);
        physicalHairlineTex = GPU::CreateTexture(surfaceSize.x, surfaceSize.y, _texFormat,
                                                 GPU::USAGE_SAMPLED);
        _physicalHairlineTextureSize = surfaceSize;
    }
    if ( !physicalHairlineTex )
    {
        _physicalHairlines.clear();
        _physicalHairlinePending = false;
        return;
    }

    GfxStates save = _states;
    Common::Point scrSz = System::GetResolution();
    GPU::SetViewport(0, 0, scrSz.x, scrSz.y);

    SetProjectionMatrix(mat4x4f());
    SetModelViewMatrix(mat4x4f());

    _states.DepthTest = false;
    _states.Zwrite = false;
    _states.AlphaBlend = true;
    _states.SrcBlend = GPU::Blend::SrcAlpha;
    _states.DstBlend = GPU::Blend::OneMinusSrcAlpha;
    _states.Prog = _stdShaderProg;
    _states.AlphaTest = false;
    _states.Shaded = true;
    _states.LinearFilter = false;
    _states.Tex = physicalHairlineTex;
    SetRenderStates(0);

    SDL_LockSurface(physicalHairlineSurface);
    GPU::UploadTexture(physicalHairlineTex, physicalHairlineSurface->pixels,
                       physicalHairlineSurface->pitch);
    SDL_UnlockSurface(physicalHairlineSurface);

    static std::array<TVertex, 4> vtx = {
        GFX::TVertex(vec3f(-1.0,  1.0, 0.0), tUtV(0.0, 0.0)),
        GFX::TVertex(vec3f(-1.0, -1.0, 0.0), tUtV(0.0, 1.0)),
        GFX::TVertex(vec3f( 1.0, -1.0, 0.0), tUtV(1.0, 1.0)),
        GFX::TVertex(vec3f( 1.0,  1.0, 0.0), tUtV(1.0, 0.0))
    };

    DrawVtxQuad(vtx);

    _states = save;
    _physicalHairlines.clear();
    _physicalHairlinePending = false;
}

void GFXEngine::DrawVirtualUISurface()
{
    if (!_virtualUiPending || !VirtualUISurface)
        return;

    GfxStates save = _states;

    Common::Point scrSz = System::GetResolution();
    GPU::SetViewport(0, 0, scrSz.x, scrSz.y);

    SetProjectionMatrix(mat4x4f());
    SetModelViewMatrix(mat4x4f());

    _states.DepthTest = false;
    _states.Zwrite = false;
    _states.AlphaBlend = true;
    _states.SrcBlend = GPU::Blend::SrcAlpha;
    _states.DstBlend = GPU::Blend::OneMinusSrcAlpha;
    _states.Prog = _stdShaderProg;
    _states.AlphaTest = false;
    _states.Shaded = true;
    _states.LinearFilter = (_virtualUiStyle == VirtualUIStyle::SMOOTH);

    const Common::Point surfaceSize(VirtualUISurface->w, VirtualUISurface->h);
    if (!virtualUiTex || _virtualUiTextureSize != surfaceSize)
    {
        GPU::DestroyTexture(virtualUiTex);
        virtualUiTex = GPU::CreateTexture(surfaceSize.x, surfaceSize.y, _texFormat, GPU::USAGE_SAMPLED);
        _virtualUiTextureSize = surfaceSize;
    }
    _states.Tex = virtualUiTex;
    SetRenderStates(0);

    SDL_LockSurface(VirtualUISurface);
    GPU::UploadTexture(virtualUiTex, VirtualUISurface->pixels, VirtualUISurface->pitch);
    SDL_UnlockSurface(VirtualUISurface);

    static std::array<TVertex, 4> vtx = {
        GFX::TVertex(vec3f(-1.0,  1.0, 0.0), tUtV(0.0, 0.0)),
        GFX::TVertex(vec3f(-1.0, -1.0, 0.0), tUtV(0.0, 1.0)),
        GFX::TVertex(vec3f( 1.0, -1.0, 0.0), tUtV(1.0, 1.0)),
        GFX::TVertex(vec3f( 1.0,  1.0, 0.0), tUtV(1.0, 0.0))
    };

    DrawVtxQuad(vtx);

    _states = save;
    _virtualUiPending = false;
}

std::string GFXEngine::ReadShaderFile(const std::string &fl)
{
    FSMgr::FileHandlePtr f = FSMgr::iDir::openFileAlloc(uaDataFirstResolvedReadPath(fl), "rb");
    if (!f)
        return std::string();

    f->seek(0, SEEK_END);
    const size_t sz = f->tell();
    f->seek(0, SEEK_SET);

    std::string text(sz, '\0');
    f->read(&text[0], sz);
    return text;
}

GPU::ProgramId GFXEngine::LoadPostProgram(const std::string &fragmentPath, const std::string &what)
{
    std::string text = ReadShaderFile(fragmentPath);
    if (text.empty())
    {
        ypa_log_out("WARNING: %s shader [%s] is missing.\n", what.c_str(), fragmentPath.c_str());
        return 0;
    }

    // The prelude brings its own #version; a #version line in the file would break it.
    if (text.compare(0, 8, "#version") == 0)
    {
        const size_t eol = text.find('\n');
        text.erase(0, eol == std::string::npos ? text.size() : eol + 1);
    }

    std::string error;
    const GPU::ProgramId program = GPU::CreateProgram(_postVShaderText, _postPrelude + text, 2, fragmentPath, &error);
    if (!program)
        ypa_log_out("WARNING: %s shader [%s] failed to compile:\n%s\n", what.c_str(), fragmentPath.c_str(),
                    error.c_str());
    return program;
}

void GFXEngine::DrawFBO()
{
    GPU::ProgramId postProg = _colorEffectsShaderProg;
    if (_atmosphereActive && _atmosphereShaderProg)
        postProg = _atmosphereShaderProg;
    if (!postProg || !_sceneTex)
        return;

    Common::Point scrSz = System::GetResolution();
    GPU::SetViewport(0, 0, scrSz.x, scrSz.y);

    TPostParams params = PostParamsBase(scrSz);
    if (postProg == _atmosphereShaderProg)
    {
        params.atmosphereStrength = _atmosphereStrength;
        params.atmosphereExposure = _atmosphereExposure;
        params.atmosphereContrast = _atmosphereContrast;
        params.atmosphereSaturation = _atmosphereSaturation;
        params.atmosphereVignette = _atmosphereVignette;
    }
    // OpenNeoUA custom: fullscreen visual filter LUT. Strength 0 => passthrough.
    params.filterStrength = (_visualFilterActive && _visualFilterLut) ? _visualFilterStrength : 0.0f;

    GPU::Blend src = _states.SrcBlend;
    GPU::Blend dst = _states.DstBlend;
    if (_fboBlend == 0)
    {
        src = GPU::Blend::One;
        dst = GPU::Blend::OneMinusSrcAlpha;
    }
    else if (_fboBlend == 1)
    {
        src = GPU::Blend::SrcAlpha;
        dst = GPU::Blend::OneMinusSrcAlpha;
    }

    DrawPostQuad(postProg, _sceneTex, _visualFilterLut, true, src, dst, params);
}

bool GFXEngine::EnsureVhsFilterTexture(const Common::Point &scrSz)
{
    Common::Point outputSize = scrSz;
    if (_originalVideoFilter && scrSz.y > 240)
    {
        // Original tutorial footage has 240 lines. Keep the display aspect
        // ratio and never upscale an already smaller source during reduction.
        outputSize.y = 240;
        outputSize.x = std::max(1, (int)std::lround((double)scrSz.x * 240.0 / scrSz.y));
    }

    // The copy has the backbuffer format: a texture copy needs equal formats.
    if (!_vhsCopyTex || _vhsCopyTexSize != scrSz)
    {
        GPU::DestroyTexture(_vhsCopyTex);
        _vhsCopyTex = GPU::CreateTexture(scrSz.x, scrSz.y, GPU::Format::BGRA8, GPU::USAGE_SAMPLED);
        _vhsCopyTexSize = scrSz;
    }
    if (!_vhsOutTex || _vhsOutTexSize != outputSize)
    {
        GPU::DestroyTexture(_vhsOutTex);
        _vhsOutTex = GPU::CreateTexture(outputSize.x, outputSize.y, GPU::Format::BGRA8,
                                        GPU::USAGE_SAMPLED | GPU::USAGE_TARGET);
        _vhsOutTexSize = outputSize;
    }

    if (!_vhsCopyTex || !_vhsOutTex)
    {
        ypa_log_out("WARNING: VHS filter textures could not be created; disabling VHS and keeping the visual filter path.\n");
        _vhsFilterActive = false;
        return false;
    }
    return true;
}

void GFXEngine::DrawVhsEffect()
{
    if (!_vhsFilterActive || !_vhsFilterProg || _vhsFilterStrength <= 0.0f)
        return;

    // The effect target is set by EndFrame; screenSize stays the window size.
    const TPostParams params = PostParamsBase(System::GetResolution());
    DrawPostQuad(_vhsFilterProg, _vhsCopyTex, 0, false, GPU::Blend::One, GPU::Blend::Zero, params);
}

void GFXEngine::DrawVhsFilter()
{
    if (!_vhsFilterActive || !_vhsBlendProg || _vhsFilterStrength <= 0.0f)
        return;

    const TPostParams params = PostParamsBase(System::GetResolution());
    DrawPostQuad(_vhsBlendProg, _vhsCopyTex, _vhsOutTex, false, GPU::Blend::One, GPU::Blend::Zero, params);
}

void GFXEngine::SetFBOBlending(int mode)
{
    _fboBlend = mode;
}

void GFXEngine::UpdateFBOSizes()
{
    if (_colorEffects)
        CreateSceneTargets(System::GetResolution());
}

// Colour and depth targets of the 3D scene, at the window size.
void GFXEngine::CreateSceneTargets(const Common::Point &size)
{
    if (_sceneTex && _sceneSize == size)
        return;

    GPU::DestroyTexture(_sceneTex);
    GPU::DestroyTexture(_sceneDepth);
    _sceneTex = GPU::CreateTexture(size.x, size.y, GPU::Format::RGBA16F, GPU::USAGE_SAMPLED | GPU::USAGE_TARGET);
    _sceneDepth = GPU::CreateTexture(size.x, size.y, GPU::Format::Depth, GPU::USAGE_SAMPLED | GPU::USAGE_TARGET);
    _sceneSize = size;
}

}
