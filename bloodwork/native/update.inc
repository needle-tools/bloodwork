// Updates, through Sparkle. A new version is fetched in the background and put in place when Bloodwork quits.
// The row in the menu looks for one, or restarts into the one that's ready, so nothing opens by itself. Sparkle is loaded when it's there: the program also runs without it, outside an app.
// Included by tray.m. Everything here is on the main thread.

@protocol BloodworkUpdater
@property BOOL automaticallyChecksForUpdates;
@property BOOL automaticallyDownloadsUpdates;
@end
@protocol BloodworkUpdates
- (id)initWithStartingUpdater:(BOOL)start updaterDelegate:(id)updater userDriverDelegate:(id)driver;
- (void)checkForUpdates:(id)sender;
@property (readonly) id<BloodworkUpdater> updater;
@end
@protocol BloodworkUpdate
@property (readonly) NSString *displayVersionString;
@end
@protocol BloodworkUpdateState
// 0: not downloaded, 1: downloaded, 2: being installed.
@property (readonly) NSInteger stage;
@end

static id<BloodworkUpdates> g_updates;
// In the menu bar item's menu, and in the app's own.
static NSMenuItem *g_update, *g_update_top;
static NSString *g_newest;
// Downloaded, and put in place at the next quit.
static bool g_ready;
// Sparkle's window is being shown, so the app coming forward isn't about the map.
static bool g_updating;

static void newest_is(NSString *version, bool ready) {
    g_newest = version;
    g_ready = ready;
    g_update.title = ready ? @"Update ready, restart now?" : version ? [NSString stringWithFormat:@"Update to %@…", version] : @"Check for Updates…";
    g_update_top.title = g_update.title;
    bloodwork_ui_send('u');
}

@interface BloodworkUpdateGuide : NSObject
@end
@implementation BloodworkUpdateGuide
- (BOOL)supportsGentleScheduledUpdateReminders { return YES; }
- (BOOL)standardUserDriverShouldHandleShowingScheduledUpdate:(id)update andInImmediateFocus:(BOOL)focus { (void)update; (void)focus; return NO; }
- (void)standardUserDriverWillHandleShowingUpdate:(BOOL)shows forUpdate:(id<BloodworkUpdate>)update state:(id)state {
    (void)state;
    if (!shows) newest_is(update.displayVersionString, g_ready);
}
- (void)standardUserDriverWillFinishUpdateSession { g_updating = false; if (!g_ready) newest_is(nil, false); }
- (BOOL)updater:(id)updater willInstallUpdateOnQuit:(id<BloodworkUpdate>)update immediateInstallationBlock:(void (^)(void))now {
    (void)updater; (void)now;
    newest_is(update.displayVersionString, true);
    // Sparkle keeps the update, and asks about it when the row is picked.
    return NO;
}
// 2 is "later": what's downloaded stays ready.
- (void)updater:(id)updater userDidMakeChoice:(NSInteger)choice forUpdate:(id<BloodworkUpdate>)update state:(id<BloodworkUpdateState>)state {
    (void)updater;
    bool ready = choice == 2 && state.stage > 0;
    newest_is(ready ? update.displayVersionString : nil, ready);
}
- (void)updater:(id)updater failedToDownloadUpdate:(id)update error:(NSError *)error { (void)updater; (void)update; (void)error; newest_is(nil, false); }
- (void)userDidCancelDownload:(id)updater { (void)updater; newest_is(nil, false); }
- (void)updater:(id)updater didAbortWithError:(NSError *)error { (void)updater; (void)error; newest_is(nil, false); }
// Quits as the menu does, which saves the index.
- (void)updaterWillRelaunchApplication:(id)updater { (void)updater; bloodwork_ui_send('q'); }
@end
static BloodworkUpdateGuide *g_guide;

static void start_updates(void) {
    NSBundle *sparkle = [NSBundle bundleWithPath:[NSBundle.mainBundle.privateFrameworksPath stringByAppendingPathComponent:@"Sparkle.framework"]];
    NSError *error = nil;
    if (!sparkle) return;
    if (![sparkle loadAndReturnError:&error]) { fprintf(stderr, "No updates: %s\n", error.localizedDescription.UTF8String); return; }
    g_guide = [BloodworkUpdateGuide new];
    g_updates = [(id<BloodworkUpdates>)[NSClassFromString(@"SPUStandardUpdaterController") alloc] initWithStartingUpdater:YES updaterDelegate:g_guide userDriverDelegate:g_guide];
}

// Shows the update that's waiting, or looks for one and says what it found.
void bloodwork_update(void) { if (kept_in("updates", NULL, 0)) return;
    @autoreleasepool {
        if (!g_updates) return;
        g_updating = true;
        [g_updates checkForUpdates:nil];
    }
}

uint64_t bloodwork_update_on(void) { return g_updates && g_updates.updater.automaticallyChecksForUpdates; }
void bloodwork_update_toggle(void) { if (kept_in("updates", NULL, 0)) return; @autoreleasepool { g_updates.updater.automaticallyChecksForUpdates = !bloodwork_update_on(); } }
uint64_t bloodwork_install_on(void) { return g_updates && g_updates.updater.automaticallyDownloadsUpdates; }
void bloodwork_install_toggle(void) { if (kept_in("updates", NULL, 0)) return; @autoreleasepool { g_updates.updater.automaticallyDownloadsUpdates = !bloodwork_install_on(); } }
uint64_t bloodwork_update_ready(void) { return g_ready; }

static uint64_t put_text(NSString *s, uint8_t *out, uint64_t room) {
    const char *t = s.UTF8String;
    uint64_t n = t ? strlen(t) : 0;
    if (n > room) return 0;
    if (n) memcpy(out, t, n);
    return n;
}

uint64_t bloodwork_newest(uint8_t *out, uint64_t room) { @autoreleasepool { return put_text(g_newest, out, room); } }
uint64_t bloodwork_updates(void) { return g_updates != nil; }
uint64_t bloodwork_version(uint8_t *out, uint64_t room) {
    @autoreleasepool { return put_text([NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"], out, room); }
}
