/* The XV-3080's panel in a window, for the Zynthian's VNC display (docs/zynthian.md): the editor's own window
 * (editor/window.h), as the CLAP plugin has it, with the plugin at the other end of the host's event ports (panel.h).
 *
 * It never touches the machine: the editor is answered at once from what the plugin last told (the display, the lamps,
 * the mode), its keys, its dial and its MIDI go to the plugin as events, and the unit's own MIDI comes back as others.
 *
 * The window is its own (ui:showInterface), not one the host puts in its own: jalv's GTK host ends, and the sound with
 * it, where its window is closed.  This one opens and closes by the plugin's Painel control, and by its own close
 * button; closed, it holds nothing and draws nothing.  All on the host's UI thread.
 *
 * SPDX-License-Identifier: BSD-3-Clause */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <lv2/core/lv2.h>
#include <lv2/atom/atom.h>
#include <lv2/ui/ui.h>
#include <lv2/urid/urid.h>
#include "editor/window.h"
#include "host/build.h"
#include "host/files.h"
#include "host/glass.h"
#include "host/keys.h"
#include "host/machine.h"
#include "plugin/lv2/panel.h"
#include "plugin/lv2/profile.h"

#define TITLE "Roland XV-3080"
#define WIDTH 1280
#define HEIGHT 800
#define PART_TICK 8192             /* the most bytes given the plugin between two ticks: half its port's room */
#define NICE 10                    /* the thread's while the window is open: the sound's come first whatever it draws */
/* The device has no GPU for this display: what changed is drawn by the processor (damage.cpp), in the memory the sound is
 * made from.  A frame is therefore followed by a rest as many times as long as it took. */
#define REST 3
#define REST_BUSY 10               /* where the machine plays so much that the drawing is felt in the memory they share */
#define REST_MOST 400              /* milliseconds */
#define OPENING 4000               /* milliseconds from the window's opening in which the control does not close it: it takes a
                                    * while to show on a browser, and is pressed again */
#define EDITOR_STEP 100            /* the editor's clock goes no further than this in a frame: while one is drawn, no answer
                                    * is read, and what it asks the machine for would run out of time */
#define BUSY_EVERY 500             /* and then no sooner than this after the last, unless the mouse or a key asks for one */

bool xv_window_asked(void);        /* damage.cpp: the window has events waiting */

typedef struct ui
{
	LV2UI_Write_Function write;
	LV2UI_Controller controller;
	LV2_URID event_transfer, panel_message;
	char dir[512];

	editor_window_t *window;
	char run[1024];
	const char *files[3];
	struct timespec t0;
	double opened_at;
	double editor_at;                  /* its clock, from the window's opening */
	double rest_until, frame_at, cores_at;   /* now_ms's: the next frame, the last, the next look at where the sound plays */
	int asked;                         /* identity requests of the editor's since the window opened */
	bool toggle;                       /* asked for since the last tick: not done inside the host's port_event */
	uint32_t zero;                     /* the ports to be put back to 0, one bit each, likewise */
	uint32_t tiny;                     /* and those last put back to TINY rather than 0 */
	char *kept;                        /* what the editor keeps between sessions */
	char panel[16];
	bool editor_shown;

	/* what the plugin last told */
	panel_status_t status;
	uint32_t lamps_seen;               /* every lamp lit since the editor last looked */
	scemu_lcd_t lcd;
	bool lcd_told;
	struct { bool blink, clear, told; int pitch, width, height; scemu_lcd_t lcd; } glass;   /* as last drawn */
	uint64_t glass_version;
	float master;
	/* what is chosen: in the machine (mode -1 not told yet) and as the ports have it; when the panel was last played,
	 * and a port last set by the host, in now_ms's time */
	panel_program_t chosen, ports;
	double played_at, ports_at;
	uint32_t had, had_told;
	uint8_t heard[4096];               /* what its MIDI IN heard, given to the editor a frame at a time */
	size_t heard_size;
	uint8_t message[3], message_size, message_status;   /* the one coming in, and the running status */
	bool message_system;
	uint8_t lit[16][128];              /* the notes the editor has been given the beginning of */
	bool dark;                         /* it is given none now */

	/* to the plugin, each its size (uint16_t) and bytes, waiting for the next ticks */
	uint8_t *out;
	size_t out_size, out_room;
	scmachine_t *still;                /* a machine of the model that is never loaded, for what its requests know of it */
} ui_t;

