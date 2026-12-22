/* BattleTech CHI C recreation - ANM animation decoder/player library.
 * See anm.h for provenance and the exact original routines. */
#include "anm.h"

#include <stdio.h>
#include <string.h>

#include "world.h"

int anm_parse(AnmFile *f, const u8 *data, size_t len)
{
    if (!f || !data || len < ANM_HEADER_BYTES)
        return 0;
    f->data = data;
    f->len = len;
    return 1;
}

int anm_load_index(AnmFile *f, int index, u8 *buf, size_t cap)
{
    char rel[32];
    size_t len = 0;
    if (!f || !buf || index < 0 || index >= ANM_FILE_COUNT)
        return 0;
    snprintf(rel, sizeof rel, "original/anm/O%d.ANM", index);
    if (!world_read_file(rel, buf, cap, &len))
        return 0;
    return anm_parse(f, buf, len);
}

void anm_stream_init(AnmStream *s, const AnmFile *f)
{
    if (!s)
        return;
    memset(s, 0, sizeof *s);
    s->file = f;
    s->pos = ANM_HEADER_BYTES;
}

/* Exact fn207F_23EC (file 0x1E012).  One frame = 0xF20 XORed output bytes.
 * A run is truncated the instant DX hits 0 (207F:244E); the data byte that
 * filled the frame is still part of `consumed` (244E computes si+1). */
int anm_stream_next(AnmStream *s, size_t *consumed)
{
    size_t si, start;
    unsigned left = ANM_FRAME_BYTES;
    if (consumed)
        *consumed = 0;
    if (!s || !s->file || !s->file->data)
        return 0;
    start = s->pos;
    si = start;
    while (left > 0) {
        u8 ctrl;
        unsigned count;
        int repeat;
        if (si >= s->file->len)
            goto trunc;
        ctrl = s->file->data[si];
        if (ctrl == 0) {
            /* 207F:2419: word at si+1, byte-swapped (big-endian), data next. */
            if (si + 4 > s->file->len)
                goto trunc;
            count = ((unsigned)s->file->data[si + 1] << 8) |
                    (unsigned)s->file->data[si + 2];
            si += 3;
            repeat = 1;
        } else if (ctrl & 0x80) {
            /* 207F:2431: neg al -> repeat count, dec bx -> repeat mode. */
            count = 256u - (unsigned)ctrl;
            si += 1;
            if (si >= s->file->len)
                goto trunc;
            repeat = 1;
        } else {
            count = (unsigned)ctrl;
            si += 1;
            repeat = 0;
        }
        if (count == 0)
            count = 0x10000u;   /* 16-bit `loop` counter wraps */
        if (repeat) {
            u8 v = s->file->data[si];
            while (count > 0 && left > 0) {
                s->frame[ANM_FRAME_BYTES - left] ^= v;
                left--;
                count--;
            }
            /* 207F:244B inc si, and 207F:244E's `mov ax,si; inc ax`
             * accounts the data byte the same way when the frame filled
             * mid-run: always step past it. */
            si++;
        } else {
            while (count > 0 && left > 0) {
                if (si >= s->file->len)
                    goto trunc;
                s->frame[ANM_FRAME_BYTES - left] ^= s->file->data[si];
                si++;
                left--;
                count--;
            }
        }
    }
    s->pos = si;
    if (consumed)
        *consumed = si - start;
    return 1;
trunc:
    if (consumed)
        *consumed = si - start;
    s->pos = s->file->len;
    return 0;
}

int anm_stream_frames(const AnmFile *f)
{
    AnmStream s;
    int n = 0;
    anm_stream_init(&s, f);
    while (anm_stream_next(&s, NULL))
        n++;
    return n;
}

int anm_frame_delay(const AnmFile *f, int frame)
{
    int idx, a, b, prod;
    if (!f || !f->data || frame < 0 || frame >= ANM_HEADER_SLOTS)
        return 0;
    /* 0800:1BC2..1BDE: cbw; sub ax,'A'; bx=ax; al=hdr[0x20+bx];
     * imul hdr[0x32]; ax=3; imul word; sar ax,1; sar ax,1. */
    idx = (int)(s8)f->data[frame] - 0x41;
    if (idx < 0 || idx >= ANM_DELAY_CODES)
        return 0;   /* OPEN: original reads outside the loaded buffer */
    a = (int)(s8)f->data[0x20 + (size_t)idx];
    b = (int)(s8)f->data[0x32];
    prod = a * b;   /* 16-bit imul in the original; shipped values never wrap */
    return (prod * 3) >> 2;
}

int anm_play_frames(const AnmFile *f)
{
    int n = 1;   /* frame 0 is decoded unconditionally (0800:4A34) */
    if (!f || !f->data)
        return 0;
    /* 0800:4A4F..4A62: bx = hdr frame counter; stop when hdr[bx] == 0. */
    while (n < ANM_HEADER_SLOTS && f->data[n] != 0)
        n++;
    return n;
}

int anm_play_gate(int index, int mode, u16 rng_draw, u16 rng_mask)
{
    /* 0800:4914: test word [bx+0xAC4], cx; jne -> no force. */
    int flag = (rng_draw & rng_mask) == 0;
    /* 0800:4923 jz 4942: index 0x10 skips every force-1 assignment. */
    if (index != 0x10) {
        if (index == 0 || index > 7 || index == 6 || index == 2)
            flag = 1;
    }
    if (mode == 2)
        flag = 1;   /* 0800:4942..4948 */
    return flag;
}

