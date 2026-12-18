/* The XV-3080 as an LV2 instrument, for the Zynthian (docs/zynthian.md): host/machine.h's machine, its MIDI from the
 * event port, its main pair at the host's rate.
 *
 * Everything slow is on a thread of the instance's own: the load (silence until it ends), the battery SRAM's file and a
 * state's return.  run() takes no lock it would wait for, makes no memory and touches no file; the SRAM it copies when
 * the thread asks, as one copy of it taken under the machine's lock would cost a block.
 *
 * The Zynthian's snapshots keep control ports alone and no LV2 State, so the SRAM (the USER patches, the system's
 * settings) is kept in nvram.bin beside the ROMs.  The State holds the whole machine for the hosts that keep it.
 *
 * The SRX boards (boards.h): two parameters, the slots E and F, which the host sets by patch:Set and is told of the same
 * way.  A preset of a board's patch that is in neither slot puts the board in one, the empty one or else the one changed
 * longer ago, as a board changed on the machine itself: the machine starts again with it, silent meanwhile, and then
 * takes the patch.  Only a patch chosen anew does: the one chosen before, given again to the machine just started without
 * its board, is silent, as on the machine itself, and so is the one the plugin starts with: a snapshot's slots are the
 * snapshot's choice.
 *
 * SPDX-License-Identifier: BSD-3-Clause */
#define _GNU_SOURCE
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <zlib.h>
#include <lv2/core/lv2.h>
#include <lv2/atom/atom.h>
#include <lv2/atom/util.h>
#include <lv2/midi/midi.h>
#include <lv2/patch/patch.h>
#include <lv2/state/state.h>
#include <lv2/urid/urid.h>
#include "host/machine.h"
#include "host/resample.h"
#include "host/volume.h"
#include "host/warm.h"
#include "plugin/lv2/boards.h"
#include "plugin/lv2/panel.h"
#include "plugin/lv2/profile.h"

#define PLUGIN_URI XV_PLUGIN_URI
#define MODEL XV_MODEL
#define PULL 512                   /* the most machine frames at a time */
#define SHORT_PULL 4               /* and where the converter is short of a few */
#define KEEP_SECONDS 2             /* between two looks at the SRAM */
#define KEEP_LOOKS 15              /* looks it may go on changing before it is written all the same */
#define KEEP_APART 60              /* seconds between two writes: the machine notes each patch it is put on there, and
                                    * the file is on an SD card.  What is newer is written as the plugin ends */

/* The controls that are one control change each, and the value at which the machine plays a patch as it was made
 * (measured, docs/zynthian.md).  Portamento, its time and the bend range are by control_send's own cases. */
static const struct { uint8_t port, cc, centre, neutral; } CONTROLS[] =
{
	{ PORT_VOLUME, 7, 0, 100 }, { PORT_PAN, 10, 64, 0 }, { PORT_REVERB, 91, 0, 127 }, { PORT_CHORUS, 93, 0, 127 },
	{ PORT_CUTOFF, 74, 64, 0 }, { PORT_RESONANCE, 71, 64, 0 }, { PORT_ATTACK, 73, 64, 0 }, { PORT_RELEASE, 72, 64, 0 },
	{ PORT_MODULATION, 1, 0, 0 },
	{ PORT_PORTAMENTO_TIME, 5, 0, 20 }, { PORT_PORTAMENTO, 65, 0, 0 }, { PORT_BEND_RANGE, 0, 0, 2 },
};
#define CONTROL_COUNT (sizeof(CONTROLS) / sizeof(CONTROLS[0]))

#define PERFORMANCES 85            /* the bank select MSB of the performances, which are chosen on the control channel */
#define CONTROL_CHANNEL 15         /* 16, the factory's */
#define CHANNELS_APART 10          /* seconds: two channels nearer than this play together, further apart the chain was
                                    * put on another */

#define KEY_LEAST 40               /* milliseconds a key of the panel's window stays down at the least */

#define SLOT_URI XV_PLUGIN_URI "-slot_"   /* e, f: the parameters */
#define SLOTS_STILL_MS 150         /* the slots asked for unchanged this long before the machine starts again with them */
#define QUIET_MS 200               /* the most it waits for run() to have faded out */

enum { QUIET_NO, QUIET_WANTED, QUIET_DONE };

enum { COPY_NONE, COPY_WANTED, COPY_MADE };

typedef struct instance
{
	/* the host's */
	const float *control[PORT_COUNT];
	const LV2_Atom_Sequence *events;
	float *left, *right;
	LV2_Atom_Sequence *notify;
	uint32_t notify_room;              /* bytes left there in this block */
	double host_rate;
	LV2_URID midi_event, atom_chunk, atom_sequence, state_key, message;
	LV2_URID atom_object, atom_int, atom_float, atom_urid, patch_set, patch_get, patch_property, patch_value, slot_param[2];
	char dir[512];

	scgui_settings_t settings;
	scmachine_t *mc;
	bool two_cores;

	/* run()'s, the lock held: it tries it and is silent where the thread has it */
	pthread_mutex_t lock;
	_Atomic bool live;
	resample_t *rs;
	uint32_t rate;
	uint64_t host_frames, machine_frames;
	size_t due;                        /* machine frames this block is expected to take, asked for at once */
	int32_t raw[2 * PULL];
	float staged[2 * PULL];
	float out[2 * PULL];
	float gain, volume;                /* the port's volume and its gain */
	int mode, analog;                  /* as last given to the machine; -1 not yet */
	int mode_port;                     /* the mode's port as last seen: the panel changes the mode without it */
	int sent[PORT_COUNT];              /* the controls' ports as last given to the machine */
	bool again;                        /* the machine has put them back to its own: those not neutral are due again */
	bool adopt;                        /* a state's machine has them already */
	int program[3];                    /* MSB, LSB and program as last seen on the ports; program -1 for none chosen */
	bool program_due;
	int chosen[3];                     /* the ports as the host last chose them, kept when the machine opens again */
	bool chose;                        /* they are: the first, from the host's start or from a snapshot, is no choice */
	bool fresh;                        /* the program due is a new choice, not the same given again to a machine just opened */
	uint64_t program_at;               /* the host's frame from which they count as at rest */
	int channel;                       /* the channel last heard, -1 for none yet, and when */
	uint64_t heard_at;
	bool several;                      /* more than one at a time: each is a part's own, as in a sequencer's song */
	bool panicked;
	scemu_button_t pressed;
	uint64_t release_at;               /* the machine frame the mode's button is let go at, 0 for none down */
	uint64_t settled_at;               /* and the one from which the new mode takes programs and controls */
	/* the panel's window, where one is open */
	bool panel;
	bool panel_pressed;
	uint32_t panel_sent, panel_had;    /* bytes since it opened, sent and said to have come */
	uint64_t panel_at;                 /* the host's frame of the next look at the display and the lamps */
	uint64_t clock;                    /* the host's frames, silent ones too */
	bool panel_known;                  /* it has had the two below */
	uint64_t down_at[SCEMU_BUTTON_COUNT];   /* the machine's frame each key went down at, plus one; 0 for up */
	scemu_lcd_t panel_lcd;
	panel_status_t panel_status;
	float load;                        /* the part of a block's time run() takes, of late */
	bool busy;
	int expected[3];                   /* the program's ports as the window sets them after a choice made on the panel */
	bool expecting;
	int told[2];                       /* the slots as the host was last told, -1 to tell it again */

	/* the SRX slots: the boards, by number (0 none), asked for (run()'s), in the machine (the thread's, and shown for
	 * run()), and the slot asked for last, -1 none */
	_Atomic int want[2], shown[2], newer;
	int has[2];
	_Atomic int quiet;                 /* the thread asks run() to fade out before the machine is closed */
	_Atomic bool retell;               /* the host to be told the slots again: it asked for what they cannot have */
	xv_srx_t srx[XV_SRX_MAX];          /* the thread's, then run()'s to read once srx_known */
	int srx_count;
	_Atomic bool srx_known;

	/* the thread's */
	pthread_t thread;
	bool threaded;
	sem_t wake;
	_Atomic bool stop, reload;
	pthread_mutex_t given_lock;
	uint8_t *given;                    /* a state to take at the reload, malloc'd */
	size_t given_size;
	char power[PANEL_PART + 8];        /* the power switch's request, the thread's while power_due */
	_Atomic bool power_due;
	bool was_off;                      /* run()'s: switched off since it last played, its controls back to its own */
	_Atomic int copy;
	uint8_t *sram;                     /* run()'s copy of the battery SRAM */
	size_t sram_size;
	uint32_t seen, saved;              /* its checksums at the last look and in the file */
	int changing;
	time_t kept_at;                    /* when it was last written while playing */
} instance_t;