static void note(const char *what, const char *detail)
{
	fprintf(stderr, "roland-xv3080: %s%s%s\n", what, detail && *detail ? ": " : "", detail ? detail : "");
}

/* ---------------------------------------------------------------- to the plugin */

static void send(ui_t *u, int kind, const void *body, size_t size)
{
	if (size > PANEL_PART)
		return;
	const size_t all = sizeof(uint16_t) + 1 + size;
	if (u->out_size + all > u->out_room)
	{
		const size_t room = (u->out_size + all) * 2;
		uint8_t *grown = realloc(u->out, room);
		if (!grown)
			return;
		u->out = grown;
		u->out_room = room;
	}
	uint8_t *to = u->out + u->out_size;
	const uint16_t n = (uint16_t)(1 + size);
	memcpy(to, &n, sizeof(n));
	to[2] = (uint8_t)kind;
	if (size)
		memcpy(to + 3, body, size);
	u->out_size += all;
}

static double now_ms(const ui_t *u)
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return 1000.0 * (double)(now.tv_sec - u->t0.tv_sec) + (double)(now.tv_nsec - u->t0.tv_nsec) / 1e6;
}

/* as much as the plugin's port takes: the host's ring drops what is beyond it, without a word to the window */
static void flush(ui_t *u)
{
	size_t at = 0;
	while (at < u->out_size)
	{
		uint16_t n;
		memcpy(&n, u->out + at, sizeof(n));
		if (at + sizeof(n) + n > PART_TICK)
			break;
		struct { LV2_Atom atom; uint8_t body[1 + PANEL_PART]; } event;
		event.atom.type = u->panel_message;
		event.atom.size = n;
		memcpy(event.body, u->out + at + sizeof(n), n);
		u->write(u->controller, PORT_EVENTS, (uint32_t)sizeof(LV2_Atom) + n, u->event_transfer, &event);
		at += sizeof(n) + n;
	}
	memmove(u->out, u->out + at, u->out_size - at);
	u->out_size -= at;
}

/* a button let go, though not 0 (idle) */
#define TINY 0.000001f

static void set_port(ui_t *u, int port, float value)
{
	u->write(u->controller, (uint32_t)port, sizeof(value), 0, &value);
}

/* ---------------------------------------------------------------- what is chosen on the panel
 *
 * A patch the VALUE dial or the editor chose goes to the host's controls, which only a window can set: the Zynthian
 * shows it, and its snapshots keep it.  The editor below the panel is told of any choice as if the unit had sent it,
 * and goes to the sound chosen. */

#define PLAYED_WITHIN 3000         /* milliseconds: a change this near to a key, the dial or the editor's MIDI is theirs */
#define NO_BANK 127                /* the bank of an empty place among the favourites: nothing is chosen there */
#define HOST_WITHIN 1500           /* but not while the host is choosing */

static void choice_hear(ui_t *u)
{
	const panel_status_t *s = &u->status;
	const bool performance = s->mode == SCEMU_MODE_PERFORMANCE;
	if (!s->chosen || (!performance && s->mode != SCEMU_MODE_PATCH && s->mode != SCEMU_MODE_RHYTHM))
		return;                        /* GM and GS have no choice of their own to tell */
	const uint8_t *from = performance ? s->performance : s->patch;
	if (from[0] == NO_BANK)
		return;
	const panel_program_t now = { performance, from[0], from[1], from[2] };
	const bool first = u->chosen.mode < 0;
	if (!memcmp(&now, &u->chosen, sizeof(now)))
		return;
	const bool mode = now.mode != u->chosen.mode;
	u->chosen = now;
	if (first)
		return;                        /* as the window opens, the editor reads it itself */
	/* data sets of the System Common: Sound Mode, and the mode's bank select and program */
	uint8_t set[] = { 0xf0, 0x41, 0x10, 0x00, 0x10, 0x12, 0, 0, 0, performance ? 14 : 18, from[0], from[1], from[2], 0, 0xf7 };
	set[13] = (uint8_t)(-(set[9] + from[0] + from[1] + from[2]) & 0x7f);
	editor_window_receive(u->window, 0, set, sizeof(set));
	if (mode)
	{
		const uint8_t sound[] = { 0xf0, 0x41, 0x10, 0x00, 0x10, 0x12, 0, 0, 0, 0, !performance, performance ? 0 : 0x7f, 0xf7 };
		editor_window_receive(u->window, 0, sound, sizeof(sound));
	}
	const double at = now_ms(u);
	if (!memcmp(&now, &u->ports, sizeof(now)) || at - u->played_at > PLAYED_WITHIN || at - u->ports_at < HOST_WITHIN)
		return;
	send(u, PANEL_PROGRAM, &now, sizeof(now));
	flush(u);
	u->ports = now;
	set_port(u, PORT_MODE, now.mode);
	set_port(u, PORT_MSB, now.msb);
	set_port(u, PORT_LSB, now.lsb);
	set_port(u, PORT_PROGRAM, now.program);
}

