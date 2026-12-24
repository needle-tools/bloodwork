// Finds keys, tokens and passwords in transcripts. Only what a service's own pattern allows, or what's
// put into something called a secret and looks random. It says where, never what.
#ifdef __aarch64__
#include <arm_neon.h>
#else
#include <immintrin.h>
#endif
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#ifdef _WIN32
#include "../win/win.h"
#endif

typedef struct { const char *start; uint8_t kind; uint16_t least, most; uint8_t set; } Rule;
// What the rest is made of: 1 letters and digits, 2 also _ and -, 3 capitals and digits, 4 hex.
static const Rule RULES[] = {
    { "sk-ant-", 1, 60, 200, 2 }, { "sk-or-v1-", 2, 64, 64, 4 }, { "sk-proj-", 3, 40, 200, 2 }, { "sk-svcacct-", 3, 40, 200, 2 },
    { "sk-", 3, 48, 48, 1 }, { "ghp_", 4, 36, 36, 1 }, { "gho_", 4, 36, 36, 1 }, { "ghu_", 4, 36, 36, 1 }, { "ghs_", 4, 36, 36, 1 },
    { "ghr_", 4, 36, 76, 1 }, { "github_pat_", 4, 70, 100, 2 }, { "glpat-", 5, 20, 60, 2 }, { "AKIA", 6, 16, 16, 3 },
    { "AIza", 7, 35, 35, 2 }, { "GOCSPX-", 7, 28, 28, 2 }, { "xoxb-", 8, 30, 120, 2 }, { "xoxp-", 8, 30, 120, 2 }, { "xoxa-", 8, 30, 120, 2 },
    { "xapp-", 8, 40, 160, 2 }, { "sk_live_", 9, 20, 160, 1 }, { "rk_live_", 9, 20, 160, 1 }, { "whsec_", 9, 32, 64, 1 }, { "hf_", 10, 34, 34, 1 },
    { "npm_", 11, 36, 36, 1 }, { "tvly-", 12, 24, 80, 2 }, { "ntn_", 13, 40, 60, 1 }, { "gsk_", 14, 52, 52, 1 }, { "xai-", 15, 70, 100, 1 },
    { "r8_", 16, 37, 37, 1 }, { "dop_v1_", 17, 64, 64, 4 }, { "shpat_", 18, 32, 32, 4 }, { "pypi-AgE", 19, 50, 250, 2 }, { "lin_api_", 20, 40, 40, 1 },
    { "sbp_", 21, 40, 40, 4 }, { "figd_", 22, 40, 60, 2 }, { "sq0csp-", 23, 43, 43, 2 },
};
enum { N_RULES = sizeof RULES / sizeof *RULES, PRIVATE_KEY = 30, SECRET = 31 };

static uint8_t kinds[256]; // 1 letter or digit, 2 _ or -, 4 capital or digit, 8 hex, 16 a rule begins with it
static uint8_t edge[256];  // a word can begin after it
// For sixteen at a time: 1 a rule begins with it, 2 a word can begin after it, 4 gives a value, 8 a dash.
static uint8_t marks[128];
static bool ready;

static void prepare(void) {
    for (int c = '0'; c <= '9'; c++) kinds[c] = 1 | 4 | 8;
    for (int c = 'a'; c <= 'z'; c++) { kinds[c] = 1 | (c <= 'f' ? 8 : 0); kinds[c - 32] = 1 | 4; }
    kinds['_'] = kinds['-'] = 2;
    for (int i = 0; i < N_RULES; i++) kinds[(uint8_t)RULES[i].start[0]] |= 16;
    for (int c = 0; c < 256; c++) edge[c] = !(kinds[c] & 3) && c < 128 && c != '+' && c != '/';
    // After `\n`.
    edge['n'] = edge['t'] = edge['r'] = 2;
    for (int c = 0; c < 128; c++) marks[c] = (kinds[c] >> 4 & 1) | (edge[c] ? 2 : 0) | (c == '=' || c == ':' ? 4 : 0) | (c == '-' ? 8 : 0);
    __atomic_store_n(&ready, true, __ATOMIC_RELEASE);
}