/* ---------------------------------------------------------------- the files */

static void note(const char *what, const char *detail)
{
	fprintf(stderr, "roland-xv3080: %s%s%s\n", what, detail && *detail ? ": " : "", detail ? detail : "");
}

/* whole or not at all: a file beside it, on the disk before it takes the name */
static bool file_keep(const char *path, const void *data, size_t size)
{
	char temp[640];
	snprintf(temp, sizeof(temp), "%s.%ld.tmp", path, (long)getpid());
	const int fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0)
		return false;
	const uint8_t *p = data;
	size_t left = size;
	while (left)
	{
		const ssize_t n = write(fd, p, left);
		if (n <= 0)
			break;
		p += n;
		left -= (size_t)n;
	}
	const bool ok = !left && fsync(fd) == 0;
	if (close(fd) != 0 || !ok || rename(temp, path) != 0)
	{
		unlink(temp);
		return false;
	}
	return true;
}

static uint32_t sum(const uint8_t *data, size_t size)
{
	return (uint32_t)crc32(0, data, (uInt)size);
}

static void sram_save(instance_t *in)
{
	const uint32_t s = sum(in->sram, in->sram_size);
	if (s == in->saved)
		return;
	char path[600];
	xv_nvram_path(in->dir, path, sizeof(path));
	if (file_keep(path, in->sram, in->sram_size))
		in->saved = s;
	else
		note("cannot write", path);
}

/* ---------------------------------------------------------------- the SRX slots, the thread's */

static const xv_srx_t *srx_find(const instance_t *in, int number)
{
	for (int n = 0; number > 0 && n < in->srx_count; n++)
		if (in->srx[n].number == number)
			return &in->srx[n];
	return NULL;
}

/* placas.conf: "E = 8", "F = 2", "recente = F" */
static void slots_load(instance_t *in)
{
	char path[600];
	xv_slots_path(in->dir, path, sizeof(path));
	size_t size;
	char *text = (char *)xv_file_read(path, &size);
	int slot[2] = { 0, 0 }, newer = -1;
	for (char *line = text; line && *line; )
	{
		char *end = line + strcspn(line, "\r\n"), *next = *end ? end + 1 : end;
		*end = 0;
		char letter;
		int number;
		if (sscanf(line, " %c = %d", &letter, &number) == 2 && (letter == 'E' || letter == 'F') && srx_find(in, number))
			slot[letter - 'E'] = number;
		else if (sscanf(line, " recente = %c", &letter) == 1 && (letter == 'E' || letter == 'F'))
			newer = letter - 'E';
		line = next;
	}
	free(text);
	if (slot[0] && slot[0] == slot[1])
		slot[1] = 0;
	for (int k = 0; k < 2; k++)
	{
		in->has[k] = slot[k];
		atomic_store(&in->shown[k], slot[k]);
		/* what the host asked for before this was read stands */
		int unset = -1;
		atomic_compare_exchange_strong(&in->want[k], &unset, slot[k]);
	}
	int unset = -2;
	atomic_compare_exchange_strong(&in->newer, &unset, newer);
}

static void slots_save(instance_t *in)
{
	char path[600], text[160];
	xv_slots_path(in->dir, path, sizeof(path));
	const int newer = atomic_load(&in->newer);
	const int n = snprintf(text, sizeof(text), "# As placas SRX nos slots do XV-3080 (escrito pelo plugin)\nE = %d\nF = %d\n%s",
	                       in->has[0], in->has[1], newer == 0 ? "recente = E\n" : newer == 1 ? "recente = F\n" : "");
	if (!file_keep(path, text, (size_t)n))
		note("cannot write", path);
}

/* ---------------------------------------------------------------- the machine */

static size_t source(void *user, const float **frames, size_t want)
{
	instance_t *in = user;
	if (!want)
		want = in->due ? in->due : SHORT_PULL;
	const size_t n = want < PULL ? want : PULL;
	in->due -= n < in->due ? n : in->due;
	int32_t *out[SCEMU_MAX_OUTPUTS] = { in->raw };
	scmachine_render(in->mc, out, NULL, n);
	const float scale = in->gain * (1.0f / 8388608);
	for (size_t k = 0; k < 2 * n; k++)
		in->staged[k] = (float)in->raw[k] * scale;
	in->machine_frames += n;
	*frames = in->staged;
	return n;
}

