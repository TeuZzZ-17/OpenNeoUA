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
GFXEngine GFXEngine::Instance;

int GFXEngine::can_srcblend;
int GFXEngine::can_destblend;
int GFXEngine::can_stippling;

const SDL_PixelFormatDetails *GFXEngine::_pixfmt = nullptr;
GPU::Format GFXEngine::_texFormat = GPU::Format::RGBA8;
bool GFXEngine::_staticInited = false;

// Vanilla palette effects only. OpenNeoUA custom slots 8..16 are loaded from
// nucleus.ini and intentionally have no hardcoded fallback color.
const std::array<vec3d, 8> GFXEngine::_clrEff
{   vec3d(1.0,  1.0,  1.0)
,   vec3d(1.21, 0.0,  0.29)
,   vec3d(0.13, 0.43, 2.17)
,   vec3d(0.0,  1.60, 1.60)
,   vec3d(1.0,  1.0,  1.0)
,   vec3d(0.57, 0.59, 0.59)
,   vec3d(1.4,  1.08,  1.12)
,   vec3d(0.3,  0.60, 0.7)};

std::vector<TGFXDeviceInfo> GFXEngine::_devices
{
    TGFXDeviceInfo("Opengl", "<primary>")
};

static bool ParseColorEffectRgb(std::string s, vec3d *out)
{
    s = StrTrim(s);
    if (s.empty() || !out)
        return false;

    std::vector<std::string> parts = Stok::Split(s, "|, \t");
    if (parts.size() != 3)
        return false;

    int component[3] = {0, 0, 0};
    for (int i = 0; i < 3; ++i)
    {
        try
        {
            size_t pos = 0;
            int value = std::stoi(parts[i], &pos, 10);
            if (pos != parts[i].size() || value < 0 || value > 255)
                return false;
            component[i] = value;
        }
        catch (...)
        {
            return false;
        }
    }

    *out = vec3d((double)component[0] / 255.0,
                 (double)component[1] / 255.0,
                 (double)component[2] / 255.0);
    return true;
}

bool TRenderNode::CompareSolid(TRenderNode *a, TRenderNode *b)
{
    if ( !a->Mesh )
        return true;

    if ( !b->Mesh )
        return false;

    return a->Tex < b->Tex;
}

bool TRenderNode::CompareTransparent(TRenderNode* a, TRenderNode* b)
{
    return a->Distance > b->Distance;
}

bool TRenderParams::operator==(const TRenderParams &b)
{
    if (Flags != b.Flags)
        return false;

    if (Flags & RFLAGS_DYNAMIC_TEXTURE)
        return TexSource->IsSameRes( b.TexSource );

    return Tex == b.Tex;
}

void GFXEngine::StaticInit()
{
    if (_staticInited)
        return;

    _staticInited = true;

    // Surfaces keep the desktop's byte order; textures use the matching GPU format.
    const SDL_DisplayMode *curr = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
    switch(curr ? curr->format : SDL_PIXELFORMAT_UNKNOWN)
    {
        case SDL_PIXELFORMAT_XRGB8888:
        case SDL_PIXELFORMAT_ARGB8888:
            _pixfmt = SDL_GetPixelFormatDetails( SDL_PIXELFORMAT_ARGB8888 );
            _texFormat = GPU::Format::BGRA8;
            break;

        case SDL_PIXELFORMAT_XBGR8888:
        case SDL_PIXELFORMAT_ABGR8888:
        default:
            _pixfmt = SDL_GetPixelFormatDetails( SDL_PIXELFORMAT_ABGR8888 );
            _texFormat = GPU::Format::RGBA8;
            break;
    }
}

GFXEngine::GFXEngine()
{
    for(TileMap *&t : _tiles)
        t = nullptr;

    for(SDL_Color &c : _palette)
        c = {0, 0, 0, 0};

    _forcesoftcursor = 0;
    _field_38 = 0;
    _txt16bit = 0;
    _use_simple_d3d = 0;
    _disable_lowres = 0;
    _export_window_mode = 0;
    _flags = 0;

    _dither = 0;
    _filter = 0;
    _antialias = 0;
    _alpha = 255;
    _zbuf_when_tracy = 0;
    _colorkey = 0;

    _sceneBeginned = 0;

    _corrIW = _corrW = 1.0;
    _corrIH = _corrH = 1.0;

    _solidFont = true;

    _setFrustumClip(1.0f, WORLD_FAR_CLIP);

    _normClr = vec3d(1.0, 1.0, 1.0);
    _invClr = vec3d(0.0, 0.0, 0.0);
}

std::string read_guid(const std::string &filename)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc(filename, "r");
    if ( !fil )
        return "";

    std::string guid;
    fil->ReadLine(&guid);
    delete fil;
    return guid;
}

bool out_guid_to_file(const std::string &filename, const std::string &name)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc(filename, "w");
    if ( !fil )
        return false;

    fil->puts(name);
    delete fil;
    return true;
}

void out_yes_no_status(const char *filename, int val)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc(filename, "w");
    if ( fil )
    {
        if ( val )
            fil->puts("yes");
        else
            fil->puts("no");
        delete fil;
    }
}

void GFXEngine::DrawTextEntry(const ScreenText *txt)
{
    if ( _font.ttfFont )
    {
        if ( txt->flag & 0x20 )
        {
            _font.r = txt->p1;
            _font.g = txt->p2;
            _font.b = txt->p3;
        }
        else
        {
            if (!txt->string.empty())
            {

                int cx = 0, cy = 0;

                if ( txt->flag & 0xE )
                {
                    TTF_GetStringSize(_font.ttfFont, txt->string.c_str(), 0, &cx, &cy);
                }

                int p1 = txt->p1;
                int p2 = txt->p2;
                int p3 = txt->p3;
                int p4 = txt->p4;

                if ( txt->flag & 8 )
                    p3 = cx * p3 / 100;

                SDL_Rect clipRect;

                clipRect.x = p1;
                clipRect.w = p3 + 4;
                clipRect.h = p4 + 1;
                clipRect.y = p2;

                if ( txt->flag & 2 )
                {
                    if ( txt->flag & 8 )
                    {
                        p1 -= cx;
                        clipRect.x = p1;
                        clipRect.w = p3 + 4;
                    }
                    else
                    {
                        p1 += (p3 - cx);
                    }
                }
                else if ( txt->flag & 4 )
                {
                    if ( txt->flag & 8 )
                    {
                        p1 -= cx / 2;
                        clipRect.x = p1;
                        clipRect.w = p3 + 4;
                    }
                    else
                    {
                        p1 += (p3 - cx) / 2;
                    }
                }

                SDL_SetSurfaceClipRect(Screen(), &clipRect);

                int v10 = ((p4 - _font.height) / 2) - 2 + p2;
                if ( txt->flag & 0x10 )
                {
                    v10++;
                    p1++;
                }

                SDL_Color clr;
                clr.a = 255;
                clr.r = 0;
                clr.g = 0;
                clr.b = 0;

                SDL_Surface *tmp;

                if (_solidFont)
                {
                    tmp = TTF_RenderText_Solid(_font.ttfFont, txt->string.c_str(), 0, clr);
                }
                else
                {
                    tmp = TTF_RenderText_Blended(_font.ttfFont, txt->string.c_str(), 0, clr);
                }

                if (!tmp)
                {
                    SDL_SetSurfaceClipRect(Screen(), nullptr);
                    return;
                }

                SDL_SetSurfaceBlendMode(tmp,
                    _solidFont ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);

                SDL_Rect want;
                want.w = tmp->w;
                want.h = tmp->h;
                want.x = p1 + 2;
                want.y = v10 + 1;

                SDL_BlitSurface(tmp, nullptr, Screen(), &want);

                clr.a = 255;
                clr.r = _font.r;
                clr.g = _font.g;
                clr.b = _font.b;

                if (_solidFont)
                {
                    SDL_SetPaletteColors(SDL_GetSurfacePalette(tmp), &clr, 1, 1);
                }
                else
                {
                    SDL_DestroySurface(tmp);
                    tmp = TTF_RenderText_Blended(_font.ttfFont, txt->string.c_str(), 0, clr);
                    if (!tmp)
                    {
                        SDL_SetSurfaceClipRect(Screen(), nullptr);
                        return;
                    }

                    SDL_SetSurfaceBlendMode(tmp, SDL_BLENDMODE_BLEND);
                }

                want.w = tmp->w;
                want.h = tmp->h;
                want.x = p1 + 1;
                want.y = v10;

                SDL_BlitSurface(tmp, nullptr, Screen(), &want);
                SDL_DestroySurface(tmp);

                SDL_SetSurfaceClipRect(Screen(), nullptr);
            }
        }
    }
}

