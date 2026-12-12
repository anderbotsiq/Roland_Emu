/* scemu-test-panel: the panel's VALUE dial and VOLUME knob clicked and turned, without a ROM.
 *
 * The editor runs in its window with a machine that only writes down the keys and the turns it is asked for; the test
 * presses the mouse on the XV-3080's dial and knob and reads them back.  A click is their push (the XV's Sound List and
 * Phrase Preview), however much a finger trembles or however quickly a trackpad's tap lets go; a drag or the wheel turns
 * and pushes nothing.  On macOS the mouse is NSEvents sent to the window (mouse_mac.m), the way a click comes; elsewhere
 * it goes straight to the editor.
 *
 * Exit status: 0 every check passed, 1 some did not, 2 no window. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "editor/host.h"
#include "editor/window.h"
#include "host/files.h"

#ifdef __APPLE__
/* a mouse event in the view at x, y (points from its top left): 'd' down, 'm' dragged, 'u' up */
void test_mouse(uintptr_t view, char kind, double x, double y);
void test_view_size(uintptr_t view, double *width, double *height);
#endif

static char asked[4096];
static int failed, checks;

static void midi_send(void *user, int port, const uint8_t *bytes, size_t count) { }
static void mem_read(void *user, int space, uint32_t address, uint8_t *buffer, size_t count, int width)
{
	memset(buffer, 0, count * (size_t)(width / 8));
}
static void log_line(void *user, const char *text) { fprintf(stderr, "[editor] %s\n", text); }
static bool glass(void *user, int pitch, bool clear, uint64_t *version, uint8_t *rgba, int *width, int *height) { return false; }

static char *answer(const char *text)
{
	char *s = malloc(strlen(text) + 1);
	return s ? strcpy(s, text) : NULL;
}

static char *machine(void *user, const char *request)
{
	if (!strncmp(request, "key ", 4) || !strncmp(request, "dial ", 5) || !strncmp(request, "volume ", 7))
	{
		const size_t at = strlen(asked);
		snprintf(asked + at, sizeof(asked) - at, "%s%s", at ? ", " : "", request);
	}
	if (!strncmp(request, "volume", 6))
		return answer(request[6] ? "{\"volume\":70}" : "{\"volume\":64}");
	if (!strcmp(request, "lamps"))
		return answer("{\"lamps\":0,\"display\":true,\"marks\":false,\"power\":\"on\"}");
	if (!strcmp(request, "view"))
		return answer("{\"panel\":\"full\",\"editor\":true}");
	if (!strncmp(request, "key ", 4) || !strncmp(request, "dial ", 5))
		return answer("{\"ok\":true}");
	return NULL;
}

static double now_ms;

static void run(editor_window_t *w, double ms)
{
	for (double to = now_ms + ms; now_ms < to;)
	{
		now_ms += 10;
		editor_window_advance(w, now_ms);
		editor_window_pump(w, 0);
	}
}

static void mouse(editor_window_t *w, char kind, double x, double y)
{
#ifdef __APPLE__
	int pw, ph;
	double vw, vh;
	editor_window_size(w, &pw, &ph);
	test_view_size(editor_window_native(w), &vw, &vh);
	test_mouse(editor_window_native(w), kind, x * vw / pw, y * vh / ph);
#else
	editor_host_input(editor_window_host(w), "move", x, y, 0, 0, 0, NULL);
	if (kind != 'm')
		editor_host_input(editor_window_host(w), kind == 'd' ? "down" : "up", x, y, 0, 0, 0, NULL);
#endif
}

static void expect(const char *what, const char *want)
{
	const bool ok = !strcmp(asked, want);
	checks++;
	failed += !ok;
	printf("%s  %s: %s", ok ? "ok    " : "FAILED", what, asked[0] ? asked : "(nothing)");
	if (!ok)
		printf("  [expected: %s]", want[0] ? want : "(nothing)");
	putchar('\n');
	fflush(stdout);
}

