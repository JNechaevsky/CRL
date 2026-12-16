//
// Copyright(C) 1993-1996 Id Software, Inc.
// Copyright(C) 1993-2008 Raven Software
// Copyright(C) 2005-2014 Simon Howard
// Copyright(C) 2011-2017 RestlessRodent
// Copyright(C) 2018-2025 Julia Nechaevskaya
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

// G_game.c

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "ct_chat.h"
#include "doomdef.h"
#include "doomkeys.h"
#include "deh_str.h"
#include "i_input.h"
#include "i_joystick.h"
#include "i_timer.h"
#include "i_system.h"
#include "m_argv.h"
#include "m_controls.h"
#include "m_misc.h"
#include "m_random.h"
#include "p_local.h"
#include "g_rewind.h"
#include "r_local.h"
#include "s_sound.h"
#include "v_video.h"
#include "am_map.h"

#include "crlcore.h"
#include "crlvars.h"
#include "crlfunc.h"


// Macros

#define AM_STARTKEY     9

// Functions

void G_ReadDemoTiccmd(ticcmd_t * cmd);
void G_WriteDemoTiccmd(ticcmd_t * cmd);
void G_PlayerReborn(int player);

void G_DoReborn(int playernum);

void G_DoLoadLevel(void);
void G_DoNewGame(void);
void G_DoCompleted(void);
void G_DoVictory(void);
void G_DoWorldDone(void);
void G_DoSaveGame(void);

struct
{
    int type;   // mobjtype_t
    int speed[2];
} MonsterMissileInfo[] = {
    { MT_IMPBALL, { 10, 20 } },
    { MT_MUMMYFX1, { 9, 18 } },
    { MT_KNIGHTAXE, { 9, 18 } },
    { MT_REDAXE, { 9, 18 } },
    { MT_BEASTBALL, { 12, 20 } },
    { MT_WIZFX1, { 18, 24 } },
    { MT_SNAKEPRO_A, { 14, 20 } },
    { MT_SNAKEPRO_B, { 14, 20 } },
    { MT_HEADFX1, { 13, 20 } },
    { MT_HEADFX3, { 10, 18 } },
    { MT_MNTRFX1, { 20, 26 } },
    { MT_MNTRFX2, { 14, 20 } },
    { MT_SRCRFX1, { 20, 28 } },
    { MT_SOR2FX1, { 20, 28 } },
    { -1, { -1, -1 } }                 // Terminator
};

gameaction_t gameaction;
gamestate_t gamestate;
skill_t gameskill;
boolean respawnmonsters;
int gameepisode;
int gamemap;
int prevmap;

boolean paused;
boolean sendpause;              // send a pause event next tic
boolean sendsave;               // send a save event next tic
boolean usergame;               // ok to save / end game

boolean timingdemo;             // if true, exit with report on completion
boolean nodrawers;              // for comparative timing purposes 
int starttime;                  // for comparative timing purposes

int deathmatch;                 // only if started as net death
boolean netgame;                // only true if packets are broadcast
boolean solo_net;               // [JN] The game is running with "-solo-net" parameter.
boolean playeringame[MAXPLAYERS];
player_t players[MAXPLAYERS];

int consoleplayer;              // player taking events and displaying
int displayplayer;              // view being displayed
int levelstarttic;              // gametic at level start
int totalkills, totalitems, totalsecret;        // for intermission
int totalkilled;                 // [JN] Kills counter for KIS widget with DSDA rules.
int totaltimes, totalleveltimes; // [crispy] CPhipps - total time for all completed levels

boolean finalintermission; // [crispy] track intermission at end of episode

char demoname[32];
boolean demorecording;
boolean longtics;               // specify high resolution turning in demos
boolean lowres_turn;
boolean shortticfix;            // calculate lowres turning like doom
boolean demoplayback;
boolean netdemo;
boolean demoextend;
byte *demobuffer, *demo_p, *demoend;
boolean singledemo;             // quit after playing a demo from cmdline

boolean precache = true;        // if true, load all graphics at start

// TODO: Heretic uses 16-bit shorts for consistency?
byte consistancy[MAXPLAYERS][BACKUPTICS];
char *savegamedir;
char  savename[256];

boolean testcontrols = false;
int testcontrols_mousespeed;


//
// controls (have defaults)
//



#define MAXPLMOVE       0x32

fixed_t forwardmove[2] = { 0x19, 0x32 };
fixed_t sidemove[2] = { 0x18, 0x28 };
fixed_t angleturn[3] = { 640, 1280, 320 };      // + slow turn

static const int game_speed_steps[] =
{
    3, 4, 5, 6, 7, 8, 9, 10,
    15, 20, 25, 30, 35, 40, 45, 50,
    60, 70, 80, 90, 100,
    150, 200, 250, 300, 350, 400, 450, 500,
    600, 700, 800, 900, 1000,
    1500, 2000, 2500, 3000, 3500, 4000, 4500, 5000,
    6000, 7000, 8000, 9000, 10000
};

static int G_CRL_NextGameSpeed (int direction)
{
    int i;

    if (direction == 0)
    {
        return 100;
    }

    if (direction > 0)
    {
        for (i = 0 ; i < arrlen(game_speed_steps) ; i++)
        {
            if (crl_game_speed < game_speed_steps[i])
            {
                return game_speed_steps[i];
            }
        }

        return game_speed_steps[arrlen(game_speed_steps) - 1];
    }

    for (i = arrlen(game_speed_steps) - 1 ; i >= 0 ; i--)
    {
        if (crl_game_speed > game_speed_steps[i])
        {
            return game_speed_steps[i];
        }
    }

    return game_speed_steps[0];
}

// [PN] Clamp and apply the current game speed to the local game clock.
void G_CRL_SetGameSpeed (int speed)
{
    crl_game_speed = BETWEEN(3, 10000, speed);
    I_SetTimeScale(netgame ? 100 : crl_game_speed);
}

// [PN] Step game speed up/down or reset it and report the new value to the player.
void G_CRL_ChangeGameSpeed (int direction, boolean show_message)
{
    static char msg[32];

    if (netgame)
    {
        CT_SetMessage(&players[consoleplayer], CRL_GAME_SPEED_NA_N, false, NULL);
        return;
    }

    G_CRL_SetGameSpeed(G_CRL_NextGameSpeed(direction));

    M_snprintf(msg, sizeof(msg), "GAME SPEED: %d%%", crl_game_speed);
    CT_SetMessage(&players[consoleplayer], msg, false, NULL);
}

typedef struct {
    int *primary;
    int *secondary;
} weapon_keys_pair_t;

static weapon_keys_pair_t weapon_keys[] = {
    { &key_weapon1, &key_weapon1_2 },
    { &key_weapon2, &key_weapon2_2 },
    { &key_weapon3, &key_weapon3_2 },
    { &key_weapon4, &key_weapon4_2 },
    { &key_weapon5, &key_weapon5_2 },
    { &key_weapon6, &key_weapon6_2 },
    { &key_weapon7, &key_weapon7_2 }
};

// Set to -1 or +1 to switch to the previous or next weapon.

static int next_weapon = 0;

// Used for prev/next weapon keys.

static const struct
{
    weapontype_t weapon;
    weapontype_t weapon_num;
} weapon_order_table[] = {
    { wp_staff,       wp_staff },
    { wp_gauntlets,   wp_staff },
    { wp_goldwand,    wp_goldwand },
    { wp_crossbow,    wp_crossbow },
    { wp_blaster,     wp_blaster },
    { wp_skullrod,    wp_skullrod },
    { wp_phoenixrod,  wp_phoenixrod },
    { wp_mace,        wp_mace },
    { wp_beak,        wp_beak },
};

#define SLOWTURNTICS    6

#define NUMKEYS 256
boolean gamekeydown[NUMKEYS];
int turnheld;                   // for accelerative turning
int lookheld;


boolean mousearray[MAX_MOUSE_BUTTONS + 1];
boolean *mousebuttons = &mousearray[1];
        // allow [-1]
int mousex, mousey;             // mouse values are used once
int dclicktime, dclickstate, dclicks;
int dclicktime2, dclickstate2, dclicks2;
// [PN] Latch array for impulse mouse buttons (e.g. mouse wheel).
// When a button press/release arrives within a single tic, the state
// would otherwise be lost before G_BuildTiccmd reads it. This latch
// guarantees the press is visible for at least one ticcmd.
static boolean mousebutton_latch_array[MAX_MOUSE_BUTTONS + 1];
static boolean *mousebutton_latch = &mousebutton_latch_array[1]; // allow [-1]
static inline boolean mouse_buttons(int btn1, int btn2)
{
    return (mousebuttons[btn1] || mousebutton_latch[btn1] ||
            mousebuttons[btn2] || mousebutton_latch[btn2]);
}

// [crispy] for rounding error
typedef struct carry_s
{
    double angle;
    double pitch;
    double side;
    double vert;
} carry_t;

static carry_t prevcarry;
static carry_t carry;

#define MAX_JOY_BUTTONS 20

int joyxmove, joyymove;         // joystick values are repeated
int joystrafemove;
boolean joyarray[MAX_JOY_BUTTONS + 1];
boolean *joybuttons = &joyarray[1];     // allow [-1]

// [JN] Determinates speed of camera Z-axis movement in spectator mode.
static int crl_camzspeed;

int savegameslot;
char savedescription[32];

static ticcmd_t basecmd; // [crispy]

int inventoryTics;

// haleyjd: removed WATCOMC

//=============================================================================
// Not used - ripped out for Heretic
/*
int G_CmdChecksum(ticcmd_t *cmd)
{
	int     i;
	int sum;

	sum = 0;
	for(i = 0; i < sizeof(*cmd)/4-1; i++)
	{
		sum += ((int *)cmd)[i];
	}
	return(sum);
}
*/

static boolean WeaponSelectable(weapontype_t weapon)
{
    if (weapon == wp_beak)
    {
        return false;
    }

    return players[consoleplayer].weaponowned[weapon];
}

static int G_NextWeapon(int direction)
{
    weapontype_t weapon;
    int start_i, i;

    // Find index in the table.

    if (players[consoleplayer].pendingweapon == wp_nochange)
    {
        weapon = players[consoleplayer].readyweapon;
    }
    else
    {
        weapon = players[consoleplayer].pendingweapon;
    }

    for (i=0; i<arrlen(weapon_order_table); ++i)
    {
        if (weapon_order_table[i].weapon == weapon)
        {
            break;
        }
    }

    // [PN] Cppcheck - if weapon not found in table,
    // return current weapon without changing.
    if ((size_t)i >= arrlen(weapon_order_table))
    {
        return weapon;
    }

    // Switch weapon. Don't loop forever.
    start_i = i;
    do
    {
        i += direction;
        i = (i + arrlen(weapon_order_table)) % arrlen(weapon_order_table);
    } while (i != start_i && !WeaponSelectable(weapon_order_table[i].weapon));

    return weapon_order_table[i].weapon_num;
}

// -----------------------------------------------------------------------------
// [crispy] holding down the "Run" key may trigger special behavior,
// e.g. quick exit, clean screenshots, resurrection from savegames
// -----------------------------------------------------------------------------

boolean usearti = true;

boolean speedkeydown (void)
{
    return ((key_speed < NUMKEYS && gamekeydown[key_speed])) ||
            (key_speed2 < NUMKEYS && gamekeydown[key_speed2]) ||
           (mousebspeed < MAX_MOUSE_BUTTONS && mousebuttons[mousebspeed]) ||
           (mousebspeed < MAX_MOUSE_BUTTONS && mousebutton_latch[mousebspeed]) ||
           (mousebspeed2 < MAX_MOUSE_BUTTONS && mousebuttons[mousebspeed2]) ||
           (mousebspeed2 < MAX_MOUSE_BUTTONS && mousebutton_latch[mousebspeed2]) ||
           (joybspeed < MAX_JOY_BUTTONS && joybuttons[joybspeed]);
}

// [crispy] for carrying rounding error
static int CarryError(double value, const double *prev_carry, double *cur_carry)
{
    const double desired = value + *prev_carry;
    // [PN] Round half up rather than lround()'s half away from zero: a carry of
    // exactly +-0.5 would otherwise flip its own sign and keep adding one
    // unit to the view every tic, even with the mouse perfectly still.
    const int actual = (int)floor(desired + 0.5);
    *cur_carry = desired - actual;

    return actual;
}

