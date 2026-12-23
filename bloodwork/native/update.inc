// Updates, through Sparkle. A new version is a row in the menu until someone picks it, so nothing opens by
// itself. Sparkle is loaded when it's there: the program also runs without it, outside an app.
// Included by tray.m. Everything here is on the main thread.

@protocol BloodworkUpdater
@property BOOL automaticallyChecksForUpdates;
@end
@protocol BloodworkUpdates
- (id)initWithStartingUpdater:(BOOL)start updaterDelegate:(id)updater userDriverDelegate:(id)driver;
- (void)checkForUpdates:(id)sender;
@property (readonly) id<BloodworkUpdater> updater;
@end
@protocol BloodworkUpdate
@property (readonly) NSString *displayVersionString;
@end

static id<BloodworkUpdates> g_updates;
static NSMenuItem *g_update;
static NSString *g_newest;
// Sparkle's window is being shown, so the app coming forward isn't about the map.
static bool g_updating;

static void newest_is(NSString *version) {
    g_newest = version;
    g_update.hidden = !version;
    if (version) g_update.title = [NSString stringWithFormat:@"Update to %@…", version];
    bloodwork_ui_send('u');
}

@interface BloodworkUpdateGuide : NSObject
@end
@implementation BloodworkUpdateGuide
- (BOOL)supportsGentleScheduledUpdateReminders { return YES; }
- (BOOL)standardUserDriverShouldHandleShowingScheduledUpdate:(id)update andInImmediateFocus:(BOOL)focus { (void)update; (void)focus; return NO; }
- (void)standardUserDriverWillHandleShowingUpdate:(BOOL)shows forUpdate:(id<BloodworkUpdate>)update state:(id)state {
    (void)state;
    if (!shows) newest_is(update.displayVersionString);
}
- (void)standardUserDriverWillFinishUpdateSession { g_updating = false; newest_is(nil); }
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
void bloodwork_update(void) {
    @autoreleasepool {
        if (!g_updates) return;
        g_updating = true;
        [g_updates checkForUpdates:nil];
    }
}

uint64_t bloodwork_update_on(void) { return g_updates && g_updates.updater.automaticallyChecksForUpdates; }
void bloodwork_update_toggle(void) { @autoreleasepool { g_updates.updater.automaticallyChecksForUpdates = !bloodwork_update_on(); } }

static uint64_t put_text(NSString *s, uint8_t *out, uint64_t room) {
    const char *t = s.UTF8String;
    uint64_t n = t ? strlen(t) : 0;
    if (n > room) return 0;
    if (n) memcpy(out, t, n);
    return n;
}

uint64_t bloodwork_newest(uint8_t *out, uint64_t room) { @autoreleasepool { return put_text(g_newest, out, room); } }
// Nothing without Sparkle, since there's nothing to compare it with then.
uint64_t bloodwork_version(uint8_t *out, uint64_t room) {
    @autoreleasepool { return g_updates ? put_text([NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"], out, room) : 0; }
}
