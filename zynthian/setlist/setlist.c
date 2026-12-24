/* setlist.c: the keyboard's way into the sounds of the Setlist's page.
 *
 * All the sounds of a page are loaded at once, each in a chain of its own or, on the XV-3080, in a part of its own.  A
 * pad is only a list of where the keys go: (output, MIDI channel, key range, transposition), one for a plain pad, more
 * for a layer or a split.  To choose a pad is to change that list, between two notes, and nothing else, so nothing
 * that sounds is touched: a key let go is let go where it was pressed, and a pedal is lifted where it was put down,
 * whatever pad is chosen by then.
 *
 * It is a JACK client inside the Zynthian's UI (loaded by ctypes): "in" hears every keyboard, "xv" goes to the
 * XV-3080's chain and "outros" to the other chains, both by the Zynthian's own MIDI router.  The audio thread never
 * waits: a pad comes to it by one atomic word, and it answers by others.
 *
 * Some keyboards send all they play by two of their USB ports at once (the SMK-37 Pro does): the second of two such
 * notes is dropped, or each would be struck twice.  And one whose cable goes with a key down never says that it was let
 * go: as soon as a port leaves "in", everything is let go. */
#include <jack/jack.h>
#include <jack/midiport.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define OUTS 2
#define DESTS 8        /* places one pad plays */
#define RING 64        /* pads told and not yet overwritten: a finger does not choose this many in a period */
#define PLACES (OUTS * 16)
#define PEDALS 4
#define NOT_YET 0xffff /* a controller never heard */
#define TWICE 240      /* frames: the same key, as hard and not let go between, is the same stroke by another port */

typedef struct
{
	uint8_t out, channel, low, high;
	int8_t transpose;
} dest_t;

typedef struct
{
	int pad;               /* which of the page, for "Ainda soando" */
	int count;
	dest_t dest[DESTS];
} pad_t;

typedef struct
{
	int8_t pad;
	uint8_t count;         /* 0: not pressed */
	uint8_t place[DESTS], note[DESTS];
	uint8_t velocity;
	jack_nframes_t when;
} key_t_;

static const uint8_t pedal_cc[PEDALS] = { 64, 66, 67, 69 };
static const uint8_t follow_cc[2] = { 1, 11 };  /* what a new sound is told of as it is chosen, with bend and pressure */

static jack_client_t *client;
static jack_port_t *in_port, *out_port[OUTS];

static pad_t ring[RING];
static atomic_uint chosen;       /* its place in the ring */
static unsigned written;
static atomic_bool hush, open_;  /* let go of everything; hear the keyboard */

/* the audio thread's own */
static key_t_ key[16][128];
static uint8_t pressed[PLACES][128];         /* how many keys hold this note there */
static uint8_t pedal[PLACES][PEDALS];
static int8_t pedal_pad[PLACES][PEDALS];
static bool rang[PLACES];                    /* a note was played there under the pedal that is down */
static uint16_t held_on[PLACES];
static uint16_t held_by[32];                 /* keys down, by pad */
static uint16_t now[4], told[PLACES][4];     /* follow_cc, bend, pressure */
static unsigned seen;

/* its answers */
static atomic_uint sounding;     /* bit n: pad n has a key or a pedal down */
static atomic_uint busy_outs;    /* bit n: output n has */
static atomic_uint notes, lost;
static atomic_int last_note;

typedef struct { void *buffer[OUTS]; jack_nframes_t at, start; } where_t;

static void put(where_t *w, int place, uint8_t status, uint8_t a, uint8_t b, int count)
{
	const uint8_t m[3] = { (uint8_t)(status | (place & 15)), a, b };
	if (jack_midi_event_write(w->buffer[place >> 4], w->at, m, count))
		atomic_fetch_add_explicit(&lost, 1, memory_order_relaxed);
}

static bool plays(const pad_t *p, int place)
{
	for (int k = 0; k < p->count; k++)
		if (p->dest[k].out * 16 + p->dest[k].channel == place)
			return true;
	return false;
}

static void release(where_t *w, key_t_ *k, uint8_t velocity)
{
	for (int n = 0; n < k->count; n++)
	{
		const int place = k->place[n];
		uint8_t *many = &pressed[place][k->note[n]];
		if (*many && --*many == 0)
		{
			put(w, place, 0x80, k->note[n], velocity, 3);
			held_on[place]--;
		}
	}
	if (k->count && k->pad >= 0)
		held_by[k->pad & 31]--;
	k->count = 0;
}

