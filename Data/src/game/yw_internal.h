// Internal ypaworld structures shared between the yw*.cpp files (sector collision, visual tint...).
#ifndef  YWINT_H_INCLUDED
#define YWINT_H_INCLUDED

#include <string>
#include <vector>

namespace World { struct TVisualTint; }

namespace World { namespace Crater { class PolygonGrid; } }

struct TSectorCollision
{
    NC_STACK_skeleton *sklt = nullptr;
    vec3d pos;
    Common::Point Cell;
    int16_t CollisionType = 0;
    int16_t Flags = 0;
    // OpenNeoUA custom: set on a terrain crater copy; finds the polygons under a
    // ray or sphere so the many small crater polygons are not all tested.
    const World::Crater::PolygonGrid *craterGrid = nullptr;
};

// For rendering
struct TRenderingSector
{
    cellArea *p_cell = nullptr;
    int dword4 = 0;
    int dword8 = 0;
};


int yw_InitNetwork(NC_STACK_ypaworld *yw);

// Project a camera-space debug segment, clipping against the near plane and viewport.
bool yw_ProjectDebugSegment(vec3d a, vec3d b, const mat4x4f &projection, float nearZ,
                            int width, int height, Common::Line *out);




int loadTOD(NC_STACK_ypaworld *yw, const char *fname);
int writeTOD(NC_STACK_ypaworld *yw, const char *fname, int tod);

void DrawBriefingObject(NC_STACK_ypaworld *yw, TBriefengScreen *brf, TInputState *struc, int elapsed);
void ypaworld_func158__DrawVehicle(NC_STACK_ypaworld *yw, TBriefengScreen *brf, TInputState *struc);

void set_keys_vals(NC_STACK_ypaworld *yw);
void yw_draw_input_list(NC_STACK_ypaworld *yw, UserData *usr);

int yw_loadSky(NC_STACK_ypaworld *yw, const std::string &skyname);



void listLocaleDir(UserData *usr, const char *dirname);
std::string RendererNotice();



void PlayIntroMovie(NC_STACK_ypaworld *yw);

void ypaworld_func156__sub1(UserData *usr);





void yw_calcPlayerScore(NC_STACK_ypaworld *yw);

int sub_4DA41C(NC_STACK_ypaworld *yw, TLevelDescription *mapp, const char *fname);

void ypaworld_func158__sub4__sub1__sub4(NC_STACK_ypaworld *yw, UserData *usr, TInputState *inpt);

NC_STACK_base *load_set_base();

int sub_44A12C(NC_STACK_ypaworld *yw, NC_STACK_base *base);
int yw_parse_lego(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil, NC_STACK_base *base);
int yw_parse_subSect(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);
int yw_parse_sektor(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);
int sub_44A97C(NC_STACK_ypaworld *yw, NC_STACK_base *base);

NC_STACK_bitmap * sub_44816C(NC_STACK_bitmap *src, const char *name);

void ypaworld_func158__sub3(NC_STACK_ypaworld *yw, UserData *usr);

void sub_46D0F8(const std::string &path);





int yw_write_callSign(NC_STACK_ypaworld *yw, const char *filename, const char *callsign);
int yw_write_user(FSMgr::FileHandle *fil, UserData *usr);
int yw_write_input(FSMgr::FileHandle *fil, UserData *usr);
int yw_write_sound(FSMgr::FileHandle *fil, UserData *usr);
int yw_write_video(FSMgr::FileHandle *fil, UserData *usr);
int yw_write_level_status(FSMgr::FileHandle *fil, NC_STACK_ypaworld *yw, int lvlid);
int yw_write_levels_statuses(FSMgr::FileHandle *fil, NC_STACK_ypaworld *yw);
int yw_write_buddies(FSMgr::FileHandle *fil, NC_STACK_ypaworld *yw);
int yw_write_shell(FSMgr::FileHandle *fil, UserData *usr);
int yw_write_item_modifers(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);
void yw_write_workshop(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);

void sb_0x44ac24(NC_STACK_ypaworld *yw);





int sb_0x451034(NC_STACK_ypaworld *yw);
void splashScreen_OutText(NC_STACK_ypaworld *yw, const std::string &txt, int x, int y);


void ypaworld_func2__sub0__sub0(NC_STACK_ypaworld *yw);
void ypaworld_func2__sub0__sub1(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact1, NC_STACK_ypabact *bact2);







void create_squad_man(NC_STACK_ypaworld *yw);
bool yw_IsPriorityGameplayUiOpen();
void yw_FinalizePriorityGameplayUi(NC_STACK_ypaworld *yw);
void sb_0x4d7c08__sub0(NC_STACK_ypaworld *yw);

void draw_tooltip(NC_STACK_ypaworld *yw, const SDL_Color *uiAccent = nullptr);

void sub_4C40AC(NC_STACK_ypaworld *yw);


