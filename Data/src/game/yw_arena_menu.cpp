// The arena screen of the main menu: choose a map, a mode, a faction and the strength of
// the opponents. See world/arena.h.

#include <algorithm>
#include <string>
#include <vector>
#include "common/includes.h"
#include "game/yw.h"
#include "game/yw_impl.h"
#include "gui/button.h"
#include "locale/locale.h"
#include "nucleus/loaders.h"

std::string ArenaFactionWord(int owner);

namespace
{

constexpr int ARENA_LINES = 16;

// The sixteen arenas of the prototype, in its order. All are multiplayer maps of the PC
// game; the other multiplayer maps follow them on the next pages.
const int PrototypeArenas[] =
{
    101, 102, 106, 108, 100, 110, 113, 117, 123, 132, 140, 143, 145, 147, 87, 89
};

const int ScoreLimits[] = {3, 5, 10, 15, 20};

bool IsPrototypeArena(int level)
{
    return std::find(std::begin(PrototypeArenas), std::end(PrototypeArenas), level) != std::end(PrototypeArenas);
}

std::string ArenaName(const TMapRegionInfo &map)
{
    std::string name = map.MapName;
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

}

bool NC_STACK_ypaworld::ArenaPlayable(int level) const
{
    if ( level < 0 || (size_t)level >= _globalMapRegions.MapRegions.size() )
        return false;

    const TMapRegionInfo &map = _globalMapRegions.MapRegions[level];
    int factions = 0;
    for (int owner = 1; owner < World::TArena::OwnerCount; owner++)
        factions += map.IsFraction(owner) ? 1 : 0;

    return map.Status == TMapRegionInfo::STATUS_NETWORK && factions >= 2;
}

bool NC_STACK_ypaworld::CreateArenaControls()
{
    NC_STACK_button *panel = Nucleus::CInit<NC_STACK_button>( {
        {NC_STACK_button::BTN_ATT_X, (int32_t)0},
        {NC_STACK_button::BTN_ATT_Y, (int32_t)0},
        {NC_STACK_button::BTN_ATT_W, (int32_t)_screenSize.x},
        {NC_STACK_button::BTN_ATT_H, (int32_t)_screenSize.y} });

    _GameShell->arena_button = panel;
    if ( !panel )
    {
        ypa_log_out("Unable to create arena panel\n");
        return false;
    }

    const int line = _fontH + vertMenuSpace;
    const int listLeft = _screenSize.x * 4 / 100;
    const int listWidth = _screenSize.x * 42 / 100;
    const int sideLeft = _screenSize.x * 50 / 100;
    const int sideWidth = _screenSize.x * 46 / 100;
    const int top = std::max(line, (_screenSize.y - (ARENA_LINES + 4) * line) / 2);
    const int bottom = top + (ARENA_LINES + 3) * line;

    bool ok = true;
    NC_STACK_button::button_64_arg item;
    item.caption2.clear();
    item.pressedCode = 0;
    item.txt_r = _iniColors[68].r;
    item.txt_g = _iniColors[68].g;
    item.txt_b = _iniColors[68].b;

    auto label = [&](int id, int x, int y, int width, const std::string &text)
    {
        item.button_type = NC_STACK_button::TYPE_CAPTION;
        item.tileset_down = item.tileset_up = item.field_3A = 16;
        item.flags = NC_STACK_button::FLAG_TEXT;
        item.downCode = item.upCode = 0;
        item.button_id = id;
        item.xpos = x;
        item.ypos = y;
        item.width = width;
        item.caption = text;
        ok = panel->Add(&item) && ok;
    };

    auto button = [&](int id, int event, int x, int y, int width, const std::string &text, bool border)
    {
        item.button_type = NC_STACK_button::TYPE_BUTTON;
        item.tileset_down = 19;
        item.tileset_up = 18;
        item.field_3A = 30;
        item.flags = NC_STACK_button::FLAG_TEXT;
        if ( border )
            item.flags |= NC_STACK_button::FLAG_BORDER | NC_STACK_button::FLAG_CENTER;
        item.downCode = UIWidgets::MAIN_MENU_EVENT_IDS::ALL_DOWN;
        item.upCode = event;
        item.button_id = id;
        item.xpos = x;
        item.ypos = y;
        item.width = width;
        item.caption = text;
        ok = panel->Add(&item) && ok;
    };

    label(UIWidgets::ARENA_PAGE, listLeft, top, listWidth, " ");
    for (int i = 0; i < ARENA_LINES; i++)
        button(UIWidgets::ARENA_LINE_0 + i, UIWidgets::ARENA_UP_LINE_BASE + i,
               listLeft, top + (i + 1) * line, listWidth, " ", false);

    for (int i = 0; i < 4; i++)
        label(UIWidgets::ARENA_INFO_0 + i, sideLeft, top + i * line, sideWidth, " ");

    button(UIWidgets::ARENA_BTN_MODE, UIWidgets::ARENA_UP_MODE, sideLeft, top + 6 * line, sideWidth, " ", true);
    button(UIWidgets::ARENA_BTN_OWNER, UIWidgets::ARENA_UP_OWNER, sideLeft, top + 8 * line, sideWidth, " ", true);
    button(UIWidgets::ARENA_BTN_SKILL, UIWidgets::ARENA_UP_SKILL, sideLeft, top + 10 * line, sideWidth, " ", true);
    button(UIWidgets::ARENA_BTN_LIMIT, UIWidgets::ARENA_UP_LIMIT, sideLeft, top + 12 * line, sideWidth, " ", true);

    const int half = (listWidth - buttonsSpace) / 2;
    const int sideHalf = (sideWidth - buttonsSpace) / 2;
    button(UIWidgets::ARENA_BTN_PREV, UIWidgets::ARENA_UP_PREV, listLeft, bottom, half,
           "< " + Locale::Text::OpenUA(Locale::OUA_DB_PREV), true);
    button(UIWidgets::ARENA_BTN_NEXT, UIWidgets::ARENA_UP_NEXT, listLeft + half + buttonsSpace, bottom, half,
           Locale::Text::OpenUA(Locale::OUA_DB_NEXT) + " >", true);
    button(UIWidgets::ARENA_BTN_START, UIWidgets::ARENA_UP_START, sideLeft, bottom, sideHalf,
           Locale::Text::OpenUA(Locale::OUA_ARENA_START), true);
    button(UIWidgets::ARENA_BTN_BACK, UIWidgets::ARENA_UP_BACK, sideLeft + sideHalf + buttonsSpace, bottom, sideHalf,
           Locale::Text::OpenUA(Locale::OUA_DB_BACK), true);

    panel->HideScreen();

    if ( !ok )
        ypa_log_out("Unable to add buttons to the arena panel\n");
    return ok;
}

void UserData::ShowArenaMenu()
{
    if ( !arena_button )
        return;

    arena_levels.clear();
    for (int level : PrototypeArenas)
    {
        if ( p_YW->ArenaPlayable(level) )
            arena_levels.push_back(level);
    }
    for (int level = 0; level < (int)p_YW->_globalMapRegions.MapRegions.size(); level++)
    {
        if ( p_YW->ArenaPlayable(level) && !IsPrototypeArena(level) )
            arena_levels.push_back(level);
    }

    // Back at the map that was played last.
    const auto last = std::find(arena_levels.begin(), arena_levels.end(), p_YW->_arena.Setup.LevelID);
    arena_selected = last == arena_levels.end() ? 0 : last - arena_levels.begin();

    EnvMode = ENVMODE_ARENA;
    arena_button->ShowScreen();
    PopulateArenaPage();
}

void UserData::CloseArenaMenu()
{
    arena_button->HideScreen();
    titel_button->ShowScreen();
    EnvMode = ENVMODE_TITLE;
}

void UserData::PopulateArenaPage()
{
    using Locale::Text;
    using Setup = World::TArenaSetup;

    Setup &setup = p_YW->_arena.Setup;
    const auto &maps = p_YW->_globalMapRegions.MapRegions;
    const int count = arena_levels.size();

    arena_selected = std::max(0, std::min(arena_selected, count - 1));
    const int page = arena_selected / ARENA_LINES;
    const int pages = std::max(1, (count + ARENA_LINES - 1) / ARENA_LINES);

    arena_button->SetText(UIWidgets::ARENA_PAGE,
                          fmt::sprintf(Text::OpenUA(Locale::OUA_ARENA_PAGE_FORMAT), page + 1, pages));

    // A button that has nothing to do is not there.
    auto show = [this](int id, bool visible)
    {
        NC_STACK_button::button_66arg arg;
        arg.butID = id;
        arg.field_4 = 0;
        if ( visible )
            arena_button->Enable(&arg);
        else
            arena_button->Disable(&arg);
    };

    for (int i = 0; i < ARENA_LINES; i++)
    {
        const int index = page * ARENA_LINES + i;
        const SDL_Color color = index == arena_selected ? SDL_Color{255, 214, 92, 255} : p_YW->_iniColors[68];

        show(UIWidgets::ARENA_LINE_0 + i, index < count);
        if ( index < count )
            arena_button->SetText(UIWidgets::ARENA_LINE_0 + i, "  " + ArenaName(maps[arena_levels[index]]));
        arena_button->SetTextColor(UIWidgets::ARENA_LINE_0 + i, color.r, color.g, color.b);
    }

    show(UIWidgets::ARENA_BTN_PREV, page > 0);
    show(UIWidgets::ARENA_BTN_NEXT, page < pages - 1);
    show(UIWidgets::ARENA_BTN_START, count > 0);

    std::string info[4] = {Text::OpenUA(Locale::OUA_ARENA_NO_MAPS), " ", " ", " "};
    if ( count )
    {
        const TMapRegionInfo &map = maps[arena_levels[arena_selected]];
        setup.LevelID = arena_levels[arena_selected];

        info[0] = ArenaName(map);
        // The outermost sectors are only the border.
        info[1] = fmt::sprintf(Text::OpenUA(Locale::OUA_ARENA_SIZE_FORMAT), map.MapSize.x - 2, map.MapSize.y - 2);
        info[2].clear();
        for (int owner = 1; owner < World::TArena::OwnerCount; owner++)
        {
            if ( map.IsFraction(owner) )
                info[2] += (info[2].empty() ? "" : ", ") + ArenaFactionWord(owner);
        }
        if ( IsPrototypeArena(setup.LevelID) )
            info[3] = Text::OpenUA(Locale::OUA_ARENA_PROTOTYPE);

        // The prototype always gives the player the Resistance.
        if ( !map.IsFraction(setup.Owner) )
            setup.Owner = 1;
        while ( !map.IsFraction(setup.Owner) )
            setup.Owner = setup.Owner % (World::TArena::OwnerCount - 1) + 1;
    }
    for (int i = 0; i < 4; i++)
        arena_button->SetText(UIWidgets::ARENA_INFO_0 + i, info[i]);

    static const uint32_t modes[] = {Locale::OUA_ARENA_CTF, Locale::OUA_ARENA_DEATHMATCH};
    static const uint32_t skills[] = {Locale::OUA_ARENA_EASY, Locale::OUA_ARENA_NORMAL, Locale::OUA_ARENA_HARD};
    const bool ctf = setup.Mode == Setup::MODE_CTF;

    arena_button->SetText(UIWidgets::ARENA_BTN_MODE, Text::OpenUA(modes[setup.Mode]));
    arena_button->SetText(UIWidgets::ARENA_BTN_OWNER, fmt::sprintf(Text::OpenUA(Locale::OUA_ARENA_OWNER_FORMAT),
                                                                   yw_OwnerFactionName(setup.Owner)));
    arena_button->SetText(UIWidgets::ARENA_BTN_SKILL, fmt::sprintf(Text::OpenUA(Locale::OUA_ARENA_SKILL_FORMAT),
                                                                   Text::OpenUA(skills[setup.Skill])));
    arena_button->SetText(UIWidgets::ARENA_BTN_LIMIT,
                          ctf ? fmt::sprintf(Text::OpenUA(Locale::OUA_ARENA_LIMIT_FORMAT), setup.ScoreLimit)
                              : Text::OpenUA(Locale::OUA_ARENA_NO_LIMIT));
}

void UserData::StartArena()
{
    if ( arena_levels.empty() )
        return;

    p_YW->_isNetGame = false;
    arena_button->HideScreen();
    envAction.action = EnvAction::ACTION_ARENA;
    envAction.params[0] = p_YW->_arena.Setup.LevelID;
}

void UserData::ArenaMenuInput()
{
    using Setup = World::TArenaSetup;

    if ( EnvMode != ENVMODE_ARENA || !arena_button )
        return;

    Setup &setup = p_YW->_arena.Setup;
    const NC_STACK_button::ResCode r = arena_button->ProcessWidgetsEvents(Input);
    const int code = r ? r.code : 0;

    switch ( code )
    {
    case UIWidgets::ARENA_UP_MODE:
        setup.Mode = (setup.Mode + 1) % Setup::MODE_COUNT;
        break;

    case UIWidgets::ARENA_UP_SKILL:
        setup.Skill = (setup.Skill + 1) % Setup::SKILL_COUNT;
        break;

    case UIWidgets::ARENA_UP_OWNER:
        if ( !arena_levels.empty() )
        {
            const TMapRegionInfo &map = p_YW->_globalMapRegions.MapRegions[arena_levels[arena_selected]];
            do
                setup.Owner = setup.Owner % (World::TArena::OwnerCount - 1) + 1;
            while ( !map.IsFraction(setup.Owner) );
        }
        break;

    case UIWidgets::ARENA_UP_LIMIT:
        if ( setup.Mode == Setup::MODE_CTF )
        {
            const int *next = std::upper_bound(std::begin(ScoreLimits), std::end(ScoreLimits), setup.ScoreLimit);
            setup.ScoreLimit = next == std::end(ScoreLimits) ? ScoreLimits[0] : *next;
        }
        break;

    case UIWidgets::ARENA_UP_PREV:
        arena_selected -= ARENA_LINES;
        break;

    case UIWidgets::ARENA_UP_NEXT:
        if ( arena_selected / ARENA_LINES < ((int)arena_levels.size() - 1) / ARENA_LINES )
            arena_selected += ARENA_LINES;
        break;

    case UIWidgets::ARENA_UP_START:
        StartArena();
        return;

    case UIWidgets::ARENA_UP_BACK:
        CloseArenaMenu();
        return;

    default:
        if ( code >= UIWidgets::ARENA_UP_LINE_BASE && code < UIWidgets::ARENA_UP_LINE_BASE + ARENA_LINES )
        {
            const int index = arena_selected / ARENA_LINES * ARENA_LINES + code - UIWidgets::ARENA_UP_LINE_BASE;
            if ( index < (int)arena_levels.size() )
                arena_selected = index;
        }
        else if ( Input->KbdLastHit == Input::KC_UP )
            arena_selected--;
        else if ( Input->KbdLastHit == Input::KC_DOWN )
            arena_selected++;
        else if ( Input->KbdLastHit == Input::KC_RETURN )
        {
            StartArena();
            return;
        }
        else if ( Input->KbdLastHit == Input::KC_ESCAPE )
        {
            CloseArenaMenu();
            return;
        }
        else
            return;
    }

    PopulateArenaPage();
}
