// The menu-bar item, and the few things only AppKit can do. Menu choices reach Blood as single bytes
// on a pipe, so the app sleeps until one arrives.
#include <stdatomic.h>
#import <AppKit/AppKit.h>
#import <Quartz/Quartz.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <signal.h>
#import <ServiceManagement/ServiceManagement.h>

/// With BLOODWORK_DRIVE a script uses the app without a window (see ui-webgpu/drive.inc). Then nothing leaves
/// it: what would have happened is written down instead.
bool bloodwork_kept_in(const char *what, const uint8_t *more, uint64_t len) {
    const char *dir = getenv("BLOODWORK_DRIVE");
    if (!dir) return false;
    char at[1024]; snprintf(at, sizeof at, "%s/outside", dir);
    FILE *f = what ? fopen(at, "a") : NULL;
    if (f) { fprintf(f, "%s %.*s\n", what, (int)len, more ? (const char *)more : ""); fclose(f); }
    return true;
}
#define kept_in bloodwork_kept_in
#include <fcntl.h>
#include <errno.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

static int g_pipe[2] = { -1, -1 };
static NSStatusItem *g_item;
static NSMenuItem *g_line, *g_head, *g_mover[6], *g_recent_gap, *g_recent_head, *g_recent[3];
static NSArray<NSString *> *g_moved;
static void fill_movers(void);
static void hear_right_clicks(void);

// Safe on any thread. A full pipe already has a wake in it, so a failed write loses nothing.
static void wake(uint8_t what) { (void)!write(g_pipe[1], &what, 1); }

// Every wake draws the window again, seen or not. While nobody sees it, changes are told together.
#define HUSH_S 30
static atomic_bool g_hush, g_later;

void bloodwork_ui_send(uint8_t what) {
    if (what != 'c' || !atomic_load(&g_hush)) { wake(what); return; }
    if (atomic_exchange(&g_later, true)) return;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, HUSH_S * NSEC_PER_SEC), dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        if (atomic_exchange(&g_later, false)) wake('c');
    });
}

void bloodwork_ui_hush(uint64_t on) {
    atomic_store(&g_hush, on != 0);
    if (!on && atomic_exchange(&g_later, false)) wake('c');
}

int32_t bloodwork_ui_fd(void) {
    if (g_pipe[0] < 0) {
        if (pipe(g_pipe) != 0) return -1;
        for (int i = 0; i < 2; i++) { fcntl(g_pipe[i], F_SETFL, O_NONBLOCK); fcntl(g_pipe[i], F_SETFD, FD_CLOEXEC); }
    }
    return g_pipe[0];
}

uint64_t bloodwork_ui_read(uint8_t *out, uint64_t len) {
    ssize_t n = read(g_pipe[0], out, len);
    return n > 0 ? (uint64_t)n : 0;
}

void bloodwork_ring(void);
#include "growth.inc"

static atomic_bool g_opened, g_asks;
// Its rows are only filled while someone sees them.
static bool g_open;
static NSArray<NSString *> *g_sessions;
static NSString *g_session;
static void fill_recent(void);

static bool g_settings;
static bool is_settings(NSWindow *w) { return (w.styleMask & NSWindowStyleMaskTitled) && [w.title isEqualToString:@"Settings"]; }
static bool is_map(NSWindow *w) { return (w.styleMask & NSWindowStyleMaskTitled) && [w.title isEqualToString:@"Bloodwork"]; }
static bool settings_open(void) { for (NSWindow *w in NSApp.windows) if (w.visible && is_settings(w)) return true; return false; }

@interface BloodworkMenu : NSObject <NSMenuDelegate>
@end
@implementation BloodworkMenu
- (void)pick:(NSMenuItem *)item { bloodwork_ui_send((uint8_t)item.tag); }
// A session's file, or a folder.
- (void)pickNamed:(NSMenuItem *)item { g_session = item.representedObject; bloodwork_ui_send((uint8_t)item.tag); }
// The times in it are as old as the last time it was filled.
- (void)menuDidClose:(NSMenu *)menu { (void)menu; g_open = false; }
- (void)menuWillOpen:(NSMenu *)menu { (void)menu; g_open = true; atomic_store(&g_opened, true); atomic_store(&g_asks, true); bloodwork_ring(); g_over = -1; g_pin = 0; fill_movers(); fill_recent(); }
// Activating the app usually opens the map. Settings asked for in the menu bar come without it.
- (void)pickSettings:(NSMenuItem *)item {
    (void)item;
    g_settings = !NSApp.active;
    for (NSWindow *w in NSApp.windows) if (w.visible && is_settings(w)) [w makeKeyAndOrderFront:nil];
    bloodwork_ui_send('s');
}
- (void)quit:(NSAppleEventDescriptor *)event reply:(NSAppleEventDescriptor *)reply { (void)event; (void)reply; bloodwork_ui_send('q'); }
@end
static BloodworkMenu *g_menu;

uint64_t bloodwork_login(void) { return SMAppService.mainAppService.status == SMAppServiceStatusEnabled; }

void bloodwork_login_toggle(void) { if (kept_in("login item", NULL, 0)) return;
    @autoreleasepool {
        NSError *error = nil;
        SMAppService *app = SMAppService.mainAppService;
        BOOL ok = bloodwork_login() ? [app unregisterAndReturnError:&error] : [app registerAndReturnError:&error];
        if (!ok && error) [[NSAlert alertWithError:error] runModal];
    }
}

#include "update.inc"

static NSMenuItem *add(NSMenu *menu, NSString *title, NSString *key, char what) {
    NSMenuItem *item = [menu addItemWithTitle:title action:@selector(pick:) keyEquivalent:key];
    item.target = g_menu;
    item.tag = what;
    return item;
}

