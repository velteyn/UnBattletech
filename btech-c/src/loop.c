/* BattleTech CHI C recreation — the main loop (ring 0: structure only).
 * Each phase mirrors its original counterpart's ORDER and GATING; bodies fill in
 * over later rings. Function numbers are the original far-call targets. */
#include "loop.h"
#include "state.h"
#include "render.h"
#include "platform.h"

#include <stdio.h>

GameState g;

static GameKey s_key = KEY_NONE;

/* Poll wall-clock/keys: timer tick or scancode into the key latch.
 * Original: fn1F3D_002F (timer check), fn1F3D_0259 (scancode read). */
void phase_input(void)
{
    if (!plat_pump(&s_key))
        g.quit = true;
}

/* Route the latched key: arrows scroll + move cursor, SPACE opens the menu.
 * Original: fn0800_2A2B, fn1E56_0D1D/0281, fn0800_218F, fn0800_051B,
 * fn0800_231D; SPACE (0x20) -> fn0800_2C50 action menu. */
void phase_dispatch(void)
{
    if (s_key == KEY_SPACE) {
        /* MENU stub (ring 4 will run the real 0D27:0044 handler). */
        fprintf(stderr, "[menu] SPACE pressed (stub)\n");
    }
    s_key = KEY_NONE;
}

/* Decrement game timers (3-day economy cycle counters).
 * Original: bD335, bD343/44/45, bD329, bD320/21/22, bD323. Ring 1. */
void phase_timer(void)
{
}

/* On bD323 wrap to 0xFF with bD310==0: +15 credits display + stock tickers.
 * Original: fn0800_29F5 + fn1631_1FDF. Ring 1. */
void phase_economy(void)
{
}

/* Animate + repaint the frame (tile grid + border) when w014A != 0.
 * Original: fn0800_240B (w5800 page 0->1->2), fn0800_24C2 (NPC anim, 8 slots),
 * fn207F_1314(tA44D, tA44B); fn207F_18EF [live 0x1B8AF]; fn1F3D_06C3 [live
 * 0x19263, adapter dispatch]. Ring 0: heartbeat pixel proves the phase runs. */
void phase_render(void)
{
    if (g.w014A != 0) {
        g_fb[(g.frames / 30) % SCREEN_N] =
            (u8)(((g.frames / 30) % 16));   /* TEMPORARY heartbeat, replaced ring 2+ */
    }
}

/* Building/story layer: dispatcher text + room continuation.
 * Original: fn1CD3_17C6(); fn1E56_03F5(text_id, ds); fn1E56_0388();
 * fn0800_1A13(1); continue ? fn0800_4DC7 : w0152 = 1. Ring 4. */
void phase_bld(void)
{
}

/* The main loop proper: init state, run phases until w0152 or quit.
 * Original: fn0800_0000 (init: fn207F_2FDC(0x30) save context +
 * fn0800_48B7(0x0F) init state machine). */
void loop_run(void)
{
    g.w014A = 1;    /* suspended-refresh off: render path active, as in-game */
    g.w4FBA = 2;    /* EGA/VGA adapter (constant; cf. state.h) */
    while (!g.quit && g.w0152 == 0) {
        phase_input();
        if (g.quit) break;
        phase_dispatch();
        phase_timer();
        phase_economy();
        phase_render();
        phase_bld();
        plat_present(g_fb);
        g.frames++;
        if (g.max_frames && g.frames >= g.max_frames) break;
    }
}
