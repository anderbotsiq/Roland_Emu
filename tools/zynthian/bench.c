/* How much of one core a machine takes, block by block, played as a plugin plays it: the host's blocks at the host's
 * rate, pulled through the resampler, its time taken for each.
 *
 * Usage: scemu-bench ROMDIR SONG.mid [--model xv3080] [--seconds 60] [--rate 48000] [--block 128] [--no-jit]
 *                    [--analog] [--realtime] [--skip 3] [--wav OUT.wav] [--perform] [--code]
 *
 * --perform presses the panel's PERFORM before the song: the sixteen parts, where the machine starts in PATCH mode.
 * --code tells where the XV-3080's effect programs' code is, to tell its samples from the SH-2's in a profile.
 * --realtime leaves each block to its time, as JACK would, rather than running them end to end; --skip leaves the
 * song's first seconds, its program changes, out of the figures. */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "scemu/scemu_internal.h"
#include "host/build.h"
#include "host/resample.h"
#include "smf/smf.h"

typedef struct player
{
	scemu_t *m;
	smf_t song;
	size_t next;
	uint64_t frame;
	int32_t words[2 * 512];
	float out[2 * 512];
} player_t;

static double now(clockid_t clock)
{
	struct timespec t;
	clock_gettime(clock, &t);
	return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static size_t render(void *user, const float **frames, size_t want)
{
	player_t *p = user;
	const size_t n = want < 512 ? (want ? want : 1) : 512;
	while (p->next < p->song.count && p->song.events[p->next].frame < p->frame + n)
	{
		const smf_event_t *e = &p->song.events[p->next];
		const uint32_t offset = e->frame > p->frame ? (uint32_t)(e->frame - p->frame) : 0;
		if (!e->tempo_change)
		{
			uint8_t sysex[256];
			const uint8_t *bytes = e->bytes ? e->bytes : e->status;
			if (e->status[0] == 0xf0 && e->bytes && e->length <= sizeof(sysex))
			{
				sysex[0] = 0xf0;
				memcpy(sysex + 1, e->bytes, e->length - 1u);
				bytes = sysex;
			}
			if (!scemu_midi_write(p->m, 0, bytes, e->length, offset))
				break;
		}
		p->next++;
	}
	int32_t *out[SCEMU_MAX_OUTPUTS] = { p->words };
	const int32_t *in[SCEMU_MAX_INPUTS] = { NULL };
	scemu_process(p->m, in, out, n);
	for (size_t i = 0; i < 2 * n; i++)
		p->out[i] = (float)p->words[i] / 8388608.0f;
	p->frame += n;
	*frames = p->out;
	return n;
}

static int voices(const scemu_t *m, const char *model)
{
	if (!strcmp(model, "xv3080"))
		return __builtin_popcountll(m->board.xv3080.master.run_mask) + __builtin_popcountll(m->board.xv3080.slave.run_mask);
	if (!strcmp(model, "xv5080"))
		return __builtin_popcountll(m->board.xv5080.chip[0].run_mask) + __builtin_popcountll(m->board.xv5080.chip[1].run_mask);
	if (!strcmp(model, "fantom"))
		return __builtin_popcountll(m->board.fantom.chip.run_mask);
	return 0;
}

static void run(scemu_t *m, size_t frames)
{
	static int32_t words[2 * 512];
	int32_t *out[SCEMU_MAX_OUTPUTS] = { words };
	const int32_t *in[SCEMU_MAX_INPUTS] = { NULL };
	for (; frames; frames -= frames < 512 ? frames : 512)
		scemu_process(m, in, out, frames < 512 ? frames : 512);
}

static int ascending(const void *a, const void *b)
{
	const double x = *(const double *)a, y = *(const double *)b;
	return x < y ? -1 : x > y;
}

static void write_wav(const char *path, const float *data, size_t frames, uint32_t rate)
{
	FILE *f = fopen(path, "wb");
	if (!f)
		return;
	const uint32_t bytes = (uint32_t)(frames * 8);
	const uint32_t head[11] = { 0x46464952, 36 + bytes, 0x45564157, 0x20746d66, 16, 3 | 2u << 16, rate, rate * 8, 8 | 32u << 16, 0x61746164, bytes };
	fwrite(head, 4, 11, f);
	fwrite(data, 8, frames, f);
	fclose(f);
}

int main(int argc, char **argv)
{
	const char *model = "xv3080", *wav = NULL;
	double seconds = 60, skip = 3;
	uint32_t rate = 48000;
	size_t block = 128;
	bool realtime = false, analog = false, perform = false, code = false;
	scemu_config_t config = { 0 };
	if (argc < 3)
		return 2;
	for (int n = 3; n < argc; n++)
	{
		if (!strcmp(argv[n], "--no-jit")) config.sh2_interpreter = true;
		else if (!strcmp(argv[n], "--analog")) analog = true;
		else if (!strcmp(argv[n], "--realtime")) realtime = true;
		else if (!strcmp(argv[n], "--perform")) perform = true;
		else if (!strcmp(argv[n], "--code")) code = true;
		else if (n + 1 == argc) return 2;
		else if (!strcmp(argv[n], "--model")) model = argv[++n];
		else if (!strcmp(argv[n], "--seconds")) seconds = atof(argv[++n]);
		else if (!strcmp(argv[n], "--skip")) skip = atof(argv[++n]);
		else if (!strcmp(argv[n], "--rate")) rate = (uint32_t)atoi(argv[++n]);
		else if (!strcmp(argv[n], "--block")) block = (size_t)atoi(argv[++n]);
		else if (!strcmp(argv[n], "--wav")) wav = argv[++n];
		else return 2;
	}

	char err[1024];
	const scemu_build_t build = { .model = model, .romdir = argv[1], .config = config, .computer = -1, .factory = SCEMU_FACTORY_BLANK };
	scemu_built_t built;
	const double before = now(CLOCK_MONOTONIC);
	static player_t p;
	p.m = scemu_build_open(&build, &built, err, sizeof(err));
	if (!p.m || !scemu_build_start(p.m, &build, &built))
	{
		fprintf(stderr, "%s\n", p.m ? "the boot did not complete" : err);
		return 1;
	}
	const double boot = now(CLOCK_MONOTONIC) - before;
	if (analog)
		scemu_set_analog(p.m, true, 0);
	const uint32_t machine_rate = scemu_sample_rate(p.m);
	if (perform)
	{
		scemu_button(p.m, SCEMU_BUTTON_PERFORM, true);
		run(p.m, machine_rate / 4);
		scemu_button(p.m, SCEMU_BUTTON_PERFORM, false);
		run(p.m, machine_rate);
	}
	if (!smf_load(&p.song, argv[2], machine_rate))
	{
		fprintf(stderr, "%s: cannot read\n", argv[2]);
		return 1;
	}
	resample_t *rs = resample_open(machine_rate, rate, 2, render, &p);
	const size_t blocks = (size_t)(seconds * rate / (double)block);
	float *audio = calloc(blocks * block, 2 * sizeof(float));
	double *times = malloc(blocks * sizeof(double));
	if (!rs || !audio || !times)
		return 1;

	const double period = (double)block / rate;
	double cpu = 0, peak = 0, square = 0, deadline = now(CLOCK_MONOTONIC);
	size_t counted = 0, over60 = 0, over = 0;
	long voice_sum = 0;
	int voice_max = 0;
	/* the time a block takes by the voices sounding at its end, sixteen to a step */
	double step_time[9] = { 0 };
	size_t step_count[9] = { 0 };
	for (size_t b = 0; b < blocks; b++)
	{
		if (realtime)
		{
			deadline += period;
			const struct timespec t = { (time_t)deadline, (long)((deadline - floor(deadline)) * 1e9) };
			clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
		}
		const double wall = now(CLOCK_MONOTONIC), used = now(CLOCK_THREAD_CPUTIME_ID);
		resample_read(rs, audio + 2 * b * block, block);
		const double took = now(CLOCK_MONOTONIC) - wall, spent = now(CLOCK_THREAD_CPUTIME_ID) - used;
		if ((double)b * period < skip)
			continue;
		cpu += spent;
		times[counted++] = took;
		over60 += took > 0.6 * period;
		over += took > period;
		const int v = voices(p.m, model);
		voice_sum += v;
		voice_max = v > voice_max ? v : voice_max;
		step_time[v / 16] += took;
		step_count[v / 16]++;
		for (size_t i = 0; i < 2 * block; i++)
		{
			const double x = fabs((double)audio[2 * b * block + i]);
			peak = x > peak ? x : peak;
			square += x * x;
		}
	}
	if (!counted)
		return 1;
	qsort(times, counted, sizeof(double), ascending);
	const double load = cpu / ((double)counted * period);
#define AT(q) (1e6 * times[(size_t)((double)(counted - 1) * (q))])
	printf("%s %s%s: machine %u Hz, host %u Hz / %zu (%.0f us a block), boot %.1f s\n", model, argv[2],
	       config.sh2_interpreter ? " [no jit]" : "", machine_rate, rate, block, 1e6 * period, boot);
	printf("  load %.1f%% of a core, factor %.2f; voices mean %.0f max %d; level peak %.3f rms %.4f\n", 100 * load, 1 / load,
	       (double)voice_sum / (double)counted, voice_max, peak, sqrt(square / (double)(counted * 2 * block)));
	printf("  block us: median %.0f, 99%% %.0f, 99.9%% %.0f, max %.0f (%.0f%% of the period); over 60%%: %zu, late: %zu, of %zu\n",
	       AT(0.5), AT(0.99), AT(0.999), AT(1.0), 100 * times[counted - 1] / period, over60, over, counted);
	printf("  by voices:");
	for (int k = 0; k < 9; k++)
		if (step_count[k])
			printf(" %d+: %.0f%%", 16 * k, 100 * step_time[k] / (double)step_count[k] / period);
	printf("\n");
	if (code && !strcmp(model, "xv3080"))
	{
		const xp_t *chips[2] = { &p.m->board.xv3080.master, &p.m->board.xv3080.slave };
		for (int c = 0; c < 2; c++)
			for (int k = 0; k < 2; k++)
				printf("dsp %p %zu\n", chips[c]->code[k].entry, (size_t)chips[c]->code[k].size);
	}
	if (wav)
		write_wav(wav, audio, blocks * block, rate);
	return 0;
}