void GFXEngine::AddScreenText(const std::string &string, int p1, int p2, int p3, int p4, int flag)
{
    ScreenText entry;
    entry.string = string;
    entry.p1 = p1;
    entry.p2 = p2;
    entry.p3 = p3;
    entry.p4 = p4;
    entry.flag = flag;

    _font.entries.push_back(std::move(entry));
}

void GFXEngine::DrawScreenText()
{
    _font.r = 255;
    _font.g = 255;
    _font.b = 0;

    for (const ScreenText &entry : _font.entries)
        DrawTextEntry(&entry);

    _font.entries.clear();
}

void GFXEngine::ClearLocationTitle()
{
    if (_locationTitle) SDL_DestroySurface(_locationTitle);
    if (_locationLabel) SDL_DestroySurface(_locationLabel);
    if (_locationFont) TTF_CloseFont(_locationFont);
    if (_locationLabelFont) TTF_CloseFont(_locationLabelFont);
    _locationTitle=nullptr; _locationLabel=nullptr;
    _locationFont=nullptr; _locationLabelFont=nullptr;
    _locationTitleName.clear();
    _locationTitleColor={0,0,0,0};
    _locationCanvasWidth=_locationCanvasHeight=0;
}

void GFXEngine::DrawLocationTitle(const std::string &name, const SDL_Color &color, float opacity)
{
    SDL_Surface *canvas=Screen();
    if (!canvas || opacity<=0) return;
    if (name!=_locationTitleName || color.r!=_locationTitleColor.r ||
        color.g!=_locationTitleColor.g || color.b!=_locationTitleColor.b ||
        canvas->w!=_locationCanvasWidth || canvas->h!=_locationCanvasHeight) {
        ClearLocationTitle();
        _locationTitleName=name;
        _locationTitleColor=color;
        _locationCanvasWidth=canvas->w; _locationCanvasHeight=canvas->h;
        const std::string display=World::LocationDisplayName(name);
        const int available=std::max(1,canvas->w-48);
        int size=std::max(14,int(canvas->h*.076));
        // Cache a fitted glyph surface; animation only changes its opacity.
        for (;size>=6;--size) {
            _locationFont=System::LoadFont("xolonium bold",size);
            if (!_locationFont) break;
            int width=0, height=0;
            if (TTF_GetStringSize(_locationFont, display.c_str(), 0, &width, &height) && width<=available) break;
            TTF_CloseFont(_locationFont); _locationFont=nullptr;
        }
        _locationLabelFont=System::LoadFont("xolonium bold",std::max(10,int(canvas->h*.023)));
        TTF_Font *titleFont=_locationFont ? _locationFont : _font.ttfFont;
        TTF_Font *labelFont=_locationLabelFont ? _locationLabelFont : _font.ttfFont;
        if (titleFont) _locationTitle=TTF_RenderText_Blended(titleFont, display.c_str(), 0, color);
        if (labelFont) _locationLabel=TTF_RenderText_Blended(labelFont, "LOCATION", 0, SDL_Color{144,185,194,255});
    }
    const uint8_t alpha=uint8_t(std::min(1.f,opacity)*255);
    const int top=int(canvas->h*.19);
    auto blit=[&](SDL_Surface *surface,int y,bool shadow) {
        if (!surface) return;
        SDL_SetSurfaceBlendMode(surface,SDL_BLENDMODE_BLEND);
        const float scale=std::min(1.f,float(std::max(1,canvas->w-48))/surface->w);
        const int width=std::max(1,int(surface->w*scale)), height=std::max(1,int(surface->h*scale));
        SDL_Rect target{(canvas->w-width)/2,y,width,height};
        if (shadow) {
            SDL_SetSurfaceColorMod(surface,0,0,0);
            SDL_SetSurfaceAlphaMod(surface,uint8_t(alpha*.63f));
            ++target.x; target.y+=2;
            SDL_BlitSurfaceScaled(surface, nullptr, canvas, &target, SDL_SCALEMODE_NEAREST);
            --target.x; target.y-=2;
            SDL_SetSurfaceColorMod(surface,255,255,255);
        }
        SDL_SetSurfaceAlphaMod(surface,alpha);
        SDL_BlitSurfaceScaled(surface, nullptr, canvas, &target, SDL_SCALEMODE_NEAREST);
    };
    blit(_locationLabel,top,false);
    blit(_locationTitle,top+28,true);
    const int y=top+94;
    DrawLine(canvas,Common::Line(int(canvas->w*.3),y,int(canvas->w*.48),y),128,175,183,alpha,_virtualUiPass);
    DrawLine(canvas,Common::Line(int(canvas->w*.52),y,int(canvas->w*.7),y),128,175,183,alpha,_virtualUiPass);
}

int GFXEngine::MeasureScreenTextWidth(const std::string &text) const
{
    int width = 0;
    int height = 0;

    if ( _font.ttfFont && TTF_GetStringSize(_font.ttfFont, text.c_str(), 0, &width, &height) )
        return width;

    return 0;
}

void GFXEngine::initPolyEngine()
{
    _states = GfxStates();
    _states.LinearFilter = (_filter != 0);

    SetRenderStates(1);
}

