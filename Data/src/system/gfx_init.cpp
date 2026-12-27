// GFXEngine cursors, Init/Deinit, resolution and color effect settings.
#include "../fmtlib/printf.h"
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
#include <climits>
#include <cstdlib>
#include <cstring>
#include <utility>
#include "system/gfx_parts.h"

namespace GFX {
std::string read_guid(const std::string &filename)
{
    auto fil = uaOpenFile(filename, "r");
    if (!fil.OK())
        return "";

    std::string guid;
    fil.ReadLine(&guid);
    return guid;
}

// Loads the 11 mouse cursors from the user's game data.
void GFXEngine::LoadCursorSet(bool retro)
{
    static const char *const names[11] =
    {
        "Pointer", "Cancel", "Select", "Attack", "Goto", "Disk",
        "New", "Add", "Control", "Beam", "Build"
    };

    const std::array<SDL_Cursor *, 11> previous = cursors;

    for (size_t i = 0; i < cursors.size(); i++)
    {
        cursors[i] = LoadCursor(names[i], retro);
        if ( !cursors[i] )
            cursors[i] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
    }

    if ( CurrentCursorID > 0 )
        SetCursor(CurrentCursorID, 1);

    for (SDL_Cursor *old : previous)
        if ( old )
            SDL_DestroyCursor(old);
}

SDL_Cursor *GFXEngine::LoadCursor(const std::string &name, bool retro)
{
    auto fil = uaOpenFile(
        fmt::sprintf(retro ? "Res/Cursors/Retro/%s.cur" : "Res/Cursors/Classic/%s.cur", name), "rb");
    if (!fil.OK() && !retro)
    {
        const std::string previousPrefix = Common::Env.SetPrefix("rsrc", "data:mc2res");
        std::string originalName = name;
        std::transform(originalName.begin(), originalName.end(), originalName.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        NC_STACK_bitmap *bitmap = Utils::ProxyLoadImage({
            {NC_STACK_rsrc::RSRC_ATT_NAME, fmt::sprintf("pointers/%s.ilbm", originalName)},
            {NC_STACK_bitmap::BMD_ATT_CONVCOLOR, (int32_t)1}});
        Common::Env.SetPrefix("rsrc", previousPrefix);
        SDL_Cursor *original = nullptr;
        if (bitmap)
        {
            ResBitmap *image = bitmap->GetBitmap();
            if (image && image->swTex)
                original = SDL_CreateColorCursor(image->swTex, 0, 0);
            bitmap->Delete();
        }
        return original;
    }

    if (!fil.OK() || fil.readU16L() != 0 || fil.readU16L() != 2 || !fil.readU16L())
        return nullptr;

    // First CUR directory entry. A zero width/height represents 256.
    const int entryW = fil.readU8();
    const int entryH = fil.readU8();
    fil.readU16L();
    const int hotX = fil.readU16L();
    const int hotY = fil.readU16L();
    fil.readU32L();
    const auto offset = fil.readU32L();
    if (fil.readErr() || offset > LONG_MAX || fil.seek(offset, SEEK_SET) != 0 ||
        fil.readU32L() != 40)
        return nullptr;

    const int width = fil.readS32L();
    const int bmpHeight = fil.readS32L();
    const int height = entryH ? entryH : 256;
    const auto planes = fil.readU16L();
    const int bitcount = fil.readU16L();
    const auto compression = fil.readU32L();
    fil.readU32L();
    fil.readU32L();
    fil.readU32L();
    const auto colors = fil.readU32L();
    fil.readU32L();
    if (fil.readErr() || planes != 1 || compression != 0 ||
        width != (entryW ? entryW : 256) || (bmpHeight != 2 * height && bmpHeight != -2 * height) ||
        hotX >= width || hotY >= height ||
        (bitcount != 1 && bitcount != 2 && bitcount != 4 && bitcount != 8 &&
         bitcount != 16 && bitcount != 24 && bitcount != 32))
        return nullptr;

    UA_PALETTE pal{};
    const auto palcnt = bitcount <= 8 ? (colors ? colors : 1u << bitcount) : 0u;
    if (colors > pal.size() || palcnt > pal.size())
        return nullptr;
    for (unsigned i = 0; i < (palcnt ? palcnt : colors); ++i)
    {
        pal[i].r = fil.readU8();
        pal[i].g = fil.readU8();
        pal[i].b = fil.readU8();
        fil.readU8();
    }

    // Both bitmap planes are padded to whole 32-bit rows.
    const int stride = ((width * bitcount + 31) / 32) * 4;
    const int maskStride = ((width + 31) / 32) * 4;
    std::vector<uint8_t> data(stride * height), mask(maskStride * height);
    if (fil.readErr() || fil.read(data.data(), data.size()) != data.size() ||
        fil.read(mask.data(), mask.size()) != mask.size())
        return nullptr;

    SDL_Surface *cursr = SDL_CreateSurface(width, height, SDL_GetPixelFormatForMasks(32, 0xFF, 0xFF00, 0xFF0000, 0xFF000000));

    if (!cursr)
        return nullptr;

    for (int y = 0; y < height; y++)
    {
        const int invY = bmpHeight < 0 ? y : height - 1 - y;
        uint8_t *row = static_cast<uint8_t *>(cursr->pixels) + y * cursr->pitch;

        for (int x = 0; x < width; x++)
        {
            if (palcnt > 0)
            {
                int idx = CursPix(data.data() + invY * stride, x, bitcount);
                int alph = CursPix(mask.data() + invY * maskStride, x, 1);
                row[x * 4 + 0] = pal[ idx ].r;
                row[x * 4 + 1] = pal[ idx ].g;
                row[x * 4 + 2] = pal[ idx ].b;
                row[x * 4 + 3] = (1 - alph) * 255;
            }
            else
            {
                uint32_t clr = CursPix(data.data() + invY * stride, x, bitcount);
                int alph = CursPix(mask.data() + invY * maskStride, x, 1);
                row[x * 4 + 0] = clr & 0xFF;
                row[x * 4 + 1] = (clr >> 8) & 0xFF;
                row[x * 4 + 2] = (clr >> 16) & 0xFF;
                row[x * 4 + 3] = (1 - alph) * 255;
            }
        }
    }

    SDL_Cursor* cursor = SDL_CreateColorCursor(cursr, hotX, hotY);

    SDL_DestroySurface(cursr);

    return cursor;
}

void GFXEngine::Init()
{
    StaticInit();

    if (!GPU::Init(System::GetWindow(), System::IniConf::GfxVsync.Get<int>(), sizeof(TVertex)))
    {
        // No OpenGL fallback: SDL_GPU needs a Vulkan driver for this window.
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "OpenNeoUA",
            "No graphics card with Vulkan support was found.\n"
            "Update the graphics driver, then start OpenNeoUA again.", System::GetWindow());
        std::exit(1);
    }

    SetDeviceByGUID( read_guid("env/guid3d.def") );

    System::EventsAddHandler(EventsWatcher);

    System::IniConf::ReadFromNucleusIni();
    ReloadHorizonConfig();
    LoadCustomColorEffectsFromConfig();

    _colorEffects = System::IniConf::GfxColorEffects.Get<int32_t>();

    std::array<Common::Point, 17> checkModes
    {{
        {640, 480},     {800, 600},     {1024, 768},    {1280, 1024},
        {1440, 1050},   {1600, 1200},   {720, 480},     {852, 480},
        {1280, 720},    {1366, 768},    {1600, 900},    {1920, 1080},
        {1920, 1200},   {2560, 1080},   {2560, 1440},   {3440, 1440},
        {3840, 2160}
     }};

    graphicsModes.reserve(checkModes.size());

    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    for(Common::Point m : checkModes)
    {
        SDL_DisplayMode closest;
        if ( SDL_GetClosestFullscreenDisplayMode(display, m.x, m.y, 0.0f, false, &closest) )
        {
            GfxMode mode;
            mode.w = closest.w;
            mode.h = closest.h;
            mode.bpp = _pixfmt->bytes_per_pixel;
            mode.name = GfxMode::GenName(mode.w, mode.h);

            AddGfxMode(mode);
        }
    }

    // Force to add custom resolutions
    std::vector<std::string> customModes = Stok::Split(System::IniConf::GfxAdditionalModes.Get<std::string>(), ",");
    for (const std::string& mod : customModes)
    {
        std::vector<std::string> vals = Stok::Split(mod, ":-x \t");
        if (vals.size() >= 2)
        {
            SDL_DisplayMode closest;

            GfxMode mode;
            mode.w = StrToInt32Or(vals[0], 0);
            mode.h = StrToInt32Or(vals[1], 0);
            if ( mode.w <= 0 || mode.h <= 0 )
                continue;
            mode.bpp = _pixfmt->bytes_per_pixel;
            mode.name = GfxMode::GenName(mode.w, mode.h);

            if ( SDL_GetClosestFullscreenDisplayMode(display, mode.w, mode.h, 0.0f, false, &closest) )
                mode.bpp = SDL_BYTESPERPIXEL(closest.format) * 8;

            AddGfxMode(mode);
        }
    }

    std::sort(graphicsModes.begin(), graphicsModes.end(), GfxMode::SortCompare);

    LoadCursorSet(System::IniConf::UiRetroCursors.Get<bool>());

    IDVList stak { {ATT_WIDTH,  (int32_t)640},
            {ATT_HEIGHT, (int32_t)480} };
    func0( stak );

    RecreateScreenSurface();
    Gui::Instance.SetScreenSize(GetScreenSize());

    LoadPalette(System::IniConf::GfxPalette.Get<std::string>());

    std::string error;
    _stdShaderProg = GPU::CreateProgram(_stdVShaderText, _stdPShaderText, 1, "standard", &error);
    if (!_stdShaderProg)
    {
        log_d3dlog("Standard shader failed to compile: %s\n", error.c_str());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "OpenNeoUA",
                                 "The standard shader could not be built (see env/d3dlog.txt).",
                                 System::GetWindow());
        std::exit(1);
    }

