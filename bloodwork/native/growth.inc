// The menu-bar icon, whose cells fill with red as the disk does, and the diagram in its menu.
#include <sys/mount.h>
#include <math.h>

#define CHART_W 300.0
#define CHART_H 160.0

static struct { NSData *points; int64_t size; double alarm; bool easing; NSUInteger red; NSArray<NSString *> *words; int range; } g_growth;

// How much fits on the disk, and what's free on it, counting what macOS would clear away by itself.
uint64_t bloodwork_disk_room(const uint8_t *path, uint64_t len, uint8_t *out, uint64_t room) {
    if (room < 16) return 0;
    @autoreleasepool {
        NSString *at = [[NSString alloc] initWithBytes:path length:len encoding:NSUTF8StringEncoding];
        if (!at) return 0;
        struct statfs s;
        if (statfs(at.fileSystemRepresentation, &s) != 0) return 0;
        int64_t n[2] = { (int64_t)s.f_blocks * s.f_bsize, (int64_t)s.f_bavail * s.f_bsize };
        NSNumber *more = nil;
        // Other kinds of disk say 0 here.
        [[NSURL fileURLWithPath:at] getResourceValue:&more forKey:NSURLVolumeAvailableCapacityForImportantUsageKey error:nil];
        if (more.longLongValue > n[1]) n[1] = more.longLongValue;
        memcpy(out, n, 16);
        return 1;
    }
}

static double part_of(double x) { return x < 0 ? 0 : x > 1 ? 1 : x; }

// One cell: an empty one is a faint ring, one with something in it a dot as big as `size` says, from 0
// to 1, and as red as `heat` does. Never both, because at this size they run into each other.
static void draw_cell(double x, double y, double r, double size, double heat, NSColor *line) {
    if (size <= 0) {
        NSBezierPath *ring = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x - r + .75, y - r + .75, r * 2 - 1.5, r * 2 - 1.5)];
        ring.lineWidth = r * .3;
        [[line colorWithAlphaComponent:.38] setStroke];
        [ring stroke];
        return;
    }
    NSColor *red = [NSColor colorWithSRGBRed:1 green:.23 blue:.19 alpha:1];
    // Mixing goes through one colour space, or colours of the system don't mix at all.
    NSColor *plain = [line colorUsingColorSpace:NSColorSpace.sRGBColorSpace] ?: line;
    const double d = r * (.5 + .5 * size);
    NSColor *ink = heat > 0 ? [plain blendedColorWithFraction:heat ofColor:red] ?: red : line;
    [ink setFill];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x - d, y - d, d * 2, d * 2)] fill];
}

// What grew is red from about 700 MB, unless the disk got emptier all the same. In between would only
// be a muddy colour.
static double heat_of(double level) { return level >= .6 && !g_growth.easing ? 1 : 0; }

// The cell in the middle is the disk, and fills as that does. The six around it are the rows of the
// menu, clockwise from the top: one for each place that grew, with a dot for how much. When the disk is nearly
// full, the first `red` of them are red whatever grew.
// Without red it's a template, which the menu bar colours as it likes.
static NSImage *icon_of(double alarm, NSArray<NSNumber *> *grown, NSUInteger red) {
    BOOL calm = alarm < .02 && !red;
    for (NSNumber *g in grown) if (heat_of(g.doubleValue) > 0) calm = NO;
    NSImage *image = [NSImage imageWithSize:NSMakeSize(18, 18) flipped:NO drawingHandler:^BOOL(NSRect box) {
        const double r = 2.5, far = 6.3, x = NSMidX(box), y = NSMidY(box);
        NSColor *line = calm ? NSColor.blackColor : NSColor.labelColor;
        for (NSUInteger i = 0; i < 6; i++) {
            const double turn = M_PI / 2 - (double)i * M_PI / 3, level = i < grown.count ? grown[i].doubleValue : 0;
            draw_cell(x + cos(turn) * far, y + sin(turn) * far, r, i < red ? 1 : level, i < red ? 1 : heat_of(level), line);
        }
        draw_cell(x, y, r, alarm < .02 ? 0 : alarm, alarm < .02 ? 0 : part_of(.4 + alarm), line);
        return YES;
    }];
    image.template = calm;
    image.accessibilityDescription = @"Bloodwork";
    return image;
}

