/* BattleTech CHI C recreation - 0800:19BF cue sequencer (M6.2a).
 * Pure parser/walker/projection: no SDL, no audio device, no game state.
 * Original player: 1FC5:0002 (Reko segment 1FC5; docs' 27C5 alias), cue
 * stream DS:0x5008 (file 0x3F1B8), busy bound DS:0x5006. See audio.h. */
#include "audio.h"

#include <string.h>

/* Words kept from the cue stream: the shipped table is 313 words + zero
 * fill; 1024 leaves room for synthetic test tables and the full zero tail. */
#define AUDIO_MAX_WORDS 1024
/* Static DS:0x5006 value in the EXE image. The runtime recalibrates it at
 * startup (0DAB:0C8F: w5006 = (w3FF4 - 4) / 6, min 1), so this is a nominal
 * bound for the HARNESS duration model only. */
#define AUDIO_BUSY_BOUND 5u
/* HARNESS duration conversion: nominal microseconds per busy-loop iteration
 * (not a cycle measurement; exact PIT/8088 timing is OPEN). */
#define AUDIO_ITER_US 1u
#define AUDIO_MIN_EVENT_MS 2u
#define AUDIO_MAX_EVENT_MS 2000u
#define AUDIO_MAX_CUE_MS 2000u
/* Audible stand-in when a click command has no earlier divisor in its cue. */
#define AUDIO_CLICK_DIVISOR 0x200u

static u16 s_words[AUDIO_MAX_WORDS];
static int s_word_count;
static int s_entry_count;

static AudioTone s_last[AUDIO_MAX_EVENTS];
static int s_last_count;

static AudioPlayCb s_play_cb;
static void *s_play_user;
static AudioCueCb s_cue_cb;
static void *s_cue_user;
/* [015C] sound guard. The shipped image initializes the word to 1
 * (DS:0x15C, file 0x3A30C `01 00`), so default enabled. */
static int s_enabled = 1;
static int s_last_cue = -1;

/* Command length in words: header + operands (verified from 1FC5:002F). */
static u16 cmd_len(u16 w)
{
    if (w <= 0x3E8u)
        return 3u;
    switch (w - 0x3E8u) {
    case 1u: return 6u;
    case 2u: case 3u: case 4u: return 7u;
    default: return 1u;
    }
}

/* Read one command at idx. Returns the words consumed (0 when the command
 * would run past the end of the copied stream). */
static int cmd_read(int idx, AudioCommand *c)
{
    u16 w;
    int len, k;
    if (idx < 0 || idx >= s_word_count)
        return 0;
    w = s_words[idx];
    len = (int)cmd_len(w);
    if (idx + len > s_word_count)
        return 0;
    memset(c, 0, sizeof *c);
    c->word = w;
    c->len = (u16)len;
    if (w <= 0x3E8u) {
        c->op = 0u;
        c->count = w;
        c->param[0] = s_words[idx + 1];
        c->param[1] = s_words[idx + 2];
        c->delay = c->param[1];
    } else {
        u16 op = (u16)(w - 0x3E8u);
        if (op <= 4u) {
            c->op = op;
            /* param[0..] = operands p1.. after the header (param[0] is the
             * worker count; param[1] = p2, ... exactly as in the docs). */
            for (k = 0; k < 6; k++)
                c->param[k] = (k < len - 1) ? s_words[idx + 1 + k] : 0u;
            c->count = c->param[0];
            c->delay = c->param[op == 1u ? 4 : 5];
        } else {
            c->op = 5u;      /* consumed, no-op */
        }
    }
    return len;
}

/* Advance past one playable command. Stops at the `00 00` trailer pair
 * exactly like 1FC5:008A (the trailer's own `0001` is never played). */
static int next_cmd(int *idx, AudioCommand *c)
{
    if (*idx + 2 >= s_word_count)
        return 0;
    if (s_words[*idx + 1] == 0u && s_words[*idx + 2] == 0u)
        return 0;
    if (!cmd_read(*idx, c))
        return 0;
    *idx += (int)c->len;
    return 1;
}

/* Count the entries: walk each entry's commands to its trailer, then step
 * over the trailer's 3-word `0001` command to the next entry. */
static int count_entries(void)
{
    int idx = 0, n = 0, guard = 0;
    while (idx + 2 < s_word_count && s_words[idx] != 0u &&
           guard++ < s_word_count) {
        int len;
        n++;
        for (;;) {
            if (idx + 2 >= s_word_count) {
                idx = s_word_count;
                break;
            }
            if (s_words[idx + 1] == 0u && s_words[idx + 2] == 0u) {
                idx += (int)cmd_len(s_words[idx]);
                break;
            }
            len = (int)cmd_len(s_words[idx]);
            if (idx + len > s_word_count) {
                idx = s_word_count;
                break;
            }
            idx += len;
        }
    }
    return n;
}

int audio_cue_count(void)
{
    return s_entry_count;
}

