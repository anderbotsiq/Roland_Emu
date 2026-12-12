/* The JUNO-DS's renumbered expansions (wave_srx_renumbered, periph/wave_rom.h) tried on images made here: a header, a
 * directory and a bank table of zeroes, nothing of Roland's.  Each machine that takes SRX boards must see 7, 8 and 9
 * for 17, 18 and 19, and every other board as it is; the dump and the file must stay as they were.
 *
 * Usage: scemu-test-boards TEMP_FILE (written, then removed); exit 0 when all is well. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "periph/wave_rom.h"
#include "board/xv3080.h"
#include "board/xv5080.h"
#include "board/fantom.h"
#include "host/files.h"

#define BLOCK 0x40000u
#define TABLE 0x1c0100u          /* the bank's table, in a later block than the header */

static int failed, checked;

static void check(bool ok, const char *board, const char *what)
{
	checked++;
	if (!ok)
	{
		failed++;
		fprintf(stderr, "FAILED: %s: %s\n", board, what);
	}
}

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

/* the board's number as the firmware reads it off a 16-bit space */
static unsigned number_in(const space_t *space, uint32_t first)
{
	uint8_t b[2] = { 0, 0 };
	space_peek(space, first + 0x40 / 2, b, 1, 16);
	return (unsigned)b[0] << 8 | b[1];
}

static void try_machines(const char *name, const uint8_t *dump, unsigned want)
{
	uint8_t *plain = malloc(WAVE_SRX_SIZE), *out = malloc(WAVE_SRX_SIZE);
	xv3080_t *x3 = calloc(1, sizeof(*x3));
	xv5080_t *x5 = calloc(1, sizeof(*x5));
	fantom_t *fa = calloc(1, sizeof(*fa));
	if (!plain || !out || !x3 || !x5 || !fa || !(x3->wave = calloc(1, XV3080_WAVE_SPACE_SIZE)))
		exit(2);
	wave_descramble(plain, dump, WAVE_SRX_SIZE, WAVE_WIRING_SRX);
	const unsigned own = (unsigned)plain[0x40] << 8 | plain[0x41];
	check(wave_descramble_srx(out, dump, WAVE_SRX_SIZE) == (want != own), name, "renumbered or not");
	check(((unsigned)out[0x40] << 8 | out[0x41]) == want, name, "the number");
	out[0x40] = plain[0x40];
	out[0x41] = plain[0x41];
	check(!memcmp(out, plain, WAVE_SRX_SIZE), name, "nothing but the number changed");

	space_init(&x3->wave_space, 8, space_pulled_up, x3);
	check(!xv3080_set_board(x3, SCEMU_SLOT_SRX, 0, dump, WAVE_SRX_SIZE), name, "XV-3080 takes it");
	check(((unsigned)x3->wave[XV3080_SRX_BASE + 0x40] << 8 | x3->wave[XV3080_SRX_BASE + 0x41]) == want, name, "XV-3080's number");
	const uint64_t plain_id = wave_hash_add(WAVE_ID_SEED, dump, WAVE_SRX_SIZE);
	check((x3->board_id[SCEMU_SRJV80_SLOTS] != plain_id) == (want != own), name, "a saved state's board is another only when renumbered");

	space_init(&x5->wave, 16, space_pulled_up, x5);
	check(!xv5080_set_board(x5, SCEMU_SLOT_SRX, 0, dump, WAVE_SRX_SIZE), name, "XV-5080 takes it");
	check(x5->srx[0].image && number_in(&x5->wave, x5->srx[0].first) == want, name, "XV-5080's number");
	xv5080_set_board(x5, SCEMU_SLOT_SRX, 0, NULL, 0);

	space_init(&fa->wave, 16, space_pulled_up, fa);
	check(!fantom_set_board(fa, SCEMU_SLOT_SRX, 0, dump, WAVE_SRX_SIZE), name, "Fantom takes it");
	check(fa->srx[0].image && number_in(&fa->wave, fa->srx[0].first) == want, name, "Fantom's number");
	fantom_set_board(fa, SCEMU_SLOT_SRX, 0, NULL, 0);
	free(x3->wave);
	free(x3);
	free(x5);
	free(fa);
	free(out);
	free(plain);
}

static void try_file(const char *name, const char *path, const uint8_t *dump, unsigned own, unsigned want)
{
	FILE *f = fopen(path, "wb");
	if (!f || fwrite(dump, 1, WAVE_SRX_SIZE, f) != WAVE_SRX_SIZE || fclose(f))
		exit(2);
	scemu_board_info_t info;
	char card[16], label[16];
	snprintf(card, sizeof(card), "srx%02u", want);
	snprintf(label, sizeof(label), "SRX-%02u", want);
	check(scemu_board_identify_file(path, &info), name, "known as a board");
	check(info.kind == SCEMU_SLOT_SRX && info.number == own && info.seen == want, name, "its own number and the one seen");
	check(!strcmp(info.card, card), name, "its set's name");
	check(want > 12 ? !info.label[0] : !strcmp(info.label, label), name, "its label");
	size_t size;
	uint8_t *after = scemu_file_load(path, &size);
	check(after && size == WAVE_SRX_SIZE && !memcmp(after, dump, size), name, "the file is untouched");
	free(after);
	remove(path);
}

int main(int argc, char **argv)
{
	static const struct
	{
		const char *name;
		unsigned number, msb, lsb, type;
		uint32_t table;
		unsigned want;
	} BOARDS[] = {
		{ "17 with SRX-07's bank", 17, 93, 11, 6, TABLE, 7 },
		{ "18 with SRX-08's bank", 18, 93, 15, 6, TABLE, 8 },
		{ "19 with SRX-09's bank", 19, 93, 19, 6, TABLE, 9 },
		{ "18 with another bank", 18, 93, 40, 6, TABLE, 18 },
		{ "17 with SRX-08's bank", 17, 93, 15, 6, TABLE, 17 },
		{ "18 without XV-3080 patches", 18, 93, 15, 7, TABLE, 18 },
		{ "18 with its table past the end", 18, 93, 15, 6, 0x7fffff00u, 18 },
		{ "8, the board as sold", 8, 93, 15, 6, TABLE, 8 },
		{ "16", 16, 93, 15, 6, TABLE, 16 },
		{ "20", 20, 93, 19, 6, TABLE, 20 },
	};
	if (argc != 2)
		return fprintf(stderr, "usage: %s TEMP_FILE\n", argv[0]), 2;
	for (size_t n = 0; n < sizeof(BOARDS) / sizeof(BOARDS[0]); n++)
	{
		uint8_t *dump = board(BOARDS[n].number, BOARDS[n].msb, BOARDS[n].lsb, BOARDS[n].type, BOARDS[n].table);
		const uint64_t before = wave_hash_add(WAVE_ID_SEED, dump, WAVE_SRX_SIZE);
		try_machines(BOARDS[n].name, dump, BOARDS[n].want);
		check(wave_hash_add(WAVE_ID_SEED, dump, WAVE_SRX_SIZE) == before, BOARDS[n].name, "the dump is untouched");
		try_file(BOARDS[n].name, argv[1], dump, BOARDS[n].number, BOARDS[n].want);
		free(dump);
	}
	printf("boards: %d checks, %d failed\n", checked, failed);
	return failed ? 1 : 0;
}
