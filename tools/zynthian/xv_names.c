/* xv-names: every patch, rhythm set and performance the XV-3080 has, with its bank select and program change, as the
 * machine's own display names them.
 *
 *   xv-names [DIR] > names.tsv      DIR as the LV2 plugin has it (src/plugin/lv2/profile.h)
 *   xv-names DIR --placa FILE       an SRX board's patches and rhythm sets alone, the board in slot E (boards.h)
 *
 * A line each: KIND (P patch, R rhythm set, F performance), the bank as the panel writes it (USER, PR-A, GM, XP-E ...),
 * its name's second line for a board, the number, MSB, LSB, program (0-127) and the name, by tabs.
 *
 * The program is selected by MIDI and the display read once it has come to rest.  The bank's letters and the number
 * are the firmware's own characters: their shapes are learnt from programs known beforehand.  A number other than the
 * one asked for is how a General MIDI 2 variation that is not there is told, which falls back to the first.  Nothing
 * is written: nvram.bin is read, for the USER bank.
 *
 * With --placa the bank is the board's number (SRX-08), the next column its title, and the number counts from 1 over the
 * board's patches, and over its rhythm sets: a board's 448 patches go over four bank selects.
 *
 * The names are the ROMs': what this prints stays on the device (docs/zynthian.md).
 *
 * SPDX-License-Identifier: BSD-3-Clause */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host/machine.h"
#include "plugin/lv2/boards.h"
#include "plugin/lv2/profile.h"

#define CONTROL_CHANNEL 15         /* a performance is selected on channel 16, the factory's setting */
enum { BANK_AT = 9, NUMBER_AT = 14, NAME_AT = 18, NAME_LENGTH = 12 };

static scemu_t *m;
static uint32_t rate;

typedef struct glyph { uint8_t bits[8]; char is; } glyph_t;
static glyph_t known[48];
static int knowns;

typedef struct shown
{
	char bank[5], name[NAME_LENGTH + 1], board[16];
	int number;                        /* -1 for one not read */
	bool rhythm, perform, there;
} shown_t;

static void run(unsigned ms)
{
	static int32_t raw[2 * 64];
	int32_t *out[SCEMU_MAX_OUTPUTS] = { raw };
	for (uint32_t n = rate / 64 * ms / 1000 + 1; n; n--)
		scemu_render(m, out, 64);
}

/* a cell of the display, as eight rows: a character of the firmware's own by its shape, one of the display's by its code */
static void cell(const scemu_lcd_t *lcd, int at, uint8_t bits[8])
{
	const uint8_t code = lcd->ddram[at];
	memset(bits, 0, 8);
	if (code < 16)
		for (int n = 0; n < 8; n++)
			bits[n] = lcd->cgram[(code & 7) * 8 + n] & 0x1f;
	else if (code != ' ')
		bits[0] = code;
}

static void learn(int at, char is)
{
	glyph_t g = { .is = is };
	cell(scemu_lcd(m), at, g.bits);
	for (int n = 0; n < knowns; n++)
		if (!memcmp(known[n].bits, g.bits, 8))
			return;
	if (knowns < (int)(sizeof(known) / sizeof(known[0])))
		known[knowns++] = g;
}

static char read_cell(int at)
{
	static const uint8_t blank[8];
	uint8_t bits[8];
	cell(scemu_lcd(m), at, bits);
	if (!memcmp(bits, blank, 8))
		return ' ';
	for (int n = 0; n < knowns; n++)
		if (!memcmp(known[n].bits, bits, 8))
			return known[n].is;
	return '?';
}

/* until the display has stood still a while, and at the least as long as a program takes to show */
static void settle(void)
{
	uint8_t before[144], after[144];
	int still = 0;
	run(120);
	for (int n = 0; n < 100 && still < 4; n++)
	{
		const scemu_lcd_t *lcd = scemu_lcd(m);
		memcpy(before, lcd->ddram, 80);
		memcpy(before + 80, lcd->cgram, 64);
		run(20);
		lcd = scemu_lcd(m);
		memcpy(after, lcd->ddram, 80);
		memcpy(after + 80, lcd->cgram, 64);
		still = memcmp(before, after, sizeof(before)) ? 0 : still + 1;
	}
}

static void trimmed(char *s)
{
	for (size_t n = strlen(s); n && s[n - 1] == ' '; n--)
		s[n - 1] = 0;
}

