//
// Copyright(C) 1993-1996 Id Software, Inc.
// Copyright(C) 2005-2014 Simon Howard
// Copyright(C) 2011-2017 RestlessRodent
// Copyright(C) 2018-2026 Julia Nechaevskaya
// Copyright(C) 2024-2026 Polina "Aura" N.
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// DESCRIPTION:
//	DOOM selection menu, options, episode etc.
//	Sliders and icons. Kinda widget stuff.
//


#include <stdlib.h>
#include <ctype.h>
#include <math.h>
#include <time.h>

#include "doomdef.h"
#include "doomkeys.h"
#include "dstrings.h"
#include "d_main.h"
#include "deh_main.h"
#include "gusconf.h"
#include "i_input.h"
#include "i_swap.h"
#include "i_system.h"
#include "i_timer.h"
#include "i_video.h"
#include "m_config.h"
#include "m_controls.h"
#include "m_misc.h"
#include "v_video.h"
#include "w_wad.h"
#include "z_zone.h"
#include "r_local.h"
#include "g_game.h"
#include "m_argv.h"
#include "m_controls.h"
#include "s_sound.h"
#include "doomstat.h"
#include "sounds.h"
#include "mn_menu.h"
#include "p_local.h"
#include "v_savepreview.h"
#include "v_trans.h"
#include "g_rewind.h"
#include "st_bar.h"
#include "am_map.h"

#include "crlcore.h"
#include "crlfunc.h"
#include "crlvars.h"


#define SKULLXOFF		-32
#define LINEHEIGHT       16


boolean menuactive;

// -1 = no quicksave slot picked!
static int quickSaveSlot;

// 1 = message to be printed
static int messageToPrint;
// ...and here is the message string!
static const char *messageString;
// [JN] Certain messages needs background filling.
static boolean messageFillBG;

// message x & y
static int messageLastMenuActive;

// timed message = no input from user
static boolean messageNeedsInput;

static void (*messageRoutine)(int response);

static char *gammalvls[16][2] =
{
    { GAMMALVL05,   "0.50" },
    { GAMMALVL055,  "0.55" },
    { GAMMALVL06,   "0.60" },
    { GAMMALVL065,  "0.65" },
    { GAMMALVL07,   "0.70" },
    { GAMMALVL075,  "0.75" },
    { GAMMALVL08,   "0.80" },
    { GAMMALVL085,  "0.85" },
    { GAMMALVL09,   "0.90" },
    { GAMMALVL095,  "0.95" },
    { GAMMALVL0,    "OFF"  },
    { GAMMALVL1,    "1"    },
    { GAMMALVL2,    "2"    },
    { GAMMALVL3,    "3"    },
    { GAMMALVL4,    "4"    },
    { NULL,         NULL   },
};

// we are going to be entering a savegame string
static int saveStringEnter;              
static int saveSlot;	   // which slot to save in
static int saveCharIndex;  // which char we're editing
static boolean joypadSave = false; // was the save action initiated by joypad?

// old save description before edit
static char saveOldString[SAVESTRINGSIZE];  

// [FG] support up to 16 pages of savegames
int savepage = 0;
static const int savepage_max = 15;

static char savegamestrings[10][SAVESTRINGSIZE];
static byte savegamepreviews[10][V_SAVEPREVIEW_SIZE];
static boolean savegamepreview_present[10];

typedef struct
{
    byte skill;
    byte episode;
    byte map;
    int leveltime;
    boolean present;
} savegame_meta_t;

static savegame_meta_t savegame_meta[10];

static char endstring[160];

static boolean opldev;

// [PN] Save/Load preview area.
#define SAVE_PREVIEW_X 234
#define SAVE_PREVIEW_Y 26

//
// MENU TYPEDEFS
//

// [PN] Numeric value description for M_INPT menu items.
// Note: the item's routine must treat choice -1 as "value was typed in",
// i.e. clamp/normalize *value and apply side effects without toggling anything.
typedef struct
{
    int *value;          // Variable edited by the text input.
    int  min;            // Lowest accepted value.
    int  max;            // Highest accepted value.
    const int *enabled;  // Optional: editing needs this to be non-zero.
} menu_input_t;

typedef struct
{
    // 0 = no cursor here, 1 = ok, 2 = arrows ok
    short	status;

    // [JN] Menu item timer for glowing effect.
    short   tics;
    
    char	name[32];
    
    // choice = menu item #.
    // if status = 2,
    //   choice=0:leftarrow,1:rightarrow
    void	(*routine)(int choice);
    
    // hotkey in menu
    char	alphaKey;			

    // [PN] Numeric input description, used by M_INPT items only.
    const menu_input_t *input;
} menuitem_t;

typedef struct menu_s
{
    short		numitems;	// # of menu items ([PN] Automatic count via ITEMCOUNT() macro below)
    struct menu_s*	prevMenu;	// previous menu
    menuitem_t*		menuitems;	// menu items
    void		(*routine)(void);	// draw routine
    short		x;
    short		y;		// x,y of menu
    short		lastOn;		// last item user was on in menu
    boolean		smallFont;  // [JN] If true, use small font
    boolean		ScrollAR;	// [JN] Menu can be scrolled by arrow keys
    boolean		ScrollPG;	// [JN] Menu can be scrolled by PGUP/PGDN keys
} menu_t;

#define ITEMCOUNT(items) (sizeof(items) / sizeof((items)[0]))

// [JN] For currentMenu->menuitems[itemOn].statuses:
#define STS_SKIP -1
#define STS_NONE  0
#define STS_SWTC  1
#define STS_MUL1  2
#define STS_MUL2  3
#define STS_SLDR  4
#define STS_INPT  5

// [JN] Macro definitions for first two items of menuitem_t.
// Trailing zero initializes "tics" field.
#define M_SKIP    STS_SKIP,0  // Skippable, cursor can't get here.
#define M_SWTC    STS_SWTC,0  // On/off type or entering function.
#define M_MUL1    STS_MUL1,0  // Multichoice function: increase by wheel up, decrease by wheel down
#define M_MUL2    STS_MUL2,0  // Multichoice function: decrease by wheel up, increase by wheel down
#define M_SLDR    STS_SLDR,0  // Slider line.
#define M_INPT    STS_INPT,0  // Numeric value: wheel/arrows step, Enter/click types.

// [JN] Small cursor timer for glowing effect.
static short   cursor_tics = 0;
static boolean cursor_direction = false;

static short itemOn;            // menu item skull is on (-1 = no selection)
static short skullAnimCounter;  // skull animation counter
static short whichSkull;        // which skull to draw

// graphic name of skulls
// warning: initializer-string for array of chars is too long
static char *skullName[2] = {"M_SKULL1","M_SKULL2"};

// current menudef
static menu_t *currentMenu;

// [PN] Numeric text input state for M_INPT menu items.
static boolean numInputEnter;             // Editing is in progress.
static int     numInputItem = -1;         // Item being edited.
static int     numInputLength;            // Number of typed digits.
static int     numInputMaxLength;         // Digit limit, from menu_input_t::max.
static char    numInputString[16];        // Typed digits.
static const menu_input_t *numInputDesc;  // Value and limits of the edited item.

static const menu_input_t M_CRL_LimitFPS_Input = { &crl_fpslimit, 0, 500, &crl_uncapped_fps };
static const menu_input_t M_CRL_SFXChannels_Input = { &snd_channels, 1, 8, NULL };
static const menu_input_t M_CRL_Controls_Acceleration_Input = { &mouse_xy_acceleration, 0, 100, NULL };
static const menu_input_t M_CRL_Controls_StrafeDivisor_Input = { &mouse_strafe_divisor, 1, 255, NULL };
static const menu_input_t M_CRL_Automap_Shading_Input = { &crl_automap_shading, 0, 12, NULL };
static const menu_input_t M_CRL_Misc_RewindInterwal_Input = { &crl_rewind_interval, 1, 600, NULL };
static const menu_input_t M_CRL_Misc_RewindDepth_Input = { &crl_rewind_depth, 10, 600, NULL };
static const menu_input_t M_CRL_Misc_RewindTimeout_Input = { &crl_rewind_timeout, 0, 25, NULL };
static const menu_input_t M_CRL_Misc_ShotSetup_PNG_Input = { &screenshots_png_compression, 0, 10, NULL };
static const menu_input_t M_CRL_Misc_ShotSetup_JPG_Input = { &screenshots_jpg_quality, 1, 100, NULL };

// =============================================================================
// PROTOTYPES
// =============================================================================

static void M_NewGame(int choice);
static void M_Episode(int choice);
static void M_ChooseSkill(int choice);
static void M_LoadGame(int choice);
static void M_SaveGame(int choice);
static void M_Options(int choice);
static void M_EndGame(int choice);
static void M_ReadThis(int choice);
static void M_ReadThis2(int choice);
static void M_QuitDOOM(int choice);

static void M_ChooseCRL_Main (int choice);
static menu_t CRLDef_Main;

static void M_ChangeMessages(int choice);
static void M_ChangeSensitivity(int choice);
static void M_SfxVol(int choice);
static void M_MusicVol(int choice);
static void M_ChangeDetail(int choice);
static void M_SizeDisplay(int choice);
static void M_Sound(int choice);

static void M_FinishReadThis(int choice);
static void M_LoadSelect(int choice);
static void M_SaveSelect(int choice);
static void M_ReadSaveStrings(void);
static void M_QuickSave(void);
static void M_QuickLoad(void);

static void M_DrawMainMenu(void);
static void M_DrawReadThis1(void);
static void M_DrawReadThis2(void);
static void M_DrawNewGame(void);
static void M_DrawEpisode(void);
static void M_DrawOptions(void);
static void M_DrawSound(void);
static void M_DrawLoad(void);
static void M_DrawSave(void);
static void M_DrawSavePreview(void);
static void M_DrawSavePreviewBorder(int x, int y, int w, int h);
static boolean M_ReadSaveMeta(FILE *handle, byte *skill, byte *episode,
                              byte *map, int *save_leveltime);
static void M_FormatSaveMap(char *buf, size_t buflen, byte episode, byte map);
static void M_FormatSaveTime(char *buf, size_t buflen, int tics);

static void M_DrawSaveLoadBorder(int x,int y);
static void M_SetupNextMenu(menu_t *menudef);
static void M_DrawThermo(int x,int y,int thermWidth,int thermDot,int itemPos);
static void M_DrawThermoFine(int x,int y,int thermWidth,int thermDot,int step,int itemPos);
static int  M_StringHeight(const char *string);
static void M_StartMessage(const char *string,void (*routine)(int),boolean input);
static void M_ClearMenus (void);

static void M_ID_MenuMouseControl (void);
static void M_ID_WheelMenuNavigate (boolean direction);
static void M_ID_HandleSliderMouseControl (int x, int y, int width, void *value, boolean is_float, float min, float max);

// [PN] Numeric text input for M_INPT menu items.
static void M_StartNumericInput (const int itemNum);
static void M_StopNumericInput (void);
static void M_DrawNumericItem (const int itemNum, const int y, const char *value, byte *table);

// =============================================================================
// DOOM MENU
// =============================================================================

enum
{
    newgame = 0,
    options,
    loadgame,
    savegame,
    readthis,
    quitdoom,
    main_end
} main_e;

static menuitem_t MainMenu[]=
{
    { M_SWTC, "M_NGAME",  M_NewGame,        'n' },
    { M_SWTC, "M_OPTION", M_ChooseCRL_Main, 'o' },
    { M_SWTC, "M_LOADG",  M_LoadGame,       'l' },
    { M_SWTC, "M_SAVEG",  M_SaveGame,       's' },
    // Another hickup with Special edition.
    { M_SWTC, "M_RDTHIS", M_ReadThis,       'r' },
    { M_SWTC, "M_QUITG",  M_QuitDOOM,       'q' }
};

static menu_t MainDef =
{
    ITEMCOUNT(MainMenu),
    NULL,
    MainMenu,
    M_DrawMainMenu,
    97,64,
    0,
    false, false, false,
};

//
// EPISODE SELECT
//

enum
{
    ep1,
    ep2,
    ep3,
    ep4,
    ep_end
} episodes_e;

static menuitem_t EpisodeMenu[]=
{
    {M_SWTC, "M_EPI1", M_Episode, 'k' },
    {M_SWTC, "M_EPI2", M_Episode, 't' },
    {M_SWTC, "M_EPI3", M_Episode, 'i' },
    {M_SWTC, "M_EPI4", M_Episode, 't' }
};

static menu_t EpiDef =
{
    ep_end,		// # of menu items
    &MainDef,		// previous menu
    EpisodeMenu,	// menuitem_t ->
    M_DrawEpisode,	// drawing routine ->
    48,63,              // x,y
    ep1,			// lastOn
    false, false, false,
};

//
// NEW GAME
//

enum
{
    killthings,
    toorough,
    hurtme,
    violence,
    nightmare,
    newg_end
} newgame_e;

static menuitem_t NewGameMenu[]=
{
    { M_SWTC, "M_JKILL", M_ChooseSkill, 'i' },
    { M_SWTC, "M_ROUGH", M_ChooseSkill, 'h' },
    { M_SWTC, "M_HURT",  M_ChooseSkill, 'h' },
    { M_SWTC, "M_ULTRA", M_ChooseSkill, 'u' },
    { M_SWTC, "M_NMARE", M_ChooseSkill, 'n' }
};

static menu_t NewDef =
{
    ITEMCOUNT(NewGameMenu),		// # of menu items
    &EpiDef,		// previous menu
    NewGameMenu,	// menuitem_t ->
    M_DrawNewGame,	// drawing routine ->
    48,63,              // x,y
    hurtme,		// lastOn
    false, false, false,
};

//
// OPTIONS MENU
//

enum
{
    endgame,
    messages,
    detail,
    scrnsize,
    option_empty1,
    mousesens,
    option_empty2,
    soundvol,
    opt_end
} options_e;

static menuitem_t OptionsMenu[]=
{
    { M_SWTC, "M_ENDGAM", M_EndGame,           'e' },
    { M_MUL1, "M_MESSG",  M_ChangeMessages,    'm' },
    { M_MUL1, "M_DETAIL", M_ChangeDetail,      'g' },
    { M_SLDR, "M_SCRNSZ", M_SizeDisplay,       's' },
    { M_SKIP, "",0,'\0'},
    { M_SLDR, "M_MSENS",  M_ChangeSensitivity, 'm' },
    { M_SKIP, "",0,'\0'},
    { M_SWTC, "M_SVOL",   M_Sound,             's' }
};

static menu_t OptionsDef =
{
    ITEMCOUNT(OptionsMenu),
    &CRLDef_Main,
    OptionsMenu,
    M_DrawOptions,
    60,37,
    0,
    false, false, false,
};

//
// Read This! MENU 1 & 2
//

enum
{
    rdthsempty1,
    read1_end
} read_e;

static menuitem_t ReadMenu1[] =
{
    {M_SWTC, "", M_ReadThis2, 0}
};

static menu_t ReadDef1 =
{
    ITEMCOUNT(ReadMenu1),
    &MainDef,
    ReadMenu1,
    M_DrawReadThis1,
    280,185,
    0,
    false, false, false,
};

enum
{
    rdthsempty2,
    read2_end
} read_e2;

static menuitem_t ReadMenu2[]=
{
    { M_SWTC, "", M_FinishReadThis, 0}
};

static menu_t ReadDef2 =
{
    ITEMCOUNT(ReadMenu2),
    &ReadDef1,
    ReadMenu2,
    M_DrawReadThis2,
    330,175,
    0,
    false, false, false,
};

//
// SOUND VOLUME MENU
//

enum
{
    sfx_vol,
    sfx_empty1,
    music_vol,
    sfx_empty2,
    sound_end
} sound_e;

static menuitem_t SoundMenu[]=
{
    { M_SLDR, "M_SFXVOL", M_SfxVol,   's' },
    { M_SKIP,"",0,'\0'},
    { M_SLDR, "M_MUSVOL", M_MusicVol, 'm' },
    { M_SKIP,"",0,'\0'}
};

static menu_t SoundDef =
{
    ITEMCOUNT(SoundMenu),
    &CRLDef_Main,
    SoundMenu,
    M_DrawSound,
    80,64,
    0,
    false, false, false,
};

//
// LOAD GAME MENU
//

enum
{
    load1,
    load2,
    load3,
    load4,
    load5,
    load6,
    load7,
    load8,
    load_end
} load_e;

static menuitem_t LoadMenu[]=
{
    { M_SWTC, "", M_LoadSelect, '1' },
    { M_SWTC, "", M_LoadSelect, '2' },
    { M_SWTC, "", M_LoadSelect, '3' },
    { M_SWTC, "", M_LoadSelect, '4' },
    { M_SWTC, "", M_LoadSelect, '5' },
    { M_SWTC, "", M_LoadSelect, '6' },
    { M_SWTC, "", M_LoadSelect, '7' },
    { M_SWTC, "", M_LoadSelect, '8' }
};

static menu_t LoadDef =
{
    ITEMCOUNT(LoadMenu),
    &MainDef,
    LoadMenu,
    M_DrawLoad,
    39,27,
    0,
    false, true, true,
};

//
// SAVE GAME MENU
//

static menuitem_t SaveMenu[]=
{
    { M_SWTC, "", M_SaveSelect, '1' },
    { M_SWTC, "", M_SaveSelect, '2' },
    { M_SWTC, "", M_SaveSelect, '3' },
    { M_SWTC, "", M_SaveSelect, '4' },
    { M_SWTC, "", M_SaveSelect, '5' },
    { M_SWTC, "", M_SaveSelect, '6' },
    { M_SWTC, "", M_SaveSelect, '7' },
    { M_SWTC, "", M_SaveSelect, '8' }
};

static menu_t SaveDef =
{
    ITEMCOUNT(SaveMenu),
    &MainDef,
    SaveMenu,
    M_DrawSave,
    39,27,
    0,
    false, true, true,
};

// =============================================================================
// [JN] Custom CRL menu
// =============================================================================

#define CRL_MENU_TOPOFFSET         (16)
#define CRL_MENU_LEFTOFFSET        (48)
#define CRL_MENU_LEFTOFFSET_SML    (72)
#define CRL_MENU_LEFTOFFSET_BIG    (32)
#define CRL_MENU_RIGHTOFFSET_SML   (SCREENWIDTH - CRL_MENU_LEFTOFFSET_SML)

#define CRL_MENU_LINEHEIGHT_SMALL  (9)
#define CRL_MENU_CURSOR_OFFSET     (10)

// Utility function to align menu item names by the right side.
static int M_ItemRightAlign (const char *text)
{
    return SCREENWIDTH - currentMenu->x - M_StringWidth(text);
}

static player_t *player;

//static void M_ChooseCRL_Main (int choice);
static void M_DrawCRL_Main (void);

static void M_ChooseCRL_Video (int choice);
static void M_DrawCRL_Video (void);
static void M_CRL_UncappedFPS (int choice);
static void M_CRL_LimitFPS (int choice);
static void M_CRL_VSync (int choice);
static void M_CRL_ShowFPS (int choice);
static void M_CRL_PixelScaling (int choice);
static void M_CRL_ScreenWipe (int choice);
static void M_CRL_ShowENDOOM (int choice);

static void M_ChooseCRL_Display (int choice);
static void M_DrawCRL_Display (void);
static void M_CRL_Gamma (int choice);
static void M_CRL_MenuBgShading (int choice);
static void M_CRL_LevelBrightness (int choice);
static void M_CRL_MsgCritical (int choice);
static void M_CRL_TextShadows (int choice);

static void M_ChooseCRL_Sound (int choice);
static void M_DrawCRL_Sound (void);
static void M_CRL_SFXSystem (int choice);
static void M_CRL_MusicSystem (int choice);
static void M_CRL_SFXMode (int choice);
static void M_CRL_SFXChannels (int choice);
static void M_CRL_MuteInactive (int choice);
static void M_CRL_PitchShift (int choice);

static void M_ChooseCRL_Controls (int choice);
static void M_DrawCRL_Controls (void);
static void M_CRL_Controls_Sensitivity (int choice);
static void M_CRL_Controls_Sensitivity_y (int choice);
static void M_CRL_Controls_Acceleration (int choice);
static void M_CRL_Controls_StrafeDivisor (int choice);
static void M_CRL_Controls_NoVert (int choice);
static void M_CRL_Controls_DblClck (int choice);

static void M_ChooseCRL_Widgets (int choice);
static void M_DrawCRL_Widgets (void);
static void M_CRL_Widget_Font (int choice);
static void M_CRL_Widget_FontSize (int choice);
static void M_CRL_Widget_Render (int choice);
static void M_CRL_Widget_MAX (int choice);
static void M_CRL_Widget_Playstate (int choice);
static void M_CRL_Widget_KIS (int choice);
static void M_CRL_Widget_KIS_Format (int choice);
static void M_CRL_Widget_KIS_Items (int choice);
static void M_CRL_Widget_Coords (int choice);
static void M_CRL_Widget_CoordsFrac (int choice);
static void M_CRL_Widget_Speed (int choice);
static void M_CRL_Widget_Time (int choice);
static void M_CRL_Widget_Powerups (int choice);
static void M_CRL_Widget_Health (int choice);

static void M_ChooseCRL_Automap (int choice);
static void M_DrawCRL_Automap (void);
static void M_CRL_Automap_Colors (int choice);
static void M_CRL_Automap_Blink (int choice);
static void M_CRL_Automap_Rotate (int choice);
static void M_CRL_Automap_Overlay (int choice);
static void M_CRL_Automap_Shading (int choice);
static void M_CRL_Automap_Pan (int choice);
static void M_CRL_Automap_Secrets (int choice);
static void M_CRL_Automap_SndProp (int choice);
static void M_CRL_Automap_BBox (int choice);
static void M_CRL_Automap_GridTrans (int choice);
static void M_CRL_Automap_Blockmap (int choice);

static void M_ChooseCRL_Gameplay (int choice);
static void M_DrawCRL_Gameplay (void);
static void M_CRL_DefaulSkill (int choice);
static void M_CRL_PistolStart (int choice);
static void M_CRL_ColoredSTBar (int choice);
static void M_CRL_RevealedSecrets (int choice);
static void M_CRL_RestoreTargets (int choice);
static void M_CRL_OnDeathAction (int choice);
static void M_CRL_DemoTimer (int choice);
static void M_CRL_TimerDirection (int choice);
static void M_CRL_ProgressBar (int choice);
static void M_CRL_InternalDemos (int choice);

static void M_DrawCRL_Misc_1 (void);
static void M_CRL_Invul (int choice);
static void M_CRL_PalFlash (int choice);
static void M_CRL_MoveBob (int choice);
static void M_CRL_WeaponBob (int choice);
static void M_CRL_Colorblind (int choice);
static void M_CRL_AutoloadWAD (int choice);
static void M_CRL_AutoloadDEH (int choice);
static void M_CRL_OrganizeSaves (int choice);
static void M_CRL_OrganizeShots (int choice);
static void M_CRL_MenuMouse (int choice);
static void M_CRL_Hightlight (int choice);
static void M_CRL_MenuEscKey (int choice);
static void M_CRL_ConfirmQuit (int choice);
static void M_CRL_MenuCapFps (int choice);

static void M_DrawCRL_Misc_2 (void);
static void M_CRL_Misc_RewindEnable (int choice);
static void M_CRL_Misc_RewindInterwal (int choice);
static void M_CRL_Misc_RewindDepth (int choice);
static void M_CRL_Misc_RewindTimeout (int choice);
static void M_CRL_Misc_ShotFormat (int choice);
static void M_CRL_Misc_ShotSetup (int choice);
#if defined(_WIN32) && !defined(_WIN32_WCE)
static void M_CRL_Misc_Launcher (int choice);
#endif

static void M_ScrollMisc (int choice);

static void M_ChooseCRL_Limits (int choice);
static void M_DrawCRL_Limits (void);
static void M_CRL_Limits (int choice);
static void M_CRL_UnknownLineWarning (int choice);
static void M_CRL_SaveSizeWarning (int choice);
static void M_CRL_SaveSizePrint (int choice);

static void M_ChooseCRL_Panel (int choice);
static void M_DrawCRL_Panel_1 (void);
static void M_CRL_MoveToSSG (int choice);
static void M_CRL_ClearSSG (int choice);
static void M_CRL_MoveToSEG (int choice);
static void M_CRL_ClearSEG (int choice);
static void M_CRL_MoveToOPN (int choice);
static void M_CRL_ClearOPN (int choice);
static void M_CRL_MoveToPLN (int choice);
static void M_CRL_ClearPLN (int choice);
static void M_CRL_ClearALL (int choice);

static void M_DrawCRL_Panel_2 (void);
static void M_CRL_Spectating (int choice);
static void M_CRL_Sneaking (int choice);
static void M_CRL_Sneaking_Color (int choice);
static void M_CRL_Freeze (int choice);
static void M_CRL_Buddha (int choice);
static void M_CRL_NoTarget (int choice);
static void M_CRL_NoMomentum (int choice);
static void M_CRL_GameSpeed (int choice);
static void M_CRL_SEG_Drawing (int choice);
static void M_CRL_PLN_Drawing (int choice);
static void M_CRL_HOM_Drawing (int choice);

static void M_DrawCRL_Panel_3 (void);
static void M_CRL_HEALTH (int choice);
static void M_CRL_ARMOR (int choice);
static void M_CRL_RESHEALTH (int choice);
static void M_CRL_RESARMOR (int choice);
static void M_CRL_INVUL (int choice);
static void M_CRL_BERSERK (int choice);
static void M_CRL_INVIS (int choice);
static void M_CRL_RADSUIT (int choice);
static void M_CRL_AUTOMAP (int choice);
static void M_CRL_LIGHT (int choice);

static void M_ScrollPanel (int choice);

// Keyboard binding prototypes
static boolean KbdIsBinding;
static int     keyToBind;

static void    M_StartBind (int keynum);
static void    M_CheckBind (int key);
static void    M_DoBind (int keynum, int key);
static void    M_ClearBind (int item_On);
static byte   *M_ColorizeBind (int itemSetOn, int key1, int key2);
static void    M_ResetBinds (void);
static void    M_DrawBindKey (int itemNum, int yPos, int key1, int key2);
static void    M_DrawBindFooter (char *pagenum, boolean drawPages);

// Mouse binding prototypes
static boolean MouseIsBinding;
static int     btnToBind;

static void    M_StartMouseBind (int btn);
static void    M_CheckMouseBind (int btn);
static void    M_DoMouseBind (int btnnum, int btn);
static void    M_ClearMouseBind (int item_On);
static byte   *M_ColorizeMouseBind (int itemSetOn, int btn1, int btn2);
static void    M_DrawBindButton (int itemNum, int yPos, int btn1, int btn2);
static void    M_ResetMouseBinds (void);

// Forward declarations for scrolling and remembering last pages.
static menu_t CRLDef_Keybinds_1;
static menu_t CRLDef_Keybinds_2;
static menu_t CRLDef_Keybinds_3;
static menu_t CRLDef_Keybinds_4;
static menu_t CRLDef_Keybinds_5;
static menu_t CRLDef_Keybinds_6;
static menu_t CRLDef_Keybinds_7;
static menu_t CRLDef_Keybinds_8;
static menu_t CRLDef_Keybinds_9;
static menu_t CRLDef_MouseBinds;
static menu_t CRLDef_Misc_1;
static menu_t CRLDef_Misc_2;
static menu_t CRLDef_Panel_1;
static menu_t CRLDef_Panel_2;
static menu_t CRLDef_Panel_3;

// Remember last bindings page.
static int Keybinds_Cur;

static menu_t *KeybindsMenus[] =
{
    &CRLDef_Keybinds_1,
    &CRLDef_Keybinds_2,
    &CRLDef_Keybinds_3,
    &CRLDef_Keybinds_4,
    &CRLDef_Keybinds_5,
    &CRLDef_Keybinds_6,
    &CRLDef_Keybinds_7,
    &CRLDef_Keybinds_8,
    &CRLDef_Keybinds_9,
};

static void M_Choose_CRL_Keybinds (int choice)
{
    M_SetupNextMenu(KeybindsMenus[Keybinds_Cur]);
}

static void M_ChooseCRL_MouseBinds (int choice)
{
    M_SetupNextMenu (&CRLDef_MouseBinds);
}

// Remember last misc settings page.
static int Misc_Cur;

static menu_t *MiscMenus[] =
{
    &CRLDef_Misc_1,
    &CRLDef_Misc_2,
};

static void M_ChooseCRL_Misc (int choice)
{
    M_SetupNextMenu(MiscMenus[Misc_Cur]);
}

// Remember last CRL control panel page.
static int Panel_Cur;

static menu_t *PanelMenus[] =
{
    &CRLDef_Panel_1,
    &CRLDef_Panel_2,
    &CRLDef_Panel_3,
};

static void M_ChooseCRL_Panel (int choice)
{
    M_SetupNextMenu(PanelMenus[Panel_Cur]);
}

// [JN/PN] Utility function for scrolling pages by arrows / PG keys.
static void M_ScrollPages (boolean direction)
{
    // "sfx_pstop" sound will be played only if menu will be changed.
    menu_t *nextMenu = NULL;

    // Remember cursor position.
    currentMenu->lastOn = itemOn;

    // Save/Load menu:
    if (currentMenu == &LoadDef || currentMenu == &SaveDef)
    {
        if (direction)
        {
            if (savepage < savepage_max)
            {
                savepage++;
                S_StartSound(NULL, sfx_pstop);
            }
        }
        else
        {
            if (savepage > 0)
            {
                savepage--;
                S_StartSound(NULL, sfx_pstop);
            }
        }
        quickSaveSlot = -1;
        M_ReadSaveStrings();
        return;
    }

    // Keyboard bindings:
    else if (currentMenu == &CRLDef_Keybinds_1) nextMenu = (direction ? &CRLDef_Keybinds_2 : &CRLDef_Keybinds_9);
    else if (currentMenu == &CRLDef_Keybinds_2) nextMenu = (direction ? &CRLDef_Keybinds_3 : &CRLDef_Keybinds_1);
    else if (currentMenu == &CRLDef_Keybinds_3) nextMenu = (direction ? &CRLDef_Keybinds_4 : &CRLDef_Keybinds_2);
    else if (currentMenu == &CRLDef_Keybinds_4) nextMenu = (direction ? &CRLDef_Keybinds_5 : &CRLDef_Keybinds_3);
    else if (currentMenu == &CRLDef_Keybinds_5) nextMenu = (direction ? &CRLDef_Keybinds_6 : &CRLDef_Keybinds_4);
    else if (currentMenu == &CRLDef_Keybinds_6) nextMenu = (direction ? &CRLDef_Keybinds_7 : &CRLDef_Keybinds_5);
    else if (currentMenu == &CRLDef_Keybinds_7) nextMenu = (direction ? &CRLDef_Keybinds_8 : &CRLDef_Keybinds_6);
    else if (currentMenu == &CRLDef_Keybinds_8) nextMenu = (direction ? &CRLDef_Keybinds_9 : &CRLDef_Keybinds_7);
    else if (currentMenu == &CRLDef_Keybinds_9) nextMenu = (direction ? &CRLDef_Keybinds_1 : &CRLDef_Keybinds_8);

    // Misc features:
    else if (currentMenu == &CRLDef_Misc_1) nextMenu = &CRLDef_Misc_2;
    else if (currentMenu == &CRLDef_Misc_2) nextMenu = &CRLDef_Misc_1;

    // CRL control panel:
    else if (currentMenu == &CRLDef_Panel_1) nextMenu = (direction ? &CRLDef_Panel_2 : &CRLDef_Panel_3);
    else if (currentMenu == &CRLDef_Panel_2) nextMenu = (direction ? &CRLDef_Panel_3 : &CRLDef_Panel_1);
    else if (currentMenu == &CRLDef_Panel_3) nextMenu = (direction ? &CRLDef_Panel_1 : &CRLDef_Panel_2);

    // If a new menu was set up, play the navigation sound.
    if (nextMenu)
    {
        M_SetupNextMenu(nextMenu);
        S_StartSound(NULL, sfx_pstop);
    }
}

// -----------------------------------------------------------------------------

// [JN] Delay before shading.
static int shade_wait;

// [JN] Shade background while in CRL menu.
static void M_ShadeBackground (void)
{
    // Return earlier if shading disabled.
    if (crl_menu_shading)
    {
        for (int y = 0; y < SCREENAREA; y++)
        {
            I_VideoBuffer[y] = colormaps[crl_menu_shading * 256 + I_VideoBuffer[y]];
        }
    }
}

// [JN] Fill background with FLOOR4_8 flat.
static void M_FillBackground (void)
{
    const byte *src = W_CacheLumpName("FLOOR4_8", PU_CACHE);
    pixel_t *dest = I_VideoBuffer;

    V_FillFlat(0, SCREENHEIGHT, 0, SCREENWIDTH, src, dest);
}

static byte *M_Small_Line_Glow (const int tics)
{
    switch (crl_menu_highlight)
    {
        case 1:
            return
            tics == 5 ? cr[CR_MENU_BRIGHT5] : NULL;

        case 2:
            return
            tics == 5 ? cr[CR_MENU_BRIGHT5] :
            tics == 4 ? cr[CR_MENU_BRIGHT4] :
            tics == 3 ? cr[CR_MENU_BRIGHT3] :
            tics == 2 ? cr[CR_MENU_BRIGHT2] :
            tics == 1 ? cr[CR_MENU_BRIGHT1] : NULL;
    }

    return NULL;
}

static byte *M_Big_Line_Glow (const int tics)
{
    switch (crl_menu_highlight)
    {
        case 1: 
            return
            tics == 5 ? cr[CR_MENU_BRIGHT3] : NULL;

        case 2:
            return
            tics == 5 ? cr[CR_MENU_BRIGHT3] :
            tics >= 3 ? cr[CR_MENU_BRIGHT2] :
            tics >= 1 ? cr[CR_MENU_BRIGHT1] : NULL;
    }
    
    return NULL;
}

static void M_Reset_Line_Glow (void)
{
    for (int i = 0 ; i < currentMenu->numitems ; i++)
    {
        currentMenu->menuitems[i].tics = 0;
    }

    // [JN] If menu is controlled by mouse, reset "last on" position
    // so this item won't blink upon reentering to the current menu.
    if (menu_mouse_allow && crl_menu_mouse)
    {
        currentMenu->lastOn = -1;
    }
}

#define GLOW_UNCOLORED  0
#define GLOW_RED        1
#define GLOW_DARKRED    2
#define GLOW_GREEN      3
#define GLOW_YELLOW     4
#define GLOW_ORANGE     5
#define GLOW_LIGHTGRAY  6
#define GLOW_BLUE       7
#define GLOW_OLIVE      8
#define GLOW_DARKGREEN  9

#define ITEMONTICS      currentMenu->menuitems[itemOn].tics
#define ITEMSETONTICS   currentMenu->menuitems[itemSetOn].tics