static void press(where_t *w, const pad_t *p, key_t_ *k, uint8_t note, uint8_t velocity)
{
	const jack_nframes_t when = w->start + w->at;
	if (k->count && k->velocity == velocity && when - k->when < TWICE)
		return;
	release(w, k, 64);
	k->pad = (int8_t)p->pad;
	k->velocity = velocity;
	k->when = when;
	for (int n = 0; n < p->count; n++)
	{
		const dest_t *d = &p->dest[n];
		const int to = note + d->transpose, place = d->out * 16 + d->channel;
		if (note < d->low || note > d->high || to < 0 || to > 127)
			continue;
		if (pressed[place][to]++)
			put(w, place, 0x80, (uint8_t)to, 64, 3);   /* the same note again there, from another key */
		else
			held_on[place]++;
		put(w, place, 0x90, (uint8_t)to, velocity, 3);
		if (pedal[place][0] >= 64)
			rang[place] = true;
		k->place[k->count] = (uint8_t)place;
		k->note[k->count++] = (uint8_t)to;
	}
	if (k->count && k->pad >= 0)
		held_by[k->pad & 31]++;
	atomic_fetch_add_explicit(&notes, 1, memory_order_relaxed);
	atomic_store_explicit(&last_note, note, memory_order_relaxed);
}

static void pedal_to(where_t *w, const pad_t *p, int which, uint8_t value)
{
	for (int place = 0; place < PLACES; place++)
	{
		const bool here = plays(p, place);
		uint8_t to = value;
		if (!here)
		{
			if (!pedal[place][which])
				continue;
			if (value < 64)
				to = 0;            /* the sound left behind: once up, up for good */
		}
		if (which == 0)
		{
			if (to >= 64 && pedal[place][0] < 64)
				rang[place] = held_on[place] > 0;
			else if (to < 64)
				rang[place] = false;
		}
		if (here && value)
			pedal_pad[place][which] = (int8_t)p->pad;
		pedal[place][which] = to;
		put(w, place, 0xb0, pedal_cc[which], to, 3);
	}
}

static void follow(where_t *w, int place, int what)
{
	const uint16_t v = now[what];
	if (v == NOT_YET || told[place][what] == v)
		return;
	told[place][what] = v;
	if (what < 2)
		put(w, place, 0xb0, follow_cc[what], (uint8_t)v, 3);
	else if (what == 2)
		put(w, place, 0xe0, v & 127, (uint8_t)(v >> 7), 3);
	else
		put(w, place, 0xd0, (uint8_t)v, 0, 2);
}

/* what is played with the hands that are on the keys now goes to the pad that is chosen now */
static void to_pad(where_t *w, const pad_t *p, int what)
{
	for (int place = 0; place < PLACES; place++)
		if (plays(p, place))
			for (int k = what < 0 ? 0 : what; k < (what < 0 ? 4 : what + 1); k++)
				follow(w, place, k);
}

static void let_go(where_t *w)
{
	for (int c = 0; c < 16; c++)
		for (int n = 0; n < 128; n++)
			if (key[c][n].count)
				release(w, &key[c][n], 64);
	for (int place = 0; place < PLACES; place++)
	{
		for (int k = 0; k < PEDALS; k++)
			if (pedal[place][k])
				put(w, place, 0xb0, pedal_cc[k], pedal[place][k] = 0, 3);
		rang[place] = false;
		for (int k = 0; k < 4; k++)
			told[place][k] = NOT_YET;       /* what is there next may be another sound */
	}
}

static void hear(where_t *w, const pad_t *p, const uint8_t *m, size_t size, bool open)
{
	const uint8_t kind = m[0] & 0xf0, channel = m[0] & 15;
	if (m[0] < 0x80 || m[0] >= 0xf0 || size < (kind == 0xc0 || kind == 0xd0 ? 2u : 3u))
		return;
	key_t_ *k = &key[channel][m[1] & 127];
	switch (kind)
	{
		case 0x80:
			release(w, k, m[2]);
			break;
		case 0x90:
			if (m[2] == 0)
				release(w, k, 64);
			else if (open)
				press(w, p, k, m[1], m[2]);
			break;
		case 0xa0:
			for (int n = 0; n < k->count; n++)
				put(w, k->place[n], 0xa0, k->note[n], m[2], 3);
			break;
		case 0xb0:
			for (int n = 0; n < PEDALS; n++)
				if (m[1] == pedal_cc[n])
				{
					if (open || m[2] < 64)
						pedal_to(w, open ? p : &(pad_t){ .pad = -1 }, n, m[2]);
					return;
				}
			for (int n = 0; n < 2; n++)
				if (m[1] == follow_cc[n])
				{
					now[n] = m[2];
					if (open)
						to_pad(w, p, n);
					return;
				}
			if (m[1] == 123 || m[1] == 120)
			{
				let_go(w);
				return;
			}
			/* a bank would change the sound that is loaded; 121 to 127 are the synth's own mode */
			if (open && m[1] != 0 && m[1] != 32 && m[1] < 120)
				for (int place = 0; place < PLACES; place++)
					if (plays(p, place))
						put(w, place, 0xb0, m[1], m[2], 3);
			break;
		case 0xd0:
		case 0xe0:
			now[kind == 0xe0 ? 2 : 3] = kind == 0xe0 ? (uint16_t)(m[1] | m[2] << 7) : m[1];
			if (open)
				to_pad(w, p, kind == 0xe0 ? 2 : 3);
			break;
		default:
			break;
	}
}

