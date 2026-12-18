// Genesis list keeps its scroll row when reopened, in both shared-list modes.
#include "game/yw.h"
#include "game/yw_game_ui_internal.h"
#include <cstdio>
#undef main

namespace {
int checks = 0, failures = 0;
void Check(bool ok, const char *label) { ++checks; if (!ok) { ++failures; std::printf("FAIL %s\n", label); } }
struct ProbeWorld : NC_STACK_ypaworld {};
}

int main()
{
    ProbeWorld world;
    TInputState input{};

    bzda = bzd();
    gui_lstvw.flags = 0;
    gui_lstvw.listFlags = 0;
    gui_lstvw.numEntries = 12;
    gui_lstvw.shownEntries = 5;
    gui_lstvw.selectedEntry = 8;
    world.GuiWinClose(&gui_lstvw);

    // A scrolled Genesis list remembers the row independently of the shared widget.
    gui_lstvw.firstShownEntries = 6;
    yw_RememberGenesisListScroll();
    Check(bzda.genesisListFirstShownEntry == 6, "Genesis scroll row is remembered");

    // Hotkey 2 opens the vehicle/building list and restores the scrolled row.
    bzda.field_1CC = 2;
    bzda.field_1D0 = 1;
    bzda.field_8E0 = 12;
    bzda.field_8F8 = 8;
    input.HotKeyID = 2;
    Check(ypaworld_func64__sub7__sub2__sub3(&world, &input) == 0, "hotkey 2 handled");
    Check(gui_lstvw.IsOpen(), "Genesis list opens with hotkey 2");
    Check(gui_lstvw.firstShownEntries == 6, "hotkey 2 restores the Genesis scroll row");
    Check(bzda.field_1D0 == 2, "hotkey 2 keeps vehicle list mode");
    world.GuiWinClose(&gui_lstvw);

    // Another user resets the shared widget to the top; Genesis keeps its own row.
    gui_lstvw.firstShownEntries = 0;
    input = TInputState{};
    input.HotKeyID = 3;
    bzda.field_1CC = 4;
    bzda.field_1D0 = 1;
    Check(ypaworld_func64__sub7__sub2__sub3(&world, &input) == 0, "hotkey 3 handled");
    Check(gui_lstvw.IsOpen(), "Genesis list opens with hotkey 3");
    Check(gui_lstvw.firstShownEntries == 6, "hotkey 3 restores the Genesis scroll row");
    Check(bzda.field_1D0 == 4, "hotkey 3 uses vehicles-only Genesis mode");
    world.GuiWinClose(&gui_lstvw);

    std::printf("CHECKS %d FAILURES %d\n", checks, failures);
    return failures ? 1 : 0;
}
