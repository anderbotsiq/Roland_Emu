/* The SRX boards the Zynthian keeps for the XV-3080, in DIR/xv3080/srx (docs/zynthian.md, "Expansões"): which board
 * each file is, and the bank selects of its patches and rhythm sets, from the file itself.  Two of them at a time are in
 * the machine's slots E and F, as on the XV-3080 itself; which two is DIR/placas.conf's, and the plugin's parameters'.
 *
 * SPDX-License-Identifier: BSD-3-Clause */
#ifndef SCEMU_LV2_BOARDS_H
#define SCEMU_LV2_BOARDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define XV_SRX_MAX 32              /* files looked at, at most */
#define XV_SRX_PATCHES 93          /* the bank select MSB of the boards' patches on the XV-3080 */
#define XV_SRX_RHYTHMS 92          /* and of their rhythm sets */

typedef struct xv_srx
{
	int number;                    /* as the machine takes it (the JUNO-DS's EXP-01 to 03 renumbered): SRX-08 is 8 */
	char title[48];
	char path[600];
	/* the LSBs of the XV-3080's own banks of it: first, and how many (128 programs each); 0 for none */
	uint8_t patch_lsb, patch_banks, rhythm_lsb, rhythm_banks;
	int patches, rhythms;
} xv_srx_t;

/* one file; false for one that is not an SRX board */
bool xv_srx_read(const char *path, xv_srx_t *out);
/* DIR/xv3080/srx's boards, by number, one file for each number (the first by name); how many */
int xv_srx_scan(const char *dir, xv_srx_t *out, int max);
/* the board a bank select is of, -1 for none of these */
int xv_srx_of_bank(const xv_srx_t *boards, int count, int msb, int lsb);
void xv_slots_path(const char *dir, char *out, size_t size);

#endif