    _decalProg = GPU::CreateProgram(DecalVertexShaderText(), DecalFragmentShaderText(), 3, "decal", &error);
    if (!_decalProg)
        log_d3dlog("Decal shader failed to compile: ground decals are disabled\n%s\n", error.c_str());
    else
    {
        _decalRestProg = GPU::CreateProgram(DecalRestVertexShaderText(), DecalRestFragmentShaderText(), 1,
                                            "decal_rest", &error);
        if (!_decalRestProg)
            log_d3dlog("Decal rest shader failed to compile: decals do not follow craters\n%s\n", error.c_str());
    }

    // Screen effects (screenfx.h): a program that does not compile only turns its option off.
    const auto effectProgram = [&error](const std::string &vertex, const std::string &fragment,
                                        uint32_t samplers, const char *name, const char *option)
    {
        const GPU::ProgramId program = GPU::CreateProgram(vertex, fragment, samplers, name, &error);
        if (!program)
            log_d3dlog("%s shader failed to compile: %s is ignored\n%s\n", name, option, error.c_str());
        return program;
    };
    _sunShadowProg = effectProgram(DecalVertexShaderText(), SunShadowFragmentShaderText(), 4,
                                   "shadows", "gfx.shadow_distance");
    _shadowCasterProg = effectProgram(_stdVShaderText, _shadowCasterPShaderText, 1,
                                      "shadow_caster", "gfx.shadow_distance");
    _bloomPrefilterProg = effectProgram(DecalVertexShaderText(), BloomPrefilterFragmentShaderText(), 2,
                                        "bloom_prefilter", "gfx.bloom");
    _bloomDownProg = effectProgram(DecalVertexShaderText(), BloomDownFragmentShaderText(), 1,
                                   "bloom_down", "gfx.bloom");
    _bloomBlurProg = effectProgram(DecalVertexShaderText(), BloomBlurFragmentShaderText(), 1,
                                   "bloom_blur", "gfx.bloom");
    _bloomComposeProg = effectProgram(DecalVertexShaderText(), BloomComposeFragmentShaderText(), 2,
                                      "bloom_compose", "gfx.bloom");
    _antialiasProg = effectProgram(DecalVertexShaderText(), AntialiasFragmentShaderText(), 1,
                                   "antialias", "gfx.antialias");

