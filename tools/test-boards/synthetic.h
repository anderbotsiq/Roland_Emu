#ifndef TEST_BOARDS_SYNTHETIC_H
#define TEST_BOARDS_SYNTHETIC_H

/* An SRX board's image made here, nothing of Roland's in it (scemu-test-boards, scemu-test-default) */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "periph/wave_rom.h"

#define BLOCK 0x40000u

static void put16(uint8_t *p, unsigned v)
{
	p[0] = (uint8_t)(v >> 8);
	p[1] = (uint8_t)v;
}

/* the wiring written out apart from the emulator's (thirdparty/synthfs/docs/formats.md) */
static size_t address_of(size_t i)
{
	static const uint8_t lines[18] = { 0, 4, 2, 3, 1, 13, 7, 12, 5, 10, 16, 9, 6, 8, 14, 17, 11, 15 };
	size_t a = i & ~(size_t)(BLOCK - 1);
	for (int k = 0; k < 18; k++)
		a |= (i >> k & 1) << lines[k];
	return a;
}

static uint8_t stored(uint8_t plain)
{
	static const uint8_t lines[8] = { 2, 0, 4, 5, 7, 6, 3, 1 };
	uint8_t v = 0;
	for (int b = 0; b < 8; b++)
		v |= (uint8_t)((plain >> b & 1) << lines[b]);
	return v;
}

/* an SRX board as dumped: its number, a wave table and its XV-3080 patches' bank select at `table` */
static uint8_t *board(unsigned number, unsigned msb, unsigned lsb, unsigned type, uint32_t table)
{
	uint8_t *plain = calloc(1, WAVE_SRX_SIZE), *dump = malloc(WAVE_SRX_SIZE);
	if (!plain || !dump)
		exit(2);
	memcpy(plain + 0x20, "Synthetic board ", 16);
	memcpy(plain + 0x3a, "Synth", 5);
	put16(plain + 0x40, number);
	put16(plain + 0x42, 2);
	put16(plain + 0x80, 2);
	put16(plain + 0x82, 3);
	put16(plain + 0x84, 0x10);
	put16(plain + 0x90, 4);
	put16(plain + 0x92, type);
	put16(plain + 0x94, table >> 16);
	put16(plain + 0x96, table & 0xffff);
	if (table + 16 <= WAVE_SRX_SIZE)
	{
		plain[table + 12] = (uint8_t)msb;
		plain[table + 13] = (uint8_t)lsb;
	}
	for (size_t i = 0; i < WAVE_SRX_SIZE; i++)
		dump[address_of(i)] = stored(plain[i]);
	memset(dump, 0, 32);
	memcpy(dump, "Roland SRX", 10);
	free(plain);
	return dump;
}

#endif
