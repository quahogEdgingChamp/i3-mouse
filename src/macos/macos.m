/* macOS backend: a Quartz event tap reads the keyboard, synthetic Quartz events
 * move and click, and borderless transparent windows draw the overlay. It also
 * keeps the tap healthy (permission changes, Secure Input, sleep, lock screen)
 * and offers the user interface in ui/ the services listed in app.h.
 * Needs the Accessibility permission (System Settings > Privacy & Security; the
 * list is named "Device Control and Data Access" since macOS 27). */
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#import <Cocoa/Cocoa.h>
#import <IOKit/IOKitLib.h>
#import <QuartzCore/QuartzCore.h>

#include <fcntl.h>
#include <notify.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../engine.h"
#include "../platform.h"
#include "../version.h"
#include "app.h"

/* ------------------------------------------------------------------ keys */

static const struct { int code; keyid key; } KEYMAP[] = {
    {0x00, KEY_A}, {0x01, KEY_S}, {0x02, KEY_D}, {0x03, KEY_F}, {0x04, KEY_H},
    {0x05, KEY_G}, {0x06, KEY_Z}, {0x07, KEY_X}, {0x08, KEY_C}, {0x09, KEY_V},
    {0x0B, KEY_B}, {0x0C, KEY_Q}, {0x0D, KEY_W}, {0x0E, KEY_E}, {0x0F, KEY_R},
    {0x10, KEY_Y}, {0x11, KEY_T}, {0x12, KEY_1}, {0x13, KEY_2}, {0x14, KEY_3},
    {0x15, KEY_4}, {0x16, KEY_6}, {0x17, KEY_5}, {0x18, KEY_EQUAL}, {0x19, KEY_9},
    {0x1A, KEY_7}, {0x1B, KEY_MINUS}, {0x1C, KEY_8}, {0x1D, KEY_0},
    {0x1E, KEY_RBRACKET}, {0x1F, KEY_O}, {0x20, KEY_U}, {0x21, KEY_LBRACKET},
    {0x22, KEY_I}, {0x23, KEY_P}, {0x24, KEY_RETURN}, {0x25, KEY_L}, {0x26, KEY_J},
    {0x27, KEY_APOSTROPHE}, {0x28, KEY_K}, {0x29, KEY_SEMICOLON},
    {0x2A, KEY_BACKSLASH}, {0x2B, KEY_COMMA}, {0x2C, KEY_SLASH}, {0x2D, KEY_N},
    {0x2E, KEY_M}, {0x2F, KEY_PERIOD}, {0x30, KEY_TAB}, {0x31, KEY_SPACE},
    {0x32, KEY_GRAVE}, {0x33, KEY_BACKSPACE}, {0x35, KEY_ESCAPE},
    {0x36, KEY_RSUPER}, {0x37, KEY_LSUPER}, {0x38, KEY_LSHIFT}, {0x39, KEY_CAPSLOCK},
    {0x3A, KEY_LALT}, {0x3B, KEY_LCTRL}, {0x3C, KEY_RSHIFT}, {0x3D, KEY_RALT},
    {0x3E, KEY_RCTRL}, {0x4C, KEY_RETURN},
    {0x60, KEY_F5}, {0x61, KEY_F6}, {0x62, KEY_F7}, {0x63, KEY_F3}, {0x64, KEY_F8},
    {0x65, KEY_F9}, {0x67, KEY_F11}, {0x6D, KEY_F10}, {0x6F, KEY_F12},
    {0x73, KEY_HOME}, {0x74, KEY_PAGEUP}, {0x75, KEY_DELETE}, {0x76, KEY_F4},
    {0x77, KEY_END}, {0x78, KEY_F2}, {0x79, KEY_PAGEDOWN}, {0x7A, KEY_F1},
    {0x7B, KEY_LEFT}, {0x7C, KEY_RIGHT}, {0x7D, KEY_DOWN}, {0x7E, KEY_UP},
};

static keyid map_key(int code)
{
    for (size_t i = 0; i < sizeof KEYMAP / sizeof KEYMAP[0]; i++)
        if (KEYMAP[i].code == code) return KEYMAP[i].key;
    return KEY_NONE;
}

/* Is the key down right now? Asks the session's key state, not our event
 * stream, so it is right even when a key-up never reached the tap. The combined
 * state also counts keys that remappers post as events. */
static bool key_is_down(keyid k)
{
    for (size_t i = 0; i < sizeof KEYMAP / sizeof KEYMAP[0]; i++)
        if (KEYMAP[i].key == k &&
            CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState, (CGKeyCode)KEYMAP[i].code))
            return true;
    return false;
}