static short CarryAngle(double angle)
{
    if (lowres_turn && fabs(angle + prevcarry.angle) < 128)
    {
        carry.angle = angle + prevcarry.angle;
        return 0;
    }
    else
    {
        return CarryError(angle, &prevcarry.angle, &carry.angle);
    }
}

static short CarryPitch(double pitch)
{
    return CarryError(pitch, &prevcarry.pitch, &carry.pitch);
}

static int CarryMouseVert(double vert)
{
    return CarryError(vert, &prevcarry.vert, &carry.vert);
}

static int CarryMouseSide(double side)
{
    const double desired = side + prevcarry.side;
    const int actual = lround(side * 0.5) * 2; // Even values only.
    carry.side = desired - actual;
    return actual;
}

static double CalcMouseAngle(int mouse_x)
{
    if (!mouse_x_sensitivity)
        return 0.0;

    return (I_AccelerateMouse(mouse_x) * mouse_x_sensitivity);
}

static double CalcMouseVert(int mouse_y)
{
    if (!mouse_y_sensitivity)
        return 0.0;

    return (I_AccelerateMouse(mouse_y) * mouse_y_sensitivity);
}

/*
====================
=
= G_BuildTiccmd
=
= Builds a ticcmd from all of the available inputs or reads it from the
= demo buffer.
= If recording a demo, write it out
====================
*/