/* on the thread: the machine made and booted, of the state where one was given */
static void machine_open(instance_t *in)
{
	scmachine_t *mc = in->mc;
	char path[600], err[2048] = "";
	if (!xv_profile(in->dir, &mc->profile, &in->two_cores, err, sizeof(err)))
		note("config.ini", err);
	err[0] = 0;
	/* the slots are the plugin's where it has boards of its own, else config.ini's */
	if (in->srx_count)
		for (int k = 0; k < 2; k++)
		{
			const xv_srx_t *b = srx_find(in, in->has[k]);
			snprintf(mc->profile.board[SCEMU_SRJV80_SLOTS + k], sizeof(mc->profile.board[0]), "%s", b ? b->path : "");
		}
	pthread_mutex_lock(&in->given_lock);
	uint8_t *state = in->given;
	const size_t state_size = in->given_size;
	in->given = NULL;
	pthread_mutex_unlock(&in->given_lock);
	xv_nvram_path(in->dir, path, sizeof(path));
	size_t size;
	uint8_t *nvram = xv_file_read(path, &size);
	memset(&mc->given, 0, sizeof(mc->given));
	mc->given.state = state;
	mc->given.state_size = state_size;
	mc->given.nvram = nvram;
	mc->given.nvram_size = size;
	bool opened = scmachine_open(mc, false, err, sizeof(err));
	if (!opened && in->srx_count && (in->has[0] || in->has[1]))
	{
		/* a board the machine will not take: without them, rather than silent */
		note("the boards are left out", err);
		scmachine_close(mc);
		for (int k = 0; k < 2; k++)
		{
			mc->profile.board[SCEMU_SRJV80_SLOTS + k][0] = 0;
			in->has[k] = 0;
			atomic_store(&in->shown[k], 0);
		}
		err[0] = 0;
		opened = scmachine_open(mc, false, err, sizeof(err));
	}
	memset(&mc->given, 0, sizeof(mc->given));
	free(state);
	if (!opened)
	{
		note("silent", err);
		free(nvram);
		return;
	}
	in->saved = nvram ? sum(nvram, size) : 0;
	in->seen = in->saved;
	in->changing = 0;
	free(nvram);
	in->sram_size = scemu_nvram_size(mc->m);
	free(in->sram);
	in->sram = calloc(1, in->sram_size);
	atomic_store(&in->copy, COPY_NONE);
	if (in->two_cores && !scemu_set_parallel(mc->m, true))
		note("no second core", "the machine runs on one");
	/* a state's machine is left as it was */
	if (!state_size)
		scemu_warm_modes(mc->m);

	resample_t *rs = resample_open(mc->rate, (uint32_t)(in->host_rate + 0.5), 2, source, in);
	if (!rs || !in->sram)
	{
		note("silent", "out of memory");
		resample_close(rs);
		return;
	}
	pthread_mutex_lock(&in->lock);
	in->rs = rs;
	in->rate = mc->rate;
	in->host_frames = in->machine_frames = 0;
	in->mode = in->mode_port = in->analog = -1;
	in->expecting = in->panel_known = false;
	in->release_at = in->settled_at = 0;
	for (size_t n = 0; n < CONTROL_COUNT; n++)
		in->sent[CONTROLS[n].port] = CONTROLS[n].neutral;
	in->program[0] = in->program[1] = 0;
	in->program[2] = -1;
	in->program_due = in->again = in->panicked = false;
	in->adopt = state_size != 0;
	in->several = false;
	in->channel = -1;
	in->told[0] = in->told[1] = -1;
	atomic_store(&in->quiet, QUIET_NO);
	atomic_store(&in->live, true);
	pthread_mutex_unlock(&in->lock);
	note("ready", in->two_cores ? "two cores" : "one core");
}

/* on the thread, or with neither it nor run() about */
static void machine_close(instance_t *in)
{
	pthread_mutex_lock(&in->lock);
	const bool live = atomic_exchange(&in->live, false);
	resample_close(in->rs);
	in->rs = NULL;
	pthread_mutex_unlock(&in->lock);
	if (live && scemu_nvram_get(in->mc->m, in->sram, in->sram_size) == in->sram_size)
		sram_save(in);
	scmachine_close(in->mc);
}

/* the SRAM looked at: written once it has changed and come to rest */
static void sram_look(instance_t *in)
{
	const int copy = atomic_load_explicit(&in->copy, memory_order_acquire);
	if (copy == COPY_MADE)
	{
		const uint32_t s = sum(in->sram, in->sram_size);
		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		if (s == in->saved)
			in->changing = 0;
		else if ((s == in->seen || ++in->changing >= KEEP_LOOKS) && (!in->kept_at || now.tv_sec - in->kept_at >= KEEP_APART))
		{
			sram_save(in);
			in->kept_at = now.tv_sec;
			in->changing = 0;
		}
		in->seen = s;
	}
	if (copy != COPY_WANTED)
		atomic_store_explicit(&in->copy, COPY_WANTED, memory_order_release);
}

static void sleep_ms(int ms)
{
	struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000 };
	nanosleep(&t, NULL);
}

static bool slots_differ(instance_t *in)
{
	return atomic_load(&in->want[0]) != in->has[0] || atomic_load(&in->want[1]) != in->has[1];
}

/* the boards asked for, once the asking has stopped: faded out, closed and started again with them */
static void slots_change(instance_t *in)
{
	int was[2] = { -1, -1 };
	for (int still = 0; still < SLOTS_STILL_MS; still += 10)
	{
		const int now[2] = { atomic_load(&in->want[0]), atomic_load(&in->want[1]) };
		if (now[0] != was[0] || now[1] != was[1])
			still = 0;
		was[0] = now[0];
		was[1] = now[1];
		sleep_ms(10);
	}
	if (!slots_differ(in))
		return;
	if (atomic_load(&in->live))
	{
		atomic_store(&in->quiet, QUIET_WANTED);
		for (int waited = 0; waited < QUIET_MS && atomic_load(&in->quiet) != QUIET_DONE; waited += 5)
			sleep_ms(5);
	}
	struct timespec from, to;
	clock_gettime(CLOCK_MONOTONIC, &from);
	machine_close(in);
	int asked[2];
	for (int k = 0; k < 2; k++)
	{
		asked[k] = atomic_load(&in->want[k]);
		in->has[k] = srx_find(in, asked[k]) ? asked[k] : 0;
	}
	if (in->has[0] && in->has[0] == in->has[1])
		in->has[1] = 0;
	machine_open(in);
	/* what could not be had is asked for no more, unless the host has asked again since */
	for (int k = 0; k < 2; k++)
	{
		atomic_store(&in->shown[k], in->has[k]);
		if (in->has[k] != asked[k] && atomic_compare_exchange_strong(&in->want[k], &asked[k], in->has[k]))
			atomic_store(&in->retell, true);
	}
	slots_save(in);
	clock_gettime(CLOCK_MONOTONIC, &to);
	char took[64];
	snprintf(took, sizeof(took), "E %d, F %d, %.2f s", in->has[0], in->has[1],
	         (double)(to.tv_sec - from.tv_sec) + (double)(to.tv_nsec - from.tv_nsec) / 1e9);
	note("slots", took);
}

static void *thread_main(void *user)
{
	instance_t *in = user;
	in->srx_count = xv_srx_scan(in->dir, in->srx, XV_SRX_MAX);
	slots_load(in);
	atomic_store(&in->srx_known, true);
	machine_open(in);
	while (!atomic_load(&in->stop))
	{
		struct timespec until;
		clock_gettime(CLOCK_REALTIME, &until);
		until.tv_sec += KEEP_SECONDS;
		const bool woken = sem_timedwait(&in->wake, &until) == 0;
		if (atomic_load(&in->stop))
			break;
		if (atomic_exchange(&in->reload, false))
		{
			machine_close(in);
			machine_open(in);
		}
		else if (in->srx_count && slots_differ(in))
			slots_change(in);
		else if (atomic_load(&in->power_due))
		{
			free(scmachine_request(in->mc, in->power));
			atomic_store(&in->power_due, false);
		}
		else if (!woken && atomic_load(&in->live))
			sram_look(in);
	}
	machine_close(in);
	return NULL;
}

