#import <Cocoa/Cocoa.h>
#include "EditorView.h"

@interface HammondB3EditorNSView : NSView {
@public
    hammond::vst3::EditorView* owner_;
}
@end

@implementation HammondB3EditorNSView

- (BOOL)isFlipped {
    return YES;
}

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    if (!owner_) return;
    std::lock_guard<std::mutex> lock(owner_->render_mutex());
    const auto& surf = owner_->surface();
    const int w = surf.width();
    const int h = surf.height();
    if (w <= 0 || h <= 0) return;

    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGDataProviderRef provider = CGDataProviderCreateWithData(
        nullptr, surf.rgba_data(), static_cast<size_t>(w) * static_cast<size_t>(h) * 4U, nullptr);
    CGImageRef img = CGImageCreate(
        static_cast<size_t>(w), static_cast<size_t>(h), 8, 32, static_cast<size_t>(w) * 4U,
        cs, static_cast<CGBitmapInfo>(kCGBitmapByteOrderDefault) | static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipLast),
        provider, nullptr, false, kCGRenderingIntentDefault);
    CGContextRef ctx = [[NSGraphicsContext currentContext] CGContext];
    if (ctx && img) {
        CGContextSaveGState(ctx);
        CGContextTranslateCTM(ctx, 0.0, static_cast<CGFloat>(h));
        CGContextScaleCTM(ctx, 1.0, -1.0);
        CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), img);
        CGContextRestoreGState(ctx);
    }
    if (img) CGImageRelease(img);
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
    owner_->handle_mouse_wheel(static_cast<float>([event scrollingDeltaY]));
}

@end

namespace hammond::vst3 {

void* mac_attach_editor_view(void* parent_nsview, EditorView* owner, int width, int height) {
    NSView* parent = (__bridge NSView*)parent_nsview;
    if (!parent) return nullptr;
    HammondB3EditorNSView* view = [[HammondB3EditorNSView alloc] initWithFrame:NSMakeRect(0, 0, width, height)];
    view->owner_ = owner;
    [parent addSubview:view];
    return (__bridge_retained void*)view;
}

void mac_detach_editor_view(void* handle) {
    if (!handle) return;
    HammondB3EditorNSView* view = (__bridge_transfer HammondB3EditorNSView*)handle;
    view->owner_ = nullptr;
    [view removeFromSuperview];
}

void mac_resize_editor_view(void* handle, int width, int height) {
    if (!handle) return;
    HammondB3EditorNSView* view = (__bridge HammondB3EditorNSView*)handle;
    [view setFrame:NSMakeRect(0, 0, width, height)];
    [view setNeedsDisplay:YES];
}

void mac_present_editor_view(void* handle) {
    if (!handle) return;
    HammondB3EditorNSView* view = (__bridge HammondB3EditorNSView*)handle;
    [view setNeedsDisplay:YES];
}

} // namespace hammond::vst3