/* ---------------------------------------------------------------- the editor's operations */

static void op_midi_send(void *user, int port, const uint8_t *bytes, size_t count)
{
	ui_t *u = user;
	uint8_t part[PANEL_PART];
	/* A unit that says who it is but answers no data request the editor takes to be in GM, and one that plays sixteen
	 * parts answers late: the first request asks the number of the device, any other is for that, and where the mode
	 * is known to be another it is not passed on, so that the editor waits for the data. */
	if (count == 6 && bytes[0] == 0xf0 && bytes[1] == 0x7e && bytes[3] == 0x06 && bytes[4] == 0x01 && u->asked++
	    && u->status.mode != SCEMU_MODE_UNKNOWN && u->status.mode != SCEMU_MODE_GM)
		return;
	u->played_at = now_ms(u);
	part[0] = (uint8_t)port;
	for (size_t at = 0; at < count; )
	{
		const size_t n = count - at < PANEL_PART - 1 ? count - at : PANEL_PART - 1;
		memcpy(part + 1, bytes + at, n);
		send(u, PANEL_MIDI, part, 1 + n);
		at += n;
	}
}

static void op_log(void *user, const char *text)
{
	(void)user;
	if (getenv("ROLAND_XV_PANEL_LOG"))
		note("[editor]", text);
}

static bool op_glass(void *user, int pitch, bool clear, uint64_t *version, uint8_t *rgba, int *width, int *height)
{
	ui_t *u = user;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	/* the blink turns the picture over only where something blinks */
	const bool blinks = u->lcd_told && (u->lcd.blink_on || u->lcd.cursor_on);
	const bool blink = blinks && ((now.tv_sec * 1000 + now.tv_nsec / 1000000) / 409) & 1;
	if (blink != u->glass.blink || clear != u->glass.clear || pitch != u->glass.pitch || u->lcd_told != u->glass.told
	    || memcmp(&u->lcd, &u->glass.lcd, sizeof(u->lcd)) || !u->glass_version)
	{
		u->glass.blink = blink;
		u->glass.clear = clear;
		u->glass.pitch = pitch;
		u->glass.told = u->lcd_told;
		u->glass.lcd = u->lcd;
		u->glass_version++;
	}
	const bool same = *version == u->glass_version;
	*version = u->glass_version;
	if (same)
	{
		*width = u->glass.width;
		*height = u->glass.height;
		return *width > 0;
	}
	if (!u->lcd_told || !scemu_glass_lcd(&u->lcd, XV_MODEL, blink, pitch, clear, rgba, width, height))
		scemu_glass_blank(XV_MODEL, pitch, clear, rgba, width, height);
	u->glass.width = *width;
	u->glass.height = *height;
	return *width > 0;
}

static bool running(const ui_t *u)
{
	return u->status.phase == SCMACHINE_READY;
}

