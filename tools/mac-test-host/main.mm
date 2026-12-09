// scemu-mac-test-host: a host as small as the CI needs, to see the plugin's window drawn inside a host's.
//
// It opens the plugin's view in a window of its own the way a host does (a CLAP in clap-wrapper's AUv2 order or its
// VST3 order, or the AU or the VST3 themselves through clap-wrapper), runs the main run loop for a while, and takes a
// picture of its own window (a process's own windows need no screen-recording permission). The picture's pixels
// say whether anything was drawn: the parent view is filled grey, as a host's is, so a view that draws nothing
// leaves it grey.
//
//   scemu-mac-test-host --mode clap --order auv2|vst3 --plugin X.clap [--no-timer] [--layer] [--late] --out x.png
//   scemu-mac-test-host --mode au --au aumu:X308:ScEm [--layer] --out x.png
//   scemu-mac-test-host --mode vst3 --plugin X.vst3 [--layer] --out x.png
//
// Exit status: 0 the view drew over the grey, 3 it left it grey, 2 the plugin or its view could not be had.
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>
#import <Cocoa/Cocoa.h>
#import <ImageIO/ImageIO.h>
#import <OpenGL/gl.h>
#import <QuartzCore/QuartzCore.h>

#include <algorithm>
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include <clap/clap.h>

#ifdef SCEMU_TEST_VST3
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#endif

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	fprintf(stdout, "[test-host] ");
	vfprintf(stdout, fmt, ap);
	fputc('\n', stdout);
	va_end(ap);
	fflush(stdout);
}

// ---------------------------------------------------------------- the parent: grey, as a host's empty view is

static const CGFloat GREY = 0.5;

@interface GreyView : NSView
@end
@implementation GreyView
- (void)drawRect:(NSRect)dirty
{
	[[NSColor colorWithSRGBRed:GREY green:GREY blue:GREY alpha:1] setFill];
	NSRectFill(dirty);
}
@end

static NSView *make_parent(NSRect frame, bool layer)
{
	GreyView *v = [[GreyView alloc] initWithFrame:frame];
	if (layer)
	{
		// a layer-backed parent, as Live's and Logic's are
		[v setWantsLayer:YES];
		CGColorRef grey = CGColorCreateSRGB(GREY, GREY, GREY, 1);
		[[v layer] setBackgroundColor:grey];
		CGColorRelease(grey);
	}
	return v;
}

// ---------------------------------------------------------------- a CLAP host

static const clap_plugin_t *g_plugin;
static const clap_plugin_timer_support_t *g_timer_ext;
static bool g_host_timer = true;
static NSView *g_parent;

struct HostTimer
{
	clap_id id;
	CFRunLoopTimerRef timer;
};
static std::vector<HostTimer> g_timers;

static void host_log(const clap_host_t *, clap_log_severity severity, const char *msg)
{
	say("plugin log (%d): %s", int(severity), msg);
}
static const clap_host_log_t g_log = { host_log };

static void timer_tick(CFRunLoopTimerRef, void *info)
{
	if (g_plugin && g_timer_ext)
		g_timer_ext->on_timer(g_plugin, clap_id(uintptr_t(info)));
}

static bool host_register_timer(const clap_host_t *, uint32_t period_ms, clap_id *id)
{
	if (!g_host_timer)
		return false;
	const clap_id next = clap_id(g_timers.size() + 1);
	CFRunLoopTimerContext context = { 0, (void *)uintptr_t(next), nullptr, nullptr, nullptr };
	const double period = (period_ms < 10 ? 10 : period_ms) / 1000.0;
	CFRunLoopTimerRef t =
		CFRunLoopTimerCreate(kCFAllocatorDefault, CFAbsoluteTimeGetCurrent() + period, period, 0, 0, timer_tick, &context);
	CFRunLoopAddTimer(CFRunLoopGetMain(), t, kCFRunLoopCommonModes);
	g_timers.push_back({ next, t });
	*id = next;
	say("host: timer %u every %u ms", unsigned(next), unsigned(period_ms));
	return true;
}

