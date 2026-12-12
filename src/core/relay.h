/* A second thread for a machine's frames: the host's audio thread posts it a job at a time and goes on, and waits for
 * it where it needs what the job made.
 *
 * The jobs are a few microseconds each, so between them the helper spins; it sleeps outside relay_begin and relay_end,
 * which bracket a block.  It takes the scheduling policy of the thread that posts to it, one priority below it, and is
 * kept off the core that thread is on.
 *
 * Nothing the poster calls allocates, locks or does I/O, and a slow helper never holds a block up for good.  A job the
 * helper has not taken when it is waited for (it is still waking up, or has no core to run on) is run by the poster
 * itself, at the price of the time saved.  One it has taken cannot be given up half done: the poster spins for it,
 * and after RELAY_LATE_US, where something keeps the helper from its core, sleeps a little at a time, which leaves
 * even the poster's own core to it.
 *
 * One job stands at a time.  Only Linux has one; elsewhere relay_open gives NULL. */
#ifndef CORE_RELAY_H
#define CORE_RELAY_H

#include <stdbool.h>
#include <stdint.h>

#define RELAY_LATE_US 50

typedef struct relay relay_t;

/* counted since relay_open */
typedef struct relay_stats
{
	uint64_t blocks;
	uint64_t jobs;
	uint64_t own;          /* jobs the poster ran itself */
	uint64_t absent;       /* blocks the helper took no job of */
	uint64_t late;         /* waits of more than RELAY_LATE_US: the helper kept from its core */
	uint64_t moves;        /* times the poster was found on another core, and the helper kept off it */
	int core;              /* the core it began its last block on */
	int priority;          /* its real-time priority as the system has it, 0 for none */
	double seconds;        /* its CPU time, the spinning with it */
} relay_stats_t;

relay_t *relay_open(void (*run)(void *user, int job), void *user);
void relay_close(relay_t *r);

void relay_begin(relay_t *r);
void relay_post(relay_t *r, int job);
void relay_wait(relay_t *r);       /* for the job posted last; at once where it has been waited for */
void relay_end(relay_t *r);        /* with no job standing */

/* from the posting thread, between blocks */
void relay_stats(const relay_t *r, relay_stats_t *stats);

#endif
