// GFXEngine: software 2D drawing: lines, scaled/masked blits and span fills.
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
// Draw line Bresenham's algorithm
void GFXEngine::DrawLine(SDL_Surface *surface, const Common::Line &line, uint8_t cr, uint8_t cg, uint8_t cb, uint8_t alpha, bool preserveSurfaceAlpha)
{
    if ((line.Width() == 0 && line.Height() == 0) ||
         !Common::Rect(surface->w, surface->h).IsIn(line.P1()) ||
         !Common::Rect(surface->w, surface->h).IsIn(line.P2()) )
        return;

    int rilWidth = surface->pitch / SDL_BYTESPERPIXEL(surface->format);

    int xCount = line.Width();
    int yCount = line.Height();

    uint32_t color = SDL_MapSurfaceRGBA(surface, cr, cg, cb, 255);

    // The virtual UI surface is transparent and composited over the 3D world
    // later. Pre-blending a partially transparent line against its cleared
    // black RGB turns the fade into an opaque black silhouette. Preserve the
    // destination alpha here so the final GPU composition performs the
    // actual fade against the world framebuffer.
    auto blendPixel = [&](uint32_t dstPixel) -> uint32_t
    {
        if (!preserveSurfaceAlpha)
        {
            if (alpha == 255)
                return color;

            uint8_t dr, dg, db;
            SDL_GetRGB(dstPixel, SDL_GetPixelFormatDetails(surface->format), SDL_GetSurfacePalette(surface), &dr, &dg, &db);
            return SDL_MapSurfaceRGB(surface,
                (uint8_t)((cr * alpha + dr * (255 - alpha)) / 255),
                (uint8_t)((cg * alpha + dg * (255 - alpha)) / 255),
                (uint8_t)((cb * alpha + db * (255 - alpha)) / 255));
        }

        if (alpha == 0)
            return dstPixel;
        if (alpha == 255)
            return color;

        uint8_t dr, dg, db, da;
        SDL_GetRGBA(dstPixel, SDL_GetPixelFormatDetails(surface->format), SDL_GetSurfacePalette(surface), &dr, &dg, &db, &da);

        const uint32_t invAlpha = 255u - alpha;
        const uint32_t outAlpha = alpha + (da * invAlpha + 127u) / 255u;
        if (outAlpha == 0)
            return SDL_MapSurfaceRGBA(surface, 0, 0, 0, 0);

        const uint32_t denominator = outAlpha * 255u;
        const uint32_t outR = (cr * alpha * 255u + dr * da * invAlpha + denominator / 2u) / denominator;
        const uint32_t outG = (cg * alpha * 255u + dg * da * invAlpha + denominator / 2u) / denominator;
        const uint32_t outB = (cb * alpha * 255u + db * da * invAlpha + denominator / 2u) / denominator;

        return SDL_MapSurfaceRGBA(surface,
                           (uint8_t)outR, (uint8_t)outG, (uint8_t)outB,
                           (uint8_t)outAlpha);
    };

    int stepAdd, stepOdd;
    int steps, subSteps;

    if ( xCount <= yCount )
    {
        if ( line.y2 <= line.y1 )
            stepAdd = -rilWidth;
        else
            stepAdd = rilWidth;

        if ( line.x2 <= line.x1 )
            stepOdd = -1;
        else
            stepOdd = 1;

        steps = yCount;
        subSteps = xCount;
    }
    else
    {
        if ( line.x2 <= line.x1 )
            stepAdd = -1;
        else
            stepAdd = 1;

        if ( line.y2 <= line.y1 )
            stepOdd = -rilWidth;
        else
            stepOdd = rilWidth;

        steps = xCount;
        subSteps = yCount;
    }

    int incr1 = 2 * subSteps;
    int t = 2 * subSteps - steps;
    int incr2 = 2 * (subSteps - steps);

    SDL_LockSurface(surface);

    void *surfPos = (void *) (static_cast<uint8_t *>(surface->pixels)
                    + line.y1 * surface->pitch
                    + line.x1 * SDL_BYTESPERPIXEL(surface->format) );

    switch(SDL_BYTESPERPIXEL(surface->format))
    {
        case 1:
        {
            uint8_t *surf = static_cast<uint8_t *>(surfPos);

            for (int i = 0; i <= steps; i++) // Verify i bound
            {
                if (alpha >= 128)
                    *surf = color;
                if ( t > 0 )
                {
                    t += incr2;
                    surf += stepOdd;
                }
                else
                    t += incr1;

                surf += stepAdd;
            }
        }
        break;

        case 2:
        {
            uint16_t *surf = static_cast<uint16_t *>(surfPos);

            for (int i = 0; i <= steps; i++) // Verify i bound
            {
                *surf = (uint16_t)blendPixel(*surf);
                if ( t > 0 )
                {
                    t += incr2;
                    surf += stepOdd;
                }
                else
                    t += incr1;

                surf += stepAdd;
            }
        }
        break;

        case 4:
        {
            uint32_t *surf = static_cast<uint32_t *>(surfPos);

            for (int i = 0; i <= steps; i++) // Verify i bound
            {
                *surf = blendPixel(*surf);
                if ( t > 0 )
                {
                    t += incr2;
                    surf += stepOdd;
                }
                else
                    t += incr1;

                surf += stepAdd;
            }
        }
        break;

        default:
        break;
    }

    SDL_UnlockSurface(surface);
}