int main(void)
{
	const editor_host_ops_t ops = { .midi_send = midi_send, .read = mem_read, .log = log_line, .glass = glass, .machine = machine };
	char config[1024], err[256] = "";
	scemu_editor_config("xv3080", NULL, 0, config, sizeof(config));
	const char *files[] = { "run/config.json", config, NULL, NULL };
	editor_window_t *w = editor_window_create(&ops, "{\"run\":\"1\"}", files, "scemu-test-panel", 964, 640, 0, NULL, err, sizeof(err));
	if (!w)
	{
		fprintf(stderr, "no window: %s\n", err);
		return 2;
	}
#ifdef __APPLE__
	editor_window_show(w);   /* elsewhere not: the desktop's own pointer would play too */
#endif
	run(w, 3000);
	int width, height;
	editor_window_size(w, &width, &height);
	/* the panel fills the width: panel/xv3080.json's places, of 482 */
	const double s = width / 482.0, vx = 252.5 * s, vy = 22.0 * s, kx = 44.0 * s, ky = 24.6 * s;
	printf("window %dx%d, VALUE at %.0f,%.0f, VOLUME at %.0f,%.0f\n", width, height, vx, vy, kx, ky);

	asked[0] = 0;
	mouse(w, 'd', vx, vy);
	mouse(w, 'u', vx, vy);
	run(w, 300);
	expect("VALUE, a tap (down and up at once)", "key value 1, key value 0");

	asked[0] = 0;
	mouse(w, 'd', vx, vy);
	run(w, 120);
	mouse(w, 'u', vx, vy);
	run(w, 300);
	expect("VALUE, a click", "key value 1, key value 0");

	asked[0] = 0;
	mouse(w, 'd', vx, vy);
	mouse(w, 'm', vx + 2, vy + 2);
	run(w, 60);
	mouse(w, 'u', vx + 3, vy + 2);
	run(w, 300);
	expect("VALUE, a click that trembles", "key value 1, key value 0");

	asked[0] = 0;
	mouse(w, 'd', vx, vy);
	mouse(w, 'm', vx, vy - 13);
	run(w, 60);
	mouse(w, 'u', vx, vy - 13);
	run(w, 300);
	expect("VALUE, a drag up", "dial 2");

	asked[0] = 0;
	mouse(w, 'd', vx, vy);
	mouse(w, 'm', vx, vy - 13);
	run(w, 60);
	mouse(w, 'm', vx, vy);
	run(w, 60);
	mouse(w, 'u', vx, vy);
	run(w, 300);
	expect("VALUE, a drag up and back", "dial 2, dial -2");

	asked[0] = 0;
	editor_host_input(editor_window_host(w), "move", vx, vy, 0, 0, 0, NULL);
	editor_host_input(editor_window_host(w), "wheel", vx, vy, 0, -1, 0, NULL);
	run(w, 300);
	checks++;
	if (strncmp(asked, "dial ", 5) || strstr(asked, "key"))
		failed++, printf("FAILED");
	else
		printf("ok    ");
	printf("  VALUE, the wheel: %s\n", asked[0] ? asked : "(nothing)");

	asked[0] = 0;
	mouse(w, 'd', kx, ky);
	mouse(w, 'u', kx, ky);
	run(w, 500);
	expect("VOLUME, a tap: the preview begins", "key preview 1");
	run(w, 2000);
	expect("VOLUME, 2.5 s after the tap", "key preview 1, key preview 0");

	asked[0] = 0;
	mouse(w, 'd', kx, ky);
	run(w, 3000);
	expect("VOLUME, held", "key preview 1");
	mouse(w, 'u', kx, ky);
	run(w, 300);
	expect("VOLUME, let go", "key preview 1, key preview 0");

	asked[0] = 0;
	mouse(w, 'd', kx, ky);
	mouse(w, 'm', kx, ky - 9);
	run(w, 600);
	mouse(w, 'u', kx, ky - 9);
	run(w, 300);
	expect("VOLUME, a drag up", "volume 70");

	editor_window_destroy(w);
	printf("%d checks, %d failed\n", checks, failed);
	return failed ? 1 : 0;
}