static bool host_unregister_timer(const clap_host_t *, clap_id id)
{
	for (auto &t : g_timers)
		if (t.id == id && t.timer)
		{
			CFRunLoopTimerInvalidate(t.timer);
			CFRelease(t.timer);
			t.timer = nullptr;
			return true;
		}
	return false;
}
static const clap_host_timer_support_t g_timer = { host_register_timer, host_unregister_timer };

static void host_resize_hints_changed(const clap_host_t *) {}
static bool host_request_resize(const clap_host_t *, uint32_t width, uint32_t height)
{
	say("host: plugin asks for %ux%u", unsigned(width), unsigned(height));
	if (g_parent)
		[g_parent setFrameSize:NSMakeSize(width, height)];
	return true;
}
static bool host_request_show(const clap_host_t *) { return false; }
static bool host_request_hide(const clap_host_t *) { return false; }
static void host_closed(const clap_host_t *, bool) {}
static const clap_host_gui_t g_gui = { host_resize_hints_changed, host_request_resize, host_request_show,
	                                   host_request_hide, host_closed };

static bool is_main(const clap_host_t *) { return [NSThread isMainThread]; }
static bool is_audio(const clap_host_t *) { return ![NSThread isMainThread]; }
static const clap_host_thread_check_t g_thread_check = { is_main, is_audio };

static const void *host_get_extension(const clap_host_t *, const char *id)
{
	if (!strcmp(id, CLAP_EXT_LOG))
		return &g_log;
	if (!strcmp(id, CLAP_EXT_TIMER_SUPPORT))
		return &g_timer;
	if (!strcmp(id, CLAP_EXT_GUI))
		return &g_gui;
	if (!strcmp(id, CLAP_EXT_THREAD_CHECK))
		return &g_thread_check;
	return nullptr;
}
static void host_request_restart(const clap_host_t *) {}
static void host_request_process(const clap_host_t *) {}
static void host_request_callback(const clap_host_t *)
{
	dispatch_async(dispatch_get_main_queue(), ^{
		if (g_plugin)
			g_plugin->on_main_thread(g_plugin);
	});
}

static const clap_host_t g_host = { CLAP_VERSION_INIT, nullptr, "scemu-mac-test-host", "SoundCarcass", "", "1.0",
	                                host_get_extension, host_request_restart, host_request_process,
	                                host_request_callback };

// ---------------------------------------------------------------- the run, the picture and what is in it

static size_t g_expect;   // the GL check's colour, as judge's bucket (0: the plugin's check)

static void run_for(double seconds)
{
	NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
	while ([end timeIntervalSinceNow] > 0)
	{
		@autoreleasepool
		{
			NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny
			                                untilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]
			                                   inMode:NSDefaultRunLoopMode
			                                  dequeue:YES];
			if (e)
				[NSApp sendEvent:e];
			[NSApp updateWindows];
		}
	}
}

static void describe(NSView *v, int depth)
{
	if (!v || depth > 6)
		return;
	const NSRect f = [v frame];
	say("%*s%s frame {%.0f,%.0f %.0fx%.0f} hidden %d layer %d flipped %d", depth * 2, "",
	    [NSStringFromClass([v class]) UTF8String], f.origin.x, f.origin.y, f.size.width, f.size.height, int([v isHidden]),
	    int([v wantsLayer]), int([v isFlipped]));
	for (NSView *s in [v subviews])
		describe(s, depth + 1);
}

typedef CGImageRef (*CreateImage)(CGRect, uint32_t, uint32_t, uint32_t);

// the window's picture: CoreGraphics' own (looked up at run time, gone from the newest SDKs' headers), else
// screencapture's
static CGImageRef window_picture(NSWindow *window, const char *out)
{
	const uint32_t wid = uint32_t([window windowNumber]);
	if (auto create = CreateImage(dlsym(RTLD_DEFAULT, "CGWindowListCreateImage")))
	{
		// kCGWindowListOptionIncludingWindow, kCGWindowImageBoundsIgnoreFraming | kCGWindowImageBestResolution
		CGImageRef image = create(CGRectNull, 1 << 3, wid, (1 << 0) | (1 << 3));
		if (image && CGImageGetWidth(image) > 1)
			return image;
		say("CGWindowListCreateImage gave nothing, trying screencapture");
		if (image)
			CGImageRelease(image);
	}
	std::string cmd = "screencapture -x -o -l " + std::to_string(wid) + " '" + std::string(out) + ".sc.png'";
	if (system(cmd.c_str()))
		return nullptr;
	NSString *path = [NSString stringWithFormat:@"%s.sc.png", out];
	CGImageSourceRef src = CGImageSourceCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:path], nullptr);
	CGImageRef image = src ? CGImageSourceCreateImageAtIndex(src, 0, nullptr) : nullptr;
	if (src)
		CFRelease(src);
	return image;
}

