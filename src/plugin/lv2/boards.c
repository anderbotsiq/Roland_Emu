/* SPDX-License-Identifier: BSD-3-Clause */
#define _POSIX_C_SOURCE 200809L   /* strdup */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "host/files.h"
#include "plugin/lv2/boards.h"
#include "plugin/lv2/profile.h"
#include "synthfs/synthfs.h"

/* the XV-3080's own banks of a board: its patches' and its rhythm sets' (other models' banks have other tags) */
static void banks_of(syfs_image *im, xv_srx_t *out)
{
	const size_t n = syfs_list(im, SYFS_ROOT, SYFS_REL_CHILDREN, NULL, 0);
	syfs_node *nodes = malloc((n ? n : 1) * sizeof(*nodes));
	const size_t got = nodes ? syfs_list(im, SYFS_ROOT, SYFS_REL_CHILDREN, nodes, n) : 0;
	for (size_t k = 0; k < got && k < n; k++)
	{
		syfs_info e;
		char tag[16] = "";
		int64_t select = -1;
		if (!syfs_node_info(im, nodes[k], &e) || e.type != SYFS_TYPE_BANK
		    || !syfs_get_str(im, nodes[k], SYFS_PROP_TAG, tag, sizeof(tag)) || !syfs_get_int(im, nodes[k], SYFS_PROP_BANK_SELECT, &select))
			continue;
		const size_t sounds = syfs_list(im, nodes[k], SYFS_REL_CHILDREN, NULL, 0);
		const int msb = (int)(select >> 7 & 0x7f), lsb = (int)(select & 0x7f), banks = (int)((sounds + 127) / 128);
		if (!strcmp(tag, "4:6") && msb == XV_SRX_PATCHES)
		{
			out->patch_lsb = (uint8_t)lsb;
			out->patch_banks = (uint8_t)banks;
			out->patches = (int)sounds;
		}
		else if (!strcmp(tag, "5:5") && msb == XV_SRX_RHYTHMS)
		{
			out->rhythm_lsb = (uint8_t)lsb;
			out->rhythm_banks = (uint8_t)banks;
			out->rhythms = (int)sounds;
		}
	}
	free(nodes);
}

bool xv_srx_read(const char *path, xv_srx_t *out)
{
	memset(out, 0, sizeof(*out));
	scemu_board_info_t info;
	if (!scemu_board_identify_file(path, &info) || info.kind != SCEMU_SLOT_SRX || info.reissue || !info.seen || info.seen > 127)
		return false;
	syfs_image *im = syfs_open_path(path, NULL, 0);
	if (!im)
		return false;
	out->number = (int)info.seen;
	snprintf(out->title, sizeof(out->title), "%s", info.title[0] ? info.title : info.name);
	snprintf(out->path, sizeof(out->path), "%s", path);
	banks_of(im, out);
	syfs_close(im);
	return true;
}

static int by_name(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

int xv_srx_scan(const char *dir, xv_srx_t *out, int max)
{
	char folder[560];
	snprintf(folder, sizeof(folder), "%s/" XV_MODEL "/srx", dir);
	DIR *d = opendir(folder);
	if (!d)
		return 0;
	char *names[XV_SRX_MAX];
	int named = 0;
	for (struct dirent *e; named < XV_SRX_MAX && (e = readdir(d)); )
		if (e->d_name[0] != '.')
			names[named++] = strdup(e->d_name);
	closedir(d);
	qsort(names, (size_t)named, sizeof(names[0]), by_name);
	int count = 0;
	for (int n = 0; n < named; n++)
	{
		char path[600];
		snprintf(path, sizeof(path), "%s/%s", folder, names[n]);
		xv_srx_t b;
		bool again = false;
		if (count < max && names[n] && xv_srx_read(path, &b))
		{
			for (int k = 0; k < count; k++)
				again |= out[k].number == b.number;
			if (!again)
				out[count++] = b;
		}
		free(names[n]);
	}
	/* by number, as the parameters list them */
	for (int a = 1; a < count; a++)
		for (int k = a; k > 0 && out[k - 1].number > out[k].number; k--)
		{
			const xv_srx_t t = out[k];
			out[k] = out[k - 1];
			out[k - 1] = t;
		}
	return count;
}

int xv_srx_of_bank(const xv_srx_t *boards, int count, int msb, int lsb)
{
	for (int n = 0; n < count; n++)
	{
		const xv_srx_t *b = &boards[n];
		if (msb == XV_SRX_PATCHES && b->patch_banks && lsb >= b->patch_lsb && lsb < b->patch_lsb + b->patch_banks)
			return b->number;
		if (msb == XV_SRX_RHYTHMS && b->rhythm_banks && lsb >= b->rhythm_lsb && lsb < b->rhythm_lsb + b->rhythm_banks)
			return b->number;
	}
	return -1;
}

void xv_slots_path(const char *dir, char *out, size_t size)
{
	snprintf(out, size, "%s/placas.conf", dir);
}