class squadMan: public GuiList
{
public:
    std::array<NC_STACK_ypabact *, 24> squads;
    // Display-only mapping back to _cmdrsRemap. -1 is the Host Station and -2
    // is an empty row. The mapping supports the modern layout while display
    // order remains the vanilla Host Station plus stable _cmdrsRemap order.
    std::array<int, 24> squadRemapIndices = {};
    int field_2A8 = 0;
    int field_2AC = 0;
    int field_2B0 = 0;
    int field_2B4 = 0;
    int field_2B8 = 0;
    NC_STACK_ypabact *field_2BC = nullptr;
    int16_t field_2C0 = 0;
    int16_t field_2C2 = 0;
    int16_t field_2C4 = 0;
    int16_t field_2C6 = 0;
    int16_t field_2C8 = 0;
    int16_t field_2CA = 0;
    int field_2CC = 0;
    int field_2D0 = 0;
    int field_2D4 = 0;
    int field_2D8 = 0;
    int field_2DC = 0;
    uint32_t aggressionCommandID = 0;
    bool draggingWholeSquad = false;
};

class energPanel : public GuiBase
{
public:
    int field_1CC = 0;
    int field_1D0 = 0;
    int field_1D4 = 0;
    int field_1D8 = 0;
    int field_1DC = 0;
    int field_1E0 = 0;
    int field_1E4 = 0;
};

struct bzd_t1
{
    int i = 0;
    int d = 0;
};

class bzd : public GuiBase
{
public:
    int field_1CC = 0;
    int field_1D0 = 0;
    int field_1D4 = 0;
    int field_1D8 = 0;
    uint8_t field_1DC[256] = {0};
    uint8_t field_2DC[256] = {0};
    uint8_t field_3DC[256] = {0};
    bzd_t1 field_4DC[512];
    int field_8DC = 0;
    int field_8E0 = 0;
    int field_8E4 = 0;
    int field_8E8 = 0;
    int field_8EC = 0;
    int field_8F0 = 0;
    int field_8F4 = 0;
    int field_8F8 = 0;
    int field_8FC = 0;
    int field_900 = 0;
    int field_904 = 0;
    int field_908 = 0;
    int field_90C = 0;
    int field_910 = 0;
    int field_914 = 0;
    int field_918 = 0;
    int field_91C = 0;
    int field_920 = 0;
    // OpenNeoUA: Genesis list scroll row, restored when the shared list reopens.
    int genesisListFirstShownEntry = 0;
};

struct inflog_msg
{
    int id = 0;
    int field_4 = 0;
    int field_8 = 0;
    std::string txt;
};

class yw_infolog : public GuiList
{
public:
    int field_248 = 0;
    int field_24C = 0;
    int field_250 = 0;
    int field_254 = 0;
    int msg_count = 0;
    inflog_msg msgs[64];
    uint32_t field_255C = 0;
    int field_2560 = 0;
    int field_2564 = 0;
    int field_2568 = 0;
    int field_256C = 0;
};

class tehMap : public GuiBase
{
public:
    int16_t field_1CC = 0;
    int16_t field_1CE = 0;
    int16_t field_1D0 = 0;
    int16_t field_1D2 = 0;
    int16_t field_1D4 = 0;
    int16_t field_1D6 = 0;
    float field_1D8 = 0.0f;
    float field_1DC = 0.0f;
    float field_1E0 = 0.0f;
    float field_1E4 = 0.0f;
    int field_1E8 = 0;
    uint8_t field_1EC = 0;
    uint8_t field_1ED = 0;
    uint8_t field_1EE = 0;
    int32_t MapViewMask = 0;
    int field_1F0 = 0;
    int field_1F4 = 0;
    int field_1F8 = 0;
    int field_1FC = 0;
    int field_200 = 0;
    int field_204 = 0;
    int16_t field_208 = 0;
    int16_t field_20A = 0;
    int16_t field_20C = 0;
    int16_t field_20E = 0;
    int16_t field_210 = 0;
    int16_t field_212 = 0;
    int16_t field_214 = 0;
    int16_t field_216 = 0;
    int16_t field_218 = 0;
    int16_t field_21A = 0;
    int16_t field_21C = 0;
    int16_t field_21E = 0;
    float field_220 = 0.0f;
    float field_224 = 0.0f;
    int field_228 = 0;
    int field_22C = 0;
    int field_230 = 0;
    int field_234 = 0;
    int field_238 = 0;
    int field_23C = 0;
    int field_240 = 0;
    int field_244 = 0;
    int field_248 = 0;
    int field_24C = 0;
    int field_250 = 0;
    float field_254 = 0.0f;
    float field_258 = 0.0f;
    float field_25C = 0.0f;
    float field_260 = 0.0f;
    float field_264 = 0.0f;

    // OpenNeoUA vanilla-map modernization: title-bar controls, fullscreen toggle
    // and session-local tactical markers.
    bool markerMode = true;
    bool maximized = false;
    bool restoreRectValid = false;
    int restoreX = 0;
    int restoreY = 0;
    int restoreW = 0;
    int restoreH = 0;
    std::vector<vec2d> customMarkers;
    int markerDragIndex = -1;
    uint32_t zoomInFlashUntil = 0;
    uint32_t zoomOutFlashUntil = 0;