/* Device-dependent modifier bits (IOKit NX_DEVICE*KEYMASK): tell left from right. */
static uint64_t side_mask(keyid k)
{
    switch (k) {
    case KEY_LCTRL:  return 0x00000001;
    case KEY_LSHIFT: return 0x00000002;
    case KEY_RSHIFT: return 0x00000004;
    case KEY_LSUPER: return 0x00000008;
    case KEY_RSUPER: return 0x00000010;
    case KEY_LALT:   return 0x00000020;
    case KEY_RALT:   return 0x00000040;
    case KEY_RCTRL:  return 0x00002000;
    default: return 0;
    }
}

static uint64_t generic_mask(keyid k)
{
    switch (key_modifier_bit(k)) {
    case MOD_SHIFT: return kCGEventFlagMaskShift;
    case MOD_CTRL:  return kCGEventFlagMaskControl;
    case MOD_ALT:   return kCGEventFlagMaskAlternate;
    case MOD_SUPER: return kCGEventFlagMaskCommand;
    default: return 0;
    }
}

static unsigned mods_from_flags(CGEventFlags f)
{
    unsigned m = 0;
    if (f & kCGEventFlagMaskShift) m |= MOD_SHIFT;
    if (f & kCGEventFlagMaskControl) m |= MOD_CTRL;
    if (f & kCGEventFlagMaskAlternate) m |= MOD_ALT;
    if (f & kCGEventFlagMaskCommand) m |= MOD_SUPER;
    return m;
}

static CGEventFlags flags_from_mods(unsigned m)
{
    CGEventFlags f = 0;
    if (m & MOD_SHIFT) f |= kCGEventFlagMaskShift;
    if (m & MOD_CTRL) f |= kCGEventFlagMaskControl;
    if (m & MOD_ALT) f |= kCGEventFlagMaskAlternate;
    if (m & MOD_SUPER) f |= kCGEventFlagMaskCommand;
    return f;
}

static CFMachPortRef tap;
static CFRunLoopSourceRef tap_source;
static void resync_keys(void);
static bool modstate[KEY_COUNT];

static bool paused;
static bool front_excluded;
static app_key_fn capture_fn;
static bool capture_swallow;

static void leave_modes(void)
{
    if (engine_mode() != MODE_DEFAULT) engine_enter_mode(MODE_DEFAULT);
}

static CGEventRef tap_cb(CGEventTapProxy proxy, CGEventType type, CGEventRef ev, void *ctx)
{
    (void)proxy; (void)ctx;
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
        if (tap) CGEventTapEnable(tap, true);
        leave_modes();                 /* keys may have slipped past while it was off */
        resync_keys();
        return ev;
    }
    if (type != kCGEventKeyDown && type != kCGEventKeyUp && type != kCGEventFlagsChanged) return ev;

    int code = (int)CGEventGetIntegerValueField(ev, kCGKeyboardEventKeycode);
    CGEventFlags flags = CGEventGetFlags(ev);
    unsigned mods = mods_from_flags(flags);
    keyid k = map_key(code);

    if (type == kCGEventFlagsChanged) {
        if (!key_is_modifier(k)) return ev;          /* caps lock, fn */
        bool down = (flags & side_mask(k)) != 0;
        /* some remappers drop the side bits; fall back to the generic flag */
        if (!(flags & 0x207f)) down = (flags & generic_mask(k)) != 0;
        if (down == modstate[k]) return ev;
        modstate[k] = down;
        if (capture_fn) { capture_fn(k, mods, down, code); return ev; }
        if (paused) return ev;
        input_key(k, mods, down, false, code);
        return ev;
    }
    bool down = type == kCGEventKeyDown;
    bool repeat = CGEventGetIntegerValueField(ev, kCGKeyboardEventAutorepeat) != 0;
    if (capture_fn) {
        if (!repeat) capture_fn(k, mods, down, code);
        return capture_swallow ? NULL : ev;
    }
    if (paused || (front_excluded && engine_mode() == MODE_DEFAULT)) return ev;
    return input_key(k, mods, down, repeat, code) ? NULL : ev;
}

/* ------------------------------------------------------------------ pointer */

static CGEventSourceRef src;
static double scroll_rx, scroll_ry;   /* sub-pixel scroll carried to the next event */

int plat_screens(prect *out, int max)
{
    CGDirectDisplayID ids[16];
    uint32_t n = 0;
    if (CGGetActiveDisplayList(16, ids, &n) != kCGErrorSuccess || !n) return 0;
    CGDirectDisplayID main = CGMainDisplayID();
    int k = 0;
    for (int pass = 0; pass < 2; pass++)
        for (uint32_t i = 0; i < n && k < max; i++) {
            if ((ids[i] == main) != (pass == 0)) continue;
            CGRect b = CGDisplayBounds(ids[i]);
            out[k++] = (prect){b.origin.x, b.origin.y, b.size.width, b.size.height};
        }
    return k;
}

