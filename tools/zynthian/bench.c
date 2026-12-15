/* How much of a core the XV-3080 takes, block by block, played as a plugin plays it: the host's blocks at the host's
 * rate, pulled through the resampler, its time taken for each.
 *
 * Usage: scemu-bench ROMDIR SONG.mid [--seconds 60] [--rate 48000] [--block 128] [--no-jit]
 *                    [--analog] [--realtime] [--skip 3] [--wav OUT.wav] [--perform] [--code] [--parallel] [--lates] [--warm]
 *                    [--board SRX.bin [--board SRX.bin]]
 *
 * --perform presses the panel's PERFORM before the song: the sixteen parts, where the machine starts in PATCH mode.
 * --parallel has it on two cores (scemu_set_parallel), and tells of the helper.  --lates lists the late blocks,
 * --warm has the machine played unheard before the song (host/warm.h).
 * --board fits an SRX board, in slot E and then F.
 * --code tells where the effect programs' code is, to tell its samples from the SH-2's in a profile.
 * --realtime leaves each block to its time, as JACK would, rather than running them end to end; --skip leaves the
 * song's first seconds, its program changes, out of the figures. */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <linux/perf_event.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include "scemu/scemu_internal.h"
#include "host/build.h"
#include "host/resample.h"
#include "host/warm.h"
#include "smf/smf.h"

typedef struct player
{
	scemu_t *m;
	smf_t song;
	size_t next;
	uint64_t frame;
	size_t due;            /* the frames the host's block is expected to take, asked of the machine at once */
	int32_t words[2 * 512];
	float out[2 * 512];
} player_t;