static shown_t look(void)
{
	shown_t s = { .number = -1 };
	const scemu_lcd_t *lcd = scemu_lcd(m);
	const uint8_t *line = lcd->ddram;
	s.rhythm = !memcmp(line, "RHYTHM", 6);
	s.perform = !memcmp(line, "PERFORM", 7);
	int n = 0;
	for (int k = 0; k < 4; k++)
	{
		const char c = read_cell(BANK_AT + k);
		if (c != ' ')
			s.bank[n++] = c;
	}
	int number = 0, digits = 0;
	for (int k = 0; k < 3; k++)
	{
		const char c = read_cell(NUMBER_AT + k);
		if (c >= '0' && c <= '9')
		{
			number = number * 10 + c - '0';
			digits++;
		}
		else if (c != ' ')
			digits = -8;
	}
	if (digits > 0)
		s.number = number;
	for (int k = 0; k < NAME_LENGTH; k++)
	{
		/* the display's ASCII, but for its yen and its arrows */
		const uint8_t c = line[NAME_AT + k];
		s.name[k] = c == 0x7e ? '>' : c == 0x7f ? '<' : c >= 0x20 && c < 0x7f ? (char)c : '?';
	}
	trimmed(s.name);
	s.there = strncmp(s.name, "<<No med", 8) && strncmp(s.name, "------", 6);
	/* a board's own name stands in brackets on the second line */
	const uint8_t *second = lcd->ddram + 40;
	if (second[6] == '[')
		for (int k = 0; k < 12 && second[7 + k] != ']'; k++)
			s.board[k] = second[7 + k] >= 0x20 && second[7 + k] < 0x7e ? (char)second[7 + k] : '?';
	trimmed(s.board);
	return s;
}

static shown_t selected(int channel, int msb, int lsb, int program)
{
	const uint8_t midi[8] = { (uint8_t)(0xb0 | channel), 0, (uint8_t)msb, 0x20, (uint8_t)lsb, (uint8_t)(0xc0 | channel), (uint8_t)program };
	scemu_midi_write(m, 0, midi, 7, 0);
	settle();
	return look();
}

static const xv_srx_t *placa;      /* --placa's board, and its count of what has been printed */
static int counted;

static void line_out(char kind, const shown_t *s, int msb, int lsb, int program)
{
	if (placa)
		printf("%c\tSRX-%02d\t%s\t%d\t%d\t%d\t%d\t%s\n", kind, placa->number, placa->title, ++counted, msb, lsb, program, s->name);
	else
		printf("%c\t%s\t%s\t%d\t%d\t%d\t%d\t%s\n", kind, s->bank, s->board, s->number, msb, lsb, program, s->name);
}

static int total;

/* the programs of one bank from 0 up, until one that is not there; how many there were */
static int bank(char kind, int channel, int msb, int lsb)
{
	int n = 0;
	for (; n < 128; n++)
	{
		shown_t s = selected(channel, msb, lsb, n);
		if (s.there && !strncmp(s.bank, "?P-", 3))
		{
			learn(BANK_AT, 'X');   /* XP-A to XP-F, the boards' sockets: the one letter not met before */
			s.bank[0] = 'X';
		}
		if (!s.there || s.rhythm != (kind == 'R') || s.perform != (kind == 'F'))
			break;
		line_out(kind, &s, msb, lsb, n);
	}
	total += n;
	return n;
}

static void banks(char kind, int channel, int msb)
{
	bank(kind, channel, msb, 0);
	for (int lsb = 64; lsb < 128 && bank(kind, channel, msb, lsb); lsb++)
		;
}

/* General MIDI 2: a program's variations by the LSB, the sets on the programs that have one */
static void general(void)
{
	for (int program = 0; program < 128; program++)
	{
		int first = -1;
		for (int lsb = 0; lsb < 128; lsb++)
		{
			const shown_t s = selected(0, 121, lsb, program);
			if (!s.there || (lsb && s.number == first))
				break;
			if (!lsb)
				first = s.number;
			line_out('P', &s, 121, lsb, program);
			total++;
		}
	}
	int first = -1;
	for (int program = 0; program < 128; program++)
	{
		const shown_t s = selected(0, 120, 0, program);
		if (!s.there || (program && s.number == first))
			continue;
		if (!program)
			first = s.number;
		line_out('R', &s, 120, 0, program);
		total++;
	}
}

static void boards(const scgui_profile_t *p)
{
	for (int kind = 0; kind < 2; kind++)
	{
		bool any = false;
		for (int n = 0; n < 4; n++)
			any |= p->board[4 * kind + n][0] != 0;
		for (int lsb = 0; any && lsb < 128; lsb++)
		{
			bank('P', 0, kind ? 93 : 89, lsb);
			bank('R', 0, kind ? 92 : 88, lsb);
		}
	}
}

