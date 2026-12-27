// GFXEngine: visual filter, VHS filter and atmosphere shaders read from config.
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
// OpenNeoUA custom: read gfx.palette_filter_strength ("0.0".."1.0") with a safe default.
// NUCLEUS.INI is the single source of truth; missing/empty/invalid values only fall
// back in memory and are not rewritten unless the user saves Options.
static float ParseVisualFilterStrength(std::string s, float fallback)
{
    if (s.empty())
        return fallback;

    try
    {
        if (s.find(',') != std::string::npos)
            return fallback;

        size_t pos = 0;
        float strength = std::stof(s, &pos);
        size_t rest = s.find_first_not_of(" \t\r\n", pos);
        if (rest != std::string::npos)
            return fallback;

        if (strength < 0.0f) strength = 0.0f;
        if (strength > 1.0f) strength = 1.0f;
        return strength;
    }
    catch (...)
    {
        return fallback;
    }
}

static float ReadVisualFilterStrength()
{
    const float defaultStrength = 0.25f; // default if missing/invalid

    return ParseVisualFilterStrength(System::IniConf::GfxVisualFilterStrength.Get<std::string>(), defaultStrength);
}

// OpenNeoUA custom: select the fullscreen visual filter.
// filterName == "Standard"/"None"/"Original"/empty disables the filter (no visual change).
// Otherwise loads Data/Filters/<name>.pal as a 256-entry RGB LUT (read with the normal
// ILBM/CMAP loader) and uploads it to a 256x1 GL texture used by the post-process shader.
// A level filter, when set, always wins over the requested one.
void GFXEngine::SetVisualFilter(const std::string &filterName)
{
    if ( !_levelVisualFilter.empty() )
    {
        if ( LoadVisualFilter(_levelVisualFilter, _levelVisualFilter) )
            return;

        ypa_log_out("WARNING: Level visual filter ignored, the player's filter is used.\n");
        _levelVisualFilter.clear();
    }

    // Trim whitespace
    std::string name = filterName;
    size_t a = name.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
        name.clear();
    else
    {
        size_t b = name.find_last_not_of(" \t\r\n");
        name = name.substr(a, b - a + 1);
    }

    bool disable = name.empty()
                || !StriCmp(name, "Standard")
                || !StriCmp(name, "Original")
                || !StriCmp(name, "None");

    if (disable || !LoadVisualFilter(name, "Filters/" + name))
    {
        _visualFilterActive = false;
        _visualFilterStrength = 0.0f;
        _visualFilterName = "Standard";
        ypa_log_out("Visual filter: disabled (Standard / no fullscreen filter, rendering unchanged)\n");
    }
}

