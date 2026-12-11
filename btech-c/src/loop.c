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

void phase_input(void)
{
    /* 1F3D:002F timer check, else 1F3D:0259 scancode read. Ring 0: poll SDL. */
    if (!plat_pump(&s_key))
        g.quit = true;
}

void phase_dispatch(void)
{
    /* 0800:2A2B, 1E56:0D1D/0281 key handling; arrows -> 0800:218F scroll+cursor;
     * SPACE (0x20) -> 0800:2C50 action menu. Ring 0: track the key only. */
    if (s_key == KEY_SPACE) {
        /* MENU stub (ring 4 will run the real 0D27:0044 handler). */
        fprintf(stderr, "[menu] SPACE pressed (stub)\n");
    }
    s_key = KEY_NONE;
}

void phase_timer(void)
{
    /* Decrement bD335, bD343/44/45, bD329, bD320/21/22, bD323 (3-day cycle).
     * Ring 1. */
}

void phase_economy(void)
{
    /* On bD323 wrap to 0xFF with bD310==0: +15 credits, stock ticker format.
     * Ring 1. */
}

void phase_render(void)
{
    /* 240B page swap + 24C2 NPC anim (8 slots) + (if w014A) 1314/18EF tiles +
     * 06C3 border dispatch. Ring 0: heartbeat pixel proves the phase runs. */
    if (g.w014A != 0) {
        g_fb[(g.frames / 30) % SCREEN_N] =
            (u8)(((g.frames / 30) % 16));   /* TEMPORARY heartbeat, replaced ring 2+ */
    }
}

void phase_bld(void)
{
    /* 1CD3_17C6 + 1E56:03F5 text + 1A13/4DC7 continuation. Ring 4. */
}

void loop_run(void)
{
    /* fn0800_0000: save context (2FDC 0x30) + init state (48B7 0x0F) elided. */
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