void G_BuildTiccmd(ticcmd_t *cmd, int maketic)
{
    int i;
    boolean strafe, bstrafe;
    int speed, tspeed, lspeed;
    int angle = 0; // [crispy]
    short mousex_angleturn; // [crispy]
    int forward, side;
    int look, arti;
    int fly_height;
    ticcmd_t spect;
    int spect_angle = 0; // [PN] Spectator camera-only, do not copy to cmd

    // haleyjd: removed externdriver crap

    // [crispy] For fast polling.
    G_PrepTiccmd();

    if (!crl_spectating)
    {
        memcpy(cmd, &basecmd, sizeof(*cmd));
        memset(&basecmd, 0, sizeof(ticcmd_t));
    }
    else
    {
        // [PN] spect_angle is used for the spectator camera only.
        // Do not copy it into cmd to avoid rotating the actual player
        // or desynchronizing demo/network state.
        memset(cmd, 0, sizeof(ticcmd_t));
        spect_angle = basecmd.angleturn;
        // [JN] CRL - reset basecmd.angleturn for exact
        // position of jumping to the camera position.
        basecmd.angleturn = 0;
        // [PN] Spectator mouse look.
        if (!MenuActive && mousey && crl_mouselook)
        {
            const double vert = CalcMouseVert(mousey) / MLOOKUNIT;
            const int delta = mouse_y_invert ? CarryPitch(-vert) : CarryPitch(vert);
            CRL_LimitLookdir(delta);
            mousey = 0;
        }
    }
    //cmd->consistancy =
    //      consistancy[consoleplayer][(maketic*ticdup)%BACKUPTICS];
    cmd->consistancy = consistancy[consoleplayer][maketic % BACKUPTICS];

	// [JN] Deny all player control events while active menu 
	// in multiplayer to eliminate movement and camera rotation.
 	if (netgame && (MenuActive || askforquit))
 	return;

 	// RestlessRodent -- If spectating then the player loses all input
 	memmove(&spect, cmd, sizeof(spect));
 	// [JN] Allow saving and pausing while spectating.
 	if (crl_spectating && !sendsave && !sendpause)
 		cmd = &spect;

//printf ("cons: %i\n",cmd->consistancy);

    strafe = gamekeydown[key_strafe] || gamekeydown[key_strafe2]
        || mouse_buttons(mousebstrafe, mousebstrafe2)
        || joybuttons[joybstrafe];

    // [crispy] when "always run" is active,
    // pressing the "run" key will result in walking
    speed = (key_speed >= NUMKEYS || key_speed2 >= NUMKEYS || joybspeed >= MAX_JOY_BUTTONS);
    speed ^= speedkeydown();
    crl_camzspeed = speed;

    // haleyjd: removed externdriver crap
    
    forward = side = look = arti = fly_height = 0;

//
// use two stage accelerative turning on the keyboard and joystick
//
    if (joyxmove < 0 || joyxmove > 0
        || gamekeydown[key_right] || gamekeydown[key_right2]
        || gamekeydown[key_left] || gamekeydown[key_left2])
        turnheld += ticdup;
    else
        turnheld = 0;
    if (turnheld < SLOWTURNTICS)
        tspeed = 2;             // slow turn
    else
        tspeed = speed;

    // [crispy] add quick 180° reverse
    if (gamekeydown[key_180turn] || gamekeydown[key_180turn2])
    {
        cmd->angleturn += ANG180 >> FRACBITS;
        gamekeydown[key_180turn] = gamekeydown[key_180turn2] = false;
    }

    // [crispy] toggle "always run"
    if (gamekeydown[key_crl_autorun] || gamekeydown[key_crl_autorun2])
    {
        static int joybspeed_old = 2;

        if (joybspeed >= MAX_JOY_BUTTONS)
        {
            joybspeed = joybspeed_old;
        }
        else
        {
            joybspeed_old = joybspeed;
            joybspeed = MAX_JOY_BUTTONS;
        }

        CT_SetMessage(&players[consoleplayer], joybspeed >= MAX_JOY_BUTTONS ?
                      CRL_AUTORUN_ON : CRL_AUTORUN_OFF, false, NULL);
        S_StartSound(NULL, sfx_switch);
        gamekeydown[key_crl_autorun] = gamekeydown[key_crl_autorun2] = false;
    }

    // [JN] Toggle mouse look.
    if (gamekeydown[key_crl_mlook] || gamekeydown[key_crl_mlook2])
    {
        crl_mouselook ^= 1;
        if (!crl_mouselook)
        {
            look = TOCENTER;
            // [PN] Reset spectator lookdir as well.
            CRL_ReportLookdir(TOCENTER);
        }
        CT_SetMessage(&players[consoleplayer], crl_mouselook ?
                      CRL_MLOOK_ON : CRL_MLOOK_OFF, false, NULL);
        S_StartSound(NULL, sfx_switch);
        gamekeydown[key_crl_mlook] = gamekeydown[key_crl_mlook2] = false;
    }

    if (gamekeydown[key_lookdown] || gamekeydown[key_lookdown2]
     || gamekeydown[key_lookup] || gamekeydown[key_lookup2])
    {
        lookheld += ticdup;
    }
    else
    {
        lookheld = 0;
    }
    if (lookheld < SLOWTURNTICS)
    {
        lspeed = 1;
    }
    else
    {
        lspeed = 2;
    }

    // [JN] Toggle vertical mouse movement.
    if (gamekeydown[key_crl_novert] || gamekeydown[key_crl_novert2])
    {
        novert ^= 1;
        CT_SetMessage(&players[consoleplayer], novert ?
                       CRL_NOVERT_ON : CRL_NOVERT_OFF, false, NULL);
        S_StartSound(NULL, sfx_switch);
        gamekeydown[key_crl_novert] = gamekeydown[key_crl_novert2] = false;
    }

//
// let movement keys cancel each other out
//
    if (strafe)
    {
        if (!cmd->angleturn)
        {
            if (gamekeydown[key_right] || gamekeydown[key_right2])
                side += sidemove[speed];
            if (gamekeydown[key_left] || gamekeydown[key_left2])
                side -= sidemove[speed];
            if (use_analog && joyxmove)
            {
                joyxmove = joyxmove * joystick_move_sensitivity / 10;
                joyxmove = (joyxmove > FRACUNIT) ? FRACUNIT : joyxmove;
                joyxmove = (joyxmove < -FRACUNIT) ? -FRACUNIT : joyxmove;
                side += FixedMul(sidemove[speed], joyxmove);
            }
            else if (joystick_move_sensitivity)
            {
                if (joyxmove > 0)
                    side += sidemove[speed];
                if (joyxmove < 0)
                    side -= sidemove[speed];
            }
        }
    }
    else
    {
        if (gamekeydown[key_right] || gamekeydown[key_right2])
            angle -= angleturn[tspeed];
        if (gamekeydown[key_left] || gamekeydown[key_left2])
            angle += angleturn[tspeed];
        if (use_analog && joyxmove)
        {
            // Cubic response curve allows for finer control when stick
            // deflection is small.
            joyxmove = FixedMul(FixedMul(joyxmove, joyxmove), joyxmove);
            joyxmove = joyxmove * joystick_turn_sensitivity / 10;
            angle -= FixedMul(angleturn[1], joyxmove);
        }
        else if (joystick_turn_sensitivity)
        {
            if (joyxmove > 0)
                angle -= angleturn[tspeed];
            if (joyxmove < 0)
                angle += angleturn[tspeed];
        }
    }

    if (gamekeydown[key_up] || gamekeydown[key_up2])
        forward += forwardmove[speed];
    if (gamekeydown[key_down] || gamekeydown[key_down2])
        forward -= forwardmove[speed];
    if (use_analog && joyymove)
    {
        joyymove = joyymove * joystick_move_sensitivity / 10;
        joyymove = (joyymove > FRACUNIT) ? FRACUNIT : joyymove;
        joyymove = (joyymove < -FRACUNIT) ? -FRACUNIT : joyymove;
        forward -= FixedMul(forwardmove[speed], joyymove);
    }
    else if (joystick_move_sensitivity)
    {
        if (joyymove < 0)
            forward += forwardmove[speed];
        if (joyymove > 0)
            forward -= forwardmove[speed];
    }
    if (gamekeydown[key_straferight] || gamekeydown[key_straferight2]
     || mouse_buttons(mousebstraferight, mousebstraferight2)
     || joybuttons[joybstraferight])
        side += sidemove[speed];
    if (gamekeydown[key_strafeleft] || gamekeydown[key_strafeleft2]
     || mouse_buttons(mousebstrafeleft, mousebstrafeleft2)
     || joybuttons[joybstrafeleft])
        side -= sidemove[speed];

    if (use_analog && joystrafemove)
    {
        joystrafemove = joystrafemove * joystick_move_sensitivity / 10;
        joystrafemove = (joystrafemove > FRACUNIT) ? FRACUNIT : joystrafemove;
        joystrafemove = (joystrafemove < -FRACUNIT) ? -FRACUNIT : joystrafemove;
        side += FixedMul(sidemove[speed], joystrafemove);
    }
    else if (joystick_move_sensitivity)
    {
        if (joystrafemove < 0)
            side -= sidemove[speed];
        if (joystrafemove > 0)
            side += sidemove[speed];
    }
    // Look up/down/center keys
    if (gamekeydown[key_lookup] || gamekeydown[key_lookup2])
    {
        look = lspeed;
    }
    if (gamekeydown[key_lookdown] || gamekeydown[key_lookdown2])
    {
        look = -lspeed;
    }
    /*
    if (use_analog && joylook)
    {
        joylook = joylook * joystick_look_sensitivity / 10;
        joylook = (joylook > FRACUNIT) ? FRACUNIT : joylook;
        joylook = (joylook < -FRACUNIT) ? -FRACUNIT : joylook;
        look = -FixedMul(2, joylook);
    }
    else if (joystick_look_sensitivity)
    {
        if (joylook < 0)
        {
            look = lspeed;
        }

        if (joylook > 0)
        {
            look = -lspeed;
        }
    }
    */
    // haleyjd: removed externdriver crap
    if (gamekeydown[key_lookcenter] || gamekeydown[key_lookcenter2])
    {
        look = TOCENTER;
    }

    // haleyjd: removed externdriver crap
    
    // Fly up/down/drop keys
    if (gamekeydown[key_flyup] || gamekeydown[key_flyup2])
    {
        fly_height = 5;          // note that the actual fly_height will be twice this
    }
    if (gamekeydown[key_flydown] || gamekeydown[key_flydown2])
    {
        fly_height = -5;
    }
    if (gamekeydown[key_flycenter] || gamekeydown[key_flycenter2])
    {
        fly_height = TOCENTER;
        // haleyjd: removed externdriver crap
        look = TOCENTER;
    }

    // Use artifact key
    if (gamekeydown[key_useartifact] || gamekeydown[key_useartifact2]
    ||  mouse_buttons(mousebuseartifact, mousebuseartifact2))
    {
        if ((gamekeydown[key_speed] || gamekeydown[key_speed2]) && !noartiskip)
        {
            if (players[consoleplayer].inventory[inv_ptr].type != arti_none)
            {
                gamekeydown[key_useartifact] = gamekeydown[key_useartifact2] = false;
                mousebuttons[mousebuseartifact] = mousebuttons[mousebuseartifact2] = false;
                cmd->arti = 0xff;       // skip artifact code
            }
        }
        else
        {
            if (inventory)
            {
                players[consoleplayer].readyArtifact =
                    players[consoleplayer].inventory[inv_ptr].type;
                inventory = false;
                cmd->arti = 0;
                usearti = false;
            }
            else if (usearti)
            {
                cmd->arti = players[consoleplayer].inventory[inv_ptr].type;
                usearti = false;
            }
        }
    }
    if ((gamekeydown[key_arti_tome] || gamekeydown[key_arti_tome2]
    || mouse_buttons(mouseb_arti_tome, mouseb_arti_tome2)) && !cmd->arti
        && !players[consoleplayer].powers[pw_weaponlevel2])
    {
        gamekeydown[key_arti_tome] = gamekeydown[key_arti_tome2] = false;
        mousebuttons[mouseb_arti_tome] = mousebuttons[mouseb_arti_tome2] = false;
        cmd->arti = arti_tomeofpower;
    }
    else if ((gamekeydown[key_arti_quartz] || gamekeydown[key_arti_quartz2]
    || mouse_buttons(mouseb_arti_quartz, mouseb_arti_quartz2)) && !cmd->arti
        && (players[consoleplayer].mo->health < MAXHEALTH))
    {
        gamekeydown[key_arti_quartz] = gamekeydown[key_arti_quartz2] = false;
        mousebuttons[mouseb_arti_quartz] = mousebuttons[mouseb_arti_quartz2] = false;
        cmd->arti = arti_health;
    }
    else if ((gamekeydown[key_arti_urn] || gamekeydown[key_arti_urn2]
    || mouse_buttons(mouseb_arti_urn, mouseb_arti_urn2)) && !cmd->arti)
    {
        gamekeydown[key_arti_urn] = gamekeydown[key_arti_urn2] = false;
        mousebuttons[mouseb_arti_urn] = mousebuttons[mouseb_arti_urn2] = false;
        cmd->arti = arti_superhealth;
    }
    else if ((gamekeydown[key_arti_bomb] || gamekeydown[key_arti_bomb2]
    || mouse_buttons(mouseb_arti_bomb, mouseb_arti_bomb2)) && !cmd->arti)
    {
        gamekeydown[key_arti_bomb] = gamekeydown[key_arti_bomb2] = false;
        mousebuttons[mouseb_arti_bomb] = mousebuttons[mouseb_arti_bomb2] = false;
        cmd->arti = arti_firebomb;
    }
    else if ((gamekeydown[key_arti_ring] || gamekeydown[key_arti_ring2]
    || mouse_buttons(mouseb_arti_ring, mouseb_arti_ring2)) && !cmd->arti)
    {
        gamekeydown[key_arti_ring] = gamekeydown[key_arti_ring2] = false;
        mousebuttons[mouseb_arti_ring] = mousebuttons[mouseb_arti_ring2] = false;
        cmd->arti = arti_invulnerability;
    }
    else if ((gamekeydown[key_arti_chaosdevice] || gamekeydown[key_arti_chaosdevice2]
    || mouse_buttons(mouseb_arti_chaosdevice, mouseb_arti_chaosdevice2)) && !cmd->arti)
    {
        gamekeydown[key_arti_chaosdevice] = gamekeydown[key_arti_chaosdevice2] = false;
        mousebuttons[mouseb_arti_chaosdevice] = mousebuttons[mouseb_arti_chaosdevice2] = false;
        cmd->arti = arti_teleport;
    }
    else if ((gamekeydown[key_arti_shadowsphere] || gamekeydown[key_arti_shadowsphere2]
    || mouse_buttons(mouseb_arti_shadowsphere, mouseb_arti_shadowsphere2)) && !cmd->arti)
    {
        gamekeydown[key_arti_shadowsphere] = gamekeydown[key_arti_shadowsphere2] = false;
        mousebuttons[mouseb_arti_shadowsphere] = mousebuttons[mouseb_arti_shadowsphere2] = false;
        cmd->arti = arti_invisibility;
    }
    else if ((gamekeydown[key_arti_wings] || gamekeydown[key_arti_wings2]
    || mouse_buttons(mouseb_arti_wings, mouseb_arti_wings2)) && !cmd->arti)
    {
        gamekeydown[key_arti_wings] = gamekeydown[key_arti_wings2] = false;
        mousebuttons[mouseb_arti_wings] = mousebuttons[mouseb_arti_wings2] = false;
        cmd->arti = arti_fly;
    }
    else if ((gamekeydown[key_arti_torch] || gamekeydown[key_arti_torch2]
    || mouse_buttons(mouseb_arti_torch, mouseb_arti_torch2)) && !cmd->arti)
    {
        gamekeydown[key_arti_torch] = gamekeydown[key_arti_torch2] = false;
        mousebuttons[mouseb_arti_torch] = mousebuttons[mouseb_arti_torch2] = false;
        cmd->arti = arti_torch;
    }
    else if ((gamekeydown[key_arti_morph] || gamekeydown[key_arti_morph2]
    || mouse_buttons(mouseb_arti_morph, mouseb_arti_morph2)) && !cmd->arti)
    {
        gamekeydown[key_arti_morph] = gamekeydown[key_arti_morph2] = false;
        mousebuttons[mouseb_arti_morph] = mousebuttons[mouseb_arti_morph2] = false;
        cmd->arti = arti_egg;
    }

//
// buttons
//
    cmd->chatchar = CT_dequeueChatChar();

    if (gamekeydown[key_fire] || gamekeydown[key_fire2]
        || mouse_buttons(mousebfire, mousebfire2)
        || joybuttons[joybfire])
        cmd->buttons |= BT_ATTACK;

    if (gamekeydown[key_use] || gamekeydown[key_use2] || mouse_buttons(mousebuse, mousebuse2) || joybuttons[joybuse])
    {
        cmd->buttons |= BT_USE;
        dclicks = 0;            // clear double clicks if hit use button
    }

    // If the previous or next weapon button is pressed, the
    // next_weapon variable is set to change weapons when
    // we generate a ticcmd.  Choose a new weapon.
    // (Can't weapon cycle when the player is a chicken)

    if (gamestate == GS_LEVEL
     && players[consoleplayer].chickenTics == 0 && next_weapon != 0)
    {
        i = G_NextWeapon(next_weapon);
        cmd->buttons |= BT_CHANGE;
        cmd->buttons |= i << BT_WEAPONSHIFT;
    }
    else
    {
        for (i=0; (size_t)i<arrlen(weapon_keys); ++i)
        {
            const int key  = *weapon_keys[i].primary;
            const int key2 = *weapon_keys[i].secondary;

            if (gamekeydown[key] || gamekeydown[key2])
            {
                cmd->buttons |= BT_CHANGE; 
                cmd->buttons |= i<<BT_WEAPONSHIFT; 
                break; 
            }
        }
    }

    next_weapon = 0;

    // [JN] CRL - move spectator camera up and down.
    if (crl_spectating)
    {
        if (gamekeydown[key_crl_cameraup] || gamekeydown[key_crl_cameraup2]
        ||  gamekeydown[key_flyup] || gamekeydown[key_flyup2])
        {
            CRL_ImpulseCameraVert(true, crl_camzspeed ? 16 : 8);
        }
        if (gamekeydown[key_crl_cameradown] || gamekeydown[key_crl_cameradown2]
        ||  gamekeydown[key_flydown] || gamekeydown[key_flydown2])
        {
            CRL_ImpulseCameraVert(false, crl_camzspeed ? 16 : 8);
        }
    }

    // [JN] CRL - strict these functions to singleplayer-only
    // for keeping demo compatibility.
    if (singleplayer)
    {
        // Spectator - go to camera position.
        if ((gamekeydown[key_crl_cameramoveto] || gamekeydown[key_crl_cameramoveto2])
        && crl_spectating)
        {
            CT_SetMessage(&players[consoleplayer], "MOVE TO CAMERA POSITION", false, NULL);
            CRL_MoveTo_Camera();
            crl_spectating = 0;
        }

        // Iimitate jump by Arch-Vile's attack (press).
        if (gamekeydown[key_crl_vilebomb] || gamekeydown[key_crl_vilebomb2])
        {
            CRL_vilebomb = true;
        }
        else
        {
            CRL_vilebomb = false;
        }

        // Iimitate jump by Arch-Vile's attack (hold).
        if (gamekeydown[key_crl_vilefly] || gamekeydown[key_crl_vilefly2])
        {
            // Allow airborne controls.
            // Will be disabled in P_ZMovement after player landing.
            CRL_aircontrol = true;
            // Copied over from A_VileAttack:
            players[consoleplayer].mo->momz = 1000*FRACUNIT / players[consoleplayer].mo->info->mass;
        }

        // SSG - Move to MAX.
        if (gamekeydown[key_crl_moveto_ssg_max] || gamekeydown[key_crl_moveto_ssg_max2])
        {
            CT_SetMessage(&players[consoleplayer], "MOVE TO SSG MAX", false, NULL);
            CRL_MoveTo_SSG_MAX();
        }

        // SSG - Clear MAX.
        if (gamekeydown[key_crl_clear_ssg_max] || gamekeydown[key_crl_clear_ssg_max2])
        {
            CRL_Clear_SSG_MAX();
            CRL_Get_Render_MAX(&CRL_MAX_ssg);
            CT_SetMessage(&players[consoleplayer], "CLEARED SSG MAX", false, NULL);
        }

        // SEG - Move to MAX.
        if (gamekeydown[key_crl_moveto_seg_max] || gamekeydown[key_crl_moveto_seg_max2])
        {
            CT_SetMessage(&players[consoleplayer], "MOVE TO SEG MAX", false, NULL);
            CRL_MoveTo_SEG_MAX();
        }

        // SEG - Clear MAX.
        if (gamekeydown[key_crl_clear_seg_max] || gamekeydown[key_crl_clear_seg_max2])
        {
            CRL_Clear_SEG_MAX();
            CRL_Get_Render_MAX(&CRL_MAX_seg);
            CT_SetMessage(&players[consoleplayer], "CLEARED SEG MAX", false, NULL);
        }

        // OPN - Move to MAX.
        if (gamekeydown[key_crl_moveto_opn_max] || gamekeydown[key_crl_moveto_opn_max2])
        {
            CT_SetMessage(&players[consoleplayer], "MOVE TO OPN MAX", false, NULL);
            CRL_MoveTo_OPN_MAX();
        }

        // OPN - Clear MAX.
        if (gamekeydown[key_crl_clear_opn_max] || gamekeydown[key_crl_clear_opn_max2])
        {
            CRL_Clear_OPN_MAX();
            CRL_Get_Render_MAX(&CRL_MAX_opn);
            CT_SetMessage(&players[consoleplayer], "CLEARED OPN MAX", false, NULL);
        }

        // PLN - Move to MAX.
        if (gamekeydown[key_crl_moveto_pln_max] || gamekeydown[key_crl_moveto_pln_max2])
        {
            CT_SetMessage(&players[consoleplayer], "MOVE TO PLN MAX", false, NULL);
            CRL_MoveTo_PLN_MAX();
        }

        // PLN - Clear MAX.
        if (gamekeydown[key_crl_clear_pln_max] || gamekeydown[key_crl_clear_pln_max2])
        {
            CRL_Clear_PLN_MAX();
            CRL_Get_Render_MAX(&CRL_MAX_pln);
            CT_SetMessage(&players[consoleplayer], "CLEARED PLN MAX", false, NULL);
        }

        // Clear ALL MAX.
        if (gamekeydown[key_crl_clear_all_max] || gamekeydown[key_crl_clear_all_max2])
        {
            CRL_Clear_ALL_MAX();
            CRL_Get_Render_MAX(&CRL_MAX_ssg);
            CRL_Get_Render_MAX(&CRL_MAX_seg);
            CRL_Get_Render_MAX(&CRL_MAX_opn);
            CRL_Get_Render_MAX(&CRL_MAX_pln);
            CT_SetMessage(&players[consoleplayer], "CLEARED ALL MAX VALUES", false, NULL);
        }
    }

//
// mouse
//
    if (mouse_buttons(mousebforward, mousebforward2))
    {
        forward += forwardmove[speed];
    }

    if (mouse_buttons(mousebbackward, mousebbackward2))
    {
	forward -= forwardmove[speed];
    }

    // Double click to use can be disabled 
   
    if (dclick_use)
    {
	//
	// forward double click
	//
    // [PN] Collapse both bindings into one state. With a single dclickstate
    // for two buttons, an unbound second button never matches it, so the
    // state machine kept toggling and holding forward fired use.
    const boolean bforward = mousebuttons[mousebforward]
                          || mousebuttons[mousebforward2];

    if (bforward != dclickstate && dclicktime > 1)
    {
        dclickstate = bforward;

        if (dclickstate)
            dclicks++;

        if (dclicks == 2)
        {
            cmd->buttons |= BT_USE;
            dclicks = 0;
        }
        else
            dclicktime = 0;
    }
    else
    {
        dclicktime += ticdup;
        if (dclicktime > 20)
        {
            dclicks = 0;
            dclickstate = 0;
        }
    }

	//
	// strafe double click
	//

	bstrafe = mouse_buttons(mousebstrafe, mousebstrafe2) || joybuttons[joybstrafe];
	if (bstrafe != dclickstate2 && dclicktime2 > 1)
	{
	    dclickstate2 = bstrafe;
	    if (dclickstate2)
		dclicks2++;
	    if (dclicks2 == 2)
	    {
		cmd->buttons |= BT_USE;
		dclicks2 = 0;
	    }
	    else
		dclicktime2 = 0;
	}
	else
	{
	    dclicktime2 += ticdup;
	    if (dclicktime2 > 20)
	    {
		dclicks2 = 0;
		dclickstate2 = 0;
	    }
	}
    }

    if (strafe)
    {
        side += CarryMouseSide(I_AccelerateMouse(mousex) * mouse_x_sensitivity
                                  / I_MouseStrafeDivisor());
    }
    else
    {
        if (!crl_spectating)
        cmd->angleturn += CarryMouseSide(mousex);
        else
        angle -= mousex*0x8;
    }

    // No mouse movement in previous frame?

    mousex_angleturn = cmd->angleturn;

    if (mousex_angleturn == 0)
    {
        testcontrols_mousespeed = 0;
    }

    if (angle)
    {
        if (!crl_spectating)
        {
        cmd->angleturn = CarryAngle(cmd->angleturn + angle);
        localview.ticangleturn = (cmd->angleturn - mousex_angleturn);
        }
        else
        {
        const short old_angleturn = cmd->angleturn;
        cmd->angleturn = spect_angle = CarryAngle(localview.rawangle + angle);
        localview.ticangleturn = cmd->angleturn - old_angleturn;
        }
    }

    if (cmd->lookdir)
    {
        if (demorecording || lowres_turn)
        {
            // [Dasperal] Skip mouse look if it is TOCENTER cmd
            if (look != TOCENTER)
            {
                // [crispy] Map mouse movement to look variable when recording
                look += cmd->lookdir / MLOOKUNITLOWRES;

                // [crispy] Limit to max speed of keyboard look up/down
                if (look > 2)
                    look = 2;
                else if (look < -2)
                    look = -2;
            }
            cmd->lookdir = 0;
        }
        else
        {
            // [Dasperal] Allow precise vertical look with near 0 mouse movement
            if (cmd->lookdir > 0)
                cmd->lookdir = (cmd->lookdir + MLOOKUNIT - 1) / MLOOKUNIT;
            else
                cmd->lookdir = (cmd->lookdir - MLOOKUNIT + 1) / MLOOKUNIT;
        }
    }
    else if (!novert)
    {
        forward += CarryMouseVert(CalcMouseVert(mousey) / MLOOKUNIT);
    }

    mousex = mousey = 0;

    if (forward > MAXPLMOVE)
        forward = MAXPLMOVE;
    else if (forward < -MAXPLMOVE)
        forward = -MAXPLMOVE;
    if (side > MAXPLMOVE)
        side = MAXPLMOVE;
    else if (side < -MAXPLMOVE)
        side = -MAXPLMOVE;

    cmd->forwardmove += forward;
    cmd->sidemove += side;

    // [crispy]
    localview.angle = 0;
    localview.rawangle = 0.0;
    prevcarry = carry;

    // [PN] Clear the mouse button latch array after the ticcmd has been built.
    // This ensures that impulse buttons (e.g. mouse wheel) that were pressed
    // and released within a single tic are not carried over to the next tic.
    memset(mousebutton_latch_array, 0, sizeof(mousebutton_latch_array));

    if (players[consoleplayer].playerstate == PST_LIVE)
    {
        if (look < 0)
        {
            look += 16;
        }
        cmd->lookfly = look;
    }
    if (fly_height < 0)
    {
        fly_height += 16;
    }
    cmd->lookfly |= fly_height << 4;

//
// special buttons
//
    if (sendpause)
    {
        sendpause = false;
        cmd->buttons = BT_SPECIAL | BTS_PAUSE;
    }

    if (sendsave)
    {
        sendsave = false;
        cmd->buttons =
            BT_SPECIAL | BTS_SAVEGAME | (savegameslot << BTS_SAVESHIFT);
    }

    if (lowres_turn)
    {
        if (shortticfix)
        {
            signed short desired_angleturn;

            desired_angleturn = cmd->angleturn;

            // round angleturn to the nearest 256 unit boundary
            // for recording demos with single byte values for turn

            cmd->angleturn = (desired_angleturn + 128) & 0xff00;

            if (angle)
            {
                localview.ticangleturn = cmd->angleturn - mousex_angleturn;
            }

            // Carry forward the error from the reduced resolution to the
            // next tic, so that successive small movements can accumulate.

            prevcarry.angle += desired_angleturn - cmd->angleturn;
        }
        else
        {
            // truncate angleturn to the nearest 256 boundary
            // for recording demos with single byte values for turn
            cmd->angleturn &= 0xff00;
        }
    }

    // RestlessRodent -- If spectating, send the movement commands instead
    if (crl_spectating && !MenuActive && !askforquit)
    	CRL_ImpulseCamera(cmd->forwardmove, cmd->sidemove, spect_angle); 
}