/* ---------------------------------------------------------------- the sound */

static int port_step(const instance_t *in, int port, int otherwise)
{
	if (!in->control[port])
		return otherwise;
	const float v = *in->control[port];
	return (int)(v < 0 ? v - 0.5f : v + 0.5f);
}

/* bytes of the plugin's own, at the block's start */
static void give(instance_t *in, const uint8_t *bytes, size_t count)
{
	scemu_midi_write(in->mc->m, 0, bytes, count, 0);
	scmachine_queue_put(&in->mc->heard[0], bytes, count);
}

static void control_give(instance_t *in, int channel, int cc, int value)
{
	const uint8_t midi[3] = { (uint8_t)(0xb0 | channel), (uint8_t)cc, (uint8_t)(value < 0 ? 0 : value > 127 ? 127 : value) };
	give(in, midi, sizeof(midi));
}

/* the controls that moved, or after a program change, which puts the patch mode's back, all that are not neutral */
static void controls_give(instance_t *in)
{
	const int channel = in->mode == 1 && in->several ? in->channel : 0;
	for (size_t n = 0; n < CONTROL_COUNT; n++)
	{
		const int port = CONTROLS[n].port, neutral = CONTROLS[n].neutral;
		const int value = port_step(in, port, neutral);
		/* the knob's portamento time goes with the knob's portamento: a patch may have a time of its own */
		const bool set = value != neutral || (port == PORT_PORTAMENTO_TIME && port_step(in, PORT_PORTAMENTO, 0));
		if (value == in->sent[port] && !(in->again && set))
			continue;
		in->sent[port] = value;
		if (port == PORT_BEND_RANGE)
		{
			/* RPN 0, and none left selected after it */
			control_give(in, channel, 101, 0);
			control_give(in, channel, 100, 0);
			control_give(in, channel, 6, value);
			control_give(in, channel, 101, 127);
			control_give(in, channel, 100, 127);
		}
		else if (port == PORT_PORTAMENTO)
		{
			if (value)
				control_give(in, channel, 5, port_step(in, PORT_PORTAMENTO_TIME, 20));
			control_give(in, channel, 65, value ? 127 : 0);
		}
		else
			control_give(in, channel, CONTROLS[n].cc, value + CONTROLS[n].centre);
	}
	in->again = false;
}

/* Whether the machine has the board a bank is of.  One in neither slot is asked for in the empty one, or else in the one
 * asked for longer ago; the program waits for the machine to start again with it. */
static bool board_there(instance_t *in, const int now[3])
{
	const int b = xv_srx_of_bank(in->srx, in->srx_count, now[0], now[1]);
	if (b < 0)
		return true;
	const int want[2] = { atomic_load(&in->want[0]), atomic_load(&in->want[1]) };
	if (want[0] != b && want[1] != b)
	{
		/* the patch of a board just taken out of its slot: the slot was the host's choice, and the board stays out */
		if (!in->fresh)
			return true;
		const int newer = atomic_load(&in->newer);
		const int k = !want[0] ? 0 : !want[1] ? 1 : newer == 0 ? 1 : 0;
		atomic_store(&in->want[k], b);
		atomic_store(&in->newer, k);
		sem_post(&in->wake);
		return false;
	}
	return atomic_load(&in->shown[0]) == want[0] && atomic_load(&in->shown[1]) == want[1];
}

/* a preset's three ports, which may come in over more than one block: chosen once at rest, in the mode they are of */
static void program_give(instance_t *in)
{
	const int now[3] = { port_step(in, PORT_MSB, 0), port_step(in, PORT_LSB, 0), port_step(in, PORT_PROGRAM, -1) };
	if (memcmp(now, in->program, sizeof(now)))
	{
		memcpy(in->program, now, sizeof(now));
		in->fresh = in->chose && memcmp(now, in->chosen, sizeof(now)) != 0;
		in->chose = true;
		memcpy(in->chosen, now, sizeof(now));
		/* what the panel chose is there already, and only told to the ports */
		in->program_due = now[2] >= 0 && !(in->expecting && !memcmp(now, in->expected, sizeof(now)));
		if (!in->program_due)
			in->expecting = false;
		in->program_at = in->host_frames + (uint64_t)(in->host_rate / 100);
	}
	const bool performance = now[0] == PERFORMANCES;
	if (!in->program_due || performance != (in->mode == 1) || in->host_frames < in->program_at || !board_there(in, now))
		return;
	const int channel = performance ? CONTROL_CHANNEL : 0;
	const uint8_t program[2] = { (uint8_t)(0xc0 | channel), (uint8_t)now[2] };
	control_give(in, channel, 0, now[0]);
	control_give(in, channel, 32, now[1]);
	give(in, program, sizeof(program));
	in->program_due = false;
	in->again = true;
	in->several = false;
	in->channel = -1;
}

static void panic(instance_t *in)
{
	const int channels = in->mode == 1 ? 16 : 1;
	for (int channel = 0; channel < channels; channel++)
	{
		control_give(in, channel, 64, 0);
		control_give(in, channel, 123, 0);
		control_give(in, channel, 120, 0);
	}
}

static void to_machine(instance_t *in, const uint8_t *bytes, size_t count, uint32_t time)
{
	uint8_t first[3];
	const bool voice = bytes[0] >= 0x80 && bytes[0] < 0xf0 && count <= 3;
	if (voice)
	{
		const int channel = bytes[0] & 0x0f;
		if (in->channel >= 0 && channel != in->channel && !in->several && in->host_frames - in->heard_at < CHANNELS_APART * in->host_rate)
		{
			in->several = true;
			if (in->mode == 1)
				control_give(in, 0, 123, 0);  /* what was brought to the first channel is let go on another */
		}
		in->channel = channel;
		in->heard_at = in->host_frames;
		/* The patch mode hears one channel, the first, and so do most performances' layers: whichever one the chain
		 * plays on is brought to it. */
		if (in->mode == 0 || !in->several)
		{
			memcpy(first, bytes, count);
			first[0] &= 0xf0;
			bytes = first;
		}
	}
	const double at = (double)(in->host_frames + time) * in->rate / in->host_rate - (double)in->machine_frames;
	scemu_midi_write(in->mc->m, 0, bytes, count, at <= 0 ? 0 : (uint32_t)(at + 0.5));
	scmachine_queue_put(&in->mc->heard[0], bytes, count);
	if (voice && (bytes[0] & 0xf0) == 0xc0)
		in->again = true;
}

static void button_back(instance_t *in, int port);