void plat_cursor(double *x, double *y)
{
    CGEventRef e = CGEventCreate(NULL);
    CGPoint p = CGEventGetLocation(e);
    CFRelease(e);
    *x = p.x;
    *y = p.y;
}

void plat_move(double x, double y, unsigned buttons, unsigned mods)
{
    double ox, oy;
    plat_cursor(&ox, &oy);
    CGEventType t = kCGEventMouseMoved;
    CGMouseButton b = kCGMouseButtonLeft;
    if (buttons & (1u << BTN_LEFT)) t = kCGEventLeftMouseDragged;
    else if (buttons & (1u << BTN_RIGHT)) { t = kCGEventRightMouseDragged; b = kCGMouseButtonRight; }
    else if (buttons & (1u << BTN_MIDDLE)) { t = kCGEventOtherMouseDragged; b = kCGMouseButtonCenter; }
    CGEventRef e = CGEventCreateMouseEvent(src, t, CGPointMake(x, y), b);
    CGEventSetIntegerValueField(e, kCGMouseEventDeltaX, (int64_t)lround(x - ox));
    CGEventSetIntegerValueField(e, kCGMouseEventDeltaY, (int64_t)lround(y - oy));
    CGEventSetFlags(e, flags_from_mods(mods));
    CGEventPost(kCGHIDEventTap, e);
    CFRelease(e);
}

void plat_button(int button, bool down, int clicks, double x, double y, unsigned mods)
{
    static const CGEventType DOWN[] = {kCGEventLeftMouseDown, kCGEventRightMouseDown, kCGEventOtherMouseDown};
    static const CGEventType UP[] = {kCGEventLeftMouseUp, kCGEventRightMouseUp, kCGEventOtherMouseUp};
    static const CGMouseButton BTN[] = {kCGMouseButtonLeft, kCGMouseButtonRight, kCGMouseButtonCenter};
    CGEventRef e = CGEventCreateMouseEvent(src, down ? DOWN[button] : UP[button], CGPointMake(x, y), BTN[button]);
    CGEventSetIntegerValueField(e, kCGMouseEventClickState, clicks);
    CGEventSetFlags(e, flags_from_mods(mods));
    CGEventPost(kCGHIDEventTap, e);
    CFRelease(e);
}

void plat_scroll(double dx, double dy, unsigned mods)
{
    /* Quartz: positive wheel values scroll up / left, i.e. show content above */
    scroll_ry -= dy;
    scroll_rx -= dx;
    int32_t iy = (int32_t)scroll_ry, ix = (int32_t)scroll_rx;
    if (!iy && !ix) return;
    scroll_ry -= iy;
    scroll_rx -= ix;
    CGEventRef e = CGEventCreateScrollWheelEvent2(src, kCGScrollEventUnitPixel, 2, iy, ix, 0);
    CGEventSetIntegerValueField(e, kCGScrollWheelEventIsContinuous, 1);
    CGEventSetFlags(e, flags_from_mods(mods));
    CGEventPost(kCGHIDEventTap, e);
    CFRelease(e);
}

double plat_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

double plat_double_click_interval(void) { return [NSEvent doubleClickInterval]; }

void plat_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

/* ------------------------------------------------------------------ overlay */

static NSColor *rgba(uint32_t c)
{
    return [NSColor colorWithSRGBRed:((c >> 24) & 0xff) / 255.0 green:((c >> 16) & 0xff) / 255.0
                                blue:((c >> 8) & 0xff) / 255.0 alpha:(c & 0xff) / 255.0];
}

static double primary_height(void)
{
    return CGDisplayBounds(CGMainDisplayID()).size.height;
}

/* Quartz global rect (top-left origin) to Cocoa screen rect (bottom-left origin). */
static NSRect to_cocoa(CGRect r)
{
    return NSMakeRect(r.origin.x, primary_height() - r.origin.y - r.size.height, r.size.width, r.size.height);
}

static overlay_t ov;          /* last overlay state from the engine */
static char ov_typed[8];

@interface RingView : NSView
@end
@implementation RingView
- (void)drawRect:(NSRect)dirty
{
    (void)dirty;
    const config *c = engine_config();
    NSRect r = NSInsetRect(self.bounds, 2, 2);
    NSBezierPath *p = [NSBezierPath bezierPathWithOvalInRect:r];
    p.lineWidth = 2.5;
    NSColor *col = rgba(ov.dragging ? c->color_indicator_drag : c->color_indicator);
    if (ov.dragging) {
        [[col colorWithAlphaComponent:0.35] setFill];
        [p fill];
    }
    [col setStroke];
    [p stroke];
}
@end

