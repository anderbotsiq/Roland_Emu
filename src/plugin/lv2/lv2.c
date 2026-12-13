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
#include <lv2/state/state.h>
#include <lv2/urid/urid.h>
#include "host/machine.h"
#include "host/resample.h"
#include "host/volume.h"
#include "host/warm.h"

#define PLUGIN_URI "https://github.com/anderbotsiq/roland-emu#xv3080"
#define MODEL "xv3080"
#ifndef SCEMU_LV2_DATA_DIR
#define SCEMU_LV2_DATA_DIR "/zynthian/zynthian-my-data/files/roland-xv"
#endif
#define PULL 512                   /* the most machine frames at a time */
#define SHORT_PULL 4               /* and where the converter is short of a few */
#define KEEP_SECONDS 2             /* between two looks at the SRAM */
#define KEEP_LOOKS 15              /* looks it may go on changing before it is written all the same */
#define KEEP_APART 60              /* seconds between two writes: the machine notes each patch it is put on there, and
                                    * the file is on an SD card.  What is newer is written as the plugin ends */

/* as xv3080.ttl numbers them */
enum { PORT_EVENTS, PORT_LEFT, PORT_RIGHT, PORT_MODE, PORT_ANALOG, PORT_VOLUME, PORT_COUNT };

enum { COPY_NONE, COPY_WANTED, COPY_MADE };

typedef struct instance
{
	/* the host's */
	const float *control[PORT_COUNT];
	const LV2_Atom_Sequence *events;
	float *left, *right;
	double host_rate;
	LV2_URID midi_event, atom_chunk, state_key;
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
	scemu_button_t pressed;
	uint64_t release_at;               /* the machine frame the mode's button is let go at, 0 for none down */

	/* the thread's */
	pthread_t thread;
	bool threaded;
	sem_t wake;
	_Atomic bool stop, reload;
	pthread_mutex_t given_lock;
	uint8_t *given;                    /* a state to take at the reload, malloc'd */
	size_t given_size;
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

static void nvram_path(const instance_t *in, char *out, size_t size)
{
	snprintf(out, size, "%s/" MODEL "/nvram.bin", in->dir);
}

static uint8_t *file_read(const char *path, size_t *size)
{
	*size = 0;
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	uint8_t *data = NULL;
	if (fseek(f, 0, SEEK_END) == 0)
	{
		const long n = ftell(f);
		rewind(f);
		data = n > 0 ? malloc((size_t)n + 1) : NULL;
		if (data && fread(data, 1, (size_t)n, f) == (size_t)n)
		{
			data[n] = 0;
			*size = (size_t)n;
		}
		else
		{
			free(data);
			data = NULL;
		}
	}
	fclose(f);
	return data;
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
	nvram_path(in, path, sizeof(path));
	if (file_keep(path, in->sram, in->sram_size))
		in->saved = s;
	else
		note("cannot write", path);
}

/* ---------------------------------------------------------------- the machine */

/* config.ini beside the models' folders, if there is one: a profile's keys (host/conf.h: program_version, board,
 * file_ROLE, sh2_interpreter ...) and "cores = 1" for one core */
static void profile_make(instance_t *in, scgui_profile_t *p)
{
	char path[600], ini[600], err[2048] = "";
	snprintf(path, sizeof(path), "%s/" MODEL ".conf", in->dir);
	snprintf(ini, sizeof(ini), "%s/config.ini", in->dir);
	size_t size;
	char *given = (char *)file_read(ini, &size), *rest = given;
	char *text = malloc(size + 64);
	in->two_cores = true;
	if (text)
	{
		size_t n = (size_t)sprintf(text, "model = " MODEL "\nfix_timer_relink = yes\n");
		for (char *line; rest && (line = strsep(&rest, "\r\n")) != NULL; )
		{
			int cores;
			if (sscanf(line, " cores = %d", &cores) == 1)
				in->two_cores = cores > 1;
			else if (line[strspn(line, " \t")] != '[' && strncmp(line + strspn(line, " \t"), "model", 5))
				n += (size_t)sprintf(text + n, "%s\n", line);
		}
		scgui_profile_parse(p, path, text, err, sizeof(err));
		if (err[0])
			note(ini, err);
	}
	free(text);
	free(given);
	if (!p->rom[0] && !p->roms[0])
		snprintf(p->rom, sizeof(p->rom), "%s/" MODEL, in->dir);
}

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
	profile_make(in, &mc->profile);
	pthread_mutex_lock(&in->given_lock);
	uint8_t *state = in->given;
	const size_t state_size = in->given_size;
	in->given = NULL;
	pthread_mutex_unlock(&in->given_lock);
	nvram_path(in, path, sizeof(path));
	size_t size;
	uint8_t *nvram = file_read(path, &size);
	memset(&mc->given, 0, sizeof(mc->given));
	mc->given.state = state;
	mc->given.state_size = state_size;
	mc->given.nvram = nvram;
	mc->given.nvram_size = size;
	const bool opened = scmachine_open(mc, false, err, sizeof(err));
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
	in->mode = in->analog = -1;
	in->release_at = 0;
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

static void *thread_main(void *user)
{
	instance_t *in = user;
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
		else if (!woken && atomic_load(&in->live))
			sram_look(in);
	}
	machine_close(in);
	return NULL;
}

