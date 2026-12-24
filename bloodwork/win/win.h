// What the Mac's C files take from POSIX and Darwin, for Windows. Paths reach Blood as UTF-8 with forward
// slashes, such as C:/Users.
#pragma once
#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef SRWLOCK pthread_mutex_t;
typedef CONDITION_VARIABLE pthread_cond_t;
#define PTHREAD_MUTEX_INITIALIZER SRWLOCK_INIT
#define PTHREAD_COND_INITIALIZER CONDITION_VARIABLE_INIT
#define pthread_mutex_lock(m) AcquireSRWLockExclusive(m)
#define pthread_mutex_unlock(m) ReleaseSRWLockExclusive(m)
#define pthread_cond_wait(c, m) SleepConditionVariableSRW(c, m, INFINITE, 0)
#define pthread_cond_signal(c) WakeConditionVariable(c)
#define strncasecmp _strnicmp

// Runs 'what' on a thread of its own.
bool win_beside(void (*what)(void *), void *with);
// Nanoseconds since some time in the past.
uint64_t win_clock(void);
// A path for Windows, of any length. Free it. NULL when it isn't UTF-8.
wchar_t *win_path(const uint8_t *path, size_t len);
// A path as Blood has it. Returns its length, or 0 when it doesn't fit. Half surrogate pairs survive the way back.
size_t win_plain(const wchar_t *path, size_t n, uint8_t *out, size_t room);
size_t win_utf8(const wchar_t *s, size_t n, uint8_t *out, size_t room);
// UTF-8 as UTF-16 with a zero at its end. Free it.
wchar_t *win_wide(const uint8_t *s, size_t len);
// Seconds since 1970.
int64_t win_unix(LARGE_INTEGER t);