@interface ScreenView : NSView
@property CGRect cgBounds;    /* this display, in Quartz global coordinates */
@end
@implementation ScreenView
- (BOOL)isFlipped { return YES; }

- (void)drawLabel:(NSString *)text at:(NSPoint)pt size:(double)size color:(NSColor *)color
{
    NSDictionary *a = @{NSFontAttributeName: [NSFont monospacedSystemFontOfSize:size weight:NSFontWeightBold],
                        NSForegroundColorAttributeName: color};
    NSSize s = [text sizeWithAttributes:a];
    [text drawAtPoint:NSMakePoint(pt.x - s.width / 2, pt.y - s.height / 2) withAttributes:a];
}

- (void)drawRect:(NSRect)dirty
{
    (void)dirty;
    const config *c = engine_config();
    CGRect b = self.cgBounds;

    if (ov.grid) {
        CGRect g = CGRectMake(ov.grid_rect.x - b.origin.x, ov.grid_rect.y - b.origin.y, ov.grid_rect.w, ov.grid_rect.h);
        NSColor *col = rgba(c->color_grid);
        /* dim everything outside the area */
        NSBezierPath *dim = [NSBezierPath bezierPathWithRect:self.bounds];
        [dim appendBezierPathWithRect:g];
        dim.windingRule = NSWindingRuleEvenOdd;
        [[NSColor colorWithWhite:0 alpha:0.25] setFill];
        [dim fill];
        if (CGRectIntersectsRect(g, self.bounds)) {
            [[col colorWithAlphaComponent:0.08] setFill];
            NSRectFillUsingOperation(g, NSCompositingOperationSourceOver);
            [col setStroke];
            NSBezierPath *frame = [NSBezierPath bezierPathWithRect:NSInsetRect(g, 1, 1)];
            frame.lineWidth = 2;
            [frame stroke];
            NSBezierPath *cross = [NSBezierPath bezierPath];
            [cross moveToPoint:NSMakePoint(CGRectGetMidX(g), g.origin.y)];
            [cross lineToPoint:NSMakePoint(CGRectGetMidX(g), CGRectGetMaxY(g))];
            [cross moveToPoint:NSMakePoint(g.origin.x, CGRectGetMidY(g))];
            [cross lineToPoint:NSMakePoint(CGRectGetMaxX(g), CGRectGetMidY(g))];
            cross.lineWidth = 1;
            [[col colorWithAlphaComponent:0.7] setStroke];
            [cross stroke];
            if (g.size.width > 120 && g.size.height > 120) {
                double fs = fmin(28, fmax(12, fmin(g.size.width, g.size.height) / 12));
                NSColor *lc = [col colorWithAlphaComponent:0.9];
                [self drawLabel:@"H" at:NSMakePoint(g.origin.x + g.size.width * 0.25, CGRectGetMidY(g) - fs) size:fs color:lc];
                [self drawLabel:@"L" at:NSMakePoint(g.origin.x + g.size.width * 0.75, CGRectGetMidY(g) - fs) size:fs color:lc];
                [self drawLabel:@"K" at:NSMakePoint(CGRectGetMidX(g) + fs, g.origin.y + g.size.height * 0.25) size:fs color:lc];
                [self drawLabel:@"J" at:NSMakePoint(CGRectGetMidX(g) + fs, g.origin.y + g.size.height * 0.75) size:fs color:lc];
            }
        }
    }

    if (ov.nhints) {
        size_t tl = strlen(ov_typed);
        NSFont *font = [NSFont monospacedSystemFontOfSize:c->hint_font_size weight:NSFontWeightBold];
        NSDictionary *fg = @{NSFontAttributeName: font, NSForegroundColorAttributeName: rgba(c->color_hint_fg)};
        NSDictionary *typed = @{NSFontAttributeName: font, NSForegroundColorAttributeName: rgba(c->color_hint_typed)};
        NSColor *bg = rgba(c->color_hint_bg);
        for (int i = 0; i < ov.nhints; i++) {
            const hint_t *h = &ov.hints[i];
            if (strncmp(h->label, ov_typed, tl)) continue;
            if (!CGRectContainsPoint(b, CGPointMake(h->x, h->y))) continue;
            NSString *label = [[NSString stringWithUTF8String:h->label] uppercaseString];
            NSMutableAttributedString *s = [[NSMutableAttributedString alloc] initWithString:label attributes:fg];
            [s setAttributes:typed range:NSMakeRange(0, MIN(tl, label.length))];
            NSSize sz = s.size;
            NSRect box = NSMakeRect(h->x - b.origin.x - sz.width / 2 - 5, h->y - b.origin.y - sz.height / 2 - 2,
                                    sz.width + 10, sz.height + 4);
            [bg setFill];
            [[NSBezierPath bezierPathWithRoundedRect:box xRadius:4 yRadius:4] fill];
            [s drawAtPoint:NSMakePoint(box.origin.x + 5, box.origin.y + 2)];
        }
    }
}
@end