static double now(clockid_t clock)
{
	struct timespec t;
	clock_gettime(clock, &t);
	return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

/* this thread's counters, read together: cycles, instructions, and the last cache's misses; -1 without them */
static int counters_open(void)
{
	static const uint64_t what[3] = { PERF_COUNT_HW_CPU_CYCLES, PERF_COUNT_HW_INSTRUCTIONS, PERF_COUNT_HW_CACHE_MISSES };
	int group = -1;
	for (int n = 0; n < 3; n++)
	{
		struct perf_event_attr a = { .type = PERF_TYPE_HARDWARE, .size = sizeof(a), .config = what[n], .read_format = PERF_FORMAT_GROUP };
		const int fd = (int)syscall(SYS_perf_event_open, &a, 0, -1, group, 0);
		if (fd < 0)
			return -1;
		group = n ? group : fd;
	}
	return group;
}

static size_t render(void *user, const float **frames, size_t want)
{
	player_t *p = user;
	/* the converter asks for no number of frames: the block's, then what it is short of, a few at a time */
	if (!want)
		want = p->due ? p->due : 4;
	const size_t n = want < 512 ? want : 512;
	p->due -= n < p->due ? n : p->due;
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

static int voices(const scemu_t *m)
{
	return __builtin_popcountll(m->board.xv3080.master.run_mask) + __builtin_popcountll(m->board.xv3080.slave.run_mask);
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
	const char *wav = NULL;
	double seconds = 60, skip = 3;
	uint32_t rate = 48000;
	size_t block = 128;
	bool realtime = false, analog = false, perform = false, code = false, parallel = false, lates = false, warm = false;
	scemu_config_t config = { 0 };
	scemu_board_file_t boards[2];
	int board_count = 0;
	if (argc < 3)
		return 2;
	for (int n = 3; n < argc; n++)
	{
		if (!strcmp(argv[n], "--no-jit")) config.sh2_interpreter = true;
		else if (!strcmp(argv[n], "--analog")) analog = true;
		else if (!strcmp(argv[n], "--realtime")) realtime = true;
		else if (!strcmp(argv[n], "--perform")) perform = true;
		else if (!strcmp(argv[n], "--code")) code = true;
		else if (!strcmp(argv[n], "--parallel")) parallel = true;
		else if (!strcmp(argv[n], "--lates")) lates = true;
		else if (!strcmp(argv[n], "--warm")) warm = true;
		else if (n + 1 == argc) return 2;
		else if (!strcmp(argv[n], "--seconds")) seconds = atof(argv[++n]);
		else if (!strcmp(argv[n], "--skip")) skip = atof(argv[++n]);
		else if (!strcmp(argv[n], "--rate")) rate = (uint32_t)atoi(argv[++n]);
		else if (!strcmp(argv[n], "--block")) block = (size_t)atoi(argv[++n]);
		else if (!strcmp(argv[n], "--wav")) wav = argv[++n];
		else if (!strcmp(argv[n], "--board") && board_count < 2)
		{
			boards[board_count] = (scemu_board_file_t){ SCEMU_SLOT_SRX, board_count, argv[++n] };
			board_count++;
		}
		else return 2;
	}

	char err[1024];
	const scemu_build_t build = { .model = "xv3080", .romdir = argv[1], .config = config, .computer = -1, .factory = SCEMU_FACTORY_BLANK,
	                              .boards = boards, .board_count = board_count };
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
	if (warm)
	{
		const double began = now(CLOCK_MONOTONIC);
		scemu_warm(p.m);
		printf("  warmed in %.1f s, voices left %d\n", now(CLOCK_MONOTONIC) - began, voices(p.m));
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

	if (parallel && !scemu_set_parallel(p.m, true))
	{
		fprintf(stderr, "no helper thread here\n");
		return 1;
	}
	relay_t *relay = parallel ? p.m->board.xv3080.relay : NULL;
	relay_stats_t first = { 0 }, last = { 0 }, seen[2] = { 0 };
	struct rusage before_use = { 0 };
	const int counters = lates ? counters_open() : -1;
	uint64_t count[4] = { 0 }, was[4] = { 0 };
	double all[3] = { 0 };

	/* what it plays into is in memory before the clock runs */
	for (size_t i = 0; i < blocks * block * 2; i += 512)
		((volatile float *)audio)[i] = 0;
	for (size_t i = 0; i < blocks; i += 256)
		((volatile double *)times)[i] = 0;

	const double period = (double)block / rate;
	double cpu = 0, peak = 0, square = 0, deadline = now(CLOCK_MONOTONIC);
	size_t counted = 0, over60 = 0, over = 0;
	long voice_sum = 0;
	int voice_max = 0;
	/* the time a block takes by the voices sounding at its end, sixteen to a step */
	double step_time[9] = { 0 };
	size_t step_count[9] = { 0 };
	if (lates)
	{
		printf("  starts at %.3f\n", now(CLOCK_REALTIME));
		fflush(stdout);
	}
	for (size_t b = 0; b < blocks; b++)
	{
		if (realtime)
		{
			deadline += period;
			const struct timespec t = { (time_t)deadline, (long)((deadline - floor(deadline)) * 1e9) };
			clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
		}
		const double wall = now(CLOCK_MONOTONIC), used = now(CLOCK_THREAD_CPUTIME_ID);
		if (counters >= 0 && read(counters, was, sizeof(was)) < 0)
			return 1;
		p.due = (size_t)((uint64_t)(b + 1) * block * machine_rate / rate - (uint64_t)b * block * machine_rate / rate);
		resample_read(rs, audio + 2 * b * block, block);
		if (relay)
			relay_stats(relay, &seen[b & 1]);
		const double took = now(CLOCK_MONOTONIC) - wall, spent = now(CLOCK_THREAD_CPUTIME_ID) - used;
		if ((double)b * period < skip)
		{
			if (relay)
				relay_stats(relay, &first);
			continue;
		}
		cpu += spent;
		times[counted++] = took;
		over60 += took > 0.6 * period;
		over += took > period;
		if (counters >= 0 && read(counters, count, sizeof(count)) > 0)
			for (int k = 0; k < 3; k++)
				all[k] += (double)(count[k + 1] - was[k + 1]);
		if (lates && took > period)
		{
			struct rusage use;
			getrusage(RUSAGE_THREAD, &use);
			printf("  late at %.3f s (%.2f): %.0f us, %.0f of CPU; since the last: %ld preemptions, %ld page faults", (double)b * period,
			       now(CLOCK_REALTIME), 1e6 * took, 1e6 * spent, use.ru_nivcsw - before_use.ru_nivcsw, use.ru_minflt - before_use.ru_minflt);
			if (relay)
				printf("; in it the helper: %.0f us, %llu of the jobs left to us, %llu long waits",
				       1e6 * (seen[b & 1].seconds - seen[!(b & 1)].seconds), (unsigned long long)(seen[b & 1].own - seen[!(b & 1)].own),
				       (unsigned long long)(seen[b & 1].late - seen[!(b & 1)].late));
			printf("; %.0f MHz, %.2f M instructions (mean %.2f), %.1f k misses (mean %.1f)\n", (double)(count[1] - was[1]) / spent / 1e6,
			       (double)(count[2] - was[2]) / 1e6, all[1] / (double)counted / 1e6, (double)(count[3] - was[3]) / 1e3, all[2] / (double)counted / 1e3);
			before_use = use;
		}
		const int v = voices(p.m);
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
	printf("%s%s: machine %u Hz, host %u Hz / %zu (%.0f us a block), boot %.1f s\n", argv[2],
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
	if (relay)
	{
		relay_stats(relay, &last);
		printf("  helper: %.1f%% of a core, core %d, priority %d; jobs %llu, the audio thread ran %llu (%.2f%%); "
		       "blocks without it %llu, waits over %d us %llu, moves %llu\n", 100 * (last.seconds - first.seconds) / ((double)counted * period),
		       last.core, last.priority, (unsigned long long)(last.jobs - first.jobs), (unsigned long long)(last.own - first.own),
		       100.0 * (double)(last.own - first.own) / (double)(last.jobs - first.jobs), (unsigned long long)(last.absent - first.absent),
		       RELAY_LATE_US, (unsigned long long)(last.late - first.late), (unsigned long long)(last.moves - first.moves));
	}
	if (code)
	{
		const xp_t *chips[2] = { &p.m->board.xv3080.master, &p.m->board.xv3080.slave };
		for (int c = 0; c < 2; c++)
			for (int k = 0; k < 2; k++)
				printf("dsp %p %zu\n", chips[c]->code[k].entry, (size_t)chips[c]->code[k].size);
	}
	if (wav)
		write_wav(wav, audio, blocks * block, rate);
	/* the machine as it stands at the end, for a comparison */
	scemu_set_parallel(p.m, false);
	const size_t size = scemu_state_size(p.m);
	uint8_t *state = malloc(size);
	if (state && scemu_state_save(p.m, state, size) == size)
	{
		uint64_t hash = 0xcbf29ce484222325u;
		for (size_t i = 0; i < size; i++)
			hash = (hash ^ state[i]) * 0x100000001b3u;
		printf("  state %016llx\n", (unsigned long long)hash);
	}
	free(state);
	scemu_destroy(p.m);
	return 0;
}