int GFXEngine::LoadFontByDescr(const std::string &fontname)
{
    std::vector<std::string> splt = Stok::Split(fontname, ",");

    std::string facename;
    std::string s_height;

    if (splt.size() > 0)
        facename = splt[0];

    if (splt.size() > 1)
        s_height = splt[1];

    int height;
    if ( !facename.empty() && !s_height.empty() )
    {
        height = std::stoi(s_height);
    }
    else
    {
        height = 12;
        facename = "MS Sans Serif";
    }

    if ( _font.ttfFont )
    {
        TTF_CloseFont(_font.ttfFont);
        _font.ttfFont = nullptr;
    }

    _font.height = height;
    _font.ttfFont = System::LoadFont(facename, height);

    if ( _font.ttfFont )
    {
        if (!_solidFont)
            TTF_SetFontHinting(_font.ttfFont, TTF_HINTING_LIGHT);
        else
            TTF_SetFontHinting(_font.ttfFont, TTF_HINTING_MONO);

        return 1;
    }

    printf("Can't load font\n");

    return 0;
}

size_t GFXEngine::windd_func0(IDVList &stak)
{
    int txt16bit_def = read_yes_no_status("env/txt16bit.def", 1);
    int drawprim_def = read_yes_no_status("env/drawprim.def", 0);
    _export_window_mode = System::IniConf::GfxExportWindowMode.Get<bool>();     // gfx.export_window_mode

    switch(System::IniConf::GfxBlending.Get<int>())
    {
        case 0:
        {
            can_srcblend = 1;
            can_destblend = 0;
            can_stippling = 0;
        }
        break;

        default:
        case 1:
        {
            can_srcblend = 1;
            can_destblend = 1;
            can_stippling = 0;
        }
        break;

        case 2:
        {
            can_srcblend = 0;
            can_destblend = 0;
            can_stippling = 1;
        }
        break;
    }

    SetResVariables( Common::Point(stak.Get<int32_t>(ATT_WIDTH, DEFAULT_WIDTH), stak.Get<int32_t>(ATT_HEIGHT, DEFAULT_HEIGHT)) );

    _forcesoftcursor = 0;
    _disable_lowres = System::IniConf::GfxDisableLowres.Get<bool>();
    _txt16bit = txt16bit_def;
    _use_simple_d3d = drawprim_def;

    _solidFont = System::IniConf::GfxSolidFont.Get<bool>();

    // 0 off, 1 on, 2 adaptive (mailbox when the display offers it).
    GPU::SetVSync(System::IniConf::GfxVsync.Get<int>());

    System::Frames.SetFrameRateLimit(System::NormalizeFrameRateLimit(System::IniConf::GfxMaxFps.Get<int32_t>()));

    LoadFontByDescr("MS Sans Serif,12,400,0");

    return 1;
}

bool GFXEngine::SetResVariables(Common::Point res)
{
    _resolution = res;   //stak.Get<int32_t>(ATT_WIDTH, 0);

    _clip = _resolution - Common::Point(1, 1);

    _field_54c = _resolution.x / 2;
    _field_550 = _resolution.y / 2;

    _field_554 = _resolution.x / 2;
    _field_558 = _resolution.y / 2;

    return true;
}

size_t GFXEngine::func0(IDVList &stak)
{
    System::IniConf::ReadFromNucleusIni();

    if ( !windd_func0(stak) )
        return 0;

    _dither = System::IniConf::GfxDither.Get<bool>();
    _filter = System::IniConf::GfxFilter.Get<bool>();
    _antialias = System::IniConf::GfxAntialias.Get<bool>();
    _zbuf_when_tracy = System::IniConf::GfxZbufWhenTracy.Get<bool>();
    _colorkey = System::IniConf::GfxColorkey.Get<bool>();

    if ( can_srcblend )
        _alpha = 192;
    else
        _alpha = 128;

    ApplyResolution();

    return 1;
}

void GFXEngine::ApplyResolution()
{
    if ( (float)_resolution.x / (float)_resolution.y >= 1.4 )
    {
        int half = (_resolution.x + _resolution.y) / 2;
        _corrW = (float)half * 1.1429 / (float)_resolution.x;
        _corrH = (float)half * 0.85715 / (float)_resolution.y;
        _corrIW = 1.0 / _corrW;
        _corrIH = 1.0 / _corrH;
    }
    else //No correction
    {
        _corrIW = _corrW = 1.0;
        _corrIH = _corrH = 1.0;
    }

    initPolyEngine();
}

size_t GFXEngine::raster_func198(const Common::FLine &arg)
{
    float tX = _field_554 - 1.0;
    float tY = _field_558 - 1.0;

    int y1 = (arg.y1 + 1.0) * tY;
    int y2 = (arg.y2 + 1.0) * tY;
    int x1 = (arg.x1 + 1.0) * tX;
    int x2 = (arg.x2 + 1.0) * tX;

    DrawLine(Screen(),
                      Common::Line(x1, y1, x2, y2),
                      _field_4.r,
                      _field_4.g,
                      _field_4.b,
                      _field_4.a,
                      _virtualUiPass);
    return 1;
}

size_t GFXEngine::raster_func199(const Common::Line &arg)
{
    DrawLine(Screen(),
                      Common::Line(_field_54c + arg.x1, _field_550 + arg.y1,
                                   _field_54c + arg.x2, _field_550 + arg.y2),
                      _field_4.r,
                      _field_4.g,
                      _field_4.b,
                      _field_4.a,
                      _virtualUiPass );

    return 1;
}

void GFXEngine::sub_420EDC(Common::Line line, uint8_t r, uint8_t g, uint8_t b, uint8_t alpha)
{
    if ( line.ClipBy(_clip) )
    {
        Common::Line tmp2 = line;

        if ( _inverseClip.IsEmpty() || !tmp2.ClipBy(_inverseClip) )
        {
            DrawLine(Screen(), line, r, g, b, alpha, _virtualUiPass);
        }
        else
        {
            if ( tmp2.P2() != line.P2() )
            {
                if ( tmp2.P1() != line.P1() )
                {
                    DrawLine(Screen(), Common::Line(line.P1(), tmp2.P1()), r, g, b, alpha, _virtualUiPass);
                    DrawLine(Screen(), Common::Line(tmp2.P2(), line.P2()), r, g, b, alpha, _virtualUiPass);
                }
                else
                {
                    DrawLine(Screen(), Common::Line(tmp2.P2(), line.P2()), r, g, b, alpha, _virtualUiPass);
                }
            }
            else
            {
                DrawLine(Screen(), Common::Line(line.P1(), tmp2.P1()), r, g, b, alpha, _virtualUiPass);
            }
        }
    }
}

size_t GFXEngine::raster_func200(const Common::FLine &arg)
{
    float tX = _field_554 - 1.0;
    float tY = _field_558 - 1.0;

    sub_420EDC (Common::Line( (arg.x1 + 1.0) * tX
                            , (arg.y1 + 1.0) * tY
                            , (arg.x2 + 1.0) * tX
                            , (arg.y2 + 1.0) * tY),
                        _field_4.r,
                        _field_4.g,
                        _field_4.b,
                        _field_4.a);

    return 1;
}

size_t GFXEngine::raster_func201(const Common::Line &l)
{
    sub_420EDC( Common::Line( _field_54c + l.x1
                            , _field_550 + l.y1
                            , _field_54c + l.x2
                            , _field_550 + l.y2),
                        _field_4.r,
                        _field_4.g,
                        _field_4.b,
                        _field_4.a );

    return 1;
}

