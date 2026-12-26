// The drives that are there. As volumes.m on the Mac.
#include "win.h"
#include <stdio.h>

static bool serial_of(const wchar_t *root, wchar_t *name, DWORD room, DWORD *serial) {
    return GetVolumeInformationW(root, name, room, serial, NULL, NULL, NULL, 0);
}

uint64_t bloodwork_volume_id(const uint8_t *path, size_t len, uint8_t *out, size_t cap) {
    if (len < 2 || path[1] != ':' || cap < 9) return 0;
    const wchar_t root[] = { (wchar_t)path[0], L':', L'\\', 0 };
    DWORD serial;
    if (!serial_of(root, NULL, 0, &serial)) return 0;
    char id[9];
    snprintf(id, sizeof id, "%08lX", (unsigned long)serial);
    memcpy(out, id, 8);
    return 8;
}

uint64_t bloodwork_mounts(void) { return GetLogicalDrives(); }

uint64_t bloodwork_volumes(uint8_t *out, size_t cap) {
    size_t at = 0;
    const DWORD there = GetLogicalDrives();
    for (int i = 0; i < 26; i++) {
        if (!(there >> i & 1)) continue;
        const wchar_t root[] = { (wchar_t)(L'A' + i), L':', L'\\', 0 };
        const UINT type = GetDriveTypeW(root);
        if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE && type != DRIVE_REMOTE) continue;
        wchar_t wide[MAX_PATH + 1] = L"";
        DWORD serial;
        ULARGE_INTEGER left, all;
        if (!serial_of(root, wide, MAX_PATH + 1, &serial) || !GetDiskFreeSpaceExW(root, &left, &all, NULL)) continue;
        char name[1024] = "", line[1400];
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, name, sizeof name, NULL, NULL);
        if (!name[0]) snprintf(name, sizeof name, "Drive %c:", 'A' + i);
        const int n = snprintf(line, sizeof line, "%c:\t%s\t%llu\t%llu\t%s\t%08lX\t\n", 'A' + i, name, (unsigned long long)all.QuadPart, (unsigned long long)left.QuadPart,
                               type == DRIVE_FIXED ? "internal" : type == DRIVE_REMOTE ? "network" : "external", (unsigned long)serial);
        if (n <= 0 || n >= (int)sizeof line || at + (size_t)n > cap) break;
        memcpy(out + at, line, (size_t)n);
        at += (size_t)n;
    }
    return at;
}