    if (_colorEffects > 0)
    {
        CreateSceneTargets(System::GetResolution());
        _colorEffectsShaderProg = LoadPostProgram("res/clreff.ps", "Colour effects");
        // Without its post program the scene is drawn straight to the window.
        if (!_colorEffectsShaderProg)
            _colorEffects = 0;
    }

    // OpenNeoUA custom: load the fullscreen visual filter selected in nucleus.ini.
    // Safe no-op when "Standard"/empty or when the file is missing.
    ApplyVisualFilterFromConfig();

    // OpenNeoUA custom: world-only atmospheric color pass. When enabled, it uses
    // the dedicated shader; if that shader is absent or cannot be linked, the
    // renderer falls back to the existing DrawFBO path without changing vanilla.
    ApplyAtmosphereFromConfig();

    // OpenNeoUA: VHS pass enabled by default, loaded from its own INI shader path.
    ApplyVhsFilterFromConfig();
}

void GFXEngine::Deinit()
{
    ClearUiAccentCache();
    ClearLocationTitle();

    if ( _font.ttfFont )
    {
        TTF_CloseFont(_font.ttfFont);
        _font.ttfFont = nullptr;
    }

    if (ScreenSurface)
        SDL_DestroySurface(ScreenSurface);

    ScreenSurface = nullptr;

    if (VirtualUISurface)
        SDL_DestroySurface(VirtualUISurface);

    VirtualUISurface = nullptr;
    _virtualUiPass = false;
    _virtualUiPending = false;
    _virtualUiResolution = Common::Point();
    _virtualUiTextureSize = Common::Point();

    if (physicalHairlineSurface)
        SDL_DestroySurface(physicalHairlineSurface);

    physicalHairlineSurface = nullptr;
    _physicalHairlines.clear();
    _physicalHairlinePending = false;
    _physicalHairlineTextureSize = Common::Point();

    GPU::DestroyTexture(screenTex);
    GPU::DestroyTexture(virtualUiTex);
    GPU::DestroyTexture(physicalHairlineTex);
    screenTex = virtualUiTex = physicalHairlineTex = 0;

    GPU::DestroyProgram(_stdShaderProg);
    GPU::DestroyProgram(_decalProg);
    GPU::DestroyProgram(_decalRestProg);
    GPU::DestroyTexture(_decalDepthTex);
    GPU::DestroyTexture(_decalRestTex);
    _stdShaderProg = _decalProg = _decalRestProg = 0;
    _decalDepthTex = _decalRestTex = 0;
    _decalDepthTexSize = _decalRestTexSize = Common::Point();

    for (GPU::ProgramId *program : {&_sunShadowProg, &_shadowCasterProg, &_bloomPrefilterProg,
                                    &_bloomDownProg, &_bloomBlurProg, &_bloomComposeProg, &_antialiasProg})
    {
        GPU::DestroyProgram(*program);
        *program = 0;
    }
    for (GPU::TextureId *texture : {&_skyDepthTex, &_shadowMapTex, &_shadowColorTex, &_bloomBeforeTex,
                                    &_bloomHalfTex, &_bloomQuarterTex[0], &_bloomQuarterTex[1],
                                    &_antialiasSourceTex})
    {
        GPU::DestroyTexture(*texture);
        *texture = 0;
    }
    _skyDepthTexSize = _shadowMapSize = _shadowColorSize = Common::Point();
    _bloomBeforeSize = _bloomHalfSize = _bloomQuarterSize[0] = _bloomQuarterSize[1] = Common::Point();
    _antialiasSourceSize = Common::Point();

    FreeAtmosphereShader();
    _atmosphereEnabled = false;
    _atmosphereActive = false;

    GPU::DestroyProgram(_colorEffectsShaderProg);
    _colorEffectsShaderProg = 0;
    GPU::DestroyTexture(_sceneTex);
    GPU::DestroyTexture(_sceneDepth);
    _sceneTex = _sceneDepth = 0;
    _sceneSize = Common::Point();

    // OpenNeoUA custom: free the visual filter LUT texture
    GPU::DestroyTexture(_visualFilterLut);
    _visualFilterLut = 0;
    _visualFilterActive = false;

    FreeVhsFilterShader();
    GPU::DestroyTexture(_vhsCopyTex);
    GPU::DestroyTexture(_vhsOutTex);
    _vhsCopyTex = _vhsOutTex = 0;
    _vhsCopyTexSize = Common::Point();
    _vhsOutTexSize = Common::Point();
    _vhsFilterActive = false;

    GPU::Shutdown();
}