static void take_controls(instance_t *in)
{
	scemu_t *m = in->mc->m;
	const float volume = in->control[PORT_MASTER] ? *in->control[PORT_MASTER] : SCEMU_VOLUME_UNITY;
	if (volume != in->volume)
	{
		in->volume = volume;
		in->gain = (float)scemu_volume_gain(MODEL, volume < 0 ? 0 : volume > SCEMU_VOLUME_TOP ? SCEMU_VOLUME_TOP : volume);
	}
	const int analog = port_step(in, PORT_ANALOG, 0) != 0;
	if (analog != in->analog)
	{
		in->analog = analog;
		scemu_set_analog(m, analog, 0);
	}
	if (in->release_at && in->machine_frames >= in->release_at)
	{
		scemu_button(m, in->pressed, false);
		in->release_at = 0;
		in->settled_at = in->machine_frames + in->rate / 5;
	}
	const int mode = port_step(in, PORT_MODE, 0) != 0;
	if (mode != in->mode_port && !in->release_at)
	{
		/* the panel's own button, down for a twentieth of a second, unless the machine is there already */
		in->mode = in->mode_port = mode;
		in->again = true;
		in->several = false;
		in->channel = -1;
		if ((scemu_mode(m) == SCEMU_MODE_PERFORMANCE) != (mode == 1))
		{
			in->pressed = mode ? SCEMU_BUTTON_PERFORM : SCEMU_BUTTON_PATCH;
			scemu_button(m, in->pressed, true);
			in->release_at = in->machine_frames + in->rate / 20;
		}
	}
	if (in->adopt)
	{
		for (size_t n = 0; n < CONTROL_COUNT; n++)
			in->sent[CONTROLS[n].port] = port_step(in, CONTROLS[n].port, CONTROLS[n].neutral);
		for (int n = 0; n < 3; n++)
			in->program[n] = port_step(in, PORT_MSB + n, n == 2 ? -1 : 0);
		in->adopt = in->again = false;
	}
	/* while the mode changes the machine takes neither */
	if (!in->release_at && in->machine_frames >= in->settled_at)
	{
		program_give(in);
		if (!in->program_due || (in->program[0] == PERFORMANCES) != (in->mode == 1))
			controls_give(in);
	}
	/* a button (button_back): jalv leaves it up, and the next press would change nothing */
	const bool pressed = in->control[PORT_PANIC] && *in->control[PORT_PANIC] > 0.5f;
	if (pressed && !in->panicked)
		panic(in);
	in->panicked = pressed;
	if (pressed)
		button_back(in, PORT_PANIC);
}

/* ---------------------------------------------------------------- the panel's window (panel.h) */

/* an event to the window; false where this block has no room for it, or it is too far behind */
static bool tell(instance_t *in, int kind, const void *body, uint32_t size)
{
	const uint32_t all = 1 + size, takes = (uint32_t)sizeof(LV2_Atom_Event) + ((all + 7) & ~7u);
	if (takes > in->notify_room || (int32_t)(in->panel_sent + all - in->panel_had) > PANEL_AHEAD)
		return false;
	LV2_Atom_Event *ev = (LV2_Atom_Event *)((uint8_t *)in->notify + sizeof(LV2_Atom) + ((in->notify->atom.size + 7) & ~7u));
	ev->time.frames = 0;
	ev->body.type = in->message;
	ev->body.size = all;
	uint8_t *to = (uint8_t *)(ev + 1);
	to[0] = (uint8_t)kind;
	if (size)
		memcpy(to + 1, body, size);
	in->notify->atom.size += takes;
	in->notify_room -= takes;
	in->panel_sent += all;
	return true;
}

/* a slot's board to the host, as a patch:Set (jalv prints it, and the Zynthian's control follows) */
static bool tell_slot(instance_t *in, int k, int number)
{
	struct
	{
		LV2_Atom_Event event;
		LV2_Atom_Object_Body object;
		LV2_Atom_Property_Body key;
		uint32_t property, pad;
		LV2_Atom_Property_Body value_key;
		int32_t value, pad2;
	} m;
	if (sizeof(m) > in->notify_room)
		return false;
	memset(&m, 0, sizeof(m));
	m.event.body.size = (uint32_t)(sizeof(m) - sizeof(m.event));
	m.event.body.type = in->atom_object;
	m.object.otype = in->patch_set;
	m.key.key = in->patch_property;
	m.key.value = (LV2_Atom){ sizeof(uint32_t), in->atom_urid };
	m.property = in->slot_param[k];
	m.value_key.key = in->patch_value;
	m.value_key.value = (LV2_Atom){ sizeof(int32_t), in->atom_int };
	m.value = number;
	memcpy((uint8_t *)in->notify + sizeof(LV2_Atom) + ((in->notify->atom.size + 7) & ~7u), &m, sizeof(m));
	in->notify->atom.size += (uint32_t)sizeof(m);
	in->notify_room -= (uint32_t)sizeof(m);
	return true;
}

static void slots_tell(instance_t *in)
{
	if (atomic_exchange(&in->retell, false))
		in->told[0] = in->told[1] = -1;
	for (int k = 0; k < 2; k++)
	{
		const int now = atomic_load(&in->shown[k]);
		if (now != in->told[k] && tell_slot(in, k, now))
			in->told[k] = now;
	}
}

/* a slot asked for by the host: a board that is in the other goes from it, as a board is in one slot at a time */
static void slot_hear(instance_t *in, const LV2_Atom_Object *object)
{
	const LV2_Atom *property = NULL, *value = NULL;
	lv2_atom_object_get(object, in->patch_property, &property, in->patch_value, &value, 0);
	if (!property || property->type != in->atom_urid || !value)
		return;
	const LV2_URID which = ((const LV2_Atom_URID *)property)->body;
	const int k = which == in->slot_param[0] ? 0 : which == in->slot_param[1] ? 1 : -1;
	float v;
	if (k < 0)
		return;
	if (value->type == in->atom_float && value->size >= sizeof(float))
		v = ((const LV2_Atom_Float *)value)->body;
	else if (value->type == in->atom_int && value->size >= sizeof(int32_t))
		v = (float)((const LV2_Atom_Int *)value)->body;
	else
		return;
	const int number = v < 0.5f ? 0 : (int)(v + 0.5f);
	bool known = !number || !atomic_load(&in->srx_known);
	for (int n = 0; !known && n < in->srx_count; n++)
		known = in->srx[n].number == number;
	if (!known)
	{
		in->told[k] = -1;
		return;
	}
	if (number == atomic_load(&in->want[k]))
		return;
	if (number && atomic_load(&in->want[!k]) == number)
		atomic_store(&in->want[!k], 0);
	atomic_store(&in->want[k], number);
	atomic_store(&in->newer, k);
	sem_post(&in->wake);
}

static void queue_drop(scmachine_queue_t *q)
{
	atomic_store(&q->tail, atomic_load(&q->head));
}

