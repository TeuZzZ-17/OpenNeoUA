// NC_STACK_ypaworld: the game world (levels, sectors, units, GUI state, settings). Most game code hangs off this
// class.
#ifndef YW_H_INCLUDED
#define YW_H_INCLUDED

#include <string.h>
#include <array>
#include <cstdint>
#include <list>
#include <map>
#include <set>
#include <memory>
#include <string>
#include <vector>

#include "common/types.h"
#include "common/memstream.h"

#include "common/plane.h"

#include "system/gfx.h"
#include "system/inpt.h"
#include "system/sound.h"
#include "nucleus/bitmap.h"
#include "nucleus/ilbm.h"
#include "nucleus/base.h"
#include "nucleus/sklt.h"
#include "platform/wav.h"
#include "game/ypabact.h"
#include "game/ypamissile.h"
#include "game/ypagun.h"
#include "game/workshop_rules.h"

#include "gui/lstvw.h"
#include "common/listnode.h"

#include "world/consts.h"
#include "world/protos.h"
#include "world/tools.h"
#include "world/parsers.h"
#include "world/saveparsers.h"
#include "world/nparticle.h"
#include "world/grounddecal_smoke.h"
#include "world/grounddecal_profile.h"
#include "world/terraincrater.h"

#include "gui/uamsgbox.h"

#include "world/luaevents.h"
#include "locale/locale.h"



// Internal maximum for the automatically calculated centered sector window.
// The window remains odd-sized and is derived from gfx.skydistance.
inline constexpr int YW_RENDER_SECTORS_MAX = 99;

// Advanced Graphics Settings UI bounds/defaults for existing runtime controls.
constexpr int32_t YW_PARTICLE_LIMIT_UI_MAX = 20000;
constexpr int32_t YW_PARTICLE_LIMIT_UI_DEFAULT = 9000;

// Keep extra world sectors behind the visible sky horizon. This prevents the
// terrain edge from becoming visible when the viewer is high, near a sector
// boundary or looking diagonally across the map.
constexpr int32_t YW_SKY_HORIZON_SECTOR_MARGIN = 2;

// gfx.skydistance is the horizontal radius of the player-centered sky horizon.
// 3000 matches the legacy OpenUA reference scale; the menu stores this control
// in 100-world-unit steps so it can cover modern long-view configurations
// without exceeding the legacy 16-bit slider value.
constexpr int32_t YW_SKY_HORIZON_DISTANCE_MIN = 1200;
constexpr int32_t YW_SKY_HORIZON_DISTANCE_MAX = 60000;
constexpr int32_t YW_SKY_HORIZON_DISTANCE_REFERENCE = 3000;
constexpr int32_t YW_SKY_HORIZON_DISTANCE_UI_STEP = 100;

// Vertical sky-dome offset exposed by Advanced Graphics Settings.
// -550 is the original world default; the wider range is intentionally kept
// editable for custom sky assets while remaining well inside int16 slider limits.
constexpr int32_t YW_SKY_HEIGHT_MIN = -3000;
constexpr int32_t YW_SKY_HEIGHT_MAX = 3000;
constexpr int32_t YW_SKY_HEIGHT_DEFAULT = -550;

// Reach and horizontal direction of shadows from the camera (world units, 0 = off).
constexpr int32_t YW_SHADOW_DISTANCE_MIN = 0;
constexpr int32_t YW_SHADOW_DISTANCE_MAX = 12000;
constexpr int32_t YW_SHADOW_ANGLE_MIN = 0;
constexpr int32_t YW_SHADOW_ANGLE_MAX = 360;
constexpr int32_t YW_SHADOW_ANGLE_DEFAULT = 130;

class NC_STACK_ypaworld;
class NC_STACK_button;
class NC_STACK_windp;

struct TAttackOrderFeedbackEntry
{
    uint32_t SquadCommandID = 0;
    uint8_t SquadOwner = 0;
    int32_t TargetGid = 0;
    uint32_t StartTime = 0;
};

struct TLego;
struct TSubSectorDesc;
struct TSectorDesc;
struct map_event;
struct uamessage_base;
struct uamessage_vhclData;
struct uamessage_vhclDataE;
struct uamessage_vhclDataI;


struct TSectorCollision;
class ModelPreview;
struct DatabaseSession;
struct DatabaseLayout;

namespace UIWidgets {
    enum ABOUT_WIDGET_IDS { ABOUT_BTN_BACK = 2201, ABOUT_UP_BACK = 2202 };
    enum MAIN_MENU_WIDGET_IDS{
        BTN_SAVE_LOAD = 1001,
        BTN_INPUT_SETTINGS = 1003,
        BTN_OPTIONS = 1004,
        BTN_QUIT = 1007,
        BTN_ABOUT = 1008,
        BTN_MULTIPLAYER = 1016,
        BTN_HELP = 1017,
        BTN_SINGLE_PLAYER = 1018,
        BTN_WORKSHOP = 1019

    };
    enum MAIN_MENU_EVENT_IDS{
        ALL_DOWN = 1251,
        BTN_SINGLE_PLAYER_UP = 1024,
        BTN_MULTIPLAYER_UP = 1022,
        BTN_INPUT_SETTINGS_UP = 1007,
        BTN_OPTIONS_UP = 1005,
        BTN_SAVE_LOAD_UP = 1001,
        BTN_ABOUT_UP = 1011,
        BTN_HELP_UP = 1025,
        BTN_QUIT_UP = 1013,
        BTN_WORKSHOP_UP = 1026
    };
    enum NETWORK_MENU_WIDGET_IDS{
        TXT_MENU_TITLE = 1204,
        TXT_MENU_DESCR_LINE1 = 1222,
        TXT_MENU_DESCR_LINE2 = 1223,
        BTN_CREATE_SESSTION = 1202,
        TXTBOX = 1200
    };

    // OpenNeoUA: Database screen widget and event IDs (range 2000-2079)
    enum DATABASE_WIDGET_IDS {
        DB_BTN_UNITS      = 2001,
        DB_BTN_PURCHASE   = 2002,
        DB_BTN_BUILDINGS  = 2003,
        DB_BTN_PREV       = 2004,
        DB_BTN_BACK       = 2005,
        DB_BTN_NEXT       = 2006,
        // List rows (left panel) — these are TYPE_BUTTON for click selection
        DB_LINE_0         = 2010,
        DB_LINE_1         = 2011,
        DB_LINE_2         = 2012,
        DB_LINE_3         = 2013,
        DB_LINE_4         = 2014,
        DB_LINE_5         = 2015,
        DB_LINE_6         = 2016,
        DB_LINE_7         = 2017,
        DB_LINE_8         = 2018,
        DB_LINE_9         = 2019,
        DB_LINE_10        = 2020,
        DB_LINE_11        = 2021,
        DB_LINE_12        = 2022,
        DB_LINE_13        = 2023,
        DB_LINE_14        = 2024,
        DB_LINE_15        = 2025,
        DB_LINE_16        = 2026,
        DB_LINE_17        = 2027,
        DB_LINE_18        = 2028,
        DB_LINE_19        = 2029,
        DB_LINE_20        = 2030,
        DB_LINE_21        = 2031,
        DB_LINE_22        = 2032,
        // Page label (left panel header)
        DB_LABEL_PAGE     = 2033,

    };
    enum DATABASE_EVENT_IDS {
        DB_UP_UNITS       = 2101,
        DB_UP_PURCHASE    = 2102,
        DB_UP_BUILDINGS   = 2103,
        DB_UP_PREV        = 2104,
        DB_UP_BACK        = 2105,
        DB_UP_NEXT        = 2106,
        // Row click events: DB_UP_LINE_BASE + k
        DB_UP_LINE_BASE   = 2110,
    };

}

namespace World
{

enum
{
    FRACTION_MAXCOUNT = 8,
};

enum BLIST_TYPES
{
    BLIST_UNITS = 1, // Used in world for store all bacts
    BLIST_CACHE = 2, // Used in world for store cached dead bacts
    BLIST_KIDS  = 3, // Used in bact class for store kid units
};

enum OWNERID
{
    OWNER_NOCHANGE  = -2,
    OWNER_RECALC    = -1,
    OWNER_UNKNOW    = 0,
    OWNER_0         = 0,
    OWNER_1         = 1,
    OWNER_RESIST    = OWNER_1,
    OWNER_RESIST_BIT = (1 << OWNER_RESIST),
    OWNER_2         = 2,
    OWNER_SULG      = OWNER_2,
    OWNER_SULG_BIT  = (1 << OWNER_SULG),
    OWNER_3         = 3,
    OWNER_MYKO      = OWNER_3,
    OWNER_MYKO_BIT  = (1 << OWNER_MYKO),
    OWNER_4         = 4,
    OWNER_TAER      = OWNER_4,
    OWNER_TAER_BIT  = (1 << OWNER_TAER),
    OWNER_5         = 5,
    OWNER_BLACK     = OWNER_5,
    OWNER_BLACK_BIT  = (1 << OWNER_BLACK),
    OWNER_6         = 6,
    OWNER_GHOR      = OWNER_6,
    OWNER_GHOR_BIT  = (1 << OWNER_GHOR),
    OWNER_7         = 7,
};

enum COLOR_IDS
{
	COLOR_OWNER_0 = 0,
	COLOR_OWNER_1 = 1,
	COLOR_OWNER_2 = 2,
	COLOR_OWNER_3 = 3,
	COLOR_OWNER_4 = 4,
	COLOR_OWNER_5 = 5,
	COLOR_OWNER_6 = 6,
	COLOR_OWNER_7 = 7,

	COLOR_MAP_DIRECTION 	= 8,
	COLOR_MAP_PRIMTARGET 	= 9,
	COLOR_MAP_SECTARGET 	= 10,
	COLOR_MAP_COMMANDER 	= 11,
	COLOR_MAP_DRAGBOX 		= 12,
	COLOR_MAP_VIEWER 		= 13,

	COLOR_HUD_WEAPON_0 			= 20,
	COLOR_HUD_COMPASS_CMDVEC_0 	= 21,
	COLOR_HUD_COMPASS_PRIMTGT_0 = 22,
	COLOR_HUD_COMPASS_LOCKTGT_0 = 23,
	COLOR_HUD_COMPASS_0 		= 24,
	COLOR_HUD_VEHICLE_0 		= 25,
	COLOR_HUD_VISOR_MG_0 		= 26,
	COLOR_HUD_VISOR_LOCKED_0 	= 27,
	COLOR_HUD_VISOR_AUTONOM_0 	= 28,

	COLOR_HUD_WEAPON_1 			= 29,
	COLOR_HUD_COMPASS_CMDVEC_1 	= 30,
	COLOR_HUD_COMPASS_PRIMTGT_1 = 31,
	COLOR_HUD_COMPASS_LOCKTGT_1 = 32,
	COLOR_HUD_COMPASS_1 		= 33,
	COLOR_HUD_VEHICLE_1 		= 34,
	COLOR_HUD_VISOR_MG_1 		= 35,
	COLOR_HUD_VISOR_LOCKED_1 	= 36,
	COLOR_HUD_VISOR_AUTONOM_1 	= 37,

	COLOR_BRIEF_LINES 	= 50,

	COLOR_TEXT_DEFAULT 		= 60,
	COLOR_TEXT_LIST 		= 61,
	COLOR_TEXT_LIST_SEL		= 62,
	COLOR_TEXT_TOOLTIP		= 63,
	COLOR_TEXT_MESSAGE		= 64,
	COLOR_TEXT_HUD			= 65,
	COLOR_TEXT_BRIEFING		= 66,
	COLOR_TEXT_DEBRIEFING	= 67,
	COLOR_TEXT_BUTTON		= 68,

	COLOR_MAX_NUMBER		= 70,
};

enum MOVIE_IDS
{
	MOVIE_INTRO		= 0,
	MOVIE_LOSE		= 1,
	MOVIE_WIN		= 2,
	MOVIE_USER		= 3,
	MOVIE_GHOR		= 4,
	MOVIE_TAER		= 5,
	MOVIE_MYK		= 6,
	MOVIE_SULG		= 7,
	MOVIE_BLACK		= 8,

	MOVIE_MAX_NUMBER = 9
};

enum PREFERENCES_FLAGS
{
    PREF_JOYDISABLE     =  (1 << 0), //    4,
    PREF_FFDISABLE      =  (1 << 1), //    8,
    PREF_ENEMYINDICATOR =  (1 << 2), // 0x20,
    PREF_SOFTMOUSE      =  (1 << 3), // 0x40,
    PREF_CDMUSICDISABLE =  (1 << 4), // 0x100,
    PREF_ALTJOYSTICK    =  (1 << 5), // 0x200,
};

enum INPUT_BIND
{
    INPUT_BIND_TYPE_BUTTON        = 1,
    INPUT_BIND_TYPE_SLIDER        = 2,
    INPUT_BIND_TYPE_HOTKEY        = 3,

    INPUT_BIND_PAUSE      = 1,
    INPUT_BIND_QUIT       = 2,
    INPUT_BIND_DRIVE_DIR  = 3,
    INPUT_BIND_DRIVE_SPEED= 4,
    INPUT_BIND_GUN_HEIGHT = 5,
    INPUT_BIND_FLY_HEIGHT = 6,
    INPUT_BIND_FLY_SPEED  = 7,
    INPUT_BIND_FLY_DIR    = 8,
    INPUT_BIND_BRAKE      = 9,
    INPUT_BIND_FIRE       = 10,
    INPUT_BIND_SWITCH_WEAPON = 11,
    INPUT_BIND_GUN        = 12,
    INPUT_BIND_SET_COMM   = 13,
    INPUT_BIND_HUD        = 14,
    INPUT_BIND_AUTOPILOT  = 15,
    INPUT_BIND_ORDER      = 16,
    INPUT_BIND_NEW        = 17,
    INPUT_BIND_ADD        = 18,
    INPUT_BIND_SQ_MANAGE  = 19,
    INPUT_BIND_AGGR_1     = 20,
    INPUT_BIND_AGGR_2     = 21,
    INPUT_BIND_AGGR_3     = 22,
    INPUT_BIND_AGGR_4     = 23,
    INPUT_BIND_AGGR_5     = 24,
    INPUT_BIND_MAP        = 25,
    INPUT_BIND_WAPOINT    = 26,
    INPUT_BIND_LANDLAYER  = 27,
    INPUT_BIND_OWNER      = 28,
    INPUT_BIND_HEIGHT     = 29,
    INPUT_BIND_MINIMAP    = 30,
    INPUT_BIND_LOCKVIEW   = 31,
    INPUT_BIND_ZOOMIN     = 32,
    INPUT_BIND_ZOOMOUT    = 33,
    INPUT_BIND_LOG_WND    = 34,
    INPUT_BIND_CONTROL    = 35,
    INPUT_BIND_LAST_SEAT  = 36,
    INPUT_BIND_ATTACK     = 37,
    INPUT_BIND_TO_HOST    = 38,
    INPUT_BIND_TO_COMM    = 39,
    INPUT_BIND_NEXT_UNIT  = 40,
    INPUT_BIND_NEXT_COMM  = 41,
    INPUT_BIND_LAST_MSG   = 42,
    INPUT_BIND_TO_ALL     = 43,
    INPUT_BIND_HELP       = 44,
    INPUT_BIND_ANALYZER   = 45,
    // Reserved legacy POV/cockpit toggle slot. OpenNeoUA keeps the numeric ID for profile compatibility,
    // but the action is retired and no longer exposed or processed.
    INPUT_BIND_COCKPIT_CAMERA = 46,
    INPUT_BIND_SPRINT     = 47,
    INPUT_BIND_CAMFIRE    = 48,
    INPUT_BIND_PLACE_MAP_MARKER = 49,
    // OpenNeoUA: remappable homing-primary-target cycle. Appended to preserve every existing input ID.
    INPUT_BIND_CYCLE_TARGET = 50,
    // OpenNeoUA: contextual player Alternative View. Appended; existing input IDs stay stable.
    INPUT_BIND_ALTERNATIVE_VIEW = 51,
    // OpenNeoUA: remappable runtime toggle for the player-only UFO Spy UI.
    INPUT_BIND_TOGGLE_UFO_SPY_UI = 52,
    // OpenNeoUA: remappable Tactical Map focus/lock toggle. Appended so existing
    // profile binding IDs remain stable.
    INPUT_BIND_MAP_FOCUS = 53,
    // OpenNeoUA: remappable cockpit camera vehicle silhouette toggle. Appended so
    // existing profile binding IDs remain stable.
    INPUT_BIND_HIDE_VEHICLE = 54,

    INPUT_BIND_MAX        = 55,
};

// OpenNeoUA: fixed secondary shortcuts that intentionally coexist with the
// remappable primary binding shown in Input Settings. This is the single
// source of truth for both runtime handling and UI presentation: changing a
// fixed shortcut here changes both behavior and the text displayed in the
// menu. These are not serialized and do not add a second remappable slot.
enum INPUT_FIXED_SHORTCUT_KIND
{
    INPUT_FIXED_SHORTCUT_NONE = 0,
    INPUT_FIXED_SHORTCUT_KEY,
    INPUT_FIXED_SHORTCUT_WHEEL
};

struct TInputFixedShortcut
{
    INPUT_FIXED_SHORTCUT_KIND Kind = INPUT_FIXED_SHORTCUT_NONE;
    int16_t KeyCode = Input::KC_NONE;
    int8_t WheelDirection = 0;

    constexpr TInputFixedShortcut() = default;
    constexpr TInputFixedShortcut(INPUT_FIXED_SHORTCUT_KIND kind, int16_t keyCode, int8_t wheelDirection = 0)
        : Kind(kind), KeyCode(keyCode), WheelDirection(wheelDirection) {}
};

inline TInputFixedShortcut GetInputFixedShortcut(int32_t binding)
{
    switch ( binding )
    {
    case INPUT_BIND_FIRE:
        return TInputFixedShortcut(INPUT_FIXED_SHORTCUT_KEY, Input::KC_LMB);
    case INPUT_BIND_SWITCH_WEAPON:
        return TInputFixedShortcut(INPUT_FIXED_SHORTCUT_KEY, Input::KC_MMB);
    case INPUT_BIND_PLACE_MAP_MARKER:
        return TInputFixedShortcut(INPUT_FIXED_SHORTCUT_KEY, Input::KC_RMB);
    case INPUT_BIND_TOGGLE_UFO_SPY_UI:
        return TInputFixedShortcut(INPUT_FIXED_SHORTCUT_KEY, Input::KC_MMB);
    case INPUT_BIND_ZOOMIN:
        return TInputFixedShortcut(INPUT_FIXED_SHORTCUT_WHEEL, Input::KC_NONE, 1);
    case INPUT_BIND_ZOOMOUT:
        return TInputFixedShortcut(INPUT_FIXED_SHORTCUT_WHEEL, Input::KC_NONE, -1);
    default:
        return TInputFixedShortcut();
    }
}

inline bool IsFixedInputShortcutPressed(const TInputState *inpt, int32_t binding)
{
    if ( !inpt )
        return false;

    const TInputFixedShortcut shortcut = GetInputFixedShortcut(binding);
    if ( shortcut.Kind != INPUT_FIXED_SHORTCUT_KEY )
        return false;

    switch ( shortcut.KeyCode )
    {
    case Input::KC_LMB:
        return (inpt->ClickInf.flag & TClickBoxInf::FLAG_LM_DOWN) != 0;
    case Input::KC_RMB:
        return (inpt->ClickInf.flag & TClickBoxInf::FLAG_RM_DOWN) != 0;
    case Input::KC_MMB:
        return (inpt->ClickInf.flag & TClickBoxInf::FLAG_MM_DOWN) != 0;
    default:
        return inpt->KbdLastHit == shortcut.KeyCode;
    }
}

inline bool IsFixedInputShortcutHeld(int32_t binding)
{
    const TInputFixedShortcut shortcut = GetInputFixedShortcut(binding);
    return shortcut.Kind == INPUT_FIXED_SHORTCUT_KEY &&
           shortcut.KeyCode > Input::KC_NONE &&
           shortcut.KeyCode < Input::KC_MAX &&
           Input::Engine.GetKeyState(shortcut.KeyCode);
}

inline int32_t GetFixedInputShortcutWheelCount(int32_t binding, int32_t wheelDelta)
{
    const TInputFixedShortcut shortcut = GetInputFixedShortcut(binding);
    if ( shortcut.Kind != INPUT_FIXED_SHORTCUT_WHEEL || shortcut.WheelDirection == 0 )
        return 0;

    if ( wheelDelta * shortcut.WheelDirection <= 0 )
        return 0;

    return wheelDelta > 0 ? wheelDelta : -wheelDelta;
}

enum SOUND_ID
{
    SOUND_ID_VOLUME = 0,
    SOUND_ID_RIGHT  = 1,
    SOUND_ID_LEFT   = 2,
    SOUND_ID_BUTTON = 3,
    SOUND_ID_QUIT   = 4,
    SOUND_ID_SLIDER = 5,
    SOUND_ID_WELCOME = 6,
    SOUND_ID_MENUOPEN = 7,
    SOUND_ID_OVERLEVEL = 8,
    SOUND_ID_LEVELSEL = 9,
    SOUND_ID_TEXTAPPEAR = 10,
    SOUND_ID_OBJAPPEAR = 11,
    SOUND_ID_SECTCONQ = 12,
    SOUND_ID_VHCLDESTR = 13,
    SOUND_ID_BLDGCONQ = 14,
    SOUND_ID_TIMERCOUNT = 15,