static char *ask_keys(ui_t *u, const char *word, const char *arg, const char *arg2, const char *request)
{
	if (!running(u))
		return sctext_answer("the machine is not running");
	if (u->status.power != SCMACHINE_ON)
		return sctext_answer("the machine is switched off");
	u->played_at = now_ms(u);
	if (!strcmp(word, "dial"))
	{
		const int32_t steps = atoi(arg);
		send(u, PANEL_DIAL, &steps, sizeof(steps));
		return sctext_answer(NULL);
	}
	if (!strcmp(word, "key"))
	{
		const int button = scemu_key_named(XV_MODEL, arg);
		if (button < 0)
			return sctext_answer("no such key");
		const panel_key_t key = { 0, (uint8_t)button, atoi(arg2) != 0 };
		send(u, PANEL_KEY, &key, sizeof(key));
		return sctext_answer(NULL);
	}
	/* "timeline", a line a key: MS NAME 0|1 */
	for (const char *line = strchr(request, '\n'); line; line = strchr(line + 1, '\n'))
	{
		unsigned ms;
		char name[64];
		int down;
		if (sscanf(line + 1, "%u %63s %d", &ms, name, &down) != 3 || scemu_key_named(XV_MODEL, name) < 0)
			continue;
		const panel_key_t key = { ms, (uint8_t)scemu_key_named(XV_MODEL, name), down != 0 };
		send(u, PANEL_KEY, &key, sizeof(key));
	}
	return sctext_answer(NULL);
}

static char *op_machine(void *user, const char *request)
{
	ui_t *u = user;
	char word[16] = "", arg[256] = "", arg2[64] = "";
	sscanf(request, "%15s %255s %63s", word, arg, arg2);
	sctext_t t = { 0 };
	if (!strcmp(word, "key") || !strcmp(word, "dial") || !strcmp(word, "timeline"))
		return ask_keys(u, word, arg, arg2, request);
	if (!strcmp(word, "lamps"))
	{
		if (!running(u))
			return sctext_answer("the machine is not running");
		static const char *const STATES[] = { "on", "off", "booting" };
		const bool on = u->status.power == SCMACHINE_ON;
		sctext_put(&t, "{\"lamps\":%u,\"display\":%s,\"marks\":false,\"power\":\"%s\"}", on ? (unsigned)(u->status.lamps | u->lamps_seen) : 0u,
		           on && u->status.display_on ? "true" : "false", STATES[u->status.power % 3]);
		u->lamps_seen = 0;
		return t.s;
	}
	if (!strcmp(word, "mode"))
	{
		static const char *const MODES[] = { "null", "\"patch\"", "\"performance\"", "\"rhythm\"", "\"gm\"", "\"multitimbre\"" };
		const bool on = running(u) && u->status.power == SCMACHINE_ON && u->status.mode < 6;
		sctext_put(&t, "{\"mode\":%s,\"patch\":null,\"performance\":null,\"rhythm\":null}", MODES[on ? u->status.mode : 0]);
		return t.s;
	}
	if (!strcmp(word, "progress"))
	{
		sctext_put(&t, u->status.phase == SCMACHINE_READY ? "{\"state\":\"ready\",\"text\":\"\"}"
		           : u->status.phase == SCMACHINE_FAILED ? "{\"state\":\"failed\",\"text\":\"The XV-3080 did not start: are its ROMs there?\"}"
		           : "{\"state\":\"loading\",\"text\":\"Starting the XV-3080\"}");
		return t.s;
	}
	if (!strcmp(word, "power"))
	{
		if (!running(u))
			return sctext_answer("the machine is not running");
		const char *rest = request + 5;
		while (*rest == ' ')
			rest++;
		if (*rest && strlen(rest) < PANEL_PART)
		{
			send(u, PANEL_POWER, rest, strlen(rest));
			if (*rest == '0' && u->status.power == SCMACHINE_ON)
				u->status.power = SCMACHINE_OFF;
			else if (*rest == '1' && u->status.power == SCMACHINE_OFF)
				u->status.power = SCMACHINE_BOOTING;
		}
		static const char *const STATES[] = { "on", "off", "booting" };
		sctext_put(&t, "{\"power\":\"%s\"}", STATES[u->status.power % 3]);
		return t.s;
	}
	if (!strcmp(word, "volume"))
	{
		/* the knob and the Zynthian's Volume master are one */
		if (arg[0])
		{
			const int v = atoi(arg);
			u->master = (float)(v < 0 ? 0 : v > 127 ? 127 : v);
			set_port(u, PORT_MASTER, u->master);
		}
		sctext_put(&t, "{\"volume\":%d}", (int)(u->master + 0.5f));
		return t.s;
	}
	if (!strcmp(word, "view"))
	{
		if (!strcmp(arg, "panel") && arg2[0])
			snprintf(u->panel, sizeof(u->panel), "%.15s", arg2);
		else if (!strcmp(arg, "editor") && arg2[0])
			u->editor_shown = arg2[0] == '1';
		sctext_put(&t, "{\"panel\":\"%s\",\"editor\":%s}", u->panel, u->editor_shown ? "true" : "false");
		return t.s;
	}
	if (!strcmp(word, "combos") && u->still)
		return scmachine_request(u->still, "combos");
	return NULL;
}