// Load a filter palette (path inside Data) and make it the active filter.
// On failure the current filter state is left untouched.
bool GFXEngine::LoadVisualFilter(const std::string &name, std::string loadPath)
{
    // Ensure ".pal" extension
    if (loadPath.size() < 4 || StriCmp(loadPath.substr(loadPath.size() - 4), ".pal"))
        loadPath += ".pal";

    const float strength = ReadVisualFilterStrength();

    std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:");

    NC_STACK_bitmap *ilbm = Nucleus::CInit<NC_STACK_ilbm>( {
        {NC_STACK_rsrc::RSRC_ATT_NAME, loadPath},
        {NC_STACK_bitmap::BMD_ATT_HAS_COLORMAP, (int32_t)1}} );

    Common::Env.SetPrefix("rsrc", oldRsrc);

    UA_PALETTE *pal = ilbm ? ilbm->getBMD_palette() : nullptr;
    if (!pal)
    {
        ypa_log_out("WARNING: Visual filter [%s] could not be loaded from [data:%s].\n",
                    name.c_str(), loadPath.c_str());
        if (ilbm)
            ilbm->Delete();
        return false;
    }

    // OpenNeoUA: build a SMOOTH luminance grade from the palette.
    // A UA .pal CMAP is an arbitrary indexed game palette. Even sorted by luminance it has
    // harsh chroma jumps (colors of similar luminance but very different hue) which show up
    // as red/blue speckle. So we:
    //   1) sort the 256 colors by perceived luminance,
    //   2) average them into a few equal-count buckets (non-empty by construction),
    //   3) linearly interpolate the bucket averages back into a 256-entry ramp,
    //   4) run a small moving-average smoothing pass.
    // The result is a smooth color-grade ramp, not indexed-palette noise.
    struct LumColor { float r, g, b, lum; };
    std::array<LumColor, 256> sorted;
    for (int i = 0; i < 256; i++)
    {
        const SDL_Color &c = (*pal)[i];
        sorted[i].r = c.r;
        sorted[i].g = c.g;
        sorted[i].b = c.b;
        sorted[i].lum = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
    }

    std::sort(sorted.begin(), sorted.end(),
              [](const LumColor &a, const LumColor &b) { return a.lum < b.lum; });

    // Equal-count buckets averaged into control colors.
    const int kBuckets = 16;
    std::array<float, kBuckets> br, bg, bb;
    for (int k = 0; k < kBuckets; k++)
    {
        int start = (k * 256) / kBuckets;
        int end   = ((k + 1) * 256) / kBuckets;
        if (end <= start)
            end = start + 1;

        float sr = 0, sg = 0, sb = 0;
        for (int j = start; j < end; j++)
        {
            sr += sorted[j].r;
            sg += sorted[j].g;
            sb += sorted[j].b;
        }
        float n = float(end - start);
        br[k] = sr / n;
        bg[k] = sg / n;
        bb[k] = sb / n;
    }

    // Interpolate the bucket control colors into a continuous 256-entry ramp.
    float rampR[256], rampG[256], rampB[256];
    for (int i = 0; i < 256; i++)
    {
        float t = (i / 255.0f) * (kBuckets - 1);
        int lo = (int)t;
        int hi = lo + 1;
        if (hi > kBuckets - 1)
            hi = kBuckets - 1;
        float f = t - lo;
        rampR[i] = br[lo] + (br[hi] - br[lo]) * f;
        rampG[i] = bg[lo] + (bg[hi] - bg[lo]) * f;
        rampB[i] = bb[lo] + (bb[hi] - bb[lo]) * f;
    }

    // Moving-average smoothing pass (removes any residual chroma steps).
    auto clamp8 = [](float v) -> uint8_t
    {
        if (v < 0.0f)   v = 0.0f;
        if (v > 255.0f) v = 255.0f;
        return (uint8_t)(v + 0.5f);
    };

    std::vector<uint8_t> lut(256 * 3); // tightly packed r,g,b,r,g,b...
    const int radius = 3;
    for (int i = 0; i < 256; i++)
    {
        float sr = 0, sg = 0, sb = 0;
        int cnt = 0;
        for (int d = -radius; d <= radius; d++)
        {
            int j = i + d;
            if (j < 0)   j = 0;
            if (j > 255) j = 255;
            sr += rampR[j];
            sg += rampG[j];
            sb += rampB[j];
            cnt++;
        }
        lut[i * 3 + 0] = clamp8(sr / cnt);
        lut[i * 3 + 1] = clamp8(sg / cnt);
        lut[i * 3 + 2] = clamp8(sb / cnt);
    }

    ilbm->Delete();

    // 256x1 RGBA ramp, sampled with linear filtering and clamped edges.
    std::array<uint8_t, 256 * 4> rgba;
    for (int i = 0; i < 256; i++)
    {
        rgba[i * 4 + 0] = lut[i * 3 + 0];
        rgba[i * 4 + 1] = lut[i * 3 + 1];
        rgba[i * 4 + 2] = lut[i * 3 + 2];
        rgba[i * 4 + 3] = 255;
    }
    if (!_visualFilterLut)
        _visualFilterLut = GPU::CreateTexture(256, 1, GPU::Format::RGBA8, GPU::USAGE_SAMPLED);
    GPU::UploadTexture(_visualFilterLut, rgba.data(), 256 * 4);

    _visualFilterActive = true;
    _visualFilterStrength = strength;
    _visualFilterName = name;

    const bool postFxOn = (_colorEffects > 0);
    ypa_log_out("Visual filter: ENABLED name=[%s] path=[data:%s] strength=%.2f post_process=%s%s\n",
                name.c_str(), loadPath.c_str(), strength,
                postFxOn ? "on" : "off",
                postFxOn ? "" : " (WARNING: gfx.color_effects=0 -> post-process pass disabled, filter not visible)");
    return true;
}