// The ui makes the app's own menu with hiding and quitting. What else belongs there goes above that.
static void fill_app_menu(void) {
    NSMenu *menu = NSApp.mainMenu.itemArray.firstObject.submenu;
    if (!menu) return;
    [menu insertItemWithTitle:@"About Bloodwork" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@"" atIndex:0].target = NSApp;
    NSInteger at = 1;
    if (g_updates) {
        g_update_top = [menu insertItemWithTitle:g_update.title action:@selector(pick:) keyEquivalent:@"" atIndex:at++];
        g_update_top.target = g_menu;
        g_update_top.tag = 'w';
    }
    [menu insertItem:NSMenuItem.separatorItem atIndex:at++];
    NSMenuItem *settings = [menu insertItemWithTitle:@"Settings…" action:@selector(pickSettings:) keyEquivalent:@"," atIndex:at++];
    settings.target = g_menu;
    settings.tag = 's';
    [menu insertItem:NSMenuItem.separatorItem atIndex:at];
    // The ui takes every wish to quit as closing the window, which leaves the menu bar item running.
    NSMenuItem *quit = menu.itemArray.lastObject;
    quit.action = @selector(pick:);
    quit.target = g_menu;
    quit.tag = 'q';
    // From the Dock, from a script, and at logout.
    [NSAppleEventManager.sharedAppleEventManager setEventHandler:g_menu andSelector:@selector(quit:reply:) forEventClass:kCoreEventClass andEventID:kAEQuitApplication];
}

// Asked to end from outside, by `kill` or at logout: quit as the menu does, which saves the index.
// Ignoring them turns off what they do by default; a dispatch source hears them all the same.
static void quit_on_signals(void) {
    static dispatch_source_t sources[2];
    static const int which[2] = { SIGTERM, SIGINT };
    for (int i = 0; i < 2; i++) {
        signal(which[i], SIG_IGN);
        sources[i] = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, (uintptr_t)which[i], 0, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0));
        dispatch_source_set_event_handler(sources[i], ^{ bloodwork_ui_send('q'); });
        dispatch_resume(sources[i]);
    }
}

static NSImage *g_dock;
// In the Dock and in ⌘Tab as long as there's a window, otherwise only in the menu bar.
static void show_in_dock(bool on) {
    NSApplicationActivationPolicy want = on ? NSApplicationActivationPolicyRegular : NSApplicationActivationPolicyAccessory;
    if (NSApp.activationPolicy == want) return;
    [NSApp setActivationPolicy:want];
    // It comes back into the Dock with the icon of the bundle.
    if (on && g_dock) NSApp.applicationIconImage = g_dock;
}

void bloodwork_tray_open(uint64_t window) { if (kept_in(NULL, NULL, 0)) return;
    quit_on_signals();
    @autoreleasepool {
        g_menu = [BloodworkMenu new];
        hear_right_clicks();
        show_in_dock(window != 0);
        g_item = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
        g_item.button.image = icon_of(0, @[], 0);
        g_item.button.imagePosition = NSImageLeading;
        NSMenu *menu = [NSMenu new];
        menu.autoenablesItems = NO;
        // Only when there's something to know, such as how far a scan is.
        g_line = [menu addItemWithTitle:@"" action:nil keyEquivalent:@""];
        g_line.enabled = NO;
        g_line.hidden = YES;
        g_chart = [[BloodworkChart alloc] initWithFrame:NSMakeRect(0, 0, CHART_W, CHART_H)];
        NSMenuItem *chart = [menu addItemWithTitle:@"" action:nil keyEquivalent:@""];
        chart.view = g_chart;
        g_head = [NSMenuItem sectionHeaderWithTitle:@""];
        g_head.hidden = YES;
        [menu addItem:g_head];
        for (int i = 0; i < 6; i++) { g_mover[i] = add(menu, @"", @"", 'z'); g_mover[i].action = @selector(pickNamed:); g_mover[i].hidden = YES; }
        g_recent_gap = NSMenuItem.separatorItem;
        [menu addItem:g_recent_gap];
        g_recent_head = [NSMenuItem sectionHeaderWithTitle:@"Recent sessions"];
        [menu addItem:g_recent_head];
        for (int i = 0; i < 3; i++) { g_recent[i] = add(menu, @"", @"", 'n'); g_recent[i].action = @selector(pickNamed:); }
        fill_recent();
        menu.delegate = g_menu;
        [menu addItem:NSMenuItem.separatorItem];
        add(menu, @"Open Bloodwork", @"", 'o');
        add(menu, @"Settings…", @",", 's').action = @selector(pickSettings:);
        [menu addItem:NSMenuItem.separatorItem];
        g_update = add(menu, @"Check for Updates…", @"", 'w');
        add(menu, @"Quit Bloodwork", @"q", 'q');
        g_item.menu = menu;
        start_updates();
        g_update.hidden = !g_updates;
        fill_app_menu();
        // Tells the version, too.
        if (g_updates) bloodwork_ui_send('u');
        // WebGPU refuses to draw into a window nobody can see, so say when that changes.
        [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidChangeOcclusionStateNotification object:nil queue:nil
            usingBlock:^(NSNotification *note) {
                NSWindow *window = note.object;
                if (is_map(window)) bloodwork_ui_send(window.occlusionState & NSWindowOcclusionStateVisible ? 'v' : 'h');
            }];
        for (NSNotificationName name in @[NSWindowDidEnterFullScreenNotification, NSWindowDidExitFullScreenNotification])
            [NSNotificationCenter.defaultCenter addObserverForName:name object:nil queue:nil usingBlock:^(NSNotification *note) { if (is_map(note.object)) bloodwork_ui_send('v'); }];
        // Opening the app again brings its window back, also when the menu bar has no room for the item.
        [NSNotificationCenter.defaultCenter addObserverForName:NSApplicationDidBecomeActiveNotification object:nil queue:nil
            usingBlock:^(NSNotification *note) { (void)note; bloodwork_ui_send('a'); if (!g_updating && !g_settings && !settings_open()) bloodwork_ui_send('o'); g_settings = false; }];
        [NSNotificationCenter.defaultCenter addObserverForName:NSApplicationDidResignActiveNotification object:nil queue:nil
            usingBlock:^(NSNotification *note) { (void)note; bloodwork_ui_send('i'); }];
        // Logging out or shutting down: save and leave.
        [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:NSWorkspaceWillPowerOffNotification object:nil queue:nil
            usingBlock:^(NSNotification *note) { (void)note; bloodwork_ui_send('q'); }];
        // The window may have appeared before anyone was listening.
        // It takes a moment until macOS knows whether something is in front of it.
        if (!NSApp.active) bloodwork_ui_send('i');
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), dispatch_get_main_queue(), ^{
            for (NSWindow *window in NSApp.windows)
                if (is_map(window)) bloodwork_ui_send(window.occlusionState & NSWindowOcclusionStateVisible ? 'v' : 'h');
        });
        if (getenv("BLOODWORK_TRACE")) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 6 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
                for (NSMenuItem *i in g_item.menu.itemArray) if (!i.hidden) fprintf(stderr, "menu: %s%s | %s\n", i.separatorItem ? "----" : i.view ? "(diagram)" : i.title.UTF8String, i.enabled ? "" : " (grey)", i.toolTip.UTF8String ?: "");
                fprintf(stderr, "menu-bar item: visible=%d frame=%s\n", g_item.visible, NSStringFromRect(g_item.button.window.frame).UTF8String);
            });
        }
    }
}