// The same for the Dock, put together from the drawings of tools/make-dock-icon.py: the slide, and below it a row
// each of empty, filled and red cells.
static NSImage *dock_icon(double alarm, NSArray<NSNumber *> *grown, NSUInteger red) {
    enum { SLIDE = 512, BOX = 168 };
    static const uint8_t raw[] = {
#embed "dock.png"
    };
    static CGImageRef all, part[3][7];
    if (!all) {
        all = CGImageRetain([NSBitmapImageRep imageRepWithData:[NSData dataWithBytesNoCopy:(void *)raw length:sizeof raw freeWhenDone:NO]].CGImage);
        for (int k = 0; k < 3; k++) for (int i = 0; i < 7; i++) part[k][i] = CGImageCreateWithImageInRect(all, CGRectMake(i * BOX, SLIDE + k * BOX, BOX, BOX));
    }
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:SLIDE pixelsHigh:SLIDE bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    rep = [rep bitmapImageRepByRetaggingWithColorSpace:NSColorSpace.sRGBColorSpace];
    CGContextRef c = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep].CGContext;
    CGImageRef slide = CGImageCreateWithImageInRect(all, CGRectMake(0, 0, SLIDE, SLIDE));
    CGContextDrawImage(c, CGRectMake(0, 0, SLIDE, SLIDE), slide);
    CGImageRelease(slide);
    for (NSUInteger i = 0; i < 7; i++) {
        const double turn = M_PI / 2 - ((double)i - 1) * M_PI / 3, far = i ? 122 : 0, level = i ? (i <= grown.count ? grown[i - 1].doubleValue : 0) : alarm < .02 ? 0 : alarm;
        const double heat = i == 0 ? (level > 0 ? part_of(.4 + alarm) : 0) : i <= red ? 1 : heat_of(level);
        const CGRect at = CGRectMake(SLIDE / 2 + cos(turn) * far - BOX / 2, SLIDE / 2 + sin(turn) * far - BOX / 2, BOX, BOX);
        if (heat < 1) CGContextDrawImage(c, at, part[level > 0 ? 1 : 0][i]);
        CGContextSetAlpha(c, heat);
        if (heat > 0) CGContextDrawImage(c, at, part[2][i]);
        CGContextSetAlpha(c, 1);
    }
    CGContextFlush(c);
    NSImage *image = [[NSImage alloc] initWithSize:NSMakeSize(SLIDE, SLIDE)];
    [image addRepresentation:rep];
    return image;
}

// The icon while everything is read, at a part of the way around from 0 to 1.
static NSImage *scan_icon(double part, NSColor *ink) {
    NSImage *image = [NSImage imageWithSize:NSMakeSize(18, 18) flipped:NO drawingHandler:^BOOL(NSRect box) {
        const double r = 2.5, far = 6.3, x = NSMidX(box), y = NSMidY(box);
        for (int i = 0; i < 6; i++) {
            const double turn = M_PI / 2 - i * M_PI / 3;
            // How long ago the light was here, with a tail behind it.
            const double ago = fmod(part - i / 6.0 + 1, 1), light = fmax(exp(-ago * 4.5), exp(-(1 - ago) * 16)), d = r * (.5 + .5 * light);
            [[ink colorWithAlphaComponent:.28 + .72 * light] setFill];
            [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x + cos(turn) * far - d, y + sin(turn) * far - d, d * 2, d * 2)] fill];
        }
        const double beat = .5 - .5 * cos(part * 4 * M_PI), d = r * (.55 + .4 * beat);
        [[ink colorWithAlphaComponent:.5 + .5 * beat] setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x - d, y - d, d * 2, d * 2)] fill];
        return YES;
    }];
    image.template = YES;
    image.accessibilityDescription = @"Bloodwork, scanning";
    return image;
}

