// What the player sees of an arena match: the scores and the result. See world/arena.h.

#include <algorithm>
#include <string>
#include "common/includes.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "game/yw_impl.h"
#include "gui/font.h"
#include "locale/locale.h"

namespace
{

int TextWidth(TileMap *font, const std::string &text)
{
    const int width = GFX::Engine.MeasureScreenTextWidth(text);
    return width > 0 ? width + 2 : font->GetWidth(text);
}

}

void NC_STACK_ypaworld::RenderArenaHud(int top)
{
    if ( !_arena.Running )
        return;

    TileMap *font = _guiTiles[15];
    const int lineHeight = std::max(_fontH, font->h);
    const int right = _screenSize.x - 8;

    // The numbers stand in a column of their own, the names end in front of it.
    const int numberWidth = TextWidth(font, "000");
    int nameWidth = 0;
    for (int owner = 1; owner < World::TArena::OwnerCount; owner++)
    {
        if ( _arena.TookPart[owner] )
            nameWidth = std::max(nameWidth, TextWidth(font, yw_OwnerFactionName(owner)));
    }

    const int nameLeft = right - numberWidth - nameWidth;

    CmdStream buf;
    buf.reserve(512);
    int y = top;

    for (int owner = 1; owner < World::TArena::OwnerCount; owner++)
    {
        if ( !_arena.TookPart[owner] )
            continue;

        const SDL_Color color = GetColor(owner);

        FontUA::select_tileset(&buf, 15);
        FontUA::set_txtColor(&buf, color.r, color.g, color.b);
        FontUA::set_xpos(&buf, nameLeft);
        FontUA::set_ypos(&buf, y);
        FontUA::FormateClippedText(font, &buf, yw_OwnerFactionName(owner), nameWidth, 32);

        const std::string score = std::to_string(_arena.Score(owner));
        const int scoreWidth = TextWidth(font, score);
        FontUA::set_xpos(&buf, right - scoreWidth);
        FontUA::set_ypos(&buf, y);
        FontUA::FormateClippedText(font, &buf, score, scoreWidth, 32);

        y += lineHeight;
    }

    if ( _arena.Decided() )
    {
        std::string text;
        if ( _arena.Winner == _arena.PlayerOwner )
            text = Locale::Text::OpenUA(Locale::OUA_ARENA_YOU_WIN);
        else if ( _arena.Winner )
            text = fmt::sprintf(Locale::Text::OpenUA(Locale::OUA_ARENA_WINS),
                                yw_OwnerFactionName(_arena.Winner));
        else
            text = Locale::Text::OpenUA(Locale::OUA_ARENA_YOU_LOSE);

        FontUA::select_tileset(&buf, 15);
        FontUA::set_xpos(&buf, 0);
        FontUA::set_ypos(&buf, _screenSize.y * 2 / 5);
        FontUA::set_txtColor(&buf, 255, 255, 255);
        FontUA::FormateCenteredSkipableItem(font, &buf, text, _screenSize.x);
    }

    FontUA::set_end(&buf);
    GFX::Engine.ProcessDrawSeq(buf);
}