/* its events that need no machine: whether it is there, and how much it has had */
static void panel_hear(instance_t *in)
{
	LV2_ATOM_SEQUENCE_FOREACH(in->events, ev)
	{
		const uint8_t *data = (const uint8_t *)(ev + 1);
		if (ev->body.type == in->atom_object && ev->body.size >= sizeof(LV2_Atom_Object_Body))
		{
			const LV2_Atom_Object *object = (const LV2_Atom_Object *)&ev->body;
			if (object->body.otype == in->patch_set)
				slot_hear(in, object);
			else if (object->body.otype == in->patch_get)
				in->told[0] = in->told[1] = -1;
			continue;
		}
		if (ev->body.type != in->message || !ev->body.size)
			continue;
		if (data[0] == PANEL_OPEN)
		{
			/* what the machine sent with nobody looking says nothing to it now */
			queue_drop(&in->mc->from_machine[0]);
			queue_drop(&in->mc->heard[0]);
			in->panel = true;
			in->panel_known = false;
			in->panel_sent = in->panel_had = 0;
			in->panel_at = 0;
		}
		else if (data[0] == PANEL_CLOSE)
			in->panel = false;
		else if (data[0] == PANEL_HAD && ev->body.size == 1 + sizeof(uint32_t))
			memcpy(&in->panel_had, data + 1, sizeof(uint32_t));
		else if (data[0] == PANEL_PROGRAM && ev->body.size == 1 + sizeof(panel_program_t))
		{
			/* the machine is there already: the ports, which the window sets with this, are to choose nothing */
			panel_program_t now;
			memcpy(&now, data + 1, sizeof(now));
			if (in->mode != now.mode)
			{
				in->mode = now.mode;
				in->several = false;
				in->channel = -1;
			}
			in->expected[0] = now.msb;
			in->expected[1] = now.lsb;
			in->expected[2] = now.program;
			in->expecting = memcmp(in->expected, in->program, sizeof(in->expected)) != 0;
			in->program_due = false;
			in->again = true;
		}
		else if (data[0] == PANEL_POWER && ev->body.size > 1 && ev->body.size <= PANEL_PART && !atomic_load(&in->power_due))
		{
			const int n = (int)ev->body.size - 1;
			snprintf(in->power, sizeof(in->power), "power %.*s", n, (const char *)data + 1);
			atomic_store(&in->power_due, true);
			sem_post(&in->wake);
		}
	}
}

/* a key at its time on the machine's clock, as scmachine_request's "timeline" has them */
static void key_at(scmachine_t *mc, const panel_key_t *key)
{
	if (key->button >= SCEMU_BUTTON_COUNT || mc->timed_count == SCMACHINE_TIMED)
		return;
	const uint64_t at = mc->pos + (uint64_t)key->ms * mc->rate / 1000;
	int n = mc->timed_count++;
	for (; n > 0 && mc->timed[n - 1].at > at; n--)
		mc->timed[n] = mc->timed[n - 1];
	mc->timed[n] = (struct scmachine_timed){ at, (scemu_button_t)key->button, key->down != 0 };
}

/* A key now.  A click's two ends may come in one event list: let go no sooner than the firmware sees it was down. */
static void key_now(instance_t *in, uint8_t button, bool down)
{
	scmachine_t *mc = in->mc;
	const uint64_t least = mc->rate * KEY_LEAST / 1000, held = mc->pos + 1 - in->down_at[button];
	if (down || !in->down_at[button] || held >= least)
		scemu_button(mc->m, (scemu_button_t)button, down);
	else
		key_at(mc, &(panel_key_t){ (uint32_t)((least - held) * 1000 / mc->rate) + 1, button, 0 });
	in->down_at[button] = down ? mc->pos + 1 : 0;
}

/* its keys, its dial and its MIDI, the locks held */
static void panel_take(instance_t *in, const uint8_t *data, uint32_t size)
{
	scmachine_t *mc = in->mc;
	if (data[0] == PANEL_KEY)
		for (uint32_t at = 1; at + sizeof(panel_key_t) <= size; at += sizeof(panel_key_t))
		{
			panel_key_t key;
			memcpy(&key, data + at, sizeof(key));
			if (key.ms)
				key_at(mc, &key);
			else if (key.button < SCEMU_BUTTON_COUNT)
				key_now(in, key.button, key.down != 0);
		}
	else if (data[0] == PANEL_CLOSE)
	{
		for (int n = 0; n < SCEMU_BUTTON_COUNT; n++)
			if (in->down_at[n])
				key_now(in, (uint8_t)n, false);
	}
	else if (data[0] == PANEL_DIAL && size == 1 + sizeof(int32_t))
	{
		int32_t steps;
		memcpy(&steps, data + 1, sizeof(steps));
		scemu_dial(mc->m, steps < -64 ? -64 : steps > 64 ? 64 : steps);
	}
	else if (data[0] == PANEL_MIDI && size > 2 && data[1] < SCMACHINE_PORTS)
		scemu_midi_write(mc->m, data[1], data + 2, size - 2, 0);
}

/* What each mode has chosen, which the machine says to nobody when its panel chooses (asked by MIDI it answers, with a
 * message over its display): from its System Common in the battery SRAM, which the 1.11 firmware keeps packed, seven
 * bits each, the same place over choices by MIDI, the dial, the mode keys and the editor, by the machine's own answers. */
static void panel_chosen(scemu_t *m, panel_status_t *now)
{
	static const struct { uint32_t address; int shift; } AT[2] = { { 0x80000d, 8 }, { 0x800010, 7 } };
	if (scemu_program_id(m) != 0x110218e155d3d15cull)
		return;
	now->chosen = true;
	for (int k = 0; k < 2; k++)
	{
		uint8_t b[4];
		scemu_read(m, SCEMU_SPACE_PROGRAM, AT[k].address, b, sizeof(b), 8);
		const uint32_t v = ((uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]) >> AT[k].shift;
		uint8_t *to = k ? now->patch : now->performance;
		to[0] = v >> 14 & 0x7f;
		to[1] = v >> 7 & 0x7f;
		to[2] = v & 0x7f;
	}
}