// The dot of one row, as it is in the icon.
static NSImage *dot_of(double level) {
    NSImage *image = [NSImage imageWithSize:NSMakeSize(12, 12) flipped:NO drawingHandler:^BOOL(NSRect box) {
        draw_cell(NSMidX(box), NSMidY(box), 4.5, level, heat_of(level), NSColor.labelColor);
        return YES;
    }];
    return image;
}

// As everywhere else in the app: a point whatever the region, and three digits.
static NSString *bytes_text(double b) {
    const double unit = b < 1e9 ? 1e6 : b < 1e12 ? 1e9 : 1e12, n = b / unit;
    return [NSString stringWithFormat:n < 100 && n != floor(n) ? @"%.1f %s" : @"%.0f %s", n, unit == 1e6 ? "MB" : unit == 1e9 ? "GB" : "TB"];
}

static double put_words(NSString *text, double x, double y, double size, NSFontWeight weight, NSColor *color, int side) {
    NSDictionary *how = @{ NSFontAttributeName: [NSFont monospacedDigitSystemFontOfSize:size weight:weight], NSForegroundColorAttributeName: color };
    const double w = [text sizeWithAttributes:how].width;
    [text drawAtPoint:NSMakePoint(side > 0 ? x - w : x, y) withAttributes:how];
    return w;
}

static const double SPANS[3] = { 86400, 7 * 86400, 30 * 86400 };
static NSString *const SPAN_NAMES[3] = { @"Day", @"Week", @"Month" };
// Where each of them can be clicked, from the right.
static NSRect span_box(int i) { return NSMakeRect(CHART_W - 14 - 46 * (3 - i), 4, 46, 24); }

// The pieces of time that are known, for each span: the same text as a list, one for each.
static NSArray<NSArray<NSString *> *> *g_steps;
// Where the pointer is on the diagram, or below 0, and the time that was clicked, or 0.
static double g_over = -1, g_pin;

#define PLOT_L 14.0
#define PLOT_R (CHART_W - 14 - 46)
#define PLOT_T 40.0
#define PLOT_B (CHART_H - 52)

// When the pointer's sample was taken, or 0.
static double time_at(double over) {
    const int64_t *p = g_growth.points.bytes;
    const NSUInteger n = g_growth.points.length / 16;
    if (!n || over < 0) return 0;
    const double now = (double)p[2 * n - 2], want = now - SPANS[g_growth.range] * (1 - part_of((over - PLOT_L) / (PLOT_R - PLOT_L)));
    NSUInteger at = n - 1;
    while (at > 0 && fabs((double)p[2 * at - 2] - want) <= fabs((double)p[2 * at] - want)) at--;
    return (double)p[2 * at];
}

// The time the list is about, or 0 when it's about all of the diagram.
static double time_shown(void) { return g_over >= 0 ? time_at(g_over) : g_pin; }

// Free space is asked more often than folders are read, so for this long the last piece is meant.
#define JUST_NOW 120

// The piece with this time in it: its text, and from when to when it goes.
static NSString *piece_at(double t, double *from, double *to) {
    if (t <= 0 || g_growth.range >= (int)g_steps.count) return nil;
    NSString *last = nil;
    for (NSString *piece in g_steps[(NSUInteger)g_growth.range]) {
        NSArray<NSString *> *f = [[piece componentsSeparatedByString:@"\n"].firstObject componentsSeparatedByString:@"\t"];
        if (f.count < 5) continue;
        *from = f[0].doubleValue;
        *to = f[2].doubleValue;
        if (t > *from && t <= *to) return piece;
        last = piece;
    }
    return t > *to && t <= *to + JUST_NOW ? last : nil;
}

static NSString *time_text(double t, NSString *how) {
    static NSDateFormatter *when;
    if (!when) when = [NSDateFormatter new];
    [when setLocalizedDateFormatFromTemplate:how];
    return [when stringFromDate:[NSDate dateWithTimeIntervalSince1970:t]];
}