static bool write_png(CGImageRef image, const char *out)
{
	CFURLRef url = (__bridge CFURLRef)[NSURL fileURLWithPath:[NSString stringWithUTF8String:out]];
	CGImageDestinationRef dst = CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, nullptr);
	if (!dst)
		return false;
	CGImageDestinationAddImage(dst, image, nullptr);
	const bool ok = CGImageDestinationFinalize(dst);
	CFRelease(dst);
	return ok;
}

// how much of the plugin's area is the parent's grey: the view below the title bar, a margin left at its edges
static int judge(NSWindow *window, NSView *area, const char *out)
{
	[window display];
	CGImageRef image = window_picture(window, out);
	if (!image)
	{
		say("RESULT no picture of the window");
		return 2;
	}
	write_png(image, out);
	const size_t w = CGImageGetWidth(image), h = CGImageGetHeight(image);
	std::vector<uint8_t> px(w * h * 4);
	CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
	CGContextRef c = CGBitmapContextCreate(px.data(), w, h, 8, w * 4, srgb, kCGImageAlphaPremultipliedLast);
	CGContextDrawImage(c, CGRectMake(0, 0, w, h), image);
	CGContextRelease(c);
	CGColorSpaceRelease(srgb);
	// the area in the picture's pixels (the picture's rows from the top, the window's points from the bottom)
	const NSRect content = [[window contentView] frame];
	const NSRect r = [area convertRect:[area bounds] toView:nil];
	const double sx = double(w) / content.size.width, sy = double(h) / content.size.height;
	const double title = double(h) - content.size.height * sy;   // what the picture has above the content, if any
	size_t x0 = size_t(std::max(0.0, (r.origin.x + 4) * sx)), x1 = size_t(std::min(double(w), (NSMaxX(r) - 4) * sx));
	size_t y0 = size_t(std::max(0.0, title + (content.size.height - NSMaxY(r) + 4) * sy));
	size_t y1 = size_t(std::min(double(h), title + (content.size.height - r.origin.y - 4) * sy));
	if (x1 <= x0 || y1 <= y0)
	{
		x0 = 0, x1 = w, y0 = 0, y1 = h;
	}
	size_t total = 0, grey = 0, magenta = 0, black = 0;
	std::vector<size_t> buckets(4096);
	const int g = int(GREY * 255 + 0.5);
	for (size_t y = y0; y < y1; y++)
		for (size_t x = x0; x < x1; x++)
		{
			const uint8_t *p = &px[(y * w + x) * 4];
			total++;
			if (abs(p[0] - g) <= 12 && abs(p[1] - g) <= 12 && abs(p[2] - g) <= 12)
				grey++;
			if (p[0] > 200 && p[1] < 60 && p[2] > 200)
				magenta++;
			if (p[0] < 16 && p[1] < 16 && p[2] < 16)
				black++;
			buckets[(p[0] >> 4) << 8 | (p[1] >> 4) << 4 | (p[2] >> 4)]++;
		}
	size_t colours = 0;
	for (size_t n : buckets)
		colours += n * 1000 >= total;   // colours with at least 0.1% of the area
	const double gf = total ? double(grey) / double(total) : 1;
	say("picture %zux%zu, area %zu..%zu x %zu..%zu: grey %.1f%%, magenta %.1f%%, black %.1f%%, %zu colours over 0.1%%",
	    w, h, x0, x1, y0, y1, 100 * gf, total ? 100.0 * double(magenta) / double(total) : 0,
	    total ? 100.0 * double(black) / double(total) : 0, colours);
	size_t top = 0;
	for (size_t i = 1; i < buckets.size(); i++)
		if (buckets[i] > buckets[top])
			top = i;
	say("most of it: #%x%x%x (to 4 bits) %.1f%%", unsigned(top >> 8), unsigned(top >> 4 & 15), unsigned(top & 15),
	    total ? 100.0 * double(buckets[top]) / double(total) : 0);
	CGImageRelease(image);
	if (g_expect)
	{
		// the GL check: the colour its view clears to over most of it
		const bool seen = (top >> 8) >= 0xd && (top >> 4 & 15) <= 2 && (top & 15) <= 2 && buckets[top] * 2 > total;
		say("RESULT %s (%s)", seen ? "DRAWN" : "EMPTY", out);
		return seen ? 0 : 3;
	}
	const bool drawn = gf < 0.9 && colours >= 3;
	say("RESULT %s (%s)", drawn ? "DRAWN" : "EMPTY", out);
	return drawn ? 0 : 3;
}

