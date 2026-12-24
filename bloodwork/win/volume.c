// Reads a drive's file table straight from the drive, which takes administrator rights.
#include <windows.h>
#include <winioctl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static HANDLE open_drive(uint32_t letter, DWORD access, DWORD flags) {
    wchar_t path[] = L"\\\\.\\?:";
    path[4] = (wchar_t)letter;
    return CreateFileW(path, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, flags, NULL);
}

static bool spins(HANDLE drive) {
    STORAGE_PROPERTY_QUERY ask = { .PropertyId = StorageDeviceSeekPenaltyProperty, .QueryType = PropertyStandardQuery };
    DEVICE_SEEK_PENALTY_DESCRIPTOR said = { 0 };
    DWORD n;
    return DeviceIoControl(drive, IOCTL_STORAGE_QUERY_PROPERTY, &ask, sizeof ask, &said, sizeof said, &n, NULL) && n >= sizeof said && said.IncursSeekPenalty;
}

// Where a part of the table lies on the drive: for each piece its place in the part, its place on the drive and
// its length, in bytes. Returns how many there are, or 0 when it can't say.
static size_t pieces_of(uint32_t letter, const wchar_t *part, uint64_t cluster, uint64_t *pieces, size_t cap) {
    wchar_t name[64];
    swprintf(name, 64, L"\\\\.\\%lc:\\%ls", (wchar_t)letter, part);
    HANDLE table = CreateFileW(name, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (table == INVALID_HANDLE_VALUE) return 0;
    STARTING_VCN_INPUT_BUFFER from = { 0 };
    union { RETRIEVAL_POINTERS_BUFFER b; uint8_t room[65536]; } *got = malloc(sizeof *got);
    size_t found = 0;
    for (bool more = got != NULL; more;) {
        DWORD n;
        BOOL all = DeviceIoControl(table, FSCTL_GET_RETRIEVAL_POINTERS, &from, sizeof from, got, sizeof *got, &n, NULL);
        if (!all && GetLastError() != ERROR_MORE_DATA) { found = 0; break; }
        int64_t at = got->b.StartingVcn.QuadPart;
        for (DWORD i = 0; i < got->b.ExtentCount; i++) {
            int64_t next = got->b.Extents[i].NextVcn.QuadPart, lcn = got->b.Extents[i].Lcn.QuadPart;
            if (lcn < 0 || (found + 1) * 3 > cap) { found = 0; all = TRUE; break; }
            pieces[found * 3] = (uint64_t)at * cluster;
            pieces[found * 3 + 1] = (uint64_t)lcn * cluster;
            pieces[found * 3 + 2] = (uint64_t)(next - at) * cluster;
            found++;
            at = next;
        }
        from.StartingVcn.QuadPart = at;
        more = !all;
    }
    free(got);
    CloseHandle(table);
    return found;
}

// Opens drive 'letter'. 'about' gets the size of a record, the bytes of the table that have been used, whether
// the drive has a head that moves, how many pieces the table is in, and how many the map of its records that
// are in use is in. That one's pieces come after the table's. Returns 0 when it can't: no rights, or not NTFS.
uint64_t bloodwork_table_open(uint32_t letter, uint64_t *about, size_t about_n, uint64_t *pieces, size_t cap) {
    if (about_n < 5) return 0;
    HANDLE plain = open_drive(letter, GENERIC_READ, 0);
    if (plain == INVALID_HANDLE_VALUE) return 0;
    NTFS_VOLUME_DATA_BUFFER v;
    DWORD n;
    size_t found = 0;
    if (DeviceIoControl(plain, FSCTL_GET_NTFS_VOLUME_DATA, NULL, 0, &v, sizeof v, &n, NULL)) {
        found = pieces_of(letter, L"$MFT", v.BytesPerCluster, pieces, cap);
        about[0] = v.BytesPerFileRecordSegment;
        about[1] = (uint64_t)v.MftValidDataLength.QuadPart;
        about[2] = spins(plain);
        about[3] = found;
        about[4] = pieces_of(letter, L"$MFT::$BITMAP", v.BytesPerCluster, pieces + found * 3, cap - found * 3);
    }
    CloseHandle(plain);
    HANDLE drive = found ? open_drive(letter, GENERIC_READ, FILE_FLAG_NO_BUFFERING | FILE_FLAG_OVERLAPPED) : INVALID_HANDLE_VALUE;
    return drive == INVALID_HANDLE_VALUE ? 0 : (uint64_t)(uintptr_t)drive;
}

// Memory the drive can write to directly. Each thread keeps one.
static _Thread_local uint8_t *t_room;
static _Thread_local size_t t_size;

// Reads 'len' bytes at 'at' into 'out'. Any number of threads can. Returns 0 when it fails.
uint64_t bloodwork_table_read(uint64_t drive, uint64_t at, uint8_t *out, size_t len) {
    if (t_size < len) {
        if (t_room) VirtualFree(t_room, 0, MEM_RELEASE);
        t_room = VirtualAlloc(NULL, len, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        t_size = t_room ? len : 0;
        if (!t_room) return 0;
    }
    OVERLAPPED o = { .Offset = (DWORD)at, .OffsetHigh = (DWORD)(at >> 32), .hEvent = CreateEventW(NULL, TRUE, FALSE, NULL) };
    DWORD n = 0;
    BOOL ok = ReadFile((HANDLE)(uintptr_t)drive, t_room, (DWORD)len, NULL, &o) || GetLastError() == ERROR_IO_PENDING;
    if (ok) ok = GetOverlappedResult((HANDLE)(uintptr_t)drive, &o, &n, TRUE);
    CloseHandle(o.hEvent);
    if (!ok || n != len) return 0;
    memcpy(out, t_room, len);
    return 1;
}

void bloodwork_table_done(void) { if (t_room) VirtualFree(t_room, 0, MEM_RELEASE); t_room = NULL; t_size = 0; }
void bloodwork_table_close(uint64_t drive) { CloseHandle((HANDLE)(uintptr_t)drive); }