static const char *op_kept(void *user)
{
	return ((ui_t *)user)->kept;
}

/* ---------------------------------------------------------------- what is kept: the view's line, then the editor's text */

static void kept_path(const ui_t *u, char *path, size_t size)
{
	snprintf(path, size, "%s/painel.conf", u->dir);
}

static void kept_load(ui_t *u)
{
	char path[600];
	kept_path(u, path, sizeof(path));
	size_t size;
	uint8_t *data = xv_file_read(path, &size);
	snprintf(u->panel, sizeof(u->panel), "full");
	u->editor_shown = true;
	char *text = data ? malloc(size + 1) : NULL;
	if (text)
	{
		memcpy(text, data, size);
		text[size] = 0;
		int shown = 1;
		char panel[16] = "";
		if (sscanf(text, "%15s %d", panel, &shown) >= 1 && (!strcmp(panel, "full") || !strcmp(panel, "compact") || !strcmp(panel, "none")))
		{
			snprintf(u->panel, sizeof(u->panel), "%s", panel);
			u->editor_shown = shown != 0;
		}
		const char *rest = strchr(text, '\n');
		if (rest && rest[1])
			u->kept = strdup(rest + 1);
	}
	free(text);
	free(data);
}

static void kept_save(const ui_t *u)
{
	char path[600], temp[620];
	kept_path(u, path, sizeof(path));
	snprintf(temp, sizeof(temp), "%s.tmp", path);
	FILE *f = fopen(temp, "w");
	if (!f)
		return;
	const bool ok = fprintf(f, "%s %d\n%s", u->panel, u->editor_shown ? 1 : 0, u->kept ? u->kept : "") > 0;
	if (fclose(f) != 0 || !ok || rename(temp, path) != 0)
		unlink(temp);
}

/* ---------------------------------------------------------------- the window */

static void thread_nice(int value)
{
	setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), value);
}

/* The window's thread kept off the cores where the plugin's real-time threads last ran: they would take the core at once,
 * but find its cache full of pictures. */
static void thread_apart(ui_t *u, bool apart)
{
	const double now = now_ms(u);
	if (apart && now < u->cores_at)
		return;
	u->cores_at = now + 500;
	cpu_set_t all, set;
	CPU_ZERO(&all);
	const long count = sysconf(_SC_NPROCESSORS_ONLN);
	for (long n = 0; n < count && n < CPU_SETSIZE; n++)
		CPU_SET(n, &all);
	set = all;
	DIR *tasks = apart ? opendir("/proc/self/task") : NULL;
	for (struct dirent *e; tasks && (e = readdir(tasks)); )
	{
		char path[300], text[512];
		snprintf(path, sizeof(path), "/proc/self/task/%s/stat", e->d_name);
		FILE *f = e->d_name[0] != '.' ? fopen(path, "r") : NULL;
		if (!f)
			continue;
		const size_t n = fread(text, 1, sizeof(text) - 1, f);
		fclose(f);
		text[n] = 0;
		/* past the name: the 39th field the core, the 41st the policy */
		const char *at = strrchr(text, ')');
		for (int field = 2; at && field < 39; field++)
			at = strchr(at + 1, ' ');
		int core, priority, policy;
		if (at && sscanf(at, "%d %d %d", &core, &priority, &policy) == 3 && policy == SCHED_FIFO && core >= 0 && core < CPU_SETSIZE)
			CPU_CLR(core, &set);
	}
	if (tasks)
		closedir(tasks);
	sched_setaffinity(0, sizeof(set), CPU_COUNT(&set) ? &set : &all);
}