// ---------------------------------------------------------------- the GL check: does an NSOpenGLView made before it
// is in a window reach the screen here, drawn in its own context (as PUGL draws) or in its layer's?

static std::string g_gl_context = "own";

@interface CheckGLView : NSOpenGLView
@end
@implementation CheckGLView
- (void)drawRect:(NSRect)dirty
{
	CALayer *layer = [self layer];
	NSOpenGLContext *layer_context =
		[layer isKindOfClass:[NSOpenGLLayer class]] ? [(NSOpenGLLayer *)layer openGLContext] : nil;
	NSOpenGLContext *current = [NSOpenGLContext currentContext], *own = [self openGLContext];
	say("glcheck drawRect: current %p, own %p, layer %s %p, layer's context %p", (void *)current, (void *)own,
	    layer ? [NSStringFromClass([layer class]) UTF8String] : "none", (void *)layer, (void *)layer_context);
	NSOpenGLContext *use = g_gl_context == "own" ? own : g_gl_context == "layer" ? layer_context : nil;
	if (use)
		[use makeCurrentContext];
	const NSSize px = [self convertSizeToBacking:[self bounds].size];
	glViewport(0, 0, GLsizei(px.width), GLsizei(px.height));
	glClearColor(1, 0, 0, 1);
	glClear(GL_COLOR_BUFFER_BIT);
	if (g_gl_context == "own")
		[own flushBuffer];
	else
		glFlush();
}
@end

static NSOpenGLView *make_check_gl(NSRect frame)
{
	NSOpenGLPixelFormatAttribute attribs[] = { NSOpenGLPFADoubleBuffer, NSOpenGLPFAAccelerated, NSOpenGLPFAOpenGLProfile,
		                                       NSOpenGLProfileVersionLegacy, NSOpenGLPFAColorSize, 32, NSOpenGLPFAStencilSize, 8,
		                                       0 };
	NSOpenGLPixelFormat *pf = [[NSOpenGLPixelFormat alloc] initWithAttributes:attribs];
	CheckGLView *v = [[CheckGLView alloc] initWithFrame:frame pixelFormat:pf];
	[v setWantsBestResolutionOpenGLSurface:YES];
	[[v openGLContext] makeCurrentContext];
	[NSOpenGLContext clearCurrentContext];
	return v;
}

static int run_glcheck(bool layer, bool content, double seconds, const char *out)
{
	g_expect = 0xf00;
	const NSRect frame = NSMakeRect(0, 0, 640, 400);
	NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(80, 80, 640, 400)
	                                               styleMask:NSWindowStyleMaskTitled
	                                                 backing:NSBackingStoreBuffered
	                                                   defer:NO];
	NSOpenGLView *gl = make_check_gl(frame);   // made before it is in a window, as PUGL makes its view
	NSView *area = gl;
	if (content)
		[window setContentView:gl];   // as a window of its own (scgui's)
	else
	{
		g_parent = make_parent(frame, layer);   // inside a host's view
		[g_parent addSubview:gl];
		[[window contentView] addSubview:g_parent];
		area = g_parent;
	}
	[window makeKeyAndOrderFront:nil];
	[NSApp activateIgnoringOtherApps:YES];
	run_for(seconds);
	describe([window contentView], 0);
	return judge(window, area, out);
}

