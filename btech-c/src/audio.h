/* BattleTech CHI C recreation - 0800:19BF PC-speaker cue sequencer (M6.2a).
 *
 * Original: 0800:19BF(cue) guards on DS:[0x15C] then far-calls the player at
 * 1FC5:0002 (Reko segment 1FC5; older Ghidra/REA labels call it 27C5). The cue
 * stream is the word table at DS:0x5008 (file offset 0x3F1B8 in UNBTECH.exe):
 * 18 `00 00`-terminated entries. DS:0x5006 is the busy-loop bound used by the
 * leaf inners - static 5 in the EXE image, but recalibrated at startup by
 * 0DAB:0C8F from w3FF4/6 (min 1), so exact timing depends on the machine.
 *
 * This module is the pure parser/walker: it resolves cue N (1-based) to its
 * entry exactly like the original phase-1 walker and projects every command
 * onto a rudimentary tone event list. It owns no audio device; the host may
 * install a playback callback (the SDL2 square-wave backend lives in
 * platform.c). Approximations are flagged AUDIO_EV_APPROX and documented.
 *
 * Command encodings (verified word-for-word against the EXE table):
 *   w <= 0x3E8 : 3 words  count=w, freq=w1, delay=w2       -> 047B(freq)
 *   0x3E9      : 6 words  p1..p5                           -> 059A(p2,p3,p4)
 *   0x3EA      : 7 words  p1..p6                           -> 0643(p2..p5)
 *   0x3EB      : 7 words  p1..p6                           -> 0747(p2..p5)
 *   0x3EC      : 7 words  p1..p6                           -> 07DA(p2..p5)
 *   op >= 5    : 1 word   consumed, no-op
 * Every entry ends with the trailer `0001 0000 0000`; the walker stops when
 * the next two words are zero, so the trailer itself is never played.
 *
 * Tone projection (exact where stated, HARNESS otherwise):
 *  - PIT divisors are exact for the simple tone and for op 2's sweep - the
 *    only leaves that program PIT channel 2 (`out 0x42`, 207F:0030). The
 *    frequency is f = 1193182 / divisor Hz (clamped to 65535).
 *  - Ops 1/3/4 only toggle the speaker gate (207F:007D) and busy-wait; their
 *    pitch is whatever divisor is still in the PIT. They are emitted as
 *    CLICK events carrying the last divisor programmed earlier in the same
 *    cue, or AUDIO_CLICK_DIVISOR when the cue has none (the true retained
 *    global PIT value is OPEN).
 *  - Duration (HARNESS approximation, not cycle-exact):
 *        ms = busy_iterations * AUDIO_ITER_US / 1000
 *    clamped to [AUDIO_MIN_EVENT_MS, AUDIO_MAX_EVENT_MS]; a cue whose total
 *    exceeds AUDIO_MAX_CUE_MS is scaled down proportionally (divisor order
 *    is unaffected). Busy iterations are derived from the decoded leaf loops
 *    using the static DS:0x5006 bound (5): simple 50*5*delay; op2 delay*5;
 *    op1 (ror16(delay+0x9248,3) & p2) | p3; op3/op4 si*5 where si is the
 *    sweep value. Real PIT/8088 timing is OPEN/HARNESS.
 */
#ifndef BTECH_AUDIO_H
#define BTECH_AUDIO_H

#include "types.h"

#include <stddef.h>

/* Number of cue entries in the shipped table (1-based cue ids 1..18). */
#define AUDIO_CUE_COUNT 18
/* DS:0x5008 -> file offset in UNBTECH.exe (DS-relative data is +0x3A1B0). */
#define AUDIO_CUE_TABLE_FILE_OFF 0x3F1B8u
/* PIT input clock: f = 1193182 / divisor. */
#define AUDIO_PIT_HZ 1193182u
/* Hard bound on generated events per cue (matches the platform tone cap). */
#define AUDIO_MAX_EVENTS 4096

