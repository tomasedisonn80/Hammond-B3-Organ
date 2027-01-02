#import <Cocoa/Cocoa.h>
#include "EditorView.h"

@interface HammondB3EditorNSView : NSView {
@public
    hammond::vst3::EditorView* owner_;
    NSTimer* timer_;
    NSTrackingArea* tracking_;
}
- (void)stop;
@end

@implementation HammondB3EditorNSView

- (BOOL)isFlipped {
    return YES;
}

- (BOOL)isOpaque {
    return YES;
}

// A dial can be turned without first clicking the window to the front.
- (BOOL)acceptsFirstMouse:(NSEvent*)event {
    (void)event;
    return YES;
}

// Common modes keep the rotors turning while a control is dragged or a menu is open.
- (void)start {
    __weak HammondB3EditorNSView* weak = self;
    timer_ = [NSTimer timerWithTimeInterval:1.0 / 60.0 repeats:YES block:^(NSTimer* timer) {
        HammondB3EditorNSView* view = weak;
        if (!view || !view->owner_) {
            [timer invalidate];
            return;
        }
        view->owner_->handle_tick();
    }];
    timer_.tolerance = 0.002;
    [[NSRunLoop mainRunLoop] addTimer:timer_ forMode:NSRunLoopCommonModes];
}

- (void)stop {
    [timer_ invalidate];
    timer_ = nil;
    owner_ = nullptr;
}

- (void)viewDidChangeBackingProperties {
    [super viewDidChangeBackingProperties];
    if (owner_ && self.window) {
        owner_->handle_backing_scale(static_cast<float>(self.window.backingScaleFactor));
    }
}

- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    [self viewDidChangeBackingProperties];
}

// Moves without a button, and the pointer leaving.
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (tracking_) [self removeTrackingArea:tracking_];
    tracking_ = [[NSTrackingArea alloc]
        initWithRect:NSZeroRect
             options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect
               owner:self
            userInfo:nil];
    [self addTrackingArea:tracking_];
}

- (void)mouseMoved:(NSEvent*)event {
    [self mouseDragged:event];
}

- (void)mouseExited:(NSEvent*)event {
    (void)event;
    if (owner_ && ([NSEvent pressedMouseButtons] & 1U) == 0U) owner_->handle_mouse_leave();
}

- (void)drawRect:(NSRect)dirtyRect {
    CGContextRef ctx = [[NSGraphicsContext currentContext] CGContext];
    if (!owner_ || !ctx) return;
    std::lock_guard<std::mutex> lock(owner_->render_mutex());
    const auto& surf = owner_->surface();
    const auto at = owner_->picture();
    const NSRect picture = NSMakeRect(at.x, at.y, at.w, at.h);
    if (!NSContainsRect(picture, dirtyRect)) {
        [[NSColor blackColor] setFill];
        NSRectFill(dirtyRect);
    }
    const int w = surf.width();
    const int h = surf.height();
    if (w <= 0 || h <= 0) return;

    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGDataProviderRef provider = CGDataProviderCreateWithData(
        nullptr, surf.rgba_data(), static_cast<size_t>(w) * static_cast<size_t>(h) * 4U, nullptr);
    CGImageRef img = CGImageCreate(
        static_cast<size_t>(w), static_cast<size_t>(h), 8, 32, static_cast<size_t>(w) * 4U,
        cs, static_cast<CGBitmapInfo>(kCGBitmapByteOrderDefault) | static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipLast),
        provider, nullptr, false, kCGRenderingIntentDefault);
    if (img) {
        CGContextSaveGState(ctx);
        CGContextClipToRect(ctx, NSRectToCGRect(NSIntersectionRect(picture, dirtyRect)));
        CGContextTranslateCTM(ctx, 0.0, static_cast<CGFloat>(at.y * 2.0F + at.h));
        CGContextScaleCTM(ctx, 1.0, -1.0);
        CGContextDrawImage(ctx, CGRectMake(at.x, at.y, at.w, at.h), img);
        CGContextRestoreGState(ctx);
        CGImageRelease(img);
    }
    if (provider) CGDataProviderRelease(provider);
    if (cs) CGColorSpaceRelease(cs);
}

- (void)mouseDown:(NSEvent*)event {
    if (!owner_) return;
    const NSPoint pt = [self convertPoint:[event locationInWindow] fromView:nil];
    owner_->handle_mouse_down(static_cast<float>(pt.x), static_cast<float>(pt.y));
}

- (void)mouseDragged:(NSEvent*)event {
    if (!owner_) return;
    const NSPoint pt = [self convertPoint:[event locationInWindow] fromView:nil];
    owner_->handle_mouse_move(static_cast<float>(pt.x), static_cast<float>(pt.y));
}

- (void)mouseUp:(NSEvent*)event {
    if (!owner_) return;
    const NSPoint pt = [self convertPoint:[event locationInWindow] fromView:nil];
    owner_->handle_mouse_up(static_cast<float>(pt.x), static_cast<float>(pt.y));
}

- (void)scrollWheel:(NSEvent*)event {
    if (!owner_) return;
    // A trackpad reports points, about twelve to a notch; a wheel reports each click, however slow.
    const CGFloat turned = [event scrollingDeltaY];
    if ([event hasPreciseScrollingDeltas]) {
        owner_->handle_mouse_wheel(static_cast<float>(turned / 12.0));
    } else if (turned != 0.0) {
        owner_->handle_mouse_wheel(turned > 0.0 ? 1.0F : -1.0F);
    }
}

@end

namespace hammond::vst3 {

void* mac_attach_editor_view(void* parent_nsview, EditorView* owner, int width, int height) {
    NSView* parent = (__bridge NSView*)parent_nsview;
    if (!parent) return nullptr;
    HammondB3EditorNSView* view = [[HammondB3EditorNSView alloc] initWithFrame:NSMakeRect(0, 0, width, height)];
    view->owner_ = owner;
    [parent addSubview:view];
    [view start];
    return (__bridge_retained void*)view;
}

void mac_detach_editor_view(void* handle) {
    if (!handle) return;
    HammondB3EditorNSView* view = (__bridge_transfer HammondB3EditorNSView*)handle;
    [view stop];
    [view removeFromSuperview];
}

void mac_resize_editor_view(void* handle, int width, int height) {
    if (!handle) return;
    HammondB3EditorNSView* view = (__bridge HammondB3EditorNSView*)handle;
    [view setFrame:NSMakeRect(0, 0, width, height)];
    [view setNeedsDisplay:YES];
}

void mac_present_editor_view(void* handle, float x, float y, float width, float height) {
    if (!handle) return;
    HammondB3EditorNSView* view = (__bridge HammondB3EditorNSView*)handle;
    [view setNeedsDisplayInRect:NSIntegralRect(NSMakeRect(x, y, width, height))];
}

} // namespace hammond::vst3