GFXEngine::~GFXEngine()
{
    Deinit();
}

bool GFXEngine::EventsWatcher(void *, SDL_Event *event)
{
    if ( event->type == SDL_EVENT_WINDOW_RESIZED || event->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED )
        Instance.UpdateFBOSizes();

    return true; // This event can be passed to another event watcher
}

void GFXEngine::SetCursor(int curID, int force)
{
    int sett = 0;

    if ( force )
        sett = 1;
    else if ( curID != CurrentCursorID )
        sett = 1;

    if ( sett )
    {
        if ( curID == 0 )
            SDL_HideCursor();
        else if ( curID <= 11 )
        {
            if ( cursors[curID - 1] )
                SDL_SetCursor( cursors[curID - 1] );

            if (!CurrentCursorID)
                SDL_ShowCursor();
        }

    }

    CurrentCursorID = curID;
}

GfxMode GFXEngine::sub_41F68C()
{
    for (const GfxMode &m : graphicsModes)
    {
        if (m.w == 640 && m.h == 480)
            return m;
    }

    return graphicsModes.front();
}

GfxMode GFXEngine::windd_func0__sub0(const std::string &file)
{
    FSMgr::FileHandlePtr fil = uaOpenFileAlloc(file, "r");

    if ( fil )
    {
        std::string line;
        if ( fil->ReadLine(&line) )
        {
            size_t pos = line.find_first_of("\n\r");

            if (pos != std::string::npos)
                line.erase(pos);

            bool windowed = false;
            pos = line.find("Windowed");

            if (pos != std::string::npos && pos >= 1)
            {
                windowed = true;
                line.erase(pos - 1);
            }

            for (const GfxMode &m : graphicsModes)
            {
                if ( StriCmp(m.name, line) == 0 )
                {
                    GfxMode tmp = m;
                    tmp.windowed = windowed;
                    return tmp;
                }
            }
        }
    }

    return sub_41F68C();
}