static NSString *text(const uint8_t *p, uint64_t n) {
    return [[NSString alloc] initWithBytes:p length:n encoding:NSUTF8StringEncoding] ?: @"";
}

// While everything is read, a light runs around the icon. Made once, then only swapped.
static NSTimer *g_scan;
static NSString *g_shown, *g_docked;
static void show_icon(void);
static uint64_t g_shows = 6;
static void set_scanning(bool on) {
    if (!g_item || on == (g_scan != nil)) return;
    g_shown = nil;
    if (!on) { [g_scan invalidate]; g_scan = nil; show_icon(); return; }
    enum { STEPS = 24 };
    static NSMutableArray<NSImage *> *steps;
    if (!steps) { steps = [NSMutableArray new]; for (int i = 0; i < STEPS; i++) [steps addObject:scan_icon((double)i / STEPS, NSColor.blackColor)]; }
    g_item.button.image = steps[0];
    const bool still = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
    __block NSUInteger at = 0;
    g_scan = [NSTimer timerWithTimeInterval:still ? 3600 : 1.0 / 15 repeats:YES block:^(NSTimer *t) { (void)t; g_item.button.image = steps[++at % STEPS]; }];
    g_scan.tolerance = .02;
    // Also while the menu is open.
    [NSRunLoop.mainRunLoop addTimer:g_scan forMode:NSRunLoopCommonModes];
}

void bloodwork_tray_status(const uint8_t *line, uint64_t line_len, uint64_t busy) {
    @autoreleasepool {
        g_line.title = text(line, line_len);
        g_line.hidden = line_len == 0;
        set_scanning(busy != 0);
    }
}

// The icon is about the last day, whatever the diagram shows.
static void show_icon(void) {
    NSArray<NSNumber *> *grown = dots_of(0);
    // A redrawn icon that looks the same would only wake the menu bar.
    NSString *now = [NSString stringWithFormat:@"%ld %lu %@", lround(g_growth.alarm * 50), (unsigned long)g_growth.shortage, [grown componentsJoinedByString:@" "]];
    if (g_item && !g_scan && ![now isEqualToString:g_shown]) { g_shown = now; g_item.button.image = icon_of(g_growth.alarm, grown, g_growth.shortage); }
    if (g_item && ![now isEqualToString:g_docked]) { g_docked = now; NSApp.applicationIconImage = g_dock = dock_icon(g_growth.alarm, grown, g_growth.shortage); }
    NSString *free = g_growth.words.firstObject ?: @"", *more = grown.count == 0 ? @"Nothing grew much lately" : grown.count == 1 ? @"One place grew lately" : [NSString stringWithFormat:@"%lu places grew lately", (unsigned long)grown.count];
    g_item.button.title = g_shows & 1 && free.length ? [@" " stringByAppendingString:free] : @"";
    g_item.button.toolTip = [NSString stringWithFormat:@"%@\n%@", free, more];
    g_item.button.accessibilityLabel = [NSString stringWithFormat:@"Bloodwork, %@. %@.", free, more];
}

static void fill_movers(void);
void bloodwork_tray_growth(const uint8_t *points, uint64_t points_len, int64_t size, double alarm, uint64_t shortage, const uint8_t *said, uint64_t said_len) {
    @autoreleasepool {
        g_growth.points = [NSData dataWithBytes:points length:points_len];
        g_growth.size = size;
        g_growth.alarm = alarm;
        g_growth.shortage = shortage;
        g_growth.words = [text(said, said_len) componentsSeparatedByString:@"\n"];
        show_icon();
        // What's under the pointer may be another time now.
        if (g_over >= 0) fill_movers();
        g_chart.needsDisplay = YES;
    }
}

// A name with its growth on the right, and in small what's to say about it. It's one text on two lines
// because macOS 14 leaves out the subtitle of an item whose title has a style.
static NSAttributedString *mover_title(NSArray<NSString *> *f, bool picked) {
    NSMutableParagraphStyle *how = [NSMutableParagraphStyle new];
    how.tabStops = @[ [[NSTextTab alloc] initWithTextAlignment:NSTextAlignmentRight location:CHART_W - 62 options:@{}] ];
    NSDictionary *font = @{ NSFontAttributeName: [NSFont menuFontOfSize:0] };
    const double room = CHART_W - 62 - 12 - [f[1] sizeWithAttributes:font].width;
    NSString *name = f[0];
    for (NSUInteger n = name.length; n > 1 && [name sizeWithAttributes:font].width > room;)
        name = [[f[0] substringToIndex:[f[0] rangeOfComposedCharacterSequenceAtIndex:--n].location] stringByAppendingString:@"…"];
    NSString *note = f[3].length > 46 ? [NSString stringWithFormat:@"%@…%@", [f[3] substringToIndex:26], [f[3] substringFromIndex:f[3].length - 19]] : f[3];
    NSMutableAttributedString *title = [[NSMutableAttributedString alloc] initWithString:[NSString stringWithFormat:@"%@\t%@", name, f[1]] attributes:@{ NSFontAttributeName: [NSFont menuFontOfSize:0], NSParagraphStyleAttributeName: how }];
    [title addAttribute:NSForegroundColorAttributeName value:picked && [f[1] hasPrefix:@"+"] ? NSColor.systemRedColor : NSColor.secondaryLabelColor range:NSMakeRange(name.length + 1, f[1].length)];
    if (note.length) [title appendAttributedString:[[NSAttributedString alloc] initWithString:[@"\n" stringByAppendingString:note] attributes:@{ NSFontAttributeName: [NSFont menuFontOfSize:NSFont.smallSystemFontSize], NSForegroundColorAttributeName: NSColor.secondaryLabelColor }]];
    return title;
}

