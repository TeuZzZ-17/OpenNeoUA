// GFXEngine device selection, palettes and tile maps.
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
#include <cstdlib>
#include <cstring>
#include <utility>
#include "system/gfx_parts.h"

namespace GFX {
bool out_guid_to_file(const std::string &filename, const std::string &name)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc(filename, "w");
    if ( !fil )
        return false;

    fil->puts(name);
    delete fil;
    return true;
}

char * GFXEngine::windd_func322__sub0(const char *box_title, const char *box_ok, const char *box_cancel, const char *box_startText, uint32_t timer_time, void (*timer_func)(int, int, int), void *timer_context, int replace, int maxLen)
{
    dprintf("MAKE ME %s\n","windd_func322__sub0");
    return nullptr;
}

//Show DLGBox with edit field and get entered value
void GFXEngine::windd_func322(windd_dlgBox *dlgBox)
{
    windd_func320(nullptr);

    dlgBox->result = windd_func322__sub0(
                         dlgBox->title,
                         dlgBox->ok,
                         dlgBox->cancel,
                         dlgBox->startText,
                         dlgBox->time,
                         dlgBox->timer_func,
                         dlgBox->timer_context,
                         dlgBox->replace,
                         dlgBox->maxLen);

    windd_func321(nullptr);
}

const std::vector<TGFXDeviceInfo>& GFXEngine::GetDevices()
{
    return _devices;
}

void GFXEngine::SetDeviceByGUID(const std::string &guid, bool writefile)
{
    std::string guidWrite = guid;

    bool found = false;
    for( TGFXDeviceInfo &dev: _devices )
    {
        if (dev.guid == guid)
        {
            dev.isCurrent = true;
            found = true;
        }
        else
            dev.isCurrent = false;
    }

    if ( !found )
    {
        for( TGFXDeviceInfo &dev: _devices )
        {
            if (dev.guid == "<primary>")
            {
                dev.isCurrent = true;
                found = true;
                guidWrite = "<primary>";
            }
        }

        for( TGFXDeviceInfo &dev: _devices )
        {
            if (dev.guid == "<software>")
            {
                dev.isCurrent = true;
                found = true;
                guidWrite = "<software>";
            }
        }

        if (!_devices.empty())
        {
            TGFXDeviceInfo &dev = _devices[0];
            found = true;
            dev.isCurrent = true;
            guidWrite = dev.guid;
        }
    }

    if (writefile)
    {
        if (guidWrite == "<primary>" || guidWrite == "<software>")
            out_guid_to_file("env/guid3d.def", guidWrite);
        else
            out_guid_to_file("env/guid3d.def", "<error>");
    }
}

void GFXEngine::setWDD_cursor(int mode)
{
}

void GFXEngine::setWDD_16bitTex(int arg)
{
    out_yes_no_status("env/txt16bit.def", arg);
}

void GFXEngine::setWDD_drawPrim(int arg)
{
    out_yes_no_status("env/drawprim.def", arg);
}

int GFXEngine::getWDD_16bitTex()
{
    return _txt16bit;
}

int GFXEngine::getWDD_drawPrim()
{
    return _use_simple_d3d;
}

void GFXEngine::setW3D_texFilt(int arg)
{
    _filter = arg;
}

void GFXEngine::SetPalette(UA_PALETTE &newPal)
{
    _palette = newPal;

    _normClr = vec3d(1.0, 1.0, 1.0);
    _invClr = vec3d(0.0, 0.0, 0.0);
}

void GFXEngine::SetPen(SDL_Color pen)
{
    _field_4 = pen;
}

UA_PALETTE *GFXEngine::GetPalette()
{
    return &_palette;
}

void GFXEngine::draw2DandFlush()
{
    if (_colorEffects)
        GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);

    Gui::Root::Instance.Draw(Screen());
    if (_virtualUiPass)
    {
        // Briefing/debriefing performs an intermediate 2D flush while the
        // shell virtual-UI pass is still open. Present the current low-res
        // layer now, then let the caller continue drawing into the cleared
        // virtual surface for the final composition.
        _virtualUiPending = true;
        DrawVirtualUISurface();
    }
    else
    {
        DrawScreenSurface();
        DrawVirtualUISurface();
    }
    Gui::Root::Instance.HwCompose();

    SDL_FillSurfaceRect(Screen(), nullptr, SDL_MapSurfaceRGBA(Screen(), 0, 0, 0, 0) );

    if (_colorEffects)
        GPU::SetTarget(_sceneTex, _sceneDepth);
}