static void window_close(ui_t *u)
{
	if (!u->window)
		return;
	const char *kept = editor_window_kept(u->window);
	if (kept)
	{
		char *text = strdup(kept);
		if (text)
		{
			free(u->kept);
			u->kept = text;
		}
	}
	editor_window_destroy(u->window);
	u->window = NULL;
	kept_save(u);
	u->out_size = 0;
	send(u, PANEL_CLOSE, NULL, 0);
	thread_apart(u, false);
	thread_nice(0);
}

static void window_open(ui_t *u)
{
	if (u->window)
		return;
	const char *display = getenv("DISPLAY");
	if (!display || !*display)
		return;
	const editor_host_ops_t ops = { .midi_send = op_midi_send, .log = op_log, .user = u, .glass = op_glass, .machine = op_machine,
	                                .kept = op_kept };
	char err[512] = "";
	thread_nice(NICE);
	u->cores_at = u->rest_until = u->frame_at = 0;
	u->asked = 0;
	thread_apart(u, true);
	memset(&u->status, 0, sizeof(u->status));
	u->status.phase = SCMACHINE_LOADING;
	u->lcd_told = false;
	u->lamps_seen = 0;
	u->had = u->had_told = 0;
	u->heard_size = 0;
	u->message_size = u->message_status = 0;
	u->message_system = u->dark = false;
	memset(u->lit, 0, sizeof(u->lit));
	u->glass_version = 0;
	scemu_editor_config(XV_MODEL, NULL, 0, u->run, sizeof(u->run));
	u->files[0] = "run/config.json";
	u->files[1] = u->run;
	u->files[2] = NULL;
	u->played_at = u->ports_at = -1e9;
	u->chosen.mode = -1;
	u->window = editor_window_create(&ops, "{\"run\":\"1\"}", u->files, TITLE, WIDTH, HEIGHT, 0, NULL, err, sizeof(err));
	if (!u->window || !editor_window_show(u->window))
	{
		note("no window", err);
		editor_window_destroy(u->window);
		u->window = NULL;
		thread_apart(u, false);
		thread_nice(0);
		return;
	}
	send(u, PANEL_OPEN, NULL, 0);
}

/* ---------------------------------------------------------------- what the machine's MIDI IN heard from elsewhere
 *
 * The editor lights a key, a meter and a lamp for every note, a millisecond's work each on this processor.  Where the
 * machine is busy, which is where the most notes come, it is given none of them: the sound goes first. */

static void heard_give(ui_t *u)
{
	if (u->heard_size)
		editor_window_heard(u->window, 0, u->heard, u->heard_size);
	u->heard_size = 0;
}

static void heard_put(ui_t *u, const uint8_t *bytes, size_t count)
{
	if (u->heard_size + count > sizeof(u->heard))
		heard_give(u);
	memcpy(u->heard + u->heard_size, bytes, count);
	u->heard_size += count;
}

static void heard_message(ui_t *u)
{
	const uint8_t *m = u->message, kind = m[0] & 0xf0, channel = m[0] & 15;
	if (kind == 0x80 || kind == 0x90)
	{
		const bool on = kind == 0x90 && m[2];
		if (on ? u->dark : !u->lit[channel][m[1]])
			return;
		u->lit[channel][m[1]] = on;
	}
	heard_put(u, m, u->message_size);
}

static void heard_take(ui_t *u, const uint8_t *bytes, size_t count)
{
	if (u->dark != u->status.busy)
	{
		u->dark = u->status.busy;
		for (int n = 0; u->dark && n < 16 * 128; n++)
			if (u->lit[n >> 7][n & 127])
			{
				const uint8_t off[3] = { (uint8_t)(0x80 | n >> 7), (uint8_t)(n & 127), 64 };
				u->lit[n >> 7][n & 127] = 0;
				heard_put(u, off, 3);
			}
	}
	for (size_t n = 0; n < count; n++)
	{
		const uint8_t b = bytes[n];
		if (b >= 0xf8)
			continue;
		if (b >= 0xf0)
		{
			/* a system message goes as it is, to its end */
			u->message_system = b != 0xf7;
			u->message_status = u->message_size = 0;
			heard_put(u, &b, 1);
			continue;
		}
		if (b & 0x80)
		{
			u->message_system = false;
			u->message_status = b;
			u->message_size = 0;
			continue;
		}
		if (u->message_system)
		{
			heard_put(u, &b, 1);
			continue;
		}
		if (!u->message_status)
			continue;
		if (!u->message_size)
			u->message[u->message_size++] = u->message_status;
		u->message[u->message_size++] = b;
		if (u->message_size == ((u->message_status & 0xe0) == 0xc0 ? 2 : 3))
		{
			heard_message(u);
			u->message_size = 0;
		}
	}
}