    CmdStream t1_cmdbuf_1;
    CmdStream t1_cmdbuf_2;
    CmdStream t1_cmdbuf_3;
};

struct debrif_t1
{
    int owner = 0;
    int status = 0;
};


void ypaworld_func64__sub7(NC_STACK_ypaworld *yw, TInputState *inpt);
void ypaworld_func64__sub8(NC_STACK_ypaworld *yw);
void ypaworld_func64__sub14(NC_STACK_ypaworld *yw);

void ypaworld_func64__sub15(NC_STACK_ypaworld *yw);
void ypaworld_func64__sub16(NC_STACK_ypaworld *yw);
void ypaworld_func64__sub17(NC_STACK_ypaworld *yw);

int sub_47B388(int a1, const std::string &a2);

void sb_0x4d7c08__sub0__sub0(NC_STACK_ypaworld *yw);


using wis_color_func = void ( *)(NC_STACK_ypaworld *, float, float, float, float, SDL_Color *, SDL_Color *);

int sb_0x4d7c08__sub0__sub0__sub0(NC_STACK_ypaworld *yw);
void sb_0x4d7c08__sub0__sub4(NC_STACK_ypaworld *yw);
void yw_RenderHUDTarget(NC_STACK_ypaworld *yw, sklt_wis *wis);

void yw_RenderCursorOverUnit(NC_STACK_ypaworld *yw, NC_STACK_ypabact *bact);


void yw_RenderHUDRadare(NC_STACK_ypaworld *yw);
void sb_0x4d7c08__sub0__sub2(NC_STACK_ypaworld *yw);


void ypaworld_func64__sub6(NC_STACK_ypaworld *yw);

void ypaworld_func64__sub21(NC_STACK_ypaworld *yw, TInputState *arg);




int ypaworld_func64__sub4(NC_STACK_ypaworld *yw, base_64arg *arg);
void ypaworld_func64__sub2(NC_STACK_ypaworld *yw);
void ypaworld_func64__sub19(NC_STACK_ypaworld *yw);
void ypaworld_func64__sub9(NC_STACK_ypaworld *yw);

void ypaworld_func64__sub3(NC_STACK_ypaworld *yw);


void FFeedback_Update(NC_STACK_ypaworld *yw);
void sb_0x447720(NC_STACK_ypaworld *yw, TInputState *inpt);
void recorder_update_time(NC_STACK_ypaworld *yw, int dtime);
void recorder_write_frame(NC_STACK_ypaworld *yw);

int yw_write_levelnum(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);
void yw_write_ownermap(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);
void yw_write_buildmap(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);
void yw_write_energymap(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);
int yw_write_units(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);
int yw_write_wunderinfo(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);
int yw_write_kwfactor(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);
int yw_write_globals(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil, bool isFinalSave = false);
int yw_write_superbomb(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);
int yw_write_history(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);
int yw_write_masks(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil);

void sub_471AB8(NC_STACK_ypaworld *yw);
void sub_47DB04(NC_STACK_ypaworld *yw, char a2);

void ypaworld_func151__sub1(NC_STACK_ypaworld *yw);

NC_STACK_bitmap * loadDisk_screen(NC_STACK_ypaworld *yw);
void draw_splashScreen(NC_STACK_ypaworld *yw, NC_STACK_bitmap *splashScreen);

void yw_RenderVector2D(NC_STACK_ypaworld *yw, UAskeleton::Data *wire, float a3, float a4, float a5, float a6, float a7, float a8, float a9, float a10, SDL_Color coloooor, wis_color_func color_func, wis_color_func color_func2, bool aspectCorrection = false, const World::TVisualTint *wireframeTint = nullptr);
void yw_debriefUpdate(NC_STACK_ypaworld *yw, TInputState *inpt);

int sub_4C885C();
void sub_4476AC(NC_STACK_ypaworld *yw);

int recorder_create_camera(NC_STACK_ypaworld *yw);
int recorder_go_to_frame(NC_STACK_ypaworld *yw, TGameRecorder *rcrd, int wanted_frame_id);
int recorder_open_replay(TGameRecorder *rcrd);
void recorder_stoprec(NC_STACK_ypaworld *yw);

void ypaworld_func163__sub1(NC_STACK_ypaworld *yw, TGameRecorder *rcrd, int a3);

void sub_4D0C24(NC_STACK_ypaworld *yw, const std::string &a1, const std::string &a2);


void sub_4D9550(NC_STACK_ypaworld *yw, int arg);
void sub_47C1EC(NC_STACK_ypaworld *yw, TMapGem *gemProt, int *a3, int *a4);

void yw_NetMsgHndlLoop(NC_STACK_ypaworld *yw);
void yw_NetDrawStats(NC_STACK_ypaworld *yw);
#endif