// The rows of the list: those of the whole span, or of the piece with `shown` in it. A piece gets as many
// rows as the span has, each as high, so nothing moves while the pointer goes over the diagram.
static NSArray<NSArray<NSString *> *> *rows_in(NSString *list) {
    NSMutableArray *out = [NSMutableArray new];
    for (NSString *line in [list componentsSeparatedByString:@"\n"]) {
        NSArray<NSString *> *f = [line componentsSeparatedByString:@"\t"];
        if (f.count == 6 && out.count < 6) [out addObject:f];
    }
    return out;
}
static NSArray<NSArray<NSString *> *> *list_rows(double shown) {
    static NSArray<NSString *> *none, *blank;
    if (!none) { none = @[@"Nothing by 50 MB or more", @"", @"", @"", @"0", @""]; blank = @[@"", @"", @"", @"", @"0", @""]; }
    NSArray<NSArray<NSString *> *> *all = g_growth.range < (int)g_moved.count ? rows_in(g_moved[(NSUInteger)g_growth.range]) : @[];
    // An empty list would look like a broken one.
    if (!all.count) all = @[none];
    // What came and went isn't in the list of the span, but the pieces need room to say so.
    NSUInteger most = 0;
    if (g_growth.range < (int)g_steps.count) for (NSString *piece in g_steps[(NSUInteger)g_growth.range]) most = MAX(most, rows_in(piece).count);
    while (all.count < MIN(most, 3)) all = [all arrayByAddingObject:@[@"", @"", @"", @" ", @"0", @""]];
    if (shown <= 0) return all;
    double from, to;
    NSString *piece = piece_at(shown, &from, &to);
    NSArray<NSArray<NSString *> *> *some = piece ? rows_in(piece) : @[];
    NSMutableArray<NSArray<NSString *> *> *out = [NSMutableArray new];
    for (NSUInteger i = 0; i < all.count; i++) {
        NSArray<NSString *> *f = i < some.count ? some[i] : i || !piece ? blank : none;
        // A space keeps the second line.
        [out addObject:@[f[0], f[1], f[2], all[i][3].length ? f[3].length ? f[3] : @" " : @"", f[4], f[5]]];
    }
    return out;
}
static NSString *list_head(double shown) {
    double from = 0, to = 0;
    NSString *list = shown > 0 ? piece_at(shown, &from, &to) : g_growth.range < (int)g_moved.count ? g_moved[(NSUInteger)g_growth.range] : nil;
    NSString *const how = g_growth.range ? @"EEEdMMMHHmm" : @"HHmm";
    if (shown > 0 && !list) return [NSString stringWithFormat:@"Nothing recorded for %@", time_text(shown, how)];
    NSArray<NSString *> *head = [[list componentsSeparatedByString:@"\n"].firstObject componentsSeparatedByString:@"\t"];
    if (head.count < 5 || head[0].doubleValue <= 0) return nil;
    if (shown > 0) return [NSString stringWithFormat:@"%@, %@ to %@", head[4], time_text(from, how), time_text(to, [NSCalendar.currentCalendar isDate:[NSDate dateWithTimeIntervalSince1970:from] inSameDayAsDate:[NSDate dateWithTimeIntervalSince1970:to]] ? @"HHmm" : how)];
    NSString *inside = head[1].length ? [@" in " stringByAppendingString:head[1]] : @"";
    return [NSString stringWithFormat:@"Changed most%@ since %@", inside, time_text(head[0].doubleValue, [NSCalendar.currentCalendar isDateInToday:[NSDate dateWithTimeIntervalSince1970:head[0].doubleValue]] ? @"HHmm" : @"EEEdMMM")];
}

// Shows the list that belongs to the span of the diagram, or to what's picked in it.
static void fill_movers(void) {
    if (!g_open) return;
    const double shown = time_shown();
    NSString *head = g_shows & 2 ? list_head(shown) : nil;
    NSArray<NSArray<NSString *> *> *rows = head ? list_rows(shown) : @[];
    g_head.hidden = !head;
    if (head) g_head.title = head;
    for (NSUInteger i = 0; i < 6; i++) {
        g_mover[i].hidden = i >= rows.count;
        if (i >= rows.count) continue;
        NSArray<NSString *> *f = rows[i];
        g_mover[i].image = f[1].length ? dot_of(f[4].doubleValue / 100) : nil;
        g_mover[i].attributedTitle = mover_title(f, shown > 0);
        // The rest is in no place that could be shown.
        g_mover[i].enabled = f[2].length > 0;
        g_mover[i].toolTip = f[2].length ? [NSString stringWithFormat:@"%@\n%@", f[5].length ? @"Show on the map" : @"Show in the Finder", f[2]] : nil;
        g_mover[i].representedObject = f[2];
    }
}

NSImage *bloodwork_icon(NSString *name);

// The sign of its agent, and bright when something is going on in it.
static NSImage *session_sign(NSString *agent, bool now) {
    NSImage *sign = bloodwork_icon(agent);
    return [NSImage imageWithSize:NSMakeSize(13, 13) flipped:NO drawingHandler:^BOOL(NSRect box) {
        [sign drawInRect:box];
        [(now ? NSColor.labelColor : NSColor.tertiaryLabelColor) set];
        NSRectFillUsingOperation(box, NSCompositingOperationSourceIn);
        return YES;
    }];
}

// As `ago` in status.blood, but an agent can be quiet for a while and still be at work.
static NSString *ago(double at) {
    const long s = lround(NSDate.date.timeIntervalSince1970 - at);
    if (s < 120) return @"now";
    if (s < 3600) return [NSString stringWithFormat:@"%ld min", s / 60];
    if (s < 86400) return [NSString stringWithFormat:@"%ld h", s / 3600];
    return [NSString stringWithFormat:@"%ld d", s / 86400];
}

static void fill_recent(void) {
    for (NSUInteger i = 0; i < 3; i++) {
        NSArray<NSString *> *f = (g_shows & 4) && i < g_sessions.count ? [g_sessions[i] componentsSeparatedByString:@"\t"] : @[];
        g_recent[i].hidden = f.count != 5;
        if (f.count != 5) continue;
        NSString *when = ago(f[1].doubleValue);
        g_recent[i].image = session_sign(f[4], [when isEqualToString:@"now"]);
        g_recent[i].attributedTitle = mover_title(@[f[0], when, @"", f[2]], false);
        g_recent[i].toolTip = [f[0] stringByAppendingString:@"\nShow on the map"];
        g_recent[i].representedObject = f[3];
    }
    g_recent_gap.hidden = g_recent_head.hidden = g_recent[0].hidden;
}

