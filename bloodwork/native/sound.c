// The instrument's sounds. Every cue is made once from
// noise, a damped housing and a small room, then played at slightly different rates and weights.
// The device only runs while something sounds, so a silent app costs nothing.
#include <math.h>
#ifdef _WIN32
#include "../win/win.h"
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
// The headers name these but no library has them.
DEFINE_GUID(CLSID_MMDeviceEnumerator, 0xBCDE0395, 0xE52F, 0x467C, 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E);
DEFINE_GUID(IID_IMMDeviceEnumerator, 0xA95664D2, 0x9614, 0x4F35, 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6);
DEFINE_GUID(IID_IAudioClient, 0x1CB9AD4C, 0xDBFA, 0x4C32, 0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2);
DEFINE_GUID(IID_IAudioRenderClient, 0xF294ACFC, 0x3146, 0x4483, 0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2);
#define clock_gettime_nsec_np(which) win_clock()
#define arc4random() ((uint32_t)rand() << 17 ^ (uint32_t)rand())
#define beside(what) win_beside(what, NULL)
#else
#include <AudioToolbox/AudioToolbox.h>
#include <pthread.h>
#define beside(what) dispatch_async_f(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), NULL, what)
#endif
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { RATE = 48000, CUES = 13, VOICES = 24 };
enum { SELECT, RELEASE, FILE_, CONTROL, FOCUS, STAGE, WIRE, APPEAR, DISAPPEAR, ENTER, LEAVE, SEARCH, SESSION };
static const struct { uint32_t cutoff; double lock, duration; } KIND[CUES] = {
    { 360, .021, .32 }, { 295, .032, .24 }, { 410, .013, .27 }, { 475, .008, .16 }, { 635, .006, .105 }, { 440, .009, .115 },
    { 427, .012, .18 }, { 345, .016, .21 }, { 280, .019, .21 }, { 330, .058, .92 }, { 315, .044, .92 }, { 415, .035, .5 }, { 320, .062, .63 } };

typedef struct { float *left, *right; uint32_t frames; } Cue;
typedef struct { const Cue *cue; double at, rate; float left, right, level, falloff; uint32_t wait, hold; } Voice;

static struct {
    Cue cue[CUES];
    Voice voice[VOICES];
    float *grain;
#ifndef _WIN32
    AudioComponentInstance unit;
#endif
    pthread_mutex_t lock;       // guards the voices and the bed; held for microseconds
    bool failed, running;
    double volume, wanted;
    // The bed: grain heard while the map moves.
    double bed_at, bed_rate, bed_level, bed_goal, bed_pan, bed_pan_goal, bed_rate_goal, bearing, bearing_goal, q, q_goal, bed_time;
    double b1[2], b2[2];        // state of the two filters
    double silent;              // seconds since the last sound
    uint32_t strikes;
    double last, last_tick, last_wire, last_crowd, last_touch;
    int previous;
} S = { .lock = PTHREAD_MUTEX_INITIALIZER, .last = -1e9, .last_tick = -1e9, .last_wire = -1e9, .last_crowd = -1e9, .last_touch = -1e9, .previous = -1 };

static double seconds(void) { return (double)clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9; }

