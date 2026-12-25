// GFXEngine text entries, location titles and font loading.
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
void out_yes_no_status(const char *filename, int val)
{
    FSMgr::FileHandlePtr fil = uaOpenFileAlloc(filename, "w");
    if ( fil )
    {
        if ( val )
            fil->puts("yes");
        else
            fil->puts("no");
    }
}

static TTF_Font *FindSmallerScreenFont(ScreenFont &font, const std::string &text,
                                       int availableWidth, int availableHeight)
{
    // Below 6 pt the outlines often collapse. Keep the scaled fallback for
    // cells that cannot hold a complete raster even at this size.
    constexpr int minPointSize = 6;
    for (int size = static_cast<int>(std::ceil(TTF_GetFontSize(font.ttfFont))) - 1;
         size >= minPointSize; --size)
    {
        auto entry = font.smallerFonts.find(size);
        if (entry == font.smallerFonts.end())
        {
            ScreenFont::FontPtr smaller{TTF_CopyFont(font.ttfFont), TTF_CloseFont};
            if (!smaller || !TTF_SetFontSize(smaller.get(), size))
                return nullptr;
            const bool monochrome = TTF_GetFontHinting(font.ttfFont) == TTF_HINTING_MONO;
            TTF_SetFontHinting(smaller.get(), monochrome ? TTF_HINTING_MONO : TTF_HINTING_NORMAL);
            entry = font.smallerFonts.emplace(size, std::move(smaller)).first;
        }

        TTF_Font *candidate = entry->second.get();
        int width = 0, height = 0;
        if (TTF_GetStringSize(candidate, text.c_str(), 0, &width, &height) &&
            width <= availableWidth && height <= availableHeight)
            return candidate;
    }

    return nullptr;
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

                const bool fixedCell = (txt->flag & FontUA::FitText) && !(txt->flag & 8);
                if (fixedCell && (txt->p3 <= 0 || txt->p4 <= 0))
                    return;

                if ( fixedCell || (txt->flag & 0xE) )
                {
                    TTF_GetStringSize(_font.ttfFont, txt->string.c_str(), 0, &cx, &cy);
                }

                int p1 = txt->p1;
                int p2 = txt->p2;
                int p3 = txt->p3;
                int p4 = txt->p4;

                if ( txt->flag & 8 )
                    p3 = cx * p3 / 100;

                const bool fit = fixedCell && cx > p3 - 2;
                const int inset = p3 >= 4 ? 1 : 0;
                const int availableWidth = std::max(1, p3 - inset * 2 - 1);
                const int availableHeight = std::max(1, p4 - 1);
                TTF_Font *drawFont = fit ? FindSmallerScreenFont(_font, txt->string, availableWidth, availableHeight)
                                         : _font.ttfFont;
                if (!drawFont)
                    drawFont = _font.ttfFont;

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
                    tmp = TTF_RenderText_Solid(drawFont, txt->string.c_str(), 0, clr);
                }
                else
                {
                    tmp = TTF_RenderText_Blended(drawFont, txt->string.c_str(), 0, clr);
                }

                if (!tmp)
                    return;

                SDL_SetSurfaceBlendMode(tmp,
                    _solidFont ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);

                SDL_Rect want{p1 + 1, v10, tmp->w, tmp->h};
                const bool needsResampling = fit && (tmp->w > availableWidth || tmp->h > availableHeight);
                if (fit)
                {
                    // Keep the entire glyph run, including its shadow, within the cell.
                    if (needsResampling)
                    {
                        const double scale = std::min(double(availableWidth) / tmp->w,
                                                      double(availableHeight) / tmp->h);
                        want.w = std::max(1, int(tmp->w * scale));
                        want.h = std::max(1, int(tmp->h * scale));
                    }
                    const int space = p3 - want.w;
                    const int offset = (txt->flag & 2) ? std::max(0, space - inset - 1)
                                     : (txt->flag & 4) ? space / 2 : inset;
                    want.x = txt->p1 + offset;
                    want.y = p2 + (p4 - want.h) / 2;
                    clipRect = {txt->p1, p2, p3, p4};
                }

                SDL_SetSurfaceClipRect(Screen(), &clipRect);
                const auto blit = [&](SDL_Rect dest)
                {
                    if (needsResampling)
                        SDL_BlitSurfaceScaled(tmp, nullptr, Screen(), &dest,
                                              _solidFont ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
                    else
                        SDL_BlitSurface(tmp, nullptr, Screen(), &dest);
                };
                SDL_Rect shadow = want;
                shadow.x += !fit || shadow.x + shadow.w < clipRect.x + clipRect.w;
                shadow.y += !fit || shadow.y + shadow.h < clipRect.y + clipRect.h;
                blit(shadow);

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
                    tmp = TTF_RenderText_Blended(drawFont, txt->string.c_str(), 0, clr);
                    if (!tmp)
                    {
                        SDL_SetSurfaceClipRect(Screen(), nullptr);
                        return;
                    }

                    SDL_SetSurfaceBlendMode(tmp, SDL_BLENDMODE_BLEND);
                }

                blit(want);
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
        height = StrToInt32Or(s_height, 12);
    }
    else
    {
        height = 12;
        facename = "MS Sans Serif";
    }

    _font.smallerFonts.clear();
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
}