static byte *M_Item_Glow (const int itemSetOn, const int color)
{
    if (!crl_menu_highlight)
    {
        return
            color == GLOW_RED       ? cr[CR_RED] :
            color == GLOW_DARKRED   ? cr[CR_DARKRED] :
            color == GLOW_GREEN     ? cr[CR_GREEN] :
            color == GLOW_YELLOW    ? cr[CR_YELLOW] :
            color == GLOW_ORANGE    ? cr[CR_ORANGE] :
            color == GLOW_LIGHTGRAY ? cr[CR_LIGHTGRAY] :
            color == GLOW_BLUE      ? cr[CR_BLUE2] :
            color == GLOW_OLIVE     ? cr[CR_OLIVE] :
            color == GLOW_DARKGREEN ? cr[CR_DARKGREEN] :
                                      NULL; // color == GLOW_UNCOLORED
    }

    if (itemOn == itemSetOn)
    {
        return
            color == GLOW_RED ||
            color == GLOW_DARKRED   ? cr[CR_RED_BRIGHT5]       :
            color == GLOW_GREEN     ? cr[CR_GREEN_BRIGHT5]     :
            color == GLOW_YELLOW    ? cr[CR_YELLOW_BRIGHT5]    :
            color == GLOW_ORANGE    ? cr[CR_ORANGE_BRIGHT5]    :
            color == GLOW_LIGHTGRAY ? cr[CR_LIGHTGRAY_BRIGHT5] :
            color == GLOW_BLUE      ? cr[CR_BLUE2_BRIGHT5]     :
            color == GLOW_OLIVE     ? cr[CR_OLIVE_BRIGHT5]     :
            color == GLOW_DARKGREEN ? cr[CR_DARKGREEN_BRIGHT5] :
                                      cr[CR_MENU_BRIGHT5]      ; // GLOW_UNCOLORED
    }
    else
    {
        if (color == GLOW_UNCOLORED)
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_MENU_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_MENU_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_MENU_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_MENU_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_MENU_BRIGHT1] : NULL;
        }
        if (color == GLOW_RED)
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_RED_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_RED_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_RED_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_RED_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_RED_BRIGHT1] : cr[CR_RED];
        }
        if (color == GLOW_DARKRED)
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_RED_DARK1] :
                ITEMSETONTICS == 4 ? cr[CR_RED_DARK2] :
                ITEMSETONTICS == 3 ? cr[CR_RED_DARK3] :
                ITEMSETONTICS == 2 ? cr[CR_RED_DARK4] :
                ITEMSETONTICS == 1 ? cr[CR_RED_DARK5] : cr[CR_DARKRED];
        }
        if (color == GLOW_GREEN)
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_GREEN_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_GREEN_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_GREEN_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_GREEN_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_GREEN_BRIGHT1] : cr[CR_GREEN];
        }
        if (color == GLOW_YELLOW)
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_YELLOW_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_YELLOW_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_YELLOW_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_YELLOW_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_YELLOW_BRIGHT1] : cr[CR_YELLOW];
        }
        if (color == GLOW_ORANGE)
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_ORANGE_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_ORANGE_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_ORANGE_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_ORANGE_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_ORANGE_BRIGHT1] : cr[CR_ORANGE];
        }
        if (color == GLOW_LIGHTGRAY)
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_LIGHTGRAY_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_LIGHTGRAY_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_LIGHTGRAY_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_LIGHTGRAY_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_LIGHTGRAY_BRIGHT1] : cr[CR_LIGHTGRAY];
        }
        if (color == GLOW_BLUE)
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_BLUE2_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_BLUE2_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_BLUE2_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_BLUE2_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_BLUE2_BRIGHT1] : cr[CR_BLUE2];
        }
        if (color == GLOW_OLIVE)
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_OLIVE_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_OLIVE_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_OLIVE_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_OLIVE_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_OLIVE_BRIGHT1] : cr[CR_OLIVE];
        }
        if (color == GLOW_DARKGREEN)
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_DARKGREEN_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_DARKGREEN_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_DARKGREEN_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_DARKGREEN_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_DARKGREEN_BRIGHT1] : cr[CR_DARKGREEN];
        }
    }
    return NULL;
}

static byte *M_Cursor_Glow (const int tics)
{
    if (!crl_menu_highlight)
    {
        if (numInputEnter || whichSkull)
            return NULL;

        return cr[CR_MENU_DARK4];
    }

    return
        tics ==  8 || tics ==   7 ? cr[CR_MENU_BRIGHT4] :
        tics ==  6 || tics ==   5 ? cr[CR_MENU_BRIGHT3] :
        tics ==  4 || tics ==   3 ? cr[CR_MENU_BRIGHT2] :
        tics ==  2 || tics ==   1 ? cr[CR_MENU_BRIGHT1] :
        tics == -1 || tics ==  -2 ? cr[CR_MENU_DARK1]   :
        tics == -3 || tics ==  -4 ? cr[CR_MENU_DARK2]   :
        tics == -5 || tics ==  -6 ? cr[CR_MENU_DARK3]   :
        tics == -7 || tics ==  -8 ? cr[CR_MENU_DARK4]   : NULL;
}

// -----------------------------------------------------------------------------
// [PN] Numeric text input drawing for M_INPT menu items.
// -----------------------------------------------------------------------------

// Returns true while the numeric input is editing this menu item.
static boolean M_NumericInputActive (const int itemNum)
{
    return numInputEnter && numInputItem == itemNum;
}

// Draws the typed digits, with the cursor blinking in sync with the skull.
static void M_DrawNumericInput (const int y)
{
    char str[16];
    int x;

    // [PN] Always reserve room for the cursor: right-align the text as if
    // the "_" is drawn, so the digits do not jump when the cursor blinks.
    M_snprintf(str, sizeof(str), "%s_", numInputString);
    x = M_ItemRightAlign(str);

    M_WriteText(x, y, whichSkull ? numInputString : str,
                M_Item_Glow(numInputItem, GLOW_UNCOLORED));
}

// Draws a menu item value, or replaces it with the input buffer while editing.
static void M_DrawNumericItem (const int itemNum, const int y,
                               const char *value, byte *table)
{
    if (M_NumericInputActive(itemNum))
    {
        M_DrawNumericInput(y);
        return;
    }

    M_WriteText(M_ItemRightAlign(value), y, value, table);
}

enum
{
    saveload_border,
    saveload_slider,
    saveload_text,
    saveload_cursor,
};

static byte *M_SaveLoad_Glow (int itemSetOn, int tics, int type)
{
    if (!crl_menu_highlight)
    return NULL;

    switch (type)
    {
        case saveload_border:
        case saveload_slider:
            return itemSetOn ? cr[CR_MENU_BRIGHT2] : NULL;

        case saveload_text:
            return itemSetOn ? cr[CR_MENU_BRIGHT5] : M_Small_Line_Glow(tics);

        case saveload_cursor:
            return cr[CR_MENU_BRIGHT5];
    }

    return NULL;
}

static int M_INT_Slider (int val, int min, int max, int direction, boolean capped)
{
    const int old_val = val;

    // [PN] Adjust the slider value based on direction and handle min/max limits
    val += (direction == -1) ?  0 :     // [JN] Routine "-1" just reintializes value.
           (direction ==  0) ? -1 : 1;  // Otherwise, move either left "0" or right "1".

    if (val < min)
        val = capped ? min : max;
    else
    if (val > max)
        val = capped ? max : min;

    // [JN] Play sound only if value was really changed
    if (old_val != val)
        S_StartSound(NULL, sfx_stnmov);

    return val;
}


static void M_DrawScrollPages (int x, int y, int itemOnGlow, const char *pagenum)
{
    char str[32];

    M_WriteText (x, y, "< SCROLL PAGES >",
                 M_Item_Glow(itemOnGlow, GLOW_LIGHTGRAY));

    M_snprintf(str, 32, "PAGE %s", pagenum);

    M_WriteText (M_ItemRightAlign(str), y, str,
                 M_Item_Glow(itemOnGlow, GLOW_LIGHTGRAY));
}

static int DefSkillColor (const int skill)
{
    return
        skill == 0 ? GLOW_OLIVE     :
        skill == 1 ? GLOW_DARKGREEN :
        skill == 2 ? GLOW_GREEN     :
        skill == 3 ? GLOW_YELLOW    :
        skill == 4 ? GLOW_ORANGE    :
                     GLOW_RED;
}

static char *const DefSkillName[5] = 
{
    "IMTYTD" ,
    "HNTR"   ,
    "HMP"    ,
    "UV"     ,
    "NM"     
};


// -----------------------------------------------------------------------------
// Options
// -----------------------------------------------------------------------------

static menuitem_t CRLMenu_Main[]=
{
    { M_SWTC, "VIDEO OPTIONS",        M_ChooseCRL_Video,    'v'},
    { M_SWTC, "DISPLAY OPTIONS",      M_ChooseCRL_Display,  'd'},
    { M_SWTC, "SOUND OPTIONS",        M_ChooseCRL_Sound,    's'},
    { M_SWTC, "CONTROL SETTINGS",     M_ChooseCRL_Controls, 'c'},
    { M_SWTC, "WIDGETS SETTINGS",     M_ChooseCRL_Widgets,  'w'},
    { M_SWTC, "AUTOMAP SETTINGS",     M_ChooseCRL_Automap,  'a'},
    { M_SWTC, "GAMEPLAY FEATURES",    M_ChooseCRL_Gameplay, 'g'},
    { M_SWTC, "MISC FEATURES",        M_ChooseCRL_Misc,     'm'},
    { M_SWTC, "LIMITS AND WARNINGS",  M_ChooseCRL_Limits,   'l'},
    { M_SWTC, "CRL CONTROL PANEL",    M_ChooseCRL_Panel,    'c'},
    { M_SWTC, "VANILLA OPTIONS MENU", M_Options,            'v'},
};

static menu_t CRLDef_Main =
{
    ITEMCOUNT(CRLMenu_Main),
    &MainDef,
    CRLMenu_Main,
    M_DrawCRL_Main,
    CRL_MENU_LEFTOFFSET_SML, CRL_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_ChooseCRL_Main (int choice)
{
    M_SetupNextMenu (&CRLDef_Main);
}

static void M_DrawCRL_Main (void)
{
    M_WriteTextCentered(7, "OPTIONS", cr[CR_YELLOW]);
}

// -----------------------------------------------------------------------------
// Video options
// -----------------------------------------------------------------------------

static menuitem_t CRLMenu_Video[]=
{
    { M_MUL1, "UNCAPPED FRAMERATE", M_CRL_UncappedFPS,   'u' },
    { M_INPT, "FRAMERATE LIMIT",    M_CRL_LimitFPS,      'f', &M_CRL_LimitFPS_Input },
    { M_MUL1, "ENABLE VSYNC",       M_CRL_VSync,         'e' },
    { M_MUL1, "SHOW FPS COUNTER",   M_CRL_ShowFPS,       's' },
    { M_MUL1, "PIXEL SCALING",      M_CRL_PixelScaling,  'p' },
    { M_SKIP, "", 0, '\0'},                              
    { M_MUL2, "SCREEN WIPE EFFECT", M_CRL_ScreenWipe,    's' },
    { M_MUL2, "SHOW ENDOOM SCREEN", M_CRL_ShowENDOOM,    's' },
};

static menu_t CRLDef_Video =
{
    ITEMCOUNT(CRLMenu_Video),
    &CRLDef_Main,
    CRLMenu_Video,
    M_DrawCRL_Video,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_ChooseCRL_Video (int choice)
{
    M_SetupNextMenu (&CRLDef_Video);
}

static void M_DrawCRL_Video (void)
{
    char str[32];

    M_WriteTextCentered(7, "VIDEO OPTIONS", cr[CR_YELLOW]);

    // Uncapped framerate
    sprintf(str, crl_uncapped_fps ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 16, str, 
                 M_Item_Glow(0, crl_uncapped_fps ? GLOW_GREEN : GLOW_DARKRED));

    // Framerate limit
    sprintf(str, !crl_uncapped_fps ? "35" :
                 crl_fpslimit ? "%d" : "NONE", crl_fpslimit);
    M_DrawNumericItem (1, 25, str,
                       !crl_uncapped_fps ? cr[CR_DARKRED] :
                       M_Item_Glow(1, crl_fpslimit ? GLOW_GREEN : GLOW_DARKRED));

    // Enable vsync
    sprintf(str, crl_vsync ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 34, str, 
                 M_Item_Glow(2, crl_vsync ?  GLOW_DARKRED : GLOW_YELLOW));

    // Show FPS counter
    sprintf(str, crl_showfps ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 43, str, 
                 M_Item_Glow(3, crl_showfps ? GLOW_GREEN : GLOW_DARKRED));

    // Print informatime message if extended HUD is off.
    if (itemOn == 3 && !crl_extended_hud)
    {
        M_WriteTextCentered(160, "HIDDEN WHILE EXTENDED HUD IS OFF", cr[CR_GRAY]);
    }

    // Pixel scaling
    sprintf(str, smooth_scaling ? "SMOOTH" : "SHARP");
    M_WriteText (M_ItemRightAlign(str), 52, str, 
                 M_Item_Glow(4, smooth_scaling ? GLOW_GREEN : GLOW_DARKRED));

    M_WriteTextCentered(61, "MISCELLANEOUS", cr[CR_YELLOW]);

    // Screen wipe effect
    sprintf(str, crl_screenwipe == 1 ? "MELT" :
                 crl_screenwipe == 2 ? "FAST MELT" :
                 crl_screenwipe == 3 ? "CROSSFADE" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 70, str,
                 M_Item_Glow(6, crl_screenwipe == 1 ? GLOW_DARKRED :
                                crl_screenwipe == 2 ? GLOW_YELLOW :
                                crl_screenwipe == 3 ? GLOW_ORANGE : GLOW_GREEN));

    // Screen ENDOOM screen
    sprintf(str, show_endoom == 1 ? "ALWAYS" :
                 show_endoom == 2 ? "PWAD ONLY" : "NEVER");
    M_WriteText (M_ItemRightAlign(str), 79, str, 
                 M_Item_Glow(7, show_endoom == 1 ? GLOW_DARKRED :
                                show_endoom == 2 ? GLOW_YELLOW : GLOW_GREEN));
}

static void M_CRL_UncappedFPS (int choice)
{
    crl_uncapped_fps ^= 1;
}

static void M_CRL_LimitFPS (int choice)
{
    if (!crl_uncapped_fps)
    {
        return;  // Do not allow change value in capped framerate.
    }
    
    switch (choice)
    {
        case 0:
            if (crl_fpslimit)
                crl_fpslimit--;

            if (crl_fpslimit < TICRATE)
                crl_fpslimit = 0;

            break;
        case 1:
            if (crl_fpslimit < 500)
                crl_fpslimit++;

            if (crl_fpslimit < TICRATE)
                crl_fpslimit = TICRATE;

        default:
            // [PN] Direct numeric input: 0 disables the limit, anything
            // below the tic rate is raised to it.
            if (crl_fpslimit > 0 && crl_fpslimit < TICRATE)
                crl_fpslimit = TICRATE;

            break;
    }
}

static void M_CRL_VSync (int choice)
{
    crl_vsync ^= 1;

    I_ToggleVsync();
}

static void M_CRL_ShowFPS (int choice)
{
    crl_showfps ^= 1;
}

static void M_CRL_PixelScaling (int choice)
{
    smooth_scaling ^= 1;
    I_TogglePixelScaling();
}

static void M_CRL_ScreenWipe (int choice)
{
    crl_screenwipe = M_INT_Slider(crl_screenwipe, 0, 3, choice, false);
}

static void M_CRL_ShowENDOOM (int choice)
{
    show_endoom = M_INT_Slider(show_endoom, 0, 2, choice, false);
}

// -----------------------------------------------------------------------------
// Display options
// -----------------------------------------------------------------------------

// [PN] Menu background shading: 0 is "OFF", 24 is the darkest shading.
static const menu_input_t M_CRL_MenuBgShading_Input =
{
    &crl_menu_shading, 0, 24, NULL
};

static menuitem_t CRLMenu_Display[]=
{
    { M_SLDR, "GAMMA-CORRECTION",        M_CRL_Gamma,           'g'},
    { M_SKIP, "", 0, '\0'},                                     
    { M_SKIP, "", 0, '\0'},                                     
    { M_INPT, "MENU BACKGROUND SHADING", M_CRL_MenuBgShading,   'm', &M_CRL_MenuBgShading_Input},
    { M_MUL1, "EXTRA LEVEL BRIGHTNESS",  M_CRL_LevelBrightness, 'e'},
    { M_SKIP, "", 0, '\0'},                                     
    { M_MUL1, "MESSAGES ENABLED",        M_ChangeMessages,      'm'},
    { M_MUL2, "CRITICAL MESSAGE",        M_CRL_MsgCritical,     'c'},
    { M_MUL1, "TEXT CAST SHADOWS",       M_CRL_TextShadows,     't'},
};

static menu_t CRLDef_Display =
{
    ITEMCOUNT(CRLMenu_Display),
    &CRLDef_Main,
    CRLMenu_Display,
    M_DrawCRL_Display,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET + 9,  // [JN] This menu is one line down.
    0,
    true, false, false,
};

static void M_ChooseCRL_Display (int choice)
{
    M_SetupNextMenu (&CRLDef_Display);
}

static void M_DrawCRL_Display (void)
{
    char str[32];

    if (itemOn != 7) // Do not show title while preview-reminder is active.
    M_WriteTextCentered(16, "DISPLAY OPTIONS", cr[CR_YELLOW]);

    // Gamma-correction slider and num
    M_DrawThermo(46, 35, 15, crl_gamma, 0);
    M_ID_HandleSliderMouseControl(54, 36, 112, &crl_gamma, false, 0, 14);
    M_WriteText (184, 38, gammalvls[crl_gamma][1],
                           M_Item_Glow(0, GLOW_UNCOLORED));

    // Menu background shading
    sprintf(str, crl_menu_shading ? "%d" : "OFF", crl_menu_shading);
    M_DrawNumericItem (3, 52, str,
                       M_Item_Glow(3, crl_menu_shading ? GLOW_GREEN : GLOW_DARKRED));

    // Extra level brightness
    sprintf(str, crl_level_brightness ? "%d" : "OFF", crl_level_brightness);
    M_WriteText (M_ItemRightAlign(str), 61, str, 
                 M_Item_Glow(4, crl_level_brightness ? GLOW_GREEN : GLOW_DARKRED));

    M_WriteTextCentered(70, "MESSAGES SETTINGS", cr[CR_YELLOW]);

    // Messages enabled
    sprintf(str, showMessages ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 79, str, 
                 M_Item_Glow(6, showMessages ? GLOW_DARKRED : GLOW_YELLOW));

    // Critical message style
    sprintf(str, crl_msg_critical ? "BLINKING" : "STATIC");
    M_WriteText (M_ItemRightAlign(str), 88, str,
                 M_Item_Glow(7, crl_msg_critical ? GLOW_DARKRED : GLOW_YELLOW));
    // Show nice preview-reminder :)
    if (itemOn == 7)
    {
        CRL_SetMessageCritical("CRL_REMINDER:", "CRITICAL MESSAGES ARE ALWAYS ENABLED!", 2);
    }

    // Text casts shadows
    sprintf(str, crl_text_shadows ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 97, str, 
                 M_Item_Glow(8, crl_text_shadows ? GLOW_GREEN : GLOW_DARKRED));
}

static void M_CRL_Gamma (int choice)
{
    shade_wait = I_GetTime() + TICRATE;
    crl_gamma = M_INT_Slider(crl_gamma, 0, 14, choice, true);

    CRL_ReloadPalette();
}

static void M_CRL_MenuBgShading (int choice)
{
    crl_menu_shading = M_INT_Slider(crl_menu_shading, 0, 24, choice, true);
}

static void M_CRL_LevelBrightness (int choice)
{
    crl_level_brightness = M_INT_Slider(crl_level_brightness, 0, 8, choice, true);
}

static void M_CRL_MsgCritical (int choice)
{
    crl_msg_critical ^= 1;
}

static void M_CRL_TextShadows (int choice)
{
    crl_text_shadows ^= 1;
}

// -----------------------------------------------------------------------------
// Sound options
// -----------------------------------------------------------------------------

static menuitem_t CRLMenu_Sound[]=
{
    { M_SLDR, "SFX VOLUME",            M_SfxVol,           's'},
    { M_SKIP, "", 0, '\0'},
    { M_SKIP, "", 0, '\0'},
    { M_SLDR, "MUSIC VOLUME",          M_MusicVol,         'm'},
    { M_SKIP, "", 0, '\0'},
    { M_SKIP, "", 0, '\0'},
    { M_SKIP, "", 0, '\0'},
    { M_MUL2, "SFX PLAYBACK",          M_CRL_SFXSystem,    's'},
    { M_MUL2, "MUSIC PLAYBACK",        M_CRL_MusicSystem,  'm'},
    { M_MUL1, "SOUND EFFECTS MODE",    M_CRL_SFXMode,      's'},
    { M_MUL2, "PITCH-SHIFTED SOUNDS",  M_CRL_PitchShift,   'p'},
    { M_INPT, "NUMBER OF SFX TO MIX",  M_CRL_SFXChannels,  'n', &M_CRL_SFXChannels_Input},
    { M_MUL2, "MUTE INACTIVE WINDOW",  M_CRL_MuteInactive, 'm' },
};

static menu_t CRLDef_Sound =
{
    ITEMCOUNT(CRLMenu_Sound),
    &CRLDef_Main,
    CRLMenu_Sound,
    M_DrawCRL_Sound,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_ChooseCRL_Sound (int choice)
{
    M_SetupNextMenu (&CRLDef_Sound);
}

static void M_DrawCRL_Sound (void)
{
    char str[16];

    M_WriteTextCentered(7, "VOLUME", cr[CR_YELLOW]);

    M_DrawThermo(46, 26, 16, sfxVolume, 0);
    M_ID_HandleSliderMouseControl(54, 26, 120, &sfxVolume, false, 0, 15);
    sprintf(str,"%d", sfxVolume);
    M_WriteText (192, 29, str, M_Item_Glow(0, GLOW_UNCOLORED));

    M_DrawThermo(46, 53, 16, musicVolume, 3);
    M_ID_HandleSliderMouseControl(54, 53, 120, &musicVolume, false, 0, 15);
    sprintf(str,"%d", musicVolume);
    M_WriteText (192, 56, str, M_Item_Glow(3, GLOW_UNCOLORED));

    M_WriteTextCentered(70, "SOUND SYSTEM", cr[CR_YELLOW]);

    // SFX playback
    sprintf(str, snd_sfxdevice == 0 ? "DISABLED"    :
                 snd_sfxdevice == 1 ? "PC SPEAKER"  :
                 snd_sfxdevice == 3 ? "DIGITAL SFX" :
                                      "UNKNOWN");
    M_WriteText (M_ItemRightAlign(str), 79, str,
                 M_Item_Glow(7, snd_sfxdevice ? GLOW_GREEN : GLOW_DARKRED));

    // Music playback
    sprintf(str, snd_musicdevice == 0 ? "DISABLED" :
                (snd_musicdevice == 3 && !strcmp(snd_dmxoption, "")) ? "OPL2 SYNTH" : 
                (snd_musicdevice == 3 && !strcmp(snd_dmxoption, "-opl3")) ? "OPL3 SYNTH" : 
                 snd_musicdevice == 5 ? "GUS (EMULATED)" :
                 snd_musicdevice == 8 ? "NATIVE MIDI" :
                 snd_musicdevice == 11 ? "FLUIDSYNTH" :
                                        "UNKNOWN");
    M_WriteText (M_ItemRightAlign(str), 88, str,
                 M_Item_Glow(8, snd_musicdevice ? GLOW_GREEN : GLOW_DARKRED));

    // Sound effects mode
    sprintf(str, crl_monosfx ? "MONO" : "STEREO");
    M_WriteText (M_ItemRightAlign(str), 97, str,
                 M_Item_Glow(9, crl_monosfx ? GLOW_DARKRED : GLOW_GREEN));

    // Pitch-shifted sounds
    sprintf(str, snd_pitchshift ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 106, str,
                 M_Item_Glow(10, snd_pitchshift ? GLOW_GREEN : GLOW_DARKRED));

    // Number of SFX to mix
    sprintf(str, "%i", snd_channels);
    M_DrawNumericItem (11, 115, str,
                       M_Item_Glow(11, snd_channels == 8 ? GLOW_GREEN :
                                       snd_channels == 1 ? GLOW_DARKRED : GLOW_DARKGREEN));

    // Mute inactive window
    sprintf(str, crl_mute_inactive ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 124, str,
                 M_Item_Glow(12, crl_mute_inactive ? GLOW_GREEN : GLOW_DARKRED));

    // Inform if FSYNTH/GUS paths anen't set.
    if (itemOn == 8)
    {
        if (snd_musicdevice == 5 && strcmp(gus_patch_path, "") == 0)
        {
            M_WriteTextCentered(151, "\"GUS_PATCH_PATH\" VARIABLE IS NOT SET", cr[CR_GRAY]);
        }
#ifdef HAVE_FLUIDSYNTH
        if (snd_musicdevice == 11 && strcmp(fsynth_sf_path, "") == 0)
        {
            M_WriteTextCentered(151, "\"FSYNTH_SF_PATH\" VARIABLE IS NOT SET", cr[CR_GRAY]);
        }
#endif // HAVE_FLUIDSYNTH
    }
}

static void M_CRL_SFXSystem (int choice)
{
    switch (choice)
    {
        case 0:
            snd_sfxdevice =
                snd_sfxdevice == 0 ? 1 :
                snd_sfxdevice == 1 ? 3 :
                                     0 ;
            break;
        case 1:
            snd_sfxdevice =
                snd_sfxdevice == 0 ? 3 :
                snd_sfxdevice == 3 ? 1 :
                                     0 ;
        default:
            break;
    }

    // Shut down current music
    S_StopMusic();

    // Free all sound channels/usefulness
    S_ChangeSFXSystem();

    // Shut down sound/music system
    I_ShutdownSound();

    // Start sound/music system
    I_InitSound(doom);

    // Re-generate SFX cache
    I_PrecacheSounds(S_sfx, NUMSFX);

    // Reinitialize sound volume
    S_SetSfxVolume(sfxVolume * 8);

    // Reinitialize music volume
    S_SetMusicVolume(musicVolume * 8);

    // Restart current music
    S_ChangeMusic(crl_musicnum, usergame);
}

static void M_CRL_MusicSystem (int choice)
{
    switch (choice)
    {
        case 0:
            if (snd_musicdevice == 0)
            {
                snd_musicdevice = 5;    // Set to GUS
            }
            else if (snd_musicdevice == 5)
#ifdef HAVE_FLUIDSYNTH
            {
                snd_musicdevice = 11;    // Set to FluidSynth
            }
            else if (snd_musicdevice == 11)
#endif // HAVE_FLUIDSYNTH
            {
                snd_musicdevice = 8;    // Set to Native MIDI
            }
            else if (snd_musicdevice == 8)
            {
                snd_musicdevice = 3;    // Set to OPL3
                snd_dmxoption = "-opl3";
            }
            else if (snd_musicdevice == 3  && !strcmp(snd_dmxoption, "-opl3"))
            {
                snd_musicdevice = 3;    // Set to OPL2
                snd_dmxoption = "";
            }
            else if (snd_musicdevice == 3 && !strcmp(snd_dmxoption, ""))
            {
                snd_musicdevice = 0;    // Disable
            }
            break;
        case 1:
            if (snd_musicdevice == 0)
            {
                snd_musicdevice  = 3;   // Set to OPL2
                snd_dmxoption = "";
            }
            else if (snd_musicdevice == 3 && !strcmp(snd_dmxoption, ""))
            {
                snd_musicdevice  = 3;   // Set to OPL3
                snd_dmxoption = "-opl3";
            }
            else if (snd_musicdevice == 3 && !strcmp(snd_dmxoption, "-opl3"))
            {
                snd_musicdevice  = 8;   // Set to Native MIDI
            }
            else if (snd_musicdevice == 8)
#ifdef HAVE_FLUIDSYNTH
            {
                snd_musicdevice  = 11;   // Set to FluidSynth
            }
            else if (snd_musicdevice == 11)
#endif // HAVE_FLUIDSYNTH
            {
                snd_musicdevice  = 5;   // Set to GUS
            }
            else if (snd_musicdevice == 5)
            {
                snd_musicdevice  = 0;   // Disable
            }
            break;
        default:
            {
                break;
            }
    }

    // Shut down current music
    S_StopMusic();

    // Shut down music system
    S_Shutdown();
    
    // Start music system
    I_InitSound(doom);

    // Reinitialize music volume
    S_SetMusicVolume(musicVolume * 8);

    // Restart current music
    S_ChangeMusic(crl_musicnum, usergame);
}

static void M_CRL_SFXMode (int choice)
{
    crl_monosfx ^= 1;

    // Update stereo separation
    S_UpdateStereoSeparation();
}

static void M_CRL_PitchShift (int choice)
{
    snd_pitchshift ^= 1;
}

static void M_CRL_SFXChannels (int choice)
{
    snd_channels = M_INT_Slider(snd_channels, 1, 8, choice, true);
}

static void M_CRL_MuteInactive (int choice)
{
    crl_mute_inactive ^= 1;
}

// -----------------------------------------------------------------------------
// Control settings
// -----------------------------------------------------------------------------

static menuitem_t CRLMenu_Controls[]=
{
    { M_SWTC, "KEYBOARD BINDINGS",            M_Choose_CRL_Keybinds,       'k'},
    { M_SWTC, "MOUSE BINDINGS",               M_ChooseCRL_MouseBinds,      'm'},
    { M_SKIP, "", 0, '\0'},
    { M_SLDR, "HORIZONTAL SENSITIVITY",       M_CRL_Controls_Sensitivity,  's'},
    { M_SKIP, "", 0, '\0'},
    { M_SKIP, "", 0, '\0'},
    { M_SLDR, "VERTICAL SENSITIVITY",         M_CRL_Controls_Sensitivity_y,'v'},
    { M_SKIP, "", 0, '\0'},
    { M_SKIP, "", 0, '\0'},
    { M_INPT, "ACCELERATION",                 M_CRL_Controls_Acceleration, 'a',  &M_CRL_Controls_Acceleration_Input},
    { M_INPT, "MOUSE STRAFE DIVISOR",         M_CRL_Controls_StrafeDivisor, 'm', &M_CRL_Controls_StrafeDivisor_Input},
    { M_MUL1, "VERTICAL MOUSE MOVEMENT",      M_CRL_Controls_NoVert,       'v'},
    { M_MUL1, "DOUBLE CLICK ACTS AS \"USE\"", M_CRL_Controls_DblClck,      'd'},
};

static menu_t CRLDef_Controls =
{
    ITEMCOUNT(CRLMenu_Controls),
    &CRLDef_Main,
    CRLMenu_Controls,
    M_DrawCRL_Controls,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_ChooseCRL_Controls (int choice)
{
    M_SetupNextMenu (&CRLDef_Controls);
}

static void M_DrawCRL_Controls (void)
{
    char str[32];

    M_WriteTextCentered(7, "BINDINGS", cr[CR_YELLOW]);
    
    M_WriteTextCentered(34, "MOUSE CONFIGURATION", cr[CR_YELLOW]);

    M_DrawThermoFine(46, 54, 15, mouse_x_sensitivity, 4, 3);
    M_ID_HandleSliderMouseControl(54, 54, 116, &mouse_x_sensitivity, false, 0, 28);
    sprintf(str,"%d", mouse_x_sensitivity);
    M_WriteText (184, 57, str, M_Item_Glow(3, mouse_x_sensitivity > 28 ? GLOW_GREEN : GLOW_UNCOLORED));

    M_DrawThermoFine(46, 81, 15, mouse_y_sensitivity, 4, 6);
    M_ID_HandleSliderMouseControl(54, 81, 116, &mouse_y_sensitivity, false, 0, 28);
    sprintf(str,"%d", mouse_y_sensitivity);
    M_WriteText (184, 84, str, M_Item_Glow(6, mouse_y_sensitivity > 28 ? GLOW_GREEN : GLOW_UNCOLORED));

    // Acceleration
    sprintf(str,"%d", mouse_xy_acceleration);
    M_DrawNumericItem (9, 97, str,
                 M_Item_Glow(9, mouse_xy_acceleration == 0 ? GLOW_DARKRED : GLOW_GREEN));

    // Mouse strafe divisor
    sprintf(str,"%d", mouse_strafe_divisor);
    M_DrawNumericItem (10, 106, str,
                 M_Item_Glow(10, mouse_strafe_divisor == 4 ? GLOW_DARKRED : GLOW_GREEN));

    // Vertical mouse movement
    sprintf(str, novert ? "OFF" : "ON");
    M_WriteText (M_ItemRightAlign(str), 115, str,
                 M_Item_Glow(11, novert ? GLOW_DARKRED : GLOW_GREEN));

    // Double click acts as "use"
    sprintf(str, dclick_use ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 124, str,
                 M_Item_Glow(12, dclick_use ? GLOW_DARKRED : GLOW_GREEN));
}

static void M_CRL_Controls_Sensitivity (int choice)
{
    // [crispy] extended range
    mouse_x_sensitivity = M_INT_Slider(mouse_x_sensitivity, 0, 255, choice, true);
}

static void M_CRL_Controls_Sensitivity_y (int choice)
{
    // [crispy] extended range
    mouse_y_sensitivity = M_INT_Slider(mouse_y_sensitivity, 0, 255, choice, true);
}

static void M_CRL_Controls_Acceleration (int choice)
{
    mouse_xy_acceleration = M_INT_Slider(mouse_xy_acceleration, 0, 100, choice, true);
}

static void M_CRL_Controls_StrafeDivisor (int choice)
{
    mouse_strafe_divisor = M_INT_Slider(mouse_strafe_divisor, 1, 255, choice, true);
}

static void M_CRL_Controls_NoVert (int choice)
{
    novert ^= 1;
}

static void M_CRL_Controls_DblClck (int choice)
{
    dclick_use ^= 1;
}

// -----------------------------------------------------------------------------
// Keybinds 1
// -----------------------------------------------------------------------------

static void M_Bind_MoveForward (int choice)  { M_StartBind(100); } // key_up
static void M_Bind_MoveBackward (int choice) { M_StartBind(101); } // key_down
static void M_Bind_TurnLeft (int choice)     { M_StartBind(102); } // key_left
static void M_Bind_TurnRight (int choice)    { M_StartBind(103); } // key_right
static void M_Bind_StrafeLeft (int choice)   { M_StartBind(104); } // key_strafeleft
static void M_Bind_StrafeRight (int choice)  { M_StartBind(105); } // key_straferight
static void M_Bind_SpeedOn (int choice)      { M_StartBind(106); } // key_speed
static void M_Bind_StrafeOn (int choice)     { M_StartBind(107); } // key_strafe
static void M_Bind_180Turn (int choice)      { M_StartBind(108); } // key_180turn
static void M_Bind_FireAttack (int choice)   { M_StartBind(109); } // key_fire
static void M_Bind_Use (int choice)          { M_StartBind(110); } // key_use

static void M_DrawCRL_Keybinds_1 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 0;

    M_FillBackground();

    M_WriteTextCentered(7, "MOVEMENT", cr[CR_YELLOW]);

    M_DrawBindKey(0, 16, key_up, key_up2);
    M_DrawBindKey(1, 25, key_down, key_down2);
    M_DrawBindKey(2, 34, key_left, key_left2);
    M_DrawBindKey(3, 43, key_right, key_right2);
    M_DrawBindKey(4, 52, key_strafeleft, key_strafeleft2);
    M_DrawBindKey(5, 61, key_straferight, key_straferight2);
    M_DrawBindKey(6, 70, key_speed, key_speed2);
    M_DrawBindKey(7, 79, key_strafe, key_strafe2);
    M_DrawBindKey(8, 88, key_180turn, key_180turn2);

    M_WriteTextCentered(97, "ACTION", cr[CR_YELLOW]);

    M_DrawBindKey(10, 106, key_fire, key_fire2);
    M_DrawBindKey(11, 115, key_use, key_use2);

    M_DrawBindFooter("1", true);
}

static menuitem_t CRLMenu_Keybinds_1[]=
{
    { M_SWTC, "MOVE FORWARD",   M_Bind_MoveForward,   'm' },
    { M_SWTC, "MOVE BACKWARD",  M_Bind_MoveBackward,  'm' },
    { M_SWTC, "TURN LEFT",      M_Bind_TurnLeft,      't' },
    { M_SWTC, "TURN RIGHT",     M_Bind_TurnRight,     't' },
    { M_SWTC, "STRAFE LEFT",    M_Bind_StrafeLeft,    's' },
    { M_SWTC, "STRAFE RIGHT",   M_Bind_StrafeRight,   's' },
    { M_SWTC, "SPEED ON",       M_Bind_SpeedOn,       's' },
    { M_SWTC, "STRAFE ON",      M_Bind_StrafeOn,      's' },
    { M_SWTC, "180 DEGREE TURN",M_Bind_180Turn,       '1' },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "FIRE/ATTACK",    M_Bind_FireAttack,    'f' },
    { M_SWTC, "USE",            M_Bind_Use,           'u' },
};

static menu_t CRLDef_Keybinds_1 =
{
    ITEMCOUNT(CRLMenu_Keybinds_1),
    &CRLDef_Controls,
    CRLMenu_Keybinds_1,
    M_DrawCRL_Keybinds_1,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, true, true,
};

// -----------------------------------------------------------------------------
// Keybinds 2
// -----------------------------------------------------------------------------

static void M_Bind_PrevLevel (int choice)      { M_StartBind(200); } // key_crl_prevlevel
static void M_Bind_RestartLevel (int choice)   { M_StartBind(201); } // key_crl_reloadlevel
static void M_Bind_NextLevel (int choice)      { M_StartBind(202); } // key_crl_nextlevel
static void M_Bind_FastForward (int choice)    { M_StartBind(203); } // key_crl_demospeed
static void M_Bind_ExtendedHUD (int choice)    { M_StartBind(204); } // key_crl_extendedhud
static void M_Bind_IncGameSpeed (int choice)   { M_StartBind(205); } // key_crl_speed_up
static void M_Bind_DecGameSpeed (int choice)   { M_StartBind(206); } // key_crl_speed_down
static void M_Bind_ResetGameSpeed (int choice) { M_StartBind(207); } // key_crl_speed_reset
static void M_Bind_Rewind (int choice)         { M_StartBind(208); } // key_crl_rewind
static void M_Bind_SpectatorMode (int choice)  { M_StartBind(209); } // key_crl_spectator
static void M_Bind_CameraUp (int choice)       { M_StartBind(210); } // key_crl_cameraup
static void M_Bind_CameraDown (int choice)     { M_StartBind(211); } // key_crl_cameradown
static void M_Bind_CameraMoveTo (int choice)   { M_StartBind(212); } // key_crl_cameramoveto
static void M_Bind_SneakingMode (int choice)   { M_StartBind(213); } // key_crl_sneaking
static void M_Bind_FreezeMode (int choice)     { M_StartBind(214); } // key_crl_freeze
static void M_Bind_BuddhaMode (int choice)     { M_StartBind(215); } // key_crl_buddha

static void M_DrawCRL_Keybinds_2 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 1;

    M_FillBackground();

    M_WriteTextCentered(7, "CRL CONTROLS", cr[CR_YELLOW]);

    M_DrawBindKey(0, 16, key_crl_prevlevel, key_crl_prevlevel2);
    M_DrawBindKey(1, 25, key_crl_reloadlevel, key_crl_reloadlevel2);
    M_DrawBindKey(2, 34, key_crl_nextlevel, key_crl_nextlevel2);
    M_DrawBindKey(3, 43, key_crl_demospeed, key_crl_demospeed2);
    M_DrawBindKey(4, 52, key_crl_extendedhud, key_crl_extendedhud2);
    M_DrawBindKey(5, 61, key_crl_speed_up, key_crl_speed_up2);
    M_DrawBindKey(6, 70, key_crl_speed_down, key_crl_speed_down2);
    M_DrawBindKey(7, 79, key_crl_speed_reset, key_crl_speed_reset2);
    M_DrawBindKey(8, 88, key_crl_rewind, key_crl_rewind2);

    M_WriteTextCentered(97, "GAME MODES", cr[CR_YELLOW]);

    M_DrawBindKey(10, 106, key_crl_spectator, key_crl_spectator2);
    M_DrawBindKey(11, 115, key_crl_cameraup, key_crl_cameraup2);
    M_DrawBindKey(12, 124, key_crl_cameradown, key_crl_cameradown2);
    M_DrawBindKey(13, 133, key_crl_cameramoveto, key_crl_cameramoveto2);
    M_DrawBindKey(14, 142, key_crl_sneaking, key_crl_sneaking2);
    M_DrawBindKey(15, 151, key_crl_freeze, key_crl_freeze2);
    M_DrawBindKey(16, 160, key_crl_buddha, key_crl_buddha2);

    M_DrawBindFooter("2", true);
}

static menuitem_t CRLMenu_Keybinds_2[]=
{
    { M_SWTC, "GO TO PREVIOUS LEVEL",  M_Bind_PrevLevel,      'g' },
    { M_SWTC, "RESTART LEVEL/DEMO",    M_Bind_RestartLevel,   'r' },
    { M_SWTC, "GO TO NEXT LEVEL",      M_Bind_NextLevel,      'g' },
    { M_SWTC, "DEMO FAST-FORWARD",     M_Bind_FastForward,    'd' },
    { M_SWTC, "TOGGLE EXTENDED HUD",   M_Bind_ExtendedHUD,    't' },
    { M_SWTC, "INCREASE GAME SPEED",   M_Bind_IncGameSpeed,   'i' },
    { M_SWTC, "DECREASE GAME SPEED",   M_Bind_DecGameSpeed,   'd' },
    { M_SWTC, "RESET GAME SPEED",      M_Bind_ResetGameSpeed, 'r' },
    { M_SWTC, "REWIND",                M_Bind_Rewind,         'r' },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "SPECTATOR MODE",        M_Bind_SpectatorMode,  's' },
    { M_SWTC, "- MOVE CAMERA UP",      M_Bind_CameraUp,       'm' },
    { M_SWTC, "- MOVE CAMERA DOWN",    M_Bind_CameraDown,     'm' },
    { M_SWTC, "- GO TO CAMERA COORDS", M_Bind_CameraMoveTo,   'm' },
    { M_SWTC, "SNEAKING MODE",         M_Bind_SneakingMode,   's' },
    { M_SWTC, "FREEZE MODE",           M_Bind_FreezeMode,     'f' },
    { M_SWTC, "BUDDHA MODE",           M_Bind_BuddhaMode,     'b' },
};