    SOUND_ID_SELECT = 16,
    SOUND_ID_ERROR  = 17,
    SOUND_ID_ATTEN  = 18,
    SOUND_ID_SECRET = 19,
    SOUND_ID_PLASMA = 20,

    SOUND_ID_CHAT = 21,
    SOUND_ID_GEM_UNLOCK = 22,
    SOUND_ID_MAP_MARKER = 23,
    SOUND_ID_WORKSHOP_UPGRADE = 24,
    SOUND_ID_WORKSHOP_EQUIP = 25,
    SOUND_ID_WORKSHOP_PURCHASE = 26,

    SOUND_ID_MAX
};

enum GFX_FLAG
{
    GFX_FLAG_FARVIEW            = (1 << 0),
    GFX_FLAG_SKYRENDER          = (1 << 1),
    GFX_FLAG_SOFTMOUSE          = (1 << 2),
    GFX_FLAG_DRAWPRIMITIVES     = (1 << 3),
    GFX_FLAG_16BITTEXTURE       = (1 << 4),
    GFX_FLAG_WINDOWED           = (1 << 5),
};

enum SAVE_DATA_FLAG
{
    SDF_USER     = (1 << 0),
    SDF_INPUT    = (1 << 1),
    SDF_VIDEO    = (1 << 2),
    SDF_SOUND    = (1 << 3),
    SDF_SCORE    = (1 << 4),
    SDF_SHELL    = (1 << 5),
    SDF_PROTO    = (1 << 6),
    SDF_BUDDY    = (1 << 7),

    SDF_ALL      = (SDF_USER | SDF_INPUT | SDF_VIDEO | SDF_SOUND | SDF_SCORE | SDF_SHELL | SDF_PROTO | SDF_BUDDY),
};

enum SOUND_FLAGS
{
    SF_INVERTLR  = (1 << 0),
    SF_CDSOUND   = (1 << 4),
};

enum UPGRADE_TYPES
{
    UPGRADE_NONE       = 0,
    UPGRADE_WEAPON     = 1,
    UPGRADE_ARMOR      = 2,
    UPGRADE_VEHICLE    = 3,
    UPGRADE_BUILDING   = 4,
    UPGRADE_RADARE     = 5,
    UPGRADE_BLDVHCL    = 6,
    UPGRADE_GENERIC    = 7,
};



class AssignParser : public ScriptParser::DataHandler
{
public:
	int Handle(ScriptParser::Parser &parser, const std::string &p1, const std::string &p2) override;
	bool IsScope(ScriptParser::Parser &parser, const std::string &word, const std::string &opt) override { return !StriCmp(word, "begin_assign"); };

	static ScriptParser::DataHandler *MakeParser() {return new AssignParser;};
};


enum DOACTION
{
    DOACTION_0 = 0,
    DOACTION_1,
    DOACTION_2,
    DOACTION_ADD_UNIT1,
    DOACTION_ADD_UNIT2,
    DOACTION_5,
    DOACTION_6,
    DOACTION_7,
    DOACTION_8,
    DOACTION_9,
    DOACTION_10,
    DOACTION_WP_BEGIN,
    DOACTION_WP_ADD,
    DOACTION_WP_CYCLE,
    DOACTION_19,
    DOACTION_ABILITY // OpenNeoUA: cast the armed Special Ability at the cursor
};




namespace Log
{
enum LOGMSG
{
    LOGMSG_UPGRADE_WEAPON   = 25,
    LOGMSG_UPGRADE_ARMOR    = 26,
    LOGMSG_UPGRADE_VEHICLE  = 27,
    LOGMSG_UPGRADE_BUILDING = 28,
    LOGMSG_UPGRADE_RADARE   = 78,
    LOGMSG_UPGRADE_BLDVHCL  = 79,
    LOGMSG_UPGRADE_GENERIC  = 80,
};

inline uint32_t GetUpgradeLogID(uint8_t upg)
{
    switch ( upg )
    {
    case UPGRADE_WEAPON:    return LOGMSG_UPGRADE_WEAPON;
    case UPGRADE_ARMOR:     return LOGMSG_UPGRADE_ARMOR;
    case UPGRADE_VEHICLE:   return LOGMSG_UPGRADE_VEHICLE;
    case UPGRADE_BUILDING:  return LOGMSG_UPGRADE_BUILDING;
    case UPGRADE_RADARE:    return LOGMSG_UPGRADE_RADARE;
    case UPGRADE_BLDVHCL:   return LOGMSG_UPGRADE_BLDVHCL;
    default:                return UPGRADE_GENERIC;
    }
}
}

}



#include "world/history.h"







struct ProfilesNode
{
    int totalElapsedTime = 0;
    uint8_t fraction = 0;
    std::string name;
};

using ProfileList = std::list<ProfilesNode>;




enum
{
    ENVMODE_TITLE = 1,
    ENVMODE_INPUT = 2,
    ENVMODE_SETTINGS = 3,
    ENVMODE_TUTORIAL = 4,
    ENVMODE_SINGLEPLAY = 5,
    ENVMODE_NETPLAY = 6,
    ENVMODE_SELLOCALE = 7,
    ENVMODE_ABOUT = 8,
    ENVMODE_SELPLAYER = 9,
    ENVMODE_HELP = 10,
    ENVMODE_DATABASE = 11,
    ENVMODE_WORKSHOP = 12
};

struct EnvAction
{
    enum
    {
        ACTION_NONE     = 0,
        ACTION_QUIT     = 1,
        ACTION_PLAY     = 2,
        ACTION_LOAD     = 3,
        ACTION_NETPLAY  = 4,
        ACTION_REPLAY     = 5,
        ACTION_RESTART_MISSION = 6
    };

    int8_t action = ACTION_NONE;
    int32_t params[5] = {0};
};

class UserData
{
friend class World::Parsers::ShellSoundParser;

public:
    enum
    {
        NETSCREEN_MODE_SELECT = 0,
        NETSCREEN_SESSION_SELECT = 1, // Only on dedicated server
        NETSCREEN_ENTER_NAME  = 2,
        NETSCREEN_ENTER_IP = 5,
        NETSCREEN_CHOOSE_MAP  = 3,
        NETSCREEN_INSESSION = 4,
    };

    enum
    {
        ICHG_JOYSTICK       = (1 << 0),
        ICHG_FORCEFEEDBACK  = (1 << 1),
        ICHG_ALTJOYSTICK    = (1 << 2)
    };

public:
    enum AtmosphereOptionIndex
    {
        ATMOPT_VISUAL_FILTER_STRENGTH = 0,
        ATMOPT_ATMOSPHERE_STRENGTH,
        ATMOPT_EXPOSURE,
        ATMOPT_CONTRAST,
        ATMOPT_SATURATION,
        ATMOPT_VIGNETTE,
        ATMOPT_SKY_HORIZON_DISTANCE,
        ATMOPT_SKY_HEIGHT,
        ATMOPT_FOG_START,
        ATMOPT_FOG_LENGTH,
        ATMOPT_FOG_STRENGTH,
        ATMOPT_DARK_START,
        ATMOPT_DARK_LENGTH,
        ATMOPT_DARK_STRENGTH,
        ATMOPT_WORLD_UI_MAX_DISTANCE,
        ATMOPT_VHS_STRENGTH,
        ATMOPT_PARTICLE_LIMIT,
        ATMOPT_SHADOW_DISTANCE,
        ATMOPT_SHADOW_ANGLE,
        ATMOPT_BLOOM,
        ATMOPT_SLIDER_COUNT,

        // On/off options: checkboxes in a grid under the sliders (value 0 or 1).
        ATMOPT_VIDEO_FILTER_MODE = ATMOPT_SLIDER_COUNT,
        ATMOPT_DYNAMIC_LIGHTS,
        ATMOPT_MIPMAPS,
        ATMOPT_ANTIALIAS,
        ATMOPT_MAP_BORDER, // MAP_BORDER_*: edited by the video options selector
        ATMOPT_COUNT
    };
    static constexpr int ATMOPT_TOGGLE_COLUMNS = 3;

    struct TGraphicProfile
    {
        std::string Name;
        std::string Path;
    };

    struct TInputConf
    {
        uint8_t Type = 0;
        int16_t KeyID = 0;
        int16_t PKeyCode = 0;
        int16_t NKeyCode = 0;
        int16_t PKeyCodeBkp = 0;
        int16_t NKeyCodeBkp = 0;
        int16_t PKeyCodeDef = 0;
        int16_t NKeyCodeDef = 0;
        uint8_t SetFlags = 0; // Flags what key is setted (first/second)

        TInputConf() = default;
        TInputConf(uint8_t type, int16_t keyID, int16_t pKey, int16_t nKey = 0)
        : Type(type), KeyID(keyID), PKeyCode(pKey), NKeyCode(nKey)
        , PKeyCodeBkp(pKey), NKeyCodeBkp(nKey), PKeyCodeDef(pKey), NKeyCodeDef(nKey)
        {};

        enum {
            IF_FIRST  = (1 << 0),
            IF_SECOND = (1 << 1)
        };
    };

public:
    bool HasInited = false;
    bool IgnoreScoreSaving = false;
    bool GameIsOver = false; // If it's opened after complete game
    bool ResetInputPeriod = false;
    std::string UserName;

    NC_STACK_ypaworld *p_YW = nullptr;
    TInputState *Input = nullptr;
    int32_t DTime     = 0;
    uint32_t GlobalTime = 0;

    int EnvMode = 0;
    bool EnvModeChanged = false;

    bool returnToTitle = false;

    TSndCarrier samples1_info;
    std::array<NC_STACK_sample *, World::SOUND_ID_MAX> samples1 = Common::ArrayInit<NC_STACK_sample *, World::SOUND_ID_MAX>(nullptr);

    NC_STACK_button *sub_bar_button = nullptr;

    NC_STACK_button *titel_button = nullptr;
    NC_STACK_button *button_input_button = nullptr;
    GuiList input_listview;
    int32_t inpListActiveElement = 0;
    bool confFirstKey = false; // What key we will config for sliders (first or second)
    bool joystickEnabled = false;
    bool confJoystickEnabled = false; // Apply this to joystickEnabled on press "OK"
    bool altJoystickEnabled = false;
    bool confAltJoystickEnabled = false; // Apply this to altJoystickEnabled on press "OK"
    bool confFFEnabled = false;
    bool keyCatchMode = false; // mode for catch input to configure key
    // Pending remap kept while the duplicate-key confirmation is open.
    // The actual binding is changed only after the player confirms.
    int32_t pendingInputTarget = -1;
    int16_t pendingInputKeyCode = 0;
    bool pendingInputPositiveSlot = true;
    uint8_t inputChangedParts = 0;

    NC_STACK_button *video_button = nullptr;
    NC_STACK_button *atmosphere_button = nullptr;
    bool atmospherePageActive = false;
    std::array<int, ATMOPT_COUNT> atmosphereValues = {};
    std::array<int, ATMOPT_COUNT> atmosphereSavedValues = {};
    std::vector<TGraphicProfile> atmosphereGraphicProfiles;
    std::string atmosphereGraphicProfileName;
    std::string atmosphereSavedGraphicProfileName;
    std::string graphicPresetInput;
    GuiList video_listvw;
    int game_default_res = 0;

    GFX::GfxMode _gfxMode;

    int _gfxModeIndex = 0;
    GuiList d3d_listvw;

    std::string win3d_guid;
    std::string win3d_name;
    std::string conf3DGuid;
    std::string conf3DName;

    int16_t fxnumber = 0;
    int16_t confFxNumber = 0;
    uint8_t GFXFlags = 0;
    uint8_t confGFXFlags = 0;


    uint8_t soundFlags = 0;
    uint8_t confSoundFlags = 0;

    int16_t soundVolume = 0;
    int16_t confSoundVolume = 0;

    int16_t musicVolume = 0;
    int16_t confMusicVolume = 0;
    int16_t ambientSoundVolume = 0;
    int16_t confAmbientSoundVolume = 0;

    bool enemyIndicator = false;
    bool confEnemyIndicator = false;

    // NOTE: these paletteTheme* members are reused as the modern visual-filter selector
    // (Data/Filters/*.pal). The legacy SET palette-theme remap is bypassed; the old name
    // is kept to avoid churn. See yw_func2.cpp and GfxVisualFilter.
    std::vector<std::string> paletteThemes;
    std::string paletteTheme;
    std::string confPaletteTheme;
    std::vector<std::string> menuFonts;
    std::string menuFont;
    std::string confMenuFont;
    bool confPlayerRoboAIBehavior = false;
    bool confSpectatorMode = false;
    bool confPlayAsOtherFactions = false;
    int confMapBorderMode = 0; // MAP_BORDER_*
    bool confRetroCursors = false;
    bool confWeaponVsWeaponCollision = false;
    bool confRoboDeathSlowMo = false;
    bool confSpecialAbilities = false;
    // OpenNeoUA: optional modern cockpit camera. The original first-person viewer remains
    // the default; OpenNeoUA.ini may opt into cockpit mode for the current session.
    bool cockpitCameraRuntimeMode = false;

    // OpenNeoUA: modern graphics options shown in the Options menu.
    int confBlending = 0;             // gfx.blending  0=Default 1=Additive 2=Sharp
    int confMaxFps = 0;               // gfx.maxfps, validated against the Options FPS list
    bool confMoviePlayer = false;         // gfx.movie_player
    std::string confGenesisListOrder; // ui.genesis_list_order classic/energy, normalized

    // OpenNeoUA: profile-saved virtual UI magnification style. OpenNeoUA.ini
    // supplies the fallback for new/legacy profiles; a saved profile overrides it.
    GFX::VirtualUIStyle interfaceStyle = GFX::VirtualUIStyle::RETRO;
    GFX::VirtualUIStyle confInterfaceStyle = GFX::VirtualUIStyle::RETRO;

    int _settingsChangeOptions = 0;

    NC_STACK_button *disk_button = nullptr;
    GuiList disk_listvw;
    int32_t diskListActiveElement = 0;

    std::string userNameDir;
    int16_t userNameDirCursor = 0;

    int16_t diskScreenMode = 0;

    ProfileList profiles;

    uint8_t savedDataFlags = 0; // SDF flags - data types loaded from settings

    bool diskEnterFromMapSelect = false;

    NC_STACK_button *locale_button = nullptr;
    Engine::StringList lang_dlls;
    GuiList local_listvw;
    std::string *default_lang_dll = nullptr;
    std::string *prev_lang = nullptr;

    NC_STACK_button *about_button = nullptr;
    uint32_t aboutDlgLastKeyTime = 0;
    int8_t aboutDlgKeyCount = 0;

    // OpenNeoUA: Database/Encyclopedia screen
    NC_STACK_button *database_button = nullptr;
    int db_tab      = 0;   // 0=Units 1=Weapons 2=Buildings
    int db_page     = 0;
    int db_selected = 0;   // selected row index within current page
    int db_entry_tab = -1;
    int db_entry_id = -1;
    std::shared_ptr<DatabaseSession> db_session;
    enum { DB_DATABASE, DB_WORKSHOP };
    int db_mode = DB_DATABASE;
    int db_text_scroll = 0;

    NC_STACK_button *network_button = nullptr;
    GuiList network_listvw;

    int16_t netListY = 0;

    int16_t netSelMode = 0;
    int16_t netSel = 0;
    int nInputMode = 0;
    std::string netName;

    int16_t netNameCurPos = 0;
    int16_t netLevelID = 0;
    std::string netLevelName;

    std::string netPlayerName;
    uint32_t netCRC = 0;
    int32_t takTime = 0;
    uint8_t netPlayerOwner = 0;
    uint8_t FreeFraction = 0;
    uint8_t SelectedFraction = 0;

    bool netGameCanStart = false;
    bool isHost = false;
    bool modemAskSession = false;

    uint32_t msgcount = 0;
    bool isWelcmd = false;
    bool rdyStart = false;
    bool remoteMode = false;
    bool disconnected = false;
    bool blocked = false;

    int32_t problemTimer = 0;

    std::deque<std::string> msgBuffers;
    std::string lastSender;

    struct TMapDescription
    {
        int id = 0;
        std::string pstring;

        TMapDescription() = default;
        TMapDescription(int __id, const std::string &__pstring)
        : id(__id), pstring(__pstring) {};

        static bool compare(const TMapDescription &a1, const TMapDescription &a2)
        {
            return StriCmp(a1.pstring, a2.pstring) > 0;
        }
    };

    std::vector< TMapDescription > mapDescriptions;

    bool noSent = false;
    bool sentAQ = false; // sended annonce of quit

    uint8_t netProblemOwner = 0;
    std::string netProblemName;
    int32_t netProblem = 0;
    int32_t netAllOk = 0;
    int32_t update_time_norm = 0;
    int32_t flush_time_norm = 0;
    int32_t kickTime = 0;
    int32_t latencyCheck = 0;
    int32_t netProblemCountDown = 0;
    int32_t netAllOkCountDown = 0;
    uint32_t deadCheckTime = 0;
    int32_t sendScoreCountDown = 0;

    struct TNetPlayerLobbyData
    {
        std::string Name;
        std::string Msg;
        uint8_t  NetFraction = 0;
        bool     IsTrouble   = false;
        uint8_t  Owner       = 0;
        bool     Ready       = false;
        bool     Welcomed    = false;
        int32_t  UpdateCountDown = 0;
        uint32_t DataChecksum   = 0;
    };

    struct TNetPlayerData
    {
        std::string Name;
        uint8_t  Owner       = 0;
        bool     Ready       = false;
        uint8_t DestroyFlags = 0;
        uint8_t Status       = 0;
        bool ConnectionProblem = false;
        uint32_t LastMessageTime = 0;
        uint32_t TimeStamp   = 0;
        uint32_t MessageCount = 0;
        int32_t ProblemCountDown = 0;
        int32_t Latency      = 0;
    };


    std::array<TNetPlayerData, World::CVFractionsCount> netPlayers;
    std::array<TNetPlayerLobbyData, World::CVMaxNetPlayers> lobbyPlayers;


    NC_STACK_button *confirm_button = nullptr;
    Gui::UABlockMsgBox *_menuMsgBox = nullptr;

    uint8_t confirmMode = 0;
    int _menuMsgBoxCode = 0;

    EnvAction envAction;

    std::array<TInputConf, World::INPUT_BIND_MAX>  InputConfig;
    std::array<std::string, World::INPUT_BIND_MAX> InputConfigTitle;
    std::vector<int> inputDisplayOrder;
    bool inputDefaultsMigrated = false;
    bool hasModernSettings = false;

    /* SGM save exist
       0 - not checked
       1 - exist
       2 - not exist, but checked*/
    int8_t sgmSaveExist = 0;

    int16_t shelltrack = 0;
    int16_t missiontrack = 0;
    int16_t loadingtrack = 0;
    int16_t debriefingtrack = 0;

    struct TAudioTrackDelays
    {
        int32_t min_delay = 0;
        int32_t max_delay = 0;
    };

    TAudioTrackDelays shelltrack__adv;
    TAudioTrackDelays missiontrack__adv;
    TAudioTrackDelays loadingtrack__adv;
    TAudioTrackDelays debriefingtrack__adv;

    std::vector<std::string> snaps;

    uint32_t lastInputEvent = 0;

    uint32_t netsend_count = 0;
    uint32_t netrecv_count = 0;
    uint32_t netrecv_time = 0;
    uint32_t netsend_speed = 0;
    uint32_t netrecv_speed = 0;
    uint32_t netrecv_bpsMin = 0;
    uint32_t netrecv_bpsMax = 0;
    uint32_t netrecv_bpsAvr = 0;
    uint32_t netsend_bpsMin = 0;
    uint32_t netsend_bpsMax = 0;
    uint32_t netsend_bpsAvr = 0;
    uint32_t net_gcnt = 0;
    uint32_t net_packet_size = 0;
    uint32_t net_packet_min = 0;
    uint32_t net_packet_max = 0;
    uint32_t net_packet_cnt = 0;
    uint32_t net_packet_avr = 0;

public:
    void clear();

    void sb_0x46ca74();
    void sb_0x46cdf8();
    void sb_0x46aa8c();
    void ShowSaveLoadMenu();
    void ShowInputSettings();
    void yw_returnToTitle();
    void InputPageCancel();
    void InputConfCancel();
    void sub_46A3C0();
    void sub_46C914();
    void sub_46C748();
    void sub_46B0E0();
    void ExitFromLanguageMenu();

