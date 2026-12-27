// A fitted label attaches a second font to the briefing font's SDL properties.
// Both must be gone before SDL_ttf shuts down, even when exiting mid-briefing.
#include "game/yw.h"
#include "system/system.h"
#undef main

int main()
{
    if (!SDL_Init(0) || !TTF_Init())
        return 1;
    for (bool clear : {true, false})
    {
        TBriefengScreen screen;
        screen.LocationFont.reset(TTF_OpenFont("Data/Fonts/LiberationSans-Regular.ttf", 11));
        if (!screen.LocationFont)
            return 2;
        auto *variant = System::FitFont(screen.LocationFont.get(), "Long location name", 72);
        if (!variant || variant == screen.LocationFont.get())
            return 3;
        if (clear)
        {
            screen.Clear();
            if (screen.LocationFont)
                return 4;
        }
    }
    TTF_Quit();
    SDL_Quit();
    return 0;
}