/* --placa's: as many as the board has, bank select after bank select; false where one is not shown */
static bool placa_banks(char kind, int msb, int lsb, int count)
{
	counted = 0;
	for (int n = 0; n < count; n++)
	{
		const int at = lsb + n / 128, program = n % 128;
		const shown_t s = selected(0, msb, at, program);
		if (!s.there || s.rhythm != (kind == 'R'))
		{
			fprintf(stderr, "SRX-%02d: %c %d/%d %d is not shown\n", placa->number, kind, msb, at, program);
			return false;
		}
		line_out(kind, &s, msb, at, program);
		total++;
	}
	return true;
}

static void press(scemu_button_t button)
{
	scemu_button(m, button, true);
	run(60);
	scemu_button(m, button, false);
	run(500);
}

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : SCEMU_LV2_DATA_DIR;
	static xv_srx_t board;
	if (argc == 4 && !strcmp(argv[2], "--placa"))
	{
		if (!xv_srx_read(argv[3], &board))
		{
			fprintf(stderr, "%s: not an SRX board\n", argv[3]);
			return 1;
		}
		placa = &board;
	}
	else if (argc > 2)
	{
		fprintf(stderr, "usage: xv-names [DIR [--placa FILE]]\n");
		return 2;
	}
	static scgui_settings_t settings;
	static scmachine_t mc;
	char err[2048] = "", path[600];
	bool two_cores;
	scmachine_init(&mc, &settings, NULL);
	mc.keeps_memory = true;
	if (!xv_profile(dir, &mc.profile, &two_cores, err, sizeof(err)))
		fprintf(stderr, "config.ini: %s\n", err);
	if (placa)
	{
		/* the board alone, in slot E */
		for (int n = 0; n < SCGUI_BOARDS; n++)
			mc.profile.board[n][0] = 0;
		snprintf(mc.profile.board[SCEMU_SRJV80_SLOTS], sizeof(mc.profile.board[0]), "%s", placa->path);
	}
	xv_nvram_path(dir, path, sizeof(path));
	size_t size;
	uint8_t *nvram = xv_file_read(path, &size);
	mc.given.nvram = nvram;
	mc.given.nvram_size = size;
	if (!scmachine_open(&mc, false, err, sizeof(err)))
	{
		fprintf(stderr, "%s\n", err);
		return 1;
	}
	m = mc.m;
	rate = mc.rate;
	run(500);
	if (scemu_mode(m) != SCEMU_MODE_PATCH)
		press(SCEMU_BUTTON_PATCH);

	/* the ten digits and the letters, from presets 1 to 10 of bank A and the first of the others */
	for (int n = 0; n < 10; n++)
	{
		selected(0, 87, 64, n);
		learn(NUMBER_AT + 2, (char)('0' + (n + 1) % 10));
	}
	static const char pr[] = "PR-", user[] = "USER", gm[] = "GM";
	for (int n = 0; n < 6; n++)
	{
		selected(0, 87, 64 + n, 0);
		for (int k = 0; k < 3; k++)
			learn(BANK_AT + k, pr[k]);
		learn(BANK_AT + 3, (char)('A' + n));
	}
	selected(0, 87, 0, 0);
	for (int k = 0; k < 4; k++)
		learn(BANK_AT + k, user[k]);
	selected(0, 121, 0, 0);
	for (int k = 0; k < 2; k++)
		learn(BANK_AT + 2 + k, gm[k]);
	const shown_t check = selected(0, 87, 65, 41);
	if (strcmp(check.bank, "PR-B") || check.number != 42)
	{
		fprintf(stderr, "the display is not read: %s %d\n", check.bank, check.number);
		return 1;
	}

	if (placa)
	{
		const bool shown = placa_banks('P', XV_SRX_PATCHES, placa->patch_lsb, placa->patches)
		                   && placa_banks('R', XV_SRX_RHYTHMS, placa->rhythm_lsb, placa->rhythms);
		fprintf(stderr, "%d\n", total);
		scmachine_close(&mc);
		scmachine_free(&mc);
		free(nvram);
		return !shown || !total;
	}
	banks('P', 0, 87);
	general();
	banks('R', 0, 86);
	boards(&mc.profile);
	press(SCEMU_BUTTON_PERFORM);
	banks('F', CONTROL_CHANNEL, 85);
	fprintf(stderr, "%d\n", total);
	scmachine_close(&mc);
	scmachine_free(&mc);
	free(nvram);
	return total < 100;
}