void GFXEngine::BlitScaleMasked(SDL_Surface *src, Common::Rect sRect, SDL_Surface *mask, uint8_t index, SDL_Surface *dst, Common::Rect dRect)
{
    if (SDL_BITSPERPIXEL(mask->format) != 8)
        return;

    if (src->w != mask->w || src->h != mask->h)
        return;

    if (sRect.IsEmpty() || !sRect.IsValid())
        sRect = Common::Rect(src->w, src->h);
    else if (!Common::Rect(src->w, src->h).IsIn(sRect))
        return;

    if (dRect.IsEmpty() || !dRect.IsValid())
        dRect = Common::Rect(dst->w, dst->h);
    else if (!Common::Rect(dst->w, dst->h).IsIn(dRect))
        return;

    // Try fast
    if (src->format == dst->format)
    {
        switch(SDL_BYTESPERPIXEL(src->format))
        {
            case 2:
            {
                SDL_LockSurface(src);
                SDL_LockSurface(mask);
                SDL_LockSurface(dst);

                int32_t dY = (sRect.Height() << 16) / dRect.Height();
                int32_t dX = (sRect.Width()  << 16) / dRect.Width();

                int32_t srcY  = sRect.top << 16;
                for (int y = dRect.top; y < dRect.bottom; y++)
                {
                    uint16_t *dBuf = reinterpret_cast<uint16_t *>(static_cast<uint8_t *>(dst->pixels) + y * dst->pitch) + dRect.left;
                    uint16_t *sBuf = reinterpret_cast<uint16_t *>(static_cast<uint8_t *>(src->pixels) + (srcY >> 16) * src->pitch) + sRect.left;
                    uint8_t  *mBuf = static_cast<uint8_t *>(mask->pixels) + (srcY >> 16) * mask->pitch + sRect.left;

                    int32_t xx = 0;
                    for (int x = dRect.left; x < dRect.right; x++)
                    {
                        if (mBuf[xx >> 16] == index)
                            *dBuf = sBuf[xx >> 16];
                        dBuf++;
                        xx += dX;
                    }
                    srcY += dY;
                }

                SDL_UnlockSurface(dst);
                SDL_UnlockSurface(mask);
                SDL_UnlockSurface(src);
            }
            break;

            case 4:
            {
                SDL_LockSurface(src);
                SDL_LockSurface(mask);
                SDL_LockSurface(dst);

                int32_t dY = (sRect.Height() << 16) / dRect.Height();
                int32_t dX = (sRect.Width()  << 16) / dRect.Width();

                int32_t srcY  = sRect.top << 16;
                for (int y = dRect.top; y < dRect.bottom; y++)
                {
                    uint32_t *dBuf = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(dst->pixels) + y * dst->pitch) + dRect.left;
                    uint32_t *sBuf = reinterpret_cast<uint32_t *>(static_cast<uint8_t *>(src->pixels) + (srcY >> 16) * src->pitch) + sRect.left;
                    uint8_t  *mBuf = static_cast<uint8_t *>(mask->pixels) + (srcY >> 16) * mask->pitch + sRect.left;

                    int32_t xx = 0;
                    for (int x = dRect.left; x < dRect.right; x++)
                    {
                        if (mBuf[xx >> 16] == index)
                            *dBuf = sBuf[xx >> 16];
                        dBuf++;
                        xx += dX;
                    }
                    srcY += dY;
                }

                SDL_UnlockSurface(dst);
                SDL_UnlockSurface(mask);
                SDL_UnlockSurface(src);
            }
            break;

            default:
            break;
        }
    }
    else // Slow
    {
        SDL_LockSurface(src);
        SDL_LockSurface(mask);
        SDL_LockSurface(dst);

        uint8_t sbpp = SDL_BYTESPERPIXEL(src->format);
        uint8_t dbpp = SDL_BYTESPERPIXEL(dst->format);

        int32_t dY = (sRect.Height() << 16) / dRect.Height();
        int32_t dX = (sRect.Width()  << 16) / dRect.Width();

        int32_t srcY  = sRect.top << 16;
        for (int y = dRect.top; y < dRect.bottom; y++)
        {
            uint8_t *dBuf = static_cast<uint8_t *>(dst->pixels) + y * dst->pitch + dRect.left * dbpp;
            uint8_t *sBuf = static_cast<uint8_t *>(src->pixels) + (srcY >> 16) * src->pitch + sRect.left * sbpp;
            uint8_t  *mBuf = static_cast<uint8_t *>(mask->pixels) + (srcY >> 16) * mask->pitch + sRect.left;

            int32_t xx = 0;
            for (int x = dRect.left; x < dRect.right; x++)
            {
                if (mBuf[xx >> 16] == index)
                {
                    uint8_t r,g,b;
                    uint32_t clr = 0;

                    uint8_t *spix = sBuf + (xx >> 16) * sbpp;
                    for(int i = 0; i < sbpp; i++)
                        clr |= spix[i] << (i * 8);

                    SDL_GetRGB(clr, SDL_GetPixelFormatDetails(src->format), SDL_GetSurfacePalette(src), &r, &g, &b);
                    clr = SDL_MapSurfaceRGB(dst, r, g, b);

                    for(int i = 0; i < dbpp; i++)
                        dBuf[i] = (clr >> (i * 8)) & 0xFF;
                }
                dBuf += dbpp;
                xx += dX;
            }
            srcY += dY;
        }

        SDL_UnlockSurface(dst);
        SDL_UnlockSurface(mask);
        SDL_UnlockSurface(src);
    }
}