int GFXEngine::GetGfxModeIndex(const Common::Point &res)
{
    int i = 0;
    for (const GfxMode &m : graphicsModes)
    {
        if (m == res)
            return i;
        ++i;
    }
    return -1;
}

void GFXEngine::SetResolution(const Common::Point &res, bool windowed)
{
    if (GfxSelectedMode == res && GfxSelectedMode.windowed == windowed)
        return;

    UA_PALETTE *screen_palette = GetPalette();

    UA_PALETTE palette_copy;

    if ( screen_palette )
        palette_copy = *screen_palette; // Copy palette
    else
    {
        for(auto &x : palette_copy)
        {
            x.r = 0;
            x.g = 0;
            x.b = 0;
            x.a = 0;
        }
    }

    EndFrame();

    GfxMode picked;
    if ( res )
    {
        for (const GfxMode &m : graphicsModes)
        {
            if ( m.w == res.x && m.h == res.y )
            {
                picked = m;
                picked.windowed = windowed;
                break;
            }
        }

        if ( !picked )
            picked = sub_41F68C();
    }
    else
    {
        picked = windd_func0__sub0("env/vid.def");
    }

    System::SetVideoMode(Common::Point(picked.w, picked.h), !picked.windowed);

    SetResVariables(picked);
    ApplyResolution();

    RecreateScreenSurface();

    BeginFrame();
    SetPalette(palette_copy);

    GfxSelectedMode = picked;

    FSMgr::FileHandlePtr fil = System::FindCmdLineArg("--workshop-benchmark") < 0 ?
        uaOpenFileAlloc("env/vid.def", "w") : nullptr;
    if ( fil )
    {
        if (picked.windowed)
            fil->printf("%s Windowed\n", picked.name.c_str());
        else
            fil->printf("%s\n", picked.name.c_str());
    }

    Gui::Instance.SetScreenSize(GetScreenSize());

    UpdateFBOSizes();
}