    // yw_shell_input*.cpp: one method per screen, called in this order.
    void GameShellUiHandleInput();
    bool ShellInputMessageBox();
    void ShellInputCommon();
    void ShellInputRefreshBars();
    void ShellInputConfirmDialog();
    void ShellInputTitle();
    void ShellInputLowerBar();
    void ShellInputKeyConfig();
    void ShellInputSettings();
    void ShellInputSaveLoad();
    void ShellInputLanguage();
    void ShellInputAbout();
    void ShellInputNetButtons();
    void ShellInputNetList();
    void ShellInputNetKeyboard();
    void ShellInputNetRefresh();
    void ConnectToServer(std::string connStr);
    void ExitFromNetworkToMain();
    void yw_NetPrintStartInfo();

    void AfterMapChoose();
    void yw_NetOKProvider();
    void yw_JoinNetGame();
    void JoinLobbyLessGame();
    void ypaworld_func151__sub7();
    void yw_FractionInit();
    void yw_netcleanup();
    void sub_46DC1C();
    void sub_46D960();
    void ShowOptionsMenu();
    void ResetOptionsToDefaults();
    void ShowAtmosphereOptionsMenu();
    void AtmosphereOptionsLoad(bool saveSnapshot = true);
    void AtmosphereOptionsApplyLive(bool force = false);
    void AtmosphereOptionsToConfig();
    void AtmosphereOptionsSave();
    void AtmosphereOptionsCancel();
    void SetAtmosphereToggle(int option, bool on);
    void RefreshAtmosphereControls();
    void UpdateAtmosphereOptionTexts();
    void RefreshGraphicProfiles();
    void DetectMatchingGraphicProfile();
    void CycleGraphicProfile();
    bool GraphicProfileExists(const std::string &name);
    bool SaveGraphicProfile(const std::string &name, std::string *error, bool overwrite = false);
    void HandleGraphicPresetDialog(TInputState *input);
    bool ApplyGraphicProfile(const TGraphicProfile &profile);
    void UpdateGraphicProfileText();
    void MarkAtmosphereGraphicProfileCustom();
    void GameShellUiOpenNetwork();
    int ypaworld_func158__sub0__sub7();
    void ShowConfirmDialog(int a2, const std::string &txt1, const std::string &txt2, int a5);
    void ShowMenuMsgBox(int code, const std::string &txt1, const std::string &txt2, bool OkOnly);
    void sub_46D2B4();
    static bool IsInputBindingRetired(int binding);
    void RetireInputBindings(bool clearDefaults);
    void RebuildInputDisplayOrder();
    int InputBindingFromDisplayIndex(int displayIndex) const;
    int InputDisplayIndexFromBinding(int binding) const;
    int InputDisplayCount() const;
    void InputConfCopyToBackup();
    void InputConfigRestoreDefault();
    void sub_46C5F0();
    void  UpdateSelected3DDevFromList();
    void RefreshPaletteThemes();
    void CyclePaletteTheme();
    void UpdatePaletteThemeText();
    void RefreshMenuFonts();
    void CycleMenuFont();
    void UpdateMenuFontText();
    // OpenNeoUA: modern graphics options helpers
    void UpdateGfxOptionTexts();   // refresh Blending/Atmosphere-Strength captions
    void UpdateGenesisListOrderText(); // refresh Genesis List Order caption
    void UpdateMapBorderModeText();    // refresh Map Border caption
    static int ReadMapBorderMode();    // from gfx.map_border
    bool SaveKeyToNucleusIni(const std::string &key, const std::string &value);
    bool SaveKeyToOpenNeoUAIni(const std::string &key, const std::string &value);
    bool RemoveKeyFromOpenNeoUAIni(const std::string &key);
    void sub_46A7F8();
    void ShowAbout();
    void ShowDatabaseMenu();
    void ShowWorkshopMenu();
    void CloseDatabaseMenu();
    void HandleDatabaseInput();
    void PopulateDatabasePage();
    void PopulateDetailPane();
    void ReleaseDatabasePreview();
    void RenderDatabaseEntryMedia();

    bool SaveBuildProtoState();
    void SaveSettings();


    bool  ShellSoundsLoad();

    static int InputIndexFromConfig(uint32_t type, uint32_t index);
    static bool IsHasSGM(const std::string &username, int id);
    static bool IsHasRestartForLevel(const std::string &username, int id);

    bool IsWindowedFlag() const;

protected:
    bool LoadSample(int sampleID, const std::string &file);
};

struct trec_bct
{
    uint32_t bact_id = 0;
    vec3d pos;
    int8_t rot_x = 0;
    int8_t rot_y = 0;
    int8_t rot_z = 0;
    int vp_id = 0;
    int objType = 0;
    int vhcl_id = 0;
};

struct TGameRecorder
{
    enum
    {
        RESERVE_SIZE = 1024,
    };

    enum OBJ_TYPE
    {
        OBJ_TYPE_NONE = 0,
        OBJ_TYPE_MISSILE = 1,
        OBJ_TYPE_VEHICLE = 2
    };

    struct __attribute__((packed)) TSndState
    {
        uint16_t active = 0;
        int16_t pitch = 0;
    };

    IFFile mfile;
    uint16_t seqn = 0;
    uint16_t level_id = 0;
    int32_t frame_id = 0;
    int32_t time = 0;
    uint32_t ctrl_bact_id = 0;

    std::vector<NC_STACK_ypabact *> bacts;
    std::vector<trec_bct> oinf;
    std::vector<TSndState> sound_status;
    std::vector<uint8_t> ainf;

    const int32_t max_bacts = 1024;
    uint32_t bacts_count = 0;
    int32_t ainf_size = 0;
    int32_t do_record = 0;
    int32_t field_40 = 0;
    vec3d field_44;
    mat3x3 rotation_matrix;
    int32_t field_74 = 0;
    int32_t field_78 = 0;
    int32_t field_7C = 0;
    int32_t field_80 = 0;
    uint32_t field_84 = 0;
    std::string filename;


    TGameRecorder()
    {
        bacts.resize(RESERVE_SIZE);
        oinf.resize(RESERVE_SIZE);
        sound_status.resize(RESERVE_SIZE);
        ainf.resize(RESERVE_SIZE * 2 * sizeof(TSndState));
    }

    static bool BactSortCompare(NC_STACK_ypabact * const &a, const NC_STACK_ypabact * const &b)
    {
        if (a->_gid < b->_gid)
            return true;
        return false;
    }
};

enum CELL_PFLAGS
{
    CELL_PFLAGS_IN_CLST = 1, // Sector in close list
    CELL_PFLAGS_IN_OLST = 2  // Sector in open list
};

struct cellArea
{
    int32_t Id = 0;
    Common::Point CellId;

    float addit_cost = 0.0; // Additional cost for ground units
    uint8_t pf_flags = 0; // Pathfind flags
    float cost_to_this = 0.0;
    float cost_to_target = 0.0;
    cellArea *pf_treeup = nullptr;

    enum CF
    {
        // Not playable sector, used as border
        CF_BORDER = (1 << 0),
    };

    uint8_t Flags = 0;

    uint8_t owner = 0;
    int32_t type_id = 0; // Index in array
    uint8_t SectorType = 0; // Complex (3x3) or simple
    int32_t energy_power = 0; // Cell electric power
    Common::PlaneArray<int16_t, 3, 3> buildings_health = Common::PlaneArray<int16_t, 3, 3>::ArrayInit(0);
    Common::PlaneArray<std::unique_ptr<NC_STACK_base::Instance>, 3, 3> BldVPOpts;
    // Runtime copy of the building prototype tint. This survives purpose remaps
    // used by gates, tech upgrades and super-items while remaining neutral for
    // ordinary sectors.
    World::TVisualTint BuildingTint;
    int32_t ParticleFXProtoId = -1;
    int32_t ParticleFXNextTime = 0;
    int32_t ParticleFXPersistentId = 0;
    int32_t ParticleFXEmitterId = 0;
    uint8_t view_mask = 0; // Who can view this sector (mask)
    uint8_t UnhideMask = 0; // Who can unhide other fractions (mask)
    // Support AI: how much each owner's vehicles were hurt or killed here on own land.
    // Read through NC_STACK_ypaworld::SupportHeatAt, which applies the time decay.
    float supportHeat[8] = {};
    int32_t supportHeatTime[8] = {};

    enum PTYPE
    {
        PT_NONE            = 0,  // Oridnary sector
        PT_CONSTRUCTING    = 1,  // Building construct process
        PT_POWERSTATION    = 2,
        PT_BUILDINGS       = 3,
        PT_TECHUPGRADE     = 4,
        PT_GATECLOSED      = 5,
        PT_GATEOPENED      = 6,
        PT_TECHDEACTIVE    = 7,
        PT_STOUDSON        = 8
    };
    uint8_t PurposeType = PT_NONE;
    int32_t PurposeIndex = 0;

    World::RefBactList unitsList; // Units in this sector
    vec3d CenterPos;
    float height = 0.0;
    float averg_height = 0.0;

    cellArea() : unitsList(this, NC_STACK_ypabact::GetCellRefNode)
    {}

    bool IsCanSee(int owant) const
    {
        return (ViewMask(owant) & view_mask) != 0;
    }

    void AddToViewMask(int ownr)
    {
        view_mask |= ViewMask(ownr);
    }

    void DelFromViewMask(int ownr)
    {
        view_mask &= ~ViewMask(ownr);
    }

    inline static int32_t ViewMask(int ownr) { return (1 << ownr); }

    bool IsUnhideFor(int owant) const { return (ViewMask(owant) & UnhideMask) != 0; }

    void AddUnhideMask(int ownr) { UnhideMask |= ViewMask(ownr); }

    void DelUnhideMask(int ownr) { UnhideMask &= ~ViewMask(ownr); }


    int GetEnergy()
    {
        if ( SectorType == 1 )
            return buildings_health.At(0, 0);

        int e = 0;
        for (auto hlth : buildings_health)
            e += hlth;

        return e;
    }

    inline bool IsBorder() const
    {
        return (Flags & CF_BORDER) != 0;
    }

    inline bool IsGamePlaySector() const
    {
        return (Flags & CF_BORDER) == 0;
    }

    bool HasFunctionalBuilding() const
    {
        return PurposeType != PT_NONE && PurposeType != PT_CONSTRUCTING;
    }

    vec3d GetBuildingSlotCenter(int x, int y) const;
};

struct TCellFillerCh : TObjectCache
{
    int8_t Id1 = -1;
    int8_t Id2 = -1;
    NC_STACK_base *Model = nullptr; // transition model used: the SET's or an external sector's
    float  Heights[4] = {0.};
    // OpenNeoUA custom: a terrain crater came or went near this seam. The old
    // shape is drawn until the rebuild fits the frame's crater budget.
    bool   craterStale = false;
    double craterNotBefore = 0.0;

    void FreeVBO();
    void MakeVBO();

    ~TCellFillerCh();
};

struct TMapKeySector
{
    Common::Point CellId;
    cellArea *PCell = nullptr;
};

struct TMapGate
{
    cellArea *PCell = nullptr;
    Common::Point CellId;
    int ClosedBldID = 0;
    int OpenBldID = 0;
    std::vector<int> PassToLevels;
    std::vector<TMapKeySector> KeySectors;
    int MbStatus = 0;
};

struct MapSquad
{
    bool Useable = false;
    int Owner = 0;
    int VhclID = 0;
    int Count = 0;
    float X = 0.0f;
    float Z = 0.0f;
    int MbStatus = 0;

    MapSquad()
    {
        clear();
    }

    void clear()
    {
        Useable = false;
        Owner = 0;
        VhclID = 0;
        Count = 0;
        X = 0.;
        Z = 0.;
        MbStatus = 0;
    }
};

struct MapRobo
{
    int16_t Owner = 0;
    int16_t VhclID = 0;
    vec3d Pos;
    int Energy = 0;
    int ConBudget = 0;
    int RadBudget = 0;
    int PowBudget = 0;
    int DefBudget = 0;
    int ReloadConst = 0;
    int SafBudget = 0;
    int RecBudget = 0;
    int CplBudget = 0;
    int RobBudget = 0;
    int MbStatus = 0;
    int16_t ViewAngle = 0;
    int SafDelay = 0;
    int PowDelay = 0;
    int RadDelay = 0;
    int CplDelay = 0;
    int DefDelay = 0;
    int ConDelay = 0;
    int RecDelay = 0;
    int RobDelay = 0;
    MapRobo()
    {
        Owner = 0;
        VhclID = 0;
        Pos = vec3d();
        Energy = 0;
        ConBudget = 0;
        RadBudget = 0;
        PowBudget = 0;
        DefBudget = 0;
        ReloadConst = 0;
        SafBudget = 0;
        RecBudget = 0;
        CplBudget = 0;
        RobBudget = 0;
        MbStatus = 0;
        ViewAngle = 0;
        SafDelay = 0;
        PowDelay = 0;
        RadDelay = 0;
        CplDelay = 0;
        DefDelay = 0;
        ConDelay = 0;
        RecDelay = 0;
        RobDelay = 0;
    }
};

struct TMapGem
{
    int16_t BuildingID = 0;
    Common::Point CellId;
    int MbStatus = 0;
    std::string ScriptFile;
    std::string MsgDefault;
    int16_t NwVprotoNum1 = 0;
    int16_t NwVprotoNum2 = 0;
    int16_t NwVprotoNum3 = 0;
    int16_t NwVprotoNum4 = 0;
    int16_t NwBprotoNum1 = 0;
    int16_t NwBprotoNum2 = 0;
    int16_t NwBprotoNum3 = 0;
    int16_t NwBprotoNum4 = 0;
    Engine::StringList ActionsList;
    int Type = 0;
};

struct TBkgPicInfo
{
    Common::Point Size;
    std::string PicName;
};

struct TLevelDescription
{
    enum BITS
    {
        BIT_SET = (1 << 0),
        BIT_SKY = (1 << 1),
        BIT_TYP = (1 << 2),
        BIT_OWN = (1 << 3),
        BIT_HGT = (1 << 4),
        BIT_BLG = (1 << 5),
        BIT_END = (1 << 6),

        BIT_ALL = (BIT_SET | BIT_SKY | BIT_TYP | BIT_OWN | BIT_HGT | BIT_BLG | BIT_END),
    };

    uint32_t ReadedPartsBits = 0;
    int32_t SetID = 0;
    int32_t EventLoopID = 0;
    Common::Point MapSize;
    bool SlowConnection = false;
    std::string SkyStr;
    std::string FilterStr;
    std::string TypStr;
    std::string OwnStr;
    std::string HgtStr;
    std::string BlgStr;
    std::string AmbientSoundStr;
    int32_t FieldId = -1;
    std::vector<MapRobo> Robos;
    std::vector<MapSquad> Squads;
    std::vector<World::Location> Locations;
    std::array<std::string, 8> Palettes;
    std::string BriefingText; // Optional level-authored briefing; empty uses the locale.
    std::vector<TBkgPicInfo> Mbmaps;
    std::vector<TBkgPicInfo> Dbmaps;

    int32_t PlayerOwner = 0; //Firsts host station owner, for correct XP brief

    bool IsOk() const { return (ReadedPartsBits & BIT_ALL) == BIT_ALL; }
};

struct TMapBuddy
{
    int32_t CommandID = 0;
    int16_t Type = 0;
    int32_t Energy = 0;

    TMapBuddy() = default;

    TMapBuddy( int32_t cmdID, int16_t tp, int32_t e)
    : CommandID(cmdID), Type(tp), Energy(e)
    {}
};

struct TMapSuperItem
{
    enum
    {
        TYPE_BOMB = 1,
        TYPE_WAVE = 2,

        STATE_INACTIVE = 0,
        STATE_ACTIVE   = 1,
        STATE_STOPPED  = 2,
        STATE_TRIGGED  = 3,
    };

    int Type = 0;
    int State = STATE_INACTIVE;
    int32_t TimerValue = 0;
    cellArea *PCell = nullptr;
    Common::Point CellId;
    int32_t InactiveBldID = 0;
    int32_t ActiveBldID = 0;
    int32_t TriggerBldID = 0;
    std::vector<TMapKeySector> KeySectors;
    int MbStatus = 0;
    int32_t ActiveTime = 0;
    int32_t TriggerTime = 0;
    uint32_t ActivateOwner = 0;
    int32_t CountDown = 0;
    int32_t LastTenSec = 0;
    int32_t LastSec = 0;
    int32_t CurrentRadius = 0; // Current radius of the propagation wave
    int32_t LastRadius = 0;
    int32_t ProfileId = -1;
    int32_t CustomProfileIndex = -1;
    int32_t WaveTransientVPId = 0;
    bool WavePalEffectStarted = false;
    bool WaveShakeEffectStarted = false;
    // GIDs of units already pushed by the custom propagation wave.
    // Persisted in saves so wave_push_force is applied at most once per unit.
    std::vector<int32_t> CustomHitUnitGids;
    std::vector<uint8_t> CustomHitBuildingSlots;
};

struct TLevelInfo
{
    enum STATE
    {
        STATE_PLAYING    = 0,
        STATE_COMPLETED  = 1,
        STATE_ABORTED    = 2,
        STATE_PAUSED     = 3,
        STATE_RESTART    = 4,
        STATE_BRIEFING   = 5,
        STATE_SAVE       = 6,
        STATE_LOAD       = 7,
        STATE_MENU       = 8,
        STATE_DEBRIEFING = 9,
        STATE_QUIT_GAME  = 10,
    };

    std::string MapName;
    int State = STATE_PLAYING;
    int LevelID = 0;
    int Mode = 0;      // 0 - Normal, 1 - Replay
    int GateCompleteID = 0; // Index of gate through level complete
    int MusicTrack = 0;
    int MusicTrackMinDelay = 0;
    int MusicTrackMaxDelay = 0;
    int OwnerMask = 0;
    int UserMask = 0;

    std::vector<TMapBuddy> Buddies;
    std::vector<TMapGate> Gates;
    std::vector<TMapSuperItem> SuperItems;
    std::array<int, 8> JodieFoster = Common::ArrayInit<int, 8>(0);
    std::string MovieStr;
    std::string MovieWinStr;
    std::string MovieLoseStr;
};


struct TBriefObject
{
    enum
    {
        TYPE_NONE    = 0,
        TYPE_SECTOR  = 1,
        TYPE_VEHICLE = 2
    };

    vec2d Pos;
    int16_t ObjType = TYPE_NONE;
    int16_t ID = 0;
    int BuildingID = -1;
    int TileSet = 0;
    int TileID = 0;
    int Color = 0;
    int Owner = 0;
    std::string Title;

    std::shared_ptr<ModelPreview> Preview;

    TBriefObject() = default;

    TBriefObject(int16_t tp, int16_t oid, float sx, float sy, int tset, int tid,
                 int clr, const std::string &ttl, int owner = 0, int building = -1)
    {
		Pos.x = sx;
        Pos.y = sy;
        ObjType = tp;
        ID = oid;
        BuildingID = building;
        TileSet = tset;
        TileID = tid;
        Color = clr;
        Owner = owner;
        Title = ttl;
    }

    TBriefObject(const TBriefObject &b)
        : Pos(b.Pos), ObjType(b.ObjType), ID(b.ID), BuildingID(b.BuildingID), TileSet(b.TileSet),
          TileID(b.TileID), Color(b.Color), Owner(b.Owner), Title(b.Title)
    {
    }

    TBriefObject(TBriefObject &&b) noexcept
        : Pos(b.Pos), ObjType(b.ObjType), ID(b.ID), BuildingID(b.BuildingID), TileSet(b.TileSet),
          TileID(b.TileID), Color(b.Color), Owner(b.Owner), Title(b.Title), Preview(std::move(b.Preview))
    {
    }

    TBriefObject &operator=(const TBriefObject &b)
    {
        if (this != &b)
        {
            Pos = b.Pos;
            ObjType = b.ObjType;
            ID = b.ID;
            BuildingID = b.BuildingID;
            TileSet = b.TileSet;
            TileID = b.TileID;
            Color = b.Color;
            Owner = b.Owner;
            Title = b.Title;
            Preview.reset();
        }
        return *this;
    }

    TBriefObject &operator=(TBriefObject &&b) noexcept
    {
        if (this != &b)
        {
            Pos = b.Pos;
            ObjType = b.ObjType;
            ID = b.ID;
            BuildingID = b.BuildingID;
            TileSet = b.TileSet;
            TileID = b.TileID;
            Color = b.Color;
            Owner = b.Owner;
            Title = b.Title;
            Preview = std::move(b.Preview);
        }
        return *this;
    }

    bool operator==(const TBriefObject &b) const
    {
        return ObjType == b.ObjType && ID == b.ID && BuildingID == b.BuildingID && Pos == b.Pos;
    }

    operator bool() const
    {
        return ObjType != TYPE_NONE;
    }
};

struct TBriefengScreen
{
    enum
    {
        STAGE_NONE        = 0,
        STAGE_PLAYLEVEL   = 1,
        STAGE_CANCEL      = 2,

        STAGE_LOADED      = 4,
        STAGE_SCALING     = 5,
        STAGE_SCALEEND    = 6,

        STAGE_PLAYER_ST   = 7,
        STAGE_PLAYER_RN   = 8,
        STAGE_PLAYER_END  = 9,

        STAGE_KEYS_ST     = 10,
        STAGE_KEYS_RN     = 11,
        STAGE_KEYS_END    = 12,

        STAGE_TECH_ST     = 13,
        STAGE_TECH_RN     = 14,
        STAGE_TECH_END    = 15,