size_t GFXEngine::raster_func202(rstr_arg204 *arg)
{
    Common::Rect r1;
    r1.left   = (arg->float4.left   + 1.0) * (arg->pbitm->width / 2);
    r1.top    = (arg->float4.top    + 1.0) * (arg->pbitm->height / 2);
    r1.right  = (arg->float4.right  + 1.0) * (arg->pbitm->width / 2);
    r1.bottom = (arg->float4.bottom + 1.0) * (arg->pbitm->height / 2);

    Common::Rect r2;
    r2.left   = _field_554 * (arg->float14.left   + 1.0);
    r2.top    = _field_558 * (arg->float14.top    + 1.0);
    r2.right  = _field_554 * (arg->float14.right  + 1.0);
    r2.bottom = _field_558 * (arg->float14.bottom + 1.0);

    SDL_Rect src = r1;
    SDL_Rect dst = r2;

    SDL_BlitSurfaceScaled(arg->pbitm->swTex, &src, Screen(), &dst, SDL_SCALEMODE_NEAREST);

    return 1;
}

size_t GFXEngine::BlitPixelRect(ResBitmap *pbitm, Common::Rect r1, Common::Rect r2, uint8_t opacity)
{
    if ( !pbitm || !pbitm->swTex || r1.IsEmpty() || r2.IsEmpty() )
        return 0;

    if ( _clip.IsIntersects(r2) )
    {
        if ( r2.left < _clip.left )
        {
            r1.left += (_clip.left - r2.left) * r1.Width() / r2.Width();
            r2.left = _clip.left;
        }

        if ( r2.right > _clip.right )
        {
            r1.right += (_clip.right - r2.right) * r1.Width() / r2.Width();
            r2.right = _clip.right;
        }

        if ( r2.top < _clip.top )
        {
            r1.top += (_clip.top - r2.top) * r1.Height() / r2.Height();
            r2.top = _clip.top;
        }

        if ( r2.bottom > _clip.bottom )
        {
            r1.bottom += (_clip.bottom - r2.bottom) * r1.Height() / r2.Height();
            r2.bottom = _clip.bottom;
        }

        SDL_Rect src = r1;
        SDL_Rect dst = r2;
        if (opacity == 255)
        {
            SDL_BlitSurfaceScaled(pbitm->swTex, &src, Screen(), &dst, SDL_SCALEMODE_NEAREST);
            return 1;
        }

        uint8_t oldOpacity = 255;
        SDL_BlendMode oldBlendMode = SDL_BLENDMODE_NONE;
        SDL_GetSurfaceAlphaMod(pbitm->swTex, &oldOpacity);
        SDL_GetSurfaceBlendMode(pbitm->swTex, &oldBlendMode);
        SDL_SetSurfaceAlphaMod(pbitm->swTex, opacity);
        SDL_SetSurfaceBlendMode(pbitm->swTex, SDL_BLENDMODE_BLEND);
        SDL_BlitSurfaceScaled(pbitm->swTex, &src, Screen(), &dst, SDL_SCALEMODE_NEAREST);
        SDL_SetSurfaceAlphaMod(pbitm->swTex, oldOpacity);
        SDL_SetSurfaceBlendMode(pbitm->swTex, oldBlendMode);
    }

    return 1;
}

size_t GFXEngine::raster_func204(rstr_arg204 *arg)
{
    Common::Rect r1;
    r1.left   = (arg->float4.left   + 1.0) * (arg->pbitm->width / 2);
    r1.top    = (arg->float4.top    + 1.0) * (arg->pbitm->height / 2);
    r1.right  = (arg->float4.right  + 1.0) * (arg->pbitm->width / 2);
    r1.bottom = (arg->float4.bottom + 1.0) * (arg->pbitm->height / 2);

    Common::Rect r2;
    r2.left   = _field_554 * (arg->float14.left   + 1.0);
    r2.top    = _field_558 * (arg->float14.top    + 1.0);
    r2.right  = _field_554 * (arg->float14.right  + 1.0);
    r2.bottom = _field_558 * (arg->float14.bottom + 1.0);

    return BlitPixelRect(arg->pbitm, r1, r2, arg->opacity);
}

// Copies the render states the standard shader reads into its uniforms. Pipeline
// states (blend, depth, colour writes) are taken by each draw from _states.
void GFXEngine::SetRenderStates(int setAll)
{
    const GfxStates &s = (setAll < 2) ? _states : _lastStates;

    _stdParams.Textured = s.Tex ? 1 : 0;
    _stdParams.Flat = s.Shaded ? 0 : 1;
    _stdParams.ATest = s.AlphaTest ? 1 : 0;

    if (s.Fog)
    {
        _stdParams.Fog = 1.0;
        _stdParams.FogStart = s.FogStart;
        _stdParams.FogLength = s.FogLength;
        _stdParams.FogStrength = s.FogStrength;
        _stdParams.FogColor[0] = s.FogColor.r;
        _stdParams.FogColor[1] = s.FogColor.g;
        _stdParams.FogColor[2] = s.FogColor.b;
        _stdParams.FogColor[3] = 1.0;
    }
    else
        _stdParams.Fog = 0.0;

    if (s.AFog)
    {
        _stdParams.AFog = (float)s.AFog;
        _stdParams.AFogStart = s.AFogStart;
        _stdParams.AFogLength = s.AFogLength;
        _stdParams.AFogStrength = s.AFogStrength;
        _stdParams.AtmosphereColor[0] = s.AFogColor.r;
        _stdParams.AtmosphereColor[1] = s.AFogColor.g;
        _stdParams.AtmosphereColor[2] = s.AFogColor.b;
        _stdParams.AtmosphereColor[3] = 1.0;
    }
    else
        _stdParams.AFog = 0.0;

    if (setAll < 2)
        _lastStates = _states;
}

GPU::DrawState GFXEngine::StdDrawState(GPU::Layout layout) const
{
    GPU::DrawState state;
    state.program = _states.Prog;
    state.layout = layout;
    state.blend = _states.AlphaBlend;
    state.src = _states.SrcBlend;
    state.dst = _states.DstBlend;
    state.depthTest = _states.DepthTest;
    state.depthWrite = _states.Zwrite;
    state.colorWrite = _colorWrite;
    return state;
}

// Screen effects of the world (screenfx.h): sizes and strengths, tuned by eye.
namespace
{

}

static bool IsFactionAccentTextSource(uint8_t r, uint8_t g, uint8_t b)
{
    // The original gameplay/menu accent text is cyan/azure. Remap only that
    // chromatic family; authored white, grey and other semantic colours remain
    // untouched.
    return g >= 80 && b >= 80 &&
           g >= r + 18 && b >= r + 18 &&
           std::abs((int)g - (int)b) <= 96;
}

