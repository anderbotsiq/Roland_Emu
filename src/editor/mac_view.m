/* macOS: the plugin's log file, and what its view looks like inside the host's window (see mac_view.h) */
#import <Cocoa/Cocoa.h>
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "editor/mac_view.h"

static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;

/* ~/Library/Logs/SoundCarcass, made where it is missing */
static bool log_dir(char *out, size_t size, bool make)
{
	const char *home = getenv("HOME");
	if (!home || !*home)
		return false;
	int n = snprintf(out, size, "%s/Library/Logs", home);
	if (n <= 0 || (size_t)n >= size)
		return false;
	if (make)
		mkdir(out, 0755);
	n = snprintf(out, size, "%s/Library/Logs/SoundCarcass", home);
	if (n <= 0 || (size_t)n >= size)
		return false;
	if (make && mkdir(out, 0755) && errno != EEXIST)
		return false;
	return true;
}

void scemu_mac_log(const char *fmt, ...)
{
	const char *off = getenv("SCEMU_PLUGIN_LOG");
	if (off && !strcmp(off, "0"))
		return;
	char dir[1024], path[1100];
	pthread_mutex_lock(&log_lock);
	static bool rotated;
	FILE *f = NULL;
	if (log_dir(dir, sizeof(dir), true))
	{
		snprintf(path, sizeof(path), "%s/plugin.log", dir);
		/* once a process: a log grown past 2 MB starts again, the old one kept beside it */
		struct stat st;
		if (!rotated && !stat(path, &st) && st.st_size > 2 * 1024 * 1024)
		{
			char old[1110];
			snprintf(old, sizeof(old), "%s.1", path);
			rename(path, old);
		}
		rotated = true;
		f = fopen(path, "a");
	}
	if (f)
	{
		struct timeval tv;
		gettimeofday(&tv, NULL);
		struct tm tm;
		localtime_r(&tv.tv_sec, &tm);
		char when[32];
		strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", &tm);
		fprintf(f, "%s.%03d [%d] ", when, (int)(tv.tv_usec / 1000), (int)getpid());
		va_list ap;
		va_start(ap, fmt);
		vfprintf(f, fmt, ap);
		va_end(ap);
		fputc('\n', f);
		fclose(f);
	}
	pthread_mutex_unlock(&log_lock);
}

bool scemu_mac_gui_debug(void)
{
	const char *env = getenv("SCEMU_GUI_DEBUG");
	if (env && !strcmp(env, "1"))
		return true;
	char dir[1024], path[1100];
	if (!log_dir(dir, sizeof(dir), false))
		return false;
	snprintf(path, sizeof(path), "%s/debug-gui", dir);
	return !access(path, F_OK);
}

static void rect_text(NSRect r, char *out, size_t size)
{
	snprintf(out, size, "{%.1f,%.1f %.1fx%.1f}", r.origin.x, r.origin.y, r.size.width, r.size.height);
}

void scemu_mac_view_describe(uintptr_t view, char *out, size_t size)
{
	if (!size)
		return;
	out[0] = 0;
	@autoreleasepool
	{
		NSView *v = (__bridge NSView *)(void *)view;
		if (!v)
		{
			snprintf(out, size, "no view");
			return;
		}
		char frame[64], bounds[64], sub[64] = "-", sframe[64] = "-", content[64] = "-";
		rect_text([v frame], frame, sizeof(frame));
		rect_text([v bounds], bounds, sizeof(bounds));
		NSView *first = [[v subviews] count] ? [[v subviews] objectAtIndex:0] : nil;
		if (first)
			rect_text([first frame], sub, sizeof(sub));
		NSView *s = [v superview];
		if (s)
			rect_text([s frame], sframe, sizeof(sframe));
		NSWindow *w = [v window];
		if (w)
			rect_text([[w contentView] frame], content, sizeof(content));
		const NSRect visible = [v visibleRect];
		snprintf(out, size,
		         "view %s frame %s bounds %s visibleRect %.1fx%.1f hidden %d hiddenOrAncestor %d layer %d flipped %d | "
		         "subview %s frame %s hidden %d layer %d (%lu subviews) | superview %s frame %s flipped %d layer %d "
		         "(%lu subviews) | window %s visible %d key %d occluded %d scale %.1f content %s",
		         [NSStringFromClass([v class]) UTF8String], frame, bounds, visible.size.width, visible.size.height,
		         (int)[v isHidden], (int)[v isHiddenOrHasHiddenAncestor], (int)[v wantsLayer], (int)[v isFlipped],
		         first ? [NSStringFromClass([first class]) UTF8String] : "none", sub, first ? (int)[first isHidden] : -1,
		         first ? (int)[first wantsLayer] : -1, (unsigned long)[[v subviews] count],
		         s ? [NSStringFromClass([s class]) UTF8String] : "NONE", sframe, s ? (int)[s isFlipped] : -1,
		         s ? (int)[s wantsLayer] : -1, s ? (unsigned long)[[s subviews] count] : 0UL,
		         w ? [NSStringFromClass([w class]) UTF8String] : "NONE", w ? (int)[w isVisible] : -1,
		         w ? (int)[w isKeyWindow] : -1, w ? (int)!([w occlusionState] & NSWindowOcclusionStateVisible) : -1,
		         w ? [w backingScaleFactor] : [[NSScreen mainScreen] backingScaleFactor], content);
	}
}

bool scemu_mac_view_reparent(uintptr_t view, uintptr_t parent)
{
	NSView *v = (__bridge NSView *)(void *)view, *p = (__bridge NSView *)(void *)parent;
	if (!v || !p)
		return false;
	if ([v superview] != p)
	{
		[v retain];
		[v removeFromSuperview];
		[p addSubview:v];
		[v release];
	}
	[v setFrameOrigin:NSZeroPoint];
	[v setHidden:NO];
	return true;
}

void scemu_mac_view_hide(uintptr_t view, bool hidden)
{
	NSView *v = (__bridge NSView *)(void *)view;
	[v setHidden:hidden ? YES : NO];
}