/* the display and the lamps where they changed, and all the MIDI there is room for; `machine` with the locks held */
static void panel_tell(instance_t *in, bool machine)
{
	static const int KINDS[2] = { PANEL_SAID, PANEL_HEARD };
	scmachine_t *mc = in->mc;
	if (in->clock >= in->panel_at)
	{
		in->panel_at = in->clock + (uint64_t)(in->host_rate / 40);
		const int phase = atomic_load(&mc->phase);
		panel_status_t now;
		memset(&now, 0, sizeof(now));  /* compared whole */
		now.phase = phase == SCMACHINE_FAILED ? SCMACHINE_FAILED : atomic_load(&in->live) ? SCMACHINE_READY : SCMACHINE_LOADING;
		now.power = (uint8_t)atomic_load(&mc->power);
		if (machine)
		{
			const scemu_lcd_t *lcd = scemu_lcd(mc->m);
			now.lamps = scemu_leds(mc->m) | mc->lamps_seen;
			mc->lamps_seen = 0;
			now.mode = (uint8_t)scemu_mode(mc->m);
			now.display_on = lcd->display_on;
			now.busy = in->busy = in->load > (in->busy ? 0.30f : 0.36f);
			panel_chosen(mc->m, &now);
			if ((!in->panel_known || memcmp(lcd, &in->panel_lcd, sizeof(*lcd))) && tell(in, PANEL_LCD, lcd, sizeof(*lcd)))
				memcpy(&in->panel_lcd, lcd, sizeof(*lcd));
		}
		if ((!in->panel_known || memcmp(&now, &in->panel_status, sizeof(now))) && tell(in, PANEL_STATUS, &now, sizeof(now)))
		{
			in->panel_status = now;
			in->panel_known = machine;
		}
	}
	for (int k = 0; k < 2; k++)
	{
		scmachine_queue_t *q = k ? &mc->heard[0] : &mc->from_machine[0];
		for (;;)
		{
			const size_t head = atomic_load(&q->head), tail = atomic_load(&q->tail);
			const size_t n = head - tail < PANEL_PART - 1 ? head - tail : PANEL_PART - 1;
			uint8_t part[PANEL_PART];
			part[0] = 0;
			for (size_t i = 0; i < n; i++)
				part[1 + i] = q->data[(tail + i) % SCMACHINE_QUEUE];
			if (!n || !tell(in, KINDS[k], part, (uint32_t)(1 + n)))
				break;
			atomic_store(&q->tail, tail + n);
		}
	}
}

/* the block's start: the port for the window made empty, its news taken, and the Painel control's press told */
static void panel_begin(instance_t *in, uint32_t frames)
{
	in->clock += frames;
	in->notify_room = 0;
	if (in->notify)
	{
		const uint32_t room = in->notify->atom.size;
		in->notify_room = room > sizeof(LV2_Atom_Sequence_Body) && room <= PANEL_ROOM * 4 ? room - sizeof(LV2_Atom_Sequence_Body) : 0;
		in->notify->atom.type = in->atom_sequence;
		in->notify->atom.size = sizeof(LV2_Atom_Sequence_Body);
		in->notify->body.unit = 0;
		in->notify->body.pad = 0;
	}
	if (in->events)
		panel_hear(in);
	/* up before the machine is: a snapshot's, put back as the instrument opens, and no press */
	const bool pressed = in->control[PORT_PANEL] && *in->control[PORT_PANEL] > 0.5f;
	if (pressed && !in->panel_pressed && atomic_load(&in->live))
	{
		/* the one event a closed window has: what it says it has had counts from its opening */
		if (!in->panel)
			in->panel_sent = in->panel_had = 0;
		tell(in, PANEL_TOGGLE, NULL, 0);
	}
	in->panel_pressed = pressed;
	if (pressed)
		button_back(in, PORT_PANEL);
}

/* Panic and Painel VNC are buttons: two states, both "trig" on the screen, a press a rise to 1.  Not pprop:trigger: the
 * Zynthian of Vangelis gives a control of one label the same least and most, and its press sent nothing.  The port taken
 * is put back to 0 here, for the next press to be a rise again, and by the plugin's UI (ui.c, open in jalv whether or not
 * its window is) where the host sees it, for the host's own next press and for what a snapshot keeps.  A host with no UI
 * of the plugin's keeps 1: its next press puts 0 and is lost, the one after it counts. */
static void button_back(instance_t *in, int port)
{
	*(float *)in->control[port] = 0;
	if (!in->panel)
		in->panel_sent = in->panel_had = 0;
	const uint8_t b = (uint8_t)port;
	tell(in, PANEL_ZERO, &b, 1);
}

static void render_block(instance_t *in, uint32_t frames);

static void run(LV2_Handle handle, uint32_t frames)
{
	instance_t *in = handle;
	panel_begin(in, frames);
	if (atomic_load(&in->srx_known) && in->srx_count)
		slots_tell(in);
	if (!in->panel || !frames)
	{
		render_block(in, frames);
		return;
	}
	struct timespec from, to;
	clock_gettime(CLOCK_MONOTONIC, &from);
	render_block(in, frames);
	clock_gettime(CLOCK_MONOTONIC, &to);
	const double took = (double)(to.tv_sec - from.tv_sec) + (double)(to.tv_nsec - from.tv_nsec) / 1e9, has = frames / in->host_rate;
	const float part = (float)(has < 0.5 ? has * 2 : 1);   /* over half a second or so */
	in->load += ((float)(took / has) - in->load) * part;
}

static void render_block(instance_t *in, uint32_t frames)
{
	if (!in->left || !in->right)
		return;
	if (atomic_load(&in->mc->power) != SCMACHINE_ON)
		in->was_off = true;
	const int quiet = atomic_load(&in->quiet);
	if (quiet == QUIET_DONE || !atomic_load(&in->live) || atomic_load(&in->mc->power) != SCMACHINE_ON || pthread_mutex_trylock(&in->lock) != 0)
		goto silent;
	if (!in->rs || pthread_mutex_trylock(&in->mc->lock) != 0)
	{
		pthread_mutex_unlock(&in->lock);
		goto silent;
	}
	if (in->was_off)
	{
		in->was_off = false;
		in->mode = in->mode_port = in->analog = -1;
		in->release_at = in->settled_at = 0;
		memset(in->down_at, 0, sizeof(in->down_at));
	}
	take_controls(in);
	if (in->events)
	{
		LV2_ATOM_SEQUENCE_FOREACH(in->events, ev)
		{
			const uint8_t *bytes = (const uint8_t *)(ev + 1);
			if (ev->body.type == in->midi_event && ev->body.size)
				to_machine(in, bytes, ev->body.size, (uint32_t)ev->time.frames);
			else if (ev->body.type == in->message && ev->body.size)
				panel_take(in, bytes, ev->body.size);
		}
	}
	const uint64_t ends = in->host_frames + frames, host = (uint64_t)(in->host_rate + 0.5);
	in->due = (size_t)(ends * in->rate / host - in->host_frames * in->rate / host);
	for (uint32_t done = 0; done < frames; )
	{
		const uint32_t part = frames - done < PULL ? frames - done : PULL;
		const size_t made = resample_read(in->rs, in->out, part);
		for (uint32_t k = 0; k < part; k++)
		{
			in->left[done + k] = k < made ? in->out[2 * k] : 0;
			in->right[done + k] = k < made ? in->out[2 * k + 1] : 0;
		}
		done += part;
	}
	in->host_frames = ends;
	if (quiet == QUIET_WANTED)
	{
		/* the machine is to be closed: down to nothing over this block, silent after it */
		for (uint32_t k = 0; k < frames; k++)
		{
			const float g = 1.0f - (float)(k + 1) / (float)frames;
			in->left[k] *= g;
			in->right[k] *= g;
		}
		atomic_store(&in->quiet, QUIET_DONE);
	}
	if (in->panel)
		panel_tell(in, true);
	if (atomic_load_explicit(&in->copy, memory_order_acquire) == COPY_WANTED)
	{
		scemu_nvram_get(in->mc->m, in->sram, in->sram_size);
		atomic_store_explicit(&in->copy, COPY_MADE, memory_order_release);
	}
	pthread_mutex_unlock(&in->mc->lock);
	pthread_mutex_unlock(&in->lock);
	return;
silent:
	if (atomic_load(&in->quiet) == QUIET_WANTED)
		atomic_store(&in->quiet, QUIET_DONE);
	if (in->panel)
		panel_tell(in, false);
	memset(in->left, 0, frames * sizeof(float));
	memset(in->right, 0, frames * sizeof(float));
}