// JavaScript rounds halves up and keeps doubles in between, so this does too.
uint32_t bloodwork_sound_render(uint32_t kind, float *left, float *right, uint32_t room_for) {
    if (kind >= CUES) return 0;
    const uint32_t cutoff = KIND[kind].cutoff;
    const double lock = KIND[kind].lock;
    const uint32_t frames = (uint32_t)floor(KIND[kind].duration * RATE + 0.5);
    if (!left || room_for < frames) return frames;
    const bool depth = kind == ENTER || kind == LEAVE, opening = kind == ENTER || kind == APPEAR;
    const bool release = kind == RELEASE || kind == LEAVE || kind == DISAPPEAR, fluid = kind == WIRE || kind == APPEAR || kind == DISAPPEAR;
    const bool detent = kind == STAGE || kind == FOCUS;
    uint32_t seed = cutoff;
#define NOISE() (seed = seed * 1664525u + 1013904223u, (double)seed / 2147483648.0 - 1)
    const double alpha = 1 - exp(-2 * M_PI * cutoff / RATE), decay = detent ? .0045 : fluid ? .014 : .011;
    const double air = depth ? .092 : kind == SESSION ? .057 : .033, vent = depth ? .37 : kind == SEARCH || kind == SESSION ? .18 : 0;
    double rough = 0, body = 0, base = 0, air_l = 0, air_r = 0, low_l = 0, low_r = 0;
    for (uint32_t i = 0; i < frames; i++) {
        const double t = (double)i / RATE;
        rough += (NOISE() - rough) * alpha;
        body += (rough - body) * alpha;
        base += (body - base) * .016;
        const double touch = (1 - exp(-t / (fluid ? .003 : .001))) * exp(-t / decay), stop = exp(-fabs(t - lock) / (detent ? .0018 : .004));
        const double force = release ? touch * .42 + stop * .8 : touch + stop * (fluid ? .13 : .46);
        const double impact = (body - base) * force * (detent ? .95 : fluid ? .98 : .74);
        const double progress = fmin(1, t / (2 * air)), flow = .034 + .043 * (opening ? progress : 1 - progress);
        air_l += (NOISE() - air_l) * flow;
        air_r += (NOISE() - air_r) * flow;
        low_l += (air_l - low_l) * .022;
        low_r += (air_r - low_r) * .022;
        const double pressure = vent * (t / air) * exp(-t / air) + force * .08;
        left[i] = (float)(impact + (air_l - low_l) * pressure);
        right[i] = (float)(impact + (air_r - low_r) * pressure);
    }
#undef NOISE
    float room[761 + 1061 + 1453 + 1879] = { 0 };
    double a = 0, b = 0, c = 0, d = 0, shell_l = 0, shell_r = 0;
    for (uint32_t i = 0; i < frames; i++) {
        shell_l += (left[i] - shell_l) * .115;
        shell_r += (right[i] - shell_r) * .115;
        left[i] = (float)shell_l; right[i] = (float)shell_r;
        const uint32_t ia = i % 761, ib = 761 + i % 1061, ic = 1822 + i % 1453, id = 3275 + i % 1879;
        a += (room[ia] - a) * .45; b += (room[ib] - b) * .39; c += (room[ic] - c) * .35; d += (room[id] - d) * .42;
        const double back = depth ? .403 : .316;
        room[ia] = (float)(left[i] + (a + b + c + d) * back);
        room[ib] = (float)(right[i] + (a - b + c - d) * back);
        room[ic] = (float)((a + b - c - d) * back);
        room[id] = (float)((a - b - c + d) * back);
        const double fade = fmin(1, fmin(i / 48.0, ((double)frames - 1 - i) / 2800));
        left[i] = (float)((left[i] + (a - c) * .25) * fade);
        right[i] = (float)((right[i] + (b + d) * .25) * fade);
    }
    return frames;
}

// One sample through a filter as WebAudio defines them. `band` passes a band, otherwise what's below.
static double filter(double x, double hz, double q, bool band, double z[2]) {
    const double w = 2 * M_PI * hz / RATE, sn = sin(w), cs = cos(w);
    const double alpha = band ? sn / (2 * q) : sn / (2 * pow(10, q / 20));
    const double a0 = 1 + alpha, a1 = -2 * cs / a0, a2 = (1 - alpha) / a0;
    const double b0 = (band ? alpha : (1 - cs) / 2) / a0, b1 = band ? 0 : (1 - cs) / a0, b2 = band ? -alpha / a0 : b0;
    const double y = b0 * x + z[0];
    z[0] = b1 * x - a1 * y + z[1];
    z[1] = b2 * x - a2 * y;
    return y;
}

