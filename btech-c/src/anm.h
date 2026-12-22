/* BattleTech CHI C recreation - ANM animation decoder/player library.
 *
 * Original routines (addresses are link_phys; file = link_phys + 0x3400):
 *   fn207F_23EC  207F:23EC  per-frame XOR-delta RLE decoder (file 0x1E012)
 *   fn0800_1AFD  0800:1AFD  decode one frame + draw + wait its delay
 *   fn0800_48B7  0800:48B7  play_anm(index, mode): gate, load, frame loop
 *   fn1F3D_0006  1F3D:0006  retrace wait (one 207F:0B40 per retrace)
 *
 * Verified against reko/segments/UNBTECH_207F.asm fn207F_23EC,
 * reko/segments/UNBTECH_0800.asm fn0800_48B7/fn0800_1AFD and the raw EXE
 * bytes at file 0x1E012 (decoder) / 0x7CB7 (player).  Library only: no
 * title/loop wiring (M1.2 owns that). */
#ifndef BTECH_ANM_H
#define BTECH_ANM_H

#include <stddef.h>

#include "types.h"

/* 51-byte header (0x00..0x32); frame data starts at 0x33.
 * Header layout (verified: O0 starts "ABCDEFGHIJKLMNOPQR" + zero fill):
 *   0x00..0x1F  per-frame delay-code byte: 'A'+k indexes the delay table
 *               at 0x20+k.  The byte doubles as the player's continue flag:
 *               0800:4A4F checks hdr[next frame] != 0 before decoding it.
 *   0x20..0x31  18-entry per-frame delay table (retrace multipliers).
 *   0x32        global delay multiplier (also the byte the old Godot
 *               decoder wrongly used to reject O17..O21; it is NOT a gate). */
#define ANM_HEADER_BYTES 0x33
/* One decoded frame: 88x88 pixels, 2 pixels per byte (high nibble first). */
#define ANM_FRAME_BYTES  0xF20
#define ANM_FRAME_W      88
#define ANM_FRAME_H      88
/* Delay-code slots in the header and entries in the delay table. */
#define ANM_HEADER_SLOTS 0x20
#define ANM_DELAY_CODES  0x12
/* Shipped clips. */
#define ANM_FILE_COUNT   22

/* O15 draw rect: window 4 = descriptor (left 1, top 1, width 0x0B, height
 * 0x0B) cells of 8x8 px = 88x88 at pixel (8,8).  Verified with
 * text_window_select(default table, 4) and 207F:1E37's DI=0x141
 * (y=8 -> 8*40, x=8 -> byte column 1) on the 207F:1E7E adapter-2 path. */
#define ANM_WINDOW_ID   4
#define ANM_DRAW_X      8
#define ANM_DRAW_Y      8

/* Non-owning view of one ANM file image. */
typedef struct {
    const u8 *data;
    size_t len;
} AnmFile;

/* Parse/validate the header.  Returns 1 on success (len >= 0x33), 0 otherwise. */
int anm_parse(AnmFile *f, const u8 *data, size_t len);

/* Load original/anm/O<index>.ANM into caller storage through the HARNESS
 * repo-root search (world_read_file: --workdir first, then CWD layouts).
 * Returns 1 on success; 0 for a bad index, missing file or too-small cap. */
int anm_load_index(AnmFile *f, int index, u8 *buf, size_t cap);

/* Stateful stream decoder.  `frame` is the RUNNING decoded image: XOR deltas
 * accumulate across frames within a stream, and a stream starts from zeros
 * (the original clears 0x1E78 bytes at 246C:244B before each play pass,
 * 0800:49FA..4A14). */
typedef struct {
    const AnmFile *file;
    size_t pos;
    u8 frame[ANM_FRAME_BYTES];
} AnmStream;

void anm_stream_init(AnmStream *s, const AnmFile *f);

/* Decode the next frame.
 * Returns 1 and stores the input bytes consumed in *consumed (may be NULL)
 * when exactly 0xF20 output bytes were produced.  Returns 0 when the input
 * ends first: the partial XOR has been applied to s->frame, *consumed holds
 * the bytes read and s->pos is set to the end of the file. */
int anm_stream_next(AnmStream *s, size_t *consumed);

/* Number of complete frames in the stream.  For every shipped O0..O21 this
 * equals the number of leading nonzero header delay bytes L (see
 * anm_play_frames); each file's data ends with a truncated tail. */
int anm_stream_frames(const AnmFile *f);

/* Per-frame display time in retraces, exact 0800:1BBE..1BE0 arithmetic:
 *   idx = (s8)hdr[frame] - 'A'
 *   delay = ((s8)hdr[0x20 + idx] * (s8)hdr[0x32]) * 3 >> 2   (16-bit imul)
 * Out-of-range idx returns 0: the original would read memory outside the
 * loaded ANM buffer (OPEN; no shipped file hits it in a played frame). */