static menu_t CRLDef_Keybinds_2 =
{
    ITEMCOUNT(CRLMenu_Keybinds_2),
    &CRLDef_Controls,
    CRLMenu_Keybinds_2,
    M_DrawCRL_Keybinds_2,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, true, true,
};

// -----------------------------------------------------------------------------
// Keybinds 3
// -----------------------------------------------------------------------------

static void M_Bind_Notarget (int choice)   { M_StartBind(300); } // key_crl_notarget
static void M_Bind_Nomomentum (int choice) { M_StartBind(301); } // key_crl_nomomentum
static void M_Bind_AlwaysRun (int choice)  { M_StartBind(302); } // key_crl_autorun
static void M_Bind_NoVert (int choice)     { M_StartBind(303); } // key_crl_novert
static void M_Bind_VileBomb (int choice)   { M_StartBind(304); } // key_crl_vilebomb
static void M_Bind_VileFly (int choice)    { M_StartBind(305); } // key_crl_vilefly
static void M_Bind_IDDQD (int choice)      { M_StartBind(306); } // key_crl_iddqd
static void M_Bind_IDKFA (int choice)      { M_StartBind(307); } // key_crl_idkfa
static void M_Bind_IDFA (int choice)       { M_StartBind(308); } // key_crl_idfa
static void M_Bind_IDCLIP (int choice)     { M_StartBind(309); } // key_crl_idclip
static void M_Bind_IDDT (int choice)       { M_StartBind(310); } // key_crl_iddt
static void M_Bind_MDK (int choice)        { M_StartBind(311); } // key_crl_mdk
static void M_Bind_SPECHITS (int choice)   { M_StartBind(312); } // key_crl_spechits

static void M_DrawCRL_Keybinds_3 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 2;

    M_FillBackground();

    M_WriteTextCentered(7, "GAME MODES", cr[CR_YELLOW]);

    M_DrawBindKey(0, 16, key_crl_notarget, key_crl_notarget2);
    M_DrawBindKey(1, 25, key_crl_nomomentum, key_crl_nomomentum2);

    M_WriteTextCentered(34, "ADVANCED MOVEMENT", cr[CR_YELLOW]);

    M_DrawBindKey(3, 43, key_crl_autorun, key_crl_autorun2);
    M_DrawBindKey(4, 52, key_crl_novert, key_crl_novert2);
    M_DrawBindKey(5, 61, key_crl_vilebomb, key_crl_vilebomb2);
    M_DrawBindKey(6, 70, key_crl_vilefly, key_crl_vilefly2);

    M_WriteTextCentered(79, "CHEAT SHORTCUTS", cr[CR_YELLOW]);

    M_DrawBindKey(8, 88, key_crl_iddqd, key_crl_iddqd2);
    M_DrawBindKey(9, 97, key_crl_idkfa, key_crl_idkfa2);
    M_DrawBindKey(10, 106, key_crl_idfa, key_crl_idfa2);
    M_DrawBindKey(11, 115, key_crl_idclip, key_crl_idclip2);
    M_DrawBindKey(12, 124, key_crl_iddt, key_crl_iddt2);
    M_DrawBindKey(13, 133, key_crl_mdk, key_crl_mdk2);
    M_DrawBindKey(14, 142, key_crl_spechits, key_crl_spechits2);

    M_DrawBindFooter("3", true);
}

static menuitem_t CRLMenu_Keybinds_3[]=
{
    { M_SWTC, "NO TARGET MODE",          M_Bind_Notarget,   'n' },
    { M_SWTC, "NO MOMENTUM MODE",        M_Bind_Nomomentum, 'n' },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "ALWAYS RUN",              M_Bind_AlwaysRun,  'a' },
    { M_SWTC, "VERTICAL MOUSE MOVEMENT", M_Bind_NoVert,     'v' },
    { M_SWTC, "ARCH-VILE JUMP (PRESS)",  M_Bind_VileBomb,   'a' },
    { M_SWTC, "ARCH-VILE FLY (HOLD)",    M_Bind_VileFly,    'a' },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "IDDQD",                   M_Bind_IDDQD,      'i' },
    { M_SWTC, "IDKFA",                   M_Bind_IDKFA,      'i' },
    { M_SWTC, "IDFA",                    M_Bind_IDFA,       'i' },
    { M_SWTC, "IDCLIP",                  M_Bind_IDCLIP,     'i' },
    { M_SWTC, "IDDT",                    M_Bind_IDDT,       'i' },
    { M_SWTC, "MDK",                     M_Bind_MDK,        'm' },
    { M_SWTC, "SPECHITS",                M_Bind_SPECHITS,   's' },
};

static menu_t CRLDef_Keybinds_3 =
{
    ITEMCOUNT(CRLMenu_Keybinds_3),
    &CRLDef_Controls,
    CRLMenu_Keybinds_3,
    M_DrawCRL_Keybinds_3,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, true, true,
};

// -----------------------------------------------------------------------------
// Keybinds 4
// -----------------------------------------------------------------------------

static void M_Bind_HEALTH (int choice)    { M_StartBind(400); } // key_crl_health
static void M_Bind_ARMOR (int choice)     { M_StartBind(401); } // key_crl_armor
static void M_Bind_RESHEALTH (int choice) { M_StartBind(402); } // key_crl_reshealth
static void M_Bind_RESARMOR (int choice)  { M_StartBind(403); } // key_crl_resarmor
static void M_Bind_INVUL (int choice)     { M_StartBind(405); } // key_crl_invul
static void M_Bind_BERSERK (int choice)   { M_StartBind(406); } // key_crl_berserk
static void M_Bind_INVIS (int choice)     { M_StartBind(407); } // key_crl_invis
static void M_Bind_RADSUIT (int choice)   { M_StartBind(408); } // key_crl_radsuit
static void M_Bind_AUTOMAP (int choice)   { M_StartBind(409); } // key_crl_automap
static void M_Bind_LIGHT (int choice)     { M_StartBind(410); } // key_crl_light
static void M_Bind_MYPOS (int choice)     { M_StartBind(411); } // key_crl_mypos

static void M_DrawCRL_Keybinds_4 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 3;

    M_FillBackground();

    M_WriteTextCentered(7, "HEALTH AND ARMOR", cr[CR_YELLOW]);

    M_DrawBindKey(0, 16, key_crl_health, key_crl_health2);
    M_DrawBindKey(1, 25, key_crl_armor, key_crl_armor2);
    M_DrawBindKey(2, 34, key_crl_reshealth, key_crl_reshealth2);
    M_DrawBindKey(3, 43, key_crl_resarmor, key_crl_armor2);

    M_WriteTextCentered(52, "POWERUP SHORTCUTS", cr[CR_YELLOW]);

    M_DrawBindKey(5, 61, key_crl_invul, key_crl_invul2);
    M_DrawBindKey(6, 70, key_crl_berserk, key_crl_berserk2);
    M_DrawBindKey(7, 79, key_crl_invis, key_crl_invis2);
    M_DrawBindKey(8, 88, key_crl_radsuit, key_crl_radsuit2);
    M_DrawBindKey(9, 97, key_crl_automap, key_crl_automap2);
    M_DrawBindKey(10, 106, key_crl_light, key_crl_light2);
    M_DrawBindKey(11, 115, key_crl_mypos, key_crl_mypos2);

    M_DrawBindFooter("4", true);
}

static menuitem_t CRLMenu_Keybinds_4[]=
{
    { M_SWTC, "200% HEALTH",          M_Bind_HEALTH,    'h' },
    { M_SWTC, "200% ARMOR",           M_Bind_ARMOR,     'a' },
    { M_SWTC, "RESET HEALTH",         M_Bind_RESHEALTH, 'r' },
    { M_SWTC, "RESET ARMOR",          M_Bind_RESARMOR,  'r' },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "INVULNERABILITY",      M_Bind_INVUL,     'i' },
    { M_SWTC, "BERSERK",              M_Bind_BERSERK,   'b' },
    { M_SWTC, "PARTIAL INVISIBILITY", M_Bind_INVIS,     'p' },
    { M_SWTC, "RADIATION SUIT",       M_Bind_RADSUIT,   'r' },
    { M_SWTC, "COMPUTER AREA MAP",    M_Bind_AUTOMAP,   'c' },
    { M_SWTC, "LIGHT AMPLIFICATION",  M_Bind_LIGHT,     'l' },
    { M_SWTC, "SHOW POSITION",        M_Bind_MYPOS,     's' },
};

static menu_t CRLDef_Keybinds_4 =
{
    ITEMCOUNT(CRLMenu_Keybinds_4),
    &CRLDef_Controls,
    CRLMenu_Keybinds_4,
    M_DrawCRL_Keybinds_4,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, true, true,
};

// -----------------------------------------------------------------------------
// Keybinds 5
// -----------------------------------------------------------------------------

static void M_Bind_CRLmenu (int choice)     { M_StartBind(500); } // key_crl_menu
static void M_Bind_MoveToSSG (int choice)   { M_StartBind(501); } // key_crl_moveto_ssg_max
static void M_Bind_ClearSSG (int choice)    { M_StartBind(502); } // key_crl_clear_ssg_max
static void M_Bind_MoveToSEG (int choice)   { M_StartBind(503); } // key_crl_moveto_seg_max
static void M_Bind_ClearSEG (int choice)    { M_StartBind(504); } // key_crl_clear_seg_max
static void M_Bind_MoveToOPN (int choice)   { M_StartBind(505); } // key_crl_moveto_opn_max
static void M_Bind_ClearOPN (int choice)    { M_StartBind(506); } // key_crl_clear_opn_max
static void M_Bind_MoveToPLN (int choice)   { M_StartBind(507); } // key_crl_moveto_pln_max
static void M_Bind_ClearPLN (int choice)    { M_StartBind(508); } // key_crl_clear_pln_max
static void M_Bind_ClearAllMAX (int choice) { M_StartBind(509); } // key_crl_clear_all_max

static void M_DrawCRL_Keybinds_5 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 4;

    M_FillBackground();

    M_WriteTextCentered(7, "CRL CONTROL PANEL", cr[CR_YELLOW]);

    M_DrawBindKey(0, 16, key_crl_menu, key_crl_menu2);
    M_DrawBindKey(1, 25, key_crl_moveto_ssg_max, key_crl_moveto_ssg_max2);
    M_DrawBindKey(2, 34, key_crl_clear_ssg_max, key_crl_clear_ssg_max2);
    M_DrawBindKey(3, 43, key_crl_moveto_seg_max, key_crl_moveto_seg_max2);
    M_DrawBindKey(4, 52, key_crl_clear_seg_max, key_crl_clear_seg_max2);
    M_DrawBindKey(5, 61, key_crl_moveto_opn_max, key_crl_moveto_opn_max2);
    M_DrawBindKey(6, 70, key_crl_clear_opn_max, key_crl_clear_opn_max2);
    M_DrawBindKey(7, 79, key_crl_moveto_pln_max, key_crl_moveto_pln_max2);
    M_DrawBindKey(8, 88, key_crl_clear_pln_max, key_crl_clear_pln_max2);
    M_DrawBindKey(9, 97, key_crl_clear_all_max, key_crl_clear_all_max2);

    M_DrawBindFooter("5", true);
}

static menuitem_t CRLMenu_Keybinds_5[]=
{
    { M_SWTC, "OPEN CRL CONTROL PANEL",  M_Bind_CRLmenu,     'c' },
    { M_SWTC, "SOLIDSEGS - MOVE TO MAX", M_Bind_MoveToSSG,   's' },
    { M_SWTC, "SOLIDSEGS - CLEAR MAX",   M_Bind_ClearSSG,    's' },
    { M_SWTC, "SEGMENTS - MOVE TO MAX",  M_Bind_MoveToSEG,   's' },
    { M_SWTC, "SEGMENTS - CLEAR MAX",    M_Bind_ClearSEG,    's' },
    { M_SWTC, "OPENINGS - MOVE TO MAX",  M_Bind_MoveToOPN,   'o' },
    { M_SWTC, "OPENINGS - CLEAR MAX",    M_Bind_ClearOPN,    'o' },
    { M_SWTC, "PLANES - MOVE TO MAX",    M_Bind_MoveToPLN,   'p' },
    { M_SWTC, "PLANES - CLEAR MAX",      M_Bind_ClearPLN,    'p' },
    { M_SWTC, "CLEAR ALL MAX VALUES",    M_Bind_ClearAllMAX, 'c' },
};

static menu_t CRLDef_Keybinds_5 =
{
    ITEMCOUNT(CRLMenu_Keybinds_5),
    &CRLDef_Controls,
    CRLMenu_Keybinds_5,
    M_DrawCRL_Keybinds_5,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, true, true,
};

// -----------------------------------------------------------------------------
// Keybinds 6
// -----------------------------------------------------------------------------

static void M_Bind_Weapon1 (int choice)    { M_StartBind(600); } // key_weapon1
static void M_Bind_Weapon2 (int choice)    { M_StartBind(601); } // key_weapon2
static void M_Bind_Weapon3 (int choice)    { M_StartBind(602); } // key_weapon3
static void M_Bind_Weapon4 (int choice)    { M_StartBind(603); } // key_weapon4
static void M_Bind_Weapon5 (int choice)    { M_StartBind(604); } // key_weapon5
static void M_Bind_Weapon6 (int choice)    { M_StartBind(605); } // key_weapon6
static void M_Bind_Weapon7 (int choice)    { M_StartBind(606); } // key_weapon7
static void M_Bind_Weapon8 (int choice)    { M_StartBind(607); } // key_weapon8
static void M_Bind_PrevWeapon (int choice) { M_StartBind(608); } // key_prevweapon
static void M_Bind_NextWeapon (int choice) { M_StartBind(609); } // key_nextweapon

static void M_DrawCRL_Keybinds_6 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 5;

    M_FillBackground();

    M_WriteTextCentered(7, "WEAPONS", cr[CR_YELLOW]);

    M_DrawBindKey(0, 16, key_weapon1, key_weapon1_2);
    M_DrawBindKey(1, 25, key_weapon2, key_weapon2_2);
    M_DrawBindKey(2, 34, key_weapon3, key_weapon3_2);
    M_DrawBindKey(3, 43, key_weapon4, key_weapon4_2);
    M_DrawBindKey(4, 52, key_weapon5, key_weapon5_2);
    M_DrawBindKey(5, 61, key_weapon6, key_weapon6_2);
    M_DrawBindKey(6, 70, key_weapon7, key_weapon7_2);
    M_DrawBindKey(7, 79, key_weapon8, key_weapon8_2);
    M_DrawBindKey(8, 88, key_prevweapon, key_prevweapon2);
    M_DrawBindKey(9, 97, key_nextweapon, key_nextweapon2);

    M_DrawBindFooter("6", true);
}

static menuitem_t CRLMenu_Keybinds_6[]=
{
    { M_SWTC, "WEAPON 1",        M_Bind_Weapon1,    'w' },
    { M_SWTC, "WEAPON 2",        M_Bind_Weapon2,    'w' },
    { M_SWTC, "WEAPON 3",        M_Bind_Weapon3,    'w' },
    { M_SWTC, "WEAPON 4",        M_Bind_Weapon4,    'w' },
    { M_SWTC, "WEAPON 5",        M_Bind_Weapon5,    'w' },
    { M_SWTC, "WEAPON 6",        M_Bind_Weapon6,    'w' },
    { M_SWTC, "WEAPON 7",        M_Bind_Weapon7,    'w' },
    { M_SWTC, "WEAPON 8",        M_Bind_Weapon8,    'w' },
    { M_SWTC, "PREVIOUS WEAPON", M_Bind_PrevWeapon, 'p' },
    { M_SWTC, "NEXT WEAPON",     M_Bind_NextWeapon, 'n' },
};

static menu_t CRLDef_Keybinds_6 =
{
    ITEMCOUNT(CRLMenu_Keybinds_6),
    &CRLDef_Controls,
    CRLMenu_Keybinds_6,
    M_DrawCRL_Keybinds_6,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, true, true,
};

// -----------------------------------------------------------------------------
// Keybinds 7
// -----------------------------------------------------------------------------

static void M_Bind_ToggleMap (int choice)    { M_StartBind(700); } // key_map_toggle
static void M_Bind_ZoomIn (int choice)       { M_StartBind(701); } // key_map_zoomin
static void M_Bind_ZoomOut (int choice)      { M_StartBind(702); } // key_map_zoomout
static void M_Bind_MaxZoom (int choice)      { M_StartBind(703); } // key_map_maxzoom
static void M_Bind_FollowMode (int choice)   { M_StartBind(704); } // key_map_follow
static void M_Bind_RotateMode (int choice)   { M_StartBind(705); } // key_crl_map_rotate
static void M_Bind_OverlayMode (int choice)  { M_StartBind(706); } // key_crl_map_overlay
static void M_Bind_PanMode (int choice)      { M_StartBind(707); } // key_crl_map_mousepan
static void M_Bind_SndPropMode (int choice)  { M_StartBind(708); } // key_crl_map_sndprop
static void M_Bind_AM_Teleport (int choice)  { M_StartBind(709); } // key_crl_map_teleport
static void M_Bind_AM_Highlight (int choice) { M_StartBind(710); } // key_crl_map_highlight
static void M_Bind_ToggleGrid (int choice)   { M_StartBind(711); } // key_map_grid
static void M_Bind_AddMark (int choice)      { M_StartBind(712); } // key_map_mark
static void M_Bind_ClearMarks (int choice)   { M_StartBind(713); } // key_map_clearmark

static void M_DrawCRL_Keybinds_7 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 6;

    M_FillBackground();

    M_WriteTextCentered(7, "AUTOMAP", cr[CR_YELLOW]);

    M_DrawBindKey(0, 16, key_map_toggle, key_map_toggle2);
    M_DrawBindKey(1, 25, key_map_zoomin, key_map_zoomin2);
    M_DrawBindKey(2, 34, key_map_zoomout, key_map_zoomout2);
    M_DrawBindKey(3, 43, key_map_maxzoom, key_map_maxzoom2);
    M_DrawBindKey(4, 52, key_map_follow, key_map_follow2);
    M_DrawBindKey(5, 61, key_crl_map_rotate, key_crl_map_rotate2);
    M_DrawBindKey(6, 70, key_crl_map_overlay, key_crl_map_overlay2);
    M_DrawBindKey(7, 79, key_crl_map_mousepan, key_crl_map_mousepan2);
    M_DrawBindKey(8, 88, key_crl_map_sndprop, key_crl_map_sndprop2);
    M_DrawBindKey(9, 97, key_crl_map_teleport, key_crl_map_teleport2);
    M_DrawBindKey(10, 106, key_crl_map_highlight, key_crl_map_highlight2);
    M_DrawBindKey(12, 115, key_map_grid, key_map_grid2);
    M_DrawBindKey(12, 124, key_map_mark, key_map_mark2);
    M_DrawBindKey(13, 133, key_map_clearmark, key_map_clearmark2);

    M_DrawBindFooter("7", true);
}

static menuitem_t CRLMenu_Keybinds_7[]=
{
    { M_SWTC, "TOGGLE MAP",             M_Bind_ToggleMap,    't' },
    { M_SWTC, "ZOOM IN",                M_Bind_ZoomIn,       'z' },
    { M_SWTC, "ZOOM OUT",               M_Bind_ZoomOut,      'z' },
    { M_SWTC, "MAXIMUM ZOOM OUT",       M_Bind_MaxZoom,      'm' },
    { M_SWTC, "FOLLOW MODE",            M_Bind_FollowMode,   'f' },
    { M_SWTC, "ROTATE MODE",            M_Bind_RotateMode,   'r' },
    { M_SWTC, "OVERLAY MODE",           M_Bind_OverlayMode,  'o' },
    { M_SWTC, "MOUSE PANNING MODE",     M_Bind_PanMode,      'm' },
    { M_SWTC, "SOUND PROPAGATION MODE", M_Bind_SndPropMode,  's' },
    { M_SWTC, "TELEPORT TO CROSSHAIR",  M_Bind_AM_Teleport,  't' },
    { M_SWTC, "HIGHLIGHT BY TAG",       M_Bind_AM_Highlight, 'h' },
    { M_SWTC, "TOGGLE GRID",            M_Bind_ToggleGrid,   't' },
    { M_SWTC, "MARK LOCATION",          M_Bind_AddMark,      'm' },
    { M_SWTC, "CLEAR ALL MARKS",        M_Bind_ClearMarks,   'c' },
};

static menu_t CRLDef_Keybinds_7 =
{
    ITEMCOUNT(CRLMenu_Keybinds_7),
    &CRLDef_Controls,
    CRLMenu_Keybinds_7,
    M_DrawCRL_Keybinds_7,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, true, true,
};

// -----------------------------------------------------------------------------
// Keybinds 8
// -----------------------------------------------------------------------------

static void M_Bind_HelpScreen (int choice)     { M_StartBind(800); } // key_menu_help
static void M_Bind_SaveGame (int choice)       { M_StartBind(801); } // key_menu_save
static void M_Bind_LoadGame (int choice)       { M_StartBind(802); } // key_menu_load
static void M_Bind_SoundVolume (int choice)    { M_StartBind(803); } // key_menu_volume
static void M_Bind_ToggleDetail (int choice)   { M_StartBind(804); } // key_menu_detail
static void M_Bind_QuickSave (int choice)      { M_StartBind(805); } // key_menu_qsave
static void M_Bind_EndGame (int choice)        { M_StartBind(806); } // key_menu_endgame
static void M_Bind_ToggleMessages (int choice) { M_StartBind(807); } // key_menu_messages
static void M_Bind_QuickLoad (int choice)      { M_StartBind(808); } // key_menu_qload
static void M_Bind_QuitGame (int choice)       { M_StartBind(809); } // key_menu_quit
static void M_Bind_DecreaseGamma (int choice)  { M_StartBind(810); } // key_menu_gammad
static void M_Bind_IncreaseGamma (int choice)  { M_StartBind(811); } // key_menu_gamma
static void M_Bind_MultiplayerSpy (int choice) { M_StartBind(812); } // key_spy

static void M_DrawCRL_Keybinds_8 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 8;

    M_FillBackground();

    M_WriteTextCentered(7, "FUNCTION KEYS", cr[CR_YELLOW]);

    M_DrawBindKey(0, 16, key_menu_help, key_menu_help2);
    M_DrawBindKey(1, 25, key_menu_save, key_menu_save2);
    M_DrawBindKey(2, 34, key_menu_load, key_menu_load2);
    M_DrawBindKey(3, 43, key_menu_volume, key_menu_volume2);
    M_DrawBindKey(4, 52, key_menu_detail, key_menu_detail2);
    M_DrawBindKey(5, 61, key_menu_qsave, key_menu_qsave2);
    M_DrawBindKey(6, 70, key_menu_endgame, key_menu_endgame2);
    M_DrawBindKey(7, 79, key_menu_messages, key_menu_messages2);
    M_DrawBindKey(8, 88, key_menu_qload, key_menu_qload2);
    M_DrawBindKey(9, 97, key_menu_quit, key_menu_quit2);
    M_DrawBindKey(10, 106, key_menu_gammad, key_menu_gammad2);
    M_DrawBindKey(11, 115, key_menu_gamma, key_menu_gamma2);
    M_DrawBindKey(12, 124, key_spy, key_spy2);

    M_DrawBindFooter("8", true);
}

static menuitem_t CRLMenu_Keybinds_8[]=
{
    { M_SWTC, "HELP SCREEN",      M_Bind_HelpScreen,      'h' },
    { M_SWTC, "SAVE GAME",        M_Bind_SaveGame,        's' },
    { M_SWTC, "LOAD GAME",        M_Bind_LoadGame,        'l' },
    { M_SWTC, "SOUND VOLUME",     M_Bind_SoundVolume,     's' },
    { M_SWTC, "TOGGLE DETAIL",    M_Bind_ToggleDetail,    't' },
    { M_SWTC, "QUICK SAVE",       M_Bind_QuickSave,       'q' },
    { M_SWTC, "END GAME",         M_Bind_EndGame,         'e' },
    { M_SWTC, "TOGGLE MESSAGES",  M_Bind_ToggleMessages,  't' },
    { M_SWTC, "QUICK LOAD",       M_Bind_QuickLoad,       'q' },
    { M_SWTC, "QUIT GAME",        M_Bind_QuitGame,        'q' },
    { M_SWTC, "DECREASE GAMMA",   M_Bind_DecreaseGamma,   'd' },
    { M_SWTC, "INCREASE GAMMA",   M_Bind_IncreaseGamma,   'i' },
    { M_SWTC, "MULTIPLAYER SPY",  M_Bind_MultiplayerSpy,  'm' },
};

static menu_t CRLDef_Keybinds_8 =
{
    ITEMCOUNT(CRLMenu_Keybinds_8),
    &CRLDef_Controls,
    CRLMenu_Keybinds_8,
    M_DrawCRL_Keybinds_8,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, true, true,
};

// -----------------------------------------------------------------------------
// Keybinds 9
// -----------------------------------------------------------------------------

static void M_Bind_Pause (int choice)       { M_StartBind(900); } // key_pause
static void M_Bind_Screenshot (int choice)  { M_StartBind(901); } // key_menu_screenshot
static void M_Bind_Cleanshot (int choice)   { M_StartBind(902); } // key_menu_cleanshot
static void M_Bind_LastMessage (int choice) { M_StartBind(903); } // key_message_refresh
static void M_Bind_FinishDemo (int choice)  { M_StartBind(904); } // key_demo_quit
static void M_Bind_SendMessage (int choice) { M_StartBind(905); } // key_multi_msg
static void M_Bind_ToPlayer1 (int choice)   { M_StartBind(906); } // key_multi_msgplayer1
static void M_Bind_ToPlayer2 (int choice)   { M_StartBind(907); } // key_multi_msgplayer2
static void M_Bind_ToPlayer3 (int choice)   { M_StartBind(908); } // key_multi_msgplayer3
static void M_Bind_ToPlayer4 (int choice)   { M_StartBind(909); } // key_multi_msgplayer4

static void M_Bind_ResetResponse (int key)
{
    if (key != key_menu_confirm)
        return;

    M_ResetBinds();
}

static void M_Bind_Reset (int choice)
{
    const char *const resetwarning =
        M_StringJoin("RESET KEYBOARD BINDINGS TO DEFAULT VALUES?", "\n\n", PRESSYN, NULL);

    messageFillBG = true;
    M_StartMessage(resetwarning, M_Bind_ResetResponse, true);
}

static void M_DrawCRL_Keybinds_9 (void)
{
    st_fullupdate = true;
    Keybinds_Cur = 8;

    M_FillBackground();

    M_WriteTextCentered(7, "SHORTCUT KEYS", cr[CR_YELLOW]);

    M_DrawBindKey(0, 16, key_pause, key_pause2);
    M_DrawBindKey(1, 25, key_menu_screenshot, key_menu_screenshot2);
    M_DrawBindKey(2, 34, key_menu_cleanshot, key_menu_cleanshot2);
    M_DrawBindKey(3, 43, key_message_refresh, key_message_refresh2);
    M_DrawBindKey(4, 52, key_demo_quit, key_demo_quit2);

    M_WriteTextCentered(61, "MULTIPLAYER", cr[CR_YELLOW]);

    M_DrawBindKey(6, 70, key_multi_msg, key_multi_msg2);
    M_DrawBindKey(7, 79, key_multi_msgplayer[0], key_multi_msgplayer2[0]);
    M_DrawBindKey(8, 88, key_multi_msgplayer[1], key_multi_msgplayer2[1]);
    M_DrawBindKey(9, 97, key_multi_msgplayer[2], key_multi_msgplayer2[2]);
    M_DrawBindKey(10, 106, key_multi_msgplayer[3], key_multi_msgplayer2[3]);

    M_WriteTextCentered(115, "RESET", cr[CR_YELLOW]);

    M_DrawBindFooter("9", true);
}

static menuitem_t CRLMenu_Keybinds_9[]=
{
    { M_SWTC, "PAUSE GAME",                M_Bind_Pause,       'p'  },
    { M_SWTC, "SAVE A SCREENSHOT",         M_Bind_Screenshot,  's'  },
    { M_SWTC, "SAVE A CLEAN SCREENSHOT",   M_Bind_Cleanshot,   's'  },
    { M_SWTC, "DISPLAY LAST MESSAGE",      M_Bind_LastMessage, 'd'  },
    { M_SWTC, "FINISH DEMO RECORDING",     M_Bind_FinishDemo,  'f'  },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "SEND MESSAGE",              M_Bind_SendMessage, 's'  },
    { M_SWTC, "- TO PLAYER 1",             M_Bind_ToPlayer1,   '1'  },
    { M_SWTC, "- TO PLAYER 2",             M_Bind_ToPlayer2,   '2'  },
    { M_SWTC, "- TO PLAYER 3",             M_Bind_ToPlayer3,   '3'  },
    { M_SWTC, "- TO PLAYER 4",             M_Bind_ToPlayer4,   '4'  },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "RESET BINDINGS TO DEFAULT", M_Bind_Reset,       'r'  },
};

static menu_t CRLDef_Keybinds_9 =
{
    ITEMCOUNT(CRLMenu_Keybinds_9),
    &CRLDef_Controls,
    CRLMenu_Keybinds_9,
    M_DrawCRL_Keybinds_9,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, true, true,
};

// -----------------------------------------------------------------------------
// Mouse bindings
// -----------------------------------------------------------------------------

static void M_Bind_M_FireAttack (int choice)   { M_StartMouseBind(1000); } // mousebfire
static void M_Bind_M_MoveForward (int choice)  { M_StartMouseBind(1001); } // mousebforward
static void M_Bind_M_MoveBackward (int choice) { M_StartMouseBind(1002); } // mousebbackward
static void M_Bind_M_Use (int choice)          { M_StartMouseBind(1003); } // mousebuse
static void M_Bind_M_SpeedOn (int choice)      { M_StartMouseBind(1004); } // mousebspeed
static void M_Bind_M_StrafeOn (int choice)     { M_StartMouseBind(1005); } // mousebstrafe
static void M_Bind_M_StrafeLeft (int choice)   { M_StartMouseBind(1006); } // mousebstrafeleft
static void M_Bind_M_StrafeRight (int choice)  { M_StartMouseBind(1007); } // mousebstraferight
static void M_Bind_M_PrevWeapon (int choice)   { M_StartMouseBind(1008); } // mousebprevweapon
static void M_Bind_M_NextWeapon (int choice)   { M_StartMouseBind(1009); } // mousebnextweapon

static void M_Bind_M_ResetResponse (int key)
{
    if (key != key_menu_confirm)
        return;

    M_ResetMouseBinds();
}

static void M_Bind_M_Reset (int choice)
{
    const char *const resetwarning =
        M_StringJoin("RESET MOUSE BINDINGS TO DEFAULT VALUES?", "\n\n", PRESSYN, NULL);

    messageFillBG = true;
    M_StartMessage(resetwarning, M_Bind_M_ResetResponse, true);
}

static void M_DrawCRL_MouseBinds (void)
{
    st_fullupdate = true;

    M_FillBackground();

    M_WriteTextCentered(7, "MOUSE BINDINGS", cr[CR_YELLOW]);

    M_DrawBindButton(0, 16, mousebfire, mousebfire2);
    M_DrawBindButton(1, 25, mousebforward, mousebforward2);
    M_DrawBindButton(2, 34, mousebbackward, mousebbackward2);
    M_DrawBindButton(3, 43, mousebuse, mousebuse2);
    M_DrawBindButton(4, 52, mousebspeed, mousebspeed2);
    M_DrawBindButton(5, 61, mousebstrafe, mousebstrafe2);
    M_DrawBindButton(6, 70, mousebstrafeleft, mousebstrafeleft2);
    M_DrawBindButton(7, 79, mousebstraferight, mousebstraferight2);
    M_DrawBindButton(8, 88, mousebprevweapon, mousebprevweapon2);
    M_DrawBindButton(9, 97, mousebnextweapon, mousebnextweapon2);

    M_WriteTextCentered(106, "RESET", cr[CR_YELLOW]);

    M_DrawBindFooter(NULL, false);
}

static menuitem_t CRLMenu_MouseBinds[]=
{
    { M_SWTC, "FIRE/ATTACK",    M_Bind_M_FireAttack,       'f' },
    { M_SWTC, "MOVE FORWARD",   M_Bind_M_MoveForward,      'm' },
    { M_SWTC, "MOVE BACKWARD",  M_Bind_M_MoveBackward,     'm' },
    { M_SWTC, "USE",            M_Bind_M_Use,              'u' },
    { M_SWTC, "SPEED ON",       M_Bind_M_SpeedOn,          's' },
    { M_SWTC, "STRAFE ON",      M_Bind_M_StrafeOn,         's' },
    { M_SWTC, "STRAFE LEFT",    M_Bind_M_StrafeLeft,       's' },
    { M_SWTC, "STRAFE RIGHT",   M_Bind_M_StrafeRight,      's' },
    { M_SWTC, "PREV WEAPON",    M_Bind_M_PrevWeapon,       'p' },
    { M_SWTC, "NEXT WEAPON",    M_Bind_M_NextWeapon,       'n' },
    { M_SKIP, "", 0, '\0' },
    { M_SWTC, "RESET BINDINGS TO DEFAULT", M_Bind_M_Reset, 'r' },
};