static int idle(LV2UI_Handle handle)
{
	ui_t *u = handle;
	for (int port = 0; u->zero; port++)
		if (u->zero & 1u << port)
		{
			/* the jalv of the Zynthian prints no line the same as the one before it, and a second 0 of the same button,
			 * with nothing between, would never come back to its control: 0 and TINY by turns, both up to the plugin */
			u->zero &= ~(1u << port);
			u->tiny ^= 1u << port;
			set_port(u, port, u->tiny & 1u << port ? TINY : 0);
		}
	if (u->toggle)
	{
		u->toggle = false;
		if (!u->window)
		{
			window_open(u);
			u->opened_at = now_ms(u);
		}
		else if (now_ms(u) - u->opened_at > OPENING)
			window_close(u);
	}
	const double began = now_ms(u);
	if (u->window && began >= u->rest_until && (!u->status.busy || began >= u->frame_at + BUSY_EVERY || xv_window_asked()))
	{
		const double step = u->frame_at ? began - u->frame_at : 0;
		u->editor_at += step < EDITOR_STEP ? step : EDITOR_STEP;
		u->frame_at = began;
		thread_apart(u, true);
		heard_give(u);
		editor_window_advance(u->window, u->editor_at);
		editor_window_pump(u->window, 0);
		const double took = now_ms(u) - began, rest = took * (u->status.busy ? REST_BUSY : REST);
		u->rest_until = began + took + (rest < REST_MOST ? rest : REST_MOST);
		if (editor_window_closed(u->window))
			window_close(u);
	}
	if (u->window && u->had != u->had_told)
	{
		send(u, PANEL_HAD, &u->had, sizeof(u->had));
		u->had_told = u->had;
	}
	flush(u);
	/* never ended from here: jalv would stop emptying what the plugin sends it */
	return 0;
}

/* the host shows its UIs as it starts: the window waits for the Painel control, or for ROLAND_XV_PANEL=1 */
static int show(LV2UI_Handle handle)
{
	const char *now = getenv("ROLAND_XV_PANEL");
	if (now && *now == '1')
		((ui_t *)handle)->toggle = !((ui_t *)handle)->window;
	return 0;
}

/* jalv hides its UI as it ends, and then waits once more for the end it has already been told of: it would stand there
 * until it is killed, the machine's memory not written.  It is told again, by the signal it takes for that. */
static int hide(LV2UI_Handle handle)
{
	window_close(handle);
	flush(handle);
	struct sigaction now;
	if (!strcmp(program_invocation_short_name, "jalv") && sigaction(SIGTERM, NULL, &now) == 0 && now.sa_handler != SIG_DFL
	    && now.sa_handler != SIG_IGN)
		raise(SIGTERM);
	return 0;
}

/* ---------------------------------------------------------------- the host */