static double nearer(double is, double to, double time) { return is + (to - is) * (1 - exp(-1.0 / (RATE * time))); }

static void mix(float *left, float *right, uint32_t frames) {
    memset(left, 0, frames * sizeof *left);
    memset(right, 0, frames * sizeof *right);
    bool any = false;
    for (int k = 0; k < VOICES; k++) {
        Voice *v = &S.voice[k];
        if (!v->cue) continue;
        any = true;
        for (uint32_t i = 0; i < frames; i++) {
            if (v->wait) { v->wait--; continue; }
            const uint32_t n = (uint32_t)v->at;
            if (n + 1 >= v->cue->frames || v->level < 1e-4f) { v->cue = NULL; break; }
            const float f = (float)(v->at - n);
            const float l = v->cue->left[n] + (v->cue->left[n + 1] - v->cue->left[n]) * f, r = v->cue->right[n] + (v->cue->right[n + 1] - v->cue->right[n]) * f;
            // Panning a stereo sound moves part of one side into the other.
            left[i] += (v->left <= 1 ? l * v->left : l + r * (v->left - 1)) * v->level;
            right[i] += (v->right <= 1 ? r * v->right : r + l * (v->right - 1)) * v->level;
            v->at += v->rate;
            if (v->hold) v->hold--; else v->level *= v->falloff;
        }
    }
    if (S.bed_level > 1e-5 || S.bed_goal > 0) {
        any = true;
        // The filters' settings change slowly, so once per batch is enough; their sound isn't.
        const double part = 1 - exp(-(double)frames / (RATE * .04));
        S.bearing += (S.bearing_goal - S.bearing) * part;
        S.q += (S.q_goal - S.q) * part;
        S.bed_pan += (S.bed_pan_goal - S.bed_pan) * part;
        S.bed_rate += (S.bed_rate_goal - S.bed_rate) * part;
        const double angle = (S.bed_pan + 1) * M_PI / 4;
        for (uint32_t i = 0; i < frames; i++) {
            const uint32_t n = (uint32_t)S.bed_at;
            const double f = S.bed_at - n, x = S.grain[n] + (S.grain[(n + 1) % RATE] - S.grain[n]) * f;
            S.bed_at = fmod(S.bed_at + S.bed_rate, RATE);
            S.bed_time += 1.0 / RATE;
            if (S.bed_time > .055) S.bed_goal = 0;
            S.bed_level = nearer(S.bed_level, S.bed_goal, S.bed_goal > 0 ? .024 : .056);
            const double y = filter(filter(x, S.bearing, S.q, true, S.b1), 790, 1, false, S.b2) * S.bed_level;
            left[i] += (float)(y * cos(angle));
            right[i] += (float)(y * sin(angle));
        }
    }
    for (uint32_t i = 0; i < frames; i++) {
        S.volume = nearer(S.volume, S.wanted, .009);
        left[i] *= (float)S.volume;
        right[i] *= (float)S.volume;
    }
    S.silent = any ? 0 : S.silent + (double)frames / RATE;
}