void GFXEngine::ProcessDrawSeq(const CmdStream &drawSeq, const CmdIncludes *includes,
                               const SDL_Color *uiAccent)
{
    struct CmdStkEntr
    {
        const CmdStream &seq;
        const int32_t pos;
    };

    int v11;

    int bytesPerColor = SDL_BYTESPERPIXEL(Screen()->format);

    int32_t curPos = 0;
    const CmdStream *curStream = &drawSeq;

    int w_pixels = Screen()->pitch / bytesPerColor;
    TileMap *tile = nullptr;
    uint8_t tileId = 0;
    uint8_t opacity = 255;

    int x_out = 0;
    int y_out = 0;

    int x_out_txt = 0;
    int y_out_txt = 0;
    int txt_flag = 0;

    int y_pos_line = 0;
    int x_pos_line = 0;

    const Common::Point drawResolution = _virtualUiPass ? _virtualUiResolution : _resolution;
    int halfWidth = drawResolution.x / 2;
    int halfHeight = drawResolution.y / 2;

    int line_width = 0;
    int line_height = 0;

    //if v11 = 0 - clone first column of tile  (count = line_width)
    //if v11 = 1 - normal copy of tile
    v11 = 1;

    int x_off = 0;
    int y_off = 0;

    std::stack<CmdStkEntr> Stack;

    while ( 1 )
    {
        uint32_t v13 = FontUA::get_u8(*curStream, &curPos);
        // Opcode 25 carries a wide glyph without changing legacy byte commands.
        if (!v13 && curPos < (int32_t)curStream->size() && (*curStream)[curPos] == 25)
        {
            ++curPos;
            v13 = (uint32_t)FontUA::get_u16(*curStream, &curPos) << 16;
            v13 |= FontUA::get_u16(*curStream, &curPos);
        }

        if ( v13 )
        {
            const Common::PointRect &chrr = tile->Glyph(v13);

            int cpy_width;

            if ( line_width )
                cpy_width = line_width - x_off;
            else
                cpy_width = chrr.w - x_off;

            int cpy_height = line_height - y_off;

            Common::Rect dstR(x_out, y_out, x_out + cpy_width, y_out + cpy_height);

            Common::Rect srcR;
            srcR.left = chrr.x + x_off;
            srcR.top = chrr.y + y_off;
            srcR.bottom = chrr.y + y_off + cpy_height;

            if (v11)
                srcR.right = chrr.x + x_off + cpy_width;
            else
                srcR.right = chrr.x + x_off + 1;

            SDL_Surface *source = tile->Page(v13);
            // TYPE_NS also contains unit icons and health bars. Only its frame
            // glyphs belong to the UI theme; the other symbols keep their colours.
            const bool squadFrameGlyph = tileId == 28 &&
                (v13 == '?' || v13 == '$' || v13 == '%' || v13 == '&' ||
                 v13 == '/' || v13 == '=' || v13 == '{' || v13 == '}');
            // Accent surfaces are built from the main page only.
            if (uiAccent && source == tile->img->GetSwTex() && (IsUiAccentTileset(tileId) || squadFrameGlyph))
                source = GetUiAccentSurface(source, *uiAccent, tileId);
            if (opacity == 255)
                DrawFill(source, srcR, Screen(), dstR);
            else
                DrawFillAlpha(source, srcR, Screen(), dstR, opacity);

            line_width = 0;
            x_off = 0;
            x_out += cpy_width;
            v11 = 1;
        }
        else // 0
        {
            int opcode = FontUA::get_u8(*curStream, &curPos);

            switch ( opcode )
            {
            case 0: // End

                if (Stack.empty())
                {
                    DrawScreenText();
                    return;
                }

                curPos = Stack.top().pos;
                curStream = &Stack.top().seq;

                Stack.pop();
                break;

            case 1: // x pos from center
                x_out = halfWidth + FontUA::get_s16(*curStream, &curPos);
                x_pos_line = x_out;

                y_pos_line = y_out;
                y_off = 0;

                line_height = tile->h;
                break;

            case 2: // y pos from center
                y_out = halfHeight + FontUA::get_s16(*curStream, &curPos);
                x_pos_line = x_out;

                y_pos_line = y_out;
                y_off = 0;

                line_height = tile->h;
                break;

            case 3: //xpos
                x_out = FontUA::get_s16(*curStream, &curPos);
                if ( x_out < 0 )
                    x_out += w_pixels;

                x_pos_line = x_out;
                y_pos_line = y_out;

                line_height = tile->h;
                y_off = 0;
                break;

            case 4: //ypos
                y_out = FontUA::get_s16(*curStream, &curPos);
                if ( y_out < 0 )
                    y_out += drawResolution.y;

                x_pos_line = x_out;
                y_pos_line = y_out;

                line_height = tile->h;
                y_off = 0;
                break;

            case 5: //add to x pos
                x_out += FontUA::get_s16(*curStream, &curPos);
                break;

            case 6: //add to y pos
                y_out += FontUA::get_s16(*curStream, &curPos);
                break;

            case 7: //next line
                y_out = (line_height - y_off) + y_pos_line;
                y_pos_line = y_out;
                x_out = x_pos_line;

                y_off = 0;
                line_height = tile->h;
                break;

            case 8: // Select tileset
                tileId = FontUA::get_u8(*curStream, &curPos);
                tile = _tiles[tileId];
                break;

            case 9: // Include another cmdlist source
            {
                int azaza = FontUA::get_u8(*curStream, &curPos);
                Stack.push( {*curStream, curPos} );
                curPos = 0;
                curStream = includes->at(azaza);
            }
            break;

            case 10:
                line_width = FontUA::get_u8(*curStream, &curPos);

                v11 = 0;
                x_off = 0;

                break;

            case 11:

                line_width = FontUA::get_u8(*curStream, &curPos);

                v11 = 0;
                x_off = 0;

                line_width -= (x_out - x_pos_line);
                break;

            case 12: // Set x offset
                x_off = FontUA::get_u8(*curStream, &curPos);
                break;

            case 13: // Set x width
                line_width = FontUA::get_u8(*curStream, &curPos);
                break;

            case 14: // Set y offset
                y_off = FontUA::get_u8(*curStream, &curPos);
                break;

            case 15: // Set y height
                line_height = FontUA::get_u8(*curStream, &curPos);
                break;

            case 16: // Full reset tileset
                tileId = FontUA::get_u8(*curStream, &curPos);
                tile = _tiles[tileId];
                line_height = tile->h;
                y_off = 0;
                break;

            case 17:
                line_width = FontUA::get_s16(*curStream, &curPos);
                v11 = 0;
                x_off = 0;
                line_width -= (x_out - x_pos_line);
                break;

            case 18: // Add text
            {
                int block_width = FontUA::get_s16(*curStream, &curPos);
                int flag = txt_flag | FontUA::get_u16(*curStream, &curPos);

                int32_t sz = FontUA::get_u16(*curStream, &curPos);

                std::string txt;
                txt.assign((const char *)(curStream->data()) + curPos, sz);

                curPos += sz + 1;
                AddScreenText(txt, x_out_txt, y_out_txt, block_width, tile->h, flag);
            }
            break;

            case 19: // Copy current x/y pos for text output
                x_out_txt = x_out;
                y_out_txt = y_out;
                break;

            case 20: // Add txtout flag
                txt_flag |= FontUA::get_u16(*curStream, &curPos);
                break;

            case 21: // Delete txtout flag
                txt_flag &= ~(FontUA::get_u16(*curStream, &curPos));
                break;

            case 22: // set colour for font, with selective faction accent
            {
                int r = FontUA::get_u16(*curStream, &curPos);
                int g = FontUA::get_u16(*curStream, &curPos);
                int b = FontUA::get_u16(*curStream, &curPos);

                if ( uiAccent && IsFactionAccentTextSource((uint8_t)r,
                                                           (uint8_t)g,
                                                           (uint8_t)b) )
                {
                    r = uiAccent->r;
                    g = uiAccent->g;
                    b = uiAccent->b;
                }

                AddScreenText("", r, g, b, 0, 0x20);
            }
            break;

            case 24: // set tile opacity
                opacity = FontUA::get_u16(*curStream, &curPos);
                break;
            }
        }
    }
}