void GFXEngine::matrixAspectCorrection(mat3x3 &inout, bool invert)
{
    if (invert)
    {
        inout.m00 *= _corrIW;
        inout.m01 *= _corrIW;
        inout.m02 *= _corrIW;
        inout.m10 *= _corrIH;
        inout.m11 *= _corrIH;
        inout.m12 *= _corrIH;
    }
    else
    {
        inout.m00 *= _corrW;
        inout.m01 *= _corrW;
        inout.m02 *= _corrW;
        inout.m10 *= _corrH;
        inout.m11 *= _corrH;
        inout.m12 *= _corrH;
    }
}

void GFXEngine::getAspectCorrection(float &cW, float &cH, bool invert)
{
    if (invert)
    {
        cW = _corrIW;
        cH = _corrIH;
    }
    else
    {
        cW = _corrW;
        cH = _corrH;
    }
}

void GFXEngine::viewZoomCorrection(float &x, float &y, bool invert) const
{
    const float correction = invert ? 1.0f / _viewZoom : _viewZoom;
    x *= correction;
    y *= correction;
}

void GFXEngine::_setFrustumClip(float _near, float _far)
{
    //-z * frustum
    _frustumNear = _near;
    _frustumFar = _far;

    _frustum = mat4x4f::UAFrustum(_near, _far);
    _frustum.m00 *= _viewZoom;
    _frustum.m11 *= _viewZoom;
}

void GFXEngine::setViewZoom(float zoom)
{
    if (!std::isfinite(zoom))
        zoom = 1.0f;

    if (zoom < VIEW_ZOOM_MIN)
        zoom = VIEW_ZOOM_MIN;
    else if (zoom > VIEW_ZOOM_MAX)
        zoom = VIEW_ZOOM_MAX;

    if (std::fabs(_viewZoom - zoom) < 0.0001f)
        return;

    _viewZoom = zoom;
    _frustum = mat4x4f::UAFrustum(_frustumNear, _frustumFar);
    _frustum.m00 *= _viewZoom;
    _frustum.m11 *= _viewZoom;
}

void GFXEngine::ConvAlphaPalette(UA_PALETTE *dst, const UA_PALETTE &src, bool transp)
{
    for (uint16_t i = 0; i < dst->size(); i++)
    {
        SDL_Color &c = (*dst)[i];
        c = src[i];
        c.a = 255;

        if (c.r == 255 && c.g == 255 && c.b == 0)
        {
            c.a = 0;
            c.r = 0;
            c.g = 0;
            c.b = 0;
        }
        else
        {
            if (!can_destblend && can_srcblend && transp)
            {
                int mx = (c.r >= c.g) ? (c.r > c.b ? c.r: c.b) : (c.g > c.b ? c.g : c.b);

                if (mx <= 8)
                {
                    c.r = 0;
                    c.g = 0;
                    c.b = 0;
                    c.a = 0;
                }
                else
                {
                    float prm = mx;
                    c.r = 255.0 * (c.r / prm);
                    c.g = 255.0 * (c.g / prm);
                    c.b = 255.0 * (c.b / prm);
                    c.a = mx;
                }
            }
            else
            {
                c.a = 255;
            }
        }
    }
}

SDL_Surface *GFXEngine::CreateSurfaceScreenFormat(int width, int height)
{
    if (!_pixfmt) StaticInit();
    return SDL_CreateSurface(width, height, _pixfmt->format);
}

SDL_Surface *GFXEngine::ConvertToScreenFormat(SDL_Surface *src)
{
    if (!_pixfmt) StaticInit();
    return ConvertSDLSurface(src, _pixfmt->format);
}

SDL_Surface * GFXEngine::ConvertSDLSurface(SDL_Surface *src, SDL_PixelFormat fmt)
{
    return SDL_ConvertSurface(src, fmt);
}
}