int anm_frame_delay(const AnmFile *f, int frame);

/* Frames the 0800:48B7 player loop shows in one pass, exact 0800:4A4F rule:
 * frame 0 is always decoded; frame k (k >= 1) is decoded only while
 * hdr[k] != 0.  So this is 1 + the run of nonzero hdr[1..] bytes (capped at
 * ANM_HEADER_SLOTS).  O15 = 6 (hdr "ABCDEF" then 0).  The stream is not
 * consulted: the original would decode into whatever follows the file. */
int anm_play_frames(const AnmFile *f);

/* 0800:4900..494D play gate (after the one raw RNG draw).
 * flag = (rng_draw & rng_mask) == 0; then, exactly like the branch chain:
 *   index 0x10: flag unchanged (the jz skips the force-1 assignments!)
 *   index 0, index > 7, index 6, index 2: flag = 1
 *   mode == 2: flag = 1
 * Returns flag.  Caller must consume exactly one raw RNG draw first: 48B7
 * entry always draws once (207F:0BC0 at 0800:4900) regardless of clip. */
int anm_play_gate(int index, int mode, u16 rng_draw, u16 rng_mask);

/* Verified timing arithmetic of one 0800:48B7 call. */
typedef struct {
    int passes;          /* whole-clip repeats: 7 for index 8, else 1 */
    int frames;          /* frames shown per pass (anm_play_frames) */
    int frame_retraces;  /* sum of anm_frame_delay over those frames */
    int pre_retraces;    /* 50 per pass; 0 for index 8 (0800:4A33/4A37) */
    int post_retraces;   /* 60 when mode == 0 (0800:4A6E/4A85) */
    int total_retraces;  /* passes*(pre+frame) + post */
} AnmTiming;

void anm_clip_timing(const AnmFile *f, int index, int mode, AnmTiming *out);

/* Pixel expansion: byte i -> pixel 2i = high nibble, pixel 2i+1 = low nibble,
 * EGA colour indices 0..15, no palette remap (docs/formats/anm-format.md
 * "Pixel Conversion"). */
void anm_frame_pixels(const u8 frame[ANM_FRAME_BYTES],
                      u8 px[ANM_FRAME_W * ANM_FRAME_H]);

/* Draw one decoded frame into a chunky index framebuffer at (x0,y0),
 * clipped to fb_w x fb_h.  Returns the number of pixels written. */
int anm_draw_frame(u8 *fb, int fb_w, int fb_h,
                   const u8 frame[ANM_FRAME_BYTES], int x0, int y0);

/* --- Player state machine (headless, for the future title loop) --- */

typedef struct {
    u8 kind;   /* ANM_STEP_FRAME or ANM_STEP_WAIT */
    u16 arg;   /* frame index, or retrace count */
} AnmStep;

#define ANM_STEP_FRAME 0
#define ANM_STEP_WAIT  1
#define ANM_MAX_STEPS  512

typedef struct {
    const AnmFile *file;
    int index;
    int mode;
    AnmStep steps[ANM_MAX_STEPS];
    int step_count;
    int step;
    int wait;        /* retraces left in the current wait */
    int retraces;    /* retraces consumed so far */
    int done;
    int truncated;   /* the stream ran out before the planned frames */
    int have_frame;  /* display holds a decoded frame */
    AnmStream stream;
    u8 display[ANM_FRAME_BYTES];  /* most recently decoded frame */
} AnmPlayer;

/* Build the step schedule for one call: gate (already-drawn rng values are
 * passed in), pass repeats, header-stop frame count, per-frame delays, the
 * 50-retrace pre-delay and the 60-retrace post-delay (mode 0).  Returns 1
 * when the clip will play, 0 when the gate skipped it (p->done set; no
 * retraces and no frames). */
int anm_player_start(AnmPlayer *p, const AnmFile *f, int index, int mode,
                     u16 rng_draw, u16 rng_mask);

/* Advance exactly one retrace.  frames_ready counts frames decoded during
 * this retrace (0 or more; zero-delay frames can chain) and display holds
 * the newest.  done is set on the retrace that consumes the last wait. */
typedef struct {
    int frames_ready;
    int done;
} AnmTick;

AnmTick anm_player_tick(AnmPlayer *p);

/* Draw the current display at the O15 position (window 4: 88x88 at 8,8).
 * No-op before the first frame.  Returns pixels written. */
int anm_player_draw(const AnmPlayer *p, u8 *fb, int fb_w, int fb_h);

#endif /* BTECH_ANM_H */