void GFXEngine::DrawFillIntCpy(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, const Common::Rect &dRect)
{
    const int32_t sh = sRect.Height();
    const int32_t sw = sRect.Width();
    const int32_t dh = dRect.Height();
    const int32_t dw = dRect.Width();

    SDL_LockSurface(src);
    SDL_LockSurface(dst);

    if (dw > sw)
    {
        uint8_t *psrc = static_cast<uint8_t *>(src->pixels) + sRect.top * src->pitch + sRect.left * SDL_BYTESPERPIXEL(src->format);
        uint8_t *pdst = static_cast<uint8_t *>(dst->pixels) + dRect.top * dst->pitch + dRect.left * SDL_BYTESPERPIXEL(dst->format);

        const int32_t nit = dw / sw;
        const int32_t nit2 = (dw % sw) * SDL_BYTESPERPIXEL(dst->format);
        const int32_t cpsz = sw * SDL_BYTESPERPIXEL(dst->format);
        const int32_t skipdst = dst->pitch - dw * SDL_BYTESPERPIXEL(dst->format) + nit2;

        int sptch = src->pitch;

        int ln = 0;
        uint8_t *psrcl = psrc;
        for(int ih = dh; ih > 0; --ih)
        {
            for(int n = nit; n > 0; --n)
            {
                memcpy(pdst, psrcl, cpsz);
                pdst += cpsz;
            }

            memcpy(pdst, psrcl, nit2);
            pdst += skipdst;

            ++ln;
            if (ln >= sh)
            {
                ln = 0;
                psrcl = psrc;
            }
            else
                psrcl += sptch;
        }
    }
    else
    {
        uint8_t *psrc = static_cast<uint8_t *>(src->pixels) + sRect.top * src->pitch + sRect.left * SDL_BYTESPERPIXEL(src->format);
        uint8_t *pdst = static_cast<uint8_t *>(dst->pixels) + dRect.top * dst->pitch + dRect.left * SDL_BYTESPERPIXEL(dst->format);

        const int32_t cpsz = dw * SDL_BYTESPERPIXEL(dst->format);
        const int32_t skipdst = dst->pitch;

        int sptch = src->pitch;

        int ln = 0;
        uint8_t *psrcl = psrc;
        for(int ih = dh; ih > 0; --ih)
        {
            memcpy(pdst, psrcl, cpsz);
            pdst += skipdst;

            ++ln;
            if (ln >= sh)
            {
                ln = 0;
                psrcl = psrc;
            }
            else
                psrcl += sptch;
        }
    }

    SDL_UnlockSurface(dst);
    SDL_UnlockSurface(src);
}