/* ---------------------------------------------------------------- the sound */

static void to_machine(instance_t *in, const uint8_t *bytes, size_t count, uint32_t time)
{
	uint8_t channel[3];
	/* the patch mode hears one channel, the first; whichever the chain plays on is brought to it */
	if (bytes[0] < 0xf0 && count <= 3 && in->mode == 0)
	{
		memcpy(channel, bytes, count);
		channel[0] &= 0xf0;
		bytes = channel;
	}
	const double at = (double)(in->host_frames + time) * in->rate / in->host_rate - (double)in->machine_frames;
	scemu_midi_write(in->mc->m, 0, bytes, count, at <= 0 ? 0 : (uint32_t)(at + 0.5));
	scmachine_queue_put(&in->mc->heard[0], bytes, count);
}

static int port_step(const instance_t *in, int port, int otherwise)
{
	return in->control[port] ? (int)(*in->control[port] + 0.5f) : otherwise;
}

static void take_controls(instance_t *in)
{
	scemu_t *m = in->mc->m;
	const float volume = in->control[PORT_VOLUME] ? *in->control[PORT_VOLUME] : SCEMU_VOLUME_UNITY;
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
	}
	const int mode = port_step(in, PORT_MODE, 0) != 0;
	if (mode != in->mode && !in->release_at)
	{
		/* the panel's own button, down for a twentieth of a second, unless the machine is there already */
		in->mode = mode;
		if (scemu_mode(m) != (mode ? SCEMU_MODE_PERFORMANCE : SCEMU_MODE_PATCH))
		{
			in->pressed = mode ? SCEMU_BUTTON_PERFORM : SCEMU_BUTTON_PATCH;
			scemu_button(m, in->pressed, true);
			in->release_at = in->machine_frames + in->rate / 20;
		}
	}
}

static void run(LV2_Handle handle, uint32_t frames)
{
	instance_t *in = handle;
	if (!in->left || !in->right)
		return;
	if (!atomic_load(&in->live) || pthread_mutex_trylock(&in->lock) != 0)
		goto silent;
	if (!in->rs || pthread_mutex_trylock(&in->mc->lock) != 0)
	{
		pthread_mutex_unlock(&in->lock);
		goto silent;
	}
	take_controls(in);
	if (in->events)
		LV2_ATOM_SEQUENCE_FOREACH(in->events, ev)
			if (ev->body.type == in->midi_event && ev->body.size)
				to_machine(in, (const uint8_t *)(ev + 1), ev->body.size, (uint32_t)ev->time.frames);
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
	if (atomic_load_explicit(&in->copy, memory_order_acquire) == COPY_WANTED)
	{
		scemu_nvram_get(in->mc->m, in->sram, in->sram_size);
		atomic_store_explicit(&in->copy, COPY_MADE, memory_order_release);
	}
	pthread_mutex_unlock(&in->mc->lock);
	pthread_mutex_unlock(&in->lock);
	return;
silent:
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
	in->state_key = map->map(map->handle, PLUGIN_URI "-state");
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