        STAGE_ENMHS_ST    = 16,
        STAGE_ENMHS_RN    = 17,
        STAGE_ENMHS_END   = 18,

        STAGE_ENMFRC_ST   = 19,
        STAGE_ENMFRC_RN   = 20,
        STAGE_ENMFRC_END  = 21,

        STAGE_BUDDY_ST    = 22,
        STAGE_BUDDY_RN    = 23,
        STAGE_BUDDY_END   = 24,

        STAGE_GATE_ST     = 25,
        STAGE_GATE_RN     = 26,
        STAGE_GATE_END    = 27,

        STAGE_MOVIE       = 28,


        // TimerStatus
        TIMER_NORMAL      = 0,
        TIMER_STOP        = 1,
        TIMER_FAST        = 2,
        TIMER_RESTART     = 3,
    };

    NC_STACK_bitmap *MbmapImg = nullptr;
    NC_STACK_bitmap *BriefingMapImg = nullptr;
    std::unique_ptr<TTF_Font, decltype(&TTF_CloseFont)> LocationFont{nullptr, TTF_CloseFont};
    TLevelDescription Desc;
    int Stage = STAGE_NONE;
    int TimerStatus = TIMER_NORMAL;
    int32_t ActiveElementID = 0; // In current heap
    int32_t ElementsCount = 0;
    int32_t StartTime = 0;
    int32_t CurrTime = 0;
    int32_t TextTime = 0;
    int32_t PreTextTime = 0;
    std::string ObjDescription;
    std::string BriefingText;

    GFX::rstr_arg204 MapBlitParams;
    Common::FRect MapBlitStart;
    Common::FRect MapBlitEnd;

    int32_t SelectedObjID = 0;

    bool AddObjectsFlag = false;
    TBriefObject ViewingObject;
    Common::FRect ViewingObjectRect;
    int32_t ViewingObjectSpinTime = 0; // Clock units spent turning; one degree every 5 units.
    uint32_t ViewingObjectStartTime = 0;

    std::vector<TBriefObject> Objects;

    baseRender_msg ObjRenderParams;

    bool ZoomFromGate = false;

    std::array<NC_STACK_sklt *, 4> VectorGfx = Common::ArrayInit<NC_STACK_sklt *, 4>(nullptr);
    Common::PlaneBytes OwnMap;
    Common::PlaneBytes TypMap;
    uint32_t LastFrameTimeStamp = 0;
    std::array<World::TPlayerStatus, World::CVFractionsCount> StatsGlobal;
    std::array<World::TPlayerStatus, World::CVFractionsCount> StatsIngame;
    uint64_t PlasmaObtained = 0;
    std::string MovieStr;
    std::vector<World::History::Upgrade> Upgrades;
    std::vector<int16_t> PlayAsOwners;
    int32_t PlayAsSelectedIndex = 0;
    int32_t PlayAsLevelID = 0;

    ~TBriefengScreen()
    {
        UnloadRes();
    }

    void UnloadRes()
    {
        // FitFont variants must be released with their parent before TTF_Quit.
        LocationFont.reset();
        if ( MbmapImg )
        {
            MbmapImg->Delete();
            MbmapImg = nullptr;
        }

        if ( BriefingMapImg )
        {
            BriefingMapImg->Delete();
            BriefingMapImg = nullptr;
        }

        for ( NC_STACK_sklt* &gfx : VectorGfx )
        {
            if (gfx)
            {
                gfx->Delete();
                gfx = nullptr;
            }
        }

        OwnMap.Clear();

        TypMap.Clear();
    }

    void Clear()
    {
        UnloadRes();

        Desc = TLevelDescription();
        Stage = STAGE_NONE;
        TimerStatus = TIMER_NORMAL;
        ActiveElementID = 0;
        ElementsCount = 0;
        StartTime = 0;
        CurrTime = 0;
        TextTime = 0;
        PreTextTime = 0;
        ObjDescription.clear();
        BriefingText.clear();

        ViewingObject = TBriefObject();

        ViewingObjectRect = Common::FRect();
        ViewingObjectSpinTime = 0;
        ViewingObjectStartTime = 0;

        MapBlitParams = GFX::rstr_arg204();
        MapBlitStart = Common::FRect();
        MapBlitEnd = Common::FRect();
        AddObjectsFlag = false;
        SelectedObjID = 0;

        Objects.clear();

        ObjRenderParams = baseRender_msg();
        ZoomFromGate = false;

        LastFrameTimeStamp = 0;

        StatsGlobal.fill( World::TPlayerStatus() );
        StatsIngame.fill( World::TPlayerStatus() );
        PlasmaObtained = 0;

        MovieStr.clear();
        Upgrades.clear();
        PlayAsOwners.clear();
        PlayAsSelectedIndex = 0;
        PlayAsLevelID = 0;
    }
};

struct TMapRegionInfo
{
    enum
    {
        STATUS_NONE      = 0,
        STATUS_DISABLED  = 1,
        STATUS_ENABLED   = 2,
        STATUS_COMPLETED = 3,
        STATUS_NETWORK   = 4
    };
    int Status = 0;
    std::string MapDirectory;
    std::string MapName;
    Common::FRect Rect;
    uint32_t RoboCount = 0;
    uint32_t FractionsBits = 0;
    Common::Point MapSize;
    bool SlowConnection = false;

    inline bool IsFraction(int32_t id) const { return (FractionsBits & (1 << id)) != 0;}
};

struct TMapRegionsNet
{
    enum
    {
        MAX_NUM = 4
    };

    int NumSets = 0;
    std::array<TBkgPicInfo, MAX_NUM> background_map;
    std::array<TBkgPicInfo, MAX_NUM> rollover_map;
    std::array<TBkgPicInfo, MAX_NUM> finished_map;
    std::array<TBkgPicInfo, MAX_NUM> enabled_map;
    std::array<TBkgPicInfo, MAX_NUM> mask_map;
    std::array<TBkgPicInfo, MAX_NUM> tut_background_map;
    std::array<TBkgPicInfo, MAX_NUM> tut_rollover_map;
    std::array<TBkgPicInfo, MAX_NUM> tut_mask_map;
    std::array<TBkgPicInfo, MAX_NUM> menu_map;
    std::array<TBkgPicInfo, MAX_NUM> input_map;
    std::array<TBkgPicInfo, MAX_NUM> settings_map;
    std::array<TBkgPicInfo, MAX_NUM> network_map;
    std::array<TBkgPicInfo, MAX_NUM> locale_map;
    std::array<TBkgPicInfo, MAX_NUM> save_map;
    std::array<TBkgPicInfo, MAX_NUM> about_map;
    std::array<TBkgPicInfo, MAX_NUM> help_map;
    std::array<TBkgPicInfo, MAX_NUM> brief_map;
    std::array<TBkgPicInfo, MAX_NUM> debrief_map;

    std::array<TMapRegionInfo, 256> MapRegions;
    NC_STACK_bitmap *MenuImage = nullptr;
    NC_STACK_bitmap *MaskImage = nullptr;
    NC_STACK_bitmap *RolloverImage = nullptr;
    NC_STACK_bitmap *FinishedImage = nullptr;
    NC_STACK_bitmap *EnabledImage = nullptr;

    size_t SelectedRegion = 0;

    ~TMapRegionsNet()
    {
        UnloadImages();
    }

    void UnloadImages();
};


struct sklt_wis
{
    int field_0 = 0;
    NC_STACK_sklt *sklts[14] = {nullptr};
    UAskeleton::Data *sklts_intern[14] = {nullptr};
    int field_72 = 0;
    int field_76 = 0;
    int field_7A = 0;
    NC_STACK_ypabact *field_7E = nullptr;
    int field_82 = 0;
    float field_86 = 0.0;
    float field_8A = 0.0;
    float field_8E = 0.0;
    float field_92 = 0.0;
    int field_96 = 0;
    int field_9A = 0;
    int field_9E = 0;
    float cl1_r = 0.0;
    float cl1_g = 0.0;
    float cl1_b = 0.0;
    float cl2_r = 0.0;
    float cl2_g = 0.0;
    float cl2_b = 0.0;
};


struct TMFWinStatus
{
    bool Valid = false;
    bool IsOpen = false;
    Common::PointRect Rect;
    std::array<int32_t, 8> Data = Common::ArrayInit<int32_t, 8>(0);
};



struct TSingleVoiceMessage
{
    int Priority = -1;
    TSndCarrier Carrier;
    NC_STACK_sample *Sample = nullptr;
    NC_STACK_ypabact *Unit = nullptr;

    TSingleVoiceMessage()
    {
        Carrier.Resize(1);
    }

    ~TSingleVoiceMessage()
    {
        SFXEngine::SFXe.StopCarrier(&Carrier);

        if (Sample)
            Sample->Delete();

    }

    void Reset()
    {
        SFXEngine::SFXe.StopCarrier(&Carrier);

        if (Sample)
            Sample->Delete();

        Carrier.Resize(1);
        Priority = -1;
        Sample = nullptr;
        Unit = nullptr;
    }
};

struct TPowerStationInfo
{
    Common::Point CellId;
    cellArea *pCell = nullptr;
    int32_t Power = 0;
    int32_t EffectivePower = 0;

    operator Common::Point() { return CellId; }
};

struct EnergyAccum
{
    uint8_t Owner = 0;
    int32_t Energy = 0;
};

struct TMobilePowerInfluence
{
    int32_t AlliedPower = 0;
    int32_t EnemyPower = 0;
    float AlliedEnergyPower = 0.0;
    float EnemyEnergyPower = 0.0;
};

// Shared runtime state used by both the automatic Regen/Drain Status Icons
// and the optional global unit FX. Keep this independent from icon assets,
// blinking and HUD visibility so world visuals never depend on UI rendering.
enum UnitEnergyVisualState
{
    UNIT_ENERGY_VISUAL_NONE  = 0,
    UNIT_ENERGY_VISUAL_REGEN = 1 << 0,
    UNIT_ENERGY_VISUAL_DRAIN = 1 << 1
};

struct TLego
{
    NC_STACK_base *Base = nullptr;
    NC_STACK_skeleton *CollisionSkelet = nullptr;
    NC_STACK_skeleton *UseCollisionSkelet = nullptr;
    uint8_t Shield = 0; // Percents
    uint8_t GUIElementID = 0;
    uint8_t CollisionMode = 0; // 0 own skeleton, 1 colsub, 2 colcomp
    // Names from SET.SDF / override.lst, used by external .sector files to
    // reuse a model of the active SET by name.
    std::string Name;
    std::string OverrideName;
    std::string CollisionName;
    // External .sector only: map icon per lego zoom (map zoom 2, 3, 4), Data-relative
    // PNG/SVG paths. Empty = the vanilla GUIElementID glyph.
    std::array<std::string, 3> MapIcon;

    /* Explode object and position */
    struct ExFX
    {
        uint8_t Index = 0;
        uint16_t ObjectID = 0;
        vec3d Position;
    };

    std::vector<ExFX> Explosions;
};

constexpr size_t SET_LEGO_LIMIT = 4096;
constexpr size_t SET_SUBSECTOR_LIMIT = 4096;

struct TSubSectorDesc
{
    int32_t StartHealth = 0;
    std::array<uint16_t, 4> HPModels = Common::ArrayInit<uint16_t, 4>(0); // Intact through destroyed model IDs; not serialized in saves.
};

struct TSectorDesc
{
    uint8_t SectorType = 0;
    uint8_t SurfaceType = 0;
    uint8_t GUIElementID = 0;
    Common::PlaneArray<TSubSectorDesc *, 3, 3> SubSectors = Common::PlaneArray<TSubSectorDesc *, 3, 3>::ArrayInit(0);
    // External .sector only: sector map icon for map zoom 0 and 1 (see TLego::MapIcon).
    std::array<std::string, 2> MapIcon;
    // External .sector only: own terrain transitions by slurp index (0-71, as in override.lst).
    // Models are owned by _externalSectors.bases.
    std::map<uint8_t, NC_STACK_base *> Fillers;
};





struct yw_arg172
{
    const char *usertxt = nullptr;
    const char *field_4 = nullptr;
    int UsageFlags = 0;
    UserData *usr = nullptr;
    int InitGameShell = 0;
};


struct yw_arg161
{
    int lvlID = 0;
    int field_4 = 0;
    bool freshStart = false;
};

struct BruchEmission
{
    vec3d position;
    mat3x3 rotation = mat3x3::Ident();
    vec3d visualPosition;
    mat3x3 visualRotation = mat3x3::Ident();
    vec3d launch = vec3d(0.0, 0.0, 0.0);
    int16_t owner = 0;
    NC_STACK_ypabact *wreck = nullptr;
};

struct ypaworld_arg146
{
    size_t vehicle_id = 0;
    vec3d pos;
    bool skip_unit_guns = false;
    // Weapon factory only. true preserves legacy behavior; false builds a
    // dimensionally valid but completely silent Weapon sound carrier.
    bool weapon_sound_events_enabled = true;
};

struct yw_130arg
{
    float pos_x = 0.0f;
    float pos_z = 0.0f;
    Common::Point CellId;
    cellArea *pcell = nullptr;
};

struct ypaworld_arg136
{
    vec3d stPos;
    vec3d vect;
    bool isect = false;
    float tVal = 0.0f;
    vec3d isectPos;
    int polyID = 0;
    UAskeleton::Data *skel = nullptr;
    int flags = 0;
    Common::Point hitCell;
    int16_t hitCollisionType = 0;
    vec3d hitSkelPos;

    ypaworld_arg136()
    {
        isect = false;
        tVal = 0.0;
        polyID = 0;
        skel = nullptr;
        flags = 0;
        hitCell = Common::Point(-1, -1);
        hitCollisionType = 0;
        hitSkelPos = vec3d(0.0, 0.0, 0.0);
    }
};

struct yw_137col
{
    vec3d pos1;
    vec3d pos2;
};

struct ypaworld_arg137
{
    int field_0 = 0;
    vec3d pos;
    int field_10 = 0;
    vec3d pos2;
    float radius = 0.0f;
    yw_137col *collisions = nullptr;
    int coll_max = 0;
    int coll_count = 0;
    int field_30 = 0;
};

struct yw_arg180
{
    int effects_type = 0;
    float field_4 = 0.0f;
    float field_8 = 0.0f;
    float field_C = 0.0f;
};

struct ypaworld_arg148
{
    int owner = 0;
    int blg_ID = 0;
    int field_C = 0;
    Common::Point CellId;
    int x = 0;
    int y = 0;
    int field_18 = 0;
};

struct yw_arg129
{
    int field_0 = 0;
    vec3d pos;
    int field_10 = 0;
    int OwnerID = 0;
    NC_STACK_ypabact *unit = nullptr;
};

struct yw_arg159
{
    NC_STACK_ypabact *unit = nullptr;
    int Priority = 0;
    std::string txt;
    int MsgID = 0;
    bool IgnoreAudioTimeScale = false;
};

struct yw_arg176
{
    int owner = 0;
    float field_4 = 0.0f;
    float field_8 = 0.0f;
};

struct yw_arg177
{
    NC_STACK_ypabact *bact = nullptr;
    int field_4 = 0;
};

struct yw_arg150
{
    NC_STACK_ypabact *unit = nullptr;
    int field_4 = 0;
    vec3d pos;
    int field_14 = 0;
    vec3d field_18;
    NC_STACK_ypabact *field_24 = nullptr;
    float field_28 = 0.0f;
};

struct yw_arg165
{
    int field_0 = 0;
    int frame = 0;
};

struct TRenderingSector;

class NC_STACK_ypaworld: public NC_STACK_nucleus //NC_STACK_base
{
friend class UserData;
friend class ModelPreview;
friend struct DatabaseSession;
friend struct DatabaseLayout;
friend class World::Parsers::UserParser;
friend class World::Parsers::SaveRoboParser;
friend class World::Parsers::SaveSquadParser;
friend class World::Parsers::SaveGemParser;
friend class World::Parsers::VhclProtoParser;
friend class World::Parsers::WeaponProtoParser;
friend class World::Parsers::BuildProtoParser;
friend class World::Parsers::SaveExtraViewParser;
friend class World::Parsers::SaveKwFactorParser;
friend class World::Parsers::SaveGlobalsParser;
friend class World::Parsers::SaveOwnerMapParser;
friend class World::Parsers::SaveBuildingMapParser;
friend class World::Parsers::SaveEnergyMapParser;
friend class World::Parsers::SaveLevelNumParser;
friend class World::Parsers::LevelStatusParser;
friend class World::Parsers::SaveHistoryParser;
friend class World::Parsers::SaveMasksParser;
friend class World::Parsers::SaveSuperBombParser;
friend class World::Parsers::SaveLuaScriptParser;

public:
    std::unique_ptr<Collision::Scene> _collisionScene;
    enum
    {
        NUM_BUILD_PROTO = 256, // vanilla 128 (IDs 0-127); blg_map cells are one byte, so 255 is the top ID

        NUM_VHCL_PROTO  = 256,
        NUM_WEAPON_PROTO = 128,
        NUM_ROBO_PROTO = 16,   //reserve

    };

public:
    struct TConstructInfo
    {
        Common::Point CellID;
        int Time = 0;
        int EndTime = 0;
        int Owner = 0;
        uint8_t BuildID = 0;
        // Plain-ground sector type drawn under the transparent construction
        // plasma (game.building_visual_genesis); -1 = none found.
        int GroundSecType = -1;
        // Owns the event until construction ends; its deleter stops all sound/FX references.
        std::shared_ptr<TSndCarrier> GenesisCarrier;
    };

    struct TNetGameEvent
    {
        int8_t EventType = 0;
        uint32_t TimeStamp = 0;
        std::string PlayerName;
        std::string Player2Name;
    };

public:
    size_t Init(IDVList &stak) override;
    size_t Deinit() override;
    virtual size_t Process(base_64arg *arg);
    virtual void ypaworld_func129(yw_arg129 *arg);
    virtual size_t GetSectorInfo(yw_130arg *arg);
    virtual void ypaworld_func131(NC_STACK_ypabact *bact);
    virtual void ypaworld_func132(void *arg);
    virtual void ypaworld_func133(void *arg);
    virtual void ypaworld_func134(NC_STACK_ypabact *bact);
    virtual void ypaworld_func135(void *arg);
    virtual void ypaworld_func136(ypaworld_arg136 *arg);
    virtual void ypaworld_func137(ypaworld_arg137 *arg);
    virtual void ypaworld_func138(void *arg);
    virtual void ypaworld_func139(GuiBase *lstvw);
    virtual void ypaworld_func140(GuiBase *lstvw);
    virtual void ypaworld_func143(void *arg);
    virtual void ypaworld_func144(NC_STACK_ypabact *bacto);
    virtual size_t ypaworld_func145(NC_STACK_ypabact *bact);
    virtual NC_STACK_ypabact * ypaworld_func146(ypaworld_arg146 *vhcl_id);
    bool ResolveChainVisualFX(const World::TChainFXConfig &config,
                              World::TChainFXConfig &playback) const;
    NC_STACK_ypabact *SpawnBruchEffect(ypaworld_arg146 *request,
                                      const BruchEmission &emission,
                                      const World::TChainFXConfig &config = {});
    NC_STACK_ypabact *SpawnVehiclePrototype(ypaworld_arg146 *request, World::TVhclProto &prototype, bool bruch);
    int GetVehicleProductionLimitRemaining(int owner, int vehicleId);
    void ApplyWorkshopUpgrades(NC_STACK_ypabact *unit, int owner = -1,
                               const Workshop::VehicleLevels *inherited = nullptr);
    void ApplyWorkshopMountedUpgrades(NC_STACK_ypabact *gun, const NC_STACK_ypabact &parent);
    void ApplyWorkshopBuildingGunUpgrades(NC_STACK_ypabact *gun, int buildingId);
    bool _workshopBenchmark = false;
    bool IsWorkshopPlayerOwner(int owner) const;
    bool IsBuildingPlacementLimitReached(int owner, int buildingId) const;
    void CountBuildingPlacement(int owner, int buildingId);
    std::map<int, int> _buildingPlacements; // player placements per building in this mission (max_placements)
    bool IsVehicleProductionLimitReached(int owner, int vehicleId);
    virtual NC_STACK_ypamissile * ypaworld_func147(ypaworld_arg146 *arg);
    virtual size_t ypaworld_func148(ypaworld_arg148 *arg);
    virtual void ypaworld_func149(ypaworld_arg136 *arg);
    virtual void ypaworld_func150(yw_arg150 *arg);
    virtual void DeleteLevel();
    void BeginLevelTeardown();
    void EndLevelTeardown();
    bool IsLevelTeardownInProgress() const;
    virtual void ypaworld_func153(bact_hudi *arg);
    virtual bool InitGameShell(UserData *usr);
    virtual void DeinitGameShell();
    virtual bool CreateTitleControls();
    virtual bool CreateSubBarControls();
    virtual bool CreateConfirmControls();
    virtual bool CreateInputControls();
    virtual bool CreateVideoControls();
    virtual bool CreateAtmosphereControls();
    virtual bool CreateDiskControls();
    virtual bool CreateLocaleControls();
    virtual bool CreateAboutControls();
    virtual bool CreateDatabaseControls();
    virtual bool CreateNetworkControls();
    virtual bool OpenGameShell();
    virtual void CloseGameShell();
    virtual void ProcessGameShell();
    virtual void ypaworld_func159(yw_arg159 *arg);
    virtual void ypaworld_func160(void *arg);
    virtual size_t ypaworld_func161(yw_arg161 *arg);
    virtual size_t ypaworld_func162(const std::string &fname);
    virtual void ypaworld_func163(base_64arg *arg);
    virtual void ypaworld_func164();
    virtual void ypaworld_func165(yw_arg165 *arg);
    virtual size_t ypaworld_func166(const std::string &langname);
    virtual void UpdateGameShell();
    virtual size_t ypaworld_func168(NC_STACK_ypabact *pbact);
    virtual size_t LoadGame(const std::string &saveFile);
    virtual size_t SaveGame(const std::string &saveFile);
    int GetTacticalMapZoomLevel() const;
    void SetTacticalMapZoomLevel(int zoomLevel);
    void SetFreshLevelTacticalMapZoom();
    virtual bool SaveSettings(UserData *usr, const std::string &fileName, uint32_t sdfMask);
    virtual size_t LoadSettings(const std::string &fileName, const std::string &userName, uint32_t sdfMask, bool updateGameShell, bool playIntro = false);
    virtual bool ReloadInput(size_t id);
    virtual size_t SetGameShellVideoMode(bool windowed);
    virtual size_t ReloadLanguage();
    virtual void ypaworld_func176(yw_arg176 *arg);
    virtual void ypaworld_func177(yw_arg177 *arg);
    virtual size_t ypaworld_func179(yw_arg161 *arg);
    virtual void ypaworld_func180(yw_arg180 *arg);
    virtual bool NetSendMessage(uamessage_base *data, size_t dataSize, const std::string &recvID, bool garantee);
    virtual bool NetBroadcastMessage(uamessage_base *data, size_t dataSize, bool garantee);