u16 audio_hz_from_divisor(u16 divisor)
{
    u32 hz;
    if (divisor == 0u)
        return 0u;
    hz = AUDIO_PIT_HZ / divisor;
    return hz > 0xFFFFu ? 0xFFFFu : (u16)hz;
}

int audio_set_cue_table(const u16 *words, int word_count)
{
    int i;
    if (!words || word_count <= 0) {
        audio_clear_cue_table();
        return 0;
    }
    if (word_count > AUDIO_MAX_WORDS)
        word_count = AUDIO_MAX_WORDS;
    for (i = 0; i < word_count; i++)
        s_words[i] = words[i];
    s_word_count = word_count;
    s_entry_count = count_entries();
    return s_entry_count;
}

int audio_load_cue_table(const u8 *exe, size_t exe_len)
{
    u16 words[AUDIO_MAX_WORDS];
    size_t avail;
    int n, i;
    if (!exe || exe_len < (size_t)AUDIO_CUE_TABLE_FILE_OFF + 2u)
        return 0;
    avail = (exe_len - (size_t)AUDIO_CUE_TABLE_FILE_OFF) / 2u;
    n = avail > (size_t)AUDIO_MAX_WORDS ? AUDIO_MAX_WORDS : (int)avail;
    for (i = 0; i < n; i++) {
        size_t o = (size_t)AUDIO_CUE_TABLE_FILE_OFF + 2u * (size_t)i;
        words[i] = (u16)(exe[o] | ((u16)exe[o + 1u] << 8));
    }
    return audio_set_cue_table(words, n);
}

void audio_clear_cue_table(void)
{
    s_word_count = 0;
    s_entry_count = 0;
}

int audio_cue_entry(int cue)
{
    int idx = 0;
    u16 n;
    if (cue < 1 || s_word_count <= 0)
        return -1;
    n = (u16)(cue - 1);
    while (idx + 2 < s_word_count && s_words[idx] != 0u) {
        if (n == 0u)
            break;
        if (s_words[idx + 1] == 0u && s_words[idx + 2] == 0u)
            n--;
        idx += (int)cmd_len(s_words[idx]);
    }
    if (n != 0u || idx + 2 >= s_word_count)
        return -1;
    if (s_words[idx + 1] == 0u && s_words[idx + 2] == 0u)
        return -1;
    return idx;
}

int audio_cue_commands(int cue, AudioCommand *out, int cap)
{
    int entry = audio_cue_entry(cue);
    int idx = entry, n = 0;
    AudioCommand c;
    if (entry < 0)
        return 0;
    while (next_cmd(&idx, &c)) {
        if (out && n < cap)
            out[n] = c;
        n++;
    }
    return n;
}

/* --- Tone projection ------------------------------------------------- */

/* Sink contract: returns 0 to stop the walk (caller cap/bound reached). */
typedef int (*ToneSink)(void *ctx, u16 divisor, u32 iter, u8 op, u8 flags);

static u16 ror16(u16 v, unsigned k)
{
    k &= 15u;
    if (k == 0u)
        return v;
    return (u16)((v >> k) | (v << (16u - k)));
}

static u32 iter_to_ms(u32 iter)
{
    u32 ms = (iter * AUDIO_ITER_US) / 1000u;
    if (ms < AUDIO_MIN_EVENT_MS)
        ms = AUDIO_MIN_EVENT_MS;
    if (ms > AUDIO_MAX_EVENT_MS)
        ms = AUDIO_MAX_EVENT_MS;
    return ms;
}

static void walk_entry_tones(int entry, ToneSink sink, void *ctx)
{
    int idx = entry;
    u16 last_div = 0;
    AudioCommand c;
    while (next_cmd(&idx, &c)) {
        switch (c.op) {
        case 0u: {           /* 02A3 -> 047B(freq, delay) */
            u16 div = c.param[0];
            u32 iter = 50u * AUDIO_BUSY_BOUND * (u32)c.delay;
            u8 fl = div ? 0u : (u8)AUDIO_EV_REST;
            int i;
            if (div)
                last_div = div;
            for (i = 0; i < (int)c.count; i++)
                if (!sink(ctx, div, iter, 0u, fl))
                    return;
            break;
        }
        case 1u: {           /* 02EB -> 059A: p4 speaker toggles */
            u32 total = (u32)c.count * (u32)c.param[3];
            u16 d = (u16)((ror16((u16)(c.delay + 0x9248u), 3) & c.param[1]) |
                          c.param[2]);
            u16 div = last_div ? last_div : (u16)AUDIO_CLICK_DIVISOR;
            u32 i;
            for (i = 0; i < total; i++)
                if (!sink(ctx, div, d, 1u,
                          (u8)(AUDIO_EV_CLICK | AUDIO_EV_APPROX)))
                    return;
            break;
        }
        case 2u: {           /* 0345 -> 0643: divisor sweep + short delay */
            u32 iter = (u32)c.param[3] * AUDIO_BUSY_BOUND;
            u16 half = c.param[2];
            u16 step = c.param[5];
            int rep, o;
            for (rep = 0; rep < (int)c.count; rep++) {
                for (o = 0; o < (int)c.param[4]; o++) {
                    int si;
                    for (si = 0; si < 2 * (int)half;
                         si += step ? (int)step : 1) {
                        u16 div = (u16)(c.param[1] - half + (u16)si);
                        if (div)
                            last_div = div;
                        if (!sink(ctx, div, iter, 2u,
                                  (u8)AUDIO_EV_APPROX))
                            return;
                        if (step == 0u)
                            break;   /* degenerate: original would spin */
                    }
                }
            }
            break;
        }
        case 3u:             /* 03A8 -> 0747: descending sweep clicks */
        case 4u: {           /* 040B -> 07DA: ascending sweep clicks */
            u16 step = c.param[5];
            s16 start = (s16)c.param[1];
            s16 end = (s16)c.param[2];
            int rep;
            for (rep = 0; rep < (int)c.count; rep++) {
                int i = 0;
                for (;;) {
                    s16 si = (s16)(u16)(c.op == 3u
                        ? (u16)(start - (s16)(step * (u16)i))
                        : (u16)(start + (s16)(step * (u16)i)));
                    u16 div = last_div ? last_div : (u16)AUDIO_CLICK_DIVISOR;
                    if (c.op == 3u ? si <= end : si >= end)
                        break;
                    if (!sink(ctx, div,
                              (u32)(si > 0 ? si : 0) * AUDIO_BUSY_BOUND,
                              (u8)c.op,
                              (u8)(AUDIO_EV_CLICK | AUDIO_EV_APPROX)))
                        return;
                    i++;
                    if (step == 0u)
                        break;   /* degenerate: original would spin */
                }
            }
            break;
        }
        default:
            break;               /* op >= 5: consumed, no-op */
        }
    }
}

