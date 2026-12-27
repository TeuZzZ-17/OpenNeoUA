// Gui::UA: tile sets, fonts and drawing helpers of the Urban Assault styled widgets.
#include "uacommon.h"
#include "common/utils.h"
#include "game/yw.h"
#include "../system/inivals.h"

namespace Gui
{

std::array<std::unique_ptr<TileMap>, UA::TILESET_MAX> UA::_UATiles;
SDL_Color UA::_UATextColor;
SDL_Color UA::_UAButtonTextColor;
TTF_Font *UA::_UATTF = nullptr;
int UA::_UAFontH = 0;
NC_STACK_ypaworld *UA::yw = nullptr;


void UA::Init()
{
    for (auto &x: _UATiles)
        x.reset();
}

void UA::Deinit()
{
    for (auto &x: _UATiles)
        x.reset();

    if (_UATTF)
    {
        TTF_CloseFont(_UATTF);
        _UATTF = nullptr;
    }
}

void UA::LoadFont(const std::string &fontstr)
{
    auto res = Stok::Split(fontstr, ","); // Fontname, height

    std::string fontname;

    if ( res.size() >= 2 && !res[0].empty() && !res[1].empty() )
    {
        _UAFontH = stoi(res[1]);
        fontname = res[0];
    }
    else
    {
        _UAFontH = 12;
        fontname = "MS Sans Serif";
    }

    if ( _UATTF )
    {
        TTF_CloseFont(_UATTF);
        _UATTF = nullptr;
    }

    _UATTF = System::LoadFont(fontname, _UAFontH);

    if (!_UATTF)
        return;

    if (!System::IniConf::GfxSolidFont.Get<bool>())
        TTF_SetFontHinting(_UATTF, TTF_HINTING_LIGHT);
    else
        TTF_SetFontHinting(_UATTF, TTF_HINTING_MONO);
}

void UA::DrawText(SDL_Surface *srf, const std::string &text, int flag, const SDL_Color &color, const Common::PointRect& area)
{
    if (text.empty())
        return;

    int cx = 0, cy = 0;

    TTF_Font *font = (flag & TXTFLAG_RELWIDTH) ? _UATTF : System::FitFont(_UATTF, text, area.w);
    TTF_GetStringSize(font, text.c_str(), 0, &cx, &cy);

    Common::PointRect pp = area;
    if ( flag & TXTFLAG_RELWIDTH )
        pp.w = cx * pp.w / 100;

    SDL_Rect clipRect = pp;
    clipRect.w += 4;
    clipRect.h += 1;

    if ( flag & TXTFLAG_RIGHTALIGN )
    {
        if ( flag & TXTFLAG_RELWIDTH )
        {
            pp.x -= cx;
            clipRect.x = pp.x;
            clipRect.w = pp.w + 4;
        }
        else
        {
            pp.x += (pp.w - cx);
        }
    }
    else if ( flag & TXTFLAG_CENTER )
    {
        if ( flag & TXTFLAG_RELWIDTH )
        {
            pp.x -= cx / 2;
            clipRect.x = pp.x;
            clipRect.w = pp.w + 4;
        }
        else
        {
            pp.x += (pp.w - cx) / 2;
        }
    }

    SDL_SetSurfaceClipRect(srf, &clipRect);

    int dy = pp.y + ((pp.h - _UAFontH) / 2) - 2;
    dy += (TTF_GetFontHeight(_UATTF) - TTF_GetFontHeight(font)) / 2;
    if ( flag & TXTFLAG_PRESSED )
    {
        dy++;
        pp.x++;
    }

    SDL_Color clr;
    clr.a = 255;
    clr.r = 0;
    clr.g = 0;
    clr.b = 0;

    SDL_Surface *tmp;

    if (System::IniConf::GfxSolidFont.Get<bool>())
    {
        tmp = TTF_RenderText_Solid(font, text.c_str(), 0, clr);
        SDL_SetSurfaceBlendMode(tmp, SDL_BLENDMODE_NONE);
    }
    else
    {
        tmp = TTF_RenderText_Blended(font, text.c_str(), 0, clr);
        SDL_SetSurfaceBlendMode(tmp, SDL_BLENDMODE_BLEND);
    }

    SDL_Rect want;
    want.w = tmp->w;
    want.h = tmp->h;
    want.x = pp.x + 2;
    want.y = dy + 1;

    SDL_BlitSurface(tmp, nullptr, srf, &want);

    clr = color;

    if (System::IniConf::GfxSolidFont.Get<bool>())
    {
        SDL_SetPaletteColors(SDL_GetSurfacePalette(tmp), &clr, 1, 1);
    }
    else
    {
        SDL_DestroySurface(tmp);
        tmp = TTF_RenderText_Blended(font, text.c_str(), 0, clr);
        SDL_SetSurfaceBlendMode(tmp, SDL_BLENDMODE_BLEND);
    }

    want.w = tmp->w;
    want.h = tmp->h;
    want.x = pp.x + 1;
    want.y = dy;

    SDL_BlitSurface(tmp, nullptr, srf, &want);
    SDL_DestroySurface(tmp);


    SDL_SetSurfaceClipRect(srf, nullptr);
}

}