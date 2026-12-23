// Gui::Root: window stack, input dispatch, timers and drawing of the new GUI widgets.
#ifndef GUI_ROOT_H_INCLUDED
#define GUI_ROOT_H_INCLUDED

#include <list>
#include <inttypes.h>
#include <SDL3/SDL.h>

#include "common/common.h"
#include "system/gpu.h"

namespace Gui
{
class Widget;

enum MICE_BUTTONS
{
    MICE_LEFT   = (1 << 0),
    MICE_RIGHT  = (1 << 1),
    MICE_MIDDLE = (1 << 2),
};

class WidgetList: public std::list<Widget *>
{
public:
    iterator find(Widget *w);
    bool MoveToFirst(Widget *w);
};

// Texture of a hardware-drawn widget, filled again from its surface every frame.
// One texture is enough: the GPU layer keeps the image each draw has used.
struct StreamTex
{
    Common::Point Size;
    GPU::TextureId Tex = 0;

    ~StreamTex();
    void Stream(SDL_Surface *surface);
};

struct Timer
{
    enum
    {
        CODE_ANY = 0,
    };

    uint32_t ID = 0;
    uint64_t  EndTime = 0;
    uint32_t WidgetID = 0;
    uint32_t Code = 0;

    Timer()
    : ID(0)
    , EndTime(0)
    , WidgetID(0)
    , Code(CODE_ANY)
    {}

    Timer(uint32_t id, uint32_t time, uint32_t wid, uint32_t cod = CODE_ANY)
    : ID(id)
    , EndTime(time)
    , WidgetID(wid)
    , Code(cod)
    {}
};


class Root
{
public:
    enum
    {
        LAYER_UNK    = 0,
        LAYER_NORMAL = 1,
        LAYER_FRONT  = 2,
        LAYER_BACK   = 3,
    };
public:
    uint32_t GetNextId();

    void SetHwCompose(bool hw)
    {
        _hwRender = hw;
    }

    void AddWidget(Widget *w, bool top = true);
    void RemoveWidget(Widget *w);
    void Draw(SDL_Surface *screen);

    bool MouseDown(Common::Point pos, int button, int clkNum = 1);
    bool MouseMove(Common::Point pos, Common::Point relMove);
    bool MouseUp(Common::Point pos, int button, int clkNum = 1);

    void RootWidgetToFront(Widget *w);
    void ChangeFocus(Widget *w);
    void StartDragging(Widget *w);
    void StopHoldingMouse();

    void SetScreenSize(Common::Point sz);
    Common::Point GetScreenSize();

    Widget *FindByPos(const Common::Point &pos);

    Widget *FindByMouse(const Common::Point &pos);

    Widget *FindByID(uint32_t id, bool enabled = true);

    uint32_t TimerAdd(uint32_t wID, uint32_t time, uint32_t code = Timer::CODE_ANY);

    int TimerDeleteByWidget(uint32_t wID, uint32_t code = Timer::CODE_ANY); // By widget ID

    void TimersUpdate(uint32_t dtime);

    void HwCompose();

protected:
    Root() {};
    ~Root();

    Widget *_FindByPos(WidgetList &lst, const Common::Point& pos);
    Widget *_FindByMouse(WidgetList &lst, const Common::Point& pos);
    Widget *_FindByID(WidgetList &lst, uint32_t id, bool enabled = true);
    void DrawWidget(SDL_Surface *screen, Common::Rect space, Common::Point parentOffset, Widget *w, uint32_t alph = 255);

    WidgetList& GetLayerList(int l);

    bool CheckEnable(Widget *w);
    void ValidateWidgets();

    void UpdateWidgetOnMice(Widget *w);

    int _TimerDeleteByWidget(std::list<Timer> &list, uint32_t wID, uint32_t code); // By widget ID

    void ModAlpha(SDL_Surface *surf, Common::Rect space, uint8_t alpha);

    void HwPrepareWidget(Widget *w);
    void HwRenderWidget(Widget *w);

    SDL_Surface *CreateScreenFmtSurface(uint32_t w, uint32_t h);

public:
    static Root Instance;
protected:

    uint32_t            _nextId = 1;
    WidgetList          _normal;
    WidgetList      _foreground;
    WidgetList      _background;
    WidgetList          _modals;
    Widget*            _focused = nullptr;
    Widget*             _miceOn = nullptr;
    Widget*           _dragging = nullptr;
    Common::Point      _dragPos;
    Common::Point      _micePos;
    int                _buttons = 0;

    /** Timer things **/
    uint32_t       _nextTimerID = 1;
    uint64_t         _timeStamp = 0;
    std::list<Timer>    _timers;
    std::list<Timer> _timersNew;
    bool           _timersToNew = false;

    bool              _hwRender = false;

    Common::Point      _screenSize;

    SDL_Surface       *_dirtSurface = nullptr;
};

static constexpr Root &Instance = Root::Instance;

}

#endif