/* ---------------------------------------------------------------- the host */

static void cleanup(LV2_Handle handle)
{
	instance_t *in = handle;
	if (in->threaded)
	{
		atomic_store(&in->stop, true);
		sem_post(&in->wake);
		pthread_join(in->thread, NULL);
	}
	if (in->mc)
		scmachine_free(in->mc);
	free(in->mc);
	free(in->sram);
	free(in->given);
	sem_destroy(&in->wake);
	pthread_mutex_destroy(&in->given_lock);
	pthread_mutex_destroy(&in->lock);
	free(in);
}

static LV2_Handle instantiate(const LV2_Descriptor *descriptor, double rate, const char *bundle, const LV2_Feature *const *features)
{
	(void)descriptor;
	(void)bundle;
	LV2_URID_Map *map = NULL;
	for (int n = 0; features && features[n]; n++)
		if (!strcmp(features[n]->URI, LV2_URID__map))
			map = features[n]->data;
	if (!map)
	{
		note("the host maps no URIs", NULL);
		return NULL;
	}
	instance_t *in = calloc(1, sizeof(*in));
	if (!in)
		return NULL;
	pthread_mutex_init(&in->lock, NULL);
	pthread_mutex_init(&in->given_lock, NULL);
	sem_init(&in->wake, 0, 0);
	in->host_rate = rate;
	in->volume = -1;
	in->midi_event = map->map(map->handle, LV2_MIDI__MidiEvent);
	in->atom_chunk = map->map(map->handle, LV2_ATOM__Chunk);
	in->atom_sequence = map->map(map->handle, LV2_ATOM__Sequence);
	in->message = map->map(map->handle, XV_PANEL_MESSAGE);
	in->state_key = map->map(map->handle, PLUGIN_URI "-state");
	in->atom_object = map->map(map->handle, LV2_ATOM__Object);
	in->atom_int = map->map(map->handle, LV2_ATOM__Int);
	in->atom_float = map->map(map->handle, LV2_ATOM__Float);
	in->atom_urid = map->map(map->handle, LV2_ATOM__URID);
	in->patch_set = map->map(map->handle, LV2_PATCH__Set);
	in->patch_get = map->map(map->handle, LV2_PATCH__Get);
	in->patch_property = map->map(map->handle, LV2_PATCH__property);
	in->patch_value = map->map(map->handle, LV2_PATCH__value);
	in->slot_param[0] = map->map(map->handle, SLOT_URI "e");
	in->slot_param[1] = map->map(map->handle, SLOT_URI "f");
	atomic_init(&in->want[0], -1);
	atomic_init(&in->want[1], -1);
	atomic_init(&in->newer, -2);
	in->told[0] = in->told[1] = -1;
	const char *dir = getenv("ROLAND_XV_DIR");
	snprintf(in->dir, sizeof(in->dir), "%s", dir && *dir ? dir : SCEMU_LV2_DATA_DIR);
	in->mc = calloc(1, sizeof(*in->mc));
	if (in->mc)
	{
		scmachine_init(in->mc, &in->settings, NULL);
		in->mc->keeps_memory = true;
		in->threaded = pthread_create(&in->thread, NULL, thread_main, in) == 0;
	}
	if (!in->threaded)
	{
		cleanup(in);
		return NULL;
	}
	return in;
}

static void connect_port(LV2_Handle handle, uint32_t port, void *data)
{
	instance_t *in = handle;
	if (port == PORT_EVENTS)
		in->events = data;
	else if (port == PORT_LEFT)
		in->left = data;
	else if (port == PORT_RIGHT)
		in->right = data;
	else if (port == PORT_NOTIFY)
		in->notify = data;
	else if (port < PORT_COUNT)
		in->control[port] = data;
}

/* ---------------------------------------------------------------- the State: the whole machine, deflated, its size before it */

static LV2_State_Status state_save(LV2_Handle handle, LV2_State_Store_Function store, LV2_State_Handle to, uint32_t flags,
                                   const LV2_Feature *const *features)
{
	(void)flags;
	(void)features;
	instance_t *in = handle;
	size_t size;
	uint8_t *state = atomic_load(&in->live) ? scmachine_state(in->mc, &size) : NULL;
	if (!state)
		return LV2_STATE_ERR_UNKNOWN;
	uLongf packed = compressBound((uLong)size);
	uint8_t *data = malloc(packed + 4);
	LV2_State_Status status = LV2_STATE_ERR_UNKNOWN;
	if (data && compress2(data + 4, &packed, state, (uLong)size, 1) == Z_OK)
	{
		for (int n = 0; n < 4; n++)
			data[n] = (uint8_t)(size >> (8 * n));
		status = store(to, in->state_key, data, packed + 4, in->atom_chunk, LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE);
	}
	free(data);
	free(state);
	return status;
}

static LV2_State_Status state_restore(LV2_Handle handle, LV2_State_Retrieve_Function retrieve, LV2_State_Handle from, uint32_t flags,
                                      const LV2_Feature *const *features)
{
	(void)flags;
	(void)features;
	instance_t *in = handle;
	size_t packed;
	uint32_t type, more;
	const uint8_t *data = retrieve(from, in->state_key, &packed, &type, &more);
	if (!data)
		return LV2_STATE_SUCCESS;          /* a preset of control ports alone */
	if (type != in->atom_chunk || packed < 5)
		return LV2_STATE_ERR_BAD_TYPE;
	uLongf size = 0;
	for (int n = 3; n >= 0; n--)
		size = size << 8 | data[n];
	if (!size || size > 256u << 20)
		return LV2_STATE_ERR_UNKNOWN;
	uint8_t *state = malloc(size);
	if (!state || uncompress(state, &size, data + 4, (uLong)(packed - 4)) != Z_OK)
	{
		free(state);
		return LV2_STATE_ERR_UNKNOWN;
	}
	pthread_mutex_lock(&in->given_lock);
	free(in->given);
	in->given = state;
	in->given_size = size;
	pthread_mutex_unlock(&in->given_lock);
	atomic_store(&in->reload, true);
	sem_post(&in->wake);
	return LV2_STATE_SUCCESS;
}

static const void *extension_data(const char *uri)
{
	static const LV2_State_Interface state = { state_save, state_restore };
	return strcmp(uri, LV2_STATE__interface) ? NULL : &state;
}

static const LV2_Descriptor plugin = { PLUGIN_URI, instantiate, connect_port, NULL, run, NULL, cleanup, extension_data };

LV2_SYMBOL_EXPORT const LV2_Descriptor *lv2_descriptor(uint32_t index)
{
	return index ? NULL : &plugin;
}
