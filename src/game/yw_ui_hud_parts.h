// Internal declarations shared by yw_ui_hud.cpp and the files split from it.
// Not a public interface: include it only from those files.
#ifndef GAME_YW_UI_HUD_PARTS_INCLUDED
#define GAME_YW_UI_HUD_PARTS_INCLUDED

// Included after the full include list of those files, so it carries no includes of its own.


SDL_Color yw_GetNeutralSelectionShadowColor();
float yw_GetWorldUiMaxDistance();
float yw_GetWorldUiFadeStart(float maxDistance);
uint8_t yw_GetWorldUiOpacity(NC_STACK_ypaworld *yw, const vec3d &worldPos);
void yw_RenderVector2D(NC_STACK_ypaworld *yw, UAskeleton::Data *wire, float posX, float posY, float m00, float m01, float m10, float m11, float scaleX, float scaleY, SDL_Color coloooor, wis_color_func color_func, wis_color_func color_func2, bool aspectCorrection, const World::TVisualTint *wireframeTint);
void yw_RenderHUDInfo(NC_STACK_ypaworld *yw, sklt_wis *wis, CmdStream *cur, float xpos, float ypos, NC_STACK_ypabact *bact, int vhclid, int flag);
void yw_DrawWorldKillMarks(int centerX, int tipY, uint8_t marks, SDL_Color color);
void yw_RenderHUDTarget(NC_STACK_ypaworld *yw, sklt_wis *wis);

#endif // GAME_YW_UI_HUD_PARTS_INCLUDED