/*
==============
=
= G_DoLoadLevel
=
==============
*/

void G_DoLoadLevel(void)
{
    int i;

    levelstarttic = gametic;    // for time calculation

    if (wipegamestate == GS_LEVEL)
    {
        wipegamestate = -1;             // force a wipe
    }

    gamestate = GS_LEVEL;
    for (i = 0; i < MAXPLAYERS; i++)
    {
        if (playeringame[i] && players[i].playerstate == PST_DEAD)
            players[i].playerstate = PST_REBORN;
        memset(players[i].frags, 0, sizeof(players[i].frags));
    }

    // [JN] CRL - wand start game mode.
    if (crl_pistol_start)
    {
        if (singleplayer)
        {
            G_PlayerReborn(0);
        }
        else if ((demoplayback || netdemo) /*&& !singledemo*/)
        {
            // no-op - silently ignore pistolstart when playing demo from the
            // demo reel
            // [JN] Do not rely on "singledemo" here to allow to play multiple
            // levels demo with Wand start mode enabled.
        }
        else
        {
            const char message[] = "Wand start game mode is not supported"
                                   " for demos and network play. Please disable"
                                   " Wand start mode in Gameplay Features"
                                   " menu.";
            if (!demo_p) demorecording = false;
            I_Error(message);
        }
    }

    P_SetupLevel(gameepisode, gamemap, 0, gameskill);
    // [JN] Do not reset chosen player view across levels in multiplayer
    // demo playback. However, it must be reset when starting a new game.
    if (usergame)
    {
        displayplayer = consoleplayer;      // view the guy you are playing
    }
    gameaction = ga_nothing;
    Z_CheckHeap();

//
// clear cmd building stuff
//

    memset(gamekeydown, 0, sizeof(gamekeydown));
    joyxmove = joyymove = joystrafemove = 0;
    mousex = mousey = 0;
    memset(&localview, 0, sizeof(localview)); // [crispy]
    I_ResetSmoothViewAngle();
    memset(&carry, 0, sizeof(carry)); // [crispy]
    memset(&prevcarry, 0, sizeof(prevcarry)); // [crispy]
    memset(&basecmd, 0, sizeof(basecmd)); // [crispy]
    sendpause = sendsave = paused = false;
    // [PN] Resume music playback after loading a savegame,
    // in case the game was previously paused. This prevents
    // the current track from staying silent even though
    // S_StartSong() skips restarting it.
    S_ResumeSound();
    memset(mousearray, 0, sizeof(mousearray));
    memset(mousebutton_latch_array, 0, sizeof(mousebutton_latch_array));
    memset(joyarray, 0, sizeof(joyarray));

    if (testcontrols)
    {
        CT_SetMessage(&players[consoleplayer], "PRESS ESCAPE TO QUIT.", false, NULL);
    }
}

static void SetJoyButtons(unsigned int buttons_mask)
{
    int i;

    for (i=0; i<MAX_JOY_BUTTONS; ++i)
    {
        int button_on = (buttons_mask & (1 << i)) != 0;

        // Detect button press:

        if (!joybuttons[i] && button_on)
        {
            // Weapon cycling:

            if (i == joybprevweapon)
            {
                next_weapon = -1;
            }
            else if (i == joybnextweapon)
            {
                next_weapon = 1;
            }
        }

        joybuttons[i] = button_on;
    }
}

// If an InventoryMove*() function is called when the inventory is not active,
// it will instead activate the inventory without attempting to change the
// selected item. This action is indicated by a return value of false.
// Otherwise, it attempts to change items and will return a value of true.

static boolean InventoryMoveLeft(void)
{
    inventoryTics = 5 * TICRATE;

    // [JN] Do not pop-up while active menu or demo playback.
    if (MenuActive || demoplayback)
    {
        return false;
    }

    if (!inventory)
    {
        inventory = true;
        return false;
    }
    inv_ptr--;
    if (inv_ptr < 0)
    {
        inv_ptr = 0;
    }
    else
    {
        curpos--;
        if (curpos < 0)
        {
            curpos = 0;
        }
    }
    return true;
}

static boolean InventoryMoveRight(void)
{
    player_t *plr;

    plr = &players[consoleplayer];
    inventoryTics = 5 * TICRATE;

    // [JN] Do not pop-up while active menu or demo playback.
    if (MenuActive || demoplayback)
    {
        return false;
    }

    if (!inventory)
    {
        inventory = true;
        return false;
    }
    inv_ptr++;
    if (inv_ptr >= plr->inventorySlotNum)
    {
        inv_ptr--;
        if (inv_ptr < 0)
            inv_ptr = 0;
    }
    else
    {
        curpos++;
        if (curpos > CURPOS_MAX)
        {
            curpos = CURPOS_MAX;
        }
    }
    return true;
}