static bool in_set(uint8_t c, int set) { return set == 1 ? kinds[c] & 1 : set == 2 ? kinds[c] & 3 : set == 3 ? kinds[c] & 4 : kinds[c] & 8; }

/// Random enough, in bits for each character, and not an example.
static bool random_enough(const uint8_t *s, uint64_t n, double least) {
    uint32_t count[256] = { 0 };
    for (uint64_t i = 0; i < n; i++) count[s[i]]++;
    double bits = 0;
    for (int c = 0; c < 256; c++) if (count[c]) { double p = (double)count[c] / (double)n; bits -= p * log2(p); }
    if (bits < least) return false;
    // "abcdef" and "123456" are nobody's key.
    int row = 0, longest = 0;
    for (uint64_t i = 1; i < n; i++) { row = s[i] == s[i - 1] + 1 || s[i] == s[i - 1] ? row + 1 : 0; if (row > longest) longest = row; }
    if (longest >= 5) return false;
    for (uint64_t i = 0; i + 7 <= n; i++) if (!strncasecmp((const char *)s + i, "example", 7) || !strncasecmp((const char *)s + i, "xxxxxxx", 7)) return false;
    return true;
}

static const char *NAMES[] = { "secret", "token", "password", "passwd", "api_key", "apikey", "api-key", "access_key", "accesskey", "private_key", "auth_key", "credential" };

/// What `=` or `:` at `at` gives a value to is called a secret.
static bool named_secret(const uint8_t *s, uint64_t at) {
    uint64_t e = at;
    while (e > 0 && at - e < 4 && (s[e - 1] == '"' || s[e - 1] == '\\' || s[e - 1] == '\'' || s[e - 1] == ' ')) e--;
    uint64_t a = e;
    while (a > 0 && e - a < 60 && (kinds[s[a - 1]] & 3)) a--;
    uint64_t n = e - a;
    // Claude Code's own, and what's in links to Amazon's storage, are only good for a while.
    if (n < 5 || (n > 12 && !memcmp(s + a, "CLAUDE_CODE_", 12)) || (n > 6 && !strncasecmp((const char *)s + a, "X-Amz-", 6))) return false;
    // A web page's own, for one visit.
    static const char *BRIEF[] = { "requesttoken", "csrf_token", "csrftoken", "xsrf-token", "csrf-token", "atl_token", "nc_token" };
    for (unsigned k = 0; k < sizeof BRIEF / sizeof *BRIEF; k++) {
        uint64_t m = strlen(BRIEF[k]);
        if (n >= m && !strncasecmp((const char *)s + e - m, BRIEF[k], m)) return false;
    }
    for (unsigned k = 0; k < sizeof NAMES / sizeof *NAMES; k++) {
        uint64_t m = strlen(NAMES[k]);
        // It ends with that, as in `STORE_PASSWORD`: `token_count` is something else.
        if (n >= m && !strncasecmp((const char *)s + e - m, NAMES[k], m)) return true;
    }
    return false;
}