static int process(jack_nframes_t frames, void *arg)
{
	(void)arg;
	where_t w = { .at = 0, .start = jack_last_frame_time(client) };
	void *in = jack_port_get_buffer(in_port, frames);
	for (int k = 0; k < OUTS; k++)
	{
		w.buffer[k] = jack_port_get_buffer(out_port[k], frames);
		jack_midi_clear_buffer(w.buffer[k]);
	}
	const unsigned c = atomic_load_explicit(&chosen, memory_order_acquire);
	const pad_t *p = &ring[c % RING];
	const bool open = atomic_load_explicit(&open_, memory_order_relaxed);
	if (atomic_exchange_explicit(&hush, false, memory_order_relaxed))
		let_go(&w);
	if (c != seen)
	{
		seen = c;
		to_pad(&w, p, -1);
	}
	jack_midi_event_t e;
	const uint32_t many = jack_midi_get_event_count(in);
	for (uint32_t k = 0; k < many; k++)
		if (!jack_midi_event_get(&e, in, k) && e.size)
		{
			w.at = e.time;
			hear(&w, p, e.buffer, e.size, open);
		}

	unsigned pads = 0, outs = 0;
	for (int k = 0; k < 32; k++)
		if (held_by[k])
			pads |= 1u << k;
	for (int place = 0; place < PLACES; place++)
	{
		if (held_on[place] || rang[place])
			outs |= 1u << (place >> 4);
		if (rang[place] && pedal_pad[place][0] >= 0)
			pads |= 1u << pedal_pad[place][0];
	}
	atomic_store_explicit(&sounding, pads, memory_order_relaxed);
	atomic_store_explicit(&busy_outs, outs, memory_order_relaxed);
	return 0;
}

/* JACK says so also where the port that was connected is no more */
static void connected(jack_port_id_t a, jack_port_id_t b, int yes, void *arg)
{
	(void)arg;
	if (!yes && (jack_port_by_id(client, a) == in_port || jack_port_by_id(client, b) == in_port))
		atomic_store(&hush, true);
}

int setlist_open(const char *name)
{
	if (client)
		return 0;
	client = jack_client_open(name, JackNoStartServer, NULL);
	if (!client)
		return -1;
	for (int k = 0; k < 4; k++)
	{
		now[k] = NOT_YET;
		for (int p = 0; p < PLACES; p++)
			told[p][k] = NOT_YET;
	}
	in_port = jack_port_register(client, "in", JACK_DEFAULT_MIDI_TYPE, JackPortIsInput, 0);
	out_port[0] = jack_port_register(client, "xv", JACK_DEFAULT_MIDI_TYPE, JackPortIsOutput, 0);
	out_port[1] = jack_port_register(client, "outros", JACK_DEFAULT_MIDI_TYPE, JackPortIsOutput, 0);
	if (!in_port || !out_port[0] || !out_port[1] || jack_set_process_callback(client, process, NULL)
	    || jack_set_port_connect_callback(client, connected, NULL) || jack_activate(client))
	{
		jack_client_close(client);
		client = NULL;
		return -1;
	}
	return 0;
}

void setlist_close(void)
{
	if (client)
		jack_client_close(client);
	client = NULL;
}

/* 0 or EEXIST: connected */
int setlist_connect(const char *from, const char *to) { return client ? jack_connect(client, from, to) : -1; }
int setlist_disconnect(const char *from, const char *to) { return client ? jack_disconnect(client, from, to) : -1; }

/* five numbers for each place: output, channel, lowest key, highest key, transposition */
void setlist_choose(int pad, int count, const int *five)
{
	pad_t *p = &ring[++written % RING];
	p->pad = pad;
	p->count = count > DESTS ? DESTS : count < 0 ? 0 : count;
	for (int k = 0; k < p->count; k++, five += 5)
		p->dest[k] = (dest_t){ (uint8_t)(five[0] & 1), (uint8_t)(five[1] & 15), (uint8_t)five[2], (uint8_t)five[3], (int8_t)five[4] };
	atomic_store_explicit(&chosen, written, memory_order_release);
}

void setlist_listen(int yes) { atomic_store(&open_, yes != 0); }
void setlist_let_go(void) { atomic_store(&hush, true); }
unsigned setlist_sounding(void) { return atomic_load(&sounding); }
unsigned setlist_busy(void) { return atomic_load(&busy_outs); }
unsigned setlist_notes(void) { return atomic_load(&notes); }
unsigned setlist_lost(void) { return atomic_load(&lost); }
int setlist_last_note(void) { return atomic_load(&last_note); }
