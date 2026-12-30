// The text of a file while it's edited in its cell. It's a text view of macOS, so undo, input methods
// and Find work as everywhere. Blood says where it goes, takes the text out and gives it colours.
@interface BloodworkEditor : NSObject <NSTextViewDelegate>
@end

static NSScrollView *g_pane;
static NSTextView *g_text;
static BloodworkEditor *g_editor;
static id g_edit_keys;
static __weak NSResponder *g_before;
static NSUInteger g_typed;

static NSColor *ink_of(uint32_t c) { return [NSColor colorWithSRGBRed:(c >> 16 & 255) / 255.0 green:(c >> 8 & 255) / 255.0 blue:(c & 255) / 255.0 alpha:1]; }

@implementation BloodworkEditor
- (void)textDidChange:(NSNotification *)note {
    // Told once there's a pause.
    NSUInteger now = ++g_typed;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ if (now == g_typed) wake('E'); });
}
@end

static NSWindow *map_window(void) {
    for (NSWindow *w in NSApp.windows) if ((w.styleMask & NSWindowStyleMaskTitled) && w.contentView && w.level == NSNormalWindowLevel) return w;
    return nil;
}

void bloodwork_edit_place(float x, float y, float w, float h) {
    NSView *in = g_pane.superview;
    if (!in) return;
    NSRect r = NSMakeRect(x, in.flipped ? y : in.bounds.size.height - y - h, w, h);
    if (!NSEqualRects(r, g_pane.frame)) g_pane.frame = r;
}

void bloodwork_edit_close(void) {
    if (!g_pane) return;
    g_typed++;
    NSWindow *w = g_pane.window;
    if (g_edit_keys) { [NSEvent removeMonitor:g_edit_keys]; g_edit_keys = nil; }
    g_text.delegate = nil;
    [g_pane removeFromSuperview];
    g_pane = nil; g_text = nil;
    [w makeFirstResponder:g_before];
}

uint64_t bloodwork_edit_open(const uint8_t *raw, uint64_t len, float x, float y, float w, float h) {
    @autoreleasepool {
        bloodwork_edit_close();
        NSString *words = [[NSString alloc] initWithBytes:raw length:len encoding:NSUTF8StringEncoding];
        NSWindow *window = map_window();
        if (!words || !window) return 0;
        if (!g_editor) g_editor = [BloodworkEditor new];
        g_pane = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, w, h)];
        g_pane.drawsBackground = NO;
        g_pane.hasVerticalScroller = YES;
        g_pane.scrollerStyle = NSScrollerStyleOverlay;
        g_pane.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        g_text = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, w, h)];
        g_text.richText = NO;
        g_text.allowsUndo = YES;
        g_text.usesFindBar = YES;
        g_text.incrementalSearchingEnabled = YES;
        g_text.drawsBackground = NO;
        g_text.automaticQuoteSubstitutionEnabled = NO;
        g_text.automaticDashSubstitutionEnabled = NO;
        g_text.automaticTextReplacementEnabled = NO;
        g_text.automaticSpellingCorrectionEnabled = NO;
        g_text.continuousSpellCheckingEnabled = NO;
        g_text.automaticLinkDetectionEnabled = NO;
        g_text.smartInsertDeleteEnabled = NO;
        g_text.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
        g_text.textColor = ink_of(0xe8eee8);
        g_text.insertionPointColor = ink_of(0xe8eee8);
        g_text.textContainerInset = NSMakeSize(8, 8);
        g_text.verticallyResizable = YES;
        g_text.autoresizingMask = NSViewWidthSizable;
        g_text.maxSize = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
        // A big file is laid out only where it's seen.
        if (len > 1 << 20) g_text.layoutManager.allowsNonContiguousLayout = YES;
        g_text.string = words;
        g_text.delegate = g_editor;
        g_text.accessibilityLabel = @"File";
        g_pane.documentView = g_text;
        [window.contentView addSubview:g_pane];
        bloodwork_edit_place(x, y, w, h);
        g_before = window.firstResponder;
        [window makeFirstResponder:g_text];
        g_text.selectedRange = NSMakeRange(0, 0);
        g_edit_keys = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent *(NSEvent *e) {
            if (e.window.firstResponder != g_text || g_text.hasMarkedText) return e;
            NSEventModifierFlags mods = e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagOption | NSEventModifierFlagControl);
            if (e.keyCode == 53 && !mods) { wake('X'); return nil; }
            if (!(mods & NSEventModifierFlagCommand)) return e;
            NSString *key = e.charactersIgnoringModifiers.lowercaseString;
            BOOL plain = mods == NSEventModifierFlagCommand;
            if (plain && [key isEqual:@"s"]) { wake('S'); return nil; }
            if ([key isEqual:@"z"]) { if (plain) [g_text.undoManager undo]; else [g_text.undoManager redo]; return nil; }
            if (!plain) return e;
            // There's no Edit menu that would do these.
            if ([key isEqual:@"c"]) { [g_text copy:nil]; return nil; }
            if ([key isEqual:@"x"]) { [g_text cut:nil]; return nil; }
            if ([key isEqual:@"v"]) { [g_text pasteAsPlainText:nil]; return nil; }
            if ([key isEqual:@"a"]) { [g_text selectAll:nil]; return nil; }
            if ([key isEqual:@"f"]) { NSMenuItem *find = [NSMenuItem new]; find.tag = NSTextFinderActionShowFindInterface; [g_text performTextFinderAction:find]; return nil; }
            return e;
        }];
        return 1;
    }
}