#ifdef _WIN32
static SRWLOCK g_switch = SRWLOCK_INIT;
// Plays until it's been quiet for a while. A device that's gone or in use by one program alone is tried again next time.
static void begin(void *none) {
    (void)none;
    AcquireSRWLockExclusive(&g_switch);
    const bool com = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    IMMDeviceEnumerator *all = NULL;
    IMMDevice *device = NULL;
    IAudioClient *client = NULL;
    IAudioRenderClient *out = NULL;
    HANDLE more = CreateEventW(NULL, FALSE, FALSE, NULL);
    WAVEFORMATEX form = { .wFormatTag = WAVE_FORMAT_IEEE_FLOAT, .nChannels = 2, .nSamplesPerSec = RATE, .nAvgBytesPerSec = RATE * 8, .nBlockAlign = 8, .wBitsPerSample = 32 };
    UINT32 room = 0;
    bool fine = more && SUCCEEDED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&all))
        && SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(all, eRender, eConsole, &device))
        && SUCCEEDED(IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client))
        && SUCCEEDED(IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 200000, 0, &form, NULL))
        && SUCCEEDED(IAudioClient_SetEventHandle(client, more)) && SUCCEEDED(IAudioClient_GetBufferSize(client, &room))
        && SUCCEEDED(IAudioClient_GetService(client, &IID_IAudioRenderClient, (void **)&out));
    float *left = fine ? malloc(room * 2 * sizeof *left) : NULL;
    fine = left && SUCCEEDED(IAudioClient_Start(client));
    for (bool on = true; on;) {
        UINT32 full = 0;
        BYTE *to = NULL;
        if (!fine || WaitForSingleObject(more, 1000) != WAIT_OBJECT_0 || FAILED(IAudioClient_GetCurrentPadding(client, &full))
            || (room > full && FAILED(IAudioRenderClient_GetBuffer(out, room - full, &to)))) fine = false;
        const UINT32 n = fine ? room - full : 0;
        pthread_mutex_lock(&S.lock);
        if (n) mix(left, left + n, n);
        on = fine && S.silent <= .8;
        if (!on) { S.running = false; S.silent = 0; if (!fine) memset(S.voice, 0, sizeof S.voice); }
        pthread_mutex_unlock(&S.lock);
        if (n) { for (UINT32 i = 0; i < n; i++) { ((float *)to)[i * 2] = left[i]; ((float *)to)[i * 2 + 1] = left[n + i]; } IAudioRenderClient_ReleaseBuffer(out, n, 0); }
    }
    if (client) IAudioClient_Stop(client);
    free(left);
    if (out) IAudioRenderClient_Release(out);
    if (client) IAudioClient_Release(client);
    if (device) IMMDevice_Release(device);
    if (all) IMMDeviceEnumerator_Release(all);
    if (more) CloseHandle(more);
    if (com) CoUninitialize();
    ReleaseSRWLockExclusive(&g_switch);
}
#else
static void sleep_when_silent(void *none);
static OSStatus render(void *ctx, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *time, UInt32 bus, UInt32 frames, AudioBufferList *out) {
    (void)ctx; (void)flags; (void)time; (void)bus;
    pthread_mutex_lock(&S.lock);
    mix(out->mBuffers[0].mData, out->mBuffers[1].mData, frames);
    const bool done = S.silent > .8 && S.running;
    if (done) { S.running = false; S.silent = 0; }
    pthread_mutex_unlock(&S.lock);
    if (done) dispatch_async_f(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), NULL, sleep_when_silent);
    return noErr;
}

// A device can't be stopped from inside its own callback. Something may have started in between.
static pthread_mutex_t g_switch = PTHREAD_MUTEX_INITIALIZER;
static void sleep_when_silent(void *none) {
    (void)none;
    pthread_mutex_lock(&g_switch);
    pthread_mutex_lock(&S.lock);
    const bool again = S.running;
    pthread_mutex_unlock(&S.lock);
    if (!again) AudioOutputUnitStop(S.unit);
    pthread_mutex_unlock(&g_switch);
}

static void begin(void *none) {
    (void)none;
    pthread_mutex_lock(&g_switch);
    if (!S.unit && !S.failed) {
        AudioComponentDescription want = { kAudioUnitType_Output, kAudioUnitSubType_DefaultOutput, kAudioUnitManufacturer_Apple, 0, 0 };
        AudioComponent found = AudioComponentFindNext(NULL, &want);
        AudioStreamBasicDescription form = { RATE, kAudioFormatLinearPCM, kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved, 4, 1, 4, 2, 32, 0 };
        AURenderCallbackStruct call = { render, NULL };
        S.failed = !found || AudioComponentInstanceNew(found, &S.unit)
            || AudioUnitSetProperty(S.unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &form, sizeof form)
            || AudioUnitSetProperty(S.unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &call, sizeof call)
            || AudioUnitInitialize(S.unit);
    }
    if (!S.failed) AudioOutputUnitStart(S.unit);
    pthread_mutex_unlock(&g_switch);
}