static void SetMouseButtons(unsigned int buttons_mask)
{
    int i;
    player_t *plr;

    plr = &players[consoleplayer];

    for (i=0; i<MAX_MOUSE_BUTTONS; ++i)
    {
        unsigned int button_on = (buttons_mask & (1 << i)) != 0;

        // Detect button press:

        if (!mousebuttons[i] && button_on)
        {
            // [PN] Latch the button press so it is visible for at least
            // one ticcmd, even if the button is released before G_BuildTiccmd
            // is called. This fixes mouse wheel actions assigned to fire,
            // strafe, use, etc.
            mousebutton_latch[i] = true;

            // [JN] CRL - move spectator camera up/down.
            if (crl_spectating && !MenuActive && !askforquit)
            {
                if (i == 4)  // Hardcoded mouse wheel down
                {
                    CRL_ImpulseCameraVert(false, crl_camzspeed ? 64 : 32); 
                }
                else
                if (i == 3)  // Hardcoded Mouse wheel down
                {
                    CRL_ImpulseCameraVert(true, crl_camzspeed ? 64 : 32);
                }
            }
            else
            {
                if (i == mousebprevweapon || i == mousebprevweapon2)
                {
                    next_weapon = -1;
                }
                else if (i == mousebnextweapon || i == mousebnextweapon2)
                {
                    next_weapon = 1;
                }
                else if (i == mousebinvleft || i == mousebinvleft2)
                {
                    InventoryMoveLeft();
                }
                else if (i == mousebinvright || i == mousebinvright2)
                {
                    InventoryMoveRight();
                }
                else if (i == mousebuseartifact || i == mousebuseartifact2)
                {
                    if (!inventory)
                    {
                        plr->readyArtifact = plr->inventory[inv_ptr].type;
                    }
                    usearti = true;
                }
            }
        }

        mousebuttons[i] = button_on;
    }
}

/*
===============================================================================
=
= G_Responder
=
= get info needed to make ticcmd_ts for the players
=
===============================================================================
*/

boolean G_Responder(event_t * ev)
{
    player_t *plr;

    plr = &players[consoleplayer];

    // [crispy] demo fast-forward
    if (ev->type == ev_keydown
    && (ev->data1 == key_crl_demospeed || ev->data1 == key_crl_demospeed2)
    && (demoplayback || gamestate == GS_DEMOSCREEN))
    {
        singletics = !singletics;
        return (true);
    }

    if (ev->type == ev_keyup
    && (ev->data1 == key_useartifact || ev->data1 == key_useartifact2))
    {                           // flag to denote that it's okay to use an artifact
        if (!inventory)
        {
            plr->readyArtifact = plr->inventory[inv_ptr].type;
        }
        usearti = true;
    }

    // Check for spy mode player cycle
    if (gamestate == GS_LEVEL && ev->type == ev_keydown
        && (ev->data1 == key_spy || ev->data1 == key_spy2)
        && !deathmatch)
    {                           // Cycle the display player
        do
        {
            displayplayer++;
            if (displayplayer == MAXPLAYERS)
            {
                displayplayer = 0;
            }
        }
        while (!playeringame[displayplayer]
               && displayplayer != consoleplayer);
        return (true);
    }

    // [JN] CRL - same to Doom behavior:
    // any other key pops up menu if in demos
    if (gameaction == ga_nothing && !singledemo && !askforquit
    && (demoplayback || gamestate == GS_DEMOSCREEN)) 
    {
        if (ev->type == ev_keydown
        || (ev->type == ev_mouse && ev->data1 &&
           !ev->data2 && !ev->data3)  // [JN] Do not consider mouse movement as pressing.
        || (ev->type == ev_joystick && ev->data1))
        {
            MN_ActivateMenu (); 
            return (true); 
        } 
        return (false); 
    } 

    if (ev->type == ev_keydown
     && (ev->data1 == key_crl_rewind || ev->data1 == key_crl_rewind2))
    {
        G_Rewind();
        return true;
    }

    if (gamestate == GS_LEVEL)
    {
        if (CT_Responder(ev))
        {                       // Chat ate the event
            return (true);
        }
        if (SB_Responder(ev))
        {                       // Status bar ate the event
            return (true);
        }
        if (AM_Responder(ev))
        {                       // Automap ate the event
            return (true);
        }

        if (players[consoleplayer].cheatTics)
        {
            // [JN] Reset cheatTics if user have opened menu or moved/pressed mouse buttons.
            if (MenuActive || ev->type == ev_mouse)
            {
                players[consoleplayer].cheatTics = 0;
            }
            // [JN] Prevent other keys while cheatTics is running after typing "ID".
            if (players[consoleplayer].cheatTics > 0)
            {
                return true;
            }
        }
    }

    if (ev->type == ev_mouse)
    {
        testcontrols_mousespeed = abs(ev->data2);
    }

    if (ev->type == ev_keydown
    && (ev->data1 == key_prevweapon || ev->data1 == key_prevweapon2))
    {
        next_weapon = -1;
    }
    else if (ev->type == ev_keydown
    && (ev->data1 == key_nextweapon || ev->data1 == key_nextweapon2))
    {
        next_weapon = 1;
    }

    switch (ev->type)
    {
        case ev_keydown:
            if (ev->data1 == key_invleft || ev->data1 == key_invleft2)
            {
                inventoryTics = 5 * 35;
                if (!inventory)
                {
                    inventory = true;
                    break;
                }
                inv_ptr--;
                if (inv_ptr < 0)
                {
                    inv_ptr = 0;
                }
                else
                {
                    curpos--;
                    if (curpos < 0)
                    {
                        curpos = 0;
                    }
                }
                return (true);
            }
            if (ev->data1 == key_invright || ev->data1 == key_invright2)
            {
                inventoryTics = 5 * 35;
                if (!inventory)
                {
                    inventory = true;
                    break;
                }
                inv_ptr++;
                if (inv_ptr >= plr->inventorySlotNum)
                {
                    inv_ptr--;
                    if (inv_ptr < 0)
                        inv_ptr = 0;
                }
                else
                {
                    curpos++;
                    if (curpos > 6)
                    {
                        curpos = 6;
                    }
                }
                return (true);
            }
            if ((ev->data1 == key_pause || ev->data1 == key_pause2) && !MenuActive)
            {
                sendpause = true;
                return (true);
            }
            if (ev->data1 < NUMKEYS)
            {
                gamekeydown[ev->data1] = true;
            }
            // [JN] CRL - Toggle extended HUD.
            if (ev->data1 == key_crl_extendedhud || ev->data1 == key_crl_extendedhud2)
            {
                crl_extended_hud ^= 1;
                CT_SetMessage(plr, crl_extended_hud ?
                              CRL_EXTHUD_ON : CRL_EXTHUD_OFF, false, NULL);
                // Redraw status bar to possibly clean up 
                // remainings of demo progress bar.
                SB_state = -1;
            }
            // [JN] CRL - Toggle spectator mode.
            if (ev->data1 == key_crl_spectator || ev->data1 == key_crl_spectator2)
            {
                crl_spectating ^= 1;
                CT_SetMessage(plr, crl_spectating ?
                              CRL_SPECTATOR_ON : CRL_SPECTATOR_OFF, false, NULL);
                if (crl_spectating)
                    I_SetPalette(W_CacheLumpName(DEH_String("PLAYPAL"), PU_CACHE));
                else
                    CRL_ReloadPalette();
            }
            // [JN] CRL - Toggle sneaking mode.
            if (ev->data1 == key_crl_sneaking || ev->data1 == key_crl_sneaking2)
            {
                crl_sneaking ^= 1;
                CT_SetMessage(plr, crl_sneaking ?
                              CRL_SNEAKING_ON : CRL_SNEAKING_OFF, false, NULL);
                CRL_InvalidateSneak();
            }
            // [JN] CRL - Toggle freeze mode.
            if (ev->data1 == key_crl_freeze || ev->data1 == key_crl_freeze2)
            {
                // Allow freeze only in single player game, otherwise desyncs may occur.
                if (demorecording)
                {
                    CT_SetMessage(plr, CRL_FREEZE_NA_R, false, NULL);
                    return true;
                }            
                if (demoplayback)
                {
                    CT_SetMessage(plr, CRL_FREEZE_NA_P, false, NULL);
                    return true;
                }   
                if (netgame)
                {
                    CT_SetMessage(plr, CRL_FREEZE_NA_N, false, NULL);
                    return true;
                }   
                crl_freeze ^= 1;

                CT_SetMessage(plr, crl_freeze ?
                              CRL_FREEZE_ON : CRL_FREEZE_OFF, false, NULL);
            }
            // [JN] CRL (Woof!) - Toggle Buddha mode.
            if (ev->data1 == key_crl_buddha || ev->data1 == key_crl_buddha2)
            {
                // Allow Buddha mode only in single player game, otherwise desyncs may occur.
                if (demorecording)
                {
                    CT_SetMessage(plr, CRL_BUDDHA_NA_R , false, NULL);
                    return true;
                }
                if (demoplayback)
                {
                    CT_SetMessage(plr, CRL_BUDDHA_NA_P , false, NULL);
                    return true;
                }
                if (netgame)
                {
                    CT_SetMessage(plr, CRL_BUDDHA_NA_N , false, NULL);
                    return true;
                }
                plr->cheats ^= CF_BUDDHA;
                CT_SetMessage(plr, plr->cheats & CF_BUDDHA ?
                              CRL_BUDDHA_ON : CRL_BUDDHA_OFF, false, NULL);
            }
            // [JN] CRL - Toggle notarget mode.
            if (ev->data1 == key_crl_notarget || ev->data1 == key_crl_notarget2)
            {
                // Allow notarget only in single player game, otherwise desyncs may occur.
                if (demorecording)
                {
                    CT_SetMessage(plr, CRL_NOTARGET_NA_R, false, NULL);
                    return true;
                }
                if (demoplayback)
                {
                    CT_SetMessage(plr, CRL_NOTARGET_NA_P, false, NULL);
                    return true;
                }
                if (netgame)
                {
                    CT_SetMessage(plr, CRL_NOTARGET_NA_N, false, NULL);
                    return true;
                }   

                plr->cheats ^= CF_NOTARGET;

                CT_SetMessage(plr, plr->cheats & CF_NOTARGET ?
                              CRL_NOTARGET_ON : CRL_NOTARGET_OFF, false, NULL);
            }
            // [JN] CRL - Toggle nomomentum mode.
            if (ev->data1 == key_crl_nomomentum || ev->data1 == key_crl_nomomentum2)
            {
                // Allow no momentum only in single player game, otherwise desyncs may occur.
                if (demorecording)
                {
                    CT_SetMessage(plr, CRL_NOMOMENTUM_NA_R, false, NULL);
                    return true;
                }
                if (demoplayback)
                {
                    CT_SetMessage(plr, CRL_NOMOMENTUM_NA_P, false, NULL);
                    return true;
                }
                if (netgame)
                {
                    CT_SetMessage(plr, CRL_NOMOMENTUM_NA_N, false, NULL);
                    return true;
                }   

                plr->cheats ^= CF_NOMOMENTUM;

                CT_SetMessage(plr, plr->cheats & CF_NOMOMENTUM ?
                              CRL_NOMOMENTUM_ON : CRL_NOMOMENTUM_OFF, false, NULL);
            }
            // [JN] CRL - Toggle static engine limits.
            if (ev->data1 == key_crl_limits)
            {
                crl_vanilla_limits ^= 1;
            
                // [JN] CRL - re-define static engine limits.
                CRL_SetStaticLimits("HERETIC+");
                CT_SetMessage(plr, crl_vanilla_limits ?
                              CRL_VANILLA_LIMITS_ON : CRL_VANILLA_LIMITS_OFF, false, NULL);
            }     
            return (true);      // eat key down events

        case ev_keyup:
            if (ev->data1 < NUMKEYS)
            {
                gamekeydown[ev->data1] = false;
            }
            return (false);     // always let key up events filter down

        case ev_mouse:
            // [JN] Do not treat mouse movement as a button press.
            // Prevents the player from firing a weapon when holding LMB
            // and moving the mouse after loading the game.
            if (!ev->data2 && !ev->data3)
            SetMouseButtons(ev->data1);
            mousex += ev->data2;
            mousey += ev->data3;
            return (true);      // eat events

        case ev_joystick:
            SetJoyButtons(ev->data1);
            joyxmove = ev->data2;
            joyymove = ev->data3;
            joystrafemove = ev->data4;
            return (true);      // eat events

        default:
            break;
    }
    return (false);
}

// [crispy] For fast polling.
void G_FastResponder (void)
{
    if (newfastmouse)
    {
        mousex += fastmouse.data2;
        mousey += fastmouse.data3;

        newfastmouse = false;
    }
}