// Also while the menu is open.
void bloodwork_tray_recent(const uint8_t *lines, uint64_t len) {
    @autoreleasepool {
        NSArray<NSString *> *all = [text(lines, len) componentsSeparatedByString:@"\n"];
        dispatch_async(dispatch_get_main_queue(), ^{ g_sessions = all; fill_recent(); });
    }
}

uint64_t bloodwork_tray_session(uint8_t *out, uint64_t room) { @autoreleasepool { return put_text(g_session, out, room); } }
uint64_t bloodwork_tray_opened(void) { return atomic_exchange(&g_opened, false); }
uint64_t bloodwork_tray_asks(void) { return atomic_exchange(&g_asks, false); }

void bloodwork_tray_shows(uint64_t which) {
    @autoreleasepool { g_shows = which; if (!g_item) return; show_icon(); fill_movers(); fill_recent(); }
}

void bloodwork_tray_movers(const uint8_t *lists, uint64_t len) {
    @autoreleasepool {
        g_moved = [text(lists, len) componentsSeparatedByString:@"\x01"];
        fill_movers();
        show_icon();
    }
}

void bloodwork_tray_steps(const uint8_t *lists, uint64_t len) {
    @autoreleasepool {
        NSMutableArray<NSArray<NSString *> *> *all = [NSMutableArray new];
        for (NSString *span in [text(lists, len) componentsSeparatedByString:@"\x01"]) [all addObject:[span componentsSeparatedByString:@"\x02"]];
        g_steps = all;
        fill_movers();
        g_chart.needsDisplay = YES;
    }
}

void bloodwork_show_in_finder(const uint8_t *path, uint64_t len) { if (kept_in("shown in Finder", path, len)) return;
    @autoreleasepool {
        // What was deleted since is shown by where it was.
        NSString *at = text(path, len);
        while (at.length > 1 && ![NSFileManager.defaultManager fileExistsAtPath:at]) at = at.stringByDeletingLastPathComponent;
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[ [NSURL fileURLWithPath:at] ]];
    }
}

uint64_t bloodwork_resources(uint8_t *out, uint64_t len) {
    @autoreleasepool {
        // Started through a link, as in a terminal, macOS doesn't see that it's in an app.
        NSString *program = NSBundle.mainBundle.executablePath.stringByResolvingSymlinksInPath;
        NSString *beside = [program.stringByDeletingLastPathComponent.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"Resources"];
        const char *at = ([NSFileManager.defaultManager fileExistsAtPath:beside] ? beside : NSBundle.mainBundle.resourcePath).fileSystemRepresentation;
        size_t n = at ? strlen(at) : 0;
        if (n > len) return 0;
        memcpy(out, at, n);
        return n;
    }
}

// Opens a file as text. What usually opens it might run it instead, as with scripts.
void bloodwork_edit_file(const uint8_t *path, uint64_t len) { if (kept_in("opened in the editor", path, len)) return;
    @autoreleasepool {
        NSURL *editor = [NSWorkspace.sharedWorkspace URLForApplicationToOpenContentType:UTTypeSourceCode] ?: [NSWorkspace.sharedWorkspace URLForApplicationToOpenContentType:UTTypePlainText];
        if (!editor) return;
        [NSWorkspace.sharedWorkspace openURLs:@[ [NSURL fileURLWithPath:text(path, len)] ] withApplicationAtURL:editor configuration:NSWorkspaceOpenConfiguration.configuration completionHandler:nil];
    }
}

// The menu for what's under the pointer. A right click tells Blood where it was, Blood says what can be
// done there, and then the choice comes back the same way.
static NSPoint g_right;
// Where the left button went down, and the file it can carry from there.
static NSEvent *g_held;
static NSString *g_held_path, *g_under;
static NSEvent *follow_button(NSEvent *e);
static NSView *g_right_in;
static uint64_t g_choice;

@interface BloodworkChoice : NSObject
@end
@implementation BloodworkChoice
- (void)pick:(NSMenuItem *)item { g_choice = (uint64_t)item.tag; bloodwork_ui_send('p'); }
@end

static void hear_right_clicks(void) {
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown | NSEventMaskLeftMouseDragged handler:^NSEvent *(NSEvent *e) { return follow_button(e); }];
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskRightMouseDown handler:^NSEvent *(NSEvent *e) {
        NSView *view = e.window.contentView;
        if (!view || e.window.level != NSNormalWindowLevel || is_settings(e.window)) return e;
        g_right = e.locationInWindow; g_right_in = view;
        bloodwork_ui_send('r');
        return nil;
    }];
}

void bloodwork_right_at(float *out, uint64_t n) {
    NSPoint p = [g_right_in convertPoint:g_right fromView:nil];
    if (n < 2) return;
    out[0] = (float)p.x;
    out[1] = (float)(g_right_in.flipped ? p.y : g_right_in.bounds.size.height - p.y);
}

uint64_t bloodwork_choice(void) { return g_choice; }

// One line each: a symbol, a tab and the words. An empty line is a gap.
void bloodwork_choose(const uint8_t *lines, uint64_t len) { if (kept_in("menu", lines, len)) return;
    @autoreleasepool {
        static BloodworkChoice *target;
        if (!target) target = [BloodworkChoice new];
        NSMenu *menu = [NSMenu new];
        NSInteger n = 0;
        for (NSString *line in [text(lines, len) componentsSeparatedByString:@"\n"]) {
            NSArray<NSString *> *parts = [line componentsSeparatedByString:@"\t"];
            if (parts.count < 2) { [menu addItem:NSMenuItem.separatorItem]; n++; continue; }
            NSMenuItem *item = [menu addItemWithTitle:parts[1] action:@selector(pick:) keyEquivalent:@""];
            item.target = target; item.tag = n++;
            item.image = [NSImage imageWithSystemSymbolName:parts[0] accessibilityDescription:nil];
            // Since macOS 27 they're hidden otherwise.
            if (@available(macOS 27, *)) item.preferredImageVisibility = NSMenuItemImageVisibilityVisible;
        }
        NSView *view = g_right_in;
        NSPoint at = [view convertPoint:g_right fromView:nil];
        dispatch_async(dispatch_get_main_queue(), ^{ [menu popUpMenuPositioningItem:nil atLocation:at inView:view]; });
    }
}