#endif

// Making all cues takes a moment, so it happens once, away from the window.
static _Atomic bool g_ready;
static void make_all(void *none) {
    (void)none;
    float *grain = malloc(RATE * sizeof *grain);
    if (!grain) return;
    for (int i = 0; i < RATE; i++) grain[i] = (float)((2 * (double)arc4random() / 4294967295.0 - 1) * (.82 + .18 * sin(i * 2 * M_PI * 17 / RATE)));
    S.grain = grain;
    for (uint32_t k = 0; k < CUES; k++) {
        const uint32_t n = bloodwork_sound_render(k, NULL, NULL, 0);
        float *data = malloc(2 * n * sizeof *data);
        if (!data) return;
        bloodwork_sound_render(k, data, data + n, n);
        S.cue[k] = (Cue){ data, data + n, n };
    }
    atomic_store(&g_ready, true);
}

// How loud, from 0 to 1.
void bloodwork_sound_volume(double level) {
    static bool asked;
    if (level > 0 && !asked) { asked = true; beside(make_all); }
    pthread_mutex_lock(&S.lock);
    S.wanted = level;
    pthread_mutex_unlock(&S.lock);
}

static bool able(void) { return S.wanted > 0 && atomic_load(&g_ready); }

static void wake(void) {
    if (S.running) return;
    S.running = true;
    S.silent = 0;
    beside(begin);
}

static void strike(int cue, double rate, double strength, double pan, double delay) {
    pthread_mutex_lock(&S.lock);
    Voice *v = &S.voice[0];
    for (int k = 0; k < VOICES; k++) { if (!S.voice[k].cue) { v = &S.voice[k]; break; } if (S.voice[k].at > v->at) v = &S.voice[k]; }
    // Both sides stay whole in the middle; to one side, the other's share moves over.
    const double angle = (pan <= 0 ? pan + 1 : pan) * M_PI / 2;
    *v = (Voice){ .cue = &S.cue[cue], .rate = rate, .level = (float)strength, .falloff = 1, .wait = (uint32_t)(delay * RATE),
        .left = (float)(pan <= 0 ? 1 + cos(angle) : cos(angle)), .right = (float)(pan <= 0 ? sin(angle) : 1 + sin(angle)) };
    if (cue == SELECT || cue == FILE_) { v->hold = (uint32_t)(.012 * RATE); v->falloff = (float)exp(-1 / (RATE * (.095 + .046 * cos(S.strikes * 1.83)))); }
    wake();
    pthread_mutex_unlock(&S.lock);
}

// A press on something: which cue it is, by its place in `KIND`.
void bloodwork_sound_cue(uint32_t cue) {
    if (!able() || cue >= CUES) return;
    const double now = seconds(), gap = now - S.last;
    if (gap < .11 && ((int)cue == S.previous || cue == CONTROL)) return;
    S.last = now; S.previous = (int)cue;
    const bool tap = cue == SELECT || cue == FILE_ || cue == RELEASE || cue == CONTROL;
    S.strikes++;
    const double rate = 1 + (tap ? .043 : .015) * sin(S.strikes * 2.4);
    const double weight = (cue == CONTROL ? .46 : tap ? .69 : .57) * (.9 + .1 * sin(S.strikes * 1.37));
    strike((int)cue, rate, weight * (gap < .24 ? .67 : 1), .1 * sin(S.strikes * 1.75), 0);
}