static menu_t CRLDef_MouseBinds =
{
    ITEMCOUNT(CRLMenu_MouseBinds),
    &CRLDef_Controls,
    CRLMenu_MouseBinds,
    M_DrawCRL_MouseBinds,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, false, false,
};

// -----------------------------------------------------------------------------
// Widgets settings
// -----------------------------------------------------------------------------

static menuitem_t CRLMenu_Widgets[]=
{
    { M_MUL2, "WIDGETS FONT",       M_CRL_Widget_Font,       'w' },
    { M_MUL2, "FONT SIZE",          M_CRL_Widget_FontSize,   'f' },
    { M_MUL2, "RENDER COUNTERS",    M_CRL_Widget_Render,     'r' },
    { M_MUL2, "MAX OVERFLOW STYLE", M_CRL_Widget_MAX,        'm' },
    { M_MUL2, "PLAYSTATE COUNTERS", M_CRL_Widget_Playstate,  'p' },
    { M_MUL2, "KIS STATS/FRAGS",    M_CRL_Widget_KIS,        'k' },
    { M_MUL2, "- STATS FORMAT",     M_CRL_Widget_KIS_Format, 's' },
    { M_MUL2, "- SHOW ITEMS",       M_CRL_Widget_KIS_Items,  'i' },
    { M_MUL2, "LEVEL/DM TIMER",     M_CRL_Widget_Time,       'l' },
    { M_MUL2, "PLAYER COORDS",      M_CRL_Widget_Coords,     'p' },
    { M_MUL2, "- SHOW FRACTIONS",   M_CRL_Widget_CoordsFrac, 's' },
    { M_MUL2, "PLAYER SPEED",       M_CRL_Widget_Speed,      'p' },
    { M_MUL2, "POWERUP TIMERS",     M_CRL_Widget_Powerups,   'p' },
    { M_MUL2, "TARGET'S HEALTH",    M_CRL_Widget_Health,     't' },
};