    virtual size_t ypaworld_func183(yw_arg161 *arg);
    virtual void HistoryEventAdd(const World::History::Record &arg);
    virtual void ypaworld_func185(const void *arg);

    NC_STACK_ypaworld();
    ~NC_STACK_ypaworld() override;

    const std::string ClassName() const override {
        return __ClassName;
    };


    enum YW_ATT
    {
        YW_ATT_MAPMAX_X = 0x80002000,
        YW_ATT_MAPMAX_Y = 0x80002001,
        YW_ATT_MAPSIZE_X = 0x80002002,
        YW_ATT_MAPSIZE_Y = 0x80002003,
//        YW_ATT_SECTORSIZE_X = 0x80002004,
//        YW_ATT_SECTORSIZE_Y = 0x80002005,
        YW_ATT_NORMVISLIMIT = 0x80002007,
        YW_ATT_FADELENGTH = 0x80002008,
        YW_ATT_SKYVISLIMIT = 0x80002009,
        YW_ATT_SKYFADELENGTH = 0x8000200A,
        YW_ATT_SKYHEIGHT = 0x8000200B,
        YW_ATT_SKYRENDER = 0x8000200C,
        YW_ATT_DOENERGYRECALC = 0x8000200D,
        YW_ATT_VISSECTORS = 0x8000200E,
        YW_ATT_USERHOST = 0x80002010,
        YW_ATT_USERVEHICLE = 0x80002011,
        YW_ATT_WPNPROTOS = 0x80002012,
        YW_ATT_BUILDPROTOS = 0x80002013,
        YW_ATT_VHCLPROTOS = 0x80002014,
        YW_ATT_LVLFINISHED = 0x80002015,
        YW_ATT_SCREEN_W = 0x80002016,
        YW_ATT_SCREEN_H = 0x80002017,
        YW_ATT_LOCALE_STRINGS = 0x80002018,
        YW_ATT_LVL_INFO = 0x8000201A,
        YW_ATT_DESTROY_FX = 0x8000201B,
        YW_ATT_PNET = 0x8000201C,
        YW_ATT_BUILD_DATE = 0x8000201D,     //std::string
        YW_ATT_DONT_RENDER = 0x8000201E,
        YW_ATT_INVULNERABLE = 0x8000201F
    };

    virtual void setYW_normVisLimit(int);
    virtual void setYW_fadeLength(int);
    virtual void setYW_skyVisLimit(int);
    virtual void setYW_skyFadeLength(int);
    virtual void setYW_skyHeight(int);
    virtual void setYW_skyRender(int);
    virtual void setYW_doEnergyRecalc(int);
    virtual void setYW_visSectors(int);
    int32_t GetSkyHorizonDistance() const;
    float GetEffectDrawDistance() const;
    void UpdateSkyHorizonRenderSectors();
    virtual void setYW_userHostStation(NC_STACK_ypabact *);
    bool CanShareHostUnits(const NC_STACK_ypabact *a, const NC_STACK_ypabact *b) const;
    NC_STACK_yparobo *FindAlliedHost(const NC_STACK_ypabact *host) const;
    virtual void setYW_userVehicle(NC_STACK_ypabact *);
    virtual void setYW_screenW(int);
    virtual void setYW_screenH(int);
    virtual void setYW_dontRender(bool);

    virtual int getYW_mapSizeX();
    virtual int getYW_mapSizeY();

    Common::Point GetMapSize();

    virtual int getYW_normVisLimit();
    virtual int getYW_fadeLength();
    virtual int getYW_skyHeight();
    virtual int getYW_skyRender();
    virtual int getYW_doEnergyRecalc();
    virtual int getYW_visSectors();
    virtual NC_STACK_ypabact *getYW_userHostStation();
    virtual NC_STACK_ypabact *getYW_userVehicle();

    bool IsSpectatorModeEnabled() const;
    bool IsSpectatorVehicleID(int vehicleID) const;
    int GetSpectatorVehicleProtoID() const { return _spectatorVehicleProtoID; }
    bool IsSpectatorBact(const NC_STACK_ypabact *bact) const;
    bool IsSpectatorControlled() const;
    bool CanControlUnitInSpectatorMode(const NC_STACK_ypabact *bact) const;
    bool IsSpectatorFollowActive() const;
    bool IsValidSpectatorFollowTarget(NC_STACK_ypabact *bact) const;
    void SetSpectatorFollowTarget(NC_STACK_ypabact *bact);
    void ClearSpectatorFollowTarget();
    void ReturnToSpectatorVehicle();
    bool UpdateSpectatorFollowCamera(TInputState *inpt);
    void TryActivateSpectatorMode();
    virtual std::vector<World::TWeapProto> &GetWeaponsProtos() { return _weaponProtos; };
    virtual std::vector<World::TBuildingProto> &GetBuildProtos() { return _buildProtos; };
    virtual std::vector<World::TVhclProto> &GetVhclProtos() { return _vhclProtos; };
    virtual std::vector<World::TRoboProto> &GetRoboProtos() { return _roboProtos; };
    const std::vector<World::TVhclProto> &GetVhclProtos() const { return _vhclProtos; }
    const std::vector<World::TWeapProto> &GetWeaponsProtos() const { return _weaponProtos; }
    const std::vector<World::TBuildingProto> &GetBuildProtos() const { return _buildProtos; }
    // Weapon/vehicle proto by script id, or nullptr when the id is outside the script.
    World::TWeapProto *FindWeaponProto(int id)
    { return id >= 0 && id < (int)_weaponProtos.size() ? &_weaponProtos[id] : nullptr; }
    World::TVhclProto *FindVhclProto(int id)
    { return id >= 0 && id < (int)_vhclProtos.size() ? &_vhclProtos[id] : nullptr; }
    const TSectorDesc *GetSectorDescriptor(int id) const
    { return id >= 0 && id < (int)_secTypeArray.size() ? &_secTypeArray[id] : nullptr; }
    virtual int getYW_lvlFinished();
    virtual int getYW_screenW();
    virtual int getYW_screenH();
    virtual TLevelInfo &GetLevelInfo();
    virtual int getYW_destroyFX();
    virtual NC_STACK_windp *getYW_pNET();
    virtual int getYW_invulnerable();
    bool IsDebugGameplaySlowMotionEnabled() const { return _debugGameplaySlowMotionPercent > 0; }
    int GetDebugGameplaySlowMotionPercent() const { return _debugGameplaySlowMotionPercent; }
    bool IsDebugGameplayFastMotionEnabled() const { return _debugGameplayFastMotionPercent > 0; }
    int GetDebugGameplayFastMotionPercent() const { return _debugGameplayFastMotionPercent; }
    bool IsDebugHostStationCheatEnabled() const { return _debugHostStationCheat; }
    bool IsDebugGlobalInvulnerabilityEnabled() const { return _debugGlobalInvulnerability; }
    bool IsDebugInfoEnabled() const { return _debugInfoEnabled; }
    float GetUfoSpyUiRadius() const;
    bool IsUfoSpyUiControlContext() const;
    bool IsUfoSpyUiEnabled() const { return _ufoSpyUiEnabled; }

protected:
    int LevelCommonLoader(TLevelDescription *mapp, int levelID, int a5, bool playAsOtherFaction = false);
    bool BriefingUsesAlternateFaction(int levelID) const;
    void FFeedback_Init();
    void FFeedback_StopAll();
    void FFeedback_VehicleChanged();
    void FFeedback_Update();

    void GUI_Close();

    void CameraPrepareRender(TGameRecorder *rcrd, NC_STACK_ypabact *bact, TInputState *inpt);
    bool IsAnyInput(TInputState *struc);
    void HandleDebugTimeHotkeys(TInputState *inpt, bool openUADebug, uint32_t realTime);
    bool DebugSwitchToFactionUnit(NC_STACK_ypabact *target);


    void GameShellUiOpenNetwork(); // On main menu "Multiplayer" press
    void GameShellBkgProcess();
    void GameShellBlitBkg(NC_STACK_bitmap *bitm);
    void GameShellInitBkgMode(int mode);
    bool GameShellInitBkg();

    static uint32_t PointToUint32(const Common::Point &point)
    { return (0xFFFF & point.y) << 16 | (0xFFFF & point.x); }

public:
    void GuiWinToFront(GuiBase *);
    void GuiWinOpen(GuiBase *);
    void GuiWinClose(GuiBase *);


    SDL_Color GetColor(int color_id);
    bool GetPlasmaFactionTint(int owner, GFX::TColorF *outTint);
    SDL_Color GetFactionBoxTextColor() const;
    bool ParseColorString(int color_id, const std::string &color_string);


    void SetFarView(bool farvw);
    void SetMapBorderMode(int mode) { _mapBorderMode = mode; } // MAP_BORDER_*
    void ApplyNucleusViewDistanceOverrides();

    // job 7 = support. supportRoleLost: this unit's generator is dead, so it is rated as a
    // normal vehicle again even when its prototype is a support one.
    int TestVehicle(int protoID, int job, NC_STACK_ypabact *target = nullptr, bool supportRoleLost = false);
    bool IsSupportVehicleProto(int protoID);
    // Support AI hot zones: hostile damage (fraction of max energy) and deaths of a vehicle on
    // its own land heat that sector for its owner; the heat halves every minute.
    void NoteSupportHeat(NC_STACK_ypabact *victim, float amount);
    float SupportHeatAt(const Common::Point &cell, int owner);


//protected:
    void sub_4491A0(const std::string &movie_fname);
    bool LoadProtosScript(const std::string &filename);
    void ResolveStatusProfileLinks();
    void ResolveVehicleBuffs(World::TVhclProto &proto);
    void ResolveDecalProfileLinks();
    bool LoadSpectatorVehicleProto();
    bool sb_0x4e1a88__sub0__sub0(TLevelDescription *mapp, const std::string &fname);
    void ypaworld_func158__sub4__sub1();
    bool InitDebrief();
    void FreeDebrief();
    int ypaworld_func158__sub4__sub1__sub5__sub0(TLevelDescription *mapproto, const std::string &filename);
    int sub_4DA41C(TLevelDescription *mapp, const std::string &fname);
    bool InitBriefing(int lvlid);
    void FreeBriefing();
    void BriefingInitPlayAsOwners();
    bool BriefingHasPlayAsChoices() const;
    int16_t BriefingSelectedPlayAsOwner() const;
    void BriefingCyclePlayAsOwner();
    std::vector<MapRobo> BriefingReorderRobosForPlayAs(const std::vector<MapRobo> &Robos) const;
    std::string BriefingPlayAsButtonText() const;
    bool CanRestartCompletedMission() const;
    bool RestartCompletedMission();
    bool RestoreCompletedMissionHostStart(const std::vector<MapRobo> &robos);
    void FreeBriefDataSet();
    int ypaworld_func158__sub4__sub1__sub3__sub0();
    void yw_ActivateWunderstein(cellArea *cell, int a3);
    void yw_InitTechUpgradeBuildings();

    void DoSectorsEnergyRecalc();
    void RecalcSectorsPowerForPS(const TPowerStationInfo &ps);
    void AddMobileVehiclePowerToAccumMap();
    bool IsValidMobilePowerGenerator(NC_STACK_ypabact *unit);
    TMobilePowerInfluence FindMobilePowerInfluenceForUnit(NC_STACK_ypabact *target);
    uint8_t GetUnitEnergyVisualState(NC_STACK_ypabact *target);

    void sub_4D12D8(int id, int a3, bool restoring = false);
    void sub_4D1594(int id, bool restoring = false);
    void sub_4D1444(int id, bool restoring = false);
    int LoadingParseSaveFile(const std::string &filename);
    void LoadingUnitsRefresh();
    int ParseSettingsFile(const std::string &fname, uint32_t sdfMask);
    void listSaveDir(const std::string &saveDir);
    bool InitMapRegionsNet();
    int yw_ParseWorldIni(const std::string &filename);
    bool sb_0x4e1a88__sub0(const std::string &fname, bool multiplayer);
    int sb_0x4e1a88(bool multiplayer);
    int yw_ScanLevels();
    int yw_RestoreVehicleData();
    void EnableLevelPasses();
    int load_fonts_and_icons();
    int yw_LoadSet(int setID);

    void FreeLegos();
    void FreeFillers();

    void DrawMapRegionsTutorial();
    void DrawMapRegions();

    void RenderGame(base_64arg *bs64, int a2);
    void RenderAdditionalBeeBox(Common::Point sect, TRenderingSector *sct, baseRender_msg *bs77);
    void RenderSector(TRenderingSector *sct, baseRender_msg *bs77);
    void yw_renderSky(baseRender_msg *rndr_params);
    void RenderSuperItems(baseRender_msg *arg);
    void RenderSuperWave(vec2d pos, vec2d fromPos, baseRender_msg *arg);
    void RenderFillers(baseRender_msg *arg);

    void PrepareFiller(cellArea *sct, cellArea *sct2, float v9h, float v8h, bool vertical, TCellFillerCh *out, bool force = false);
    void PrepareAllFillers();

    bool IsVisibleMapPos(vec2d pos);

    //PRT - Position Robo Target
    void RefreshUnitPRT(NC_STACK_ypabact *unit, NC_STACK_ypabact *robo, bool isRobo);
    NC_STACK_ypabact * sb_0x47b028__sub0(uint32_t bactid); // CHECK IT

    void yw_processVhclDataMsgs(uamessage_vhclData *msg, NC_STACK_ypabact *host_node);
    NC_STACK_ypabact * yw_getHostByOwner(uint8_t owner);
    void yw_netApplyVhclDataE(NC_STACK_ypabact *bact, uamessage_vhclDataE *dat, int id, uint32_t timestamp);
    void yw_netApplyVhclDataI(NC_STACK_ypabact *bact, uamessage_vhclDataI *dat, int id, uint32_t timestamp);
    void NetRemove(NC_STACK_ypabact *bct);
    void NetReleaseMissiles(NC_STACK_ypabact *bact);
    void sub_4F1BE8(NC_STACK_ypabact *bct);
    void BriefingSetObject(const TBriefObject &obj, bool doAdd);


    static std::unique_ptr<TileMap> yw_LoadFont(const std::string &fontname);
    static std::unique_ptr<TileMap> yw_LoadTileSet(const std::string &bitmap, Common::Point chrSz, Common::Point delta, Common::Point cr, Common::Point offset);
    NC_STACK_ypabact * FindBactByCmdOwn(uint32_t commandID, char owner);
    NC_STACK_ypabact * FindLiveBactByGid(int32_t gid);


    bool yw_createRobos(const std::vector<MapRobo> &Robos);
    bool yw_NetSetHostStations(const std::vector<MapRobo> &Robos);
    void yw_InitSquads(const std::vector<MapSquad> &squads);


    NC_STACK_ypabact *yw_createUnit(int model_id);
    NC_STACK_ypabact *SpawnInlinePhysicalFX(const World::TChainFXConfig &config,
                                            const vec3d &pos, const mat3x3 &rot,
                                            const vec3d &launch, int16_t owner,
                                            NC_STACK_ypabact *deadWreck = nullptr,
                                            const std::shared_ptr<World::TChainFXPhysical> &profile = {});
    void sb_0x456384(const Common::Point &cellId, int ownerid2, int blg_id, int a7);
    void SetupPowerStationInfo(cellArea *cell, int power, int buildingId);
    void ResetAccumMap();

    void CellSetOwner(cellArea *cell, uint8_t owner);

    void DestroyAllGunsInSector(cellArea *cell);
    void DestroyUnitsCoveredByBuilding(cellArea *cell, uint8_t buildingID);
    bool BuildingConstructBegin(cellArea *cell, uint8_t buildingID, int owner, int cTime);
    // 3x3 sector type made only of ground (BODEN) meshes, preferring the given
    // surface type; -1 when the set has none.
    int FindPlainGroundSecType(uint8_t surfaceType);
    void BuildingConstructUpdate(int dtime);
    void BuildingParticleFXUpdate();
    bool IsAnyBuildingProcess(int owner) const;

    void debug_info_draw(TInputState *inpt);
    void debug_count_units();
    void debug_draw_coll_spheres();
    void DebugDrawInfoOverlay();
    void ExpireDebugBlastRings();
    void DebugAddBlastRing(const vec3d &pos, float radius, uint8_t r, uint8_t g, uint8_t b);
    void DebugAddAtDeathSphere(const vec3d &pos, float radius);

    // OpenNeoUA custom: artillery shell bombardment markers + manual map-click control.
    void AddArtilleryShellMarker(const vec3d &pos, float radius, int owner, uint32_t sourceGid, const std::string &markerPath, bool pending, int lingerMs);
    void RemovePendingArtilleryShellMarker(uint32_t sourceGid);
    void ExpireArtilleryShellMarkers();
    void ClearArtilleryShellMarkers();
    void RenderArtilleryShellMapMarkers();
    void RenderGroundAreaMarkers(baseRender_msg *arg);
    bool GetArtilleryShellAimPreview(vec3d *target, SDL_Color *color, std::string *markerPath);
    void RenderLaserMapBeams(int mapTilesetId);
    void RenderMobilePowerMapAreas(bool nativeHairline);
    bool HandleArtilleryShellMapClick(); // 2D-map: select an artillery shell, then click a target zone

    void ProfileCalcValues();


    void SendCRC(int lvlid);

    void UpdateGuiSettings();
    void LoadGuiFonts();
    void CreateNewGuiElements();
    void DeleteNewGuiElements();

    void HistoryAktCreate(NC_STACK_ypabact *bact);
    void HistoryAktKill(NC_STACK_ypabact *bact);


    int sub_449678(TInputState *struc, int kkode);

    bool yw_write_units(FSMgr::FileHandle *fil);
    bool yw_write_robo(NC_STACK_yparobo *robo, FSMgr::FileHandle *fil);

    void ypaworld_func64__sub6__sub0();

    void ypaworld_func64__sub19__sub2__sub0__sub0(uint8_t activate, float a5, float a6, float a7);
    void ypaworld_func64__sub19__sub2__sub0(int id);
    void UpdateCustomSuperItem(int id);
    void ypaworld_func64__sub19__sub2(int id);
    void ypaworld_func64__sub19__sub1(int id);
    void ypaworld_func64__sub19__sub0(int id);
    void ypaworld_func64__sub19();
    void sub_4D16C4(int id);
    bool sub_4D1230(int id, int a3);
    bool sub_4D11C0(int id, int owner);
    bool sub_4D12A0(int owner);

    void sub_4C40AC();
    NC_STACK_ypabact *GetLastMsgSender();

    void ypaworld_func64__sub7(TInputState *inpt);
    void ypaworld_func64__sub7__sub4(TInputState *inpt);
    void ypaworld_func64__sub7__sub4__sub0(int a2);
    void ypaworld_func64__sub7__sub3__sub4(NC_STACK_ypabact *bact);
    bool ypaworld_func64__sub7__sub3__sub2();

    void yw_MouseSelect(TInputState *arg);
    void ypaworld_func64__sub21__sub1__sub0(TInputState *arg);

    void yw_MAP_MouseSelect(TClickBoxInf *winp);
    bool IsRoboMapOpen() const;
    bool IsWheelOwnedByGuiList(const TClickBoxInf &click) const;