// Draws the diagram with y down, the pointer at `over` or below 0, and the piece at `shown` marked.
static void draw_chart(double over, double shown) {
    const double left = PLOT_L, right = PLOT_R, top = PLOT_T, low = PLOT_B;
    NSColor *quiet = NSColor.secondaryLabelColor, *red = NSColor.systemRedColor, *line = NSColor.labelColor, *grid = [NSColor.labelColor colorWithAlphaComponent:.13];
    NSString *(^said)(NSUInteger) = ^NSString *(NSUInteger i) { return i < g_growth.words.count ? g_growth.words[i] : @""; };
    put_words(said(0), left, 8, 13, NSFontWeightSemibold, g_growth.alarm > .5 ? red : NSColor.labelColor, 0);
    for (int i = 0; i < 3; i++) put_words(SPAN_NAMES[i], NSMaxX(span_box(i)), 9, 11, i == g_growth.range ? NSFontWeightSemibold : NSFontWeightRegular, i == g_growth.range ? NSColor.labelColor : quiet, 1);
    const int64_t *p = g_growth.points.bytes;
    const NSUInteger n = g_growth.points.length / 16;
    [[NSColor.labelColor colorWithAlphaComponent:.3] setFill];
    NSRectFillUsingOperation(NSMakeRect(left, low, right - left, 1), NSCompositingOperationSourceOver);
    if (!n) return;
    const double span = SPANS[g_growth.range], now = (double)p[2 * n - 2], from = now - span;
    NSUInteger first = n - 1;
    while (first > 0 && (double)p[2 * first] > from) first--;
    double least = INFINITY, most = -INFINITY;
    for (NSUInteger i = first; i < n; i++) { const double v = (double)p[2 * i + 1]; least = fmin(least, v); most = fmax(most, v); }
    // Never closer than a hundredth of the disk, or noise would look like a mountain range.
    const double size = (double)g_growth.size, room = fmax((most - least) * 1.25, size * .01);
    double base = (least + most - room) / 2, roof = base + room;
    // A full disk is in the picture once it's near.
    if (size - most < room) { roof = size; base = fmin(least - room * .1, size - room); }
    double (^x_of)(double) = ^double(double t) { return left + (right - left) * part_of((t - from) / span); };
    double (^y_of)(double) = ^double(double v) { return low - (low - top) * (v - base) / (roof - base); };

    // Lines at round amounts of free space, about three of them.
    double step = pow(10, floor(log10((roof - base) / 2)));
    if (step * 5 <= (roof - base) / 2) step *= 5; else if (step * 2 <= (roof - base) / 2) step *= 2;
    for (double free = ceil((size - roof) / step) * step; free < size - base; free += step) {
        const double y = round(y_of(size - free));
        if (y > low - 6) continue;
        const bool full = free < step / 2;
        [(full ? [red colorWithAlphaComponent:.8] : grid) setFill];
        NSRectFillUsingOperation(NSMakeRect(left, y, right - left, 1), NSCompositingOperationSourceOver);
        put_words(full ? @"full" : bytes_text(free), CHART_W - 14, y - 6, 10, NSFontWeightRegular, full ? red : quiet, 1);
    }
    // Times: every six hours, every day, or every Monday.
    NSCalendar *days = NSCalendar.currentCalendar;
    NSDate *day = [days startOfDayForDate:[NSDate dateWithTimeIntervalSince1970:from]];
    for (int i = 0; i < 40 && day.timeIntervalSince1970 < now; i++) {
        for (int hour = 0; hour < (g_growth.range ? 1 : 24); hour += 6) {
            NSDate *at = [days dateBySettingHour:hour minute:0 second:0 ofDate:day options:0];
            const double t = at.timeIntervalSince1970;
            if (!at || t < from || t > now || (g_growth.range == 2 && [days component:NSCalendarUnitWeekday fromDate:at] != 2)) continue;
            const double x = round(x_of(t));
            [grid setFill];
            NSRectFillUsingOperation(NSMakeRect(x, top, 1, low - top + 3), NSCompositingOperationSourceOver);
            NSString *name = time_text(t, g_growth.range == 0 ? @"HHmm" : g_growth.range == 1 ? @"EEE" : @"dMMM");
            const double w = [name sizeWithAttributes:@{ NSFontAttributeName: [NSFont monospacedDigitSystemFontOfSize:10 weight:NSFontWeightRegular] }].width;
            if (x - w / 2 >= left - 6 && x + w / 2 <= right + 8) put_words(name, x - w / 2, low + 4, 10, NSFontWeightRegular, quiet, 0);
        }
        day = [days dateByAddingUnit:NSCalendarUnitDay value:1 toDate:day options:0];
    }

    // What the list is about.
    double since = 0, until = 0;
    NSRect band = NSZeroRect;
    if (piece_at(shown, &since, &until)) {
        const double a = x_of(since), b = fmax(x_of(until), a + 3);
        band = NSMakeRect(a, top - 4, b - a, low - top + 4);
        [[red colorWithAlphaComponent:.2] setFill];
        NSRectFillUsingOperation(band, NSCompositingOperationSourceOver);
    }
    NSBezierPath *path = [NSBezierPath bezierPath];
    const double x1 = x_of((double)p[2 * first]);
    [path moveToPoint:NSMakePoint(x1, y_of((double)p[2 * first + 1]))];
    for (NSUInteger i = first + 1; i < n; i++) [path lineToPoint:NSMakePoint(x_of((double)p[2 * i]), y_of((double)p[2 * i + 1]))];
    const double xn = x_of(now), yn = y_of((double)p[2 * n - 1]);
    NSBezierPath *under = [path copy];
    [under lineToPoint:NSMakePoint(xn, low)]; [under lineToPoint:NSMakePoint(x1, low)]; [under closePath];
    // It's darkest at the line, so the path is what stands out.
    [[[NSGradient alloc] initWithStartingColor:[line colorWithAlphaComponent:.2] endingColor:[line colorWithAlphaComponent:.03]] drawInBezierPath:under angle:90];
    path.lineWidth = 1.6; path.lineJoinStyle = NSLineJoinStyleRound;
    [line setStroke]; [path stroke];
    if (band.size.width > 0) {
        [NSGraphicsContext saveGraphicsState];
        [NSBezierPath clipRect:NSInsetRect(band, -1, 0)];
        path.lineWidth = 2.2;
        [red setStroke]; [path stroke];
        [NSGraphicsContext restoreGraphicsState];
    }
    [(g_growth.alarm > .5 ? red : line) setFill];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(xn - 3, yn - 3, 6, 6)] fill];

    NSString *below = said((NSUInteger)g_growth.range + 1), *more = said(4);
    if (shown > 0) {
        NSUInteger at = first;
        for (NSUInteger i = first; i < n; i++) if (fabs((double)p[2 * i] - shown) < fabs((double)p[2 * at] - shown)) at = i;
        const double x = x_of((double)p[2 * at]), y = y_of((double)p[2 * at + 1]);
        if (over >= 0) { [quiet setFill]; NSRectFillUsingOperation(NSMakeRect(x - .5, top - 4, 1, low - top + 4), NSCompositingOperationSourceOver); }
        [NSColor.labelColor setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x - 3, y - 3, 6, 6)] fill];
        below = [NSString stringWithFormat:@"%@ free, %@", bytes_text(size - (double)p[2 * at + 1]), time_text((double)p[2 * at], g_growth.range == 0 ? @"HHmm" : @"EEEdMMMHHmm")];
        more = since <= 0 ? @"" : g_pin > since && g_pin <= until ? @"Click to let go" : @"Click to keep this in the list";
    }
    put_words(below, left, low + 20, 11, NSFontWeightRegular, NSColor.labelColor, 0);
    put_words(more, left, low + 34, 11, NSFontWeightRegular, shown <= 0 && g_growth.alarm > .5 ? red : quiet, 0);
}