static menu_t CRLDef_Widgets =
{
    ITEMCOUNT(CRLMenu_Widgets),
    &CRLDef_Main,
    CRLMenu_Widgets,
    M_DrawCRL_Widgets,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_ChooseCRL_Widgets (int choice)
{
    M_SetupNextMenu (&CRLDef_Widgets);
}

static void M_DrawCRL_Widgets (void)
{
    char str[32];

    M_WriteTextCentered(7, "WIDGETS", cr[CR_YELLOW]);

    // Widgets font
    sprintf(str, crl_widget_font ? "DSDA" : "ORIGINAL");
    M_WriteText (M_ItemRightAlign(str), 16, str,
                 M_Item_Glow(0, crl_widget_font ? GLOW_DARKRED : GLOW_GREEN));

    // Font size
    sprintf(str, crl_widget_size == 1 ? "DEFAULT" :
                 crl_widget_size == 2 ? "75%%" :
                 crl_widget_size == 3 ? "50%%" : "25%%");
    M_WriteText (M_ItemRightAlign(str), 25, str,
                 M_Item_Glow(1, crl_widget_size == 2 ? GLOW_GREEN :
                                crl_widget_size == 3 ? GLOW_YELLOW :
                                crl_widget_size == 4 ? GLOW_ORANGE : GLOW_DARKRED));

    // Rendering counters
    sprintf(str, crl_widget_render == 1 ? "ON" :
                 crl_widget_render == 2 ? "OVERFLOWS" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 34, str,
                 M_Item_Glow(2, crl_widget_render == 1 ? GLOW_GREEN :
                                crl_widget_render == 2 ? GLOW_DARKGREEN : GLOW_DARKRED));

    // MAX overflow style
    sprintf(str, crl_widget_maxblink == 1 ? "BLINKING 1" :
                 crl_widget_maxblink == 2 ? "BLINKING 2" : "STATIC");
    M_WriteText (M_ItemRightAlign(str), 43, str,
                 M_Item_Glow(3, crl_widget_maxblink == 1 ? (gametic &  8 ? GLOW_YELLOW : GLOW_GREEN) :
                                crl_widget_maxblink == 2 ? (gametic & 16 ? GLOW_YELLOW : GLOW_GREEN) : GLOW_YELLOW));

    // Playstate counters
    sprintf(str, crl_widget_playstate == 1 ? "ON" :
                 crl_widget_playstate == 2 ? "OVERFLOWS" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 52, str,
                 M_Item_Glow(4, crl_widget_playstate == 1 ? GLOW_GREEN :
                                crl_widget_playstate == 2 ? GLOW_DARKGREEN : GLOW_DARKRED));

    // K/I/S stats
    sprintf(str, crl_widget_kis == 1 ? "ON" :
                 crl_widget_kis == 2 ? "AUTOMAP" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 61, str,
                 M_Item_Glow(5, crl_widget_kis ? GLOW_GREEN : GLOW_DARKRED));

    // Stats format
    sprintf(str, crl_widget_kis_format == 1 ? "REMAINING" :
                 crl_widget_kis_format == 2 ? "PERCENT" : "RATIO");
    M_WriteText (M_ItemRightAlign(str), 70, str,
                 M_Item_Glow(6, crl_widget_kis_format ? GLOW_GREEN : GLOW_DARKRED));

    // Show items
    sprintf(str, crl_widget_kis_items == 1 ? "ON" :
                 crl_widget_kis_items == 2 ? "AUTOMAP" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 79, str,
                 M_Item_Glow(7, !crl_widget_kis ? GLOW_DARKRED :
                                 crl_widget_kis_items ? GLOW_GREEN : GLOW_DARKRED));

    // Level/DM timer
    sprintf(str, crl_widget_time == 1 ? "ALWAYS / NO CS"  :
                 crl_widget_time == 2 ? "AUTOMAP / NO CS" :
                 crl_widget_time == 3 ? "ALWAYS / CS"     :
                 crl_widget_time == 4 ? "AUTOMAP / CS"    : "OFF");
    M_WriteText (M_ItemRightAlign(str), 88, str,
                 M_Item_Glow(8, crl_widget_time ? GLOW_GREEN : GLOW_DARKRED));

    // Player coords
    sprintf(str, crl_widget_coords == 1 ? "ON" :
                 crl_widget_coords == 2 ? "AUTOMAP" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 97, str,
                 M_Item_Glow(9, crl_widget_coords ? GLOW_GREEN : GLOW_DARKRED));

    // Show fractions
    sprintf(str, crl_widget_coordsfrac ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 106, str,
                 M_Item_Glow(10, !crl_widget_coords ? GLOW_DARKRED :
                                  crl_widget_coordsfrac ? GLOW_GREEN : GLOW_DARKRED));

    // Player speed
    sprintf(str, crl_widget_speed ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 115, str,
                 M_Item_Glow(11, crl_widget_speed ? GLOW_GREEN : GLOW_DARKRED));

    // Powerup timers
    sprintf(str, crl_widget_powerups ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 124, str,
                 M_Item_Glow(12, crl_widget_powerups ? GLOW_GREEN : GLOW_DARKRED));

    // Target's health
    sprintf(str, crl_widget_health == 1 ? "TOP" :
                 crl_widget_health == 2 ? "TOP+NAME" :
                 crl_widget_health == 3 ? "BOTTOM" :
                 crl_widget_health == 4 ? "BOTTOM+NAME" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 133, str,
                 M_Item_Glow(13, crl_widget_health ? GLOW_GREEN : GLOW_DARKRED));

    // Print informatime message if extended HUD is off.
    if (!crl_extended_hud)
    {
        M_WriteTextCentered(160, "HIDDEN WHILE EXTENDED HUD IS OFF", cr[CR_GRAY]);
    }
}

static void M_CRL_Widget_Font (int choice)
{
    crl_widget_font ^= 1;
    CT_InitWidgetDrawingFuncs();
}

static void M_CRL_Widget_FontSize (int choice)
{
    crl_widget_size = M_INT_Slider(crl_widget_size, 1, 4, choice, false);
    CT_InitWidgetDrawingFuncs();
}

static void M_CRL_Widget_Render (int choice)
{
    crl_widget_render = M_INT_Slider(crl_widget_render, 0, 2, choice, false);
}

static void M_CRL_Widget_MAX (int choice)
{
    crl_widget_maxblink = M_INT_Slider(crl_widget_maxblink, 0, 2, choice, false);
}

static void M_CRL_Widget_Playstate (int choice)
{
    crl_widget_playstate = M_INT_Slider(crl_widget_playstate, 0, 2, choice, false);
}

static void M_CRL_Widget_KIS (int choice)
{
    crl_widget_kis = M_INT_Slider(crl_widget_kis, 0, 2, choice, false);
}

static void M_CRL_Widget_KIS_Format (int choice)
{
    crl_widget_kis_format = M_INT_Slider(crl_widget_kis_format, 0, 2, choice, false);
}

static void M_CRL_Widget_KIS_Items (int choice)
{
    crl_widget_kis_items = M_INT_Slider(crl_widget_kis_items, 0, 2, choice, false);
}

static void M_CRL_Widget_Coords (int choice)
{
    crl_widget_coords = M_INT_Slider(crl_widget_coords, 0, 2, choice, false);
}

static void M_CRL_Widget_CoordsFrac (int choice)
{
    crl_widget_coordsfrac ^= 1;
}

static void M_CRL_Widget_Speed (int choice)
{
    crl_widget_speed ^= 1;
}

static void M_CRL_Widget_Time (int choice)
{
    crl_widget_time = M_INT_Slider(crl_widget_time, 0, 4, choice, false);
}

static void M_CRL_Widget_Powerups (int choice)
{
    crl_widget_powerups ^= 1;
}

static void M_CRL_Widget_Health (int choice)
{
    crl_widget_health = M_INT_Slider(crl_widget_health, 0, 4, choice, false);
}

// -----------------------------------------------------------------------------
// Automap settings
// -----------------------------------------------------------------------------

static menuitem_t CRLMenu_Automap[]=
{
    { M_MUL2, "COLOR SCHEME",             M_CRL_Automap_Colors,    'c' },
    { M_MUL2, "BLINKING LOCKED DOORS",    M_CRL_Automap_Blink,     'b' },
    { M_MUL2, "ROTATE MODE",              M_CRL_Automap_Rotate,    'r' },
    { M_MUL2, "OVERLAY MODE",             M_CRL_Automap_Overlay,   'o' },
    { M_INPT, "OVERLAY SHADING LEVEL",    M_CRL_Automap_Shading,   'o', &M_CRL_Automap_Shading_Input},
    { M_MUL2, "MOUSE PANNING MODE",       M_CRL_Automap_Pan,       'm' },
    { M_MUL2, "MARK SECRET SECTORS",      M_CRL_Automap_Secrets,   'm' },
    { M_MUL2, "SOUND PROPAGATION MODE",   M_CRL_Automap_SndProp,   's' },
    { M_MUL2, "IDDT THINGS BOUNDING BOX", M_CRL_Automap_BBox,      'i' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "TRANSLUCENT GRID",         M_CRL_Automap_GridTrans, 't' },
    { M_MUL2, "BLOCKMAP ACTIVITY TRAIL",  M_CRL_Automap_Blockmap,  'b' },
};

static menu_t CRLDef_Automap =
{
    ITEMCOUNT(CRLMenu_Automap),
    &CRLDef_Main,
    CRLMenu_Automap,
    M_DrawCRL_Automap,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_ChooseCRL_Automap (int choice)
{
    M_SetupNextMenu (&CRLDef_Automap);
}

static void M_DrawCRL_Automap (void)
{
    char str[32];

    M_WriteTextCentered(7, "AUTOMAP", cr[CR_YELLOW]);

    // Color scheme
    sprintf(str, crl_automap_scheme ? "REMASTER" : "ORIGINAL");
    M_WriteText (M_ItemRightAlign(str), 16, str,
                 M_Item_Glow(0, crl_automap_scheme ? GLOW_GREEN : GLOW_DARKRED));

    // Blinking locked doors
    sprintf(str, crl_automap_blink ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 25, str,
                 M_Item_Glow(1, crl_automap_blink ? GLOW_GREEN : GLOW_DARKRED));

    // Rotate mode
    sprintf(str, crl_automap_rotate ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 34, str,
                 M_Item_Glow(2, crl_automap_rotate ? GLOW_GREEN : GLOW_DARKRED));

    // Overlay mode
    sprintf(str, crl_automap_overlay ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 43, str,
                 M_Item_Glow(3, crl_automap_overlay ? GLOW_GREEN : GLOW_DARKRED));

    // Overlay shading level
    sprintf(str,"%d", crl_automap_shading);
    M_DrawNumericItem  (4, 52, str,
                        M_Item_Glow(4, !crl_automap_overlay ? GLOW_DARKRED :
                                        crl_automap_shading ==  0 ? GLOW_RED :
                                        crl_automap_shading == 12 ? GLOW_YELLOW : GLOW_GREEN));

    // Mouse panning mode
    sprintf(str, crl_automap_mouse_pan ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 61, str,
                 M_Item_Glow(5, crl_automap_mouse_pan ? GLOW_GREEN : GLOW_DARKRED));

    // Mark secret sectors
    sprintf(str, crl_automap_secrets == 1 ? "REVEALED" :
                 crl_automap_secrets == 2 ? "ALWAYS" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 70, str,
                 M_Item_Glow(6, crl_automap_secrets ? GLOW_GREEN : GLOW_DARKRED));

    // Sound propagation mode
    sprintf(str, crl_automap_sndprop ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 79, str,
                 M_Item_Glow(7, crl_automap_sndprop ? GLOW_GREEN : GLOW_DARKRED));

    // IDDT things bounding box
    sprintf(str, crl_automap_bbox ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 88, str,
                 M_Item_Glow(8, crl_automap_bbox ? GLOW_GREEN : GLOW_DARKRED));

    M_WriteTextCentered(97, "GRID", cr[CR_YELLOW]);

    // Translucent grid
    sprintf(str, crl_automap_gridtrans ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 106, str,
                 M_Item_Glow(10, crl_automap_gridtrans ? GLOW_GREEN : GLOW_DARKRED));

    // Blockmap activity trail
    sprintf(str, crl_automap_blocks ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 115, str,
                 M_Item_Glow(11, !crl_automap_grid ? GLOW_DARKRED :
                                  crl_automap_blocks ? GLOW_GREEN : GLOW_DARKRED));
}

static void M_CRL_Automap_Colors (int choice)
{
    crl_automap_scheme ^= 1;
}

static void M_CRL_Automap_Blink (int choice)
{
    crl_automap_blink ^= 1;
}

static void M_CRL_Automap_Rotate (int choice)
{
    crl_automap_rotate ^= 1;
}

static void M_CRL_Automap_Overlay (int choice)
{
    crl_automap_overlay ^= 1;
}

static void M_CRL_Automap_Shading (int choice)
{
    crl_automap_shading = M_INT_Slider(crl_automap_shading, 0, 12, choice, true);
}

static void M_CRL_Automap_Pan (int choice)
{
    crl_automap_mouse_pan ^= 1;
}

static void M_CRL_Automap_Secrets (int choice)
{
   crl_automap_secrets = M_INT_Slider(crl_automap_secrets, 0, 2, choice, false);
}

static void M_CRL_Automap_SndProp (int choice)
{
    crl_automap_sndprop ^= 1;
}

static void M_CRL_Automap_BBox (int choice)
{
    crl_automap_bbox ^= 1;
}

static void M_CRL_Automap_GridTrans (int choice)
{
    crl_automap_gridtrans ^= 1;
    AM_initGridDrawFunc();
}

static void M_CRL_Automap_Blockmap (int choice)
{
    crl_automap_blocks ^= 1;
}

// -----------------------------------------------------------------------------
// Gameplay features
// -----------------------------------------------------------------------------

static menuitem_t CRLMenu_Gameplay[]=
{
    { M_MUL2, "DEFAULT SKILL LEVEL",      M_CRL_DefaulSkill,      'd' },
    { M_MUL2, "PISTOL START GAME MODE",   M_CRL_PistolStart,      'p' },
    { M_MUL2, "COLORED STATUS BAR",       M_CRL_ColoredSTBar,     'c' },
    { M_MUL2, "REPORT REVEALED SECRETS",  M_CRL_RevealedSecrets,  'r' },
    { M_MUL2, "RESTORE MONSTER TARGETS",  M_CRL_RestoreTargets,   'r' },
    { M_MUL2, "ON DEATH ACTION",          M_CRL_OnDeathAction,    'o' },
    { M_SKIP, "", 0, '\0'},
    { M_MUL2, "SHOW DEMO TIMER",          M_CRL_DemoTimer,        's' },
    { M_MUL1, "TIMER DIRECTION",          M_CRL_TimerDirection,   't' },
    { M_MUL2, "SHOW PROGRESS BAR",        M_CRL_ProgressBar,      's' },
    { M_MUL2, "PLAY INTERNAL DEMOS",      M_CRL_InternalDemos,    'p' },
};

static menu_t CRLDef_Gameplay =
{
    ITEMCOUNT(CRLMenu_Gameplay),
    &CRLDef_Main,
    CRLMenu_Gameplay,
    M_DrawCRL_Gameplay,
    CRL_MENU_LEFTOFFSET_BIG, CRL_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_ChooseCRL_Gameplay (int choice)
{
    M_SetupNextMenu (&CRLDef_Gameplay);
}

static void M_DrawCRL_Gameplay (void)
{
    char str[32];

    M_WriteTextCentered(7, "GAMEPLAY FEATURES", cr[CR_YELLOW]);

    // Default skill level
    M_snprintf(str, sizeof(str), "%s", DefSkillName[crl_default_skill]);
    M_WriteText (M_ItemRightAlign(str), 16, str, 
                 M_Item_Glow(0, DefSkillColor(crl_default_skill)));

    // Pistol start game mode
    sprintf(str, crl_pistol_start ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 25, str,
                 M_Item_Glow(1, crl_pistol_start ? GLOW_GREEN : GLOW_DARKRED));

    // Colored status bar
    sprintf(str, crl_colored_stbar ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 34, str,
                 M_Item_Glow(2, crl_colored_stbar ? GLOW_GREEN : GLOW_DARKRED));

    // Report revealed secrets
    sprintf(str, crl_revealed_secrets == 1 ? "TOP" :
                 crl_revealed_secrets == 2 ? "CENTERED" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 43, str,
                 M_Item_Glow(3, crl_revealed_secrets ? GLOW_GREEN : GLOW_DARKRED));

    // Restore monster target from savegames
    sprintf(str, crl_restore_targets ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 52, str,
                 M_Item_Glow(4, crl_restore_targets ? GLOW_GREEN : GLOW_DARKRED));

    // On death action
    sprintf(str, crl_death_use_action == 1 ? "LAST SAVE" :
                 crl_death_use_action == 2 ? "NOTHING" : "DEFAULT");
    M_WriteText (M_ItemRightAlign(str), 61, str,
                 M_Item_Glow(5, crl_death_use_action ? GLOW_GREEN : GLOW_DARKRED));

    M_WriteTextCentered(70, "DEMOS", cr[CR_YELLOW]);

    // Demo timer
    sprintf(str, crl_demo_timer == 1 ? "PLAYBACK" : 
                 crl_demo_timer == 2 ? "RECORDING" : 
                 crl_demo_timer == 3 ? "ALWAYS" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 79, str,
                 M_Item_Glow(7, crl_demo_timer ? GLOW_GREEN : GLOW_DARKRED));

    // Timer direction
    sprintf(str, crl_demo_timerdir ? "BACKWARD" : "FORWARD");
    M_WriteText (M_ItemRightAlign(str), 88, str,
                 M_Item_Glow(8, crl_demo_timer ? GLOW_GREEN : GLOW_DARKRED));

    // Progress bar
    sprintf(str, crl_demo_bar ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 97, str,
                 M_Item_Glow(9, crl_demo_bar ? GLOW_GREEN : GLOW_DARKRED));

    // Print informatime message if extended HUD is off.
    if (itemOn > 6 && itemOn < 10 && !crl_extended_hud)
    {
        M_WriteTextCentered(160, "HIDDEN WHILE EXTENDED HUD IS OFF", cr[CR_GRAY]);
    }

    // Play internal demos
    sprintf(str, crl_internal_demos ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 106, str,
                 M_Item_Glow(10, crl_internal_demos ? GLOW_DARKRED : GLOW_GREEN));
}

static void M_CRL_DefaulSkill (int choice)
{
    crl_default_skill = M_INT_Slider(crl_default_skill, 0, 4, choice, false);
    // [JN] Set new skill in skill level menu.
    NewDef.lastOn = crl_default_skill;
}

static void M_CRL_PistolStart (int choice)
{
    crl_pistol_start ^= 1;
}

static void M_CRL_ColoredSTBar (int choice)
{
    crl_colored_stbar ^= 1;
}

static void M_CRL_RevealedSecrets (int choice)
{
    crl_revealed_secrets = M_INT_Slider(crl_revealed_secrets, 0, 2, choice, false);
}

static void M_CRL_RestoreTargets (int choice)
{
    crl_restore_targets ^= 1;
}

static void M_CRL_OnDeathAction (int choice)
{
    crl_death_use_action = M_INT_Slider(crl_death_use_action, 0, 2, choice, false);
}

static void M_CRL_DemoTimer (int choice)
{
    crl_demo_timer = M_INT_Slider(crl_demo_timer, 0, 3, choice, false);
}

static void M_CRL_TimerDirection (int choice)
{
    crl_demo_timerdir ^= 1;
}

static void M_CRL_ProgressBar (int choice)
{
    crl_demo_bar ^= 1;

    // [JN] Redraw status bar to possibly 
    // clean up remainings of progress bar.
    st_fullupdate = true;
}

static void M_CRL_InternalDemos (int choice)
{
    crl_internal_demos ^= 1;
}

// -----------------------------------------------------------------------------
// Miscellaneous features
// -----------------------------------------------------------------------------

static menuitem_t CRLMenu_Misc_1[]=
{
    { M_MUL1, "INVULNERABILITY EFFECT",    M_CRL_Invul,         'i' },
    { M_MUL2, "PALETTE FLASH EFFECTS",     M_CRL_PalFlash,      'p' },
    { M_MUL1, "MOVEMENT BOBBING",          M_CRL_MoveBob,       'm' },
    { M_MUL1, "WEAPON BOBBING",            M_CRL_WeaponBob,     'w' },
    { M_MUL2, "COLORBLIND FILTER",         M_CRL_Colorblind,    'c' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "AUTOLOAD WAD FILES",        M_CRL_AutoloadWAD,   'a' },
    { M_MUL2, "AUTOLOAD DEH FILES",        M_CRL_AutoloadDEH,   'a' },
    { M_MUL2, "ORGANIZE SAVE FILES",       M_CRL_OrganizeSaves, 'o' },
    { M_MUL2, "ORGANIZE SCREENSHOTS",      M_CRL_OrganizeShots, 'o' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL1, "ALLOW MOUSE CONTROL",       M_CRL_MenuMouse,     'a' },
    { M_MUL2, "HIGHLIGHTING EFFECT",       M_CRL_Hightlight,    'h' },
    { M_MUL1, "ESC KEY BEHAVIOUR",         M_CRL_MenuEscKey,    'e' },
    { M_MUL1, "QUIT CONFIRMATION",         M_CRL_ConfirmQuit,   'q' },
    { M_MUL1, "CAP FRAMERATE IN THE MENU", M_CRL_MenuCapFps,    'c' },
    { M_MUL2, "", /* < SCROLL PAGES >*/    M_ScrollMisc,        's' },
};

static menu_t CRLDef_Misc_1 =
{
    ITEMCOUNT(CRLMenu_Misc_1),
    &CRLDef_Main,
    CRLMenu_Misc_1,
    M_DrawCRL_Misc_1,
    CRL_MENU_LEFTOFFSET_BIG, CRL_MENU_TOPOFFSET,
    0,
    true, false, true,
};

static void M_DrawCRL_Misc_1 (void)
{
    char str[32];
    const char *bobpercent[] = {
        "OFF","5%","10%","15%","20%","25%","30%","35%","40%","45%","50%",
        "55%","60%","65%","70%","75%","80%","85%","90%","95%","100%"
    };
    const char *colorblind_name[] = {
        "NONE","PROTANOPIA","PROTANOMALY","DEUTERANOPIA","DEUTERANOMALY",
        "TRITANOPIA","TRITANOMALY","ACHROMATOPSIA","ACHROMATOMALY"
    };

    Misc_Cur = 0;

    M_WriteTextCentered(7, "ACCESSIBILITY", cr[CR_YELLOW]);

    // Invulnerability effect
    sprintf(str, crl_a11y_invul ? "GRAYSCALE" : "DEFAULT");
    M_WriteText (M_ItemRightAlign(str), 16, str,
                 M_Item_Glow(0, crl_a11y_invul ? GLOW_GREEN : GLOW_DARKRED));

    // Palette flash effects
    sprintf(str, crl_a11y_pal_flash == 1 ? "HALVED" :
                 crl_a11y_pal_flash == 2 ? "QUARTERED" :
                 crl_a11y_pal_flash == 3 ? "OFF" : "DEFAULT");
    M_WriteText (M_ItemRightAlign(str), 25, str,
                 M_Item_Glow(1, crl_a11y_pal_flash == 1 ? GLOW_YELLOW :
                                crl_a11y_pal_flash == 2 ? GLOW_ORANGE :
                                crl_a11y_pal_flash == 3 ? GLOW_RED : GLOW_DARKRED));
                 
    // Movement bobbing
    sprintf(str, "%s", bobpercent[crl_a11y_move_bob]);
    M_WriteText (M_ItemRightAlign(str), 34, str,
                 M_Item_Glow(2, crl_a11y_move_bob == 20 ? GLOW_DARKRED :
                                crl_a11y_move_bob ==  0 ? GLOW_RED : GLOW_YELLOW));

    // Weapon bobbing
    sprintf(str, "%s", bobpercent[crl_a11y_weapon_bob]);
    M_WriteText (M_ItemRightAlign(str), 43, str,
                 M_Item_Glow(3, crl_a11y_weapon_bob == 20 ? GLOW_DARKRED :
                                crl_a11y_weapon_bob ==  0 ? GLOW_RED : GLOW_YELLOW));

    // Colorblind
    sprintf(str, "%s", colorblind_name[crl_colorblind]);
    M_WriteText (M_ItemRightAlign(str), 52, str,
                 M_Item_Glow(4, crl_colorblind ? GLOW_GREEN : GLOW_DARKRED));

    M_WriteTextCentered(61, "FILES AND FOLDERS", cr[CR_YELLOW]);

    // Autoload WAD files
    sprintf(str, crl_autoload_wad == 1 ? "IWAD ONLY" :
                 crl_autoload_wad == 2 ? "IWAD AND PWAD" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 70, str,
                 M_Item_Glow(6, crl_autoload_wad == 1 ? GLOW_YELLOW :
                                crl_autoload_wad == 2 ? GLOW_GREEN : GLOW_DARKRED));

    // Autoload WAD files
    sprintf(str, crl_autoload_deh == 1 ? "IWAD ONLY" :
                 crl_autoload_deh == 2 ? "IWAD AND PWAD" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 79, str,
                 M_Item_Glow(7, crl_autoload_deh == 1 ? GLOW_YELLOW :
                                crl_autoload_deh == 2 ? GLOW_GREEN : GLOW_DARKRED));

    // Organize save files
    sprintf(str, organize_savefiles ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 88, str,
                 M_Item_Glow(8, organize_savefiles ? GLOW_GREEN : GLOW_DARKRED));

    // Organize screenshots
    sprintf(str, organize_screenshots ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 97, str,
                 M_Item_Glow(9, organize_screenshots ? GLOW_GREEN : GLOW_DARKRED));

    M_WriteTextCentered(106, "MENU SETTINGS", cr[CR_YELLOW]);

    // Allow mouse control
    sprintf(str, crl_menu_mouse ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 115, str,
                 M_Item_Glow(11, crl_menu_mouse ? GLOW_GREEN : GLOW_DARKRED));

    // Highlighting effect
    sprintf(str, crl_menu_highlight == 1 ? "STATIC" :
                 crl_menu_highlight == 2 ? "ANIMATED" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 124, str,
                 M_Item_Glow(12, crl_menu_highlight == 1 ? GLOW_YELLOW :
                                 crl_menu_highlight == 2 ? GLOW_GREEN : GLOW_DARKRED));

    // ESC key behaviour
    sprintf(str, crl_menu_esc_key ? "GO BACK" : "CLOSE MENU" );
    M_WriteText (M_ItemRightAlign(str), 133, str,
                 M_Item_Glow(13, crl_menu_esc_key ? GLOW_GREEN : GLOW_DARKRED));

    // Quit confirmation
    sprintf(str, crl_confirm_quit ? "ON" : "OFF" );
    M_WriteText (M_ItemRightAlign(str), 142, str,
                 M_Item_Glow(14, crl_confirm_quit ? GLOW_DARKRED : GLOW_GREEN));

    // Cap framerate in the menu
    sprintf(str, crl_menu_cap_fps ? "ON" : "OFF" );
    M_WriteText (M_ItemRightAlign(str), 151, str,
                 M_Item_Glow(15, crl_menu_cap_fps ? GLOW_GREEN : GLOW_DARKRED));

    // < Scroll pages >
    M_DrawScrollPages(CRL_MENU_LEFTOFFSET_BIG, 160, 16, "1/2");

    // [PN] Added explanations for colorblind filters
    if (itemOn == 4 && crl_colorblind)
    {
        const char *colorblind_hint[] = {
            "","RED-BLIND","RED-WEAK","GREEN-BLIND","GREEN-WEAK",
            "BLUE-BLIND","BLUE-WEAK","MONOCHROMACY","BLUE CONE MONOCHROMACY"
        };

        M_WriteTextCentered(169, colorblind_hint[crl_colorblind], cr[CR_WHITE]);
    }
    // [PN] Added explanations for files and folders variables
    if (itemOn == 6 || itemOn == 7)
    {
        const char *off = "AUTOLOAD IS DISABLED";
        const char *first_line = "AUTOLOAD AND FOLDER CREATION";
        const char *second_line1 = "ONLY ALLOWED FOR IWAD FILES";
        const char *second_line2 = "ALLOWED FOR BOTH IWAD AND PWAD FILES";
        const int   autoload_option = (itemOn == 6) ? crl_autoload_wad : crl_autoload_deh;

        switch (autoload_option)
        {
            case 1:
                M_WriteTextCentered(169, first_line, cr[CR_GRAY]);
                M_WriteTextCentered(178, second_line1, cr[CR_GRAY]);
                break;

            case 2:
                M_WriteTextCentered(169, first_line, cr[CR_GRAY]);
                M_WriteTextCentered(178, second_line2, cr[CR_GRAY]);
                break;

            default:
                M_WriteTextCentered(169, off, cr[CR_GRAY]);
                break;            
        }
    }
    else
    if (itemOn == 8 || itemOn == 9)
    {
        const boolean shots = (itemOn == 9);
        const char *const what = shots ? "SCREENSHOTS" : "SAVE FILES";
        char first_line[48];
        char second_line[48];

        if (shots ? organize_screenshots : organize_savefiles)
        {
            M_snprintf(first_line, sizeof(first_line), "%s GO TO A FOLDER NAMED AFTER", what);
            M_StringCopy(second_line, "THE WAD THE MAPS LOAD FROM", sizeof(second_line));
        }
        else
        {
            M_snprintf(first_line, sizeof(first_line), "%s SHARE ONE FOLDER", what);
            M_snprintf(second_line, sizeof(second_line), "TURN ON TO SORT %s BY WAD", what);
        }

        M_WriteTextCentered(169, first_line, cr[CR_GRAY]);
        M_WriteTextCentered(178, second_line, cr[CR_GRAY]);
    }
}

static void M_CRL_Invul (int choice)
{
    crl_a11y_invul ^= 1;
}

static void M_CRL_PalFlash (int choice)
{
    crl_a11y_pal_flash = M_INT_Slider(crl_a11y_pal_flash, 0, 3, choice, false);
    CRL_ReloadPalette();
}

static void M_CRL_MoveBob (int choice)
{
    crl_a11y_move_bob = M_INT_Slider(crl_a11y_move_bob, 0, 20, choice, true);
}

static void M_CRL_WeaponBob (int choice)
{
    crl_a11y_weapon_bob = M_INT_Slider(crl_a11y_weapon_bob, 0, 20, choice, true);
}

static void M_CRL_Colorblind (int choice)
{
    crl_colorblind = M_INT_Slider(crl_colorblind, 0, 8, choice, false);
    I_SetPalette ((byte *)W_CacheLumpName(DEH_String("PLAYPAL"), PU_CACHE) + st_palette * 768);
}

static void M_CRL_AutoloadWAD (int choice)
{
    crl_autoload_wad = M_INT_Slider(crl_autoload_wad, 0, 2, choice, false);
}

static void M_CRL_AutoloadDEH (int choice)
{
    crl_autoload_deh = M_INT_Slider(crl_autoload_deh, 0, 2, choice, false);
}

static void M_CRL_OrganizeSaves (int choice)
{
    organize_savefiles ^= 1;
    D_SetSavegameDirectory();
}

static void M_CRL_OrganizeShots (int choice)
{
    organize_screenshots ^= 1;
    D_SetScreenshotDirectory();
}

static void M_CRL_MenuMouse (int choice)
{
    crl_menu_mouse ^= 1;

    if (crl_menu_mouse)
    {
        // [PN] Show the cursor and hand the menu over to the mouse.
        // Position is unknown until the first motion, so keep the
        // current item highlighted instead of dropping it to -1.
        menu_mouse_x = menu_mouse_y = -1;

        if (itemOn == -1)
        {
            itemOn = currentMenu->lastOn;
        }

        menu_mouse_allow_click = false;
        I_ResetCursorPosition();
    }
    else
    {
        // [PN] Hide the cursor and stop the mouse from driving the menu.
        // Clear both states, otherwise the selection stays stuck
        // wherever the cursor happened to be.
        menu_mouse_allow = false;
        menu_mouse_allow_click = false;
    }
}

static void M_CRL_Hightlight (int choice)
{
    crl_menu_highlight = M_INT_Slider(crl_menu_highlight, 0, 2, choice, false);
}

static void M_CRL_MenuEscKey (int choice)
{
    crl_menu_esc_key ^= 1;
}

static void M_CRL_ConfirmQuit (int choice)
{
    crl_confirm_quit ^= 1;
}

static void M_CRL_MenuCapFps (int choice)
{
    crl_menu_cap_fps ^= 1;
}

static menuitem_t CRLMenu_Misc_2[]=
{
    { M_MUL1, "ENABLE REWIND",             M_CRL_Misc_RewindEnable,   'e' },
    { M_INPT, "REWIND INTERWAL (S)",       M_CRL_Misc_RewindInterwal, 'r', &M_CRL_Misc_RewindInterwal_Input },
    { M_INPT, "REWIND DEPTH (KEY FRAMES)", M_CRL_Misc_RewindDepth,    'r', &M_CRL_Misc_RewindDepth_Input },
    { M_INPT, "REWIND TIMEOUT (MS)",       M_CRL_Misc_RewindTimeout,  'r', &M_CRL_Misc_RewindTimeout_Input },
    { M_SKIP, "", 0, '\0' },
    { M_MUL1, "SCREENSHOT FORMAT",         M_CRL_Misc_ShotFormat,     's' },
    { M_INPT, "", /* Dynamic string */     M_CRL_Misc_ShotSetup,      's', &M_CRL_Misc_ShotSetup_PNG_Input },
    { M_SKIP, "", 0, '\0' },
#if defined(_WIN32) && !defined(_WIN32_WCE)
    { M_MUL1, "SHOW LAUNCHER AT STARTUP",  M_CRL_Misc_Launcher,       's' },
#else
    { M_SKIP, "", 0, '\0' },
#endif
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL2, "", /* < SCROLL PAGES >*/     M_ScrollMisc,             's' },
};

static menu_t CRLDef_Misc_2 =
{
    ITEMCOUNT(CRLMenu_Misc_2),
    &CRLDef_Main,
    CRLMenu_Misc_2,
    M_DrawCRL_Misc_2,
    CRL_MENU_LEFTOFFSET_BIG, CRL_MENU_TOPOFFSET,
    0,
    true, false, true,
};

// [PN] The setup item edits PNG compression or JPEG quality, depending on
// the current screenshot format, so its input description is swapped.
static void M_CRL_Misc_ShotSetup_SyncInput (void)
{
    const menu_input_t *const input = !strcmp(screenshots_format, "png")
        ? &M_CRL_Misc_ShotSetup_PNG_Input
        : &M_CRL_Misc_ShotSetup_JPG_Input;

    for (int i = 0 ; i < ITEMCOUNT(CRLMenu_Misc_2) ; i++)
    {
        if (CRLMenu_Misc_2[i].routine == M_CRL_Misc_ShotSetup)
        {
            CRLMenu_Misc_2[i].input = input;
            break;
        }
    }
}

static void M_DrawCRL_Misc_2 (void)
{
    char str[32];

    Misc_Cur = 1;

    M_WriteTextCentered(7, "REWIND", cr[CR_YELLOW]);

    // Enable rewind
    sprintf(str, crl_rewind_enable ? "ON" : "OFF" );
    M_WriteText (M_ItemRightAlign(str), 16, str,
                 M_Item_Glow(0, crl_rewind_enable ? GLOW_GREEN : GLOW_DARKRED));


    // Rewind interwal (s)
    sprintf(str, "%d", crl_rewind_interval);
    M_DrawNumericItem (1, 25, str,
                 M_Item_Glow(1, !crl_rewind_enable ? GLOW_DARKRED :
                                 crl_rewind_interval == 600 ? GLOW_YELLOW : GLOW_GREEN));

    // Rewind depth (key frames)
    sprintf(str, "%d", crl_rewind_depth);
    M_DrawNumericItem (2, 34, str,
                 M_Item_Glow(2, !crl_rewind_enable ? GLOW_DARKRED :
                                 crl_rewind_depth == 600 ? GLOW_YELLOW : GLOW_GREEN));

    // Rewind timeout (ms)
    sprintf(str, crl_rewind_timeout == 0 ? "NO LIMIT" : "%d", crl_rewind_timeout);
    M_DrawNumericItem (3, 43, str,
                 M_Item_Glow(3, !crl_rewind_enable ? GLOW_DARKRED :
                                 crl_rewind_timeout == 25 ? GLOW_YELLOW : GLOW_GREEN));

    M_WriteTextCentered(52, "SCREENSHOTS", cr[CR_YELLOW]);

    // Screenshot format
    sprintf(str, !strcmp(screenshots_format, "png") ? "PNG" : "JPEG");
    M_WriteText (M_ItemRightAlign(str), 61, str, M_Item_Glow(5, GLOW_GREEN));

    // Dynamic string: compression level for PNG, quality for JPG
    const char *const label = !strcmp(screenshots_format, "png") ? "COMPRESSION LEVEL" : "QUALITY LEVEL";
    int value = !strcmp(screenshots_format, "png") ? screenshots_png_compression : screenshots_jpg_quality;

    M_WriteText (CRL_MENU_LEFTOFFSET_BIG, 70, label, M_Item_Glow(6, GLOW_UNCOLORED));

    M_snprintf(str, 4, "%d", value);
    M_DrawNumericItem (6, 70, str, M_Item_Glow(6, GLOW_GREEN));

    // Dynamic hints for screenshot settings.
    if (itemOn == 5)
    {
        M_WriteTextCentered(97,  "\"PNG\" PROVIDES LOSSLESS QUALITY,", cr[CR_GRAY]);
        M_WriteTextCentered(106, "\"JPEG\" OFFERS FASTER SAVING",      cr[CR_GRAY]);
    }
    if (itemOn == 6)
    {
        if (!strcmp(screenshots_format, "png"))
        {
            M_WriteTextCentered(97,  "HIGHER = SLOWER SAVE, SMALLER FILE", cr[CR_GRAY]);
            M_WriteTextCentered(106, "LOWER = FASTER SAVE, LARGER FILE",   cr[CR_GRAY]);
            M_WriteTextCentered(115, "DEFAULT LEVEL IS 6",                 cr[CR_GRAY]);
        }
        else
        {
            M_WriteTextCentered(97,  "HIGHER = BETTER QUALITY, LARGER FILE", cr[CR_GRAY]);
            M_WriteTextCentered(106, "LOWER = WORSE QUALITY, SMALLER FILE",  cr[CR_GRAY]);
            M_WriteTextCentered(115, "DEFAULT LEVEL IS 90",                  cr[CR_GRAY]);
        }
    }

#if defined(_WIN32) && !defined(_WIN32_WCE)
    M_WriteTextCentered(79, "LAUNCHER", cr[CR_YELLOW]);

    // Show launcher at startup
    sprintf(str, show_startup_launcher ? "ON" : "OFF" );
    M_WriteText (M_ItemRightAlign(str), 88, str,
                 M_Item_Glow(8, show_startup_launcher ? GLOW_GREEN : GLOW_DARKRED));
#endif

    // < Scroll pages >
    M_DrawScrollPages(CRL_MENU_LEFTOFFSET_BIG, 160, 16, "2/2");
}

static void M_CRL_Misc_RewindEnable (int choice)
{
    crl_rewind_enable ^= 1;

    // Clear key frames after disabling.
    if (!crl_rewind_enable)
    {
        G_ResetRewind(true);
    }
}

static void M_CRL_Misc_RewindInterwal (int choice)
{
    crl_rewind_interval = M_INT_Slider(crl_rewind_interval, 1, 600, choice, false);
}

static void M_CRL_Misc_RewindDepth (int choice)
{
    crl_rewind_depth = M_INT_Slider(crl_rewind_depth, 10, 600, choice, false);
}

static void M_CRL_Misc_RewindTimeout (int choice)
{
    crl_rewind_timeout = M_INT_Slider(crl_rewind_timeout, 0, 25, choice, false);
}

static void M_CRL_Misc_ShotFormat (int choice)
{
    screenshots_format = strcmp(screenshots_format, "png") ? "png" : "jpg";
    M_CRL_Misc_ShotSetup_SyncInput();
}

static void M_CRL_Misc_ShotSetup (int choice)
{
    if (!strcmp(screenshots_format, "png"))
    {
        screenshots_png_compression = M_INT_Slider(screenshots_png_compression, 0, 10, choice, false);
    }
    else
    {
        screenshots_jpg_quality = M_INT_Slider(screenshots_jpg_quality, 1, 100, choice, false);
    }
}

#if defined(_WIN32) && !defined(_WIN32_WCE)
static void M_CRL_Misc_Launcher (int choice)
{
    show_startup_launcher ^= 1;
}
#endif

static void M_ScrollMisc (int choice)
{
         if (currentMenu == &CRLDef_Misc_1) { M_SetupNextMenu(&CRLDef_Misc_2); }
    else if (currentMenu == &CRLDef_Misc_2) { M_SetupNextMenu(&CRLDef_Misc_1); }

    itemOn = 16;
}

// -----------------------------------------------------------------------------
// Static engine limits
// -----------------------------------------------------------------------------

static menuitem_t CRLMenu_Limits[]=
{
    { M_MUL1, "UNKNOWN LINE SPECIALS",  M_CRL_UnknownLineWarning, 'u' },
    { M_MUL1, "SAVE GAME SIZE LIMIT",   M_CRL_SaveSizeWarning,    's' },
    { M_MUL1, "- PRINT SAVE GAME SIZE", M_CRL_SaveSizePrint,      'p' },
    { M_SKIP, "", 0, '\0' },
    { M_MUL1, "RENDER LIMITS LEVEL",   M_CRL_Limits,             'r' },
};

static menu_t CRLDef_Limits =
{
    ITEMCOUNT(CRLMenu_Limits),
    &CRLDef_Main,
    CRLMenu_Limits,
    M_DrawCRL_Limits,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    0,
    true, false, false,
};

static void M_ChooseCRL_Limits (int choice)
{
    M_SetupNextMenu (&CRLDef_Limits);
}

static void M_DrawCRL_Limits (void)
{
    char str[32];

    M_WriteTextCentered(7, "WARNINGS", cr[CR_YELLOW]);

    // Unknown line specials
    sprintf(str, crl_unknown_linedefs ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 16, str,
                 M_Item_Glow(0, crl_unknown_linedefs ? GLOW_GREEN : GLOW_DARKRED));

    // Save game size limit
    sprintf(str, vanilla_savegame_limit ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 25, str,
                 M_Item_Glow(1, vanilla_savegame_limit ? GLOW_GREEN : GLOW_DARKRED));

    // - Print save game size
    sprintf(str, !vanilla_savegame_limit ? "N/A" :
                  vanilla_savegame_print_size  ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 34, str,
                 M_Item_Glow(2, !vanilla_savegame_limit ? GLOW_DARKRED :
                                 vanilla_savegame_print_size ? GLOW_GREEN : GLOW_DARKRED));

    M_WriteTextCentered(43, "ENGINE LIMITS", cr[CR_YELLOW]);

    // Level of the limits
    sprintf(str, crl_vanilla_limits ? "VANILLA" : "DOOM-PLUS");
    M_WriteText (M_ItemRightAlign(str), 52, str,
                 M_Item_Glow(3, crl_vanilla_limits ? GLOW_RED : GLOW_GREEN));

    M_WriteText (CRL_MENU_LEFTOFFSET_SML+16,  61, "MAXVISPLANES",  cr[CR_GRAY]);
    M_WriteText (CRL_MENU_LEFTOFFSET_SML+16,  70, "MAXDRAWSEGS",   cr[CR_GRAY]);
    M_WriteText (CRL_MENU_LEFTOFFSET_SML+16,  79, "MAXVISSPRITES", cr[CR_GRAY]);
    M_WriteText (CRL_MENU_LEFTOFFSET_SML+16,  88, "MAXOPENINGS",   cr[CR_GRAY]);
    M_WriteText (CRL_MENU_LEFTOFFSET_SML+16,  97, "MAXPLATS",      cr[CR_GRAY]);
    M_WriteText (CRL_MENU_LEFTOFFSET_SML+16, 106, "MAXLINEANIMS",  cr[CR_GRAY]);

    if (crl_vanilla_limits)
    {
        M_WriteText (CRL_MENU_RIGHTOFFSET_SML-16 - M_StringWidth("128"),    61,   "128", cr[CR_RED]);
        M_WriteText (CRL_MENU_RIGHTOFFSET_SML-16 - M_StringWidth("256"),    70,   "256", cr[CR_RED]);
        M_WriteText (CRL_MENU_RIGHTOFFSET_SML-16 - M_StringWidth("128"),    79,   "128", cr[CR_RED]);
        M_WriteText (CRL_MENU_RIGHTOFFSET_SML-16 - M_StringWidth("20480"),  88, "20480", cr[CR_RED]);
        M_WriteText (CRL_MENU_RIGHTOFFSET_SML-16 - M_StringWidth("30"),     97,    "30", cr[CR_RED]);
        M_WriteText (CRL_MENU_RIGHTOFFSET_SML-16 - M_StringWidth("64"),    106,    "64", cr[CR_RED]);
    }
    else
    {
        M_WriteText (CRL_MENU_RIGHTOFFSET_SML-16 - M_StringWidth("1024"),   61,  "1024", cr[CR_GREEN]);
        M_WriteText (CRL_MENU_RIGHTOFFSET_SML-16 - M_StringWidth("2048"),   70,  "2048", cr[CR_GREEN]);
        M_WriteText (CRL_MENU_RIGHTOFFSET_SML-16 - M_StringWidth("1024"),   79,  "1024", cr[CR_GREEN]);
        M_WriteText (CRL_MENU_RIGHTOFFSET_SML-16 - M_StringWidth("65536"),  88, "65536", cr[CR_GREEN]);
        M_WriteText (CRL_MENU_RIGHTOFFSET_SML-16 - M_StringWidth("7680"),   97,  "7680", cr[CR_GREEN]);
        M_WriteText (CRL_MENU_RIGHTOFFSET_SML-16 - M_StringWidth("16384"), 106, "16384", cr[CR_GREEN]);
    }
}

static void M_CRL_UnknownLineWarning (int choice)
{
    crl_unknown_linedefs ^= 1;
}

static void M_CRL_SaveSizeWarning (int choice)
{
    vanilla_savegame_limit ^= 1;
}

static void M_CRL_SaveSizePrint (int choice)
{
    if (!vanilla_savegame_limit)
        return;

    vanilla_savegame_print_size ^= 1;
}

static void M_CRL_Limits (int choice)
{
    crl_vanilla_limits ^= 1;

    // [JN] CRL - re-define static engine limits.
    CRL_SetStaticLimits("DOOM+");
}

// -----------------------------------------------------------------------------
// CRL Control Panel 1
// -----------------------------------------------------------------------------

static menuitem_t CRLMenu_Panel_1[]=
{
    { M_SKIP, "", /* SPRITES:   */       0,               '\0' },
    { M_SKIP, "", /* SOLIDSEGS: */       0,               '\0' },
    { M_MUL1, "MOVE TO MAX",             M_CRL_MoveToSSG,  'm' },
    { M_MUL1, "CLEAR MAX",               M_CRL_ClearSSG,   'c' },
    { M_SKIP, "", /* SEGMENTS:  */       0,               '\0' },
    { M_MUL1, "MOVE TO MAX",             M_CRL_MoveToSEG,  'm' },
    { M_MUL1, "CLEAR MAX",               M_CRL_ClearSEG,   'c' },
    { M_SKIP, "", /* OPENINGS:  */       0,               '\0' },
    { M_MUL1, "MOVE TO MAX",             M_CRL_MoveToOPN,  'm' },
    { M_MUL1, "CLEAR MAX",               M_CRL_ClearOPN,   'c' },
    { M_SKIP, "", /* VISPLANES: */       0,               '\0' },
    { M_MUL1, "MOVE TO MAX",             M_CRL_MoveToPLN,  'm' },
    { M_MUL1, "CLEAR MAX",               M_CRL_ClearPLN,   'c' },
    { M_SKIP, "", /* VISPLANES: */       0,               '\0' },
    { M_MUL1, "CLEAR ALL MAX VALUES",    M_CRL_ClearALL,   'c' },
    { M_MUL2, "", /* < SCROLL PAGES > */ M_ScrollPanel,    's' },
};

static menu_t CRLDef_Panel_1 =
{
    ITEMCOUNT(CRLMenu_Panel_1),
    &CRLDef_Main,
    CRLMenu_Panel_1,
    M_DrawCRL_Panel_1,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    15,
    true, false, true,
};

static void M_DrawCRL_Panel_1 (void)
{
    // [JN] Indent to the left of the menu items' text, because of the "*" marker.
    const int x = CRL_MENU_LEFTOFFSET - M_StringWidth("* ");

    Panel_Cur = 0;

    M_WriteTextCentered(7, "RENDER LIMITS", cr[CR_YELLOW]);

    byte *const flash_gray = (gametic & 8) ? cr[CR_GRAY] : cr[CR_LIGHTGRAY];
    byte *const flash_red  = (gametic & 8) ? cr[CR_RED]  : cr[CR_YELLOW];

    // Sprites
    {
        char spr[32];
        const int x2 = M_StringWidth("SPRITES: ");

        CRL_CounterValue_SPR(spr, sizeof(spr));

        M_WriteText(x, 16, "SPRITES: ", CRL_StatColor_Str(CRLData.numsprites, CRL_MaxVisSprites));
        M_WriteText(x + x2, 16, spr, CRL_StatColor_Val(CRLData.numsprites, CRL_MaxVisSprites));
    }

    // [PN] Solidsegs, Segments, Openings, Planes
    const struct
    {
        const char *const label;
        int y;
        int current;
        int limit;
        int max_count;
        void (*get_counter)(char*, size_t, char*, size_t);
    } items[] = {
        { "SOLIDSEGS: ", 25,  CRLData.numsolidsegs,    CRL_MAX_SOLIDSEGS, CRL_MAX_ssg.count, CRL_CounterValue_SSG },
        { "SEGMENTS: ",  52,  CRLData.numsegs,         CRL_MaxDrawSegs,   CRL_MAX_seg.count, CRL_CounterValue_SEG },
        { "OPENINGS: ",  79,  CRLData.numopenings,     CRL_MaxOpenings,   CRL_MAX_opn.count, CRL_CounterValue_OPN },
        { "PLANES: ",    106, CRL_GetTotalVisPlanes(), CRL_MaxVisPlanes,  CRL_MAX_pln.count, CRL_CounterValue_PLN }
    };

    for (size_t i = 0; i < sizeof(items) / sizeof(items[0]); i++)
    {
        char val_str[32];
        char max_str[32];
        const int x2 = M_StringWidth(items[i].label);
        const int is_overflow = items[i].current >= items[i].limit;

        items[i].get_counter(val_str, sizeof(val_str), max_str, sizeof(max_str));

        byte *const label_color = is_overflow ? flash_gray : cr[CR_GRAY];
        byte *const val_color   = is_overflow ? flash_red : cr[CR_GREEN];
        byte *const max_color   = is_overflow ? flash_red :
                                 (items[i].max_count >= items[i].limit ? CRL_Colorize_MAX(crl_widget_maxblink) : cr[CR_GREEN]);

        M_WriteText(x, items[i].y, items[i].label, label_color);
        M_WriteText(x + x2, items[i].y, val_str, val_color);

        const int val_width = M_StringWidth(val_str);
        M_WriteText(x + x2 + val_width, items[i].y, max_str, max_color);

        const int max_width = M_StringWidth(max_str);
        M_WriteText(x + x2 + val_width + max_width, items[i].y, ")", val_color);
    }

    // < Scroll pages >
    M_DrawScrollPages(CRL_MENU_LEFTOFFSET, 151, 15, "1/3");
}

static void M_CRL_MoveToSSG (int choice) { CRL_MoveTo_SSG_MAX(); }
static void M_CRL_ClearSSG (int choice)  { CRL_Clear_SSG_MAX();  CRL_Get_Render_MAX(&CRL_MAX_ssg); }
static void M_CRL_MoveToSEG (int choice) { CRL_MoveTo_SEG_MAX(); }
static void M_CRL_ClearSEG (int choice)  { CRL_Clear_SEG_MAX();  CRL_Get_Render_MAX(&CRL_MAX_seg); }
static void M_CRL_MoveToOPN (int choice) { CRL_MoveTo_OPN_MAX(); }
static void M_CRL_ClearOPN (int choice)  { CRL_Clear_OPN_MAX();  CRL_Get_Render_MAX(&CRL_MAX_opn); }
static void M_CRL_MoveToPLN (int choice) { CRL_MoveTo_PLN_MAX(); }
static void M_CRL_ClearPLN (int choice)  { CRL_Clear_PLN_MAX();  CRL_Get_Render_MAX(&CRL_MAX_pln); }

static void M_CRL_ClearALL (int choice)
{
    CRL_Clear_ALL_MAX();
    CRL_Get_Render_MAX(&CRL_MAX_ssg);
    CRL_Get_Render_MAX(&CRL_MAX_seg);
    CRL_Get_Render_MAX(&CRL_MAX_opn);
    CRL_Get_Render_MAX(&CRL_MAX_pln);
}

// -----------------------------------------------------------------------------
// CRL Control Panel 2
// -----------------------------------------------------------------------------

static menuitem_t CRLMenu_Panel_2[]=
{
    { M_MUL1, "SPECTATOR MODE",   M_CRL_Spectating,     's' },
    { M_MUL1, "SNEAKING MODE",    M_CRL_Sneaking,       's' },
    { M_MUL1, "- FILL HOM WITH",  M_CRL_Sneaking_Color, 'f' },
    { M_MUL1, "FREEZE MODE",      M_CRL_Freeze,         'f' },
    { M_MUL1, "BUDDHA MODE",      M_CRL_Buddha,         'f' },
    { M_MUL1, "NO TARGET MODE",   M_CRL_NoTarget,       'n' },
    { M_MUL1, "NO MOMENTUM MODE", M_CRL_NoMomentum,     'n' },
    { M_MUL1, "GAME SPEED",       M_CRL_GameSpeed,      'g' },
    { M_SKIP, "", 0, '\0'},
    { M_MUL2, "WALLS DRAWING",    M_CRL_SEG_Drawing,    'e' },
    { M_MUL2, "PLANES DRAWING",   M_CRL_PLN_Drawing,    'v' },
    { M_MUL2, "HOM EFFECT",       M_CRL_HOM_Drawing,    'h' },
    { M_SKIP, "", 0, '\0'},
    { M_SKIP, "", 0, '\0'},
    { M_SKIP, "", 0, '\0'},
    { M_MUL2, "", /* < SCROLL PAGES >*/    M_ScrollPanel,   's' },
};

static menu_t CRLDef_Panel_2 =
{
    ITEMCOUNT(CRLMenu_Panel_2),
    &CRLDef_Main,
    CRLMenu_Panel_2,
    M_DrawCRL_Panel_2,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    15,
    true, false, true,
};

static void M_DrawCRL_Panel_2 (void)
{
    char str[32];

    Panel_Cur = 1;

    M_WriteTextCentered(7, "GAME MODES", cr[CR_YELLOW]);

    // Spectating
    sprintf(str, crl_spectating ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 16, str,
                 M_Item_Glow(0, crl_spectating ? GLOW_GREEN : GLOW_DARKRED));

    // Sneaking
    sprintf(str, crl_sneaking ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 25, str,
                 M_Item_Glow(1, crl_sneaking ? GLOW_GREEN : GLOW_DARKRED));

    // - Fill HOM with
    sprintf(str, crl_sneaking_hom_effect == 1 ? "MULTICOLOR 1" :
                 crl_sneaking_hom_effect == 2 ? "MULTICOLOR 2" :
                 crl_sneaking_hom_effect == 3 ? "WHITE" :
                 crl_sneaking_hom_effect == 4 ? "GRAY" : "BLACK");
    M_WriteText (M_ItemRightAlign(str), 34, str,
                 M_Item_Glow(2, crl_sneaking_hom_effect ? GLOW_GREEN : GLOW_DARKRED));

    // Freeze
    sprintf(str, !singleplayer ? "N/A" :
            crl_freeze ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 43, str,
                 M_Item_Glow(3, !singleplayer ? GLOW_DARKRED :
                             crl_freeze ? GLOW_GREEN : GLOW_DARKRED));

    // Buddha
    sprintf(str, !singleplayer ? "N/A" :
            player->cheats & CF_BUDDHA ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 52, str,
                 M_Item_Glow(4, !singleplayer ? GLOW_DARKRED :
                             player->cheats & CF_BUDDHA ? GLOW_GREEN : GLOW_DARKRED));

    // No target
    sprintf(str, !singleplayer ? "N/A" :
            player->cheats & CF_NOTARGET ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 61, str,
                 M_Item_Glow(5, !singleplayer ? GLOW_DARKRED :
                             player->cheats & CF_NOTARGET ? GLOW_GREEN : GLOW_DARKRED));

    // No momentum
    sprintf(str, !singleplayer ? "N/A" :
            player->cheats & CF_NOMOMENTUM ? "ON" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 70, str,
                 M_Item_Glow(6, !singleplayer ? GLOW_DARKRED :
                             player->cheats & CF_NOMOMENTUM ? GLOW_GREEN : GLOW_DARKRED));

    // Game speed
    sprintf(str, netgame ? "N/A" : "%d%%", crl_game_speed);
    M_WriteText (M_ItemRightAlign(str), 79, str,
                 M_Item_Glow(7, netgame || crl_game_speed == 100 ? GLOW_DARKRED :
                             crl_game_speed < 100 ? GLOW_YELLOW : GLOW_GREEN));

    M_WriteTextCentered(88, "DRAWING MODES", cr[CR_YELLOW]);

    // Walls drawing
    sprintf(str, crl_seg_drawing == 1 ? "OUTLINE" :
                 crl_seg_drawing == 2 ? "FILL" : "NORMAL");
    M_WriteText (M_ItemRightAlign(str), 97, str,
                 M_Item_Glow(9, crl_seg_drawing ? GLOW_GREEN : GLOW_DARKRED));

    // Planes drawing
    sprintf(str, crl_pln_drawing == 1 ? "OUTLINE" :
                 crl_pln_drawing == 2 ? "FILL" : "NORMAL");
    M_WriteText (M_ItemRightAlign(str), 106, str,
                 M_Item_Glow(10, crl_pln_drawing ? GLOW_GREEN : GLOW_DARKRED));

    // HOM effect
    sprintf(str, crl_hom_effect == 1 ? "MULTICOLOR 1" :
                 crl_hom_effect == 2 ? "MULTICOLOR 2" :
                 crl_hom_effect == 3 ? "SHIMMER" : "OFF");
    M_WriteText (M_ItemRightAlign(str), 115, str,
                 M_Item_Glow(11, crl_hom_effect ? GLOW_GREEN : GLOW_DARKRED));

    // < Scroll pages >
    M_DrawScrollPages(CRL_MENU_LEFTOFFSET, 151, 15, "2/3");
}

static void M_CRL_Spectating (int choice)
{
    crl_spectating ^= 1;
}

static void M_CRL_Sneaking (int choice)
{
    // [PN] Sneaking is visual only, so it works in any game mode.
    crl_sneaking ^= 1;

    // [PN] Take a new capture of what has been seen so far.
    CRL_InvalidateSneak();
}

static void M_CRL_Sneaking_Color (int choice)
{
    crl_sneaking_hom_effect = M_INT_Slider(crl_sneaking_hom_effect, 0, 4, choice, false);
    CRL_InitHOMColors();
}

static void M_CRL_Freeze (int choice)
{
    if (!singleplayer)
    {
        return;
    }

    crl_freeze ^= 1;
}

static void M_CRL_Buddha (int choice)
{
    if (!singleplayer)
    {
        return;
    }

    player->cheats ^= CF_BUDDHA;
}

static void M_CRL_NoTarget (int choice)
{
    if (!singleplayer)
    {
        return;
    }

    player->cheats ^= CF_NOTARGET;
    P_ForgetPlayer(player);
}

static void M_CRL_NoMomentum (int choice)
{
    if (!singleplayer)
    {
        return;
    }

    player->cheats ^= CF_NOMOMENTUM;
}

static void M_CRL_GameSpeed (int choice)
{
    G_CRL_ChangeGameSpeed(choice == 0 ? -1 : 1, false);
}

static void M_CRL_SEG_Drawing (int choice)
{
    crl_seg_drawing = M_INT_Slider(crl_seg_drawing, 0, 2, choice, false);
}

static void M_CRL_PLN_Drawing (int choice)
{
    crl_pln_drawing = M_INT_Slider(crl_pln_drawing, 0, 2, choice, false);
}

static void M_CRL_HOM_Drawing (int choice)
{
    crl_hom_effect = M_INT_Slider(crl_hom_effect, 0, 3, choice, false);
    CRL_InitHOMColors();
}

// -----------------------------------------------------------------------------
// CRL Control Panel 3
// -----------------------------------------------------------------------------

static menuitem_t CRLMenu_Panel_3[]=
{
    { M_MUL1, "200% HEALTH",          M_CRL_HEALTH,    'h' },
    { M_MUL1, "200% ARMOR",           M_CRL_ARMOR,     'a' },
    { M_MUL2, "RESET HEALTH",         M_CRL_RESHEALTH, 'r' },
    { M_MUL2, "RESET ARMOR",          M_CRL_RESARMOR,  'r' },
    { M_SKIP, "", 0, '\0'},
    { M_MUL1, "INVULNERABILITY",      M_CRL_INVUL,     'i' },
    { M_MUL1, "BERSERK",              M_CRL_BERSERK,   'b' },
    { M_MUL1, "PARTIAL INVISIBILITY", M_CRL_INVIS,     'p' },
    { M_MUL1, "RADIATION SUIT",       M_CRL_RADSUIT,   'r' },
    { M_MUL1, "COMPUTER AREA MAP",    M_CRL_AUTOMAP,   'c' },
    { M_MUL1, "LIGHT AMPLIFICATION",  M_CRL_LIGHT,     'l' },
    { M_SKIP, "", 0, '\0'},
    { M_SKIP, "", 0, '\0'},
    { M_SKIP, "", 0, '\0'},
    { M_SKIP, "", 0, '\0'},
    { M_MUL2, "", /* < SCROLL PAGES >*/    M_ScrollPanel,   's' },
};

static menu_t CRLDef_Panel_3 =
{
    ITEMCOUNT(CRLMenu_Panel_3),
    &CRLDef_Main,
    CRLMenu_Panel_3,
    M_DrawCRL_Panel_3,
    CRL_MENU_LEFTOFFSET, CRL_MENU_TOPOFFSET,
    15,
    true, false, true,
};

static void M_DrawCRL_Panel_3 (void)
{
    char str[32];
    player_t *plr = &players[consoleplayer];

    Panel_Cur = 2;

    M_WriteTextCentered(7, "HEALTH AND ARMOR", cr[CR_YELLOW]);

    M_WriteTextCentered(52, "POWERUP SHORTCUTS", cr[CR_YELLOW]);

    // Invulnerability
    sprintf(str, plr->powers[pw_invulnerability] ? "REMOVE" : "GET");
    M_WriteText (M_ItemRightAlign(str), 61, str,
                 M_Item_Glow(5, plr->powers[pw_invulnerability] ? GLOW_RED : GLOW_GREEN));

    // Berserk
    sprintf(str, plr->powers[pw_strength] ? "REMOVE" : "GET");
    M_WriteText (M_ItemRightAlign(str), 70, str,
                 M_Item_Glow(6, plr->powers[pw_strength] ? GLOW_RED : GLOW_GREEN));

    // Partial invisibility
    sprintf(str, plr->powers[pw_invisibility] ? "REMOVE" : "GET");
    M_WriteText (M_ItemRightAlign(str), 79, str,
                 M_Item_Glow(7, plr->powers[pw_invisibility] ? GLOW_RED : GLOW_GREEN));

    // Radiation suit
    sprintf(str, plr->powers[pw_ironfeet] ? "REMOVE" : "GET");
    M_WriteText (M_ItemRightAlign(str), 88, str,
                 M_Item_Glow(8, plr->powers[pw_ironfeet] ? GLOW_RED : GLOW_GREEN));

    // Computer area map
    sprintf(str, plr->powers[pw_allmap] ? "REMOVE" : "GET");
    M_WriteText (M_ItemRightAlign(str), 97, str,
                 M_Item_Glow(9, plr->powers[pw_allmap] ? GLOW_RED : GLOW_GREEN));

    // Light amplification
    sprintf(str, plr->powers[pw_infrared] ? "REMOVE" : "GET");
    M_WriteText (M_ItemRightAlign(str), 106, str,
                 M_Item_Glow(10, plr->powers[pw_infrared] ? GLOW_RED : GLOW_GREEN));

    // < Scroll pages >
    M_DrawScrollPages(CRL_MENU_LEFTOFFSET, 151, 15, "3/3");
}

static void M_CRL_HEALTH (int choice)    { CRL_Give_200_Health();                }
static void M_CRL_ARMOR (int choice)     { CRL_Give_200_Armor();                 }
static void M_CRL_RESHEALTH (int choice) { CRL_Reset_Health();                   }
static void M_CRL_RESARMOR (int choice)  { CRL_Reset_Armor();                    }
static void M_CRL_INVUL (int choice)     { CRL_Give_Powerup(pw_invulnerability); }
static void M_CRL_BERSERK (int choice)   { CRL_Give_Powerup(pw_strength);        }
static void M_CRL_INVIS (int choice)     { CRL_Give_Powerup(pw_invisibility);    }
static void M_CRL_RADSUIT (int choice)   { CRL_Give_Powerup(pw_ironfeet);        }
static void M_CRL_AUTOMAP (int choice)   { CRL_Give_Powerup(pw_allmap);          }
static void M_CRL_LIGHT (int choice)     { CRL_Give_Powerup(pw_infrared);        }

static void M_ScrollPanel (int choice)
{
         if (currentMenu == &CRLDef_Panel_1) { M_SetupNextMenu(choice ? &CRLDef_Panel_2 : &CRLDef_Panel_3); }
    else if (currentMenu == &CRLDef_Panel_2) { M_SetupNextMenu(choice ? &CRLDef_Panel_3 : &CRLDef_Panel_1); }
    else if (currentMenu == &CRLDef_Panel_3) { M_SetupNextMenu(choice ? &CRLDef_Panel_1 : &CRLDef_Panel_2); }

    itemOn = 15;
}

// =============================================================================


//
// M_ReadSaveStrings
//  read the strings from the savegame files
//
static void M_ReadSaveStrings(void)
{
    FILE   *handle;
    int     i;
    char    name[256];

    for (i = 0;i < load_end;i++)
    {
        int retval;
        M_StringCopy(name, P_SaveGameFile(i), sizeof(name));

	handle = M_fopen(name, "rb");
        if (handle == NULL)
        {
            M_StringCopy(savegamestrings[i], EMPTYSTRING, SAVESTRINGSIZE);
            LoadMenu[i].status = 0;
            savegamepreview_present[i] = false;
            savegame_meta[i].present = false;
            continue;
        }
        retval = fread(&savegamestrings[i], 1, SAVESTRINGSIZE, handle);
        LoadMenu[i].status = retval == SAVESTRINGSIZE;

        if (LoadMenu[i].status)
        {
            byte skill, episode, map;
            int slot_leveltime;

            savegame_meta[i].present = M_ReadSaveMeta(handle, &skill, &episode,
                                                      &map, &slot_leveltime);
            if (savegame_meta[i].present)
            {
                savegame_meta[i].skill = skill;
                savegame_meta[i].episode = episode;
                savegame_meta[i].map = map;
                savegame_meta[i].leveltime = slot_leveltime;
            }
        }
        else
        {
            savegame_meta[i].present = false;
        }

        savegamepreview_present[i] = LoadMenu[i].status
                                  && V_SavePreview_ReadFromFile(handle, savegamepreviews[i]);
	fclose(handle);
    }
}

// [PN] Draw decorative bezel around save preview area using classic BRDR patches.
static void M_DrawSavePreviewBorder(int x, int y, int w, int h)
{
    const char *brdr_t = DEH_String("brdr_t");
    const char *brdr_b = DEH_String("brdr_b");
    const char *brdr_l = DEH_String("brdr_l");
    const char *brdr_r = DEH_String("brdr_r");
    const char *brdr_tl = DEH_String("brdr_tl");
    const char *brdr_tr = DEH_String("brdr_tr");
    const char *brdr_bl = DEH_String("brdr_bl");
    const char *brdr_br = DEH_String("brdr_br");
    patch_t *const patch_top = W_CacheLumpName(brdr_t, PU_CACHE);
    patch_t *const patch_bottom = W_CacheLumpName(brdr_b, PU_CACHE);
    patch_t *const patch_left = W_CacheLumpName(brdr_l, PU_CACHE);
    patch_t *const patch_right = W_CacheLumpName(brdr_r, PU_CACHE);
    patch_t *const patch_tl = W_CacheLumpName(brdr_tl, PU_CACHE);
    patch_t *const patch_tr = W_CacheLumpName(brdr_tr, PU_CACHE);
    patch_t *const patch_bl = W_CacheLumpName(brdr_bl, PU_CACHE);
    patch_t *const patch_br = W_CacheLumpName(brdr_br, PU_CACHE);

    for (int i = 0; i < w; i += 8)
    {
        V_DrawPatch(x + i, y - 8, patch_top);
        V_DrawPatch(x + i, y + h, patch_bottom);
    }

    for (int i = 0; i < h; i += 8)
    {
        V_DrawPatch(x - 8, y + i, patch_left);
        V_DrawPatch(x + w, y + i, patch_right);
    }

    V_DrawPatch(x - 8, y - 8, patch_tl);
    V_DrawPatch(x + w, y - 8, patch_tr);
    V_DrawPatch(x - 8, y + h, patch_bl);
    V_DrawPatch(x + w, y + h, patch_br);
}

// [PN] Draw selected slot thumbnail or black fallback.
static void M_DrawSavePreview(void)
{
    const int slot = (itemOn >= 0 && itemOn < load_end) ? itemOn : 0;

    if (itemOn >= 0 && itemOn < load_end && savegamepreview_present[slot])
    {
        V_DrawBlock(SAVE_PREVIEW_X, SAVE_PREVIEW_Y,
                    V_SAVEPREVIEW_WIDTH, V_SAVEPREVIEW_HEIGHT,
                    savegamepreviews[slot]);
    }
    else
    {
        V_DrawFilledBox(SAVE_PREVIEW_X, SAVE_PREVIEW_Y,
                        V_SAVEPREVIEW_WIDTH, V_SAVEPREVIEW_HEIGHT, 0);
    }

    M_DrawSavePreviewBorder(SAVE_PREVIEW_X, SAVE_PREVIEW_Y,
                            V_SAVEPREVIEW_WIDTH, V_SAVEPREVIEW_HEIGHT);
}


// [FG] support up to 8 pages of savegames
static void M_DrawSaveLoadBottomLine (void)
{
    char pagestr[16];

    if (savepage > 0)
    {
        M_WriteText(LoadDef.x, 151, "< PGUP", cr[CR_MENU_DARK2]);
    }
    if (savepage < savepage_max)
    {
        M_WriteText(LoadDef.x+(SAVESTRINGSIZE-8)*8, 151, "PGDN >", cr[CR_MENU_DARK2]);
    }

    M_snprintf(pagestr, sizeof(pagestr), "PAGE %d/%d", savepage + 1, savepage_max + 1);

    // [PN] Keep PAGE label aligned with Save/Load list shift (base x was 67).
    M_WriteText(SCREENWIDTH / 2 + (LoadDef.x - 76) - M_StringWidth(pagestr) / 2,
                151, pagestr, cr[CR_MENU_DARK1]);

    // [JN] Print "modified" (or created initially) time of savegame file.
    if (itemOn != -1 && LoadMenu[itemOn].status)
    {
        struct stat filestat;
        char filedate[32];
        char filetime[32];

        if (M_stat(P_SaveGameFile(itemOn), &filestat) == 0)
        {
// [FG] suppress the most useless compiler warning ever
#if defined(__GNUC__)
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Wformat-y2k"
#endif
        strftime(filedate, sizeof(filedate), "%x", localtime(&filestat.st_mtime));
        strftime(filetime, sizeof(filetime), "%X", localtime(&filestat.st_mtime));
#if defined(__GNUC__)
#  pragma GCC diagnostic pop
#endif
        // [PN] Date/time under preview block: first line date, second line time.
        M_WriteText(SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - M_StringWidth(filedate)) / 2,
                    SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 8,
                    filedate, cr[CR_MENU_DARK1]);
        M_WriteText(SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - M_StringWidth(filetime)) / 2,
                    SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 17,
                    filetime, cr[CR_MENU_DARK1]);

        if (savegame_meta[itemOn].present)
        {
            char mapid[16];
            char mapline[32];
            char skillline[32];
            char timestr[16];
            char timeline[32];
            const char *skillname = "?";
            const byte skill = savegame_meta[itemOn].skill;

            M_FormatSaveMap(mapid, sizeof(mapid),
                            savegame_meta[itemOn].episode,
                            savegame_meta[itemOn].map);
            M_snprintf(mapline, sizeof(mapline), "MAP: %s", mapid);

            if (skill < 5)
            {
                skillname = DefSkillName[skill];
            }

            M_snprintf(skillline, sizeof(skillline), "SKILL: %s", skillname);
            M_FormatSaveTime(timestr, sizeof(timestr), savegame_meta[itemOn].leveltime);
            M_snprintf(timeline, sizeof(timeline), "TIME: %s", timestr);

            M_WriteText(SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - M_StringWidth(mapline)) / 2,
                        SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 32 + 3,
                        mapline, cr[CR_MENU_DARK1]);
            M_WriteText(SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - M_StringWidth(skillline)) / 2,
                        SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 41 + 3,
                        skillline, cr[CR_MENU_DARK1]);
            M_WriteText(SAVE_PREVIEW_X + (V_SAVEPREVIEW_WIDTH - M_StringWidth(timeline)) / 2,
                        SAVE_PREVIEW_Y + V_SAVEPREVIEW_HEIGHT + 50 + 3,
                        timeline, cr[CR_MENU_DARK1]);
        }
        }
    }
}