    void ypaworld_func64__sub21__sub1__sub3__sub0(TClickBoxInf *winp);
    void yw_3D_MouseSelect(TClickBoxInf *winp);

    void ypaworld_func64__sub21(TInputState *arg);
    void ypaworld_func64__sub21__sub7();
    float sub_4498F4();

    int ypaworld_func64__sub7__sub3__sub1(TClickBoxInf *winpt);
    void yw_SMAN_MouseSelect(TClickBoxInf *winp);
    void SquadManager_InputHandle(TInputState *inpt);
    NC_STACK_ypabact * sub_4C7B0C(int sqid, int a3);

    bool recorder_create_camera();
    void recorder_updateObjectList(TGameRecorder *rcrd, float a5, int period);
    void recorder_updateObject(NC_STACK_ypabact *bact, trec_bct *oinf, TGameRecorder::TSndState *ssnd, float a5, float a6);
    void recorder_set_bact_pos(NC_STACK_ypabact *bact, const vec3d &pos);
    int recorder_go_to_frame(TGameRecorder *rcrd, int wanted_frame_id);
    void recorder_store_bact(TGameRecorder *rcrd, World::RefBactList &bct_lst);
    void recorder_store_bact( TGameRecorder *rcrd, World::MissileList &bct_lst);
    void recorder_world_to_frame(TGameRecorder *rcrd);
    void recorder_write_frame();
    NC_STACK_ypabact *recorder_newObject(trec_bct *oinf);
    void ypaworld_func163__sub1(TGameRecorder *rcrd, int a3);

    void SetShowingTooltip(int32_t id)
    {
        if ( id > _toolTipId ) // avoid flickr of tooltips
        {
            _toolTipHotKeyId = -1;
            _toolTipId = id;
        }
    }

    void SetShowingTooltipWithHotkey(int32_t id, int32_t hotkey)
    {
        if ( id > _toolTipId ) // avoid flickr of tooltips
        {
            _toolTipHotKeyId = hotkey;
            _toolTipId = id;
        }
    }

    std::string GetTooltipString() const
    {
        return Locale::Text::Tooltip(_toolTipId);
    }

    void ypaworld_func64__sub1(TInputState *inpt);
    void ypaworld_func64__sub21__sub5(int arg);


    bool ypaworld_func64__sub21__sub6(TClickBoxInf *winp);
    int ypaworld_func64__sub21__sub4(TInputState *arg, int a3);
    int ypaworld_func64__sub21__sub3();
    int UserActBuildCheck();
    int sb_0x4d3d44(TClickBoxInf *winp);
    void ypaworld_func64__sub7__sub6(TInputState *inpt);

    int yw_MouseFindCreationPoint(TClickBoxInf *winp);

    void sb_0x4c87fc(const std::string &a2, GuiBase *lstvw);
    void NetSendExitMsg(uint8_t normExit);
    void sub_449DE8(const std::string &a2);

    void LoadKeyNames();

    NC_STACK_ypabact *GetDefaultCmdr() const;
    NC_STACK_ypabact *GetNextCmdrByCmdId(uint32_t cmdrId) const;
    NC_STACK_ypabact *GetNextSquad() const;


    void InitGates();
    void UpdatePowerEnergy();
    void PowerStationErase(cellArea *cell);
    void CellSetNewOwner(cellArea *cell, NC_STACK_ypabact *a5, int newOwner);
    void CellCheckHealth(cellArea *cell, int a5, NC_STACK_ypabact *a6);
    void InitBuddies();
    void InitSuperItems();
    bool PrepareSuperItemProfile(int32_t id, World::TSuperItemProfile &outProfile);
    bool LoadAtmosphericFXProfile(const TLevelDescription &mapp);
    bool FindFieldProfile(int32_t id, World::TAtmosphericFXProfile &outProfile);
    void ClearAtmosphericFXRuntime();
    void UpdateAtmosphericFX();
    void UpdateSuperItemFalloutAtmosphericFX();
    void UpdateMobilePowerFX();
    void ClearMobilePowerFXRuntime();
    void ClearSuperItemRuntime();

    // OpenNeoUA Special Abilities (game/yw_special_ability.cpp, HUD in
    // game/yw_ui_special_ability.cpp). Off unless game.special_abilities = yes,
    // and always off in network games.
    enum SpecialAbilityCastError
    {
        ABILITY_CAST_OK = 0,
        ABILITY_CAST_UNAVAILABLE,
        ABILITY_CAST_COOLDOWN,
        ABILITY_CAST_NO_ENERGY,
        ABILITY_CAST_DARK_SECTOR,
        ABILITY_CAST_OUTSIDE_MAP
    };
    bool SpecialAbilitiesActive() const;
    // Abilities the level enables for an owner, in id order.
    std::vector<const World::TSpecialAbilityProfile *> GetSpecialAbilitiesFor(int owner) const;
    const World::TSpecialAbilityProfile *FindSpecialAbility(int32_t id) const;
    int32_t GetSpecialAbilityCooldown(int owner, int32_t id) const;
    int GetSpecialAbilityEnergyCost(const World::TSpecialAbilityProfile &ability) const;
    SpecialAbilityCastError CanCastSpecialAbility(int owner, int32_t id, const vec3d &target);
    bool CastSpecialAbility(int owner, int32_t id, const vec3d &target);
    void UpdateSpecialAbilities();
    void ClearSpecialAbilityRuntime();
    void RenderSpecialAbilityVortices(baseRender_msg *arg);
    // HUD hooks.
    void UpdateSpecialAbilityTargeting(int &mousePointer, int &tooltip, int &doAction);
    void RenderSpecialAbilityMapPreview();
    bool GetSpecialAbilityAimPreview(vec3d *target, float *radius, SDL_Color *color, std::string *markerPath);
    void CastArmedSpecialAbility();
    void FillSpecialAbilityCountdownLines(std::vector<std::pair<std::string, int>> &lines) const;
    bool IsCustomSuperItem(const TMapSuperItem &sitem) const;
    const World::TSuperItemProfile *GetSuperItemProfile(const TMapSuperItem &sitem) const;
    std::string GetSuperItemDisplayName(const TMapSuperItem &sitem) const;
    void StartCustomSuperItemDetonation(int id);
    void StartCustomSuperItemWaveEffects(int id);
    void UpdateCustomSuperItemWaveEffects(int id);
    void StopCustomSuperItemWaveEffects(int id);
    void ApplyCustomSuperItemDetonationPush(int id);
    void RestoreCustomSuperItemRuntimeAfterLoad();
    void UpdateCustomSuperItemWaveVisual(TMapSuperItem &sitem,
                                     const World::TSuperItemProfile &profile,
                                     double fadeElapsed,
                                     double fadeDuration);
    void ApplyCustomSuperItemFront(int id, float lastRadius, float currentRadius);
    void ApplyBuildingEnergyDamage(cellArea &cell, int bldX, int bldY, yw_arg129 *arg);
    void ApplyBuildingContinuousEnergyDamage(cellArea &cell, int bldX, int bldY,
                                             double rawDamage, double *remainder, yw_arg129 *arg);
    void ApplyBuildingHealthChange(cellArea *cell, int bldX, int bldY, int targetHealth, yw_arg129 *arg);
    bool LoadBlgMap(const std::string &mapName);
    bool LoadHightMap(const std::string &mapName);
    bool LoadOwnerMap(const std::string &mapName);
    bool LoadTypeMap(const std::string &mapName);
    // Sector type and start health of one cell; false (and the missing slot) for a broken sector.
    bool SetCellSectorType(cellArea &cell, uint8_t sectorId, Common::Point *badSlot = nullptr);

    void PlayIntroMovie();

    void SituationAnalyzer();

    cellArea *GetSector(int32_t x, int32_t y);
    cellArea *GetSector(const Common::Point &sec);
    cellArea &SectorAt(int32_t x, int32_t y);
    cellArea &SectorAt(const Common::Point &sec);
    cellArea &SectorAt(size_t id);

    Common::PlaneVector<cellArea> &Sectors();

    void SetMapSize(const Common::Point &sz);
    bool IsGamePlaySector(const Common::Point &sz) const;
    bool IsSector(const Common::Point &sz) const;
    bool IsSectorBorder(const Common::Point &sz, int border) const;
    int sb_0x4f8f64__sub3__sub0(const Common::Point &sector);
    TSectorCollision sub_44DBF8(int _dx, int _dz, int _dxx, int _dzz, int flags);
    void sub_44E07C(TSectorCollision &arg);
    void sub_44D8B8(ypaworld_arg136 *arg, const TSectorCollision &loc);
    void ypaworld_func137__sub0(ypaworld_arg137 *arg, const TSectorCollision &a2);

    void VoiceMessageUpdate();
    bool VoiceMessagePlayFile(const std::string &flname, NC_STACK_ypabact *unit, int priority, bool ignoreTimeScale = false);
    bool VoiceMessagePlayResourceFile(const std::string &filename, NC_STACK_ypabact *unit, int priority, bool ignoreTimeScale = false, bool externalPath = false);
    void VoiceMessagePlayMsg(NC_STACK_ypabact *unit, int priority, int msgID, bool ignoreTimeScale = false);
    void VoiceMessageCalcPositionToUnit();

    bool ProtosInit();
    void ProtosFreeSounds();

    void FreeGameDataCursors();

    struct TTransientVPParticleControls
    {
        bool enabled = false;
        bool tintAlphaAffectsAdditive = false;
        World::TVisualTint tint;
        vec3d scale;
        float lifetimeScale = 0.0f;
        int32_t fadeIn = 0;
        int32_t fadeOut = 0;

        TTransientVPParticleControls()
        : enabled(false), tintAlphaAffectsAdditive(false), tint(),
          scale(1.0, 1.0, 1.0), lifetimeScale(1.0f),
          fadeIn(0), fadeOut(0)
        {}
        explicit TTransientVPParticleControls(const World::TParticleFXConfig &config)
        : enabled(true), tintAlphaAffectsAdditive(true), tint(config.vp_trail_tint),
          scale(config.vp_trail_scale.x, config.vp_trail_scale.y, 1.0f),
          lifetimeScale(config.vp_trail_scale.z),
          fadeIn(config.vp_trail_fade_in), fadeOut(config.vp_trail_fade_out)
        {}
    };

    NC_STACK_base *ResolveVisualModel(int32_t modelId, const std::string &external3dsPath, const std::string &externalBasePath = std::string());
    int32_t SpawnTransientVisualBase(NC_STACK_base *base, const vec3d &pos, const mat3x3 &rot, int32_t lifeTime, float scale, const World::TVisualTint &tint, const vec3d &axisScale, const vec3d &spin, const TTransientVPParticleControls &particleControls, int32_t fadeIn, int32_t fadeOut, const vec3d &velocity = vec3d(0.0, 0.0, 0.0));
    int32_t SpawnTransientVisual(int32_t modelId, const std::string &external3dsPath, const std::string &externalBasePath, const vec3d &pos, const mat3x3 &rot, int32_t lifeTime, float scale = 1.0, const World::TVisualTint &tint = World::TVisualTint(), const vec3d &axisScale = vec3d(1.0, 1.0, 1.0), const vec3d &spin = vec3d(0.0, 0.0, 0.0), const TTransientVPParticleControls &particleControls = TTransientVPParticleControls(), int32_t fadeIn = 0, int32_t fadeOut = 0, const vec3d &velocity = vec3d(0.0, 0.0, 0.0));
    int32_t SpawnTransientVP(int32_t modelId, const vec3d &pos, const mat3x3 &rot, int32_t lifeTime, float scale = 1.0, const World::TVisualTint &tint = World::TVisualTint(), const vec3d &axisScale = vec3d(1.0, 1.0, 1.0), const vec3d &spin = vec3d(0.0, 0.0, 0.0), const TTransientVPParticleControls &particleControls = TTransientVPParticleControls(), int32_t fadeIn = 0, int32_t fadeOut = 0, const vec3d &velocity = vec3d(0.0, 0.0, 0.0));
    void SpawnChainFX(const World::TChainFXConfig &config, const vec3d &pos, const mat3x3 &rot);
    NC_STACK_bitmap *LoadEffectTexture(const std::string &path);
    bool SpawnGroundDecal(const World::TChainFXConfig &config, const ypaworld_arg136 &hit);
    bool SpawnGroundDecalInSphere(const World::TChainFXConfig &config, const vec3d &center, float radius);
    bool FindWorldSurfaceInSphere(const vec3d &center, float radius, ypaworld_arg136 &hit);
    void RenderGroundDecals(baseRender_msg *arg);
    // OpenNeoUA world lighting (render only): gfx.dynamic_lights,
    // gfx.shadow_distance, gfx.shadow_angle, gfx.bloom. See yw_lighting.cpp.
    void AddFlashLight(const vec3d &pos, float radius, float r, float g, float b, int32_t duration);
    void PrepareFrameLighting();
    void ClearGroundDecals();
    void ClearBuildingImpactFX(const Common::Point &cellId, int slot = -1);
    bool SpawnGroundDecalSmoke(const World::TGroundDecalSmoke &smoke, const vec3d &pos, float radius,
                               uint32_t seed, int32_t decalEndTime = 0,
                               World::BuildingPiece building = {});
    void RenderGroundDecalSmoke(baseRender_msg *arg);
    void ClearGroundDecalSmoke();
    // OpenNeoUA entity particle_fx: rise puffs for vehicles, weapons and buildings.
    World::GroundDecalSmoke::Emitter *FindEntityParticleFX(int32_t emitterId);
    void StopEntityParticleFX(int32_t emitterId);
    int32_t StartUnitParticleFX(NC_STACK_ypabact *unit, const World::TParticleFXConfig &config);
    int32_t StartBuildingParticleFX(const vec3d &pos, float radius, uint32_t seed,
                                    const World::TParticleFXConfig &config);

    // OpenNeoUA custom: terrain craters (world/terraincrater.cpp).
    // ring: sectors around position (1 = the 3x3 block).
    World::Crater::DeformationLimits TerrainCraterLimits(const vec3d &position, int ring = 1);
    bool SpawnTerrainCrater(const World::TCraterConfig &config, const ypaworld_arg136 &hit);
    void AddTerrainCrater(const World::Crater::Shape &shape);
    void ClearTerrainCratersInCell(const Common::Point &cellId);
    void ClearBuildingDents(const Common::Point &cellId, int slot);
    World::BuildingPiece ImpactBuildingPiece(const ypaworld_arg136 &hit, const vec3d &restPos,
                                              const vec3d &normal, bool *onGround = nullptr);
    void ClearTerrainCraters();
    void ReleaseRetiredTerrainCraters();
    bool TerrainCraterRebuildAllowed(double notBefore) const;
    // True where a crater about this wide was already dug, `distance` or less along the surface.
    bool TerrainCraterDugAt(const vec3d &place, double radius, double distance) const;
    void RetireTerrainCraterCopies(const World::Crater::Shape &shape);
    void RetireTerrainCraterCopiesNear(double x, double z, double reach);
    void RefreshTerrainCraterFootprints();
    int TerrainCraterSpill(int microX, int microZ);
    std::list<GFX::TMesh> *TerrainCraterPieceMeshes(const cellArea &cell, int bldX, int bldY,
                                                    int legoId, const vec3d &position);
    void ApplyTerrainCratersToFiller(TCellFillerCh *filler);
    void ApplyTerrainCraterCollision(TSectorCollision &location);
    void WriteTerrainCraters(FSMgr::FileHandle *file);
    bool ReadTerrainCrater(const std::string &value);
    bool ReadTerrainDent(const std::string &value);
    size_t TerrainCraterCount() const { return _terrainCraters.craters.size(); }
    bool TerrainCraterRestHit(const ypaworld_arg136 &hit, vec3d *pos, vec3d *normal);
    float TerrainCraterMoveNear(const vec3d &centre, float reach) const;
    uint32_t TerrainCraterRegionVersion(const vec3d &centre, float reach) const;
    float TerrainCraterDepthAt(const vec3d &support) const;
    vec3d TerrainCraterSurfacePoint(const vec3d &rest);
    void RenderWeaponTracerSegment(baseRender_msg *arg, const vec3d &start,
                                   const vec3d &end,
                                   const World::TWeaponTracerConfig &config,
                                   float tailFactor, float headFactor,
                                   uint32_t visualSeed);
    NC_STACK_base *GetSharedExternalMesh(const std::string &path);
    void ClearSharedExternalMeshes();
    NC_STACK_base *GetSharedExternalBase(const std::string &path);
    void ClearSharedExternalBases();
    bool SpawnProceduralEnergyFX(const vec3d &pos, bool plusSymbol,
                                 int32_t duration, float size, float thickness,
                                 float riseSpeed, int32_t fadeIn, int32_t fadeOut,
                                 const World::TVisualTint &tint);
    void RenderProceduralEnergyFX(baseRender_msg *arg);
    void ClearProceduralEnergyFX();
    int32_t SpawnAttachedTransientVP(int32_t modelId, NC_STACK_ypabact *owner, const vec3d &localOffset, int32_t lifeTime, float scale = 1.0, bool useOwnerTransform = false, const World::TVisualTint &tint = World::TVisualTint(), const vec3d &axisScale = vec3d(1.0, 1.0, 1.0), const vec3d &spin = vec3d(0.0, 0.0, 0.0), bool playerFirstPersonOnly = false, const vec3d &localRotation = vec3d(0.0, 0.0, 0.0), bool hideInOwnerMissileCamera = false, const TTransientVPParticleControls &particleControls = TTransientVPParticleControls(), bool followOwnerVisualTransform = false, int32_t fadeIn = 0, int32_t fadeOut = 0, const std::string &external3dsPath = std::string(), const std::string &externalBasePath = std::string());
    int32_t SpawnAttachedStatusTransientVP(int32_t modelId, NC_STACK_ypabact *owner, const vec3d &localOffset, int32_t lifeTime, bool trailOnly, bool rotateOffsetWithOwner, const vec3d &axisScale = vec3d(1.0, 1.0, 1.0), const World::TVisualTint &tint = World::TVisualTint(), const World::TVisualTint *trailTint = nullptr);
    int32_t SpawnAttachedStatusTransientMesh(const std::string &path, NC_STACK_ypabact *owner, const vec3d &localOffset, int32_t lifeTime, bool rotateOffsetWithOwner, const vec3d &axisScale = vec3d(1.0, 1.0, 1.0), const World::TVisualTint &tint = World::TVisualTint());
    int32_t SpawnAttachedStatusTransientBase(const std::string &path, NC_STACK_ypabact *owner, const vec3d &localOffset, int32_t lifeTime, bool rotateOffsetWithOwner, const vec3d &axisScale = vec3d(1.0, 1.0, 1.0), const World::TVisualTint &tint = World::TVisualTint());
    int32_t AttachStatusTransientModel(NC_STACK_base *base, NC_STACK_ypabact *owner, const vec3d &localOffset, int32_t lifeTime, bool rotateOffsetWithOwner, const vec3d &axisScale, const World::TVisualTint &tint);
    bool SampleAttachedFXLocalPosition(NC_STACK_ypabact *owner, const World::TAbsoluteOrPercent &randomMaxOffset, vec3d *localPosition);
    bool UpdateRandomFXTimer(int intervalMin, int intervalMax, int32_t &nextTime);
    int32_t SpawnRandomizedTransientVP(int32_t modelId, const vec3d &ownerPos, float randomPos, const World::TVisualTint &tint = World::TVisualTint(), int32_t lifeTime = 1000, float scale = 1.0, const vec3d &offset = vec3d(0.0, 0.0, 0.0), const vec3d &axisScale = vec3d(1.0, 1.0, 1.0), const vec3d &spin = vec3d(0.0, 0.0, 0.0), const TTransientVPParticleControls &particleControls = TTransientVPParticleControls(), int32_t fadeIn = 0, int32_t fadeOut = 0, const std::string &external3dsPath = std::string(), const std::string &externalBasePath = std::string());
    bool HasTransientVP(int32_t id) const;
    void RemoveTransientVP(int32_t id, int32_t fadeOut = 0, int32_t particleFadeOut = 0);
    void UpdateBuildingParticleFX(const World::TParticleFXConfig &config,
                                  int32_t &nextTime,
                                  const vec3d &ownerPos,
                                  uint32_t ownerSeed,
                                  int32_t *persistentId = nullptr,
                                  int32_t *emitterId = nullptr);
    void NoteUserDamageHover(NC_STACK_ypabact *attacker, NC_STACK_ypabact *target);
    std::vector<NC_STACK_ypabact *> GetUserDamageHoverTargets();
    void ClearUserDamageHoverTarget(NC_STACK_ypabact *target);
    void SetCmdrIdToSelect(int32_t id) { _cmdrIdToSelect = id; };

    World::ParticleSystem &ParticleSystem() { return _particles; };
    World::RefBactList::SnapshotWorkspace::View SnapshotBacts(const World::RefBactList &bacts)
    {
        return _bactSnapshotWorkspace.Capture(bacts);
    }

    int32_t GetLegoBld(const cellArea *cell, int bldX, int bldY);

    void ClearOverrideModels();
    void LoadOverrideModels();

