// Lets a script use the app without a window: with --headless-daemon and BLOODWORK_DRIVE set to a folder, it does
// what's in the file "in" there, line by line, and saves pictures of what it shows.
//   move X Y      down MODS X Y      up X Y      wheel MODS DX DY      key MODS CODE      text WORDS
//   wait MS       shot PATH (PATH.done says it's there)               quit
// MODS: 1 Command, 2 Shift, 4 Option, 8 Control. Points from the top left.
#include <dlfcn.h>
static void drive_headless(uint64_t host, UiMetal *metal) {
    static char at[1024], line[4096];
    static long read_to = 0;
    static uint64_t resume = 0, owner = 0;
    static int state = 0;
    if (state == 0) { const char *dir = getenv("BLOODWORK_DRIVE"); state = dir ? 1 : -1; if (dir) snprintf(at, sizeof at, "%s/in", dir); owner = host; }
    if (state < 0 || host != owner || clock_gettime_nsec_np(CLOCK_UPTIME_RAW) < resume) return;
    FILE *f = fopen(at, "r");
    if (!f) return;
    // One pointer event per frame, as from a hand. A line that isn't finished yet waits.
    if (fseek(f, read_to, SEEK_SET) == 0 && fgets(line, sizeof line, f) && strchr(line, '\n')) {
        read_to = ftell(f);
        line[strcspn(line, "\n")] = 0;
        double a = 0, b = 0; int m = 0; unsigned c = 0;
        if (sscanf(line, "move %lf %lf", &a, &b) == 2) blood_ui_post_event(host, 3u, 0, (int64_t)lround(a * 16), (int64_t)lround(b * 16));
        else if (sscanf(line, "down %d %lf %lf", &m, &a, &b) == 3) blood_ui_post_event(host, 4u, (uint64_t)m, (int64_t)lround(a * 16), (int64_t)lround(b * 16));
        else if (sscanf(line, "up %lf %lf", &a, &b) == 2) blood_ui_post_event(host, 5u, 0, (int64_t)lround(a * 16), (int64_t)lround(b * 16));
        else if (sscanf(line, "wheel %d %lf %lf", &m, &a, &b) == 3) blood_ui_post_event(host, 6u, (uint64_t)m | UI_WHEEL_PRECISE, (int64_t)lround(a * 16), (int64_t)lround(b * 16));
        else if (sscanf(line, "key %d %u", &m, &c) == 2) blood_ui_post_event(host, 7u, (uint64_t)m, c, 0);
        else if (strncmp(line, "text ", 5) == 0) {
            NSString *words = [NSString stringWithUTF8String:line + 5] ?: @"";
            for (NSUInteger i = 0; i < words.length; i++) blood_ui_post_event(host, 8u, 0, 0, [words characterAtIndex:i]);
        }
        else if (strncmp(line, "tell ", 5) == 0) { void (*tell)(uint8_t) = (void (*)(uint8_t))dlsym(RTLD_DEFAULT, "bloodwork_ui_send"); if (tell) tell((uint8_t)line[5]); }
        else if (sscanf(line, "wait %lf", &a) == 1) resume = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) + (uint64_t)(a * 1e6);
        else if (strncmp(line, "shot ", 5) == 0) {
            char done[4200]; snprintf(done, sizeof done, "%s.done", line + 5);
            bool ok = ui_metal_save_png(metal, line + 5);
            FILE *d = fopen(done, "w");
            if (d) { fputs(ok ? "ok" : "failed", d); fclose(d); }
        }
        else if (strcmp(line, "quit") == 0) exit(0);
    }
    fclose(f);
}