// ---------------------------------------------------------------- the three ways in

struct Options
{
	std::string mode = "clap", order = "vst3", plugin, au, out = "view.png";
	bool layer = false, late = false, content = false;
	double seconds = 8;
};

static NSWindow *make_window(NSSize size)
{
	NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(80, 80, size.width, size.height)
	                                          styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
	                                            backing:NSBackingStoreBuffered
	                                              defer:NO];
	[w setTitle:@"scemu-mac-test-host"];
	[w setReleasedWhenClosed:NO];
	return w;
}

static void show_window(NSWindow *w)
{
	[w makeKeyAndOrderFront:nil];
	[NSApp activateIgnoringOtherApps:YES];
}

static int run_clap(const Options &o)
{
	NSBundle *bundle = [NSBundle bundleWithPath:[NSString stringWithUTF8String:o.plugin.c_str()]];
	NSString *exe = [bundle executablePath];
	void *lib = exe ? dlopen([exe fileSystemRepresentation], RTLD_LOCAL | RTLD_NOW) : nullptr;
	auto entry = lib ? static_cast<const clap_plugin_entry_t *>(dlsym(lib, "clap_entry")) : nullptr;
	if (!entry || !entry->init(o.plugin.c_str()))
	{
		say("RESULT no plugin: %s", lib ? "no clap_entry" : dlerror());
		return 2;
	}
	auto factory = static_cast<const clap_plugin_factory_t *>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
	const clap_plugin_descriptor_t *desc = factory ? factory->get_plugin_descriptor(factory, 0) : nullptr;
	g_plugin = desc ? factory->create_plugin(factory, &g_host, desc->id) : nullptr;
	if (!g_plugin || !g_plugin->init(g_plugin))
	{
		say("RESULT the plugin was not made");
		return 2;
	}
	say("plugin %s (%s)", desc->name, desc->id);
	g_timer_ext = static_cast<const clap_plugin_timer_support_t *>(g_plugin->get_extension(g_plugin, CLAP_EXT_TIMER_SUPPORT));
	auto gui = static_cast<const clap_plugin_gui_t *>(g_plugin->get_extension(g_plugin, CLAP_EXT_GUI));
	if (!gui || !gui->create(g_plugin, CLAP_WINDOW_API_COCOA, false))
	{
		say("RESULT no GUI");
		return 2;
	}
	uint32_t w = 800, h = 500;
	gui->get_size(g_plugin, &w, &h);
	say("plugin size %ux%u", unsigned(w), unsigned(h));
	NSWindow *window = make_window(NSMakeSize(w, h));
	g_parent = make_parent(NSMakeRect(0, 0, w, h), o.layer);
	clap_window_t cw = { CLAP_WINDOW_API_COCOA, { (__bridge void *)g_parent } };
	if (o.order == "auv2")
	{
		// clap-wrapper's AUv2 view: set_parent on a view in no window yet, set_size, and no show()
		say("order: auv2 (parent %s window)", o.late ? "outside the" : "in the");
		if (!o.late)
		{
			[[window contentView] addSubview:g_parent];
			show_window(window);
		}
		say("set_parent -> %d", int(gui->set_parent(g_plugin, &cw)));
		if (gui->can_resize(g_plugin))
			gui->set_size(g_plugin, w, h);
		if (o.late)
		{
			[[window contentView] addSubview:g_parent];
			show_window(window);
		}
	}
	else
	{
		// clap-wrapper's VST3 view (attached()): set_parent, adjust_size and set_size, show()
		say("order: vst3 (parent %s window)", o.late ? "outside the" : "in the");
		if (!o.late)
		{
			[[window contentView] addSubview:g_parent];
			show_window(window);
		}
		say("set_parent -> %d", int(gui->set_parent(g_plugin, &cw)));
		uint32_t aw = w, ah = h;
		if (gui->can_resize(g_plugin) && gui->adjust_size(g_plugin, &aw, &ah))
			gui->set_size(g_plugin, aw, ah);
		say("show -> %d", int(gui->show(g_plugin)));
		if (o.late)
		{
			[[window contentView] addSubview:g_parent];
			show_window(window);
		}
	}
	run_for(o.seconds);
	describe([window contentView], 0);
	const int result = judge(window, g_parent, o.out.c_str());
	gui->destroy(g_plugin);
	run_for(0.3);
	g_plugin->destroy(g_plugin);
	g_plugin = nullptr;
	entry->deinit();
	[window close];
	return result;
}