//
// M_LoadGame & Cie.
//
static void M_DrawLoad(void)
{
    int             i;
    const char *m_loadg = DEH_String("M_LOADG");
	
    V_DrawShadowedPatch(63, 7, W_CacheLumpName(m_loadg, PU_CACHE));

    for (i = 0;i < load_end; i++)
    {
	// [JN] Highlight selected item (itemOn == i) or apply fading effect.
	dp_translation = M_SaveLoad_Glow(itemOn == i, 0, saveload_border);
	M_DrawSaveLoadBorder(LoadDef.x,LoadDef.y+LINEHEIGHT*i+7);
	M_WriteText(LoadDef.x,LoadDef.y+LINEHEIGHT*i,savegamestrings[i],
	            M_SaveLoad_Glow(itemOn == i, currentMenu->menuitems[i].tics, saveload_text));
    }

    M_DrawSavePreview();
    M_DrawSaveLoadBottomLine();
}



//
// Draw border for the savegame description
//
static void M_DrawSaveLoadBorder(int x,int y)
{
    int             i;
    const char *m_lsleft = DEH_String("M_LSLEFT");
    const char *m_lscntr = DEH_String("M_LSCNTR");
    const char *m_lsrght = DEH_String("M_LSRGHT");
	
    V_DrawShadowedPatch(x - 8, y, W_CacheLumpName(m_lsleft, PU_CACHE));
	
    for (i = 0;i < 22;i++)
    {
	V_DrawShadowedPatch(x, y, W_CacheLumpName(m_lscntr, PU_CACHE));
	x += 8;
    }

    V_DrawShadowedPatch(x, y, W_CacheLumpName(m_lsrght, PU_CACHE));
}



//
// User wants to load this game
//
static void M_LoadSelect(int choice)
{
    char    name[256];
	
    M_StringCopy(name, P_SaveGameFile(choice), sizeof(name));

    G_LoadGame (name);
    M_ClearMenus ();

    // [crispy] allow quickload before quicksave
    if (quickSaveSlot == -2)
	quickSaveSlot = choice;
}

//
// Selected from DOOM menu
//
static void M_LoadGame (int choice)
{
    // [crispy] allow loading game while multiplayer demo playback
    if (netgame && !demoplayback)
    {
	M_StartMessage(DEH_String(LOADNET),NULL,false);
	return;
    }
	
    M_SetupNextMenu(&LoadDef);
    M_ReadSaveStrings();
}


//
//  M_SaveGame & Cie.
//
static void M_DrawSave(void)
{
    int             i;
    const char *m_saveg = DEH_String("M_SAVEG");
	
    V_DrawShadowedPatch(63, 7, W_CacheLumpName(m_saveg, PU_CACHE));
    for (i = 0;i < load_end; i++)
    {
	// [JN] Highlight selected item (itemOn == i) or apply fading effect.
	dp_translation = M_SaveLoad_Glow(itemOn == i, 0, saveload_border);
	M_DrawSaveLoadBorder(LoadDef.x,LoadDef.y+LINEHEIGHT*i+7);
	M_WriteText(LoadDef.x,LoadDef.y+LINEHEIGHT*i,savegamestrings[i],
	            M_SaveLoad_Glow(itemOn == i, currentMenu->menuitems[i].tics, saveload_text));
    }
	
    if (saveStringEnter)
    {
	i = M_StringWidth(savegamestrings[saveSlot]);
	// [JN] Highlight "_" cursor, line is always active while typing.
	M_WriteText(LoadDef.x + i,LoadDef.y+LINEHEIGHT*saveSlot,"_", M_SaveLoad_Glow(0, 0, saveload_cursor));
	// [JN] Forcefully hide the mouse cursor while typing.
	menu_mouse_allow = false;
    }

    M_DrawSavePreview();
    M_DrawSaveLoadBottomLine();
}

//
// M_Responder calls this when user is finished
//
static void M_DoSave(int slot)
{
    G_SaveGame (slot,savegamestrings[slot]);
    M_ClearMenus ();

    // PICK QUICKSAVE SLOT YET?
    if (quickSaveSlot == -2)
	quickSaveSlot = slot;
}

//
// Generate a default save slot name when the user saves to
// an empty slot via the joypad.
//
static void SetDefaultSaveName(int slot)
{
    // [JN] Generate save name. ExMx for Doom 1, MAPxx for Doom 2.
    if (gamemode == commercial)
    {
        M_snprintf(savegamestrings[itemOn], SAVESTRINGSIZE - 1,
                   "MAP%02d", gamemap);
    }
    else
    {
        M_snprintf(savegamestrings[itemOn], SAVESTRINGSIZE - 1,
                   "E%dM%d", gameepisode, gamemap);
    }
    M_ForceUppercase(savegamestrings[itemOn]);
    joypadSave = false;
}

// [crispy] override savegame name if it already starts with a map identifier
static boolean StartsWithMapIdentifier (char *str)
{
    M_ForceUppercase(str);

    if (strlen(str) >= 4 &&
        str[0] == 'E' && isdigit(str[1]) &&
        str[2] == 'M' && isdigit(str[3]))
    {
        return true;
    }

    if (strlen(str) >= 5 &&
        str[0] == 'M' && str[1] == 'A' && str[2] == 'P' &&
        isdigit(str[3]) && isdigit(str[4]))
    {
        return true;
    }

    return false;
}

static boolean M_ReadSaveMeta(FILE *handle, byte *skill, byte *episode,
                              byte *map, int *save_leveltime)
{
    if (handle == NULL || skill == NULL || episode == NULL
     || map == NULL || save_leveltime == NULL)
    {
        return false;
    }

    if (fseek(handle, SAVESTRINGSIZE + VERSIONSIZE, SEEK_SET) != 0)
    {
        return false;
    }

    const int s = fgetc(handle);
    const int e = fgetc(handle);
    const int m = fgetc(handle);

    if (s == EOF || e == EOF || m == EOF)
    {
        return false;
    }

    if (fseek(handle, MAXPLAYERS, SEEK_CUR) != 0)
    {
        return false;
    }

    const int a = fgetc(handle);
    const int b = fgetc(handle);
    const int c = fgetc(handle);

    if (a == EOF || b == EOF || c == EOF)
    {
        return false;
    }

    *skill = (byte)s;
    *episode = (byte)e;
    *map = (byte)m;
    *save_leveltime = (a << 16) | (b << 8) | c;

    return true;
}

static void M_FormatSaveMap(char *buf, size_t buflen, byte episode, byte map)
{
    if (gamemode == commercial || episode == 0)
    {
        M_snprintf(buf, buflen, "MAP%02d", map);
    }
    else
    {
        M_snprintf(buf, buflen, "E%dM%d", episode, map);
    }
}

// [PN] Format level time from tics as MM:SS or H:MM:SS.
static void M_FormatSaveTime(char *buf, size_t buflen, int tics)
{
    int total_seconds = (tics >= 0) ? (tics / TICRATE) : 0;
    const int hours = total_seconds / 3600;
    const int minutes = (total_seconds % 3600) / 60;
    const int seconds = total_seconds % 60;

    if (hours > 0)
    {
        M_snprintf(buf, buflen, "%d:%02d:%02d", hours, minutes, seconds);
    }
    else
    {
        M_snprintf(buf, buflen, "%d:%02d", minutes, seconds);
    }
}

//
// User wants to save. Start string input for M_Responder
//
static void M_SaveSelect(int choice)
{
    int x, y;

    // we are going to be intercepting all chars
    saveStringEnter = 1;

    // [crispy] load the last game you saved
    LoadDef.lastOn = choice;

    // We need to turn on text input:
    x = LoadDef.x - 11;
    y = LoadDef.y + choice * LINEHEIGHT - 4;
    I_StartTextInput(x, y, x + 8 + 24 * 8 + 8, y + LINEHEIGHT - 2);

    saveSlot = choice;
    M_StringCopy(saveOldString,savegamestrings[choice], SAVESTRINGSIZE);
    if (!strcmp(savegamestrings[choice], EMPTYSTRING) ||
        // [crispy] override savegame name if it already starts with a map identifier
        StartsWithMapIdentifier(savegamestrings[choice]))
    {
        savegamestrings[choice][0] = 0;

        if (joypadSave || true) // [crispy] always prefill empty savegame slot names
        {
            SetDefaultSaveName(choice);
        }
    }
    saveCharIndex = strlen(savegamestrings[choice]);
}

//
// Selected from DOOM menu
//
static void M_SaveGame (int choice)
{
    if (!usergame)
    {
	M_StartMessage(DEH_String(SAVEDEAD),NULL,false);
	return;
    }
	
    if (gamestate != GS_LEVEL)
	return;
	
    M_SetupNextMenu(&SaveDef);
    M_ReadSaveStrings();
}



//
//      M_QuickSave
//
static void M_QuickSave(void)
{
    if (!usergame)
    {
	S_StartSound(NULL,sfx_oof);
	return;
    }

    if (gamestate != GS_LEVEL)
	return;
	
    if (quickSaveSlot < 0)
    {
	M_StartControlPanel();
	M_ReadSaveStrings();
	M_SetupNextMenu(&SaveDef);
	quickSaveSlot = -2;	// means to pick a slot now
	return;
    }

	// [JN] CRL - do not show confirmation dialog,
	// do a quick save immediately.
	M_DoSave(quickSaveSlot);
}



//
// M_QuickLoad
//
static void M_QuickLoad(void)
{
    // [crispy] allow quickloading game while multiplayer demo playback
    if (netgame && !demoplayback)
    {
	M_StartMessage(DEH_String(QLOADNET),NULL,false);
	return;
    }
	
    if (quickSaveSlot < 0)
    {
	// [crispy] allow quickload before quicksave
	M_StartControlPanel();
	M_ReadSaveStrings();
	M_SetupNextMenu(&LoadDef);
	quickSaveSlot = -2;
	return;
    }

	// [JN] CRL - do not show confirmation dialog,
	// do a quick load immediately.
	M_LoadSelect(quickSaveSlot);
}




//
// Read This Menus
// Had a "quick hack to fix romero bug"
//
static void M_DrawReadThis1(void)
{
    const char *help2 = DEH_String("HELP2");

    st_fullupdate = true;

    V_DrawPatch(0, 0, W_CacheLumpName(help2, PU_CACHE));
}



//
// Read This Menus - optional second page.
//
static void M_DrawReadThis2(void)
{
    const char *help1 = DEH_String("HELP1");

    st_fullupdate = true;

    // We only ever draw the second page if this is 
    // gameversion == exe_doom_1_9 and gamemode == registered

    V_DrawPatch(0, 0, W_CacheLumpName(help1, PU_CACHE));
}

static void M_DrawReadThisCommercial(void)
{
    const char *help = DEH_String("HELP");

    st_fullupdate = true;

    V_DrawPatch(0, 0, W_CacheLumpName(help, PU_CACHE));
}


//
// Change Sfx & Music volumes
//
static void M_DrawSound(void)
{
    const char *m_svol = DEH_String("M_SVOL");
    char str[8];

    V_DrawShadowedPatch(60, 38, W_CacheLumpName(m_svol, PU_CACHE));

    M_DrawThermo(SoundDef.x, SoundDef.y + LINEHEIGHT * (sfx_vol + 1), 16, sfxVolume, 0);
    M_ID_HandleSliderMouseControl(88, 80, 120, &sfxVolume, false, 0, 15);
    sprintf(str,"%d", sfxVolume);
    M_WriteText (226, 83, str, M_Item_Glow(0, sfxVolume ? GLOW_UNCOLORED : GLOW_DARKRED));

    M_DrawThermo(SoundDef.x, SoundDef.y + LINEHEIGHT * (music_vol + 1), 16, musicVolume, 2);
    M_ID_HandleSliderMouseControl(88, 112, 120, &musicVolume, false, 0, 15);
    sprintf(str,"%d", musicVolume);
    M_WriteText (226, 115, str, M_Item_Glow(2, musicVolume ? GLOW_UNCOLORED : GLOW_DARKRED));
}

static void M_Sound(int choice)
{
    M_SetupNextMenu(&SoundDef);
}

static void M_SfxVol(int choice)
{
    sfxVolume = M_INT_Slider(sfxVolume, 0, 15, choice, true);

    S_SetSfxVolume(sfxVolume * 8);
}

static void M_MusicVol(int choice)
{
    musicVolume = M_INT_Slider(musicVolume, 0, 15, choice, true);

    S_SetMusicVolume(musicVolume * 8);
}




//
// M_DrawMainMenu
//
static void M_DrawMainMenu(void)
{
    const char *m_doom = DEH_String("M_DOOM");

    V_DrawPatch(94, 2, W_CacheLumpName(m_doom, PU_CACHE));
}




//
// M_NewGame
//
static void M_DrawNewGame(void)
{
    const char *m_newg = DEH_String("M_NEWG");
    const char *m_skill = DEH_String("M_SKILL");

    V_DrawShadowedPatch(96, 14, W_CacheLumpName(m_newg, PU_CACHE));
    V_DrawShadowedPatch(54, 38, W_CacheLumpName(m_skill, PU_CACHE));
}

static void M_NewGame(int choice)
{
    if (netgame && !demoplayback)
    {
	M_StartMessage(DEH_String(NEWGAME),NULL,false);
	return;
    }
	
    // Chex Quest disabled the episode select screen, as did Doom II.

    if (gamemode == commercial || gameversion == exe_chex)
	M_SetupNextMenu(&NewDef);
    else
	M_SetupNextMenu(&EpiDef);
}


//
//      M_Episode
//
static int epi;

static void M_DrawEpisode(void)
{
    const char *m_episod = DEH_String("M_EPISOD");

    V_DrawShadowedPatch(54, 38, W_CacheLumpName(m_episod, PU_CACHE));
}

static void M_VerifyNightmare(int key)
{
    if (key != key_menu_confirm && key != key_menu_forward)
	return;
		
    G_DeferedInitNew(nightmare,epi+1,1);
    M_ClearMenus ();
}

static void M_ChooseSkill(int choice)
{
    if (choice == nightmare)
    {
	M_StartMessage(DEH_String(NIGHTMARE),M_VerifyNightmare,true);
	return;
    }
	
    G_DeferedInitNew(choice,epi+1,1);
    M_ClearMenus ();
}

static void M_Episode(int choice)
{
    if ( (gamemode == shareware)
	 && choice)
    {
	M_StartMessage(DEH_String(SWSTRING),NULL,false);
	M_SetupNextMenu(&ReadDef1);
	return;
    }

    epi = choice;
    M_SetupNextMenu(&NewDef);
}



//
// M_Options
//
static char *detailNames[2] = {"M_GDHIGH","M_GDLOW"};
static char *msgNames[2] = {"M_MSGOFF","M_MSGON"};

static void M_DrawOptions(void)
{
    const char *m_optttl = DEH_String("M_OPTTTL");

    V_DrawShadowedPatch(108, 15, W_CacheLumpName(m_optttl, PU_CACHE));
	
    dp_translation = M_Big_Line_Glow(currentMenu->menuitems[2].tics);
    V_DrawShadowedPatch(OptionsDef.x + 175, OptionsDef.y + LINEHEIGHT * detail,
		        W_CacheLumpName(DEH_String(detailNames[detailLevel]), PU_CACHE));
    dp_translation = NULL;

    dp_translation = M_Big_Line_Glow(currentMenu->menuitems[1].tics);
    V_DrawShadowedPatch(OptionsDef.x + 120, OptionsDef.y + LINEHEIGHT * messages,
                W_CacheLumpName(DEH_String(msgNames[showMessages]), PU_CACHE));
    dp_translation = NULL;

    M_DrawThermo(OptionsDef.x, OptionsDef.y + LINEHEIGHT * (mousesens + 1),
		 10, mouse_x_sensitivity, 5);
    M_ID_HandleSliderMouseControl(68, 133, 72, &mouse_x_sensitivity, false, 0, 9);

    M_DrawThermo(OptionsDef.x,OptionsDef.y+LINEHEIGHT*(scrnsize+1),
		 9,(crl_screen_size-3), 3);
    M_ID_HandleSliderMouseControl(68, 101, 64, &crl_screen_size, false, 3, 11);
}

static void M_Options(int choice)
{
    M_SetupNextMenu(&OptionsDef);
}



//
//      Toggle messages on/off
//
static void M_ChangeMessages(int choice)
{
    showMessages = 1 - showMessages;
	
	CRL_SetMessage(&players[consoleplayer],
                   DEH_String(showMessages ? MSGON : MSGOFF), true, NULL);
}


//
// M_EndGame
//
static void M_EndGameResponse(int key)
{
    if (key != key_menu_confirm && key != key_menu_forward)
	return;
		
    currentMenu->lastOn = itemOn;
    M_ClearMenus ();
    players[consoleplayer].messageTics = 1;
    players[consoleplayer].message = NULL;
    players[consoleplayer].messageCenteredTics = 1;
    players[consoleplayer].messageCentered = NULL;
    messageCriticalTics = 1;
    messageCritical1 = NULL;
    messageCritical2 = NULL;
    st_palette = 0;
    D_StartTitle ();
}

static void M_EndGame(int choice)
{
    if (!usergame)
    {
	S_StartSound(NULL,sfx_oof);
	return;
    }
	
    if (netgame)
    {
	M_StartMessage(DEH_String(NETEND),NULL,false);
	return;
    }
	
    M_StartMessage(DEH_String(ENDGAME),M_EndGameResponse,true);
}




//
// M_ReadThis
//
static void M_ReadThis(int choice)
{
    M_SetupNextMenu(&ReadDef1);
}

static void M_ReadThis2(int choice)
{
    M_SetupNextMenu(&ReadDef2);
}

static void M_FinishReadThis(int choice)
{
    M_SetupNextMenu(&MainDef);
}




//
// M_QuitDOOM
//
static const int quitsounds[8] =
{
    sfx_pldeth,
    sfx_dmpain,
    sfx_popain,
    sfx_slop,
    sfx_telept,
    sfx_posit1,
    sfx_posit3,
    sfx_sgtatk
};

static const int quitsounds2[8] =
{
    sfx_vilact,
    sfx_getpow,
    sfx_boscub,
    sfx_slop,
    sfx_skeswg,
    sfx_kntdth,
    sfx_bspact,
    sfx_sgtatk
};



static void M_QuitResponse(int key)
{
    if (key != key_menu_confirm && key != key_menu_forward)
	return;
    if (!netgame && false) // [JN] CRL - quit imideatelly, don't play any sounds.
    {
	if (gamemode == commercial)
	    S_StartSound(NULL,quitsounds2[(gametic>>2)&7]);
	else
	    S_StartSound(NULL,quitsounds[(gametic>>2)&7]);
	I_WaitVBL(105);
    }
    I_Quit ();
}


static const char *M_SelectEndMessage(void)
{
    const char **endmsg;

    if (logical_gamemission == doom)
    {
        // Doom 1

        endmsg = doom1_endmsg;
    }
    else
    {
        // Doom 2
        
        endmsg = doom2_endmsg;
    }

    return endmsg[gametic % NUM_QUITMESSAGES];
}


static void M_QuitDOOM(int choice)
{
    // [JN] CRL - optionally don’t ask for quit confirmation.
    if (!crl_confirm_quit)
    {
        I_Quit();
    }

    DEH_snprintf(endstring, sizeof(endstring), "%s\n\n" DOSY,
                 DEH_String(M_SelectEndMessage()));

    M_StartMessage(endstring,M_QuitResponse,true);
}




static void M_ChangeSensitivity(int choice)
{
    switch(choice)
    {
      case 0:
	if (mouse_x_sensitivity)
	    mouse_x_sensitivity--;
	break;
      case 1:
	if (mouse_x_sensitivity < 9)
	    mouse_x_sensitivity++;
	break;
    }
}




static void M_ChangeDetail(int choice)
{
    detailLevel = 1 - detailLevel;

    R_SetViewSize (crl_screen_size, detailLevel);

    if (!detailLevel)
	CRL_SetMessage(&players[consoleplayer], DEH_String(DETAILHI), false, NULL);
    else
	CRL_SetMessage(&players[consoleplayer], DEH_String(DETAILLO), false, NULL);
}




static void M_SizeDisplay(int choice)
{
    // [PN] Simplified logic for adjusting screen size
    if (choice == 0 && crl_screen_size > 3)
    {    
        crl_screen_size--;
    }
    else
    if (choice == 1 && crl_screen_size < 13)
    {
        crl_screen_size++;
    }
    else
    if (choice == -1)
    {
        // [PN] Mouse handler may set out-of-range values, clamp them here.
        if (crl_screen_size < 3)
            crl_screen_size = 3;
        else if (crl_screen_size > 13)
            crl_screen_size = 13;

        R_SetViewSize(crl_screen_size, detailLevel);
        return;
    }
    else
    {
        // [JN] No size change, no need to do anything
        return;
    }

    // [PN] Update view size after adjustment and play sound
    R_SetViewSize(crl_screen_size, detailLevel);
    S_StartSound(NULL, sfx_stnmov);
}




//
//      Menu Functions
//
static void
M_DrawThermo
( int	x,
  int	y,
  int	thermWidth,
  int	thermDot,
  int	itemPos )
{
    int		xx;
    int		i;
    const char	*m_therml = DEH_String("M_THERML");
    const char	*m_thermm = DEH_String("M_THERMM");
    const char	*m_thermr = DEH_String("M_THERMR");
    const char	*m_thermo = DEH_String("M_THERMO");

    // [JN] Highlight active slider and gem.
    dp_translation = M_SaveLoad_Glow(itemPos == itemOn, 0, saveload_slider);

    xx = x;
    V_DrawShadowedPatch(xx, y, W_CacheLumpName(m_therml, PU_CACHE));
    xx += 8;
    for (i=0;i<thermWidth;i++)
    {
	V_DrawShadowedPatch(xx, y, W_CacheLumpName(m_thermm, PU_CACHE));
	xx += 8;
    }
    V_DrawShadowedPatch(xx, y, W_CacheLumpName(m_thermr, PU_CACHE));

    // [crispy] do not crash anymore if value exceeds thermometer range
    if (thermDot <= 0)
    {
        thermDot = 0;
    }
    if (thermDot >= thermWidth)
    {
        thermDot = thermWidth - 1;
    }

    V_DrawPatch((x + 8) + thermDot * 8, y, W_CacheLumpName(m_thermo, PU_CACHE));
    dp_translation = NULL;
}

// [PN] Same thermometer, but the dot advances in smaller steps, so a 15 cell
// widget can offer twice as many positions.
static void
M_DrawThermoFine
( int	x,
  int	y,
  int	thermWidth,
  int	thermDot,
  int	step,
  int	itemPos )
{
    int		xx;
    int		i;
    const char	*m_therml = DEH_String("M_THERML");
    const char	*m_thermm = DEH_String("M_THERMM");
    const char	*m_thermr = DEH_String("M_THERMR");
    const char	*m_thermo = DEH_String("M_THERMO");

    // [JN] Highlight active slider and gem.
    dp_translation = M_SaveLoad_Glow(itemPos == itemOn, 0, saveload_slider);

    xx = x;
    V_DrawShadowedPatch(xx, y, W_CacheLumpName(m_therml, PU_CACHE));
    xx += 8;
    for (i=0;i<thermWidth;i++)
    {
	V_DrawShadowedPatch(xx, y, W_CacheLumpName(m_thermm, PU_CACHE));
	xx += 8;
    }
    V_DrawShadowedPatch(xx, y, W_CacheLumpName(m_thermr, PU_CACHE));

    // [PN] Clamp to the range the widget can show.
    const int maxdot = (thermWidth * 8) / step - 2;

    if (thermDot <= 0)
    {
        thermDot = 0;
    }
    if (thermDot > maxdot)
    {
        thermDot = maxdot;
    }

    V_DrawPatch((x + 8) + thermDot * step, y, W_CacheLumpName(m_thermo, PU_CACHE));
    dp_translation = NULL;
}

static void
M_StartMessage
( const char*	string,
  void		(*routine)(int),
  boolean	input )
{
    // [PN] A message needs all keys, so stop typing the value.
    M_StopNumericInput();

    messageLastMenuActive = menuactive;
    messageToPrint = 1;
    messageString = string;
    messageRoutine = routine;
    messageNeedsInput = input;
    menuactive = true;
    return;
}

//
// Find string width from hu_font chars
//
int M_StringWidth(const char* string)
{
    size_t             i;
    int             w = 0;
    int             c;
	
    for (i = 0;i < strlen(string);i++)
    {
	c = toupper(string[i]) - HU_FONTSTART;
	if (c < 0 || c >= HU_FONTSIZE)
	    w += 4;
	else
	    w += SHORT (hu_font[c]->width);
    }
		
    return w;
}



//
//      Find string height from hu_font chars
//
static int M_StringHeight(const char* string)
{
    size_t             i;
    int             h;
    int             height = SHORT(hu_font[0]->height);
	
    h = height;
    for (i = 0;i < strlen(string);i++)
	if (string[i] == '\n')
	    h += height;
		
    return h;
}


// -----------------------------------------------------------------------------
// M_WriteText
// Write a string using the hu_font.
// -----------------------------------------------------------------------------