void GFXEngine::SetVisualFilterStrength(float strength)
{
    if (!std::isfinite(strength))
        strength = 0.0f;
    if (strength < 0.0f) strength = 0.0f;
    if (strength > 1.0f) strength = 1.0f;
    _visualFilterStrength = strength;
}

// OpenNeoUA custom: apply the visual filter selected in nucleus.ini (gfx.palette_filter).
void GFXEngine::ApplyVisualFilterFromConfig()
{
    SetVisualFilter(System::IniConf::GfxVisualFilter.Get<std::string>());
}

void GFXEngine::SetLevelVisualFilter(const std::string &path)
{
    if ( path == _levelVisualFilter )
        return;

    _levelVisualFilter = path;
    ApplyVisualFilterFromConfig();
}

static float ParseVhsFilterStrength(std::string s, float fallback)
{
    if (s.empty())
        return fallback;

    try
    {
        size_t pos = 0;
        float strength = std::stof(s, &pos);
        if ( s.find_first_not_of(" \t\r\n", pos) != std::string::npos ||
             !std::isfinite(strength) )
            return fallback;

        if (strength < 0.0f) strength = 0.0f;
        if (strength > 1.0f) strength = 1.0f;
        return strength;
    }
    catch (...)
    {
        return fallback;
    }
}

static float ParseAtmosphereValue(std::string s, float fallback, float minValue, float maxValue)
{
    s = StrTrim(s);
    if (s.empty() || s.find(',') != std::string::npos)
        return fallback;

    try
    {
        size_t pos = 0;
        float value = std::stof(s, &pos);
        if (s.find_first_not_of(" \t\r\n", pos) != std::string::npos || !std::isfinite(value))
            return fallback;

        if (value < minValue) value = minValue;
        if (value > maxValue) value = maxValue;
        return value;
    }
    catch (...)
    {
        return fallback;
    }
}

void GFXEngine::FreeAtmosphereShader()
{
    GPU::DestroyProgram(_atmosphereShaderProg);
    _atmosphereShaderProg = 0;
}

bool GFXEngine::LoadAtmosphereShader()
{
    if (_atmosphereShaderProg)
        return true;

    _atmosphereShaderProg = LoadPostProgram("res/atmosphere.ps", "Atmospheric pass");
    if (!_atmosphereShaderProg)
        ypa_log_out("WARNING: Atmospheric pass unavailable; continuing with the existing renderer.\n");
    return _atmosphereShaderProg != 0;
}

void GFXEngine::ApplyAtmosphereFromConfig()
{
    _atmosphereEnabled = System::IniConf::GfxAtmosphereFx.Get<bool>();
    _atmosphereActive = false;

    if (!_atmosphereEnabled)
    {
        FreeAtmosphereShader();
        ypa_log_out("Atmospheric pass: disabled (gfx.atmosphere_fx=no; rendering order unchanged)\n");
        return;
    }

    _atmosphereStrength = ParseAtmosphereValue(
        System::IniConf::GfxAtmosphereStrength.Get<std::string>(), 0.5f, 0.0f, 1.0f);
    if (_atmosphereStrength <= 0.0f)
    {
        FreeAtmosphereShader();
        ypa_log_out("Atmospheric pass: disabled (gfx.atmosphere_strength is 0)\n");
        return;
    }
    _atmosphereExposure = ParseAtmosphereValue(
        System::IniConf::GfxAtmosphereExposure.Get<std::string>(), 1.7f, 0.25f, 2.0f);
    _atmosphereContrast = ParseAtmosphereValue(
        System::IniConf::GfxAtmosphereContrast.Get<std::string>(), 0.95f, 0.50f, 2.0f);
    _atmosphereSaturation = ParseAtmosphereValue(
        System::IniConf::GfxAtmosphereSaturation.Get<std::string>(), 0.8f, 0.0f, 2.0f);
    _atmosphereVignette = ParseAtmosphereValue(
        System::IniConf::GfxAtmosphereVignette.Get<std::string>(), 0.6f, 0.0f, 1.0f);

    if (_colorEffects <= 0)
    {
        ypa_log_out("WARNING: Atmospheric pass requested but gfx.color_effects=0 disables the scene framebuffer; continuing with the existing renderer.\n");
        return;
    }

    if (!LoadAtmosphereShader())
        return;

    _atmosphereActive = true;
    ypa_log_out("Atmospheric pass: ENABLED strength=%.2f exposure=%.2f contrast=%.2f saturation=%.2f vignette=%.2f scope=world_before_ui\n",
                _atmosphereStrength,
                _atmosphereExposure,
                _atmosphereContrast,
                _atmosphereSaturation,
                _atmosphereVignette);
}

