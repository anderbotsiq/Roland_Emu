#include <stddef.h>
#include <stdint.h>
#include "host/warm.h"

#define PART 64

static void play(scemu_t *m, double seconds)
{
	int32_t words[2 * PART];
	int32_t *out[SCEMU_MAX_OUTPUTS] = { words };
	for (size_t frames = (size_t)(seconds * scemu_sample_rate(m)); frames >= PART; frames -= PART)
		scemu_render(m, out, PART);
}

static void send(scemu_t *m, int status, int channel, int a, int b)
{
	const uint8_t message[3] = { (uint8_t)(status | channel), (uint8_t)a, (uint8_t)b };
	scemu_midi_write(m, 0, message, 3, 0);
}

void scemu_warm(scemu_t *m)
{
	for (int round = 0; round < 2; round++)
	{
		for (int key = 0; key < 8; key++)
		{
			for (int ch = 0; ch < 16; ch++)
				send(m, 0x90, ch, 36 + key * 7 + ch % 5, 40 + 10 * key);
			play(m, 0.06);
		}
		for (int step = 0; step < 8; step++)
		{
			for (int ch = 0; ch < 16; ch++)
			{
				send(m, 0xe0, ch, 0, step * 16);
				send(m, 0xb0, ch, 1, step * 16);
			}
			play(m, 0.06);
		}
		for (int ch = 0; ch < 16; ch++)
		{
			send(m, 0xe0, ch, 0, 64);
			send(m, 0xb0, ch, 1, 0);
			for (int key = 0; key < 8; key++)
				send(m, 0x80, ch, 36 + key * 7 + ch % 5, 64);
		}
		play(m, 0.3);
	}
	for (int ch = 0; ch < 16; ch++)
	{
		send(m, 0xb0, ch, 120, 0);                  /* all sound off, all notes off, the controllers as they were */
		send(m, 0xb0, ch, 123, 0);
		send(m, 0xb0, ch, 121, 0);
	}
	/* until the delays and the reverb have run out */
	play(m, 4);
}

static void go(scemu_t *m, scemu_mode_t mode)
{
	if (scemu_mode(m) == mode)
		return;
	const int button = mode == SCEMU_MODE_PERFORMANCE ? SCEMU_BUTTON_PERFORM : SCEMU_BUTTON_PATCH;
	scemu_button(m, button, true);
	play(m, 0.05);
	scemu_button(m, button, false);
	play(m, 0.5);
}

void scemu_warm_modes(scemu_t *m)
{
	const scemu_mode_t was = scemu_mode(m);
	const scemu_mode_t other = was == SCEMU_MODE_PERFORMANCE ? SCEMU_MODE_PATCH : SCEMU_MODE_PERFORMANCE;
	go(m, other);
	scemu_warm(m);
	go(m, was);
	scemu_warm(m);
}