static NSWindow *ring;
static NSMutableArray<NSWindow *> *screen_windows;

static NSWindow *make_window(NSRect frame, NSView *view)
{
    NSWindow *w = [[NSWindow alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless
                                                backing:NSBackingStoreBuffered defer:NO];
    w.opaque = NO;
    w.backgroundColor = NSColor.clearColor;
    w.hasShadow = NO;
    w.ignoresMouseEvents = YES;
    w.level = NSScreenSaverWindowLevel;
    w.releasedWhenClosed = NO;
    w.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorStationary |
                           NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorIgnoresCycle;
    w.contentView = view;
    return w;
}

static void rebuild_screen_windows(void)
{
    for (NSWindow *w in screen_windows) [w orderOut:nil];
    [screen_windows removeAllObjects];
    CGDirectDisplayID ids[16];
    uint32_t n = 0;
    CGGetActiveDisplayList(16, ids, &n);
    for (uint32_t i = 0; i < n; i++) {
        CGRect b = CGDisplayBounds(ids[i]);
        ScreenView *v = [[ScreenView alloc] initWithFrame:NSMakeRect(0, 0, b.size.width, b.size.height)];
        v.cgBounds = b;
        [screen_windows addObject:make_window(to_cocoa(b), v)];
    }
}

void plat_overlay(const overlay_t *o)
{
    bool big_changed = o->visible != ov.visible || o->nhints != ov.nhints || o->grid != ov.grid ||
                       memcmp(&o->grid_rect, &ov.grid_rect, sizeof ov.grid_rect) ||
                       strcmp(o->typed ? o->typed : "", ov_typed);
    bool drag_changed = o->dragging != ov.dragging;
    ov = *o;
    snprintf(ov_typed, sizeof ov_typed, "%s", o->typed ? o->typed : "");
    ov.typed = ov_typed;

    double size = engine_config()->indicator_size;
    if (ov.visible && ov.indicator) {
        NSRect f = to_cocoa(CGRectMake(ov.cx - size / 2, ov.cy - size / 2, size, size));
        if (!NSEqualSizes(ring.frame.size, f.size)) [ring setFrame:f display:NO];
        else [ring setFrameOrigin:f.origin];
        if (drag_changed || !ring.visible) ring.contentView.needsDisplay = YES;
        if (!ring.visible) [ring orderFrontRegardless];
    } else if (ring.visible) {
        [ring orderOut:nil];
    }

    if (!big_changed) return;
    bool show_big = ov.visible && (ov.nhints || ov.grid);
    if (show_big && !screen_windows.count) rebuild_screen_windows();
    for (NSWindow *w in screen_windows) {
        if (show_big) {
            w.contentView.needsDisplay = YES;
            [w orderFrontRegardless];
        } else {
            [w orderOut:nil];
        }
    }
    if (show_big) [ring orderFrontRegardless];   /* keep the ring above the hints */
}

/* ------------------------------------------------------------------ loop */

static NSTimer *ticker;

void plat_ticks(bool on)
{
    if (on && !ticker) {
        static unsigned n;
        ticker = [NSTimer timerWithTimeInterval:1.0 / 120 repeats:YES block:^(NSTimer *t) {
            (void)t;
            /* ~10 times a second; the selftest's keys are not real keys */
            if (++n % 12 == 0 && !app_selftest) engine_sync_keys(key_is_down);
            engine_tick(plat_now());
        }];
        [[NSRunLoop mainRunLoop] addTimer:ticker forMode:NSRunLoopCommonModes];
    } else if (!on && ticker) {
        [ticker invalidate];
        ticker = nil;
    }
}

void plat_quit(void)
{
    engine_shutdown();
    exit(0);
}

/* ------------------------------------------------------------------ the tap */

static bool keys_only_mode;

static bool start_tap(void)
{
    if (tap) return true;
    CGEventMask mask = CGEventMaskBit(kCGEventKeyDown) | CGEventMaskBit(kCGEventKeyUp) |
                       CGEventMaskBit(kCGEventFlagsChanged);
    tap = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap,
                           keys_only_mode ? kCGEventTapOptionListenOnly : kCGEventTapOptionDefault,
                           mask, tap_cb, NULL);
    if (!tap) return false;
    tap_source = CFMachPortCreateRunLoopSource(NULL, tap, 0);
    CFRunLoopAddSource(CFRunLoopGetMain(), tap_source, kCFRunLoopCommonModes);
    CGEventTapEnable(tap, true);
    return true;
}