#ifdef __aarch64__
/// The next place at or after `i` where something could begin.
static uint64_t next_place(const uint8_t *s, uint64_t i, uint64_t n) {
    static _Thread_local uint8x16x4_t low, high;
    static _Thread_local bool loaded;
    if (!loaded) { low = vld1q_u8_x4(marks); high = vld1q_u8_x4(marks + 64); loaded = true; }
    if (i == 0) return 0;
    for (; i + 17 <= n; i += 16) {
        uint8x16_t c = vld1q_u8(s + i), b = vld1q_u8(s + i - 1), a = vld1q_u8(s + i + 1), up = vdupq_n_u8(64);
        uint8x16_t m = vorrq_u8(vqtbl4q_u8(low, c), vqtbl4q_u8(high, vsubq_u8(c, up)));
        uint8x16_t p = vorrq_u8(vqtbl4q_u8(low, b), vqtbl4q_u8(high, vsubq_u8(b, up)));
        uint8x16_t dash = vandq_u8(vceqq_u8(c, vdupq_n_u8('-')), vceqq_u8(a, vdupq_n_u8('-')));
        uint8x16_t hit = vorrq_u8(vorrq_u8(vandq_u8(m, vshrq_n_u8(vandq_u8(p, vdupq_n_u8(2)), 1)), vandq_u8(m, vdupq_n_u8(4))), vandq_u8(dash, vdupq_n_u8(1)));
        uint64_t bits = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(vtstq_u8(hit, hit)), 4)), 0);
        if (bits) return i + (uint64_t)__builtin_ctzll(bits) / 4;
    }
    return i;
}

#else
/// The marks of thirty-two characters: one lookup for each row of sixteen in the table.
__attribute__((target("avx2"))) static __m256i marks_of(__m256i c, const __m256i rows[8]) {
    __m256i out = _mm256_setzero_si256();
    // In any other row, the high bit gets set, and then the lookup gives 0.
    for (int i = 0; i < 8; i++) out = _mm256_or_si256(out, _mm256_shuffle_epi8(rows[i], _mm256_adds_epu8(_mm256_xor_si256(c, _mm256_set1_epi8((char)(i << 4))), _mm256_set1_epi8(0x70))));
    return out;
}
__attribute__((target("avx2"))) static uint64_t next_place(const uint8_t *s, uint64_t i, uint64_t n) {
    if (i == 0) return 0;
    __m256i rows[8];
    for (int k = 0; k < 8; k++) rows[k] = _mm256_broadcastsi128_si256(_mm_loadu_si128((const __m128i *)(marks + k * 16)));
    const __m256i one = _mm256_set1_epi8(1), four = _mm256_set1_epi8(4), dashes = _mm256_set1_epi8('-');
    for (; i + 33 <= n; i += 32) {
        __m256i c = _mm256_loadu_si256((const __m256i *)(s + i)), b = _mm256_loadu_si256((const __m256i *)(s + i - 1)), a = _mm256_loadu_si256((const __m256i *)(s + i + 1));
        __m256i m = marks_of(c, rows), p = marks_of(b, rows);
        __m256i after = _mm256_and_si256(_mm256_and_si256(m, _mm256_srli_epi16(p, 1)), one);
        __m256i dash = _mm256_and_si256(_mm256_cmpeq_epi8(c, dashes), _mm256_cmpeq_epi8(a, dashes));
        __m256i hit = _mm256_or_si256(_mm256_or_si256(after, _mm256_and_si256(m, four)), dash);
        uint32_t bits = ~(uint32_t)_mm256_movemask_epi8(_mm256_cmpeq_epi8(hit, _mm256_setzero_si256()));
        if (bits) return i + (uint64_t)__builtin_ctz(bits);
    }
    return i;
}
#endif