// [crispy]
void G_PrepTiccmd (void)
{
    const boolean strafe = gamekeydown[key_strafe] || gamekeydown[key_strafe2] ||
        mouse_buttons(mousebstrafe, mousebstrafe2) || joybuttons[joybstrafe];

    // [JN] Deny camera rotation/looking while active menu in multiplayer.
    if (netgame && (MenuActive || askforquit))
    {
        mousex = 0;
        mousey = 0;
        return;
    }

    if (mousex && !strafe)
    {
        localview.rawangle -= CalcMouseAngle(mousex);
        basecmd.angleturn = CarryAngle(localview.rawangle);
        localview.angle = (basecmd.angleturn << 16);
        mousex = 0;
    }

    if (!MenuActive && !askforquit && mousey && crl_mouselook)
    {
        const double vert = CalcMouseVert(mousey) / MLOOKUNIT;
        const int delta = mouse_y_invert ? CarryPitch(-vert) : CarryPitch(vert);
        // [PN] Spectator mouse look
        if (!crl_spectating)
        {
            basecmd.lookdir += delta;
            basecmd.r_lookdir += delta;
        }
        CRL_LimitLookdir(delta);
        mousey = 0;
    }
}

/*
===============================================================================
=
= G_Ticker
=
===============================================================================
*/

void G_Ticker(void)
{
    int i, buf;
    ticcmd_t *cmd = NULL;

//
// do player reborns if needed
//
    for (i = 0; i < MAXPLAYERS; i++)
        if (playeringame[i] && players[i].playerstate == PST_REBORN)
            G_DoReborn(i);

//
// do things to change the game state
//
    while (gameaction != ga_nothing)
    {
        switch (gameaction)
        {
            case ga_loadlevel:
                G_DoLoadLevel();
                break;
            case ga_newgame:
                G_DoNewGame();
                break;
            case ga_loadgame:
                G_DoLoadGame();
                break;
            case ga_savegame:
                G_DoSaveGame();
                break;
            case ga_playdemo:
                G_DoPlayDemo();
                break;
            case ga_rewind:
                G_LoadAutoKeyframe();
                break;
            case ga_screenshot:
                V_ScreenShot("HTIC%02i.%s");
                gameaction = ga_nothing;
                break;
            case ga_completed:
                G_DoCompleted();
                break;
            case ga_worlddone:
                G_DoWorldDone();
                break;
            case ga_victory:
                F_StartFinale();
                break;
            default:
                break;
        }
    }


//
// get commands, check consistancy, and build new consistancy check
//
    //buf = gametic%BACKUPTICS;
    buf = (gametic / ticdup) % BACKUPTICS;

    for (i = 0; i < MAXPLAYERS; i++)
        if (playeringame[i])
        {
            cmd = &players[i].cmd;

            memcpy(cmd, &netcmds[i], sizeof(ticcmd_t));

            if (demoplayback)
                G_ReadDemoTiccmd(cmd);
            if (demorecording)
                G_WriteDemoTiccmd(cmd);

            if (netgame && !netdemo && !(gametic % ticdup))
            {
                if (gametic > BACKUPTICS
                    && consistancy[i][buf] != cmd->consistancy)
                {
                    I_Error("consistency failure (%i should be %i)",
                            cmd->consistancy, consistancy[i][buf]);
                }
                if (players[i].mo)
                    consistancy[i][buf] = players[i].mo->x;
                else
                    consistancy[i][buf] = rndindex;
            }
        }

    // [crispy] increase demo tics counter
    if (demoplayback || demorecording)
    {
        defdemotics++;
    }

//
// check for special buttons
//
    for (i = 0; i < MAXPLAYERS; i++)
        if (playeringame[i])
        {
            if (players[i].cmd.buttons & BT_SPECIAL)
            {
                switch (players[i].cmd.buttons & BT_SPECIALMASK)
                {
                    case BTS_PAUSE:
                        paused ^= 1;
                        if (paused)
                        {
                            S_PauseSound();
                        }
                        else
                        {
                            S_ResumeSound();
                        }
                        break;

                    case BTS_SAVEGAME:
                        if (!savedescription[0])
                        {
                            if (netgame)
                            {
                                M_StringCopy(savedescription,
                                             DEH_String("NET GAME"),
                                             sizeof(savedescription));
                            }
                            else
                            {
                                M_StringCopy(savedescription,
                                             DEH_String("SAVE GAME"),
                                             sizeof(savedescription));
                            }
                        }
                        savegameslot =
                            (players[i].cmd.
                             buttons & BTS_SAVEMASK) >> BTS_SAVESHIFT;
                             P_RequestSavePreviewCapture();
                        gameaction = ga_savegame;
                        break;
                }
            }
        }
    // turn inventory off after a certain amount of time
    if (inventory && !(--inventoryTics))
    {
        players[consoleplayer].readyArtifact =
            players[consoleplayer].inventory[inv_ptr].type;
        inventory = false;
        cmd->arti = 0;
    }

    oldleveltime = realleveltime;
//
// do main actions
//
//
// do main actions
//
    switch (gamestate)
    {
        case GS_LEVEL:
            P_Ticker();
            SB_Ticker();
            AM_Ticker();
            G_SaveAutoKeyframe();
            // [JN] Not really needed in single player game.
            if (netgame)
            {
                CT_Ticker();
            }
            // [JN] CRL - framerate-independent multicolor HOM drawing.
            CRL_GetHOMMultiColor();
            // [JN] Target's health widget.
            if (crl_widget_health)
            {
                player_t *player = &players[displayplayer];
                // Do an overflow-safe trace to gather target's health.
                P_AimLineAttack(player->mo, player->mo->angle, MISSILERANGE, true);
            }
            break;
        case GS_INTERMISSION:
            IN_Ticker();
            break;
        case GS_FINALE:
            F_Ticker();
            break;
        case GS_DEMOSCREEN:
            D_PageTicker();
            break;
    }

    // [JN] Reduce message tics independently from framerate and game states.
    // Tics can't go negative.
    MSG_Ticker();
}


/*
==============================================================================

						PLAYER STRUCTURE FUNCTIONS

also see P_SpawnPlayer in P_Things
==============================================================================
*/

/*
====================
=
= G_PlayerFinishLevel
=
= Can when a player completes a level
====================
*/

static void G_PlayerFinishLevel(int player)
{
    player_t *p;
    int i;

/*      // BIG HACK
	inv_ptr = 0;
	curpos = 0;
*/
    // END HACK
    p = &players[player];
    for (i = 0; i < p->inventorySlotNum; i++)
    {
        p->inventory[i].count = 1;
    }
    p->artifactCount = p->inventorySlotNum;

    if (!deathmatch)
    {
        for (i = 0; i < 16; i++)
        {
            P_PlayerUseArtifact(p, arti_fly);
        }
    }
    memset(p->powers, 0, sizeof(p->powers));
    memset(p->keys, 0, sizeof(p->keys));
    playerkeys = 0;
//      memset(p->inventory, 0, sizeof(p->inventory));
    if (p->chickenTics)
    {
        p->readyweapon = p->mo->special1.i;       // Restore weapon
        p->chickenTics = 0;
    }
    p->messageTics = 0;
    p->messageCenteredTics = 0;
    p->targetsheathTics = 0;
    p->lookdir = p->oldlookdir = 0;
    p->r_lookdir = p->r_oldlookdir = 0;
    p->mo->flags &= ~MF_SHADOW; // Remove invisibility
    p->extralight = 0;          // Remove weapon flashes
    p->fixedcolormap = 0;       // Remove torch
    p->damagecount = 0;         // No palette changes
    p->bonuscount = 0;
    p->rain1 = NULL;
    p->rain2 = NULL;
    if (p == &players[consoleplayer])
    {
        SB_state = -1;          // refresh the status bar
    }
    // [JN] Return controls to the player.
    crl_spectating = 0;
}

/*
====================
=
= G_PlayerReborn
=
= Called after a player dies
= almost everything is cleared and initialized
====================
*/

void G_PlayerReborn(int player)
{
    player_t *p;
    int i;
    int frags[MAXPLAYERS];
    int killcount, itemcount, secretcount;
    boolean secret;

    secret = false;
    memcpy(frags, players[player].frags, sizeof(frags));
    killcount = players[player].killcount;
    itemcount = players[player].itemcount;
    secretcount = players[player].secretcount;

    p = &players[player];
    if (p->didsecret)
    {
        secret = true;
    }
    memset(p, 0, sizeof(*p));

    memcpy(players[player].frags, frags, sizeof(players[player].frags));
    players[player].killcount = killcount;
    players[player].itemcount = itemcount;
    players[player].secretcount = secretcount;

    p->usedown = p->attackdown = true;  // don't do anything immediately
    p->playerstate = PST_LIVE;
    p->health = MAXHEALTH;
    p->readyweapon = p->pendingweapon = wp_goldwand;
    p->weaponowned[wp_staff] = true;
    p->weaponowned[wp_goldwand] = true;
    p->messageTics = 0;
    p->messageCenteredTics = 0;
    p->targetsheathTics = 0;
    p->lookdir = 0;
    p->r_lookdir = 0;
    p->ammo[am_goldwand] = 50;
    for (i = 0; i < NUMAMMO; i++)
    {
        p->maxammo[i] = maxammo[i];
    }
    if (gamemap == 9 || secret)
    {
        p->didsecret = true;
    }
    if (p == &players[consoleplayer])
    {
        SB_state = -1;          // refresh the status bar
        inv_ptr = 0;            // reset the inventory pointer
        curpos = 0;
    }
}

/*
====================
=
= G_CheckSpot
=
= Returns false if the player cannot be respawned at the given mapthing_t spot
= because something is occupying it
====================
*/

static boolean G_CheckSpot(int playernum, mapthing_t * mthing)
{
    fixed_t x, y;
    subsector_t *ss;
    unsigned an;
    mobj_t *mo;

    x = mthing->x << FRACBITS;
    y = mthing->y << FRACBITS;

    players[playernum].mo->flags2 &= ~MF2_PASSMOBJ;
    if (!P_CheckPosition(players[playernum].mo, x, y))
    {
        players[playernum].mo->flags2 |= MF2_PASSMOBJ;
        return false;
    }
    players[playernum].mo->flags2 |= MF2_PASSMOBJ;

// spawn a teleport fog
    ss = R_PointInSubsector(x, y);
    an = ((unsigned) ANG45 * (mthing->angle / 45)) >> ANGLETOFINESHIFT;

    mo = P_SpawnMobj(x + 20 * finecosine[an], y + 20 * finesine[an],
                     ss->sector->floorheight + TELEFOGHEIGHT, MT_TFOG);

    if (players[consoleplayer].viewz != 1)
        S_StartSound(mo, sfx_telept);   // don't start sound on first frame

    return true;
}

/*
====================
=
= G_DeathMatchSpawnPlayer
=
= Spawns a player at one of the random death match spots
= called at level load and each death
====================
*/

void G_DeathMatchSpawnPlayer(int playernum)
{
    int i, j;
    int selections;

    selections = deathmatch_p - deathmatchstarts;
    if (selections < 4)
        I_Error("Only %i deathmatch spots, 4 required", selections);

    for (j = 0; j < 20; j++)
    {
        i = P_Random() % selections;
        if (G_CheckSpot(playernum, &deathmatchstarts[i]))
        {
            deathmatchstarts[i].type = playernum + 1;
            P_SpawnPlayer(&deathmatchstarts[i]);
            return;
        }
    }

// no good spot, so the player will probably get stuck
    P_SpawnPlayer(&playerstarts[playernum]);
}

// [crispy] clear the "savename" variable,
// i.e. restart level from scratch upon resurrection
void G_ClearSavename (void)
{
    M_StringCopy(savename, "", sizeof(savename));
}

/*
====================
=
= G_DoReborn
=
====================
*/