@interface BloodworkChart : NSView
@end
@implementation BloodworkChart
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)dirty { (void)dirty; draw_chart(g_over, time_shown()); }
- (instancetype)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil]];
    return self;
}
- (void)mouseMoved:(NSEvent *)event {
    const NSPoint at = [self convertPoint:event.locationInWindow fromView:nil];
    [self point:at.y > 30 && at.y < PLOT_B + 16 ? at.x : -1];
}
- (void)point:(double)over {
    double from = 0, to = 0;
    NSString *was = piece_at(time_shown(), &from, &to);
    const bool all = time_shown() <= 0;
    g_over = over;
    self.needsDisplay = YES;
    if (all || time_shown() <= 0 || was != piece_at(time_shown(), &from, &to)) fill_movers();
}
- (void)mouseExited:(NSEvent *)event { (void)event; [self point:-1]; }
- (void)mouseUp:(NSEvent *)event {
    const NSPoint at = [self convertPoint:event.locationInWindow fromView:nil];
    for (int i = 0; i < 3; i++) if (NSPointInRect(at, span_box(i)) && g_growth.range != i) { g_growth.range = i; g_pin = 0; }
    if (g_over >= 0) {
        double from = 0, to = 0;
        const double t = time_at(g_over);
        if (piece_at(t, &from, &to)) g_pin = g_pin > from && g_pin <= to ? 0 : t;
    }
    fill_movers();
    self.needsDisplay = YES;
}
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityImageRole; }
- (NSString *)accessibilityLabel { return [g_growth.words componentsJoinedByString:@", "]; }
@end
static BloodworkChart *g_chart;

