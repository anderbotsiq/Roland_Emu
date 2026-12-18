/* What the panel's window (ui.c) and the plugin (lv2.c) say to each other, through the host: events of one atom type on
 * the plugin's `events` and `notify` ports, a byte for the kind and what it carries.  The window never touches the
 * machine: it shows what it was last told.
 *
 * The two are of one build and one process, so the structures go as they are.
 *
 * SPDX-License-Identifier: BSD-3-Clause */
#ifndef PLUGIN_LV2_PANEL_H
#define PLUGIN_LV2_PANEL_H

#include <stdbool.h>
#include <stdint.h>
#include "scemu/scemu.h"

#define XV_PLUGIN_URI "https://github.com/anderbotsiq/roland-emu#xv3080"
#define XV_PANEL_URI XV_PLUGIN_URI "-painel"           /* the window */
#define XV_PANEL_MESSAGE XV_PLUGIN_URI "-mensagem"     /* the events' type */

#define PANEL_PART 768             /* the most bytes after the kind: jalv takes a kilobyte from a window at a time */
#define PANEL_AHEAD (64 << 10)     /* the most the plugin sends ahead of what the window says it has had */
#define PANEL_ROOM (16 << 10)      /* the event ports' size, as roland-xv3080.ttl asks for it */

/* as roland-xv3080.ttl numbers them: the controls first.  The Zynthian of Vangelis numbers the slots' parameters from how
 * many controls there are, not from the last port, and where other ports came before the controls, the slots took the
 * numbers of the last two of them (Program and Painel VNC), and these were gone from its pages */
enum
{
	PORT_MODE, PORT_ANALOG, PORT_MASTER,
	PORT_VOLUME, PORT_PAN, PORT_REVERB, PORT_CHORUS,
	PORT_CUTOFF, PORT_RESONANCE, PORT_ATTACK, PORT_RELEASE,
	PORT_MODULATION, PORT_PORTAMENTO, PORT_PORTAMENTO_TIME, PORT_BEND_RANGE,
	PORT_PANIC, PORT_MSB, PORT_LSB, PORT_PROGRAM, PORT_PANEL,
	PORT_EVENTS, PORT_LEFT, PORT_RIGHT, PORT_NOTIFY, PORT_COUNT
};

enum
{
	/* the window's */
	PANEL_OPEN = 'O',          /* the window is there: all from the start */
	PANEL_CLOSE = 'C',
	PANEL_HAD = 'A',           /* uint32_t: the bytes it has had since it opened */
	PANEL_KEY = 'K',           /* panel_key_t ...: the keys, now or on the machine's clock */
	PANEL_DIAL = 'D',          /* int32_t: the VALUE dial's steps */
	PANEL_MIDI = 'M',          /* the port, then bytes to the machine's MIDI IN */
	PANEL_POWER = 'P',         /* "0", or "1" and what scmachine_request takes with it */
	PANEL_PROGRAM = 'N',       /* panel_program_t: what was chosen on the panel, sent before the ports are set to it */
	/* the plugin's */
	PANEL_TOGGLE = 'W',        /* the Painel control pressed: the window opened, or closed */
	PANEL_ZERO = 'Z',          /* uint8_t: a button's port taken, to be put back to 0 where the host sees it */
	PANEL_STATUS = 'S',        /* panel_status_t */
	PANEL_LCD = 'L',           /* scemu_lcd_t */
	PANEL_SAID = 'R',          /* the port, then bytes of its MIDI OUT */
	PANEL_HEARD = 'H',         /* the port, then bytes its MIDI IN heard from elsewhere */
};

typedef struct panel_key { uint32_t ms; uint8_t button, down; } panel_key_t;
/* `busy` where the machine takes a good part of the time there is, and the window is to take less; `performance` and `patch` the bank select MSB, LSB and program of each mode's choice, where `chosen` */
typedef struct panel_status { uint32_t lamps; uint8_t phase, power, mode, display_on, busy, chosen, performance[3], patch[3]; } panel_status_t;
typedef struct panel_program { int16_t mode, msb, lsb, program; } panel_program_t;   /* as the ports have them */

#endif