void G_DoReborn(int playernum)
{
    int i;

    // quit demo unless -demoextend
    if (!demoextend && G_CheckDemoStatus())
        return;
    if (!netgame)
        gameaction = ga_loadlevel;      // reload the level from scratch
    else
    {                           // respawn at the start
        players[playernum].mo->player = NULL;   // dissasociate the corpse

        // spawn at random spot if in death match
        if (deathmatch)
        {
            G_DeathMatchSpawnPlayer(playernum);
            return;
        }

        if (G_CheckSpot(playernum, &playerstarts[playernum]))
        {
            P_SpawnPlayer(&playerstarts[playernum]);
            return;
        }
        // try to spawn at one of the other players spots
        for (i = 0; i < MAXPLAYERS; i++)
            if (G_CheckSpot(playernum, &playerstarts[i]))
            {
                playerstarts[i].type = playernum + 1;   // fake as other player
                P_SpawnPlayer(&playerstarts[i]);
                playerstarts[i].type = i + 1;   // restore
                return;
            }
        // he's going to be inside something.  Too bad.
        P_SpawnPlayer(&playerstarts[playernum]);
    }
}


void G_ScreenShot(void)
{
    gameaction = ga_screenshot;
}


/*
====================
=
= G_DoCompleted
=
====================
*/

boolean secretexit;

void G_ExitLevel(void)
{
    secretexit = false;
    gameaction = ga_completed;
}

void G_SecretExitLevel(void)
{
    secretexit = true;
    gameaction = ga_completed;
}

void G_DoCompleted(void)
{
    int i;
    static int afterSecret[5] = { 7, 5, 5, 5, 4 };

    gameaction = ga_nothing;

    if (automapactive) 
	AM_Stop(); 

    // quit demo unless -demoextend
    if (!demoextend && G_CheckDemoStatus())
    {
        return;
    }
    for (i = 0; i < MAXPLAYERS; i++)
    {
        if (playeringame[i])
        {
            G_PlayerFinishLevel(i);
        }
    }
    prevmap = gamemap;
    if (secretexit == true)
    {
        gamemap = 9;
    }
    else if (gamemap == 9)
    {                           // Finished secret level
        gamemap = afterSecret[gameepisode - 1];
    }
    else if (gamemap == 8)
    {
        // [crispy] track intermission at end of episode
        finalintermission = true;
    }
    else
    {
        gamemap++;
    }

    // [crispy] CPhipps - total time for all completed levels
    // cph - modified so that only whole seconds are added to the totalleveltimes
    // value; so our total is compatible with the "naive" total of just adding
    // the times in seconds shown for each level. Also means our total time
    // will agree with Compet-n.
    totaltimes = (totalleveltimes += (leveltime - leveltime % TICRATE));

    gamestate = GS_INTERMISSION;
    automapactive = false; 

    IN_Start();
}

//============================================================================
//
// G_WorldDone
//
//============================================================================

void G_WorldDone(void)
{
    gameaction = ga_worlddone;

    // [crispy] track intermission at end of episode
    if (finalintermission)
    {
        gameaction = ga_victory;
    }
}

//============================================================================
//
// G_DoWorldDone
//
//============================================================================

void G_DoWorldDone(void)
{
    gamestate = GS_LEVEL;
    G_ResetRewind(false);
    G_DoLoadLevel();
    gameaction = ga_nothing;
}

//---------------------------------------------------------------------------
//
// PROC G_LoadGame
//
// Can be called by the startup code or the menu task.
//
//---------------------------------------------------------------------------

void G_LoadGame(char *name)
{
    M_StringCopy(savename, name, sizeof(savename));
    gameaction = ga_loadgame;
}

//---------------------------------------------------------------------------
//
// PROC G_DoLoadGame
//
// Called by G_Ticker based on gameaction.
//
//---------------------------------------------------------------------------

#define VERSIONSIZE 16

// [crispy] point to active artifact after load
void G_RestoreArtifactPointer(void)
{
    const player_t *const p = &players[consoleplayer];

    for (int i = 0; i < p->inventorySlotNum; i++)
    {
        if (p->inventory[i].type == p->readyArtifact)
        {
            curpos = inv_ptr = i;
            curpos = (curpos > CURPOS_MAX) ? CURPOS_MAX : curpos;
            break;
        }
    }
}

void G_DoLoadGame(void)
{
    int i;
    int a, b, c;
    char savestr[SAVESTRINGSIZE];
    char vcheck[VERSIONSIZE], readversion[VERSIONSIZE];

    gameaction = ga_nothing;

    SV_OpenRead(savename);

    // [JN] Do not erase save data,
    // it will be needed for "On death action" feature.
    /*
    free(savename);
    savename = NULL;
    */

    // Skip the description field
    SV_Read(savestr, SAVESTRINGSIZE);

    memset(vcheck, 0, sizeof(vcheck));
    DEH_snprintf(vcheck, VERSIONSIZE, "version %i", HERETIC_VERSION);
    SV_Read(readversion, VERSIONSIZE);

    if (strncmp(readversion, vcheck, VERSIONSIZE) != 0)
    {                           // Bad version
        return;
    }
    gameskill = SV_ReadByte();
    gameepisode = SV_ReadByte();
    gamemap = SV_ReadByte();
    for (i = 0; i < MAXPLAYERS; i++)
    {
        playeringame[i] = SV_ReadByte();
    }
    // Load a base level
    G_InitNew(gameskill, gameepisode, gamemap);

    // Create leveltime
    a = SV_ReadByte();
    b = SV_ReadByte();
    c = SV_ReadByte();
    leveltime = (a << 16) + (b << 8) + c;

    // De-archive all the modifications
    P_UnArchivePlayers();
    P_UnArchiveWorld();
    P_UnArchiveThinkers();
    P_UnArchiveSpecials();

    // [crispy] point to active artifact after load
    G_RestoreArtifactPointer();

    if (SV_ReadByte() != SAVE_GAME_TERMINATOR)
    {                           // Missing savegame termination marker
        I_Error("Bad savegame");
    }

    totalkilled = SV_ReadLong();

    // [JN] Create total level time
    const int d = SV_ReadByte();
    const int e = SV_ReadByte();
    const int f = SV_ReadByte();
    totalleveltimes = (d << 16) + (e << 8) + f;

    // [plums] Restore old sector specials.
    P_UnArchiveOldSpecials();

    // [PN] Restore optional automap state.
    P_UnArchiveAutomap();

    SV_Close();

    // [JN] Restore monster targets.
    P_RestoreTargets ();

    // [crispy] if the player is dead in this savegame,
    // do not consider it for reload
    if (players[consoleplayer].health <= 0)
	G_ClearSavename();

    // [JN] If "On death action" is set to "last save",
    // then prevent holded "use" button to work for next few tics.
    // This fixes imidiate pressing on wall upon reloading
    // a save game, if "use" button is kept pressed.
    if (singleplayer && crl_death_use_action == 1)
	players[consoleplayer].usedown = true;
}


/*
====================
=
= G_InitNew
=
= Can be called by the startup code or the menu task
= consoleplayer, displayplayer, playeringame[] should be set
====================
*/

skill_t d_skill;
int d_episode;
int d_map;

void G_DeferedInitNew(skill_t skill, int episode, int map)
{
    d_skill = skill;
    d_episode = episode;
    d_map = map;
    G_ClearSavename();
    gameaction = ga_newgame;
}

void G_DoNewGame(void)
{
    G_ResetRewind(true);
    G_InitNew(d_skill, d_episode, d_map);
    gameaction = ga_nothing;
}

void G_InitNew(skill_t skill, int episode, int map)
{
    int i;
    int speed;
    static char *skyLumpNames[5] = {
        "SKY1", "SKY2", "SKY3", "SKY1", "SKY3"
    };

    if (paused)
    {
        paused = false;
        S_ResumeSound();
    }
    if (skill < sk_baby)
        skill = sk_baby;
    if (skill > sk_nightmare)
        skill = sk_nightmare;
    if (episode < 1)
        episode = 1;
    // Up to 9 episodes for testing
    if (episode > 9)
        episode = 9;
    if (map < 1)
        map = 1;
    if (map > 9)
        map = 9;
    M_ClearRandom();
    if (respawnparm)
    {
        respawnmonsters = true;
    }
    else
    {
        respawnmonsters = false;
    }
    // Set monster missile speeds
    speed = skill == sk_nightmare;
    for (i = 0; MonsterMissileInfo[i].type != -1; i++)
    {
        mobjinfo[MonsterMissileInfo[i].type].speed
            = MonsterMissileInfo[i].speed[speed] << FRACBITS;
    }
    // Force players to be initialized upon first level load
    for (i = 0; i < MAXPLAYERS; i++)
    {
        players[i].playerstate = PST_REBORN;
        players[i].didsecret = false;
    }
    // Set up a bunch of globals
    usergame = true;            // will be set false if a demo
    paused = false;
    demorecording = false;
    demoplayback = false;
    netdemo = false;
    automapactive = false;
    gameepisode = episode;
    gamemap = map;
    gameskill = skill;

    // [crispy] CPhipps - total time for all completed levels
    totalleveltimes = 0;

    // [PN] Savegame and rewind restores also pass through G_InitNew().
    // Keep their keyframes unless the caller explicitly starts a new timeline.
    G_ResetRewind(false);

    // [crispy] track intermission at end of episode
    finalintermission = false;

    defdemotics = 0;

    // Set the sky map
    if (episode > 5)
    {
        skytexture = R_TextureNumForName(DEH_String("SKY1"));
    }
    else
    {
        skytexture = R_TextureNumForName(DEH_String(skyLumpNames[episode - 1]));
    }

//
// give one null ticcmd_t
//
#if 0
    gametic = 0;
    maketic = 1;
    for (i = 0; i < MAXPLAYERS; i++)
        nettics[i] = 1;         // one null event for this gametic
    memset(localcmds, 0, sizeof(localcmds));
    memset(netcmds, 0, sizeof(netcmds));
#endif
    G_DoLoadLevel();
}


/*
===============================================================================

							DEMO RECORDING

===============================================================================
*/

#define DEMOMARKER      0x80
#define DEMOHEADER_RESPAWN    0x20
#define DEMOHEADER_LONGTICS   0x10
#define DEMOHEADER_NOMONSTERS 0x02

void G_ReadDemoTiccmd(ticcmd_t * cmd)
{
    if (*demo_p == DEMOMARKER)
    {                           // end of demo data stream
        G_CheckDemoStatus();
        return;
    }
    cmd->forwardmove = ((signed char) *demo_p++);
    cmd->sidemove = ((signed char) *demo_p++);

    // If this is a longtics demo, read back in higher resolution

    if (longtics)
    {
        cmd->angleturn = *demo_p++;
        cmd->angleturn |= (*demo_p++) << 8;
    }
    else
    {
        cmd->angleturn = ((unsigned char) *demo_p++) << 8;
    }

    cmd->buttons = (unsigned char) *demo_p++;
    cmd->lookfly = (unsigned char) *demo_p++;
    cmd->arti = (unsigned char) *demo_p++;
}

// Increase the size of the demo buffer to allow unlimited demos

static void IncreaseDemoBuffer(void)
{
    int current_length;
    byte *new_demobuffer;
    byte *new_demop;
    int new_length;

    // Find the current size

    current_length = demoend - demobuffer;

    // Generate a new buffer twice the size
    new_length = current_length * 2;

    new_demobuffer = Z_Malloc(new_length, PU_STATIC, 0);
    new_demop = new_demobuffer + (demo_p - demobuffer);

    // Copy over the old data

    memcpy(new_demobuffer, demobuffer, current_length);

    // Free the old buffer and point the demo pointers at the new buffer.

    Z_Free(demobuffer);

    demobuffer = new_demobuffer;
    demo_p = new_demop;
    demoend = demobuffer + new_length;
}

void G_WriteDemoTiccmd(ticcmd_t * cmd)
{
    byte *demo_start;

    if (gamekeydown[key_demo_quit] || gamekeydown[key_demo_quit2]) // press to end demo recording
        G_CheckDemoStatus();

    demo_start = demo_p;

    *demo_p++ = cmd->forwardmove;
    *demo_p++ = cmd->sidemove;

    // If this is a longtics demo, record in higher resolution

    if (longtics)
    {
        *demo_p++ = (cmd->angleturn & 0xff);
        *demo_p++ = (cmd->angleturn >> 8) & 0xff;
    }
    else
    {
        *demo_p++ = cmd->angleturn >> 8;
    }

    *demo_p++ = cmd->buttons;
    *demo_p++ = cmd->lookfly;
    *demo_p++ = cmd->arti;

    // reset demo pointer back
    demo_p = demo_start;

    if (demo_p > demoend - 16)
    {
        // [crispy] unconditionally disable savegame and demo limits
        {
            // Vanilla demo limit disabled: unlimited demo lengths!
            IncreaseDemoBuffer();
        }
    }

    G_ReadDemoTiccmd(cmd);      // make SURE it is exactly the same
}