/// Writes three numbers for each: which kind, where it starts and how long it is. Gives how many there are.
uint64_t bloodwork_keys(const uint8_t *s, uint64_t n, uint64_t *out, uint64_t cap) {
    if (!__atomic_load_n(&ready, __ATOMIC_ACQUIRE)) prepare();
    uint64_t found = 0;
    for (uint64_t i = 0; i < n && (found + 1) * 3 <= cap; i++) {
        i = next_place(s, i, n);
        if (i >= n) break;
        uint8_t c = s[i];
        if (c == '=' || c == ':') {
            if (i + 20 >= n) continue;
            uint64_t a = i + 1;
            while (a < i + 5 && (s[a] == ' ' || s[a] == '\\' || s[a] == '"' || s[a] == '\'')) a++;
            if (!(kinds[s[a]] & 3)) continue;
            uint64_t e = a;
            while (e < n && e - a < 200 && ((kinds[s[e]] & 3) || s[e] == '+' || s[e] == '/' || s[e] == '=' || s[e] == '!' || s[e] == '#')) e++;
            uint64_t m = e - a;
            // What goes on with a dot or a bracket is code.
            if (m < 20 || m >= 200 || (e < n && (s[e] == '.' || s[e] == '(' || s[e] == '[' || s[e] == '$' || s[e] == '{'))) continue;
            if (!named_secret(s, i)) continue;
            int digits = 0, small = 0, big = 0, cuts = 0;
            for (uint64_t k = a; k < e; k++) { if (s[k] >= '0' && s[k] <= '9') digits++; else if (s[k] >= 'a' && s[k] <= 'z') small++; else if (s[k] >= 'A' && s[k] <= 'Z') big++; else cuts++; }
            if (digits < 3 || small + big < 4 || cuts * 6 > (int)m || !random_enough(s + a, m, 3.5)) continue;
            bool known = false;
            for (int r = 0; r < N_RULES; r++) if (!strncmp((const char *)s + a, RULES[r].start, strlen(RULES[r].start))) known = true;
            if (known) continue;
            out[found * 3] = SECRET; out[found * 3 + 1] = a; out[found * 3 + 2] = m; found++;
            i = e - 1;
            continue;
        }
        if (c == '-') {
            if (i + 40 < n && s[i + 1] == '-' && !memcmp(s + i, "-----BEGIN ", 11)) {
                uint64_t e = i + 11;
                while (e < n && e < i + 45 && s[e] != '-') e++;
                if (e >= 11 + i + 11 && e + 5 < n && !memcmp(s + e - 11, "PRIVATE KEY", 11)) {
                    uint64_t a = e + 5, k = a, real = 0;
                    while (k < n && k < a + 400) {
                        if (s[k] == '\\' && k + 1 < n && (s[k + 1] == 'n' || s[k + 1] == 'r')) { k += 2; continue; }
                        if (s[k] == '\\' || s[k] == '\n' || s[k] == '\r' || s[k] == ' ') { k++; continue; }
                        if (!((kinds[s[k]] & 1) || s[k] == '+' || s[k] == '/' || s[k] == '=')) break;
                        real++; k++;
                    }
                    if (real >= 60 && random_enough(s + a, k - a, 3.5)) { out[found * 3] = PRIVATE_KEY; out[found * 3 + 1] = a; out[found * 3 + 2] = k - a; found++; }
                    i = k > i ? k - 1 : i;
                }
            }
            continue;
        }
        // Both at once: in data, each of them alone is a coin toss for the processor.
        uint8_t b = i ? s[i - 1] : ' ';
        if (!((kinds[c] >> 4) & (edge[b] | edge[b] >> 1))) continue;
        if (edge[b] == 2 && !(i > 1 && s[i - 2] == '\\')) continue;
        // The id in a link that's only good for a while.
        if (b == '=' && i >= 11 && !memcmp(s + i - 11, "Credential=", 11)) continue;
        for (int r = 0; r < N_RULES; r++) {
            const Rule *q = &RULES[r];
            if ((uint8_t)q->start[0] != c) continue;
            if (i + 1 < n && s[i + 1] != (uint8_t)q->start[1]) continue;
            uint64_t m = strlen(q->start);
            if (i + m + q->least > n || memcmp(s + i, q->start, m)) continue;
            uint64_t e = i + m;
            while (e < n && in_set(s[e], q->set)) e++;
            uint64_t rest = e - i - m;
            if (rest < q->least || rest > q->most || (e < n && (kinds[s[e]] & 3))) continue;
            if (!random_enough(s + i + m, rest, q->set == 4 ? 3.0 : 3.2)) continue;
            out[found * 3] = q->kind; out[found * 3 + 1] = i; out[found * 3 + 2] = e - i; found++;
            i = e - 1;
            break;
        }
    }
    return found;
}
