// GFXEngine: faction UI accent recoloring of tilesets and text.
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
void GFXEngine::ClearUiAccentCache()
{
    for (auto &entry : _uiAccentSurfaces)
        SDL_DestroySurface(entry.second);

    _uiAccentSurfaces.clear();
    _uiAccentCacheValid = false;
}

bool GFXEngine::IsUiAccentTileset(uint8_t id)
{
    // Gameplay UI atlases use one vanilla source image. Non-Resistance factions
    // receive their owner colour at runtime, so no faction-specific copies are needed.
    // The tactical-map content atlases (40..44: terrain, grid and elevation glyphs)
    // are deliberately absent: the map interior keeps its Resistance look for every
    // faction, only the frame, buttons and scrollbars follow the faction accent.
    return id == 0 || id == 2 || id == 3 || id == 4 || id == 5 || id == 6 || id == 8 ||
           (id >= 9 && id <= 15) || (id >= 21 && id <= 25) || id == 30;
}

bool GFXEngine::IsUiAccentNeutralHighlightTileset(uint8_t id)
{
    // Limit neutral recolouring to control atlases. Font atlases (notably 0
    // and 15) must keep their authored white highlights for legible resource
    // numbers and labels, especially with the Taerkasten yellow theme.
    return id >= 9 && id <= 14;
}

bool GFXEngine::IsFullFactionUiAtlas(uint8_t id)
{
    // These four atlases previously needed separate recoloured PNG files.
    // Recolour their complete visible artwork while keeping transparency intact.
    return (id >= 21 && id <= 23) || id == 30;
}

SDL_Color GFXEngine::RemapUiAccentColor(const SDL_Color &source, const SDL_Color &accent,
                                        bool includeNeutralHighlights,
                                        int neutralThreshold,
                                        bool tintAllNonDark)
{
    const int sourceMax = std::max(source.r, std::max(source.g, source.b));
    const int sourceMin = std::min(source.r, std::min(source.g, source.b));
    const bool tealAccent = source.g > source.r + 8 && source.b > source.r + 8;
    const bool neutralHighlight = includeNeutralHighlights &&
                                  sourceMax >= neutralThreshold &&
                                  sourceMax - sourceMin <= 36;

    // Dark teal pixels form the neutral panel fill in the original artwork.
    // Only medium/bright accents are themed. Very dark panel fills and grey
    // backgrounds remain neutral; bright UI highlights are admitted so
    // gauges, borders and buttons cannot remain patchy.
    const int darkThreshold = tintAllNonDark ? 48 : 72;
    if (sourceMax < darkThreshold ||
        (!tintAllNonDark && !tealAccent && !neutralHighlight))
    {
        return source;
    }

    const int accentValue = std::max(1, (int)std::max(accent.r,
                                                      std::max(accent.g, accent.b)));
    int themedValue = sourceMax;

    // Near-white faction accents need a small luminance lift; otherwise the
    // original teal value survives merely as grey despite the white target.
    const int accentMin = std::min(accent.r, std::min(accent.g, accent.b));
    if (accentMin >= 245)
        themedValue = std::min(255, sourceMax + 28);

    SDL_Color themed = source;
    themed.r = (uint8_t)std::min(255, accent.r * themedValue / accentValue);
    themed.g = (uint8_t)std::min(255, accent.g * themedValue / accentValue);
    themed.b = (uint8_t)std::min(255, accent.b * themedValue / accentValue);
    return themed;
}

SDL_Color GFXEngine::RemapFullFactionUiColor(const SDL_Color &source,
                                              const SDL_Color &accent)
{
    const int sourceValue = std::max(source.r, std::max(source.g, source.b));
    if (sourceValue <= 1)
        return source;

    const int accentValue = std::max(1, (int)std::max(accent.r,
                                                      std::max(accent.g, accent.b)));

    SDL_Color themed = source;
    themed.r = (uint8_t)std::min(255, accent.r * sourceValue / accentValue);
    themed.g = (uint8_t)std::min(255, accent.g * sourceValue / accentValue);
    themed.b = (uint8_t)std::min(255, accent.b * sourceValue / accentValue);
    return themed;
}