void anm_clip_timing(const AnmFile *f, int index, int mode, AnmTiming *out)
{
    int k, frames, sum = 0;
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    frames = anm_play_frames(f);
    for (k = 0; k < frames; k++)
        sum += anm_frame_delay(f, k);
    out->passes = (index == 8) ? 7 : 1;   /* 0800:4956..495C repeat counter 6 */
    out->frames = frames;
    out->frame_retraces = sum;
    out->pre_retraces = (index == 8) ? 0 : 50;   /* 0800:4A33/4A3D */
    out->post_retraces = (mode == 0) ? 60 : 0;   /* 0800:4A6E/4A85 */
    out->total_retraces = out->passes * (out->pre_retraces + out->frame_retraces) +
                          out->post_retraces;
}

void anm_frame_pixels(const u8 frame[ANM_FRAME_BYTES],
                      u8 px[ANM_FRAME_W * ANM_FRAME_H])
{
    size_t i;
    if (!px)
        return;
    for (i = 0; i < ANM_FRAME_BYTES; i++) {
        u8 b = frame ? frame[i] : 0;
        px[i * 2] = (u8)(b >> 4);
        px[i * 2 + 1] = (u8)(b & 0x0F);
    }
}

int anm_draw_frame(u8 *fb, int fb_w, int fb_h,
                   const u8 frame[ANM_FRAME_BYTES], int x0, int y0)
{
    int x, y, n = 0;
    if (!fb || !frame || fb_w <= 0 || fb_h <= 0)
        return 0;
    for (y = 0; y < ANM_FRAME_H; y++) {
        int dy = y0 + y;
        if (dy < 0 || dy >= fb_h)
            continue;
        for (x = 0; x < ANM_FRAME_W; x++) {
            int dx = x0 + x;
            u8 b;
            if (dx < 0 || dx >= fb_w)
                continue;
            b = frame[(y * ANM_FRAME_W + x) >> 1];
            fb[(size_t)dy * (size_t)fb_w + (size_t)dx] =
                (u8)((x & 1) ? (b & 0x0F) : (b >> 4));
            n++;
        }
    }
    return n;
}

/* --- Player state machine (0800:48B7) --- */

static int anm_add_step(AnmPlayer *p, u8 kind, u16 arg)
{
    if (p->step_count >= ANM_MAX_STEPS)
        return 0;
    p->steps[p->step_count].kind = kind;
    p->steps[p->step_count].arg = arg;
    p->step_count++;
    return 1;
}

int anm_player_start(AnmPlayer *p, const AnmFile *f, int index, int mode,
                     u16 rng_draw, u16 rng_mask)
{
    int pass, k, frames, passes;
    if (!p)
        return 0;
    memset(p, 0, sizeof *p);
    p->file = f;
    p->index = index;
    p->mode = mode;
    p->done = 1;
    if (!f || !f->data)
        return 0;
    if (!anm_play_gate(index, mode, rng_draw, rng_mask))
        return 0;   /* 0800:4953 jmp 4AA2: no frames, no retraces */
    frames = anm_play_frames(f);
    passes = (index == 8) ? 7 : 1;
    if (frames <= 0)
        return 0;
    /* 0800:49FA..4A64 schedule: per pass, frame k then its delay; the
     * 50-retrace pre-delay follows frame 0 (not for index 8); the
     * 60-retrace post-delay is paid once when mode == 0. */
    for (pass = 0; pass < passes; pass++) {
        for (k = 0; k < frames; k++) {
            if (!anm_add_step(p, ANM_STEP_FRAME, (u16)k))
                return 0;
            if (!anm_add_step(p, ANM_STEP_WAIT,
                              (u16)anm_frame_delay(f, k)))
                return 0;
            if (k == 0 && index != 8 && !anm_add_step(p, ANM_STEP_WAIT, 50))
                return 0;
        }
    }
    if (mode == 0 && !anm_add_step(p, ANM_STEP_WAIT, 60))
        return 0;
    anm_stream_init(&p->stream, f);
    p->done = 0;
    return 1;
}

AnmTick anm_player_tick(AnmPlayer *p)
{
    AnmTick t = { 0, 0 };
    if (!p) {
        t.done = 1;
        return t;
    }
    if (p->done) {
        t.done = 1;
        return t;
    }
    while (p->wait == 0 && p->step < p->step_count) {
        const AnmStep *st = &p->steps[p->step];
        p->step++;
        if (st->kind == ANM_STEP_FRAME) {
            if (st->arg == 0)
                anm_stream_init(&p->stream, p->file);   /* 49FA clear */
            if (!anm_stream_next(&p->stream, NULL)) {
                p->truncated = 1;
                p->done = 1;
                t.done = 1;
                return t;
            }
            memcpy(p->display, p->stream.frame, ANM_FRAME_BYTES);
            p->have_frame = 1;
            t.frames_ready++;
        } else {
            p->wait = (int)st->arg;
        }
    }
    if (p->wait > 0) {
        p->wait--;
        p->retraces++;
    }
    if (p->wait == 0 && p->step >= p->step_count) {
        p->done = 1;
        t.done = 1;
    }
    return t;
}

int anm_player_draw(const AnmPlayer *p, u8 *fb, int fb_w, int fb_h)
{
    if (!p || !p->have_frame)
        return 0;
    return anm_draw_frame(fb, fb_w, fb_h, p->display, ANM_DRAW_X, ANM_DRAW_Y);
}