const std::vector<GfxMode> &GFXEngine::GetAvailableModes()
{
    return graphicsModes;
}

void GFXEngine::SetTracyRmp(ResBitmap *rmp)
{
    setRSTR_trcRmp(rmp);
}

void GFXEngine::SetShadeRmp(ResBitmap *rmp)
{
    setRSTR_shdRmp(rmp);
}

GfxMode GFXEngine::GetGfxMode()
{
    return GfxSelectedMode;
}

TileMap * GFXEngine::GetTileset(int id)
{
    return raster_func208(id);
}

void GFXEngine::SetTileset(TileMap *tileset, int id)
{
    raster_func207(id, tileset);
}

bool GFXEngine::LoadPalette(const std::string &palette_ilbm)
{
    NC_STACK_bitmap *ilbm = Nucleus::CInit<NC_STACK_ilbm>( {
        {NC_STACK_rsrc::RSRC_ATT_NAME, palette_ilbm},
        {NC_STACK_bitmap::BMD_ATT_HAS_COLORMAP, (int32_t)1}} );

    if (!ilbm)
        return false;

    SetPalette( *ilbm->getBMD_palette() );

    ilbm->Delete();

    return true;
}

SDL_Surface *GFXEngine::Screen()
{
    if (_virtualUiPass && VirtualUISurface)
        return VirtualUISurface;

    return ScreenSurface;
}

SDL_Color GFXEngine::Color(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    SDL_Color tmp;
    tmp.a = a;
    tmp.r = r;
    tmp.g = g;
    tmp.b = b;
    return tmp;
}

float GFXEngine::GetColorEffectPower(int id)
{
    int32_t pwr = 0;
    switch(id)
    {
        case 0:
            return 1.0f;

        case 1:
            pwr = System::IniConf::GfxColorEffPower1.Get<int32_t>();
            break;

        case 2:
            pwr = System::IniConf::GfxColorEffPower2.Get<int32_t>();
            break;

        case 3:
            pwr = System::IniConf::GfxColorEffPower3.Get<int32_t>();
            break;

        case 4:
            pwr = System::IniConf::GfxColorEffPower4.Get<int32_t>();
            break;

        case 5:
            pwr = System::IniConf::GfxColorEffPower5.Get<int32_t>();
            break;

        case 6:
            pwr = System::IniConf::GfxColorEffPower6.Get<int32_t>();
            break;

        case 7:
            pwr = System::IniConf::GfxColorEffPower7.Get<int32_t>();
            break;

        default:
            if (id >= 8 && id < (int)_customClrEffDefined.size())
                return _customClrEffDefined.at(id) ? 1.0f : 0.0f;
            return 0.0f;
    }

    if (pwr < 0)
        pwr = 0;

    if (pwr > 100)
        pwr = 100;

    return (float)pwr / 100.0f;
}

Common::Point GFXEngine::ConvertPosTo2DStuff(const Common::Point &pos)
{
    Common::Point real = System::GetResolution();

    if (real == _resolution)
        return pos;

    Common::Point t( pos.x * _resolution.x / real.x,
                     pos.y * _resolution.y / real.y );

    if (t.x < 0)
        t.x = 0;
    if (t.x >= _resolution.x)
        t.x = _resolution.x - 1;

    if (t.y < 0)
        t.y = 0;
    if (t.y >= _resolution.y)
        t.y = _resolution.y - 1;

    return t;
}

TMesh::TMesh(const TMesh &b)
{
    Mat = b.Mat;
    Vertexes = b.Vertexes;
    Indixes = b.Indixes;
    CoordsCache = b.CoordsCache;
    Rest = b.Rest;
    BoundBox = b.BoundBox;

    gpuVertexBuf = 0;
    gpuIndexBuf = 0;
}

TMesh::TMesh(TMesh &&b) noexcept
{
    Mat = std::move(b.Mat);
    Vertexes = std::move(b.Vertexes);
    Indixes = std::move(b.Indixes);
    CoordsCache = std::move(b.CoordsCache);
    Rest = std::move(b.Rest);
    RestBufferPos = b.RestBufferPos;
    BoundBox = std::move(b.BoundBox);

    gpuVertexBuf = b.gpuVertexBuf;
    gpuIndexBuf = b.gpuIndexBuf;
    b.gpuVertexBuf = 0;
    b.gpuIndexBuf = 0;
}