void M_WriteText (int x, int y, const char *string, byte *table)
{
    const char*	ch;
    int w, c, cx, cy;

    ch = string;
    cx = x;
    cy = y;

    dp_translation = table;

    while (ch)
    {
        c = *ch++;

        if (!c)
        {
            break;
        }

        if (c == '\n')
        {
            cx = x;
            cy += 12;
            continue;
        }

        // [JN] CRL - by providing \r symbol ("Carriage Return"), lesser vertical
        // spacing will be applied. Needed for nicer spacing in critical messages.
        // https://en.wikipedia.org/wiki/Escape_sequences_in_C
        if (c == '\r')
        {
            cx = x;
            cy += 9;
            continue;
        }

        c = toupper(c) - HU_FONTSTART;

        if (c < 0 || c >= HU_FONTSIZE)
        {
            cx += 4;
            continue;
        }

        w = SHORT (hu_font[c]->width);

        if (cx + w > SCREENWIDTH)
        {
            break;
        }

        V_DrawShadowedPatch(cx, cy, hu_font[c]);
        cx+=w;
    }

    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// M_WriteTextCentered
// [JN] Write a centered string using the hu_font.
// -----------------------------------------------------------------------------

void M_WriteTextCentered (const int y, const char *string, byte *table)
{
    const char *ch;
    const int width = M_StringWidth(string);
    int w, c, cx, cy;

    ch = string;
    cx = SCREENWIDTH/2-width/2;
    cy = y;

    dp_translation = table;

    // find width
    while (ch)
    {
        c = *ch++;

        if (!c)
        {
            break;
        }

        c = toupper(c) - HU_FONTSTART;

        if (c < 0 || c>= HU_FONTSIZE)
        {
            continue;
        }

        w = SHORT (hu_font[c]->width);
    }

    // draw it
    cx = SCREENWIDTH/2-width/2;
    ch = string;

    while (ch)
    {
        c = *ch++;

        if (!c)
        {
            break;
        }

        c = toupper(c) - HU_FONTSTART;

        if (c < 0 || c>= HU_FONTSIZE)
        {
            cx += 4;
            continue;
        }

        w = SHORT (hu_font[c]->width);

        if (cx+w > SCREENWIDTH)
        {
            break;
        }

        V_DrawShadowedPatch(cx, cy, hu_font[c]);
        cx += w;
    }
    
    dp_translation = NULL;
}

// -----------------------------------------------------------------------------
// M_WriteTextCritical
// [JN] Write a two line strings using the hu_font.
// [PN] Strings wider than the screen are word-wrapped onto extra lines.
// -----------------------------------------------------------------------------

// [PN] Draw one string with word-wrapping; returns the y of the next free line.
static int M_WriteCriticalLine (const char *const string, const int y)
{
    const char *ch = string;
    int cx = 0;
    int cy = y;

    while (*ch)
    {
        int word_w = 0;

        // Spaces advance the cursor, but are dropped when a wrap happens.
        if (*ch == ' ')
        {
            cx += 4;
            ch++;
            continue;
        }

        // Measure the next word using the same metrics as M_StringWidth().
        for (int i = 0; ch[i] && ch[i] != ' '; i++)
        {
            const int c = toupper(ch[i]) - HU_FONTSTART;
            word_w += (c < 0 || c >= HU_FONTSIZE) ? 4 : SHORT (hu_font[c]->width);
        }

        if (cx + word_w > SCREENWIDTH && cx > 0)
        {
            cx = 0;
            cy += 8;
        }

        // Draw the word character by character.
        for (; *ch && *ch != ' '; ch++)
        {
            const int c = toupper(*ch) - HU_FONTSTART;

            if (c < 0 || c >= HU_FONTSIZE)
            {
                cx += 4;
                continue;
            }

            V_DrawShadowedPatch(cx, cy, hu_font[c]);
            cx += SHORT (hu_font[c]->width);
        }
    }

    return cy + 8;
}

void M_WriteTextCritical (const int y, const char *string1, const char *string2, byte *table)
{
    dp_translation = table;

    const int y2 = M_WriteCriticalLine (string1, y);
    M_WriteCriticalLine (string2, y2);

    dp_translation = NULL;
}

// These keys evaluate to a "null" key in Vanilla Doom that allows weird
// jumping in the menus. Preserve this behavior for accuracy.

static boolean IsNullKey(int key)
{
    return key == KEY_PAUSE || key == KEY_CAPSLOCK
        || key == KEY_SCRLCK || key == KEY_NUMLOCK;
}

// -----------------------------------------------------------------------------
// G_ReloadLevel
// [crispy] reload current level / go to next level
// adapted from prboom-plus/src/e6y.c:369-449
// -----------------------------------------------------------------------------

static int G_ReloadLevel (void)
{
    int result = false;

    if (gamestate == GS_LEVEL || gamestate == GS_INTERMISSION)
    {
        // [crispy] restart demos from the map they were started
        if (demorecording)
        {
            gamemap = startmap;
        }
        G_DeferedInitNew(gameskill, gameepisode, gamemap);
        result = true;
    }

    return result;
}

static byte doom_next[6][9] = {
    {12, 13, 19, 15, 16, 17, 18, 21, 14},
    {22, 23, 24, 25, 29, 27, 28, 31, 26},
    {32, 33, 34, 35, 36, 39, 38, 41, 37},
    {42, 49, 44, 45, 46, 47, 48, 51, 43},
    {52, 53, 54, 55, 56, 59, 58, 11, 57},
    {62, 63, 69, 65, 66, 67, 68, 11, 64},
};

static byte doom2_next[33] = {
     2,  3,  4,  5,  6,  7,  8,  9, 10, 11,
    12, 13, 14, 15, 31, 17, 18, 19, 20, 21,
    22, 23, 24, 25, 26, 27, 28, 29, 30, 1,
    32, 16, 3
};

// -----------------------------------------------------------------------------
// G_GotoPrevLevel
//  [PN] Mirror of G_GotoNextLevel: warp to the level that would have led here.
//  Works for both Doom 1 (episode-based) and Doom II (map-based).
//  Keeps the same adjustments for shareware/registered/Sigil/Chex/Hacx.
// -----------------------------------------------------------------------------
static int G_GotoPrevLevel (void)
{
    int changed = false;

    if (gamestate == GS_LEVEL || gamestate == GS_INTERMISSION)
    {
        // Commercial (Doom II / Final Doom / HACX) uses a flat MAP01..MAP32 layout.
        if (gamemode == commercial)
        {
            // Apply the same runtime tweaks as in G_GotoNextLevel.
            if (W_CheckNumForName("map31") < 0)
            {
                doom2_next[14] = 16;   // MAP15 secret → MAP16 if MAP31 missing
            }
            if (gamemission == pack_hacx)
            {
                doom2_next[30] = 16;   // HACX MAP31 forced → MAP16
                doom2_next[20] = 1;    // HACX MAP21 forced → MAP01
            }

            // Find the index i such that doom2_next[i] == current map.
            // That i+1 is the map we came from.
            int prev = gamemap;
            for (int i = 0; i < 33; ++i)
            {
                if (doom2_next[i] == gamemap)
                {
                    prev = i + 1;      // tables are 0-based, maps are 1-based
                    break;
                }
            }

            G_DeferedInitNew(gameskill, gameepisode, prev);
        }
        else
        {
            // Non-commercial (Doom 1 style with episodes)
            if (gamemode == shareware)
            {
                doom_next[0][7] = 11;  // E1M8 secret → E1M1 in shareware
            }
            if (gamemode == registered)
            {
                doom_next[2][7] = 11;  // E3M8 secret → E1M1 in registered
            }

            // Handle Sigil episode presence/absence.
            doom_next[3][7] = 11;  // no Sigil → E4M8 secret → E1M1

            // Chex Quest adjustments.
            if (gameversion == exe_chex)
            {
                doom_next[0][2] = 14;  // E1M3 → E1M4
                doom_next[0][4] = 11;  // E1M5 → E1M1
            }

            // Encode current map as E*10+M (e.g. E2M3 → 23).
            const int cur  = gameepisode * 10 + gamemap;
            int       prev = cur;

            // Search doom_next[e][m] == cur, then (e,m) is the predecessor.
            for (int e = 0; e < 6; ++e)
            {
                for (int m = 0; m < 9; ++m)
                {
                    if (doom_next[e][m] == cur)
                    {
                        prev = (e + 1) * 10 + (m + 1);
                        e = 6;          // break both loops
                        break;
                    }
                }
            }

            const int prev_ep  = prev / 10;
            const int prev_map = prev % 10;
            G_DeferedInitNew(gameskill, prev_ep, prev_map);
        }

        changed = true;
    }

    return changed;
}

// [PN] The level G_GotoNextLevel would warp to, without leaving the current
// one: the status bar asks for it while "idclev" is being typed. False when
// there is no "next" at all, i.e. neither a level nor an intermission is up.
int G_NextLevel (int *epsd, int *map)
{
    if (gamemode == commercial)
    {
        if (W_CheckNumForName("map31") < 0)
        {
            doom2_next[14] = 16;
        }

        if (gamemission == pack_hacx)
        {
            doom2_next[30] = 16;
            doom2_next[20] = 1;
        }

    }
    else
    {
        if (gamemode == shareware)
        {
            doom_next[0][7] = 11;
        }

        if (gamemode == registered)
        {
            doom_next[2][7] = 11;
        }
        
        doom_next[3][7] = 11;

        if (gameversion == exe_chex)
        {
            doom_next[0][2] = 14;
            doom_next[0][4] = 11;
        }
    }

    if (gamestate != GS_LEVEL && gamestate != GS_INTERMISSION)
    {
        return false;
    }

    if (gamemode == commercial)
    {
        *epsd = gameepisode;
        *map = doom2_next[gamemap-1];
    }
    else
    {
        const int level = doom_next[gameepisode - 1][gamemap - 1];

        *epsd = level / 10;
        *map = level % 10;
    }

    return true;
}

// [PN] Same as G_NextLevel, but actually goes there.
static int G_GotoNextLevel (void)
{
    int epsd, map;

    if (!G_NextLevel(&epsd, &map))
    {
        return false;
    }

    G_DeferedInitNew(gameskill, epsd, map);
    return true;
}

// -----------------------------------------------------------------------------
// [PN] Numeric text input for M_INPT menu items
// -----------------------------------------------------------------------------

static void M_StopNumericInput (void)
{
    numInputEnter = false;
    numInputItem = -1;
    numInputLength = 0;
    numInputString[0] = '\0';
    numInputDesc = NULL;
}

static void M_StartNumericInput (const int itemNum)
{
    const menuitem_t *const item = &currentMenu->menuitems[itemNum];

    // Do not start editing a value the item refuses to change right now,
    // e.g. the framerate limit while the framerate is capped.
    if (item->input == NULL
    || (item->input->enabled && !*item->input->enabled))
    {
        S_StartSound(NULL, sfx_oof);
        return;
    }

    numInputEnter = true;
    numInputItem = itemNum;
    numInputDesc = item->input;
    numInputLength = 0;
    numInputString[0] = '\0';

    // Allow as many digits as the largest value has.
    numInputMaxLength = 1;
    for (int max = numInputDesc->max ; max >= 10 ; max /= 10)
    {
        numInputMaxLength++;
    }

    // Keep the cursor on the item and hide the mouse pointer while typing.
    menu_mouse_allow = false;

    S_StartSound(NULL, sfx_swtchn);
}

static void M_CommitNumericInput (void)
{
    if (numInputString[0] != '\0')
    {
        int value = atoi(numInputString);

        value = BETWEEN(numInputDesc->min, numInputDesc->max, value);
        *numInputDesc->value = value;

        // Let the menu routine normalize the value and apply any side effects.
        currentMenu->menuitems[numInputItem].routine(-1);

        S_StartSound(NULL, sfx_stnmov);
    }

    M_StopNumericInput();
}

// Returns the digit of a key press, or -1 if the key is not a digit.
static int M_NumericKeyToDigit (const int key, const int ch)
{
    if (key >= '0' && key <= '9')
    {
        return key - '0';
    }

    if (key >= KEYN_0 && key <= KEYN_9)
    {
        return key - KEYN_0;
    }

    if (ch >= '0' && ch <= '9')
    {
        return ch - '0';
    }

    return -1;
}

static void M_NumericInputResponder (const event_t *const ev)
{
    if (ev->type == ev_mouse)
    {
        // Right mouse button cancels editing, like Escape.
        if (ev->data1 & 2)
        {
            M_StopNumericInput();
            S_StartSound(NULL, sfx_swtchx);
        }

        return;
    }

    if (ev->type != ev_keydown)
    {
        return;
    }

    const int key = ev->data1;
    const int ch  = ev->data2;

    if (key == KEY_ESCAPE || key == key_menu_abort)
    {
        M_StopNumericInput();
        S_StartSound(NULL, sfx_swtchx);
        return;
    }

    if (key == KEY_ENTER || key == key_menu_forward)
    {
        M_CommitNumericInput();
        return;
    }

    if (key == KEY_BACKSPACE)
    {
        if (numInputLength > 0)
        {
            numInputString[--numInputLength] = '\0';
        }

        return;
    }

    const int digit = M_NumericKeyToDigit(key, ch);

    if (digit >= 0 && numInputLength < numInputMaxLength)
    {
        numInputString[numInputLength++] = '0' + digit;
        numInputString[numInputLength] = '\0';
    }
}


//
// CONTROL PANEL
//


//
// M_Responder
//
boolean M_Responder (event_t* ev)
{
    int             ch;
    int             key;
    int             i;

    static  int     mousewait = 0;
    static  int     mousey = 0;
    static  int     lasty = 0;
    // [JN] Disable menu left/right controls by mouse movement.
    /*
    static  int     mousex = 0;
    static  int     lastx = 0;
    */

    // In testcontrols mode, none of the function keys should do anything
    // - the only key is escape to quit.

    if (testcontrols)
    {
        if (ev->type == ev_quit
        || (ev->type == ev_keydown
        && (ev->data1 == key_menu_activate || ev->data1 == key_menu_quit)))
        {
            I_Quit();
            return true;
        }

        return false;
    }

    // [JN] CRL - optionally don’t ask for quit confirmation.
    if (!crl_confirm_quit)
    {
        if (ev->type == ev_quit || (ev->type == ev_keydown && ev->data1 == key_menu_quit))
        {
            I_Quit();
            return true;
        }
    }

    // "close" button pressed on window?
    if (ev->type == ev_quit)
    {
        // First click on close button = bring up quit confirm message.
        // Second click on close button = confirm quit

        if (menuactive && messageToPrint && messageRoutine == M_QuitResponse)
        {
            M_QuitResponse(key_menu_confirm);
        }
        else
        {
            S_StartSound(NULL, sfx_swtchn);
            M_QuitDOOM(0);
        }

        return true;
    }

    // [PN] Numeric input consumes every event until committed or canceled.
    if (numInputEnter)
    {
        M_NumericInputResponder(ev);
        return true;
    }

    // key is the key pressed, ch is the actual character typed

    ch = 0;
    key = -1;

    if (ev->type == ev_joystick)
    {
        // Simulate key presses from joystick events to interact with the menu.

        if (ev->data3 < 0)
        {
            key = key_menu_up;
            joywait = I_GetTime() + 5;
        }
        else if (ev->data3 > 0)
        {
            key = key_menu_down;
            joywait = I_GetTime() + 5;
        }

        if (ev->data2 < 0)
        {
            key = key_menu_left;
            joywait = I_GetTime() + 2;
        }
        else if (ev->data2 > 0)
        {
            key = key_menu_right;
            joywait = I_GetTime() + 2;
        }

#define JOY_BUTTON_MAPPED(x) ((x) >= 0)
#define JOY_BUTTON_PRESSED(x) (JOY_BUTTON_MAPPED(x) && (ev->data1 & (1 << (x))) != 0)

        if (JOY_BUTTON_PRESSED(joybfire))
        {
            // Simulate a 'Y' keypress when Doom show a Y/N dialog with Fire button.
            if (messageToPrint && messageNeedsInput)
            {
                key = key_menu_confirm;
            }
            // Simulate pressing "Enter" when we are supplying a save slot name
            else if (saveStringEnter)
            {
                key = KEY_ENTER;
            }
            else
            {
                // if selecting a save slot via joypad, set a flag
                if (currentMenu == &SaveDef)
                {
                    joypadSave = true;
                }
                key = key_menu_forward;
            }
            joywait = I_GetTime() + 5;
        }
        if (JOY_BUTTON_PRESSED(joybuse))
        {
            // Simulate a 'N' keypress when Doom show a Y/N dialog with Use button.
            if (messageToPrint && messageNeedsInput)
            {
                key = key_menu_abort;
            }
            // If user was entering a save name, back out
            else if (saveStringEnter)
            {
                key = KEY_ESCAPE;
            }
            else
            {
                key = key_menu_back;
            }
            joywait = I_GetTime() + 5;
        }
        if (JOY_BUTTON_PRESSED(joybmenu))
        {
            key = key_menu_activate;
            joywait = I_GetTime() + 5;
        }
    }
    else
    {
        // [JN] Shows the mouse cursor when moved.
        if ((ev->data2 || ev->data3) && crl_menu_mouse)
        {
            menu_mouse_allow = true;
            menu_mouse_allow_click = false;
        }

        if (ev->type == ev_mouse && mousewait < I_GetTime())
        {
            // [crispy] novert disables controlling the menus with the mouse
            // [JN] Not needed, as menu is fully controllable by mouse wheel and buttons.
            /*
            if (!novert)
            {
                mousey += ev->data3;
            }
            */
            if (mousey < lasty - 30)
            {
                key = key_menu_down;
                mousewait = I_GetTime() + 5;
                mousey = lasty -= 30;
            }
            else if (mousey > lasty + 30)
            {
                key = key_menu_up;
                mousewait = I_GetTime() + 5;
                mousey = lasty += 30;
            }

            // [JN] Disable menu left/right controls by mouse movement.
            /*
            mousex += ev->data2;
            if (mousex < lastx-30)
            {
                key = key_menu_left;
                mousewait = I_GetTime() + 5;
                mousex = lastx -= 30;
            }
            else if (mousex > lastx+30)
            {
                key = key_menu_right;
                mousewait = I_GetTime() + 5;
                mousex = lastx += 30;
            }
            */

            // [JN] Handle mouse bindings before going any farther.
            // Catch only button pressing events, i.e. ev->data1.
            if (MouseIsBinding && ev->data1 && !ev->data2 && !ev->data3)
            {
                M_DoMouseBind(btnToBind, SDL_mouseButton);
                btnToBind = 0;
                MouseIsBinding = false;
                mousewait = I_GetTime() + 5;
                return true;
            }

            if (ev->data1 & 1)
            {
                // [JN] ASAN: do not proceed with menu routine
                // for -1 position, just open up a game menu.
                if (itemOn == -1)
                {
                    return false;
                }

                if (menuactive && currentMenu->menuitems[itemOn].status == STS_SLDR
                &&  crl_menu_mouse)
                {
                    // [JN] Allow repetitive on sliders to move it while mouse movement.
                    menu_mouse_allow_click = true;
                }
                else
                if (!ev->data2 && !ev->data3) // [JN] Do not consider movement as pressing.
                {
                    if (!menuactive && !usergame && !demorecording)
                    {
                        M_StartControlPanel();  // [JN] Open the main menu if the game is not active.
                    }
                    else
                    if (messageToPrint && messageNeedsInput)
                    {
                        key = key_menu_confirm;  // [JN] Confirm by left mouse button.
                    }
                    else
                    {
                        key = key_menu_forward;
                    }
                    mousewait = I_GetTime() + 5;
                }
            }

            if (ev->data1 & 2
            && !ev->data2 && !ev->data3)  // [JN] Do not consider movement as pressing.
            {
                if (!menuactive && !usergame && !demorecording)
                {
                    M_StartControlPanel();  // [JN] Open the main menu if the game is not active.
                }
                else
                if (messageToPrint && messageNeedsInput)
                {
                    key = key_menu_abort;  // [JN] Cancel by right mouse button.
                }
                else
                if (saveStringEnter)
                {
                    key = key_menu_abort;
                    saveStringEnter = 0;
                    M_ReadSaveStrings();  // [JN] Reread save strings after cancelation.
                }
                else
                {
                    key = key_menu_back;
                }
                mousewait = I_GetTime() + 1;
            }

            // [JN] Scrolls through menu item values or navigates between pages.
            if (ev->data1 & (1 << 4) && menuactive)  // Wheel down
            {
                if (!crl_menu_mouse)
                {
                    // [PN] Mouse control is off, so move the cursor down
                    // one line instead of adjusting the value under cursor.
                    M_ID_WheelMenuNavigate(true);
                }
                else
                if (itemOn == -1
                || (currentMenu->ScrollAR && !saveStringEnter && !KbdIsBinding))
                {
                    M_ScrollPages(1);
                }
                else
                if (currentMenu->menuitems[itemOn].status > 1)
                {
                    // Scroll menu item backward normally, or forward for STS_MUL2
                    currentMenu->menuitems[itemOn].routine(currentMenu->menuitems[itemOn].status != STS_MUL2 ? 0 : 1);
                    S_StartSound(NULL, sfx_stnmov);
                }
                mousewait = I_GetTime();
            }
            else
            if (ev->data1 & (1 << 3) && menuactive)  // Wheel up
            {
                if (!crl_menu_mouse)
                {
                    // [PN] Mouse control is off, so move the cursor up
                    // one line instead of adjusting the value under cursor.
                    M_ID_WheelMenuNavigate(false);
                }
                else
                if (itemOn == -1
                || (currentMenu->ScrollAR && !saveStringEnter && !KbdIsBinding))
                {
                    M_ScrollPages(0);
                }
                else
                if (currentMenu->menuitems[itemOn].status > 1)
                {
                    // Scroll menu item forward normally, or backward for STS_MUL2
                    currentMenu->menuitems[itemOn].routine(currentMenu->menuitems[itemOn].status != STS_MUL2 ? 1 : 0);
                    S_StartSound(NULL,sfx_stnmov);
                }
                mousewait = I_GetTime();
            }
        }
        else
        {
            if (ev->type == ev_keydown)
            {
                key = ev->data1;
                ch = ev->data2;
                // [JN] Hide mouse cursor by pressing a key.
                menu_mouse_allow = false;
            }
        }
    }

    if (key == -1)
        return false;

    // Save Game string input
    if (saveStringEnter)
    {
        switch(key)
        {
            case KEY_BACKSPACE:
                if (saveCharIndex > 0)
                {
                    saveCharIndex--;
                    savegamestrings[saveSlot][saveCharIndex] = 0;
                }
                break;

            case KEY_ESCAPE:
                saveStringEnter = 0;
                I_StopTextInput();
                M_StringCopy(savegamestrings[saveSlot], saveOldString, SAVESTRINGSIZE);
                break;

            case KEY_ENTER:
                saveStringEnter = 0;
                I_StopTextInput();
                if (savegamestrings[saveSlot][0])
                    M_DoSave(saveSlot);
                break;

            default:
                // Savegame name entry. This is complicated.
                // Vanilla has a bug where the shift key is ignored when entering
                // a savegame name. If vanilla_keyboard_mapping is on, we want
                // to emulate this bug by using ev->data1. But if it's turned off,
                // it implies the user doesn't care about Vanilla emulation:
                // instead, use ev->data3 which gives the fully-translated and
                // modified key input.

                if (ev->type != ev_keydown)
                {
                    break;
                }
                if (vanilla_keyboard_mapping)
                {
                    ch = ev->data1;
                }
                else
                {
                    ch = ev->data3;
                }

                ch = toupper(ch);

                if (ch != ' '
                && (ch - HU_FONTSTART < 0 || ch - HU_FONTSTART >= HU_FONTSIZE))
                {
                    break;
                }

                if (ch >= 32 && ch <= 127
                && saveCharIndex < SAVESTRINGSIZE - 1
                && M_StringWidth(savegamestrings[saveSlot]) < (SAVESTRINGSIZE - 2) * 8)
                {
                    savegamestrings[saveSlot][saveCharIndex++] = ch;
                    savegamestrings[saveSlot][saveCharIndex] = 0;
                }
                break;
        }
        return true;
    }

    // Take care of any messages that need input
    if (messageToPrint)
    {
        if (messageNeedsInput)
        {
             // [JN] Allow to exclusevely confirm quit game by pressing F10 again.
            if (key == key_menu_quit && messageRoutine == M_QuitResponse)
            {
                I_Quit ();
                return true;
            }

            if (key != ' ' && key != KEY_ESCAPE
            &&  key != key_menu_confirm && key != key_menu_abort
            // [JN] Allow to confirm nightmare, end game and quit by pressing Enter.
            && key != key_menu_forward)
            {
                return false;
            }
        }

        menuactive = messageLastMenuActive;
        messageFillBG = false;
        messageToPrint = 0;
        if (messageRoutine)
            messageRoutine(key);

        // [JN] Do not close Save/Load menu after deleting a savegame.
        if (currentMenu != &SaveDef && currentMenu != &LoadDef
        // [JN] Do not close Options menu after pressing "N" in End Game.
        &&  currentMenu != &CRLDef_Main
        // [JN] Do not close bindings menu keyboard/mouse binds reset.
        &&  currentMenu != &CRLDef_Keybinds_9 && currentMenu != &CRLDef_MouseBinds)
        {
            menuactive = false;
        }
        S_StartSound(NULL, sfx_swtchx);
        return true;
    }

    // [JN] Handle keyboard bindings:
    if (KbdIsBinding)
    {
        if (ev->type == ev_mouse)
        {
            // Reject mouse buttons, but keep binding active.
            return false;
        }

        if (key == KEY_ESCAPE)
        {
            // Pressing ESC will cancel binding and leave key unchanged.
            keyToBind = 0;
            KbdIsBinding = false;
            return false;
        }
        else
        {
            M_DoBind(keyToBind, key);
            keyToBind = 0;
            KbdIsBinding = false;
            return true;
        }
    }

    // [JN] Disallow keyboard pressing and stop binding
    // while mouse binding is active.
    if (MouseIsBinding)
    {
        if (ev->type != ev_mouse)
        {
            btnToBind = 0;
            MouseIsBinding = false;
            return false;
        }
    }

    if ((devparm && (key == key_menu_help || key == key_menu_help2))
    || (key != 0 && (key == key_menu_screenshot || key == key_menu_screenshot2)))
    {
        S_StartSound(NULL, sfx_tink);    // [JN] Add audible feedback
        G_ScreenShot();
        return true;
    }

    // [PN] Clean screenshot.
    if (key != 0 && (key == key_menu_cleanshot || key == key_menu_cleanshot2))
    {
        R_SetViewSize(13, detailLevel);
        S_StartSound(NULL, sfx_tink);
        cleanshot_pending = true;
        return true;
    }

    // F-Keys
    if (!menuactive && !chatmodeon)
    {
        if (key == key_menu_decscreen)      // Screen size down
        {
            if (automapactive)
                return false;
            M_SizeDisplay(0);
            return true;
        }
        else if (key == key_menu_incscreen) // Screen size up
        {
            if (automapactive)
                return false;
            M_SizeDisplay(1);
            return true;
        }
        else if (key == key_menu_help || key == key_menu_help2)     // Help key
        {
            M_StartControlPanel ();

            if (gameversion >= exe_ultimate)
              currentMenu = &ReadDef2;
            else
              currentMenu = &ReadDef1;

            itemOn = 0;
            S_StartSound(NULL, sfx_swtchn);
            return true;
        }
        else if (key == key_menu_save || key == key_menu_save2)     // Save
        {
            M_StartControlPanel();
            S_StartSound(NULL, sfx_swtchn);
            M_SaveGame(0);
            return true;
        }
        else if (key == key_menu_load || key == key_menu_load2)     // Load
        {
            M_StartControlPanel();
            S_StartSound(NULL, sfx_swtchn);
            M_LoadGame(0);
            return true;
        }
        else if (key == key_menu_volume || key == key_menu_volume2)   // Sound Volume
        {
            M_StartControlPanel ();
            currentMenu = &SoundDef;
            itemOn = currentMenu->lastOn;
            S_StartSound(NULL, sfx_swtchn);
            return true;
        }
        else if (key == key_menu_detail || key == key_menu_detail2)   // Detail toggle
        {
            M_ChangeDetail(0);
            S_StartSound(NULL, sfx_swtchn);
            return true;
        }
        else if (key == key_menu_qsave || key == key_menu_qsave2)    // Quicksave
        {
            S_StartSound(NULL, sfx_swtchn);
            M_QuickSave();
            return true;
        }
        else if (key == key_menu_endgame || key == key_menu_endgame2)  // End game
        {
            S_StartSound(NULL, sfx_swtchn);
            M_EndGame(0);
            return true;
        }
        else if (key == key_menu_messages || key == key_menu_messages2) // Toggle messages
        {
            M_ChangeMessages(0);
            S_StartSound(NULL, sfx_swtchn);
            return true;
        }
        else if (key == key_menu_qload || key == key_menu_qload2)    // Quickload
        {
            S_StartSound(NULL, sfx_swtchn);
            M_QuickLoad();
            return true;
        }
        else if (key == key_menu_quit || key == key_menu_quit2)     // Quit DOOM
        {
            S_StartSound(NULL, sfx_swtchn);
            M_QuitDOOM(0);
            return true;
        }
        // [PN] Go to previous level.
        else if ((singleplayer) && key != 0 && (key == key_crl_prevlevel || key == key_crl_prevlevel2))
        {
            if (G_GotoPrevLevel())
            return true;
        }
        // [crispy] those two can be considered as shortcuts for the IDCLEV cheat
        // and should be treated as such, i.e. add "if (!netgame)"
        // [JN] Hovewer, allow while multiplayer demos.
        else if ((!netgame || netdemo) && key != 0 && (key == key_crl_reloadlevel || key == key_crl_reloadlevel2))
        {
            if (demoplayback)
            {
                if (demowarp)
                {
                    // [JN] Enable screen render back before replaying.
                    nodrawers = false;
                    singletics = false;
                }
                // [JN] Replay demo lump or file.
                G_DoPlayDemo();
                return true;
            }
            else
            if (G_ReloadLevel())
            return true;
        }
        else if ((!netgame || netdemo) && key != 0 && (key == key_crl_nextlevel || key == key_crl_nextlevel2))
        {
            if (demoplayback)
            {
                // [JN] Go to next level.
                demo_gotonextlvl = true;
                G_DemoGoToNextLevel(true);
                return true;
            }
            else
            if (G_GotoNextLevel())
            return true;
        }
    }

    // [JN] Allow to change gamma while active menu.
    if (key == key_menu_gammad || key == key_menu_gammad2
    ||  key == key_menu_gamma  || key == key_menu_gamma2)
    {
        const int dir = (key == key_menu_gamma || key == key_menu_gamma2) ? 1 /*right*/ : 0 /*left*/;

        crl_gamma = M_INT_Slider(crl_gamma, 0, 14, dir, false);
        CRL_SetMessage(&players[consoleplayer], DEH_String(gammalvls[crl_gamma][0]), false, NULL);
        CRL_ReloadPalette();
        return true;
    }

    // Pop-up menu?
    if (!menuactive)
    {
        if (key == key_menu_activate || key == key_crl_menu || key == key_crl_menu2)
        {
            M_StartControlPanel ();
            
            // RestlessRodent - Spawn CRL menu
            if (key == key_crl_menu || key == key_crl_menu2)
            {
                M_SetupNextMenu(PanelMenus[Panel_Cur]);
            }
            
            S_StartSound(NULL, sfx_swtchn);
            return true;
        }
        return false;
    }
    else
    {
        // [JN] Deactivate CRL menu by pressing ~ key again.
        if (key == key_crl_menu || key == key_crl_menu2)
        {
            currentMenu->lastOn = itemOn;
            M_ClearMenus();
            S_StartSound(NULL, sfx_swtchx);
            return true;
        }
    }

    // Keys usable within menu

    if (key == key_menu_down)
    {
        // [PN] Move down to the next available item
        do
        {
            itemOn = (itemOn + 1) % currentMenu->numitems;
        } while (currentMenu->menuitems[itemOn].status == STS_SKIP);

        S_StartSound(NULL, sfx_pstop);
        return true;
    }
    else if (key == key_menu_up)
    {
        // [JN] Current menu item was hidden while mouse controls,
        // so move cursor to last one menu item by pressing "up" key.
        if (itemOn == -1)
        {
            itemOn = currentMenu->numitems;
        }

        // [PN] Move back up to the previous available item
        do
        {
            itemOn = (itemOn == 0) ? currentMenu->numitems - 1 : itemOn - 1;
        } while (currentMenu->menuitems[itemOn].status == STS_SKIP);

        S_StartSound(NULL, sfx_pstop);
        return true;
    }
    else if (key == key_menu_activate)
    {
        // [JN] If ESC key behaviour is set to "go back":
        if (crl_menu_esc_key)
        {
            if (currentMenu == &MainDef || currentMenu == &SoundDef
            ||  currentMenu == &LoadDef || currentMenu == &SaveDef)
            {
                goto crl_close_menu;  // [JN] Close menu imideatelly.
            }
            else
            {
                goto crl_prev_menu;   // [JN] Go to previous menu.
            }
        }
        else
        {
            crl_close_menu:
            // Deactivate menu
            currentMenu->lastOn = itemOn;
            M_ClearMenus();
            S_StartSound(NULL, sfx_swtchx);
        }
        return true;
    }
    else if (key == key_menu_back)
    {
        crl_prev_menu:
        // Go back to previous menu

        currentMenu->lastOn = itemOn;
        if (currentMenu->prevMenu)
        {
            currentMenu = currentMenu->prevMenu;
            M_Reset_Line_Glow();
            itemOn = currentMenu->lastOn;
            S_StartSound(NULL, sfx_swtchn);
            // [JN] Update mouse cursor position.
            M_ID_MenuMouseControl();
        }
        // [JN] Close menu if pressed "back" in Doom main or CRL main menu.
        else
        if (currentMenu == &MainDef || currentMenu == &CRLDef_Main)
        {
            S_StartSound(NULL, sfx_swtchx);
            M_ClearMenus();
        }
        return true;
    }
    else if (key == key_menu_left)
    {
        // [JN] Go to previous-left menu by pressing Left Arrow.
        if (currentMenu->ScrollAR || itemOn == -1)
        {
            M_ScrollPages(false);
            return true;
        }
        // Slide slider left

        if (currentMenu->menuitems[itemOn].routine
        &&  currentMenu->menuitems[itemOn].status > STS_SWTC)
        {
            currentMenu->menuitems[itemOn].routine(0);
        }
        return true;
    }
    else if (key == key_menu_right)
    {
        // [JN] Go to next-right menu by pressing Right Arrow.
        if (currentMenu->ScrollAR || itemOn == -1)
        {
            M_ScrollPages(true);
            return true;
        }
        // Slide slider right

        if (currentMenu->menuitems[itemOn].routine
        &&  currentMenu->menuitems[itemOn].status > STS_SWTC)
        {
            currentMenu->menuitems[itemOn].routine(1);
        }
        return true;
    }
    else if (key == key_menu_forward && itemOn != -1)
    {
        // Activate menu item

        if (currentMenu->menuitems[itemOn].routine
        &&  currentMenu->menuitems[itemOn].status)
        {
            currentMenu->lastOn = itemOn;
            if (currentMenu->menuitems[itemOn].status == STS_INPT)
            {
                // [PN] Enter or left click starts typing the value.
                M_StartNumericInput(itemOn);
            }
            else
            if (currentMenu->menuitems[itemOn].status == STS_MUL1
            ||  currentMenu->menuitems[itemOn].status == STS_MUL2)
            {
                currentMenu->menuitems[itemOn].routine(1);      // right arrow
                S_StartSound(NULL, sfx_stnmov);
            }
            else
            {
                currentMenu->menuitems[itemOn].routine(itemOn);
                S_StartSound(NULL, sfx_pistol);
            }
        }
        return true;
    }
    // [crispy] delete a savegame
    else if (key == key_menu_del)
    {
        if (currentMenu == &LoadDef || currentMenu == &SaveDef)
        {
            if (LoadMenu[itemOn].status)
            {
                currentMenu->lastOn = itemOn;
                M_ConfirmDeleteGame();
                return true;
            }
            else
            {
                return true;
            }
        }
        // [JN] ...or clear key bind.
        else
        if (currentMenu == &CRLDef_Keybinds_1 || currentMenu == &CRLDef_Keybinds_2
        ||  currentMenu == &CRLDef_Keybinds_3 || currentMenu == &CRLDef_Keybinds_4
        ||  currentMenu == &CRLDef_Keybinds_5 || currentMenu == &CRLDef_Keybinds_6
        ||  currentMenu == &CRLDef_Keybinds_7 || currentMenu == &CRLDef_Keybinds_8
        ||  currentMenu == &CRLDef_Keybinds_9)
        {
            M_ClearBind(itemOn);
            return true;
        }
        // [JN] ...or clear mouse bind.
        else
        if (currentMenu == &CRLDef_MouseBinds)
        {
            M_ClearMouseBind(itemOn);
            return true;
        }
    }
    // [JN] Go to previous-left menu by pressing Page Up key.
    else if (key == KEY_PGUP)
    {
        if (currentMenu->ScrollPG)
        {
            M_ScrollPages(false);
        }
    }
    // [JN] Go to next-right menu by pressing Page Down key.
    else if (key == KEY_PGDN)
    {
        if (currentMenu->ScrollPG)
        {
            M_ScrollPages(true);
        }
    }

    // Keyboard shortcut?
    // Vanilla Doom has a weird behavior where it jumps to the scroll bars
    // when the certain keys are pressed, so emulate this.

    else if (ch != 0 || IsNullKey(key))
    {
        for (i = itemOn+1;i < currentMenu->numitems;i++)
        {
            if (currentMenu->menuitems[i].alphaKey == ch)
            {
                itemOn = i;
                S_StartSound(NULL, sfx_pstop);
                return true;
            }
        }

        for (i = 0;i <= itemOn;i++)
        {
            if (currentMenu->menuitems[i].alphaKey == ch)
            {
                itemOn = i;
                S_StartSound(NULL, sfx_pstop);
                return true;
            }
        }
    }

    return false;
}



//
// M_StartControlPanel
//
void M_StartControlPanel (void)
{
    // intro might call this repeatedly
    if (menuactive)
	return;
    
    menuactive = 1;
    currentMenu = &MainDef;         // JDC
    M_Reset_Line_Glow();
    itemOn = currentMenu->lastOn;   // JDC
    // [JN] Disallow menu items highlighting initially to prevent
    // cursor jumping. It will be allowed by mouse movement.
    menu_mouse_allow = false;
}

// -----------------------------------------------------------------------------
// M_ID_MenuMouseControl
//  [PN/JN] Set menu cursor position under the mouse cursor.
// -----------------------------------------------------------------------------

static void M_ID_MenuMouseControl (void)
{
    // Skip if mouse control disabled or any binding is active
    if (!menu_mouse_allow || KbdIsBinding || MouseIsBinding /*|| GamepadIsBinding*/)
        return;

    // Precompute scaled horizontal boundaries for the entire menu
    const int left = (currentMenu->x);
    const int right = (SCREENWIDTH - currentMenu->x);

    // Determine line height based on font size
    const int line_height = currentMenu->smallFont ? CRL_MENU_LINEHEIGHT_SMALL : LINEHEIGHT;
    const int slider_height = currentMenu->smallFont ? 3 : 2;
    const int scaled_line_height = line_height;
    const int base_y = currentMenu->y;

    // Quick reject: mouse outside horizontal bounds or above menu
    if (menu_mouse_x < left || menu_mouse_x > right || menu_mouse_y < base_y)
    {
        itemOn = -1;
        return;
    }

    // Approximate bottom boundary – if mouse is far below, reject early
    const int max_bottom_estimate = base_y + currentMenu->numitems * scaled_line_height;
    if (menu_mouse_y > max_bottom_estimate)
    {
        itemOn = -1;
        return;
    }

    // Reset selection; will be set if cursor is over an item
    itemOn = -1;

    // Scan menu items from top to bottom
    for (int i = 0; i < currentMenu->numitems; ++i)
    {
        // Skip items that cannot be selected (STS_SKIP = -1)
        if (currentMenu->menuitems[i].status == -1)
            continue;

        // Sliders occupy three lines, normal items one line
        const int mn_lines = (currentMenu->menuitems[i].status == STS_SLDR) ? slider_height : 1;
        const int mn_top = base_y + i * scaled_line_height;
        const int mn_bottom = mn_top + mn_lines * scaled_line_height;

        // If mouse is above current item, further items are even lower - stop scan
        if (menu_mouse_y < mn_top)
            break;

        // Check vertical overlap
        if (menu_mouse_y <= mn_bottom)
        {
            itemOn = i;
            break; // Found the topmost item under cursor (items don't overlap vertically)
        }
    }
}

// -----------------------------------------------------------------------------
// M_ID_WheelMenuNavigate
//  [PN] Step the menu cursor by one line with the mouse wheel.
//  Used when mouse menu control is disabled, so the wheel can't
//  adjust values by position (it operates on the cursor instead).
// -----------------------------------------------------------------------------

static void M_ID_WheelMenuNavigate (boolean direction)
{
    // Same as pressing "down" or "up" key.
    const int key = direction ? key_menu_down : key_menu_up;

    if (key == key_menu_down)
    {
        do
        {
            itemOn = (itemOn + 1) % currentMenu->numitems;
        } while (currentMenu->menuitems[itemOn].status == STS_SKIP);
    }
    else
    {
        // [JN] Current menu item was hidden while mouse controls,
        // so move cursor to last one menu item by pressing "up" key.
        if (itemOn == -1)
        {
            itemOn = currentMenu->numitems;
        }

        do
        {
            itemOn = (itemOn == 0) ? currentMenu->numitems - 1 : itemOn - 1;
        } while (currentMenu->menuitems[itemOn].status == STS_SKIP);
    }

    // Restart the cursor glow animation, so the move is visible.
    skullAnimCounter = 10;

    S_StartSound(NULL, sfx_pstop);
}

// -----------------------------------------------------------------------------
// M_ID_HandleSliderMouseControl
//  [PN/JN] Handle slider position setting under the mouse cursor.
// -----------------------------------------------------------------------------

inline static void M_ID_HandleSliderMouseControl (int x, int y, int width, void *value, boolean is_float, float min, float max)
{
    // Ignore if mouse clicks are not allowed (prevents multiple adjustments)
    if (!menu_mouse_allow_click)
        return;

    // Adjust slider boundaries to account for screen resolution and widescreen offset
    const int adj_x = x;
    const int adj_y = y;
    const int adj_width = width;
    const int adj_height = LINEHEIGHT;

    // Verify mouse is within slider boundaries and current item is actually a slider
    const menuitem_t *const item = &currentMenu->menuitems[itemOn];
    if (menu_mouse_x < adj_x - 8 || menu_mouse_x > adj_x + adj_width + 8
    ||  menu_mouse_y < adj_y || menu_mouse_y > adj_y + adj_height
    ||  item->status != STS_SLDR)
        return;

    // [PN] Map the cursor onto the actual span of the slider dot, not onto the
    // whole widget: the dot for value v sits at x + 8 + v * 8, and the middle
    // cells before it are 8 pixels each.
    const float normalized = (float)(menu_mouse_x - adj_x) / (float)adj_width;
    const float range = max - min;
    boolean value_changed = false;

    // Update the actual value based on cursor position and data type
    if (is_float)
    {
        float *v = (float *)value;
        const float old_value = *v;
        *v = min + normalized * range;
        if (*v < min) *v = min;
        if (*v > max) *v = max;
        value_changed = (old_value != *v);
    }
    else
    {
        int *v = (int *)value;
        const int old_value = *v;

        // [PN] Snap to the nearest slider cell, so the dot lands where the
        // cursor points instead of trailing half a cell behind it.
        *v = min + (int) (normalized * range + 0.5f);
        if (*v < (int) min) *v = (int) min;
        if (*v > (int) max) *v = (int) max;
        value_changed = (old_value != *v);
    }

    // Execute the item's routine to handle any side effects
    // and prevent multiple clicks from processing in the same frame
    item->routine(-1);
    menu_mouse_allow_click = false;

    // Provide audio feedback only if the value actually changed
    if (value_changed)
        S_StartSound(NULL, sfx_stnmov);
}

// Display OPL debug messages - hack for GENMIDI development.

static void M_DrawOPLDev(void)
{
    char debug[1024];
    char *curr, *p;
    int line;

    I_OPL_DevMessages(debug, sizeof(debug));
    curr = debug;
    line = 0;

    for (;;)
    {
        p = strchr(curr, '\n');

        if (p != NULL)
        {
            *p = '\0';
        }

        M_WriteText(0, line * 8, curr, NULL);
        ++line;

        if (p == NULL)
        {
            break;
        }

        curr = p + 1;
    }
}

//
// M_Drawer
// Called after the view has been rendered,
// but before it has been blitted.
//
void M_Drawer (void)
{
    static short	x;
    static short	y;
    unsigned int	i;
    unsigned int	max;
    char		string[80];
    const char *name;
    int			start;

    // [JN] Shade background while active menu.
    if (menuactive)
    {
        // Temporary unshade while changing certain settings.
        if (shade_wait < I_GetTime())
        {
            M_ShadeBackground();
        }
        // Always redraw status bar background.
        st_fullupdate = true;
    }

    // [JN] Certain messages (binds reset) needs background filling.
    if (messageFillBG)
    {
        M_FillBackground();
    }

    // Horiz. & Vertically center string and print it.
    if (messageToPrint)
    {
	start = 0;
	y = SCREENHEIGHT/2 - M_StringHeight(messageString) / 2;
	while (messageString[start] != '\0')
	{
	    int foundnewline = 0;

            for (i = 0; i < strlen(messageString + start); i++)
            {
                if (messageString[start + i] == '\n')
                {
                    M_StringCopy(string, messageString + start,
                                 sizeof(string));
                    if (i < sizeof(string))
                    {
                        string[i] = '\0';
                    }

                    foundnewline = 1;
                    start += i + 1;
                    break;
                }
            }

            if (!foundnewline)
            {
                M_StringCopy(string, messageString + start, sizeof(string));
                start += strlen(string);
            }

	    x = SCREENWIDTH/2 - M_StringWidth(string) / 2;
	    M_WriteText(x, y, string, NULL);
	    y += SHORT(hu_font[0]->height);
	}

	return;
    }

    if (opldev)
    {
        M_DrawOPLDev();
    }

    if (!menuactive)
    {
	menu_mouse_allow = false;  // [JN] Disallow cursor if menu is not active.
	return;
    }

    if (currentMenu->routine)
	currentMenu->routine();         // call Draw routine
    
    // DRAW MENU
    x = currentMenu->x;
    y = currentMenu->y;
    max = currentMenu->numitems;

    if (currentMenu->smallFont)
    {
        // [JN] Draw glowing * symbol.
        if (itemOn != -1)
        M_WriteText(x - CRL_MENU_CURSOR_OFFSET, y + itemOn * CRL_MENU_LINEHEIGHT_SMALL, "*",
                    M_Cursor_Glow(cursor_tics));

        for (i = 0 ; i < max ; i++)
        {
            M_WriteText (x, y, currentMenu->menuitems[i].name,
                         M_Small_Line_Glow(currentMenu->menuitems[i].tics));
            y += CRL_MENU_LINEHEIGHT_SMALL;
        }
    }
    else
    {
        // DRAW SKULL
        if (itemOn != -1)
        V_DrawShadowedPatch(x + SKULLXOFF, currentMenu->y - 5 + itemOn*LINEHEIGHT,
                            W_CacheLumpName(DEH_String(skullName[whichSkull]), PU_CACHE));

        for (i = 0 ; i < max ; i++)
        {
            name = DEH_String(currentMenu->menuitems[i].name);

            if (name[0])
            {
                dp_translation = M_Big_Line_Glow(currentMenu->menuitems[i].tics);
                V_DrawShadowedPatch(x, y, W_CacheLumpName(name, PU_CACHE));
                dp_translation = NULL;
            }
            y += LINEHEIGHT;
        }
    }
}


//
// M_ClearMenus
//
static void M_ClearMenus (void)
{
    M_StopNumericInput();
    menuactive = 0;
    menu_mouse_allow = false;  // [JN] Hide cursor on closing menu.
}




//
// M_SetupNextMenu
//
static void M_SetupNextMenu(menu_t *menudef)
{
    M_StopNumericInput();
    currentMenu = menudef;
    M_Reset_Line_Glow();
    itemOn = currentMenu->lastOn;
    // [JN] Update mouse cursor position.
    M_ID_MenuMouseControl();
}


//
// M_Ticker
//
void M_Ticker (void)
{
    if (menuactive == false)
    {
        return;
    }

    // [JN] Call the menu control routine for mouse input.
    // [PN] Not while typing: the selection must stay on the edited item.
    if (!numInputEnter)
    {
        M_ID_MenuMouseControl();
    }

    if (--skullAnimCounter <= 0)
    {
	whichSkull ^= 1;
	skullAnimCounter = 8;
    }

    // [JN] Menu glowing animation:
    if (!numInputEnter)
    {
        cursor_tics += cursor_direction ? -1 : +1;

        if      (cursor_tics ==  8) cursor_direction = true;   // Brightening
        else if (cursor_tics == -8) cursor_direction = false;  // Darkening
    }

    // [JN] Menu item fading effect:
    // Keep menu item bright or decrease tics for fading effect.
    for (int i = 0 ; i < currentMenu->numitems ; i++)
    {
        if (crl_menu_highlight == 1)
        {
            currentMenu->menuitems[i].tics =
                (itemOn == i) ? 5 : 0;
        }
        else
        if (crl_menu_highlight == 2)
        {
            currentMenu->menuitems[i].tics = (itemOn == i) ? 5 :
                (currentMenu->menuitems[i].tics > 0 ? currentMenu->menuitems[i].tics - 1 : 0);
        }
        else
        {
            currentMenu->menuitems[i].tics = 0;
        }
    }
}


//
// M_Init
//
void M_Init (void)
{
    currentMenu = &MainDef;
    menuactive = 0;
    itemOn = currentMenu->lastOn;
    whichSkull = 0;
    skullAnimCounter = 10;
    messageToPrint = 0;
    messageString = NULL;
    messageLastMenuActive = menuactive;
    quickSaveSlot = -1;

    // [PN] Initialize numeric input functions.
    M_StopNumericInput();
    M_CRL_Misc_ShotSetup_SyncInput();

    // [JN] CRL - player is always local, "console" player.
    player = &players[consoleplayer];

    // [JN] CRL - set cursor position in skill menu to default skill level.
    NewDef.lastOn = crl_default_skill;

    // Here we could catch other version dependencies,
    //  like HELP1/2, and four episodes.

    // The same hacks were used in the original Doom EXEs.

    if (gameversion >= exe_ultimate)
    {
        MainMenu[readthis].routine = M_ReadThis2;
        ReadDef2.prevMenu = NULL;
    }

    if (gameversion >= exe_final && gameversion <= exe_final2)
    {
        ReadDef2.routine = M_DrawReadThisCommercial;
    }

    if (gamemode == commercial)
    {
        MainMenu[readthis] = MainMenu[quitdoom];
        MainDef.numitems--;
        MainDef.y += 8;
        NewDef.prevMenu = &MainDef;
        ReadDef1.routine = M_DrawReadThisCommercial;
        ReadDef1.x = 330;
        ReadDef1.y = 165;
        ReadMenu1[rdthsempty1].routine = M_FinishReadThis;
    }

    // Versions of doom.exe before the Ultimate Doom release only had
    // three episodes; if we're emulating one of those then don't try
    // to show episode four. If we are, then do show episode four
    // (should crash if missing).
    if (gameversion < exe_ultimate)
    {
        EpiDef.numitems--;
    }
    // chex.exe shows only one episode.
    else if (gameversion == exe_chex)
    {
        EpiDef.numitems = 1;
    }

    // [JN] Older verions of Doom Shareware does not have M_NMARE patch,
    // so Nightmare is not available (at least in game menu).
    if (W_CheckNumForName(DEH_String("M_NMARE")) < 0)
    {
        NewDef.numitems--;
    }

    opldev = M_CheckParm("-opldev") > 0;
}

// [crispy] delete a savegame
static char *savegwarning;
static void M_ConfirmDeleteGameResponse (int key)
{
	free(savegwarning);

	if (key == key_menu_confirm)
	{
		char name[256];

		M_StringCopy(name, P_SaveGameFile(itemOn), sizeof(name));
		remove(name);

		if (itemOn == quickSaveSlot)
			quickSaveSlot = -1;

		M_ReadSaveStrings();
	}
}

void M_ConfirmDeleteGame (void)
{
	savegwarning =
	M_StringJoin("delete savegame\n\n", "\"", savegamestrings[itemOn], "\"", " ?\n\n",
	             PRESSYN, NULL);

	M_StartMessage(savegwarning, M_ConfirmDeleteGameResponse, true);
	messageToPrint = 2;
	S_StartSound(NULL,sfx_swtchn);
}


// =============================================================================
//
//                 [JN/PN] Keyboard and mouse binding routines.
//                   Drawing, coloring, checking and binding.
//
// =============================================================================

enum {
    keyboard,
    mouse,
};

static struct {
    int key;
    char *name;
} key_names[] = KEY_NAMES_ARRAY;

static char *M_MakeBindName (int itemSetOn, int key, int type)
{
    if (itemOn == itemSetOn && (KbdIsBinding || MouseIsBinding))
    {
        return "?";  // Means binding now
    }
    else
    {
        if (type == keyboard)
        {
            for (int i = 0; (size_t)i < arrlen(key_names); ++i)
            {
                if (key_names[i].key == key)
                    return key_names[i].name;
            }
            return "---";  // Means empty
        }
        else
        {
            char  num[8]; 

            M_snprintf(num, 8, "%d", key + 1);
            char *other_button = M_StringJoin("BTN", num, NULL);

            switch (key)
            {
                case -1:  return  "---";         break;  // Means empty
                case  0:  return  "LEFT";        break;
                case  1:  return  "RIGHT";       break;
                case  2:  return  "MIDDLE";      break;
                case  3:  return  "WHLUP";       break;
                case  4:  return  "WHLDN";       break;
                default:  return  other_button;  break;
            }
        }
    }
}

static char *M_NameBind (int itemSetOn, int key1, int key2, int type)
{
    static char buf[32];
    const int empty_val = (type == keyboard ? 0 : -1);

    // Binding right now
    if (itemOn == itemSetOn && (KbdIsBinding || MouseIsBinding))
        return "?";

    // Both empty
    if (key1 == empty_val && key2 == empty_val)
        return "---";

    // Only one bind
    if (key2 == empty_val) return M_MakeBindName(itemSetOn, key1, type);
    if (key1 == empty_val) return M_MakeBindName(itemSetOn, key2, type);

    // Both binds
    const char *a = M_MakeBindName(itemSetOn, key1, type);
    const char *b = M_MakeBindName(itemSetOn, key2, type);
    M_snprintf(buf, sizeof(buf), "%s OR %s", a, b);
    return buf;
}

static void M_DoBindAction (int *slot1, int *slot2, int key, int type)
{
    const int empty_val = (type == keyboard ? 0 : -1);

    // [PN] 0) Ignore "empty" keys just in case
    if (key == empty_val)
    {
        return;
    }

    // [PN] 1) Toggle: re-binding the same key removes it
    if (*slot1 == key)
    {
        // clear primary slot and compact in-place: move alt -> primary
        *slot1 = empty_val;
        if (*slot2 != empty_val)
        {
            *slot1 = *slot2;
            *slot2 = empty_val;
        }
        return;
    }
    if (*slot2 == key)
    {
        // clear only the alt slot
        *slot2 = empty_val;
        return;
    }

    // [PN] 2) Global de-dup: remove this key from all other actions (both slots)
    if (type == keyboard) M_CheckBind(key);
    else                  M_CheckMouseBind(key);

    // [PN] 3) Assign: to first empty; if both occupied, overwrite alt
    if (*slot1 == empty_val)      *slot1 = key;
    else if (*slot2 == empty_val) *slot2 = key;
    else                          *slot2 = key;
}

// -----------------------------------------------------------------------------
// M_DrawBindFooter
//  Draw footer in key binding pages with numeration.
// -----------------------------------------------------------------------------

static void M_DrawBindFooter (char *pagenum, boolean drawPages)
{
    const char *string = "PRESS ENTER TO BIND, DEL TO CLEAR";

    if (drawPages)
    {
        M_WriteTextCentered(171, string, cr[CR_MENU_DARK1]);
        M_WriteText(CRL_MENU_LEFTOFFSET, 180, "< PGUP", cr[CR_MENU_DARK3]);
        M_WriteTextCentered(180, M_StringJoin("PAGE ", pagenum, "/9", NULL), cr[CR_MENU_DARK2]);
        M_WriteText(SCREENWIDTH - CRL_MENU_LEFTOFFSET - M_StringWidth("PGDN >"), 180, "PGDN >", cr[CR_MENU_DARK3]);
    }
    else
    {
        M_WriteTextCentered(180, string, cr[CR_MENU_DARK1]);
    }
}


// =============================================================================
//
//                            Keyboard binding routines
//
// =============================================================================

typedef enum
{
    KBS_GLOBAL,
    KBS_AUTOMAP_ONLY,
    KBS_SENDTO_ONLY,
} keybind_scope_t;

typedef struct
{
    int bindnum;
    const menu_t *menu;
    int item;
    int *slot1;
    int *slot2;
    int default1;
    int default2;
    keybind_scope_t scope;
} KeyBindEntry_t;

#define KEYBIND_ENTRY(bindnum, menu_ptr, item_idx, key1, key2, def1, def2, scope_mode) \
    { bindnum, menu_ptr, item_idx, &(key1), &(key2), def1, def2, scope_mode }

static const KeyBindEntry_t keybinds[] =
{
    // Page 1
    KEYBIND_ENTRY(100, &CRLDef_Keybinds_1, 0,  key_up,          key_up2,          'w',            0, KBS_GLOBAL),
    KEYBIND_ENTRY(101, &CRLDef_Keybinds_1, 1,  key_down,        key_down2,        's',            0, KBS_GLOBAL),
    KEYBIND_ENTRY(102, &CRLDef_Keybinds_1, 2,  key_left,        key_left2,        KEY_LEFTARROW,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(103, &CRLDef_Keybinds_1, 3,  key_right,       key_right2,       KEY_RIGHTARROW, 0, KBS_GLOBAL),
    KEYBIND_ENTRY(104, &CRLDef_Keybinds_1, 4,  key_strafeleft,  key_strafeleft2,  'a',            0, KBS_GLOBAL),
    KEYBIND_ENTRY(105, &CRLDef_Keybinds_1, 5,  key_straferight, key_straferight2, 'd',            0, KBS_GLOBAL),
    KEYBIND_ENTRY(106, &CRLDef_Keybinds_1, 6,  key_speed,       key_speed2,       KEY_RSHIFT,     0, KBS_GLOBAL),
    KEYBIND_ENTRY(107, &CRLDef_Keybinds_1, 7,  key_strafe,      key_strafe2,      KEY_RALT,       0, KBS_GLOBAL),
    KEYBIND_ENTRY(108, &CRLDef_Keybinds_1, 8,  key_180turn,     key_180turn2,     0,              0, KBS_GLOBAL),
    KEYBIND_ENTRY(109, &CRLDef_Keybinds_1, 10, key_fire,        key_fire2,        KEY_RCTRL,      0, KBS_GLOBAL),
    KEYBIND_ENTRY(110, &CRLDef_Keybinds_1, 11, key_use,         key_use2,         ' ',            0, KBS_GLOBAL),

    // Page 2
    KEYBIND_ENTRY(200, &CRLDef_Keybinds_2, 0,  key_crl_prevlevel,    key_crl_prevlevel2,    0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(201, &CRLDef_Keybinds_2, 1,  key_crl_reloadlevel,  key_crl_reloadlevel2,  0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(202, &CRLDef_Keybinds_2, 2,  key_crl_nextlevel,    key_crl_nextlevel2,    0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(203, &CRLDef_Keybinds_2, 3,  key_crl_demospeed,    key_crl_demospeed2,    0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(204, &CRLDef_Keybinds_2, 4,  key_crl_extendedhud,  key_crl_extendedhud2,  0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(205, &CRLDef_Keybinds_2, 5,  key_crl_speed_up,     key_crl_speed_up2,     0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(206, &CRLDef_Keybinds_2, 6,  key_crl_speed_down,   key_crl_speed_down2,   0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(207, &CRLDef_Keybinds_2, 7,  key_crl_speed_reset,  key_crl_speed_reset2,  0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(208, &CRLDef_Keybinds_2, 8,  key_crl_rewind,       key_crl_rewind2,       0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(209, &CRLDef_Keybinds_2, 10, key_crl_spectator,    key_crl_spectator2,    0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(210, &CRLDef_Keybinds_2, 11, key_crl_cameraup,     key_crl_cameraup2,     0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(211, &CRLDef_Keybinds_2, 12, key_crl_cameradown,   key_crl_cameradown2,   0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(212, &CRLDef_Keybinds_2, 13, key_crl_cameramoveto, key_crl_cameramoveto2, 0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(213, &CRLDef_Keybinds_2, 14, key_crl_sneaking,     key_crl_sneaking2,     0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(214, &CRLDef_Keybinds_2, 15, key_crl_freeze,       key_crl_freeze2,       0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(215, &CRLDef_Keybinds_2, 16, key_crl_buddha,       key_crl_buddha2,       0,   0, KBS_GLOBAL),

    // Page 3
    KEYBIND_ENTRY(300, &CRLDef_Keybinds_3, 0,  key_crl_notarget,   key_crl_notarget2,   0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(301, &CRLDef_Keybinds_3, 1,  key_crl_nomomentum, key_crl_nomomentum2, 0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(302, &CRLDef_Keybinds_3, 3,  key_crl_autorun,    key_crl_autorun2,    KEY_CAPSLOCK, 0, KBS_GLOBAL),
    KEYBIND_ENTRY(303, &CRLDef_Keybinds_3, 4,  key_crl_novert,     key_crl_novert2,     0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(304, &CRLDef_Keybinds_3, 5,  key_crl_vilebomb,   key_crl_vilebomb2,   0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(305, &CRLDef_Keybinds_3, 6,  key_crl_vilefly,    key_crl_vilefly2,    0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(306, &CRLDef_Keybinds_3, 8,  key_crl_iddqd,      key_crl_iddqd2,      0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(307, &CRLDef_Keybinds_3, 9,  key_crl_idkfa,      key_crl_idkfa2,      0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(308, &CRLDef_Keybinds_3, 10, key_crl_idfa,       key_crl_idfa2,       0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(309, &CRLDef_Keybinds_3, 11, key_crl_idclip,     key_crl_idclip2,     0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(310, &CRLDef_Keybinds_3, 12, key_crl_iddt,       key_crl_iddt2,       0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(311, &CRLDef_Keybinds_3, 13, key_crl_mdk,        key_crl_mdk2,        0,            0, KBS_GLOBAL),
    KEYBIND_ENTRY(312, &CRLDef_Keybinds_3, 14, key_crl_spechits,   key_crl_spechits,    0,            0, KBS_GLOBAL),

    // Page 4
    KEYBIND_ENTRY(400, &CRLDef_Keybinds_4, 0,  key_crl_health,    key_crl_health2,    0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(401, &CRLDef_Keybinds_4, 1,  key_crl_armor,     key_crl_armor2,     0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(402, &CRLDef_Keybinds_4, 2,  key_crl_reshealth, key_crl_reshealth2, 0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(403, &CRLDef_Keybinds_4, 3,  key_crl_resarmor,  key_crl_resarmor2,  0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(405, &CRLDef_Keybinds_4, 5,  key_crl_invul,     key_crl_invul2,     0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(406, &CRLDef_Keybinds_4, 6,  key_crl_berserk,   key_crl_berserk2,   0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(407, &CRLDef_Keybinds_4, 7,  key_crl_invis,     key_crl_invis2,     0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(408, &CRLDef_Keybinds_4, 8,  key_crl_radsuit,   key_crl_radsuit2,   0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(409, &CRLDef_Keybinds_4, 9,  key_crl_automap,   key_crl_automap2,   0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(410, &CRLDef_Keybinds_4, 10, key_crl_light,     key_crl_light2,     0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(411, &CRLDef_Keybinds_4, 11, key_crl_mypos,     key_crl_mypos2,     0,   0, KBS_GLOBAL),

    // Page 5
    KEYBIND_ENTRY(500, &CRLDef_Keybinds_5, 0, key_crl_menu,           key_crl_menu2,           '`', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(501, &CRLDef_Keybinds_5, 1, key_crl_moveto_ssg_max, key_crl_moveto_ssg_max2, 0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(502, &CRLDef_Keybinds_5, 2, key_crl_clear_ssg_max,  key_crl_clear_ssg_max2,  0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(503, &CRLDef_Keybinds_5, 3, key_crl_moveto_seg_max, key_crl_moveto_seg_max2, 0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(504, &CRLDef_Keybinds_5, 4, key_crl_clear_seg_max,  key_crl_clear_seg_max2,  0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(505, &CRLDef_Keybinds_5, 5, key_crl_moveto_opn_max, key_crl_moveto_opn_max2, 0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(506, &CRLDef_Keybinds_5, 6, key_crl_clear_opn_max,  key_crl_clear_opn_max2,  0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(507, &CRLDef_Keybinds_5, 7, key_crl_moveto_pln_max, key_crl_moveto_pln_max2, 0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(508, &CRLDef_Keybinds_5, 8, key_crl_clear_pln_max,  key_crl_clear_pln_max2,  0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(509, &CRLDef_Keybinds_5, 9, key_crl_clear_all_max,  key_crl_clear_all_max2,  0,   0, KBS_GLOBAL),

    // Page 6
    KEYBIND_ENTRY(600, &CRLDef_Keybinds_6, 0, key_weapon1,    key_weapon1_2,   '1', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(601, &CRLDef_Keybinds_6, 1, key_weapon2,    key_weapon2_2,   '2', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(602, &CRLDef_Keybinds_6, 2, key_weapon3,    key_weapon3_2,   '3', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(603, &CRLDef_Keybinds_6, 3, key_weapon4,    key_weapon4_2,   '4', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(604, &CRLDef_Keybinds_6, 4, key_weapon5,    key_weapon5_2,   '5', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(605, &CRLDef_Keybinds_6, 5, key_weapon6,    key_weapon6_2,   '6', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(606, &CRLDef_Keybinds_6, 6, key_weapon7,    key_weapon7_2,   '7', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(607, &CRLDef_Keybinds_6, 7, key_weapon8,    key_weapon8_2,   '8', 0, KBS_GLOBAL),
    KEYBIND_ENTRY(608, &CRLDef_Keybinds_6, 8, key_prevweapon, key_prevweapon2, 0,   0, KBS_GLOBAL),
    KEYBIND_ENTRY(609, &CRLDef_Keybinds_6, 9, key_nextweapon, key_nextweapon2, 0,   0, KBS_GLOBAL),

    // Page 7
    KEYBIND_ENTRY(700, &CRLDef_Keybinds_7, 0,  key_map_toggle,        key_map_toggle2,        KEY_TAB,      0, KBS_GLOBAL),
    KEYBIND_ENTRY(701, &CRLDef_Keybinds_7, 1,  key_map_zoomin,        key_map_zoomin2,        '=',  KEYP_PLUS, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(702, &CRLDef_Keybinds_7, 2,  key_map_zoomout,       key_map_zoomout2,       '-', KEYP_MINUS, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(703, &CRLDef_Keybinds_7, 3,  key_map_maxzoom,       key_map_maxzoom2,       '0',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(704, &CRLDef_Keybinds_7, 4,  key_map_follow,        key_map_follow2,        'f',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(705, &CRLDef_Keybinds_7, 5,  key_crl_map_rotate,    key_crl_map_rotate2,    'r',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(706, &CRLDef_Keybinds_7, 6,  key_crl_map_overlay,   key_crl_map_overlay2,   'o',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(707, &CRLDef_Keybinds_7, 7,  key_crl_map_mousepan,  key_crl_map_mousepan2,  0,            0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(708, &CRLDef_Keybinds_7, 8,  key_crl_map_sndprop,   key_crl_map_sndprop2,   'p',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(709, &CRLDef_Keybinds_7, 9,  key_crl_map_teleport,  key_crl_map_teleport2,  0,            0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(710, &CRLDef_Keybinds_7, 10, key_crl_map_highlight, key_crl_map_highlight2, 'h',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(711, &CRLDef_Keybinds_7, 11, key_map_grid,          key_map_grid2,          'g',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(712, &CRLDef_Keybinds_7, 12, key_map_mark,          key_map_mark2,          'm',          0, KBS_AUTOMAP_ONLY),
    KEYBIND_ENTRY(713, &CRLDef_Keybinds_7, 13, key_map_clearmark,     key_map_clearmark2,     'c',          0, KBS_AUTOMAP_ONLY),

    // Page 8
    KEYBIND_ENTRY(800, &CRLDef_Keybinds_8, 0,  key_menu_help,     key_menu_help2,     KEY_F1,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(801, &CRLDef_Keybinds_8, 1,  key_menu_save,     key_menu_save2,     KEY_F2,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(802, &CRLDef_Keybinds_8, 2,  key_menu_load,     key_menu_load2,     KEY_F3,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(803, &CRLDef_Keybinds_8, 3,  key_menu_volume,   key_menu_volume2,   KEY_F4,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(804, &CRLDef_Keybinds_8, 4,  key_menu_detail,   key_menu_detail2,   KEY_F5,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(805, &CRLDef_Keybinds_8, 5,  key_menu_qsave,    key_menu_qsave2,    KEY_F6,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(806, &CRLDef_Keybinds_8, 6,  key_menu_endgame,  key_menu_endgame2,  KEY_F7,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(807, &CRLDef_Keybinds_8, 7,  key_menu_messages, key_menu_messages2, KEY_F8,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(808, &CRLDef_Keybinds_8, 8,  key_menu_qload,    key_menu_qload2,    KEY_F9,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(809, &CRLDef_Keybinds_8, 9,  key_menu_quit,     key_menu_quit2,     KEY_F10, 0, KBS_GLOBAL),
    KEYBIND_ENTRY(810, &CRLDef_Keybinds_8, 10, key_menu_gammad,   key_menu_gammad2,   0,       0, KBS_GLOBAL),
    KEYBIND_ENTRY(811, &CRLDef_Keybinds_8, 11, key_menu_gamma,    key_menu_gamma2,    KEY_F11, 0, KBS_GLOBAL),
    KEYBIND_ENTRY(812, &CRLDef_Keybinds_8, 12, key_spy,           key_spy2,           KEY_F12, 0, KBS_GLOBAL),

    // Page 9
    KEYBIND_ENTRY(900, &CRLDef_Keybinds_9, 0,  key_pause,              key_pause2,              KEY_PAUSE,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(901, &CRLDef_Keybinds_9, 1,  key_menu_screenshot,    key_menu_screenshot2,    KEY_PRTSCR, 0, KBS_GLOBAL),
    KEYBIND_ENTRY(902, &CRLDef_Keybinds_9, 2,  key_menu_cleanshot,     key_menu_cleanshot2,     0,          0, KBS_GLOBAL),
    KEYBIND_ENTRY(903, &CRLDef_Keybinds_9, 3,  key_message_refresh,    key_message_refresh2,    KEY_ENTER,  0, KBS_GLOBAL),
    KEYBIND_ENTRY(904, &CRLDef_Keybinds_9, 4,  key_demo_quit,          key_demo_quit2,          'q',        0, KBS_GLOBAL),
    KEYBIND_ENTRY(905, &CRLDef_Keybinds_9, 6,  key_multi_msg,          key_multi_msg2,          't',        0, KBS_GLOBAL),
    KEYBIND_ENTRY(906, &CRLDef_Keybinds_9, 7,  key_multi_msgplayer[0], key_multi_msgplayer2[0], 'g',        0, KBS_SENDTO_ONLY),
    KEYBIND_ENTRY(907, &CRLDef_Keybinds_9, 8,  key_multi_msgplayer[1], key_multi_msgplayer2[1], 'i',        0, KBS_SENDTO_ONLY),
    KEYBIND_ENTRY(908, &CRLDef_Keybinds_9, 9,  key_multi_msgplayer[2], key_multi_msgplayer2[2], 'b',        0, KBS_SENDTO_ONLY),
    KEYBIND_ENTRY(909, &CRLDef_Keybinds_9, 10, key_multi_msgplayer[3], key_multi_msgplayer2[3], 'r',        0, KBS_SENDTO_ONLY),
};

#undef KEYBIND_ENTRY

// -----------------------------------------------------------------------------
// M_KeybindScopeAllowsCheck
//  Automap binds clash only with each other, the rest share one space.
//  The action being bound is looked up in the table, not in currentMenu.
// -----------------------------------------------------------------------------

static boolean M_KeybindScopeAllowsCheck (const KeyBindEntry_t *const entry)
{
    keybind_scope_t binding = KBS_GLOBAL;

    for (size_t i = 0; i < sizeof(keybinds) / sizeof(keybinds[0]); i++)
    {
        if (keybinds[i].bindnum == keyToBind)
        {
            binding = keybinds[i].scope;
            break;
        }
    }

    return (binding == KBS_AUTOMAP_ONLY) == (entry->scope == KBS_AUTOMAP_ONLY);
}

// -----------------------------------------------------------------------------
// M_StartBind
//  Indicate that key binding is started (KbdIsBinding), and
//  pass internal number (keyToBind) for binding a new key.
// -----------------------------------------------------------------------------

static void M_StartBind (int keynum)
{
    KbdIsBinding = true;
    keyToBind = keynum;
}

// -----------------------------------------------------------------------------
// M_CheckBind
//  Check if pressed key is already binded, clear previous bind if found.
//  The unbind scope is controlled by keybind metadata table.
// -----------------------------------------------------------------------------

static void M_CheckBind (int key)
{
    for (size_t i = 0; i < sizeof(keybinds) / sizeof(keybinds[0]); i++)
    {
        if (!M_KeybindScopeAllowsCheck(&keybinds[i]))
        {
            continue;
        }

        if (*keybinds[i].slot1 == key)
        {
            *keybinds[i].slot1 = 0;
        }
        if (*keybinds[i].slot2 == key)
        {
            *keybinds[i].slot2 = 0;
        }
    }
}

// -----------------------------------------------------------------------------
// M_DoBind
//  By catching internal bind number (keynum), do actual binding
//  of pressed key (key) to real keybind.
// -----------------------------------------------------------------------------

static void M_DoBind (int keynum, int key)
{
    for (size_t i = 0; i < sizeof(keybinds) / sizeof(keybinds[0]); i++)
    {
        if (keybinds[i].bindnum == keynum)
        {
            M_DoBindAction(keybinds[i].slot1, keybinds[i].slot2, key, keyboard);
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// M_ClearBind
//  Clear key bind on the line where cursor is placed (item_On).
// -----------------------------------------------------------------------------

static void M_ClearBind (int item_On)
{
    for (size_t i = 0; i < sizeof(keybinds) / sizeof(keybinds[0]); i++)
    {
        if (keybinds[i].menu == currentMenu && keybinds[i].item == item_On)
        {
            *keybinds[i].slot1 = 0;
            *keybinds[i].slot2 = 0;
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// M_ResetBinds
//  Reset all keyboard binding to it's defaults.
// -----------------------------------------------------------------------------

static void M_ResetBinds (void)
{
    for (size_t i = 0; i < sizeof(keybinds) / sizeof(keybinds[0]); i++)
    {
        *keybinds[i].slot1 = keybinds[i].default1;
        *keybinds[i].slot2 = keybinds[i].default2;
    }
}

// -----------------------------------------------------------------------------
// M_ColorizeBind
//  Do key bind coloring.
// -----------------------------------------------------------------------------

static byte *M_ColorizeBind (int itemSetOn, int key1, int key2)
{
    if (itemOn == itemSetOn && KbdIsBinding)
    {
        return cr[CR_YELLOW];
    }
    else
    {
        const boolean empty = (key1 == 0 && key2 == 0);

        if (empty)
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_RED_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_RED_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_RED_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_RED_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_RED_BRIGHT1] : cr[CR_RED];
        }
        else
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_GREEN_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_GREEN_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_GREEN_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_GREEN_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_GREEN_BRIGHT1] : cr[CR_GREEN];
        }
    }
}

// -----------------------------------------------------------------------------
// M_DrawBindKey
//  Do double keyboard bind drawing.
// -----------------------------------------------------------------------------

static void M_DrawBindKey (int itemNum, int yPos, int key1, int key2)
{
    const char *const text = M_NameBind(itemNum, key1, key2, keyboard);

    M_WriteText(M_ItemRightAlign(text), yPos, text,
                M_ColorizeBind(itemNum, key1, key2));
}


// =============================================================================
//
//                            Mouse binding routines
//
// =============================================================================

typedef struct
{
    int bindnum;
    int item;
    int *slot1;
    int *slot2;
    int default1;
    int default2;
} MouseBindEntry_t;

#define MOUSEBIND_ENTRY(bindnum, item_idx, btn1, btn2, def1, def2) \
    { bindnum, item_idx, &(btn1), &(btn2), def1, def2 }

static const MouseBindEntry_t mousebinds[] =
{
    MOUSEBIND_ENTRY(1000, 0, mousebfire,        mousebfire2,         0, -1),
    MOUSEBIND_ENTRY(1001, 1, mousebforward,     mousebforward2,      2, -1),
    MOUSEBIND_ENTRY(1002, 2, mousebbackward,    mousebbackward2,    -1, -1),
    MOUSEBIND_ENTRY(1003, 3, mousebuse,         mousebuse2,         -1, -1),
    MOUSEBIND_ENTRY(1004, 4, mousebspeed,       mousebspeed2,       -1, -1),
    MOUSEBIND_ENTRY(1005, 5, mousebstrafe,      mousebstrafe2,       1, -1),
    MOUSEBIND_ENTRY(1006, 6, mousebstrafeleft,  mousebstrafeleft2,  -1, -1),
    MOUSEBIND_ENTRY(1007, 7, mousebstraferight, mousebstraferight2, -1, -1),
    MOUSEBIND_ENTRY(1008, 8, mousebprevweapon,  mousebprevweapon2,   4, -1),
    MOUSEBIND_ENTRY(1009, 9, mousebnextweapon,  mousebnextweapon2,   3, -1),
};

#undef MOUSEBIND_ENTRY


// -----------------------------------------------------------------------------
// M_StartMouseBind
//  Indicate that mouse button binding is started (MouseIsBinding),
//  and pass internal number (btnToBind) for binding a new button.
// -----------------------------------------------------------------------------

static void M_StartMouseBind (int btn)
{
    MouseIsBinding = true;
    btnToBind = btn;
}

// -----------------------------------------------------------------------------
// M_CheckMouseBind
//  Check if pressed button is already binded, clear previous bind if found.
// -----------------------------------------------------------------------------

static void M_CheckMouseBind (int btn)
{
    for (size_t i = 0; i < sizeof(mousebinds) / sizeof(mousebinds[0]); i++)
    {
        if (*mousebinds[i].slot1 == btn)
        {
            *mousebinds[i].slot1 = -1;
        }
        if (*mousebinds[i].slot2 == btn)
        {
            *mousebinds[i].slot2 = -1;
        }
    }
}

// -----------------------------------------------------------------------------
// M_DoMouseBind
//  By catching internal bind number (btnnum), do actual binding
//  of pressed button (btn) to real mouse bind.
// -----------------------------------------------------------------------------

static void M_DoMouseBind (int btnnum, int btn)
{
    for (size_t i = 0; i < sizeof(mousebinds) / sizeof(mousebinds[0]); i++)
    {
        if (mousebinds[i].bindnum == btnnum)
        {
            M_DoBindAction(mousebinds[i].slot1, mousebinds[i].slot2, btn, mouse);
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// M_ClearMouseBind
//  Clear mouse bind on the line where cursor is placed (item_On).
// -----------------------------------------------------------------------------

static void M_ClearMouseBind (int item_On)
{
    for (size_t i = 0; i < sizeof(mousebinds) / sizeof(mousebinds[0]); i++)
    {
        if (mousebinds[i].item == item_On)
        {
            *mousebinds[i].slot1 = -1;
            *mousebinds[i].slot2 = -1;
            return;
        }
    }
}

// -----------------------------------------------------------------------------
// M_DrawBindButton
//  Do mouse button bind drawing.
// -----------------------------------------------------------------------------

static void M_DrawBindButton (int itemNum, int yPos, int btn1, int btn2)
{
    const char *const text = M_NameBind(itemNum, btn1, btn2, mouse);

    M_WriteText(M_ItemRightAlign(text), yPos, text,
        M_ColorizeMouseBind(itemNum, btn1, btn2));
}

// -----------------------------------------------------------------------------
// M_ColorizeMouseBind
//  Do mouse bind coloring.
// -----------------------------------------------------------------------------

static byte *M_ColorizeMouseBind (int itemSetOn, int btn1, int btn2)
{
    if (itemOn == itemSetOn && MouseIsBinding)
    {
        return cr[CR_YELLOW];
    }
    else
    {
        if (btn1 == -1 && btn2 == -1)
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_RED_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_RED_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_RED_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_RED_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_RED_BRIGHT1] : cr[CR_RED];
        }
        else
        {
            return
                ITEMSETONTICS == 5 ? cr[CR_GREEN_BRIGHT5] :
                ITEMSETONTICS == 4 ? cr[CR_GREEN_BRIGHT4] :
                ITEMSETONTICS == 3 ? cr[CR_GREEN_BRIGHT3] :
                ITEMSETONTICS == 2 ? cr[CR_GREEN_BRIGHT2] :
                ITEMSETONTICS == 1 ? cr[CR_GREEN_BRIGHT1] : cr[CR_GREEN];
        }
    }
}


// -----------------------------------------------------------------------------
// M_ResetBinds
//  Reset all mouse binding to it's defaults.
// -----------------------------------------------------------------------------

static void M_ResetMouseBinds (void)
{
    for (size_t i = 0; i < sizeof(mousebinds) / sizeof(mousebinds[0]); i++)
    {
        *mousebinds[i].slot1 = mousebinds[i].default1;
        *mousebinds[i].slot2 = mousebinds[i].default2;
    }
}
