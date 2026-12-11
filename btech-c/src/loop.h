/* BattleTech CHI C recreation — the main loop.
 * Runs the six phases in original order until w0152 is set.
 * Original: fn0800_0000 (0800:0000). */
#ifndef BTECH_LOOP_H
#define BTECH_LOOP_H

#include "types.h"

/* Read timer/keyboard: timer tick, else scancode into the key latch.
 * Original: fn1F3D_002F (timer check), fn1F3D_0259 (scancode read). */
void phase_input(void);

/* Route the latched key: unit/map cursor moves, SPACE menu, BLD triggers.
 * Original: fn0800_2A2B, fn1E56_0D1D/0281, fn0800_218F (arrows), fn0800_051B,
 * fn0800_231D, fn0800_2C50 (SPACE -> action menu). */
void phase_dispatch(void);

/* Decrement game timers (3-day economy cycle counters).
 * Original: decrements bD335, bD343/44/45, bD329, bD320/21/22, bD323. */
void phase_timer(void);

/* On timer wrap: credit tick and stock-ticker formatting.
 * Original: bD323 wrap -> 0xFF, bD310==0 -> fn0800_29F5 + fn1631_1FDF (+15cr). */
void phase_economy(void);

/* Animate + repaint: tile animation page, NPC frames, tile grid + border.
 * Original: fn0800_240B (w5800 page), fn0800_24C2 (8 NPC slots),
 * fn207F_1314 + fn207F_18EF [live 0x1B8AF] + fn1F3D_06C3 [live 0x19263]
 * (gated on w014A != 0). */
void phase_render(void);

/* Building/story layer: dispatcher text + room continuation.
 * Original: fn1CD3_17C6, fn1E56_03F5, fn1E56_0388, fn0800_1A13/4DC7
 * (runs when w014A == 0 || w01A8 != 0). */
void phase_bld(void);

/* The main loop proper: init state, run phases until w0152 or quit.
 * Original: fn0800_0000 (init via fn207F_2FDC(0x30) + fn0800_48B7(0x0F)). */
void loop_run(void);

/* HARNESS: single RNG draw for --selftest (the timer/economy roller body). */
u16 rng_draw(void);

#endif /* BTECH_LOOP_H */