template <typename T>
void GFXEngine::DrawFillIntCKey(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, const Common::Rect &dRect)
{
    const int32_t sh = sRect.Height();
    const int32_t sw = sRect.Width();
    const int32_t dh = dRect.Height();
    const int32_t dw = dRect.Width();

    SDL_LockSurface(src);
    SDL_LockSurface(dst);

    uint32_t clrKey = 0;
    SDL_GetSurfaceColorKey(src, &clrKey);

    if (dw > sw)
    {
        const int32_t skipdst = dst->pitch - dw * SDL_BYTESPERPIXEL(dst->format);
        uint8_t *psrc = static_cast<uint8_t *>(src->pixels) + sRect.top * src->pitch + sRect.left * SDL_BYTESPERPIXEL(src->format);
        uint8_t *pdst = static_cast<uint8_t *>(dst->pixels) + dRect.top * dst->pitch + dRect.left * SDL_BYTESPERPIXEL(dst->format);

        const int32_t nit = dw / sw;
        const int32_t nit2 = dw % sw;

        const int sz = SDL_BYTESPERPIXEL(dst->format);

        int sptch = src->pitch;

        int ln = 0;
        uint8_t *psrcl = psrc;
        for(int ih = dh; ih > 0; --ih)
        {

            for(int n = nit; n > 0; --n)
            {
                const uint8_t *lsrc = psrcl;
                for (int iw = sw; iw > 0; --iw)
                {
                    if (*reinterpret_cast<const T *>(lsrc) != clrKey)
                        *reinterpret_cast<T *>(pdst) = *reinterpret_cast<const T *>(lsrc);

                    lsrc += sz;
                    pdst += sz;
                }
            }

            uint8_t *rsrc = psrcl;
            for(int iw = nit2; iw > 0; --iw)
            {
                if (*reinterpret_cast<T *>(rsrc) != clrKey)
                    *reinterpret_cast<T *>(pdst) = *reinterpret_cast<T *>(rsrc);

                rsrc += sz;
                pdst += sz;
            }

            ++ln;
            if (ln >= sh)
            {
                ln = 0;
                psrcl = psrc;
            }
            else
                psrcl += sptch;

            pdst += skipdst;
        }
    }
    else
    {
        const int32_t skipdst = dst->pitch - dw * SDL_BYTESPERPIXEL(dst->format);
        uint8_t *psrc = static_cast<uint8_t *>(src->pixels) + sRect.top * src->pitch + sRect.left * SDL_BYTESPERPIXEL(src->format);
        uint8_t *pdst = static_cast<uint8_t *>(dst->pixels) + dRect.top * dst->pitch + dRect.left * SDL_BYTESPERPIXEL(dst->format);

        const int sz = SDL_BYTESPERPIXEL(dst->format);

        int sptch = src->pitch;

        int ln = 0;
        uint8_t *psrcl = psrc;
        for(int ih = dh; ih > 0; --ih)
        {
            uint8_t *rsrc = psrcl;
            for(int iw = dw; iw > 0; --iw)
            {
                if (*reinterpret_cast<T *>(rsrc) != clrKey)
                    *reinterpret_cast<T *>(pdst) = *reinterpret_cast<T *>(rsrc);

                rsrc += sz;
                pdst += sz;
            }

            ++ln;
            if (ln >= sh)
            {
                ln = 0;
                psrcl = psrc;
            }
            else
                psrcl += sptch;

            pdst += skipdst;
        }
    }

    SDL_UnlockSurface(dst);
    SDL_UnlockSurface(src);
}