// Blend of the VHS image over the finished frame (post shader body, see _postPrelude).
static const char *VhsBlendShaderText()
{
    return
        "void main()\n"
        "{\n"
        "    vec4 base = sampleScreen(uTexture, texCoords);\n"
        "    vec4 vhs = sampleScreen(uAux, texCoords);\n"
        "    fragColor = mix(base, vhs, clamp(vhsStrength, 0.0, 1.0));\n"
        "}\n";
}

void GFXEngine::SetVhsFilterEnabled(bool enabled)
{
    _originalVideoFilter = System::IniConf::GfxVideoFilterMode.Get<int32_t>() == 1;
    _vhsFilterStrength = ParseVhsFilterStrength(System::IniConf::GfxVhsFilterStrength.Get<std::string>(), 0.60f);

    if (!enabled)
    {
        _vhsFilterActive = false;
        return;
    }

    if (_vhsFilterStrength <= 0.0f)
    {
        _vhsFilterActive = false;
        ypa_log_out("VHS filter: disabled because gfx.vhs_filter_strength is 0\n");
        return;
    }

    if (_colorEffects <= 0)
    {
        _vhsFilterActive = false;
        ypa_log_out("WARNING: VHS filter requested but gfx.color_effects=0 disables the post-process framebuffer; continuing without VHS.\n");
        return;
    }

    if (!LoadVhsFilterShader())
    {
        _vhsFilterActive = false;
        return;
    }

    _vhsFilterActive = true;
    ypa_log_out("VHS filter: ENABLED shader=[%s] strength=%.2f pass=final_frame_after_visual_filter\n",
                _vhsFilterShaderPath.c_str(),
                _vhsFilterStrength);
}

void GFXEngine::ApplyVhsFilterFromConfig()
{
    SetVhsFilterEnabled(true);
}

void GFXEngine::FreeVhsFilterShader()
{
    GPU::DestroyProgram(_vhsFilterProg);
    GPU::DestroyProgram(_vhsBlendProg);
    _vhsFilterProg = 0;
    _vhsBlendProg = 0;
}

bool GFXEngine::LoadVhsFilterShader()
{
    std::string shaderPath = StrTrim(System::IniConf::GfxVhsFilterShader.Get<std::string>());
    // Both modes share the final-frame effect and strength blend.
    if (_originalVideoFilter)
        shaderPath = "res/original_video.ps";

    if (_vhsFilterProg && !StriCmp(shaderPath, _vhsFilterShaderPath))
        return true;

    FreeVhsFilterShader();
    _vhsFilterShaderPath = shaderPath;

    _vhsFilterProg = LoadPostProgram(shaderPath, "VHS filter");
    if (!_vhsFilterProg)
    {
        ypa_log_out("WARNING: VHS filter unavailable; continuing without VHS.\n");
        return false;
    }

    std::string error;
    _vhsBlendProg = GPU::CreateProgram(_postVShaderText, _postPrelude + VhsBlendShaderText(), 2,
                                       "vhs_blend", &error);
    if (!_vhsBlendProg)
    {
        ypa_log_out("WARNING: VHS filter blend shader failed to compile; continuing without VHS.\n%s\n",
                    error.c_str());
        FreeVhsFilterShader();
        return false;
    }
    return true;
}

}
