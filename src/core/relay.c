#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include <stddef.h>
#include <string.h>
#include "core/relay.h"

#if defined(__linux__)

#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define SPINS_BETWEEN_LOOKS 256
#define BLOCKS_BETWEEN_LOOKS 1024
#define NAP_NS 20000

struct relay
{
	void (*run)(void *user, int job);
	void *user;
	pthread_t thread;
	sem_t wake;
	cpu_set_t allowed;                 /* the process's cores */

	/* the poster's */
	uint32_t last;                     /* the job posted last, counted */
	uint32_t before;                   /* the last of the block before */
	uint32_t own_before;
	pthread_t poster;
	int avoided;                       /* the core the helper is kept off, the poster's */
	int job;                           /* the standing job, read once it is taken */
	relay_stats_t stats;

	_Alignas(64) _Atomic uint32_t posted;
	_Alignas(64) _Atomic uint32_t taken;
	_Alignas(64) _Atomic uint32_t done;
	_Alignas(64) _Atomic bool active;
	_Atomic bool stop;
	_Atomic int schedule;              /* the policy and priority it is to take: policy << 8 | priority */
	_Atomic int core;                  /* the core it last began a block on */
};

static inline void relax(void)
{
#if defined(__aarch64__)
	__asm__ volatile("yield");
#elif defined(__x86_64__) || defined(__i386__)
	__builtin_ia32_pause();
#endif
}

/* the other thread may have translated code since, which this core must fetch anew */
static inline void fetch_anew(void)
{
#if defined(__aarch64__)
	__asm__ volatile("isb" ::: "memory");
#endif
}

static int64_t now_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static bool take(relay_t *r, uint32_t job)
{
	uint32_t before = job - 1;
	return atomic_compare_exchange_strong_explicit(&r->taken, &before, job, memory_order_acq_rel, memory_order_acquire);
}

/* ---------------------------------------------------------------- the helper */

static void *helper(void *user)
{
	relay_t *r = user;
	int schedule = -1;
	for (;;)
	{
		while (sem_wait(&r->wake) != 0)
			;
		if (atomic_load(&r->stop))
			return NULL;
		const int wanted = atomic_load(&r->schedule);
		if (wanted != schedule)
		{
			const struct sched_param param = { .sched_priority = wanted & 0xff };
			pthread_setschedparam(pthread_self(), wanted >> 8, &param);
			schedule = wanted;
		}
		atomic_store_explicit(&r->core, sched_getcpu(), memory_order_relaxed);
		unsigned spins = 0;
		while (atomic_load_explicit(&r->active, memory_order_acquire))
		{
			const uint32_t job = atomic_load_explicit(&r->posted, memory_order_acquire);
			if (atomic_load_explicit(&r->taken, memory_order_relaxed) == job || !take(r, job))
			{
				/* a poster that lost its core leaves this one to others now and then */
				if (++spins % (SPINS_BETWEEN_LOOKS * 256) == 0)
					sched_yield();
				relax();
				continue;
			}
			fetch_anew();
			r->run(r->user, r->job);
			atomic_store_explicit(&r->done, job, memory_order_release);
			spins = 0;
		}
	}
}

/* ---------------------------------------------------------------- its core */

/* Any core it may have but the poster's, and but core 0, where the interrupts go, while two others are left.  Not a
 * single one: a thread above the poster's priority may push the poster onto the helper's core in the middle of a block,
 * and the helper, below it, must have somewhere to go. */
static void keep_off(relay_t *r, int core)
{
	cpu_set_t set = r->allowed;
	CPU_CLR(core, &set);
	if (CPU_COUNT(&set) > 2)
		CPU_CLR(0, &set);
	if (CPU_COUNT(&set))
		pthread_setaffinity_np(r->thread, sizeof(set), &set);
	r->avoided = core;
}

/* ---------------------------------------------------------------- the poster's side */