void GFXEngine::raster_func210(const Common::FRect &arg)
{
    _clip = Common::Rect(   (arg.left + 1.0) * (_field_554 + -1.0),
                            (arg.top + 1.0) * (_field_558 + -1.0),
                            (arg.right + 1.0) * (_field_554 + -1.0),
                            (arg.bottom + 1.0) * (_field_558 + -1.0) );
    }

void GFXEngine::raster_func211(const Common::Rect &arg)
{
    _clip = Common::Rect(   _field_54c + arg.left,
                            _field_550 + arg.top,
                            _field_54c + arg.right,
                            _field_550 + arg.bottom );
}

void GFXEngine::BeginScene()
{
    SetRenderStates(2);

    SetProjectionMatrix( _frustum );
    SetModelViewMatrix( mat4x4f() );

    _sceneBeginned = 1;
}

// Draw transparent
void GFXEngine::EndScene()
{
    _sceneBeginned = 0;

    _renderSkyBoxList.clear();
    _renderSolidList.clear();
    _renderZeroTracyList.clear();
    _renderLumaTracyList.clear();
    _renderDecalList.clear();
    _frameLightCount = 0;
    _frameEffects = TFrameEffects();

    _renderNodesCache.Rewind();
}

size_t GFXEngine::raster_func217(SDL_Color color)
{
    _field_4 = color;

    return 0;
}

void GFXEngine::raster_func218(rstr_218_arg *arg)
{
    Common::Rect sRect( (arg->rect1.left + 1.0) * (arg->bitm_intern->width / 2),
                        (arg->rect1.top + 1.0) * (arg->bitm_intern->height / 2),
                        (arg->rect1.right + 1.0) * (arg->bitm_intern->width / 2),
                        (arg->rect1.bottom + 1.0) * (arg->bitm_intern->height / 2) );

    Common::Rect dRect( (arg->rect2.left + 1.0) * _field_554,
                        (arg->rect2.top + 1.0) * _field_558,
                        (arg->rect2.right + 1.0) * _field_554,
                        (arg->rect2.bottom + 1.0) * _field_558 );

    BlitScaleMasked(arg->bitm_intern->swTex, sRect, arg->bitm_intern2->swTex, arg->flg, Screen(), dRect);
}

void GFXEngine::raster_func221(const Common::Rect &arg)
{
    _inverseClip.left = _field_54c + arg.left;
    _inverseClip.top = _field_550 + arg.top;
    _inverseClip.right = _field_54c + arg.right;
    _inverseClip.bottom = _field_550 + arg.bottom;
}

// Which graphics chip really got the window. On a machine with two of them SDL_GPU
// picks the dedicated Vulkan device (and main.cpp exports the driver hints), but a
// system setting can still override that, so say plainly what is in use: a slow
// chip explains far more frame drops than any game setting. Written on the first
// frame because the log files are emptied while the graphics are starting.
void GFXEngine::ReportGraphicsChip()
{
    if ( _graphicsChipReported )
        return;
    _graphicsChipReported = true;

    ReadGraphicsChip();
    ypa_log_out("Graphics chip in use: %s (%s)\n", _gpuRenderer.c_str(), _gpuApi.c_str());

    const bool integrated = _gpuIntegrated;

    if ( integrated )
    {
#ifdef _WIN32
        ypa_log_out("WARNING: this looks like a built-in graphics chip, which is much slower "
                    "than a graphics card.\n"
                    "         If this computer has one, choose it for OpenNeoUA.exe in "
                    "Settings, System, Display, Graphics, and pick High performance.\n");
#else
        // Both commands also choose the Vulkan device on Linux.
        ypa_log_out("WARNING: this looks like a built-in graphics chip, which is much slower "
                    "than a graphics card.\n"
                    "         If this computer has one, start the game with DRI_PRIME=1 "
                    "(AMD or Intel card) or with prime-run (NVIDIA card).\n");
#endif
    }
}

// Reads the device names once and decides whether the chip is built into the processor.
void GFXEngine::ReadGraphicsChip()
{
    if ( _graphicsChipRead )
        return;
    _graphicsChipRead = true;

    _gpuRenderer = GPU::DeviceName();
    _gpuApi = GPU::DriverName();

    std::string name = _gpuRenderer;
    for (char &letter : name)
        letter = (char)std::tolower((unsigned char)letter);

    // Intel Arc is a real graphics card: do not confuse it with an Intel chip
    // built into the processor.
    _gpuIntegrated =
        (name.find("arc") == std::string::npos) &&
        (name.find("intel") != std::string::npos ||
         name.find("uhd graphics") != std::string::npos ||
         name.find("hd graphics") != std::string::npos ||
         name.find("iris") != std::string::npos ||
         name.find("radeon(tm) graphics") != std::string::npos ||
         name.find("vega") != std::string::npos ||
         name.find("llvmpipe") != std::string::npos ||
         name.find("softpipe") != std::string::npos ||
         name.find("microsoft basic") != std::string::npos);
}

void GFXEngine::BeginFrame()
{
    ReportGraphicsChip();

    setViewZoom(1.0f);
    SDL_FillSurfaceRect(Screen(), nullptr, SDL_MapSurfaceRGBA(Screen(), 0, 0, 0, 0) );

    Common::Point scrSz = System::GetResolution();

    if (_colorEffects)
    {
        // The window is cleared, then the 3D scene goes to its own target.
        GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
        GPU::Clear(true, true);
        CreateSceneTargets(scrSz);
        GPU::SetTarget(_sceneTex, _sceneDepth);
    }
    else
        GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);

    GPU::SetViewport(0, 0, scrSz.x, scrSz.y);
    GPU::Clear(true, true);

    _states.Prog = _stdShaderProg;
    SetRenderStates(0);
}