// The icon at seven stages, and the diagram as it is now for each span, on light and on dark.
static NSAttributedString *mover_title(NSArray<NSString *> *f, bool picked);
static NSString *list_head(double shown);
static NSArray<NSArray<NSString *> *> *list_rows(double shown);

// The dots of a list's rows, from 0 to 1.
static NSArray<NSNumber *> *dots_of(NSUInteger list) {
    NSMutableArray<NSNumber *> *out = [NSMutableArray new];
    if (list < g_moved.count) for (NSString *line in [g_moved[list] componentsSeparatedByString:@"\n"]) {
        NSArray<NSString *> *f = [line componentsSeparatedByString:@"\t"];
        if (f.count == 6 && f[4].doubleValue > 0) [out addObject:@(f[4].doubleValue / 100)];
    }
    return out;
}

uint64_t bloodwork_tray_preview(const uint8_t *path, uint64_t len) {
    @autoreleasepool {
        const double k = 3, w = CHART_W * 3 + 40, h = CHART_H + 60 + (g_moved.count ? 250 : 64);
        NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:(NSInteger)(w * k) pixelsHigh:(NSInteger)(h * 2 * k) bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        rep.size = NSMakeSize(w, h * 2);
        NSGraphicsContext *plain = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
        CGContextTranslateCTM(plain.CGContext, 0, h * 2);
        CGContextScaleCTM(plain.CGContext, 1, -1);
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:plain.CGContext flipped:YES];
        for (int dark = 0; dark < 2; dark++) {
            [[NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua] performAsCurrentDrawingAppearance:^{
                [(dark ? [NSColor colorWithWhite:.16 alpha:1] : [NSColor colorWithWhite:.95 alpha:1]) setFill];
                NSRectFill(NSMakeRect(0, h * dark, w, h));
                // From nothing at all to everything, and the one for what's in the list.
                static const double shown[9][7] = { { 0 }, { 0, .2 }, { 0, .5, .3, .2 }, { .2, .65, .4 }, { .5, .7, .5, .3, .2 }, { 1 }, { 1, .3, .2 }, { 1, .8, .6, .4, .3, .2 }, { 1, 1, 1, 1, 1, 1, 1 } };
                for (int i = 0; i < 10; i++) {
                    NSMutableArray<NSNumber *> *grown = [NSMutableArray new];
                    if (i < 9) for (int k = 1; k < 7; k++) [grown addObject:@(shown[i][k])];
                    NSImage *icon = icon_of(i < 9 ? shown[i][0] : g_growth.alarm, i < 9 ? grown : dots_of(0), i < 9 ? 0 : g_growth.red);
                    if (icon.template) { NSImage *t = [icon copy]; t.template = NO; icon = t; if (dark) continue; }
                    [icon drawInRect:NSMakeRect(20 + i * 56, h * dark + 8, 36, 36) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
                    [icon drawInRect:NSMakeRect(620 + i * 30, h * dark + 18, 18, 18) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
                }
                for (int i = 0; i < 8 && !g_moved.count; i++) {
                    NSImage *icon = scan_icon(i / 8.0, dark ? NSColor.whiteColor : NSColor.blackColor);
                    icon.template = NO;
                    [icon drawInRect:NSMakeRect(20 + i * 36, h * dark + h - 40, 32, 32) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
                }
                for (int i = 0; i < 10 && !g_moved.count; i++) {
                    NSMutableArray<NSNumber *> *grown = [NSMutableArray new];
                    if (i < 9) for (int k = 1; k < 7; k++) [grown addObject:@(shown[i][k])];
                    [dock_icon(i < 9 ? shown[i][0] : g_growth.alarm, grown, i < 9 ? 0 : g_growth.red) drawInRect:NSMakeRect(330 + i * 60, h * dark + h - 58, 58, 58) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
                }
                const int was = g_growth.range;
                // The first two with their biggest change picked.
                double picked[3] = { 0 };
                for (NSUInteger i = 0; i < 2 && i < g_steps.count; i++) {
                    double most = 0;
                    for (NSString *piece in g_steps[i]) {
                        NSArray<NSString *> *f = [[piece componentsSeparatedByString:@"\n"].firstObject componentsSeparatedByString:@"\t"];
                        if (f.count == 5 && fabs(f[3].doubleValue) > most) { most = fabs(f[3].doubleValue); picked[i] = f[2].doubleValue; }
                    }
                }
                for (int i = 0; i < 3; i++) {
                    [NSGraphicsContext saveGraphicsState];
                    NSAffineTransform *move = [NSAffineTransform transform];
                    [move translateXBy:10 + i * (CHART_W + 10) yBy:h * dark + 52];
                    [move concat];
                    g_growth.range = i;
                    draw_chart(-1, picked[i]);
                    [NSGraphicsContext restoreGraphicsState];
                }
                for (NSUInteger i = 0; i < g_moved.count && i < 3; i++) {
                    double y = h * dark + CHART_H + 60;
                    g_growth.range = (int)i;
                    put_words(list_head(picked[i]), 14 + i * (CHART_W + 10), y, 11, NSFontWeightSemibold, NSColor.secondaryLabelColor, 0);
                    y += 20;
                    for (NSArray<NSString *> *f in list_rows(picked[i])) {
                        NSMutableAttributedString *title = [mover_title(f, picked[i] > 0) mutableCopy];
                        [title addAttribute:NSForegroundColorAttributeName value:NSColor.labelColor range:NSMakeRange(0, [title.string rangeOfString:@"\t"].location)];
                        if (f[1].length) [dot_of(f[4].doubleValue / 100) drawInRect:NSMakeRect(10 + i * (CHART_W + 10), y + 3, 12, 12)];
                        [title drawInRect:NSMakeRect(28 + i * (CHART_W + 10), y, CHART_W - 36, 40)];
                        y += title.size.height + 6;
                    }
                }
                g_growth.range = was;
            }];
        }
        [NSGraphicsContext restoreGraphicsState];
        NSString *to = [[NSString alloc] initWithBytes:path length:len encoding:NSUTF8StringEncoding];
        return [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:to atomically:YES];
    }
}