uint64_t bloodwork_edit_size(void) { return g_text ? [g_text.string lengthOfBytesUsingEncoding:NSUTF8StringEncoding] : 0; }

uint64_t bloodwork_edit_text(uint8_t *out, uint64_t most) {
    if (!g_text) return 0;
    NSUInteger used = 0;
    NSString *s = g_text.string;
    [s getBytes:out maxLength:most usedLength:&used encoding:NSUTF8StringEncoding options:0 range:NSMakeRange(0, s.length) remainingRange:NULL];
    return used;
}

// Three numbers for each colour: its first byte, the byte after its last, and the colour. In order.
void bloodwork_edit_colours(const uint32_t *runs, uint64_t n) {
    if (!g_text || g_text.hasMarkedText) return;
    @autoreleasepool {
        NSString *s = g_text.string;
        NSData *raw = [s dataUsingEncoding:NSUTF8StringEncoding];
        const uint8_t *b = raw.bytes;
        NSTextStorage *store = g_text.textStorage;
        [store beginEditing];
        [store addAttribute:NSForegroundColorAttributeName value:ink_of(0xe8eee8) range:NSMakeRange(0, s.length)];
        // Bytes don't count like the letters of a string.
        uint64_t at = 0, letters = 0;
        #define GO_TO(to) while (at < (to) && at < raw.length) { letters += (b[at] & 0xC0) == 0x80 ? 0 : b[at] >= 0xF0 ? 2 : 1; at++; }
        for (uint64_t i = 0; i + 2 < n; i += 3) {
            GO_TO(runs[i]);
            uint64_t from = letters;
            GO_TO(runs[i + 1]);
            if (letters > from && letters <= s.length) [store addAttribute:NSForegroundColorAttributeName value:ink_of(runs[i + 2]) range:NSMakeRange(from, letters - from)];
        }
        #undef GO_TO
        [store endEditing];
        g_text.typingAttributes = @{ NSFontAttributeName : g_text.font, NSForegroundColorAttributeName : ink_of(0xe8eee8) };
    }
}

// Puts a new text in a file's place in one go. Its permissions and tags stay, and so does a link to it.
static uint64_t why_not_saved(NSError *e) {
    return e.code == NSFileWriteOutOfSpaceError ? 3 : e.code == NSFileWriteNoPermissionError || e.code == NSFileWriteVolumeReadOnlyError ? 2 : 0;
}
uint64_t bloodwork_replace_file(const uint8_t *path, uint64_t path_len, const uint8_t *raw, uint64_t len) { if (kept_in("a file saved", path, path_len)) return 0;
    @autoreleasepool {
        NSURL *to = [NSURL fileURLWithPath:text(path, path_len)].URLByResolvingSymlinksInPath;
        NSFileManager *files = NSFileManager.defaultManager;
        if (![files fileExistsAtPath:to.path]) return 4;
        if (![files isWritableFileAtPath:to.path]) return 2;
        NSError *why = nil;
        NSURL *dir = [files URLForDirectory:NSItemReplacementDirectory inDomain:NSUserDomainMask appropriateForURL:to create:YES error:&why];
        if (!dir) return why_not_saved(why);
        NSURL *fresh = [dir URLByAppendingPathComponent:to.lastPathComponent];
        BOOL ok = [[NSData dataWithBytes:raw length:len] writeToURL:fresh options:0 error:&why]
            && [files replaceItemAtURL:to withItemAtURL:fresh backupItemName:nil options:0 resultingItemURL:nil error:&why];
        [files removeItemAtURL:dir error:nil];
        return ok ? 1 : why_not_saved(why);
    }
}
