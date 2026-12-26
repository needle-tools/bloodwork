// The disks that are there: what they're called, how full they are, and which one a path is on.
#import <Foundation/Foundation.h>
#include <notify.h>
#include <sys/attr.h>
#include <sys/mount.h>
#include <unistd.h>

void bloodwork_events_poke(void);

// Asks the kernel for what it knows already, so a server that doesn't answer holds nothing up.
static int all_mounts(struct statfs **out) {
    int n = getfsstat(NULL, 0, MNT_NOWAIT);
    if (n <= 0) return 0;
    *out = calloc((size_t)n + 8, sizeof **out);
    return *out ? getfsstat(*out, (n + 8) * (int)sizeof **out, MNT_NOWAIT) : 0;
}

// The volume's own number, or where it comes from when it's on a server.
static void identify(const struct statfs *s, char *out, size_t cap) {
    out[0] = 0;
    if (s->f_flags & MNT_LOCAL) {
        struct attrlist want = { .bitmapcount = ATTR_BIT_MAP_COUNT, .volattr = ATTR_VOL_INFO | ATTR_VOL_UUID };
        struct { uint32_t len; uuid_t id; } __attribute__((packed)) got;
        if (getattrlist(s->f_mntonname, &want, &got, sizeof got, 0) == 0 && got.len >= sizeof got && !uuid_is_null(got.id)) { uuid_unparse_upper(got.id, out); return; }
    }
    // A disk without a number is told apart by its size at least.
    if (s->f_flags & MNT_LOCAL) snprintf(out, cap, "%s:%llu", s->f_fstypename, (unsigned long long)s->f_blocks * s->f_bsize);
    else strlcpy(out, s->f_mntfromname, cap);
    for (char *c = out; *c; c++) if (*c == ' ' || *c == '\t' || *c == '\n') *c = '_';
}

static const struct statfs *mount_at(const struct statfs *all, int n, const char *path) {
    const struct statfs *best = NULL;
    size_t most = 0;
    for (int i = 0; i < n; i++) {
        const char *m = all[i].f_mntonname;
        const size_t len = strlen(m);
        if (len >= most && strncmp(path, m, len) == 0 && (len == 1 || path[len] == 0 || path[len] == '/')) { best = &all[i]; most = len; }
    }
    return best;
}

// Which volume a path is on.
uint64_t bloodwork_volume_id(const uint8_t *path, size_t len, uint8_t *out, size_t cap) {
    char z[4096], id[1200];
    if (len >= sizeof z) return 0;
    memcpy(z, path, len);
    z[len] = 0;
    struct statfs *all = NULL;
    const int n = all_mounts(&all);
    const struct statfs *s = mount_at(all, n, z);
    size_t got = 0;
    if (s) { identify(s, id, sizeof id); got = strlen(id); if (got > cap) got = 0; memcpy(out, id, got); }
    free(all);
    return got;
}

// Changes when something is mounted or taken away. The first call has the engine woken up for it.
uint64_t bloodwork_mounts(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        int token;
        dispatch_queue_t q = dispatch_queue_create("tools.needle.bloodwork.volumes", DISPATCH_QUEUE_SERIAL);
        notify_register_dispatch("com.apple.system.kernel.mount", &token, q, ^(int t) { (void)t; bloodwork_events_poke(); });
        notify_register_dispatch("com.apple.system.kernel.unmount", &token, q, ^(int t) { (void)t; bloodwork_events_poke(); });
    });
    struct statfs *all = NULL;
    const int n = all_mounts(&all);
    uint64_t h = 0xcbf29ce484222325u;
    for (int i = 0; i < n; i++) {
        for (const char *c = all[i].f_mntonname; *c; c++) h = (h ^ (uint8_t)*c) * 0x100000001b3u;
        for (const char *c = all[i].f_mntfromname; *c; c++) h = (h ^ (uint8_t)*c) * 0x100000001b3u;
        h = (h ^ (uint32_t)all[i].f_fsid.val[0]) * 0x100000001b3u;
    }
    free(all);
    return h;
}

// Those someone would call a disk, one per line: path, name, size, free, kind, volume, container.
uint64_t bloodwork_volumes(uint8_t *out, size_t cap) {
    @autoreleasepool {
        NSMutableString *text = [NSMutableString string];
        struct statfs *all = NULL;
        const int n = all_mounts(&all);
        for (int i = 0; i < n; i++) {
            const struct statfs *s = &all[i];
            const bool main = strcmp(s->f_mntonname, "/") == 0;
            if (!main && ((s->f_flags & MNT_DONTBROWSE) || strncmp(s->f_mntonname, "/System/", 8) == 0 || s->f_blocks == 0)) continue;
            NSString *path = [NSFileManager.defaultManager stringWithFileSystemRepresentation:s->f_mntonname length:strlen(s->f_mntonname)];
            const bool local = s->f_flags & MNT_LOCAL;
            NSString *name = main ? nil : path.lastPathComponent, *kind = @"network";
            int64_t size = (int64_t)s->f_blocks * s->f_bsize, room = (int64_t)s->f_bavail * s->f_bsize;
            if (local) {
                NSURL *url = [NSURL fileURLWithPath:path isDirectory:YES];
                NSDictionary *is = [url resourceValuesForKeys:@[NSURLVolumeLocalizedNameKey, NSURLVolumeIsInternalKey, NSURLVolumeAvailableCapacityForImportantUsageKey] error:nil];
                name = is[NSURLVolumeLocalizedNameKey] ?: name;
                room = MAX(room, [is[NSURLVolumeAvailableCapacityForImportantUsageKey] longLongValue]);
                kind = main || [is[NSURLVolumeIsInternalKey] boolValue] ? @"internal" : @"external";
            }
            // disk3s5 and disk3s1s1 share the space of disk3.
            NSString *box = @"";
            int whole;
            if (strcmp(s->f_fstypename, "apfs") == 0 && sscanf(s->f_mntfromname, "/dev/disk%d", &whole) == 1) box = [NSString stringWithFormat:@"disk%d", whole];
            char id[1200];
            identify(s, id, sizeof id);
            name = [[name ?: path componentsSeparatedByCharactersInSet:NSCharacterSet.controlCharacterSet] componentsJoinedByString:@" "];
            if ([path rangeOfCharacterFromSet:NSCharacterSet.newlineCharacterSet].location != NSNotFound) continue;
            [text appendFormat:@"%@\t%@\t%lld\t%lld\t%@\t%s\t%@\n", path, name, size, room, kind, id, box];
        }
        free(all);
        NSData *raw = [text dataUsingEncoding:NSUTF8StringEncoding];
        if (raw.length > cap) return 0;
        memcpy(out, raw.bytes, raw.length);
        return raw.length;
    }
}