static OSType four(const std::string &s)
{
	return s.size() == 4 ? OSType(uint8_t(s[0])) << 24 | OSType(uint8_t(s[1])) << 16 | OSType(uint8_t(s[2])) << 8 | uint8_t(s[3])
	                     : 0;
}

static int run_au(const Options &o)
{
	// type:subtype:manufacturer
	const size_t a = o.au.find(':'), b = o.au.rfind(':');
	AudioComponentDescription d = { four(o.au.substr(0, a)), four(o.au.substr(a + 1, b - a - 1)), four(o.au.substr(b + 1)), 0,
		                            0 };
	AudioComponent comp = AudioComponentFindNext(nullptr, &d);
	AudioComponentInstance au = nullptr;
	if (!comp || AudioComponentInstanceNew(comp, &au) || !au)
	{
		say("RESULT no AU %s", o.au.c_str());
		return 2;
	}
	say("AU %s: initialize -> %d", o.au.c_str(), int(AudioUnitInitialize(au)));
	UInt32 size = 0;
	Boolean writable = false;
	if (AudioUnitGetPropertyInfo(au, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, &size, &writable) || !size)
	{
		say("RESULT the AU has no Cocoa view");
		return 2;
	}
	std::vector<uint8_t> buf(size);
	auto info = reinterpret_cast<AudioUnitCocoaViewInfo *>(buf.data());
	AudioUnitGetProperty(au, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, info, &size);
	NSBundle *bundle = [NSBundle bundleWithURL:(__bridge NSURL *)info->mCocoaAUViewBundleLocation];
	Class cls = [bundle classNamed:(__bridge NSString *)info->mCocoaAUViewClass[0]];
	id<AUCocoaUIBase> factory = cls ? [[cls alloc] init] : nil;
	NSView *view = [factory uiViewForAudioUnit:au withSize:NSMakeSize(0, 0)];
	if (!view)
	{
		say("RESULT the AU's view factory gave no view");
		return 2;
	}
	const NSSize vs = [view frame].size;
	say("AU view %s %.0fx%.0f", [NSStringFromClass([view class]) UTF8String], vs.width, vs.height);
	NSWindow *window = make_window(vs);
	g_parent = make_parent(NSMakeRect(0, 0, vs.width, vs.height), o.layer);
	[g_parent addSubview:view];
	[view setFrameOrigin:NSZeroPoint];
	[[window contentView] addSubview:g_parent];
	show_window(window);
	run_for(o.seconds);
	describe([window contentView], 0);
	const int result = judge(window, g_parent, o.out.c_str());
	[view removeFromSuperview];
	[window close];
	run_for(0.3);
	AudioUnitUninitialize(au);
	AudioComponentInstanceDispose(au);
	return result;
}

#ifdef SCEMU_TEST_VST3
using namespace Steinberg;

