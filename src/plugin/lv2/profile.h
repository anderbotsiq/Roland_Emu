/* The XV-3080's parts as the Zynthian keeps them, the same for the plugin and for the tool that lists its patches: the
 * ROMs in DIR/xv3080, DIR/xv3080/nvram.bin, and DIR/config.ini where there is one, a profile's keys (host/conf.h:
 * program_version, board, file_ROLE ...) and "cores = 1" for one core.
 *
 * SPDX-License-Identifier: BSD-3-Clause */
#ifndef SCEMU_LV2_PROFILE_H
#define SCEMU_LV2_PROFILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "host/conf.h"

#define XV_MODEL "xv3080"
#ifndef SCEMU_LV2_DATA_DIR
#define SCEMU_LV2_DATA_DIR "/zynthian/zynthian-my-data/files/roland-xv"
#endif

/* a file whole, malloc'd, a zero after it; NULL and size 0 for none */
uint8_t *xv_file_read(const char *path, size_t *size);
void xv_nvram_path(const char *dir, char *out, size_t size);
/* p filled; false with why in err where config.ini has a line not understood (the rest is taken) */
bool xv_profile(const char *dir, scgui_profile_t *p, bool *two_cores, char *err, size_t err_size);

#endif