SDL_Surface *GFXEngine::GetUiAccentSurface(SDL_Surface *source, const SDL_Color &accent,
                                           uint8_t tilesetId)
{
    if (!source)
        return source;

    if (!_uiAccentCacheValid ||
        _uiAccentCacheColor.r != accent.r ||
        _uiAccentCacheColor.g != accent.g ||
        _uiAccentCacheColor.b != accent.b)
    {
        ClearUiAccentCache();
        _uiAccentCacheColor = accent;
        _uiAccentCacheValid = true;
    }

    const std::pair<SDL_Surface *, uint8_t> cacheKey(source, tilesetId);
    auto cached = _uiAccentSurfaces.find(cacheKey);
    if (cached != _uiAccentSurfaces.end())
        return cached->second;

    SDL_Surface *copy = SDL_DuplicateSurface(source);
    if (!copy)
        return source;

    Uint32 sourceColorKey = 0;
    const bool hasColorKey = SDL_GetSurfaceColorKey(source, &sourceColorKey);
    if (hasColorKey)
        SDL_SetSurfaceColorKey(copy, true, sourceColorKey);

    const bool fullFactionAtlas = IsFullFactionUiAtlas(tilesetId);
    const int bytesPerPixel = SDL_BYTESPERPIXEL(copy->format);
    if (!SDL_LockSurface(source))
    {
        SDL_DestroySurface(copy);
        return source;
    }
    if (bytesPerPixel >= 2 && bytesPerPixel <= 4 && SDL_LockSurface(copy))
    {
        for (int y = 0; y < copy->h; ++y)
        {
            uint8_t *row = static_cast<uint8_t *>(copy->pixels) + y * copy->pitch;
            // SDL_ConvertSurface turns colour-key pixels into zero-alpha pixels.
            // DrawFill tests the packed colour key, so preserve the source bytes
            // before remapping: transparent glyph pixels must not erase the UI below.
            memcpy(row, static_cast<uint8_t *>(source->pixels) + y * source->pitch,
                   source->w * bytesPerPixel);
            for (int x = 0; x < copy->w; ++x)
            {
                uint8_t *pixel = row + x * bytesPerPixel;
                uint32_t value = 0;

                if (bytesPerPixel == 2)
                    memcpy(&value, pixel, 2);
                else if (bytesPerPixel == 3)
                {
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
                    value = pixel[0] << 16 | pixel[1] << 8 | pixel[2];
#else
                    value = pixel[0] | pixel[1] << 8 | pixel[2] << 16;
#endif
                }
                else
                    memcpy(&value, pixel, 4);

                if (hasColorKey && value == sourceColorKey)
                    continue;

                SDL_Color original;
                SDL_GetRGBA(value, SDL_GetPixelFormatDetails(copy->format), SDL_GetSurfacePalette(copy), &original.r, &original.g,
                            &original.b, &original.a);

                SDL_Color themed;
                if (fullFactionAtlas)
                {
                    themed = RemapFullFactionUiColor(original, accent);
                }
                else
                {
                    // Keep the dark frame/track ramp neutral for every faction.
                    // The normal accent remap still colours the authored scrollbar
                    // highlights, arrows and knob. In particular, do not tint the
                    // whole 11..13 map-control atlases for Ghorkov: that special
                    // case also coloured the outer map frame red.
                    const bool tintAllMapControls = tilesetId == 10;
                    const bool includeNeutralHighlights =
                        IsUiAccentNeutralHighlightTileset(tilesetId);
                    const int neutralThreshold = tilesetId == 10 ? 90 : 180;
                    themed = RemapUiAccentColor(
                        original, accent, includeNeutralHighlights, neutralThreshold,
                        tintAllMapControls);
                }
                if (themed.r == original.r && themed.g == original.g &&
                    themed.b == original.b)
                {
                    continue;
                }

                value = SDL_MapSurfaceRGBA(copy, themed.r, themed.g,
                                    themed.b, original.a);
                // A visible yellow accent must not become the transparent key.
                if (hasColorKey && value == sourceColorKey)
                    value ^= 1u << SDL_GetPixelFormatDetails(copy->format)->Bshift;
                if (bytesPerPixel == 2)
                    memcpy(pixel, &value, 2);
                else if (bytesPerPixel == 3)
                {
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
                    pixel[0] = (value >> 16) & 0xff;
                    pixel[1] = (value >> 8) & 0xff;
                    pixel[2] = value & 0xff;
#else
                    pixel[0] = value & 0xff;
                    pixel[1] = (value >> 8) & 0xff;
                    pixel[2] = (value >> 16) & 0xff;
#endif
                }
                else
                    memcpy(pixel, &value, 4);
            }
        }

        SDL_UnlockSurface(copy);
    }
    else
    {
        SDL_UnlockSurface(source);
        SDL_DestroySurface(copy);
        return source;
    }

    SDL_UnlockSurface(source);

    _uiAccentSurfaces[cacheKey] = copy;
    return copy;
}

}
