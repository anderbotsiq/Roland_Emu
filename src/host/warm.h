/* The first chord paid for before it is heard.  What a machine does for the first time costs several times what it
 * costs after: the firmware's code for a note is translated as it runs, and memory is touched first.  On a small
 * computer that is a run of late blocks.  scemu_warm plays the machine, unheard: every voice it has, on every channel,
 * with the bender and the wheel, twice, and then lets it fall silent.  It sends nothing that changes a patch or a
 * setting, and what the notes themselves moved (the bender, the controllers) is put back. */
#ifndef HOST_WARM_H
#define HOST_WARM_H

#include "scemu/scemu.h"

void scemu_warm(scemu_t *m);

#endif
