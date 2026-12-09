/* macOS: the plugin's log file, and what its view looks like inside the host's window */
#ifndef SCEMU_EDITOR_MAC_VIEW_H
#define SCEMU_EDITOR_MAC_VIEW_H
#ifdef __APPLE__
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* a line, with the time and the process's id before it, to ~/Library/Logs/SoundCarcass/plugin.log (the folder made
 * where it is missing); off with SCEMU_PLUGIN_LOG=0 */
void scemu_mac_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* the magenta test asked for: SCEMU_GUI_DEBUG=1, or ~/Library/Logs/SoundCarcass/debug-gui there */
bool scemu_mac_gui_debug(void);
/* a native view (an NSView) in words: its frame and bounds in points, its first subview's, its superview's and its
 * window's, the window's backing scale, what is hidden and what is layer-backed */
void scemu_mac_view_describe(uintptr_t view, char *out, size_t size);
/* a view moved into another parent view: false where it is not a view or the parent is none */
bool scemu_mac_view_reparent(uintptr_t view, uintptr_t parent);
/* how the plugin's GL view reaches the screen (0 classic, 1 layer, 2 blit): SCEMU_GUI_MODE, else the file
 * ~/Library/Logs/SoundCarcass/gui-mode, else a layer where a view above \p parent wants one and classic where none
 * does; why, in words */
int scemu_mac_gui_mode(uintptr_t parent, char *why, size_t size);
/* a native view hidden or shown in its parent */
void scemu_mac_view_hide(uintptr_t view, bool hidden);

#ifdef __cplusplus
}
#endif
#endif
#endif