    // External .sector files (sec_type = Data/....sector). They are installed in free
    // LEGO, piece and sector slots of the active SET; SET.BAS itself is never changed.
    int ResolveExternalSector(const std::string &path);
    void LoadExternalSectors();
    void ClearExternalSectors(bool keepLoadedBases = false);

    std::string GetVehicleName(uint32_t id) const;
    std::string GetVehicleName(const World::TVhclProto &proto) const;
    std::string GetBuildingName(uint32_t id, bool net = false) const;
    std::string GetBuildingName(const World::TBuildingProto &proto, bool net = false) const;

    // Get*Name prefer the script name and fall back to the localized vanilla name.
    // The unit overload also honours a per-unit display name (_gunDisplayName);
    // weapons have no localized names, so a missing script name stays empty.
    std::string ResolveGameplayVehicleName(const NC_STACK_ypabact *bact, const World::TVhclProto &proto) const;
    std::string ResolveGameplayWeaponName(const World::TWeapProto &proto) const;

    uint32_t GetGemUnlockDuration() const;
    float GetGemPopupY() const;
    double GetBareTerrainHeight(double x, double z, double fallback);
    void StartRoboDeathTimeScale(const NC_STACK_ypabact *destroyedRobo);
    bool HasActiveRoboDeathTimeScale() const;
    int32_t GetGameplayRenderTimeStamp() const;
    bool IsPlayerSprintEnabledFor(const NC_STACK_ypabact *bact) const;
    bool IsPlayerSprintActiveFor(const NC_STACK_ypabact *bact) const;
    float GetPlayerSprintHpPerSecond(const NC_STACK_ypabact *bact) const;
    float GetKamikazeFireHpPerSecond(const NC_STACK_ypabact *bact);
    // True only when the configured Sprint hotkey currently belongs to a
    // sprint-capable, directly controlled local unit. Shared by Sprint and the
    // legacy waypoint gate so one physical key cannot activate both systems.
    bool IsPlayerSprintInputHeld() const;
    float GetPlayerSprintForce(const NC_STACK_ypabact *bact) const;
    float GetPlayerSprintPitchScale(const NC_STACK_ypabact *bact) const;
    void UpdatePlayerSprint(TInputState *inpt, int32_t frameTime);
    void ResetPlayerSprint();
    void PlayConfiguredGemUnlockSound();
    // True while the classic GEM popup is on screen; outVehicleId = vehicle it shows (0 = building).
    bool IsGemPopupVisible(int32_t *outVehicleId = nullptr) const;
    void PlayConfiguredMapMarkerSound();
    void PlayConfiguredWorkshopUpgradeSound();
    void PlayConfiguredWorkshopEquipSound();
    void PlayConfiguredWorkshopPurchaseSound();
    void StartAmbientLevelSound(const TLevelDescription &mapp);
    void UpdateAmbientLevelSound();
    void StopAmbientLevelSound();
    void ResetLocations();
    void UpdateLocations();
    void RenderLocationTitle();
    void WriteLocations(FSMgr::FileHandle *file);
    void StartAtmosphericFXLoopSound();
    void StopAtmosphericFXLoopSound();
    bool StartAtmosphericFXLoopSoundInstance(const World::TAtmosphericFXProfile &profile,
                                             NC_STACK_sample *&sample,
                                             TSndCarrier &carrier);
    void StopAtmosphericFXLoopSoundInstance(NC_STACK_sample *&sample,
                                            TSndCarrier &carrier);
    int32_t GetAmbientSoundGlobalVolume() const;

    std::string GetLevelName(uint32_t id) const;
    std::string GetLevelName(const TLevelInfo &lvl) const;

    bool IsHidden(uint32_t owner) const
    {
        return (_hiddenFractions & (1 << owner)) != 0;
    }

    int8_t GetPlayerOwner() const { return _playerOwner; }

    bool IsPlasmaCurrencyEnabled() const;
    bool IsPlayingAsOtherFaction() const { return bool(_campaignProtos); }
    std::string MissionRestartSavePath() const;
    uint64_t GetPlasmaCurrency() const { return _plasmaCurrency; }
    uint64_t GetPlasmaCurrencyBank() const { return _plasmaCurrencyBank; }
    const std::set<int> &GetWorkshopOwned() const { return _workshopOwned; }
    int GetWorkshopHost() const { return _workshopHost; }
    const std::set<int> &GetWorkshopBuildings() const { return _workshopBuildings; }
    Workshop::VehicleLevels GetVehicleLevels(int id) const
    { auto it = _workshopVehicleLevels.find(id); return it != _workshopVehicleLevels.end() ? it->second : Workshop::VehicleLevels(); }
    Workshop::BuildingLevels GetBuildingLevels(int id) const
    { auto it = _workshopBuildingLevels.find(id); return it != _workshopBuildingLevels.end() ? it->second : Workshop::BuildingLevels(); }
    void ResetWorkshopProfile();
    void WorkshopCollectOwned();
    std::vector<int> WorkshopOwnedVehicles() const;
    enum { WorkshopResistanceOwner = 1, WorkshopResistanceHost = 34 }; // Resistance_Host_Station in Vehicles.cfg
    bool WorkshopOwnsHostGun(int id) const;
    bool WorkshopPurchase(int id, uint64_t cost, bool host);
    bool WorkshopEquip(int id);
    bool WorkshopDebugPlasma(uint64_t amount);
    bool WorkshopUpgrade(int category, int id, Workshop::Stat stat, int64_t cost);
    static uint64_t ParsePlasmaCurrencyAmount(const std::string &value);
    void RestorePlasmaCurrency(uint64_t amount);
    void CommitPlasmaCurrency();
    void RenderPlasmaCurrencyBank();
    uint64_t GetPlasmaCurrencyHudValue() const;
    uint8_t GetPlasmaCurrencyHudOpacity() const;
    uint64_t AddPlasmaCurrency(uint64_t amount, const vec3d &worldPos);
    void ResetPlasmaCurrencyRuntime();

public:
    //Data
    static constexpr const char * __ClassName = "ypaworld.class";

    struct TTransientVP
    {
        std::unique_ptr<NC_STACK_base::Instance> vp;
        World::BuildingPiece decalBuilding;
        int32_t id = 0;
        vec3d pos;
        mat3x3 rot;
        int32_t age = 0;
        int32_t lifeTime = 0;
        bool followOwner = false;
        int32_t followOwnerGid = 0;
        vec3d followLocalOffset;
        bool followUseOwnerTransform = false;
        bool followRotateOffset = false;
        vec3d emitterAnchor; // particle-only status FX: authored birth point, model units
        bool followOwnerVisualTransform = false;
        bool playerFirstPersonOnly = false;
        vec3d localRotation = vec3d(0.0, 0.0, 0.0);
        bool hideInOwnerMissileCamera = false;
        float scale = 1.0;
        vec3d axisScale = vec3d(1.0, 1.0, 1.0);
        vec3d spin = vec3d(0.0, 0.0, 0.0);
        vec3d velocity = vec3d(0.0, 0.0, 0.0);
        bool atmosphericFX = false;
        bool mobilePowerFX = false;
        // -1 = normal level Atmospheric FX; >= 0 = fallout owned by that SuperItem index.
        int32_t atmosphericSuperItemIndex = -1;
        bool chainFX = false;
        std::vector<NC_STACK_base *> chainBases;
        std::vector<World::TVisualTint> chainTints;
        int32_t chainIndex = -1;
        float startScale = 1.0;
        float midScale = 1.0;
        float endScale = 1.0;
        bool hasMidScale = false;
        int32_t fadeIn = 0;
        int32_t fadeOut = 0;
        double fadeDuration = 0.0;
        double fadeElapsed = -1.0;
        bool ending = false;
        int32_t endingAge = 0;
        int32_t endingDuration = 0;
        int32_t endingFadeOut = 0;
        int32_t endingParticleFadeOut = 0;
        World::TVisualTint tint; // OpenNeoUA custom: VP tint for this spawned model (e.g. laser beam body)
        // Extra brightness multiplier (0..1), separate from tint alpha. Feeds vpFadeFactor so
        // additive (One/One) surfaces dim too. 1 = neutral for every other effect.
        float intensity = 1.0f;
        TTransientVPParticleControls particleControls;

        TTransientVP(NC_STACK_base *base, const vec3d &p, const mat3x3 &r, int32_t life)
        : vp(base ? base->GenRenderInstance() : nullptr), pos(p), rot(r), lifeTime(life)
        {};
    };

    // Voxel silhouette of a unit body, built once per model and used to place
    // attached status FX (damaged, debuff, regen, drain...) with % offsets.
    // Source is the unit's collision profile when it has one, otherwise its
    // visual model (vanilla units included).
    struct TAttachedFXGeometryCache
    {
        const void *source = nullptr; // NC_STACK_base (visual) or Collision::Shape (profile)
        vec3d scale = vec3d(1.0, 1.0, 1.0);
        vec3d orientation = vec3d(0.0, 0.0, 0.0);
        std::vector<vec3d> cells;     // Centres of the occupied body voxels, actor-local.
        vec3d centre = vec3d(0.0, 0.0, 0.0); // Mean of the cells: the % offset shrinks toward it.
        float cellSize = 0.0f;
    };

    struct TDamageHoverTarget
    {
        NC_STACK_ypabact *target = nullptr;
        int32_t until = 0;
    };

    struct TGroundDecal
    {
        vec3d pos;
        World::BuildingPiece building;
        vec3d axisT;    // Decal plane, with the authored rotation already applied.
        vec3d axisB;
        vec3d axisN;    // Impact surface normal, toward where the impact came from.
        float sizeT = 0.0f;
        float sizeB = 0.0f;
        float radius = 0.0f;
        float edgeFade = 0.0f;
        // How far craters and dents may have moved the surface under the decal
        // (TerrainCraterMoveNear), worked out again when their version changes.
        float moved = 0.0f;
        uint32_t movedVersion = 0xffffffffu;
        std::array<float, GFX::DECAL_SHAPE_SAMPLES> shape{};
        ResBitmap *texture = nullptr;
        int32_t startTime = 0;
        int32_t duration = 0;
        int32_t fadeIn = 0;
        int32_t fadeOut = 0;
        bool permanent = false;
        World::TVisualTint tint;
    };

    struct TProceduralEnergyFX
    {
        vec3d pos;
        bool plusSymbol = false;
        int32_t startTime = 0;
        int32_t duration = 1000;
        float size = 30.0f;
        float thickness = 5.0f;
        float riseSpeed = 100.0f;
        int32_t fadeIn = 150;
        int32_t fadeOut = 300;
        World::TVisualTint tint;
    };

    struct TPlasmaCurrencyPopup
    {
        vec3d worldPos;
        uint64_t amount = 0;
        int32_t startTime = 0;
    };

    UserData *_GameShell = nullptr;

    Common::Point _mapSize;

    Common::PlaneVector<cellArea> _cells;
    Common::PlaneVector<TCellFillerCh> _cellsVFCache;
    Common::PlaneVector<TCellFillerCh> _cellsHFCache;

    // Visual-only target used to keep the upper edge of the vanilla RAND
    // border walls level while preserving their ground geometry and gameplay.
    float _borderWallTopY = 0.0f;
    bool _borderWallTopReady = false;
    int _mapBorderMode = 0; // MAP_BORDER_*

    vec2d _mapLength;

    Common::PlaneVector<EnergyAccum> _energyAccumMap;
    std::map<int32_t, TPowerStationInfo> _powerStations;
    std::vector<NC_STACK_ypabact *> _mobileGenerators; // generator carriers, collected once per frame
    int32_t _mobileGeneratorsStamp = -1;

    int32_t _nextPSForUpdate = 0;
    int32_t _setId = 0;

    NC_STACK_base *_setData = nullptr;
    World::RefBactList _unitsList;
    World::RefBactList _deadCacheList;
    World::RefBactList::SnapshotWorkspace _bactSnapshotWorkspace;
    std::vector<NC_STACK_base *> _vhclModels;
    std::array<TLego, SET_LEGO_LIMIT> _legoArray;
    std::array<TSubSectorDesc, SET_SUBSECTOR_LIMIT> _subSectorArray;
    std::array<TSectorDesc, 256> _secTypeArray;
    size_t _setLegoCount = 0;   // LEGO rows owned by the active SET.SDF
    size_t _setPieceCount = 0;  // piece (sub sector) rows owned by the active SET.SDF
    struct TExternalSectors
    {
        std::map<std::string, int> slots; // normalized .sector path -> sector slot (-1 = failed)
        std::map<std::string, NC_STACK_base *> bases; // owned BASE/3DS models of installed sectors
        std::vector<size_t> legos, pieces, sectors;
        bool mapIcons = false; // any installed sector or model has a map_icon
    } _externalSectors;

    std::vector<World::TVhclProto> _vhclProtos;
    std::map<int, World::TVhclProto> _bruchProtos;
    std::vector<World::TWeapProto> _weaponProtos;
    std::vector<World::TBuildingProto> _buildProtos;

    struct MissionPrototypes
    {
        std::vector<World::TVhclProto> Vehicles;
        std::vector<World::TWeapProto> Weapons;
        std::vector<World::TBuildingProto> Buildings;
        std::map<int, World::TVhclProto> Effects;
        std::map<int32_t, World::TVehicleBuffConfig> Buffs;
        std::map<int32_t, World::TWeaponDebuffConfig> Debuffs;
        std::map<int32_t, World::TGroundDecalProfile> Decals;
        std::map<int32_t, World::TSuperItemProfile> SuperItems;
        std::map<int32_t, World::TSpecialAbilityProfile> SpecialAbilities;
        std::map<int32_t, World::TAtmosphericFXProfile> AtmosphericEffects;
    };
    void SwapMissionPrototypes(MissionPrototypes &protos);
    bool LoadAlternateMissionPrototypes();
    std::unique_ptr<MissionPrototypes> _campaignProtos;
    bool _alternateFactionDebrief = false;
    std::vector<World::TRoboProto> _roboProtos;
    std::map<int32_t, World::TVehicleBuffConfig> _buffProfiles;
    std::map<int32_t, World::TWeaponDebuffConfig> _debuffProfiles;
    std::map<int32_t, World::TGroundDecalProfile> _decalProfiles;
    std::map<int32_t, World::TSuperItemProfile> _superItemDefs;
    std::map<int32_t, World::TSpecialAbilityProfile> _specialAbilityDefs;

    struct TSpecialAbilityCast
    {
        enum Phase { PHASE_COUNTDOWN = 0, PHASE_OPEN, PHASE_CLOSING };
        enum { CLOSING_TAIL = 6000 };
        int32_t abilityId = 0;
        uint8_t owner = 0;
        uint32_t serial = 0;
        vec3d pos;               // ground point of the target
        int phase = PHASE_COUNTDOWN;
        int32_t timer = 0;       // countdown left, then time open, then closing tail
        int32_t nextWave = 0;
        int32_t lastSpawnWave = -1; // open phase time of the last successful release
        int32_t vortexCloseFrom = -1; // open phase time at collapse, or -1 if unopened
        int spawned = 0;
        int lastSec = -1;
        int lastTenSec = -1;
        std::vector<int32_t> unitGids;
        struct TLaserStrike
        {
            vec3d start;
            vec3d end;
            int32_t age = 0;
            int32_t life = 0;
            float width = 0.0f;
            uint32_t seed = 0;
            // Falling wrecks only: bend of the path, and the hit on arrival.
            vec3d via;
            bool airHit = false;
            int16_t vehicle = 0; // scrap rain: the falling wreck, 0 = a beam
        };
        std::vector<TLaserStrike> laserStrikes;
        struct TScrapImpact
        {
            vec3d pos;
            int32_t age = 0;
            int32_t life = 0;
            float radius = 0.0f;
            uint32_t seed = 0;
        };
        std::vector<TScrapImpact> scrapImpacts;
        struct TCaptureFlash
        {
            vec3d pos;
            int32_t age = 0;
        };
        std::vector<TCaptureFlash> captureFlashes;
        uint8_t nextStrikeSoundSlot = 0;
        float patrolY = 0.0f; // air raid: height of the circling craft
        // Fractional energy_per_second damage kept per target while the area is open.
        std::map<const NC_STACK_ypabact *, double> continuousDamageRemainders;
        GFX::TMesh vortexCore;
        GFX::TMesh vortexLight;
        GFX::TMesh worldLight; // world-space beam or missile trails
        std::unique_ptr<TSndCarrier> carrier; // slots: cast, open, loop, close, strike 0..2, launch 0..1
    };
    // Scripted flight of the air raid craft: display only, no unit exists.
    struct TAbilityCraftPose
    {
        vec3d pos;
        mat3x3 rot;
        float scale = 1.0f;
        float amount = 0.0f; // 0 inside the portal, 1 on patrol
    };
    int GetAbilityCraftCount(const World::TSpecialAbilityProfile &ability) const;
    // Vehicles the scrap rain can drop: spawn_vehicle, or every real vehicle loaded.
    std::vector<int16_t> GetAbilityWrecks(const World::TSpecialAbilityProfile &ability) const;
    World::TVhclProto *GetAbilityCraftProto(const World::TSpecialAbilityProfile &ability, int index);
    bool GetAbilityCraftPose(const World::TSpecialAbilityProfile &ability, const TSpecialAbilityCast &cast,
                             int index, TAbilityCraftPose *pose) const;
    void RenderAirRaid(baseRender_msg *arg, TSpecialAbilityCast &cast, const World::TSpecialAbilityProfile &ability);
    void RenderPhantomMuster(baseRender_msg *arg, TSpecialAbilityCast &cast, const World::TSpecialAbilityProfile &ability);
    // A missile of the air raid has exploded: the ability's damage happens there.
    void LandAbilityMissile(NC_STACK_ypamissile *missile);
    std::list<TSpecialAbilityCast> _specialAbilityCasts;
    // Cooldown left per owner and ability id, in engine ticks.
    std::array<std::map<int32_t, int32_t>, 8> _specialAbilityCooldowns;
    std::array<int32_t, 8> _specialAbilityAiThink {};
    uint32_t _specialAbilitySerial = 0;
    // Player HUD: ability armed for targeting (0 = none), list row, 3D preview.
    int32_t _specialAbilityArmed = 0;
    vec3d _specialAbilityTarget;
    int8_t _specialAbilityTargetState = -1; // -1 none, 0 invalid, 1 valid (this frame)
    std::vector<std::string> _specialAbilityVoiceQueue;
    std::map<int32_t, World::TAtmosphericFXProfile> _fieldProfiles;
    std::vector<World::TSuperItemProfile> _superItemProfiles;
    World::TAtmosphericFXProfile _atmosphericFXProfile;

    struct TMobilePowerFXSound
    {
        NC_STACK_sample *sample = nullptr;
        std::unique_ptr<TSndCarrier> carrier;
    };
    std::vector<World::TAtmosphericFXProfile> _superItemFalloutAtmosphericFXProfiles;
    std::vector<std::unique_ptr<TSndCarrier>> _superItemSoundCarriers;
    std::vector<std::unique_ptr<TSndCarrier>> _superItemWaveSoundCarriers;
    std::vector<std::unique_ptr<TSndCarrier>> _superItemFalloutSoundCarriers;
    std::vector<NC_STACK_sample *> _superItemFalloutSoundSamples;
    std::vector<uint8_t> _superItemFalloutActive;
    NC_STACK_sample *_ambientSoundSample = nullptr;
    TSndCarrier _ambientSoundCarrier;
    std::vector<World::Location> _locations;
    World::LocationEntryState _locationEntry;
    std::vector<NC_STACK_sample *> _locationSamples;
    std::vector<bool> _locationSoundAttempted;
    TSndCarrier _locationCarrier;
    NC_STACK_sample *_atmosphericFXLoopSoundSample = nullptr;
    TSndCarrier _atmosphericFXLoopSoundCarrier;
    std::map<int32_t, World::TAtmosphericFXProfile> _mobilePowerFXProfileCache;
    std::map<int32_t, TMobilePowerFXSound> _mobilePowerFXSounds;

    std::list<NC_STACK_base *> _overrideModels;
    std::list<TTransientVP> _transientVPs;
    int32_t _nextTransientVPId = 1;

    std::list<TGroundDecal> _groundDecals;

    // Short light flashes of explosions (gfx.dynamic_lights), oldest first.
    struct TFlashLight
    {
        vec3d pos;
        float radius = 0.0f;
        float r = 0.0f, g = 0.0f, b = 0.0f;
        int32_t start = 0;
        int32_t duration = 0;
    };
    std::deque<TFlashLight> _flashLights;
    World::Crater::State _terrainCraters;
    std::map<std::string, NC_STACK_bitmap *> _effectTextures;
    std::vector<World::GroundDecalSmoke::Emitter> _groundDecalSmoke;
    std::vector<World::GroundDecalSmoke::Emitter> _unitParticleFX;
    // gfx.ground_decal_effect_draw_limit: range of the nearest emitters, from the last frame.
    float _groundDecalSmokeDrawRange = std::numeric_limits<float>::max();
    std::vector<float> _groundDecalSmokeDistances;
    int32_t _nextParticleEmitterId = 1;
    std::map<std::string, NC_STACK_base *> _sharedExternalMeshes;
    std::map<std::string, NC_STACK_base *> _sharedExternalBases;
    std::vector<TProceduralEnergyFX> _proceduralEnergyFX;
    GFX::TMesh _proceduralEnergyFXQuadMesh;
    std::vector<TPlasmaCurrencyPopup> _plasmaCurrencyPopups;
    std::vector<TAttachedFXGeometryCache> _attachedFXGeometryCache;
    std::vector<TDamageHoverTarget> _damageHoverTargets;
    std::map<int32_t, TConstructInfo> _inBuildProcess; // Buildings in creation process
    std::array<int16_t, 256> _buildHealthModelId = Common::ArrayInit<int16_t, 256>(0);
    Common::PlaneArray<uint8_t, 64, 64> _sqrtTable = Common::PlaneArray<uint8_t, 64, 64>::ArrayInit(0);