void bloodwork_copy_text(const uint8_t *p, uint64_t n) { if (kept_in("copied", p, n)) return;
    @autoreleasepool { [NSPasteboard.generalPasteboard clearContents]; [NSPasteboard.generalPasteboard setString:text(p, n) forType:NSPasteboardTypeString]; }
}

void bloodwork_open_file(const uint8_t *path, uint64_t len) { if (kept_in("opened", path, len)) return;
    @autoreleasepool { [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:text(path, len)]]; }
}

// Quick Look for one file or folder. The window keeps the keyboard, so the arrows go on through the files and
// the same key closes it again.
@interface BloodworkLook : NSObject <QLPreviewPanelDataSource>
@property (strong) NSURL *at;
@end
@implementation BloodworkLook
- (NSInteger)numberOfPreviewItemsInPreviewPanel:(QLPreviewPanel *)panel { (void)panel; return self.at ? 1 : 0; }
- (id<QLPreviewItem>)previewPanel:(QLPreviewPanel *)panel previewItemAtIndex:(NSInteger)i { (void)panel; (void)i; return (id<QLPreviewItem>)self.at; }
@end

static BloodworkLook *g_look;
static bool looking(void) { return QLPreviewPanel.sharedPreviewPanelExists && QLPreviewPanel.sharedPreviewPanel.visible; }

// Opens it, or closes it when it shows this already. With `follow` it only changes what an open one shows.
void bloodwork_quick_look(const uint8_t *path, uint64_t len, uint8_t follow) {
    if (follow && !looking()) return;
    if (kept_in("looked at", path, len)) return;
    @autoreleasepool {
        if (!g_look) g_look = [BloodworkLook new];
        NSURL *at = [NSURL fileURLWithPath:text(path, len)];
        const bool same = [g_look.at isEqual:at];
        if (!follow && same && looking()) { [QLPreviewPanel.sharedPreviewPanel orderOut:nil]; return; }
        if (follow && same) return;
        g_look.at = at;
        QLPreviewPanel *panel = QLPreviewPanel.sharedPreviewPanel;
        panel.dataSource = g_look;
        [panel reloadData];
        if (!follow) [panel orderFront:nil];
    }
}

// The preview of a file inside the window, in the place of its picture. It has the mouse and the keyboard until it's closed.
@interface BloodworkGlass : NSView
@property (strong) QLPreviewView *look;
@property (strong) id keys;
@property (weak) NSResponder *before;
@end
@implementation BloodworkGlass
- (BOOL)isFlipped { return YES; }
@end
static BloodworkGlass *g_glass;

static void close_glass(void) {
    BloodworkGlass *g = g_glass;
    if (!g) return;
    g_glass = nil;
    if (g.keys) [NSEvent removeMonitor:g.keys];
    [g.window makeFirstResponder:g.before ?: g.window.contentView];
    [g.look close];
    [g removeFromSuperview];
}

// What it shows is put into its container once it has loaded.
static bool filled(NSView *look) {
    for (NSView *v in look.subviews) if (v.subviews.count) return true;
    return false;
}

static void await_glass(BloodworkGlass *g) {
    if (g != g_glass) return;
    if (!filled(g.look)) { dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 30 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ await_glass(g); }); return; }
    // Its first picture comes a moment later.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (g != g_glass) return;
        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) { c.duration = 0.16; g.animator.alphaValue = 1; }];
        bloodwork_ui_send('P');
    });
}

void bloodwork_preview(const uint8_t *path, uint64_t len, const float *box, uint64_t count) {
    if (kept_in(len ? "preview" : "no preview", path, len)) { if (len) bloodwork_ui_send('P'); return; }
    @autoreleasepool {
        close_glass();
        if (!len || count != 4) return;
        NSWindow *window = nil;
        for (NSWindow *w in NSApp.windows) if (w.visible && is_map(w)) window = w;
        NSView *root = window.contentView;
        if (!root) return;
        const CGFloat top = root.isFlipped ? box[1] : root.bounds.size.height - box[1] - box[3];
        BloodworkGlass *g = [[BloodworkGlass alloc] initWithFrame:NSMakeRect(box[0], top, box[2], box[3])];
        g.wantsLayer = YES; g.layer.masksToBounds = YES;
        g.look = [[QLPreviewView alloc] initWithFrame:g.bounds style:QLPreviewViewStyleCompact];
        g.look.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        // Nothing makes a sound without being asked to.
        g.look.autostarts = NO; g.look.shouldCloseWithWindow = NO;
        g.look.previewItem = (id<QLPreviewItem>)[NSURL fileURLWithPath:text(path, len)];
        [g addSubview:g.look];
        // The picture on the map stays in sight until it has loaded.
        g.alphaValue = 0;
        // Menus and hints stay over it.
        NSView *over = nil;
        for (NSView *v in root.subviews) if ([v isKindOfClass:NSClassFromString(@"UiOverlayMetalView")]) over = v;
        if (over) [root addSubview:g positioned:NSWindowBelow relativeTo:over]; else [root addSubview:g];
        g.before = window.firstResponder;
        [window makeFirstResponder:g.look];
        g.keys = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent *(NSEvent *e) {
            if (e.keyCode != 53) return e;
            bloodwork_ui_send('e');
            return nil;
        }];
        g_glass = g;
        await_glass(g);
    }
}

// Dragging a file out. Once it has begun the window hears nothing of the mouse, so it's told that the
// button is up, right where it went down.
@interface BloodworkCarry : NSObject <NSDraggingSource>
@end
@implementation BloodworkCarry
- (NSDragOperation)draggingSession:(NSDraggingSession *)s sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    (void)s;
    return context == NSDraggingContextOutsideApplication ? NSDragOperationCopy | NSDragOperationLink | NSDragOperationGeneric : NSDragOperationNone;
}
- (void)draggingSession:(NSDraggingSession *)s endedAtPoint:(NSPoint)p operation:(NSDragOperation)o {
    (void)s; (void)o; (void)p;
    NSWindow *w = g_held.window;
    NSEvent *up = w ? [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:g_held.locationInWindow modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:w.windowNumber context:nil eventNumber:0 clickCount:1 pressure:0] : nil;
    if (up) [NSApp postEvent:up atStart:NO];
}
@end

