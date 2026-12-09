/* macOS: the plugin's log file, and what its view looks like inside the host's window (see mac_view.h) */
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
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
	FILE *f = NULL;
	if (log_dir(dir, sizeof(dir), true))
	{
		snprintf(path, sizeof(path), "%s/plugin.log", dir);
		/* a log grown past 1 MB starts again, the old one kept beside it as plugin.log.1 */
		struct stat st;
		if (!stat(path, &st) && st.st_size > 1024 * 1024)
		{
			char old[1110];
			snprintf(old, sizeof(old), "%s.1", path);
			rename(path, old);
		}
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

/* the variable at 1, or the file in ~/Library/Logs/SoundCarcass */
static bool asked(const char *variable, const char *file)
{
	const char *env = getenv(variable);
	if (env && !strcmp(env, "1"))
		return true;
	char dir[1024], path[1100];
	if (!log_dir(dir, sizeof(dir), false))
		return false;
	snprintf(path, sizeof(path), "%s/%s", dir, file);
	return !access(path, F_OK);
}

bool scemu_mac_log_detailed(void)
{
	return asked("SCEMU_GUI_DEBUG", "debug-log");
}

bool scemu_mac_gui_magenta(void)
{
	return asked("SCEMU_GUI_MAGENTA", "debug-gui");
}

void scemu_mac_process_describe(char *out, size_t size)
{
	@autoreleasepool
	{
		NSProcessInfo *p = [NSProcessInfo processInfo];
		NSBundle *b = [NSBundle mainBundle];
		NSString *version = [b objectForInfoDictionaryKey:@"CFBundleShortVersionString"];
		snprintf(out, size, "process %s %s (%s), macOS %s, %s", [[p processName] UTF8String],
		         version ? [version UTF8String] : "?",
		         [b bundleIdentifier] ? [[b bundleIdentifier] UTF8String] : "no bundle id",
		         [[p operatingSystemVersionString] UTF8String],
#if defined(__aarch64__) || defined(__arm64__)
		         "arm64"
#else
		         "x86_64"
#endif
		);
	}
}

static void rect_text(NSRect r, char *out, size_t size)
{
	snprintf(out, size, "{%.1f,%.1f %.1fx%.1f}", r.origin.x, r.origin.y, r.size.width, r.size.height);
}

/* a layer's class, or "none" */
static const char *layer_name(NSView *v)
{
	CALayer *l = [v layer];
	return l ? [NSStringFromClass([l class]) UTF8String] : "none";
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
		char frame[64], bounds[64], gframe[64] = "-", sframe[64] = "-", content[64] = "-", inner[160] = "none";
		rect_text([v frame], frame, sizeof(frame));
		rect_text([v bounds], bounds, sizeof(bounds));
		/* the wrapper's one subview is the GL view; what that has inside it, if anything */
		NSView *gl = [[v subviews] count] ? [[v subviews] objectAtIndex:0] : nil;
		if (gl)
		{
			rect_text([gl frame], gframe, sizeof(gframe));
			NSView *in = [[gl subviews] count] ? [[gl subviews] objectAtIndex:0] : nil;
			if (in)
			{
				char iframe[64];
				rect_text([in frame], iframe, sizeof(iframe));
				snprintf(inner, sizeof(inner), "%s frame %s hidden %d layer %s", [NSStringFromClass([in class]) UTF8String],
				         iframe, (int)[in isHidden], layer_name(in));
			}
		}
		/* the GL view's pixel format, where it is an NSOpenGLView */
		int doubled = -1;
		if (gl && [gl respondsToSelector:@selector(pixelFormat)])
		{
			GLint value = 0;
			[[(NSOpenGLView *)gl pixelFormat] getValues:&value forAttribute:NSOpenGLPFADoubleBuffer forVirtualScreen:0];
			doubled = value != 0;
		}
		NSView *s = [v superview];
		if (s)
			rect_text([s frame], sframe, sizeof(sframe));
		NSWindow *w = [v window];
		if (w)
			rect_text([[w contentView] frame], content, sizeof(content));
		const NSRect visible = [v visibleRect];
		snprintf(out, size,
		         "wrapper %s frame %s bounds %s visibleRect %.1fx%.1f hidden %d hiddenOrAncestor %d wantsLayer %d layer %s "
		         "(%lu subviews) | GL view %s frame %s hidden %d wantsLayer %d layer %s double buffer %d (%lu subviews; "
		         "first %s) | superview %s frame %s flipped %d wantsLayer %d layer %s | window %s visible %d key %d "
		         "occluded %d scale %.1f content %s",
		         [NSStringFromClass([v class]) UTF8String], frame, bounds, visible.size.width, visible.size.height,
		         (int)[v isHidden], (int)[v isHiddenOrHasHiddenAncestor], (int)[v wantsLayer], layer_name(v),
		         (unsigned long)[[v subviews] count], gl ? [NSStringFromClass([gl class]) UTF8String] : "none", gframe,
		         gl ? (int)[gl isHidden] : -1, gl ? (int)[gl wantsLayer] : -1, gl ? layer_name(gl) : "-", doubled,
		         gl ? (unsigned long)[[gl subviews] count] : 0UL, inner,
		         s ? [NSStringFromClass([s class]) UTF8String] : "NONE", sframe, s ? (int)[s isFlipped] : -1,
		         s ? (int)[s wantsLayer] : -1, s ? layer_name(s) : "-", w ? [NSStringFromClass([w class]) UTF8String] : "NONE",
		         w ? (int)[w isVisible] : -1, w ? (int)[w isKeyWindow] : -1,
		         w ? (int)!([w occlusionState] & NSWindowOcclusionStateVisible) : -1,
		         w ? [w backingScaleFactor] : [[NSScreen mainScreen] backingScaleFactor], content);
	}
}