/*
===================
=
= G_RecordDemo
=
===================
*/

void G_RecordDemo(skill_t skill, int numplayers, int episode, int map,
                  const char *name)
{
    int i;
    int maxsize;

    //!
    // @category demo
    //
    // Record or playback a demo with high resolution turning.
    //

    longtics = D_NonVanillaRecord(M_ParmExists("-longtics"),
                                  "vvHeretic longtics demo");

    // If not recording a longtics demo, record in low res

    lowres_turn = !longtics;

    //!
    // @category demo
    //
    // Don't smooth out low resolution turning when recording a demo.
    //

    shortticfix = (!M_ParmExists("-noshortticfix"));
    //[crispy] make shortticfix the default

    G_ResetRewind(true);
    G_InitNew(skill, episode, map);
    usergame = false;
    M_StringCopy(demoname, name, sizeof(demoname));
    M_StringConcat(demoname, ".lmp", sizeof(demoname));
    maxsize = 0x20000;

    //!
    // @arg <size>
    // @category demo
    // @vanilla
    //
    // Specify the demo buffer size (KiB)
    //

    i = M_CheckParmWithArgs("-maxdemo", 1);
    if (i)
        maxsize = atoi(myargv[i + 1]) * 1024;
    demobuffer = Z_Malloc(maxsize, PU_STATIC, NULL);
    demoend = demobuffer + maxsize;

    demo_p = demobuffer;
    *demo_p++ = skill;
    *demo_p++ = episode;
    *demo_p++ = map;

    // Write special parameter bits onto player one byte.
    // This aligns with vvHeretic demo usage:
    //   0x20 = -respawn
    //   0x10 = -longtics
    //   0x02 = -nomonsters

    *demo_p = 1; // assume player one exists
    if (D_NonVanillaRecord(respawnparm, "vvHeretic -respawn header flag"))
    {
        *demo_p |= DEMOHEADER_RESPAWN;
    }
    if (longtics)
    {
        *demo_p |= DEMOHEADER_LONGTICS;
    }
    if (D_NonVanillaRecord(nomonsters, "vvHeretic -nomonsters header flag"))
    {
        *demo_p |= DEMOHEADER_NOMONSTERS;
    }
    demo_p++;

    for (i = 1; i < MAXPLAYERS; i++)
        *demo_p++ = playeringame[i];

    demorecording = true;
}

/*
================================================================================
=
= G_DemoProgressBar
=
= [crispy] demo progress bar
=
================================================================================
*/

static void G_DemoProgressBar (const int lumplength)
{
    int   numplayersingame = 0;
    byte *demo_ptr = demo_p;

    for (int i = 0; i < MAXPLAYERS; i++)
    {
        if (playeringame[i])
        {
            numplayersingame++;
        }
    }

    deftotaldemotics = defdemotics = 0;

    while (*demo_ptr != DEMOMARKER && (demo_ptr - demobuffer) < lumplength)
    {
        // [JN] Note: Heretic using extra two pointers: lookfly and arti,
        // so unlike Doom (5 : 4) we using (7 : 6) here.
        // Thanks to Roman Fomin for pointing out.
        demo_ptr += numplayersingame * (longtics ? 7 : 6);
        deftotaldemotics++;
    }
}

/*
===================
=
= G_PlayDemo
=
===================
*/

static const char *defdemoname;

void G_DeferedPlayDemo(const char *name)
{
    defdemoname = name;
    gameaction = ga_playdemo;
}

void G_DoPlayDemo(void)
{
    skill_t skill;
    int i, lumpnum, episode, map;
    int lumplength; // [crispy]

    gameaction = ga_nothing;
    lumpnum = W_GetNumForName(defdemoname);
    demobuffer = W_CacheLumpNum(lumpnum, PU_STATIC);

    // [crispy] ignore empty demo lumps
    lumplength = W_LumpLength(lumpnum);
    if (lumplength < 0xd)
    {
        demoplayback = true;
        G_CheckDemoStatus();
        return;
    }

    demo_p = demobuffer;
    skill = *demo_p++;
    episode = *demo_p++;
    map = *demo_p++;

    // vvHeretic allows extra options to be stored in the upper bits of
    // the player 1 present byte. However, this is a non-vanilla extension.
    if (D_NonVanillaPlayback((*demo_p & DEMOHEADER_LONGTICS) != 0,
                             lumpnum, "vvHeretic longtics demo"))
    {
        longtics = true;
    }
    if (D_NonVanillaPlayback((*demo_p & DEMOHEADER_RESPAWN) != 0,
                             lumpnum, "vvHeretic -respawn header flag"))
    {
        respawnparm = true;
    }
    if (D_NonVanillaPlayback((*demo_p & DEMOHEADER_NOMONSTERS) != 0,
                             lumpnum, "vvHeretic -nomonsters header flag"))
    {
        nomonsters = true;
    }

    for (i = 0; i < MAXPLAYERS; i++)
        playeringame[i] = (*demo_p++) != 0;

    if (playeringame[1] || M_CheckParm("-solo-net") > 0
                        || M_CheckParm("-netdemo") > 0)
    {
    	netgame = true;
    }

    precache = false;           // don't spend a lot of time in loadlevel
    // [PN] Force to reset rewind key frames in demos.
    G_ResetRewind(true);
    G_InitNew(skill, episode, map);
    precache = true;
    usergame = false;
    demoplayback = true;

    if (netgame == true)
    {
        netdemo = true;
    }

    // [crispy] demo progress bar
    G_DemoProgressBar(lumplength);
}


/*
===================
=
= G_TimeDemo
=
===================
*/

void G_TimeDemo(char *name)
{
    skill_t skill;
    int episode, map, i;
    int lumpnum, lumplength; // [crispy]

    nodrawers = M_CheckParm ("-nodraw");

    demobuffer = demo_p = W_CacheLumpName(name, PU_STATIC);

    // [crispy] ignore empty demo lumps
    lumpnum = W_GetNumForName(name);
    lumplength = W_LumpLength(lumpnum);
    if (lumplength < 0xd)
    {
        demoplayback = true;
        G_CheckDemoStatus();
        return;
    }

    skill = *demo_p++;
    episode = *demo_p++;
    map = *demo_p++;

    // Read special parameter bits: see G_RecordDemo() for details.
    longtics = (*demo_p & DEMOHEADER_LONGTICS) != 0;

    // don't overwrite arguments from the command line
    respawnparm |= (*demo_p & DEMOHEADER_RESPAWN) != 0;
    nomonsters  |= (*demo_p & DEMOHEADER_NOMONSTERS) != 0;

    for (i = 0; i < MAXPLAYERS; i++)
    {
        playeringame[i] = (*demo_p++) != 0;
    }

    if (playeringame[1] || M_CheckParm("-solo-net") > 0
                        || M_CheckParm("-netdemo") > 0)
    {
        netgame = true;
    }

    G_ResetRewind(true);
    G_InitNew(skill, episode, map);
    starttime = I_GetTime();

    usergame = false;
    demoplayback = true;
    timingdemo = true;
    singletics = true;

    if (netgame == true)
    {
        netdemo = true;
    }

    // [crispy] demo progress bar
    G_DemoProgressBar(lumplength);
}


/*
===================
=
= G_CheckDemoStatus
=
= Called after a death or level completion to allow demos to be cleaned up
= Returns true if a new demo loop action will take place
===================
*/

boolean G_CheckDemoStatus(void)
{
    int endtime, realtics;

    if (timingdemo)
    {
        float fps;
        endtime = I_GetTime();
        realtics = endtime - starttime;
        fps = ((float) gametic * TICRATE) / realtics;
        I_Error("timed %i gametics in %i realtics (%f fps)",
                gametic, realtics, fps);
    }

    if (demoplayback)
    {
        if (singledemo)
            I_Quit();

        W_ReleaseLumpName(defdemoname);
        demoplayback = false;
        netdemo = false;
        netgame = false;
        D_AdvanceDemo();
        return true;
    }

    if (demorecording)
    {
        *demo_p++ = DEMOMARKER;
        M_WriteFile(demoname, demobuffer, demo_p - demobuffer);
        Z_Free(demobuffer);
        demorecording = false;
        I_Error("Demo %s recorded", demoname);
    }

    return false;
}

/**************************************************************************/
/**************************************************************************/

//==========================================================================
//
// G_SaveGame
//
// Called by the menu task.  <description> is a 24 byte text string.
//
//==========================================================================

void G_SaveGame(int slot, char *description)
{
    savegameslot = slot;
    M_StringCopy(savedescription, description, sizeof(savedescription));
    P_RequestSavePreviewCapture();
    sendsave = true;
}

//==========================================================================
//
// G_DoSaveGame
//
// Called by G_Ticker based on gameaction.
//
//==========================================================================

void G_DoSaveGame(void)
{
    if (!P_IsSavePreviewReady())
    {
        // [PN] Delay save until next frame captures a clean world-only preview.
        gameaction = ga_nothing;
        sendsave = true;
        return;
    }

    int i;
    char *filename;
    char verString[VERSIONSIZE];
    char *description;

    filename = SV_Filename(savegameslot);

    description = savedescription;

    SV_Open(filename);
    SV_Write(description, SAVESTRINGSIZE);
    memset(verString, 0, sizeof(verString));
    DEH_snprintf(verString, VERSIONSIZE, "version %i", HERETIC_VERSION);
    SV_Write(verString, VERSIONSIZE);
    SV_WriteByte(gameskill);
    SV_WriteByte(gameepisode);
    SV_WriteByte(gamemap);
    for (i = 0; i < MAXPLAYERS; i++)
    {
        SV_WriteByte(playeringame[i]);
    }
    SV_WriteByte(leveltime >> 16);
    SV_WriteByte(leveltime >> 8);
    SV_WriteByte(leveltime);
    P_ArchivePlayers();
    P_ArchiveWorld();
    P_ArchiveThinkers();
    P_ArchiveSpecials();
    SV_WriteSaveGameEOF();

    // [PN] Size of the vanilla part (before CRL tails).
    const int savegamelength = SV_SavegameSize();

    // [JN] Write KIS kills counter.
    SV_WriteLong(totalkilled);

    // [JN] Write total level times
    SV_WriteByte(totalleveltimes >> 16);
    SV_WriteByte(totalleveltimes >> 8);
    SV_WriteByte(totalleveltimes);

    // [plums] write old sector specials (for revealed secrets) at the end
    // to keep save compatibility with previous versions
    P_ArchiveOldSpecials();

    // [PN] Write automap state after EOF and optional CRL tails.
    P_ArchiveAutomap();

    // [PN] Write savegame preview thumbnail after terminator.
    P_ArchiveSavePreview();

    SV_Close();

    gameaction = ga_nothing;
    savedescription[0] = 0;
    M_StringCopy(savename, filename, sizeof(savename));

    if (vanilla_savegame_limit && vanilla_savegame_print_size)
    {
        // [JN] CRL - report how full the save is against the vanilla vanilla_savegame_max_size_hr limit.
        // If save game limit warning is disabled, then regular message will be used.
        static char savemsg[80];
        M_snprintf(savemsg, sizeof(savemsg),
                   "%s\r(%i / %i bytes)",
                   DEH_String(TXT_GAMESAVED), savegamelength, vanilla_savegame_max_size_hr);
        CT_SetMessage(&players[consoleplayer], savemsg, true, NULL);

        // Also print to console. Red on overflow, yellow otherwise.
        CRL_printf(savemsg, savegamelength > vanilla_savegame_max_size_hr);
    }
    else
    {
        CT_SetMessage(&players[consoleplayer], DEH_String(TXT_GAMESAVED), true, NULL);
    }

    free(filename);

    // draw the pattern into the back screen
    R_FillBackScreen ();
}