/* Removing the tap at once matters: an active tap left behind after the
 * permission is revoked can stall all input (Apple forums thread 844416). */
static void stop_tap(void)
{
    if (!tap) return;
    leave_modes();
    CGEventTapEnable(tap, false);
    CFRunLoopRemoveSource(CFRunLoopGetMain(), tap_source, kCFRunLoopCommonModes);
    CFMachPortInvalidate(tap);
    CFRelease(tap_source);
    CFRelease(tap);
    tap = NULL;
    tap_source = NULL;
}

/* Modifier state from the hardware, after a stretch in which we saw no events. */
static void resync_keys(void)
{
    if (app_selftest) return;
    for (int k = KEY_LSHIFT; k <= KEY_RSUPER; k++) modstate[k] = key_is_down((keyid)k);
    engine_sync_keys(key_is_down);
}

static void revive_tap(void)
{
    if (tap && !CGEventTapIsEnabled(tap)) CGEventTapEnable(tap, true);
    resync_keys();
}

static bool ui_ready;

static void ui(int event)
{
    if (ui_ready) ui_event(event);
}

static bool was_trusted;
static void selftest_next_later(void);

/* The permission can come and go at any time: start or drop the tap to match. */
static void check_permission(void)
{
    bool granted = AXIsProcessTrusted();
    if (granted) start_tap();
    else stop_tap();
    bool now = tap != NULL;
    if (now == was_trusted) return;
    was_trusted = now;
    if (now) resync_keys();            /* keys changed while we could not see them */
    plat_log(now ? "i3-mouse: permission granted, running.\n" : "i3-mouse: no Accessibility permission, keys pass through.\n");
    if (now && app_selftest) selftest_next_later();
    ui(APP_EVENT_PERMISSION);
}

bool app_trusted(void) { return tap != NULL; }

void app_open_permission_pane(void)
{
    NSURL *u = [NSURL URLWithString:@"x-apple.systempreferences:com.apple.settings.PrivacySecurity.extension?Privacy_Accessibility"];
    if (![[NSWorkspace sharedWorkspace] openURL:u])
        [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"]];
}

void app_request_permission(void)
{
    /* the system prompt adds us to the list (switched off); it shows only once */
    NSDictionary *opts = @{(__bridge NSString *)kAXTrustedCheckOptionPrompt: @YES};
    if (!AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)opts)) app_open_permission_pane();
    check_permission();
}

/* ------------------------------------------------------------------ Secure Input */

static bool secure_on;
static char secure_owner[128];

static int secure_input_pid(void)
{
    int pid = 0;
    io_registry_entry_t root = IORegistryGetRootEntry(kIOMainPortDefault);
    if (!root) return 0;
    CFTypeRef users = IORegistryEntryCreateCFProperty(root, CFSTR("IOConsoleUsers"), kCFAllocatorDefault, 0);
    IOObjectRelease(root);
    if (users && CFGetTypeID(users) == CFArrayGetTypeID()) {
        for (CFIndex i = 0; i < CFArrayGetCount(users) && !pid; i++) {
            CFDictionaryRef d = CFArrayGetValueAtIndex(users, i);
            if (CFGetTypeID(d) != CFDictionaryGetTypeID()) continue;
            CFNumberRef n = CFDictionaryGetValue(d, CFSTR("kCGSSessionSecureInputPID"));
            if (n && CFGetTypeID(n) == CFNumberGetTypeID()) CFNumberGetValue(n, kCFNumberIntType, &pid);
        }
    }
    if (users) CFRelease(users);
    return pid;
}

static void check_secure_input(void)
{
    bool on = IsSecureEventInputEnabled();
    if (on == secure_on) return;
    secure_on = on;
    secure_owner[0] = 0;
    if (on) {
        int pid = secure_input_pid();
        NSRunningApplication *a = pid > 0 ? [NSRunningApplication runningApplicationWithProcessIdentifier:pid] : nil;
        if (a.localizedName) snprintf(secure_owner, sizeof secure_owner, "%s", a.localizedName.UTF8String);
        leave_modes();                 /* no keys will reach us to leave it otherwise */
        plat_log("i3-mouse: Secure Input is on%s%s; keys can't reach i3-mouse\n",
                 secure_owner[0] ? ", held by " : "", secure_owner);
    } else {
        resync_keys();
    }
    ui(APP_EVENT_SECURE_INPUT);
}

bool app_secure_input(void) { return secure_on; }
const char *app_secure_input_owner(void) { return secure_owner; }