// A type_icon file fitted (aspect kept, centred) into one cell of the font, with the
// yellow colour key of the font pages for its transparent pixels. Null when the file is
// missing or cannot be read.
static SDL_Surface *TileMapLoadPathGlyph(const std::string &path, int width, int height, SDL_PixelFormat format)
{
    const std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:");
    NC_STACK_bitmap *bitmap = nullptr;
    if (!path.empty() && uaFileExist("rsrc:" + path))
    {
        IDVList attrs;
        attrs.Add(NC_STACK_rsrc::RSRC_ATT_NAME, path);
        attrs.Add(NC_STACK_rsrc::RSRC_ATT_TRYSHARED, (int32_t)0);
        attrs.Add(NC_STACK_bitmap::BMD_ATT_CONVCOLOR, (int32_t)1);
        attrs.Add(NC_STACK_ilbm::ATT_ALPHAPALETTE, (int32_t)0);
        // SVGs are drawn at the cell height; the width follows their proportions.
        const size_t dot = path.find_last_of('.');
        if (dot != std::string::npos && GlyphKey::SameText(path.substr(dot + 1), "svg"))
            attrs.Add(NC_STACK_bitmap::BMD_ATT_HEIGHT, (int32_t)height);
        bitmap = Utils::ProxyLoadImage(attrs);
    }
    Common::Env.SetPrefix("rsrc", oldRsrc);

    SDL_Surface *source = bitmap ? bitmap->GetSwTex() : nullptr;
    if (!source || source->w <= 0 || source->h <= 0)
    {
        if (bitmap)
            bitmap->Delete();
        return nullptr;
    }

    SDL_Surface *cell = SDL_CreateSurface(width, height, format);
    if (cell)
    {
        const uint32_t key = SDL_MapSurfaceRGB(cell, 255, 255, 0);
        SDL_FillSurfaceRect(cell, nullptr, key);
        SDL_SetSurfaceColorKey(cell, true, key);

        ILBM_NormalizeLegacyColorKeyPngSurface(source);
        SDL_SetSurfaceColorKey(source, true, SDL_MapSurfaceRGB(source, 255, 255, 0));

        const float scale = std::min((float)width / source->w, (float)height / source->h);
        const int w = std::max(1, (int)std::lround(source->w * scale));
        const int h = std::max(1, (int)std::lround(source->h * scale));
        SDL_Rect target = {(width - w) / 2, (height - h) / 2, w, h};
        if (w == source->w && h == source->h)
            SDL_BlitSurface(source, nullptr, cell, &target);
        else
            SDL_BlitSurfaceScaled(source, nullptr, cell, &target, SDL_SCALEMODE_NEAREST);
    }

    bitmap->Delete();
    return cell;
}

const TileMap::PathGlyph &TileMap::ResolvePathGlyph(uint32_t key) const
{
    auto found = pathGlyphs.find(key);
    if (found != pathGlyphs.end())
        return found->second;

    // Every unit icon cell has the width of the font's ordinary icons ('A' is the Tiger).
    const int width = map['A'].w > 0 ? map['A'].w : 20;
    const int height = h > 0 ? h : 16;
    const SDL_PixelFormat format = img && img->GetSwTex() ? img->GetSwTex()->format : SDL_PIXELFORMAT_ARGB8888;

    const std::string &path = GlyphKey::IconPath(key);
    PathGlyph glyph;
    glyph.surface = TileMapLoadPathGlyph(path, width, height, format);
    if (!glyph.surface)
    {
        ypa_log_out("WARNING: type_icon file \"%s\" is missing or unreadable; no icon is shown.\n", path.c_str());
        glyph.surface = SDL_CreateSurface(width, height, format);
        if (glyph.surface)
        {
            const uint32_t transparent = SDL_MapSurfaceRGB(glyph.surface, 255, 255, 0);
            SDL_FillSurfaceRect(glyph.surface, nullptr, transparent);
            SDL_SetSurfaceColorKey(glyph.surface, true, transparent);
        }
    }
    glyph.rect = Common::PointRect(0, 0, width, height);
    return pathGlyphs.emplace(key, glyph).first->second;
}

const Common::PointRect &TileMap::Glyph(uint32_t key) const
{
    if (GlyphKey::IsPathKey(key))
        return ResolvePathGlyph(key).rect;
    if (extraImg)
    {
        const auto extra = extraGlyphs.find(key);
        if (extra != extraGlyphs.end()) return extra->second;
    }
    if (key < map.size()) return map[key];
    const auto found = extendedGlyphs.find(key);
    if (found != extendedGlyphs.end()) return found->second;
    const uint32_t legacy = GlyphKey::LegacyAlias(key);
    return map[legacy < map.size() ? legacy : 0];
}

SDL_Surface *TileMap::Page(uint32_t key) const
{
    if (GlyphKey::IsPathKey(key))
    {
        SDL_Surface *surface = ResolvePathGlyph(key).surface;
        return surface ? surface : img->GetSwTex();
    }
    if (extraImg && extraGlyphs.count(key))
        return extraImg->GetSwTex();
    return img->GetSwTex();
}

TileMap::TileMap()
{
    img = nullptr;
    h = 0;
}

