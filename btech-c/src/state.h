/* BattleTech CHI C recreation — global game state.
 * Field offsets are the original DS-relative offsets
 * (cf. docs/formats/memory-map.md). w4FBA is the boot adapter index
 * (0=CGA, 1=Tandy, 2=EGA/VGA, 3=MCGA) — constant after boot, NEVER a screen mode
 * (write-grep: 3 writers, all in the 0D27 boot chain; verified live constant 2). */
#ifndef BTECH_STATE_H
#define BTECH_STATE_H

#include "types.h"

typedef struct {
    /* Main-loop control */
    u16 w0152;          /* +0x0152: zero = keep looping (fn0800_0000 gate) */
    u16 w014A;          /* +0x014A: world-render gate (verified 2026-12-17):
                           0 = world render skipped/BLD-text phase runs;
                           nonzero = world render active. 0800 tests only
                           zero/nonzero (no value-2 special case); new-game
                           init 1, interiors/removal clear 0. */

    /* Adapter/mode (set once at boot from the adapter prompt) */
    u16 w4FBA;          /* +0x4FBA: adapter index 0-3 (constant in-game) */
    u16 w4FBC;          /* +0x4FBC: left-panel narrow flag (80px -> 4px) */
    u16 tB764;          /* render seg +0xB764: blitter variant (0=CGA, 1=planar,
                           2=VGA text, 3=mode X); set by fn207F_2CE1 */

    /* Cursor / map position (cf. docs/formats/memory-map.md) */
    u16 cursor_x;       /* +0xA44B */
    u16 cursor_y;       /* +0xA44D */

    /* Economy (verified live layout, cf. docs/economy.md) */
    u32 credits;        /* +0xD370: 32-bit credits (lo +0xD370, hi +0xD372) */
    u32 holdings[3];    /* +0xD374/+0xD378/+0xD37C: DefHes/NasDiv/BakPhar (u32 each) */

    /* Ring 1: timer + economy block (fn0800_0000 region 0800:0213..0448,
     * cf. docs/engine/main-loop.md Phase 3/4, reko/segments/UNBTECH_0800.asm) */
    u8  cooldown_a;     /* +0xD335: per-spin decrement while nonzero (role OPEN) */
    u8  timer_b_gate;   /* +0xD343: cached (lo|hi); borrow-chain gate */
    u8  timer_b_lo;     /* +0xD344: 16-bit countdown lo (borrows into hi) */
    u8  timer_b_hi;     /* +0xD345: 16-bit countdown hi */
    u8  rng_mask;       /* +0xD330: sign-extended mask ANDed with the RNG word */
    u8  econ_gate;      /* +0xD310: 0 = allowance/economy path; !=0 = encounter eligible */
    u8  starmap_flag;   /* +0xD346: star-map / alternate-view flag (docs/world-map.md:476);
                           encounter needs 0 */
    u8  timer_c;        /* +0xD329: per-spin decrement while nonzero (role OPEN) */
    u8  timer_d;        /* +0xD320: per-spin decrement while nonzero (role OPEN) */
    u8  timer_e;        /* +0xD321: per-spin decrement while nonzero (role OPEN) */
    u8  timer_f;        /* +0xD322: per-spin decrement while nonzero (role OPEN) */
    u8  econ_cycle;     /* +0xD323: decremented UNCONDITIONALLY; economy fires
                           when the pre-decrement value is 0 (256-spin wrap) */
    u8  allow_thr_lo;   /* +0xD33F: allowance threshold lo (new-game init 0x32) */
    u8  allow_thr_hi;   /* +0xD340: allowance threshold hi (new-game init 0x00) */
    u32 ticker_shadow[3]; /* scratch 0x3092:+0xD374+i*4 ticker workspace
                             (mirror; seeding copy unconfirmed, see OPEN ring-1) */
    char credit_text[12]; /* fn1631_1FDF digit buffer (0x3092:0x12): digits +
                             trailing spaces to width 10 + NUL */
    u8  rng_s0;         /* RNG state byte 0 (seg 0x3858:0x4FC0; image 04 03 02) */
    u8  rng_s1;         /* RNG state byte 1 */
    u8  rng_s2;         /* RNG state byte 2 */
    u8  b4621;          /* +0x4621: global byte cleared by the 0800:4DC7
                           new-game restart (role OPEN) */
    /* Port-internal latches (no DS counterpart; mirror branch edges): */
    bool economy_due;   /* set by phase_timer on econ_cycle wrap, cleared by phase_economy */
    bool region_event;  /* timer_b hit zero inside the map window (0800:024F..0285) */
    bool encounter_pending; /* RNG roll passed with gate set (0800:0287..02B5) */

    /* Run control (HARNESS only, not original state) */
    bool quit;          /* set by ESC / window close */
    u32  frames;        /* frames executed (harness counters) */
    u32  max_frames;    /* 0 = run forever */
} GameState;

extern GameState g;

#endif /* BTECH_STATE_H */