    NC_STACK_ypabact *_viewerBact = nullptr;
    vec3d _viewerPosition;
    mat3x3 _viewerRotation;
    NC_STACK_ypabact *_spectatorFollowTarget = nullptr;
    TF::TForm3D _spectatorFollowView;
    float _spectatorFollowDistance = 900.0;
    float _spectatorFollowTargetDistance = 900.0;
    float _spectatorFollowYaw = 0.0;
    float _spectatorFollowPitch = 0.25;
    float _spectatorFollowTerrainRaise = 0.0;
    bool _spectatorFollowCameraInitialized = false;
    int32_t _spectatorVehicleProtoID = -1;

    NC_STACK_base *_skyObject  = nullptr;
    vec3d _skyBaseScale = vec3d(1.0, 1.0, 1.0);
    int32_t _skyAppliedHorizonDistance = -1;

    int32_t _renderSectors = 0; // Internal sector window derived from Sky Horizon Distance

    NC_STACK_base *_beeBox = nullptr;
    NC_STACK_skeleton *_colsubSkeleton  = nullptr;
    NC_STACK_skeleton *_colcompSkeleton  = nullptr;
    NC_STACK_bitmap *_tracyBitmap  = nullptr;
    NC_STACK_bitmap *_shadermpBitmap  = nullptr;

    bool _doNotRender = false;

    Common::PlaneArray<NC_STACK_base *, 6, 6> _fillersHorizontal = Common::PlaneArray<NC_STACK_base *, 6, 6>::ArrayInit(nullptr);
    Common::PlaneArray<NC_STACK_base *, 6, 6> _fillersVertical = Common::PlaneArray<NC_STACK_base *, 6, 6>::ArrayInit(nullptr);

    NC_STACK_skeleton *_fillerSide = nullptr;
    NC_STACK_skeleton *_fillerCross = nullptr;

    int32_t _normalVizLimit = 0;
    int32_t _normalFadeLength = 0;
    int32_t _skyVizLimit = 0;
    int32_t _skyFadeLength = 0;
    int32_t _skyHeight = 0;
    bool _skyRender = true;
    bool _doEnergyRecalc = true; // Update powerstations energy give

    int32_t audio_volume = 0;

    bool _hasSGMSave = false;
    bool _hasRSTSave = false;

    bool _gamePaused = false;
    uint32_t _gamePausedTimeStamp = 0;
    int _debugGameplaySlowMotionPercent = 0;
    int16_t _debugSpeedKey = Input::KC_NONE;
    uint32_t _debugSpeedKeyStart = 0;
    bool _debugSpeedResetDone = false;
    int _debugGameplayFastMotionPercent = 0;
    bool _debugGameplayFrozen = false;
    bool _debugHostStationCheat = false;
    bool _debugGlobalInvulnerability = false;
    // Detailed UFO Spy UI (HP/shield/status bars) is opt-in at runtime.
    // The lightweight faction arrows inside spy_ui_radius stay available even
    // while this detail overlay is disabled.
    bool _ufoSpyUiEnabled = false;
    bool _levelTeardownInProgress = false;

    int32_t _timeStamp = 0;
    int32_t _frameTime = 0;
    uint32_t _framesElapsed = 0;

    std::string _buildDate;

    bool _playerHSDestroyed = false;

    bool _fireBtnIsDown = false; // true - fire btn is down, contigues
    bool _fireBtnDownHappen = false; // true happen on down, single
    bool _weaponSwitchBtnIsDown = false; // edge-triggered manual weapon selection
    bool _cycleTargetBtnIsDown = false;   // edge-triggered homing target cycle
    bool _ufoSpyBindingIsDown = false;     // edge latch for the remappable UFO Spy Mode binding
    bool _hideVehicleBindingIsDown = false; // edge latch for the remappable Hide Vehicle binding
    bool _guiLoaded = false;

    std::array<std::unique_ptr<TileMap>, 92> _guiTiles;

    GuiBaseList _guiActive;

    Common::Point _screenSize;

    bool _guiDragging = false;
    GuiBase *_guiDragElement = nullptr;
    Common::Point _guiDragPos;
    bool _guiDragDefaultMouse = false;

    bool _mouseGrabbed = false; // Grab mouse for unit steer-turn

    int32_t _toolTipId = 0;
    int32_t _toolTipHotKeyId = -1; // Used to display hotkey name

    std::array<SDL_Color, World::COLOR_MAX_NUMBER> _iniColors = {};

    uint32_t _msgTimestampGates = 0;
    uint32_t _msgTimestampHSReturn = 0;
    uint32_t _msgTimestampEnemySector = 0;
    uint32_t _msgTimestampPSUnderAtk = 0;

    uint32_t _vehicleTakenControlTimestamp = 0;
    uint32_t _vehicleTakenCommandId = 0;

    bool _invulnerable = false;

    int32_t _fontH = 0;
    int32_t _fontDefCloseW = 0;
    int32_t _fontVBScrollW = 0;
    int32_t _fontHScrollH = 0;
    int32_t _fontBorderW = 0;
    int32_t _fontBorderH = 2;
    int32_t _fontVScrollH = 0;

    int32_t _iconOrderW = 0;
    int32_t _iconOrderH = 0;
    int32_t _iconHelpW = 0;
    int32_t _iconHelpH = 0;

    int32_t _upScreenBorder = 0;
    int32_t _downScreenBorder = 0;

    uint32_t _guiActFlags = 0;
    uint32_t _doAction = World::DOACTION_0;

    cellArea *_cellOnMouse = nullptr;
    vec3d _cellMouseIsectPos; // intersect position in cell

    vec3d _mouseVector; // normalized mouse cursor vector

    NC_STACK_ypabact *_bactOnMouse = nullptr;
    float _mouseSelDistance = 0.0;
    Common::Point _prevMousePos;
    NC_STACK_ypabact *_bactPrevClicked = nullptr; // used for dblclick
    bool _worldSelectDragArmed = false;
    bool _worldSelectDragActive = false;
    Common::Point _worldSelectDragStart;
    Common::Point _worldSelectDragCurrent;
    bool _moveOrderFeedbackActive = false;
    vec3d _moveOrderFeedbackPos;
    uint32_t _moveOrderFeedbackStartTime = 0;
    std::vector<TAttackOrderFeedbackEntry> _attackOrderFeedbacks;

    bool _makingWaypointsMode = false;
    int32_t _waypointCount = 0;
    vec3d _firstWaypointPosition;

    std::array<NC_STACK_bitmap *, 11> _mousePointers = Common::ArrayInit<NC_STACK_bitmap *, 11>(nullptr);

    bool _mouseCursorHidden = false;
    Common::Point _mouseCursorHidePos;

    update_msg _updateMessage;

    int8_t _showDebugMode = 0; // debug info draw modes
    bool _showCollDebug = false; // F9: draw collision sphere overlay
    bool _hideHudForScreenshots = false; // F10: hide gameplay HUD/screenshots UI
    bool _debugInfoEnabled = false; // F1: F3-style information overlay (new debug)

    // F9 debug: transient debug spheres (blast area, at-death volume). Recorded on weapon detonation,
    // fade out after a short time. Only populated while _showCollDebug is on.
    struct DebugBlastRing
    {
        vec3d   pos;
        float   radius       = 0.0f;
        uint8_t r            = 255;
        uint8_t g            = 255;
        uint8_t b            = 255;
        int32_t createdStamp = 0;
        int32_t expireStamp  = 0;
    };
    std::vector<DebugBlastRing> _debugBlastRings;

    // OpenNeoUA custom: active artillery shell bombardment markers for the opened strategic map.
    // Independent of the F9 overlay; an active zone remains visible only while
    // shells aimed at that zone are still in flight. Pending cooldown orders use
    // one replaceable marker per artillery platform.
    struct ArtilleryShellMarker
    {
        vec3d   pos;
        float   radius      = 0.0f;
        int32_t expireStamp = 0;
        uint32_t sourceGid  = 0;
        uint8_t owner       = 0;
        std::string markerPath;
        bool pending        = false;
    };
    std::vector<ArtilleryShellMarker> _artilleryShellMarkers;

    // OpenNeoUA custom: gid of the artillery shell the player selected on the 2D map for a
    // manual strike (0 = none). Stored by gid, not pointer, so a unit dying
    // between the select-click and the target-click can never dangle.
    uint32_t _artilleryShellManualGid = 0;
    // Bombardment radius of the selected artillery shell, cached so the authored SVG
    // preview scales to the real target zone while it follows the cursor.
    float _artilleryShellManualRadius = 0.0f;
    // Terrain-laid copies of the area marker art for the 3D view (GPU buffers reused).
    std::list<GFX::TMesh> _groundAreaMarkerMeshes;

    int32_t _polysCount = 0;
    int32_t _polysDraw = 0;
    uint16_t _FPS = 0;

    bool _playerInHSGun = false;
    uint8_t _ownerOldCellUserUnit = 0; // Used to check entering enemy sector

    NC_STACK_ypabact *_userRobo = nullptr;
    NC_STACK_ypabact *_userUnit = nullptr;
    enum PlayerSprintState : uint8_t
    {
        PLAYER_SPRINT_READY,
        PLAYER_SPRINT_RAMP_UP,
        PLAYER_SPRINT_ACTIVE,
        PLAYER_SPRINT_RAMP_DOWN
    };
    PlayerSprintState _playerSprintState = PLAYER_SPRINT_READY;
    NC_STACK_ypabact *_playerSprintUnit = nullptr;
    int32_t _playerSprintPhaseElapsed = 0;
    float _playerSprintFactor = 0.0f;
    float _playerSprintEnergyRemainder = 0.0f;
    int32_t _playerSprintEnergyDrainElapsedMs = 0;

    std::array<uint32_t, 8> _countSectorsPerOwner = Common::ArrayInit<uint32_t, 8>(0);
    std::array<uint32_t, 8>  _countUnitsPerOwner = Common::ArrayInit<uint32_t, 8>(0);
    std::array<float, 8> _reloadRatioClamped = Common::ArrayInit<float, 8>(0.0); // clamped to 0.0..1.0
    std::array<float, 8> _reloadRatioPositive = Common::ArrayInit<float, 8>(0.0); // 0 and positive

    std::vector<NC_STACK_ypabact *> _cmdrsRemap;
    uint32_t _activeCmdrID = 0; // active CMDR ID
    int32_t _activeCmdrRemapIndex = 0; // index in _cmdrsRemap
    int32_t _activeCmdrKidsCount = 0; // count of alive units in active squad
    int32_t _cmdrIdToSelect = -1;

    uint32_t _prevUnitId = 0;

    NC_STACK_ypabact *_lastMsgSender = nullptr;

    int32_t _screenShotCount = 0;

    bool _screenShotSeq = false;
    int32_t _screenShotSeqId = 0; //Screenshoting sequence id
    int32_t _screenShotSeqFrame = 0; //Screenshoting frame

    std::unique_ptr<TGameRecorder> _replayPlayer; // For play replay
    std::unique_ptr<TGameRecorder> _replayRecorder; // For record replay

    bact_hudi _guiVisor;
    std::vector<NC_STACK_ypabact *> _hudMissileMultiLockTargets;

    std::vector<TMapGem> _techUpgrades; // tech upgrades in level
    int32_t _upgradeId = 0;
    uint32_t _upgradeTimeStamp = 0;
    int32_t _roboDeathTimeScaleEndTime = 0;
    int32_t _kamikazeFireTimeScaleDrainGid = 0;
    double _kamikazeFireTimeScaleHpDrainRemainder = 0.0;
    bool _kamikazeFireInputWasHeld = false;
    int32_t _upgradeVehicleId = 0;
    int32_t _upgradeWeaponId = 0;
    int32_t _upgradeBuildId = 0;
    // Vehicle whose max_active_at_once the last GEM raised (0 = none): only its popup row blinks.
    int32_t _upgradeMaxActiveVehicleId = 0;
    // Special ability unlocked by the last GEM; 0 when it unlocked none.
    int32_t _upgradeAbilityId = 0;
    std::string _gemUnlockSoundAttemptedPath;
    std::string _workshopUpgradeSoundAttemptedPath;
    std::string _workshopEquipSoundAttemptedPath;
    std::string _workshopPurchaseSoundAttemptedPath;
    std::string _mapMarkerSoundAttemptedPath;

    TMapRegionsNet _globalMapRegions; // level selector
    TLevelInfo _levelInfo; // current level information

    TBriefengScreen _briefScreen;

    // History
    Common::BlocksStream _history;
    World::History::Frame _historyLastFrame;
    bool      _historyLastIsTimeStamp = false;

    int32_t _stoudsonWaveVehicleId = 0;
    int32_t _stoudsonCenterVehicleId = 0; // Not used :-/

    bool _prepareDebrief = false; // prepare debrief and do it? or exit without
    bool _gameWasNetGame = false;
    uint8_t _userOwnerIdWasInNetGame = 0;
    std::array<int, 256> _missionMapStatusSnapshot = Common::ArrayInit<int, 256>(0);
    int32_t _missionMapStatusSnapshotLevel = 0;
    bool _missionMapStatusSnapshotValid = false;

    Common::PlaneBytes _lvlTypeMap;
    Common::PlaneBytes _lvlOwnMap;
    Common::PlaneBytes _lvlBuildingsMap;
    Common::PlaneBytes _lvlHeightMap;

    // copy of map datas on level start, for debrief
    Common::PlaneBytes _lvlPrimevalTypeMap;
    Common::PlaneBytes _lvlPrimevalOwnMap;


    sklt_wis _hud;
    struct
    {
        std::vector<std::string> rows;
        Common::Point anchor;
    } _cockpitStatusTooltip;

    bool _shellConfIsParsed = false;
    uint32_t  _preferences = 0;
    TMFWinStatus _roboMapStatus;
    TMFWinStatus _roboFinderStatus;
    TMFWinStatus _vhclMapStatus;
    TMFWinStatus _vhclFinderStatus;

    int32_t _fxLimit = 0;

    std::array<int32_t, World::CVFractionsCount> _dbgSquadCounter = Common::ArrayInit<int32_t, World::CVFractionsCount>(0);
    std::array<int32_t, World::CVFractionsCount> _dbgVehicleCounter = Common::ArrayInit<int32_t, World::CVFractionsCount>(0);
    std::array<int32_t, World::CVFractionsCount> _dbgFlakCounter = Common::ArrayInit<int32_t, World::CVFractionsCount>(0);
    std::array<int32_t, World::CVFractionsCount> _dbgRoboCounter = Common::ArrayInit<int32_t, World::CVFractionsCount>(0);
    std::array<int32_t, World::CVFractionsCount> _dbgWeaponCounter = Common::ArrayInit<int32_t, World::CVFractionsCount>(0);

    int32_t _dbgTotalSquadCount = 0;
    int32_t _dbgTotalSquadCountMax = 0;
    int32_t _dbgTotalVehicleCount = 0;
    int32_t _dbgTotalVehicleCountMax = 0;
    int32_t _dbgTotalFlakCount = 0;
    int32_t _dbgTotalFlakCountMax = 0;
    int32_t _dbgTotalRoboCount = 0;
    int32_t _dbgTotalRoboCountMax = 0;
    int32_t _dbgTotalWeaponCount = 0;
    int32_t _dbgTotalWeaponCountMax = 0;

    uint32_t _ffTimeStamp = 0;
    int32_t _ffEffectType = 0;
    float _ffPeriod = 0.0;
    float _ffMagnitude = 0.0;

    NC_STACK_windp *_netDriver = nullptr;
    uint32_t _netUpdateTimeStamp = 0;
    bool _isNetGame = false;
    bool _isNetGameStarted = false;
    int32_t _netFlushTimer = 0;

    bool _netInfoOverkill = false;

    int32_t _netStartTimer = 0;
    bool _netInterpolate = false;

    std::string _netTcpAddress; // your tcp address string (for printing)

    bool _netExclusiveGem = false;

    bool _netChatSystem = false;


    enum PFID
    {
        PFID_FPS        = 0,
        PFID_FRAMETIME  = 1,
        PFID_MARKTIME   = 2, // time elapsed for change view mask of sectors
        PFID_GUITIME    = 3,
        PFID_UPDATETIME = 4,
        PFID_RENDERTIME = 5,
        PFID_NETTIME    = 6,
        PFID_POLYGONS   = 7,
        PFID_NEWGUITIME = 8,

        PFID_MAX        = 9
    };

    int32_t _profileFramesCount = 0;
    std::array<uint32_t, PFID_MAX> _profileVals = Common::ArrayInit<uint32_t, PFID_MAX>(0);
    std::array<uint32_t, PFID_MAX> _profileMax = Common::ArrayInit<uint32_t, PFID_MAX>(0);
    std::array<uint32_t, PFID_MAX> _profileMin = Common::ArrayInit<uint32_t, PFID_MAX>(0);
    std::array<uint32_t, PFID_MAX> _profileTotal = Common::ArrayInit<uint32_t, PFID_MAX>(0);

    std::array<World::TPlayerStatus, World::CVFractionsCount> _playersStats;
    std::array<World::TPlayerStatus, World::CVFractionsCount> _gameplayStats;

    int32_t _maxRoboEnergy = 0;
    int32_t _maxReloadConst = 0;

    TSingleVoiceMessage _voiceMessage;
    std::map<std::string, World::Speech::Variants> _speechEventVariants;

    bool _joyIgnoreX = false;
    bool _joyIgnoreY = false;
    bool _joyIgnoreZ = false;

    float _oldJoyX = 0.0; // input slider 12
    float _oldJoyY = 0.0; // input slider 13
    float _oldJoyZ = 0.0; // input slider 14
    float _oldJoyHatX = 0.0; // input slider 15
    float _oldJoyHatY = 0.0; // input slider 16

    std::array<std::string, World::MOVIE_MAX_NUMBER> _movies;

    int8_t _firstContactFaction = 0;

    std::string _helpURL;
    std::string _helpSavedURL;

    bool _oneGameRes = false;
    Common::Point _shellDefaultRes;
    Common::Point _gameDefaultRes;

    GFX::GfxMode _gfxMode;
    Common::Point _shellGfxMode;

    float _maxImpulse = 0.0;


    TNetGameEvent _netEvent;


    float _vehicleSectorRatio = 0.0; // inactive: parsed (vehicle_sector_ratio) but never read; kept for INI compat
    uint32_t _defaultUnitLimit = 0;
    uint32_t _defaultUnitLimitArg = 0;
    uint32_t _defaultUnitLimitType = 0;
    uint32_t _levelUnitLimit = 0;
    uint32_t _levelUnitLimitArg = 0;
    uint32_t _levelUnitLimitType = 0;

    int16_t _kbdLastKeyHit = Input::KC_NONE;
    int32_t _tipOfDayId = 0;
    int32_t _beamEnergyStart = 0;
    int32_t _beamEnergyAdd = 0;
    int32_t _beamEnergyCapacity = 0;
    int32_t _beamEnergyCurrent = 0;

    bool _easyCheatKeys = false;

    int8_t _playerOwner = 0;

    uint64_t _plasmaCurrencyBank = 0;
    std::set<int> _workshopOwned;
    int _workshopHost = -1;
    std::set<int> _workshopBuildings;
    std::map<int, Workshop::VehicleLevels> _workshopVehicleLevels;
    std::map<int, Workshop::BuildingLevels> _workshopBuildingLevels;
    uint64_t _plasmaCurrency = 0;
    uint64_t _plasmaCurrencyHudStartValue = 0;
    uint64_t _plasmaCurrencyHudTargetValue = 0;
    int32_t _plasmaCurrencyHudPulseStartTime = 0;

    std::string _initScriptFilePath;

    std::string _luaScriptName;

    /* Allow to build multiple buildings at the same time
       Can be set in
       world: misc scope  - "multi_building"
       level: level scope  - "multi_building" */
    bool _allowMultiBuildWorld = false;
    bool _allowMultiBuildLevel = false;

    /* */
    uint32_t _worldHiddenFractions = World::OWNER_BLACK_BIT;
    uint32_t _hiddenFractions = World::OWNER_BLACK_BIT;

protected:

    /** On saved game load variables **/
    bool _extraViewEnable = false; // If you seat in robo gun
    int _extraViewNumber = -1; // robo gun index

    World::ParticleSystem _particles;

    std::unique_ptr<World::LuaEvents> _script;
};

#endif