static void port_event(LV2UI_Handle handle, uint32_t port, uint32_t size, uint32_t format, const void *buffer)
{
	ui_t *u = handle;
	if (!format)
	{
		float value;
		if (size != sizeof(value))
			return;
		memcpy(&value, buffer, sizeof(value));
		if (port == PORT_MASTER)
			u->master = value;
		int16_t *known = port == PORT_MODE ? &u->ports.mode : port == PORT_MSB ? &u->ports.msb : port == PORT_LSB ? &u->ports.lsb
		                 : port == PORT_PROGRAM ? &u->ports.program : NULL;
		if (known)
		{
			*known = (int16_t)value;
			u->ports_at = now_ms(u);
		}
		return;
	}
	const LV2_Atom *atom = buffer;
	if (port != PORT_NOTIFY || format != u->event_transfer || size < sizeof(*atom) || atom->type != u->panel_message || !atom->size
	    || size < sizeof(*atom) + atom->size)
		return;
	const uint8_t *data = (const uint8_t *)(atom + 1);
	const uint32_t n = atom->size - 1;
	if (data[0] == PANEL_TOGGLE)
	{
		u->toggle = !u->toggle;
		return;
	}
	if (data[0] == PANEL_ZERO)
	{
		/* a button of the plugin's taken (lv2.c, button_back): put back where the host sees it, at the next tick */
		if (n == 1 && data[1] < PORT_COUNT)
			u->zero |= 1u << data[1];
		return;
	}
	if (!u->window)
		return;
	u->had += atom->size;
	data++;
	switch (data[-1])
	{
	case PANEL_STATUS:
		if (n == sizeof(u->status))
		{
			memcpy(&u->status, data, n);
			u->lamps_seen |= u->status.lamps;
			choice_hear(u);
		}
		break;
	case PANEL_LCD:
		if (n == sizeof(u->lcd))
		{
			memcpy(&u->lcd, data, n);
			u->lcd_told = true;
		}
		break;
	case PANEL_SAID:
		if (n > 1)
			editor_window_receive(u->window, data[0] % EDITOR_PORTS, data + 1, n - 1);
		break;
	case PANEL_HEARD:
		if (n > 1 && data[0] == 0)
			heard_take(u, data + 1, n - 1);
		break;
	default: break;
	}
}

static void cleanup(LV2UI_Handle handle)
{
	ui_t *u = handle;
	window_close(u);
	if (u->still)
		scmachine_free(u->still);
	free(u->still);
	free(u->kept);
	free(u->out);
	free(u);
}

static LV2UI_Handle instantiate(const LV2UI_Descriptor *descriptor, const char *plugin_uri, const char *bundle,
                                LV2UI_Write_Function write, LV2UI_Controller controller, LV2UI_Widget *widget,
                                const LV2_Feature *const *features)
{
	(void)descriptor;
	(void)bundle;
	LV2_URID_Map *map = NULL;
	for (int n = 0; features && features[n]; n++)
		if (!strcmp(features[n]->URI, LV2_URID__map))
			map = features[n]->data;
	if (!map || strcmp(plugin_uri, XV_PLUGIN_URI))
		return NULL;
	ui_t *u = calloc(1, sizeof(*u));
	if (!u)
		return NULL;
	u->write = write;
	u->controller = controller;
	u->event_transfer = map->map(map->handle, LV2_ATOM__eventTransfer);
	u->panel_message = map->map(map->handle, XV_PANEL_MESSAGE);
	u->master = 64;
	u->ports.program = -1;
	clock_gettime(CLOCK_MONOTONIC, &u->t0);
	/* Mesa's software drawing in this thread, none of its own on every core; before there is a first context */
	setenv("LP_NUM_THREADS", "0", 0);
	const char *dir = getenv("ROLAND_XV_DIR");
	snprintf(u->dir, sizeof(u->dir), "%s", dir && *dir ? dir : SCEMU_LV2_DATA_DIR);
	kept_load(u);
	u->still = calloc(1, sizeof(*u->still));
	if (u->still)
	{
		static const scgui_settings_t none;
		scmachine_init(u->still, &none, NULL);
		snprintf(u->still->profile.model, sizeof(u->still->profile.model), "%s", XV_MODEL);
	}
	*widget = NULL;
	return u;
}

static const void *extension_data(const char *uri)
{
	static const LV2UI_Idle_Interface idling = { idle };
	static const LV2UI_Show_Interface showing = { show, hide };
	return !strcmp(uri, LV2_UI__idleInterface) ? (const void *)&idling : !strcmp(uri, LV2_UI__showInterface) ? (const void *)&showing : NULL;
}

static const LV2UI_Descriptor window = { XV_PANEL_URI, instantiate, cleanup, port_event, extension_data };

LV2_SYMBOL_EXPORT const LV2UI_Descriptor *lv2ui_descriptor(uint32_t index)
{
	return index ? NULL : &window;
}