void GFXEngine::EndFrame()
{
    // The optional atmospheric pass must process the 3D scene only. When it is
    // active, resolve the scene FBO before composing the software/HW UI even
    // with the legacy gfx.color_effects = 1 ordering. With the feature absent
    // or disabled, the original ordering remains byte-for-byte equivalent.
    const bool drawWorldBeforeUi = (_colorEffects > 1) || _atmosphereActive;

    if (_vhsFilterActive)
    {
        if (drawWorldBeforeUi)
        {
            GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
            DrawFBO();
        }

        Gui::Root::Instance.Draw(Screen());
        DrawScreenSurface();
        DrawVirtualUISurface();
        Gui::Root::Instance.HwCompose();

        if (_colorEffects == 1 && !_atmosphereActive)
        {
            GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
            DrawFBO();
        }

        Common::Point scrSz = System::GetResolution();
        if (EnsureVhsFilterTexture(scrSz))
        {
            // The finished frame is copied, processed at the VHS size, then blended back.
            GPU::CopyTexture(GPU::BACKBUFFER, _vhsCopyTex);

            GPU::SetTarget(_vhsOutTex, 0);
            GPU::SetViewport(0, 0, _vhsOutTexSize.x, _vhsOutTexSize.y);
            GPU::Clear(true, false);
            DrawVhsEffect();

            GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
            GPU::SetViewport(0, 0, scrSz.x, scrSz.y);
            GPU::Clear(true, false);
            DrawVhsFilter();
        }

        GPU::Present();
        return;
    }
    else if (drawWorldBeforeUi)
    {
        GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
        DrawFBO();
    }

    Gui::Root::Instance.Draw(Screen());
    DrawScreenSurface();
    DrawVirtualUISurface();
    Gui::Root::Instance.HwCompose();

    if (_colorEffects == 1 && !_vhsFilterActive && !_atmosphereActive)
    {
        GPU::SetTarget(GPU::BACKBUFFER, GPU::BACKBUFFER_DEPTH);
        DrawFBO();
    }

    GPU::Present();
}

void GFXEngine::SetColorEffectsPowers(const std::vector<ColorFx> &arg)
{
    if (arg.empty())
    {
        _normClr = vec3d(1.0, 1.0, 1.0);
        _invClr = vec3d(0.0, 0.0, 0.0);
        return;
    }

    _normClr = vec3d(0.0, 0.0, 0.0);
    _invClr = vec3d(0.0, 0.0, 0.0);
    bool applied = false;

    for (ColorFx fx : arg)
    {
        vec3d color;
        bool inverse = false;

        if (fx.Id >= 0 && fx.Id < (int)_clrEff.size())
        {
            color = _clrEff.at(fx.Id);
            inverse = (fx.Id == 4 || fx.Id == 5 || fx.Id == 7);
        }
        else if (fx.Id >= 8 && fx.Id < (int)_customClrEff.size() &&
                 _customClrEffDefined.at(fx.Id))
        {
            color = _customClrEff.at(fx.Id);
        }
        else
        {
            continue;
        }

        applied = true;
        if (inverse)
            _invClr += color * fx.Pwr;
        else
            _normClr += color * fx.Pwr;
    }

    // An undefined custom slot is a safe no-op, not a black-screen effect.
    if (!applied)
        _normClr = vec3d(1.0, 1.0, 1.0);
}

void GFXEngine::LoadCustomColorEffectsFromConfig()
{
    _customClrEff.fill(vec3d());
    _customClrEffDefined.fill(false);

    Common::Ini::Key *keys[] =
    {
        &System::IniConf::GfxColorEff8,
        &System::IniConf::GfxColorEff9,
        &System::IniConf::GfxColorEff10,
        &System::IniConf::GfxColorEff11,
        &System::IniConf::GfxColorEff12,
        &System::IniConf::GfxColorEff13,
        &System::IniConf::GfxColorEff14,
        &System::IniConf::GfxColorEff15,
        &System::IniConf::GfxColorEff16
    };

    for (int i = 0; i < 9; ++i)
    {
        const int slot = 8 + i;
        const std::string value = keys[i]->Get<std::string>();
        if (value.empty())
            continue;

        vec3d color;
        if (!ParseColorEffectRgb(value, &color))
        {
            ypa_log_out("WARNING: invalid custom palette color [gfx.color_eff[%d]=%s]; expected R_G_B with each component in 0..255. Slot disabled.\n",
                        slot, value.c_str());
            continue;
        }

        _customClrEff.at(slot) = color;
        _customClrEffDefined.at(slot) = true;
    }
}

bool GFXEngine::AllocTexture(ResBitmap *bitm)
{
    if (!bitm->swTex || bitm->hwTex)
        return true;

    SDL_Surface *source = bitm->swTex;
    SDL_Surface *converted = nullptr;
    if (source->format != _pixfmt->format)
    {
        converted = ConvertSDLSurface(source, _pixfmt->format);
        if (!converted)
            return false;
        source = converted;
    }

    // Mipmaps always made: only world meshes sample them, with gfx.mipmaps (RenderingMesh).
    bitm->hwTex = GPU::CreateTexture(source->w, source->h, _texFormat, GPU::USAGE_SAMPLED | GPU::USAGE_MIPMAPS);
    if (bitm->hwTex)
    {
        SDL_LockSurface(source);
        GPU::UploadTexture(bitm->hwTex, source->pixels, source->pitch);
        SDL_UnlockSurface(source);
    }

    if (converted)
        SDL_DestroySurface(converted);
    return bitm->hwTex != 0;
}

void GFXEngine::FreeTexture(ResBitmap *bitm)
{
    if ( !bitm->hwTex )
        return;

    // Ids are reused: forget the cached binding of the old texture.
    if ( _states.Tex == bitm->hwTex )
        _states.Tex = 0;
    if ( _lastStates.Tex == bitm->hwTex )
        _lastStates.Tex = 0;

    GPU::DestroyTexture(bitm->hwTex);
    bitm->hwTex = 0;
}

void GFXEngine::display_func271(IDVPair *stak)
{

}

void GFXEngine::win3d_func274__sub0(FSMgr::FileHandle *fil)
{
    int bf_w = 0, bf_h = 0;

    uint8_t *buf = MakeScreenCopy(&bf_w, &bf_h);

    if (buf && bf_w && bf_h)
    {
        fil->printf("P6\n#YPA screenshot\n%d %d\n255\n", bf_w, bf_h);

        int lwidth = 3 * bf_w;

        for (int j = 0; j < bf_h; j++)
        {
            uint8_t *ln = buf + lwidth * (bf_h - 1 - j);

            for (int i = 0; i < bf_w; i++)
            {
                uint8_t *px = ln + i * 3;

                uint8_t r = px[0];
                uint8_t g = px[1];
                uint8_t b = px[2];

                fil->writeU8(r);
                fil->writeU8(g);
                fil->writeU8(b);
            }
        }

        free(buf);
    }
}

void GFXEngine::SaveScreenshot(const std::string & screenName)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc(fmt::sprintf("%s.ppm", screenName), "wb");
    if ( fil )
    {
        win3d_func274__sub0(fil);
        delete fil;
    }
}

void GFXEngine::windd_func320(IDVPair *)
{
}

void GFXEngine::windd_func321(IDVPair *)
{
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
    return SDL_CreateSurface(width, height, _pixfmt->format);
}