TileMap::~TileMap()
{
    if (img)
        img->Delete();
    if (extraImg)
        extraImg->Delete();
    for (auto &entry : pathGlyphs)
        if (entry.second.surface)
            SDL_DestroySurface(entry.second.surface);
}

void TileMap::Draw(SDL_Surface *surface, const Common::Point &pos, uint8_t c)
{
    SDL_Rect src = map[c];
    SDL_Rect dst = pos;
    SDL_BlitSurface(img->GetSwTex(), &src, surface, &dst);
}

void TileMap::Draw(SDL_Surface *surface, const Common::PointRect &pos, uint8_t c)
{
    SDL_Rect src = map[c];
    if (src.w > pos.w)
        src.w = pos.w;
    if (src.h > pos.h)
        src.h = pos.h;
    SDL_Rect dst = pos;
    SDL_BlitSurface(img->GetSwTex(), &src, surface, &dst);
}

void TileMap::Draw(SDL_Surface *surface, const Common::Rect &pos, uint8_t c)
{
    SDL_Rect src = map[c];
    if (src.w > pos.Width())
        src.w = pos.Width();
    if (src.h > pos.Height())
        src.h = pos.Height();
    SDL_Rect dst = pos;
    SDL_BlitSurface(img->GetSwTex(), &src, surface, &dst);
}

void TileMap::Fill(SDL_Surface *surface, const Common::Rect &rect, uint8_t c)
{
    GFX::Engine.DrawFill(img->GetSwTex(), map[c], surface, rect);
}

void TileMap::Fill(SDL_Surface *surface, const Common::PointRect &rect, uint8_t c)
{
    GFX::Engine.DrawFill(img->GetSwTex(), map[c], surface, rect);
}

void TileMap::FillColumn(SDL_Surface *surface, const Common::Rect &rect, uint8_t c)
{
    Common::PointRect sPRect = map[c];
    sPRect.w = 1;
    GFX::Engine.DrawFill(img->GetSwTex(), sPRect, surface, rect);
}

void TileMap::FillColumn(SDL_Surface *surface, const Common::PointRect &rect, uint8_t c)
{
    Common::PointRect sPRect = map[c];
    sPRect.w = 1;
    GFX::Engine.DrawFill(img->GetSwTex(), sPRect, surface, rect);
}

int TileMap::GetWidth(uint8_t c) const
{
    return map[c].w;
}

int TileMap::GetWidth(const std::string &str) const
{
    int wdth = 0;
    for (uint8_t c : str)
        wdth += map[c].w;
    return wdth;
}

Common::Point TileMap::GetSize(uint8_t c) const
{
    return Common::Point(map[c].w, h);
}

namespace GFX {
GfxMode::GfxMode(GfxMode &&g)
{
    w = std::move(g.w);
    h = std::move(g.h);
    bpp = std::move(g.bpp);
    name = std::move(g.name);
    windowed = std::move(g.windowed);
}

GfxMode::GfxMode(const GfxMode &g)
{
    w = g.w;
    h = g.h;
    bpp = g.bpp;
    name = g.name;
    windowed = g.windowed;
}

GfxMode::GfxMode(const Common::Point &sz)
: w(sz.x), h(sz.y)
{
    name = GenName(w, h);
}

GfxMode& GfxMode::operator=(const GfxMode &g)
{
    w = g.w;
    h = g.h;
    bpp = g.bpp;
    name = g.name;
    windowed = g.windowed;
    return *this;
}

GfxMode::operator bool() const
{
    if (w == 0 || h == 0)
        return false;
    return true;
}

bool GfxMode::operator==(const GfxMode &g) const
{
    return (w == g.w && h == g.h);
}

bool GfxMode::operator==(const Common::Point &g) const
{
    return (w == g.x && h == g.y);
}

bool GfxMode::operator!=(const GfxMode &g) const
{
    return w != g.w || h != g.h;
}

bool GfxMode::operator!=(const Common::Point &g) const
{
    return w != g.x || h != g.y;
}

bool GfxMode::SortCompare(const GfxMode &a, const GfxMode &b)
{
    if (a.w > b.w)
        return true;
    else if (a.w == b.w && a.h > b.h)
        return true;
    return false;
}

std::string GfxMode::GenName(int w, int h)
{
    return fmt::sprintf("%d x %d", w, h);
}

void GFXEngine::AddGfxMode(const GfxMode &md)
{
    for (const GfxMode &m : graphicsModes)
    {
        if ( m.w == md.w && m.h == md.h )
            return;
    }

    graphicsModes.push_back(md);
}
}