/* AudioTone.flags bits. */
#define AUDIO_EV_REST   0x01u  /* divisor 0: the leaf skips tone-on */
#define AUDIO_EV_CLICK  0x02u  /* speaker-gate toggle, pitch inherited */
#define AUDIO_EV_APPROX 0x04u  /* leaf shape/duration simplified (HARNESS) */

typedef struct {
    u16 divisor;   /* PIT divisor programmed for this event (0 = rest) */
    u16 hz;        /* 1193182/divisor (0 for rest, clamped at 65535) */
    u16 ms;        /* approximate duration (see the header comment) */
    u8  op;        /* source command: 0 simple, 1..4 opN, 5 no-op */
    u8  flags;     /* AUDIO_EV_* */
} AudioTone;

typedef struct {
    u16 word;      /* raw header word */
    u16 op;        /* 0 = simple tone, 1..4 = opN, 5 = op >= 5 no-op */
    u16 count;     /* worker repetition count (p1; simple = w) */
    u16 param[6];  /* words after the header (p1..p6 for ops) */
    u16 delay;     /* leaf delay field: simple p1(w2), op1 p5, op2..4 p6 */
    u16 len;       /* words consumed including the header */
} AudioCommand;

/* Number of cue entries in the currently loaded table (0 when none). */
int audio_cue_count(void);
/* PIT divisor -> Hz. 0 -> 0 (rest); result clamped to 0xFFFF. */
u16 audio_hz_from_divisor(u16 divisor);

/* Copy a cue word stream (the DS:0x5008 table) into the module.
 * Returns the number of `00 00`-terminated entries found (18 for the EXE
 * table). NULL/empty clears the table and returns 0. */
int audio_set_cue_table(const u16 *words, int word_count);
/* Read the cue table out of a full UNBTECH.exe image at
 * AUDIO_CUE_TABLE_FILE_OFF and install it (same return as above). */
int audio_load_cue_table(const u8 *exe, size_t exe_len);
void audio_clear_cue_table(void);

/* Phase-1 cue -> entry resolve (exact original walker). Returns the entry's
 * word index, or -1 when the cue is 0, past the last entry, or resolves into
 * the zero fill (no commands to play). */
int audio_cue_entry(int cue);

/* Phase-2 command walk of one cue. Returns the total number of commands in
 * the entry; at most cap are written to out (out may be NULL). */
int audio_cue_commands(int cue, AudioCommand *out, int cap);

/* Project one cue onto tone events. Returns the number of events stored
 * (at most cap). When truncated is non-NULL it is set when events were lost:
 * the hard AUDIO_MAX_EVENTS bound was hit, or the cue produces more events
 * than cap. */
int audio_cue_events(int cue, AudioTone *out, int cap, int *truncated);

/* Host playback sink (no audio device is touched by this module). */
typedef void (*AudioPlayCb)(void *user, const AudioTone *tones, int count);
void audio_set_play_cb(AudioPlayCb cb, void *user);

/* Cue-aware host hook (optional): invoked by audio_play_cue with the exact
 * 1-based cue id and the projected events. Lets the host record which cue the
 * interpreter requested (BLD E4 operand, combat 19BF constant) without
 * changing the tone playback contract. */
typedef void (*AudioCueCb)(void *user, int cue, const AudioTone *tones,
                           int count);
void audio_set_cue_cb(AudioCueCb cb, void *user);

/* [015C] sound enable guard used by 0800:19BF (the image initializes it to 1;
 * the options menu toggles it with xor byte [015C],1). Disabled: no events
 * are built or played. */
void audio_set_enabled(int on);
int audio_enabled(void);

/* Build the cue's events into the internal log and invoke the play callback
 * when one is installed. Returns the event count (0 for invalid cues or when
 * [015C] is off). */
int audio_play_cue(int cue);

/* Last cue requested through audio_play_cue (-1 before any call), and its
 * event count (0 when invalid/guarded). */
int audio_last_cue(void);

/* Last event list built by audio_play_cue (valid until the next call). */
const AudioTone *audio_last_tones(int *count);

#endif /* BTECH_AUDIO_H */