template <typename T>
void GFXEngine::DrawFillIntACpy(SDL_Surface* src, const Common::Rect& sRect, SDL_Surface* dst, const Common::Rect& dRect)
{
    const int32_t sh = sRect.Height();
    const int32_t sw = sRect.Width();
    const int32_t dh = dRect.Height();
    const int32_t dw = dRect.Width();

    SDL_LockSurface(src);
    SDL_LockSurface(dst);

    if (dw > sw)
    {
        const int32_t skipdst = dst->pitch - dw * SDL_BYTESPERPIXEL(dst->format);
        uint8_t *psrc = static_cast<uint8_t *>(src->pixels) + sRect.top * src->pitch + sRect.left * SDL_BYTESPERPIXEL(src->format);
        uint8_t *pdst = static_cast<uint8_t *>(dst->pixels) + dRect.top * dst->pitch + dRect.left * SDL_BYTESPERPIXEL(dst->format);

        const int32_t nit = dw / sw;
        const int32_t nit2 = dw % sw;
        uint32_t amask = SDL_GetPixelFormatDetails(src->format)->Amask;

        const int sz = SDL_BYTESPERPIXEL(dst->format);

        int sptch = src->pitch;

        int ln = 0;
        uint8_t *psrcl = psrc;
        for(int ih = dh; ih > 0; --ih)
        {

            for(int n = nit; n > 0; --n)
            {
                const uint8_t *lsrc = psrcl;
                for (int iw = sw; iw > 0; --iw)
                {
                    if (*reinterpret_cast<const T *>(lsrc) & amask)
                        *reinterpret_cast<T *>(pdst) = *reinterpret_cast<const T *>(lsrc);

                    lsrc += sz;
                    pdst += sz;
                }
            }

            uint8_t *rsrc = psrcl;
            for(int iw = nit2; iw > 0; --iw)
            {
                if (*reinterpret_cast<T *>(rsrc) & amask)
                    *reinterpret_cast<T *>(pdst) = *reinterpret_cast<T *>(rsrc);

                rsrc += sz;
                pdst += sz;
            }

            ++ln;
            if (ln >= sh)
            {
                ln = 0;
                psrcl = psrc;
            }
            else
                psrcl += sptch;

            pdst += skipdst;
        }
    }
    else
    {
        const int32_t skipdst = dst->pitch - dw * SDL_BYTESPERPIXEL(dst->format);
        uint8_t *psrc = static_cast<uint8_t *>(src->pixels) + sRect.top * src->pitch + sRect.left * SDL_BYTESPERPIXEL(src->format);
        uint8_t *pdst = static_cast<uint8_t *>(dst->pixels) + dRect.top * dst->pitch + dRect.left * SDL_BYTESPERPIXEL(dst->format);

        const int sz = SDL_BYTESPERPIXEL(dst->format);

        int sptch = src->pitch;
        uint32_t amask = SDL_GetPixelFormatDetails(src->format)->Amask;

        int ln = 0;
        uint8_t *psrcl = psrc;
        for(int ih = dh; ih > 0; --ih)
        {
            uint8_t *rsrc = psrcl;
            for(int iw = dw; iw > 0; --iw)
            {
                if (*reinterpret_cast<T *>(rsrc) & amask)
                    *reinterpret_cast<T *>(pdst) = *reinterpret_cast<T *>(rsrc);

                rsrc += sz;
                pdst += sz;
            }

            ++ln;
            if (ln >= sh)
            {
                ln = 0;
                psrcl = psrc;
            }
            else
                psrcl += sptch;

            pdst += skipdst;
        }
    }

    SDL_UnlockSurface(dst);
    SDL_UnlockSurface(src);
}

