// Exercise the real font command stream on an offscreen surface.
#include <bits/stdc++.h>
#define private public
#define protected public
#include "gui/font.h"
#undef protected
#undef private
#undef main

int main()
{
    if (!TTF_Init())
        return 1;

    auto &renderer = GFX::Engine;
    renderer._font.ttfFont = TTF_OpenFont("Data/Fonts/Xolonium-Regular.otf", 12);
    renderer._font.height = 12;
    constexpr int screenWidth = 180, screenHeight = 40;
    auto *surface = SDL_CreateSurface(screenWidth, screenHeight, SDL_PIXELFORMAT_ARGB8888);
    if (!renderer._font.ttfFont || !surface)
        return 2;
    renderer.ScreenSurface = surface;
    renderer.SetResVariables({screenWidth, screenHeight});

    TileMap tile{};
    tile.h = 21;
    renderer.SetTileset(&tile, 15);
    constexpr int left = 20, top = 6, width = 95;
    const Uint32 black = SDL_MapSurfaceRGB(surface, 0, 0, 0);
    auto readInk = [&]
    {
        std::vector<std::pair<int, int>> ink;
        const auto *pixels = static_cast<const Uint8 *>(surface->pixels);
        for (int y = 0; y < screenHeight; ++y)
        {
            const auto *row = reinterpret_cast<const Uint32 *>(pixels + y * surface->pitch);
            for (int x = 0; x < screenWidth; ++x)
                if (row[x] != black)
                    ink.emplace_back(x, y);
        }
        return ink;
    };
    auto render = [&](const std::string &text, bool fit, int cellWidth)
    {
        SDL_FillSurfaceRect(surface, nullptr, black);
        CmdStream commands;
        FontUA::select_tileset(&commands, 15);
        FontUA::set_xpos(&commands, left);
        FontUA::set_ypos(&commands, top);
        if (fit)
            FontUA::FormateCenteredSkipableItem(&tile, &commands, text, cellWidth);
        else
        {
            FontUA::copy_position(&commands);
            FontUA::add_txt(&commands, cellWidth, 4, text);
        }
        FontUA::set_end(&commands);
        renderer.ProcessDrawSeq(commands);

        return readInk();
    };

    int failures = 0;
    for (bool solid : {false, true})
    {
        renderer._solidFont = solid;
        renderer._font.smallerFonts.clear();
        TTF_SetFontHinting(renderer._font.ttfFont, solid ? TTF_HINTING_MONO : TTF_HINTING_LIGHT);
        const auto shortText = render("EGY", true, width);
        constexpr char longName[] = "Ghor Mobile Generator";
        const auto longText = render(longName, true, width);
        const auto legacy = render(longName, false, width);
        const bool inside = std::all_of(longText.begin(), longText.end(), [&](const auto &pixel)
        {
            return pixel.first >= left && pixel.first < left + width &&
                   pixel.second >= top && pixel.second < top + tile.h;
        });
        auto *smallFont = TTF_CopyFont(renderer._font.ttfFont);
        if (smallFont)
            TTF_SetFontHinting(smallFont, solid ? TTF_HINTING_MONO : TTF_HINTING_NORMAL);
        SDL_Surface *native = nullptr;
        for (int size = 11; smallFont && size >= 6; --size)
        {
            if (!TTF_SetFontSize(smallFont, size))
                break;
            const SDL_Color yellow{255, 255, 0, 255};
            native = solid ? TTF_RenderText_Solid(smallFont, longName, 0, yellow)
                           : TTF_RenderText_Blended(smallFont, longName, 0, yellow);
            if (native && native->w <= width - 3 && native->h < tile.h)
                break;
            SDL_DestroySurface(native);
            native = nullptr;
        }
        const bool sameShortText = !shortText.empty() && shortText == render("EGY", false, width);
        SDL_FillSurfaceRect(surface, nullptr, black);
        if (native)
        {
            SDL_Rect dest{left + (width - native->w) / 2, top + (tile.h - native->h) / 2, native->w, native->h};
            SDL_SetSurfaceBlendMode(native, solid ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
            SDL_BlitSurface(native, nullptr, surface, &dest);
        }
        if (!sameShortText || longText.empty() || longText == legacy || !inside || !native || longText != readInk())
        {
            std::printf("FAIL fixed HUD text must match a native-size raster, solid font %d\n", solid);
            ++failures;
        }
        SDL_DestroySurface(native);
        if (smallFont)
            TTF_CloseFont(smallFont);

        constexpr int narrowWidth = 28;
        const auto fallback = render(longName, true, narrowWidth);
        const bool fallbackInside = std::all_of(fallback.begin(), fallback.end(), [&](const auto &pixel)
        {
            return pixel.first >= left && pixel.first < left + narrowWidth &&
                   pixel.second >= top && pixel.second < top + tile.h;
        });
        if (fallback.empty() || !fallbackInside || !render(longName, true, 0).empty())
        {
            std::printf("FAIL narrow and zero-width HUD cells, solid font %d\n", solid);
            ++failures;
        }
    }

    renderer.SetTileset(nullptr, 15);
    renderer.ScreenSurface = nullptr;
    SDL_DestroySurface(surface);
    renderer._font.smallerFonts.clear();
    TTF_CloseFont(renderer._font.ttfFont);
    renderer._font.ttfFont = nullptr;
    TTF_Quit();
    std::printf("HUD_TEXT_FIT CHECKS 4 FAILURES %d\n", failures);
    return failures != 0;
}
