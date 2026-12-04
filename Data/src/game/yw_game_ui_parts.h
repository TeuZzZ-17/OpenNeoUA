// Internal declarations shared by yw_game_ui.cpp and the files split from it.
// Not a public interface: include it only from those files.
#ifndef GAME_YW_GAME_UI_PARTS_INCLUDED
#define GAME_YW_GAME_UI_PARTS_INCLUDED

// Included after the full include list of those files, so it carries no includes of its own.


extern GuiBase *dword_5BAFAC;
extern int dword_5BAF9C;
extern GuiList lstvw2;
extern int dword_5BAFA0;
extern int dword_5BAFA4;
extern int dword_5BAFA8;
extern GuiList exit_menu;
extern int dword_5C8B78;
extern int dword_5C8B80;
extern int dword_5C8B84;
extern int dword_5C8B88;
extern squadMan squadron_manager;
extern yw_infolog info_log;
extern tehMap robo_map;
extern NC_STACK_ypaworld *dword_5BAA60; // For sort func;
extern bzd bzda;

#endif // GAME_YW_GAME_UI_PARTS_INCLUDED