// The map moved by dx,dy points and `octaves` of zoom within `ms`.
void bloodwork_sound_move(double dx, double dy, double octaves, double ms) {
    static double stage, focus;
    if (!able()) return;
    const double dt = fmax(1, ms), slide = hypot(dx, dy) / dt, turn = octaves * 420 / dt, velocity = hypot(slide, turn);
    if (velocity < .018) return;
    const double speed = sqrt(velocity / (velocity + 1.25)), pan = dx / dt / velocity * .32, wheel = fabs(turn / velocity), now = seconds();
    // Clicks count the way travelled, by whichever of the two there's more of.
    int tick = -1;
    const double turned = fabs(octaves) * 4, slid = hypot(dx, dy) / 96;
    if (turned > 0 && turned * 2 > slid) { focus += turned; if (focus >= 1) { focus = fmod(focus, 1); tick = FOCUS; } }
    else { stage += slid; if (stage >= 1) { stage = fmod(stage, 1); tick = STAGE; } }
    if (tick >= 0 && now - S.last_tick >= .11) {
        strike(tick, 1, (.25 + .15 * speed) * (.67 + .33 * fmin(1, (now - S.last_tick) / .12)), pan, 0);
        S.last_tick = now;
    }
    pthread_mutex_lock(&S.lock);
    if (S.bed_level < 1e-4) { S.bed_at = arc4random() % RATE; S.bearing = 350; S.q = 1; S.bed_rate = 1; S.bed_pan = 0; memset(S.b1, 0, sizeof S.b1); memset(S.b2, 0, sizeof S.b2); }
    S.bed_rate_goal = .62 + speed * .63;
    S.bearing_goal = 190 + wheel * 64 + speed * 85;
    S.q_goal = .43 + wheel * .05;
    S.bed_pan_goal = pan;
    S.bed_goal = speed * (.041 + wheel * .012);
    S.bed_time = 0;
    wake();
    pthread_mutex_unlock(&S.lock);
}

// The view went into or out of something.
void bloodwork_sound_depth(uint32_t from, uint32_t to) {
    if (!able() || from == to) return;
    const double now = seconds();
    strike(FOCUS, .94, .35, 0, 0);
    strike(to > from ? ENTER : LEAVE, .94 + .10 * exp(-(double)to / 4.5), now - S.last < .24 ? .32 : .47, 0, .016);
    S.last = now;
}

// The pointer crossed a cell at x,y, both from 0 to 1.
void bloodwork_sound_pulse(double x, double y) {
    if (!able()) return;
    const double now = seconds(), gap = now - S.last_wire;
    if (gap < .038) return;
    S.last_wire = now;
    const double rate = .83 + .35 * fmax(0, fmin(1, (x + 1 - y) * .5)), pan = fmax(-.45, fmin(.45, x - .5));
    strike(WIRE, rate, (.22 + .19 * fmin(1, gap / .25)) * .55, pan, 0);
}

// Cells came or went, as when a filter changes.
void bloodwork_sound_crowd(uint32_t came, uint32_t left) {
    if (!able()) return;
    const double now = seconds();
    if (now - S.last_crowd < .1) return;
    S.last_crowd = now;
    for (int k = 0; k < 2; k++) {
        const uint32_t mass = k ? left : came;
        if (!mass) continue;
        const int count = (int)fmin(4, 1 + floor(log2(1.0 + mass)));
        for (int j = 0; j < count; j++) {
            const double spread = count == 1 ? 0 : (double)j / (count - 1) - .5;
            strike(k ? DISAPPEAR : APPEAR, 1 + .025 * sin(now + j * 2.4), .31 / (1 + j * .16), spread * 1.15, .025 + j * .026 + .007 * sin(j * 2.1));
        }
    }
}

// What would be heard, without a device: for the test that mixes a while and listens.
void bloodwork_sound_mix(float *left, float *right, uint32_t frames) {
    pthread_mutex_lock(&S.lock);
    mix(left, right, frames);
    pthread_mutex_unlock(&S.lock);
}