/* ------------------------------------------------------------------ apps, pause */

static char front_id[256];

static void update_front_excluded(void)
{
    const config *c = engine_config();
    bool ex = false;
    for (int i = 0; i < c->nexclude_apps && front_id[0]; i++)
        if (!strcasecmp(c->exclude_apps[i], front_id)) ex = true;
    bool changed = ex != front_excluded;
    front_excluded = ex;
    if (ex) leave_modes();
    if (changed) resync_keys();        /* the engine missed keys while the app had them */
}

const char *app_front_app(void) { return front_id; }
bool app_front_excluded(void) { return front_excluded; }

bool app_paused(void) { return paused; }

void app_set_paused(bool p)
{
    if (p == paused) return;
    paused = p;
    if (p) leave_modes();
    else resync_keys();
    plat_log(p ? "i3-mouse: paused\n" : "i3-mouse: resumed\n");
    ui(APP_EVENT_PAUSED);
}

void app_enter_mode(const char *name)
{
    int m = config_mode_index(engine_config(), name);
    if (paused) app_set_paused(false);
    engine_enter_mode(m < 0 ? MODE_DEFAULT : m);
}

void app_capture_keys(app_key_fn fn, bool swallow)
{
    if (fn) leave_modes();
    capture_fn = fn;
    capture_swallow = swallow;
    if (!fn) resync_keys();
}

const char *app_version(void) { return I3M_VERSION; }

void app_quit(void) { plat_quit(); }

/* ------------------------------------------------------------------ startup */

static void selftest_next(void)
{
    double wait = selftest_step();
    if (wait < 0) {
        engine_shutdown();
        exit(selftest_failures() ? 1 : 0);
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(wait * NSEC_PER_SEC)), dispatch_get_main_queue(),
                   ^{ selftest_next(); });
}

static void selftest_next_later(void)
{
    dispatch_async(dispatch_get_main_queue(), ^{ selftest_next(); });
}

static dispatch_source_t signal_source(int sig, void (^handler)(void))
{
    signal(sig, SIG_IGN);
    dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, (uintptr_t)sig, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(s, handler);
    dispatch_resume(s);
    return s;
}

/* stderr goes to ~/Library/Logs/i3-mouse.log when the app was opened from
 * Finder, Spotlight or at login (launchd is the parent), not from a shell. */
static void log_to_file(void)
{
    if (isatty(STDERR_FILENO) || getppid() != 1) return;
    NSString *dir = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Logs"];
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
    NSString *path = [dir stringByAppendingPathComponent:@"i3-mouse.log"];
    struct stat st;
    if (stat(path.fileSystemRepresentation, &st) == 0 && st.st_size > 1024 * 1024) {
        NSString *old = [path stringByAppendingString:@".1"];
        rename(path.fileSystemRepresentation, old.fileSystemRepresentation);
    }
    if (freopen(path.fileSystemRepresentation, "a", stderr)) setvbuf(stderr, NULL, _IOLBF, 0);
    time_t t = time(NULL);
    char when[64];
    strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", localtime(&t));
    fprintf(stderr, "---- i3-mouse %s started %s\n", I3M_VERSION, when);
}

#define REOPEN_NOTE @"local.i3mouse.reopen"