static int run_vst3(const Options &o)
{
	CFURLRef url = (__bridge CFURLRef)[NSURL fileURLWithPath:[NSString stringWithUTF8String:o.plugin.c_str()]];
	CFBundleRef bundle = CFBundleCreate(kCFAllocatorDefault, url);
	if (!bundle || !CFBundleLoadExecutable(bundle))
	{
		say("RESULT the VST3 bundle did not load");
		return 2;
	}
	typedef bool (*BundleEntry)(CFBundleRef);
	typedef IPluginFactory *(*GetFactory)();
	auto entry = BundleEntry(CFBundleGetFunctionPointerForName(bundle, CFSTR("bundleEntry")));
	auto get = GetFactory(CFBundleGetFunctionPointerForName(bundle, CFSTR("GetPluginFactory")));
	if (!entry || !get || !entry(bundle))
	{
		say("RESULT no VST3 entry");
		return 2;
	}
	IPluginFactory *factory = get();
	Vst::IComponent *component = nullptr;
	for (int32 i = 0; factory && i < factory->countClasses() && !component; i++)
	{
		PClassInfo ci;
		if (factory->getClassInfo(i, &ci) == kResultOk && !strcmp(ci.category, kVstAudioEffectClass))
		{
			say("VST3 class %s", ci.name);
			factory->createInstance(ci.cid, Vst::IComponent_iid, reinterpret_cast<void **>(&component));
		}
	}
	if (!component || component->initialize(nullptr) != kResultOk)
	{
		say("RESULT the VST3 component was not made");
		return 2;
	}
	Vst::IEditController *controller = nullptr;
	if (component->queryInterface(Vst::IEditController_iid, reinterpret_cast<void **>(&controller)) != kResultOk)
	{
		TUID cid;
		if (component->getControllerClassId(cid) == kResultOk
		    && factory->createInstance(cid, Vst::IEditController_iid, reinterpret_cast<void **>(&controller))
		           == kResultOk)
			controller->initialize(nullptr);
	}
	IPlugView *view = controller ? controller->createView(Vst::ViewType::kEditor) : nullptr;
	if (!view || view->isPlatformTypeSupported(kPlatformTypeNSView) != kResultTrue)
	{
		say("RESULT the VST3 gave no NSView editor");
		return 2;
	}
	ViewRect r;
	view->getSize(&r);
	const NSSize vs = NSMakeSize(r.getWidth() > 0 ? r.getWidth() : 800, r.getHeight() > 0 ? r.getHeight() : 500);
	say("VST3 view %.0fx%.0f", vs.width, vs.height);
	NSWindow *window = make_window(vs);
	g_parent = make_parent(NSMakeRect(0, 0, vs.width, vs.height), o.layer);
	[[window contentView] addSubview:g_parent];
	show_window(window);
	say("attached -> %d", int(view->attached((__bridge void *)g_parent, kPlatformTypeNSView)));
	run_for(o.seconds);
	describe([window contentView], 0);
	const int result = judge(window, g_parent, o.out.c_str());
	view->removed();
	view->release();
	run_for(0.3);
	if (controller)
	{
		controller->terminate();
		controller->release();
	}
	component->terminate();
	component->release();
	[window close];
	return result;
}
#endif

int main(int argc, char **argv)
{
	Options o;
	for (int i = 1; i < argc; i++)
	{
		const std::string a = argv[i];
		const bool more = i + 1 < argc;
		if (a == "--mode" && more)
			o.mode = argv[++i];
		else if (a == "--order" && more)
			o.order = argv[++i];
		else if (a == "--plugin" && more)
			o.plugin = argv[++i];
		else if (a == "--au" && more)
			o.au = argv[++i];
		else if (a == "--out" && more)
			o.out = argv[++i];
		else if (a == "--seconds" && more)
			o.seconds = atof(argv[++i]);
		else if (a == "--layer")
			o.layer = true;
		else if (a == "--late")
			o.late = true;
		else if (a == "--content")
			o.content = true;
		else if (a == "--gl-context" && more)
			g_gl_context = argv[++i];
		else if (a == "--no-timer")
			g_host_timer = false;
		else
		{
			fprintf(stderr, "usage: see the head of tools/mac-test-host/main.mm (%s?)\n", a.c_str());
			return 2;
		}
	}
	@autoreleasepool
	{
		[NSApplication sharedApplication];
		[NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
		[NSApp finishLaunching];
		say("mode %s, order %s, layer %d, late %d, host timer %d, %s", o.mode.c_str(), o.order.c_str(), int(o.layer),
		    int(o.late), int(g_host_timer), o.plugin.empty() ? o.au.c_str() : o.plugin.c_str());
		if (o.mode == "clap")
			return run_clap(o);
		if (o.mode == "au")
			return run_au(o);
		if (o.mode == "glcheck")
			return run_glcheck(o.layer, o.content, o.seconds, o.out.c_str());
#ifdef SCEMU_TEST_VST3
		if (o.mode == "vst3")
			return run_vst3(o);
#endif
		say("RESULT mode %s not built in", o.mode.c_str());
		return 2;
	}
}