void GFXEngine::DrawFill(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, const Common::Rect &dRect)
{
    if (!src || !dst || sRect.IsEmpty() || dRect.IsEmpty())
        return;

    if (src->format == dst->format)
    {
        if (!Common::Rect(src->w, src->h).IsIn(sRect))
            return;

        const Common::Rect bounds(dst->w, dst->h);
        if (!bounds.IsIn(dRect))
        {
            const Common::Rect visible = bounds.IntersectionRect(dRect);
            // Start at the original tile phase even when the top or left is clipped.
            for (int y = visible.top; y < visible.bottom;)
            {
                const int sy = sRect.top + (y - dRect.top) % sRect.Height();
                const int h = sy == sRect.top ? visible.bottom - y :
                              std::min(sRect.bottom - sy, visible.bottom - y);
                for (int x = visible.left; x < visible.right;)
                {
                    const int sx = sRect.left + (x - dRect.left) % sRect.Width();
                    const int w = sx == sRect.left ? visible.right - x :
                                  std::min(sRect.right - sx, visible.right - x);
                    DrawFill(src, Common::Rect(sx, sy, sRect.right, sRect.bottom),
                             dst, Common::Rect(x, y, x + w, y + h));
                    x += w;
                }
                y += h;
            }
            return;
        }

#if SDL_VERSION_ATLEAST(2, 0, 9)
        if (SDL_SurfaceHasColorKey(src))
#else
        uint32_t tmp;
        if (SDL_GetSurfaceColorKey(src, &tmp))
#endif
        {
            switch(SDL_BYTESPERPIXEL(src->format))
            {

                case 2:
                    DrawFillIntCKey<uint16_t>(src, sRect, dst, dRect);
                    break;

                case 4:
                    DrawFillIntCKey<uint32_t>(src, sRect, dst, dRect);
                    break;

                default:
                break;
            }
        }
        else
        {
            if (SDL_GetPixelFormatDetails(src->format)->Amask)
            {
                switch(SDL_BYTESPERPIXEL(src->format))
                {

                    case 2:
                        DrawFillIntACpy<uint16_t>(src, sRect, dst, dRect);
                        break;

                    case 4:
                        DrawFillIntACpy<uint32_t>(src, sRect, dst, dRect);
                        break;

                    default:
                    break;
                }
            }
            else
                DrawFillIntCpy(src, sRect, dst, dRect);
        }
    }
    else
    {
        SDL_Rect lsrc = sRect;
        SDL_Rect ldst;
        for(ldst.y = dRect.top; ldst.y < dRect.bottom; ldst.y += lsrc.h)
        {
            if (dRect.bottom - ldst.y < lsrc.h)
                lsrc.h = dRect.bottom - ldst.y;

            lsrc.w = sRect.Width();

            for(ldst.x = dRect.left; ldst.x < dRect.right; ldst.x += lsrc.w)
            {
                if (dRect.right - ldst.x < lsrc.w)
                    lsrc.w = dRect.right - ldst.x;

                SDL_BlitSurface(src, &lsrc, dst, &ldst);
            }
        }
    }
}

void GFXEngine::DrawFillAlpha(SDL_Surface *src, const Common::Rect &sRect,
                              SDL_Surface *dst, const Common::Rect &dRect,
                              uint8_t opacity)
{
    if (opacity == 0 || sRect.IsEmpty() || dRect.IsEmpty())
        return;
    if (opacity == 255)
    {
        DrawFill(src, sRect, dst, dRect);
        return;
    }

    uint8_t oldOpacity = 255;
    SDL_BlendMode oldBlendMode = SDL_BLENDMODE_NONE;
    SDL_GetSurfaceAlphaMod(src, &oldOpacity);
    SDL_GetSurfaceBlendMode(src, &oldBlendMode);
    SDL_SetSurfaceAlphaMod(src, opacity);
    SDL_SetSurfaceBlendMode(src, SDL_BLENDMODE_BLEND);

    SDL_Rect source = sRect;
    SDL_Rect target;
    for (target.y = dRect.top; target.y < dRect.bottom; target.y += sRect.Height())
    {
        source.h = std::min(sRect.Height(), dRect.bottom - target.y);
        source.w = sRect.Width();
        for (target.x = dRect.left; target.x < dRect.right; target.x += sRect.Width())
        {
            source.w = std::min(sRect.Width(), dRect.right - target.x);
            SDL_BlitSurface(src, &source, dst, &target);
        }
    }

    SDL_SetSurfaceAlphaMod(src, oldOpacity);
    SDL_SetSurfaceBlendMode(src, oldBlendMode);
}

void GFXEngine::Draw(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, Common::Point dPoint)
{
    SDL_Rect Ssrc = sRect;
    SDL_Rect Sdst = dPoint;
    SDL_BlitSurface(src, &Ssrc, dst, &Sdst);
}

void GFXEngine::Draw(SDL_Surface *src, const Common::Rect &sRect, SDL_Surface *dst, Common::PointRect dRect)
{
    SDL_Rect Ssrc = sRect;
    if (Ssrc.w > dRect.w)
        Ssrc.w = dRect.w;
    if (Ssrc.h > dRect.h)
        Ssrc.h = dRect.h;
    SDL_Rect Sdst = dRect;
    SDL_BlitSurface(src, &Ssrc, dst, &Sdst);
}

}
