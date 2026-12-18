/* BattleTech CHI C recreation — the main loop.
 * Runs the six phases in original order until w0152 is set.
 * Original: fn0800_0000 (0800:0000). */
#ifndef BTECH_LOOP_H
#define BTECH_LOOP_H

#include "types.h"
#include "battle.h"
#include "bld.h"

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
 * (runs when w014A == 0 || w01A8 != 0).
 * HARNESS-only slice: when a BLD session is staged (loop_stage_bld), each
 * call advances the resumable interpreter to its next yield (text or input)
 * or terminal status (one yield per frame). No renderer/input bridge is invented: the
 * staged session uses BldState default callbacks and the caller audits the
 * yielded text/trace via loop_bld_state(). With nothing staged this is a
 * no-op, so normal startup behavior is unchanged. */
void phase_bld(void);

/* HARNESS staging for phase_bld (not ported behavior): copy a DECRYPTED BLD
 * image (caller decrypts once via bld_decrypt), reset a fresh BldState, and
 * arm a resumable replay. step_cap is passed to bld_run_yield/bld_resume.
 * Returns 1 when staged; NULL or len==0 clears the session (returns 0).
 * len > 32768 is rejected (returns 0, prior session cleared). */
int loop_stage_bld(const u8 *decrypted_img, size_t len, int step_cap);
void loop_unstage_bld(void);
/* Audit after phase_bld calls: active while staged and not terminal;
 * status is only meaningful after the first phase_bld call (BLD_ERR_NULL
 * before that); state is NULL when unstaged. */
int loop_bld_active(void);
BldStatus loop_bld_status(void);
const BldState *loop_bld_state(void);

/* Combat phase (harness-gated: returns immediately unless
 * g.encounter_pending is set, the latch the timer-block encounter roll
 * 0800:0287..02B5 raises). When set: builds a BattleState via
 * battle_setup_story from the staged story bytes, runs the staged
 * scripted orders (default all HOLD when unstaged) round by round until
 * one side is stripped or has fled (harness cap 64 rounds; AI targeting
 * is a separate open work order — orders are caller-staged, never
 * invented here), battle_wrap_up by outcome (fled -> ELUDE which skips,
 * else VICTORY A7 pool/min-need repair + Tech salvage; both live-verified), then
 * clears the latch. Deterministic: consumes the g RNG bytes as the
 * battle roller and writes them back. The last battle + round count are
 * kept for HARNESS audit (loop_combat_last/loop_combat_rounds).
 * Original: fn183B_000A (combat init) + 1000:458C (combat loop shape);
 * trigger latch 0800:0287..02B5. */
void phase_combat(void);

/* HARNESS staging for phase_combat (not ported behavior): copy 8 story
 * slots (stride bytes each; only the first BATTLE_STORY_STRIDE bytes per
 * slot are kept) / the 24 scripted orders. Pass NULL to clear back to
 * unstaged (empty story / all HOLD). Story + orders persist across
 * phase_combat calls until restaged. */
void loop_stage_combat_story(const u8 *story, size_t stride);
void loop_stage_combat_orders(const BattleOrder orders[BATTLE_UNITS]);

/* HARNESS audit of the last phase_combat run (not ported behavior):
 * the final battle state + rounds executed (0 when the latch was
 * clear). */
const BattleState *loop_combat_last(void);
int loop_combat_rounds(void);

/* The main loop proper: init state, run phases until w0152 or quit.
 * Original: fn0800_0000 (init via fn207F_2FDC(0x30) + fn0800_48B7(0x0F)). */
void loop_run(void);

/* HARNESS: single RNG draw for --selftest (the timer/economy roller body). */
u16 rng_draw(void);

#endif /* BTECH_LOOP_H */