SDL_Surface *GFXEngine::ConvertToScreenFormat(SDL_Surface *src)
{
    return ConvertSDLSurface(src, _pixfmt->format);
}

SDL_Surface * GFXEngine::ConvertSDLSurface(SDL_Surface *src, SDL_PixelFormat fmt)
{
    return SDL_ConvertSurface(src, fmt);
}

}

const Common::PointRect &TileMap::Glyph(uint32_t key) const
{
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

namespace GFX
{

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

uint32_t GFXEngine::CursPix(uint8_t *data, int ofs, int bpp)
{
    switch (bpp)
    {
    case 1:
        return (data[ofs / 8] >> (7 - ofs % 8)) & 1;
    case 2:
        return (data[ofs / 4] >> ((3 - ofs % 4) << 1)) & 3;
    case 4:
        return (data[ofs / 2] >> ((1 - ofs % 2) << 2)) & 15;
    case 8:
        return data[ofs];
    case 16:
        return data[2 * ofs] | data[2 * ofs + 1] << 8;
    case 24:
        return data[3 * ofs] | data[3 * ofs + 1] << 8 | data[ 3 * ofs + 2] << 16;
    case 32:
        return data[4 * ofs] | data[4 * ofs + 1] << 8 | data[4 * ofs + 2] << 16 | data[4 * ofs + 3] << 24;
    }

    return 0;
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
    FSMgr::iFileHandle *fil = uaOpenFileAlloc(
        fmt::sprintf(retro ? "Res/Cursors/Retro/%s.cur" : "Res/Cursors/Classic/%s.cur", name), "rb");
    if (!fil && !retro)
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

    UA_PALETTE pal;

    if (!fil)
        return nullptr;

    fil->readU16L();
    if (fil->readU16L() != 2)
    {
        delete fil;
        return nullptr;
    }

    fil->readU16L(); //count

    //Only first entry
    fil->readU8(); //w
    fil->readU8(); //h
    fil->readU8(); //color count
    fil->readU8(); //reserved
    int hotX = fil->readU16L();
    int hotY = fil->readU16L();
    fil->readU32L(); //size
    int off = fil->readU32L();

    //seek to cursor
    fil->seek(off, SEEK_SET);

    //read InfoHeader
    fil->readU32L(); //header size
    int bmpw = fil->readS32L();
    int bmph = fil->readS32L();
    fil->readU16L(); //planes
    int bitcount = fil->readU16L();
    fil->readU32L(); //compression
    fil->readU32L(); //imagesize
    fil->readU32L(); //XpixelsPerM
    fil->readU32L(); //YpixelsPerM
    int clrused = fil->readU32L(); //ColorsUsed
    fil->readU32L(); //ColorsImportant

    // read pallete
    int palcnt = 0;
    if (clrused == 0 || bitcount < 16)
    {
        palcnt = clrused != 0 ? clrused : 1 << bitcount;

        for (int i = 0; i < palcnt; i++)
        {
            pal[i].r = fil->readU8();
            pal[i].g = fil->readU8();
            pal[i].b = fil->readU8();
            fil->readU8(); //reserved
        }
    }

    int width = bmpw;
    int height = abs(bmph)/2;

    int imgsz = height * width * bitcount / 8;
    int mask_size = height * width / 8;

    uint8_t *data = (uint8_t *)malloc(imgsz);
    uint8_t *mask = (uint8_t *)malloc(mask_size);

    fil->read(data, imgsz);
    fil->read(mask, mask_size);

    delete fil;

    SDL_Surface *cursr = SDL_CreateSurface(width, height, SDL_GetPixelFormatForMasks(32, 0xFF, 0xFF00, 0xFF0000, 0xFF000000));

    for (int y = 0; y < height; y++)
    {
        int invY = height - 1 - y;
        uint8_t *row = (uint8_t *)cursr->pixels + y * cursr->pitch;

        for (int x = 0; x < width; x++)
        {
            if (palcnt > 0)
            {
                int idx = CursPix(data, invY * width + x, bitcount);
                int alph = CursPix(mask, invY * width + x, 1);
                row[x * 4 + 0] = pal[ idx ].r;
                row[x * 4 + 1] = pal[ idx ].g;
                row[x * 4 + 2] = pal[ idx ].b;
                row[x * 4 + 3] = (1 - alph) * 255;
            }
            else
            {
                uint32_t clr = CursPix(data, invY * width + x, bitcount);
                int alph = CursPix(mask, invY * width + x, 1);
                row[x * 4 + 0] = clr & 0xFF;
                row[x * 4 + 1] = (clr >> 8) & 0xFF;
                row[x * 4 + 2] = (clr >> 16) & 0xFF;
                row[x * 4 + 3] = (1 - alph) * 255;
            }
        }
    }

    free(data);
    free(mask);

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
    for (std::string mod : customModes)
    {
        std::vector<std::string> vals = Stok::Split(mod, ":-x \t");
        if (vals.size() >= 2)
        {
            SDL_DisplayMode closest;

            GfxMode mode;
            mode.w = std::stoi(vals[0]);
            mode.h = std::stoi(vals[1]);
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
    _sunShadowProg = effectProgram(DecalVertexShaderText(), SunShadowFragmentShaderText(), 3,
                                   "shadows", "gfx.shadow_distance");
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

    GPU::DestroyTexture(screenTex);
    GPU::DestroyTexture(virtualUiTex);
    screenTex = virtualUiTex = 0;

    GPU::DestroyProgram(_stdShaderProg);
    GPU::DestroyProgram(_decalProg);
    GPU::DestroyProgram(_decalRestProg);
    GPU::DestroyTexture(_decalDepthTex);
    GPU::DestroyTexture(_decalRestTex);
    _stdShaderProg = _decalProg = _decalRestProg = 0;
    _decalDepthTex = _decalRestTex = 0;
    _decalDepthTexSize = _decalRestTexSize = Common::Point();

    for (GPU::ProgramId *program : {&_sunShadowProg, &_bloomPrefilterProg,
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
    FSMgr::FileHandle *fil = uaOpenFileAlloc(file, "r");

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
        delete fil;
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

    FSMgr::FileHandle *fil = uaOpenFileAlloc("env/vid.def", "w");
    if ( fil )
    {
        if (picked.windowed)
            fil->printf("%s Windowed\n", picked.name.c_str());
        else
            fil->printf("%s\n", picked.name.c_str());

        delete fil;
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

uint8_t *GFXEngine::MakeScreenCopy(int *ow, int *oh)
{
    Common::Point res = System::GetResolution();

    // power of 2
    res.x &= ~1;
    res.y &= ~1;

    // RGB of the last shown frame, bottom row first.
    std::vector<uint8_t> rgb;
    int w = res.x, h = res.y;
    if (!GPU::ReadLastFrameRGB(&rgb, &w, &h) || w <= 0 || h <= 0)
    {
        *ow = 0;
        *oh = 0;
        return nullptr;
    }

    uint8_t *buf = (uint8_t *)malloc(rgb.size());
    std::memcpy(buf, rgb.data(), rgb.size());
    *ow = w;
    *oh = h;
    return buf;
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
