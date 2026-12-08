/* The CLAP entry of clap-wrapper's clap-first build (macOS): the plugin's code is a static library (clap.c with
 * SCEMU_CLAP_FIRST), and the CLAP, the VST3 and the AU each build this file to export its entry.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */
#include <stdbool.h>
#include <clap/clap.h>

bool scemu_clap_entry_init(const char *plugin_path);
void scemu_clap_entry_deinit(void);
const void *scemu_clap_entry_get_factory(const char *id);

CLAP_EXPORT const clap_plugin_entry_t clap_entry = { CLAP_VERSION_INIT, scemu_clap_entry_init, scemu_clap_entry_deinit,
                                                     scemu_clap_entry_get_factory };