int scemu_mac_gui_mode(uintptr_t parent, char *why, size_t size)
{
	static const char *const names[] = { "classic", "layer", "blit" };
	/* asked for: SCEMU_GUI_MODE, else the file gui-mode */
	char asked[64] = "", from[64] = "";
	const char *env = getenv("SCEMU_GUI_MODE");
	if (env && *env)
	{
		snprintf(asked, sizeof(asked), "%s", env);
		snprintf(from, sizeof(from), "SCEMU_GUI_MODE");
	}
	else
	{
		char dir[1024], path[1100];
		if (log_dir(dir, sizeof(dir), false))
		{
			snprintf(path, sizeof(path), "%s/gui-mode", dir);
			FILE *f = fopen(path, "r");
			if (f)
			{
				if (fgets(asked, sizeof(asked), f))
					snprintf(from, sizeof(from), "the file gui-mode");
				fclose(f);
			}
		}
	}
	/* the word alone, without spaces or the line's end */
	char word[64] = "";
	size_t n = 0;
	for (const char *p = asked; *p && n + 1 < sizeof(word); p++)
		if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z'))
			word[n++] = (char)(*p | 0x20);
	word[n] = 0;
	for (int m = 0; m < 3; m++)
		if (word[0] && !strcmp(word, names[m]))
		{
			snprintf(why, size, "%s (asked for in %s)", names[m], from);
			return m;
		}
	char unknown[128] = "";
	if (asked[0])
		snprintf(unknown, sizeof(unknown), "%s says \"%s\", not classic, layer or blit; ", from, word);
	/* automatic: a layer where a view above asks for one, the classic swap where none does */
	@autoreleasepool
	{
		int depth = 0;
		for (NSView *v = (__bridge NSView *)(void *)parent; v; v = [v superview], depth++)
			if ([v wantsLayer])
			{
				snprintf(why, size, "layer (%sautomatic: %s, %d above the plugin's view, wants a layer)", unknown,
				         [NSStringFromClass([v class]) UTF8String], depth + 1);
				return 1;
			}
		NSView *p = (__bridge NSView *)(void *)parent;
		snprintf(why, size, "classic (%sautomatic: no view above wants a layer; %d checked, parent %s, %s)", unknown, depth,
		         p ? [NSStringFromClass([p class]) UTF8String] : "none",
		         p && [p window] ? "in a window" : "in no window yet");
	}
	return 0;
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