// Says which file is under the pointer, so that the button can take it along from there. Empty for none.
void bloodwork_hold(const uint8_t *path, uint64_t len) {
    if (kept_in(len ? "can be dragged" : NULL, path, len)) return;
    @autoreleasepool { g_under = len ? text(path, len) : nil; }
}

// The system moves the window itself, so that it offers to tile it at the edges of the screen.
static void grab(NSWindow *w, NSEvent *e, NSInteger clicks) {
    if (!w || (w.styleMask & NSWindowStyleMaskFullScreen)) return;
    if (clicks != 2) { if (clicks == 1) [w performWindowDragWithEvent:e]; return; }
    NSString *what = [NSUserDefaults.standardUserDefaults stringForKey:@"AppleActionOnDoubleClick"];
    if ([what isEqualToString:@"None"]) return;
    if ([what isEqualToString:@"Minimize"]) [w miniaturize:nil]; else [w zoom:nil];
}

// The system keeps the release to itself, and the window would think that it's still pressed. It's told once the
// button is up, because a release that comes earlier can end the move before it began.
static void release_after(NSWindow *w) {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 30 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (NSEvent.pressedMouseButtons & 1) { release_after(w); return; }
        NSEvent *up = [NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:w.mouseLocationOutsideOfEventStream modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:w.windowNumber context:nil eventNumber:0 clickCount:1 pressure:0];
        if (up) [NSApp postEvent:up atStart:NO];
    });
}

void bloodwork_grab(uint64_t clicks) {
    const uint8_t n = '0' + (uint8_t)(clicks % 10);
    if (kept_in("grab", &n, 1) || !g_held) return;
    @autoreleasepool {
        NSWindow *w = g_held.window;
        // When the button is up again there's nothing to move.
        if (clicks == 2 || (NSEvent.pressedMouseButtons & 1)) grab(w, g_held, (NSInteger)clicks);
        if (w && clicks == 1) release_after(w);
    }
}

// How far the window's own three buttons reach in from the left. They're away while it fills the screen.
uint64_t bloodwork_buttons_end(void) {
    @autoreleasepool {
        for (NSWindow *w in NSApp.windows) if (is_map(w) && !(w.styleMask & NSWindowStyleMaskFullScreen)) {
            NSView *last = [w standardWindowButton:NSWindowZoomButton];
            return last ? (uint64_t)ceil(NSMaxX([last convertRect:last.bounds toView:nil])) : 0;
        }
        return 0;
    }
}

// The window never hears of a move that carries something.
static NSEvent *follow_button(NSEvent *e) {
    if (e.type == NSEventTypeLeftMouseDown) {
        g_held = e; g_held_path = g_under;
        return e;
    }
    if (!g_held_path || e.window != g_held.window) return e;
    const NSPoint a = g_held.locationInWindow, b = e.locationInWindow;
    if (hypot(b.x - a.x, b.y - a.y) < 5) return nil;
    NSString *at = g_held_path;
    g_held_path = nil;
    NSView *view = e.window.contentView;
    if (![NSFileManager.defaultManager fileExistsAtPath:at]) return e;
    static BloodworkCarry *source;
    if (!source) source = [BloodworkCarry new];
    NSDraggingItem *item = [[NSDraggingItem alloc] initWithPasteboardWriter:[NSURL fileURLWithPath:at]];
    const NSPoint p = [view convertPoint:b fromView:nil];
    [item setDraggingFrame:NSMakeRect(p.x - 24, p.y - 24, 48, 48) contents:[NSWorkspace.sharedWorkspace iconForFile:at]];
    [view beginDraggingSessionWithItems:@[ item ] event:e source:source];
    return nil;
}

// After the window closes, so whatever was in use before gets the keyboard back.
void bloodwork_step_back(void) { if (kept_in(NULL, NULL, 0)) return;
    @autoreleasepool { [NSApp hide:nil]; show_in_dock(false); }
}

void bloodwork_come_forward(void) { if (kept_in(NULL, NULL, 0)) return;
    @autoreleasepool { show_in_dock(true); if (!NSApp.active) [NSApp activateIgnoringOtherApps:YES]; }
}

// Asks for a folder. Returns the path's length, or 0 when cancelled.
uint64_t bloodwork_choose_folder(uint8_t *out, uint64_t room) { if (kept_in("dialog to choose a folder", NULL, 0)) return 0;
    @autoreleasepool {
        [NSApp activateIgnoringOtherApps:YES];
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        panel.canChooseDirectories = YES;
        panel.canChooseFiles = NO;
        panel.prompt = @"Measure";
        if ([panel runModal] != NSModalResponseOK) return 0;
        const char *path = panel.URL.fileSystemRepresentation;
        uint64_t n = strlen(path);
        if (n > room) return 0;
        memcpy(out, path, n);
        return n;
    }
}

static uint64_t put_path(NSURL *url, uint8_t *out, uint64_t room) {
    const char *path = url.fileSystemRepresentation;
    uint64_t n = strlen(path);
    if (n > room) return 0;
    memcpy(out, path, n);
    return n;
}

uint64_t bloodwork_choose_save(uint8_t *out, uint64_t room) { if (kept_in("dialog to save", NULL, 0)) return 0;
    @autoreleasepool {
        [NSApp activateIgnoringOtherApps:YES];
        NSSavePanel *panel = [NSSavePanel savePanel];
        NSDateFormatter *day = [NSDateFormatter new];
        day.dateFormat = @"yyyy-MM-dd";
        panel.nameFieldStringValue = [NSString stringWithFormat:@"Projects %@.bloodwork", [day stringFromDate:NSDate.date]];
        return [panel runModal] == NSModalResponseOK ? put_path(panel.URL, out, room) : 0;
    }
}

uint64_t bloodwork_choose_shot(uint8_t *out, uint64_t room) { if (kept_in("dialog to open", NULL, 0)) return 0;
    @autoreleasepool {
        [NSApp activateIgnoringOtherApps:YES];
        NSOpenPanel *panel = [NSOpenPanel openPanel];
        UTType *type = [UTType typeWithFilenameExtension:@"bloodwork"];
        if (type) panel.allowedContentTypes = @[type];
        return [panel runModal] == NSModalResponseOK ? put_path(panel.URL, out, room) : 0;
    }
}

extern uint8_t *bloodwork_map_pixels(uint32_t *width, uint32_t *height, float *scale);

