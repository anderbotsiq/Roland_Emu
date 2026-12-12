/* scemu-test-panel's mouse on macOS: NSEvents through the window, as a click or a trackpad's tap comes */
#import <Cocoa/Cocoa.h>

void test_view_size(uintptr_t view, double *width, double *height)
{
	const NSSize s = [(__bridge NSView *)(void *)view bounds].size;
	*width = s.width;
	*height = s.height;
}

void test_mouse(uintptr_t view, char kind, double x, double y)
{
	@autoreleasepool
	{
		NSView *v = (__bridge NSView *)(void *)view;
		static NSInteger number;
		const NSRect b = [v bounds];
		const NSPoint at = NSMakePoint(b.origin.x + x, b.origin.y + ([v isFlipped] ? y : b.size.height - y));
		const NSEventType type = kind == 'd' ? NSEventTypeLeftMouseDown : kind == 'u' ? NSEventTypeLeftMouseUp : NSEventTypeLeftMouseDragged;
		NSEvent *e = [NSEvent mouseEventWithType:type
		                                location:[v convertPoint:at toView:nil]
		                           modifierFlags:0
		                               timestamp:[[NSProcessInfo processInfo] systemUptime]
		                            windowNumber:[[v window] windowNumber]
		                                 context:nil
		                             eventNumber:++number
		                              clickCount:1
		                                pressure:kind == 'u' ? 0 : 1];
		[[v window] sendEvent:e];
	}
}