typedef struct {
    int count;
    int overflow;
    u32 total_ms;
} CountCtx;

static int count_sink(void *vctx, u16 divisor, u32 iter, u8 op, u8 flags)
{
    CountCtx *c = (CountCtx *)vctx;
    (void)divisor; (void)op; (void)flags;
    if (c->count >= AUDIO_MAX_EVENTS) {
        c->overflow = 1;
        return 0;
    }
    c->total_ms += iter_to_ms(iter);
    c->count++;
    return 1;
}

typedef struct {
    AudioTone *out;
    int cap;
    int n;
    u32 total_ms;
} StoreCtx;

static int store_sink(void *vctx, u16 divisor, u32 iter, u8 op, u8 flags)
{
    StoreCtx *c = (StoreCtx *)vctx;
    u32 ms = iter_to_ms(iter);
    if (c->n >= c->cap)
        return 0;
    if (c->total_ms > AUDIO_MAX_CUE_MS)
        ms = (ms * AUDIO_MAX_CUE_MS) / c->total_ms;
    if (ms < 1u)
        ms = 1u;
    c->out[c->n].divisor = divisor;
    c->out[c->n].hz = audio_hz_from_divisor(divisor);
    c->out[c->n].ms = (u16)ms;
    c->out[c->n].op = op;
    c->out[c->n].flags = flags;
    c->n++;
    return c->n < c->cap;
}

int audio_cue_events(int cue, AudioTone *out, int cap, int *truncated)
{
    int entry = audio_cue_entry(cue);
    CountCtx cc;
    StoreCtx sc;
    if (truncated)
        *truncated = 0;
    if (entry < 0)
        return 0;
    memset(&cc, 0, sizeof cc);
    walk_entry_tones(entry, count_sink, &cc);
    if (truncated)
        *truncated = (cc.overflow || cc.count > cap) ? 1 : 0;
    if (!out || cap <= 0)
        return 0;
    memset(&sc, 0, sizeof sc);
    sc.out = out;
    sc.cap = cap;
    sc.total_ms = cc.total_ms;
    walk_entry_tones(entry, store_sink, &sc);
    return sc.n;
}

void audio_set_play_cb(AudioPlayCb cb, void *user)
{
    s_play_cb = cb;
    s_play_user = cb ? user : NULL;
}

void audio_set_cue_cb(AudioCueCb cb, void *user)
{
    s_cue_cb = cb;
    s_cue_user = cb ? user : NULL;
}

void audio_set_enabled(int on)
{
    s_enabled = on ? 1 : 0;
}

int audio_enabled(void)
{
    return s_enabled;
}

int audio_play_cue(int cue)
{
    int trunc;
    int n;
    s_last_cue = cue;
    if (!s_enabled) {           /* 0800:19BF: cmp [015C],0 / jz ret */
        s_last_count = 0;
        return 0;
    }
    n = audio_cue_events(cue, s_last, AUDIO_MAX_EVENTS, &trunc);
    (void)trunc;
    s_last_count = n;
    if (n > 0 && s_play_cb)
        s_play_cb(s_play_user, s_last, n);
    if (s_cue_cb)
        s_cue_cb(s_cue_user, cue, s_last, n);
    return n;
}

int audio_last_cue(void)
{
    return s_last_cue;
}

const AudioTone *audio_last_tones(int *count)
{
    if (count)
        *count = s_last_count;
    return s_last;
}