static NSAttributedString *words(NSString *text, double size, NSFontWeight weight, NSColor *color) {
    NSMutableParagraphStyle *how = [NSMutableParagraphStyle new];
    how.alignment = NSTextAlignmentCenter; how.lineBreakMode = NSLineBreakByTruncatingTail;
    return [[NSAttributedString alloc] initWithString:text attributes:@{ NSFontAttributeName: [NSFont systemFontOfSize:size weight:weight], NSForegroundColorAttributeName: color, NSParagraphStyleAttributeName: how }];
}

// Puts a picture of the map on the clipboard: the part between `left` and `right`, its names and a
// line about what it shows. Each line of `labels` is x, y, width, size and colour, then the text.
uint64_t bloodwork_copy_picture(const uint8_t *labels, uint64_t labels_len, const uint8_t *about, uint64_t about_len, float left, float right) { if (kept_in("picture copied", NULL, 0)) return 1;
    @autoreleasepool {
        uint32_t w = 0, h = 0;
        float k = 1;
        uint8_t *data = bloodwork_map_pixels(&w, &h, &k);
        if (!data) return 0;
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef cg = CGBitmapContextCreate(data, w, h, 8, (size_t)w * 4, space, (CGBitmapInfo)kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little);
        [NSGraphicsContext saveGraphicsState];
        // Points with y down, as the map has them.
        CGContextTranslateCTM(cg, 0, h);
        CGContextScaleCTM(cg, k, -k);
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:cg flipped:YES];
        NSString *all = [[NSString alloc] initWithBytes:labels length:labels_len encoding:NSUTF8StringEncoding];
        for (NSString *line in [all componentsSeparatedByString:@"\n"]) {
            NSArray<NSString *> *f = [line componentsSeparatedByString:@"\t"];
            if (f.count != 6) continue;
            unsigned rgb = (unsigned)f[4].integerValue;
            NSColor *color = [NSColor colorWithSRGBRed:(rgb >> 16 & 255) / 255.0 green:(rgb >> 8 & 255) / 255.0 blue:(rgb & 255) / 255.0 alpha:1];
            [words(f[5], f[3].doubleValue, NSFontWeightSemibold, color) drawInRect:NSMakeRect(f[0].doubleValue, f[1].doubleValue, f[2].doubleValue, f[3].doubleValue * 1.5)];
        }
        const double high = h / k;
        NSString *line = [[NSString alloc] initWithBytes:about length:about_len encoding:NSUTF8StringEncoding];
        [words(@"Bloodwork", 17, NSFontWeightBold, NSColor.whiteColor) drawInRect:NSMakeRect(left, high - 52, right - left, 24)];
        [words(line, 12, NSFontWeightMedium, [NSColor colorWithSRGBRed:.70 green:.80 blue:.76 alpha:1]) drawInRect:NSMakeRect(left, high - 29, right - left, 18)];
        [NSGraphicsContext restoreGraphicsState];
        CGImageRef whole = CGBitmapContextCreateImage(cg);
        CGImageRef part = CGImageCreateWithImageInRect(whole, CGRectMake(left * k, 0, (right - left) * k, h));
        NSData *png = [[[NSBitmapImageRep alloc] initWithCGImage:part] representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        CGImageRelease(part); CGImageRelease(whole); CGContextRelease(cg); CGColorSpaceRelease(space);
        free(data);
        if (!png) return 0;
        // For checking the picture without touching anyone's clipboard.
        const char *file = getenv("BLOODWORK_PICTURE");
        if (file) return [png writeToFile:@(file) atomically:YES];
        [NSPasteboard.generalPasteboard clearContents];
        return [NSPasteboard.generalPasteboard setData:png forType:NSPasteboardTypePNG];
    }
}

// Loading and saving use a lot of memory for a moment. This hands it back.
#include <malloc/malloc.h>
// Only when what's written would be lost: in a terminal it stays there. One old file is kept.
void bloodwork_keep_log(const uint8_t *path, uint64_t len) {
    @autoreleasepool {
        struct stat out, none;
        if (fstat(2, &out) == 0 && !(stat("/dev/null", &none) == 0 && S_ISCHR(out.st_mode) && out.st_rdev == none.st_rdev)) return;
        const char *at = text(path, len).fileSystemRepresentation;
        struct stat had;
        if (stat(at, &had) == 0 && had.st_size > 1 << 20) rename(at, [text(path, len) stringByAppendingString:@".old"].fileSystemRepresentation);
        const int fd = open(at, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
        if (fd < 0) return;
        dup2(fd, 2);
        close(fd);
        NSDictionary *info = NSBundle.mainBundle.infoDictionary;
        fprintf(stderr, "%s Bloodwork %s (%s) started, macOS %s\n", [NSISO8601DateFormatter.new stringFromDate:NSDate.date].UTF8String,
            [info[@"CFBundleShortVersionString"] UTF8String] ?: "?", [info[@"CFBundleVersion"] UTF8String] ?: "?", NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String);
    }
}

// Held until the process ends, however it ends.
uint64_t bloodwork_only_one(const uint8_t *path, uint64_t len) {
    @autoreleasepool {
        const int fd = open(text(path, len).fileSystemRepresentation, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        // Without the file there's nothing to protect either.
        return fd < 0 || flock(fd, LOCK_EX | LOCK_NB) == 0 || errno != EWOULDBLOCK;
    }
}

void bloodwork_browse(const uint8_t *url, uint64_t len) { if (kept_in("opened", url, len)) return; @autoreleasepool { NSURL *u = [NSURL URLWithString:text(url, len)]; if (u) [NSWorkspace.sharedWorkspace openURL:u]; } }

int64_t bloodwork_zone(void) { return NSTimeZone.localTimeZone.secondsFromGMT; }

void bloodwork_trim(void) { malloc_zone_pressure_relief(NULL, 0); }

#include "edit.inc"

// Whether macOS lets this app read everything. Otherwise it asks for one folder after another, and whoever
// reads one waits for the answer. Asking about this file is the one question that never shows a window.
uint8_t bloodwork_may_read_all(void) {
    @autoreleasepool {
        const int fd = open([NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/com.apple.TCC/TCC.db"].fileSystemRepresentation, O_RDONLY | O_CLOEXEC);
        if (fd >= 0) close(fd);
        return fd >= 0 || errno != EPERM;
    }
}