/* One copy at a time: a second launch asks the first to show itself, then exits. */
static bool claim_single_instance(void)
{
    NSString *dir = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Caches"];
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
    NSString *path = [dir stringByAppendingPathComponent:@"local.i3mouse.lock"];
    int fd = open(path.fileSystemRepresentation, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return true;
    if (flock(fd, LOCK_EX | LOCK_NB) == 0) return true;   /* held until we exit */
    close(fd);
    [[NSDistributedNotificationCenter defaultCenter] postNotificationName:REOPEN_NOTE object:nil userInfo:nil
                                                       deliverImmediately:YES];
    return false;
}

static void on_engine_event(int event)
{
    if (event == ENGINE_EVENT_CONFIG) update_front_excluded();
    ui(event);
}

static void observe(NSNotificationCenter *nc, NSNotificationName name, void (^block)(NSNotification *))
{
    [nc addObserverForName:name object:nil queue:[NSOperationQueue mainQueue] usingBlock:block];
}

int plat_main(bool keys_only)
{
    @autoreleasepool {
        keys_only_mode = keys_only;
        if (!keys_only && !app_selftest && !claim_single_instance()) {
            fprintf(stderr, "i3-mouse is already running; showing it.\n");
            return 0;
        }
        if (!keys_only) log_to_file();

        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];

        src = CGEventSourceCreate(kCGEventSourceStateHIDSystemState);
        CGEventSourceSetLocalEventsSuppressionInterval(src, 0);

        static dispatch_source_t sigs[3];
        sigs[0] = signal_source(SIGINT, ^{ plat_quit(); });
        sigs[1] = signal_source(SIGTERM, ^{ plat_quit(); });
        sigs[2] = signal_source(SIGHUP, ^{ engine_reload(); });

        screen_windows = [NSMutableArray array];
        ring = make_window(NSMakeRect(0, 0, 22, 22), [[RingView alloc] initWithFrame:NSMakeRect(0, 0, 22, 22)]);

        NSNotificationCenter *ws = [[NSWorkspace sharedWorkspace] notificationCenter];
        observe([NSNotificationCenter defaultCenter], NSApplicationDidChangeScreenParametersNotification, ^(NSNotification *n) {
            (void)n;
            rebuild_screen_windows();
            if (ov.visible && (ov.nhints || ov.grid))
                for (NSWindow *w in screen_windows) {
                    w.contentView.needsDisplay = YES;
                    [w orderFrontRegardless];
                }
        });
        if (!keys_only) {
            engine_set_listener(on_engine_event);

            /* sleep, lock and wake: leave modes before, revive the tap after (AltTab does the same) */
            void (^sleepy)(NSNotification *) = ^(NSNotification *n) { (void)n; leave_modes(); };
            void (^awake)(NSNotification *) = ^(NSNotification *n) {
                (void)n;
                revive_tap();
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ revive_tap(); });
            };
            observe(ws, NSWorkspaceWillSleepNotification, sleepy);
            observe(ws, NSWorkspaceScreensDidSleepNotification, sleepy);
            observe(ws, NSWorkspaceSessionDidResignActiveNotification, sleepy);
            observe(ws, NSWorkspaceDidWakeNotification, awake);
            observe(ws, NSWorkspaceScreensDidWakeNotification, awake);
            observe(ws, NSWorkspaceSessionDidBecomeActiveNotification, awake);
            NSDistributedNotificationCenter *dn = [NSDistributedNotificationCenter defaultCenter];
            [dn addObserverForName:@"com.apple.screenIsLocked" object:nil queue:[NSOperationQueue mainQueue] usingBlock:sleepy];
            [dn addObserverForName:@"com.apple.screenIsUnlocked" object:nil queue:[NSOperationQueue mainQueue] usingBlock:awake];
            [dn addObserverForName:REOPEN_NOTE object:nil queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification *n) {
                (void)n;
                ui(APP_EVENT_REOPEN);
            }];

            observe(ws, NSWorkspaceDidActivateApplicationNotification, ^(NSNotification *n) {
                NSRunningApplication *a = n.userInfo[NSWorkspaceApplicationKey];
                snprintf(front_id, sizeof front_id, "%s", a.bundleIdentifier.UTF8String ?: "");
                update_front_excluded();
            });
            NSRunningApplication *front = [[NSWorkspace sharedWorkspace] frontmostApplication];
            snprintf(front_id, sizeof front_id, "%s", front.bundleIdentifier.UTF8String ?: "");
            update_front_excluded();
        }

        /* the permission: a TCC change notification reacts within milliseconds, the
         * timer catches anything it misses; Secure Input has no notification */
        static int tcc_token;
        notify_register_dispatch("com.apple.tcc.access.changed", &tcc_token, dispatch_get_main_queue(), ^(int t) {
            (void)t;
            check_permission();
        });
        [NSTimer scheduledTimerWithTimeInterval:1 repeats:YES block:^(NSTimer *t) {
            (void)t;
            check_permission();
            if (!keys_only) check_secure_input();
            if (tap && !CGEventTapIsEnabled(tap)) CGEventTapEnable(tap, true);
        }];

        /* the permission first, so the UI starts with the true state */
        if (AXIsProcessTrusted()) {
            check_permission();
            if (!keys_only && !app_selftest)
                fprintf(stderr, "i3-mouse: running. Press your activation key ($mod+m by default).\n");
        } else {
            if (keys_only || app_selftest) {
                NSDictionary *opts = @{(__bridge NSString *)kAXTrustedCheckOptionPrompt: @YES};
                AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)opts);
            }
            fprintf(stderr,
                    "i3-mouse needs the Accessibility permission.\n"
                    "System Settings > Privacy & Security > Accessibility (named \"Device Control and\n"
                    "Data Access\" since macOS 27): turn on the app that runs\n"
                    "i3-mouse (your terminal, or i3-mouse.app). Waiting for it...\n");
            check_permission();
        }
        if (!keys_only) check_secure_input();
        if (!keys_only && !app_selftest) {
            ui_start();
            ui_ready = true;
        }
        [NSApp run];
    }
    return 0;
}