TMesh &TMesh::operator=(const TMesh& b)
{
    if (this == &b)
        return *this;

    GFX::Engine.MeshFreeVBO(this);

    Mat = b.Mat;
    Vertexes = b.Vertexes;
    Indixes = b.Indixes;
    CoordsCache = b.CoordsCache;
    Rest = b.Rest;
    BoundBox = b.BoundBox;

    gpuVertexBuf = 0;
    gpuIndexBuf = 0;

    return *this;
}

TMesh &TMesh::operator=(TMesh &&b) noexcept
{
    if (this == &b)
        return *this;

    GFX::Engine.MeshFreeVBO(this);

    Mat = std::move(b.Mat);
    Vertexes = std::move(b.Vertexes);
    Indixes = std::move(b.Indixes);
    CoordsCache = std::move(b.CoordsCache);
    Rest = std::move(b.Rest);
    RestBufferPos = b.RestBufferPos;
    BoundBox = std::move(b.BoundBox);

    gpuVertexBuf = b.gpuVertexBuf;
    gpuIndexBuf = b.gpuIndexBuf;
    b.gpuVertexBuf = 0;
    b.gpuIndexBuf = 0;

    return *this;
}

TMesh::~TMesh()
{
    GFX::Engine.MeshFreeVBO(this);

    // Just notify about still existing buffers
    if (gpuVertexBuf || gpuIndexBuf)
        printf("TMesh still has buffers!\n");
}

// One vertex buffer per mesh: the vertices, then each UV cache, then the rest
// places of a dug mesh (for the decals); the triangles in the index buffer.
void GFXEngine::MeshMakeVBO(TMesh *mesh)
{
    const uint32_t vtxDataSz = mesh->Vertexes.size() * sizeof(TVertex);
    const uint32_t coordDataSz = mesh->Vertexes.size() * sizeof(tUtV);
    const uint32_t restDataSz = mesh->Rest.size() * sizeof(vec3f);

    std::vector<uint8_t> data(vtxDataSz + mesh->CoordsCache.size() * coordDataSz + restDataSz);
    if (vtxDataSz)
        std::memcpy(data.data(), mesh->Vertexes.data(), vtxDataSz);

    uint32_t off = vtxDataSz;
    for (TCoordsCache &cch : mesh->CoordsCache)
    {
        std::memcpy(data.data() + off, cch.Coords.data(), std::min<size_t>(coordDataSz, cch.Coords.size() * sizeof(tUtV)));
        cch.BufferPos = off;
        off += coordDataSz;
    }

    // OpenNeoUA custom: rest places of a dug mesh, for the decals.
    mesh->RestBufferPos = off;
    if (restDataSz)
        std::memcpy(data.data() + off, mesh->Rest.data(), restDataSz);

    if (!mesh->gpuVertexBuf)
        mesh->gpuVertexBuf = GPU::CreateBuffer(data.size(), 0);
    GPU::UploadBuffer(mesh->gpuVertexBuf, data.data(), data.size());

    const uint32_t indexSz = mesh->Indixes.size() * sizeof(IndexType);
    if (!mesh->gpuIndexBuf)
        mesh->gpuIndexBuf = GPU::CreateBuffer(indexSz, sizeof(IndexType));
    GPU::UploadBuffer(mesh->gpuIndexBuf, mesh->Indixes.data(), indexSz);
}

void GFXEngine::MeshFreeVBO(TMesh *mesh)
{
    GPU::DestroyBuffer(mesh->gpuVertexBuf);
    GPU::DestroyBuffer(mesh->gpuIndexBuf);
    mesh->gpuVertexBuf = 0;
    mesh->gpuIndexBuf = 0;
}

void GFXEngine::SetProjectionMatrix(const mat4x4f &mat)
{
    _stdParams.Proj = mat.Transpose();
}

void GFXEngine::SetModelViewMatrix(const mat4x4f &mat)
{
    _stdParams.View = mat.Transpose();
}
}