relay_t *relay_open(void (*run)(void *user, int job), void *user)
{
	relay_t *r = aligned_alloc(64, (sizeof(relay_t) + 63) & ~(size_t)63);
	if (!r)
		return NULL;
	memset(r, 0, sizeof(*r));
	r->run = run;
	r->user = user;
	atomic_store(&r->core, -1);
	/* on a single core there is nothing to gain */
	if (sched_getaffinity(getpid(), sizeof(r->allowed), &r->allowed) != 0 || CPU_COUNT(&r->allowed) < 2 || sem_init(&r->wake, 0, 0) != 0)
	{
		free(r);
		return NULL;
	}
	/* the host's signals are the host's threads' */
	sigset_t all, old;
	sigfillset(&all);
	pthread_sigmask(SIG_SETMASK, &all, &old);
	const int failed = pthread_create(&r->thread, NULL, helper, r);
	pthread_sigmask(SIG_SETMASK, &old, NULL);
	if (failed)
	{
		sem_destroy(&r->wake);
		free(r);
		return NULL;
	}
	pthread_setname_np(r->thread, "scemu-relay");
	keep_off(r, sched_getcpu());
	return r;
}

void relay_close(relay_t *r)
{
	if (!r)
		return;
	atomic_store(&r->stop, true);
	atomic_store(&r->active, false);
	sem_post(&r->wake);
	pthread_join(r->thread, NULL);
	sem_destroy(&r->wake);
	free(r);
}

void relay_begin(relay_t *r)
{
	const pthread_t self = pthread_self();
	if (r->stats.blocks++ % BLOCKS_BETWEEN_LOOKS == 0 || !pthread_equal(self, r->poster))
	{
		int policy;
		struct sched_param param;
		r->poster = self;
		if (pthread_getschedparam(self, &policy, &param) == 0)
			atomic_store(&r->schedule, policy << 8 | (param.sched_priority > 1 ? param.sched_priority - 1 : param.sched_priority));
	}
	/* below the poster on the poster's core it would never run: it is told of a move as it sleeps, a system call of a
	 * few microseconds */
	const int here = sched_getcpu();
	if (here != r->avoided)
	{
		keep_off(r, here);
		r->stats.moves++;
	}
	r->before = r->last;
	r->own_before = (uint32_t)r->stats.own;
	atomic_store_explicit(&r->active, true, memory_order_release);
	sem_post(&r->wake);
}

void relay_post(relay_t *r, int job)
{
	r->job = job;
	r->stats.jobs++;
	atomic_store_explicit(&r->posted, ++r->last, memory_order_release);
}

static __attribute__((noinline)) void wait_late(relay_t *r, uint32_t job)
{
	r->stats.late++;
	const struct timespec nap = { 0, NAP_NS };
	while (atomic_load_explicit(&r->done, memory_order_acquire) != job)
		nanosleep(&nap, NULL);
}

void relay_wait(relay_t *r)
{
	const uint32_t job = r->last;
	if (atomic_load_explicit(&r->done, memory_order_acquire) == job)
		return;
	if (take(r, job))
	{
		r->stats.own++;
		fetch_anew();
		r->run(r->user, r->job);
		atomic_store_explicit(&r->done, job, memory_order_release);
		return;
	}
	int64_t since = 0;
	for (unsigned spins = 1; atomic_load_explicit(&r->done, memory_order_acquire) != job; spins++)
	{
		relax();
		if (spins % SPINS_BETWEEN_LOOKS)
			continue;
		const int64_t now = now_us();
		if (!since)
			since = now;
		else if (now - since > RELAY_LATE_US)
		{
			wait_late(r, job);
			break;
		}
	}
	fetch_anew();
}

void relay_end(relay_t *r)
{
	atomic_store_explicit(&r->active, false, memory_order_release);
	if (r->last != r->before && r->last - r->before == (uint32_t)r->stats.own - r->own_before)
		r->stats.absent++;
}

void relay_stats(const relay_t *r, relay_stats_t *stats)
{
	*stats = r->stats;
	stats->core = atomic_load(&r->core);
	int policy;
	struct sched_param param;
	if (pthread_getschedparam(r->thread, &policy, &param) == 0)
		stats->priority = param.sched_priority;
	clockid_t clock;
	struct timespec t;
	if (pthread_getcpuclockid(r->thread, &clock) == 0 && clock_gettime(clock, &t) == 0)
		stats->seconds = (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

#else

relay_t *relay_open(void (*run)(void *user, int job), void *user)
{
	(void)run;
	(void)user;
	return NULL;
}

void relay_close(relay_t *r) { (void)r; }
void relay_begin(relay_t *r) { (void)r; }
void relay_post(relay_t *r, int job) { (void)r; (void)job; }
void relay_wait(relay_t *r) { (void)r; }
void relay_end(relay_t *r) { (void)r; }
void relay_stats(const relay_t *r, relay_stats_t *stats) { (void)r; memset(stats, 0, sizeof(*stats)); }

#endif
