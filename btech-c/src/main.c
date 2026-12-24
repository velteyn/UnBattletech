/* BattleTech CHI C recreation — entry point.
 * Parses CLI, inits state + platform, runs the main loop, dumps/shuts down.
 * No single original counterpart (harness + DOS startup + loop driver combined).
 * Usage: btech-c [--frames N] [--dump-fb path.ppm] [--selftest] [--scale S] */
#include "loop.h"
#include "state.h"
#include "render.h"
#include "map_window.h"
#include "platform.h"
#include "assets.h"
#include "blit.h"
#include "combat.h"
#include "battle.h"
#include "spawner.h"
#include "font.h"
#include "scene.h"
#include "bld.h"
#include "world.h"
#include "world_overlay.h"
#include "world_anim.h"
#include "savegame.h"
#include "saveload.h"
#include "anm.h"
#include "startup.h"
#include "audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>

static void usage(const char *argv0)
{
    fprintf(stderr,
        "usage: %s [--frames N] [--dump-fb path.ppm] [--selftest] [--scale S]\n"
        "       [--quiz-cracked]       (model the patched local UNBTECH.exe:\n"
        "                                wrong quiz answers never fail)\n"
        "       %s --new-game          (start the exact MAP1 new game,\n"
        "                                skipping the title/presentation)\n"
        "       %s --mute              (silence the rudimentary SDL audio)\n"
        "                              (no mode argument runs the original title:\n"
        "                               INFOCOM -> BTTITLE/music -> prompts ->\n"
        "                               Load menu or O15 -> MAP1)\n"
        "       %s --bld NAME           (HARNESS: load/stage a shipped BLD and\n"
        "                                drive it to a terminal, then report)\n"
        "       %s --map MAP1 [--enter SLOT]\n"
        "                              (HARNESS: parse the MTP; with --enter\n"
        "                                resolve the slot and run its BLD)\n"
        "       %s --world MAP1        (HARNESS: start the loop with a world map\n"
        "                                loaded; arrows and the building\n"
        "                                prompt/entry keys route through the\n"
        "                                verified world->BLD chain, no tile\n"
        "                                rendering yet; ESC/frames to stop)\n"
        "       %s --shot 'op=... ...'  (combat differential entry, no window)\n"
        "       %s --render-scene CAPDIR OUTDIR  (Phase-B HARNESS: render a\n"
        "                                render_capture.py scene dir to OUTDIR)\n"
        "       %s --render-text \"STR\" OUT.bin  (Phase-B HARNESS: render STR\n"
        "                                with the vendored font to OUT.bin)\n"
        "       %s --render-anm NAME --frame N --out FILE.ppm\n"
        "                              (HARNESS: decode ANM clip NAME (O15 or\n"
        "                                15) through frame N and write the\n"
        "                                320x200 screen with it at (8,8))\n"
        "       %s --render-world MAP1 --out FILE.ppm\n"
        "                              (HARNESS: paint one world-map frame at\n"
        "                                the fresh new-game cursor and write it)\n"
        "       %s --workdir DIR        (repo root holding original/ + docs/;\n"
        "                                default: current directory)\n",
        argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0,
        argv0, argv0);
}

/* Repo root override (--workdir DIR). Empty = use CWD / exe-dir probing. */
static char g_workdir[1024] = { 0 };

/* File-dependent checks skipped for lack of original game data (normal on
 * a fresh clone: original/ is gitignored local game data). Skips are loud
 * but not failures: everything checkable in-code still gates. */
static int g_selftest_skipped = 0;
static void selftest_skip(const char *what, const char *rel)
{
    fprintf(stderr, "selftest: SKIP %s (%s not found; "
            "extract the original game files under original/ or pass "
            "--workdir DIR to enable)\n", what, rel);
    g_selftest_skipped++;
}

/* Headless invariant check: phase order + state machine shape, no window.
 * HARNESS helper (not ported behavior). Ring 1 adds timer/economy checks. */
static int check(int cond, const char *msg)
{
    if (!cond) { fprintf(stderr, "selftest: %s\n", msg); return 1; }
    return 0;
}

static int selftest_ring2(void);  /* HARNESS: defined below selftest */
static int selftest_ring3(void);  /* HARNESS: defined below selftest */
static int selftest_xlat(void);   /* HARNESS: defined below selftest */
static int selftest_font(void);   /* HARNESS: defined below selftest */
static int selftest_scene(void);  /* HARNESS: defined below selftest */
static int selftest_loop_latch(void); /* HARNESS: defined below selftest */
static int selftest_loop_combat_ai(void); /* HARNESS: defined below selftest */
static int selftest_loop_combat_map(void); /* HARNESS: defined below selftest */
static int selftest_loop_combat_post(void); /* HARNESS: defined below selftest */
static int selftest_bld(void);  /* HARNESS: defined below selftest */
static int selftest_bld_dispatch(void); /* HARNESS: defined below selftest */
static int selftest_bld_dispatch_b(void); /* HARNESS: defined below selftest */
static int selftest_bld_dispatch_c(void); /* HARNESS: defined below selftest */
static int selftest_bld_dispatch_d(void); /* HARNESS: defined below selftest */
static int selftest_bld_dispatch_d2(void); /* HARNESS: defined below selftest */
static int selftest_bld_room_pushpop(void); /* HARNESS: defined below selftest */
static int selftest_bld_hospital(void); /* HARNESS: defined below selftest */
static int selftest_bld_heavy1(void); /* HARNESS: defined below selftest */
static int selftest_bld_heavy2(void); /* HARNESS: defined below selftest */
static int selftest_bld_arena(void); /* HARNESS: defined below selftest */
static int selftest_bld_ui_small(void); /* HARNESS: defined below selftest */
static int selftest_bld_outer(void); /* HARNESS: defined below selftest */
static int selftest_bld_roster_w1(void); /* HARNESS: defined below selftest */
static int selftest_bld_104e(void); /* HARNESS: defined below selftest */
static int selftest_bld_helpers(void); /* HARNESS: defined below selftest */
static int selftest_bld_runtime_m42b(void); /* HARNESS: defined below selftest */
static int selftest_text_window(void); /* HARNESS: defined below selftest */
static int selftest_bld_input(void); /* HARNESS: defined below selftest */
static int selftest_bld_link(void); /* HARNESS: defined below selftest */
static int selftest_bld_loop_runtime(void); /* HARNESS: defined below selftest */
static int selftest_bld_world(void); /* HARNESS: defined below selftest */
static int selftest_bld_world_loop(void); /* HARNESS: defined below selftest */
static int selftest_text_frame(void); /* HARNESS: defined below selftest */
static int selftest_savegame(void); /* HARNESS: defined below selftest */
static int selftest_world_compose(void); /* HARNESS: defined below selftest */
static int selftest_world_icn(void); /* HARNESS: defined below selftest */
static int selftest_world_paint(void); /* HARNESS: defined below selftest */
static int selftest_loop_restart(void); /* HARNESS: defined below selftest */
static int selftest_new_game(void); /* HARNESS: defined below selftest */
static int selftest_new_game_training(void); /* HARNESS: defined below selftest */
static int selftest_combat_spawner(void); /* HARNESS: defined below selftest */
static int selftest_battle_salvage(void); /* HARNESS: defined below selftest */
static int selftest_anm(void); /* HARNESS: defined below selftest */
static int selftest_startup_title(void); /* HARNESS: defined below selftest */
static int selftest_save_live(void);      /* HARNESS: defined below selftest */
static int selftest_audio_cues(void);     /* HARNESS: defined below selftest */
static int selftest_world_panel(void);    /* HARNESS: defined below selftest */
static int selftest_world_overlay(void);  /* HARNESS: defined below selftest */
static int selftest_world_anim(void);     /* HARNESS: defined below selftest */
static int selftest_world_traverse(void); /* HARNESS: defined below selftest */
static int selftest_mission(void); /* HARNESS: defined below selftest */
static u32 s_fnv(const u8 *d, size_t n);  /* HARNESS: defined with scene */

static int selftest(void)
{
    memset(&g, 0, sizeof g);
    g.w014A = 1;
    g.w4FBA = 2;
    if (check(g.w0152 == 0, "w0152 init")) return 1;
    render_clear(0);
    if (check(g_fb[0] == 0 && g_fb[SCREEN_N - 1] == 0, "clear")) return 1;
    /* phase gating mirrors the original: render needs w014A != 0 */
    g.max_frames = 0;   /* would-be infinite loop; just check the gate */
    if (check(g.w014A != 0, "render gate")) return 1;
    /* adapter const check (NEVER changes during gameplay) */
    if (check(g.w4FBA <= 3, "w4FBA range")) return 1;
    /* key table sanity */
    if (check(KEY_UP == 0xB8 && KEY_SPACE == 0x20 && KEY_ENTER == 0x0D,
              "key codes")) return 1;

    /* --- Ring 1: RNG roller vector (fn19FC_0BC0 from image 04 03 02) --- */
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    if (check(rng_draw() == 4, "ring1: rng draw0")) return 1;
    if (check(rng_draw() == 141, "ring1: rng draw1")) return 1;
    if (check(rng_draw() == 88, "ring1: rng draw2")) return 1;

    /* --- Ring 1: timer decrements, no wrap --- */
    g.cooldown_a = 3;
    g.timer_b_gate = 1; g.timer_b_lo = 2; g.timer_b_hi = 0;
    g.rng_mask = 0; g.econ_gate = 0; g.starmap_flag = 1;
    g.timer_c = 1; g.timer_d = 2; g.timer_e = 0; g.timer_f = 5;
    g.econ_cycle = 9; g.economy_due = false;
    g.region_event = false; g.encounter_pending = false;
    g.cursor_x = 0; g.cursor_y = 0;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    phase_timer();
    if (check(g.cooldown_a == 2, "ring1: cooldown_a")) return 1;
    if (check(g.timer_b_lo == 1 && g.timer_b_hi == 0 && g.timer_b_gate == 1,
              "ring1: timer_b chain")) return 1;
    if (check(g.timer_c == 0 && g.timer_d == 1 && g.timer_e == 0 &&
              g.timer_f == 4, "ring1: timers c-f")) return 1;
    if (check(g.econ_cycle == 8 && !g.economy_due, "ring1: no wrap")) return 1;
    if (check(!g.region_event && !g.encounter_pending, "ring1: no events")) return 1;

    /* --- Ring 1: econ_cycle wrap sets the due latch --- */
    g.econ_cycle = 0;
    phase_timer();
    if (check(g.econ_cycle == 0xFF && g.economy_due, "ring1: wrap")) return 1;

    /* --- Ring 1: timer_b borrow across lo->hi, stays nonzero --- */
    g.timer_b_gate = 1; g.timer_b_lo = 0; g.timer_b_hi = 1;
    g.econ_cycle = 9; g.region_event = false;
    phase_timer();
    if (check(g.timer_b_lo == 0xFF && g.timer_b_hi == 0 &&
              g.timer_b_gate == 0xFF, "ring1: borrow")) return 1;
    if (check(!g.region_event, "ring1: borrow, no region event")) return 1;

    /* --- Ring 1: timer_b hits zero inside the map window -> region_event --- */
    g.timer_b_gate = 1; g.timer_b_lo = 1; g.timer_b_hi = 0;
    g.cursor_x = 0x0900; g.cursor_y = 0x7000; g.region_event = false;
    g.econ_cycle = 9;
    phase_timer();
    if (check(g.timer_b_gate == 0 && g.region_event, "ring1: region event")) return 1;
    /* same countdown expiry outside the window -> no event */
    g.timer_b_gate = 1; g.timer_b_lo = 1; g.timer_b_hi = 0;
    g.cursor_x = 0; g.cursor_y = 0; g.region_event = false;
    phase_timer();
    if (check(g.timer_b_gate == 0 && !g.region_event,
              "ring1: no region event off-window")) return 1;

    /* --- Ring 1: encounter roll (draw0 from image state is 4) --- */
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    g.rng_mask = 0xFB; g.econ_gate = 1; g.starmap_flag = 0; /* 4 & 0xFB == 0 */
    g.encounter_pending = false; g.econ_cycle = 9; g.timer_b_gate = 0;
    g.cooldown_a = g.timer_c = g.timer_d = g.timer_e = g.timer_f = 0;
    phase_timer();
    if (check(g.encounter_pending, "ring1: encounter fires")) return 1;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    g.rng_mask = 0xFF; g.encounter_pending = false; /* 4 & 0xFF != 0 */
    phase_timer();
    if (check(!g.encounter_pending, "ring1: encounter masked")) return 1;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    g.rng_mask = 0xFB; g.starmap_flag = 1; g.encounter_pending = false;
    phase_timer();
    if (check(!g.encounter_pending, "ring1: encounter fog-blocked")) return 1;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    g.starmap_flag = 0; g.econ_gate = 0; g.encounter_pending = false;
    phase_timer();
    if (check(!g.encounter_pending, "ring1: encounter gate-blocked")) return 1;

    /* --- Ring 1: economy tick (+15, credit text, tickers) ---
     * wealth = 10 + (20+10+5) = 45 < threshold 50, so +15 -> 25.
     * Draws from image state are [4,141,88]: masks 255&4=4, 7&141=5
     * (multiply-by-100 path), 1&88=0 (multiply-by-price path). */
    g.credits = 10; g.holdings[0] = 20; g.holdings[1] = 10; g.holdings[2] = 5;
    g.allow_thr_lo = 0x32; g.allow_thr_hi = 0x00;
    g.ticker_shadow[0] = 12; g.ticker_shadow[1] = 9; g.ticker_shadow[2] = 110;
    g.econ_gate = 0; g.econ_cycle = 0; g.economy_due = false;
    g.cooldown_a = g.timer_c = g.timer_d = g.timer_e = g.timer_f = 0;
    g.timer_b_gate = 0; g.rng_mask = 0; g.starmap_flag = 1;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    phase_timer();   /* econ 0 -> 0xFF, due latch set (consumes one draw) */
    if (check(g.economy_due, "ring1: due latch")) return 1;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02; /* reseed for tickers */
    phase_economy();
    if (check(g.credits == 25, "ring1: +15 allowance")) return 1;
    if (check(strcmp(g.credit_text, "25        ") == 0 &&
              strlen(g.credit_text) == 10, "ring1: credit text")) return 1;
    /* 12*100/96 = 12 (truncates 12.5); 9*100/90 = 10; 110*48/110 = 48 */
    if (check(g.ticker_shadow[0] == 12 && g.ticker_shadow[1] == 10 &&
              g.ticker_shadow[2] == 48, "ring1: tickers")) return 1;
    if (check(!g.economy_due, "ring1: due cleared")) return 1;
    phase_economy(); /* no-op without the latch */
    if (check(g.credits == 25 && g.ticker_shadow[0] == 12,
              "ring1: economy idle")) return 1;

    /* --- Ring 1: threshold <= wealth skips +15 and tickers (1FDF still formats) --- */
    g.credits = 10; g.holdings[0] = 20; g.holdings[1] = 10; g.holdings[2] = 5;
    g.allow_thr_lo = 40; g.allow_thr_hi = 0;
    g.ticker_shadow[0] = 7; g.ticker_shadow[1] = 8; g.ticker_shadow[2] = 9;
    g.economy_due = true;
    phase_economy();
    if (check(g.credits == 10, "ring1: skip +15")) return 1;
    if (check(strcmp(g.credit_text, "10        ") == 0,
              "ring1: skip formats")) return 1;
    if (check(g.ticker_shadow[0] == 7 && g.ticker_shadow[1] == 8 &&
              g.ticker_shadow[2] == 9, "ring1: skip tickers")) return 1;

    /* --- Ring 1: wealth == threshold boundary (strict > required) --- */
    g.credits = 50; g.holdings[0] = 0; g.holdings[1] = 0; g.holdings[2] = 0;
    g.allow_thr_lo = 50; g.allow_thr_hi = 0;
    g.ticker_shadow[0] = 7; g.ticker_shadow[1] = 8; g.ticker_shadow[2] = 9;
    g.economy_due = true;
    phase_economy();
    if (check(g.credits == 50, "ring1: boundary no +15")) return 1;
    if (check(g.ticker_shadow[0] == 7, "ring1: boundary skip")) return 1;

    /* --- Ring 1: BakPhar clamp (live holdings > 18000 -> shadow >>= 2) --- */
    g.credits = 0; g.holdings[0] = 0; g.holdings[1] = 0; g.holdings[2] = 18001;
    g.allow_thr_lo = 0xFF; g.allow_thr_hi = 0xFF; /* 65535 > 18001 */
    g.ticker_shadow[0] = 0; g.ticker_shadow[1] = 0; g.ticker_shadow[2] = 110;
    g.econ_gate = 0;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    g.economy_due = true;
    phase_economy();
    if (check(g.credits == 15, "ring1: clamp tick +15")) return 1;
    /* i2 zero-path: 110*48/110 = 48, then 48>>2 = 12 */
    if (check(g.ticker_shadow[0] == 0 && g.ticker_shadow[1] == 0 &&
              g.ticker_shadow[2] == 12, "ring1: clamp shift")) return 1;

    /* --- Ring 1: econ_gate != 0 shuts the whole economy block off --- */
    g.credits = 10; g.holdings[0] = 20; g.holdings[1] = 10; g.holdings[2] = 5;
    g.ticker_shadow[0] = 7; g.ticker_shadow[1] = 8; g.ticker_shadow[2] = 9;
    strcpy(g.credit_text, "SENT");
    g.econ_gate = 1; g.economy_due = true;
    phase_economy();
    if (check(g.credits == 10 && g.ticker_shadow[0] == 7 &&
              strcmp(g.credit_text, "SENT") == 0,
              "ring1: gated off")) return 1;

    printf("selftest: OK (phases gated, adapter const, palette+keys sane;\n"
           "  ring1: rng vector, timer/encounter/economy/tickers green)\n");

    if (selftest_ring2() != 0) return 1;
    printf("selftest: OK (ring2: RLE decoders + tile blit green)\n");
    if (selftest_ring3() != 0) return 1;
    printf("selftest: OK (ring3: border dispatch + blitters green)\n");
    if (selftest_xlat() != 0) return 1;
    printf("selftest: OK (xlat 0163: spot + 4/4 live vectors + perturbation green)\n");
    if (selftest_combat() != 0) return 1;
    printf("selftest: OK (ring5a: combat resolution core green)\n");
    if (selftest_battle() != 0) return 1;
    printf("selftest: OK (ring5b: battle scaffold green)\n");
    if (selftest_loop_latch() != 0) return 1;
    printf("selftest: OK (ring5: combat phase latch green)\n");
    if (selftest_loop_combat_ai() != 0) return 1;
    printf("selftest: OK (ring5: L-AI-1 phase_combat AI plan/positions/credits/rout-call green)\n");
    if (selftest_loop_combat_map() != 0) return 1;
    printf("selftest: OK (ring5: L-AI-2 map/props staging + 1DF8 col/row_off + formation mapping green)\n");
    if (selftest_loop_combat_post() != 0) return 1;
    printf("selftest: OK (ring5: L-AI-3a post-combat loot/D335/heal/party-wipe/traitor/story_out green)\n");
    if (selftest_font() != 0) return 1;
    printf("selftest: OK (phaseB: 03F5 font dispatch/blitters/expansion green)\n");
    if (selftest_bld() != 0) return 1;
    printf("selftest: OK (ring4a: BLD interpreter core green)\n");
    if (selftest_bld_dispatch() != 0) return 1;
    printf("selftest: OK (phaseB: BLD F5 dispatch slice A + post-FF 0x0E bridge green)\n");
    if (selftest_bld_dispatch_b() != 0) return 1;
    printf("selftest: OK (phaseB: BLD F5 dispatch slice B 02/04/0A/24/26 + print/draw events green)\n");
    if (selftest_bld_dispatch_c() != 0) return 1;
    printf("selftest: OK (phaseB: BLD F5 dispatch slice C 03/0F/12/13/14/15/17/1B/27/28/2A/2B/2C/2E + UI requests green)\n");
    if (selftest_bld_dispatch_d() != 0) return 1;
    printf("selftest: OK (phaseB: BLD F5 dispatch slice D1 05/06/09/0B/0D shop+training+slot picker green)\n");
    if (selftest_bld_dispatch_d2() != 0) return 1;
    printf("selftest: OK (phaseB: BLD F5 dispatch slice D2 07/08 stock trading + 20 armour repair green)\n");
    if (selftest_bld_room_pushpop() != 0) return 1;
    printf("selftest: OK (phaseB: BLD F5 room push/pop 21/22 story+unit swap + party menu green)\n");
    if (selftest_bld_hospital() != 0) return 1;
    printf("selftest: OK (phaseB: BLD F5 hospital 18 fee tiers + 1431:000A heal/dice/cooldown green)\n");
    if (selftest_bld_heavy1() != 0) return 1;
    printf("selftest: OK (phaseB: BLD F5 heavy 01 enter-building + 29 equip/HP clamp + 0FDC:1B41 restore green)\n");
    if (selftest_bld_heavy2() != 0) return 1;
    printf("selftest: OK (phaseB: BLD F5 heavy2 0C building talk + 1E/2D UI delegation green)\n");
    if (selftest_bld_arena() != 0) return 1;
    printf("selftest: OK (phaseB: BLD F5 arena 23 prefix + D32F split + story matrix + UI delegation green)\n");
    if (selftest_bld_ui_small() != 0) return 1;
    printf("selftest: OK (phaseB: BLD UI small slice menu17 selection sync + 1441 ledger + 2DA8 state + 0CDE editor green)\n");
    if (selftest_text_window() != 0) return 1;
    printf("selftest: OK (phaseB: text window 03F5/07CB + BLD render bridge + BARRACKS yields green)\n");
    if (selftest_bld_input() != 0) return 1;
    printf("selftest: OK (phaseB: BLD interactive menu/yesno/wait input bridge green)\n");
    if (selftest_bld_link() != 0) return 1;
    printf("selftest: OK (phaseB: BLD shared-RNG link + F2/FB wait/key semantics green)\n");
    if (selftest_bld_loop_runtime() != 0) return 1;
    printf("selftest: OK (phaseB: BLD loop runtime F2 bounded PRINT + menu17 rows + real replay coverage green)\n");
    if (selftest_bld_world() != 0) return 1;
    printf("selftest: OK (phaseB: BLD world entry F3b MTP parser + 26-name table + building trigger + slot loader + TRAINING run green)\n");
    if (selftest_bld_world_loop() != 0) return 1;
    printf("selftest: OK (phaseB: BLD world->loop F4 session + key dispatch + building prompt/entry + restore green)\n");
    if (selftest_text_frame() != 0) return 1;
    printf("selftest: OK (phaseB: 9-patch frames 0004/01E7 + BTBORDER cells + BARRACKS FA bridge green)\n");
    if (selftest_scene() != 0) return 1;
    printf("selftest: OK (phaseB: scene nibbles/DAC/staticity/perturb green)\n");
    if (selftest_savegame() != 0) return 1;
    printf("selftest: OK (phaseC: C6a save container parse/write + anchors + GAME1..6 round-trip green)\n");
    if (selftest_bld_outer() != 0) return 1;
    printf("selftest: OK (phaseB: BLD outer 0FDC:0008 cleanup windows/UI + slot14 D342/135D:0004 state green)\n");
    if (selftest_bld_roster_w1() != 0) return 1;
    printf("selftest: OK (phaseB: BLD roster W1 storage 16/8/24 vs active 8/4/4 split green)\n");
    if (selftest_bld_104e() != 0) return 1;
    printf("selftest: OK (phaseB: BLD 11B8:104E party generation prefix+RNG green, tail delegated)\n");
    if (selftest_bld_helpers() != 0) return 1;
    printf("selftest: OK (phaseB: M4.2a BLD helper bodies 137F/1441/152F/1762/1467/0CDE/135D/183B/0C green)\n");
    if (selftest_bld_runtime_m42b() != 0) return 1;
    printf("selftest: OK (phaseB: M4.2b BLD strict dispatch pause + 458C recorder/32AC phase + E4/19BF sound hooks green)\n");
    if (selftest_world_compose() != 0) return 1;
    printf("selftest: OK (phaseB: world W0 64K map window + W1 18EF composer/commit/chunky green)\n");
    if (selftest_world_icn() != 0) return 1;
    printf("selftest: OK (phaseB: world W1a ICN load 063B/049D + 0260 nibble->4-plane expander green)\n");
    if (selftest_world_paint() != 0) return 1;
    printf("selftest: OK (phaseB: world M2.1 block grids 104E/0BFB/1886 + M2.2 MAP1 paint green)\n");
    if (selftest_loop_restart() != 0) return 1;
    printf("selftest: OK (ring5: L-AI-3b1 death prompt gate + 0800:4DC7 restart vector/8 RNG draws green)\n");
    if (selftest_combat_spawner() != 0) return 1;
    printf("selftest: OK (ring5: C1a enemy spawner 0DAB:0D3D stages + placement green)\n");
    if (selftest_battle_salvage() != 0) return 1;
    printf("selftest: OK (ring5: L-AI-3b2 04F9 salvage grant + 094B weapons flag/swap subset green)\n");
    if (selftest_new_game() != 0) return 1;
    printf("selftest: OK (phaseC: slice 1A exact new-game startup on MAP1 + dither/2DA8/051B runtime green)\n");
    if (selftest_new_game_training() != 0) return 1;
    printf("selftest: OK (phaseC: slice 1B Training quiz 1467:08A8 + TRAINING opening through F5 01 user path green)\n");
    if (selftest_anm() != 0) return 1;
    printf("selftest: OK (phaseC: M1.1 ANM 207F:23EC decoder + 48B7/1AFD timing/player + O15 placement green)\n");
    if (selftest_startup_title() != 0) return 1;
    printf("selftest: OK (phaseC: M1.2/M1.3 title presentation + first-time/load prompts + load menu green)\n");
    if (selftest_save_live() != 0) return 1;
    printf("selftest: OK (phaseC: M1.4 live GAME1-6 save load + state mapping + capture/write subset green)\n");
    if (selftest_audio_cues() != 0) return 1;
    printf("selftest: OK (phaseC: M6.2a cue table walker + tone projection + E4 audio hook green)\n");
    if (selftest_world_panel() != 0) return 1;
    printf("selftest: OK (phaseC: M2.3a world left EGA panel 4CAC/4AA6/4BC1/1FDF + O15 window4 green)\n");
    if (selftest_world_overlay() != 0) return 1;
    printf("selftest: OK (phaseC: M2.3b MECHSHAP 376 sprites + 0377 blit + 051B/2A93 world overlay green)\n");
    if (selftest_world_anim() != 0) return 1;
    printf("selftest: OK (phaseC: M2.3c 1732 facing streams + 240B tile anim + 24C2 NPC wander green)\n");
    if (selftest_world_traverse() != 0) return 1;
    printf("selftest: OK (phaseC: M2.4 world traversal passability/deep-water/formation/scroll green)\n");
    if (selftest_mission() != 0) return 1;
    printf("selftest: OK (phaseC: M4.1 0FDC:0629 mission engine args 0-9 + 0D49 spawn + 134B + TRAINING routing green)\n");
    if (g_selftest_skipped)
        printf("selftest: NOTE %d file-dependent check(s) skipped "
               "(original game data absent; in-code vectors all green)\n",
               g_selftest_skipped);
    return 0;
}

/* --- Ring 5 loop latch (V6): HARNESS (not ported behavior) ---
 * Stage story+orders, set g.encounter_pending, call phase_combat, assert
 * the latch clears and the run is deterministic. Story slot 0 -> unit 0
 * (party), slot 4 -> unit 12 (enemy mech; v3 verified mapping, story
 * 4-7 -> combat 12-15); both FIRE rec 0x10 at each other. Target slots
 * 0/12 are both mech-class -> Path B both sides; TN fields zeroed ->
 * TN 5 both sides. No FLEE orders -> VICTORY wrap-up restores armor from
 * max (pins the victory path behind the latch). Perturbation twin:
 * all-HOLD orders consume no draws and leave armor pristine (pins that
 * the phase ran the staged battle, not a script). */
static int selftest_loop_latch(void)
{
    static u8 story[8 * BATTLE_STORY_STRIDE];
    BattleOrder orders[BATTLE_UNITS];
    const BattleState *last;
    u8 rng_end[3];
    u8 arm0_end[BATTLE_LOCS], arm12_end[BATTLE_LOCS];
    int i, rounds_end;
    /* Latch clear: phase_combat is a no-op (rounds 0, no draws). */
    g.encounter_pending = false;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    phase_combat();
    if (check(loop_combat_rounds() == 0, "v6: clear latch no-op")) return 1;
    if (check(g.rng_s0 == 8 && g.rng_s1 == 198 && g.rng_s2 == 28,
              "v6: clear latch no draws")) return 1;
    /* Stage story: slots 0 (party) + 4 (enemy mech -> unit 12) occupied,
     * armor/max 200 (enough to avoid internal-structure crit kills across
     * the 64-round harness cap now that the 0FAE:11AB crit handler is
     * modeled), structure 100, tonnage 20. */
    memset(story, 0, sizeof story);
    story[0] = 'W';
    story[4 * BATTLE_STORY_STRIDE] = 'L';
    memset(story + 0x11, 200, BATTLE_LOCS);
    memset(story + 0x56, 200, BATTLE_LOCS);
    memset(story + 0x1C, 100, BATTLE_STRUCT);
    story[0x10] = 20;
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x11, 200,
           BATTLE_LOCS);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x56, 200,
           BATTLE_LOCS);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x1C, 100,
           BATTLE_STRUCT);
    story[4 * BATTLE_STORY_STRIDE + 0x10] = 20;
    loop_stage_combat_story(story, BATTLE_STORY_STRIDE);
    /* Stage orders: cross-fire, everything else HOLD. */
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    orders[0].kind = ORDER_FIRE;
    orders[0].weapon_stats_idx = 0x10;
    orders[0].target = 12;
    orders[0].range = 10;
    orders[12].kind = ORDER_FIRE;
    orders[12].weapon_stats_idx = 0x10;
    orders[12].target = 0;
    orders[12].range = 10;
    loop_stage_combat_orders(orders);
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.encounter_pending = true;
    phase_combat();
    if (check(!g.encounter_pending, "v6: latch cleared")) return 1;
    if (check(loop_combat_rounds() > 0, "v6: rounds ran")) return 1;
    if (check(g.rng_s0 != 8 || g.rng_s1 != 198 || g.rng_s2 != 28,
              "v6: draws consumed")) return 1;
    last = loop_combat_last();
    if (check(!last->fled, "v6: victory path")) return 1;
    if (check(last->units[0].alive && last->units[12].alive,
              "v6: no kills")) return 1;
    /* A7 wrap-up: this synthetic battle has no killed enemies (no 393C
     * wreck markers), so the armor pool is 0 and battle damage stays in
     * place (the old scaffold max-restore is retired). */
    if (check(memcmp(last->units[0].armor, last->units[0].maxarmor,
                     BATTLE_LOCS) != 0, "v6: no-wreck armor kept")) return 1;
    rounds_end = loop_combat_rounds();
    rng_end[0] = g.rng_s0; rng_end[1] = g.rng_s1; rng_end[2] = g.rng_s2;
    memcpy(arm0_end, last->units[0].armor, BATTLE_LOCS);
    memcpy(arm12_end, last->units[12].armor, BATTLE_LOCS);
    /* Determinism twin: identical staging -> identical end state. */
    loop_stage_combat_story(story, BATTLE_STORY_STRIDE);
    loop_stage_combat_orders(orders);
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.encounter_pending = true;
    phase_combat();
    if (check(!g.encounter_pending, "v6: relatch cleared")) return 1;
    if (check(loop_combat_rounds() == rounds_end, "v6: same rounds"))
        return 1;
    if (check(g.rng_s0 == rng_end[0] && g.rng_s1 == rng_end[1] &&
              g.rng_s2 == rng_end[2], "v6: same draws")) return 1;
    last = loop_combat_last();
    if (check(memcmp(last->units[0].armor, arm0_end, BATTLE_LOCS) == 0 &&
              memcmp(last->units[12].armor, arm12_end, BATTLE_LOCS) == 0,
              "v6: same armor")) return 1;
    /* Perturbation twin: all-HOLD orders consume no draws. */
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    loop_stage_combat_orders(orders);
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.encounter_pending = true;
    phase_combat();
    if (check(!g.encounter_pending, "v6: hold latch cleared")) return 1;
    if (check(g.rng_s0 == 8 && g.rng_s1 == 198 && g.rng_s2 == 28,
              "v6: hold no draws")) return 1;
    last = loop_combat_last();
    if (check(memcmp(last->units[0].armor, last->units[0].maxarmor,
                     BATTLE_LOCS) == 0, "v6: hold pristine")) return 1;
    loop_stage_combat_story(NULL, 0);
    loop_stage_combat_orders(NULL);
    return 0;
}

/* --- L-AI-1: phase_combat optional AI plan (HARNESS round driver) ---
 * Covers the loop-owned plan switch, explicit/formation positions, D370
 * credit sync through wrap-up scrap, deterministic RNG writeback and the
 * scripted fallback. The AI round body itself is battle.c's verified
 * executor; this group only pins the loop wiring. Audit probe values from
 * the 2026-12-19 audit (1 round/7 shots/f88978, seed 9 2 rounds/9 shots/
 * fafa06) did not reproduce with this staging; the derived deterministic
 * values are pinned below and reported instead (never fitted). Rout
 * termination is covered at battle level (v31); the loop branch is
 * unreachable without the enemy-infantry spawner (C1 OPEN). */
static int selftest_loop_combat_ai(void)
{
    static u8 story[8 * BATTLE_STORY_STRIDE];
    static u8 records[BATTLE_INFANTRY_RECORDS][BATTLE_INFANTRY_STRIDE];
    LoopCombatPos party[4], enemy[4];
    BattleOrder orders[BATTLE_UNITS];
    const BattleState *last;
    u8 rng_a[3];
    int rounds_a, shots_a, i;
    u32 credits_a;

    /* (A) Default plan is SCRIPTED; positions are an AI-mode input only and
     * the scripted all-HOLD run keeps its legacy cap/no-draw behavior. */
    if (check(loop_combat_plan() == LOOP_COMBAT_PLAN_SCRIPTED,
              "v41: default plan SCRIPTED")) return 1;
    memset(story, 0, sizeof story);
    story[0] = 'W';
    story[4 * BATTLE_STORY_STRIDE] = 'L';
    memset(story + 0x11, 200, BATTLE_LOCS);
    memset(story + 0x56, 200, BATTLE_LOCS);
    memset(story + 0x1C, 100, BATTLE_STRUCT);
    story[0x10] = 20;
    story[0x31] = 4;   /* walk MP */
    story[0x24] = 0x07; story[0x25] = 0x07; /* legs ok, no kick bit */
    story[0x26] = 0x07; story[0x27] = 0x07;
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x11, 200,
           BATTLE_LOCS);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x56, 200,
           BATTLE_LOCS);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x1C, 100,
           BATTLE_STRUCT);
    story[4 * BATTLE_STORY_STRIDE + 0x10] = 20;
    story[4 * BATTLE_STORY_STRIDE + 0x31] = 4;
    story[4 * BATTLE_STORY_STRIDE + 0x24] = 0x07;
    story[4 * BATTLE_STORY_STRIDE + 0x25] = 0x07;
    story[4 * BATTLE_STORY_STRIDE + 0x26] = 0x07;
    story[4 * BATTLE_STORY_STRIDE + 0x27] = 0x07;
    loop_stage_combat_story(story, BATTLE_STORY_STRIDE);
    for (i = 0; i < 4; i++) {
        party[i].x = party[i].y = 0;
        enemy[i].x = enemy[i].y = 0;
    }
    party[0].x = 0x0215; party[0].y = 0xC035;
    enemy[0].x = 0x0215; enemy[0].y = 0xC03B;
    loop_stage_combat_positions(party, enemy);
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    loop_stage_combat_orders(orders);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.encounter_pending = true;
    phase_combat();
    if (check(loop_combat_plan() == LOOP_COMBAT_PLAN_SCRIPTED,
              "v41: scripted plan kept")) return 1;
    if (check(loop_combat_rounds() == 64, "v41: scripted cap")) return 1;
    if (check(g.rng_s0 == 8 && g.rng_s1 == 198 && g.rng_s2 == 28,
              "v41: scripted no draws")) return 1;
    last = loop_combat_last();
    if (check(loop_combat_start()->units[0].x == 0 &&
              loop_combat_start()->units[0].y == 0,
              "v41: scripted ignores positions")) return 1;
    if (check(g.credits == 500 && last->credits == 500,
              "v41: scripted credit sync no-op")) return 1;

    /* (B) AI plan, explicit positions, weak enemy (armor/structure 1) vs
     * strong party; record 1 with Tech 5 is the wrap-up holder so the A7
     * scrap adds to b->credits and must flow back to g.credits. */
    memset(records, 0, sizeof records);
    records[1][0] = 0;    /* occupied */
    records[1][9] = 5;    /* Tech -> wrap-up holder 1 */
    loop_stage_combat_records(records);
    story[0x33] = 0x18;   /* one crit weapon (-> stats idx 0x17) */
    story[0x27] = 0xFF;   /* never depletes */
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x11, 1, BATTLE_LOCS);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x56, 1, BATTLE_LOCS);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x1C, 1, BATTLE_STRUCT);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x61, 1, BATTLE_STRUCT);
    story[(size_t)4 * BATTLE_STORY_STRIDE + 0x33] = 0x18;
    story[(size_t)4 * BATTLE_STORY_STRIDE + 0x27] = 0xFF;
    loop_stage_combat_story(story, BATTLE_STORY_STRIDE);
    loop_set_combat_plan(LOOP_COMBAT_PLAN_AI);
    loop_stage_combat_orders(NULL);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.encounter_pending = true;
    phase_combat();
    if (check(!g.encounter_pending, "v41: AI latch cleared")) return 1;
    last = loop_combat_last();
    if (check(loop_combat_start()->units[0].x == 0x0215 &&
              loop_combat_start()->units[0].y == 0xC035 &&
              loop_combat_start()->units[12].x == 0x0215 &&
              loop_combat_start()->units[12].y == 0xC03B,
              "v41: staged positions applied")) return 1;
    if (check(loop_combat_rounds() > 0 && loop_combat_rounds() < 64,
              "v41: AI ends by sides")) return 1;
    if (check(loop_combat_shots() > 0, "v41: AI fired")) return 1;
    if (check(!last->units[12].alive, "v41: AI enemy wiped")) return 1;
    if (check(g.rng_s0 != 8 || g.rng_s1 != 198 || g.rng_s2 != 28,
              "v41: AI RNG written back")) return 1;
    if (check(g.credits > 500 && g.credits == last->credits,
              "v41: AI scrap to g.credits")) return 1;
    /* Derived deterministic pins for this staging (see the group comment):
     * seed 08 C6 1C -> 6 rounds / 6 shots / RNG 472F07 / credits 694. */
    if (check(loop_combat_rounds() == 6 && loop_combat_shots() == 6,
              "v41: AI derived rounds/shots")) return 1;
    if (check(g.rng_s0 == 0x47 && g.rng_s1 == 0x2F && g.rng_s2 == 0x07,
              "v41: AI derived RNG")) return 1;
    if (check(g.credits == 694, "v41: AI derived credits")) return 1;
    rounds_a = loop_combat_rounds();
    shots_a = loop_combat_shots();
    credits_a = g.credits;
    rng_a[0] = g.rng_s0; rng_a[1] = g.rng_s1; rng_a[2] = g.rng_s2;

    /* (C) Twin: identical staging -> identical rounds/shots/RNG/credits. */
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.encounter_pending = true;
    phase_combat();
    if (check(loop_combat_rounds() == rounds_a && loop_combat_shots() == shots_a &&
              g.rng_s0 == rng_a[0] && g.rng_s1 == rng_a[1] &&
              g.rng_s2 == rng_a[2] && g.credits == credits_a,
              "v41: AI twin deterministic")) return 1;

    /* (D) Different seed -> different stream (derived: 5 rounds / 5 shots /
     * RNG D7E421 / credits 641 for seed 09 C6 1C). */
    g.credits = 500;
    g.rng_s0 = 9; g.rng_s1 = 198; g.rng_s2 = 28;
    g.encounter_pending = true;
    phase_combat();
    if (check(loop_combat_rounds() == 5 && loop_combat_shots() == 5,
              "v41: seed9 derived rounds/shots")) return 1;
    if (check(g.rng_s0 == 0xD7 && g.rng_s1 == 0xE4 && g.rng_s2 == 0x21,
              "v41: seed9 derived RNG")) return 1;
    if (check(g.credits == 641, "v41: seed9 derived credits")) return 1;

    /* (E) Formation defaults: no explicit positions -> verified 183B:000A
     * mapping: story slots 0..3 use DS:3A26/3A2A around g.cursor
     * (party slot0 = cursor+(0,-2)); enemy slots 12..15 are spawner-driven
     * (C1 OPEN) and default to the cursor (HARNESS). */
    loop_stage_combat_positions(NULL, NULL);
    g.cursor_x = 0x0215;
    g.cursor_y = 0xC035;
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.encounter_pending = true;
    phase_combat();
    if (check(loop_combat_start()->units[0].x == 0x0215 &&
              loop_combat_start()->units[0].y == 0xC033,
              "v41: formation story0 cursor+(0,-2)")) return 1;
    if (check(loop_combat_start()->units[12].x == 0x0215 &&
              loop_combat_start()->units[12].y == 0xC035,
              "v41: formation enemy harness cursor")) return 1;

    /* (F) AI round cap with a durable enemy (both sides survive). */
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x11, 200, BATTLE_LOCS);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x56, 200, BATTLE_LOCS);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x1C, 100, BATTLE_STRUCT);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x61, 100, BATTLE_STRUCT);
    loop_stage_combat_story(story, BATTLE_STORY_STRIDE);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.encounter_pending = true;
    phase_combat();
    if (check(loop_combat_rounds() == 64, "v41: AI cap")) return 1;

    /* Back to the default scripted plan and unstaged inputs. */
    loop_set_combat_plan(LOOP_COMBAT_PLAN_SCRIPTED);
    loop_stage_combat_positions(NULL, NULL);
    loop_stage_combat_records(NULL);
    loop_stage_combat_story(NULL, 0);
    g.cursor_x = 0;
    g.cursor_y = 0;
    g.credits = 0;
    return 0;
}

/* --- L-AI-2 map/props staging + 1DF8 col/row_off + formation mapping ---
 * HARNESS (not ported behavior): the original 183B:000A(0) runs on the live
 * [1DE9] world-renderer map segment; C stages a host-provided segment image
 * through loop_stage_combat_map. Verified facts (docs/combat-system.md
 * §20.3b/§20.3c): 207F:1DF8 writes [09EF]=xt, [09F1]=yt*0x18,
 * [09ED]=xt+yt*0x18; the 4-entry DS:3A26/3A2A formation table applies to
 * story slots 0..3 (combat slots 0..3), the 8-entry DS:3A16/3A1E table to
 * C614 records 0..7 (slots 4..11), and enemy slots 12..15 come from the
 * 0DAB:0D3D spawner (C1 OPEN). */
static int selftest_loop_combat_map(void)
{
    static u8 story[8 * BATTLE_STORY_STRIDE];
    static u8 records[BATTLE_INFANTRY_RECORDS][BATTLE_INFANTRY_STRIDE];
    static LoopCombatMap map;
    static u8 raw[0x1000];
    LoopCombatPos party[4], enemy[4];
    BattleState b;
    const BattleState *start, *last;
    u8 rng_a[3];
    int i, rounds_a, shots_a;
    u32 credits_a;
    size_t len;

    /* (A) 207F:1DF8 writes all three words: [09EF]=xt, [09F1]=yt*0x18,
     * [09ED]=xt+yt*0x18 (verified UNBTECH_207F.c:2631-2643). GAME5 cursor
     * 0x0215/0xC035 -> xt=4 yt=4; 0x1A/0x0C -> xt=7 yt=8. */
    battle_init(&b);
    if (check(b.map.raw_len == 0 && b.map.len == BATTLE_MAP_MAX &&
              b.map.gate == 1 && b.map.base == 0 && b.map.col == 0 &&
              b.map.row_off == 0,
              "v42: battle_init open map default")) return 1;
    b.cursor_x = 0x0215;
    b.cursor_y = 0xC035;
    battle_map_update_base(&b);
    if (check(b.map.base == 0x64 && b.map.col == 4 && b.map.row_off == 0x60,
              "v42: 1DF8 GAME5 cursor base/col/row_off")) return 1;
    b.cursor_x = 0x001A;
    b.cursor_y = 0x000C;
    battle_map_update_base(&b);
    if (check(b.map.base == 0xC7 && b.map.col == 7 && b.map.row_off == 0xC0,
              "v42: 1DF8 0x1A/0x0C base/col/row_off")) return 1;

    /* Common L-AI-1-shaped staging: strong party mech story slot 0, weak
     * enemy slot 4, Tech-5 record holder, explicit positions. */
    memset(story, 0, sizeof story);
    story[0] = 'W';
    story[4 * BATTLE_STORY_STRIDE] = 'L';
    memset(story + 0x11, 200, BATTLE_LOCS);
    memset(story + 0x56, 200, BATTLE_LOCS);
    memset(story + 0x1C, 100, BATTLE_STRUCT);
    story[0x10] = 20;
    story[0x31] = 4;
    story[0x24] = 0x07; story[0x25] = 0x07;
    story[0x26] = 0x07; story[0x27] = 0x07;
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x11, 1, BATTLE_LOCS);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x56, 1, BATTLE_LOCS);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x1C, 1, BATTLE_STRUCT);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x61, 1, BATTLE_STRUCT);
    story[4 * BATTLE_STORY_STRIDE + 0x10] = 20;
    story[4 * BATTLE_STORY_STRIDE + 0x31] = 4;
    story[4 * BATTLE_STORY_STRIDE + 0x24] = 0x07;
    story[4 * BATTLE_STORY_STRIDE + 0x25] = 0x07;
    story[4 * BATTLE_STORY_STRIDE + 0x26] = 0x07;
    story[4 * BATTLE_STORY_STRIDE + 0x27] = 0x07;
    story[0x33] = 0x18; /* one crit weapon (-> stats idx 0x17) */
    story[0x27] = 0xFF; /* never depletes */
    story[4 * BATTLE_STORY_STRIDE + 0x33] = 0x18;
    story[4 * BATTLE_STORY_STRIDE + 0x27] = 0xFF;
    loop_stage_combat_story(story, BATTLE_STORY_STRIDE);
    memset(records, 0, sizeof records);
    records[1][0] = 0; /* occupied */
    records[1][9] = 5; /* Tech -> wrap-up holder 1 */
    loop_stage_combat_records(records);
    for (i = 0; i < 4; i++) {
        party[i].x = party[i].y = 0;
        enemy[i].x = enemy[i].y = 0;
    }
    party[0].x = 0x0215; party[0].y = 0xC035;
    enemy[0].x = 0x0215; enemy[0].y = 0xC03B;
    loop_stage_combat_positions(party, enemy);
    loop_set_combat_plan(LOOP_COMBAT_PLAN_AI);

    /* (B) Unstaged control: open map default and the cursor copied from the
     * game state; the L-AI-1 explicit-position pins must not move. */
    loop_stage_combat_map(NULL);
    g.cursor_x = 0x0215;
    g.cursor_y = 0xC035;
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.encounter_pending = true;
    phase_combat();
    start = loop_combat_start();
    if (check(start->cursor_x == 0x0215 && start->cursor_y == 0xC035,
              "v42: cursor copied from game state")) return 1;
    if (check(start->map.raw_len == 0 && start->map.len == BATTLE_MAP_MAX &&
              start->map.gate == 1 && start->map.base == 0,
              "v42: unstaged open-map default")) return 1;
    {
        int allzero = 1;
        for (i = 0; i < BATTLE_MAP_MAX; i++)
            if (start->map.props[i]) { allzero = 0; break; }
        if (check(allzero, "v42: unstaged props zero")) return 1;
    }
    if (check(loop_combat_rounds() == 6 && loop_combat_shots() == 6 &&
              g.rng_s0 == 0x47 && g.rng_s1 == 0x2F && g.rng_s2 == 0x07 &&
              g.credits == 694,
              "v42: unstaged pins match L-AI-1")) return 1;

    /* (C) Staged synthetic [1DE9] segment (0x3000): the 1314-safe grid makes
     * the whole 24x24 window blocked (0x424 codes 0, 0x664 -> direct copy
     * 0x80, tile template 0x7F) with gate 0x55. */
    memset(&map, 0, sizeof map);
    map.segment_len = BATTLE_MAP_RAW_MAX;
    map.window_len = 0; /* -> 0x800 (live window length) */
    map.gate = 0x55;     /* live replay value; provenance OPEN */
    memset(map.segment + 0x424, 0x00, 0x100);
    memset(map.segment + 0x664, 0x80, 0x100);
    memset(map.segment + 0x0C1D, 0x7F, 0x40);
    loop_stage_combat_map(&map);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.encounter_pending = true;
    phase_combat();
    start = loop_combat_start();
    if (check(start->map.raw_len == BATTLE_MAP_RAW_MAX &&
              memcmp(start->map.raw, map.segment, BATTLE_MAP_RAW_MAX) == 0,
              "v42: staged segment copied")) return 1;
    if (check(start->map.len == BATTLE_MAP_MAX && start->map.gate == 0x55,
              "v42: staged len/gate")) return 1;
    if (check(memcmp(start->map.props, map.segment + 0x7AD,
                     BATTLE_MAP_MAX) == 0,
              "v42: staged props window")) return 1;
    if (check(start->map.base == 0, "v42: base left for 1DF8")) return 1;
    last = loop_combat_last();
    if (check(last->map.props[0] == 0x7F && last->map.props[0x23F] == 0x7F &&
              memcmp(last->map.props, last->map.raw + 0x7AD,
                     BATTLE_MAP_MAX) == 0,
              "v42: 1314 rebuilt staged window")) return 1;
    if (check(last->map.base == (u16)(last->map.col + last->map.row_off) &&
              last->map.col >= 2 && last->map.col <= 9 &&
              last->map.row_off >= 0x30 && last->map.row_off <= 0xD8 &&
              (last->map.row_off % 0x18) == 0,
              "v42: 1DF8 fields consistent after staged run")) return 1;
    rounds_a = loop_combat_rounds();
    shots_a = loop_combat_shots();
    credits_a = g.credits;
    rng_a[0] = g.rng_s0; rng_a[1] = g.rng_s1; rng_a[2] = g.rng_s2;
    /* Map consulted: blocked terrain must differ from the open-map pins. */
    if (check(rounds_a != 6 || shots_a != 6,
              "v42: blocked map changes AI result")) return 1;
    /* Derived deterministic pins for the blocked staging: the AI runs to
     * the harness round cap with no shots, no RNG draws and no scrap. */
    if (check(rounds_a == 64 && shots_a == 0 &&
              rng_a[0] == 0x08 && rng_a[1] == 0xC6 && rng_a[2] == 0x1C &&
              credits_a == 500,
              "v42: blocked derived pins")) return 1;

    /* Twin: identical staging -> identical result. */
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.encounter_pending = true;
    phase_combat();
    if (check(loop_combat_rounds() == rounds_a &&
              loop_combat_shots() == shots_a &&
              g.rng_s0 == rng_a[0] && g.rng_s1 == rng_a[1] &&
              g.rng_s2 == rng_a[2] && g.credits == credits_a,
              "v42: staged map twin deterministic")) return 1;

    /* (D) Formation mapping correction (183B:000A): story slots 0..3 use the
     * 4-entry 3A26/3A2A table; C614 records 0..7 with +0xC >= 8 use the
     * 8-entry 3A16/3A1E table -> slots 4..11; enemy 12..15 are spawner
     * (C1 OPEN) and default to the cursor (HARNESS). */
    loop_stage_combat_positions(NULL, NULL);
    loop_stage_combat_map(NULL);
    story[1 * BATTLE_STORY_STRIDE] = 'W';
    story[2 * BATTLE_STORY_STRIDE] = 'W';
    story[3 * BATTLE_STORY_STRIDE] = 'W';
    loop_stage_combat_story(story, BATTLE_STORY_STRIDE);
    memset(records, 0xFF, sizeof records);
    records[2][0] = 0;    /* C614 record 2 occupied */
    records[2][0x0C] = 8; /* [C620] >= 8 */
    records[5][0] = 0;    /* C614 record 5 occupied */
    records[5][0x0C] = 9;
    loop_stage_combat_records(records);
    g.cursor_x = 0x0215;
    g.cursor_y = 0xC035;
    g.encounter_pending = true;
    phase_combat();
    start = loop_combat_start();
    if (check(start->units[0].x == 0x0215 && start->units[0].y == 0xC033,
              "v42: formation story0 3A26[0]")) return 1;
    if (check(start->units[1].x == 0x0215 && start->units[1].y == 0xC039,
              "v42: formation story1 3A26[1]")) return 1;
    if (check(start->units[2].x == 0x0218 && start->units[2].y == 0xC036,
              "v42: formation story2 3A26[2]")) return 1;
    if (check(start->units[3].x == 0x0212 && start->units[3].y == 0xC036,
              "v42: formation story3 3A26[3]")) return 1;
    if (check(start->units[6].x == 0x0215 && start->units[6].y == 0xC035,
              "v42: formation record2 3A16[0] -> slot6")) return 1;
    if (check(start->units[9].x == 0x0215 && start->units[9].y == 0xC034,
              "v42: formation record5 3A16[1] -> slot9")) return 1;
    if (check(start->units[12].x == 0x0215 && start->units[12].y == 0xC035,
              "v42: formation enemy harness cursor")) return 1;

    /* (E) Save-backed GAME5 staging through savegame_parse: cursor
     * 0x0215/0xC035, credits 57, story0 'C' (0x43), unit0[0] 0.
     * original/ is gitignored local data: skip loudly when absent. */
    loop_stage_combat_positions(NULL, NULL);
    loop_stage_combat_records(NULL);
    if (!world_read_file("original/saves/GAME5", raw, sizeof raw, &len)) {
        selftest_skip("L-AI-2 GAME5 staging", "original/saves/GAME5");
    } else {
        SaveGame sg;
        const u8 *p;
        u32 w;
        if (check(len == SAVEGAME_TOTAL && savegame_parse(raw, len, &sg),
                  "v42: GAME5 parses")) return 1;
        if (check(sg.cursor_x == 0x0215 && sg.cursor_y == 0xC035,
                  "v42: GAME5 cursor 0x0215/0xC035")) return 1;
        if (check(savegame_credits(&sg, &w) && w == 57u,
                  "v42: GAME5 credits 57")) return 1;
        p = savegame_story_slot(&sg, 0);
        if (check(p && p[0] == 0x43, "v42: GAME5 story0 0x43")) return 1;
        p = savegame_unit_record(&sg, 0);
        if (check(p && p[0] == 0, "v42: GAME5 unit0[0] 0")) return 1;
        loop_stage_combat_story(savegame_story_slot(&sg, 0),
                                SAVEGAME_STORY_STRIDE);
        loop_set_combat_plan(LOOP_COMBAT_PLAN_SCRIPTED);
        loop_stage_combat_orders(NULL);
        g.cursor_x = sg.cursor_x;
        g.cursor_y = sg.cursor_y;
        g.credits = 57;
        g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
        g.encounter_pending = true;
        phase_combat();
        start = loop_combat_start();
        if (check(start->cursor_x == 0x0215 && start->cursor_y == 0xC035,
                  "v42: GAME5 cursor staged")) return 1;
        if (check(start->units[0].story_byte0 == 0x43,
                  "v42: GAME5 story0 mapped to unit0")) return 1;
    }

    /* Cleanup: unstaged staging, default plan, zeroed globals. */
    loop_set_combat_plan(LOOP_COMBAT_PLAN_SCRIPTED);
    loop_stage_combat_map(NULL);
    loop_stage_combat_positions(NULL, NULL);
    loop_stage_combat_records(NULL);
    loop_stage_combat_story(NULL, 0);
    loop_stage_combat_orders(NULL);
    g.cursor_x = 0;
    g.cursor_y = 0;
    g.credits = 0;
    return 0;
}

/* --- L-AI-3a: post-combat state subset (183B:1251 tail, 0CA1 traitor,
 * [014A]==0 party wipe) ---
 * HARNESS (not ported behavior) staging mirrors runtime arrays the C subset
 * does not produce: 393C/3954 kill markers, C1-spawner enemy infantry units,
 * owned-status words and the traitor flags. Verified sources
 * (docs/combat-system.md §20.3d/§25.6.8/§25.6.13): 0DAB:094B loot gate /
 * N draws / max(sum,2) floor, 183B:125A D335=0, 183B:127B heal sum and
 * 12B4 1431:000A(0), 183B:0CA1 traitor cleanup, 183B:0F41 [014A]==0 finish.
 * Derived deterministic pins are evaluated from the verified 19FC:0BC0
 * roller (never fitted to audit probe numbers). */
static u8 s_post_heal_level;
static int s_post_heal_calls;

static void post_heal_cb(u8 level, void *user)
{
    (void)user;
    s_post_heal_level = level;
    s_post_heal_calls++;
}

/* Marker patch: nonzero marker[i] -> units[i].marker_393c (mirror of the
 * 393C word array; 3954[slot] is units[slot+12]). */
static void post_marker_cb(BattleState *b, void *user)
{
    const u16 *m = user;
    int i;
    for (i = 0; i < BATTLE_UNITS; i++)
        if (m[i])
            b->units[i].marker_393c = m[i];
}

static const u8 POST_ARM20[BATTLE_LOCS] =
    { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };

/* Party-wipe patch: one party Path A pilot (record 0, 1 HP) and an enemy
 * infantry attacker at slot 16. */
static void post_wipe_cb(BattleState *b, void *user)
{
    (void)user;
    battle_add_unit(b, 4, SIDE_PARTY, KIND_HUMAN, "P4",
                    POST_ARM20, POST_ARM20, 0x0215, 0xC035);
    battle_add_unit(b, 16, SIDE_ENEMY, KIND_HUMAN, "H16",
                    POST_ARM20, POST_ARM20, 0x0219, 0xC035);
    b->infantry_records[0][0] = 0;    /* record 0 occupied */
    b->infantry_records[0][0x0E] = 0; /* no armour */
    b->infantry_records[0][0x0F] = 1; /* one HP -> first pass kills */
}

/* Rout patch: a surviving enemy infantry unit at slot 16 (C1 spawner
 * mirror) with a durable record so it survives the round. */
static void post_rout_cb(BattleState *b, void *user)
{
    (void)user;
    battle_add_unit(b, 16, SIDE_ENEMY, KIND_HUMAN, "H16",
                    POST_ARM20, POST_ARM20, 0x0215, 0xC035);
    b->infantry_records[8][0] = 0;
    b->infantry_records[8][0x0E] = 0xFF;
    b->infantry_records[8][0x0F] = 0xFF;
}

/* Traitor seed: record 2 occupied + owned-status word set; the 0CA1 cleanup
 * must clear both. */
static void post_traitor_seed_cb(BattleState *b, void *user)
{
    (void)user;
    b->infantry_records[2][0] = 0x11;
    b->owned_status[2] = 1;
}

/* L-AI-1-shaped staging (the pin source): strong party slot 0, weak enemy
 * slot 4, Tech-5 record holder 1, explicit positions, AI plan. */
static void post_stage_lai1(u8 *story, u8 records[][BATTLE_INFANTRY_STRIDE],
                            LoopCombatPos party[4], LoopCombatPos enemy[4])
{
    int i;
    memset(story, 0, 8 * BATTLE_STORY_STRIDE);
    story[0] = 'W';
    story[4 * BATTLE_STORY_STRIDE] = 'L';
    memset(story + 0x11, 200, BATTLE_LOCS);
    memset(story + 0x56, 200, BATTLE_LOCS);
    memset(story + 0x1C, 100, BATTLE_STRUCT);
    story[0x10] = 20;
    story[0x31] = 4;
    story[0x24] = 0x07; story[0x25] = 0x07;
    story[0x26] = 0x07; story[0x27] = 0x07;
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x11, 1, BATTLE_LOCS);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x56, 1, BATTLE_LOCS);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x1C, 1, BATTLE_STRUCT);
    memset(story + (size_t)4 * BATTLE_STORY_STRIDE + 0x61, 1, BATTLE_STRUCT);
    story[4 * BATTLE_STORY_STRIDE + 0x10] = 20;
    story[4 * BATTLE_STORY_STRIDE + 0x31] = 4;
    story[4 * BATTLE_STORY_STRIDE + 0x24] = 0x07;
    story[4 * BATTLE_STORY_STRIDE + 0x25] = 0x07;
    story[4 * BATTLE_STORY_STRIDE + 0x26] = 0x07;
    story[4 * BATTLE_STORY_STRIDE + 0x27] = 0x07;
    story[0x33] = 0x18; /* one crit weapon (-> stats idx 0x17) */
    story[0x27] = 0xFF; /* never depletes */
    memset(records, 0, BATTLE_INFANTRY_RECORDS * BATTLE_INFANTRY_STRIDE);
    records[1][0] = 0; /* occupied */
    records[1][9] = 5; /* Tech -> wrap-up holder 1 */
    loop_stage_combat_story(story, BATTLE_STORY_STRIDE);
    loop_stage_combat_records(records);
    for (i = 0; i < 4; i++) {
        party[i].x = party[i].y = 0;
        enemy[i].x = enemy[i].y = 0;
    }
    party[0].x = 0x0215; party[0].y = 0xC035;
    enemy[0].x = 0x0215; enemy[0].y = 0xC03B;
    loop_stage_combat_positions(party, enemy);
    loop_set_combat_plan(LOOP_COMBAT_PLAN_AI);
    loop_stage_combat_orders(NULL);
}

static int selftest_loop_combat_post(void)
{
    static u8 story[8 * BATTLE_STORY_STRIDE];
    static u8 records[BATTLE_INFANTRY_RECORDS][BATTLE_INFANTRY_STRIDE];
    static u8 story_out[8 * BATTLE_STORY_STRIDE];
    static BattleDrawLedger ledger;
    LoopCombatPos party[4], enemy[4];
    LoopCombatTraitor traitor;
    BattleOrder orders[BATTLE_UNITS];
    const LoopCombatResult *res;
    const BattleState *last;
    u16 markers[BATTLE_UNITS];
    u8 rng_a[3], exp[3], raw;
    u32 credits_a;
    u16 sum;
    int i, rounds_a, shots_a;

    /* (A) Unchanged L-AI-1 run with D335 staged 0x3F: victory tail clears it,
     * no loot draws (gate closed), no heal request, D330 untouched. */
    post_stage_lai1(story, records, party, enemy);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.rng_mask = 0xFB;
    g.encounter_pending = true;
    phase_combat();
    last = loop_combat_last();
    res = loop_combat_result();
    if (check(loop_combat_rounds() == 6 && loop_combat_shots() == 6,
              "v43 A L-AI-1 rounds/shots")) return 1;
    if (check(g.rng_s0 == 0x47 && g.rng_s1 == 0x2F && g.rng_s2 == 0x07,
              "v43 A L-AI-1 RNG")) return 1;
    if (check(g.credits == 694, "v43 A L-AI-1 credits")) return 1;
    if (check(g.cooldown_a == 0 && res->d335 == 0,
              "v43 A D335 cleared on victory")) return 1;
    if (check(res->d330 == 0xFB && g.rng_mask == 0xFB,
              "v43 A D330 untouched on victory")) return 1;
    if (check(res->party_wipe == 0 && res->w014a == 1,
              "v43 A victory result")) return 1;
    if (check(res->loot.gate == 0 && res->loot.draws == 0 &&
              res->heal_sum == 0 && res->heal_request == 0,
              "v43 A no loot draws / no heal")) return 1;
    rng_a[0] = g.rng_s0; rng_a[1] = g.rng_s1; rng_a[2] = g.rng_s2;
    credits_a = g.credits;
    rounds_a = loop_combat_rounds();
    shots_a = loop_combat_shots();

    /* (B) One 3954 marker (units[16] = 393C[16] = 3954[4]): exactly one raw
     * loot draw after the identical wrap-up stream. */
    memset(markers, 0, sizeof markers);
    markers[16] = 1;
    loop_stage_combat_setup_cb(post_marker_cb, markers);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.encounter_pending = true;
    battle_draw_ledger_set(&ledger);
    battle_draw_ledger_reset();
    phase_combat();
    battle_draw_ledger_set(NULL);
    memcpy(exp, rng_a, 3);
    raw = combat_rng_next(exp);
    if (check(loop_combat_rounds() == rounds_a && loop_combat_shots() == shots_a,
              "v43 B rounds unchanged")) return 1;
    if (check(g.rng_s0 == exp[0] && g.rng_s1 == exp[1] && g.rng_s2 == exp[2],
              "v43 B exactly one loot draw")) return 1;
    if (check(g.credits == credits_a + (u32)((raw & 0x0F) + 3),
              "v43 B loot credits delta")) return 1;
    res = loop_combat_result();
    if (check(res->loot.gate == 1 && res->loot.count == 1 &&
              res->loot.draws == 1 && res->loot.sum == (u16)((raw & 0x0F) + 3),
              "v43 B loot audit")) return 1;
    if (check(ledger.site_draws[BATTLE_DRAW_POCKET_LOOT] == 1,
              "v43 B pocket-loot ledger")) return 1;

    /* (C) Two 3954 markers: exactly two draws. */
    markers[17] = 1;
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.encounter_pending = true;
    battle_draw_ledger_set(&ledger);
    battle_draw_ledger_reset();
    phase_combat();
    battle_draw_ledger_set(NULL);
    memcpy(exp, rng_a, 3);
    raw = combat_rng_next(exp);
    sum = (u16)((raw & 0x0F) + 3);
    raw = combat_rng_next(exp);
    sum = (u16)(sum + (u16)((raw & 0x0F) + 3));
    if (check(g.rng_s0 == exp[0] && g.rng_s1 == exp[1] && g.rng_s2 == exp[2],
              "v43 C exactly two loot draws")) return 1;
    if (check(g.credits == credits_a + (u32)sum, "v43 C loot sum")) return 1;
    if (check(loop_combat_result()->loot.count == 2 &&
              loop_combat_result()->loot.draws == 2 &&
              loop_combat_result()->loot.sum == sum,
              "v43 C loot audit")) return 1;
    if (check(ledger.site_draws[BATTLE_DRAW_POCKET_LOOT] == 2,
              "v43 C pocket-loot ledger")) return 1;

    /* (D) 393C marker only (units[4], no 3954): gate opens, 0 draws, the
     * max(sum,2) floor adds 2 credits (0DAB:0A06 is reachable at N==0). */
    memset(markers, 0, sizeof markers);
    markers[4] = 1;
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.encounter_pending = true;
    battle_draw_ledger_set(&ledger);
    battle_draw_ledger_reset();
    phase_combat();
    battle_draw_ledger_set(NULL);
    if (check(g.rng_s0 == rng_a[0] && g.rng_s1 == rng_a[1] &&
              g.rng_s2 == rng_a[2], "v43 D no loot draws")) return 1;
    if (check(g.credits == credits_a + 2, "v43 D floor +2 credits")) return 1;
    res = loop_combat_result();
    if (check(res->loot.gate == 1 && res->loot.count == 0 &&
              res->loot.draws == 0 && res->loot.sum == 2,
              "v43 D loot audit")) return 1;
    if (check(ledger.site_draws[BATTLE_DRAW_POCKET_LOOT] == 0,
              "v43 D pocket-loot ledger")) return 1;

    /* (E) No markers: gate closed, no draws, no credits. */
    memset(markers, 0, sizeof markers);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.encounter_pending = true;
    phase_combat();
    if (check(g.rng_s0 == rng_a[0] && g.rng_s1 == rng_a[1] &&
              g.rng_s2 == rng_a[2], "v43 E no draws")) return 1;
    if (check(g.credits == credits_a, "v43 E no credits")) return 1;
    if (check(loop_combat_result()->loot.gate == 0,
              "v43 E gate closed")) return 1;
    loop_stage_combat_setup_cb(NULL, NULL);

    /* (F) Elude (FLEE order): no wrap-up, no loot, D335 untouched, credits
     * unchanged. */
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    orders[0].kind = ORDER_FLEE;
    loop_stage_combat_orders(orders);
    loop_set_combat_plan(LOOP_COMBAT_PLAN_SCRIPTED);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.encounter_pending = true;
    phase_combat();
    res = loop_combat_result();
    if (check(loop_combat_last()->fled == 1, "v43 F fled latch")) return 1;
    if (check(g.credits == 500 && res->credits == 500,
              "v43 F elude credits unchanged")) return 1;
    if (check(g.cooldown_a == 0x3F && res->d335 == 0x3F,
              "v43 F elude D335 untouched")) return 1;
    if (check(res->loot.gate == 0 && res->loot.draws == 0 &&
              res->heal_request == 0 && res->party_wipe == 0,
              "v43 F elude no tail")) return 1;
    if (check(g.rng_s0 == 8 && g.rng_s1 == 198 && g.rng_s2 == 28,
              "v43 F elude no draws")) return 1;

    /* (G) Party wipe: Path A pilot record 0 killed -> [014A]=0. No wrap-up,
     * no loot, no heal, D335 untouched; PARTY_WIPE latched. */
    memset(story, 0, sizeof story);
    story[0] = 'W';
    memset(story + 0x11, 200, BATTLE_LOCS);
    memset(story + 0x56, 200, BATTLE_LOCS);
    memset(story + 0x1C, 100, BATTLE_STRUCT);
    memset(story + 0x61, 100, BATTLE_STRUCT);
    story[0x10] = 20;
    story[0x31] = 4;
    story[0x24] = 0x07; story[0x25] = 0x07;
    story[0x26] = 0x07; story[0x27] = 0x07;
    loop_stage_combat_story(story, BATTLE_STORY_STRIDE);
    loop_stage_combat_records(NULL);
    loop_stage_combat_positions(NULL, NULL);
    loop_stage_combat_setup_cb(post_wipe_cb, NULL);
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    orders[16].kind = ORDER_FIRE;
    orders[16].target = 4;
    orders[16].weapon_stats_idx = 7; /* Pistol: personal (0x81), 1 pass */
    orders[16].range = 0xFF;
    loop_stage_combat_orders(orders);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.encounter_pending = true;
    phase_combat();
    res = loop_combat_result();
    last = loop_combat_last();
    if (check(last->combat_active == 0, "v43 G combat_active cleared")) return 1;
    if (check(last->party_wipe == 1 && res->party_wipe == 1 &&
              res->w014a == 0, "v43 G PARTY_WIPE latch")) return 1;
    if (check(g.cooldown_a == 0x3F && res->d335 == 0x3F,
              "v43 G party wipe D335 untouched")) return 1;
    if (check(g.credits == 500 && res->credits == 500,
              "v43 G party wipe no wrap-up/loot credits")) return 1;
    if (check(res->loot.gate == 0 && res->loot.draws == 0 &&
              res->heal_request == 0, "v43 G party wipe no tail")) return 1;
    if (check(last->infantry_records[0][0] == 0xFF,
              "v43 G wiped pilot record")) return 1;

    /* (H) Rout path: infantry-only enemy survivors draw the 0EC2 rout raw;
     * an odd draw ends the battle and the victory wrap-up still runs with
     * D335 cleared. */
    memset(story, 0, sizeof story);
    story[0] = 'W';
    memset(story + 0x11, 200, BATTLE_LOCS);
    memset(story + 0x56, 200, BATTLE_LOCS);
    memset(story + 0x1C, 100, BATTLE_STRUCT);
    memset(story + 0x61, 100, BATTLE_STRUCT);
    story[0x10] = 20;
    story[0x31] = 4;
    story[0x24] = 0x07; story[0x25] = 0x07;
    story[0x26] = 0x07; story[0x27] = 0x07;
    loop_stage_combat_story(story, BATTLE_STORY_STRIDE);
    loop_stage_combat_records(NULL);
    loop_stage_combat_setup_cb(post_rout_cb, NULL);
    loop_stage_combat_orders(NULL);
    loop_set_combat_plan(LOOP_COMBAT_PLAN_AI);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.encounter_pending = true;
    battle_draw_ledger_set(&ledger);
    battle_draw_ledger_reset();
    phase_combat();
    battle_draw_ledger_set(NULL);
    res = loop_combat_result();
    last = loop_combat_last();
    if (check(loop_combat_rounds() > 0 && loop_combat_rounds() < 64,
              "v43 H rout ends the loop")) return 1;
    if (check(last->flag_374c == 1, "v43 H rout odd draw")) return 1;
    /* Derived pins for this staging: three rounds (two even rout raw draws,
     * then odd), final RNG C130E1; one rout draw per round. */
    if (check(loop_combat_rounds() == 3, "v43 H derived rounds")) return 1;
    if (check(g.rng_s0 == 0xC1 && g.rng_s1 == 0x30 && g.rng_s2 == 0xE1,
              "v43 H derived RNG")) return 1;
    if (check(ledger.site_draws[BATTLE_DRAW_ROUT] == 3,
              "v43 H rout draws == rounds")) return 1;
    if (check(g.cooldown_a == 0 && res->d335 == 0,
              "v43 H rout victory clears D335")) return 1;
    if (check(g.credits == 500 && res->loot.gate == 0,
              "v43 H rout no scrap/loot credits")) return 1;
    if (check(res->party_wipe == 0 && res->w014a == 1,
              "v43 H rout is victory")) return 1;

    /* (I) Traitor staged gate: cleanup clears C614[D331], 4072[D331], D333
     * and writes D330=0x7F after the first round; the battle pins stay. */
    post_stage_lai1(story, records, party, enemy);
    traitor.d331 = 2;
    traitor.d332 = 1;
    traitor.d333 = 1;
    traitor.w374a = 1;
    loop_stage_combat_traitor(&traitor);
    loop_stage_combat_setup_cb(post_traitor_seed_cb, NULL);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.rng_mask = 0xFB;
    g.encounter_pending = true;
    phase_combat();
    res = loop_combat_result();
    last = loop_combat_last();
    if (check(last->infantry_records[2][0] == 0xFF,
              "v43 I C614[D331] cleared")) return 1;
    if (check(last->owned_status[2] == 0, "v43 I 4072[D331] cleared")) return 1;
    if (check(res->d333 == 0 && res->d330 == 0x7F && g.rng_mask == 0x7F,
              "v43 I D333/D330 traitor writeback")) return 1;
    if (check(res->d331 == 2 && res->d332 == 1 && res->w374a == 1,
              "v43 I traitor identity kept")) return 1;
    if (check(loop_combat_rounds() == rounds_a && loop_combat_shots() == shots_a &&
              g.rng_s0 == 0x47 && g.rng_s1 == 0x2F && g.rng_s2 == 0x07 &&
              g.credits == 694,
              "v43 I traitor does not move battle pins")) return 1;
    /* Gate-off control: 374A == 0 leaves D333, C614 and D330 untouched. */
    post_stage_lai1(story, records, party, enemy);
    traitor.d331 = 2;
    traitor.d332 = 1;
    traitor.d333 = 1;
    traitor.w374a = 0;
    loop_stage_combat_traitor(&traitor);
    loop_stage_combat_setup_cb(post_traitor_seed_cb, NULL);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.rng_mask = 0xFB;
    g.encounter_pending = true;
    phase_combat();
    res = loop_combat_result();
    if (check(res->d333 == 1 && res->d330 == 0xFB && g.rng_mask == 0xFB &&
              loop_combat_last()->infantry_records[2][0] == 0x11 &&
              loop_combat_last()->owned_status[2] == 1,
              "v43 I 374A gate-off keeps traitor state")) return 1;
    loop_stage_combat_traitor(NULL);
    loop_stage_combat_setup_cb(NULL, NULL);

    /* Heal request: record 1 Body 2 / HP 5 -> sum 10*2-5 = 15 != 0 ->
     * 1431:000A(0) via the callback. */
    post_stage_lai1(story, records, party, enemy);
    records[1][1] = 2;
    records[1][0x0F] = 5;
    loop_stage_combat_records(records);
    s_post_heal_level = 0xFF;
    s_post_heal_calls = 0;
    loop_stage_combat_heal_cb(post_heal_cb, NULL);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.encounter_pending = true;
    phase_combat();
    res = loop_combat_result();
    if (check(res->heal_sum == 15 && res->heal_request == 1,
              "v43 heal sum/request")) return 1;
    if (check(s_post_heal_calls == 1 && s_post_heal_level == 0,
              "v43 heal callback level 0")) return 1;
    loop_stage_combat_heal_cb(NULL, NULL);

    /* (J) Story writeback + result fields: killed enemy story slot 4 carries
     * byte0 0xFF and the final unit armor/structure; staged snapshot is not
     * mutated (twin below reproduces the same pins). */
    post_stage_lai1(story, records, party, enemy);
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.rng_mask = 0xFB;
    g.encounter_pending = true;
    phase_combat();
    last = loop_combat_last();
    memset(story_out, 0xAA, sizeof story_out);
    loop_combat_story_out(story_out, BATTLE_STORY_STRIDE);
    if (check(story_out[0] == 'W', "v43 J party slot0 kept")) return 1;
    if (check(story_out[4 * BATTLE_STORY_STRIDE] == 0xFF,
              "v43 J killed enemy byte0 FF")) return 1;
    if (check(memcmp(story_out + 4 * BATTLE_STORY_STRIDE + 0x11,
                     last->units[12].armor, BATTLE_LOCS) == 0 &&
              memcmp(story_out + 4 * BATTLE_STORY_STRIDE + 0x1C,
                     last->units[12].structure, BATTLE_STRUCT) == 0,
              "v43 J killed enemy armor/structure")) return 1;
    if (check(memcmp(story_out + 0x11, last->units[0].armor,
                     BATTLE_LOCS) == 0,
              "v43 J party armor")) return 1;
    res = loop_combat_result();
    if (check(res->d330 == 0xFB && res->d331 == 0 && res->d332 == 0 &&
              res->d333 == 0 && res->d335 == 0 && res->w374a == 0 &&
              res->w014a == 1 && res->party_wipe == 0 &&
              res->credits == 694,
              "v43 J result fields")) return 1;
    g.credits = 500;
    g.rng_s0 = 8; g.rng_s1 = 198; g.rng_s2 = 28;
    g.cooldown_a = 0x3F;
    g.encounter_pending = true;
    phase_combat();
    if (check(loop_combat_rounds() == rounds_a && loop_combat_shots() == shots_a &&
              g.rng_s0 == 0x47 && g.rng_s1 == 0x2F && g.rng_s2 == 0x07 &&
              g.credits == 694,
              "v43 J twin after story_out")) return 1;

    /* Cleanup: unstage everything this group touched. */
    loop_stage_combat_traitor(NULL);
    loop_stage_combat_setup_cb(NULL, NULL);
    loop_stage_combat_heal_cb(NULL, NULL);
    loop_set_combat_plan(LOOP_COMBAT_PLAN_SCRIPTED);
    loop_stage_combat_positions(NULL, NULL);
    loop_stage_combat_records(NULL);
    loop_stage_combat_story(NULL, 0);
    loop_stage_combat_orders(NULL);
    g.cursor_x = 0;
    g.cursor_y = 0;
    g.credits = 0;
    g.cooldown_a = 0;
    g.rng_mask = 0;
    return 0;
}

/* --- Ring 2: HARNESS file/checksum helpers (not ported behavior) --- */
static u8 r2_filebuf[32768];
static u8 r2_map[ASSET_FULL];
static u8 r2_packed[ASSET_FULL];
static u8 r2_px[TILE_PX * TILE_PX];
static u8 r2_comp[COMP_SIZE];

/* FNV-1a 32-bit over bytes (HARNESS fingerprint for full-output compare). */
static u32 r2_fnv(const u8 *d, size_t n)
{
    u32 h = 0x811c9dc5u;
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= d[i];
        h *= 0x01000193u;
    }
    return h;
}

/* Open a repo-relative data file (HARNESS helper, not ported behavior).
 * Order: explicit --workdir DIR first, then CWD layouts (repo root, then
 * btech-c/), then the directory containing the executable
 * (SDL_GetBasePath): installed trees keep data next to the binary, while
 * dev trees keep it at ../../original (Unix btech-c/build/) or
 * ../../../original (VS btech-c/build/Release/).
 * Lets the selftest run from any working directory, including
 * build/Release on Windows. */
static FILE *open_repo_file(const char *rel)
{
    static const char *cwdpfx[2] = { "", "../" };
    static const char *exepfx[3] = { "", "../../", "../../../" };
    char path[1024];
    size_t i;
    FILE *f = NULL;
    char *base;
    if (g_workdir[0]) {
        /* Bounded join (see below): overlong workdirs are skipped, not
         * truncated. */
        size_t lw = strlen(g_workdir), lr = strlen(rel);
        if (lw + 1 + lr + 1 <= sizeof path) {
            size_t k = 0;
            memcpy(path + k, g_workdir, lw); k += lw;
            path[k++] = '/';
            memcpy(path + k, rel, lr); k += lr;
            path[k] = '\0';
            f = fopen(path, "rb");
            if (f)
                return f;
        }
    }
    for (i = 0; i < 2 && !f; i++) {
        snprintf(path, sizeof path, "%s%s", cwdpfx[i], rel);
        f = fopen(path, "rb");
    }
    if (f)
        return f;
    base = SDL_GetBasePath();
    if (!base)
        return NULL;
    for (i = 0; i < 3 && !f; i++) {
        /* Bounded join with explicit length check instead of snprintf:
         * no printf-family call, so -Wformat-truncation cannot fire on
         * any compiler, and overlong candidates are skipped outright. */
        size_t lb = strlen(base), le = strlen(exepfx[i]), lr = strlen(rel);
        size_t k = 0;
        if (lb + le + lr + 1 > sizeof path)
            continue;
        memcpy(path + k, base, lb); k += lb;
        memcpy(path + k, exepfx[i], le); k += le;
        memcpy(path + k, rel, lr); k += lr;
        path[k] = '\0';
        f = fopen(path, "rb");
    }
    SDL_free(base);
    return f;
}

/* Load an original asset, trying repo-root CWD then btech-c/ CWD. */
static size_t r2_load(const char *rel, const char *label)
{
    FILE *f = open_repo_file(rel);
    size_t n = 0;
    if (!f) { fprintf(stderr, "selftest: ring2: cannot open %s\n", rel); return 0; }
    (void)label;
    n = fread(r2_filebuf, 1, sizeof r2_filebuf, f);
    fclose(f);
    return n;
}

static int selftest_ring2(void)
{
    /* Reference vectors generated from tools/assets/extract_assets.py output
     * (FNV-1a over the full 32000-byte packed buffers + spot bytes).
     * Full byte-compare is a documented manual step (see README Ring 2). */
    static const u8 BORDER_HEAD[16] =
        {0xff,0x02,0x00,0x00,0x00,0x00,0x00,0x00,
         0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
    static const u8 TITLE_HEAD[16] =
        {0x11,0xee,0xfa,0xee,0xec,0x01,0xcc,0x11,
         0x1a,0x0a,0x02,0xcc,0x01,0xfe,0xfb,0xcc};
    static const u8 TITLE_MID[8] =
        {0x14,0x11,0x14,0x11,0x44,0x44,0x05,0xfe};
    static const u8 TITLE_TAIL[8] =
        {0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01};
    /* Blit expectations: tile LSBs, MSB-first (from the Python reference). */
    static const u8 TILE89[32] =
        {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x08,
         0x58,0x54,0x54,0x5c,0x3a,0x14,0xff,0xff,
         0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
         0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff};
    static const u8 TILE90[32] =
        {0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
         0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
         0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
         0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff};
    static const u8 TILE107[32] =
        {0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
         0xff,0xff,0xff,0xff,0xff,0xff,0xc0,0x00,
         0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
         0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
    static const int TILES[4] = { 0, 89, 90, 107 };
    static const u8 *TILEVEC[4] = { NULL, TILE89, TILE90, TILE107 };
    static const int TX[4] = { 0, 16, 0, 16 };
    static const int Ty[4] = { 0, 0, 16, 16 };
    size_t n, got;
    int t, y, b;
    int have_map = 0;   /* set once MAP.ICN loads; gates the blit block */
    static const u8 ZEROS32[32] =
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
         0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};

    /* (a) BTBORDER.CMP decodes ONLY via the column-major walk, despite its
     * 0x01 header byte (docs/formats/file-formats.md RLE exception). */
    n = r2_load("original/cmp/BTBORDER.CMP", "border");
    if (n == 0) {
        selftest_skip("ring2 border decode", "original/cmp/BTBORDER.CMP");
    } else {
    if (check(n == 287, "ring2: border size")) return 1;
    if (check(asset_format(r2_filebuf, n) == 0x01, "ring2: border hdr")) return 1;
    got = decode_col_major(r2_filebuf + 3, n - 3, r2_packed);
    /* Short stream: 276 bytes written, zero tail (matches Python). */
    if (check(got == 276, "ring2: border len")) return 1;
    if (check(r2_fnv(r2_packed, ASSET_FULL) == 0xb255aaa9u,
              "ring2: border fnv")) return 1;
    if (check(memcmp(r2_packed, BORDER_HEAD, 16) == 0,
              "ring2: border head")) return 1;
    /* The exception, pinned: row-major gives 0xf7 at offset 2 (stripe
     * garbage), column-major gives 0x00. */
    if (check(r2_packed[2] == 0x00, "ring2: border col byte")) return 1;
    got = decode_row_major(r2_filebuf + 3, n - 3, r2_packed);
    if (check(r2_packed[2] == 0xf7,
              "ring2: border row-major differs")) return 1;
    } /* end else: border file present */

    /* (b) MAP.ICN (fmt 0x01) decodes row-major; art tiles 89..107. */
    n = r2_load("original/icn/MAP.ICN", "map");
    if (n == 0) {
        selftest_skip("ring2 map decode + tile blit", "original/icn/MAP.ICN");
    } else {
    have_map = 1;
    if (check(n == 12135, "ring2: map size")) return 1;
    if (check(asset_format(r2_filebuf, n) == 0x01, "ring2: map hdr")) return 1;
    got = decode_row_major(r2_filebuf + 3, n - 3, r2_map);
    if (check(got == ASSET_FULL, "ring2: map len")) return 1;
    if (check(r2_fnv(r2_map, ASSET_FULL) == 0x7ac22cacu,
              "ring2: map fnv")) return 1;
    /* tile 89 starts with blank rows (packed zeros at 89*128 = 11392). */
    if (check(memcmp(r2_map + 11392, ZEROS32, 8) == 0,
              "ring2: map tile89 head")) return 1;
    } /* end else: map file present */

    /* (c) BTTITLE.CMP (fmt 0x02, big-file column-major path). */
    n = r2_load("original/cmp/BTTITLE.CMP", "title");
    if (n == 0) {
        selftest_skip("ring2 title decode", "original/cmp/BTTITLE.CMP");
    } else {
    if (check(n == 27488, "ring2: title size")) return 1;
    if (check(asset_format(r2_filebuf, n) == 0x02, "ring2: title hdr")) return 1;
    got = decode_col_major(r2_filebuf + 3, n - 3, r2_packed);
    if (check(got == ASSET_FULL, "ring2: title len")) return 1;
    if (check(r2_fnv(r2_packed, ASSET_FULL) == 0x0ab25950u,
              "ring2: title fnv")) return 1;
    if (check(memcmp(r2_packed, TITLE_HEAD, 16) == 0,
              "ring2: title head")) return 1;
    if (check(memcmp(r2_packed + 16000, TITLE_MID, 8) == 0,
              "ring2: title mid")) return 1;
    if (check(memcmp(r2_packed + ASSET_FULL - 8, TITLE_TAIL, 8) == 0,
              "ring2: title tail")) return 1;
    } /* end else: title file present */

    /* (d) Blit 4 distinct MAP.ICN tiles; check all 16 rows x 2 bytes each.
     * Needs the MAP decode above; skipped with it when the file is absent. */
    if (!have_map) {
        selftest_skip("ring2 tile blit", "original/icn/MAP.ICN");
    } else {
    memset(r2_comp, 0, sizeof r2_comp);
    for (t = 0; t < 4; t++) {
        tile_pixels(r2_map, TILES[t], r2_px);
        if (check(blit_tile(r2_comp, TX[t], Ty[t], r2_px),
                  "ring2: blit ok")) return 1;
    }
    for (t = 0; t < 4; t++) {
        const u8 *vec = (t == 0) ? ZEROS32 : TILEVEC[t];
        for (y = 0; y < 16; y++) {
            for (b = 0; b < 2; b++) {
                if (check(r2_comp[(size_t)(Ty[t] + y) * COMP_STRIDE +
                                  (size_t)(TX[t] / 8) + (size_t)b] ==
                          vec[y * 2 + b], "ring2: blit bytes")) return 1;
            }
        }
    }
    /* Bounds/misalignment rejection. */
    tile_pixels(r2_map, 89, r2_px);
    if (check(!blit_tile(r2_comp, 305, 0, r2_px), "ring2: blit x-oob")) return 1;
    if (check(!blit_tile(r2_comp, 0, 185, r2_px), "ring2: blit y-oob")) return 1;
    if (check(!blit_tile(r2_comp, 1, 0, r2_px), "ring2: blit misalign")) return 1;
    } /* end else: blit needs MAP.ICN */
    return 0;
}

/* --- Ring 3: HARNESS buffers for the border blitters (not ported behavior) --- */
static u8 r3_src[65536];   /* synthetic strip: src[i] = i & 0xFF */
static u8 r3_dst[65536];   /* zeroed; blit_1cb8_full writes 200 x 108 bytes */
static u8 r3_mark[65536];  /* occupancy map for the stray-write scan */
static u8 r3_ssrc[8192];   /* synthetic commit source */
static u8 r3_sdst[8192];   /* zeroed; blit_24d7_strip writes 200 x 27 bytes */
static u8 r3_sdst2[8192];  /* second dest: stepped run must match full run */

static int selftest_ring3(void)
{
    /* (1) border_dispatch branch selection + exact arg tuple, w4FBA 0..3.
     * Original: fn1F3D_06C3 (1F3D:06C3, file 0x1AE93). */
    static const BorderPath WANT_PATH[4] =
        { BORDER_FULL, BORDER_FULL, BORDER_TEXT, BORDER_NARROW };
    static const BorderTextArgs WANT_ARGS =
        { 0x0000, 0xAC00, 0x0000, 0xA000, 0x000D, 0x0000, 0x001B, 200 };
    int a;
    for (a = 0; a < 4; a++) {
        BorderTextArgs args;
        BorderPath got;
        memset(&args, 0xA5, sizeof args);
        got = border_dispatch((u16)a, &args);
        if (check(got == WANT_PATH[a], "ring3: dispatch branch")) return 1;
        if (a == 2 && check(memcmp(&args, &WANT_ARGS, sizeof args) == 0,
                            "ring3: dispatch args")) return 1;
    }

    /* (2) blit_1cb8_full: trapped finals, full-content walk, byte count.
     * Entry SI=0x247F DI=0x34 DX=50; exit SI=0xA17F DI=0x1F74 DX=0
     * (live 0x1BC78 -> 0x1BCF4; file 0x1D8A8, labels l207F_1CD3..1CDE). */
    {
        BlitWalkEnd end;
        u32 i;
        u16 si, di, dx;
        int copy;
        u32 marked = 0;
        for (i = 0; i < sizeof r3_src; i++)
            r3_src[i] = (u8)(i & 0xFF);
        memset(r3_dst, 0, sizeof r3_dst);
        memset(r3_mark, 0, sizeof r3_mark);
        end = blit_1cb8_full(r3_dst, r3_src);
        /* (2a) trapped finals, as literals (re-derived from the listing:
         * SI = 0x247F + 50*0x280, DI = 0x34 + 50*0xA0 mod 2^16, DX = 0). */
        if (check(end.si == 0xA17F, "ring3: 1cb8 SI")) return 1;
        if (check(end.di == 0x1F74, "ring3: 1cb8 DI")) return 1;
        if (check(end.dx == 0x0000, "ring3: 1cb8 DX")) return 1;
        /* (2b) every written byte equals the source byte the walk predicts.
         * Reference walk uses literal constants (perturb any walk constant
         * in blit.c and this goes red). */
        si = 0x247F; di = 0x0034; dx = 50;
        while (dx != 0) {
            for (copy = 0; copy < 4; copy++) {
                u16 s = si, d = di, w;
                for (w = 0; w < 0x36; w++) {
                    u16 s0 = (u16)(s + w * 2), d0 = (u16)(d + w * 2);
                    if (check(r3_dst[d0] == r3_src[s0] &&
                              r3_dst[(u16)(d0 + 1)] == r3_src[(u16)(s0 + 1)],
                              "ring3: 1cb8 bytes")) return 1;
                    if (!r3_mark[d0]) { r3_mark[d0] = 1; marked++; }
                    if (!r3_mark[(u16)(d0 + 1)]) {
                        r3_mark[(u16)(d0 + 1)] = 1; marked++;
                    }
                }
                si = (u16)(si + 0x6C + 0x34);
                di = (u16)(di + 0x6C);
                if (copy < 3)
                    di = (u16)(di + 0x1F94);
                else
                    di = (u16)(di - 0x5FCC);
            }
            dx--;
        }
        /* (2c) 200 copies x 108 bytes, all disjoint: 21600 distinct bytes. */
        if (check(marked == 21600, "ring3: 1cb8 count")) return 1;
        /* No stray writes anywhere in the 64KB dest. */
        for (i = 0; i < sizeof r3_dst; i++) {
            if (check((r3_mark[i] != 0) || (r3_dst[i] == 0),
                      "ring3: 1cb8 strays")) return 1;
        }
    }

    /* (3) blit_24d7_strip: mid-loop state, flat-VRAM geometry, finals.
     * Context BX=0x1B rows=200 start=0x0D, stride 0x28
     * (live ES=0xA000 DS=0xAC00; file 0x1E147, label l207F_2557). */
    {
        StripState st;
        u32 i;
        int j;
        u32 written = 0;
        for (i = 0; i < sizeof r3_ssrc; i++)
            r3_ssrc[i] = (u8)((i * 7 + 1) & 0xFF);
        memset(r3_sdst, 0, sizeof r3_sdst);
        memset(r3_sdst2, 0, sizeof r3_sdst2);
        /* (3a) after one full row from start: SI==DI==0x0D+0x28, DX=199. */
        strip_state_init(&st);
        if (check(st.si == 0x0D && st.di == 0x0D && st.bx == 0x1B &&
                  st.dx == 200, "ring3: 24d7 init")) return 1;
        blit_24d7_step(&st, r3_sdst2, r3_ssrc);
        if (check(st.si == 0x0D + 0x28, "ring3: 24d7 mid SI")) return 1;
        if (check(st.di == 0x0D + 0x28, "ring3: 24d7 mid DI")) return 1;
        if (check(st.dx == 199, "ring3: 24d7 mid DX")) return 1;
        /* (3c) finals via the stepped run: SI==DI==0x0D+200*40, DX==0. */
        while (st.dx != 0)
            blit_24d7_step(&st, r3_sdst2, r3_ssrc);
        if (check(st.si == (u16)(0x0D + 200 * 40),
                  "ring3: 24d7 final SI")) return 1;
        if (check(st.di == (u16)(0x0D + 200 * 40),
                  "ring3: 24d7 final DI")) return 1;
        if (check(st.dx == 0, "ring3: 24d7 final DX")) return 1;
        /* Full-run entry must match the stepped run byte-for-byte. */
        blit_24d7_strip(r3_sdst, r3_ssrc);
        if (check(memcmp(r3_sdst, r3_sdst2, sizeof r3_sdst) == 0,
                  "ring3: 24d7 full==stepped")) return 1;
        /* (3b) written set is EXACTLY 27 bytes/row at columns 13..39, i.e.
         * [40k+0x0D, 40k+0x0D+0x1B) for k in 0..199 (the brief's
         * "[40k+0x0D, 40k+0x1B)" read as base + length: end-exclusive
         * 40k+0x28; cols 13-39 per the live A000 diffs, 5400 bytes total). */
        for (i = 0; i < sizeof r3_sdst; i++) {
            int in_rows = (i < 8000);
            int in_cols = ((i % 40) >= 13);
            if (in_rows && in_cols) {
                if (check(r3_sdst[i] == r3_ssrc[i],
                          "ring3: 24d7 bytes")) return 1;
                written++;
            } else {
                if (check(r3_sdst[i] == 0, "ring3: 24d7 strays")) return 1;
            }
        }
        if (check(written == 5400, "ring3: 24d7 count")) return 1;
        /* Row spot-check: row 0 lands at [13,40), row 199 at [7973,8000). */
        for (j = 0; j < 27; j++) {
            if (check(r3_sdst[13 + (u32)j] == r3_ssrc[13 + (u32)j] &&
                      r3_sdst[7973u + (u32)j] == r3_ssrc[7973u + (u32)j],
                      "ring3: 24d7 spots")) return 1;
        }
    }
    return 0;
}

/* --- fn207F_0163 XLAT: HARNESS buffers (not ported behavior) --- */
static u8 x_buf[65536];   /* in-place work area (049D geometry: 0x244B + 32000) */
static u8 x_in[32000];    /* pristine input, re-copied before each run */
static u8 x_tab[512];     /* per-load pair: table0 first 256 B, table1 next */
static u8 x_tab2[512];    /* scratch copy for the table-flip perturbation */
static u8 x_want[16000];  /* expected output bytes */

/* Load a repo file into dst (CWD layouts, then exe-dir fallback).
 * HARNESS helper (not ported behavior). */
static size_t x_load(const char *rel, u8 *dst, size_t cap)
{
    FILE *f = open_repo_file(rel);
    size_t n = 0;
    if (!f) { fprintf(stderr, "selftest: xlat: cannot open %s\n", rel); return 0; }
    n = fread(dst, 1, cap, f);
    fclose(f);
    return n;
}

static int selftest_xlat(void)
{
    /* Live gate vectors: docs/engine/0163-vectors/README.md. All four share
     * the trapped 049D call shape (SI=DI=0x244B, seg 0x1DE9, DL=0x50,
     * CX=0x3E80): 32000 B input + 512 B tables -> 16000 B output. */
    static const int IN_ID[4] = { 3, 6, 9, 12 };
    static const int OUT_ID[4] = { 4, 7, 10, 13 };
    /* Small in-code spot vector: width=2, count=4 -> window 0 (table0,
     * identity) emits 0x12,0x34; window 1 (table1 = ~identity) emits the
     * complemented pair 0xF9,0xF7. Hand-computed, independent of the files. */
    static const u8 SPOT_IN[8] =
        { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08 };
    static const u8 SPOT_WANT[4] = { 0x12, 0x34, 0xF9, 0xF7 };
    u8 t0[256], t1[256];
    int v, i;
    char rel[128];

    for (i = 0; i < 256; i++) { t0[i] = (u8)i; t1[i] = (u8)(i ^ 0xFF); }
    /* Spot at offset 0 and at a nonzero in-place offset (SI == DI walk). */
    memcpy(x_buf, SPOT_IN, sizeof SPOT_IN);
    xlat_expand(x_buf, 0, x_buf, 0, 2, 4, t0, t1);
    if (check(memcmp(x_buf, SPOT_WANT, sizeof SPOT_WANT) == 0,
              "xlat: spot vector")) return 1;
    memcpy(x_buf + 0x100, SPOT_IN, sizeof SPOT_IN);
    xlat_expand(x_buf, 0x100, x_buf, 0x100, 2, 4, t0, t1);
    if (check(memcmp(x_buf + 0x100, SPOT_WANT, sizeof SPOT_WANT) == 0,
              "xlat: spot offset")) return 1;

    /* File vectors, in the trapped 049D shape (in-place at 0x244B).
     * The whole file-based part (vectors + perturbations below) is
     * skipped if the vector set is absent; the in-code spot checks above
     * always run. */
    snprintf(rel, sizeof rel,
             "docs/engine/0163-vectors/cga_in_%d.bin", IN_ID[0]);
    if (x_load(rel, x_buf + 0x244B, 32000) != 32000) {
        selftest_skip("xlat live vectors + perturbations",
                      "docs/engine/0163-vectors/cga_in_3.bin");
    } else {
        for (v = 0; v < 4; v++) {
            snprintf(rel, sizeof rel,
                     "docs/engine/0163-vectors/cga_in_%d.bin", IN_ID[v]);
            if (check(x_load(rel, x_buf + 0x244B, 32000) == 32000,
                      "xlat: input size")) return 1;
            snprintf(rel, sizeof rel,
                     "docs/engine/0163-vectors/cga_tables_%d.bin", IN_ID[v]);
            if (check(x_load(rel, x_tab, sizeof x_tab) == sizeof x_tab,
                      "xlat: tables size")) return 1;
            snprintf(rel, sizeof rel,
                     "docs/engine/0163-vectors/cga_out_%d.bin", OUT_ID[v]);
            if (check(x_load(rel, x_want, sizeof x_want) == sizeof x_want,
                      "xlat: output size")) return 1;
            xlat_expand(x_buf, 0x244B, x_buf, 0x244B, 0x50, 0x3E80,
                        x_tab, x_tab + 256);
            if (check(memcmp(x_buf + 0x244B, x_want, sizeof x_want) == 0,
                      "xlat: live vector")) return 1;
        }

    /* Anti-tautology perturbations on vector 0: each must change the output,
     * proving the file comparisons above are not vacuous. */
    snprintf(rel, sizeof rel, "docs/engine/0163-vectors/cga_in_3.bin");
    if (check(x_load(rel, x_in, sizeof x_in) == sizeof x_in,
              "xlat: perturb input")) return 1;
    snprintf(rel, sizeof rel, "docs/engine/0163-vectors/cga_tables_3.bin");
    if (check(x_load(rel, x_tab, sizeof x_tab) == sizeof x_tab,
              "xlat: perturb tables")) return 1;
    snprintf(rel, sizeof rel, "docs/engine/0163-vectors/cga_out_4.bin");
    if (check(x_load(rel, x_want, sizeof x_want) == sizeof x_want,
              "xlat: perturb output")) return 1;
    /* (a) flip the table entry the first input byte looks up (even window ->
     * table0, high nibble of output byte 0): output must change. */
    memcpy(x_tab2, x_tab, sizeof x_tab);
    x_tab2[x_in[0]] ^= 0xFF;
    memcpy(x_buf + 0x244B, x_in, sizeof x_in);
    xlat_expand(x_buf, 0x244B, x_buf, 0x244B, 0x50, 0x3E80,
                x_tab2, x_tab2 + 256);
    if (check(memcmp(x_buf + 0x244B, x_want, sizeof x_want) != 0,
              "xlat: table flip changes output")) return 1;
    /* (b) swap the two tables: output must change (halves differ on disk). */
    if (check(memcmp(x_tab, x_tab + 256, 256) != 0,
              "xlat: tables halves differ")) return 1;
    memcpy(x_buf + 0x244B, x_in, sizeof x_in);
    xlat_expand(x_buf, 0x244B, x_buf, 0x244B, 0x50, 0x3E80,
                x_tab + 256, x_tab);
    if (check(memcmp(x_buf + 0x244B, x_want, sizeof x_want) != 0,
              "xlat: table swap changes output")) return 1;
    /* (c) alter the width (0x50 -> 0x10): window parity shifts, output must
     * change. */
    memcpy(x_buf + 0x244B, x_in, sizeof x_in);
    xlat_expand(x_buf, 0x244B, x_buf, 0x244B, 0x10, 0x3E80,
                x_tab, x_tab + 256);
    if (check(memcmp(x_buf + 0x244B, x_want, sizeof x_want) != 0,
              "xlat: width change changes output")) return 1;
    } /* end else: vector files present */
    return 0;
}

/* --- Phase B font (1E56:03F5 path): HARNESS vectors (not ported behavior) --- */
static u8 f_tab[FONT_TABLE_SIZE];
static u8 f_dst[8192];
static u8 f_live[2048];

/* Load the vendored live font table (HARNESS helper, not ported behavior).
 * Returns true on success (table installed in font_table); false when the
 * file is absent (fresh clone without testdata): callers SKIP, never fail.
 * Original bytes: live render-seg 0x1DE9:0xA661 (phys 0x284F1), 2048 B. */
static int load_live_font(void)
{
    FILE *f = open_repo_file("btech-c/testdata/font_live.bin");
    size_t n;
    if (!f)
        return 0;
    n = fread(f_live, 1, sizeof f_live, f);
    fclose(f);
    if (n != sizeof f_live)
        return 0;
    font_table_set(f_live);
    return 1;
}

static int selftest_font(void)
{
    static const u8 HAND_GLYPH[8] =
        { 0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81 };
    int r;
    FontCellPos p;

    /* Dispatch by adapter (Original: 1F3D:0186/0199/01BA/01D1). */
    if (check(font_dispatch(0) == FONT_BLIT_CGA_ODD, "font: disp 0")) return 1;
    if (check(font_dispatch(1) == FONT_BLIT_CGA_EVEN, "font: disp 1")) return 1;
    if (check(font_dispatch(2) == FONT_BLIT_PLANE, "font: disp 2")) return 1;
    if (check(font_dispatch(3) == FONT_BLIT_CHUNKY, "font: disp 3")) return 1;
    if (check(font_dispatch(4) == FONT_BLIT_CHUNKY, "font: disp else")) return 1;
    if (check(font_dispatch(0xFFFF) == FONT_BLIT_CHUNKY,
              "font: disp else2")) return 1;

    /* Glyph offsets (Original: `and 7Fh; shl 3`). */
    if (check(font_glyph_off(0x00) == 0x000, "font: off 0")) return 1;
    if (check(font_glyph_off(0x41) == 0x208, "font: off A")) return 1;
    if (check(font_glyph_off(0xFF) == 0x3F8, "font: off FF")) return 1;
    if (check(font_glyph_off(0x80) == 0x000, "font: off 80")) return 1;

    /* Chunky blit, hand-computed (Original: 207F:22A5).
     * Glyph row 0x81 = 10000001 -> [fg,bg,bg,bg,bg,bg,bg,fg]; rows land
     * 320 apart (di += 0x138 after 8 pixels). */
    memset(f_tab, 0, sizeof f_tab);
    memcpy(f_tab + font_glyph_off(0x41), HAND_GLYPH, 8);
    memset(f_dst, 0xAA, sizeof f_dst);
    font_blit8_chunky(f_dst, 0, f_tab, 0x41, 15, 0);
    if (check(f_dst[0] == 15 && f_dst[1] == 0 && f_dst[6] == 0 &&
              f_dst[7] == 15, "font: chunky row0")) return 1;
    if (check(f_dst[320] == 0 && f_dst[321] == 15 && f_dst[326] == 15 &&
              f_dst[327] == 0, "font: chunky row1")) return 1;
    if (check(f_dst[7 * 320] == 15 && f_dst[7 * 320 + 7] == 15,
              "font: chunky row7")) return 1;
    if (check(f_dst[8] == 0xAA && f_dst[7 * 320 + 8] == 0xAA,
              "font: chunky bounds")) return 1;

    /* Perturbation: flip one glyph bit -> exactly one output pixel changes. */
    {
        u8 bit;
        memset(f_dst, 0, sizeof f_dst);
        font_blit8_chunky(f_dst, 0, f_tab, 0x41, 15, 0);
        for (bit = 0; bit < 8; bit++) {
            u8 mod[8];
            int diff = 0;
            int rr, cc;
            memcpy(mod, HAND_GLYPH, 8);
            mod[3] ^= (u8)(0x80u >> bit);
            memcpy(f_tab + font_glyph_off(0x42), mod, 8);
            memset(f_dst + 4096, 0, 8 * 320);
            font_blit8_chunky(f_dst, 0, f_tab, 0x41, 15, 0);
            font_blit8_chunky(f_dst, 4096, f_tab, 0x42, 15, 0);
            for (rr = 0; rr < 8; rr++)
                for (cc = 0; cc < 8; cc++)
                    if (f_dst[rr * 320 + cc] !=
                        f_dst[4096 + rr * 320 + cc])
                        diff++;
            if (check(diff == 1, "font: perturb 1px")) return 1;
        }
    }

    /* Mask writer (Original: 2251 core, STORE semantics: both GC passes
     * always run, so out = mask ? fg : bg with no latch kept). */
    memset(f_dst, 0, sizeof f_dst);
    memset(f_tab, 0xFF, 8);
    font_blit8_mask(f_dst, 0, f_tab, 0x00, 1, 0);
    for (r = 0; r < 8; r++) {
        if (check(f_dst[r * 0x28] == 0xFF, "font: mask fg")) return 1;
    }
    /* mask=0, bg=0 -> 0x00 even over 0xFF latch (bg pass overwrites). */
    memset(f_dst, 0xFF, sizeof f_dst);
    memset(f_tab, 0x00, 8);
    font_blit8_mask(f_dst, 0, f_tab, 0x00, 1, 0);
    if (check(f_dst[0] == 0x00, "font: mask bg-clear")) return 1;
    /* mask=0, bg=1 -> 0xFF even over 0x00 latch (bg pass sets). */
    memset(f_dst, 0x00, sizeof f_dst);
    font_blit8_mask(f_dst, 0, f_tab, 0x00, 1, 1);
    if (check(f_dst[0] == 0xFF, "font: mask bg-set")) return 1;

    /* CGA word (Original: 2209 body). Hand-computed. */
    if (check(font_cga_mask_word(0xFFFF, 0xFF00, 0x00FF) == 0xFF00,
              "font: cga word")) return 1;
    if (check(font_cga_mask_word(0x1234, 0xFFFF, 0x0000) == 0x1234,
              "font: cga ident")) return 1;

    /* CGA expansion (Original: 2CF7 tB764==0): 0x80 -> 0xC000,
     * 0x01 -> 0x0003 (hand-computed bit pairs). Quirk: src[0] unread. */
    {
        static u8 esrc[1024];
        static u16 edst[1023];
        unsigned k;
        memset(esrc, 0, sizeof esrc);
        esrc[0x3FF] = 0x80;
        esrc[0x3FE] = 0x01;
        esrc[0] = 0xFF;   /* must never be read (quirk probe) */
        font_expand_cga(esrc, edst);
        if (check(edst[0] == 0xC000, "font: cga exp 80")) return 1;
        if (check(edst[1] == 0x0003, "font: cga exp 01")) return 1;
        for (k = 2; k < 1023; k++) {
            if (check(edst[k] == 0x0000, "font: cga exp zero")) return 1;
        }
    }

    /* EGA expansion (Original: 2D64): 0xF0 -> FF FF 00 00,
     * 0x0F -> 00 00 FF FF (hand-computed nibbles). */
    {
        static u8 esrc[1024];
        static u8 edst[1023 * 8];
        unsigned k;
        memset(esrc, 0, sizeof esrc);
        esrc[0x3FF] = 0xF0;
        esrc[0x3FE] = 0x0F;
        esrc[0] = 0xFF;   /* quirk probe: unread */
        font_expand_ega(esrc, edst);
        if (check(edst[0] == 0xFF && edst[1] == 0xFF &&
                  edst[2] == 0x00 && edst[3] == 0x00,
                  "font: ega exp F0")) return 1;
        if (check(edst[8] == 0x00 && edst[9] == 0x00 &&
                  edst[10] == 0xFF && edst[11] == 0xFF,
                  "font: ega exp 0F")) return 1;
        for (k = 16; k < sizeof edst; k++) {
            if (check(edst[k] == 0x00, "font: ega exp zero")) return 1;
        }
    }

    /* Cell addressing (Original: 00D5 010A/011C/01D1). */
    p = font_cell_pos(3, 2, 1);
    if (check(p.x == 16 && p.y_base == 0x140 && p.row_stride == 0xA00,
              "font: cell chunky")) return 1;
    p = font_cell_pos(2, 5, 3);
    if (check(p.x == 5 && p.y_base == 0x3C0 && p.row_stride == 0x140,
              "font: cell plane")) return 1;
    p = font_cell_pos(0, 7, 0);
    if (check(p.x == 7 && p.y_base == 0 && p.row_stride == 0x140,
              "font: cell cga-open")) return 1;

    /* 00D5 argument frame (Original: entry prologue + 2127 color chain +
     * live trap 0x18C75). Trap stack words for the "Return to game" draw:
     * [0x5F34, 0x3858, 0x000E, 0x000C, 0x000F, 0x0000]. */
    {
        static const u16 TRAP_W[6] =
            { 0x5F34, 0x3858, 0x000E, 0x000C, 0x000F, 0x0000 };
        FontArgs00D5 a = font_00d5_parse(TRAP_W);
        if (check(a.str_off == 0x5F34 && a.str_seg == 0x3858,
                  "font: arg farptr")) return 1;
        if (check(a.col == 0x000E && a.row == 0x000C,
                  "font: arg colrow")) return 1;
        if (check(a.fg == 0x000F && a.bg == 0x0000,
                  "font: arg colors")) return 1;
        /* Row math: y_base = 0x140*row (adapter 2); the trap's row 12 ->
         * 0xF00 = pixel row 96 in a 40 B/row plane; x = col bytes. */
        p = font_cell_pos(2, a.col, a.row);
        if (check(p.y_base == 0x0F00u && p.x == 0x000Eu,
                  "font: arg rowmath")) return 1;
        /* GC write-mode-2 program constant (Original: 2251 prologue). */
        if (check(FONT_GC_WRITE_MODE_2 == 0x0205u &&
                  FONT_GC_INDEX_PORT == 0x03CEu,
                  "font: gc consts")) return 1;
    }

    /* Live font table (vendored testdata); SKIP the whole file-backed
     * block when absent. */
    if (!load_live_font()) {
        selftest_skip("font live table + string renders",
                      "btech-c/testdata/font_live.bin");
    } else {
        /* Textbook glyphs, read from the dump's ASCII art independently
         * (row strings, not bytes): 'A' = ..##.... / .####... /
         * ##..##.. x2 / ######.. / ##..##.. x2 / ........ =
         * 30 78 CC CC FC CC CC 00; ':' = blank / two-dot pairs =
         * 00 30 30 00 00 30 30 00; space = all zero. */
        static const u8 A_WANT[8] =
            { 0x30, 0x78, 0xCC, 0xCC, 0xFC, 0xCC, 0xCC, 0x00 };
        static const u8 COLON_WANT[8] =
            { 0x00, 0x30, 0x30, 0x00, 0x00, 0x30, 0x30, 0x00 };
        static const u8 ZEROS8[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        static const u8 *STRS[2] = { (const u8 *)"C-Bills:",
                                     (const u8 *)"Jason" };
        int s, rr, cc;
        if (check(memcmp(f_live + 0x41u * 8u, A_WANT, 8) == 0,
                  "font: live A")) return 1;
        if (check(memcmp(f_live + 0x3Au * 8u, COLON_WANT, 8) == 0,
                  "font: live colon")) return 1;
        if (check(memcmp(f_live + 0x20u * 8u, ZEROS8, 8) == 0,
                  "font: live space")) return 1;
        /* Low-1024 FNV (recovered mapping, 2048 B file, 771 nonzero). */
        if (check(s_fnv(f_live, 1024) == 0xdaf6074du,
                  "font: live fnv")) return 1;
        /* High 1024 must be zeros (no 2CF7 expansion on this boot). */
        for (rr = 0; rr < 1024; rr++) {
            if (check(f_live[1024 + rr] == 0, "font: live high zero"))
                return 1;
        }
        /* Render real strings with the vendored table (chunky 22A5).
         * Structural checks here (width/stride/determinism); exact
         * C-vs-Python byte compare lives in render_diff.py. */
        for (s = 0; s < 2; s++) {
            const u8 *str = STRS[s];
            size_t len = strlen((const char *)str);
            size_t k;
            memset(f_dst, 0xA5, sizeof f_dst);
            for (k = 0; k < len; k++)
                font_blit8_chunky(f_dst, (u16)(k * 8u), font_table,
                                   str[k], 15, 0);
            /* Glyph row stride: second row of first char at +320. */
            if (check(f_dst[320] ==
                      ((font_table[font_glyph_off(str[0]) + 1u] & 0x80u) ?
                       15 : 0), "font: live stride")) return 1;
            /* Determinism: re-render over the same buffer, identical. */
            {
                static u8 f_again[8192];
                memset(f_again, 0xA5, sizeof f_again);
                for (k = 0; k < len; k++)
                    font_blit8_chunky(f_again, (u16)(k * 8u), font_table,
                                       str[k], 15, 0);
                if (check(memcmp(f_dst, f_again, len * 8u + 7u * 320u) == 0,
                          "font: live determinism")) return 1;
            }
        }
        /* Perturbation on a COPY of the table: flip one bit of glyph 'A'
         * row 4 (0x7E -> 0x7F); the 'A' render must gain exactly 1 px. */
        {
            u8 mod[8];
            int diff = 0;
            memcpy(mod, f_live + 0x41u * 8u, 8);
            mod[4] ^= 0x01u;
            memcpy(f_tab, f_live, 1024);
            memcpy(f_tab + 0x41u * 8u, mod, 8);
            font_blit8_chunky(f_dst, 0, f_live, 0x41, 15, 0);
            font_blit8_chunky(f_dst, 4096, f_tab, 0x41, 15, 0);
            for (rr = 0; rr < 8; rr++)
                for (cc = 0; cc < 8; cc++)
                    if (f_dst[rr * 320 + cc] !=
                        f_dst[4096 + rr * 320 + cc])
                        diff++;
            if (check(diff == 1, "font: glyph perturb 1px")) return 1;
        }
        /* 2251 call shape on live glyphs (fg=1/bg=0 per-plane model):
         * render "East" (E/a/s/t at x=0..3, y_base=0); rows hand-checked
         * against the dump (E:fe 62 68 78 68 62 fe 00 / a:00 00 78 0c 7c
         * cc 76 00 / s:00 00 7c c0 78 0c f8 00 / t:10 30 7c 30 30 34
         * 18 00). Di composition x_col + y_base per the 2251 prologue. */
        {
            static const u8 EAST_WANT[4][4] = {
                { 0xFE, 0x00, 0x00, 0x10 },
                { 0x68, 0x78, 0x7C, 0x7C },
                { 0x68, 0x7C, 0x78, 0x30 },
                { 0xFE, 0x76, 0xF8, 0x18 },
            };
            const char *ew = "East";
            size_t k;
            memset(f_dst, 0xA5, sizeof f_dst);
            for (k = 0; k < 4; k++)
                font_blit8_2251(f_dst, font_table, (u8)ew[k],
                                 (u16)k, 0, 1, 0);
            if (check(f_dst[0] == 0xFE && f_dst[1] == 0x00 &&
                      f_dst[2] == 0x00 && f_dst[3] == 0x10,
                      "font: 2251 east r0")) return 1;
            if (check(f_dst[2 * 0x28] == 0x68 && f_dst[2 * 0x28 + 1] == 0x78 &&
                      f_dst[2 * 0x28 + 2] == 0x7C && f_dst[2 * 0x28 + 3] == 0x7C,
                      "font: 2251 east r2")) return 1;
            if (check(f_dst[4 * 0x28] == 0x68 && f_dst[4 * 0x28 + 1] == 0x7C &&
                      f_dst[4 * 0x28 + 2] == 0x78 && f_dst[4 * 0x28 + 3] == 0x30,
                      "font: 2251 east r4")) return 1;
            if (check(f_dst[6 * 0x28] == 0xFE && f_dst[6 * 0x28 + 1] == 0x76 &&
                      f_dst[6 * 0x28 + 2] == 0xF8 && f_dst[6 * 0x28 + 3] == 0x18,
                      "font: 2251 east r6")) return 1;
            if (check(memcmp(&f_dst[2 * 0x28], EAST_WANT[1], 4) == 0 &&
                      memcmp(&f_dst[4 * 0x28], EAST_WANT[2], 4) == 0,
                      "font: 2251 east rows")) return 1;
            /* "Jason" row 0 (J:1E 0c ...): 1E 00 00 00 00. */
            memset(f_dst, 0xA5, sizeof f_dst);
            {
                const char *jw = "Jason";
                for (k = 0; k < 5; k++)
                    font_blit8_2251(f_dst, font_table, (u8)jw[k],
                                     (u16)k, 0, 1, 0);
            }
            if (check(f_dst[0] == 0x1E && f_dst[1] == 0x00 &&
                      f_dst[2] == 0x00 && f_dst[3] == 0x00 &&
                      f_dst[4] == 0x00, "font: 2251 jason r0")) return 1;
            /* Color perturbation: fg 1->0 over "East" changes exactly
             * the ink pixels (popcount of the 4 glyphs = 85, counted
             * independently with plain code below). Pixel-level diff. */
            {
                int pxdiff = 0, pc = 0, rr2, cc2;
                size_t b;
                const char *ew2 = "East";
                static u8 f_b[8192];
                memset(f_dst, 0xA5, sizeof f_dst);
                for (k = 0; k < 4; k++)
                    font_blit8_2251(f_dst, font_table, (u8)ew2[k],
                                     (u16)k, 0, 1, 0);
                memset(f_b, 0xA5, sizeof f_b);
                for (k = 0; k < 4; k++)
                    font_blit8_2251(f_b, font_table, (u8)ew2[k],
                                     (u16)k, 0, 0, 0);
                for (rr2 = 0; rr2 < 8; rr2++) {
                    for (cc2 = 0; cc2 < 4 * 8; cc2++) {
                        u8 a = (u8)((f_dst[(size_t)rr2 * 0x28u +
                                           (size_t)(cc2 / 8)] >>
                                     (unsigned)(7 - (cc2 % 8))) & 1u);
                        u8 bb = (u8)((f_b[(size_t)rr2 * 0x28u +
                                           (size_t)(cc2 / 8)] >>
                                     (unsigned)(7 - (cc2 % 8))) & 1u);
                        if (a != bb)
                            pxdiff++;
                    }
                }
                for (k = 0; k < 4; k++) {
                    const u8 *g = f_live + (size_t)(ew2[k] & 0x7F) * 8u;
                    for (b = 0; b < 8; b++) {
                        u8 v = g[b];
                        while (v) {
                            pc += (int)(v & 1u);
                            v >>= 1;
                        }
                    }
                }
                if (check(pc == 85, "font: east popcount")) return 1;
                if (check(pxdiff == pc && pxdiff == 85,
                          "font: color perturb ink")) return 1;
            }
        }
    }
    return 0;
}

/* --- Phase B scene: HARNESS buffers + capture-file vectors --- */
static u8 s_stage[SCENE_STAGING_LEN];
static u8 s_stage2[SCENE_STAGING_LEN];
static u8 s_px[SCENE_FRAME_N];
static u8 s_px2[SCENE_FRAME_N];
static u8 s_ac00[SCENE_AC00_LEN];
static u8 s_base[SCENE_AC00_LEN];
static u8 s_a000[SCENE_A000_LEN];
static u8 s_ppm[200000];

/* The 10 static captures (PLAN.md Phase B gate set). */
static const char *s_scenes[10] = {
    "map_game5_start", "map_game5_rigged", "hospital_interior",
    "hospital_exit", "hospital_interior2", "armor_interior",
    "armor_entry", "armor_settled", "mechitlube_interior", "hospital_entry"
};

/* Open a render-capture file (HARNESS helper, not ported behavior).
 * Tries --workdir DIR/renders/, CWD layouts, exe-dir fallback (same pattern
 * as open_repo_file), then the canonical scratch tree. Returns NULL when
 * the capture set is absent (fresh clone): callers SKIP, never fail. */
static FILE *open_render_file(const char *name)
{
    static const char *cwdpfx[2] = { "renders/", "../renders/" };
    static const char *exepfx[3] = { "renders/", "../../renders/",
                                     "../../../renders/" };
    static const char *absdir = "/mnt/data/opencode/renders/";
    char path[1024];
    size_t i;
    FILE *f = NULL;
    char *base;
    if (g_workdir[0]) {
        size_t lw = strlen(g_workdir), ln = strlen(name);
        /* Bounded join (see open_repo_file): overlong skipped, not cut. */
        if (lw + 9u + ln + 1u <= sizeof path) {
            size_t k = 0;
            memcpy(path + k, g_workdir, lw); k += lw;
            memcpy(path + k, "/renders/", 9u); k += 9u;
            memcpy(path + k, name, ln); k += ln;
            path[k] = '\0';
            f = fopen(path, "rb");
            if (f)
                return f;
        }
    }
    for (i = 0; i < 2 && !f; i++) {
        snprintf(path, sizeof path, "%s%s", cwdpfx[i], name);
        f = fopen(path, "rb");
    }
    if (f)
        return f;
    base = SDL_GetBasePath();
    if (base) {
        for (i = 0; i < 3 && !f; i++) {
            size_t lb = strlen(base), le = strlen(exepfx[i]), ln = strlen(name);
            size_t k = 0;
            if (lb + le + ln + 1 > sizeof path)
                continue;
            memcpy(path + k, base, lb); k += lb;
            memcpy(path + k, exepfx[i], le); k += le;
            memcpy(path + k, name, ln); k += ln;
            path[k] = '\0';
            f = fopen(path, "rb");
        }
        SDL_free(base);
    }
    if (f)
        return f;
    {
        size_t la = strlen(absdir), ln = strlen(name);
        if (la + ln + 1 <= sizeof path) {
            memcpy(path, absdir, la);
            memcpy(path + la, name, ln + 1u);
            f = fopen(path, "rb");
        }
    }
    return f;
}

/* FNV-1a 32-bit (HARNESS fingerprint, mirrors r2_fnv). */
static u32 s_fnv(const u8 *d, size_t n)
{
    u32 h = 0x811c9dc5u;
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= d[i];
        h *= 0x01000193u;
    }
    return h;
}

static int selftest_scene(void)
{
    /* In-code nibble vectors (independent hand computation):
     * byte 0x77 -> pixels (7,7); 0x41 -> (4,1); 0xF0 -> (15,0).
     * (Full-size buffers: unpack/pack always walk the whole frame.) */
    static const u8 NIB_PX[8] = { 7, 7, 4, 1, 15, 0, 0, 15 };
    int i, y, x, t;

    memset(s_stage, 0, sizeof s_stage);
    s_stage[0] = 0x77; s_stage[1] = 0x41;
    s_stage[2] = 0xF0; s_stage[3] = 0x0F;
    scene_unpack(s_stage, s_px);
    if (check(memcmp(s_px, NIB_PX, 8) == 0, "scene: unpack spots")) return 1;
    scene_pack(s_px, s_stage2);
    if (check(memcmp(s_stage2, s_stage, sizeof s_stage) == 0,
              "scene: pack round")) return 1;

    /* DAC table: cross-check EGA half against types.h + spots.
     * 0x3E -> yellow (15,255,255); 0x17 -> white; 0x00/0xFF -> black. */
    for (i = 0; i < 16; i++) {
        if (check(scene_dac_ega[i][0] == EGA_PALETTE[i][0] &&
                  scene_dac_ega[i][1] == EGA_PALETTE[i][1] &&
                  scene_dac_ega[i][2] == EGA_PALETTE[i][2],
                  "scene: dac ega xcheck")) return 1;
    }
    {
        u8 idx[4] = { 0x3E, 0x17, 0x00, 0xFF };
        u8 rgb[12];
        scene_dac_apply(idx, rgb, 4);
        if (check(rgb[0] == 255 && rgb[1] == 255 && rgb[2] == 85,
                  "scene: dac 3E yellow")) return 1;
        if (check(rgb[3] == 255 && rgb[4] == 255 && rgb[5] == 255,
                  "scene: dac 17 white")) return 1;
        if (check(rgb[6] == 0 && rgb[7] == 0 && rgb[8] == 0,
                  "scene: dac 00 black")) return 1;
        if (check(rgb[9] == 0 && rgb[10] == 0 && rgb[11] == 0,
                  "scene: dac FF black")) return 1;
    }
    /* DAC full-table FNV (recovered mapping, 10-scene identical). */
    {
        u8 full[768];
        for (i = 0; i < 256; i++) {
            u8 e = scene_dac_idx[i];
            full[3u * (size_t)i] = scene_dac_ega[e][0];
            full[3u * (size_t)i + 1u] = scene_dac_ega[e][1];
            full[3u * (size_t)i + 2u] = scene_dac_ega[e][2];
        }
        if (check(s_fnv(full, sizeof full) == 0xf493a475u,
                  "scene: dac fnv")) return 1;
    }

    /* Bit expand: mask 0xF0 -> first 4 fg then 4 bg. */
    {
        u8 plane[40];
        u8 out[320];
        memset(plane, 0, sizeof plane);
        plane[0] = 0xF0;
        scene_expand_bits(plane, out, 1, 9, 2);
        for (x = 0; x < 4; x++) {
            if (check(out[x] == 9, "scene: expand fg")) return 1;
        }
        for (; x < 8; x++) {
            if (check(out[x] == 2, "scene: expand bg")) return 1;
        }
    }

    /* File vectors over the 10 captures; SKIP as a block when absent. */
    {
        char name[64];
        FILE *f;
        snprintf(name, sizeof name, "%s/staging.bin", s_scenes[0]);
        f = open_render_file(name);
        if (!f) {
            selftest_skip("scene file vectors (staging/AC00/DAC)",
                          "/mnt/data/opencode/renders/<scene>/");
        } else {
            fclose(f);
            for (t = 0; t < 10; t++) {
                size_t n;
                /* Staging round-trip must be byte-exact. */
                snprintf(name, sizeof name, "%s/staging.bin", s_scenes[t]);
                f = open_render_file(name);
                if (!f || fread(s_stage, 1, sizeof s_stage, f) !=
                    sizeof s_stage) {
                    if (f) fclose(f);
                    fprintf(stderr, "selftest: scene: cannot read %s\n", name);
                    return 1;
                }
                fclose(f);
                scene_unpack(s_stage, s_px);
                scene_pack(s_px, s_stage2);
                if (check(memcmp(s_stage, s_stage2, sizeof s_stage) == 0,
                          "scene: staging round-trip")) return 1;
                /* Spot: map/hospital staging head nibble is 7 (light gray
                 * fill 0x77); armor head is 0xCC; lube head is 0x55. */
                if (check(s_stage[0] == 0x77 || s_stage[0] == 0xCC ||
                          s_stage[0] == 0x55, "scene: staging head")) return 1;
                /* File-backed perturbation on scene 0's real bytes: flip
                 * one staging byte in a COPY; only its tile may change. */
                if (t == 0) {
                    int diff = 0, dtx = -1, dty = -1;
                    memcpy(s_stage2, s_stage, sizeof s_stage);
                    /* ^0xFF always changes both nibbles (2 pixels). */
                    s_stage2[100] ^= 0xFF;
                    scene_unpack(s_stage, s_px);
                    scene_unpack(s_stage2, s_px2);
                    for (y = 0; y < 200; y++) {
                        for (x = 0; x < 320; x++) {
                            if (s_px[y * 320 + x] != s_px2[y * 320 + x]) {
                                diff++;
                                dtx = x / 16;
                                dty = y / 16;
                            }
                        }
                    }
                    /* Byte 100 = pixels 200,201 = (x 200..201, y 0):
                     * tile (12,0). */
                    if (check(diff == 2, "scene: file perturb 2px")) return 1;
                    if (check(dtx == 12 && dty == 0,
                              "scene: file perturb tile")) return 1;
                }
                /* DAC-mapped a000 top must equal the screenshot PPM top. */
                snprintf(name, sizeof name, "%s/a000.bin", s_scenes[t]);
                f = open_render_file(name);
                if (!f || fread(s_a000, 1, sizeof s_a000, f) !=
                    sizeof s_a000) {
                    if (f) fclose(f);
                    fprintf(stderr, "selftest: scene: cannot read %s\n", name);
                    return 1;
                }
                fclose(f);
                snprintf(name, sizeof name, "%s/screenshot.ppm", s_scenes[t]);
                f = open_render_file(name);
                if (!f) {
                    fprintf(stderr, "selftest: scene: cannot read %s\n", name);
                    return 1;
                }
                n = fread(s_ppm, 1, sizeof s_ppm, f);
                fclose(f);
                {
                    /* P6 header ends at "255\n"; pixels follow. */
                    size_t h = 0, k = 0;
                    int ok = 0;
                    for (h = 0; h + 4 < n; h++) {
                        if (s_ppm[h] == '2' && s_ppm[h + 1] == '5' &&
                            s_ppm[h + 2] == '5' && s_ppm[h + 3] == '\n') {
                            h += 4;
                            ok = 1;
                            break;
                        }
                    }
                    if (check(ok && n - h >= SCENE_A000_LEN * 3u,
                              "scene: ppm shape")) return 1;
                    for (k = 0; k < SCENE_A000_LEN; k++) {
                        u8 e = scene_dac_idx[s_a000[k]];
                        if (check(s_ppm[h + 3u * k] == scene_dac_ega[e][0] &&
                                  s_ppm[h + 3u * k + 1u] ==
                                      scene_dac_ega[e][1] &&
                                  s_ppm[h + 3u * k + 2u] ==
                                      scene_dac_ega[e][2],
                                  "scene: dac top-frame")) return 1;
                    }
                }
                /* AC00 shared block [0,2940): byte-identical across all
                 * scenes except hospital_exit's single blink bit (byte
                 * 2930: 0x0F vs 0x0A, documented dynamic bit). This is a
                 * staticity gate on the composition plane, NOT a text
                 * gate (the plane holds tile stripes, not text pixels). */
                snprintf(name, sizeof name, "%s/ac00.bin", s_scenes[t]);
                f = open_render_file(name);
                if (!f || fread(s_ac00, 1, sizeof s_ac00, f) !=
                    sizeof s_ac00) {
                    if (f) fclose(f);
                    fprintf(stderr, "selftest: scene: cannot read %s\n", name);
                    return 1;
                }
                fclose(f);
                if (t == 0) {
                    memcpy(s_base, s_ac00, sizeof s_base);
                } else {
                    size_t k;
                    for (k = 0; k < 2940u; k++) {
                        int dyn = (t == 3 && k == 2930u);
                        if (s_ac00[k] == s_base[k])
                            continue;
                        if (dyn && s_ac00[k] == 0x0A && s_base[k] == 0x0F)
                            continue;
                        fprintf(stderr,
                            "selftest: scene: menu byte %u differs "
                            "(scene %s)\n", (unsigned)k, s_scenes[t]);
                        return 1;
                    }
                }
            }
        }
    }

    /* Perturbation: flip one staging byte in a COPY; the unpacked render
     * must change in exactly the 2 pixels of that byte, inside one tile.
     * In-code vector first (synthetic buffer). */
    {
        int diff = 0, dtx = -1, dty = -1;
        memset(s_stage, 0x11, sizeof s_stage);
        scene_unpack(s_stage, s_px);
        memcpy(s_stage2, s_stage, sizeof s_stage);
        s_stage2[5000] ^= 0xFF;
        scene_unpack(s_stage2, s_px2);
        for (y = 0; y < 200; y++) {
            for (x = 0; x < 320; x++) {
                if (s_px[y * 320 + x] != s_px2[y * 320 + x]) {
                    diff++;
                    dtx = x / 16;
                    dty = y / 16;
                }
            }
        }
        /* Byte 5000 = pixels 10000,10001 = (x 80..81, y 31): tile (5,1). */
        if (check(diff == 2, "scene: perturb 2px")) return 1;
        if (check(dtx == 5 && dty == 1, "scene: perturb tile")) return 1;
    }
    return 0;
}

/* HARNESS: render a string with the vendored live font (chunky 22A5,
 * fg=15, bg=0) into OUT.bin ((len*8) x 8 raw chunky bytes). Returns 0 ok,
 * 1 on I/O error or missing font file. */
static int render_text_file(const char *str, const char *outpath)
{
    FILE *f;
    size_t len, k;
    /* 320-wide canvas (faithful 22A5 stride); compacted on write. */
    static u8 tbuf[8 * 320];
    if (!load_live_font()) {
        fprintf(stderr, "render-text: cannot load vendored font\n");
        return 1;
    }
    len = strlen(str);
    if (len == 0 || len > 40) {
        fprintf(stderr, "render-text: bad string length\n");
        return 1;
    }
    memset(tbuf, 0, sizeof tbuf);
    for (k = 0; k < len; k++)
        font_blit8_chunky(tbuf, (u16)(k * 8u), font_table,
                           (u8)str[k], 15, 0);
    f = fopen(outpath, "wb");
    if (!f) {
        fprintf(stderr, "render-text: cannot write %s\n", outpath);
        return 1;
    }
    /* 8 rows of len*8 bytes (320-stride render collapsed per row). */
    for (k = 0; k < 8; k++) {
        if (fwrite(tbuf + k * 320u, 1, len * 8u, f) != len * 8u) {
            fclose(f);
            return 1;
        }
    }
    fclose(f);
    return 0;
}

/* HARNESS: decode ANM clip NAME (O15 / 15) through frame N and write a
 * 320x200 PPM with that frame drawn at the verified O15 position (8,8).
 * Library-only use of anm.c; no SDL init, no loop wiring. */
static int render_anm_cli(const char *name, int frame, const char *outpath)
{
    static u8 filebuf[65536];
    AnmFile f;
    AnmStream st;
    int index, k;
    size_t consumed;
    if (!name || !outpath || frame < 0) {
        fprintf(stderr, "render-anm: need --render-anm NAME --frame N --out FILE\n");
        return 1;
    }
    index = atoi((name[0] == 'O' || name[0] == 'o') ? name + 1 : name);
    if (!anm_load_index(&f, index, filebuf, sizeof filebuf)) {
        fprintf(stderr, "render-anm: cannot load O%d.ANM (pass --workdir?)\n",
                index);
        return 1;
    }
    anm_stream_init(&st, &f);
    for (k = 0; k <= frame; k++) {
        if (!anm_stream_next(&st, &consumed)) {
            fprintf(stderr, "render-anm: O%d.ANM has no frame %d\n",
                    index, frame);
            return 1;
        }
    }
    memset(g_fb, 0, sizeof g_fb);
    anm_draw_frame(g_fb, SCREEN_W, SCREEN_H, st.frame, ANM_DRAW_X, ANM_DRAW_Y);
    if (render_save_ppm(outpath) != 0) {
        fprintf(stderr, "render-anm: cannot write %s\n", outpath);
        return 1;
    }
    return 0;
}

/* --- Ring 4a BLD interpreter core (library only, headless replay) ---
 * HARNESS (not ported behavior). Replays all 26 shipped BLD scripts from
 * _ip=0 with default staged inputs (menu index 0, Yes/No default Yes) and a
 * 100k step cap. Files are staged through bld_load_raw: raw[0..1] is the
 * 2-byte LE payload length (== filesize-2 for all 26), raw[2..2+plen] is
 * copied/decrypted at staged offset BLD_BASE=0xA0, so bytecode _ip=0 is
 * raw file offset 2 (original 3092:00A0 base), NOT raw offset 0xA0.
 * Expectations pin the corrected default walk per file:
 *   HALT_FF (20) — normal STOP; HALT_LOOP (6: CITADEL, COMSTAR, HOSPITAL,
 *     LOUNGE, MAYOR, REPAIR) — revisited an F9/F6 prompt with an identical
 *     snapshot (original waits for input; open exit). No ERR_OOB pins remain
 *     after the loader fix (the three old OOB pins were raw-0xA0 artifacts);
 *     explicit harness OOB boundaries are still covered by synthetic tests.
 * FNV(text) runs over flushed segments joined by '\n'; FNV(trace) over the
 * raw trace bytes. The old pins produced by decrypting raw offset 0xA0 (and
 * thus starting every script at payload offset 0x9E, mid-sentence) are
 * obsolete; corrected streams start FE 06 FD FA 00 FC... and expose the F3
 * table-base bug fixed in bld.c (Reko 0FDC:0311: base is op+2, not op+1).
 * INSTRUCT and FROB read as clean English matching the live screenshots;
 * COMSTAR now opens "You are standing in the entry hall..." (the old
 * mid-stream "mmunication equipment" quirk was the wrong base). */
static u8 bld_filebuf[32768];   /* raw on-disk file */
static u8 bld_copybuf[32768];   /* raw perturbed copy */
static u8 bld_imgbuf[32768];    /* staged image (payload at BLD_BASE) */
static u8 bld_copyimg[32768];   /* staged perturbed image */
static BldState bld_st;

static const char *bld_stname(BldStatus s)
{
    switch (s) {
    case BLD_HALT_FF: return "HALT_FF";
    case BLD_HALT_END: return "HALT_END";
    case BLD_ERR_NULL: return "ERR_NULL";
    case BLD_ERR_TRUNC: return "ERR_TRUNC";
    case BLD_ERR_OOB: return "ERR_OOB";
    case BLD_ERR_STEPS: return "ERR_STEPS";
    case BLD_ERR_OVERFLOW: return "ERR_OVERFLOW";
    case BLD_HALT_LOOP: return "HALT_LOOP";
    case BLD_YIELD_TEXT: return "YIELD_TEXT";
    case BLD_YIELD_INPUT: return "YIELD_INPUT";
    case BLD_YIELD_DISPATCH: return "YIELD_DISPATCH";
    }
    return "?";
}

/* HARNESS staged inputs: menu index 1 / answer No (divergence twins). */
static int bld_menu_1(void *ctx, u8 menu_id)
{
    (void)ctx; (void)menu_id;
    return 1;
}

static int bld_answer_no(void *ctx)
{
    (void)ctx;
    return 0;
}

/* HARNESS staged menu-index source with call-count probe (F9 tests). */
typedef struct {
    int idx;
    int calls;
} BldMenuSel;

static int bld_menu_sel(void *ctx, u8 menu_id)
{
    BldMenuSel *sel = (BldMenuSel *)ctx;
    (void)menu_id;
    sel->calls++;
    return sel->idx;
}

/* HARNESS counting twins: prove F6/F9 callbacks are not consumed on the
 * BLD_YIELD_INPUT return, only on the following bld_resume. */
typedef struct {
    int menu_calls;
    int yesno_calls;
} BldCbCounts;

static int bld_menu_1_count(void *ctx, u8 menu_id)
{
    BldCbCounts *c = (BldCbCounts *)ctx;
    (void)menu_id;
    c->menu_calls++;
    return 1;
}

static int bld_answer_no_count(void *ctx)
{
    BldCbCounts *c = (BldCbCounts *)ctx;
    c->yesno_calls++;
    return 0;
}

static int bld_menu_0_count(void *ctx, u8 menu_id)
{
    BldCbCounts *c = (BldCbCounts *)ctx;
    (void)menu_id;
    c->menu_calls++;
    return 0;
}

static int bld_answer_yes_count(void *ctx)
{
    BldCbCounts *c = (BldCbCounts *)ctx;
    c->yesno_calls++;
    return 1;
}

static BldState bld_res_st;
static char bld_yieldbuf[BLD_TEXT_CAP];

/* HARNESS: drive a resumable replay to a terminal status, collecting every
 * yielded text slice in order. Returns the terminal status. */
static BldStatus bld_resume_walk(const u8 *img, size_t len, BldState *st,
                                 int step_cap, char *yielded,
                                 size_t *yielded_len, int *yield_count)
{
    BldStatus s;
    int guard = 0;
    *yielded_len = 0;
    if (yield_count)
        *yield_count = 0;
    s = bld_run_yield(img, len, st, step_cap);
    while (s == BLD_YIELD_TEXT || s == BLD_YIELD_INPUT) {
        if (guard++ >= 100000)
            return BLD_ERR_STEPS;
        if (s == BLD_YIELD_TEXT) {
            size_t off = st->yield_text_off;
            size_t n = st->yield_text_len;
            if (off > st->text_len || n > st->text_len - off ||
                *yielded_len + n > BLD_TEXT_CAP)
                return BLD_ERR_OVERFLOW;
            if (n > 0)
                memcpy(yielded + *yielded_len, st->text + off, n);
            *yielded_len += n;
        } else if (st->yield_text_len != 0) {
            return BLD_ERR_OVERFLOW;
        }
        if (yield_count)
            (*yield_count)++;
        s = bld_resume(img, len, st, step_cap);
    }
    return s;
}

/* HARNESS: bounded substring search inside a byte buffer. */
static int buf_has(const char *buf, size_t len, const char *sub)
{
    size_t n = strlen(sub), i;
    if (n == 0 || n > len)
        return 0;
    for (i = 0; i + n <= len; i++) {
        if (memcmp(buf + i, sub, n) == 0)
            return 1;
    }
    return 0;
}

/* HARNESS: bounded substring search inside the trace buffer. */
static int bld_trace_has(const BldState *st, const char *sub)
{
    return buf_has(st->trace, st->trace_len, sub);
}

/* HARNESS: bounded substring search inside the text stream. */
static int bld_text_has(const BldState *st, const char *sub)
{
    return buf_has(st->text, st->text_len, sub);
}

static size_t bld_load(const char *name)
{
    char rel[64];
    FILE *f;
    size_t n = 0;
    snprintf(rel, sizeof rel, "original/bld/%s.BLD", name);
    f = open_repo_file(rel);
    if (!f)
        return 0;
    n = fread(bld_filebuf, 1, sizeof bld_filebuf, f);
    fclose(f);
    return n;
}

/* The 26 pinned BLD replays (halt kind + FNV of the legacy text and trace
 * streams). Runs from selftest_bld (loud = 1: the missing-data skip) and
 * from the roster W1 group (loud = 0: the pins must stay unchanged after
 * the capacity/active split). Returns 0 = all pins passed, 2 = original/bld
 * absent, 1 = mismatch. */
static int bld_replay_pins(int loud)
{
    /* name, expected status, FNV(text), FNV(trace). */
    static const struct {
        const char *name;
        BldStatus want;
        u32 text_fnv;
        u32 trace_fnv;
    } FILES[26] = {
        /* ARENA: opening text, F7 27 skip, F6 Yes->027B, F5 1D, F7 10 skip, FF. */
        { "ARENA", BLD_HALT_FF, 0x2d7a387cu, 0x94d346c3u },
        /* ARMOR: F9 0C->00EF, F8/F2/FB/F5 0A, FF. */
        { "ARMOR", BLD_HALT_FF, 0xdb8bd432u, 0xa4701ec1u },
        /* BARRACK2: F5 0E, F7 0E not-taken, F2/FB/FF. */
        { "BARRACK2", BLD_HALT_FF, 0x32a3ea17u, 0x46e50e22u },
        /* BARRACKS: opening text + F9 13->0BA9, FF. */
        { "BARRACKS", BLD_HALT_FF, 0x2889ccb5u, 0xcd7c09dfu },
        /* CITADEL: F9 08->00EA, F3 06->00F3, F8/F7 cycle: LOOP. */
        { "CITADEL", BLD_HALT_LOOP, 0x54ffc9ccu, 0x5856f910u },
        /* CLOTHES: F7 skips, F9 1D->0161, EF 35 skip, FF. */
        { "CLOTHES", BLD_HALT_FF, 0xbe1a58b2u, 0xe0776751u },
        /* COMSTAR: opening text, F9 0A->01B6, F5 06, F9 cycle: LOOP. */
        { "COMSTAR", BLD_HALT_LOOP, 0x57626806u, 0x7245ccb7u },
        /* ENDMECH: F4 3F=1, F2/FB, F5 2D, F8/FD/FC, FF. */
        { "ENDMECH", BLD_HALT_FF, 0x7dd0ecadu, 0x797d21f0u },
        /* ENTRANCE: F7 0x32 not-taken, F2/FB/FF. */
        { "ENTRANCE", BLD_HALT_FF, 0x40ee3a3cu, 0xe87e9cdbu },
        /* FINDIT: linear text (FC/F2/FB) + FF. */
        { "FINDIT", BLD_HALT_FF, 0x7aa25a12u, 0xf9ea3205u },
        /* FROB: opening, F9 23->0091, F9 24->02BB, F5 0E, F6 Yes->0695, FF. */
        { "FROB", BLD_HALT_FF, 0xafc1a855u, 0xcff28149u },
        /* GARAGE: F7 skips, F8->02C6, F5 11, F4 18=01, FF. */
        { "GARAGE", BLD_HALT_FF, 0xb0a2f233u, 0x1a8c76d1u },
        /* HOSPITAL: opening, F5 0A, ED 06/01 not-taken, F9 cycle: LOOP. */
        { "HOSPITAL", BLD_HALT_LOOP, 0x4e42b342u, 0x6b6b4231u },
        /* HUT: opening, linear quiz text, ED gates not-taken, FF. */
        { "HUT", BLD_HALT_FF, 0xa51e2b55u, 0x6dd5de71u },
        /* INSTRUCT: opening note text (F2/FB/FD/FC) + FF. */
        { "INSTRUCT", BLD_HALT_FF, 0x51a4cdadu, 0xc1851ec3u },
        /* JAIL: F5 0E, F7 skips, F8/F2/FB, FF. */
        { "JAIL", BLD_HALT_FF, 0xa8207a41u, 0x25c58eb9u },
        /* LOUNGE: opening, F9 18->00B6, F5 0C, F8 ->0000 restarts: LOOP. */
        { "LOUNGE", BLD_HALT_LOOP, 0x8c7eac07u, 0x2280d1f3u },
        /* MAYOR: F7 skip, F4 2B=1, F5 0E, F8->0106, loop: LOOP. */
        { "MAYOR", BLD_HALT_LOOP, 0x0d3fda9fu, 0xaff00497u },
        /* PARTY: F5 0E, F7 skips, F2/FB/F7 1E, FF. */
        { "PARTY", BLD_HALT_FF, 0x321c8769u, 0x898954b7u },
        /* REPAIR: opening, F9 15->0C1A, F5 0E/10, F7 cycle: LOOP. */
        { "REPAIR", BLD_HALT_LOOP, 0x88af1062u, 0xa4fce89au },
        /* THEATER: F6 Yes->0085, EF 5 skip, F2/FB/FF. */
        { "THEATER", BLD_HALT_FF, 0x54fb0ebau, 0x279f704au },
        /* TRAINING: opening, F7/F8->012B, F3 00->015C, F8->01B1, FF. */
        { "TRAINING", BLD_HALT_FF, 0xec9bc5abu, 0x3a8baee2u },
        /* VIEWDISK: linear damaged-disk text (FC/F2/FB) + FF. */
        { "VIEWDISK", BLD_HALT_FF, 0xfe1d6b7du, 0x8e8fa39eu },
        /* WEAPON: opening, F9 1E->00E8, F5 0A, F9 0F->16D5 FF, FF. */
        { "WEAPON", BLD_HALT_FF, 0x18ff79adu, 0xf860e723u },
        /* WEAPON2: F9 1E->01CB, F2/FB/E4 chars, FF. */
        { "WEAPON2", BLD_HALT_FF, 0xc1620ea1u, 0x27c9c732u },
        /* WINSCENE: EA pairs, F2/FB/FD/FC, FF. */
        { "WINSCENE", BLD_HALT_FF, 0xb91fcbe6u, 0x8bf73253u },
    };
    int i;
    size_t n, staged;

    /* The whole file-backed block is skipped when original/bld/ is absent
     * (fresh clone): the dir holds all 26 files, so one probe suffices. */
    n = bld_load("INSTRUCT");
    if (n == 0) {
        if (loud)
            selftest_skip("ring4a BLD replays", "original/bld/INSTRUCT.BLD");
        return 2;
    }
    for (i = 0; i < 26; i++) {
        BldStatus s;
        u32 ft, fr;
        n = bld_load(FILES[i].name);
        if (n == 0) {
            fprintf(stderr, "selftest: bld: missing %s.BLD\n",
                    FILES[i].name);
            return 1;
        }
        staged = bld_load_raw(bld_imgbuf, sizeof bld_imgbuf,
                              bld_filebuf, n);
        if (check(staged != 0, "bld: stage")) return 1;
        bld_state_reset(&bld_st);
        s = bld_run(bld_imgbuf, staged, &bld_st, 100000);
        if (check(s == FILES[i].want, "bld: halt kind")) {
            fprintf(stderr, "selftest: bld: %s: got %s want %s\n",
                    FILES[i].name, bld_stname(s),
                    bld_stname(FILES[i].want));
            return 1;
        }
        ft = bld_fnv((const u8 *)bld_st.text, bld_st.text_len);
        fr = bld_fnv((const u8 *)bld_st.trace, bld_st.trace_len);
        if (check(ft == FILES[i].text_fnv, "bld: text fnv")) {
            fprintf(stderr, "selftest: bld: %s: text fnv %08x want %08x\n",
                    FILES[i].name, ft, FILES[i].text_fnv);
            return 1;
        }
        if (check(fr == FILES[i].trace_fnv, "bld: trace fnv")) {
            fprintf(stderr, "selftest: bld: %s: trace fnv %08x want %08x\n",
                    FILES[i].name, fr, FILES[i].trace_fnv);
            return 1;
        }
    }
    return 0;
}

static int selftest_bld(void)
{
    size_t n, staged;

    /* Loader API synthetic checks (run even when original/bld is absent).
     * Verified raw bytes: raw[2..7] = ee c6 eb ea c0 ec decrypt to the
     * canonical payload prologue FE 06 FD FA 00 FC; prefix = payload len. */
    {
        static const u8 PLAIN[9] =
            { 0xFE, 0x06, 0xFD, 0xFA, 0x00, 0xFC, 'A', 'B', 0x00 };
        static const u8 ENC[9] =
            { 0xEE, 0xC6, 0xEB, 0xEA, 0xC0, 0xEC, 0x7F, 0x82, 0xC0 };
        static u8 lraw[BLD_BASE + 0x20];
        static u8 ldst[BLD_BASE + 0x20];
        size_t got;
        unsigned k;
        memset(lraw, 0xA5, sizeof lraw);
        lraw[0] = (u8)sizeof PLAIN;
        lraw[1] = 0;
        memcpy(lraw + 2, ENC, sizeof ENC);
        /* Decoy at the old raw-0xA0 base: old C would decrypt/read this
         * byte as ip0; the loader must ignore it (it is trailing junk). */
        lraw[0xA0] = 0x00;
        memset(ldst, 0xA5, sizeof ldst);
        got = bld_load_raw(ldst, sizeof ldst, lraw, sizeof lraw);
        if (check(got == BLD_BASE + sizeof PLAIN,
                  "bld load: staged len")) return 1;
        if (check(memcmp(ldst + BLD_BASE, PLAIN, sizeof PLAIN) == 0,
                  "bld load: prefix copy/decrypt")) return 1;
        for (k = 0; k < BLD_BASE; k++) {
            if (check(ldst[k] == 0, "bld load: meta zero")) return 1;
        }
        if (check(ldst[BLD_BASE + sizeof PLAIN] == 0xA5,
                  "bld load: no overcopy")) return 1;
        if (check(ldst[BLD_BASE] == PLAIN[0] &&
                  ldst[BLD_BASE] !=
                      (u8)(((0x00u + BLD_CRYPT_ADD) & 0xFFu) ^
                           BLD_CRYPT_XOR),
                  "bld load: raw 0xA0 not base")) return 1;
        if (check(bld_load_raw(ldst, sizeof ldst, lraw, 0) == 0 &&
                  bld_load_raw(ldst, sizeof ldst, lraw, 1) == 0,
                  "bld load: raw_len < 2")) return 1;
        if (check(bld_load_raw(ldst, sizeof ldst, lraw, 2) == 0 &&
                  bld_load_raw(ldst, sizeof ldst, lraw,
                               2 + sizeof PLAIN - 1) == 0,
                  "bld load: truncated payload")) return 1;
        if (check(bld_load_raw(ldst, BLD_BASE, lraw, sizeof lraw) == 0 &&
                  bld_load_raw(ldst, BLD_BASE + sizeof PLAIN - 1,
                               lraw, sizeof lraw) == 0 &&
                  bld_load_raw(ldst, BLD_BASE - 1, lraw,
                               sizeof lraw) == 0,
                  "bld load: cap too small")) return 1;
        if (check(bld_load_raw(NULL, sizeof ldst, lraw, sizeof lraw) == 0 &&
                  bld_load_raw(ldst, sizeof ldst, NULL, sizeof lraw) == 0,
                  "bld load: null args")) return 1;
        ldst[BLD_BASE + sizeof PLAIN] = 0x5A;
        if (check(bld_load_raw(ldst, BLD_BASE + sizeof PLAIN, lraw,
                               sizeof lraw) == BLD_BASE + sizeof PLAIN &&
                  ldst[BLD_BASE + sizeof PLAIN] == 0x5A,
                  "bld load: exact cap")) return 1;
    }

    /* The whole file-backed block is skipped when original/bld/ is absent
     * (fresh clone): the helper probes INSTRUCT and prints the skip. The 26
     * pinned replays run in the helper (also re-run by the roster W1 group),
     * so a capacity change that moved any pin fails here too. */
    switch (bld_replay_pins(1)) {
    case 0:
        break;
    case 2:
        return 0;   /* no original/bld: the rest is file-backed */
    default:
        return 1;
    }

    /* Resumable equivalence: BARRACKS (opening text + F9 13->0BA9 FF).
     * Stage once through the raw loader, then run one-shot and both resumed
     * walks on the same STAGED image (never decrypt twice). */
    n = bld_load("BARRACKS");
    if (check(n != 0, "bld: resume load")) return 1;
    staged = bld_load_raw(bld_imgbuf, sizeof bld_imgbuf, bld_filebuf, n);
    if (check(staged != 0, "bld: resume stage")) return 1;
    bld_state_reset(&bld_st);
    if (check(bld_run(bld_imgbuf, staged, &bld_st, 100000) == BLD_HALT_FF,
              "bld: resume base halt")) return 1;
    if (check(bld_st.text_len >=
                  sizeof("\nYou are in the cadet barracks.") - 1u &&
              memcmp(bld_st.text, "\nYou are in the cadet barracks.",
                     sizeof("\nYou are in the cadet barracks.") - 1u) == 0,
              "bld: barracks opening text")) return 1;
    if (check(bld_fnv((const u8 *)bld_st.text, bld_st.text_len) ==
              0x2889ccb5u, "bld: resume base text fnv")) return 1;
    if (check(bld_fnv((const u8 *)bld_st.trace, bld_st.trace_len) ==
              0xcd7c09dfu, "bld: resume base trace fnv")) return 1;
    {
        int pass;
        static const int CAPS[2] = { 100000, 4096 };
        for (pass = 0; pass < 2; pass++) {
            BldStatus s;
            size_t ylen;
            int nyields = 0;
            bld_state_reset(&bld_res_st);
            if (check(bld_resume(bld_imgbuf, staged, &bld_res_st,
                                 CAPS[pass]) == BLD_ERR_NULL,
                      "bld: resume inactive guard")) return 1;
            s = bld_resume_walk(bld_imgbuf, staged, &bld_res_st, CAPS[pass],
                                bld_yieldbuf, &ylen, &nyields);
            if (check(s == BLD_HALT_FF, "bld: resume halt")) {
                fprintf(stderr,
                        "selftest: bld: BARRACKS resumed cap %d got %s\n",
                        CAPS[pass], bld_stname(s));
                return 1;
            }
            if (check(nyields > 0, "bld: resume yielded")) return 1;
            if (check(ylen == bld_res_st.text_len &&
                      memcmp(bld_yieldbuf, bld_res_st.text, ylen) == 0,
                      "bld: resume yielded concat == text")) return 1;
            if (check(ylen == bld_st.text_len &&
                      memcmp(bld_yieldbuf, bld_st.text, ylen) == 0,
                      "bld: resume text == one-shot")) return 1;
            if (check(bld_fnv((const u8 *)bld_yieldbuf, ylen) ==
                      0x2889ccb5u, "bld: resume text fnv")) return 1;
            if (check(bld_res_st.trace_len == bld_st.trace_len &&
                      memcmp(bld_res_st.trace, bld_st.trace,
                             bld_st.trace_len) == 0,
                      "bld: resume trace bytes == one-shot")) return 1;
            if (check(bld_fnv((const u8 *)bld_res_st.trace,
                              bld_res_st.trace_len) == 0xcd7c09dfu,
                      "bld: resume trace fnv")) return 1;
            if (check(bld_trace_has(&bld_res_st, "HALT FF"),
                      "bld: resume HALT FF trace")) return 1;
        }
    }

    /* HARNESS phase_bld page path: unstaged is a no-op; staged BARRACKS
     * advances one resume page per phase_bld call to the same output. */
    loop_unstage_bld();
    phase_bld();
    if (check(!loop_bld_active() && loop_bld_state() == NULL,
              "bld: phase_bld unstaged noop")) return 1;
    if (check(loop_stage_bld(bld_imgbuf, staged, 100000) == 1,
              "bld: phase_bld stage")) return 1;
    {
        int frames = 0;
        while (loop_bld_active() && frames < 100000) {
            phase_bld();
            frames++;
        }
        if (check(!loop_bld_active(), "bld: phase_bld terminal")) return 1;
        if (check(loop_bld_status() == BLD_HALT_FF,
                  "bld: phase_bld halt ff")) return 1;
        {
            const BldState *ps = loop_bld_state();
            if (check(ps != NULL, "bld: phase_bld state")) return 1;
            if (check(bld_fnv((const u8 *)ps->text, ps->text_len) ==
                      0x2889ccb5u, "bld: phase_bld text fnv")) return 1;
            if (check(bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                      0xcd7c09dfu, "bld: phase_bld trace fnv")) return 1;
        }
    }
    loop_unstage_bld();

    /* Double-map regression: corrected COMSTAR walk must read as the clean
     * English the live screenshots show ("equipment", "Talk to others" —
     * the latter carries word-internal 0x6B 'k', which the old table
     * skipped). The old mid-stream "mmunication equipment" quirk vanished
     * once bld_load_raw restored the real payload start. */
    n = bld_load("COMSTAR");
    if (check(n != 0, "bld: comstar load")) return 1;
    staged = bld_load_raw(bld_imgbuf, sizeof bld_imgbuf, bld_filebuf, n);
    if (check(staged != 0, "bld: comstar stage")) return 1;
    bld_state_reset(&bld_st);
    if (check(bld_run(bld_imgbuf, staged, &bld_st, 100000) == BLD_HALT_LOOP,
              "bld: comstar halt")) return 1;
    if (check(bld_text_has(&bld_st, "equipment"),
              "bld: comstar equipment")) return 1;
    if (check(bld_text_has(&bld_st, "Talk to others"),
              "bld: comstar k-word")) return 1;
    if (check(bld_text_has(&bld_st,
                           "You are standing in the entry hall"),
              "bld: comstar opening")) return 1;
    {
        char c = 0;
        /* Boundary proofs: decrypted 0x59 is literal 'Y' ("Youngblood"),
         * decrypted 0x6B is literal 'k' (word-internal, 19x in COMSTAR). */
        if (check(bld_decode_char(0x59u, &c) == 1 && c == 'Y',
                  "bld: 0x59 is Y")) return 1;
        if (check(bld_decode_char(0x6Bu, &c) == 1 && c == 'k',
                  "bld: 0x6B is k")) return 1;
    }

    /* Perturbation twin A: flip one cipher byte in the RAW copy of INSTRUCT
     * (raw[8] = payload offset 6 = first opening-text 'A'; low-bit flip
     * decrypts to 'N' -> "Ns you enter the cache"). Both FNVs must change
     * and the trace/text must show the altered decode. */
    n = bld_load("INSTRUCT");
    if (check(n != 0, "bld: twin load")) return 1;
    memcpy(bld_copybuf, bld_filebuf, n);
    bld_copybuf[2 + 6] ^= 0x01u;
    staged = bld_load_raw(bld_copyimg, sizeof bld_copyimg,
                          bld_copybuf, n);
    if (check(staged != 0, "bld: twin stage")) return 1;
    bld_state_reset(&bld_st);
    if (check(bld_run(bld_copyimg, staged, &bld_st, 100000) == BLD_HALT_FF,
              "bld: twin halt")) return 1;
    if (check(bld_fnv((const u8 *)bld_st.text, bld_st.text_len) !=
              0x51a4cdadu, "bld: twin text fnv changes")) return 1;
    if (check(bld_fnv((const u8 *)bld_st.trace, bld_st.trace_len) !=
              0xc1851ec3u, "bld: twin trace fnv changes")) return 1;
    if (check(bld_text_has(&bld_st, "Ns you enter the cache") &&
              !bld_text_has(&bld_st, "As you enter the cache"),
              "bld: twin altered decode")) return 1;

    /* Resumed twin on the same staged perturbed image: both one-shot and
     * resumed FNVs differ from the pinned originals and match each other. */
    {
        BldStatus s;
        size_t ylen;
        int nyields = 0;
        bld_state_reset(&bld_res_st);
        s = bld_resume_walk(bld_copyimg, staged, &bld_res_st, 100000,
                            bld_yieldbuf, &ylen, &nyields);
        if (check(s == BLD_HALT_FF, "bld: twin resume halt")) return 1;
        if (check(bld_fnv((const u8 *)bld_res_st.text,
                          bld_res_st.text_len) != 0x51a4cdadu &&
                  bld_fnv((const u8 *)bld_res_st.trace,
                          bld_res_st.trace_len) != 0xc1851ec3u,
                  "bld: twin resume fnvs change")) return 1;
        if (check(bld_fnv((const u8 *)bld_res_st.text,
                          bld_res_st.text_len) ==
                  bld_fnv((const u8 *)bld_st.text, bld_st.text_len),
                  "bld: twin resume text fnv == one-shot")) return 1;
        if (check(bld_fnv((const u8 *)bld_res_st.trace,
                          bld_res_st.trace_len) ==
                  bld_fnv((const u8 *)bld_st.trace, bld_st.trace_len),
                  "bld: twin resume trace fnv == one-shot")) return 1;
        if (check(ylen == bld_res_st.text_len &&
                  memcmp(bld_yieldbuf, bld_res_st.text, ylen) == 0,
                  "bld: twin resume yielded concat")) return 1;
        if (check(bld_text_has(&bld_res_st, "Ns you enter the cache"),
                  "bld: twin resume altered decode")) return 1;
    }

    /* Perturbation twin B: stage menu index 1 + answer No on FROB.
     * Corrected payload: first F9 at 0x008B menu=0x23 idx=1 selects the
     * leave branch ->0DD7 FF (no F6 on this walk); trace/text diverge from
     * the default-walk pins (text afc1a855, trace cff28149). */
    n = bld_load("FROB");
    if (check(n != 0, "bld: twin load")) return 1;
    staged = bld_load_raw(bld_imgbuf, sizeof bld_imgbuf, bld_filebuf, n);
    if (check(staged != 0, "bld: twinB stage")) return 1;
    bld_state_reset(&bld_st);
    bld_st.menu_cb = bld_menu_1;
    bld_st.yesno_cb = bld_answer_no;
    if (check(bld_run(bld_imgbuf, staged, &bld_st, 100000) == BLD_HALT_FF,
              "bld: twinB halt")) return 1;
    if (check(bld_fnv((const u8 *)bld_st.text, bld_st.text_len) ==
              0xf7f4c7feu, "bld: twinB text fnv")) return 1;
    if (check(bld_fnv((const u8 *)bld_st.trace, bld_st.trace_len) !=
              0xcff28149u, "bld: twinB trace diverges")) return 1;
    if (check(bld_trace_has(&bld_st,
                            "OP 008B F9 menu=23 idx=1 ->0DD7") &&
              bld_trace_has(&bld_st, "OP 0DD7 FF") &&
              !bld_trace_has(&bld_st, " F6 "),
              "bld: twinB first-F9 divergence")) return 1;

    /* Resumable FROB (menu=1) on the same staged image: the F9 callback
     * defers to bld_resume and the trace stays byte-equivalent to one-shot. */
    {
        BldCbCounts counts;
        BldStatus s;
        size_t ylen = 0;
        int saw_f9 = 0, saw_f6 = 0, guard = 0;
        memset(&counts, 0, sizeof counts);
        bld_state_reset(&bld_res_st);
        bld_res_st.menu_cb = bld_menu_1_count;
        bld_res_st.yesno_cb = bld_answer_no_count;
        bld_res_st.cb_ctx = &counts;
        s = bld_run_yield(bld_imgbuf, staged, &bld_res_st, 100000);
        while (s == BLD_YIELD_TEXT || s == BLD_YIELD_INPUT) {
            if (guard++ >= 100000) {
                fprintf(stderr, "selftest: bld: FROB resume guard\n");
                return 1;
            }
            if (s == BLD_YIELD_TEXT) {
                size_t off = bld_res_st.yield_text_off;
                size_t len2 = bld_res_st.yield_text_len;
                if (check(off <= bld_res_st.text_len &&
                          len2 <= bld_res_st.text_len - off &&
                          ylen + len2 <= sizeof bld_yieldbuf,
                          "bld: FROB yield slice")) return 1;
                if (len2 > 0)
                    memcpy(bld_yieldbuf + ylen, bld_res_st.text + off,
                           len2);
                ylen += len2;
            } else {
                if (check(bld_res_st.yield_text_len == 0,
                          "bld: FROB input yield len0")) return 1;
                if (bld_res_st.yield_op == 0xF9u) {
                    if (check(bld_res_st.ip == 0x008Bu,
                              "bld: FROB F9 yield ip")) return 1;
                    if (check(counts.menu_calls == saw_f9,
                              "bld: FROB F9 callback deferred")) return 1;
                    saw_f9++;
                } else if (bld_res_st.yield_op == 0xF6u) {
                    if (check(counts.yesno_calls == saw_f6,
                              "bld: FROB F6 callback deferred")) return 1;
                    saw_f6++;
                } else {
                    fprintf(stderr,
                            "selftest: bld: FROB yield op %02x\n",
                            bld_res_st.yield_op);
                    return 1;
                }
            }
            s = bld_resume(bld_imgbuf, staged, &bld_res_st, 100000);
        }
        if (check(s == BLD_HALT_FF, "bld: FROB resume halt")) {
            fprintf(stderr, "selftest: bld: FROB resumed got %s\n",
                    bld_stname(s));
            return 1;
        }
        if (check(saw_f9 == 1 && saw_f6 == 0,
                  "bld: FROB input yields")) return 1;
        if (check(counts.menu_calls == saw_f9 &&
                  counts.yesno_calls == saw_f6,
                  "bld: FROB callbacks consumed on resume")) return 1;
        if (check(bld_fnv((const u8 *)bld_res_st.trace,
                          bld_res_st.trace_len) == 0x761e6470u,
                  "bld: FROB resume twin trace fnv")) return 1;
        if (check(bld_fnv((const u8 *)bld_res_st.text,
                          bld_res_st.text_len) == 0xf7f4c7feu,
                  "bld: FROB resume twin text fnv")) return 1;
        if (check(bld_trace_has(&bld_res_st,
                                "OP 008B F9 menu=23 idx=1 ->0DD7"),
                  "bld: FROB resume F9 divergence")) return 1;
        if (check(bld_res_st.text_len == bld_st.text_len &&
                  memcmp(bld_res_st.text, bld_st.text,
                         bld_st.text_len) == 0,
                  "bld: FROB resume text == one-shot")) return 1;
        if (check(bld_res_st.trace_len == bld_st.trace_len &&
                  memcmp(bld_res_st.trace, bld_st.trace,
                         bld_st.trace_len) == 0,
                  "bld: FROB resume trace == one-shot")) return 1;
        if (check(ylen == bld_res_st.text_len &&
                  memcmp(bld_yieldbuf, bld_res_st.text, ylen) == 0,
                  "bld: FROB resume yielded concat")) return 1;
    }

    /* FROB default walk (menu index 0 / Yes): resumable walk yields two F9
     * inputs and one F6 input (callbacks deferred), matching the corrected
     * FILES pins (text afc1a855 / trace cff28149). */
    {
        BldCbCounts counts;
        BldStatus s;
        size_t ylen = 0;
        int saw_f9 = 0, saw_f6 = 0, guard = 0;
        memset(&counts, 0, sizeof counts);
        bld_state_reset(&bld_res_st);
        bld_res_st.menu_cb = bld_menu_0_count;
        bld_res_st.yesno_cb = bld_answer_yes_count;
        bld_res_st.cb_ctx = &counts;
        s = bld_run_yield(bld_imgbuf, staged, &bld_res_st, 100000);
        while (s == BLD_YIELD_TEXT || s == BLD_YIELD_INPUT) {
            if (guard++ >= 100000) {
                fprintf(stderr,
                        "selftest: bld: FROB default resume guard\n");
                return 1;
            }
            if (s == BLD_YIELD_TEXT) {
                size_t off = bld_res_st.yield_text_off;
                size_t len2 = bld_res_st.yield_text_len;
                if (check(off <= bld_res_st.text_len &&
                          len2 <= bld_res_st.text_len - off &&
                          ylen + len2 <= sizeof bld_yieldbuf,
                          "bld: FROB default yield slice")) return 1;
                if (len2 > 0)
                    memcpy(bld_yieldbuf + ylen, bld_res_st.text + off,
                           len2);
                ylen += len2;
            } else {
                if (check(bld_res_st.yield_text_len == 0,
                          "bld: FROB default input yield len0"))
                    return 1;
                if (bld_res_st.yield_op == 0xF9u) {
                    if (check(counts.menu_calls == saw_f9,
                              "bld: FROB default F9 deferred")) return 1;
                    saw_f9++;
                } else if (bld_res_st.yield_op == 0xF6u) {
                    if (check(counts.yesno_calls == saw_f6,
                              "bld: FROB default F6 deferred")) return 1;
                    saw_f6++;
                } else {
                    return 1;
                }
            }
            s = bld_resume(bld_imgbuf, staged, &bld_res_st, 100000);
        }
        if (check(s == BLD_HALT_FF, "bld: FROB default resume halt"))
            return 1;
        if (check(saw_f9 == 2 && saw_f6 == 1,
                  "bld: FROB default input yields")) return 1;
        if (check(counts.menu_calls == 2 && counts.yesno_calls == 1,
                  "bld: FROB default callbacks consumed")) return 1;
        if (check(bld_fnv((const u8 *)bld_res_st.text,
                          bld_res_st.text_len) == 0xafc1a855u,
                  "bld: FROB default resume text fnv")) return 1;
        if (check(bld_fnv((const u8 *)bld_res_st.trace,
                          bld_res_st.trace_len) == 0xcff28149u,
                  "bld: FROB default resume trace fnv")) return 1;
        if (check(ylen == bld_res_st.text_len &&
                  memcmp(bld_yieldbuf, bld_res_st.text, ylen) == 0,
                  "bld: FROB default resume yielded concat")) return 1;
    }

    /* Taken-path twin: stage state[0x10]=1 on ARENA so F7 jumps (taken=1
     * ->0127) instead of skipping; both FNVs must move from the default
     * pins (2d7a387c / 94d346c3). */
    n = bld_load("ARENA");
    if (check(n != 0, "bld: twin load")) return 1;
    staged = bld_load_raw(bld_imgbuf, sizeof bld_imgbuf, bld_filebuf, n);
    if (check(staged != 0, "bld: twinC stage")) return 1;
    bld_state_reset(&bld_st);
    bld_st.state[0x10] = 1;
    if (check(bld_run(bld_imgbuf, staged, &bld_st, 100000) == BLD_HALT_FF,
              "bld: twinC halt")) return 1;
    if (check(bld_fnv((const u8 *)bld_st.text, bld_st.text_len) ==
              0x6baaf1f9u, "bld: twinC text fnv moves")) return 1;
    if (check(bld_fnv((const u8 *)bld_st.trace, bld_st.trace_len) ==
              0x2d1ffb67u, "bld: twinC trace fnv moves")) return 1;
    if (check(bld_trace_has(&bld_st, "F7 idx=10 is=01 ->0127 taken=1"),
              "bld: twinC taken edge")) return 1;

    /* HARNESS guards: NULL image, truncated image, truncated operands, OOB
     * jump, and the step-cap infinite-loop guard (COMSTAR loops by design).
     * No weapons/state story here (widx-free, NULL story: the BLD layer has
     * no story concept — NULL means a null image pointer). */
    {
        static u8 tiny[BLD_BASE + 4];
        BldStatus s;
        if (check(bld_run(NULL, 0, &bld_st, 100000) == BLD_ERR_NULL,
                  "bld: null guard")) return 1;
        if (check(bld_run(tiny, 4, &bld_st, 100000) == BLD_ERR_TRUNC,
                  "bld: short guard")) return 1;
        memset(tiny, 0, sizeof tiny);
        tiny[BLD_BASE] = 0xE5; /* ADD_CREDITS needs 2 operand bytes; 1 given */
        bld_state_reset(&bld_st);
        s = bld_run(tiny, sizeof tiny - 2, &bld_st, 100000);
        if (check(s == BLD_ERR_TRUNC, "bld: trunc guard")) return 1;
        tiny[BLD_BASE] = 0xF8; /* JUMP_FORWARD to 0xFFFF: outside any image */
        tiny[BLD_BASE + 1] = 0xFF;
        tiny[BLD_BASE + 2] = 0xFF;
        bld_state_reset(&bld_st);
        s = bld_run(tiny, sizeof tiny, &bld_st, 100000);
        if (check(s == BLD_ERR_OOB, "bld: oob guard")) return 1;
        n = bld_load("COMSTAR");
        if (check(n != 0, "bld: guard load")) return 1;
        staged = bld_load_raw(bld_imgbuf, sizeof bld_imgbuf,
                              bld_filebuf, n);
        if (check(staged != 0, "bld: guard stage")) return 1;
        bld_state_reset(&bld_st);
        s = bld_run(bld_imgbuf, staged, &bld_st, 10);
        if (check(s == BLD_ERR_STEPS, "bld: steps guard")) return 1;
    }

    /* Resumable edge guards: NULL image, inactive resume, and a per-call
     * step cap that lands before any yield must match one-shot exactly. */
    {
        static u8 tiny2[BLD_BASE + 2];
        BldStatus s1, s2;
        bld_state_reset(&bld_res_st);
        if (check(bld_run_yield(NULL, 0, &bld_res_st, 100) ==
                  BLD_ERR_NULL, "bld: resume null guard")) return 1;
        if (check(bld_resume(NULL, 0, &bld_res_st, 100) ==
                  BLD_ERR_NULL, "bld: resume null img")) return 1;
        memset(tiny2, 0, sizeof tiny2);
        tiny2[BLD_BASE] = 'A';
        tiny2[BLD_BASE + 1] = 0xF2u;
        bld_state_reset(&bld_st);
        s1 = bld_run(tiny2, sizeof tiny2, &bld_st, 1);
        bld_state_reset(&bld_res_st);
        s2 = bld_run_yield(tiny2, sizeof tiny2, &bld_res_st, 1);
        if (check(s1 == BLD_ERR_STEPS && s2 == BLD_ERR_STEPS,
                  "bld: resume step cap guard")) return 1;
        if (check(bld_st.trace_len == bld_res_st.trace_len &&
                  memcmp(bld_st.trace, bld_res_st.trace,
                         bld_st.trace_len) == 0,
                  "bld: resume step cap trace equal")) return 1;
        if (check(bld_resume(tiny2, sizeof tiny2, &bld_res_st, 100) ==
                  BLD_ERR_NULL, "bld: resume terminal inactive")) return 1;
    }

    /* Protocol hardening (HARNESS-only): ED unit-array staging/signed
     * predicate (original 0FDC:041A..0473 file 0xb601..), F9 direct WORD
     * table index with explicit image bounds (original 0FDC:0268..028C
     * file 0xb43b.., no scan-ahead/clamp), and image-end jump boundaries. */
    {
        static u8 syn[BLD_BASE + 0x100];
        u8 rec[BLD_UNIT_STRIDE];
        u8 recs[BLD_UNIT_CAP * BLD_UNIT_STRIDE];
        BldMenuSel sel;
        BldStatus ps;

        /* ED fresh default: all 16 stored slots empty (C614 sentinel 0xFF;
         * ED itself walks the active first 8); even thresh 0 does not match
         * and the 4-byte operand is skipped. */
        bld_state_reset(&bld_st);
        if (check(bld_unit_record(&bld_st, 0) != NULL &&
                  bld_unit_record(&bld_st, 0)[0] == BLD_UNIT_EMPTY &&
                  bld_unit_record(&bld_st, BLD_UNIT_CAP - 1u) != NULL &&
                  bld_unit_record(&bld_st, BLD_UNIT_CAP - 1u)[0] ==
                      BLD_UNIT_EMPTY,
                  "bld ed: reset empty sentinels")) return 1;
        if (check(bld_unit_record(&bld_st, BLD_UNIT_CAP) == NULL,
                  "bld ed: record oob")) return 1;
        memset(rec, 0, sizeof rec);
        if (check(!bld_unit_set(&bld_st, BLD_UNIT_CAP, rec),
                  "bld ed: set slot guard")) return 1;
        memset(syn, 0, sizeof syn);
        syn[BLD_BASE + 0] = 0xEDu;
        syn[BLD_BASE + 1] = 0x05u;
        syn[BLD_BASE + 2] = 0x00u;
        syn[BLD_BASE + 3] = 0x00u;
        syn[BLD_BASE + 4] = 0x00u;
        syn[BLD_BASE + 5] = 0xFBu;
        syn[BLD_BASE + 6] = 0xFFu;
        ps = bld_run(syn, BLD_BASE + 7u, &bld_st, 100000);
        if (check(ps == BLD_HALT_FF, "bld ed: empty skip halt")) return 1;
        if (check(bld_trace_has(&bld_st,
                                "ED idx=05 thresh=00 ->0000 taken=0") &&
                  bld_trace_has(&bld_st, "OP 0005 FB"),
                  "bld ed: empty skip fallthrough")) return 1;

        /* ED >= boundary: record byte +4+idx == thresh jumps to target;
         * one below falls through. */
        syn[BLD_BASE + 2] = 0x04u;
        syn[BLD_BASE + 3] = 0x06u;
        syn[BLD_BASE + 4] = 0x00u;
        syn[BLD_BASE + 5] = 0xFBu; /* fallthrough */
        syn[BLD_BASE + 6] = 0xFDu; /* taken target */
        syn[BLD_BASE + 7] = 0xFFu;
        memset(rec, 0, sizeof rec);
        rec[0] = 0x01u;
        rec[4 + 5] = 0x04u;
        bld_state_reset(&bld_st);
        if (check(bld_unit_set(&bld_st, 3u, rec) == 1,
                  "bld ed: set")) return 1;
        if (check(memcmp(bld_unit_record(&bld_st, 3u), rec,
                         sizeof rec) == 0,
                  "bld ed: set readback")) return 1;
        ps = bld_run(syn, BLD_BASE + 8u, &bld_st, 100000);
        if (check(ps == BLD_HALT_FF, "bld ed: eq halt")) return 1;
        if (check(bld_trace_has(&bld_st,
                                "ED idx=05 thresh=04 ->0006 taken=1") &&
                  bld_trace_has(&bld_st, "OP 0006 FD") &&
                  !bld_trace_has(&bld_st, "OP 0005 FB"),
                  "bld ed: eq boundary jumps")) return 1;
        rec[4 + 5] = 0x03u;
        bld_state_reset(&bld_st);
        if (check(bld_unit_set(&bld_st, 3u, rec) == 1,
                  "bld ed: below set")) return 1;
        ps = bld_run(syn, BLD_BASE + 8u, &bld_st, 100000);
        if (check(ps == BLD_HALT_FF, "bld ed: below halt")) return 1;
        if (check(bld_trace_has(&bld_st,
                                "ED idx=05 thresh=04 ->0006 taken=0") &&
                  bld_trace_has(&bld_st, "OP 0005 FB"),
                  "bld ed: below falls through")) return 1;

        /* ED multi-slot load: empty slot skipped, later slot matches. */
        memset(recs, 0, sizeof recs);
        recs[0] = 0xFFu; /* slot 0 empty sentinel */
        recs[BLD_UNIT_STRIDE] = 0x02u; /* slot 1 occupied below */
        recs[BLD_UNIT_STRIDE + 4 + 5] = 0x03u;
        recs[2 * BLD_UNIT_STRIDE] = 0x03u; /* slot 2 occupied match */
        recs[2 * BLD_UNIT_STRIDE + 4 + 5] = 0x04u;
        bld_state_reset(&bld_st);
        if (check(bld_units_load(&bld_st, recs, 3u) == 1,
                  "bld ed: load")) return 1;
        if (check(bld_unit_record(&bld_st, 3u)[0] == BLD_UNIT_EMPTY,
                  "bld ed: load clears rest")) return 1;
        ps = bld_run(syn, BLD_BASE + 8u, &bld_st, 100000);
        if (check(ps == BLD_HALT_FF && bld_trace_has(&bld_st, "taken=1"),
                  "bld ed: any occupied slot match")) return 1;

        /* ED idx=12 reads record byte +16 (last stride byte) and uses a
         * SIGNED compare (thresh 0xFC = -4; value 0x00 matches, 0x80
         * (-128) does not). */
        syn[BLD_BASE + 1] = 0x0Cu;
        syn[BLD_BASE + 2] = 0xFCu;
        syn[BLD_BASE + 3] = 0x06u;
        syn[BLD_BASE + 4] = 0x00u;
        memset(rec, 0, sizeof rec);
        rec[0] = 0x01u;
        rec[16] = 0x00u;
        bld_state_reset(&bld_st);
        if (check(bld_unit_set(&bld_st, 7u, rec) == 1,
                  "bld ed: idx12 set")) return 1;
        ps = bld_run(syn, BLD_BASE + 8u, &bld_st, 100000);
        if (check(ps == BLD_HALT_FF && bld_trace_has(&bld_st, "taken=1"),
                  "bld ed: idx12 signed match")) return 1;
        rec[16] = 0x80u;
        bld_state_reset(&bld_st);
        if (check(bld_unit_set(&bld_st, 7u, rec) == 1,
                  "bld ed: idx12 neg set")) return 1;
        ps = bld_run(syn, BLD_BASE + 8u, &bld_st, 100000);
        if (check(ps == BLD_HALT_FF && bld_trace_has(&bld_st, "taken=0"),
                  "bld ed: signed no-match")) return 1;

        /* ED taken OOB target rejects; no-match consumes target unvalidated. */
        memset(syn, 0, sizeof syn);
        syn[BLD_BASE + 0] = 0xEDu;
        syn[BLD_BASE + 1] = 0x05u;
        syn[BLD_BASE + 2] = 0x04u;
        syn[BLD_BASE + 3] = 0x06u; /* target 6 > end 5 */
        syn[BLD_BASE + 4] = 0x00u;
        bld_state_reset(&bld_st);
        ps = bld_run(syn, BLD_BASE + 5u, &bld_st, 100000);
        if (check(ps == BLD_HALT_END,
                  "bld ed: no-match ignores target")) return 1;
        memset(rec, 0, sizeof rec);
        rec[0] = 0x01u;
        rec[4 + 5] = 0x04u;
        bld_state_reset(&bld_st);
        if (check(bld_unit_set(&bld_st, 0u, rec) == 1,
                  "bld ed: oob set")) return 1;
        ps = bld_run(syn, BLD_BASE + 5u, &bld_st, 100000);
        if (check(ps == BLD_ERR_OOB && bld_trace_has(&bld_st, "ed-oob"),
                  "bld ed: taken target oob")) return 1;

        /* F3 SHOP_INTERACTION table base is ip+2 + (s8)state[idx]*2
         * (Reko 0FDC:0311; the old ip+1 bug was exposed by the corrected
         * loader stream in CITADEL/TRAINING). */
        memset(syn, 0, sizeof syn);
        syn[BLD_BASE + 0] = 0xF3u;
        syn[BLD_BASE + 1] = 0x05u;
        syn[BLD_BASE + 2] = 0xDDu;
        syn[BLD_BASE + 3] = 0xDDu;
        syn[BLD_BASE + 4] = 0x06u; /* target at ip+2 + state[5]*2 = 4 */
        syn[BLD_BASE + 5] = 0x00u;
        syn[BLD_BASE + 6] = 0xFFu;
        bld_state_reset(&bld_st);
        bld_st.state[5] = 1;
        ps = bld_run(syn, BLD_BASE + 7u, &bld_st, 100000);
        if (check(ps == BLD_HALT_FF &&
                  bld_trace_has(&bld_st,
                                "OP 0000 F3 idx=05 sval=1 ->0006") &&
                  bld_trace_has(&bld_st, "OP 0006 FF"),
                  "bld f3: table base ip+2")) return 1;

        /* F9: direct WORD table index, explicit image bounds only. */
        memset(syn, 0, sizeof syn);
        syn[BLD_BASE + 0] = 0xF9u;
        syn[BLD_BASE + 1] = 0x24u;
        syn[BLD_BASE + 2] = 0x04u; /* entry0 = 0x0004 (== end) */
        syn[BLD_BASE + 3] = 0x00u;
        sel.idx = 0;
        sel.calls = 0;
        bld_state_reset(&bld_st);
        bld_st.menu_cb = bld_menu_sel;
        bld_st.cb_ctx = &sel;
        ps = bld_run(syn, BLD_BASE + 4u, &bld_st, 100000);
        if (check(ps == BLD_HALT_END && sel.calls == 1,
                  "bld f9: boundary entry at end halt")) return 1;
        if (check(bld_trace_has(&bld_st,
                                "OP 0000 F9 menu=24 idx=0 ->0004") &&
                  bld_trace_has(&bld_st, "HALT END"),
                  "bld f9: boundary trace")) return 1;

        /* Truncated table entry (one of two bytes) and no table bytes. */
        sel.calls = 0;
        bld_state_reset(&bld_st);
        bld_st.menu_cb = bld_menu_sel;
        bld_st.cb_ctx = &sel;
        ps = bld_run(syn, BLD_BASE + 3u, &bld_st, 100000);
        if (check(ps == BLD_ERR_TRUNC && sel.calls == 1 &&
                  bld_trace_has(&bld_st, "f9-tab"),
                  "bld f9: half entry trunc")) return 1;
        sel.calls = 0;
        bld_state_reset(&bld_st);
        bld_st.menu_cb = bld_menu_sel;
        bld_st.cb_ctx = &sel;
        ps = bld_run(syn, BLD_BASE + 2u, &bld_st, 100000);
        if (check(ps == BLD_ERR_TRUNC,
                  "bld f9: no table bytes trunc")) return 1;

        /* Out-of-table idx=1 needs a full in-image word or rejects. */
        sel.idx = 1;
        sel.calls = 0;
        bld_state_reset(&bld_st);
        bld_st.menu_cb = bld_menu_sel;
        bld_st.cb_ctx = &sel;
        ps = bld_run(syn, BLD_BASE + 4u, &bld_st, 100000);
        if (check(ps == BLD_ERR_TRUNC && sel.calls == 1 &&
                  bld_trace_has(&bld_st, "f9-tab"),
                  "bld f9: idx1 past end trunc")) return 1;

        /* Out-of-table idx=1 with a following in-image word whose low byte
         * is >= 0xE4 (scan-ahead terminator heuristic) must STILL be read
         * directly: original 0FDC:0268 has no table scan/clamp. */
        memset(syn, 0, sizeof syn);
        syn[BLD_BASE + 0] = 0xF9u;
        syn[BLD_BASE + 1] = 0x0Fu;
        syn[BLD_BASE + 2] = 0x04u;
        syn[BLD_BASE + 3] = 0x00u;
        syn[BLD_BASE + 4] = 0xE4u; /* word 0x00E4, low >= 0xE4 */
        syn[BLD_BASE + 5] = 0x00u;
        syn[BLD_BASE + 0xE4] = 0xFFu;
        sel.idx = 1;
        sel.calls = 0;
        bld_state_reset(&bld_st);
        bld_st.menu_cb = bld_menu_sel;
        bld_st.cb_ctx = &sel;
        ps = bld_run(syn, BLD_BASE + 0x100u, &bld_st, 100000);
        if (check(ps == BLD_HALT_FF &&
                  bld_trace_has(&bld_st,
                                "OP 0000 F9 menu=0F idx=1 ->00E4") &&
                  bld_trace_has(&bld_st, "OP 00E4 FF"),
                  "bld f9: direct out-of-table word")) return 1;

        /* Huge menu index cannot overflow the offset math. */
        sel.idx = 0x7FFFFFFF;
        sel.calls = 0;
        bld_state_reset(&bld_st);
        bld_st.menu_cb = bld_menu_sel;
        bld_st.cb_ctx = &sel;
        ps = bld_run(syn, BLD_BASE + 4u, &bld_st, 100000);
        if (check(ps == BLD_ERR_TRUNC && bld_trace_has(&bld_st, "f9-tab"),
                  "bld f9: idx overflow trunc")) return 1;

        /* F9 target > end preserves BLD_ERR_OOB. */
        memset(syn, 0, sizeof syn);
        syn[BLD_BASE + 0] = 0xF9u;
        syn[BLD_BASE + 1] = 0x24u;
        syn[BLD_BASE + 2] = 0xFFu;
        syn[BLD_BASE + 3] = 0xFFu;
        sel.idx = 0;
        sel.calls = 0;
        bld_state_reset(&bld_st);
        bld_st.menu_cb = bld_menu_sel;
        bld_st.cb_ctx = &sel;
        ps = bld_run(syn, BLD_BASE + 4u, &bld_st, 100000);
        if (check(ps == BLD_ERR_OOB && bld_trace_has(&bld_st, "f9-oob"),
                  "bld f9: target oob")) return 1;

        /* Resumable F9 yields input before callback/table checks; a
         * truncated table errors on resume, a valid one halts normally. */
        memset(syn, 0, sizeof syn);
        syn[BLD_BASE + 0] = 0xF9u;
        syn[BLD_BASE + 1] = 0x24u;
        syn[BLD_BASE + 2] = 0x04u;
        sel.idx = 0;
        sel.calls = 0;
        bld_state_reset(&bld_res_st);
        bld_res_st.menu_cb = bld_menu_sel;
        bld_res_st.cb_ctx = &sel;
        ps = bld_run_yield(syn, BLD_BASE + 3u, &bld_res_st, 100000);
        if (check(ps == BLD_YIELD_INPUT && sel.calls == 0 &&
                  bld_res_st.yield_op == 0xF9u && bld_res_st.ip == 0u &&
                  bld_res_st.yield_text_len == 0u,
                  "bld f9: resume yield")) return 1;
        ps = bld_resume(syn, BLD_BASE + 3u, &bld_res_st, 100000);
        if (check(ps == BLD_ERR_TRUNC && sel.calls == 1 &&
                  bld_trace_has(&bld_res_st, "f9-tab"),
                  "bld f9: resume truncated")) return 1;
        sel.idx = 0;
        sel.calls = 0;
        bld_state_reset(&bld_res_st);
        bld_res_st.menu_cb = bld_menu_sel;
        bld_res_st.cb_ctx = &sel;
        ps = bld_run_yield(syn, BLD_BASE + 4u, &bld_res_st, 100000);
        if (check(ps == BLD_YIELD_INPUT && sel.calls == 0,
                  "bld f9: resume valid yield")) return 1;
        ps = bld_resume(syn, BLD_BASE + 4u, &bld_res_st, 100000);
        if (check(ps == BLD_HALT_END && sel.calls == 1,
                  "bld f9: resume valid halt end")) return 1;

        /* ERR_OOB boundary / no implicit slack: target == end accepted
         * (next fetch HALT_END), end+1 rejected; explicit zero-padded
         * image accepts a target inside the padding (caller-provided). */
        memset(syn, 0, sizeof syn);
        syn[BLD_BASE + 0] = 0xF8u;
        syn[BLD_BASE + 1] = 0x03u; /* target 3 == end for len base+3 */
        syn[BLD_BASE + 2] = 0x00u;
        bld_state_reset(&bld_st);
        ps = bld_run(syn, BLD_BASE + 3u, &bld_st, 100000);
        if (check(ps == BLD_HALT_END &&
                  bld_trace_has(&bld_st, "OP 0000 F8 ->0003") &&
                  bld_trace_has(&bld_st, "HALT END"),
                  "bld oob: target == end accepted")) return 1;
        syn[BLD_BASE + 1] = 0x04u; /* target 4 > end 3 */
        bld_state_reset(&bld_st);
        ps = bld_run(syn, BLD_BASE + 3u, &bld_st, 100000);
        if (check(ps == BLD_ERR_OOB && bld_trace_has(&bld_st, "f8-oob"),
                  "bld oob: target end+1 rejected")) return 1;
        memset(syn + BLD_BASE + 3u, 0, 5u);
        bld_state_reset(&bld_st);
        ps = bld_run(syn, BLD_BASE + 8u, &bld_st, 100000);
        if (check(ps == BLD_HALT_END &&
                  !bld_trace_has(&bld_st, "f8-oob"),
                  "bld oob: explicit padding only")) return 1;
    }
    return 0;
}

/* --- BLD F5 dispatcher slice A (1CD3:0004 pure-state cases) + FF outer
 * dispatch (0FDC:0008 post-exit 1CD3:0004(0x0E)). HARNESS-only tests (not
 * ported behavior beyond the verified cases): synthetic bytecode and staged
 * BldState; the default no-dispatcher F5 path must keep the legacy
 * flush/yield bytes so the 26 replay pins above stay valid. --- */
static int s_disp_calls;
static u8 s_disp_last_case;
static int s_disp_wait_once;

static int bld_dispatch_count(void *ctx, u8 case_id, BldState *st)
{
    (void)ctx;
    s_disp_calls++;
    s_disp_last_case = case_id;
    return bld_dispatch_state(NULL, case_id, st);
}

static int bld_dispatch_wait(void *ctx, u8 case_id, BldState *st)
{
    (void)ctx;
    s_disp_calls++;
    s_disp_last_case = case_id;
    (void)bld_dispatch_state(NULL, case_id, st);
    if (s_disp_wait_once) {
        s_disp_wait_once = 0;
        return 1;   /* ask a resumable walk to yield BLD_YIELD_DISPATCH */
    }
    return 0;
}

static int selftest_bld_dispatch(void)
{
    static u8 img[BLD_BASE + 8];
    BldState st;
    u8 rec[BLD_UNIT_STRIDE];
    unsigned i;
    BldStatus s;

    /* Room defaults: all 8 stored story slots empty (byte0 0xFF), the
     * 4-byte stored party array 0. Accessors are bounded by storage
     * capacity (story 8); stored stays 4 (aD452 model). */
    bld_state_reset(&st);
    for (i = 0; i < BLD_STORY_CAP; i++) {
        if (check(st.room.story[i][0] == 0xFF,
                  "bld disp: room story defaults")) return 1;
    }
    for (i = 0; i < BLD_ACTIVE_STORY; i++) {
        if (check(bld_room_stored(&st.room, i) == 0,
                  "bld disp: room stored defaults")) return 1;
    }
    if (check(bld_room_story(&st.room, BLD_STORY_CAP) == NULL &&
              bld_room_story_get(&st.room, BLD_STORY_CAP) == NULL &&
              !bld_room_stored_set(&st.room, BLD_ACTIVE_STORY, 1) &&
              bld_room_stored(&st.room, BLD_ACTIVE_STORY) == 0,
              "bld disp: room oob")) return 1;

    /* Case 0x0E (1CD3:0AF2): bD31A counts OCCUPIED unit slots 1..7; slot 0
     * is not counted. */
    bld_state_reset(&st);
    memset(rec, 0, sizeof rec);
    rec[0] = 0x01;
    if (check(bld_unit_set(&st, 0u, rec) && bld_unit_set(&st, 1u, rec) &&
              bld_unit_set(&st, 3u, rec) && bld_unit_set(&st, 7u, rec),
              "bld disp: 0E stage")) return 1;
    st.state[BLD_STATE_31A] = 0x99;
    (void)bld_dispatch_state(NULL, 0x0Eu, &st);
    if (check(st.state[BLD_STATE_31A] == 3, "bld disp: 0E count")) return 1;

    /* Cases 0x10/0x16 (1CD3:0BE1/0C46): bD31B = C624[bD31A*0x11] & 1 / & 2
     * (unit record byte +0x10). */
    st.units[3u * BLD_UNIT_STRIDE + 0x10u] = 0x03;
    (void)bld_dispatch_state(NULL, 0x10u, &st);
    if (check(st.state[BLD_STATE_31B] == 0x01, "bld disp: 10 mask1"))
        return 1;
    (void)bld_dispatch_state(NULL, 0x16u, &st);
    if (check(st.state[BLD_STATE_31B] == 0x02, "bld disp: 16 mask2"))
        return 1;

    /* Case 0x1F (1CD3:0EDA): bD32B = C621[bD31A*0x11] (unit +0x0D). */
    st.units[3u * BLD_UNIT_STRIDE + 0x0Du] = 0x5A;
    (void)bld_dispatch_state(NULL, 0x1Fu, &st);
    if (check(st.state[BLD_STATE_32B] == 0x5A, "bld disp: 1F read"))
        return 1;

    /* Case 0x11 (1CD3:0CA4): bD31C counts story slots 0..3 with byte0
     * != 0xFF. */
    bld_state_reset(&st);
    st.room.story[0][0] = 0x4C;
    st.room.story[2][0] = 0x57;
    (void)bld_dispatch_state(NULL, 0x11u, &st);
    if (check(st.state[BLD_STATE_31C] == 2, "bld disp: 11 count")) return 1;

    /* Case 0x1D (1CD3:0E9B): signed 'A'..'Z' count of D452 (0xC1 is -63 and
     * must not count). */
    st.room.stored[0] = 0x41;
    st.room.stored[1] = 0x5A;
    st.room.stored[2] = 0x40;
    st.room.stored[3] = 0xC1;
    (void)bld_dispatch_state(NULL, 0x1Du, &st);
    if (check(st.state[BLD_STATE_31C] == 2, "bld disp: 1D signed count"))
        return 1;

    /* Cases 0x19/0x1A (1CD3:0DC2/0DCF): bD450/bD451 = 1. */
    bld_state_reset(&st);
    (void)bld_dispatch_state(NULL, 0x19u, &st);
    (void)bld_dispatch_state(NULL, 0x1Au, &st);
    if (check(st.training_complete == 1 && st.milestone == 1,
              "bld disp: 19/1A flags")) return 1;

    /* Case 0x1C (1CD3:0DDC): story byte0 -> D452, story slot cleared, and
     * +0xC = 8 on all 8 unit slots (C620 slots 0-3 + C664 alias slots 4-7). */
    bld_state_reset(&st);
    st.room.story[0][0] = 0x4C;
    st.room.story[0][1] = 0x11;
    st.room.story[1][0] = 0xFF;
    st.room.story[2][0] = 0x57;
    st.room.story[3][0] = 0x00;
    for (i = 0; i < BLD_ACTIVE_UNITS; i++)
        st.units[i * BLD_UNIT_STRIDE + 0x0Cu] = 0xAA;
    (void)bld_dispatch_state(NULL, 0x1Cu, &st);
    if (check(bld_room_stored(&st.room, 0) == 0x4C &&
              bld_room_stored(&st.room, 1) == 0xFF &&
              bld_room_stored(&st.room, 2) == 0x57 &&
              bld_room_stored(&st.room, 3) == 0x00,
              "bld disp: 1C stored copy")) return 1;
    for (i = 0; i < BLD_ACTIVE_STORY; i++) {
        if (check(st.room.story[i][0] == 0xFF, "bld disp: 1C story clear"))
            return 1;
    }
    if (check(st.room.story[0][1] == 0x11, "bld disp: 1C rest untouched"))
        return 1;
    for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
        if (check(st.units[i * BLD_UNIT_STRIDE + 0x0Cu] == 8,
                  "bld disp: 1C unit +0C")) return 1;
    }

    /* Case 0x25 (1CD3:139A): w014A = 0 and C614[0] = 0xFF (slot 0 only). */
    bld_state_reset(&st);
    st.w014a = 1;
    st.units[0] = 0x07;
    st.units[1] = 0x09;
    (void)bld_dispatch_state(NULL, 0x25u, &st);
    if (check(st.w014a == 0 && st.units[0] == 0xFF && st.units[1] == 0x09,
              "bld disp: 25 w014A/C614")) return 1;

    /* Case 0x2F (1CD3:174E): signed C623[0] > 5 -> -= 4 (0x86 = -122
     * stays). */
    bld_state_reset(&st);
    st.units[0x0F] = 6;
    (void)bld_dispatch_state(NULL, 0x2Fu, &st);
    if (check(st.units[0x0F] == 2, "bld disp: 2F subtract")) return 1;
    st.units[0x0F] = 5;
    (void)bld_dispatch_state(NULL, 0x2Fu, &st);
    if (check(st.units[0x0F] == 5, "bld disp: 2F boundary")) return 1;
    st.units[0x0F] = 0x86;
    (void)bld_dispatch_state(NULL, 0x2Fu, &st);
    if (check(st.units[0x0F] == 0x86, "bld disp: 2F signed")) return 1;

    /* Case 0 and > 0x2F return; unimplemented slice cases are no-ops. */
    bld_state_reset(&st);
    st.state[BLD_STATE_31A] = 0x42;
    st.units[0] = 0x33;
    (void)bld_dispatch_state(NULL, 0x00u, &st);
    (void)bld_dispatch_state(NULL, 0x30u, &st);
    (void)bld_dispatch_state(NULL, 0x07u, &st); /* slice D2, not implemented */
    if (check(st.state[BLD_STATE_31A] == 0x42 && st.units[0] == 0x33,
              "bld disp: out-of-range no-op")) return 1;

    /* F5 'A' 0E FF: default NULL keeps the legacy flush at F5 (+ FF flush);
     * an installed dispatcher runs the case after the operand with no
     * legacy flush, while OP/HOOK trace lines stay. */
    memset(img, 0, sizeof img);
    img[BLD_BASE + 0] = 'A';
    img[BLD_BASE + 1] = 0xF5;
    img[BLD_BASE + 2] = 0x0E;
    img[BLD_BASE + 3] = 0xFF;
    bld_state_reset(&st);
    if (check(bld_run(img, BLD_BASE + 4u, &st, 1000) == BLD_HALT_FF,
              "bld disp: legacy F5 halt")) return 1;
    if (check(st.text_len == 3 && memcmp(st.text, "A\n\n", 3) == 0,
              "bld disp: legacy F5 flush")) return 1;
    if (check(bld_trace_has(&st, "TEXT mode=THIRD len=1 \"A\"") &&
              bld_trace_has(&st, "TEXT mode=THIRD len=0") &&
              bld_trace_has(&st, "HOOK F5 case=0E"),
              "bld disp: legacy F5 trace")) return 1;
    s_disp_calls = 0;
    s_disp_last_case = 0;
    bld_state_reset(&st);
    st.dispatch_cb = bld_dispatch_count;
    if (check(bld_run(img, BLD_BASE + 4u, &st, 1000) == BLD_HALT_FF,
              "bld disp: F5 cb halt")) return 1;
    if (check(s_disp_calls == 1 && s_disp_last_case == 0x0E,
              "bld disp: F5 cb called")) return 1;
    if (check(st.text_len == 2 && memcmp(st.text, "A\n", 2) == 0,
              "bld disp: F5 cb no flush")) return 1;
    if (check(bld_trace_has(&st, "TEXT mode=THIRD len=1 \"A\"") &&
              !bld_trace_has(&st, "TEXT mode=THIRD len=0") &&
              bld_trace_has(&st, "OP 0001 F5 case=0E") &&
              bld_trace_has(&st, "HOOK F5 case=0E"),
              "bld disp: F5 cb trace")) return 1;

    /* Resumable immediate dispatch: F5 does not yield; the FF text yield is
     * next and the callback runs once. */
    s_disp_calls = 0;
    bld_state_reset(&st);
    st.dispatch_cb = bld_dispatch_count;
    s = bld_run_yield(img, BLD_BASE + 4u, &st, 1000);
    if (check(s == BLD_YIELD_TEXT && st.yield_op == 0xFFu &&
              s_disp_calls == 1, "bld disp: resumable immediate")) return 1;
    s = bld_resume(img, BLD_BASE + 4u, &st, 1000);
    if (check(s == BLD_HALT_FF && s_disp_calls == 1,
              "bld disp: resumable immediate resume")) return 1;

    /* Resumable wait: the callback's nonzero return yields
     * BLD_YIELD_DISPATCH with the operand consumed (ip past F5); resume
     * runs the next F5, which no longer waits. */
    memset(img, 0, sizeof img);
    img[BLD_BASE + 0] = 0xF5;
    img[BLD_BASE + 1] = 0x0E;
    img[BLD_BASE + 2] = 0xF5;
    img[BLD_BASE + 3] = 0x0E;
    img[BLD_BASE + 4] = 0xFF;
    s_disp_calls = 0;
    s_disp_wait_once = 1;
    bld_state_reset(&st);
    st.dispatch_cb = bld_dispatch_wait;
    s = bld_run_yield(img, BLD_BASE + 5u, &st, 1000);
    if (check(s == BLD_YIELD_DISPATCH && st.yield_op == 0xF5u &&
              st.ip == 2u && st.yield_text_len == 0 && s_disp_calls == 1,
              "bld disp: wait yield")) return 1;
    s = bld_resume(img, BLD_BASE + 5u, &st, 1000);
    if (check(s == BLD_YIELD_TEXT && st.yield_op == 0xFFu &&
              s_disp_calls == 2, "bld disp: wait resume")) return 1;
    s = bld_resume(img, BLD_BASE + 5u, &st, 1000);
    if (check(s == BLD_HALT_FF, "bld disp: wait halt")) return 1;

    /* Loop bridge: the outer 0FDC:0008 dispatch 0x0E runs exactly once after
     * the FF exit flag, through the custom dispatcher when installed. */
    loop_bld_set_interactive(0);
    loop_unstage_bld();
    memset(img, 0, sizeof img);
    img[BLD_BASE + 0] = 0xFF;
    if (check(loop_stage_bld(img, BLD_BASE + 1u, 1000) == 1,
              "bld disp: loop stage")) return 1;
    {
        int guard = 0;
        while (loop_bld_active() && guard++ < 1000)
            phase_bld();
        if (check(!loop_bld_active() &&
                  loop_bld_status() == BLD_HALT_FF,
                  "bld disp: loop terminal")) return 1;
        if (check(loop_bld_post_ff_dispatches() == 1,
                  "bld disp: loop post-FF once")) return 1;
        if (check(loop_bld_post_ff_result() == 0,
                  "bld disp: loop post-FF result 0")) return 1;
        if (check(loop_bld_state() != NULL &&
                  loop_bld_state()->state[BLD_STATE_31A] == 0,
                  "bld disp: loop post-FF 0E")) return 1;
    }
    loop_unstage_bld();

    s_disp_calls = 0;
    s_disp_last_case = 0;
    loop_unstage_bld();
    if (check(loop_stage_bld(img, BLD_BASE + 1u, 1000) == 1,
              "bld disp: loop cb stage")) return 1;
    if (check(loop_bld_set_dispatcher(bld_dispatch_count, NULL) == 1,
              "bld disp: loop cb install")) return 1;
    {
        int guard = 0;
        while (loop_bld_active() && guard++ < 1000)
            phase_bld();
        if (check(s_disp_calls == 1 && s_disp_last_case == 0x0E,
                  "bld disp: loop cb post-FF")) return 1;
    }
    loop_unstage_bld();

    /* F5 during the walk + post-FF outer call through the same callback. */
    memset(img, 0, sizeof img);
    img[BLD_BASE + 0] = 0xF5;
    img[BLD_BASE + 1] = 0x0E;
    img[BLD_BASE + 2] = 0xFF;
    s_disp_calls = 0;
    loop_unstage_bld();
    if (check(loop_stage_bld(img, BLD_BASE + 3u, 1000) == 1,
              "bld disp: loop F5 stage")) return 1;
    if (check(loop_bld_set_dispatcher(bld_dispatch_count, NULL) == 1,
              "bld disp: loop F5 install")) return 1;
    {
        int guard = 0;
        while (loop_bld_active() && guard++ < 1000)
            phase_bld();
        if (check(s_disp_calls == 2,
                  "bld disp: loop F5 + post-FF calls")) return 1;
    }
    loop_unstage_bld();

    /* A waiting F5 dispatch keeps the loop session resumable: the next
     * phase_bld call resumes past the F5, and the outer post-FF call still
     * runs once. */
    s_disp_calls = 0;
    s_disp_wait_once = 1;
    loop_unstage_bld();
    if (check(loop_stage_bld(img, BLD_BASE + 3u, 1000) == 1,
              "bld disp: loop wait stage")) return 1;
    if (check(loop_bld_set_dispatcher(bld_dispatch_wait, NULL) == 1,
              "bld disp: loop wait install")) return 1;
    {
        int guard = 0;
        while (loop_bld_active() && guard++ < 1000)
            phase_bld();
        if (check(loop_bld_status() == BLD_HALT_FF &&
                  s_disp_calls == 2 &&
                  loop_bld_post_ff_dispatches() == 1,
                  "bld disp: loop wait resume")) return 1;
    }
    loop_unstage_bld();

    /* Case 0x25 through the loop clears the GameState render gate. */
    memset(img, 0, sizeof img);
    img[BLD_BASE + 0] = 0xF5;
    img[BLD_BASE + 1] = 0x25;
    img[BLD_BASE + 2] = 0xFF;
    g.w014A = 1;
    loop_unstage_bld();
    if (check(loop_stage_bld(img, BLD_BASE + 3u, 1000) == 1,
              "bld disp: loop 25 stage")) return 1;
    if (check(loop_bld_set_dispatcher(bld_dispatch_count, NULL) == 1,
              "bld disp: loop 25 install")) return 1;
    {
        int guard = 0;
        while (loop_bld_active() && guard++ < 1000)
            phase_bld();
        if (check(g.w014A == 0, "bld disp: loop 25 w014A")) return 1;
        if (check(loop_bld_state() != NULL &&
                  loop_bld_state()->units[0] == 0xFF,
                  "bld disp: loop 25 C614")) return 1;
    }
    g.w014A = 1;   /* restore the render gate for later groups */
    loop_unstage_bld();

    return 0;
}

/* --- Phase B text-window engine (1E56:0281/0388/03F5/07CB) + verified BLD
 * render-event bridge + legacy resumable BARRACKS yield integration.
 * HARNESS-only tests (not ported behavior): synthetic glyph table for pixel
 * checks (space glyph zero, all other glyphs 0x80 per row so cell
 * top-left=fg/pixel+1=bg). BARRACKS is staged through bld_load_raw ->
 * loop_stage_bld and advanced one yield per frame: the verified bridge
 * consumes synchronous interpreter events (FE id6 window / FD clear / FA
 * frame / FC exact inline text) while a separate legacy harness test feeds
 * BLD_YIELD_TEXT slices (minus the harness trailing '\n') to a local
 * descriptor-2 window and accounts them against the one-shot pins. */
#define TW_EV_MAX 128u
#define TW_EV_TEXT_MAX 160u

typedef struct {
    BldEvent ev[TW_EV_MAX];
    char text[TW_EV_MAX][TW_EV_TEXT_MAX];
    unsigned count;
} TwEvLog;

static void tw_ev_reset(TwEvLog *log)
{
    memset(log, 0, sizeof *log);
}

static void tw_ev_sink(void *ctx, const BldEvent *ev)
{
    TwEvLog *log = (TwEvLog *)ctx;
    if (!ev || log->count >= TW_EV_MAX)
        return;
    {
        unsigned i = log->count++;
        log->ev[i] = *ev;
        log->text[i][0] = '\0';
        if (ev->str && ev->str_len < (size_t)TW_EV_TEXT_MAX) {
            if (ev->str_len > 0)
                memcpy(log->text[i], ev->str, ev->str_len);
            log->text[i][ev->str_len] = '\0';
        }
    }
}

static void tw_test_put16(u8 *p, u16 v)
{
    p[0] = (u8)(v & 0xFFu);
    p[1] = (u8)(v >> 8);
}

static u16 tw_test_get16(const u8 *p)
{
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static void tw_test_record(u8 rec[TEXT_WINDOW_RECORD_SIZE],
                           u16 x, u16 y, u16 w, u16 h,
                           u8 fg, u8 bg, u16 cx, u16 cy)
{
    tw_test_put16(rec + 0, x);
    tw_test_put16(rec + 2, y);
    tw_test_put16(rec + 4, w);
    tw_test_put16(rec + 6, h);
    tw_test_put16(rec + 8, fg);
    tw_test_put16(rec + 10, bg);
    tw_test_put16(rec + 12, cx);
    tw_test_put16(rec + 14, cy);
}

static void tw_test_reset(TextWindow *w, u16 x, u16 y, u16 width,
                          u16 height, u8 fg, u8 bg)
{
    w->left_x = x;
    w->top_y = y;
    w->width = width;
    w->height = height;
    w->fg = fg;
    w->bg = bg;
    w->cur_x = 0;
    w->cur_y = 0;
    text_window_clear(w);
}

static u8 tw_test_px(const TextWindow *w, u16 col, u16 row,
                     u16 dx, u16 dy)
{
    u32 x = ((u32)w->left_x + (u32)col) * 8u + (u32)dx;
    u32 y = ((u32)w->top_y + (u32)row) * 8u + (u32)dy;
    return g_fb[(size_t)y * SCREEN_W + x];
}

static int selftest_text_window(void)
{
    static u8 tw_font[FONT_TABLE_SIZE];
    static char tw_seg[BLD_TEXT_CAP + 1u];
    TextWindow w;
    u8 rec[TEXT_WINDOW_RECORD_SIZE];
    unsigned g, r;
    size_t n, staged;
    int i;

    /* Deterministic synthetic glyphs: 8x8 rows, bit7 = leftmost pixel.
     * Space (0x20) is all zero -> draws bg across the cell; every other
     * glyph is 0x80 per row -> leftmost pixel fg, remaining seven bg. */
    memset(tw_font, 0, sizeof tw_font);
    for (g = 0; g < FONT_GLYPHS; g++) {
        if (g == 0x20u)
            continue;
        for (r = 0; r < FONT_GLYPH_SIZE; r++)
            tw_font[g * FONT_GLYPH_SIZE + r] = 0x80u;
    }
    font_table_set(tw_font);

    /* Descriptor load (1E56:0281): 16-byte LE record fields. */
    tw_test_record(rec, 2, 3, 10, 4, 0x0E, 0x01, 5, 2);
    text_window_load(&w, rec);
    if (check(w.left_x == 2 && w.top_y == 3 && w.width == 10 &&
              w.height == 4, "text: desc geom")) return 1;
    if (check(w.fg == 0x0E && w.bg == 0x01 && w.cur_x == 5 &&
              w.cur_y == 2, "text: desc colors/cursor")) return 1;
    /* Live id1 record values from viewport.md: 14,13,25x7,0F/0,17,7. */
    tw_test_record(rec, 14, 13, 25, 7, 0x0F, 0x00, 17, 7);
    text_window_load(&w, rec);
    if (check(w.left_x == 14 && w.top_y == 13 && w.width == 25 &&
              w.height == 7 && w.fg == 0x0F && w.bg == 0x00 &&
              w.cur_x == 17 && w.cur_y == 7,
              "text: desc live id1")) return 1;

    /* Static EXE descriptor table (file 0x2B9B0, len 0x368,
     * sha256 2791222f...): defaults FNV and 1E56:0281 select/save-back. */
    {
        static TextWindowTable twt;
        TextWindow selw;
        u8 orig[TEXT_DESC_TABLE_LEN];
        static u8 staged[TEXT_DESC_TABLE_LEN];
        text_descriptors_defaults(&twt);
        if (check(bld_fnv(twt.records, sizeof twt.records) == 0x2702b38du,
                  "text: desc table fnv")) return 1;
        if (check(twt.current_id == 0 && twt.have_current == 0,
                  "text: desc defaults state")) return 1;
        if (check(tw_test_get16(twt.records + 2u * 16u + 0) == 1 &&
                  tw_test_get16(twt.records + 2u * 16u + 2) == 1 &&
                  tw_test_get16(twt.records + 2u * 16u + 4) == 38 &&
                  tw_test_get16(twt.records + 2u * 16u + 6) == 23 &&
                  tw_test_get16(twt.records + 2u * 16u + 8) == 0x0F &&
                  tw_test_get16(twt.records + 2u * 16u + 10) == 0,
                  "text: desc static id2 geom")) return 1;
        if (check(tw_test_get16(twt.records + 6u * 16u + 0) == 14 &&
                  tw_test_get16(twt.records + 6u * 16u + 2) == 1 &&
                  tw_test_get16(twt.records + 6u * 16u + 4) == 25 &&
                  tw_test_get16(twt.records + 6u * 16u + 6) == 23 &&
                  tw_test_get16(twt.records + 6u * 16u + 8) == 0x0F &&
                  tw_test_get16(twt.records + 6u * 16u + 10) == 0,
                  "text: desc static id6 geom")) return 1;

        /* First select must not write back a previous descriptor. */
        memcpy(orig, twt.records, sizeof orig);
        if (check(text_window_select(&twt, &selw, 2u) == 1,
                  "text: select id2")) return 1;
        if (check(memcmp(orig, twt.records, sizeof orig) == 0 &&
                  twt.current_id == 2 && twt.have_current == 1,
                  "text: first select no saveback")) return 1;
        if (check(selw.left_x == 1 && selw.top_y == 1 &&
                  selw.width == 38 && selw.height == 23 &&
                  selw.fg == 0x0F && selw.bg == 0 &&
                  selw.cur_x == 0 && selw.cur_y == 0,
                  "text: select id2 load")) return 1;

        /* Invalid ids reject and leave state untouched. */
        memcpy(orig, twt.records, sizeof orig);
        if (check(text_window_select(&twt, &selw, 9u) == 0 &&
                  text_window_select(&twt, &selw, 0xFFFFu) == 0 &&
                  text_window_select(NULL, &selw, 2u) == 0 &&
                  text_window_select(&twt, NULL, 2u) == 0 &&
                  twt.current_id == 2 && twt.have_current == 1 &&
                  memcmp(orig, twt.records, sizeof orig) == 0,
                  "text: select bounds guard")) return 1;

        /* Select id6: live id2 fg/bg/cursor words saved at +8/+A/+C/+E. */
        selw.fg = 0x0A;
        selw.bg = 0x03;
        selw.cur_x = 17;
        selw.cur_y = 9;
        if (check(text_window_select(&twt, &selw, 6u) == 1,
                  "text: select id6")) return 1;
        if (check(tw_test_get16(twt.records + 2u * 16u + 8) == 0x000A &&
                  tw_test_get16(twt.records + 2u * 16u + 10) == 0x0003 &&
                  tw_test_get16(twt.records + 2u * 16u + 12) == 17 &&
                  tw_test_get16(twt.records + 2u * 16u + 14) == 9,
                  "text: select id2 saveback")) return 1;
        if (check(selw.left_x == 14 && selw.top_y == 1 &&
                  selw.width == 25 && selw.height == 23 &&
                  selw.fg == 0x0F && selw.bg == 0 &&
                  selw.cur_x == 0 && selw.cur_y == 0,
                  "text: select id6 load")) return 1;
        if (check(text_window_select(&twt, &selw, 2u) == 1 &&
                  selw.left_x == 1 && selw.top_y == 1 &&
                  selw.width == 38 && selw.height == 23 &&
                  selw.fg == 0x0A && selw.bg == 0x03 &&
                  selw.cur_x == 17 && selw.cur_y == 9,
                  "text: select id2 reload saved")) return 1;

        /* HARNESS override: copy prefix, zero tail, reset current state. */
        memcpy(staged, twt.records, sizeof staged);
        staged[2u * 16u + 0] = 0x21;
        if (check(text_descriptors_stage(&twt, staged, 0x90u) == 1 &&
                  twt.records[2u * 16u + 0] == 0x21 &&
                  twt.records[0x90] == 0 && twt.current_id == 0 &&
                  twt.have_current == 0,
                  "text: desc stage override")) return 1;
        if (check(text_descriptors_stage(&twt, staged, 0) == 0 &&
                  text_descriptors_stage(&twt, staged,
                                         TEXT_DESC_TABLE_LEN + 1u) == 0 &&
                  text_descriptors_stage(NULL, staged, 16u) == 0 &&
                  text_descriptors_stage(&twt, NULL, 16u) == 0,
                  "text: desc stage guards")) return 1;
        text_descriptors_defaults(&twt);
    }

    /* Clear (1E56:0388): fill rect with bg + reset cursor. */
    render_clear(0x05);
    text_window_clear(&w);
    if (check(w.cur_x == 0 && w.cur_y == 0, "text: clear cursor")) return 1;
    if (check(g_fb[(size_t)(13u * 8u) * SCREEN_W + 14u * 8u] == 0x00 &&
              g_fb[(size_t)(13u * 8u + 55u) * SCREEN_W +
                   14u * 8u + 199u] == 0x00 &&
              g_fb[(size_t)(13u * 8u) * SCREEN_W + 14u * 8u - 1u] == 0x05 &&
              g_fb[(size_t)(13u * 8u - 1u) * SCREEN_W + 14u * 8u] == 0x05 &&
              g_fb[(size_t)(13u * 8u + 56u) * SCREEN_W + 14u * 8u] == 0x05,
              "text: clear fill/bounds")) return 1;

    /* 03F5 plain text: draw at cursor, end flush linefeed=0 advances. */
    tw_test_reset(&w, 1, 2, 10, 4, 15, 2);
    if (check(text_03f5(&w, (const u8 *)"AB") == 2,
              "text: plain ret")) return 1;
    if (check(w.cur_x == 2 && w.cur_y == 0, "text: plain cursor")) return 1;
    if (check(tw_test_px(&w, 0, 0, 0, 0) == 15 &&
              tw_test_px(&w, 0, 0, 1, 0) == 2 &&
              tw_test_px(&w, 1, 0, 0, 0) == 15 &&
              tw_test_px(&w, 1, 0, 1, 0) == 2 &&
              tw_test_px(&w, 2, 0, 0, 0) == 2,
              "text: plain pixels")) return 1;

    /* 0x0D newline/flush. */
    tw_test_reset(&w, 1, 2, 10, 4, 15, 2);
    {
        static const u8 s[] = { 'A', 0x0D, 'B', 0 };
        if (check(text_03f5(&w, s) == 3, "text: 0D ret")) return 1;
    }
    if (check(w.cur_x == 1 && w.cur_y == 1, "text: 0D cursor")) return 1;
    if (check(tw_test_px(&w, 0, 0, 0, 0) == 15 &&
              tw_test_px(&w, 0, 1, 0, 0) == 15 &&
              tw_test_px(&w, 1, 1, 0, 0) == 2,
              "text: 0D pixels")) return 1;

    /* 0x02 bg change after flush. */
    tw_test_reset(&w, 1, 2, 10, 4, 15, 2);
    {
        static const u8 s[] = { 'A', 0x02, 4, 'B', 0 };
        if (check(text_03f5(&w, s) == 4, "text: 02 ret")) return 1;
    }
    if (check(w.cur_x == 2 && w.cur_y == 0 && w.bg == 4,
              "text: 02 state")) return 1;
    if (check(tw_test_px(&w, 0, 0, 0, 0) == 15 &&
              tw_test_px(&w, 0, 0, 1, 0) == 2 &&
              tw_test_px(&w, 1, 0, 0, 0) == 15 &&
              tw_test_px(&w, 1, 0, 1, 0) == 4,
              "text: 02 pixels")) return 1;

    /* 0x06 fg change after flush. */
    tw_test_reset(&w, 1, 2, 10, 4, 15, 2);
    {
        static const u8 s[] = { 0x06, 14, 'B', 0 };
        if (check(text_03f5(&w, s) == 3, "text: 06 ret")) return 1;
    }
    if (check(w.cur_x == 1 && w.cur_y == 0 && w.fg == 14,
              "text: 06 state")) return 1;
    if (check(tw_test_px(&w, 0, 0, 0, 0) == 14 &&
              tw_test_px(&w, 0, 0, 1, 0) == 2,
              "text: 06 pixels")) return 1;

    /* 0x09 cursorX set, and >= width wrap to 0. */
    tw_test_reset(&w, 1, 2, 10, 4, 15, 2);
    {
        static const u8 s[] = { 'A', 0x09, 5, 'B', 0 };
        if (check(text_03f5(&w, s) == 4, "text: 09 ret")) return 1;
    }
    if (check(w.cur_x == 6 && w.cur_y == 0, "text: 09 cursor")) return 1;
    if (check(tw_test_px(&w, 0, 0, 0, 0) == 15 &&
              tw_test_px(&w, 1, 0, 0, 0) == 2 &&
              tw_test_px(&w, 4, 0, 0, 0) == 2 &&
              tw_test_px(&w, 5, 0, 0, 0) == 15,
              "text: 09 pixels")) return 1;
    tw_test_reset(&w, 1, 2, 10, 4, 15, 2);
    {
        static const u8 s[] = { 0x09, 10, 'B', 0 };
        if (check(text_03f5(&w, s) == 3, "text: 09 wrap ret")) return 1;
    }
    if (check(w.cur_x == 1 && w.cur_y == 0 &&
              tw_test_px(&w, 0, 0, 0, 0) == 15,
              "text: 09 wrap to 0")) return 1;

    /* 0x13 pad-to-column: pads to column 6 then B lands at col 6. */
    tw_test_reset(&w, 1, 2, 10, 4, 15, 2);
    {
        static const u8 s[] = { 0x13, 6, 'B', 0 };
        if (check(text_03f5(&w, s) == 3, "text: 13 ret")) return 1;
    }
    if (check(w.cur_x == 7 && w.cur_y == 0, "text: 13 cursor")) return 1;
    for (i = 0; i < 6; i++) {
        if (check(tw_test_px(&w, (u16)i, 0, 0, 0) == 2,
                  "text: 13 pad bg")) return 1;
    }
    if (check(tw_test_px(&w, 6, 0, 0, 0) == 15,
              "text: 13 col6")) return 1;
    /* target <= cursorX skips the pad/append entirely. */
    tw_test_reset(&w, 1, 2, 10, 4, 15, 2);
    w.cur_x = 4;
    {
        static const u8 s[] = { 0x13, 2, 'B', 0 };
        if (check(text_03f5(&w, s) == 3, "text: 13 skip ret")) return 1;
    }
    if (check(w.cur_x == 5 && w.cur_y == 0 &&
              tw_test_px(&w, 4, 0, 0, 0) == 15,
              "text: 13 skip branch")) return 1;

    /* 0x20 word wrap: fits on same line, then overflow flushes at width. */
    tw_test_reset(&w, 1, 2, 10, 4, 15, 2);
    if (check(text_03f5(&w, (const u8 *)"AB CD") == 5,
              "text: 20 fit ret")) return 1;
    if (check(w.cur_x == 5 && w.cur_y == 0 &&
              tw_test_px(&w, 0, 0, 0, 0) == 15 &&
              tw_test_px(&w, 1, 0, 0, 0) == 15 &&
              tw_test_px(&w, 2, 0, 0, 0) == 2 &&
              tw_test_px(&w, 3, 0, 0, 0) == 15 &&
              tw_test_px(&w, 4, 0, 0, 0) == 15 &&
              tw_test_px(&w, 5, 0, 0, 0) == 2,
              "text: 20 fit wrap")) return 1;
    tw_test_reset(&w, 1, 2, 5, 5, 15, 2);
    if (check(text_03f5(&w, (const u8 *)"AB CDEF GH") == 10,
              "text: 20 wrap ret")) return 1;
    if (check(w.cur_x == 2 && w.cur_y == 2, "text: 20 wrap cursor"))
        return 1;
    if (check(tw_test_px(&w, 0, 0, 0, 0) == 15 &&
              tw_test_px(&w, 1, 0, 0, 0) == 15 &&
              tw_test_px(&w, 2, 0, 0, 0) == 2 &&
              tw_test_px(&w, 3, 0, 0, 0) == 2 &&
              tw_test_px(&w, 0, 1, 0, 0) == 15 &&
              tw_test_px(&w, 1, 1, 0, 0) == 15 &&
              tw_test_px(&w, 2, 1, 0, 0) == 15 &&
              tw_test_px(&w, 3, 1, 0, 0) == 15 &&
              tw_test_px(&w, 4, 1, 0, 0) == 2 &&
              tw_test_px(&w, 0, 2, 0, 0) == 15 &&
              tw_test_px(&w, 1, 2, 0, 0) == 15 &&
              tw_test_px(&w, 2, 2, 0, 0) == 2,
              "text: 20 wrap pixels")) return 1;

    /* Character-level wrap when chunk reaches width-1. */
    tw_test_reset(&w, 1, 2, 4, 4, 15, 2);
    if (check(text_03f5(&w, (const u8 *)"ABCDE") == 5,
              "text: charwrap ret")) return 1;
    if (check(w.cur_x == 1 && w.cur_y == 1 &&
              tw_test_px(&w, 0, 0, 0, 0) == 15 &&
              tw_test_px(&w, 3, 0, 0, 0) == 15 &&
              tw_test_px(&w, 0, 1, 0, 0) == 15 &&
              tw_test_px(&w, 1, 1, 0, 0) == 2,
              "text: charwrap pixels")) return 1;

    /* bit7: mask to 7 bits, process char, then stop (C not processed). */
    tw_test_reset(&w, 1, 2, 10, 4, 15, 2);
    {
        static const u8 s[] = { 'A', (u8)('B' | 0x80u), 'C', 0 };
        if (check(text_03f5(&w, s) == 2, "text: bit7 ret")) return 1;
    }
    if (check(w.cur_x == 2 && w.cur_y == 0 &&
              tw_test_px(&w, 0, 0, 0, 0) == 15 &&
              tw_test_px(&w, 1, 0, 0, 0) == 15 &&
              tw_test_px(&w, 2, 0, 0, 0) == 2,
              "text: bit7 stop")) return 1;

    /* 07CB non-scroll: inline draw, advance, linefeed, width wrap. */
    tw_test_reset(&w, 2, 1, 10, 4, 15, 2);
    if (check(text_07cb(&w, "AB", 0) == 0, "text: 07cb ret")) return 1;
    if (check(w.cur_x == 2 && w.cur_y == 0 &&
              tw_test_px(&w, 0, 0, 0, 0) == 15 &&
              tw_test_px(&w, 1, 0, 0, 0) == 15 &&
              tw_test_px(&w, 2, 0, 0, 0) == 2,
              "text: 07cb advance")) return 1;
    if (check(text_07cb(&w, "CD", 1) == 0, "text: 07cb lf ret")) return 1;
    if (check(w.cur_x == 0 && w.cur_y == 1 &&
              tw_test_px(&w, 2, 0, 0, 0) == 15 &&
              tw_test_px(&w, 3, 0, 0, 0) == 15 &&
              tw_test_px(&w, 4, 0, 0, 0) == 2 &&
              tw_test_px(&w, 0, 1, 0, 0) == 2,
              "text: 07cb linefeed")) return 1;
    tw_test_reset(&w, 2, 1, 5, 4, 15, 2);
    w.cur_x = 3;
    if (check(text_07cb(&w, "AB", 0) == 0, "text: 07cb wrap ret"))
        return 1;
    if (check(w.cur_x == 0 && w.cur_y == 1 &&
              tw_test_px(&w, 3, 0, 0, 0) == 15 &&
              tw_test_px(&w, 4, 0, 0, 0) == 15 &&
              tw_test_px(&w, 0, 0, 0, 0) == 2,
              "text: 07cb width wrap")) return 1;

    /* 07CB scroll path: pad, scroll one 8-px text row, clear bottom row
     * with bg, draw at bottom; linefeed=0 uses original strlen for cursor
     * advance and pins cur_y=height-1. */
    render_clear(0x05);
    tw_test_reset(&w, 1, 1, 6, 3, 15, 2);
    if (check(text_07cb(&w, "A", 1) == 0 &&
              text_07cb(&w, "BB", 1) == 0 &&
              text_07cb(&w, "CCC", 1) == 0,
              "text: scroll prep")) return 1;
    if (check(w.cur_x == 0 && w.cur_y == 3,
              "text: scroll prep cursor")) return 1;
    if (check(text_07cb(&w, "D", 0) == 0, "text: scroll ret")) return 1;
    if (check(w.cur_x == 1 && w.cur_y == 2, "text: scroll cursor"))
        return 1;
    if (check(tw_test_px(&w, 0, 0, 0, 0) == 15 &&
              tw_test_px(&w, 1, 0, 0, 0) == 15 &&
              tw_test_px(&w, 2, 0, 0, 0) == 2 &&
              tw_test_px(&w, 0, 1, 0, 0) == 15 &&
              tw_test_px(&w, 1, 1, 0, 0) == 15 &&
              tw_test_px(&w, 2, 1, 0, 0) == 15 &&
              tw_test_px(&w, 3, 1, 0, 0) == 2 &&
              tw_test_px(&w, 0, 2, 0, 0) == 15 &&
              tw_test_px(&w, 1, 2, 0, 0) == 2 &&
              tw_test_px(&w, 5, 2, 0, 0) == 2,
              "text: scroll rows/pad")) return 1;
    if (check(g_fb[(size_t)(1u * 8u) * SCREEN_W + 1u * 8u - 1u] == 0x05 &&
              g_fb[(size_t)(1u * 8u - 1u) * SCREEN_W + 1u * 8u] == 0x05,
              "text: scroll outside bounds")) return 1;
    /* Decoded 07CB quirk: scroll path with linefeed!=0 increments the
     * existing cur_y (3 -> 4) rather than clamping to height-1. */
    w.cur_x = 0;
    w.cur_y = 3;
    if (check(text_07cb(&w, "E", 1) == 0, "text: scroll lf ret"))
        return 1;
    if (check(w.cur_x == 0 && w.cur_y == 4, "text: scroll lf cursor"))
        return 1;
    if (check(tw_test_px(&w, 0, 0, 0, 0) == 15 &&
              tw_test_px(&w, 1, 0, 0, 0) == 15 &&
              tw_test_px(&w, 2, 0, 0, 0) == 15 &&
              tw_test_px(&w, 3, 0, 0, 0) == 2 &&
              tw_test_px(&w, 0, 1, 0, 0) == 15 &&
              tw_test_px(&w, 1, 1, 0, 0) == 2 &&
              tw_test_px(&w, 0, 2, 0, 0) == 15 &&
              tw_test_px(&w, 1, 2, 0, 0) == 2,
              "text: scroll lf rows")) return 1;
    if (check(text_07cb(NULL, "x", 0) == -1 &&
              text_03f5(&w, NULL) == -1, "text: null guard")) return 1;

    /* Verified synchronous render-event sink: synthetic stream
     * FE 02 FD FA 00 F0 05 03 FC "AB" 00 FF must emit WINDOW(2), CLEAR,
     * FRAME(0), CURSOR(5,3), TEXT("AB",2), HALT in both one-shot and
     * resumable walks without changing legacy text/trace pins. */
    {
        static u8 syn_img[BLD_BASE + 13u];
        static const u8 syn_stream[13] = {
            0xFEu, 0x02u, 0xFDu, 0xFAu, 0x00u, 0xF0u, 0x05u, 0x03u,
            0xFCu, 'A', 'B', 0x00u, 0xFFu
        };
        static const struct {
            BldEventKind kind;
            u8 op;
            unsigned ip;
            u16 arg0;
            u16 arg1;
            size_t str_len;
        } EXP[6] = {
            { BLD_EV_WINDOW, 0xFEu, 0u, 2u, 0u, 0u },
            { BLD_EV_CLEAR, 0xFDu, 2u, 0u, 0u, 0u },
            { BLD_EV_FRAME, 0xFAu, 3u, 0u, 0u, 0u },
            { BLD_EV_CURSOR, 0xF0u, 5u, 5u, 3u, 0u },
            { BLD_EV_TEXT, 0xFCu, 8u, 0u, 0u, 2u },
            { BLD_EV_HALT, 0xFFu, 12u, 0u, 0u, 0u }
        };
        static TwEvLog log1, log2;
        BldState st1, st2;
        BldStatus st;
        size_t ylen = 0;
        int nyields = 0;
        unsigned k;
        memset(syn_img, 0, sizeof syn_img);
        memcpy(syn_img + BLD_BASE, syn_stream, sizeof syn_stream);

        bld_state_reset(&st1);
        tw_ev_reset(&log1);
        st1.event_sink = tw_ev_sink;
        st1.event_ctx = &log1;
        st = bld_run(syn_img, sizeof syn_img, &st1, 100000);
        if (check(st == BLD_HALT_FF, "bld ev: oneshot halt")) return 1;
        if (check(log1.count == 6u, "bld ev: oneshot count")) return 1;
        for (k = 0; k < 6u; k++) {
            const BldEvent *ev = &log1.ev[k];
            if (check(ev->kind == EXP[k].kind && ev->op == EXP[k].op &&
                      ev->ip == EXP[k].ip &&
                      ev->arg0 == EXP[k].arg0 &&
                      ev->arg1 == EXP[k].arg1 &&
                      ev->str_len == EXP[k].str_len,
                      "bld ev: oneshot fields")) return 1;
            if (EXP[k].kind == BLD_EV_TEXT) {
                if (check(ev->str != NULL &&
                          memcmp(log1.text[k], "AB", 2) == 0 &&
                          log1.text[k][2] == '\0',
                          "bld ev: oneshot text ptr/bytes")) return 1;
            } else if (check(ev->str == NULL,
                             "bld ev: nontext str null")) return 1;
        }
        if (check(st1.text_len == 4u &&
                  memcmp(st1.text, "\nAB\n", 4) == 0 &&
                  bld_fnv((const u8 *)st1.text, st1.text_len) ==
                      0x47607e38u,
                  "bld ev: oneshot text pin")) return 1;
        if (check(bld_fnv((const u8 *)st1.trace, st1.trace_len) ==
                      0xa7177417u,
                  "bld ev: oneshot trace pin")) return 1;

        bld_state_reset(&st2);
        tw_ev_reset(&log2);
        st2.event_sink = tw_ev_sink;
        st2.event_ctx = &log2;
        st = bld_resume_walk(syn_img, sizeof syn_img, &st2, 100000,
                             bld_yieldbuf, &ylen, &nyields);
        if (check(st == BLD_HALT_FF && nyields > 0,
                  "bld ev: resume halt/yields")) return 1;
        if (check(log2.count == 6u, "bld ev: resume count")) return 1;
        for (k = 0; k < 6u; k++) {
            const BldEvent *a = &log1.ev[k];
            const BldEvent *b = &log2.ev[k];
            if (check(a->kind == b->kind && a->op == b->op &&
                      a->ip == b->ip && a->arg0 == b->arg0 &&
                      a->arg1 == b->arg1 && a->str_len == b->str_len &&
                      (a->str != NULL) == (b->str != NULL),
                      "bld ev: resume fields match")) return 1;
            if (a->kind == BLD_EV_TEXT &&
                check(memcmp(log1.text[k], log2.text[k], a->str_len) == 0,
                      "bld ev: resume text match")) return 1;
        }
        if (check(st2.text_len == st1.text_len &&
                  memcmp(st2.text, st1.text, st1.text_len) == 0 &&
                  bld_fnv((const u8 *)st2.text, st2.text_len) ==
                      0x47607e38u &&
                  bld_fnv((const u8 *)st2.trace, st2.trace_len) ==
                      0xa7177417u &&
                  ylen == 4u && memcmp(bld_yieldbuf, "\nAB\n", 4) == 0,
                  "bld ev: resume pins unchanged")) return 1;
    }

    /* Loop render bridge with synthetic font: FE id2, FD clear, FA frame0,
     * F0 cursor(5,3), FC raw controls (06 0A 'A' 0D 'B') must draw through
     * text_03f5 unchanged (no injected newline) into the static id2 window
     * at absolute (1,1,38x23), clearing the window rect first. */
    {
        static u8 br_img[BLD_BASE + 16u];
        static const u8 br_stream[16] = {
            0xFEu, 0x02u, 0xFDu, 0xFAu, 0x00u, 0xF0u, 0x05u, 0x03u,
            0xFCu, 0x06u, 0x0Au, 'A', 0x0Du, 'B', 0x00u, 0xFFu
        };
        const BldState *ps;
        const TextWindow *bw;
        int guard = 0;
        memset(br_img, 0, sizeof br_img);
        memcpy(br_img + BLD_BASE, br_stream, sizeof br_stream);
        render_clear(0x05);
        loop_unstage_bld();
        if (check(loop_stage_bld(br_img, sizeof br_img, 100000) == 1,
                  "text: bridge stage")) return 1;
        phase_bld();
        ps = loop_bld_state();
        bw = loop_bld_window();
        if (check(loop_bld_status() == BLD_YIELD_TEXT && ps != NULL &&
                  ps->ip == 9u && ps->yield_op == 0xFCu,
                  "text: bridge FC yield")) return 1;
        if (check(bw != NULL && bw->left_x == 1 && bw->top_y == 1 &&
                  bw->width == 38 && bw->height == 23 &&
                  bw->fg == 0x0Au && bw->bg == 0x00u &&
                  bw->cur_x == 1u && bw->cur_y == 4u,
                  "text: bridge window state")) return 1;
        if (check(loop_bld_event_count(BLD_EV_WINDOW) == 1u &&
                  loop_bld_event_count(BLD_EV_CLEAR) == 1u &&
                  loop_bld_event_count(BLD_EV_FRAME) == 1u &&
                  loop_bld_event_count(BLD_EV_CURSOR) == 1u &&
                  loop_bld_event_count(BLD_EV_TEXT) == 1u &&
                  loop_bld_event_count(BLD_EV_HALT) == 0u &&
                  loop_bld_event_count(BLD_EV_WAIT) == 0u &&
                  loop_bld_event_count(BLD_EV_DISPATCH) == 0u &&
                  loop_bld_event_count(BLD_EV_SOUND) == 0u &&
                  loop_bld_last_frame_id() == 0,
                  "text: bridge event counts")) return 1;
        if (check(tw_test_px(bw, 5, 3, 0, 0) == 0x0Au &&
                  tw_test_px(bw, 5, 3, 1, 0) == 0x00u &&
                  tw_test_px(bw, 0, 4, 0, 0) == 0x0Au &&
                  tw_test_px(bw, 0, 3, 0, 0) == 0x00u &&
                  tw_test_px(bw, 37, 22, 0, 0) == 0x00u &&
                  g_fb[0] == 0x0Fu,
                  "text: bridge F0/controls/clear/frame pixels")) return 1;
        while (loop_bld_active() && guard++ < 100)
            phase_bld();
        if (check(!loop_bld_active() &&
                  loop_bld_status() == BLD_HALT_FF &&
                  loop_bld_event_count(BLD_EV_HALT) == 1u,
                  "text: bridge terminal")) return 1;
        loop_unstage_bld();
        if (check(loop_bld_window() == NULL &&
                  loop_bld_last_frame_id() == -1 &&
                  loop_bld_event_count(BLD_EV_TEXT) == 0u,
                  "text: bridge unstage reset")) return 1;
    }

    /* BARRACKS legacy harness yield + verified render bridge: stage through
     * bld_load_raw -> loop_stage_bld. The stream starts FE 06 and selects
     * static descriptor id6 (14,1,25x23,0F/0); the bridge consumes events and
     * draws the exact inline FC text before the F9 input yield. A separate
     * LOCAL harness descriptor-2 window (1,1,38x23,0F/0) receives each legacy
     * BLD_YIELD_TEXT slice (minus the harness trailing '\n') for byte
     * accounting; that descriptor is NOT the stream-selected id6. Assert
     * bridge events/geometry/pixels and FNV pins 0x2889ccb5/0xcd7c09df. */
    n = bld_load("BARRACKS");
    if (n == 0) {
        selftest_skip("text window BARRACKS yield integration",
                      "original/bld/BARRACKS.BLD");
        return 0;
    }
    staged = bld_load_raw(bld_imgbuf, sizeof bld_imgbuf, bld_filebuf, n);
    if (check(staged != 0, "text: barracks stage loader")) return 1;
    /* Direct one-shot event audit: WINDOW id6, CLEAR, FRAME0, exact 133-byte
     * FC opening slice (5x 0x0D, no injected '\n'), HALT at default 0x0BA9. */
    {
        static const u8 opening[] =
            "You are in the cadet barracks.  This is the place that you call "
            "\"home.\"\r\rDo you want to:\rLeave barracks\rCatch some "
            "Z's\rTalk to others";
        static TwEvLog blog;
        BldState bst;
        unsigned crs = 0, j;
        bld_state_reset(&bst);
        tw_ev_reset(&blog);
        bst.event_sink = tw_ev_sink;
        bst.event_ctx = &blog;
        if (check(bld_run(bld_imgbuf, staged, &bst, 100000) ==
                      BLD_HALT_FF,
                  "text: barracks sink halt")) return 1;
        if (check(sizeof opening - 1u == 133u && blog.count == 5u &&
                  blog.ev[0].kind == BLD_EV_WINDOW &&
                  blog.ev[0].op == 0xFEu && blog.ev[0].ip == 0u &&
                  blog.ev[0].arg0 == 6u &&
                  blog.ev[1].kind == BLD_EV_CLEAR &&
                  blog.ev[1].op == 0xFDu && blog.ev[1].ip == 2u &&
                  blog.ev[2].kind == BLD_EV_FRAME &&
                  blog.ev[2].op == 0xFAu && blog.ev[2].ip == 3u &&
                  blog.ev[2].arg0 == 0u &&
                  blog.ev[3].kind == BLD_EV_TEXT &&
                  blog.ev[3].op == 0xFCu && blog.ev[3].ip == 5u &&
                  blog.ev[3].str_len == 133u &&
                  blog.ev[4].kind == BLD_EV_HALT &&
                  blog.ev[4].op == 0xFFu && blog.ev[4].ip == 0x0BA9u,
                  "text: barracks event sequence")) return 1;
        for (j = 0; j < 133u; j++) {
            if ((u8)blog.text[3][j] == 0x0Du)
                crs++;
        }
        if (check(crs == 5u &&
                  memcmp(blog.text[3], opening, 133u) == 0 &&
                  blog.text[3][133] == '\0' &&
                  blog.text[3][132] == 's',
                  "text: barracks exact FC opening slice")) return 1;
        if (check(bld_fnv((const u8 *)bst.text, bst.text_len) ==
                      0x2889ccb5u &&
                  bld_fnv((const u8 *)bst.trace, bst.trace_len) ==
                      0xcd7c09dfu,
                  "text: barracks sink fnv pins")) return 1;
    }
    /* Local legacy harness descriptor (separate from bridge's stream id6). */
    tw_test_record(rec, 1, 1, 38, 23, 0x0F, 0x00, 0, 0);
    text_window_load(&w, rec);
    render_clear(0x09);
    text_window_clear(&w);
    loop_unstage_bld();
    if (check(loop_stage_bld(bld_imgbuf, staged, 100000) == 1,
              "text: barracks stage")) return 1;
    {
        size_t seen = 0;
        int yields = 0;
        int input_yields = 0;
        int guard = 0;
        int fg_seen = 0;
        int first_input_checked = 0;
        const BldState *ps = NULL;
        while (loop_bld_active() && guard++ < 100000) {
            BldStatus s;
            phase_bld();
            s = loop_bld_status();
            ps = loop_bld_state();
            if (s == BLD_YIELD_TEXT) {
                size_t off, len, seglen;
                if (check(ps != NULL, "text: barracks state")) return 1;
                off = ps->yield_text_off;
                len = ps->yield_text_len;
                if (check(off == seen && off <= ps->text_len &&
                          len <= ps->text_len - off,
                          "text: barracks slice tiling")) return 1;
                if (check(len > 0, "text: barracks text yield len"))
                    return 1;
                memcpy(tw_seg, ps->text + off, len);
                tw_seg[len] = '\0';
                seglen = len;
                if (seglen > 0 && tw_seg[seglen - 1u] == '\n') {
                    seglen--;
                    tw_seg[seglen] = '\0';
                }
                if (check(text_03f5(&w, (const u8 *)tw_seg) ==
                          (int)seglen, "text: barracks 03F5 consume")) {
                    fprintf(stderr,
                            "selftest: text: BARRACKS slice %d len %zu\n",
                            yields, seglen);
                    return 1;
                }
                seen += len;
                yields++;
            } else if (s == BLD_YIELD_INPUT) {
                if (check(ps != NULL &&
                          ps->yield_op == 0xF9u &&
                          ps->yield_text_len == 0,
                          "text: barracks F9 input yield")) return 1;
                if (!first_input_checked) {
                    const TextWindow *bw = loop_bld_window();
                    first_input_checked = 1;
                    if (check(ps->ip == 0x8Cu &&
                              bld_imgbuf[BLD_BASE + 0x8Cu] == 0xF9u &&
                              bld_imgbuf[BLD_BASE + 0x8Du] == 0x13u,
                              "text: barracks F9 ip/menu")) return 1;
                    if (check(bw != NULL && bw->left_x == 14 &&
                              bw->top_y == 1 && bw->width == 25 &&
                              bw->height == 23 && bw->fg == 0x0Fu &&
                              bw->bg == 0x00u,
                              "text: barracks id6 window geom")) return 1;
                    if (check(loop_bld_event_count(BLD_EV_WINDOW) == 1u &&
                              loop_bld_event_count(BLD_EV_CLEAR) == 1u &&
                              loop_bld_event_count(BLD_EV_FRAME) == 1u &&
                              loop_bld_event_count(BLD_EV_TEXT) == 1u &&
                              loop_bld_event_count(BLD_EV_CURSOR) == 0u &&
                              loop_bld_event_count(BLD_EV_WAIT) == 0u &&
                              loop_bld_event_count(BLD_EV_DISPATCH) == 0u &&
                              loop_bld_event_count(BLD_EV_HALT) == 0u &&
                              loop_bld_event_count(BLD_EV_SOUND) == 0u &&
                              loop_bld_last_frame_id() == 0,
                              "text: barracks bridge events at F9")) return 1;
                    if (check(tw_test_px(bw, 0, 0, 0, 0) == 0x0Fu &&
                              tw_test_px(bw, 0, 0, 1, 0) == 0x00u,
                              "text: barracks opening drawn at F9"))
                        return 1;
                }
                input_yields++;
            }
        }
        if (check(!loop_bld_active(), "text: barracks terminal")) return 1;
        if (check(loop_bld_status() == BLD_HALT_FF,
                  "text: barracks halt ff")) return 1;
        if (check(ps != NULL, "text: barracks final state")) return 1;
        if (check(input_yields == 1,
                  "text: barracks one F9 input yield")) return 1;
        if (check(yields > 0 && seen == ps->text_len,
                  "text: barracks every yield accounted")) return 1;
        if (check(ps->text_len >=
                      sizeof("\nYou are in the cadet barracks.") - 1u &&
                  memcmp(ps->text, "\nYou are in the cadet barracks.",
                         sizeof("\nYou are in the cadet barracks.") - 1u)
                      == 0,
                  "text: barracks corrected opening")) return 1;
        if (check(bld_fnv((const u8 *)ps->text, ps->text_len) ==
                  0x2889ccb5u, "text: barracks text fnv pin")) return 1;
        if (check(bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                  0xcd7c09dfu, "text: barracks trace fnv pin")) return 1;
        if (check(bld_trace_has(ps,
                                "OP 008C F9 menu=13 idx=0 ->0BA9") &&
                  bld_trace_has(ps, "OP 0BA9 FF"),
                  "text: barracks default menu path")) return 1;
        if (check(loop_bld_last_frame_id() == 0 &&
                  loop_bld_event_count(BLD_EV_WINDOW) == 1u &&
                  loop_bld_event_count(BLD_EV_CLEAR) == 1u &&
                  loop_bld_event_count(BLD_EV_FRAME) == 1u &&
                  loop_bld_event_count(BLD_EV_TEXT) == 1u &&
                  loop_bld_event_count(BLD_EV_HALT) == 1u &&
                  loop_bld_event_count(BLD_EV_WAIT) == 0u &&
                  loop_bld_event_count(BLD_EV_DISPATCH) == 0u &&
                  loop_bld_event_count(BLD_EV_SOUND) == 0u,
                  "text: barracks final bridge counts")) return 1;
        {
            const TextWindow *fbw = loop_bld_window();
            if (check(fbw != NULL && fbw->left_x == 14 &&
                      fbw->top_y == 1 && fbw->width == 25 &&
                      fbw->height == 23 && fbw->fg == 0x0Fu &&
                      fbw->bg == 0x00u,
                      "text: barracks final id6 window")) return 1;
        }
        for (i = 0; i < SCREEN_N; i++) {
            if (g_fb[i] == 0x0F) {
                fg_seen = 1;
                break;
            }
        }
        if (check(fg_seen, "text: barracks drew glyphs")) return 1;
    }
    loop_unstage_bld();
    if (check(loop_bld_window() == NULL &&
              loop_bld_last_frame_id() == -1 &&
              loop_bld_event_count(BLD_EV_TEXT) == 0u,
              "text: barracks bridge unstage reset")) return 1;
    return 0;
}

/* --- Phase B BLD F5 dispatch slice B (1CD3:0187/0231/096F/13B2/13C6) and
 * the verified print/display event payloads + 207F:3BB6/3BD2 formatters.
 * Synthetic BldState/event sink; no original game data required. --- */
typedef struct {
    u8 state[BLD_STATE_N];
    u8 units[BLD_UNIT_CAP * BLD_UNIT_STRIDE];
    u32 credits;
    u8 rng[3];
    u8 training_complete;
    u8 milestone;
    BldRoomState room;
    u16 w014a;
    u16 adapter;
    u8 unit_id_counter;
    u16 cursor_x, cursor_y;
    u8 d457[BLD_MARK_N], d497[BLD_MARK_N], d4d7[BLD_MARK_N];
    u8 d55e[BLD_D55E_CAP];
    BldPosRec pos_rec[BLD_POS_RECS];
    u16 pos_save_x[BLD_POS_RECS], pos_save_y[BLD_POS_RECS];
    u16 pos_src_x, pos_src_y, pos_src_w4, pos_src_w6;
    u16 menu_sel[BLD_MENU_SEL_N];
    u16 menu17_top, menu17_rows;
    u16 text_x, text_y;
    u16 stock_count;
} BldSnap;

static void bld_snap(const BldState *st, BldSnap *s)
{
    memcpy(s->state, st->state, sizeof s->state);
    memcpy(s->units, st->units, sizeof s->units);
    s->credits = st->credits;
    memcpy(s->rng, st->rng, sizeof s->rng);
    s->training_complete = st->training_complete;
    s->milestone = st->milestone;
    s->room = st->room;
    s->w014a = st->w014a;
    s->adapter = st->adapter;
    s->unit_id_counter = st->unit_id_counter;
    s->cursor_x = st->cursor_x;
    s->cursor_y = st->cursor_y;
    memcpy(s->d457, st->d457, sizeof s->d457);
    memcpy(s->d497, st->d497, sizeof s->d497);
    memcpy(s->d4d7, st->d4d7, sizeof s->d4d7);
    memcpy(s->d55e, st->d55e, sizeof s->d55e);
    memcpy(s->pos_rec, st->pos_rec, sizeof s->pos_rec);
    memcpy(s->pos_save_x, st->pos_save_x, sizeof s->pos_save_x);
    memcpy(s->pos_save_y, st->pos_save_y, sizeof s->pos_save_y);
    s->pos_src_x = st->pos_src_x;
    s->pos_src_y = st->pos_src_y;
    s->pos_src_w4 = st->pos_src_w4;
    s->pos_src_w6 = st->pos_src_w6;
    memcpy(s->menu_sel, st->menu_sel, sizeof s->menu_sel);
    s->menu17_top = st->menu17_top;
    s->menu17_rows = st->menu17_rows;
    s->text_x = st->text_x;
    s->text_y = st->text_y;
    s->stock_count = st->stock_count;
}

/* Field-wise BldRoomState compare: the struct has tail padding after the
 * two u16 fields once the story array is 8 x 0x7D, so memcmp over the whole
 * struct would read indeterminate padding (roster audit 2026-12-19). Every
 * modelled field is compared instead. */
static int bld_room_eq(const BldRoomState *a, const BldRoomState *b)
{
    unsigned i;
    for (i = 0; i < BLD_STORY_CAP; i++)
        if (memcmp(a->story[i], b->story[i], BLD_STORY_STRIDE) != 0)
            return 0;
    return memcmp(a->stored, b->stored, sizeof a->stored) == 0 &&
           memcmp(a->story_backup, b->story_backup,
                  sizeof a->story_backup) == 0 &&
           memcmp(a->saved_primary, b->saved_primary,
                  sizeof a->saved_primary) == 0 &&
           memcmp(a->saved_secondary, b->saved_secondary,
                  sizeof a->saved_secondary) == 0 &&
           memcmp(a->unit_backup, b->unit_backup,
                  sizeof a->unit_backup) == 0 &&
           a->cur_story == b->cur_story &&
           a->room_active == b->room_active;
}

static int bld_snap_eq(const BldSnap *a, const BldSnap *b)
{
    return memcmp(a->state, b->state, sizeof a->state) == 0 &&
           memcmp(a->units, b->units, sizeof a->units) == 0 &&
           a->credits == b->credits &&
           memcmp(a->rng, b->rng, sizeof a->rng) == 0 &&
           a->training_complete == b->training_complete &&
           a->milestone == b->milestone &&
           bld_room_eq(&a->room, &b->room) &&
           a->w014a == b->w014a && a->adapter == b->adapter &&
           a->unit_id_counter == b->unit_id_counter &&
           a->cursor_x == b->cursor_x && a->cursor_y == b->cursor_y &&
           memcmp(a->d457, b->d457, sizeof a->d457) == 0 &&
           memcmp(a->d497, b->d497, sizeof a->d497) == 0 &&
           memcmp(a->d4d7, b->d4d7, sizeof a->d4d7) == 0 &&
           memcmp(a->d55e, b->d55e, sizeof a->d55e) == 0 &&
           memcmp(a->pos_rec, b->pos_rec, sizeof a->pos_rec) == 0 &&
           memcmp(a->pos_save_x, b->pos_save_x, sizeof a->pos_save_x) == 0 &&
           memcmp(a->pos_save_y, b->pos_save_y, sizeof a->pos_save_y) == 0 &&
           a->pos_src_x == b->pos_src_x && a->pos_src_y == b->pos_src_y &&
           a->pos_src_w4 == b->pos_src_w4 && a->pos_src_w6 == b->pos_src_w6 &&
           memcmp(a->menu_sel, b->menu_sel, sizeof a->menu_sel) == 0 &&
           a->menu17_top == b->menu17_top &&
           a->menu17_rows == b->menu17_rows &&
           a->text_x == b->text_x && a->text_y == b->text_y &&
           a->stock_count == b->stock_count;
}

static void bld_dispb_begin(BldState *st, TwEvLog *log)
{
    bld_state_reset(st);
    tw_ev_reset(log);
    st->event_sink = tw_ev_sink;
    st->event_ctx = log;
}

static int selftest_bld_dispatch_b(void)
{
    BldState st;
    BldSnap before, after;
    static TwEvLog log;
    char buf[16];
    unsigned i;

    /* Defaults: EGA adapter and the 0800:9354 pilot counter seed. */
    bld_state_reset(&st);
    if (check(st.adapter == 2u && st.unit_id_counter == 1u,
              "bld dispB: defaults")) return 1;

    /* --- 207F:3BB6 (16-bit) / 207F:3BD2 (32-bit) formatter vectors:
     * base 10 signed via cwd / high word, other bases unsigned A+ digits,
     * no zero padding, NUL-terminated. --- */
    {
        static const struct { u16 value; unsigned base; const char *text; } V[] = {
            { 0x0000u, 10u, "0" },
            { 75u, 10u, "75" },
            { (u16)-50, 10u, "-50" },
            { 0x7FFFu, 10u, "32767" },
            { 0x8000u, 10u, "-32768" },
            { 0xFFFFu, 10u, "-1" },
            { 0x1234u, 16u, "1234" },
            { 0x00FFu, 16u, "FF" },
            { 0x0005u, 2u, "101" },
            { 0x0021u, 36u, "X" }
        };
        for (i = 0; i < sizeof V / sizeof V[0]; i++) {
            size_t n = bld_format_num16(buf, sizeof buf, V[i].value, V[i].base);
            if (check(n == strlen(V[i].text) && strcmp(buf, V[i].text) == 0,
                      "bld dispB: fmt16 vector")) return 1;
        }
        if (check(bld_format_num16(buf, 2u, 1234u, 10u) == 0 &&
                  buf[0] == '\0', "bld dispB: fmt16 cap")) return 1;
        if (check(bld_format_num16(buf, sizeof buf, 10u, 1u) == 0 &&
                  buf[0] == '\0', "bld dispB: fmt16 base")) return 1;
    }
    {
        static const struct { u32 value; unsigned base; const char *text; } V[] = {
            { 0u, 10u, "0" },
            { 0xFFFFFFFFu, 10u, "-1" },
            { 0x80000000u, 10u, "-2147483648" },
            { 0x7FFFFFFFu, 10u, "2147483647" },
            { 0xDEADBEEFu, 16u, "DEADBEEF" },
            { 0x0000000Au, 2u, "1010" }
        };
        for (i = 0; i < sizeof V / sizeof V[0]; i++) {
            size_t n = bld_format_num32(buf, sizeof buf, V[i].value, V[i].base);
            if (check(n == strlen(V[i].text) && strcmp(buf, V[i].text) == 0,
                      "bld dispB: fmt32 vector")) return 1;
        }
    }

    /* --- Case 0x02 (1CD3:0187): greeting by story slot 0 byte 0; no
     * writes, no RNG draw. --- */
    bld_dispb_begin(&st, &log);
    st.room.story[0][0] = 'L';
    bld_snap(&st, &before);
    (void)bld_dispatch_state(NULL, 0x02u, &st);
    bld_snap(&st, &after);
    if (check(log.count == 1u && log.ev[0].kind == BLD_EV_PRINT &&
              log.ev[0].arg0 == BLD_PRINT_LOCUST &&
              log.ev[0].arg1 == 0u && log.ev[0].str_len == 43u &&
              memcmp(log.text[0],
                     "Locust, the results are hardly surprising. ", 43) == 0,
              "bld dispB: 02 L")) return 1;
    if (check(bld_snap_eq(&before, &after), "bld dispB: 02 no writes"))
        return 1;

    bld_dispb_begin(&st, &log);
    st.room.story[0][0] = 'W';
    (void)bld_dispatch_state(NULL, 0x02u, &st);
    if (check(log.count == 2u && log.ev[0].arg0 == BLD_PRINT_WASP &&
              log.ev[0].str_len == 4u &&
              memcmp(log.text[0], "Wasp", 4) == 0 &&
              log.ev[1].arg0 == BLD_PRINT_IMPRESSIVE &&
              log.ev[1].str_len == 43u &&
              memcmp(log.text[1],
                     ", the results are all the more impressive. ", 43) == 0,
              "bld dispB: 02 W")) return 1;

    bld_dispb_begin(&st, &log);   /* story[0][0] = 0xFF default */
    (void)bld_dispatch_state(NULL, 0x02u, &st);
    if (check(log.count == 2u && log.ev[0].arg0 == BLD_PRINT_CHAMELEON &&
              log.ev[0].str_len == 9u &&
              memcmp(log.text[0], "Chameleon", 9) == 0 &&
              log.ev[1].arg0 == BLD_PRINT_IMPRESSIVE,
              "bld dispB: 02 other")) return 1;

    /* --- Case 0x04 (1CD3:0231): v = (s16)((s8)units[4+i]*0x7D + 0x4B);
     * DRAW_TEXT col = 0x27-strlen, row = i+5, fg 0x0A, bg 0. --- */
    bld_dispb_begin(&st, &log);
    st.units[4] = 0x00u;
    st.units[5] = 0x01u;
    st.units[6] = 0xFFu;
    bld_snap(&st, &before);
    (void)bld_dispatch_state(NULL, 0x04u, &st);
    bld_snap(&st, &after);
    if (check(log.count == 3u, "bld dispB: 04 count")) return 1;
    if (check(log.ev[0].kind == BLD_EV_DRAW_TEXT && log.ev[0].arg0 == 37u &&
              log.ev[0].arg1 == 5u && log.ev[0].arg2 == 0x0Au &&
              log.ev[0].arg3 == 0u && log.ev[0].str_len == 2u &&
              memcmp(log.text[0], "75", 2) == 0,
              "bld dispB: 04 line0")) return 1;
    if (check(log.ev[1].arg0 == 36u && log.ev[1].arg1 == 6u &&
              log.ev[1].arg2 == 0x0Au && log.ev[1].str_len == 3u &&
              memcmp(log.text[1], "200", 3) == 0,
              "bld dispB: 04 line1")) return 1;
    if (check(log.ev[2].arg0 == 36u && log.ev[2].arg1 == 7u &&
              log.ev[2].str_len == 3u &&
              memcmp(log.text[2], "-50", 3) == 0,
              "bld dispB: 04 line2")) return 1;
    if (check(bld_snap_eq(&before, &after), "bld dispB: 04 no writes"))
        return 1;

    /* Signed extremes: 0x7F -> 15950, 0x80 -> -15925, 0x02 -> 325. */
    bld_dispb_begin(&st, &log);
    st.units[4] = 0x7Fu;
    st.units[5] = 0x80u;
    st.units[6] = 0x02u;
    (void)bld_dispatch_state(NULL, 0x04u, &st);
    if (check(log.count == 3u && log.ev[0].arg0 == 34u &&
              memcmp(log.text[0], "15950", 5) == 0 &&
              log.ev[1].arg0 == 33u &&
              memcmp(log.text[1], "-15925", 6) == 0 &&
              log.ev[2].arg0 == 36u &&
              memcmp(log.text[2], "325", 3) == 0,
              "bld dispB: 04 extremes")) return 1;

    /* No sink: the case still runs (events dropped, no crash). */
    st.event_sink = NULL;
    (void)bld_dispatch_state(NULL, 0x04u, &st);
    if (check(bld_dispatch_state(NULL, 0x04u, NULL) == 0,
              "bld dispB: null state")) return 1;

    /* --- Case 0x0A (1CD3:096F): WINDOW_FG 2 (1 when adapter 0) + decimal
     * credits + DS:0x4C18 suffix 06 0F '.'. --- */
    bld_dispb_begin(&st, &log);
    st.credits = 0u;
    st.adapter = 2u;
    bld_snap(&st, &before);
    (void)bld_dispatch_state(NULL, 0x0Au, &st);
    bld_snap(&st, &after);
    if (check(log.count == 3u && log.ev[0].kind == BLD_EV_WINDOW_FG &&
              log.ev[0].arg0 == 2u && log.ev[1].kind == BLD_EV_PRINT &&
              log.ev[1].arg0 == BLD_PRINT_CREDITS_DIGITS &&
              log.ev[1].str_len == 1u && log.text[1][0] == '0' &&
              log.ev[2].arg0 == BLD_PRINT_CREDITS_SUFFIX &&
              log.ev[2].str_len == 3u &&
              memcmp(log.text[2], "\x06\x0F.", 3) == 0,
              "bld dispB: 0A zero")) return 1;
    if (check(bld_snap_eq(&before, &after), "bld dispB: 0A no writes"))
        return 1;

    bld_dispb_begin(&st, &log);
    st.credits = 1234u;
    st.adapter = 0u;
    (void)bld_dispatch_state(NULL, 0x0Au, &st);
    if (check(log.count == 3u && log.ev[0].arg0 == 1u &&
              log.ev[1].str_len == 4u &&
              memcmp(log.text[1], "1234", 4) == 0,
              "bld dispB: 0A CGA")) return 1;

    bld_dispb_begin(&st, &log);
    st.credits = 0xFFFFFFFFu;
    (void)bld_dispatch_state(NULL, 0x0Au, &st);
    if (check(log.ev[1].str_len == 2u &&
              memcmp(log.text[1], "-1", 2) == 0,
              "bld dispB: 0A -1")) return 1;
    bld_dispb_begin(&st, &log);
    st.credits = 0x80000000u;
    (void)bld_dispatch_state(NULL, 0x0Au, &st);
    if (check(log.ev[1].str_len == 11u &&
              memcmp(log.text[1], "-2147483648", 11) == 0,
              "bld dispB: 0A min")) return 1;

    /* --- Case 0x24 (1CD3:13B2): slot = (s16)((s8)state[0x25]*0x11);
     * pilot name of units[slot] byte 0. Out-of-range slot/id is OPEN. --- */
    bld_dispb_begin(&st, &log);
    st.state[0x25] = 0u;
    st.units[0] = 3u;
    bld_snap(&st, &before);
    (void)bld_dispatch_state(NULL, 0x24u, &st);
    bld_snap(&st, &after);
    if (check(log.count == 1u && log.ev[0].arg0 == BLD_PRINT_PILOT_NAME &&
              log.ev[0].arg1 == 3u && log.ev[0].str_len == 4u &&
              memcmp(log.text[0], "Russ", 4) == 0,
              "bld dispB: 24 slot0")) return 1;
    if (check(bld_snap_eq(&before, &after), "bld dispB: 24 no writes"))
        return 1;

    bld_dispb_begin(&st, &log);
    st.state[0x25] = 1u;
    st.units[0x11] = 7u;
    (void)bld_dispatch_state(NULL, 0x24u, &st);
    if (check(log.ev[0].arg1 == 7u && log.ev[0].str_len == 5u &&
              memcmp(log.text[0], "Marco", 5) == 0,
              "bld dispB: 24 slot1")) return 1;

    bld_dispb_begin(&st, &log);
    st.state[0x25] = 8u;   /* slot 136: one past the 8 records, OPEN */
    (void)bld_dispatch_state(NULL, 0x24u, &st);
    if (check(log.count == 1u && log.ev[0].arg0 == BLD_PRINT_PILOT_NAME &&
              log.ev[0].str == NULL && log.ev[0].str_len == 0u,
              "bld dispB: 24 slot oob")) return 1;

    bld_dispb_begin(&st, &log);
    st.state[0x25] = 0xFFu;   /* signed slot -17: OPEN */
    (void)bld_dispatch_state(NULL, 0x24u, &st);
    if (check(log.count == 1u && log.ev[0].str == NULL,
              "bld dispB: 24 negative slot")) return 1;

    bld_dispb_begin(&st, &log);
    st.units[0] = 11u;   /* table entry 11 is non-text: OPEN */
    (void)bld_dispatch_state(NULL, 0x24u, &st);
    if (check(log.count == 1u && log.ev[0].arg1 == 11u &&
              log.ev[0].str == NULL, "bld dispB: 24 id 11")) return 1;

    bld_dispb_begin(&st, &log);
    st.units[0] = 0xFFu;  /* cbw id -1 reads before the table: OPEN */
    (void)bld_dispatch_state(NULL, 0x24u, &st);
    if (check(log.count == 1u && log.ev[0].arg1 == 0xFFFFu &&
              log.ev[0].str == NULL, "bld dispB: 24 id -1")) return 1;

    /* --- Case 0x26 (1CD3:13C6): pilot name of bD456 (cbw signed). --- */
    bld_dispb_begin(&st, &log);
    st.unit_id_counter = 1u;
    bld_snap(&st, &before);
    (void)bld_dispatch_state(NULL, 0x26u, &st);
    bld_snap(&st, &after);
    if (check(log.ev[0].arg0 == BLD_PRINT_PILOT_NAME &&
              log.ev[0].arg1 == 1u && log.ev[0].str_len == 3u &&
              memcmp(log.text[0], "Rex", 3) == 0,
              "bld dispB: 26 counter 1")) return 1;
    if (check(bld_snap_eq(&before, &after), "bld dispB: 26 no writes"))
        return 1;

    bld_dispb_begin(&st, &log);
    st.unit_id_counter = 10u;
    (void)bld_dispatch_state(NULL, 0x26u, &st);
    if (check(log.ev[0].arg1 == 10u && log.ev[0].str_len == 4u &&
              memcmp(log.text[0], "Hawk", 4) == 0,
              "bld dispB: 26 counter 10")) return 1;

    bld_dispb_begin(&st, &log);
    st.unit_id_counter = 11u;
    (void)bld_dispatch_state(NULL, 0x26u, &st);
    if (check(log.count == 1u && log.ev[0].arg1 == 11u &&
              log.ev[0].str == NULL, "bld dispB: 26 counter 11 OPEN"))
        return 1;

    bld_dispb_begin(&st, &log);
    st.unit_id_counter = 0u;
    (void)bld_dispatch_state(NULL, 0x26u, &st);
    if (check(log.ev[0].arg1 == 0u && log.ev[0].str_len == 5u &&
              memcmp(log.text[0], "Jason", 5) == 0,
              "bld dispB: 26 counter 0")) return 1;

    /* --- Loop bridge: F5 0A through the staged session drives the PRINT/
     * WINDOW_FG events into the static window (adapter synced from
     * g.w4FBA); F5 04 drives DRAW_TEXT through 1F3D:00D5. --- */
    {
        static u8 bfont[FONT_TABLE_SIZE];
        static u8 limg[BLD_BASE + 5u];
        int guard;
        for (i = 0; i < FONT_TABLE_SIZE; i++)
            bfont[i] = 0x80u;   /* every cell top-left pixel = fg */
        font_table_set(bfont);
        memset(limg, 0, sizeof limg);
        limg[BLD_BASE + 0] = 0xFEu;
        limg[BLD_BASE + 1] = 0x00u;   /* select full-screen window 0 */
        limg[BLD_BASE + 2] = 0xF5u;
        limg[BLD_BASE + 3] = 0x0Au;
        limg[BLD_BASE + 4] = 0xFFu;

        g.w4FBA = 2;
        render_clear(0);
        loop_unstage_bld();
        if (check(loop_stage_bld(limg, sizeof limg, 100000) == 1,
                  "bld dispB: loop 0A stage")) return 1;
        if (check(loop_bld_set_dispatcher(bld_dispatch_state, NULL) == 1,
                  "bld dispB: loop 0A dispatcher")) return 1;
        guard = 0;
        while (loop_bld_active() && guard++ < 1000)
            phase_bld();
        if (check(loop_bld_event_count(BLD_EV_WINDOW_FG) == 1u &&
                  loop_bld_event_count(BLD_EV_PRINT) == 2u &&
                  loop_bld_event_count(BLD_EV_DRAW_TEXT) == 0u,
                  "bld dispB: loop 0A counts")) return 1;
        if (check(g_fb[0] == 2u && g_fb[8] == 0x0Fu,
                  "bld dispB: loop 0A pixels")) return 1;

        g.w4FBA = 0;
        render_clear(0);
        loop_unstage_bld();
        if (check(loop_stage_bld(limg, sizeof limg, 100000) == 1,
                  "bld dispB: loop CGA stage")) return 1;
        if (check(loop_bld_set_dispatcher(bld_dispatch_state, NULL) == 1,
                  "bld dispB: loop CGA dispatcher")) return 1;
        guard = 0;
        while (loop_bld_active() && guard++ < 1000)
            phase_bld();
        if (check(g_fb[0] == 1u, "bld dispB: loop CGA fg")) return 1;

        g.w4FBA = 2;
        limg[BLD_BASE + 3] = 0x04u;  /* F5 04: DRAW_TEXT */
        render_clear(0);
        loop_unstage_bld();
        if (check(loop_stage_bld(limg, sizeof limg, 100000) == 1,
                  "bld dispB: loop 04 stage")) return 1;
        if (check(loop_bld_set_dispatcher(bld_dispatch_state, NULL) == 1,
                  "bld dispB: loop 04 dispatcher")) return 1;
        guard = 0;
        while (loop_bld_active() && guard++ < 1000)
            phase_bld();
        if (check(loop_bld_event_count(BLD_EV_DRAW_TEXT) == 3u,
                  "bld dispB: loop 04 count")) return 1;
        /* Fresh unit records: flat bytes units[4..6] are slot 0 +4..+6 =
         * 0 -> value 75 -> "75" (col 37) at rows 5, 6 and 7. */
        if (check(g_fb[(5u * 8u) * SCREEN_W + 37u * 8u] == 0x0Au &&
                  g_fb[(6u * 8u) * SCREEN_W + 37u * 8u] == 0x0Au &&
                  g_fb[(7u * 8u) * SCREEN_W + 37u * 8u] == 0x0Au,
                  "bld dispB: loop 04 pixels")) return 1;
        loop_unstage_bld();
    }
    return 0;
}

/* --- Phase B BLD F5 dispatch slice C (1CD3:0004 state + UI/mode request
 * cases 0x03/0x0F/0x12/0x13/0x14/0x15/0x17/0x1B/0x27/0x28/0x2A/0x2B/0x2C/
 * 0x2E). Synthetic BldState/event sink; no original game data required. The
 * UI routine bodies are OPEN: only the request event is modelled, and no
 * RNG is drawn. --- */
static void bld_dispc_begin(BldState *st, TwEvLog *log)
{
    bld_state_reset(st);
    tw_ev_reset(log);
    st->event_sink = tw_ev_sink;
    st->event_ctx = log;
}

static int selftest_bld_dispatch_c(void)
{
    BldState st;
    BldSnap before, after;
    static TwEvLog log;
    u8 rng0[3];
    u8 units0[BLD_UNIT_CAP * BLD_UNIT_STRIDE];
    unsigned i;

    /* New fields default to zero (fresh-boot assumption, documented). */
    bld_state_reset(&st);
    {
        int zero = 1;
        for (i = 0; i < BLD_MARK_N; i++)
            zero = zero && st.d457[i] == 0 && st.d497[i] == 0 &&
                   st.d4d7[i] == 0;
        for (i = 0; i < BLD_D55E_CAP; i++)
            zero = zero && st.d55e[i] == 0;
        for (i = 0; i < BLD_POS_RECS; i++)
            zero = zero && st.pos_save_x[i] == 0 && st.pos_save_y[i] == 0 &&
                   st.pos_rec[i].x == 0 && st.pos_rec[i].y == 0 &&
                   st.pos_rec[i].w4 == 0 && st.pos_rec[i].w6 == 0 &&
                   st.pos_rec[i].b8 == 0 && st.pos_rec[i].b9 == 0;
        zero = zero && st.pos_src_x == 0 && st.pos_src_y == 0 &&
               st.pos_src_w4 == 0 && st.pos_src_w6 == 0;
        if (check(zero, "bld dispC: new field defaults")) return 1;
    }

    /* --- Case 0x03 (1CD3:01C2): exit building. --- */
    bld_dispc_begin(&st, &log);
    st.room.story[0][0] = 'X';
    st.room.story[0][1] = 'Y';
    st.units[0x0C] = 0x11;
    st.cursor_x = 0x1111;
    st.cursor_y = 0x2222;
    st.state[0x04] = 0;
    st.d457[0] = 0x7C; st.d457[1] = 0x7D; st.d457[2] = 0x7E;
    st.d457[3] = 0xFC; st.d457[4] = 0x00;
    for (i = 0; i < 5; i++) {
        st.d497[i] = (u8)(0x10 + i);
        st.d4d7[i] = (u8)(0x20 + i);
    }
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x03u, &st);
    if (check(st.room.story[0][0] == 0xFF && st.room.story[0][1] == 'Y',
              "bld dispC: 03 story")) return 1;
    if (check(st.units[0x0C] == 8 && st.units[0x0D] == 0,
              "bld dispC: 03 C620")) return 1;
    if (check(st.cursor_x == 0x0C2E && st.cursor_y == 0xC076,
              "bld dispC: 03 cursor")) return 1;
    if (check(st.d457[0] == 0 && st.d457[1] == 0 && st.d457[2] == 0x7E &&
              st.d457[3] == 0 && st.d457[4] == 0,
              "bld dispC: 03 D457 tag")) return 1;
    if (check(st.d497[0] == 0 && st.d497[1] == 0 && st.d497[2] == 0x12 &&
              st.d497[3] == 0 && st.d4d7[0] == 0 && st.d4d7[1] == 0 &&
              st.d4d7[2] == 0x22 && st.d4d7[3] == 0,
              "bld dispC: 03 D497/D4D7")) return 1;
    if (check(log.count == 0 && memcmp(rng0, st.rng, sizeof rng0) == 0,
              "bld dispC: 03 neutral")) return 1;

    /* D310 (state[4]) nonzero: the marker loop is skipped, earlier writes
     * still happen. */
    bld_dispc_begin(&st, &log);
    st.state[0x04] = 1;
    st.room.story[0][0] = 'Z';
    st.d457[0] = 0x7C; st.d497[0] = 0x33; st.d4d7[0] = 0x44;
    (void)bld_dispatch_state(NULL, 0x03u, &st);
    if (check(st.room.story[0][0] == 0xFF && st.cursor_x == 0x0C2E &&
              st.cursor_y == 0xC076 &&
              st.d457[0] == 0x7C && st.d497[0] == 0x33 &&
              st.d4d7[0] == 0x44,
              "bld dispC: 03 D310 gate")) return 1;

    /* --- Case 0x0F/0x15 (1CD3:0BFC/0C5C): 500-credit equipment buys. --- */
    bld_dispc_begin(&st, &log);
    st.credits = 600u;
    st.units[0x09] = 0u;
    st.units[0x10] = 0x04u;
    (void)bld_dispatch_state(NULL, 0x0Fu, &st);
    if (check(st.credits == 100u && st.units[0x09] == 1 &&
              st.units[0x10] == 0x05u && st.state[0x0E] == 1,
              "bld dispC: 0F buy")) return 1;
    if (check(log.count == 1 && log.ev[0].kind == BLD_EV_UI &&
              log.ev[0].arg0 == BLD_UI_1631_1FDF && log.ev[0].arg1 == 0,
              "bld dispC: 0F ui")) return 1;

    bld_dispc_begin(&st, &log);
    st.credits = 499u;
    st.state[0x0E] = 5u;
    st.units[0x09] = 0x20u;
    st.units[0x10] = 0x40u;
    (void)bld_dispatch_state(NULL, 0x0Fu, &st);
    if (check(st.credits == 499u && st.state[0x0E] == 0 &&
              st.units[0x09] == 0x20u && st.units[0x10] == 0x40u &&
              log.count == 0, "bld dispC: 0F poor")) return 1;

    bld_dispc_begin(&st, &log);
    st.credits = 500u;
    (void)bld_dispatch_state(NULL, 0x0Fu, &st);
    if (check(st.credits == 0u && st.state[0x0E] == 1 && log.count == 1,
              "bld dispC: 0F boundary")) return 1;

    /* D372 (high word) nonzero is affordable even with D370 < 500. */
    bld_dispc_begin(&st, &log);
    st.credits = 0x10001u;
    (void)bld_dispatch_state(NULL, 0x0Fu, &st);
    if (check(st.credits == 0xFE0Du && st.state[0x0E] == 1,
              "bld dispC: 0F high word")) return 1;

    bld_dispc_begin(&st, &log);
    st.credits = 500u;
    st.state[0x0E] = 3u;
    (void)bld_dispatch_state(NULL, 0x0Fu, &st);
    if (check(st.units[3u * BLD_UNIT_STRIDE + 0x09] == 1 &&
              st.units[3u * BLD_UNIT_STRIDE + 0x10] == 1 &&
              st.units[0x09] == 0 && st.units[0x10] == 0 &&
              st.state[0x0E] == 1, "bld dispC: 0F slot")) return 1;

    /* Signed imul slot 0x80 -> -2176: outside the staged records (OPEN),
     * so the unit writes are skipped but the purchase still happens. */
    bld_dispc_begin(&st, &log);
    st.credits = 500u;
    st.state[0x0E] = 0x80u;
    memcpy(units0, st.units, sizeof units0);
    (void)bld_dispatch_state(NULL, 0x0Fu, &st);
    if (check(memcmp(units0, st.units, sizeof units0) == 0 &&
              st.credits == 0u && st.state[0x0E] == 1 && log.count == 1,
              "bld dispC: 0F signed slot OPEN")) return 1;

    bld_dispc_begin(&st, &log);
    st.credits = 600u;
    st.state[0x0E] = 1u;
    st.units[BLD_UNIT_STRIDE + 0x0A] = 0u;
    st.units[BLD_UNIT_STRIDE + 0x10] = 0x04u;
    (void)bld_dispatch_state(NULL, 0x15u, &st);
    if (check(st.credits == 100u &&
              st.units[BLD_UNIT_STRIDE + 0x0A] == 1 &&
              st.units[BLD_UNIT_STRIDE + 0x10] == 0x06u &&
              st.state[0x0E] == 1 && log.count == 1 &&
              log.ev[0].arg0 == BLD_UI_1631_1FDF,
              "bld dispC: 15 buy")) return 1;

    bld_dispc_begin(&st, &log);
    st.credits = 499u;
    st.state[0x0E] = 2u;
    (void)bld_dispatch_state(NULL, 0x15u, &st);
    if (check(st.credits == 499u && st.state[0x0E] == 0 && log.count == 0,
              "bld dispC: 15 poor")) return 1;

    /* --- Case 0x17 (1CD3:0CF8): wounded-unit scan. --- */
    bld_dispc_begin(&st, &log);
    st.state[0x19] = 0xAAu;
    (void)bld_dispatch_state(NULL, 0x17u, &st);
    if (check(st.state[0x19] == 0, "bld dispC: 17 empty")) return 1;

    bld_dispc_begin(&st, &log);
    st.units[0] = 1u; st.units[1] = 2u; st.units[0x0F] = 20u;
    (void)bld_dispatch_state(NULL, 0x17u, &st);
    if (check(st.state[0x19] == 0, "bld dispC: 17 match")) return 1;

    st.units[0x0F] = 21u;
    (void)bld_dispatch_state(NULL, 0x17u, &st);
    if (check(st.state[0x19] == 1, "bld dispC: 17 mismatch")) return 1;

    /* Empty slot (0xFF) is skipped even with mismatching bytes. */
    bld_dispc_begin(&st, &log);
    st.units[0] = 0xFFu; st.units[1] = 2u; st.units[0x0F] = 21u;
    (void)bld_dispatch_state(NULL, 0x17u, &st);
    if (check(st.state[0x19] == 0, "bld dispC: 17 skip empty")) return 1;

    /* imul byte is signed: 10 * -10 == -100 matches C623 0x9C. */
    bld_dispc_begin(&st, &log);
    st.units[0] = 1u; st.units[1] = 0xF6u; st.units[0x0F] = 0x9Cu;
    (void)bld_dispatch_state(NULL, 0x17u, &st);
    if (check(st.state[0x19] == 0, "bld dispC: 17 signed match")) return 1;

    st.units[1] = 0x80u; st.units[0x0F] = 0x00u;  /* 10*-128 != 0 */
    (void)bld_dispatch_state(NULL, 0x17u, &st);
    if (check(st.state[0x19] == 1, "bld dispC: 17 signed -128")) return 1;

    bld_dispc_begin(&st, &log);
    st.units[0] = 1u; st.units[1] = 2u; st.units[0x0F] = 20u;
    st.units[0x11] = 1u; st.units[0x12] = 3u; st.units[0x1F] = 31u;
    (void)bld_dispatch_state(NULL, 0x17u, &st);
    if (check(st.state[0x19] == 1, "bld dispC: 17 slot1")) return 1;

    /* --- Case 0x2A (1CD3:1515): save 8 positions, one cursor_y step. --- */
    bld_dispc_begin(&st, &log);
    st.cursor_x = 0x1234u;
    st.cursor_y = 0x5678u;
    for (i = 0; i < BLD_POS_RECS; i++) {
        st.pos_save_x[i] = 0xAAAAu;
        st.pos_save_y[i] = 0xBBBBu;
        st.pos_rec[i].w4 = 0xCCCCu;
        st.pos_rec[i].w6 = 0xDDDDu;
        st.pos_rec[i].b8 = 0xEEu;
        st.pos_rec[i].b9 = 0x11u;
    }
    (void)bld_dispatch_state(NULL, 0x2Au, &st);
    {
        int ok = st.cursor_x == 0x1234u && st.cursor_y == 0x5679u;
        for (i = 0; i < BLD_POS_RECS; i++)
            ok = ok && st.pos_save_x[i] == 0x1234u &&
                 st.pos_save_y[i] == 0x5678u &&
                 st.pos_rec[i].x == 0x1234u && st.pos_rec[i].y == 0x5678u &&
                 st.pos_rec[i].w4 == 0xCCCCu && st.pos_rec[i].w6 == 0xDDDDu &&
                 st.pos_rec[i].b8 == 0x77u && st.pos_rec[i].b9 == (u8)i;
        if (check(ok, "bld dispC: 2A save")) return 1;
    }
    if (check(log.count == 0, "bld dispC: 2A neutral")) return 1;

    /* --- Case 0x2B (1CD3:157E): restore entry 0 only, no cursor step. --- */
    bld_dispc_begin(&st, &log);
    st.cursor_x = 0xAAAAu;
    st.cursor_y = 0xBBBBu;
    bld_pos_src_set(&st, 0x1111u, 0x2222u, 0x3333u, 0x4444u);
    st.pos_save_x[0] = 0xEEEEu; st.pos_save_y[0] = 0xEEEEu;
    st.pos_save_x[1] = 0xEEEEu; st.pos_save_y[1] = 0xEEEEu;
    st.pos_rec[0].x = 0xEEEEu; st.pos_rec[0].y = 0xEEEEu;
    st.pos_rec[0].w4 = 0xEEEEu; st.pos_rec[0].w6 = 0xEEEEu;
    st.pos_rec[0].b8 = 0xEEu; st.pos_rec[0].b9 = 0xEEu;
    st.pos_rec[1].x = 0xEEEEu; st.pos_rec[1].b8 = 0xEEu;
    (void)bld_dispatch_state(NULL, 0x2Bu, &st);
    if (check(st.pos_save_x[0] == 0x1111u && st.pos_save_y[0] == 0x2222u &&
              st.pos_rec[0].x == 0x1111u && st.pos_rec[0].y == 0x2222u &&
              st.pos_rec[0].w4 == 0x3333u && st.pos_rec[0].w6 == 0x4444u &&
              st.pos_rec[0].b8 == 0x70u && st.pos_rec[0].b9 == 0xFFu,
              "bld dispC: 2B restore")) return 1;
    if (check(st.cursor_x == 0xAAAAu && st.cursor_y == 0xBBBBu &&
              st.pos_save_x[1] == 0xEEEEu && st.pos_save_y[1] == 0xEEEEu &&
              st.pos_rec[1].x == 0xEEEEu && st.pos_rec[1].b8 == 0xEEu &&
              log.count == 0, "bld dispC: 2B entry0 only")) return 1;

    /* --- UI/mode request cases: exactly one request event, no state
     * writes, no RNG draw (the snapshot covers the shared roller). --- */
    {
        /* 0x27 (1467:0002), 0x2C (11B8:1762) and 0x28 (11B8:152F) now
         * have modelled state effects and are checked separately below. */
        static const struct { u8 c; BldUiId id; u16 arg; } UI[] = {
            { 0x12u, BLD_UI_11B8_0002, 0u },
            { 0x13u, BLD_UI_11B8_080A, 0u },
            { 0x14u, BLD_UI_11B8_0925, 0u }
        };
        for (i = 0; i < sizeof UI / sizeof UI[0]; i++) {
            bld_dispc_begin(&st, &log);
            bld_snap(&st, &before);
            (void)bld_dispatch_state(NULL, UI[i].c, &st);
            bld_snap(&st, &after);
            if (check(log.count == 1 && log.ev[0].kind == BLD_EV_UI &&
                      log.ev[0].op == 0xF5u &&
                      log.ev[0].arg0 == (u16)UI[i].id &&
                      log.ev[0].arg1 == UI[i].arg,
                      "bld dispC: UI request")) return 1;
            if (check(bld_snap_eq(&before, &after),
                      "bld dispC: UI no writes")) return 1;
        }
    }

    /* --- Case 0x28 (1CD3:13EC): 11B8:152F then D334 gate on w014A. ---
     * Verified 152F prefix/tail: units 1..7 byte0 saved/cleared/restored,
     * story 0..3 byte0 saved/cleared/restored, stored -> FF, cursor
     * 0xD10/0x7024 -> 0xD00/0x7014, C620[0]=8, nested 0629(9), and when
     * [014A] != 0 the first empty story slot is filled from the STINGER
     * template. */
    bld_dispc_begin(&st, &log);
    st.w014a = 0u;
    st.state[0x28] = 0x55u;
    st.units[BLD_UNIT_STRIDE] = 0x33u;
    st.room.story[0][0] = 0x44u;
    st.room.story[2][0] = 0x66u;
    st.room.stored[0] = 0x77u;
    (void)bld_dispatch_state(NULL, 0x28u, &st);
    if (check(st.state[0x28] == 1, "bld dispC: 28 gate open")) return 1;
    if (check(log.count == 2 && log.ev[0].arg0 == BLD_UI_0FDC_0629 &&
              log.ev[0].arg1 == 9u &&
              log.ev[1].arg0 == BLD_UI_11B8_152F,
              "bld dispC: 28 event order")) return 1;
    if (check(st.cursor_x == 0xD00u && st.cursor_y == 0x7014u &&
              st.units[0x0Cu] == 8u &&
              st.units[BLD_UNIT_STRIDE] == 0x33u &&
              st.room.story[0][0] == 0x44u &&
              st.room.story[2][0] == 0x66u &&
              st.room.stored[0] == 0xFFu,
              "bld dispC: 28 152F restore")) return 1;

    bld_dispc_begin(&st, &log);
    st.w014a = 1u;
    st.state[0x28] = 0x55u;
    (void)bld_dispatch_state(NULL, 0x28u, &st);
    /* The tail restore leaves every story byte0 = FF (stored was set FF),
     * so the STINGER template fills slot 0. */
    if (check(st.state[0x28] == 0x55u &&
              log.ev[0].arg0 == BLD_UI_0FDC_0629 &&
              st.room.story[0][0] == 'S' && st.room.story[0][1] == 'T',
              "bld dispC: 28 gate closed + STINGER")) return 1;

    /* --- Case 0x1B (1CD3:0E54): D55E flags from story byte 0. --- */
    bld_dispc_begin(&st, &log);
    st.room.story[0][0] = 'L';
    st.room.story[1][0] = 'X';
    st.room.story[2][0] = 0xFFu;
    st.room.story[3][0] = 0x00u;
    st.room.story[0][1] = 0x42u;
    memset(st.d55e, 0xAA, sizeof st.d55e);
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x1Bu, &st);
    if (check(st.d55e[0] == 0 && st.d55e[1] == 0x92u &&
              st.d55e[2] == 0x92u && st.d55e[3] == 0x92u,
              "bld dispC: 1B flags")) return 1;
    if (check(st.room.story[0][0] == 'L' && st.room.story[0][1] == 0x42u &&
              log.count == 1 && log.ev[0].arg0 == BLD_UI_1467_0002 &&
              log.ev[0].arg1 == 0u && memcmp(rng0, st.rng, sizeof rng0) == 0,
              "bld dispC: 1B neutral")) return 1;

    /* --- Case 0x2E (1CD3:0E2C): restore story byte 0 from D452 + 0x1B. --- */
    bld_dispc_begin(&st, &log);
    {
        static const u8 SV[4] = { 0x41u, 0x4Cu, 0xFFu, 0x00u };
        for (i = 0; i < BLD_ACTIVE_STORY; i++) {
            st.room.stored[i] = SV[i];
            st.room.story[i][0] = 0x99u;
            st.room.story[i][1] = 0x77u;
        }
    }
    (void)bld_dispatch_state(NULL, 0x2Eu, &st);
    if (check(st.room.story[0][0] == 0x41u && st.room.story[1][0] == 0x4Cu &&
              st.room.story[2][0] == 0xFFu && st.room.story[3][0] == 0x00u,
              "bld dispC: 2E copy")) return 1;
    if (check(st.room.story[0][1] == 0x77u && st.room.story[3][1] == 0x77u,
              "bld dispC: 2E rest untouched")) return 1;
    if (check(st.d55e[0] == 0x92u && st.d55e[1] == 0 &&
              st.d55e[2] == 0x92u && st.d55e[3] == 0x92u,
              "bld dispC: 2E d55e")) return 1;
    if (check(log.count == 1 && log.ev[0].arg0 == BLD_UI_1467_0002 &&
              log.ev[0].arg1 == 0u, "bld dispC: 2E ui")) return 1;

    /* NULL state and a missing sink are tolerated by the new cases. */
    if (check(bld_dispatch_state(NULL, 0x03u, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x0Fu, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x17u, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x2Au, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x2Bu, NULL) == 0,
              "bld dispC: null state")) return 1;
    bld_state_reset(&st);
    st.event_sink = NULL;
    (void)bld_dispatch_state(NULL, 0x12u, &st);
    (void)bld_dispatch_state(NULL, 0x27u, &st);
    (void)bld_dispatch_state(NULL, 0x28u, &st);
    if (check(st.state[0x28] == 1, "bld dispC: no sink")) return 1;

    /* --- Loop bridge records the UI request (count + last id/arg). --- */
    {
        static u8 limg[BLD_BASE + 3u];
        int guard = 0;
        memset(limg, 0, sizeof limg);
        limg[BLD_BASE + 0] = 0xF5u;
        limg[BLD_BASE + 1] = 0x27u;
        limg[BLD_BASE + 2] = 0xFFu;
        loop_unstage_bld();
        if (check(loop_stage_bld(limg, sizeof limg, 1000) == 1,
                  "bld dispC: loop stage")) return 1;
        if (check(loop_bld_set_dispatcher(bld_dispatch_state, NULL) == 1,
                  "bld dispC: loop dispatcher")) return 1;
        while (loop_bld_active() && guard++ < 1000)
            phase_bld();
        if (check(loop_bld_event_count(BLD_EV_UI) == 1u &&
                  loop_bld_last_ui_id() == (int)BLD_UI_1467_0002 &&
                  loop_bld_last_ui_arg() == 1,
                  "bld dispC: loop ui record")) return 1;
        loop_unstage_bld();
        if (check(loop_bld_last_ui_id() == -1 &&
                  loop_bld_last_ui_arg() == -1,
                  "bld dispC: loop ui reset")) return 1;
    }

    return 0;
}

/* --- Phase B BLD F5 dispatch slice D1 (1CD3:0004 shop/training cases
 * 0x05/0x06/0x09/0x0B/0x0D). Synthetic BldState/event sink; the UI routine
 * bodies (1631:1FDF, 0FDC:13DE, 0FDC:15E6, 1E56:0B5E) are OPEN and only
 * requested, so no RNG is drawn. --- */
static void bld_dispd_begin(BldState *st, TwEvLog *log)
{
    bld_state_reset(st);
    tw_ev_reset(log);
    st->event_sink = tw_ev_sink;
    st->event_ctx = log;
}

static int selftest_bld_dispatch_d(void)
{
    BldState st;
    static TwEvLog log;
    BldMenuSel msel;
    unsigned i;

    /* New fields default to zero (fresh-boot assumption, documented). */
    bld_state_reset(&st);
    {
        int zero = st.menu17_top == 0 && st.menu17_rows == 0 &&
                   st.text_x == 0 && st.text_y == 0 &&
                   st.stock_count == 0;
        for (i = 0; i < BLD_MENU_SEL_N; i++)
            zero = zero && st.menu_sel[i] == 0;
        if (check(zero, "bld dispD: new field defaults")) return 1;
    }

    /* --- Case 0x05 (1CD3:02A5): training purchase. Price is
     * (u32)(s32)(s16)(0x7D * (s8)level + 0x4B). --- */
    bld_dispd_begin(&st, &log);
    st.state[0x08] = 0u;        /* bD314 */
    st.units[4] = 0u;          /* level 0 -> price 75 */
    st.credits = 1000u;
    (void)bld_dispatch_state(NULL, 0x05u, &st);
    if (check(st.state[0x09] == 1u && st.units[4] == 1u &&
              st.credits == 925u, "bld dispD: 05 buy")) return 1;
    if (check(log.count == 4 && log.ev[0].kind == BLD_EV_PRINT &&
              log.ev[0].arg0 == BLD_PRINT_TRAIN_INTRO &&
              strcmp(log.text[0],
                     "By looking at your transcript, I see you are ") == 0 &&
              log.ev[1].arg0 == BLD_PRINT_TRAIN_LEVEL &&
              strcmp(log.text[1], "completely unskilled") == 0 &&
              log.ev[2].arg0 == BLD_PRINT_TRAIN_SKILL &&
              strcmp(log.text[2],
                     " in the use of bows and blades.  ") == 0 &&
              log.ev[3].kind == BLD_EV_UI &&
              log.ev[3].arg0 == BLD_UI_1631_1FDF,
              "bld dispD: 05 events")) return 1;

    bld_dispd_begin(&st, &log);
    st.state[0x08] = 1u;
    st.units[5] = 2u;          /* level 2 -> price 325 */
    st.credits = 324u;
    st.state[0x09] = 0xAAu;
    (void)bld_dispatch_state(NULL, 0x05u, &st);
    if (check(st.state[0x09] == 0u && st.units[5] == 2u &&
              st.credits == 324u, "bld dispD: 05 poor")) return 1;
    if (check(log.count == 5 &&
              log.ev[3].arg0 == BLD_PRINT_TRAIN_POOR &&
              strcmp(log.text[3],
                     "\r\rI'm afraid you don't have enough C-bills for "
                     "tuition.  ") == 0 &&
              log.ev[4].arg0 == BLD_PRINT_TRAIN_COMEBACK &&
              strcmp(log.text[4], "Come back when you can afford it.") == 0,
              "bld dispD: 05 poor events")) return 1;
    if (check(st.text_y == 2u && st.text_x == 0u,
              "bld dispD: 05 text y")) return 1;

    bld_dispd_begin(&st, &log);
    st.state[0x08] = 1u;
    st.units[5] = 2u;
    st.credits = 325u;         /* exact boundary succeeds */
    (void)bld_dispatch_state(NULL, 0x05u, &st);
    if (check(st.state[0x09] == 1u && st.units[5] == 3u &&
              st.credits == 0u, "bld dispD: 05 boundary")) return 1;

    bld_dispd_begin(&st, &log);
    st.state[0x08] = 0u;
    st.units[4] = 4u;
    st.credits = 10000u;
    st.state[0x09] = 0xAAu;
    (void)bld_dispatch_state(NULL, 0x05u, &st);
    if (check(st.state[0x09] == 0u && st.units[4] == 4u &&
              st.credits == 10000u, "bld dispD: 05 maxed state")) return 1;
    if (check(log.count == 4 &&
              log.ev[1].arg0 == BLD_PRINT_TRAIN_LEVEL &&
              strcmp(log.text[1], "a grand master") == 0 &&
              log.ev[3].arg0 == BLD_PRINT_TRAIN_MAXED,
              "bld dispD: 05 maxed events")) return 1;

    /* Signed level byte 0x80 (-128): the price sign-extends to
     * 0xFFFFC1CB, so the unsigned compare fails at 1000 credits. */
    bld_dispd_begin(&st, &log);
    st.state[0x08] = 0u;
    st.units[4] = 0x80u;
    st.credits = 1000u;
    (void)bld_dispatch_state(NULL, 0x05u, &st);
    if (check(st.state[0x09] == 0u && st.units[4] == 0x80u &&
              st.credits == 1000u, "bld dispD: 05 signed level")) return 1;
    /* With the full 32-bit credit word it is affordable and the subtract
     * wraps exactly like sub/sbb: 0xFFFFFFFF - 0xFFFFC1CB = 0x3E34. */
    bld_dispd_begin(&st, &log);
    st.state[0x08] = 0u;
    st.units[4] = 0x80u;
    st.credits = 0xFFFFFFFFu;
    (void)bld_dispatch_state(NULL, 0x05u, &st);
    if (check(st.state[0x09] == 1u && st.units[4] == 0x81u &&
              st.credits == 0x3E34u, "bld dispD: 05 signed wrap")) return 1;

    /* bD314 = -8: aC614[4 + -8] is before the staged records (OPEN). The
     * intro still prints, the level/skill prints are OPEN NULL, and no
     * level/price can be modelled. */
    bld_dispd_begin(&st, &log);
    st.state[0x08] = 0xF8u;
    st.credits = 1000u;
    (void)bld_dispatch_state(NULL, 0x05u, &st);
    if (check(log.count == 3 &&
              log.ev[0].arg0 == BLD_PRINT_TRAIN_INTRO &&
              log.ev[1].arg0 == BLD_PRINT_TRAIN_LEVEL &&
              log.ev[1].str == NULL && log.ev[1].arg1 == 0xFFFFu &&
              log.ev[2].arg0 == BLD_PRINT_TRAIN_SKILL &&
              log.ev[2].str == NULL && st.credits == 1000u &&
              st.state[0x09] == 0u, "bld dispD: 05 cat oob")) return 1;

    /* bD314 = 3: the unit byte is in range (units[7]) but the skill table
     * entry is past its 3 text entries (OPEN NULL); the price path runs. */
    bld_dispd_begin(&st, &log);
    st.state[0x08] = 3u;
    st.units[7] = 0u;
    st.credits = 1000u;
    (void)bld_dispatch_state(NULL, 0x05u, &st);
    if (check(log.count == 4 &&
              strcmp(log.text[1], "completely unskilled") == 0 &&
              log.ev[2].arg0 == BLD_PRINT_TRAIN_SKILL &&
              log.ev[2].str == NULL && st.credits == 925u &&
              st.units[7] == 1u, "bld dispD: 05 cat3 skill open")) return 1;

    /* Level 5: level text is OPEN but the price (700) still applies. */
    bld_dispd_begin(&st, &log);
    st.state[0x08] = 0u;
    st.units[4] = 5u;
    st.credits = 700u;
    (void)bld_dispatch_state(NULL, 0x05u, &st);
    if (check(log.ev[1].arg0 == BLD_PRINT_TRAIN_LEVEL &&
              log.ev[1].str == NULL && st.credits == 0u &&
              st.units[4] == 6u && st.state[0x09] == 1u,
              "bld dispD: 05 level5")) return 1;

    /* --- Case 0x06 (1CD3:037A): stock display. --- */
    bld_dispd_begin(&st, &log);
    st.adapter = 2u;           /* fg 2 */
    st.credits = 0u;
    st.text_y = 7u;
    st.stock_count = 5u;
    st.state[0x68] = 100u;      /* DefHes u32 100 */
    st.state[0x70] = 0x78u;     /* BakPhar u32 0x12345678 */
    st.state[0x71] = 0x56u;
    st.state[0x72] = 0x34u;
    st.state[0x73] = 0x12u;
    (void)bld_dispatch_state(NULL, 0x06u, &st);
    if (check(st.stock_count == 2u && st.text_y == 9u,
              "bld dispD: 06 counts")) return 1;
    if (check(log.count == 7 &&
              log.ev[0].kind == BLD_EV_DRAW_TEXT && log.ev[0].arg0 == 0x26u &&
              log.ev[0].arg1 == 1u && log.ev[0].arg2 == 2u &&
              log.ev[0].arg3 == 0u && strcmp(log.text[0], "0") == 0 &&
              log.ev[1].kind == BLD_EV_WINDOW_FG && log.ev[1].arg0 == 0x0Fu &&
              log.ev[2].arg0 == BLD_PRINT_STOCK_NAME &&
              strcmp(log.text[2], "DefHes\r") == 0 &&
              log.ev[3].kind == BLD_EV_DRAW_TEXT && log.ev[3].arg0 == 0x24u &&
              log.ev[3].arg1 == 8u && strcmp(log.text[3], "100") == 0 &&
              log.ev[4].arg0 == 0x0Fu &&
              log.ev[5].arg0 == BLD_PRINT_STOCK_NAME &&
              strcmp(log.text[5], "BakPhar\r") == 0 &&
              log.ev[6].kind == BLD_EV_DRAW_TEXT && log.ev[6].arg0 == 0x1Eu &&
              log.ev[6].arg1 == 9u &&
              strcmp(log.text[6], "305419896") == 0,
              "bld dispD: 06 events")) return 1;

    bld_dispd_begin(&st, &log);
    st.adapter = 0u;          /* fg 1 */
    st.credits = 1234u;
    st.text_y = 3u;
    st.stock_count = 5u;
    (void)bld_dispatch_state(NULL, 0x06u, &st);
    if (check(st.stock_count == 0u && log.count == 2 &&
              log.ev[0].kind == BLD_EV_DRAW_TEXT && log.ev[0].arg0 == 0x23u &&
              log.ev[0].arg1 == 1u && log.ev[0].arg2 == 1u &&
              strcmp(log.text[0], "1234") == 0 &&
              log.ev[1].arg0 == BLD_PRINT_STOCK_NONE &&
              strcmp(log.text[1], "\rNone") == 0,
              "bld dispD: 06 none")) return 1;
    if (check(st.text_y == 4u, "bld dispD: 06 none y")) return 1;

    /* High byte only: u32 0x80000000 is nonzero and formats as the SIGNED
     * decimal -2147483648 (207F:3BD2 is signed). */
    bld_dispd_begin(&st, &log);
    st.adapter = 2u;
    st.state[0x6B] = 0x80u;
    (void)bld_dispatch_state(NULL, 0x06u, &st);
    if (check(st.stock_count == 1u && strcmp(log.text[2], "DefHes\r") == 0 &&
              strcmp(log.text[3], "-2147483648") == 0,
              "bld dispD: 06 high byte")) return 1;

    /* --- Case 0x09 (1CD3:09C7): armour purchase. --- */
    bld_dispd_begin(&st, &log);
    st.menu_sel[0x0E] = 2u;    /* price 150, max 40 */
    st.credits = 200u;
    (void)bld_dispatch_state(NULL, 0x09u, &st);
    if (check(st.credits == 50u && st.state[0x0B] == 1u,
              "bld dispD: 09 buy")) return 1;
    if (check(log.count == 2 && log.ev[0].arg0 == BLD_UI_1631_1FDF &&
              log.ev[1].arg0 == BLD_UI_0FDC_13DE && log.ev[1].arg1 == 2u &&
              log.ev[1].arg2 == 40u, "bld dispD: 09 ui")) return 1;

    bld_dispd_begin(&st, &log);
    st.menu_sel[0x0E] = 0u;    /* ignored when bD316 != 0 */
    st.menu_sel[0x0D] = 5u;    /* price 1000, max 50 */
    st.state[0x0A] = 1u;
    st.credits = 999u;
    st.state[0x0B] = 0xAAu;
    (void)bld_dispatch_state(NULL, 0x09u, &st);
    if (check(st.credits == 999u && st.state[0x0B] == 0u && log.count == 0,
              "bld dispD: 09 D316 poor")) return 1;
    st.credits = 1000u;
    (void)bld_dispatch_state(NULL, 0x09u, &st);
    if (check(st.credits == 0u && st.state[0x0B] == 1u && log.count == 2 &&
              log.ev[1].arg1 == 5u && log.ev[1].arg2 == 50u,
              "bld dispD: 09 D316 exact")) return 1;

    /* Entry 0 is the far pointer 0x36DB48A6 read as a price. */
    bld_dispd_begin(&st, &log);
    st.menu_sel[0x0E] = 0u;
    st.credits = 0x36DB48A5u;
    (void)bld_dispatch_state(NULL, 0x09u, &st);
    if (check(st.credits == 0x36DB48A5u && st.state[0x0B] == 0u &&
              log.count == 0, "bld dispD: 09 ptr poor")) return 1;
    st.credits = 0x36DB48A6u;
    (void)bld_dispatch_state(NULL, 0x09u, &st);
    if (check(st.credits == 0u && st.state[0x0B] == 1u && log.count == 2 &&
              log.ev[1].arg1 == 0u && log.ev[1].arg2 == 0u,
              "bld dispD: 09 ptr exact")) return 1;

    bld_dispd_begin(&st, &log);
    st.menu_sel[0x0E] = 6u;    /* past the 6-entry table: OPEN */
    st.credits = 100000u;
    st.state[0x0B] = 0xAAu;
    (void)bld_dispatch_state(NULL, 0x09u, &st);
    if (check(st.credits == 100000u && st.state[0x0B] == 0u &&
              log.count == 0, "bld dispD: 09 oob")) return 1;

    /* --- Case 0x0B (1CD3:0A4B): weapon purchase. --- */
    bld_dispd_begin(&st, &log);
    st.menu_sel[0x10] = 3u;    /* idx 2 -> price 100 */
    st.credits = 100u;
    (void)bld_dispatch_state(NULL, 0x0Bu, &st);
    if (check(st.credits == 0u && st.state[0x0B] == 1u && log.count == 2 &&
              log.ev[0].arg0 == BLD_UI_1631_1FDF &&
              log.ev[1].arg0 == BLD_UI_0FDC_15E6 && log.ev[1].arg1 == 3u,
              "bld dispD: 0B default")) return 1;

    bld_dispd_begin(&st, &log);
    st.menu_sel[0x10] = 99u;   /* ignored when bD318 == 6 */
    st.menu_sel[0x11] = 1u;    /* sel 7 -> idx 6 -> price 40 */
    st.state[0x0C] = 6u;
    st.credits = 40u;
    (void)bld_dispatch_state(NULL, 0x0Bu, &st);
    if (check(st.credits == 0u && st.state[0x0B] == 1u && log.count == 2 &&
              log.ev[1].arg1 == 7u, "bld dispD: 0B D318=6")) return 1;

    bld_dispd_begin(&st, &log);
    st.menu_sel[0x12] = 1u;    /* sel 10 -> idx 9 -> price 1500 */
    st.state[0x0C] = 9u;
    st.credits = 1500u;
    (void)bld_dispatch_state(NULL, 0x0Bu, &st);
    if (check(st.credits == 0u && st.state[0x0B] == 1u && log.count == 2 &&
              log.ev[1].arg1 == 10u, "bld dispD: 0B D318=9")) return 1;

    bld_dispd_begin(&st, &log);
    st.menu_sel[0x12] = 2u;    /* sel 11 -> idx 10: OPEN */
    st.state[0x0C] = 9u;
    st.credits = 10000u;
    st.state[0x0B] = 0xAAu;
    (void)bld_dispatch_state(NULL, 0x0Bu, &st);
    if (check(st.credits == 10000u && st.state[0x0B] == 0u &&
              log.count == 0, "bld dispD: 0B oob")) return 1;

    bld_dispd_begin(&st, &log);
    st.menu_sel[0x10] = 0u;    /* sel 0 -> idx 0xFFFF: OPEN */
    st.credits = 10000u;
    (void)bld_dispatch_state(NULL, 0x0Bu, &st);
    if (check(st.credits == 10000u && st.state[0x0B] == 0u &&
              log.count == 0, "bld dispD: 0B sel0")) return 1;

    bld_dispd_begin(&st, &log);
    st.menu_sel[0x10] = 3u;
    st.credits = 99u;
    (void)bld_dispatch_state(NULL, 0x0Bu, &st);
    if (check(st.credits == 99u && st.state[0x0B] == 0u && log.count == 0,
              "bld dispD: 0B poor")) return 1;

    /* --- Case 0x0D (1CD3:0B26): unit-slot picker. --- */
    bld_dispd_begin(&st, &log);
    st.text_y = 0x21u;
    st.units[0] = 0u;                    /* slot 0: Jason (not counted) */
    st.units[2u * BLD_UNIT_STRIDE] = 1u;  /* slot 2: Rex */
    st.units[3u * BLD_UNIT_STRIDE] = 11u; /* slot 3: OPEN pilot */
    memset(&msel, 0, sizeof msel);
    msel.idx = 1;
    st.menu_cb = bld_menu_sel;
    st.cb_ctx = &msel;
    (void)bld_dispatch_state(NULL, 0x0Du, &st);
    if (check(st.state[0x0E] == 2u && st.menu17_top == 0x21u &&
              st.menu17_rows == 3u && st.menu_sel[0x17] == 1u &&
              msel.calls == 1, "bld dispD: 0D select")) return 1;
    if (check(log.count == 6 &&
              log.ev[0].arg0 == BLD_PRINT_PILOT_NAME && log.ev[0].arg1 == 0u &&
              strcmp(log.text[0], "Jason") == 0 &&
              log.ev[1].arg0 == BLD_PRINT_NEWLINE &&
              strcmp(log.text[1], "\r") == 0 &&
              log.ev[2].arg1 == 1u && strcmp(log.text[2], "Rex") == 0 &&
              log.ev[3].arg0 == BLD_PRINT_NEWLINE &&
              log.ev[4].arg1 == 11u && log.ev[4].str == NULL &&
              log.ev[5].arg0 == BLD_PRINT_NEWLINE,
              "bld dispD: 0D events")) return 1;
    if (check(st.text_y == 0x24u, "bld dispD: 0D text y")) return 1;

    /* Zero-filled unused row selects slot 0; cancel-style sel 8 is OPEN
     * and leaves bD31A at the just-counted value. */
    st.menu_sel[0x17] = 0u;
    msel.idx = 3;
    (void)bld_dispatch_state(NULL, 0x0Du, &st);
    if (check(st.state[0x0E] == 0u, "bld dispD: 0D unused row")) return 1;
    msel.idx = 8;
    (void)bld_dispatch_state(NULL, 0x0Du, &st);
    if (check(st.state[0x0E] == 2u, "bld dispD: 0D sel oob")) return 1;

    /* NULL menu callback answers 0 -> first list entry. */
    bld_dispd_begin(&st, &log);
    st.units[1u * BLD_UNIT_STRIDE] = 5u;
    st.state[0x0E] = 0x99u;
    (void)bld_dispatch_state(NULL, 0x0Du, &st);
    if (check(st.state[0x0E] == 1u && st.menu_sel[0x17] == 0u &&
              st.menu17_rows == 2u, "bld dispD: 0D null menu")) return 1;

    /* Empty party: no prints, one menu row, selection 0 -> list[0] = 0. */
    bld_dispd_begin(&st, &log);
    st.state[0x0E] = 0x99u;
    (void)bld_dispatch_state(NULL, 0x0Du, &st);
    if (check(st.state[0x0E] == 0u && st.menu17_rows == 1u &&
              log.count == 0, "bld dispD: 0D empty")) return 1;

    /* NULL state and a missing sink are tolerated by the new cases. */
    if (check(bld_dispatch_state(NULL, 0x05u, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x06u, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x09u, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x0Bu, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x0Du, NULL) == 0,
              "bld dispD: null state")) return 1;
    bld_state_reset(&st);
    st.event_sink = NULL;
    st.units[4] = 0u;
    st.credits = 1000u;
    (void)bld_dispatch_state(NULL, 0x05u, &st);
    (void)bld_dispatch_state(NULL, 0x06u, &st);
    (void)bld_dispatch_state(NULL, 0x09u, &st);
    (void)bld_dispatch_state(NULL, 0x0Bu, &st);
    (void)bld_dispatch_state(NULL, 0x0Du, &st);
    if (check(st.credits == 925u && st.units[4] == 1u &&
              st.state[0x09] == 1u, "bld dispD: no sink")) return 1;

    return 0;
}

/* --- Phase B BLD F5 dispatch slice D2 (1CD3:0004 stock cases 0x07/0x08 and
 * personal armour repair 0x20). Synthetic BldState/event sink; menu 7,
 * 1543:0CDE and 0800:1A13 are staged callbacks and the key wait has no link,
 * so no key is consumed and no RNG is drawn. --- */
typedef struct {
    u32 value;
    int calls;
} BldNumSrc;

static u32 bld_num_src(void *ctx)
{
    BldNumSrc *s = (BldNumSrc *)ctx;
    s->calls++;
    return s->value;
}

typedef struct {
    int answer;
    int calls;
} BldYesNoSrc;

static int bld_yesno_src(void *ctx)
{
    BldYesNoSrc *s = (BldYesNoSrc *)ctx;
    s->calls++;
    return s->answer;
}

static void bld_dispd2_begin(BldState *st, TwEvLog *log)
{
    bld_state_reset(st);
    tw_ev_reset(log);
    st->event_sink = tw_ev_sink;
    st->event_ctx = log;
}

/* One staged scripted-buffer key for the key-wait link check. */
static int d2_key_read(void *ctx)
{
    int *key = (int *)ctx;
    int k;
    if (*key < 0)
        return -1;
    k = *key;
    *key = -1;
    return k;
}

static int selftest_bld_dispatch_d2(void)
{
    BldState st;
    static TwEvLog log;
    BldMenuSel msel;
    BldNumSrc nsrc;
    BldYesNoSrc ysrc;
    u8 rng0[3];
    unsigned i;

    /* New fields default to zero/NULL. */
    bld_state_reset(&st);
    if (check(st.number_cb == NULL && st.number_ctx == NULL &&
              st.draw_col == 0u, "bld dispD2: new field defaults")) return 1;

    /* --- Case 0x07 (1CD3:0725): buy stock, zero-credits guard. --- */
    bld_dispd2_begin(&st, &log);
    memset(&msel, 0, sizeof msel);
    st.menu_cb = bld_menu_sel;
    st.cb_ctx = &msel;
    st.credits = 0u;
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    if (check(log.count == 1 && log.ev[0].kind == BLD_EV_PRINT &&
              log.ev[0].arg0 == BLD_PRINT_STOCK_NEED_CASH &&
              strcmp(log.text[0],
                     "\r\rYou need some cash in your C-bill account before "
                     "you can buy stock.") == 0 &&
              st.text_y == 2u && msel.calls == 0,
              "bld dispD2: 07 no cash")) return 1;

    /* Full buy: credits 100, holding 10, qty 50 -> credits 50, holding 60. */
    bld_dispd2_begin(&st, &log);
    st.adapter = 2u;
    st.credits = 100u;
    st.draw_col = 3u;
    st.state[0x68] = 10u;
    msel.idx = 0;
    msel.calls = 0;
    st.menu_cb = bld_menu_sel;
    st.cb_ctx = &msel;
    nsrc.value = 50u;
    nsrc.calls = 0;
    st.number_cb = bld_num_src;
    st.number_ctx = &nsrc;
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    if (check(st.credits == 50u && st.state[0x68] == 60u &&
              st.state[0x69] == 0u && st.menu_sel[7] == 0u &&
              msel.calls == 1 && nsrc.calls == 1 &&
              memcmp(rng0, st.rng, sizeof rng0) == 0,
              "bld dispD2: 07 buy state")) return 1;
    if (check(log.count == 18 && log.ev[0].kind == BLD_EV_CLEAR &&
              log.ev[1].arg0 == BLD_PRINT_STOCK_BUY_WHICH &&
              log.ev[2].arg0 == BLD_PRINT_STOCK_NAME && log.ev[2].arg1 == 0u &&
              strcmp(log.text[2], "DefHes\r") == 0 &&
              log.ev[3].arg1 == 1u && strcmp(log.text[3], "NasDiv\r") == 0 &&
              log.ev[4].arg1 == 2u && strcmp(log.text[4], "BakPhar\r") == 0 &&
              log.ev[5].arg0 == BLD_PRINT_STOCK_INVEST_HOW &&
              log.ev[6].kind == BLD_EV_DRAW_TEXT && log.ev[6].arg0 == 3u &&
              log.ev[6].arg1 == 0x17u && log.ev[6].arg2 == 0x0Fu &&
              log.ev[6].arg3 == 0u &&
              strcmp(log.text[6], "C-bill account:") == 0 &&
              log.ev[7].kind == BLD_EV_DRAW_TEXT && log.ev[7].arg0 == 0x24u &&
              log.ev[7].arg1 == 0x17u && log.ev[7].arg2 == 2u &&
              strcmp(log.text[7], "100") == 0 &&
              log.ev[8].arg0 == BLD_PRINT_STOCK_INVESTED &&
              log.ev[9].kind == BLD_EV_WINDOW_FG && log.ev[9].arg0 == 2u &&
              log.ev[10].arg0 == BLD_PRINT_NUM32 &&
              strcmp(log.text[10], "50") == 0 &&
              log.ev[11].arg0 == BLD_PRINT_STOCK_IN &&
              log.ev[12].arg0 == BLD_PRINT_STOCK_NAME &&
              log.ev[12].arg1 == 0u &&
              log.ev[13].arg0 == BLD_PRINT_STOCK_BALANCE &&
              log.ev[14].kind == BLD_EV_WINDOW_FG && log.ev[14].arg0 == 2u &&
              log.ev[15].arg0 == BLD_PRINT_NUM32 &&
              strcmp(log.text[15], "60") == 0 &&
              log.ev[16].arg0 == BLD_PRINT_STOCK_FG_DOT &&
              log.ev[17].kind == BLD_EV_UI &&
              log.ev[17].arg0 == BLD_UI_1631_1FDF,
              "bld dispD2: 07 buy events")) return 1;

    /* High-word clamp: qty 0x10001 > credits 0x10000 (a 16-bit low-word
     * compare would see 1 < 0 and skip the clamp); CGA fg 1. */
    bld_dispd2_begin(&st, &log);
    st.adapter = 0u;
    st.credits = 0x10000u;
    nsrc.value = 0x10001u;
    nsrc.calls = 0;
    st.number_cb = bld_num_src;
    st.number_ctx = &nsrc;
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    if (check(st.credits == 0u && st.state[0x68] == 0u &&
              st.state[0x69] == 0u && st.state[0x6A] == 0x01u &&
              st.state[0x6B] == 0x00u,
              "bld dispD2: 07 clamp high")) return 1;
    if (check(log.count == 19 &&
              log.ev[7].arg2 == 1u && log.ev[10].arg0 == 1u &&
              log.ev[8].arg0 == BLD_PRINT_STOCK_INVEST_ALL &&
              strcmp(log.text[8],
                     "\r\rYou don't have that much, but you invest all that "
                     "you do have.") == 0,
              "bld dispD2: 07 clamp events")) return 1;

    /* u32 add wrap: holding 0xFFFFFFFE + 3 -> 1, credits 10 -> 7. */
    bld_dispd2_begin(&st, &log);
    st.credits = 10u;
    st.state[0x68] = 0xFEu;
    st.state[0x69] = 0xFFu;
    st.state[0x6A] = 0xFFu;
    st.state[0x6B] = 0xFFu;
    nsrc.value = 3u;
    st.number_cb = bld_num_src;
    st.number_ctx = &nsrc;
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    if (check(st.credits == 7u && st.state[0x68] == 1u &&
              st.state[0x69] == 0u && st.state[0x6A] == 0u &&
              st.state[0x6B] == 0u, "bld dispD2: 07 holding wrap")) return 1;

    /* Zero quantity: two prints after the prompt, no state change, no UI. */
    bld_dispd2_begin(&st, &log);
    st.credits = 100u;
    st.state[0x68] = 10u;
    nsrc.value = 0u;
    st.number_cb = bld_num_src;
    st.number_ctx = &nsrc;
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    if (check(st.credits == 100u && st.state[0x68] == 10u &&
              log.count == 10 &&
              log.ev[8].arg0 == BLD_PRINT_STOCK_INVEST_NOTHING &&
              strcmp(log.text[8], "\r\rYou invest") == 0 &&
              log.ev[9].arg0 == BLD_PRINT_NOTHING_THIS_TIME &&
              strcmp(log.text[9], " nothing this time.") == 0,
              "bld dispD2: 07 zero qty")) return 1;

    /* 0B5E wrap: >= rows -> 0, negative -> rows-1; third name drawn. */
    bld_dispd2_begin(&st, &log);
    st.credits = 1u;
    msel.idx = 5;
    st.menu_cb = bld_menu_sel;
    st.cb_ctx = &msel;
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    if (check(st.menu_sel[7] == 0u, "bld dispD2: 07 menu wrap hi")) return 1;
    bld_dispd2_begin(&st, &log);
    st.credits = 1u;
    msel.idx = -1;
    st.menu_cb = bld_menu_sel;
    st.cb_ctx = &msel;
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    if (check(st.menu_sel[7] == 2u && log.count == 10 &&
              log.ev[4].arg1 == 2u,
              "bld dispD2: 07 menu wrap lo")) return 1;

    /* Third stock entry (sel 2) with an exact-credit quantity: no clamp
     * message and the holding at D374+8 = state[0x70] is updated. */
    bld_dispd2_begin(&st, &log);
    st.credits = 7u;
    msel.idx = 2;
    msel.calls = 0;
    st.menu_cb = bld_menu_sel;
    st.cb_ctx = &msel;
    nsrc.value = 7u;
    st.number_cb = bld_num_src;
    st.number_ctx = &nsrc;
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    if (check(st.menu_sel[7] == 2u && st.credits == 0u &&
              st.state[0x70] == 7u && st.state[0x71] == 0u &&
              log.count == 18 && strcmp(log.text[15], "7") == 0,
              "bld dispD2: 07 sel2 exact")) return 1;

    /* --- Case 0x08 (1CD3:04AD): sell stock. --- */
    bld_dispd2_begin(&st, &log);
    st.stock_count = 0u;
    (void)bld_dispatch_state(NULL, 0x08u, &st);
    if (check(log.count == 1 && log.ev[0].arg0 == BLD_PRINT_STOCK_NO_SELL &&
              strcmp(log.text[0], "\r\rYou have no stock to sell.") == 0,
              "bld dispD2: 08 no stock")) return 1;

    /* Menu picks a stock with a zero holding: guard after the name list. */
    bld_dispd2_begin(&st, &log);
    st.stock_count = 1u;
    msel.idx = 1;
    msel.calls = 0;
    st.menu_cb = bld_menu_sel;
    st.cb_ctx = &msel;
    (void)bld_dispatch_state(NULL, 0x08u, &st);
    if (check(msel.calls == 1 && st.menu_sel[7] == 1u &&
              log.count == 6 && log.ev[0].kind == BLD_EV_CLEAR &&
              log.ev[1].arg0 == BLD_PRINT_STOCK_SELL_WHICH &&
              strcmp(log.text[1], "Sell which stock?\r") == 0 &&
              log.ev[5].arg0 == BLD_PRINT_STOCK_CANT_SELL &&
              strcmp(log.text[5],
                     "\r\rYou can't sell any stock you don't own!") == 0,
              "bld dispD2: 08 zero holding")) return 1;

    /* Full sell: holding 100, credits 5, qty 40 -> holding 60, credits 45. */
    bld_dispd2_begin(&st, &log);
    st.adapter = 2u;
    st.stock_count = 1u;
    st.state[0x6C] = 100u;
    st.credits = 5u;
    msel.idx = 1;
    st.menu_cb = bld_menu_sel;
    st.cb_ctx = &msel;
    nsrc.value = 40u;
    nsrc.calls = 0;
    st.number_cb = bld_num_src;
    st.number_ctx = &nsrc;
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x08u, &st);
    if (check(st.credits == 45u && st.state[0x6C] == 60u &&
              st.state[0x6D] == 0u &&
              memcmp(rng0, st.rng, sizeof rng0) == 0,
              "bld dispD2: 08 sell state")) return 1;
    if (check(log.count == 18 && log.ev[6].kind == BLD_EV_DRAW_TEXT &&
              strcmp(log.text[6], "Stock account:") == 0 &&
              strcmp(log.text[7], "100") == 0 &&
              log.ev[8].arg0 == BLD_PRINT_STOCK_SOLD &&
              strcmp(log.text[10], "40") == 0 &&
              log.ev[11].arg0 == BLD_PRINT_STOCK_OF &&
              log.ev[12].arg1 == 1u &&
              log.ev[13].arg0 == BLD_PRINT_STOCK_SELL_BALANCE &&
              strcmp(log.text[15], "60") == 0 &&
              log.ev[16].arg0 == BLD_PRINT_STOCK_FG_DOT &&
              log.ev[17].arg0 == BLD_UI_1631_1FDF,
              "bld dispD2: 08 sell events")) return 1;

    /* High-word clamp: qty 0x10000 > holding 5 (sel 0). */
    bld_dispd2_begin(&st, &log);
    st.stock_count = 1u;
    st.state[0x68] = 5u;
    st.credits = 0xFFFFFFFFu;
    nsrc.value = 0x10000u;
    st.number_cb = bld_num_src;
    st.number_ctx = &nsrc;
    (void)bld_dispatch_state(NULL, 0x08u, &st);
    if (check(st.state[0x68] == 0u && st.credits == 4u &&
              log.ev[8].arg0 == BLD_PRINT_STOCK_SELL_ALL,
              "bld dispD2: 08 clamp high")) return 1;

    /* Zero quantity: sell nothing, no state change. */
    bld_dispd2_begin(&st, &log);
    st.stock_count = 1u;
    st.state[0x68] = 100u;
    st.credits = 5u;
    nsrc.value = 0u;
    st.number_cb = bld_num_src;
    st.number_ctx = &nsrc;
    (void)bld_dispatch_state(NULL, 0x08u, &st);
    if (check(st.state[0x68] == 100u && st.credits == 5u &&
              log.count == 10 &&
              log.ev[8].arg0 == BLD_PRINT_STOCK_SELL_NOTHING &&
              strcmp(log.text[8], "\r\rYou sell") == 0 &&
              log.ev[9].arg0 == BLD_PRINT_NOTHING_THIS_TIME,
              "bld dispD2: 08 zero qty")) return 1;

    /* --- Case 0x20 (1CD3:0EF3): personal armour repair. --- */
    /* max == cur: one message, key wait with no link is a no-op. */
    bld_dispd2_begin(&st, &log);
    st.units[0x0D] = 1u;      /* Flak Vest, max 25 */
    st.units[0x0E] = 25u;
    (void)bld_dispatch_state(NULL, 0x20u, &st);
    if (check(log.count == 1 && log.ev[0].arg0 == BLD_PRINT_ARMOR_NEW &&
              strcmp(log.text[0],
                     "Why, this armor looks brand new to me!  It doesn't "
                     "need any repair.") == 0,
              "bld dispD2: 20 brand new")) return 1;

    /* Full repair: max 25, cur 23, diff 2, cost 1/point, credits 10. */
    bld_dispd2_begin(&st, &log);
    st.units[0x0D] = 1u;
    st.units[0x0E] = 23u;
    st.credits = 10u;
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x20u, &st);
    if (check(st.credits == 8u && st.units[0x0E] == 25u &&
              memcmp(rng0, st.rng, sizeof rng0) == 0,
              "bld dispD2: 20 repair state")) return 1;
    if (check(log.count == 13 &&
              log.ev[0].arg0 == BLD_PRINT_ARMOR_LOST &&
              log.ev[1].arg0 == BLD_PRINT_NUM16_SIGNED &&
              strcmp(log.text[1], "2") == 0 &&
              log.ev[2].arg0 == BLD_PRINT_ARMOR_POINTS &&
              log.ev[3].arg0 == BLD_PRINT_ARMOR_COST_INTRO &&
              strcmp(log.text[4], "2") == 0 &&
              log.ev[5].arg0 == BLD_PRINT_ARMOR_CBILLS_HAVE &&
              log.ev[6].kind == BLD_EV_WINDOW_FG &&
              log.ev[7].arg0 == BLD_PRINT_CREDITS_DIGITS &&
              strcmp(log.text[7], "10") == 0 &&
              log.ev[8].arg0 == BLD_PRINT_CREDITS_SUFFIX &&
              log.ev[9].arg0 == BLD_PRINT_ARMOR_REPAIR_Q &&
              log.ev[10].kind == BLD_EV_UI && log.ev[11].kind == BLD_EV_UI &&
              log.ev[12].arg0 == BLD_PRINT_ARMOR_GOOD_NEW,
              "bld dispD2: 20 repair events")) return 1;

    /* Partial repair: max 40, cur 38, cost 2, credits 3 -> one point
     * repaired (credits 1), then the "finish the job" message. */
    bld_dispd2_begin(&st, &log);
    st.units[0x0D] = 2u;
    st.units[0x0E] = 38u;
    st.credits = 3u;
    (void)bld_dispatch_state(NULL, 0x20u, &st);
    if (check(st.credits == 1u && st.units[0x0E] == 39u &&
              log.count == 13 &&
              log.ev[10].kind == BLD_EV_UI &&
              log.ev[11].arg0 == BLD_PRINT_ARMOR_NOT_ENOUGH &&
              log.ev[12].arg0 == BLD_PRINT_ARMOR_FINISHED,
              "bld dispD2: 20 partial done")) return 1;

    /* Nothing affordable: no UI, "get your armor patched." */
    bld_dispd2_begin(&st, &log);
    st.units[0x0D] = 2u;
    st.units[0x0E] = 38u;
    st.credits = 1u;
    (void)bld_dispatch_state(NULL, 0x20u, &st);
    if (check(st.credits == 1u && st.units[0x0E] == 38u &&
              log.count == 12 &&
              log.ev[10].arg0 == BLD_PRINT_ARMOR_NOT_ENOUGH &&
              log.ev[11].arg0 == BLD_PRINT_ARMOR_PATCHED,
              "bld dispD2: 20 nothing affordable")) return 1;

    /* Answer No: messages only, no credits or armour change. */
    bld_dispd2_begin(&st, &log);
    st.units[0x0D] = 1u;
    st.units[0x0E] = 20u;
    st.credits = 10u;
    ysrc.answer = 0;
    ysrc.calls = 0;
    st.yesno_cb = bld_yesno_src;
    st.cb_ctx = &ysrc;
    (void)bld_dispatch_state(NULL, 0x20u, &st);
    if (check(ysrc.calls == 1 && st.credits == 10u && st.units[0x0E] == 20u &&
              log.count == 10 &&
              log.ev[9].arg0 == BLD_PRINT_ARMOR_REPAIR_Q,
              "bld dispD2: 20 answer no")) return 1;

    /* cur == 0 prints "all" instead of the points number. */
    bld_dispd2_begin(&st, &log);
    st.units[0x0D] = 3u;      /* max 30, cost 5 */
    st.units[0x0E] = 0u;
    st.credits = 1000u;
    st.yesno_cb = bld_yesno_src;
    ysrc.answer = 0;
    st.cb_ctx = &ysrc;
    (void)bld_dispatch_state(NULL, 0x20u, &st);
    if (check(log.count == 9 && log.ev[1].arg0 == BLD_PRINT_ARMOR_ALL &&
              strcmp(log.text[1], "all") == 0 &&
              log.ev[3].arg0 == BLD_PRINT_NUM16_SIGNED &&
              strcmp(log.text[3], "150") == 0 &&
              log.ev[4].arg0 == BLD_PRINT_ARMOR_CBILLS_HAVE,
              "bld dispD2: 20 all")) return 1;

    /* Signed edge: type 0 -> idx -1 -> max 0; cur 1 -> diff -1 and cost 0
     * (DS:0x4DDC[-1] = DS:0x4DDB[0] = 0, DS:0x4F3E[-1] = DS:0x4F3D = 0). */
    bld_dispd2_begin(&st, &log);
    st.units[0x0E] = 1u;
    st.credits = 1000u;
    st.yesno_cb = bld_yesno_src;
    ysrc.answer = 0;
    st.cb_ctx = &ysrc;
    (void)bld_dispatch_state(NULL, 0x20u, &st);
    if (check(log.count == 10 &&
              log.ev[1].arg0 == BLD_PRINT_NUM16_SIGNED &&
              strcmp(log.text[1], "-1") == 0 &&
              strcmp(log.text[4], "0") == 0,
              "bld dispD2: 20 signed diff")) return 1;

    /* Type -> max/cost mapping for the five real armour types. */
    {
        static const u8 maxv[5] = { 25u, 40u, 30u, 50u, 50u };
        static const char *const costtext[5] =
            { "1", "2", "5", "20", "20" };
        for (i = 0; i < 5u; i++) {
            bld_dispd2_begin(&st, &log);
            st.units[0x0D] = (u8)(i + 1u);
            st.units[0x0E] = (u8)(maxv[i] - 1u);
            st.credits = 100000u;
            st.yesno_cb = bld_yesno_src;
            ysrc.answer = 0;
            st.cb_ctx = &ysrc;
            (void)bld_dispatch_state(NULL, 0x20u, &st);
            if (check(log.count == 10 && strcmp(log.text[1], "1") == 0 &&
                      strcmp(log.text[4], costtext[i]) == 0,
                      "bld dispD2: 20 type map")) return 1;
        }
    }

    /* Out-of-range slot (bD31A 16 = past the aC614 storage) and type
     * (7 -> idx 6): OPEN, no events, no writes. */
    bld_dispd2_begin(&st, &log);
    st.state[0x0E] = 16u;
    (void)bld_dispatch_state(NULL, 0x20u, &st);
    if (check(log.count == 0, "bld dispD2: 20 slot oob")) return 1;
    bld_dispd2_begin(&st, &log);
    st.units[0x0D] = 7u;
    (void)bld_dispatch_state(NULL, 0x20u, &st);
    if (check(log.count == 0, "bld dispD2: 20 type oob")) return 1;

    /* Key wait consumes the BldLink scripted key (one frame). */
    {
        BldLink lk;
        int key = 0x0D;
        memset(&lk, 0, sizeof lk);
        lk.scripted = 1;
        lk.key_buffer_read = d2_key_read;
        lk.key_ctx = &key;
        bld_dispd2_begin(&st, &log);
        st.link = &lk;
        st.units[0x0D] = 1u;
        st.units[0x0E] = 25u;
        (void)bld_dispatch_state(NULL, 0x20u, &st);
        if (check(lk.buffer_keys_read == 1u && lk.last_key == 0x0D &&
                  lk.frames_waited == 1u,
                  "bld dispD2: 20 key wait")) return 1;
    }

    /* NULL state and a missing sink are tolerated; state writes still run. */
    if (check(bld_dispatch_state(NULL, 0x07u, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x08u, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x20u, NULL) == 0,
              "bld dispD2: null state")) return 1;
    bld_state_reset(&st);
    st.event_sink = NULL;
    st.credits = 100u;
    nsrc.value = 10u;
    nsrc.calls = 0;
    st.number_cb = bld_num_src;
    st.number_ctx = &nsrc;
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    if (check(st.credits == 90u && st.state[0x68] == 10u &&
              nsrc.calls == 1, "bld dispD2: no sink buy")) return 1;
    bld_state_reset(&st);
    st.units[0x0D] = 1u;
    st.units[0x0E] = 24u;
    st.credits = 1u;
    (void)bld_dispatch_state(NULL, 0x20u, &st);
    if (check(st.credits == 0u && st.units[0x0E] == 25u,
              "bld dispD2: no sink repair")) return 1;

    return 0;
}

/* --- Phase B BLD F5 dispatch room push/pop (1CD3:0004 cases 0x21/0x22 =
 * 0FDC:1C9B / 0FDC:1A26). Synthetic BldState/event sink; the 1467:0B98
 * party menu is driven by a staged menu callback and the prompt/story
 * prints land in the event log. Neither case draws RNG. --- */
typedef struct {
    int idx;
    int calls;
    int last_id;
} BldRoomMenuSrc;

static int bld_room_menu(void *ctx, u8 menu_id)
{
    BldRoomMenuSrc *s = (BldRoomMenuSrc *)ctx;
    s->calls++;
    s->last_id = (int)menu_id;
    return s->idx;
}

/* One 0x7D-byte story slot: filler everywhere, a NUL-terminated text at 0
 * (byte 0 = 0xFF when text is NULL = empty slot), then +0x79/+0x7A. */
static void bld_room_fill_slot(BldState *st, unsigned slot, const char *text,
                               u8 primary, u8 secondary, u8 filler)
{
    u8 *p = st->room.story[slot];
    memset(p, filler, BLD_STORY_STRIDE);
    if (text) {
        size_t n = strlen(text);
        memcpy(p, text, n + 1u);
    } else {
        p[0] = 0xFFu;
    }
    p[0x79] = primary;
    p[0x7A] = secondary;
}

static int selftest_bld_room_pushpop(void)
{
    BldState st;
    static TwEvLog log;
    BldRoomMenuSrc msel;
    u8 rng0[3];
    u8 old0[BLD_STORY_STRIDE];
    u8 src[BLD_STORY_STRIDE];
    u8 want[BLD_STORY_STRIDE];
    u8 oldunits[BLD_ACTIVE_UNITS];
    unsigned i;

    /* New room fields default to zero; story slots stay empty. */
    bld_state_reset(&st);
    {
        int zero = st.room.room_active == 0u && st.room.cur_story == 0u;
        for (i = 0; i < BLD_STORY_STRIDE; i++)
            zero = zero && st.room.story_backup[i] == 0u;
        for (i = 0; i < BLD_STORY_CAP; i++)      /* storage: 8 story slots */
            zero = zero && st.room.story[i][0] == 0xFFu;
        for (i = 0; i < BLD_ACTIVE_STORY; i++)   /* active staging: 4 */
            zero = zero && st.room.saved_primary[i] == 0u &&
                   st.room.saved_secondary[i] == 0u;
        for (i = 0; i < BLD_ACTIVE_UNITS; i++)   /* active unit backups: 8 */
            zero = zero && st.room.unit_backup[i] == 0u;
        if (check(zero, "bld room: new field defaults")) return 1;
    }

    /* --- Case 0x21 (0FDC:1C9B): push. --- */
    bld_dispd2_begin(&st, &log);
    for (i = 0; i < BLD_STORY_STRIDE; i++)
        st.room.story[0][i] = (u8)(0xA0u + (i & 0x0Fu));
    st.room.story[0][0] = 'Z';
    st.room.story[0][0x79] = 0x11u;
    st.room.story[0][0x7A] = 0x22u;
    memcpy(old0, st.room.story[0], sizeof old0);
    st.units[0] = 0x42u;
    st.units[0x0C] = 0u;
    for (i = 1; i < BLD_ACTIVE_UNITS; i++) {
        st.units[i * BLD_UNIT_STRIDE] = (u8)(0x10u + i);
        oldunits[i] = st.units[i * BLD_UNIT_STRIDE];
        st.units[i * BLD_UNIT_STRIDE + 0x0C] = 0u;
    }
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x21u, &st);
    if (check(memcmp(st.room.story_backup, old0, BLD_STORY_STRIDE) == 0,
              "bld room: 21 story backup")) return 1;
    if (check(memcmp(st.room.story[0], "LOCUST         ", 15) == 0 &&
              st.room.story[0][0x10] == 0x14u &&
              st.room.story[0][0x29] == 0xFFu &&
              st.room.story[0][0x79] == 0u &&
              st.room.story[0][0x7A] == 0xFFu &&
              st.room.story[0][0x7B] == 0u &&
              st.room.story[0][0x7C] == 0u,
              "bld room: 21 template")) return 1;
    for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
        if (check(st.units[i * BLD_UNIT_STRIDE + 0x0C] == 3u,
                  "bld room: 21 unit +0C")) return 1;
    }
    if (check(st.units[0] == 0x42u, "bld room: 21 slot0 byte0")) return 1;
    for (i = 1; i < BLD_ACTIVE_UNITS; i++) {
        if (check(st.room.unit_backup[i] == oldunits[i] &&
                  st.units[i * BLD_UNIT_STRIDE] == 0xFFu,
                  "bld room: 21 unit backup/clear")) return 1;
    }
    if (check(st.room.unit_backup[0] == 0u,
              "bld room: 21 backup slot0")) return 1;
    if (check(st.room.room_active == 1u && log.count == 0 &&
              memcmp(rng0, st.rng, sizeof rng0) == 0,
              "bld room: 21 active/no rng/no events")) return 1;

    /* The aliased +0xC bytes are the same memory case 0x1C writes: after
     * the push, 0x1C still sets all 8 slots to 8 and leaves room_active. */
    (void)bld_dispatch_state(NULL, 0x1Cu, &st);
    {
        int all8 = 1;
        for (i = 0; i < BLD_ACTIVE_UNITS; i++)
            all8 = all8 && st.units[i * BLD_UNIT_STRIDE + 0x0C] == 8u;
        if (check(all8 && st.room.room_active == 1u,
                  "bld room: 21 then 1C")) return 1;
    }

    /* --- Case 0x22 (0FDC:1A26): pop, D324 == 0 story filter. --- */
    bld_dispd2_begin(&st, &log);
    bld_room_fill_slot(&st, 0, "ALPHA", 0x10u, 0x20u, 0x41u);
    bld_room_fill_slot(&st, 1, "BRAVO", 0x11u, 0x21u, 0x42u);
    bld_room_fill_slot(&st, 2, NULL, 0x12u, 0x22u, 0x43u);
    bld_room_fill_slot(&st, 3, "DELTA", 0x13u, 0x23u, 0x44u);
    for (i = 0; i < BLD_ACTIVE_STORY; i++)
        st.room.stored[i] = (u8)(0xAAu + i);
    st.text_y = 5u;
    st.text_x = 7u;
    memcpy(old0, st.room.story[0], sizeof old0);
    memcpy(src, st.room.story[1], sizeof src);
    st.units[0] = 0x55u;
    for (i = 1; i < BLD_ACTIVE_UNITS; i++)
        st.units[i * BLD_UNIT_STRIDE] = (u8)i;
    memset(&msel, 0, sizeof msel);
    msel.idx = 1;
    st.menu_cb = bld_room_menu;
    st.cb_ctx = &msel;
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x22u, &st);
    if (check(st.room.saved_primary[0] == 0x10u &&
              st.room.saved_primary[1] == 0x11u &&
              st.room.saved_primary[2] == 0x12u &&
              st.room.saved_primary[3] == 0x13u &&
              st.room.saved_secondary[0] == 0x20u &&
              st.room.saved_secondary[1] == 0x21u &&
              st.room.saved_secondary[2] == 0x22u &&
              st.room.saved_secondary[3] == 0x23u,
              "bld room: 22 saved 79/7A")) return 1;
    if (check(msel.calls == 1 && msel.last_id == 0x17 &&
              st.room.cur_story == 1u && st.menu17_rows == 3u &&
              st.menu_sel[0x17] == 1u && st.menu17_top == 1u,
              "bld room: 22 menu state")) return 1;
    if (check(log.count == 8 && log.ev[0].kind == BLD_EV_CLEAR &&
              log.ev[1].arg0 == BLD_PRINT_ROOM_PROMPT &&
              strcmp(log.text[1],
                     "Which 'Mech will you take into combat?\r") == 0 &&
              log.ev[2].arg0 == BLD_PRINT_ROOM_MECH && log.ev[2].arg1 == 0u &&
              strcmp(log.text[2], "ALPHA") == 0 &&
              log.ev[3].arg0 == BLD_PRINT_NEWLINE &&
              log.ev[4].arg1 == 1u && strcmp(log.text[4], "BRAVO") == 0 &&
              log.ev[5].arg0 == BLD_PRINT_NEWLINE &&
              log.ev[6].arg1 == 3u && strcmp(log.text[6], "DELTA") == 0 &&
              log.ev[7].arg0 == BLD_PRINT_NEWLINE,
              "bld room: 22 events")) return 1;
    if (check(st.text_y == 9u && st.text_x == 0u,
              "bld room: 22 text cursor")) return 1;
    memcpy(want, src, sizeof want);
    want[0] = 0xABu;
    want[0x79] = 0u;
    want[0x7A] = 0xFFu;
    if (check(memcmp(st.room.story_backup, old0, BLD_STORY_STRIDE) == 0 &&
              memcmp(st.room.story[0], want, BLD_STORY_STRIDE) == 0,
              "bld room: 22 story swap")) return 1;
    {
        int all3 = 1;
        for (i = 0; i < BLD_ACTIVE_UNITS; i++)
            all3 = all3 && st.units[i * BLD_UNIT_STRIDE + 0x0C] == 3u;
        if (check(all3 && st.units[0] == 0x55u,
                  "bld room: 22 unit +0C")) return 1;
    }
    for (i = 1; i < BLD_ACTIVE_UNITS; i++) {
        if (check(st.room.unit_backup[i] == (u8)i &&
                  st.units[i * BLD_UNIT_STRIDE] == 0xFFu,
                  "bld room: 22 unit backup/clear")) return 1;
    }
    if (check(st.room.room_active == 0u &&
              memcmp(rng0, st.rng, sizeof rng0) == 0,
              "bld room: 22 inactive/no rng")) return 1;

    /* --- D324 != 0: filter on the stored array instead. --- */
    bld_dispd2_begin(&st, &log);
    bld_room_fill_slot(&st, 0, "ALPHA", 0u, 0u, 0x41u);
    bld_room_fill_slot(&st, 1, "BRAVO", 0u, 0u, 0x42u);
    bld_room_fill_slot(&st, 2, "CHARLIE", 0u, 0u, 0x43u);
    bld_room_fill_slot(&st, 3, "DELTA", 0u, 0u, 0x44u);
    st.room.stored[0] = 0xAAu;
    st.room.stored[1] = 0xFFu;
    st.room.stored[2] = 0xBBu;
    st.room.stored[3] = 0xFFu;
    st.state[0x18] = 1u;              /* D324 */
    memcpy(src, st.room.story[2], sizeof src);
    msel.idx = 1;
    msel.calls = 0;
    st.menu_cb = bld_room_menu;
    st.cb_ctx = &msel;
    (void)bld_dispatch_state(NULL, 0x22u, &st);
    memcpy(want, src, sizeof want);
    want[0] = 0xBBu;
    want[0x79] = 0u;
    want[0x7A] = 0xFFu;
    if (check(st.room.cur_story == 2u && st.menu17_rows == 2u &&
              memcmp(st.room.story[0], want, BLD_STORY_STRIDE) == 0,
              "bld room: 22 stored filter/copy")) return 1;
    if (check(log.count == 6 && log.ev[2].arg1 == 0u &&
              strcmp(log.text[2], "ALPHA") == 0 &&
              log.ev[4].arg1 == 2u && strcmp(log.text[4], "CHARLIE") == 0,
              "bld room: 22 stored filter events")) return 1;

    /* Last list row and NULL menu default (index 0). */
    bld_dispd2_begin(&st, &log);
    for (i = 0; i < BLD_ACTIVE_STORY; i++)
        bld_room_fill_slot(&st, i, "M", (u8)i, 0u, 0x40u);
    msel.idx = 3;
    msel.calls = 0;
    st.menu_cb = bld_room_menu;
    st.cb_ctx = &msel;
    (void)bld_dispatch_state(NULL, 0x22u, &st);
    if (check(st.room.cur_story == 3u && st.menu_sel[0x17] == 3u &&
              st.menu17_rows == 4u, "bld room: 22 last row")) return 1;

    bld_dispd2_begin(&st, &log);
    bld_room_fill_slot(&st, 0, "A", 0u, 0u, 0u);
    bld_room_fill_slot(&st, 1, "B", 0u, 0u, 0u);
    bld_room_fill_slot(&st, 2, NULL, 0u, 0u, 0u);
    bld_room_fill_slot(&st, 3, NULL, 0u, 0u, 0u);
    (void)bld_dispatch_state(NULL, 0x22u, &st);
    if (check(st.room.cur_story == 0u && st.menu_sel[0x17] == 0u &&
              st.menu17_rows == 2u, "bld room: 22 null menu")) return 1;

    /* Out-of-range menu row: the original reads D558[sel] unchecked
     * (OPEN); the guard keeps cur_story 0 and leaves the record word 0. */
    bld_dispd2_begin(&st, &log);
    for (i = 0; i < BLD_ACTIVE_STORY; i++)
        bld_room_fill_slot(&st, i, "M", 0u, 0u, 0x40u);
    msel.idx = 9;
    msel.calls = 0;
    st.menu_cb = bld_room_menu;
    st.cb_ctx = &msel;
    (void)bld_dispatch_state(NULL, 0x22u, &st);
    if (check(st.room.cur_story == 0u && st.menu_sel[0x17] == 0u,
              "bld room: 22 sel oob guard")) return 1;

    /* Unterminated story slot: print is bounded by the 0x7D stride. */
    bld_dispd2_begin(&st, &log);
    memset(st.room.story[0], 'X', BLD_STORY_STRIDE);
    memset(st.room.story[1], 'Y', BLD_STORY_STRIDE);
    (void)bld_dispatch_state(NULL, 0x22u, &st);
    if (check(log.count == 6 && log.ev[2].str_len == BLD_STORY_STRIDE &&
              log.ev[4].str_len == BLD_STORY_STRIDE,
              "bld room: 22 unterminated guard")) return 1;

    /* NULL state and a missing sink are tolerated; state writes still run. */
    if (check(bld_dispatch_state(NULL, 0x21u, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x22u, NULL) == 0,
              "bld room: null state")) return 1;
    bld_state_reset(&st);
    st.event_sink = NULL;
    (void)bld_dispatch_state(NULL, 0x21u, &st);
    if (check(st.room.room_active == 1u && st.room.story[0][0] == 'L',
              "bld room: 21 no sink")) return 1;
    bld_state_reset(&st);
    st.event_sink = NULL;
    bld_room_fill_slot(&st, 0, "A", 0u, 0u, 0u);
    (void)bld_dispatch_state(NULL, 0x22u, &st);
    if (check(st.room.room_active == 0u && st.room.cur_story == 0u &&
              st.room.story[0][0] == 0u,
              "bld room: 22 no sink")) return 1;

    return 0;
}

/* --- Phase B BLD interactive input bridge selftests (HARNESS tests of
 * verified 1E56:0B5E menu / 0800:1A13 Yes-No / F2+FB waits). Synthetic
 * glyph table: space all-zero, other glyphs 0x80 row (leftmost pixel fg,
 * other 7 pixels bg) so cell background pixels are directly observable. */
typedef struct {
    int keys[8];
    int n;
    int i;
} BiKeySrc;

static int bi_key_src(void *ctx)
{
    BiKeySrc *s = (BiKeySrc *)ctx;
    if (!s || s->i >= s->n)
        return -1;
    return s->keys[s->i++];
}

static void bi_synth_font(void)
{
    static u8 f[FONT_TABLE_SIZE];
    unsigned g, r;
    memset(f, 0, sizeof f);
    for (g = 0; g < FONT_GLYPHS; g++) {
        if (g == 0x20u)
            continue;
        for (r = 0; r < FONT_GLYPH_SIZE; r++)
            f[g * FONT_GLYPH_SIZE + r] = 0x80u;
    }
    font_table_set(f);
}

static int selftest_bld_input(void)
{
    static u8 menu_img[BLD_BASE + 40u];
    static u8 f6_img[BLD_BASE + 24u];
    static u8 wait_img[BLD_BASE + 24u];
    static u8 bld_in_file[32768];
    static u8 bld_in_stage[32768];
    static const u8 MENU_STREAM[35] = {
        0xFEu, 0x06u, 0xFDu, 0xFCu,
        0x0Du, 0x0Du, 'R', 'o', 'w', '0', 0x0Du, 'R', 'o', 'w', '1', 0x00u,
        0xF9u, 0x06u, 0x16u, 0x00u, 0x1Du, 0x00u, /* entries ->22,29 */
        0xFCu, 'Z', 'E', 'R', 'O', 0x00u, 0xFFu,
        0xFCu, 'O', 'N', 'E', 0x00u, 0xFFu
    };
    static const u8 F6_STREAM[18] = {
        0xFEu, 0x06u, 0xFDu, 0xFCu, 'Q', '?', 0x00u,
        0xF6u, 0x0Eu, 0x00u, /* Yes target = 14 */
        0xFCu, 'N', 0x00u, 0xFFu,
        0xFCu, 'Y', 0x00u, 0xFFu
    };
    static const u8 WAIT_STREAM[18] = {
        0xFEu, 0x06u, 0xFDu, 0xFCu, 'W', 'a', 'i', 't', 0x00u,
        0xF2u, 0xFBu, 0xFCu, 'D', 'o', 'n', 'e', 0x00u, 0xFFu
    };
    TextWindowTable twt;
    TextWindow w;
    TextMenuState ms;
    TextYesNoState yn;
    TextMenuRecord mrec;
    int guard;
    size_t n, staged;

    bi_synth_font();

    /* --- Static descriptor table menu records + 0D1D normalizer. --- */
    text_descriptors_defaults(&twt);
    {
        u8 rec[TEXT_WINDOW_RECORD_SIZE];
        tw_test_record(rec, 14, 15, 25, 9, 0x0F, 0x00, 0, 0);
        if (check(text_window_select(&twt, &w, 1u) == 1 &&
                  w.left_x == 14 && w.top_y == 15 &&
                  w.width == 25 && w.height == 9,
                  "input: menu window id1")) return 1;
        if (check(text_menu_read(&twt, 1u, &mrec) == 1 &&
                  mrec.y_off == 0u && mrec.width == 25u &&
                  mrec.rows == 8u && mrec.selection == 0u &&
                  mrec.colour == 0x0Eu,
                  "input: static menu1 record")) return 1;
        if (check(text_menu_read(&twt, 0x13u, &mrec) == 1 &&
                  mrec.y_off == 6u && mrec.width == 25u &&
                  mrec.rows == 3u && mrec.selection == 0u &&
                  mrec.colour == 0x0Eu,
                  "input: static menu19 record")) return 1;
        if (check(text_menu_read(&twt, 41u, &mrec) == 0 &&
                  text_menu_read(NULL, 1u, &mrec) == 0 &&
                  text_menu_read(&twt, 1u, NULL) == 0,
                  "input: menu record guards")) return 1;
        if (check(text_key_normalize('W') == 0xFFB8 &&
                  text_key_normalize('w') == 0xFFB8 &&
                  text_key_normalize('8') == 0xFFB8 &&
                  text_key_normalize(0xFFB8) == 0xFFB8 &&
                  text_key_normalize('X') == 0xFFB0 &&
                  text_key_normalize('x') == 0xFFB0 &&
                  text_key_normalize('2') == 0xFFB0 &&
                  text_key_normalize('`') == 0xFFB0 &&
                  text_key_normalize('A') == 0xFFB5 &&
                  text_key_normalize('a') == 0xFFB5 &&
                  text_key_normalize('4') == 0xFFB5 &&
                  text_key_normalize('D') == 0xFFB3 &&
                  text_key_normalize('d') == 0xFFB3 &&
                  text_key_normalize('6') == 0xFFB3 &&
                  text_key_normalize(0x0C) == 0xFFB3 &&
                  text_key_normalize('Q') == 0xFFB9 &&
                  text_key_normalize('q') == 0xFFB9 &&
                  text_key_normalize('7') == 0xFFB9 &&
                  text_key_normalize('\\') == 0xFFB9 &&
                  text_key_normalize('Z') == 0xFFB1 &&
                  text_key_normalize('z') == 0xFFB1 &&
                  text_key_normalize('1') == 0xFFB1 &&
                  text_key_normalize('E') == 0xFFB7 &&
                  text_key_normalize('e') == 0xFFB7 &&
                  text_key_normalize('9') == 0xFFB7 &&
                  text_key_normalize('C') == 0xFFAF &&
                  text_key_normalize('c') == 0xFFAF &&
                  text_key_normalize('3') == 0xFFAF &&
                  text_key_normalize('|') == 0xFFB5 &&
                  text_key_normalize(0x1B) == 0x1B &&
                  text_key_normalize('S') == 'S' &&
                  text_key_normalize('s') == 's' &&
                  text_key_normalize('h') == 'h' &&
                  text_key_canonical(KEY_UP) == 0xFFB8 &&
                  text_key_canonical(-72) == 0xFFB8,
                  "input: 0D1D key aliases")) return 1;
    }

    /* --- 0B5E highlight menu engine: static menu1 bar geometry/colour,
     * wrap, erase/redraw, confirm write-back, clamp, custom record fields. */
    render_clear(0x00);
    if (check(text_menu_begin(&twt, &w, 1u, &ms) == 1 &&
              ms.active && ms.selection == 0u &&
              text_menu_read(&twt, 1u, &mrec) == 1 &&
              mrec.selection == 0u &&
              tw_test_px(&w, 0, 0, 0, 0) == 0x0Eu &&
              tw_test_px(&w, 24, 0, 7, 7) == 0x0Eu &&
              g_fb[(size_t)(15u * 8u) * SCREEN_W + 14u * 8u - 1u] == 0u &&
              g_fb[(size_t)(15u * 8u + 8u) * SCREEN_W + 14u * 8u] == 0u,
              "input: menu1 begin bar")) return 1;
    if (check(text_menu_step(&twt, &w, &ms, KEY_DOWN) == 0 &&
              ms.selection == 1u &&
              tw_test_px(&w, 0, 0, 0, 0) == 0x00u &&
              tw_test_px(&w, 0, 1, 0, 0) == 0x0Eu &&
              text_menu_read(&twt, 1u, &mrec) == 1 &&
              mrec.selection == 0u,
              "input: menu1 down")) return 1;
    if (check(text_menu_step(&twt, &w, &ms, KEY_UP) == 0 &&
              ms.selection == 0u &&
              tw_test_px(&w, 0, 0, 0, 0) == 0x0Eu &&
              tw_test_px(&w, 0, 1, 0, 0) == 0x00u,
              "input: menu1 up")) return 1;
    if (check(text_menu_step(&twt, &w, &ms, KEY_UP) == 0 &&
              ms.selection == 7u &&
              tw_test_px(&w, 0, 0, 0, 0) == 0x00u &&
              tw_test_px(&w, 0, 7, 0, 0) == 0x0Eu,
              "input: menu1 up wrap")) return 1;
    if (check(text_menu_step(&twt, &w, &ms, KEY_DOWN) == 0 &&
              ms.selection == 0u &&
              tw_test_px(&w, 0, 7, 0, 0) == 0x00u &&
              tw_test_px(&w, 0, 0, 0, 0) == 0x0Eu,
              "input: menu1 down wrap")) return 1;
    if (check(text_menu_step(&twt, &w, &ms, 0x1B) == 0 &&
              ms.active && ms.selection == 0u &&
              tw_test_px(&w, 0, 0, 0, 0) == 0x0Eu,
              "input: menu1 ESC ignored")) return 1;
    if (check(text_menu_step(&twt, &w, &ms, KEY_DOWN) == 0 &&
              text_menu_step(&twt, &w, &ms, KEY_ENTER) == 1 &&
              !ms.active && ms.returned == 1u && ms.confirmed &&
              text_menu_read(&twt, 1u, &mrec) == 1 &&
              mrec.selection == 1u,
              "input: menu1 confirm writeback")) return 1;
    render_clear(0x00);
    if (check(text_menu_begin(&twt, &w, 1u, &ms) == 1 &&
              ms.selection == 1u &&
              tw_test_px(&w, 0, 0, 0, 0) == 0x00u &&
              tw_test_px(&w, 0, 1, 0, 0) == 0x0Eu,
              "input: menu1 persisted selection")) return 1;
    /* Begin clamp: stored selection >= rows resets record+8 to 0. */
    {
        u8 *r1 = twt.records + TEXT_MENU_BASE + 1u * TEXT_MENU_RECORD_SIZE;
        tw_test_put16(r1 + TEXT_MENU_FIELD_SEL, 99u);
        render_clear(0x00);
        if (check(text_menu_begin(&twt, &w, 1u, &ms) == 1 &&
                  ms.selection == 0u &&
                  tw_test_get16(r1 + TEXT_MENU_FIELD_SEL) == 0u &&
                  tw_test_px(&w, 0, 0, 0, 0) == 0x0Eu,
                  "input: menu begin clamps selection")) return 1;
    }
    /* Custom staged record: record fields (+2/+4/+6/+8/+C) drive bar
     * geometry/colour, not hardcoded defaults. */
    {
        static TextWindowTable ct;
        TextWindow cw;
        u8 staged_rec[TEXT_DESC_TABLE_LEN];
        memcpy(staged_rec, twt.records, sizeof staged_rec);
        {
            u8 *r2 = staged_rec + TEXT_MENU_BASE +
                     2u * TEXT_MENU_RECORD_SIZE;
            tw_test_put16(r2 + 2u, 1u);   /* yoff */
            tw_test_put16(r2 + 4u, 5u);   /* width */
            tw_test_put16(r2 + 6u, 3u);   /* rows */
            tw_test_put16(r2 + 8u, 1u);   /* selection */
            tw_test_put16(r2 + 0x0Cu, 5u); /* colour */
        }
        if (check(text_descriptors_stage(&ct, staged_rec,
                                         sizeof staged_rec) == 1,
                  "input: custom desc stage")) return 1;
        cw.left_x = 2; cw.top_y = 3; cw.width = 10; cw.height = 5;
        cw.fg = 0x0F; cw.bg = 0x00; cw.cur_x = 0; cw.cur_y = 0;
        render_clear(0x00);
        if (check(text_menu_begin(&ct, &cw, 2u, &ms) == 1 &&
                  ms.selection == 1u &&
                  tw_test_px(&cw, 0, 2, 0, 0) == 0x05u &&
                  tw_test_px(&cw, 4, 2, 0, 0) == 0x05u &&
                  tw_test_px(&cw, 5, 2, 0, 0) == 0x00u &&
                  tw_test_px(&cw, 0, 1, 0, 0) == 0x00u &&
                  tw_test_px(&cw, 0, 3, 0, 0) == 0x00u,
                  "input: menu record fields/colour")) return 1;
    }
    /* 0B5E key-source wrapper. */
    {
        BiKeySrc ks;
        int out = -1;
        text_descriptors_defaults(&twt);
        text_window_select(&twt, &w, 1u);
        render_clear(0x00);
        ks.keys[0] = 'x'; ks.keys[1] = KEY_ENTER; ks.keys[2] = 0;
        ks.n = 2; ks.i = 0;
        if (check(text_menu_run(&twt, &w, 1u, bi_key_src, &ks, &out) == 1 &&
                  out == 1 && ks.i == 2,
                  "input: menu run key source")) return 1;
    }

    /* --- 0800:1A13 Yes/No prompt engine. --- */
    {
        static const u8 YES_BYTES[16] = {
            0x0Du,0x06u,0x00u,0x02u,0x0Eu,'Y','e','s',
            0x06u,0x0Fu,0x02u,0x00u,' ','N','o',0x00u
        };
        static const u8 NO_BYTES[18] = {
            0x0Du,0x02u,0x00u,'Y','e','s',' ',
            0x06u,0x00u,0x02u,0x0Eu,'N','o',
            0x06u,0x0Fu,0x02u,0x00u,0x00u
        };
        if (check(memcmp(text_yesno_prompt_yes, YES_BYTES, 16) == 0 &&
                  memcmp(text_yesno_prompt_no, NO_BYTES, 18) == 0,
                  "input: 1A13 prompt strings")) return 1;
        render_clear(0x05);
        w.left_x = 2; w.top_y = 3; w.width = 20; w.height = 6;
        w.fg = 0x0A; w.bg = 0x00; w.cur_x = 0; w.cur_y = 0;
        text_window_clear(&w);
        if (check(text_yesno_begin(&w, 1, &yn) == 1 &&
                  yn.active && yn.answer == 1 && yn.default_yes == 1 &&
                  yn.saved_fg == 0x0Au && w.fg == 0x0Fu &&
                  tw_test_px(&w, 0, 1, 0, 0) == 0x00u &&
                  tw_test_px(&w, 0, 1, 1, 0) == 0x0Eu &&
                  tw_test_px(&w, 1, 1, 1, 0) == 0x0Eu &&
                  tw_test_px(&w, 4, 1, 0, 0) == 0x0Fu &&
                  tw_test_px(&w, 4, 1, 1, 0) == 0x00u,
                  "input: yesno default-yes prompt pixels")) return 1;
        if (check(text_yesno_step(&w, &yn, 'N') == 1 &&
                  !yn.active && yn.returned == 0 &&
                  w.fg == 0x0Au &&
                  tw_test_px(&w, 0, 1, 0, 0) == 0x0Fu &&
                  tw_test_px(&w, 0, 1, 1, 0) == 0x00u &&
                  tw_test_px(&w, 4, 1, 0, 0) == 0x00u &&
                  tw_test_px(&w, 4, 1, 1, 0) == 0x0Eu,
                  "input: yesno N redraw/restore")) return 1;
        /* Default-No prompt highlights No; Space confirms No; y overrides. */
        render_clear(0x05);
        w.fg = 0x0A; w.bg = 0; w.cur_x = 0; w.cur_y = 0;
        text_window_clear(&w);
        if (check(text_yesno_begin(&w, 0, &yn) == 1 &&
                  yn.answer == 0 &&
                  tw_test_px(&w, 0, 1, 1, 0) == 0x00u &&
                  tw_test_px(&w, 4, 1, 1, 0) == 0x0Eu &&
                  text_yesno_step(&w, &yn, KEY_SPACE) == 1 &&
                  yn.returned == 0,
                  "input: yesno default-no space")) return 1;
        render_clear(0x05);
        w.fg = 0x0F; w.bg = 0; w.cur_x = 0; w.cur_y = 0;
        text_window_clear(&w);
        if (check(text_yesno_begin(&w, 0, &yn) == 1 &&
                  text_yesno_step(&w, &yn, 'y') == 1 &&
                  yn.returned == 1,
                  "input: yesno y override")) return 1;
        render_clear(0x05);
        w.fg = 0x0F; w.bg = 0; w.cur_x = 0; w.cur_y = 0;
        text_window_clear(&w);
        if (check(text_yesno_begin(&w, 1, &yn) == 1 &&
                  text_yesno_step(&w, &yn, KEY_RIGHT) == 0 &&
                  yn.active && yn.answer == 0 &&
                  text_yesno_step(&w, &yn, KEY_ENTER) == 1 &&
                  yn.returned == 0,
                  "input: yesno right+enter")) return 1;
        render_clear(0x05);
        w.fg = 0x0F; w.bg = 0; w.cur_x = 0; w.cur_y = 0;
        text_window_clear(&w);
        if (check(text_yesno_begin(&w, 0, &yn) == 1 &&
                  text_yesno_step(&w, &yn, KEY_LEFT) == 0 &&
                  yn.active && yn.answer == 1 &&
                  text_yesno_step(&w, &yn, KEY_ENTER) == 1 &&
                  yn.returned == 1,
                  "input: yesno left+enter")) return 1;
        {
            BiKeySrc ks;
            int out = -1;
            render_clear(0x05);
            w.fg = 0x0F; w.bg = 0; w.cur_x = 0; w.cur_y = 0;
            text_window_clear(&w);
            ks.keys[0] = 'N'; ks.keys[1] = 0;
            ks.n = 1; ks.i = 0;
            if (check(text_yesno_run(&w, 1, bi_key_src, &ks, &out) == 1 &&
                      out == 0,
                      "input: yesno run key source")) return 1;
        }
    }

    /* --- Loop bridge synthetic F9 menu stream: FC rows + F9 menu6
     * (yoff2/width25/rows2/colour0E), Down/Down/Up wrap, pause/no-input,
     * bar updates in g_fb, Enter selects index1 -> target 0x1D "ONE". --- */
    memset(menu_img, 0, sizeof menu_img);
    memcpy(menu_img + BLD_BASE, MENU_STREAM, sizeof MENU_STREAM);
    render_clear(0x00);
    loop_unstage_bld();
    if (check(loop_stage_bld(menu_img, BLD_BASE + sizeof MENU_STREAM,
                             100000) == 1,
              "input: synthetic menu stage")) return 1;
    loop_bld_set_interactive(1);
    if (check(loop_bld_interactive() == 1, "input: interactive on"))
        return 1;
    /* Queue API guards. */
    loop_bld_input_clear();
    if (check(loop_bld_input_pending() == 0u &&
              loop_bld_input_push(KEY_UP) == 1 &&
              loop_bld_input_pending() == 1u &&
              loop_bld_input_keys(NULL, 3) == 0u,
              "input: queue push guard")) return 1;
    loop_bld_input_clear();
    guard = 0;
    while (loop_bld_active() &&
           loop_bld_pause_kind() == LOOP_BLD_PAUSE_NONE &&
           guard++ < 20)
        phase_bld();
    {
        const BldState *ps = loop_bld_state();
        const TextWindow *bw = loop_bld_window();
        if (check(loop_bld_awaiting_input() &&
                  loop_bld_pause_kind() == LOOP_BLD_PAUSE_MENU &&
                  loop_bld_status() == BLD_YIELD_INPUT &&
                  ps != NULL && ps->ip == 16u && ps->yield_op == 0xF9u &&
                  ps->yield_input_arg == 6u && ps->input_pending == 1u &&
                  loop_bld_last_menu_id() == 6 &&
                  loop_bld_current_selection() == 0 &&
                  loop_bld_last_menu_returned() == -1 &&
                  bw != NULL && bw->left_x == 14 && bw->top_y == 1 &&
                  bw->width == 25 && bw->height == 23 &&
                  tw_test_px(bw, 0, 2, 0, 0) == 0x01u &&
                  tw_test_px(bw, 0, 2, 1, 0) == 0x0Eu &&
                  tw_test_px(bw, 24, 2, 1, 0) == 0x0Eu &&
                  tw_test_px(bw, 0, 3, 0, 0) == 0x0Fu &&
                  tw_test_px(bw, 0, 3, 1, 0) == 0x00u &&
                  !bld_trace_has(ps, "F9"),
                  "input: synthetic F9 pause")) return 1;
        loop_bld_menu_selection(); /* alias exercised */
        /* No key: paused call must not consume callback/advance. */
        phase_bld();
        if (check(loop_bld_awaiting_input() &&
                  loop_bld_current_selection() == 0 &&
                  ps->ip == 16u && ps->input_pending == 1u &&
                  !bld_trace_has(loop_bld_state(), "F9"),
                  "input: synthetic F9 no-key pause")) return 1;
        if (check(loop_bld_input_push(KEY_DOWN) == 1 &&
                  (phase_bld(), 1) &&
                  loop_bld_awaiting_input() &&
                  loop_bld_current_selection() == 1 &&
                  loop_bld_last_menu_returned() == -1 &&
                  loop_bld_input_pending() == 0u &&
                  tw_test_px(bw, 0, 2, 0, 0) == 0x0Fu &&
                  tw_test_px(bw, 0, 2, 1, 0) == 0x00u &&
                  tw_test_px(bw, 0, 3, 0, 0) == 0x01u &&
                  tw_test_px(bw, 0, 3, 1, 0) == 0x0Eu &&
                  !bld_trace_has(loop_bld_state(), "F9"),
                  "input: synthetic F9 down")) return 1;
        if (check(loop_bld_input_push(KEY_DOWN) == 1 &&
                  (phase_bld(), 1) &&
                  loop_bld_current_selection() == 0 &&
                  tw_test_px(bw, 0, 2, 0, 0) == 0x01u &&
                  tw_test_px(bw, 0, 3, 0, 0) == 0x0Fu &&
                  tw_test_px(bw, 0, 3, 1, 0) == 0x00u,
                  "input: synthetic F9 down wrap")) return 1;
        if (check(loop_bld_input_push(KEY_UP) == 1 &&
                  (phase_bld(), 1) &&
                  loop_bld_current_selection() == 1 &&
                  tw_test_px(bw, 0, 2, 0, 0) == 0x0Fu &&
                  tw_test_px(bw, 0, 3, 0, 0) == 0x01u,
                  "input: synthetic F9 up wrap")) return 1;
        if (check(loop_bld_input_push(KEY_ENTER) == 1 &&
                  (phase_bld(), 1) &&
                  !loop_bld_awaiting_input() &&
                  loop_bld_pause_kind() == LOOP_BLD_PAUSE_NONE &&
                  loop_bld_last_menu_returned() == 1 &&
                  loop_bld_current_selection() == 1 &&
                  loop_bld_status() == BLD_YIELD_TEXT &&
                  loop_bld_state()->ip == 30u,
                  "input: synthetic F9 confirm resume")) return 1;
    }
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    {
        const BldState *ps = loop_bld_state();
        if (check(!loop_bld_active() &&
                  loop_bld_status() == BLD_HALT_FF && ps != NULL &&
                  bld_trace_has(ps, "OP 0010 F9 menu=06 idx=1 ->001D") &&
                  bld_text_has(ps, "ONE") && !bld_text_has(ps, "ZERO") &&
                  bld_trace_has(ps, "OP 0022 FF") &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_MENU_OPEN) == 1u &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_MENU_KEY) >= 4u &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_MENU_MOVE) >= 3u &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_MENU_CONFIRM) == 1u,
                  "input: synthetic F9 terminal/trace")) return 1;
        if (check(loop_bld_menu_state() != NULL &&
                  loop_bld_menu_state()->returned == 1u &&
                  loop_bld_menu_state()->rec.colour == 0x0Eu,
                  "input: menu state audit")) return 1;
    }
    /* Legacy (interactive off) default index 0 -> target 0x16 "ZERO". */
    render_clear(0x00);
    loop_unstage_bld();
    if (check(loop_stage_bld(menu_img, BLD_BASE + sizeof MENU_STREAM,
                             100000) == 1 &&
              !loop_bld_interactive(),
              "input: legacy menu restage")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    {
        const BldState *ps = loop_bld_state();
        if (check(!loop_bld_active() &&
                  loop_bld_status() == BLD_HALT_FF && ps != NULL &&
                  bld_trace_has(ps, "OP 0010 F9 menu=06 idx=0 ->0016") &&
                  bld_text_has(ps, "ZERO") && !bld_text_has(ps, "ONE") &&
                  loop_bld_last_menu_id() == -1 &&
                  loop_bld_current_selection() == -1 &&
                  loop_bld_pause_kind() == LOOP_BLD_PAUSE_NONE,
                  "input: legacy default menu 0")) return 1;
    }
    loop_unstage_bld();

    /* --- Loop bridge synthetic F6 Yes/No keys + prompt. --- */
    memset(f6_img, 0, sizeof f6_img);
    memcpy(f6_img + BLD_BASE, F6_STREAM, sizeof F6_STREAM);
    {
        static const struct {
            int key;
            int expect;
            const char *want;
            const char *avoid;
        } F6CASES[6] = {
            { 'Y', 1, "Y", "N" },
            { 'y', 1, "Y", "N" },
            { 'N', 0, "N", "Y" },
            { 'n', 0, "N", "Y" },
            { KEY_SPACE, 1, "Y", "N" },
            { KEY_ENTER, 1, "Y", "N" }
        };
        int c;
        for (c = 0; c < 6; c++) {
            render_clear(0x00);
            loop_unstage_bld();
            if (check(loop_stage_bld(f6_img, BLD_BASE + sizeof F6_STREAM,
                                     100000) == 1,
                      "input: F6 stage")) return 1;
            loop_bld_set_interactive(1);
            guard = 0;
            while (loop_bld_active() &&
                   loop_bld_pause_kind() == LOOP_BLD_PAUSE_NONE &&
                   guard++ < 20)
                phase_bld();
            {
                const BldState *ps = loop_bld_state();
                const TextWindow *bw = loop_bld_window();
                const TextYesNoState *ys = loop_bld_yesno_state();
                if (check(loop_bld_awaiting_input() &&
                          loop_bld_pause_kind() == LOOP_BLD_PAUSE_YESNO &&
                          loop_bld_status() == BLD_YIELD_INPUT &&
                          ps != NULL && ps->ip == 7u &&
                          ps->yield_op == 0xF6u &&
                          ps->yield_input_arg == 1u &&
                          ps->input_pending == 1u &&
                          loop_bld_last_yesno_default() == 1 &&
                          loop_bld_last_yesno_answer() == -1 &&
                          ys != NULL && ys->active && ys->answer == 1 &&
                          bw != NULL &&
                          tw_test_px(bw, 0, 1, 1, 0) == 0x0Eu &&
                          tw_test_px(bw, 4, 1, 1, 0) == 0x00u &&
                          !bld_trace_has(ps, "F6"),
                          "input: F6 pause/prompt")) return 1;
                phase_bld(); /* no key remains paused */
                if (check(loop_bld_awaiting_input() &&
                          ps->ip == 7u && ps->input_pending == 1u &&
                          !bld_trace_has(loop_bld_state(), "F6"),
                          "input: F6 no-key pause")) return 1;
                if (check(loop_bld_input_push(F6CASES[c].key) == 1 &&
                          (phase_bld(), 1) &&
                          !loop_bld_awaiting_input() &&
                          loop_bld_last_yesno_answer() ==
                              F6CASES[c].expect &&
                          loop_bld_status() == BLD_YIELD_TEXT,
                          "input: F6 confirm resume")) return 1;
            }
            guard = 0;
            while (loop_bld_active() && guard++ < 100)
                phase_bld();
            {
                const BldState *ps = loop_bld_state();
                if (check(!loop_bld_active() &&
                          loop_bld_status() == BLD_HALT_FF && ps != NULL &&
                          bld_trace_has(ps, "OP 0007 F6 answer=") &&
                          bld_trace_has(ps, F6CASES[c].expect ?
                              "->000E taken=1" : "->000E taken=0") &&
                          bld_text_has(ps, F6CASES[c].want) &&
                          !bld_text_has(ps, F6CASES[c].avoid) &&
                          loop_bld_input_event_count(
                              LOOP_BLD_INPUT_EVENT_YESNO_OPEN) == 1u &&
                          loop_bld_input_event_count(
                              LOOP_BLD_INPUT_EVENT_YESNO_KEY) == 1u &&
                          loop_bld_input_event_count(
                              LOOP_BLD_INPUT_EVENT_YESNO_CONFIRM) == 1u,
                          "input: F6 terminal/trace")) return 1;
            }
        }
        /* Right selects No then Enter confirms -> No path; two YESNO keys. */
        render_clear(0x00);
        loop_unstage_bld();
        if (check(loop_stage_bld(f6_img, BLD_BASE + sizeof F6_STREAM,
                                 100000) == 1,
                  "input: F6 nav stage")) return 1;
        loop_bld_set_interactive(1);
        guard = 0;
        while (loop_bld_active() &&
               loop_bld_pause_kind() == LOOP_BLD_PAUSE_NONE &&
               guard++ < 20)
            phase_bld();
        {
            const int keys[2] = { KEY_RIGHT, KEY_ENTER };
            if (check(loop_bld_input_keys(keys, 2) == 2u &&
                      loop_bld_input_pending() == 2u,
                      "input: F6 keys batch")) return 1;
        }
        phase_bld();
        if (check(!loop_bld_awaiting_input() &&
                  loop_bld_last_yesno_answer() == 0 &&
                  loop_bld_status() == BLD_YIELD_TEXT &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_YESNO_KEY) == 2u &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_YESNO_CONFIRM) == 1u,
                  "input: F6 right+enter batch")) return 1;
        guard = 0;
        while (loop_bld_active() && guard++ < 100)
            phase_bld();
        if (check(!loop_bld_active() &&
                  loop_bld_status() == BLD_HALT_FF &&
                  bld_text_has(loop_bld_state(), "N") &&
                  !bld_text_has(loop_bld_state(), "Y"),
                  "input: F6 right+enter result")) return 1;
    }

    /* --- Loop bridge F2/FB waits (audit WAIT events; FB consumes a key if
     * present, else headless auto-ack; never hangs). --- */
    memset(wait_img, 0, sizeof wait_img);
    memcpy(wait_img + BLD_BASE, WAIT_STREAM, sizeof WAIT_STREAM);
    render_clear(0x00);
    loop_unstage_bld();
    if (check(loop_stage_bld(wait_img, BLD_BASE + sizeof WAIT_STREAM,
                             100000) == 1,
              "input: wait stage")) return 1;
    loop_bld_set_interactive(1);
    phase_bld(); /* FE/FD/FC Wait -> TEXT yield */
    phase_bld(); /* F2 -> WAIT_DELAY + TEXT yield */
    if (check(loop_bld_status() == BLD_YIELD_TEXT &&
              loop_bld_state()->yield_op == 0xF2u &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_DELAY) == 1u &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_KEY) == 0u &&
              loop_bld_pause_kind() == LOOP_BLD_PAUSE_NONE,
              "input: F2 wait delay")) return 1;
    if (check(loop_bld_input_push(KEY_SPACE) == 1 &&
              loop_bld_input_pending() == 1u,
              "input: FB key queue")) return 1;
    phase_bld(); /* FB -> WAIT_KEY yield, consumes queued key */
    if (check(loop_bld_status() == BLD_YIELD_TEXT &&
              loop_bld_state()->yield_op == 0xFBu &&
              loop_bld_input_pending() == 0u &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_KEY) == 1u &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_KEY_CONSUMED) == 1u &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_KEY_AUTO) == 0u,
              "input: FB consumes key")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    if (check(!loop_bld_active() &&
              loop_bld_status() == BLD_HALT_FF &&
              bld_text_has(loop_bld_state(), "Done"),
              "input: wait terminal")) return 1;
    /* FB without queued key: phase pauses in WAIT_KEY for one call, then
     * the next no-key call auto-acks and completes (bounded, no hang). */
    render_clear(0x00);
    loop_unstage_bld();
    if (check(loop_stage_bld(wait_img, BLD_BASE + sizeof WAIT_STREAM,
                             100000) == 1 &&
              (loop_bld_set_interactive(1), 1),
              "input: wait auto stage")) return 1;
    phase_bld(); /* FE/FD/FC Wait */
    phase_bld(); /* F2 */
    phase_bld(); /* FB -> WAIT_KEY pause */
    if (check(loop_bld_awaiting_input() &&
              loop_bld_pause_kind() == LOOP_BLD_PAUSE_WAIT_KEY &&
              loop_bld_status() == BLD_YIELD_TEXT &&
              loop_bld_state()->yield_op == 0xFBu &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_KEY) == 1u &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_KEY_AUTO) == 0u,
              "input: FB pause no-key")) return 1;
    phase_bld(); /* next phase with empty queue auto-acks and resumes */
    if (check(!loop_bld_awaiting_input() &&
              loop_bld_pause_kind() == LOOP_BLD_PAUSE_NONE &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_KEY_CONSUMED) == 0u &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_KEY_AUTO) == 1u,
              "input: FB auto-ack next phase")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    if (check(!loop_bld_active() &&
              loop_bld_status() == BLD_HALT_FF && guard < 100 &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_DELAY) == 1u,
              "input: FB auto-ack no hang")) return 1;
    /* FB paused with empty queue then key supplied: consumed on next call. */
    render_clear(0x00);
    loop_unstage_bld();
    if (check(loop_stage_bld(wait_img, BLD_BASE + sizeof WAIT_STREAM,
                             100000) == 1,
              "input: wait late-key stage")) return 1;
    loop_bld_set_interactive(1);
    phase_bld(); /* FC Wait */
    phase_bld(); /* F2 */
    phase_bld(); /* FB -> WAIT_KEY pause */
    if (check(loop_bld_pause_kind() == LOOP_BLD_PAUSE_WAIT_KEY &&
              loop_bld_input_pending() == 0u &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_KEY_AUTO) == 0u,
              "input: FB wait before late key")) return 1;
    if (check(loop_bld_input_push(KEY_ENTER) == 1 &&
              (phase_bld(), 1) &&
              !loop_bld_awaiting_input() &&
              loop_bld_input_pending() == 0u &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_KEY_CONSUMED) == 1u &&
              loop_bld_input_event_count(
                  LOOP_BLD_INPUT_EVENT_WAIT_KEY_AUTO) == 0u,
              "input: FB late key consumed")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    if (check(!loop_bld_active() &&
              loop_bld_status() == BLD_HALT_FF &&
              bld_text_has(loop_bld_state(), "Done"),
              "input: FB late key terminal")) return 1;
    loop_unstage_bld();

    /* --- BARRACKS interactive: opening id6 text + menu 0x13 bar row0,
     * Down moves bar to row1, Enter selects index1 target 0x94 ("Catch some
     * Z's" path) and completes; legacy FNV pins unchanged after. --- */
    n = bld_load("BARRACKS");
    if (n == 0) {
        selftest_skip("BLD interactive BARRACKS menu test",
                      "original/bld/BARRACKS.BLD");
        return 0;
    }
    memcpy(bld_in_file, bld_filebuf, n);
    staged = bld_load_raw(bld_in_stage, sizeof bld_in_stage,
                          bld_in_file, n);
    if (check(staged != 0, "input: BARRACKS stage loader")) return 1;
    render_clear(0x00);
    loop_unstage_bld();
    if (check(loop_stage_bld(bld_in_stage, staged, 100000) == 1,
              "input: BARRACKS stage")) return 1;
    loop_bld_set_interactive(1);
    guard = 0;
    while (loop_bld_active() &&
           loop_bld_pause_kind() == LOOP_BLD_PAUSE_NONE &&
           guard++ < 50)
        phase_bld();
    {
        const BldState *ps = loop_bld_state();
        const TextWindow *bw = loop_bld_window();
        if (check(loop_bld_awaiting_input() &&
                  loop_bld_pause_kind() == LOOP_BLD_PAUSE_MENU &&
                  loop_bld_status() == BLD_YIELD_INPUT &&
                  ps != NULL && ps->ip == 0x8Cu &&
                  ps->yield_op == 0xF9u && ps->yield_input_arg == 0x13u &&
                  ps->input_pending == 1u &&
                  loop_bld_last_menu_id() == 0x13 &&
                  loop_bld_current_selection() == 0 &&
                  loop_bld_last_menu_returned() == -1 &&
                  bw != NULL && bw->left_x == 14 && bw->top_y == 1 &&
                  bw->width == 25 && bw->height == 23 &&
                  bw->fg == 0x0Fu && bw->bg == 0x00u &&
                  tw_test_px(bw, 0, 0, 0, 0) == 0x0Fu &&
                  tw_test_px(bw, 0, 0, 1, 0) == 0x00u &&
                  tw_test_px(bw, 24, 6, 1, 0) == 0x0Eu &&
                  tw_test_px(bw, 24, 7, 1, 0) == 0x00u &&
                  loop_bld_event_count(BLD_EV_WINDOW) == 1u &&
                  loop_bld_event_count(BLD_EV_CLEAR) == 1u &&
                  loop_bld_event_count(BLD_EV_FRAME) == 1u &&
                  loop_bld_event_count(BLD_EV_TEXT) == 1u &&
                  loop_bld_event_count(BLD_EV_HALT) == 0u &&
                  !bld_trace_has(ps, "F9") &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_MENU_OPEN) == 1u,
                  "input: BARRACKS F9 pause/bar row0")) return 1;
        /* No key: remain paused, bar static, callback/trace untouched. */
        phase_bld();
        if (check(loop_bld_awaiting_input() &&
                  ps->ip == 0x8Cu && ps->input_pending == 1u &&
                  loop_bld_current_selection() == 0 &&
                  tw_test_px(bw, 24, 6, 1, 0) == 0x0Eu &&
                  tw_test_px(bw, 24, 7, 1, 0) == 0x00u &&
                  !bld_trace_has(loop_bld_state(), "F9"),
                  "input: BARRACKS no-key pause")) return 1;
        if (check(loop_bld_input_push(KEY_DOWN) == 1 &&
                  (phase_bld(), 1) &&
                  loop_bld_awaiting_input() &&
                  loop_bld_current_selection() == 1 &&
                  loop_bld_last_menu_returned() == -1 &&
                  loop_bld_input_pending() == 0u &&
                  tw_test_px(bw, 24, 6, 1, 0) == 0x00u &&
                  tw_test_px(bw, 24, 7, 1, 0) == 0x0Eu &&
                  ps->ip == 0x8Cu &&
                  !bld_trace_has(loop_bld_state(), "F9"),
                  "input: BARRACKS Down bar row1")) return 1;
        if (check(loop_bld_input_push(KEY_ENTER) == 1 &&
                  (phase_bld(), 1) &&
                  !loop_bld_awaiting_input() &&
                  loop_bld_last_menu_returned() == 1 &&
                  loop_bld_current_selection() == 1 &&
                  loop_bld_status() == BLD_YIELD_TEXT &&
                  bld_trace_has(loop_bld_state(),
                                "OP 008C F9 menu=13 idx=1 ->0094"),
                  "input: BARRACKS Enter target 0094")) return 1;
    }
    guard = 0;
    while (loop_bld_active() && guard++ < 200)
        phase_bld();
    {
        const BldState *ps = loop_bld_state();
        if (check(!loop_bld_active() &&
                  loop_bld_status() == BLD_HALT_FF && ps != NULL &&
                  bld_trace_has(ps, "OP 008C F9 menu=13 idx=1 ->0094") &&
                  bld_trace_has(ps, "OP 0132 FB") &&
                  bld_text_has(ps, "You don't really feel like sleeping") &&
                  loop_bld_last_menu_returned() == 1 &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_MENU_OPEN) == 1u &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_MENU_MOVE) == 1u &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_MENU_CONFIRM) == 1u &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_WAIT_DELAY) == 1u &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_WAIT_KEY) == 1u &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_WAIT_KEY_AUTO) == 1u,
                  "input: BARRACKS completes path 0094")) return 1;
        if (check(loop_bld_event_count(BLD_EV_WINDOW) == 1u &&
                  loop_bld_event_count(BLD_EV_CLEAR) == 2u &&
                  loop_bld_event_count(BLD_EV_FRAME) == 1u &&
                  loop_bld_event_count(BLD_EV_TEXT) == 2u &&
                  loop_bld_event_count(BLD_EV_WAIT) == 2u &&
                  loop_bld_event_count(BLD_EV_HALT) == 1u,
                  "input: BARRACKS event counts")) return 1;
    }
    /* Legacy default BARRACKS pins still exactly unchanged. */
    render_clear(0x00);
    loop_unstage_bld();
    if (check(loop_stage_bld(bld_in_stage, staged, 100000) == 1,
              "input: BARRACKS legacy restage")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 200)
        phase_bld();
    {
        const BldState *ps = loop_bld_state();
        if (check(!loop_bld_active() &&
                  loop_bld_status() == BLD_HALT_FF && ps != NULL &&
                  bld_fnv((const u8 *)ps->text, ps->text_len) ==
                      0x2889ccb5u &&
                  bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                      0xcd7c09dfu &&
                  bld_trace_has(ps, "OP 008C F9 menu=13 idx=0 ->0BA9") &&
                  loop_bld_last_menu_id() == -1 &&
                  loop_bld_current_selection() == -1 &&
                  loop_bld_pause_kind() == LOOP_BLD_PAUSE_NONE,
                  "input: BARRACKS legacy pins unchanged")) return 1;
    }
    loop_unstage_bld();
    loop_bld_set_interactive(0);
    loop_bld_input_clear();
    render_clear(0x00);
    return 0;
}

/* --- BLD runtime link selftests: shared RNG for E8 (207F:0BC0), the
 * 0800:522C new-game seed, and the verified F2/FB wait/key services
 * (1F3D:086A/0006/0800:2A2B and 1F3D:0259/002F). Default NULL link
 * behavior is pinned first so the 26 replay pins stay protected. --- */
typedef struct {
    const u8 *vals;
    size_t n, i;
    int calls;
} BldRngSeq;

static u8 bld_rng_seq(void *ctx)
{
    BldRngSeq *s = (BldRngSeq *)ctx;
    s->calls++;
    if (s->i < s->n)
        return s->vals[s->i++];
    return 0;
}

typedef struct {
    int keys[16];
    unsigned nkeys, ikey;
    int ready_mode;   /* 0 = ready while keys remain, 1 = always, 2 = never */
    int fill;         /* returned when the key list is exhausted (<0 = none) */
    int reads, pendings;
} BldKeySrc;

static int bld_key_ready_cb(void *ctx)
{
    BldKeySrc *k = (BldKeySrc *)ctx;
    if (k->ready_mode == 1)
        return 1;
    if (k->ready_mode == 2)
        return 0;
    return k->ikey < k->nkeys;
}

static int bld_key_read_cb(void *ctx)
{
    BldKeySrc *k = (BldKeySrc *)ctx;
    k->reads++;
    if (k->ikey < k->nkeys)
        return k->keys[k->ikey++];
    return k->fill;
}

static void bld_key_pending_cb(void *ctx)
{
    ((BldKeySrc *)ctx)->pendings++;
}

typedef struct {
    unsigned calls;
    unsigned frames[8];
    unsigned n;
} BldWaitLog;

static void bld_wait_cb(void *ctx, unsigned frames)
{
    BldWaitLog *w = (BldWaitLog *)ctx;
    w->calls++;
    if (w->n < 8)
        w->frames[w->n++] = frames;
}

static int selftest_bld_link(void)
{
    static u8 img[BLD_BASE + 16u];
    static u8 limg[BLD_BASE + 16u];
    static const u8 E8_MASK1[5] = { 0xE8u, 0x01u, 0x04u, 0x00u, 0xFFu };
    static const u8 E8_MASK4[5] = { 0xE8u, 0x04u, 0x04u, 0x00u, 0xFFu };
    static const u8 WAIT_FF[2] = { 0xF2u, 0xFFu };
    static const u8 KEY_FF[2] = { 0xFBu, 0xFFu };
    static const u8 RNG_ONE[1] = { 0x01u };
    BldLink lk;
    BldWaitLog wl;
    BldRngSeq rs;
    BldKeySrc ks;
    BldStatus s;
    u8 seed[3];
    int guard;

    memset(img, 0, sizeof img);

    /* Legacy default (no link): private roller advances exactly one draw. */
    memcpy(img + BLD_BASE, E8_MASK1, sizeof E8_MASK1);
    bld_state_reset(&bld_st);
    if (check(bld_run(img, BLD_BASE + sizeof E8_MASK1, &bld_st, 1000) ==
                  BLD_HALT_FF,
              "link: legacy E8 halt")) return 1;
    if (check(bld_st.rng[0] == 0x02 && bld_st.rng[1] == 0x06 &&
                  bld_st.rng[2] == 0x04,
              "link: legacy E8 private rng")) return 1;
    if (check(bld_trace_has(&bld_st,
                  "OP 0000 E8 mask=01 draw=04 ->0004 taken=0"),
              "link: legacy E8 trace")) return 1;

    /* Linked RNG: draw 01 with mask 01 takes a branch the private draw
     * (04 & 01 == 0) would not, and BldState.rng stays untouched. */
    memset(&lk, 0, sizeof lk);
    rs.vals = RNG_ONE; rs.n = 1; rs.i = 0; rs.calls = 0;
    lk.rng_next = bld_rng_seq;
    lk.rng_ctx = &rs;
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof E8_MASK1, &bld_st, 1000) ==
                  BLD_HALT_FF,
              "link: E8 linked halt")) return 1;
    if (check(rs.calls == 1 && lk.rng_draws == 1u,
              "link: E8 linked draw count")) return 1;
    if (check(bld_st.rng[0] == 0x04 && bld_st.rng[1] == 0x03 &&
                  bld_st.rng[2] == 0x02,
              "link: E8 linked private rng untouched")) return 1;
    if (check(bld_trace_has(&bld_st,
                  "OP 0000 E8 mask=01 draw=01 ->0004 taken=1"),
              "link: E8 linked trace")) return 1;

    /* Link present but no rng_next: falls back to the private roller. */
    memset(&lk, 0, sizeof lk);
    memcpy(img + BLD_BASE, E8_MASK4, sizeof E8_MASK4);
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof E8_MASK4, &bld_st, 1000) ==
                  BLD_HALT_FF &&
              bld_st.rng[0] == 0x02 && bld_st.rng[1] == 0x06 &&
              bld_st.rng[2] == 0x04 &&
              bld_trace_has(&bld_st,
                  "OP 0000 E8 mask=04 draw=04 ->0004 taken=1"),
              "link: E8 no-callback fallback")) return 1;

    /* New-game shared seed (0800:522C): bytes 25 13 90; first 207F:0BC0
     * draw is 0xB5 (independent ASM-step reference: carry=(25>>1)&1=0,
     * al=9, rcl 90->20, rcl 13->27, cmc/sbb al=0xE3, rcr 25->92,
     * return 92^27) and the state becomes 92 27 20. */
    seed[0] = seed[1] = seed[2] = 0;
    bld_rng_seed_new_game(seed);
    if (check(seed[0] == 0x25 && seed[1] == 0x13 && seed[2] == 0x90,
              "link: new-game seed bytes")) return 1;
    if (check(combat_rng_next(seed) == 0xB5 && seed[0] == 0x92 &&
                  seed[1] == 0x27 && seed[2] == 0x20,
              "link: new-game first draw")) return 1;
    bld_rng_seed_new_game(NULL); /* documented no-op guard */

    /* F2 legacy default: no wait, no key, same flush/yield text as before. */
    memcpy(img + BLD_BASE, WAIT_FF, sizeof WAIT_FF);
    bld_state_reset(&bld_st);
    if (check(bld_run(img, BLD_BASE + sizeof WAIT_FF, &bld_st, 1000) ==
                  BLD_HALT_FF &&
              bld_st.text_len == 2u && bld_st.text[0] == '\n' &&
              bld_st.text[1] == '\n' &&
              bld_st.rng[0] == 0x04 && bld_st.rng[1] == 0x03 &&
              bld_st.rng[2] == 0x02,
              "link: F2 legacy default")) return 1;

    /* F2 linked: 50 display retraces (1F3D:086A -> 0006(0x32)), counted even
     * without a host wait callback, delivered as one wait when installed. */
    memset(&lk, 0, sizeof lk);
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof WAIT_FF, &bld_st, 1000) ==
                  BLD_HALT_FF && lk.frames_waited == 50u,
              "link: F2 50 retraces counted")) return 1;
    memset(&lk, 0, sizeof lk);
    memset(&wl, 0, sizeof wl);
    lk.wait_frames = bld_wait_cb;
    lk.wait_ctx = &wl;
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof WAIT_FF, &bld_st, 1000) ==
                  BLD_HALT_FF && lk.frames_waited == 50u && wl.calls == 1u &&
              wl.n == 1u && wl.frames[0] == 50u,
              "link: F2 one 50-frame wait")) return 1;

    /* Resumable F2 counts once, not once per resume. */
    memset(&wl, 0, sizeof wl);
    lk.frames_waited = 0;
    bld_state_reset(&bld_res_st);
    bld_res_st.link = &lk;
    s = bld_run_yield(img, BLD_BASE + sizeof WAIT_FF, &bld_res_st, 1000);
    if (check(s == BLD_YIELD_TEXT && bld_res_st.yield_op == 0xF2u &&
                  lk.frames_waited == 50u,
              "link: F2 resumable first yield")) return 1;
    s = bld_resume(img, BLD_BASE + sizeof WAIT_FF, &bld_res_st, 1000);
    if (check(s == BLD_YIELD_TEXT && bld_res_st.yield_op == 0xFFu &&
                  bld_res_st.halt_pending == 1u && lk.frames_waited == 50u,
              "link: F2 resumable no double count")) return 1;
    s = bld_resume(img, BLD_BASE + sizeof WAIT_FF, &bld_res_st, 1000);
    if (check(s == BLD_HALT_FF && lk.frames_waited == 50u,
              "link: F2 resumable halt")) return 1;

    /* F2 drain (0800:2A2B): pending keys are read through FB until the
     * source clears; the scripted key buffer skips the drain entirely. */
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = 0x41; ks.keys[1] = 0x42; ks.keys[2] = 0x43;
    ks.nkeys = 3; ks.ready_mode = 0; ks.fill = -1;
    lk.key_ready = bld_key_ready_cb;
    lk.key_read = bld_key_read_cb;
    lk.key_pending = bld_key_pending_cb;
    lk.key_ctx = &ks;
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof WAIT_FF, &bld_st, 1000) ==
                  BLD_HALT_FF && lk.keys_drained == 3u && ks.reads == 3 &&
              lk.keys_read == 3u && lk.key_timeouts == 0u &&
              lk.last_key == 0x43,
              "link: F2 drains pending keys")) return 1;
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = 0x41; ks.nkeys = 1; ks.ready_mode = 0; ks.fill = -1;
    lk.key_ready = bld_key_ready_cb;
    lk.key_read = bld_key_read_cb;
    lk.key_ctx = &ks;
    lk.scripted = 1;   /* [3938] != 0: 2A2B returns before the loop */
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof WAIT_FF, &bld_st, 1000) ==
                  BLD_HALT_FF && lk.keys_drained == 0u && ks.reads == 0 &&
              lk.frames_waited == 50u,
              "link: F2 scripted skips drain")) return 1;
    /* A host that never clears "ready" is capped, not spun forever. */
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.ready_mode = 1; ks.fill = 0;
    lk.key_ready = bld_key_ready_cb;
    lk.key_read = bld_key_read_cb;
    lk.key_ctx = &ks;
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof WAIT_FF, &bld_st, 100000) ==
                  BLD_HALT_FF && lk.drain_overflows == 1u &&
              lk.keys_drained == 4096u,
              "link: F2 drain cap")) return 1;

    /* FB interactive path: one key, no retrace; no key = timeout, no hang. */
    memcpy(img + BLD_BASE, KEY_FF, sizeof KEY_FF);
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = 0x41; ks.nkeys = 1; ks.ready_mode = 2; ks.fill = -1;
    lk.key_ready = bld_key_ready_cb;
    lk.key_read = bld_key_read_cb;
    lk.key_pending = bld_key_pending_cb;
    lk.key_ctx = &ks;
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &bld_st, 1000) ==
                  BLD_HALT_FF && lk.last_key == 0x41 && ks.reads == 1 &&
              lk.keys_read == 1u && lk.frames_waited == 0u &&
              lk.key_timeouts == 0u && ks.pendings == 0,
              "link: FB interactive key")) return 1;
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.ready_mode = 2; ks.fill = -1;
    lk.key_ready = bld_key_ready_cb;
    lk.key_read = bld_key_read_cb;
    lk.key_ctx = &ks;
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &bld_st, 1000) ==
                  BLD_HALT_FF && lk.last_key == -1 && lk.key_timeouts == 1u &&
              lk.frames_waited == 0u,
              "link: FB timeout no hang")) return 1;

    /* FB scripted buffer path ([3938] != 0): 0x48 is an 0x1E-retrace delay
     * marker (never returned), then one retrace per returned key; 0x50 sets
     * [0152]; a pending real key is discarded with [0152] set. */
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = 0x48; ks.keys[1] = 0x48; ks.keys[2] = 0x42;
    ks.nkeys = 3; ks.ready_mode = 2; ks.fill = -1;
    lk.key_ready = bld_key_ready_cb;
    lk.key_buffer_read = bld_key_read_cb;
    lk.key_pending = bld_key_pending_cb;
    lk.key_ctx = &ks;
    lk.scripted = 1;
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &bld_st, 1000) ==
                  BLD_HALT_FF && lk.last_key == 0x42 &&
              lk.frames_waited == 0x1Eu + 0x1Eu + 1u && ks.reads == 3 &&
              lk.buffer_keys_read == 3u && lk.keys_read == 0u &&
              ks.pendings == 0,
              "link: FB 0x48 marker loop")) return 1;
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = 0x50; ks.nkeys = 1; ks.ready_mode = 2; ks.fill = -1;
    lk.key_ready = bld_key_ready_cb;
    lk.key_buffer_read = bld_key_read_cb;
    lk.key_pending = bld_key_pending_cb;
    lk.key_ctx = &ks;
    lk.scripted = 1;
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &bld_st, 1000) ==
                  BLD_HALT_FF && lk.last_key == 0x50 &&
              lk.frames_waited == 1u && lk.buffer_keys_read == 1u &&
              ks.pendings == 1,
              "link: FB 0x50 sets exit flag")) return 1;
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = 0x41; ks.keys[1] = 0x99; ks.nkeys = 2;
    ks.ready_mode = 1; ks.fill = -1;
    lk.key_ready = bld_key_ready_cb;
    lk.key_read = bld_key_read_cb;
    lk.key_buffer_read = bld_key_read_cb;
    lk.key_pending = bld_key_pending_cb;
    lk.key_ctx = &ks;
    lk.scripted = 1;
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &bld_st, 1000) ==
                  BLD_HALT_FF && lk.last_key == 0x41 && ks.reads == 2 &&
              lk.buffer_keys_read == 1u && lk.keys_read == 1u &&
              ks.pendings == 1 && lk.frames_waited == 1u,
              "link: FB discards pending key")) return 1;
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = 0x50; ks.keys[1] = 0x77; ks.nkeys = 2;
    ks.ready_mode = 1; ks.fill = -1;
    lk.key_ready = bld_key_ready_cb;
    lk.key_read = bld_key_read_cb;
    lk.key_buffer_read = bld_key_read_cb;
    lk.key_pending = bld_key_pending_cb;
    lk.key_ctx = &ks;
    lk.scripted = 1;
    bld_state_reset(&bld_st);
    bld_st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &bld_st, 1000) ==
                  BLD_HALT_FF && lk.last_key == 0x50 && ks.reads == 2 &&
              ks.pendings == 2,
              "link: FB 0x50 + discard")) return 1;

    /* Loop bridge integration: opt-in link consumes the shared game RNG;
     * the default staged session leaves g.rng untouched. F2 wait ticks are
     * exposed through loop_bld_wait_ticks. */
    memset(limg, 0, sizeof limg);
    memcpy(limg + BLD_BASE, E8_MASK1, sizeof E8_MASK1);
    loop_unstage_bld();
    if (check(loop_stage_bld(limg, BLD_BASE + sizeof E8_MASK1, 100000) == 1,
              "link: loop stage E8")) return 1;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    if (check(loop_bld_link_game_rng(1) == 1, "link: loop link install"))
        return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    if (check(!loop_bld_active() &&
              loop_bld_status() == BLD_HALT_FF &&
              g.rng_s0 == 0x02 && g.rng_s1 == 0x06 && g.rng_s2 == 0x04 &&
              bld_trace_has(loop_bld_state(),
                            "OP 0000 E8 mask=01 draw=04 ->0004 taken=0"),
              "link: loop shared rng consumed")) return 1;
    loop_unstage_bld();
    if (check(loop_stage_bld(limg, BLD_BASE + sizeof E8_MASK1, 100000) == 1,
              "link: loop restage E8")) return 1;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    if (check(!loop_bld_active() && g.rng_s0 == 0x04 && g.rng_s1 == 0x03 &&
              g.rng_s2 == 0x02,
              "link: loop default rng untouched")) return 1;
    memset(limg, 0, sizeof limg);
    memcpy(limg + BLD_BASE, WAIT_FF, sizeof WAIT_FF);
    loop_unstage_bld();
    if (check(loop_stage_bld(limg, BLD_BASE + sizeof WAIT_FF, 100000) == 1 &&
              loop_bld_link_game_rng(1) == 1,
              "link: loop F2 stage/link")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    if (check(!loop_bld_active() && loop_bld_wait_ticks() == 50u,
              "link: loop wait ticks")) return 1;
    loop_unstage_bld();
    return 0;
}

/* --- BLD loop runtime integration (HARNESS F1): mutable BldState staging,
 * the 1543:0CDE number callback, nested synchronous F9/F6 callbacks inside
 * F5 dispatch, and a real WEAPON.BLD interactive replay. --- */
static u32 s_rt_num = 5u;

static u32 bld_rt_number(void *ctx)
{
    (void)ctx;
    return s_rt_num;
}

/* Load a shipped BLD into the decrypted stage buffer. Returns 1 on success
 * (0 when the file is absent or the loader rejects it). */
static int bld_rt_load(const char *name, u8 *stage, size_t cap, size_t *len)
{
    size_t n = bld_load(name);
    if (n == 0)
        return 0;
    *len = bld_load_raw(stage, cap, bld_filebuf, n);
    return *len != 0;
}

typedef struct {
    const int *keys;
    size_t n;
    size_t pos;
} BldRtKeys;

/* Drive the staged session to a terminal (or max_phases), pushing one key per
 * menu / Yes-No pause; FB wait-key yields are auto-acknowledged, exactly like
 * the WEAPON replay above. Returns 1 when the session reached a terminal. */
static int bld_rt_walk(BldRtKeys *ks, int max_phases)
{
    int guard = 0;
    while (loop_bld_active() && guard++ < max_phases) {
        LoopBldPauseKind pk = loop_bld_pause_kind();
        if ((pk == LOOP_BLD_PAUSE_MENU || pk == LOOP_BLD_PAUSE_YESNO) &&
            ks->pos < ks->n)
            loop_bld_input_push(ks->keys[ks->pos++]);
        phase_bld();
    }
    return !loop_bld_active();
}

/* Fresh interactive session with the slice-A dispatcher, the game-RNG link
 * and a fixed seed; text_y/units match the other runtime tests. */
static int bld_rt_stage(const u8 *stage, size_t len)
{
    g.w014A = 1;
    g.w4FBA = 2;
    g.w4FBC = 0;
    g.rng_s0 = 0x25; g.rng_s1 = 0x13; g.rng_s2 = 0x90;
    loop_unstage_bld();
    if (!loop_stage_bld(stage, len, 100000))
        return 0;
    loop_bld_set_interactive(1);
    loop_bld_set_dispatcher(bld_dispatch_state, NULL);
    if (!loop_bld_link_game_rng(1))
        return 0;
    loop_bld_state_mut()->text_y = 3u;
    bld_units_clear(loop_bld_state_mut());
    return 1;
}

/* Event-hook capture (group 25): records the delivered kind order, whether
 * the hook received its own ctx, and the first TEXT string. */
typedef struct {
    BldEventKind kinds[64];
    unsigned n;
    int ctx_ok;
    void *expect_ctx;
    u8 first_text[256];
    size_t first_text_len;
} BldRtHookLog;

static void bld_rt_hook(void *ctx, const BldEvent *ev)
{
    BldRtHookLog *log = (BldRtHookLog *)ctx;
    if (!log || !ev)
        return;
    if (ctx == log->expect_ctx)
        log->ctx_ok = 1;
    if (log->n < sizeof log->kinds / sizeof log->kinds[0])
        log->kinds[log->n++] = ev->kind;
    if (ev->kind == BLD_EV_TEXT && log->first_text_len == 0 && ev->str &&
        ev->str_len > 0) {
        size_t n = ev->str_len < sizeof log->first_text - 1u
                       ? ev->str_len : sizeof log->first_text - 1u;
        memcpy(log->first_text, ev->str, n);
        log->first_text[n] = 0;
        log->first_text_len = n;
    }
}

/* Loop-guard dispatch callback (group 25): optionally mutates a field that
 * the extended snapshot must capture, so a revisit with changed state is not
 * mistaken for a loop. Returns 0 (immediate). */
static int s_loop_mut;
static int bld_rt_loop_mut(void *ctx, u8 case_id, BldState *st)
{
    (void)ctx;
    (void)case_id;
    if (s_loop_mut && st)
        st->room.story[0][0] = (u8)(st->room.story[0][0] + 1u);
    return 0;
}

/* Post-FF return recording (group 25): a nonzero AX must be recorded but
 * ignored (the original outer 0FDC:0008 discards it). */
static int bld_rt_post_ff_ax(void *ctx, u8 case_id, BldState *st)
{
    (void)ctx;
    (void)st;
    return case_id == 0x0Eu ? 7 : 0;
}

/* Force a changed stack pattern before a run so a snapshot byte left
 * uninitialized would make the two runs differ (determinism regression). */
static void stack_poison(u8 v)
{
    volatile u8 buf[512];
    size_t i;
    for (i = 0; i < sizeof buf; i++)
        buf[i] = v;
}

/* Compare the bridge's 13 event counters against a pinned tuple; prints the
 * observed tuple on mismatch. */
static int bld_rt_event_mismatch(const unsigned *want)
{
    unsigned got[BLD_EV_KIND_COUNT];
    unsigned i;
    int bad = 0;
    for (i = 0; i < (unsigned)BLD_EV_KIND_COUNT; i++) {
        got[i] = loop_bld_event_count((BldEventKind)i);
        if (got[i] != want[i])
            bad = 1;
    }
    if (bad) {
        fprintf(stderr, "runtime events:");
        for (i = 0; i < (unsigned)BLD_EV_KIND_COUNT; i++)
            fprintf(stderr, " %u", got[i]);
        fprintf(stderr, "\n");
    }
    return bad;
}

static int selftest_bld_loop_runtime(void)
{
    static u8 simg[BLD_BASE + 64u];
    static u8 wstage[32768];
    static const u8 RUNTIME_STREAM[] = {
        0xFEu, 0x06u, 0xFDu,
        0xF5u, 0x0Du,             /* case 0x0D: unit picker, menu 0x17 */
        0xFCu, 'X', 0x00u,         /* text yield: inspect staged state */
        0xF5u, 0x07u,             /* case 0x07: stock buy, menu 7 + number */
        0xF5u, 0x20u,             /* case 0x20: armour repair, Yes/No */
        0xF5u, 0x19u,             /* case 0x19: training_complete = 1 */
        0xF2u,                    /* wait delay: 50 retraces through link */
        0xFFu
    };
    static const u8 FRAME_STREAM[] = { 0xF5u, 0x2Du, 0xFFu };
    static const u8 KEYBUF_STREAM[] = { 0xFBu, 0xFFu };
    static const int RUNTIME_KEYS[] = {
        KEY_DOWN, KEY_DOWN, KEY_ENTER,  /* menu 0x17 -> row 2 (slot 5) */
        KEY_DOWN, KEY_ENTER,           /* menu 7 -> row 1 */
        'n'                            /* Yes/No -> No */
    };
    BldState *mut;
    const BldState *ps;
    int guard;

    /* --- loop_bld_state_mut + loop_bld_set_number_cb staging --- */
    loop_unstage_bld();
    if (check(loop_bld_state_mut() == NULL, "runtime: mut unstaged")) return 1;
    if (check(loop_bld_set_number_cb(bld_rt_number, NULL) == 0,
              "runtime: number cb unstaged")) return 1;
    if (check(loop_bld_set_event_hook(bld_rt_hook, NULL) == 0,
              "runtime: event hook unstaged")) return 1;
    memset(simg, 0, sizeof simg);
    memcpy(simg + BLD_BASE, RUNTIME_STREAM, sizeof RUNTIME_STREAM);
    if (check(loop_stage_bld(simg, BLD_BASE + sizeof RUNTIME_STREAM,
                             100000) == 1,
              "runtime: synthetic stage")) return 1;
    mut = loop_bld_state_mut();
    if (check(mut != NULL && loop_bld_state() == (const BldState *)mut &&
              mut->number_cb == NULL,
              "runtime: mut staged, fresh number cb")) return 1;
    if (check(loop_bld_set_number_cb(bld_rt_number, NULL) == 1 &&
              loop_bld_state()->number_cb == bld_rt_number &&
              loop_bld_state()->number_ctx == NULL,
              "runtime: number cb staged")) return 1;
    loop_bld_set_interactive(1);
    loop_bld_set_interactive(0);
    if (check(loop_bld_state()->number_cb == bld_rt_number,
              "runtime: interactive toggle keeps number cb")) return 1;

    /* --- Nested synchronous callbacks inside F5 dispatch --- */
    loop_bld_set_interactive(1);
    if (check(loop_bld_set_dispatcher(bld_dispatch_state, NULL) == 1 &&
              loop_bld_link_game_rng(1) == 1,
              "runtime: dispatcher + game rng")) return 1;
    g.rng_s0 = 0x25; g.rng_s1 = 0x13; g.rng_s2 = 0x90;
    mut = loop_bld_state_mut();
    mut->credits = 100u;
    mut->text_y = 3u;
    bld_units_clear(mut);
    mut->units[0 * BLD_UNIT_STRIDE] = 0u;
    mut->units[0 * BLD_UNIT_STRIDE + 0x0Du] = 1u;  /* armour type */
    mut->units[2 * BLD_UNIT_STRIDE] = 2u;
    mut->units[5 * BLD_UNIT_STRIDE] = 5u;
    mut->units[5 * BLD_UNIT_STRIDE + 0x0Du] = 1u;
    mut->units[5 * BLD_UNIT_STRIDE + 0x0Eu] = 0u;
    if (check(loop_bld_input_keys(RUNTIME_KEYS,
                sizeof RUNTIME_KEYS / sizeof RUNTIME_KEYS[0]) == 6u,
              "runtime: key staging")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 50 &&
           !(loop_bld_status() == BLD_YIELD_TEXT &&
             loop_bld_state()->yield_op == 0xFCu))
        phase_bld();
    if (check(guard < 50 && loop_bld_status() == BLD_YIELD_TEXT &&
              loop_bld_state()->yield_op == 0xFCu &&
              loop_bld_state()->state[0x0Eu] == 5u &&
              loop_bld_current_selection() == 2 &&
              loop_bld_last_menu_returned() == 2,
              "runtime: nested menu 0x17 selects slot 5")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 200)
        phase_bld();
    ps = loop_bld_state();
    if (check(!loop_bld_active() && loop_bld_status() == BLD_HALT_FF &&
              ps != NULL && ps->state[0x0Eu] == 2u &&
              ps->state[0x68u + 4u] == 5u && ps->state[0x68u + 5u] == 0u &&
              ps->credits == 95u &&
              ps->units[5 * BLD_UNIT_STRIDE + 0x0Eu] == 0u &&
              ps->units[5 * BLD_UNIT_STRIDE + 0x0Du] == 1u &&
              ps->training_complete == 1u &&
              loop_bld_post_ff_dispatches() == 1u &&
              loop_bld_wait_ticks() == 50u,
              "runtime: nested terminal state/post-FF")) return 1;
    if (check(loop_bld_last_menu_id() == 7 &&
              loop_bld_current_selection() == 1 &&
              loop_bld_last_menu_returned() == 1 &&
              loop_bld_menu_state() != NULL &&
              loop_bld_menu_state()->returned == 1u &&
              loop_bld_last_yesno_answer() == 0 &&
              loop_bld_yesno_state() != NULL &&
              loop_bld_yesno_state()->returned == 0,
              "runtime: nested menu/yesno audit")) return 1;
    if (check(loop_bld_input_event_count(LOOP_BLD_INPUT_EVENT_MENU_OPEN) == 2u &&
              loop_bld_input_event_count(LOOP_BLD_INPUT_EVENT_MENU_KEY) == 5u &&
              loop_bld_input_event_count(LOOP_BLD_INPUT_EVENT_MENU_MOVE) == 3u &&
              loop_bld_input_event_count(LOOP_BLD_INPUT_EVENT_MENU_CONFIRM) == 2u &&
              loop_bld_input_event_count(LOOP_BLD_INPUT_EVENT_YESNO_OPEN) == 1u &&
              loop_bld_input_event_count(LOOP_BLD_INPUT_EVENT_YESNO_KEY) == 1u &&
              loop_bld_input_event_count(LOOP_BLD_INPUT_EVENT_YESNO_CONFIRM) == 1u,
              "runtime: nested input events")) return 1;
    if (check(loop_bld_event_count(BLD_EV_DISPATCH) == 4u &&
              loop_bld_event_count(BLD_EV_HALT) == 1u &&
              loop_bld_event_count(BLD_EV_UI) == 1u,
              "runtime: nested dispatch/halt/UI counts")) return 1;
    if (check(loop_bld_event_count(BLD_EV_PRINT) == 26u &&
              loop_bld_event_count(BLD_EV_WINDOW_FG) == 3u &&
              loop_bld_event_count(BLD_EV_WAIT) == 1u &&
              loop_bld_event_count(BLD_EV_WINDOW) == 1u &&
              loop_bld_event_count(BLD_EV_TEXT) == 1u &&
              loop_bld_event_count(BLD_EV_CLEAR) == 2u &&
              loop_bld_event_count(BLD_EV_FRAME) == 0u,
              "runtime: nested render event counts")) return 1;

    /* --- Negative control: empty key queue returns defaults, no hang --- */
    loop_unstage_bld();
    if (check(loop_stage_bld(simg, BLD_BASE + sizeof RUNTIME_STREAM,
                             100000) == 1,
              "runtime: default stage")) return 1;
    loop_bld_set_interactive(1);
    loop_bld_set_dispatcher(bld_dispatch_state, NULL);
    if (check(loop_bld_set_number_cb(bld_rt_number, NULL) == 1,
              "runtime: default number cb")) return 1;
    mut = loop_bld_state_mut();
    mut->credits = 100u;
    mut->text_y = 3u;
    bld_units_clear(mut);
    mut->units[0 * BLD_UNIT_STRIDE] = 0u;
    mut->units[0 * BLD_UNIT_STRIDE + 0x0Du] = 1u;
    mut->units[2 * BLD_UNIT_STRIDE] = 2u;
    mut->units[5 * BLD_UNIT_STRIDE] = 5u;
    mut->units[5 * BLD_UNIT_STRIDE + 0x0Du] = 1u;
    guard = 0;
    while (loop_bld_active() && guard++ < 50 &&
           !(loop_bld_status() == BLD_YIELD_TEXT &&
             loop_bld_state()->yield_op == 0xFCu))
        phase_bld();
    if (check(guard < 50 && loop_bld_input_pending() == 0u &&
              loop_bld_state()->state[0x0Eu] == 0u &&
              loop_bld_state()->credits == 100u &&
              loop_bld_menu_state() != NULL &&
              loop_bld_menu_state()->have_returned == 0,
              "runtime: empty queue defaults")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 200)
        phase_bld();
    ps = loop_bld_state();
    if (check(!loop_bld_active() && loop_bld_status() == BLD_HALT_FF &&
              ps != NULL && ps->credits == 70u &&
              ps->units[0 * BLD_UNIT_STRIDE + 0x0Eu] == 25u &&
              loop_bld_last_yesno_answer() == 1 &&
              loop_bld_last_menu_returned() == -1,
              "runtime: empty queue yesno default Yes")) return 1;

    /* --- w4FBC mirror: case 0x2D writes 0 then 1; loop copies back --- */
    memset(simg, 0, sizeof simg);
    memcpy(simg + BLD_BASE, FRAME_STREAM, sizeof FRAME_STREAM);
    g.w4FBC = 0u;
    loop_unstage_bld();
    if (check(loop_stage_bld(simg, BLD_BASE + sizeof FRAME_STREAM,
                             100000) == 1,
              "runtime: w4FBC stage")) return 1;
    loop_bld_set_dispatcher(bld_dispatch_state, NULL);
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    if (check(!loop_bld_active() &&
              loop_bld_state()->w4fbc == 1u && g.w4FBC == 1u,
              "runtime: w4FBC mirrored back")) return 1;
    g.w4FBC = 0u;

    /* --- Scripted FB: link owns the buffer key, bridge must not pause --- */
    {
        static u8 kimg[BLD_BASE + 8u];
        BldLink klk;
        BldKeySrc kks;
        memset(kimg, 0, sizeof kimg);
        memcpy(kimg + BLD_BASE, KEYBUF_STREAM, sizeof KEYBUF_STREAM);
        loop_unstage_bld();
        if (check(loop_stage_bld(kimg, BLD_BASE + sizeof KEYBUF_STREAM,
                                 100000) == 1,
                  "runtime: scripted FB stage")) return 1;
        loop_bld_set_interactive(1);
        memset(&klk, 0, sizeof klk);
        memset(&kks, 0, sizeof kks);
        kks.keys[0] = 0x42; kks.nkeys = 1; kks.ready_mode = 2; kks.fill = -1;
        klk.key_buffer_read = bld_key_read_cb;
        klk.key_ctx = &kks;
        klk.scripted = 1;
        if (check(loop_bld_set_link(&klk) == 1,
                  "runtime: scripted FB link")) return 1;
        phase_bld();
        if (check(loop_bld_pause_kind() == LOOP_BLD_PAUSE_NONE &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_WAIT_KEY_AUTO) == 0u &&
                  loop_bld_input_event_count(
                      LOOP_BLD_INPUT_EVENT_WAIT_KEY_CONSUMED) == 0u &&
                  klk.buffer_keys_read == 1u && klk.frames_waited == 1u,
                  "runtime: scripted FB owned by link")) return 1;
    }

    /* --- Loop guard (HARNESS): exact snapshot + host-answer bypass --- */
    {
        static u8 limg[BLD_BASE + 9u];
        BldState lst;
        BldStatus s1, s2;
        u32 f1, f2;

        /* Deterministic self-loop: F9 menu 0 whose table word points back at
         * itself. Two runs under different stack residue must HALT_LOOP with
         * identical trace (regression: the old snapshot compared one
         * uninitialized byte). */
        memset(limg, 0, sizeof limg);
        limg[BLD_BASE + 0] = 0xF9u;
        limg[BLD_BASE + 1] = 0x00u;
        limg[BLD_BASE + 2] = 0x00u;
        limg[BLD_BASE + 3] = 0x00u;
        bld_state_reset(&lst);
        stack_poison(0xAAu);
        s1 = bld_run(limg, BLD_BASE + 4u, &lst, 1000);
        f1 = bld_fnv((const u8 *)lst.trace, lst.trace_len);
        bld_state_reset(&lst);
        stack_poison(0x55u);
        s2 = bld_run(limg, BLD_BASE + 4u, &lst, 1000);
        f2 = bld_fnv((const u8 *)lst.trace, lst.trace_len);
        if (check(s1 == BLD_HALT_LOOP && s2 == BLD_HALT_LOOP && f1 == f2 &&
                  bld_trace_has(&lst, "HALT LOOP at=0000 op=F9"),
                  "runtime: deterministic self-loop HALT")) return 1;

        /* F9 00 -> ip 4; F5 21 (host dispatcher); F8 -> 0. A stable
         * dispatcher HALTs on the revisit; a dispatcher that mutates
         * room.story each call must be seen by the extended snapshot, so the
         * walk continues to the step cap instead of a false HALT. */
        memset(limg, 0, sizeof limg);
        limg[BLD_BASE + 0] = 0xF9u;
        limg[BLD_BASE + 1] = 0x00u;
        limg[BLD_BASE + 2] = 0x04u;
        limg[BLD_BASE + 3] = 0x00u;
        limg[BLD_BASE + 4] = 0xF5u;
        limg[BLD_BASE + 5] = 0x21u;
        limg[BLD_BASE + 6] = 0xF8u;
        limg[BLD_BASE + 7] = 0x00u;
        limg[BLD_BASE + 8] = 0x00u;
        bld_state_reset(&lst);
        lst.dispatch_cb = bld_rt_loop_mut;
        s_loop_mut = 0;
        s1 = bld_run(limg, BLD_BASE + 9u, &lst, 1000);
        bld_state_reset(&lst);
        lst.dispatch_cb = bld_rt_loop_mut;
        s_loop_mut = 1;
        s2 = bld_run(limg, BLD_BASE + 9u, &lst, 1000);
        s_loop_mut = 0;
        if (check(s1 == BLD_HALT_LOOP && s2 == BLD_ERR_STEPS,
                  "runtime: room.story snapshot prevents false HALT"))
            return 1;

        /* Alternating host menu answers: F9 17 with two table entries both
         * pointing at ip 6 (F8 -> 0). Each visit answers a different row,
         * which the snapshot cannot see, so the host-answer bypass must keep
         * the walk going (a repeat proof false-HALTs on visit 2). */
        memset(limg, 0, sizeof limg);
        limg[BLD_BASE + 0] = 0xF9u;
        limg[BLD_BASE + 1] = 0x17u;
        limg[BLD_BASE + 2] = 0x06u;
        limg[BLD_BASE + 3] = 0x00u;
        limg[BLD_BASE + 4] = 0x06u;
        limg[BLD_BASE + 5] = 0x00u;
        limg[BLD_BASE + 6] = 0xF8u;
        limg[BLD_BASE + 7] = 0x00u;
        limg[BLD_BASE + 8] = 0x00u;
        loop_unstage_bld();
        if (check(loop_stage_bld(limg, BLD_BASE + 9u, 100000) == 1,
                  "runtime: menu loop stage")) return 1;
        loop_bld_set_interactive(1);
        {
            int answers = 0;
            int aguard = 0;
            while (aguard++ < 400 && answers < 10) {
                phase_bld();
                if (loop_bld_pause_kind() == LOOP_BLD_PAUSE_MENU) {
                    if (answers > 0)
                        loop_bld_input_push((answers & 1) ? KEY_DOWN
                                                         : KEY_UP);
                    loop_bld_input_push(KEY_ENTER);
                    answers++;
                }
            }
            phase_bld();   /* consume the last answer */
            if (check(answers == 10 &&
                      loop_bld_status() == BLD_YIELD_INPUT &&
                      loop_bld_pause_kind() == LOOP_BLD_PAUSE_MENU &&
                      loop_bld_input_event_count(
                          LOOP_BLD_INPUT_EVENT_MENU_CONFIRM) == 10u &&
                      loop_bld_current_selection() == 1,
                      "runtime: alternating menu answers no HALT")) return 1;
        }
        loop_unstage_bld();
    }

    /* --- Interactive lifetime: staging starts a fresh session OFF --- */
    loop_unstage_bld();
    loop_bld_set_interactive(1);
    if (check(loop_bld_interactive() == 1,
              "runtime: pre-stage interactive arm")) return 1;
    if (check(loop_stage_bld(simg, BLD_BASE + sizeof RUNTIME_STREAM,
                             100000) == 1,
              "runtime: lifetime stage")) return 1;
    if (check(loop_bld_interactive() == 0,
              "runtime: stage resets interactive")) return 1;
    loop_bld_set_interactive(1);
    if (check(loop_bld_interactive() == 1,
              "runtime: post-stage interactive")) return 1;
    loop_unstage_bld();
    if (check(loop_bld_interactive() == 0,
              "runtime: unstage clears interactive")) return 1;

    /* Event-hook lifetime: a fresh stage resets the hook. */
    {
        BldRtHookLog hlog2;
        BldEvent ev;
        memset(&hlog2, 0, sizeof hlog2);
        if (check(loop_stage_bld(simg, BLD_BASE + sizeof RUNTIME_STREAM,
                                 100000) == 1,
                  "runtime: hook lifetime stage")) return 1;
        if (check(loop_bld_set_event_hook(bld_rt_hook, &hlog2) == 1,
                  "runtime: hook lifetime install")) return 1;
        if (check(loop_stage_bld(simg, BLD_BASE + sizeof RUNTIME_STREAM,
                                 100000) == 1,
                  "runtime: hook lifetime restage")) return 1;
        memset(&ev, 0, sizeof ev);
        ev.kind = BLD_EV_SOUND;
        if (check(loop_bld_feed_event(&ev) == 1 && hlog2.n == 0,
                  "runtime: hook reset on stage")) return 1;
        loop_unstage_bld();
    }

    /* --- Post-FF outer 0x0E: AX recorded but ignored --- */
    {
        static u8 fimg[BLD_BASE + 1u];
        memset(fimg, 0, sizeof fimg);
        fimg[BLD_BASE] = 0xFFu;
        loop_unstage_bld();
        if (check(loop_stage_bld(fimg, BLD_BASE + 1u, 1000) == 1,
                  "runtime: post-FF stage")) return 1;
        if (check(loop_bld_set_dispatcher(bld_rt_post_ff_ax, NULL) == 1,
                  "runtime: post-FF dispatcher")) return 1;
        guard = 0;
        while (loop_bld_active() && guard++ < 100)
            phase_bld();
        if (check(!loop_bld_active() &&
                  loop_bld_status() == BLD_HALT_FF &&
                  loop_bld_post_ff_dispatches() == 1u &&
                  loop_bld_post_ff_result() == 7,
                  "runtime: post-FF result recorded")) return 1;
        loop_unstage_bld();
        if (check(loop_bld_post_ff_result() == 0,
                  "runtime: post-FF result reset")) return 1;
    }

    /* --- Length-bounded PRINT bridge: the exact event length is honored,
     * so a 0x00 control OPERAND inside the range is consumed (the old
     * NUL-terminated copy stopped before it). --- */
    {
        BldEvent ev;
        memset(simg, 0, sizeof simg);
        simg[BLD_BASE] = 0xFFu;
        loop_unstage_bld();
        if (check(loop_stage_bld(simg, BLD_BASE + 1u, 100000) == 1,
                  "runtime: bounded stage")) return 1;
        memset(&ev, 0, sizeof ev);
        ev.kind = BLD_EV_WINDOW;
        ev.arg0 = 0u;
        if (check(loop_bld_feed_event(&ev) == 1 &&
                  loop_bld_window() != NULL &&
                  loop_bld_window()->width == 40u,
                  "runtime: bounded window")) return 1;
        /* A NUL inside the exact range still terminates rendering. */
        ev.kind = BLD_EV_PRINT;
        ev.str = (const u8 *)"A\0B";
        ev.str_len = 3u;
        if (check(loop_bld_feed_event(&ev) == 1 &&
                  loop_bld_window()->cur_x == 1u &&
                  loop_bld_window()->cur_y == 0u,
                  "runtime: bounded NUL stops")) return 1;
        /* 0x06 with a 0x00 fg operand inside the length. */
        ev.kind = BLD_EV_CURSOR;
        ev.arg0 = 0u; ev.arg1 = 0u;
        (void)loop_bld_feed_event(&ev);
        ev.kind = BLD_EV_WINDOW_FG;
        ev.arg0 = 15u;
        (void)loop_bld_feed_event(&ev);
        ev.kind = BLD_EV_PRINT;
        ev.str = (const u8 *)"\x06\x00" "A\rB";
        ev.str_len = 5u;
        if (check(loop_bld_feed_event(&ev) == 1 &&
                  loop_bld_window()->fg == 0u &&
                  loop_bld_window()->cur_x == 1u &&
                  loop_bld_window()->cur_y == 1u,
                  "runtime: bounded 0x00 operand")) return 1;
        /* Truncated trailing control stops safely; a complete one consumes
         * its operand. */
        ev.kind = BLD_EV_CURSOR;
        ev.arg0 = 0u; ev.arg1 = 0u;
        (void)loop_bld_feed_event(&ev);
        ev.kind = BLD_EV_PRINT;
        ev.str = (const u8 *)"\x09";
        ev.str_len = 1u;
        (void)loop_bld_feed_event(&ev);
        if (check(loop_bld_window()->cur_x == 0u,
                  "runtime: bounded truncated control")) return 1;
        ev.str = (const u8 *)"\x09\x05";
        ev.str_len = 2u;
        (void)loop_bld_feed_event(&ev);
        if (check(loop_bld_window()->cur_x == 5u,
                  "runtime: bounded control operand")) return 1;
        if (check(loop_bld_event_count(BLD_EV_PRINT) == 4u &&
                  loop_bld_event_count(BLD_EV_WINDOW) == 1u &&
                  loop_bld_event_count(BLD_EV_CURSOR) == 2u &&
                  loop_bld_event_count(BLD_EV_WINDOW_FG) == 1u,
                  "runtime: bounded event counts")) return 1;
    }

    /* --- Menu 0x17 row sync: the staged runtime row count ([56B6]:0206)
     * drives wrap, and a confirm writes the shared selection word back. --- */
    {
        static const u8 M17_STREAM[] = { 0xF9u, 0x17u, 0xFFu };
        static const int DOWNS5[] = { KEY_DOWN, KEY_DOWN, KEY_DOWN,
                                      KEY_DOWN, KEY_DOWN };
        memset(simg, 0, sizeof simg);
        memcpy(simg + BLD_BASE, M17_STREAM, sizeof M17_STREAM);
        loop_unstage_bld();
        if (check(loop_stage_bld(simg, BLD_BASE + sizeof M17_STREAM,
                                 100000) == 1,
                  "runtime: menu17 stage")) return 1;
        loop_bld_set_interactive(1);
        if (check(loop_bld_state()->menu17_rows == 7u,
                  "runtime: menu17 static default")) return 1;
        loop_bld_state_mut()->menu17_rows = 3u;
        loop_bld_input_keys(DOWNS5, 5);
        phase_bld();   /* run to the F9 yield, enter the pause */
        phase_bld();   /* consume the five Down keys */
        if (check(loop_bld_pause_kind() == LOOP_BLD_PAUSE_MENU &&
                  loop_bld_current_selection() == 2 &&
                  loop_bld_menu_state() != NULL &&
                  loop_bld_menu_state()->move_count == 5u &&
                  loop_bld_menu_state()->rec.rows == 3u,
                  "runtime: menu17 staged rows wrap")) return 1;
        loop_bld_input_push(KEY_ENTER);
        phase_bld();
        if (check(!loop_bld_active() &&
                  loop_bld_last_menu_returned() == 2 &&
                  loop_bld_state()->menu_sel[0x17] == 2u,
                  "runtime: menu17 confirm writes shared selection"))
            return 1;
        /* Without a staged count the static 7-row record wraps as before. */
        loop_unstage_bld();
        if (check(loop_stage_bld(simg, BLD_BASE + sizeof M17_STREAM,
                                 100000) == 1,
                  "runtime: menu17 restage")) return 1;
        loop_bld_set_interactive(1);
        loop_bld_input_keys(DOWNS5, 5);
        phase_bld();
        phase_bld();
        if (check(loop_bld_current_selection() == 5 &&
                  loop_bld_menu_state() != NULL &&
                  loop_bld_menu_state()->rec.rows == 7u,
                  "runtime: menu17 static rows wrap")) return 1;
        loop_bld_input_push(KEY_ENTER);
        phase_bld();
        if (check(!loop_bld_active(), "runtime: menu17 static terminal"))
            return 1;
        /* Reverse sync: the staged shared selection word reaches the menu
         * record before 0B5E reads it (1CD3:0B46-0B5C writes +8). The
         * freshly restaged table holds the static selection 0. */
        loop_unstage_bld();
        if (check(loop_stage_bld(simg, BLD_BASE + sizeof M17_STREAM,
                                 100000) == 1,
                  "runtime: menu17 sync restage")) return 1;
        loop_bld_set_interactive(1);
        loop_bld_state_mut()->menu17_rows = 3u;
        loop_bld_state_mut()->menu_sel[0x17] = 2u;
        phase_bld();
        if (check(loop_bld_pause_kind() == LOOP_BLD_PAUSE_MENU &&
                  loop_bld_current_selection() == 2 &&
                  loop_bld_menu_state() != NULL &&
                  loop_bld_menu_state()->rec.rows == 3u,
                  "runtime: menu17 selection sync")) return 1;
        loop_bld_input_push(KEY_ENTER);
        phase_bld();
        if (check(!loop_bld_active(), "runtime: menu17 sync terminal"))
            return 1;
    }

    /* --- Real THEATER.BLD replay: F6 Yes/No answered No (the 'N' branch
     * leaves immediately; Yes enters the paid show). --- */
    {
        static const int THEATER_KEYS[] = { 'n' };
        BldRtKeys ks;
        size_t wlen = 0;
        if (!bld_rt_load("THEATER", wstage, sizeof wstage, &wlen)) {
            selftest_skip("BLD loop runtime THEATER replay",
                          "original/bld/THEATER.BLD");
        } else {
            if (check(bld_rt_stage(wstage, wlen), "runtime: THEATER stage"))
                return 1;
            loop_bld_state_mut()->credits = 100u;
            ks.keys = THEATER_KEYS; ks.n = 1u; ks.pos = 0u;
            if (check(bld_rt_walk(&ks, 200) &&
                      ks.pos == ks.n &&
                      loop_bld_status() == BLD_HALT_FF &&
                      loop_bld_last_yesno_answer() == 0, "runtime: THEATER walk"))
                return 1;
            ps = loop_bld_state();
            if (check(bld_fnv((const u8 *)ps->text, ps->text_len) ==
                          0xfa67682eu &&
                      bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                          0x1b5fc80bu,
                      "runtime: THEATER No text/trace pin")) return 1;
            {
                static const unsigned WANT[BLD_EV_KIND_COUNT] =
                    { 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0 };
                if (check(!bld_rt_event_mismatch(WANT),
                          "runtime: THEATER event counts")) return 1;
            }
        }
    }

    /* --- Real ENDMECH.BLD replay: F5 case 0x2D writes w4FBC 0 -> 1 and the
     * loop mirrors it back to GameState. --- */
    {
        BldRtKeys ks;
        size_t wlen = 0;
        if (!bld_rt_load("ENDMECH", wstage, sizeof wstage, &wlen)) {
            selftest_skip("BLD loop runtime ENDMECH replay",
                          "original/bld/ENDMECH.BLD");
        } else {
            if (check(bld_rt_stage(wstage, wlen), "runtime: ENDMECH stage"))
                return 1;
            loop_bld_state_mut()->credits = 100u;
            ks.keys = NULL; ks.n = 0u; ks.pos = 0u;
            if (check(bld_rt_walk(&ks, 300),
                      "runtime: ENDMECH walk")) return 1;
            ps = loop_bld_state();
            if (check(loop_bld_status() == BLD_HALT_FF &&
                      g.w4FBC == 1u && ps->w4fbc == 1u &&
                      bld_fnv((const u8 *)ps->text, ps->text_len) ==
                          0x4ddd81bdu &&
                      bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                          0xfec9cf7cu,
                      "runtime: ENDMECH w4FBC/text/trace pin")) return 1;
            {
                static const unsigned WANT[BLD_EV_KIND_COUNT] =
                    { 5, 2, 3, 2, 0, 10, 1, 1, 0, 0, 0, 0, 1 };
                if (check(!bld_rt_event_mismatch(WANT),
                          "runtime: ENDMECH event counts")) return 1;
            }
        }
    }

    /* --- Real ARMOR.BLD replay: browse, pick the flak vest, buy it (F6
     * Yes), then leave. The confirmed menu row reaches case 0x09 through the
     * shared selection word: credits 100 -> 50, D317 = 1. --- */
    {
        static const int ARMOR_KEYS[] = { KEY_ENTER, KEY_DOWN, KEY_ENTER,
                                          'y', KEY_ENTER, KEY_UP,
                                          KEY_ENTER };
        BldRtKeys ks;
        size_t wlen = 0;
        if (!bld_rt_load("ARMOR", wstage, sizeof wstage, &wlen)) {
            selftest_skip("BLD loop runtime ARMOR replay",
                          "original/bld/ARMOR.BLD");
        } else {
            if (check(bld_rt_stage(wstage, wlen), "runtime: ARMOR stage"))
                return 1;
            loop_bld_state_mut()->credits = 100u;
            ks.keys = ARMOR_KEYS; ks.n = 7u; ks.pos = 0u;
            if (check(bld_rt_walk(&ks, 400),
                      "runtime: ARMOR walk")) return 1;
            ps = loop_bld_state();
            if (check(loop_bld_status() == BLD_HALT_FF &&
                      ks.pos == ks.n &&
                      ps->credits == 50u && ps->state[0x0Bu] == 1u &&
                      loop_bld_last_yesno_answer() == 1 &&
                      bld_fnv((const u8 *)ps->text, ps->text_len) ==
                          0xc8e233e9u &&
                      bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                          0x73e68ea3u,
                      "runtime: ARMOR purchase text/trace pin")) return 1;
            {
                static const unsigned WANT[BLD_EV_KIND_COUNT] =
                    { 11, 2, 6, 2, 2, 2, 3, 1, 0, 4, 2, 0, 2 };
                if (check(!bld_rt_event_mismatch(WANT),
                          "runtime: ARMOR event counts")) return 1;
            }
        }
    }

    /* --- Real COMSTAR.BLD replay: inspect accounts, buy one stock through
     * case 0x07 (nested menu 0x07 + number callback 5), then leave.
     * credits 1000 -> 995, holdings[0] = 5. --- */
    {
        static const int COMSTAR_KEYS[] = { KEY_ENTER, KEY_ENTER, KEY_ENTER,
                                            KEY_DOWN, KEY_DOWN, KEY_ENTER };
        BldRtKeys ks;
        size_t wlen = 0;
        if (!bld_rt_load("COMSTAR", wstage, sizeof wstage, &wlen)) {
            selftest_skip("BLD loop runtime COMSTAR replay",
                          "original/bld/COMSTAR.BLD");
        } else {
            if (check(bld_rt_stage(wstage, wlen), "runtime: COMSTAR stage"))
                return 1;
            loop_bld_set_number_cb(bld_rt_number, NULL);
            loop_bld_state_mut()->credits = 1000u;
            ks.keys = COMSTAR_KEYS; ks.n = 6u; ks.pos = 0u;
            if (check(bld_rt_walk(&ks, 300),
                      "runtime: COMSTAR walk")) return 1;
            ps = loop_bld_state();
            if (check(loop_bld_status() == BLD_HALT_FF &&
                      ks.pos == ks.n &&
                      ps->credits == 995u && ps->state[0x68] == 5u &&
                      ps->state[0x69] == 0u &&
                      loop_bld_last_menu_returned() == 2 &&
                      bld_fnv((const u8 *)ps->text, ps->text_len) ==
                          0xf9085a7du &&
                      bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                          0x79082925u,
                      "runtime: COMSTAR walk text/trace pin")) return 1;
            {
                static const unsigned WANT[BLD_EV_KIND_COUNT] =
                    { 7, 1, 6, 1, 2, 4, 3, 1, 0, 14, 3, 5, 1 };
                if (check(!bld_rt_event_mismatch(WANT),
                          "runtime: COMSTAR event counts")) return 1;
            }
        }
    }

    /* --- Real FROB.BLD replay: browse, holodisk players, buy the 7000
     * C-bill holoviewer (F6 Yes): credits 10000 -> 3000, D30C[0x30] = 1. --- */
    {
        static const int FROB_KEYS[] = { KEY_ENTER, KEY_ENTER, 'y' };
        BldRtKeys ks;
        size_t wlen = 0;
        if (!bld_rt_load("FROB", wstage, sizeof wstage, &wlen)) {
            selftest_skip("BLD loop runtime FROB replay",
                          "original/bld/FROB.BLD");
        } else {
            if (check(bld_rt_stage(wstage, wlen), "runtime: FROB stage"))
                return 1;
            loop_bld_state_mut()->credits = 10000u;
            ks.keys = FROB_KEYS; ks.n = 3u; ks.pos = 0u;
            if (check(bld_rt_walk(&ks, 300),
                      "runtime: FROB walk")) return 1;
            ps = loop_bld_state();
            if (check(loop_bld_status() == BLD_HALT_FF &&
                      ks.pos == ks.n &&
                      ps->credits == 3000u && ps->state[0x30] == 1u &&
                      loop_bld_last_yesno_answer() == 1 &&
                      bld_fnv((const u8 *)ps->text, ps->text_len) ==
                          0x80f72c3au &&
                      bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                          0xae5e72c5u,
                      "runtime: FROB purchase text/trace pin")) return 1;
            {
                static const unsigned WANT[BLD_EV_KIND_COUNT] =
                    { 6, 1, 6, 1, 0, 6, 1, 1, 0, 0, 0, 0, 0 };
                if (check(!bld_rt_event_mismatch(WANT),
                          "runtime: FROB event counts")) return 1;
            }
        }
    }

    /* --- Real WEAPON.BLD interactive replay (Enter at both F9 menus) --- */
    {
        size_t n = bld_load("WEAPON");
        size_t wlen;
        unsigned fe, fc, fd, fa, pr, wf, wt, ui_n;
        if (n == 0) {
            selftest_skip("BLD loop runtime WEAPON replay",
                          "original/bld/WEAPON.BLD");
            loop_unstage_bld();
            return 0;
        }
        memset(wstage, 0, sizeof wstage);
        wlen = bld_load_raw(wstage, sizeof wstage, bld_filebuf, n);
        if (check(wlen != 0, "runtime: WEAPON loader")) return 1;
        g.w014A = 1;
        g.w4FBC = 0;
        loop_unstage_bld();
        if (check(loop_stage_bld(wstage, wlen, 100000) == 1,
                  "runtime: WEAPON stage")) return 1;
        loop_bld_set_interactive(1);
        loop_bld_set_dispatcher(bld_dispatch_state, NULL);
        g.rng_s0 = 0x25; g.rng_s1 = 0x13; g.rng_s2 = 0x90;
        if (check(loop_bld_link_game_rng(1) == 1,
                  "runtime: WEAPON link")) return 1;
        /* Event hook: same replay, capturing kind order and the first TEXT
         * string; the bridge counters must agree event for event. */
        {
            static const BldEventKind WKINDS[] = {
                BLD_EV_WINDOW, BLD_EV_CLEAR, BLD_EV_FRAME, BLD_EV_TEXT,
                BLD_EV_CLEAR, BLD_EV_TEXT, BLD_EV_TEXT, BLD_EV_CURSOR,
                BLD_EV_TEXT, BLD_EV_DISPATCH, BLD_EV_WINDOW_FG,
                BLD_EV_PRINT, BLD_EV_PRINT, BLD_EV_HALT
            };
            static const char WFIRST_TEXT[] =
                "A mountain of flesh, covered with tattoos and hair, grunts "
                "to you as you enter the dimly lit shop.  He is polishing a "
                "knife to a blinding shine, while keeping one eye on you."
                "\r\rWill you:\rBrowse\rTalk to others\rLeave";
            BldRtHookLog hlog;
            memset(&hlog, 0, sizeof hlog);
            hlog.expect_ctx = &hlog;
            if (check(loop_bld_set_event_hook(bld_rt_hook, &hlog) == 1,
                      "runtime: WEAPON hook install")) return 1;
            guard = 0;
            while (loop_bld_active() && guard++ < 1000) {
                LoopBldPauseKind pk = loop_bld_pause_kind();
                if (pk == LOOP_BLD_PAUSE_MENU)
                    loop_bld_input_push(KEY_ENTER);
                else if (pk == LOOP_BLD_PAUSE_YESNO)
                    loop_bld_input_push('Y');
                phase_bld();
            }
            if (check(hlog.ctx_ok &&
                      hlog.n == sizeof WKINDS / sizeof WKINDS[0] &&
                      memcmp(hlog.kinds, WKINDS, sizeof WKINDS) == 0,
                      "runtime: WEAPON hook order")) return 1;
            if (check(hlog.first_text_len == strlen(WFIRST_TEXT) &&
                      memcmp(hlog.first_text, WFIRST_TEXT,
                             hlog.first_text_len) == 0,
                      "runtime: WEAPON hook string")) return 1;
            {
                unsigned hk;
                int mismatch = 0;
                for (hk = 0; hk < (unsigned)BLD_EV_KIND_COUNT; hk++) {
                    unsigned got = 0, j;
                    for (j = 0; j < hlog.n; j++)
                        if ((unsigned)hlog.kinds[j] == hk)
                            got++;
                    if (got != loop_bld_event_count((BldEventKind)hk))
                        mismatch = 1;
                }
                if (check(!mismatch, "runtime: WEAPON hook counts"))
                    return 1;
            }
            /* NULL clears the hook and its ctx: a later synthetic event is
             * not delivered. */
            if (check(loop_bld_set_event_hook(NULL, NULL) == 1,
                      "runtime: WEAPON hook clear")) return 1;
            {
                BldEvent ev;
                unsigned before = hlog.n;
                memset(&ev, 0, sizeof ev);
                ev.kind = BLD_EV_SOUND;   /* not an asserted WEAPON count */
                if (check(loop_bld_feed_event(&ev) == 1 && hlog.n == before,
                          "runtime: hook cleared")) return 1;
            }
        }
        ps = loop_bld_state();
        fe = loop_bld_event_count(BLD_EV_WINDOW);
        fc = loop_bld_event_count(BLD_EV_TEXT);
        fd = loop_bld_event_count(BLD_EV_CLEAR);
        fa = loop_bld_event_count(BLD_EV_FRAME);
        pr = loop_bld_event_count(BLD_EV_PRINT);
        wf = loop_bld_event_count(BLD_EV_WINDOW_FG);
        wt = loop_bld_event_count(BLD_EV_WAIT);
        ui_n = loop_bld_event_count(BLD_EV_UI);
        if (check(guard < 1000 && !loop_bld_active() &&
                  loop_bld_status() == BLD_HALT_FF && ps != NULL,
                  "runtime: WEAPON terminal")) return 1;
        /* Observed pins (both F9 menus confirmed with Enter at selection 0):
         * FE=1 FD=2 FC=4 FA=1, PRINT=2/WINDOW_FG=1 from F5 case 0x0A,
         * DISPATCH=1 (only F5 0x0A), HALT=1, UI=0. The 0x0F menu target
         * 0x16D5 is the EXIT opcode, so the F2/FB at 0x16D3/0x16D4 are NOT
         * executed on this path: WAIT=0 and no retraces. */
        if (check(fe == 1u && fc == 4u && fd == 2u && fa == 1u,
                  "runtime: WEAPON event pins")) return 1;
        if (check(pr == 2u && wf == 1u && wt == 0u && ui_n == 0u &&
                  loop_bld_event_count(BLD_EV_DISPATCH) == 1u &&
                  loop_bld_event_count(BLD_EV_HALT) == 1u,
                  "runtime: WEAPON event counts")) return 1;
        if (check(bld_trace_has(ps, "OP 00E0 F9 menu=1E idx=0 ->00E8") &&
                  bld_trace_has(ps, "OP 026B F9 menu=0F idx=0 ->16D5") &&
                  loop_bld_last_menu_id() == 0x0F &&
                  loop_bld_current_selection() == 0 &&
                  loop_bld_last_menu_returned() == 0 &&
                  ps->state[0x0Eu] == 0u &&
                  loop_bld_post_ff_dispatches() == 1u &&
                  loop_bld_wait_ticks() == 0u,
                  "runtime: WEAPON interactive walk")) return 1;

        /* Legacy default walk keeps the original WEAPON pin. */
        loop_unstage_bld();
        if (check(loop_stage_bld(wstage, wlen, 100000) == 1,
                  "runtime: WEAPON restage")) return 1;
        guard = 0;
        while (loop_bld_active() && guard++ < 1000)
            phase_bld();
        ps = loop_bld_state();
        if (check(!loop_bld_active() && loop_bld_status() == BLD_HALT_FF &&
                  ps != NULL &&
                  bld_fnv((const u8 *)ps->text, ps->text_len) == 0x18ff79adu &&
                  bld_fnv((const u8 *)ps->trace, ps->trace_len) == 0xf860e723u,
                  "runtime: WEAPON legacy pin")) return 1;
    }
    loop_unstage_bld();
    loop_bld_input_clear();
    loop_bld_set_interactive(0);
    return 0;
}

/* --- Phase B BLD F5 hospital (1CD3:0004 case 0x18 + the 1431:000A heal
 * helper). The fee table DS:0x4F6E, the dice table DS:0x2601 and the
 * 0x25DE/0x25EE far-pointer text tables are verified EXE bytes. The 1D6
 * rejection loop draws through a staged BldLink sequence so every raw draw
 * (rejections included) is counted. --- */
static void hosp_unit(BldState *st, unsigned slot, u8 pilot, u8 maxh,
                      u8 cur, u8 medical)
{
    u8 *r = st->units + (size_t)slot * BLD_UNIT_STRIDE;
    r[0] = pilot;
    r[1] = maxh;
    r[0x0A] = medical;
    r[0x0F] = cur;
}

static void hosp_link(BldState *st, BldLink *lk, BldRngSeq *rs,
                      const u8 *vals, size_t n)
{
    memset(lk, 0, sizeof *lk);
    memset(rs, 0, sizeof *rs);
    rs->vals = vals;
    rs->n = n;
    lk->rng_next = bld_rng_seq;
    lk->rng_ctx = rs;
    st->link = lk;
}

static unsigned hosp_count(const TwEvLog *log, BldEventKind kind, u16 arg0)
{
    unsigned n = 0, i;
    for (i = 0; i < log->count; i++)
        if (log->ev[i].kind == kind && log->ev[i].arg0 == arg0)
            n++;
    return n;
}

static int selftest_bld_hospital(void)
{
    static const u16 prices[8] = { 0u, 50u, 100u, 150u, 200u, 400u, 600u, 750u };
    /* 1D6 rolls for the paid tiers: dice at 4*level + treat with treat 2 for
     * level <= 2 and 4 above (level 7 indexes past the 32-byte table). */
    static const u8 paid_dice[8] = { 0u, 2u, 2u, 1u, 2u, 2u, 2u, 0u };
    static const u8 twos[16] = { 2u, 2u, 2u, 2u, 2u, 2u, 2u, 2u,
                                 2u, 2u, 2u, 2u, 2u, 2u, 2u, 2u };
    static const u8 rej_then2[2] = { 7u, 2u };
    static const u8 three[1] = { 3u };
    BldState st;
    static TwEvLog log;
    BldLink lk;
    BldRngSeq rs;
    u8 rng0[3];
    unsigned i;
    int key;

    if (check(bld_dispatch_state(NULL, 0x18u, NULL) == 0,
              "bld hospital: null state")) return 1;

    /* Free (level 0), nobody wounded: window-7 reset + "Nobody is wounded."
     * + key drain + key wait (headless no-ops), no 1FDF, no D335 write. */
    bld_dispd2_begin(&st, &log);
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(log.count == 4 && log.ev[0].kind == BLD_EV_WINDOW &&
              log.ev[0].arg0 == 7u && log.ev[1].kind == BLD_EV_CLEAR &&
              log.ev[2].kind == BLD_EV_FRAME && log.ev[2].arg0 == 0u &&
              log.ev[3].kind == BLD_EV_PRINT &&
              log.ev[3].arg0 == BLD_PRINT_HOSP_NOBODY_91 &&
              strcmp(log.text[3], "Nobody is wounded.") == 0 &&
              st.state[0x29] == 0u, "bld hospital: free nobody")) return 1;

    /* Free heal: doctor skill max 5, treatment 1, dice 0x2601[21] = 0xA1
     * (mult 10, one 1D6). Raw draws 7 then 2: one rejection, 1D6 = 3,
     * total 30, C623 40 -> 70. */
    bld_dispd2_begin(&st, &log);
    hosp_unit(&st, 0, 3u, 8u, 40u, 5u);
    memcpy(rng0, st.rng, sizeof rng0);
    hosp_link(&st, &lk, &rs, rej_then2, sizeof rej_then2);
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(rs.calls == 2 && lk.rng_draws == 2u &&
              memcmp(rng0, st.rng, sizeof rng0) == 0 &&
              st.units[0x0F] == 70u && st.state[0x29] == 0x3Fu &&
              lk.frames_waited == 50u && lk.key_timeouts == 1u,
              "bld hospital: free heal state")) return 1;
    if (check(log.count == 16 &&
              log.ev[3].arg0 == BLD_PRINT_PILOT_NAME &&
              log.ev[3].arg1 == 3u &&
              log.ev[4].arg0 == BLD_PRINT_HOSP_USES_HIS &&
              log.ev[5].arg0 == BLD_PRINT_HOSP_LEVEL_TEXT &&
              log.ev[5].arg1 == 0x25EEu &&
              strcmp(log.text[5], "Hospital Surgery") == 0 &&
              log.ev[6].arg0 == BLD_PRINT_HOSP_SKILL_HIS &&
              log.ev[7].arg0 == BLD_PRINT_HOSP_TREAT_TEXT &&
              log.ev[7].arg1 == 0x25F2u &&
              strcmp(log.text[7], "MedKit") == 0 &&
              log.ev[8].arg0 == BLD_PRINT_HOSP_ASSIST &&
              log.ev[9].kind == BLD_EV_WINDOW_FG &&
              log.ev[9].arg0 == 0x0Au &&
              log.ev[10].arg0 == BLD_PRINT_NEWLINE &&
              log.ev[11].arg1 == 3u &&
              log.ev[12].arg0 == BLD_PRINT_HOSP_HEALING &&
              log.ev[13].kind == BLD_EV_WINDOW_FG &&
              log.ev[13].arg0 == 0x0Fu &&
              log.ev[14].arg0 == BLD_PRINT_PRESS_KEY &&
              strcmp(log.text[14], "\rPress a key.") == 0 &&
              log.ev[15].kind == BLD_EV_UI &&
              log.ev[15].arg0 == BLD_UI_0800_4CAC &&
              st.state[0x19] == 1u &&
              hosp_count(&log, BLD_EV_UI, BLD_UI_1631_1FDF) == 0,
              "bld hospital: free heal events")) return 1;

    /* Paid level 4: fee 200 (1000 -> 800), treatment 4, the doctor text uses
     * the paid level (4 -> "Field Surgery"), dice 0x2601[20] = 0xA1, 1D6 = 4
     * -> 40, C623 70 + 40 capped at 80. */
    bld_dispd2_begin(&st, &log);
    hosp_unit(&st, 0, 1u, 8u, 70u, 0u);
    st.state[0x1A] = 4u;
    st.credits = 1000u;
    hosp_link(&st, &lk, &rs, three, sizeof three);
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(st.credits == 800u && st.units[0x0F] == 80u &&
              st.state[0x29] == 0x3Fu && lk.rng_draws == 2u,
              "bld hospital: paid heal state")) return 1;
    if (check(log.count == 17 &&
              log.ev[3].arg0 == BLD_PRINT_HOSP_DOCTOR &&
              log.ev[5].arg1 == 0x25EAu &&
              strcmp(log.text[5], "Field Surgery") == 0 &&
              log.ev[7].arg1 == 0x25FEu &&
              strcmp(log.text[7], "Hospital Facilities") == 0 &&
              log.ev[16].kind == BLD_EV_UI &&
              log.ev[16].arg0 == BLD_UI_1631_1FDF,
              "bld hospital: paid heal events")) return 1;

    /* Fee tiers 1..7 (DS:0x4F6E): credits == fee succeeds (credits 0),
     * credits == fee-1 takes the failure path (+0x19 credits, no heal,
     * 1FDF), one tier above succeeds with the remainder. */
    for (i = 1u; i <= 7u; i++) {
        bld_dispd2_begin(&st, &log);
        hosp_unit(&st, 0, 1u, 8u, 10u, 0u);
        st.state[0x1A] = (u8)i;
        st.credits = prices[i];
        hosp_link(&st, &lk, &rs, twos, sizeof twos);
        (void)bld_dispatch_state(NULL, 0x18u, &st);
        if (check(st.credits == 0u && st.state[0x29] == 0x3Fu &&
                  lk.rng_draws == paid_dice[i],
                  "bld hospital: fee exact")) return 1;

        bld_dispd2_begin(&st, &log);
        hosp_unit(&st, 0, 1u, 8u, 10u, 0u);
        st.state[0x1A] = (u8)i;
        st.credits = (u32)prices[i] - 1u;
        (void)bld_dispatch_state(NULL, 0x18u, &st);
        if (check(st.credits == (u32)prices[i] - 1u + 0x19u &&
                  st.units[0x0F] == 10u && st.state[0x29] == 0u &&
                  log.count == 3 &&
                  log.ev[0].arg0 == BLD_PRINT_NEWLINE &&
                  log.ev[1].arg0 == BLD_PRINT_TRAIN_COMEBACK &&
                  log.ev[2].kind == BLD_EV_UI &&
                  log.ev[2].arg0 == BLD_UI_1631_1FDF,
                  "bld hospital: fee poor")) return 1;
    }
    bld_dispd2_begin(&st, &log);
    hosp_unit(&st, 0, 1u, 8u, 10u, 0u);
    st.state[0x1A] = 3u;
    st.credits = 151u;
    hosp_link(&st, &lk, &rs, twos, sizeof twos);
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(st.credits == 1u, "bld hospital: fee above")) return 1;

    /* Cooldown D335 != 0: window-7 reset + wounded message + 50-frame delay
     * + one key wait; D325/D335 untouched. */
    bld_dispd2_begin(&st, &log);
    hosp_unit(&st, 0, 1u, 8u, 10u, 0u);
    st.state[0x29] = 1u;
    st.state[0x19] = 0xAAu;
    key = 0x0D;
    memset(&lk, 0, sizeof lk);
    lk.scripted = 1;
    lk.key_buffer_read = d2_key_read;
    lk.key_ctx = &key;
    st.link = &lk;
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(st.state[0x29] == 1u && st.state[0x19] == 0xAAu &&
              lk.frames_waited == 51u && lk.buffer_keys_read == 1u &&
              log.count == 4 && log.ev[0].arg0 == 7u &&
              log.ev[3].arg0 == BLD_PRINT_HOSP_MORE_TIME &&
              strcmp(log.text[3],
                     "Your characters need more time to recover.") == 0,
              "bld hospital: cooldown wounded")) return 1;
    bld_dispd2_begin(&st, &log);
    st.state[0x29] = 1u;
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(log.count == 4 &&
              log.ev[3].arg0 == BLD_PRINT_HOSP_NOBODY_CF,
              "bld hospital: cooldown nobody")) return 1;

    /* Doctor scan: strictly greatest signed +0xA, first slot wins ties,
     * negative skill never wins. */
    bld_dispd2_begin(&st, &log);
    hosp_unit(&st, 0, 1u, 8u, 10u, 2u);
    hosp_unit(&st, 1, 5u, 8u, 10u, 5u);
    hosp_unit(&st, 2, 7u, 8u, 10u, 5u);
    hosp_unit(&st, 3, 9u, 8u, 10u, 0x80u);
    hosp_unit(&st, 4, 2u, 8u, 40u, 0u);
    hosp_link(&st, &lk, &rs, twos, sizeof twos);
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(log.ev[3].arg0 == BLD_PRINT_PILOT_NAME &&
              log.ev[3].arg1 == 5u,
              "bld hospital: doctor max tie")) return 1;
    bld_dispd2_begin(&st, &log);
    hosp_unit(&st, 0, 1u, 8u, 10u, 2u);
    hosp_unit(&st, 1, 5u, 8u, 10u, 0x80u);
    hosp_unit(&st, 2, 2u, 8u, 40u, 0u);
    hosp_link(&st, &lk, &rs, twos, sizeof twos);
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(log.ev[3].arg1 == 1u,
              "bld hospital: doctor negative")) return 1;

    /* Treatment text: free skill 2 + D450 -> 2 (0x25F6); skill 3 + D451 ->
     * forced 3 (0x25FA); skill 3 plain -> 1 (0x25F2); paid level 2 -> 2;
     * paid level 3 -> 4 (0x25FE). */
    {
        static const struct {
            u8 skill, train, mile, lvl;
            u16 slot;
        } t[5] = {
            { 2u, 1u, 0u, 0u, 0x25F6u },
            { 3u, 0u, 1u, 0u, 0x25FAu },
            { 3u, 0u, 0u, 0u, 0x25F2u },
            { 0u, 0u, 0u, 2u, 0x25F6u },
            { 0u, 0u, 0u, 3u, 0x25FEu }
        };
        for (i = 0; i < 5u; i++) {
            bld_dispd2_begin(&st, &log);
            hosp_unit(&st, 0, 1u, 8u, 10u, t[i].skill);
            hosp_unit(&st, 1, 3u, 8u, 40u, 0u);
            st.training_complete = t[i].train;
            st.milestone = t[i].mile;
            st.state[0x1A] = t[i].lvl;
            st.credits = 1000u;
            hosp_link(&st, &lk, &rs, twos, sizeof twos);
            (void)bld_dispatch_state(NULL, 0x18u, &st);
            if (check(hosp_count(&log, BLD_EV_PRINT,
                                 BLD_PRINT_HOSP_TREAT_TEXT) == 1 &&
                      log.ev[7].arg1 == t[i].slot,
                      "bld hospital: treatment text")) return 1;
        }
    }

    /* Heal loop skips empty and full slots (one message pair only). */
    bld_dispd2_begin(&st, &log);
    hosp_unit(&st, 1, 4u, 8u, 80u, 4u);   /* full: doctor, no heal */
    hosp_unit(&st, 2, 3u, 8u, 40u, 0u);   /* wounded */
    hosp_link(&st, &lk, &rs, twos, sizeof twos);
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(hosp_count(&log, BLD_EV_PRINT, BLD_PRINT_HOSP_HEALING) == 1 &&
              hosp_count(&log, BLD_EV_PRINT, BLD_PRINT_NEWLINE) == 1 &&
              st.units[1u * BLD_UNIT_STRIDE + 0x0Fu] == 80u &&
              st.units[2u * BLD_UNIT_STRIDE + 0x0Fu] != 40u,
              "bld hospital: heal skips")) return 1;

    /* No sink and no link: the heal still runs through the private roller. */
    bld_state_reset(&st);
    hosp_unit(&st, 0, 1u, 8u, 40u, 0u);
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(st.units[0x0F] >= 41u && st.units[0x0F] <= 46u &&
              st.state[0x29] == 0x3Fu,
              "bld hospital: no sink heal")) return 1;

    /* Failure path draws no RNG (private roller unchanged). */
    bld_dispd2_begin(&st, &log);
    st.state[0x1A] = 2u;
    st.credits = 50u;
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(st.credits == 75u &&
              memcmp(rng0, st.rng, sizeof rng0) == 0,
              "bld hospital: poor no rng")) return 1;

    /* 32-bit credit math: the successful subtract wraps exactly like
     * sub/sbb at 0xFFFFFFFF; the failure +0x19 add cannot carry with the
     * verified fees (max 750), so its adc never sets the high word (the u32
     * add is exact regardless) - witnessed 749 -> 774. */
    bld_dispd2_begin(&st, &log);
    hosp_unit(&st, 0, 1u, 8u, 10u, 0u);
    st.state[0x1A] = 1u;
    st.credits = 0xFFFFFFFFu;
    hosp_link(&st, &lk, &rs, twos, sizeof twos);
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(st.credits == 0xFFFFFFCDu,
              "bld hospital: 32-bit subtract wrap")) return 1;
    bld_dispd2_begin(&st, &log);
    st.state[0x1A] = 7u;
    st.credits = 749u;
    (void)bld_dispatch_state(NULL, 0x18u, &st);
    if (check(st.credits == 774u,
              "bld hospital: +25 credit quirk")) return 1;

    return 0;
}

/* --- Phase B BLD F5 heavy cases (0x01 enter building, 0x29 combat equip)
 * and the 0FDC:1B41 room restore helper. The mech templates, the
 * DS:0x2ED8 weapon-name table and the prompt strings are verified EXE
 * bytes (see the bld.c comments). --- */
typedef struct {
    int calls;
    int next;        /* row returned when alt == 0 */
    int alt;         /* nonzero: alternate row 0 / the cancel row */
    int cancel;      /* the cancel row (occupied count) */
} HeavyMenu;

static int heavy_menu(void *ctx, u8 menu_id)
{
    HeavyMenu *m = (HeavyMenu *)ctx;
    int row;
    (void)menu_id;
    row = m->alt ? ((m->calls & 1) ? m->cancel : 0) : m->next;
    m->calls++;
    return row;
}

static int heavy_yes(void *ctx) { (void)ctx; return 1; }
static int heavy_no(void *ctx) { (void)ctx; return 0; }

static int selftest_bld_heavy1(void)
{
    static const u8 rng_chain[5] = { 0u, 1u, 0u, 0u, 0u };
    static const u8 rng_ones[2] = { 1u, 0u };
    static const u8 rng_zeros[3] = { 0u, 0u, 0u };
    static const u8 rng_heal[2] = { 4u, 141u };
    BldState st;
    static TwEvLog log;
    BldLink lk;
    BldRngSeq rs;
    HeavyMenu hm;
    BldKeySrc ks;
    u8 rng0[3];
    unsigned i;

    if (check(bld_dispatch_state(NULL, 0x01u, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x29u, NULL) == 0,
              "bld heavy: null state")) return 1;
    bld_room_restore(NULL);   /* must not crash */

    /* --- Case 0x01 (1CD3:0027): template, state writes and loop. --- */
    bld_dispd2_begin(&st, &log);
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x01u, &st);
    if (check(bld_fnv(st.room.story[0], BLD_STORY_STRIDE) == 0x74bf06d6u &&
              st.room.story[0][0] == 'L' && st.d55e[0] == 0u &&
              st.units[0x0C] == 0u && st.room.story[0][0x79] == 0u &&
              st.cursor_y == 0xC04Fu && st.cursor_x == 0xC40u &&
              st.stream_01f6 == 0x0280u && st.stream_01f8 == 0x27E8u &&
              st.render_passes == 24u &&
              memcmp(rng0, st.rng, sizeof rng0) != 0,
              "bld heavy: 01 locust/state")) return 1;
    if (check(log.count == 7 &&
              log.ev[0].kind == BLD_EV_UI &&
              log.ev[0].arg0 == BLD_UI_0800_48B7 && log.ev[0].arg1 == 0u &&
              log.ev[1].arg0 == BLD_UI_0800_1732 &&
              log.ev[2].arg0 == BLD_UI_0800_1732 &&
              log.ev[3].arg0 == BLD_UI_0800_1732 &&
              log.ev[4].arg0 == BLD_UI_0800_1732 &&
              log.ev[5].arg0 == BLD_UI_0800_1732 &&
              log.ev[6].arg0 == BLD_UI_0FDC_0629 && log.ev[6].arg1 == 0u,
              "bld heavy: 01 events")) return 1;

    /* D30E selects the template: 0 LOCUST, 1 WASP, 2 CHAMELEON, >= 3 WASP
     * (the code only overrides the pointer for 0 and 2); d55e[0] is 0x92
     * for every nonzero D30E. FNV pins the full 0x7D bytes. */
    {
        static const struct {
            u8 d30e;
            u32 fnv;
            u8 first;
        } t[5] = {
            { 0u, 0x74bf06d6u, 'L' },
            { 1u, 0x1059981cu, 'W' },
            { 2u, 0x0f31c3b9u, 'C' },
            { 3u, 0x1059981cu, 'W' },
            { 0x80u, 0x1059981cu, 'W' }
        };
        for (i = 0; i < 5u; i++) {
            bld_dispd2_begin(&st, &log);
            st.state[0x02] = t[i].d30e;
            (void)bld_dispatch_state(NULL, 0x01u, &st);
            if (check(bld_fnv(st.room.story[0], BLD_STORY_STRIDE) == t[i].fnv &&
                      st.room.story[0][0] == t[i].first &&
                      st.d55e[0] == (t[i].d30e ? 0x92u : 0u),
                      "bld heavy: 01 template select")) return 1;
        }
    }

    /* [56A0]:3938 != 0 (BldLink.scripted) skips 0800:48B7: no draw, no UI. */
    bld_dispd2_begin(&st, &log);
    memset(&lk, 0, sizeof lk);
    lk.scripted = 1;
    st.link = &lk;
    (void)bld_dispatch_state(NULL, 0x01u, &st);
    if (check(lk.rng_draws == 0u && log.count == 6 &&
              hosp_count(&log, BLD_EV_UI, BLD_UI_0800_48B7) == 0,
              "bld heavy: 01 scripted gate")) return 1;

    /* [56AA]:3FF4 signed > 8 waits 1F3D:0006(3) on each of the 24 passes;
     * 8 or a negative word does not. */
    bld_dispd2_begin(&st, &log);
    memset(&lk, 0, sizeof lk);
    st.link = &lk;
    st.render_3ff4 = 9u;
    (void)bld_dispatch_state(NULL, 0x01u, &st);
    if (check(lk.frames_waited == 72u, "bld heavy: 01 frame wait")) return 1;
    bld_dispd2_begin(&st, &log);
    memset(&lk, 0, sizeof lk);
    st.link = &lk;
    st.render_3ff4 = 0xFFFFu;
    (void)bld_dispatch_state(NULL, 0x01u, &st);
    if (check(lk.frames_waited == 0u, "bld heavy: 01 frame wait signed"))
        return 1;

    /* 0FDC:0629 argument: cbw of state[0]. */
    bld_dispd2_begin(&st, &log);
    st.state[0] = 0x80u;
    (void)bld_dispatch_state(NULL, 0x01u, &st);
    if (check(log.count == 7 && log.ev[6].arg0 == BLD_UI_0FDC_0629 &&
              log.ev[6].arg1 == 0xFF80u, "bld heavy: 01 scene arg")) return 1;

    /* --- Case 0x29 branch B (D31A == 0): prompt, Yes/No, no RNG. --- */
    bld_dispd2_begin(&st, &log);
    st.units[0x0B] = 0x05u;                 /* C61F = Longbow */
    st.yesno_cb = heavy_yes;
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x29u, &st);
    if (check(st.units[0x0B] == 0x0Du &&
              memcmp(rng0, st.rng, sizeof rng0) == 0 &&
              log.count == 4 && log.ev[0].kind == BLD_EV_CLEAR &&
              log.ev[1].arg0 == BLD_PRINT_COMBAT_DROP_INTRO &&
              strcmp(log.text[1], "Do you want to drop your ") == 0 &&
              log.ev[2].arg0 == BLD_PRINT_WEAPON_NAME &&
              log.ev[2].arg1 == 5u && strcmp(log.text[2], "Longbow") == 0 &&
              log.ev[3].arg0 == BLD_PRINT_COMBAT_LASER_Q &&
              strcmp(log.text[3], " and take the Laser Rifle?") == 0,
              "bld heavy: 29 prompt yes")) return 1;
    bld_dispd2_begin(&st, &log);
    st.units[0x0B] = 0x05u;
    st.yesno_cb = heavy_no;
    (void)bld_dispatch_state(NULL, 0x29u, &st);
    if (check(st.units[0x0B] == 0x05u, "bld heavy: 29 prompt no")) return 1;
    bld_dispd2_begin(&st, &log);
    st.units[0x0B] = 0x05u;
    (void)bld_dispatch_state(NULL, 0x29u, &st);   /* NULL yesno = Yes */
    if (check(st.units[0x0B] == 0x0Du, "bld heavy: 29 prompt default"))
        return 1;

    /* Weapon name table index: 13 is LaserRifle; 33 and 0xFF are out of
     * the 33 verified entries (OPEN NULL payload, arg1 is the signed id). */
    bld_dispd2_begin(&st, &log);
    st.units[0x0B] = 0x0Du;
    st.yesno_cb = heavy_no;
    (void)bld_dispatch_state(NULL, 0x29u, &st);
    if (check(log.ev[2].arg1 == 13u &&
              strcmp(log.text[2], "LaserRifle") == 0,
              "bld heavy: 29 weapon 13")) return 1;
    bld_dispd2_begin(&st, &log);
    st.units[0x0B] = 33u;
    st.yesno_cb = heavy_no;
    (void)bld_dispatch_state(NULL, 0x29u, &st);
    if (check(log.ev[2].arg1 == 33u && log.ev[2].str_len == 0u,
              "bld heavy: 29 weapon oob")) return 1;
    bld_dispd2_begin(&st, &log);
    st.units[0x0B] = 0xFFu;
    st.yesno_cb = heavy_no;
    (void)bld_dispatch_state(NULL, 0x29u, &st);
    if (check(log.ev[2].arg1 == 0xFFFFu && log.ev[2].str_len == 0u,
              "bld heavy: 29 weapon negative")) return 1;

    /* --- Case 0x29 branch A (D31A != 0): D31A+1 0FDC:15E6 calls and D31A
     * raw draws. Two occupied slots + a cancel-row menu: one menu call per
     * 15E6 call, no state change. --- */
    bld_dispd2_begin(&st, &log);
    st.units[0] = 1u;                     /* slot 0 occupied */
    st.units[0x0B] = 0x05u;
    st.units[BLD_UNIT_STRIDE] = 2u;       /* slot 1 occupied */
    st.units[BLD_UNIT_STRIDE + 0x0B] = 0x07u;
    st.state[0x0E] = 3u;                  /* D31A */
    memset(&hm, 0, sizeof hm);
    hm.next = 2;                         /* cancel row = occupied count */
    st.menu_cb = heavy_menu;
    st.cb_ctx = &hm;
    hosp_link(&st, &lk, &rs, rng_chain, sizeof rng_chain);
    (void)bld_dispatch_state(NULL, 0x29u, &st);
    /* 3 branch-A draws + 2 heal draws (both occupied slots). */
    if (check(hm.calls == 4 && lk.rng_draws == 5u && st.units[0x0B] == 0x05u,
              "bld heavy: 29 branch A counts")) return 1;

    /* Same staging with D31A = 1 (2 calls, 22 events, within the log cap):
     * pin the first call's exact prompt sequence. */
    bld_dispd2_begin(&st, &log);
    st.units[0] = 1u;
    st.units[0x0B] = 0x05u;
    st.units[BLD_UNIT_STRIDE] = 2u;
    st.units[BLD_UNIT_STRIDE + 0x0B] = 0x07u;
    st.state[0x0E] = 1u;
    memset(&hm, 0, sizeof hm);
    hm.next = 2;
    st.menu_cb = heavy_menu;
    st.cb_ctx = &hm;
    hosp_link(&st, &lk, &rs, rng_chain, sizeof rng_chain);
    (void)bld_dispatch_state(NULL, 0x29u, &st);
    if (check(hm.calls == 2 && log.count == 22 &&
              log.ev[0].kind == BLD_EV_CLEAR &&
              log.ev[1].arg0 == BLD_PRINT_EQUIP_GIVE &&
              log.ev[2].arg0 == BLD_PRINT_WEAPON_NAME &&
              log.ev[2].arg1 == 5u &&
              log.ev[3].arg0 == BLD_PRINT_EQUIP_TO &&
              log.ev[4].arg0 == BLD_PRINT_PILOT_NAME && log.ev[4].arg1 == 1u &&
              log.ev[5].arg0 == BLD_PRINT_WEAPON_NAME &&
              log.ev[5].arg1 == 5u &&
              log.ev[6].arg0 == BLD_PRINT_NEWLINE &&
              log.ev[7].arg0 == BLD_PRINT_PILOT_NAME && log.ev[7].arg1 == 2u &&
              log.ev[8].arg0 == BLD_PRINT_WEAPON_NAME &&
              log.ev[8].arg1 == 7u &&
              log.ev[9].arg0 == BLD_PRINT_NEWLINE &&
              log.ev[10].arg0 == BLD_PRINT_EQUIP_DROP_IT,
              "bld heavy: 29 branch A events")) return 1;

    /* D31A = 0x80 is negative after cbw: no 15E6 call, no branch-A draw. */
    bld_dispd2_begin(&st, &log);
    st.state[0x0E] = 0x80u;
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x29u, &st);
    if (check(log.count == 0 && memcmp(rng0, st.rng, sizeof rng0) == 0,
              "bld heavy: 29 negative D31A")) return 1;

    /* 0 or 1 occupied slots take the direct C61F write: D31A = 1 with one
     * occupied slot leaves the second arg (draw 1 -> 0x0C). */
    bld_dispd2_begin(&st, &log);
    st.units[0] = 1u;
    st.state[0x0E] = 1u;
    hosp_link(&st, &lk, &rs, rng_ones, sizeof rng_ones);
    (void)bld_dispatch_state(NULL, 0x29u, &st);
    if (check(st.units[0x0B] == 0x0Cu && lk.rng_draws == 2u,
              "bld heavy: 29 direct write")) return 1;

    /* Interactive chain: row 0 swaps, the duplicate message prints with a
     * delay and a key wait. Scripted draws keep both carried args at 0x0D
     * (i=0 has no draw, i=1 draws 0), so both calls hit the duplicate path:
     * 4 menu calls (row 0 then cancel each), 2 duplicates, 2 keys. */
    bld_dispd2_begin(&st, &log);
    st.units[0] = 1u;
    st.units[0x0B] = 0x0Du;               /* same as the carried weapon */
    st.units[BLD_UNIT_STRIDE] = 2u;
    st.state[0x0E] = 1u;
    memset(&hm, 0, sizeof hm);
    hm.alt = 1;
    hm.cancel = 2;
    st.menu_cb = heavy_menu;
    st.cb_ctx = &hm;
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = 0x0Du;
    ks.keys[1] = 0x0Du;
    ks.nkeys = 2u;
    ks.fill = -1;
    hosp_link(&st, &lk, &rs, rng_zeros, sizeof rng_zeros);
    lk.key_read = bld_key_read_cb;
    lk.key_ctx = &ks;
    (void)bld_dispatch_state(NULL, 0x29u, &st);
    if (check(hm.calls == 4 && ks.reads == 2 &&
              hosp_count(&log, BLD_EV_PRINT, BLD_PRINT_EQUIP_ALREADY) == 2 &&
              hosp_count(&log, BLD_EV_WINDOW_FG, 0x0Fu) == 2 &&
              lk.frames_waited == 100u && st.units[0x0B] == 0x0Du &&
              log.ev[11].kind == BLD_EV_WINDOW_FG &&
              log.ev[12].arg0 == BLD_PRINT_EQUIP_ALREADY &&
              strcmp(log.text[12], "He already has that weapon.") == 0,
              "bld heavy: 29 duplicate chain")) return 1;

    /* --- Heal loop (always): one draw per occupied slot, signed compare,
     * downward 8-bit clamp. Caps: 2*6 = 12 (draw 4 even) and 2*7 = 14
     * (draw 141 odd): 20 -> 12, 5 stays, the empty slot is skipped. --- */
    bld_dispd2_begin(&st, &log);
    st.units[0] = 1u;
    st.units[1] = 2u;
    st.units[0x0F] = 20u;
    st.units[BLD_UNIT_STRIDE] = 2u;
    st.units[BLD_UNIT_STRIDE + 1] = 2u;
    st.units[BLD_UNIT_STRIDE + 0x0F] = 5u;
    st.units[2u * BLD_UNIT_STRIDE + 1] = 2u;   /* empty slot 2 */
    st.units[2u * BLD_UNIT_STRIDE + 0x0F] = 20u;
    st.units[0x0B] = 0x0Du;
    st.yesno_cb = heavy_no;
    hosp_link(&st, &lk, &rs, rng_heal, sizeof rng_heal);
    (void)bld_dispatch_state(NULL, 0x29u, &st);
    if (check(lk.rng_draws == 2u && st.units[0x0F] == 12u &&
              st.units[BLD_UNIT_STRIDE + 0x0F] == 5u &&
              st.units[2u * BLD_UNIT_STRIDE + 0x0F] == 20u,
              "bld heavy: 29 heal clamp")) return 1;

    /* Negative cap: (s8)0xFF * 6 = -6; hp -1 > -6 stores (u8)-6 = 0xFA. */
    bld_dispd2_begin(&st, &log);
    st.units[0] = 1u;
    st.units[1] = 0xFFu;
    st.units[0x0F] = 0xFFu;
    st.units[0x0B] = 0x0Du;
    st.yesno_cb = heavy_no;
    hosp_link(&st, &lk, &rs, rng_heal, sizeof rng_heal);   /* first draw 4 */
    (void)bld_dispatch_state(NULL, 0x29u, &st);
    if (check(lk.rng_draws == 1u && st.units[0x0F] == 0xFAu,
              "bld heavy: 29 heal negative cap")) return 1;

    /* --- 0FDC:1B41 room restore helper. --- */
    /* E48E != 0: story[0] = backup; saved +0x79/+0x7A are NOT restored; the
     * unit tail still runs (all +0xC = 8, slot byte 0 from 3FE9, slot 0
     * byte 0 untouched). */
    bld_dispd2_begin(&st, &log);
    for (i = 0; i < BLD_STORY_STRIDE; i++) {
        st.room.story_backup[i] = (u8)(0x40u + i);
        st.room.story[0][i] = (u8)(0x80u + i);
        st.room.story[1][i] = (u8)(0xC0u + i);
    }
    for (i = 0; i < BLD_ACTIVE_STORY; i++) {
        st.room.saved_primary[i] = (u8)(0xA0u + i);
        st.room.saved_secondary[i] = (u8)(0xB0u + i);
    }
    st.room.room_active = 1u;
    st.units[0] = 0x42u;
    for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
        st.units[i * BLD_UNIT_STRIDE + 0x0C] = 0u;
        st.room.unit_backup[i] = (u8)(0x10u + i);
        if (i)
            st.units[i * BLD_UNIT_STRIDE] = (u8)(0x30u + i);
    }
    memcpy(rng0, st.rng, sizeof rng0);
    bld_room_restore(&st);
    {
        int ok = memcmp(st.room.story[0], st.room.story_backup,
                        BLD_STORY_STRIDE) == 0 &&
                 st.room.story[1][0] == 0xC0u &&
                 st.room.story[0][0x79] == (u8)(0x40u + 0x79u) &&
                 st.units[0] == 0x42u &&
                 memcmp(rng0, st.rng, sizeof rng0) == 0 && log.count == 0;
        for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
            ok = ok && st.units[i * BLD_UNIT_STRIDE + 0x0C] == 8u;
            if (i)
                ok = ok && st.units[i * BLD_UNIT_STRIDE] ==
                           st.room.unit_backup[i];
        }
        if (check(ok, "bld 1B41: active branch")) return 1;
    }

    /* E48E == 0, cur_story = 1: story[1] = story[0] with byte 0 forced 0xFF,
     * story[0] = backup, +0x79/+0x7A restored to all four slots, stored
     * untouched when story[0][0] != 0xFF. */
    bld_dispd2_begin(&st, &log);
    memset(st.room.story[0], 'A', BLD_STORY_STRIDE);
    memset(st.room.story[1], 'B', BLD_STORY_STRIDE);
    memset(st.room.story[2], 'C', BLD_STORY_STRIDE);
    memset(st.room.story[3], 'D', BLD_STORY_STRIDE);
    for (i = 0; i < BLD_ACTIVE_STORY; i++) {
        st.room.story[i][0x79] = (u8)(0x31u + i);
        st.room.story[i][0x7A] = (u8)(0x41u + i);
    }
    for (i = 0; i < BLD_STORY_STRIDE; i++)
        st.room.story_backup[i] = (u8)(0x50u + i);
    for (i = 0; i < BLD_ACTIVE_STORY; i++) {
        st.room.stored[i] = (u8)(0x60u + i);
        st.room.saved_primary[i] = (u8)(0x11u + i);
        st.room.saved_secondary[i] = (u8)(0x21u + i);
    }
    st.room.cur_story = 1u;
    st.room.room_active = 0u;
    bld_room_restore(&st);
    if (check(st.room.story[1][0] == 0xFFu &&
              st.room.story[1][1] == 'A' &&
              st.room.story[1][0x78] == 'A' &&
              st.room.story[1][0x79] == 0x12u &&
              st.room.story[1][0x7A] == 0x22u &&
              st.room.story[0][0] == 0x50u &&
              st.room.story[0][1] == 0x51u &&
              st.room.story[0][0x79] == 0x11u &&
              st.room.story[0][0x7A] == 0x21u &&
              st.room.story[2][0x79] == 0x13u &&
              st.room.story[3][0x7A] == 0x24u &&
              st.room.stored[1] == 0x61u,
              "bld 1B41: slot 1")) return 1;

    /* cur_story = 2 with story[0][0] == 0xFF: stored[2] = 0xFF too. */
    bld_dispd2_begin(&st, &log);
    memset(st.room.story[0], 'A', BLD_STORY_STRIDE);
    st.room.story[0][0] = 0xFFu;
    for (i = 0; i < BLD_STORY_STRIDE; i++)
        st.room.story_backup[i] = (u8)(0x50u + i);
    st.room.stored[2] = 0x33u;
    st.room.cur_story = 2u;
    bld_room_restore(&st);
    if (check(st.room.stored[2] == 0xFFu &&
              st.room.story[2][0] == 0xFFu &&
              st.room.story[0][0] == 0x50u,
              "bld 1B41: stored FF")) return 1;

    /* cur_story = 0: self-copy, no backup restore; the saved words land in
     * slot 0. cur_story = 9 is out of range (OPEN guard: treated as 0). */
    bld_dispd2_begin(&st, &log);
    memset(st.room.story[0], 'A', BLD_STORY_STRIDE);
    st.room.story[0][0] = 0xFFu;
    for (i = 0; i < BLD_STORY_STRIDE; i++)
        st.room.story_backup[i] = (u8)(0x50u + i);
    st.room.saved_primary[0] = 0x77u;
    st.room.saved_secondary[0] = 0x88u;
    st.room.cur_story = 0u;
    bld_room_restore(&st);
    if (check(st.room.stored[0] == 0xFFu &&
              st.room.story[0][0] == 0xFFu &&
              st.room.story[0][1] == 'A' &&
              st.room.story[0][0x79] == 0x77u &&
              st.room.story[0][0x7A] == 0x88u,
              "bld 1B41: slot 0")) return 1;
    bld_dispd2_begin(&st, &log);
    memset(st.room.story[0], 'A', BLD_STORY_STRIDE);
    st.room.story[0][0] = 0xFFu;
    for (i = 0; i < BLD_STORY_STRIDE; i++)
        st.room.story_backup[i] = (u8)(0x50u + i);
    st.room.cur_story = 9u;
    bld_room_restore(&st);
    if (check(st.room.stored[0] == 0xFFu &&
              st.room.story[0][1] == 'A',
              "bld 1B41: guard")) return 1;

    return 0;
}

/* --- Phase B BLD F5 heavy cases 2 (0x0C building talk, 0x1E/0x2D UI
 * delegation). All fixed strings and far-pointer tables are verified EXE
 * bytes (see bld.c). --- */
typedef struct {
    u8 state[BLD_STATE_N];
    u8 units[BLD_UNIT_CAP * BLD_UNIT_STRIDE];
    u32 credits;
    u8 rng[3];
    BldPosRec rec[BLD_POS_RECS];
    BldRoomState room;
    u16 menu_sel[BLD_MENU_SEL_N];
    u16 menu14_rows;
} H2Snap;

static void h2_snap(H2Snap *s, const BldState *st)
{
    memcpy(s->state, st->state, sizeof s->state);
    memcpy(s->units, st->units, sizeof s->units);
    s->credits = st->credits;
    memcpy(s->rng, st->rng, sizeof s->rng);
    memcpy(s->rec, st->pos_rec, sizeof s->rec);
    s->room = st->room;
    memcpy(s->menu_sel, st->menu_sel, sizeof s->menu_sel);
    s->menu14_rows = st->menu14_rows;
}

static int h2_same(const H2Snap *s, const BldState *st)
{
    return memcmp(s->state, st->state, sizeof s->state) == 0 &&
           memcmp(s->units, st->units, sizeof s->units) == 0 &&
           s->credits == st->credits &&
           memcmp(s->rng, st->rng, sizeof s->rng) == 0 &&
           memcmp(s->rec, st->pos_rec, sizeof s->rec) == 0 &&
           bld_room_eq(&s->room, &st->room) &&
           memcmp(s->menu_sel, st->menu_sel, sizeof s->menu_sel) == 0 &&
           s->menu14_rows == st->menu14_rows;
}

/* Sink wrapper for case 0x2D: records w4FBC at the moment the chain request
 * is reported (the original writes 0 before the render and 1 after). */
static BldState *g_h2_st;
static u16 g_h2_w4fbc_at_ui;

static void h2_sink(void *ctx, const BldEvent *ev)
{
    if (ev && ev->kind == BLD_EV_UI && ev->arg0 == BLD_UI_1CD3_2D &&
        g_h2_st)
        g_h2_w4fbc_at_ui = g_h2_st->w4fbc;
    tw_ev_sink(ctx, ev);
}

static int selftest_bld_heavy2(void)
{
    BldState st;
    static TwEvLog log;
    static H2Snap snap;
    HeavyMenu hm;
    BldLink lk;
    BldRngSeq rs;
    BldKeySrc ks;
    u8 rng0[3];

    /* New fields default to zero (w4FBC 0, no staged tables/names). */
    bld_state_reset(&st);
    if (check(st.w4fbc == 0u && st.menu14_rows == 0u &&
              st.map4602[0] == 0u && st.map4602[BLD_MAP4602_N - 1u] == 0u &&
              st.npc_name[0][0] == '\0' && st.bldg_name[0][0] == '\0',
              "bld heavy2: new field defaults")) return 1;
    if (check(bld_dispatch_state(NULL, 0x0Cu, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x1Eu, NULL) == 0 &&
              bld_dispatch_state(NULL, 0x2Du, NULL) == 0,
              "bld heavy2: null state")) return 1;

    /* --- Case 0x0C (0FDC:17B9), no group match: CLEAR + DS:16DE, key
     * wait, no RNG draw and no menu call. --- */
    bld_dispd2_begin(&st, &log);
    st.state[0x0D] = 5u;                 /* D319: 4602 all zero -> i = 8 */
    st.menu_sel[0x14] = 7u;              /* not reset by the case */
    memset(&hm, 0, sizeof hm);
    st.menu_cb = heavy_menu;
    st.cb_ctx = &hm;
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x0Cu, &st);
    if (check(log.count == 2 && log.ev[0].kind == BLD_EV_CLEAR &&
              log.ev[1].arg0 == BLD_PRINT_NOBODY_INTERESTED &&
              strcmp(log.text[1],
                     "Nobody here seems interested in talking to you.") == 0 &&
              hm.calls == 0 && st.menu_sel[0x14] == 7u &&
              st.menu14_rows == 0u &&
              memcmp(rng0, st.rng, sizeof rng0) == 0,
              "bld heavy2: 0C nobody")) return 1;

    /* The key wait consumes exactly one key from the linked source. */
    bld_dispd2_begin(&st, &log);
    st.state[0x0D] = 5u;
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = 0x0Du;
    ks.nkeys = 1u;
    ks.fill = -1;
    lk.key_read = bld_key_read_cb;
    lk.key_ctx = &ks;
    st.link = &lk;
    (void)bld_dispatch_state(NULL, 0x0Cu, &st);
    if (check(ks.reads == 1 && lk.keys_read == 1u,
              "bld heavy2: 0C keywait")) return 1;

    /* --- Case 0x0C, matched group with two active slots, menu row 0:
     * NPC list, Done, rows = count + 1, then the activity/building line
     * (world map inactive) selecting the first flagged slot. --- */
    bld_dispd2_begin(&st, &log);
    st.state[0x0D] = 3u;                 /* D319 */
    st.map4602[2] = 3u;                 /* group 2 matches */
    st.pos_rec[0].b9 = 1u;
    st.pos_rec[0].b8 = 0x25u;            /* group 2 */
    st.pos_rec[2].b9 = 1u;
    st.pos_rec[2].b8 = 0x2Au;            /* group 2 */
    strcpy(st.npc_name[0], "Zeke");
    strcpy(st.npc_name[2], "Marco");
    strcpy(st.bldg_name[5], "Starport");
    memset(&hm, 0, sizeof hm);
    hm.next = 0;
    st.menu_cb = heavy_menu;
    st.cb_ctx = &hm;
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x0Cu, &st);
    if (check(log.count == 13 && hm.calls == 1 &&
              log.ev[0].kind == BLD_EV_CLEAR &&
              log.ev[1].arg0 == BLD_PRINT_LOOK_AROUND &&
              strcmp(log.text[1], "You look around and see:\r") == 0 &&
              log.ev[2].arg0 == BLD_PRINT_NPC_NAME && log.ev[2].arg1 == 0u &&
              strcmp(log.text[2], "Zeke") == 0 &&
              log.ev[3].arg0 == BLD_PRINT_NEWLINE &&
              log.ev[4].arg0 == BLD_PRINT_NPC_NAME && log.ev[4].arg1 == 2u &&
              strcmp(log.text[4], "Marco") == 0 &&
              log.ev[5].arg0 == BLD_PRINT_NEWLINE &&
              log.ev[6].arg0 == BLD_PRINT_DONE &&
              st.menu14_rows == 3u && st.menu_sel[0x14] == 0u &&
              log.ev[7].kind == BLD_EV_CLEAR &&
              log.ev[8].arg0 == BLD_PRINT_HI_JASON &&
              log.ev[9].arg0 == BLD_PRINT_ACTIVITY &&
              log.ev[9].arg1 == 3u &&
              strcmp(log.text[9], "buy a new pistol.") == 0 &&
              log.ev[10].arg0 == BLD_PRINT_AFTER_HERE &&
              log.ev[11].arg0 == BLD_PRINT_BLDG_NAME &&
              log.ev[11].arg1 == 5u &&
              strcmp(log.text[11], "Starport") == 0 &&
              log.ev[12].arg0 == BLD_PRINT_PERIOD &&
              st.state[0x2E] == 0u &&
              memcmp(rng0, st.rng, sizeof rng0) == 0,
              "bld heavy2: 0C normal")) return 1;

    /* Menu row 1 selects the SECOND flagged slot (sel decremented per
     * flagged slot until negative). */
    bld_dispd2_begin(&st, &log);
    st.state[0x0D] = 3u;
    st.map4602[2] = 3u;
    st.pos_rec[0].b9 = 1u;
    st.pos_rec[0].b8 = 0x25u;
    st.pos_rec[2].b9 = 1u;
    st.pos_rec[2].b8 = 0x2Au;
    strcpy(st.bldg_name[2], "Weapon");
    memset(&hm, 0, sizeof hm);
    hm.next = 1;
    st.menu_cb = heavy_menu;
    st.cb_ctx = &hm;
    (void)bld_dispatch_state(NULL, 0x0Cu, &st);
    if (check(st.menu_sel[0x14] == 1u &&
              log.ev[11].arg0 == BLD_PRINT_BLDG_NAME &&
              log.ev[11].arg1 == 2u &&
              strcmp(log.text[11], "Weapon") == 0,
              "bld heavy2: 0C nested select")) return 1;

    /* The cancel row (sel == count) returns right after the menu: no
     * second CLEAR, no D33A write, no RNG draw. */
    bld_dispd2_begin(&st, &log);
    st.state[0x0D] = 3u;
    st.map4602[2] = 3u;
    st.pos_rec[0].b9 = 1u;
    st.pos_rec[0].b8 = 0x25u;
    st.pos_rec[2].b9 = 1u;
    st.pos_rec[2].b8 = 0x2Au;
    st.state[0x2E] = 0xAAu;
    memset(&hm, 0, sizeof hm);
    hm.next = 2;
    st.menu_cb = heavy_menu;
    st.cb_ctx = &hm;
    memcpy(rng0, st.rng, sizeof rng0);
    (void)bld_dispatch_state(NULL, 0x0Cu, &st);
    if (check(log.count == 7 &&
              log.ev[6].arg0 == BLD_PRINT_DONE &&
              st.state[0x2E] == 0xAAu && st.menu_sel[0x14] == 2u &&
              memcmp(rng0, st.rng, sizeof rng0) == 0,
              "bld heavy2: 0C cancel row")) return 1;

    /* Special: D339 != 0, last active group 7, row 0, flags[0] ->
     * D33A = 1, D399[0] = 0, immediate return (no clear). */
    bld_dispd2_begin(&st, &log);
    st.state[0x0D] = 7u;
    st.state[0x2D] = 1u;                 /* D339 */
    st.map4602[7] = 7u;
    st.pos_rec[0].b9 = 1u;
    st.pos_rec[0].b8 = 0x70u;
    st.pos_rec[1].b9 = 1u;
    st.pos_rec[1].b8 = 0x71u;            /* LAST active slot, group 7 */
    memset(&hm, 0, sizeof hm);
    st.menu_cb = heavy_menu;
    st.cb_ctx = &hm;
    (void)bld_dispatch_state(NULL, 0x0Cu, &st);
    if (check(log.count == 7 && st.state[0x2E] == 1u &&
              st.pos_rec[0].b9 == 0u && st.pos_rec[1].b9 == 1u &&
              hm.calls == 1,
              "bld heavy2: 0C special")) return 1;

    /* Same but the LAST active slot is group 3: not special, the normal
     * activity path runs and D33A is cleared. */
    bld_dispd2_begin(&st, &log);
    st.state[0x0D] = 7u;
    st.state[0x2D] = 1u;
    st.state[0x2E] = 0x55u;
    st.map4602[7] = 7u;
    st.pos_rec[0].b9 = 1u;
    st.pos_rec[0].b8 = 0x70u;
    st.pos_rec[1].b9 = 1u;
    st.pos_rec[1].b8 = 0x31u;            /* LAST active slot, group 3 */
    memset(&hm, 0, sizeof hm);
    st.menu_cb = heavy_menu;
    st.cb_ctx = &hm;
    (void)bld_dispatch_state(NULL, 0x0Cu, &st);
    if (check(st.state[0x2E] == 0u &&
              log.ev[5].kind == BLD_EV_CLEAR &&
              log.ev[7].arg0 == BLD_PRINT_ACTIVITY &&
              log.ev[7].arg1 == 7u &&
              strcmp(log.text[7], "boogie.") == 0 &&
              log.ev[9].arg0 == BLD_PRINT_BLDG_NAME &&
              log.ev[9].arg1 == 0u,
              "bld heavy2: 0C last group")) return 1;

    /* World map active: exactly ONE raw draw (masked & 7, no rejection)
     * then the bump line and a key wait. */
    bld_dispd2_begin(&st, &log);
    st.state[0x0D] = 3u;
    st.state[0x04] = 1u;                 /* D310 */
    st.map4602[2] = 3u;
    st.pos_rec[0].b9 = 1u;
    st.pos_rec[0].b8 = 0x25u;
    memset(&hm, 0, sizeof hm);
    st.menu_cb = heavy_menu;
    st.cb_ctx = &hm;
    hosp_link(&st, &lk, &rs, (const u8 *)"\x05", 1u);
    (void)bld_dispatch_state(NULL, 0x0Cu, &st);
    if (check(lk.rng_draws == 1u && rs.calls == 1 &&
              log.count == 7 && log.ev[5].kind == BLD_EV_CLEAR &&
              log.ev[6].arg0 == BLD_PRINT_BUMP && log.ev[6].arg1 == 5u &&
              strcmp(log.text[6],
                     "What's the big idea, bumpin' into me like that?") == 0 &&
              st.state[0x2E] == 0u,
              "bld heavy2: 0C bump")) return 1;

    /* Activity table guard: (s16)(s8)D319 outside 0..15 is OPEN (NULL).
     * D319 = 0xFF is -1; D319 = 16 is past the 16 entries. */
    {
        static const u8 d319s[2] = { 0xFFu, 16u };
        static const u16 slots[2] = { 0u, 4u };
        unsigned t;
        for (t = 0; t < 2u; t++) {
            bld_dispd2_begin(&st, &log);
            st.state[0x0D] = d319s[t];
            st.map4602[slots[t]] = d319s[t];
            st.pos_rec[0].b9 = 1u;
            st.pos_rec[0].b8 = (u8)(slots[t] << 4);
            memset(&hm, 0, sizeof hm);
            st.menu_cb = heavy_menu;
            st.cb_ctx = &hm;
            (void)bld_dispatch_state(NULL, 0x0Cu, &st);
            if (check(log.ev[7].arg0 == BLD_PRINT_ACTIVITY &&
                      log.ev[7].arg1 == (u16)(s16)(s8)d319s[t] &&
                      log.ev[7].str_len == 0u,
                      "bld heavy2: 0C activity oob")) return 1;
        }
    }

    /* No sink attached: the same paths run without events. */
    bld_state_reset(&st);
    st.state[0x0D] = 1u;
    st.map4602[0] = 1u;
    st.pos_rec[0].b9 = 1u;
    (void)bld_dispatch_state(NULL, 0x0Cu, &st);
    st.state[0x04] = 1u;
    (void)bld_dispatch_state(NULL, 0x0Cu, &st);
    (void)bld_dispatch_state(NULL, 0x1Eu, &st);
    (void)bld_dispatch_state(NULL, 0x2Du, &st);
    if (check(st.w4fbc == 1u, "bld heavy2: null sink")) return 1;

    /* --- Case 0x1E (1CD3:0ED2): 11B8:104E prefix/generation; the tail
     * 183B:000A(0xFFFF) is the only delegated request. One-value RNG
     * sequence: draw 7 -> xbase 0xA73, then 0 -> ybase 0x805D, bound
     * 0xA (2 units), nine zero draws per unit. Exact pins per field live
     * in selftest_bld_104e. --- */
    bld_dispd2_begin(&st, &log);
    st.unit_id_counter = 1u;
    hosp_link(&st, &lk, &rs, (const u8 *)"\x07", 1u);
    (void)bld_dispatch_state(NULL, 0x1Eu, &st);
    if (check(log.count == 1 && log.ev[0].kind == BLD_EV_UI &&
              log.ev[0].arg0 == BLD_UI_183B_000A &&
              log.ev[0].arg1 == 0xFFFFu &&
              lk.rng_draws == 21u && rs.calls == 21 && lk.keys_read == 0u &&
              st.cursor_x == 0x0A69u && st.cursor_y == 0x805Eu &&
              st.unit_id_counter == 0x43u &&
              st.room.story[4][0] == 0xFFu &&
              st.room.story[4][0x79] == 1u &&
              st.room.story[4][1] == 'O' && st.d55e[4] == 0x92u,
              "bld heavy2: 1E generation")) return 1;

    /* --- Case 0x2D (1CD3:15DD): w4FBC 0 -> 1 and one delegated chain
     * request; no other state and no RNG. The sink sees w4FBC == 0 at
     * request time (the 1 write comes after the chain). --- */
    {
        static const u16 priors[2] = { 0u, 1u };
        unsigned t;
        for (t = 0; t < 2u; t++) {
            bld_dispd2_begin(&st, &log);
            st.w4fbc = priors[t];
            st.event_sink = h2_sink;
            g_h2_st = &st;
            g_h2_w4fbc_at_ui = 0xFFFFu;
            h2_snap(&snap, &st);
            hosp_link(&st, &lk, &rs, (const u8 *)"\x07", 1u);
            (void)bld_dispatch_state(NULL, 0x2Du, &st);
            if (check(st.w4fbc == 1u && g_h2_w4fbc_at_ui == 0u &&
                      log.count == 1 && log.ev[0].kind == BLD_EV_UI &&
                      log.ev[0].arg0 == BLD_UI_1CD3_2D &&
                      log.ev[0].arg1 == 0u &&
                      lk.rng_draws == 0u && rs.calls == 0 &&
                      h2_same(&snap, &st),
                      "bld heavy2: 2D transition")) return 1;
            g_h2_st = NULL;
        }
    }

    return 0;
}

/* --- Phase B BLD F5 case 0x23 arena/room setup (1CD3:1062): P1 prefix,
 * D32F normal/escape split, story copy matrix and UI delegation. --- */
/* Stage the story slots, the 3780 backup and the escape selector. */
static void arena_matrix_stage(BldState *st)
{
    unsigned i;
    for (i = 0; i < BLD_STORY_STRIDE; i++)
        st->room.story_backup[i] = (u8)(0x40u + i);
    for (i = 0; i < BLD_ACTIVE_STORY; i++) {
        memset(st->room.story[i], (int)('A' + (int)i), BLD_STORY_STRIDE);
        st->room.story[i][0x79] = (u8)(0x91u + i);
        st->room.story[i][0x7A] = (u8)(0x81u + i);
    }
    st->state[0x23] = 1u;    /* D32F: escape path */
}

static int selftest_bld_arena(void)
{
    static const u8 rng00[2] = { 0u, 0u };   /* 48B7, 137F (& 3 = 0) */
    static const u8 rng03[2] = { 0u, 3u };   /* 48B7, 137F (& 3 = 3) */
    BldState st;
    static TwEvLog log;
    BldLink lk;
    BldRngSeq rs;
    unsigned i;

    if (check(bld_dispatch_state(NULL, 0x23u, NULL) == 0,
              "bld arena: null state")) return 1;

    /* --- P1 prefix + normal path (D32F == 0). --- */
    bld_dispd2_begin(&st, &log);
    st.d55e[1] = 0x11u;
    st.d55e[2] = 0x22u;
    st.d55e[3] = 0x33u;
    st.units[0x0C] = 0xAAu;
    st.room.story[0][0x79] = 0x55u;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.d55e[0] == 0u && st.d55e[1] == 0x11u &&
              st.d55e[2] == 0x22u && st.d55e[3] == 0x33u &&
              st.units[0x0C] == 8u && st.room.story[0][0x79] == 0u &&
              st.cursor_x == 0x0A39u && st.cursor_y == 0x805Du &&
              st.stream_01f6 == 0x02A0u && st.stream_01f8 == 0x27E8u &&
              st.room.room_active == 0u && st.state[0x28] == 1u,
              "bld arena: prefix/normal")) return 1;
    if (check(log.count == 5 && log.ev[0].kind == BLD_EV_UI &&
              log.ev[0].arg0 == BLD_UI_0800_48B7 && log.ev[0].arg1 == 0u &&
              log.ev[1].arg0 == BLD_UI_0800_1732 && log.ev[1].arg1 == 0u &&
              log.ev[2].arg0 == BLD_UI_11B8_137F && log.ev[2].arg1 == 0u &&
              log.ev[3].arg0 == BLD_UI_0FDC_0629 && log.ev[3].arg1 == 8u &&
              log.ev[4].arg0 == BLD_UI_11B8_1441 && log.ev[4].arg1 == 0u,
              "bld arena: normal events")) return 1;

    /* C79F = story[0][0x7B] nonzero -> d55e[0] = 0x92. */
    bld_dispd2_begin(&st, &log);
    st.room.story[0][0x7B] = 0x80u;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.d55e[0] == 0x92u, "bld arena: D55E")) return 1;

    /* D334 is set only when w014A == 0; otherwise it keeps its value. */
    bld_dispd2_begin(&st, &log);
    st.w014a = 1u;
    st.state[0x28] = 0x55u;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.state[0x28] == 0x55u, "bld arena: D334 gate")) return 1;

    /* Marker clear: (D457&0x7E)==0x7C && D497==0x8A clears all three. */
    bld_dispd2_begin(&st, &log);
    st.d457[0] = 0x7Cu; st.d497[0] = 0x8Au; st.d4d7[0] = 0x11u;
    st.d457[1] = 0x7Fu; st.d497[1] = 0x8Au; st.d4d7[1] = 0x22u;
    st.d457[2] = 0x7Cu; st.d497[2] = 0x8Bu; st.d4d7[2] = 0x33u;
    st.d457[BLD_MARK_N - 1u] = 0x7Cu;
    st.d497[BLD_MARK_N - 1u] = 0x8Au;
    st.d4d7[BLD_MARK_N - 1u] = 0x44u;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.d457[0] == 0u && st.d497[0] == 0u && st.d4d7[0] == 0u &&
              st.d457[1] == 0x7Fu && st.d497[1] == 0x8Au &&
              st.d4d7[1] == 0x22u &&
              st.d457[2] == 0x7Cu && st.d497[2] == 0x8Bu &&
              st.d4d7[2] == 0x33u &&
              st.d457[BLD_MARK_N - 1u] == 0u &&
              st.d497[BLD_MARK_N - 1u] == 0u &&
              st.d4d7[BLD_MARK_N - 1u] == 0u,
              "bld arena: marker clear")) return 1;

    /* Modelled draws: 48B7 entry + 11B8:137F store (& 3) + 11B8:1441's
     * 0/5/10/7 ledger for values 0/1/2/3 (v3 below = 2 + 7). */
    bld_dispd2_begin(&st, &log);
    hosp_link(&st, &lk, &rs, rng00, sizeof rng00);
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(lk.rng_draws == 2u && rs.calls == 2 &&
              st.arena_render_10 == 0u, "bld arena: rng 0")) return 1;
    bld_dispd2_begin(&st, &log);
    hosp_link(&st, &lk, &rs, rng03, sizeof rng03);
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    /* Value 3 loops bx = 4,12,20,28,36,44,52 (cmp bx,0x3C jl): SEVEN
     * draws, not five. 48B7 + 137F + 1441 = 2 + 7 = 9. */
    if (check(lk.rng_draws == 9u && rs.calls == 9 &&
              st.arena_render_10 == 3u && st.arena_stage_n == 18u,
              "bld arena: rng store (1441 7 draws)")) return 1;

    /* Scripted key-buffer mode does NOT skip 0800:48B7 in this case. */
    bld_dispd2_begin(&st, &log);
    hosp_link(&st, &lk, &rs, rng00, sizeof rng00);
    lk.scripted = 1;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(lk.rng_draws == 2u && log.count == 5 &&
              log.ev[0].arg0 == BLD_UI_0800_48B7,
              "bld arena: scripted still draws")) return 1;

    /* Normal path runs bld_room_restore: room_active != 0 restores story[0]
     * from the 3780 backup, then E48E is cleared. */
    bld_dispd2_begin(&st, &log);
    st.room.room_active = 1u;
    for (i = 0; i < BLD_STORY_STRIDE; i++)
        st.room.story_backup[i] = (u8)(0x80u + i);
    st.room.story[0][0] = 'A';
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.room.story[0][0] == 0x80u && st.room.story[0][1] == 0x81u &&
              st.room.room_active == 0u && st.cursor_x == 0x0A39u &&
              st.cursor_y == 0x805Du,
              "bld arena: normal restores room")) return 1;

    /* --- Escape path (D32F != 0): cursor, unit restore, UI. --- */
    bld_dispd2_begin(&st, &log);
    st.state[0x23] = 1u;
    st.pos_4036[0] = 0x1234u;
    st.arena_y_403e = 0x5678u;
    st.pos_406a[0] = 1u;
    st.units[0] = 0x42u;
    for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
        st.room.unit_backup[i] = (u8)(0x10u + i);
        if (i)
            st.units[i * BLD_UNIT_STRIDE] = (u8)(0x30u + i);
    }
    hosp_link(&st, &lk, &rs, rng00, sizeof rng00);
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    {
        int ok = st.cursor_x == 0x0970u && st.cursor_y == 0x1234u &&
                 st.units[0] == 0x42u && lk.rng_draws == 2u &&
                 st.room.room_active == 0u;
        for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
            ok = ok && st.units[i * BLD_UNIT_STRIDE + 0x0C] == 8u;
            if (i)
                ok = ok && st.units[i * BLD_UNIT_STRIDE] ==
                              st.room.unit_backup[i];
        }
        if (check(ok, "bld arena: escape cursor/units")) return 1;
    }
    if (check(log.count == 7 &&
              log.ev[4].arg0 == BLD_UI_207F_104E &&
              log.ev[4].arg1 == 0x89u &&
              log.ev[5].arg0 == BLD_UI_207F_1DA8 &&
              log.ev[6].arg0 == BLD_UI_1543_0C72 && log.ev[6].arg1 == 0u,
              "bld arena: escape UI")) return 1;

    /* [56BE]:406A == 0 selects the 403E word instead of 4036. */
    bld_dispd2_begin(&st, &log);
    st.state[0x23] = 1u;
    st.pos_4036[0] = 0x1111u;
    st.arena_y_403e = 0x2222u;
    st.pos_406a[0] = 0u;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.cursor_y == 0x2222u, "bld arena: cursor 403E")) return 1;

    /* Grid: each nonzero [56C4] cell calls 0800:2DA8((s16)(s8)v, 3r+c). */
    bld_dispd2_begin(&st, &log);
    st.state[0x23] = 1u;
    st.arena_grid[0][0] = 7u;
    st.arena_grid[1][2] = 2u;
    st.arena_grid[2][1] = 0x80u;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(log.count == 10 &&
              log.ev[5].arg0 == BLD_UI_0800_2DA8 &&
              log.ev[5].arg1 == 7u && log.ev[5].arg2 == 0u &&
              log.ev[6].arg1 == 2u && log.ev[6].arg2 == 5u &&
              log.ev[7].arg1 == 0xFF80u && log.ev[7].arg2 == 7u &&
              log.ev[8].arg0 == BLD_UI_207F_1DA8 &&
              log.ev[9].arg0 == BLD_UI_1543_0C72,
              "bld arena: grid")) return 1;

    /* Story copy matrix. All stored empty: nothing is copied. */
    bld_dispd2_begin(&st, &log);
    arena_matrix_stage(&st);
    for (i = 0; i < BLD_ACTIVE_STORY; i++)
        st.room.stored[i] = 0xFFu;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.room.story[0][0] == 'A' && st.room.story[0][1] == 'A' &&
              st.room.story[1][0] == 'B' && st.room.story[2][0] == 'C' &&
              st.room.story[3][0] == 'D',
              "bld arena: matrix all empty")) return 1;

    /* First empty stored at i = 1: stored[1..3] land in story[1..3] byte 0,
     * the backup replaces story[1], then stored[0] overwrites its byte 0. */
    bld_dispd2_begin(&st, &log);
    arena_matrix_stage(&st);
    st.room.stored[0] = 5u;
    st.room.stored[1] = 0xFFu;
    st.room.stored[2] = 7u;
    st.room.stored[3] = 9u;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.room.story[0][0] == 'A' &&
              st.room.story[1][0] == 5u && st.room.story[1][1] == 0x41u &&
              st.room.story[1][0x78] == 0xB8u &&
              st.room.story[2][0] == 7u && st.room.story[3][0] == 9u &&
              st.room.stored[0] == 0xFFu && st.room.stored[1] == 0xFFu &&
              st.room.stored[2] == 0xFFu && st.room.stored[3] == 0xFFu &&
              st.room.story[0][0x79] == 0xFFu &&
              st.room.story[3][0x7A] == 0xFFu,
              "bld arena: matrix i=1")) return 1;

    /* First empty at i = 2. */
    bld_dispd2_begin(&st, &log);
    arena_matrix_stage(&st);
    st.room.stored[0] = 5u;
    st.room.stored[1] = 6u;
    st.room.stored[2] = 0xFFu;
    st.room.stored[3] = 9u;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.room.story[0][0] == 'A' &&
              st.room.story[1][0] == 6u &&
              st.room.story[2][0] == 5u && st.room.story[2][1] == 0x41u &&
              st.room.story[3][0] == 9u,
              "bld arena: matrix i=2")) return 1;

    /* First empty at i = 3. */
    bld_dispd2_begin(&st, &log);
    arena_matrix_stage(&st);
    st.room.stored[0] = 5u;
    st.room.stored[1] = 6u;
    st.room.stored[2] = 7u;
    st.room.stored[3] = 0xFFu;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.room.story[0][0] == 'A' &&
              st.room.story[1][0] == 6u && st.room.story[2][0] == 7u &&
              st.room.story[3][0] == 5u && st.room.story[3][1] == 0x41u,
              "bld arena: matrix i=3")) return 1;

    /* No empty stored slot: story[0] = backup and story[i][0] = stored[i]. */
    bld_dispd2_begin(&st, &log);
    arena_matrix_stage(&st);
    st.room.stored[0] = 5u;
    st.room.stored[1] = 6u;
    st.room.stored[2] = 7u;
    st.room.stored[3] = 9u;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.room.story[0][0] == 5u && st.room.story[0][1] == 0x41u &&
              st.room.story[1][0] == 6u && st.room.story[2][0] == 7u &&
              st.room.story[3][0] == 9u,
              "bld arena: matrix none empty")) return 1;

    /* No sink attached (and no link): the same state writes run. */
    bld_state_reset(&st);
    st.state[0x23] = 1u;
    st.pos_406a[0] = 1u;
    st.pos_4036[0] = 0xABCDu;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.room.room_active == 0u && st.cursor_x == 0x0970u &&
              st.cursor_y == 0xABCDu,
              "bld arena: null sink")) return 1;

    return 0;
}

/* --- BLD delegated-UI small slices: menu 0x17 selection reverse sync,
 * 11B8:1441 draw ledger, 0800:2DA8 state subset, 1543:0CDE editor. --- */
static int selftest_bld_ui_small(void)
{
    static const u8 rng_ledger[4][2] = {
        { 0u, 0u }, { 0u, 1u }, { 0u, 2u }, { 0u, 3u }
    };
    /* 11B8:1441 value 3 loops bx = 4..0x34 step 8: SEVEN draws (the old
     * 0/5/10/7 audit was wrong; ASM 1415..1437 is 7 iterations). */
    static const unsigned ledger_draws[4] = { 0u, 5u, 10u, 7u };
    static const u8 seq10[10] = { 0x00u, 0x00u, 0x21u, 0x32u, 0x43u,
                                 0x54u, 0x65u, 0x76u, 0x07u, 0x10u };
    static const int num_keys[][9] = {
        { '4', '2', 0x0D },
        { '0', '0', '5', 0x0D },
        { '1', '2', '3', '4', '5', '6', '7', '8', 0x0D },
        { '0', 0x08, 0x0D },
        { '9', 0x1B, '7', 0x0D },
        { 'A', '5', 0x0D }
    };
    static const unsigned num_key_n[] = { 3u, 4u, 9u, 3u, 4u, 3u };
    static const u32 num_expect[] = { 42u, 5u, 1234567u, 0u, 7u, 5u };
    static TextWindowTable twt;
    BldState st;
    static TwEvLog log;
    BldLink lk;
    BldRngSeq rs;
    BldKeySrc ks;
    TextWindow tw;
    TextMenuState ms;
    TextMenuRecord rec;
    u16 fg_ev[8];
    unsigned i, j, nfg;
    int ok;

    /* --- 1. text_menu_set_selection: runtime selection -> record +8. --- */
    text_descriptors_defaults(&twt);
    memset(&tw, 0, sizeof tw);
    tw.width = 40u;
    tw.height = 25u;
    if (check(text_menu_set_rows(&twt, 0x17u, 5u) == 1 &&
              text_menu_set_selection(&twt, 0x17u, 2u) == 1 &&
              text_menu_read(&twt, 0x17u, &rec) == 1 && rec.selection == 2u &&
              rec.rows == 5u,
              "ui small: selection staged")) return 1;
    if (check(text_menu_set_selection(&twt, 0x17u, 0u) == 1 &&
              text_menu_begin(&twt, &tw, 0x17u, &ms) == 1 &&
              ms.selection == 0u && ms.rec.rows == 5u,
              "ui small: menu selection sync")) return 1;
    /* Negative control: the same record at 2 without the sync before begin. */
    if (check(text_menu_set_selection(&twt, 0x17u, 2u) == 1 &&
              text_menu_begin(&twt, &tw, 0x17u, &ms) == 1 &&
              ms.selection == 2u,
              "ui small: no sync control")) return 1;
    if (check(text_menu_set_selection(NULL, 0u, 0u) == 0 &&
              text_menu_set_selection(&twt, TEXT_MENU_RECORD_COUNT, 0u) == 0,
              "ui small: selection bounds")) return 1;

    /* --- 2. 11B8:1441 ledger 0/5/10/7 for arena_render_10 0..3. --- */
    ok = 1;
    for (i = 0; i < 4u; i++) {
        bld_dispd2_begin(&st, &log);
        hosp_link(&st, &lk, &rs, rng_ledger[i], 2u);
        (void)bld_dispatch_state(NULL, 0x23u, &st);
        ok = ok && st.arena_render_10 == (u16)i &&
             lk.rng_draws == 2u + ledger_draws[i] &&
             rs.calls == (int)(2u + ledger_draws[i]);
    }
    if (check(ok, "ui small: 1441 ledger 0/5/10/7")) return 1;

    /* --- 3. 0800:2DA8 state subset ([014C] == 0, 8 draws). --- */
    bld_dispd2_begin(&st, &log);
    st.state[0x23] = 1u;      /* escape path reaches the 3x3 grid */
    st.arena_grid[0][0] = 1u;
    st.w014c = 0u;
    for (i = 0; i < 8u; i++)
        st.pos_cell_lookup[i] = (u8)(i + 5u);
    for (i = 0; i < BLD_POS_TABLE_N; i++) {
        st.pos_x_table[i] = (u16)(0x100u + i);
        st.pos_y_table[i] = (u16)(0x200u + i);
    }
    hosp_link(&st, &lk, &rs, seq10, sizeof seq10);
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    ok = lk.rng_draws == 10u && rs.calls == 10 &&
         st.w0150 == 0x55u && st.state[0x3A] == 0u;
    for (i = 0; i < BLD_POS_RECS; i++) {
        u8 d = (u8)(seq10[2u + i] & 7u);
        u8 c = (u8)(d + 5u);
        ok = ok && st.pos_rec[i].b9 == 1u &&
             st.pos_rec[i].b8 == (u8)((d << 4) | c) &&
             st.pos_rec[i].x == (u16)(0x100u + c) &&
             st.pos_rec[i].y == (u16)(0x200u + c) &&
             st.pos_rec[i].w4 == (u16)(0x100u + c) &&
             st.pos_rec[i].w6 == (u16)(0x200u + c) &&
             st.pos_save_x[i] == (u16)(0x100u + c) &&
             st.pos_save_y[i] == (u16)(0x200u + c) &&
             st.pos_397c[i] == 0xFFu && st.pos_40aa[i] == 0x10u;
    }
    if (check(ok, "ui small: 2DA8 state loop")) return 1;

    /* Gate [014C] != 0: no loop and no draws, mode writes still run. */
    bld_dispd2_begin(&st, &log);
    st.state[0x23] = 1u;
    st.arena_grid[0][0] = 1u;
    st.w014c = 1u;
    hosp_link(&st, &lk, &rs, seq10, sizeof seq10);
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(lk.rng_draws == 2u && rs.calls == 2 &&
              st.pos_rec[0].b9 == 0u && st.pos_save_x[0] == 0u &&
              st.pos_save_y[0] == 0u && st.w0150 == 0x55u &&
              st.state[0x3A] == 0u,
              "ui small: 2DA8 gate off")) return 1;

    /* v == 0x0E selects the 0x21 mode and sets D346. */
    bld_dispd2_begin(&st, &log);
    st.state[0x23] = 1u;
    st.arena_grid[0][0] = 0x0Eu;
    st.w014c = 1u;
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(st.w0150 == 0x21u && st.state[0x3A] == 1u,
              "ui small: 2DA8 mode 0E")) return 1;

    /* Signed v > 0x0A clears D399/4056/4024 but not D390/D392. */
    bld_dispd2_begin(&st, &log);
    st.state[0x23] = 1u;
    st.arena_grid[0][0] = 0x0Bu;
    st.w014c = 0u;
    for (i = 0; i < 8u; i++)
        st.pos_cell_lookup[i] = (u8)i;
    for (i = 0; i < BLD_POS_TABLE_N; i++) {
        st.pos_x_table[i] = (u16)(0x10u + i);
        st.pos_y_table[i] = (u16)(0x20u + i);
    }
    hosp_link(&st, &lk, &rs, seq10, sizeof seq10);
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    ok = lk.rng_draws == 10u;
    for (i = 0; i < BLD_POS_RECS; i++) {
        u8 d = (u8)(seq10[2u + i] & 7u);
        ok = ok && st.pos_rec[i].b9 == 0u &&
             st.pos_save_x[i] == 0u && st.pos_save_y[i] == 0u &&
             st.pos_rec[i].x == (u16)(0x10u + d) &&
             st.pos_rec[i].y == (u16)(0x20u + d);
    }
    if (check(ok, "ui small: 2DA8 v>0A clears")) return 1;

    /* 0x80 is -128 signed: the jle keeps the position (no clear). */
    bld_dispd2_begin(&st, &log);
    st.state[0x23] = 1u;
    st.arena_grid[0][0] = 0x80u;
    st.w014c = 0u;
    hosp_link(&st, &lk, &rs, seq10, sizeof seq10);
    (void)bld_dispatch_state(NULL, 0x23u, &st);
    if (check(lk.rng_draws == 10u && st.pos_rec[0].b9 == 1u,
              "ui small: 2DA8 negative v keeps")) return 1;

    /* --- 4. 1543:0CDE editor through case 0x07 (number_cb NULL). --- */
    for (i = 0; i < sizeof num_expect / sizeof num_expect[0]; i++) {
        u32 hold;
        memset(&ks, 0, sizeof ks);
        for (j = 0; j < num_key_n[i] && j < 16u; j++)
            ks.keys[j] = num_keys[i][j];
        ks.nkeys = num_key_n[i];
        ks.fill = -1;
        memset(&lk, 0, sizeof lk);
        lk.key_read = bld_key_read_cb;
        lk.key_ctx = &ks;
        bld_dispd2_begin(&st, &log);
        st.credits = 9999999u;
        st.link = &lk;
        (void)bld_dispatch_state(NULL, 0x07u, &st);
        hold = (u32)st.state[0x68] | ((u32)st.state[0x69] << 8) |
               ((u32)st.state[0x6A] << 16) | ((u32)st.state[0x6B] << 24);
        if (check(st.credits == 9999999u - num_expect[i] &&
                  hold == num_expect[i], "ui small: 0CDE vector")) return 1;
    }

    /* Editor window-fg requests: 2 (1 on adapter 0) at entry, 0x0F on
     * accept; the stock body then re-requests the draw fg twice. */
    nfg = 0;
    for (i = 0; i < log.count && nfg < 8u; i++)
        if (log.ev[i].kind == BLD_EV_WINDOW_FG)
            fg_ev[nfg++] = log.ev[i].arg0;
    if (check(nfg == 4u && fg_ev[0] == 2u && fg_ev[1] == 0x0Fu &&
              fg_ev[2] == 2u && fg_ev[3] == 2u,
              "ui small: 0CDE fg 2->0F")) return 1;

    /* Adapter 0 uses fg 1; a zero quantity leaves only the editor pair. */
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = '0'; ks.keys[1] = 0x0D;
    ks.nkeys = 2u;
    ks.fill = -1;
    memset(&lk, 0, sizeof lk);
    lk.key_read = bld_key_read_cb;
    lk.key_ctx = &ks;
    bld_dispd2_begin(&st, &log);
    st.adapter = 0u;
    st.credits = 100u;
    st.link = &lk;
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    nfg = 0;
    for (i = 0; i < log.count && nfg < 8u; i++)
        if (log.ev[i].kind == BLD_EV_WINDOW_FG)
            fg_ev[nfg++] = log.ev[i].arg0;
    if (check(st.credits == 100u && nfg == 2u && fg_ev[0] == 1u &&
              fg_ev[1] == 0x0Fu, "ui small: 0CDE fg adapter0")) return 1;

    /* Dry key source: no Enter, return 0, credits untouched, no restore. */
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = '4'; ks.keys[1] = '2';
    ks.nkeys = 2u;
    ks.fill = -1;
    memset(&lk, 0, sizeof lk);
    lk.key_read = bld_key_read_cb;
    lk.key_ctx = &ks;
    bld_dispd2_begin(&st, &log);
    st.credits = 100u;
    st.link = &lk;
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    if (check(st.credits == 100u && ks.reads == 3 &&
              hosp_count(&log, BLD_EV_WINDOW_FG, 0x0Fu) == 0u,
              "ui small: 0CDE dry")) return 1;

    /* No key source: the editor returns 0 with no fg request at all. */
    bld_dispd2_begin(&st, &log);
    st.credits = 100u;
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    if (check(st.credits == 100u &&
              hosp_count(&log, BLD_EV_WINDOW_FG, 2u) == 0u &&
              hosp_count(&log, BLD_EV_WINDOW_FG, 1u) == 0u,
              "ui small: 0CDE no source")) return 1;

    /* Scripted [39F8] buffer path reads through key_buffer_read and waits
     * one retrace per key (1F3D:0259 scripted semantics). */
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = '7'; ks.keys[1] = 0x0D;
    ks.nkeys = 2u;
    ks.fill = -1;
    memset(&lk, 0, sizeof lk);
    lk.scripted = 1;
    lk.key_buffer_read = bld_key_read_cb;
    lk.key_ctx = &ks;
    bld_dispd2_begin(&st, &log);
    st.credits = 100u;
    st.link = &lk;
    (void)bld_dispatch_state(NULL, 0x07u, &st);
    if (check(st.credits == 93u && st.state[0x68] == 7u &&
              lk.buffer_keys_read == 2u && lk.keys_read == 0u &&
              lk.frames_waited == 2u,
              "ui small: 0CDE scripted")) return 1;

    return 0;
}

/* --- Phase B BLD outer 0FDC:0008 cleanup (0FDC:015D..01BA) ---
 * The epilogue runs on the phase_bld call AFTER the terminal FF status
 * (deferred outer boundary, loop.h). The unconditional sequence
 * 1E56:0281(4)/0388/0281(3)/0800:4CAC(1) is audited through the ordered
 * ledger; the 0800:4CAC(1) body stays OPEN and is recorded as a BldUiId
 * request. The conditional 135D:0004 state prefix runs only for entry
 * index 0x14 && state[0x36] (D342) != 0. */
static int s_outer_mut;
static int bld_outer_mut_cb(void *ctx, u8 case_id, BldState *st)
{
    (void)ctx;
    (void)case_id;
    if (s_outer_mut && st)
        st->d118[0][0] = (u8)(st->d118[0][0] + 1u);
    return 0;
}

/* Stage a one-byte FF image and prefill the outer-cleanup inputs. Returns
 * 1 when staged. */
static int bld_outer_stage(void)
{
    static u8 oimg[BLD_BASE + 1u];
    BldState *st;
    unsigned i, j;
    memset(oimg, 0, sizeof oimg);
    oimg[BLD_BASE] = 0xFFu;
    loop_unstage_bld();
    if (!loop_stage_bld(oimg, BLD_BASE + 1u, 1000))
        return 0;
    st = loop_bld_state_mut();
    if (!st)
        return 0;
    st->state[0x36] = 1u;                     /* D342 */
    for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
        u8 *rec = st->units + (size_t)i * BLD_UNIT_STRIDE;
        rec[0] = (u8)i;
        rec[0x0C] = (u8)(0x30u + i);
        rec[0x0D] = (u8)(0x60u + i);
    }
    for (i = 0; i < BLD_ACTIVE_STORY; i++) {
        st->room.story[i][0] = (u8)(0x41u + i);
        st->room.story[i][1] = (u8)(0x51u + i);
    }
    for (i = 0; i < BLD_D118_N; i++)
        for (j = 0; j < BLD_D118_STRIDE; j++)
            st->d118[i][j] = (u8)(0x80u + i + j);
    st->cursor_x = 0x1111u;
    st->cursor_y = 0x2222u;
    return 1;
}

/* Drive the staged session to its FF terminal. */
static int bld_outer_terminal(void)
{
    int guard = 0;
    while (loop_bld_active() && guard++ < 10)
        phase_bld();
    return guard < 10 && loop_bld_status() == BLD_HALT_FF;
}

/* Negative control: the unconditional sequence runs but the conditional
 * 135D:0004 state subset must not (entry != 0x14 or D342 == 0). */
static int bld_outer_no_cond(const char *label, int entry)
{
    const LoopBldOuterStep *steps;
    const BldState *ps;
    unsigned i;
    int ok;
    if (!bld_outer_stage())
        return 1;
    if (entry >= 0)
        (void)loop_bld_set_entry_index(entry);
    if (!bld_outer_terminal())
        return 1;
    phase_bld();   /* deferred outer boundary */
    ps = loop_bld_state();
    if (!ps)
        return check(0, label);
    ok = loop_bld_outer_ledger(&steps) == 4u &&
         steps[0].kind == LOOP_BLD_OUTER_WINDOW && steps[0].arg == 4u &&
         steps[1].kind == LOOP_BLD_OUTER_CLEAR &&
         steps[2].kind == LOOP_BLD_OUTER_WINDOW && steps[2].arg == 3u &&
         steps[3].kind == LOOP_BLD_OUTER_UI &&
         steps[3].arg == (u16)BLD_UI_0800_4CAC && steps[3].arg2 == 1u &&
         ps != NULL && ps->outer_135d_calls == 0u &&
         ps->cursor_x == 0x1111u && ps->cursor_y == 0x2222u;
    for (i = 0; i < BLD_D118_N; i++)
        ok = ok && ps->d118[i][0] == (u8)(0x80u + i);
    for (i = 0; i < BLD_ACTIVE_STORY; i++)
        ok = ok && ps->story_saved_3248[i] == 0u &&
             ps->room.story[i][0] == (u8)(0x41u + i);
    for (i = 0; i < BLD_ACTIVE_UNITS; i++)
        ok = ok && ps->units[(size_t)i * BLD_UNIT_STRIDE + 0x0C] ==
                       (u8)(0x30u + i);
    return check(ok, label);
}

static int selftest_bld_outer(void)
{
    const LoopBldOuterStep *steps;
    const BldState *ps;
    const TextWindow *bw;
    unsigned i, n;
    int ok;

    /* --- 1. Unconditional sequence + conditional subset (0x14 && D342). --- */
    if (!bld_outer_stage())
        return 1;
    if (check(loop_bld_entry_index() == -1,
              "outer: entry index unset by default")) return 1;
    if (check(loop_bld_set_entry_index(0x14) == 1 &&
              loop_bld_entry_index() == 0x14,
              "outer: stage entry 0x14")) return 1;
    if (!bld_outer_terminal())
        return 1;
    /* Terminal call: post-FF 0x0E ran; the epilogue is deferred. */
    ps = loop_bld_state();
    if (check(loop_bld_post_ff_dispatches() == 1u &&
              loop_bld_outer_runs() == 0u &&
              loop_bld_outer_ledger(&steps) == 0u &&
              ps != NULL && ps->d118[0][0] == 0x80u &&
              ps->story_saved_3248[0] == 0u &&
              ps->outer_135d_calls == 0u,
              "outer: epilogue deferred past terminal")) return 1;
    phase_bld();   /* deferred outer boundary: epilogue runs here */
    ps = loop_bld_state();
    bw = loop_bld_window();
    n = loop_bld_outer_ledger(&steps);
    if (!ps)
        return 1;
    if (check(loop_bld_outer_runs() == 1u && n == 4u &&
              steps[0].kind == LOOP_BLD_OUTER_WINDOW &&
              steps[0].arg == 4u &&
              steps[1].kind == LOOP_BLD_OUTER_CLEAR &&
              steps[2].kind == LOOP_BLD_OUTER_WINDOW &&
              steps[2].arg == 3u &&
              steps[3].kind == LOOP_BLD_OUTER_UI &&
              steps[3].arg == (u16)BLD_UI_0800_4CAC &&
              steps[3].arg2 == 1u,
              "outer: ledger order/args")) return 1;
    /* 1E56:0281(4)/0388/0281(3) applied to the bridge table/window: the
     * live window is the id3 descriptor, cleared (cursor 0,0). The
     * 0800:4CAC(1) body is OPEN and not rendered. */
    if (check(bw != NULL && bw->left_x == 1u && bw->top_y == 0x0Du &&
              bw->width == 0x0Bu && bw->height == 0x0Bu &&
              bw->fg == 0x0Fu && bw->bg == 0u &&
              bw->cur_x == 0u && bw->cur_y == 0u,
              "outer: window 3 selected and cleared")) return 1;
    if (check(ps != NULL &&
              ps->outer_ui_id == (u16)BLD_UI_0800_4CAC &&
              ps->outer_ui_arg == 1u && ps->outer_135d_calls == 1u &&
              ps->cursor_x == 0x0C06u && ps->cursor_y == 0xC07Eu,
              "outer: UI request + 135D cursor")) return 1;
    ok = 1;
    for (i = 0; i < BLD_D118_N; i++)
        ok = ok && ps->d118[i][0] == 0u &&
             ps->d118[i][1] == (u8)(0x81u + i);
    for (i = 0; i < BLD_ACTIVE_STORY; i++)
        ok = ok && ps->story_saved_3248[i] == (u8)(0x41u + i) &&
             ps->room.story[i][0] == 0xFFu &&
             ps->room.story[i][1] == (u8)(0x51u + i);
    /* 135D:0051 first clears C620 to 0, then the 135D:0195 tail sets it
     * back to 8; the net post-call state is 8. 135D:00E5 also sets
     * [4FBC]=1 and 135D:013D sets [3988]=2. */
    for (i = 0; i < BLD_ACTIVE_UNITS; i++)
        ok = ok && ps->units[(size_t)i * BLD_UNIT_STRIDE + 0x0C] == 8u &&
             ps->units[(size_t)i * BLD_UNIT_STRIDE + 0x0D] ==
                 (u8)(0x60u + i);
    ok = ok && ps->w4fbc == 1u && ps->pos_3988 == 2u;
    if (check(ok, "outer: 135D state subset exact")) return 1;
    /* The outer sequence never enters the interpreter event counters and
     * the generic UI record stays untouched (0800:4CAC(1) is delegated). */
    if (check(loop_bld_last_ui_id() == -1 && loop_bld_last_ui_arg() == -1 &&
              loop_bld_event_count(BLD_EV_UI) == 0u &&
              loop_bld_event_count(BLD_EV_WINDOW) == 0u &&
              loop_bld_event_count(BLD_EV_CLEAR) == 0u,
              "outer: bridge counters untouched")) return 1;
    /* Once per session. */
    phase_bld();
    if (check(loop_bld_outer_runs() == 1u &&
              loop_bld_outer_ledger(&steps) == 4u,
              "outer: epilogue once per session")) return 1;

    /* --- 2. Negative controls: no conditional branch. --- */
    if (bld_outer_no_cond("outer: entry != 0x14 skips 135D", 0x13))
        return 1;
    if (!bld_outer_stage())
        return 1;
    (void)loop_bld_set_entry_index(0x14);
    loop_bld_state_mut()->state[0x36] = 0u;   /* D342 == 0 */
    if (!bld_outer_terminal())
        return 1;
    phase_bld();
    ps = loop_bld_state();
    if (check(ps != NULL && ps->outer_135d_calls == 0u &&
              ps->d118[0][0] == 0x80u && ps->room.story[0][0] == 0x41u &&
              ps->cursor_x == 0x1111u,
              "outer: D342 == 0 skips 135D")) return 1;
    if (bld_outer_no_cond("outer: unset entry skips 135D", -1))
        return 1;

    /* --- 3. Staging bounds + entry index from the world/BLD entry path. --- */
    loop_unstage_bld();
    if (check(loop_bld_set_entry_index(0x14) == 0 &&
              loop_bld_entry_index() == -1,
              "outer: staging needs a session")) return 1;
    if (loop_enter_bld_name("ENTRANCE") == LOOP_BLD_ENTER_OK) {
        if (check(loop_bld_entry_index() == 0x14,
                  "outer: ENTRANCE entry index 0x14")) return 1;
        loop_unstage_bld();
    } else {
        selftest_skip("outer entry index from BLD name",
                      "original/bld/ENTRANCE.BLD");
    }

    /* --- 4. BldSnap covers d118: a dispatcher mutation between two F9
     * visits must not be mistaken for a loop. --- */
    {
        static u8 limg[BLD_BASE + 9u];
        BldState lst;
        BldStatus s1, s2;
        memset(limg, 0, sizeof limg);
        limg[BLD_BASE + 0] = 0xF9u;
        limg[BLD_BASE + 1] = 0x00u;
        limg[BLD_BASE + 2] = 0x04u;
        limg[BLD_BASE + 3] = 0x00u;
        limg[BLD_BASE + 4] = 0xF5u;
        limg[BLD_BASE + 5] = 0x0Eu;
        limg[BLD_BASE + 6] = 0xF8u;
        limg[BLD_BASE + 7] = 0x00u;
        limg[BLD_BASE + 8] = 0x00u;
        bld_state_reset(&lst);
        lst.dispatch_cb = bld_outer_mut_cb;
        s_outer_mut = 0;
        s1 = bld_run(limg, BLD_BASE + 9u, &lst, 1000);
        bld_state_reset(&lst);
        lst.dispatch_cb = bld_outer_mut_cb;
        s_outer_mut = 1;
        s2 = bld_run(limg, BLD_BASE + 9u, &lst, 1000);
        s_outer_mut = 0;
        if (check(s1 == BLD_HALT_LOOP && s2 == BLD_ERR_STEPS,
                  "outer: d118 snapshot prevents false HALT")) return 1;
    }

    loop_unstage_bld();
    return 0;
}

/* --- Phase B BLD roster W1: storage capacities vs active BLD bounds
 * (11B8:104E roster audit 2026-12-19). Verifies the bld.h split: aC614
 * stores 16 unit records, aC724 8 story slots, aD55E 24 bytes, while every
 * verified BLD loop still walks 8 units / 4 story slots / 4 D55E flags.
 * The 26 replay pins are re-run unchanged at the end. --- */

/* Dispatch callback for the snapshot-capacity walk: bump one storage byte
 * per visit so a BldSnap that omitted it would false-HALT on the next F9. */
static u8 s_rw1_mut;

static int bld_rw1_mut_cb(void *ctx, u8 case_id, BldState *st)
{
    (void)ctx;
    (void)case_id;
    if (!st)
        return 0;
    switch (s_rw1_mut) {
    case 1u: st->units[(BLD_UNIT_CAP - 1u) * BLD_UNIT_STRIDE]++; break;
    case 2u: st->room.story[BLD_STORY_CAP - 1u][0]++; break;
    case 3u: st->d55e[BLD_D55E_CAP - 1u]++; break;
    default: break;
    }
    return 0;
}

/* F9/F5/F8 walk that revisits the F9 site (same shape as the outer d118
 * guard): HALT_LOOP when the snapshot repeats, ERR_STEPS when the dispatch
 * callback keeps changing a compared storage byte past the 100-step cap.
 * Shared by the roster W1 and 11B8:104E snapshot groups. */
static BldStatus bld_loop_cb_run(BldDispatchCb cb)
{
    static u8 limg[BLD_BASE + 9u];
    BldState lst;
    memset(limg, 0, sizeof limg);
    limg[BLD_BASE + 0] = 0xF9u;   /* menu 0, table[0] = 4 */
    limg[BLD_BASE + 1] = 0x00u;
    limg[BLD_BASE + 2] = 0x04u;
    limg[BLD_BASE + 3] = 0x00u;
    limg[BLD_BASE + 4] = 0xF5u;   /* dispatch 0x0E (mutates) */
    limg[BLD_BASE + 5] = 0x0Eu;
    limg[BLD_BASE + 6] = 0xF8u;   /* jump 0 */
    limg[BLD_BASE + 7] = 0x00u;
    limg[BLD_BASE + 8] = 0x00u;
    bld_state_reset(&lst);
    lst.dispatch_cb = cb;
    return bld_run(limg, BLD_BASE + 9u, &lst, 100);
}

static BldStatus bld_rw1_loop_run(u8 mut)
{
    s_rw1_mut = mut;
    return bld_loop_cb_run(bld_rw1_mut_cb);
}

static int selftest_bld_roster_w1(void)
{
    BldState st;
    BldRoomState room;
    static TwEvLog log;
    u8 rec[BLD_UNIT_STRIDE];
    u8 recs[BLD_UNIT_CAP * BLD_UNIT_STRIDE];
    unsigned i, k;
    int ok;

    /* --- 1. Fresh defaults cover the FULL capacities: 16 unit records
     * with byte0 = 0xFF and the rest zero, 8 empty story slots, 24 zero
     * D55E bytes. --- */
    bld_state_reset(&st);
    ok = 1;
    for (i = 0; i < BLD_UNIT_CAP; i++) {
        const u8 *r = bld_unit_record(&st, i);
        if (!r) {
            ok = 0;
            continue;
        }
        ok = ok && r[0] == (u8)BLD_UNIT_EMPTY;
        for (k = 1; k < BLD_UNIT_STRIDE; k++)
            ok = ok && r[k] == 0u;
    }
    for (i = 0; i < BLD_STORY_CAP; i++)
        ok = ok && st.room.story[i][0] == 0xFFu &&
             st.room.story[i][1] == 0u &&
             st.room.story[i][BLD_STORY_STRIDE - 1u] == 0u;
    for (i = 0; i < BLD_D55E_CAP; i++)
        ok = ok && st.d55e[i] == 0u;
    if (check(ok, "bld rosterW1: defaults 16 units/8 story/24 d55e"))
        return 1;

    /* Clears touch the same full storage (dirty everything first). */
    memset(st.units, 0x5A, sizeof st.units);
    for (i = 0; i < BLD_STORY_CAP; i++)
        memset(st.room.story[i], 0x5A, BLD_STORY_STRIDE);
    bld_units_clear(&st);
    bld_room_reset(&st.room);
    ok = 1;
    for (i = 0; i < BLD_UNIT_CAP; i++) {
        ok = ok && st.units[i * BLD_UNIT_STRIDE] == (u8)BLD_UNIT_EMPTY;
        for (k = 1; k < BLD_UNIT_STRIDE; k++)
            ok = ok && st.units[i * BLD_UNIT_STRIDE + k] == 0u;
    }
    for (i = 0; i < BLD_STORY_CAP; i++)
        ok = ok && st.room.story[i][0] == 0xFFu &&
             st.room.story[i][1] == 0u &&
             st.room.story[i][BLD_STORY_STRIDE - 1u] == 0u;
    if (check(ok, "bld rosterW1: clears cover 16 units/8 story"))
        return 1;

    /* --- 2. Accessor capacity boundaries: unit 15 valid / 16 invalid,
     * story 7 valid / 8 invalid; the aD452 model stays 4. --- */
    bld_state_reset(&st);
    memset(rec, 0x33, sizeof rec);
    ok = bld_unit_record(&st, BLD_UNIT_CAP - 1u) != NULL &&
         bld_unit_set(&st, BLD_UNIT_CAP - 1u, rec) == 1 &&
         memcmp(bld_unit_record(&st, BLD_UNIT_CAP - 1u), rec,
                sizeof rec) == 0 &&
         bld_unit_record(&st, BLD_UNIT_CAP) == NULL &&
         bld_unit_set(&st, BLD_UNIT_CAP, rec) == 0;
    memset(recs, 0, sizeof recs);
    ok = ok && bld_units_load(&st, recs, BLD_UNIT_CAP) == 1 &&
         bld_units_load(&st, recs, BLD_UNIT_CAP + 1u) == 0;
    if (check(ok, "bld rosterW1: unit capacity 15 valid/16 invalid"))
        return 1;

    bld_room_reset(&room);
    ok = bld_room_story(&room, BLD_STORY_CAP - 1u) != NULL &&
         bld_room_story_get(&room, BLD_STORY_CAP - 1u) != NULL &&
         bld_room_story_set(&room, BLD_STORY_CAP - 1u, rec, 1u) == 1 &&
         bld_room_story(&room, BLD_STORY_CAP) == NULL &&
         bld_room_story_get(&room, BLD_STORY_CAP) == NULL &&
         bld_room_story_set(&room, BLD_STORY_CAP, rec, 1u) == 0;
    if (check(ok, "bld rosterW1: story capacity 7 valid/8 invalid"))
        return 1;

    st.d55e[BLD_D55E_CAP - 1u] = 0x5Au;   /* 23: last storage byte */
    if (check(BLD_D55E_CAP == 24u && sizeof st.d55e == BLD_D55E_CAP &&
              st.d55e[23] == 0x5Au,
              "bld rosterW1: d55e capacity 23 valid/24 invalid"))
        return 1;

    /* --- 3. Active BLD loops still walk 8 units / 4 story / 4 D55E. --- */

    /* ED 0FDC:0539: a matching record in storage slot 8 is not seen, the
     * same record in slot 7 is. */
    {
        static u8 edimg[BLD_BASE + 8u];
        BldStatus ps;
        memset(edimg, 0, sizeof edimg);
        edimg[BLD_BASE + 0] = 0xEDu;   /* idx 0, thresh 0, target 6 */
        edimg[BLD_BASE + 1] = 0x00u;
        edimg[BLD_BASE + 2] = 0x00u;
        edimg[BLD_BASE + 3] = 0x06u;
        edimg[BLD_BASE + 4] = 0x00u;
        edimg[BLD_BASE + 5] = 0xFBu;   /* fallthrough marker */
        edimg[BLD_BASE + 6] = 0xFDu;   /* taken marker */
        edimg[BLD_BASE + 7] = 0xFFu;
        memset(rec, 0, sizeof rec);
        rec[0] = 0x01u;               /* occupied; +4+0 = 0 >= thresh 0 */
        bld_state_reset(&st);
        if (check(bld_unit_set(&st, BLD_ACTIVE_UNITS, rec) == 1,
                  "bld rosterW1: ED slot 8 stage")) return 1;
        ps = bld_run(edimg, BLD_BASE + 8u, &st, 10000);
        if (check(ps == BLD_HALT_FF &&
                  bld_trace_has(&st, "OP 0005 FB"),
                  "bld rosterW1: ED skips storage slot 8")) return 1;
        bld_state_reset(&st);
        if (check(bld_unit_set(&st, BLD_ACTIVE_UNITS - 1u, rec) == 1,
                  "bld rosterW1: ED slot 7 stage")) return 1;
        ps = bld_run(edimg, BLD_BASE + 8u, &st, 10000);
        if (check(ps == BLD_HALT_FF &&
                  !bld_trace_has(&st, "OP 0005 FB"),
                  "bld rosterW1: ED sees active slot 7")) return 1;
    }

    /* Case 0x1C: +0xC writes stop at 8 records; story[4..7] untouched. */
    bld_state_reset(&st);
    for (i = 0; i < BLD_UNIT_CAP; i++)
        st.units[i * BLD_UNIT_STRIDE + 0x0Cu] = 0xAAu;
    st.room.story[BLD_ACTIVE_STORY][0] = 0x55u;
    (void)bld_dispatch_state(NULL, 0x1Cu, &st);
    ok = st.room.story[BLD_ACTIVE_STORY][0] == 0x55u;
    for (i = 0; i < BLD_ACTIVE_UNITS; i++)
        ok = ok && st.units[i * BLD_UNIT_STRIDE + 0x0Cu] == 8u;
    for (i = BLD_ACTIVE_UNITS; i < BLD_UNIT_CAP; i++)
        ok = ok && st.units[i * BLD_UNIT_STRIDE + 0x0Cu] == 0xAAu;
    if (check(ok, "bld rosterW1: 1C writes 8 unit +0C only"))
        return 1;

    /* Case 0x1B: D55E writes stop at 4 flags. */
    bld_state_reset(&st);
    for (i = 0; i < BLD_D55E_CAP; i++)
        st.d55e[i] = 0xAAu;
    st.room.story[0][0] = 'L';       /* d55e[0] = 0, the rest 0x92 */
    (void)bld_dispatch_state(NULL, 0x1Bu, &st);
    ok = st.d55e[0] == 0u && st.d55e[1] == 0x92u &&
         st.d55e[2] == 0x92u && st.d55e[3] == 0x92u;
    for (i = BLD_ACTIVE_D55E; i < BLD_D55E_CAP; i++)
        ok = ok && st.d55e[i] == 0xAAu;
    if (check(ok, "bld rosterW1: 1B writes 4 d55e only"))
        return 1;

    /* Room party menu 1467:0B98: 8 stored story slots all occupied still
     * list only the active 4. */
    bld_dispd2_begin(&st, &log);
    for (i = 0; i < BLD_STORY_CAP; i++)
        bld_room_fill_slot(&st, i, "M", (u8)i, 0u, 0x40u);
    (void)bld_dispatch_state(NULL, 0x22u, &st);
    if (check(st.menu17_rows == BLD_ACTIVE_STORY && st.room.cur_story == 0u,
              "bld rosterW1: party menu active 4")) return 1;

    /* Count 0x0E and picker 0x0D walk only 8 unit records. */
    bld_state_reset(&st);
    memset(rec, 0, sizeof rec);
    rec[0] = 0x01u;
    (void)bld_unit_set(&st, BLD_ACTIVE_UNITS, rec);
    (void)bld_dispatch_state(NULL, 0x0Eu, &st);
    if (check(st.state[BLD_STATE_31A] == 0u,
              "bld rosterW1: 0E counts only 8")) return 1;
    bld_dispd2_begin(&st, &log);
    (void)bld_unit_set(&st, BLD_ACTIVE_UNITS, rec);
    (void)bld_dispatch_state(NULL, 0x0Du, &st);
    if (check(log.count == 0u && st.state[0x0E] == 0u &&
              st.menu17_rows == 1u,
              "bld rosterW1: 0D picker only 8")) return 1;

    /* --- 4. The loop-guard snapshot covers the widened storage. A
     * dispatcher that keeps changing unit 15 / story 7 / D55E 23 must not
     * look like a fixed point; with no change the same walk halts LOOP. */
    if (check(bld_rw1_loop_run(0u) == BLD_HALT_LOOP,
              "bld rosterW1: snapshot control")) return 1;
    if (check(bld_rw1_loop_run(1u) == BLD_ERR_STEPS,
              "bld rosterW1: snapshot unit 15")) return 1;
    if (check(bld_rw1_loop_run(2u) == BLD_ERR_STEPS,
              "bld rosterW1: snapshot story 7")) return 1;
    if (check(bld_rw1_loop_run(3u) == BLD_ERR_STEPS,
              "bld rosterW1: snapshot d55e 23")) return 1;

    /* --- 5. The 26 pinned BLD replays are unchanged (the helper re-runs
     * them silently; 2 = no original/bld, already skipped by group bld). */
    if (check(bld_replay_pins(0) != 1, "bld rosterW1: 26 replay pins"))
        return 1;

    return 0;
}

/* --- Phase B BLD 11B8:104E party generation (F5 case 0x1E) ---
 * 1CD3:0ED2 -> 11B8:104E (EXE file 0xDFCE), verified against
 * UNBTECH_11B8.asm 104E..136D 2026-12-19: prefix record/party staging, the
 * 24-slot clears, 3 base draws and per generated unit 6 record draws +
 * 0800:19DD 2D6 (C615, C623 = 10*C615) + one %8 draw (C61F). The tail
 * 183B:000A(0xFFFF) is delegated as BLD_UI_183B_000A with no RNG here. --- */

/* Snap walk mutation: bump one 11B8:104E staging field per dispatch visit.
 * A BldSnap that omitted it would look like a fixed point on the next F9. */
static u8 s_104e_mut;

static int bld_104e_mut_cb(void *ctx, u8 case_id, BldState *st)
{
    (void)ctx;
    (void)case_id;
    if (!st)
        return 0;
    switch (s_104e_mut) {
    case 1u: st->pos_393c[BLD_SPAWN_N - 1u]++; break;
    case 2u: st->pos_406a[BLD_SPAWN_N - 1u]++; break;
    case 3u: st->pos_4036[BLD_SPAWN_N - 1u]++; break;
    case 4u: st->pos_4004[BLD_SPAWN_N - 1u]++; break;
    case 5u: st->pos_407a[BLD_SPAWN_N - 1u]++; break;
    case 6u: st->pos_4014[BLD_SPAWN_N - 1u]++; break;
    case 7u: st->pos_4046[BLD_SPAWN_N - 1u]++; break;
    case 8u: st->stream_0216[BLD_SPAWN_N - 1u][0]++; break;
    case 9u: st->stream_0216[BLD_SPAWN_N - 1u][1]++; break;
    case 10u: st->pos_40a2[BLD_SPAWN_N - 1u]++; break;
    case 11u: st->pos_3928[BLD_SPAWN_N - 1u]++; break;
    case 12u: st->pos_3974[BLD_SPAWN_N - 1u]++; break;
    case 13u: st->pos_4074++; break;
    case 14u: st->pos_4072++; break;
    case 15u: st->pos_3999++; break;
    case 16u: st->pos_3998++; break;
    default: break;
    }
    return 0;
}

static BldStatus bld_104e_loop_run(u8 mut)
{
    s_104e_mut = mut;
    return bld_loop_cb_run(bld_104e_mut_cb);
}

static int selftest_bld_104e(void)
{
    BldState st;
    BldLink lk;
    BldRngSeq rs;
    static TwEvLog log;
    /* 23 draws: 3 base (xbase 0xA72, ybase 0x805E, bound 0xA = 2 units);
     * unit 8 = 6 record + 1D6(7 rejected, 2) + 1D6(6 rejected, 5) + %8;
     * unit 9 = 6 record + 1D6(0) + 1D6(0) + %8. */
    static const u8 seq2[] = {
        2u, 3u, 0u,
        0u, 1u, 0u, 1u, 1u, 0u, 7u, 2u, 6u, 5u, 11u,
        1u, 1u, 1u, 1u, 1u, 1u, 0u, 0u, 9u
    };
    unsigned i;
    int ok;

    /* --- 1. Prefix staging + 2-unit generation from a staged sequence:
     * record 1 image, slot 4 (all D452 bytes non-FF) with the D456 alias,
     * template copy, 24-slot clears, position copy and exact draw count. */
    bld_dispd2_begin(&st, &log);
    st.units[BLD_UNIT_STRIDE + 0x0Au] = 0x5Au; /* record 1 +0xA untouched */
    st.d55e[5] = 0x77u;                        /* D563 = D55E+5 cleared */
    for (i = 0; i < BLD_POS_RECS; i++) {
        st.pos_save_x[i] = (u16)(0x100u + i);
        st.pos_save_y[i] = (u16)(0x200u + i);
        st.pos_rec[i].w4 = 0x44u;
        st.pos_rec[i].w6 = 0x66u;
        st.pos_rec[i].b8 = 0x88u;
        st.pos_rec[i].b9 = 0x99u;
    }
    for (i = BLD_ACTIVE_STORY; i < BLD_STORY_CAP; i++)
        st.room.story[i][0] = 0x11u;
    for (i = BLD_ACTIVE_UNITS; i < BLD_UNIT_CAP; i++)
        st.units[i * BLD_UNIT_STRIDE] = 0x22u;
    for (i = 0; i < BLD_SPAWN_N; i++) {
        st.pos_393c[i] = 0xAAAAu;
        st.pos_406a[i] = 0xAAAAu;
        st.pos_4036[i] = 0xBBBBu;
        st.pos_4004[i] = 0xBBBBu;
    }
    st.pos_4074 = 0x99u;
    st.pos_4072 = 0x99u;
    st.pos_3999 = 1u;
    st.pos_3998 = 1u;
    hosp_link(&st, &lk, &rs, seq2, sizeof seq2);
    (void)bld_dispatch_state(NULL, 0x1Eu, &st);

    if (check(log.count == 1u && log.ev[0].kind == BLD_EV_UI &&
              log.ev[0].arg0 == BLD_UI_183B_000A &&
              log.ev[0].arg1 == 0xFFFFu,
              "bld 104E: tail request")) return 1;
    if (check(lk.rng_draws == 23u && rs.calls == 23 && rs.i == sizeof seq2,
              "bld 104E: 23 staged draws")) return 1;
    if (check(st.cursor_x == 0x0A69u && st.cursor_y == 0x805Eu,
              "bld 104E: cursor")) return 1;
    {
        static const u8 rec1[BLD_UNIT_STRIDE] = {
            0x01u, 0x0Cu, 0x09u, 0x08u, 0x01u, 0x03u, 0x02u, 0x04u, 0x04u,
            0x01u, 0x5Au, 0x07u, 0x08u, 0x00u, 0x00u, 0x78u, 0x00u
        };
        const u8 *r = bld_unit_record(&st, 1u);
        if (check(r != NULL && memcmp(r, rec1, sizeof rec1) == 0,
                  "bld 104E: record 1 image")) return 1;
    }
    if (check(st.unit_id_counter == 0x43u && st.d55e[5] == 0u &&
              st.d55e[4] == 0x92u,
              "bld 104E: slot 4 alias + D563")) return 1;
    if (check(bld_fnv(st.room.story[4], BLD_STORY_STRIDE) == 0x5248ffeeu &&
              st.room.story[4][0] == 0xFFu &&
              st.room.story[4][0x79] == 1u &&
              st.room.story[4][0x7A] == 0xFFu &&
              st.room.story[4][0x7B] == 3u,
              "bld 104E: commando template")) return 1;

    ok = st.room.story[5][0] == 0xFFu && st.room.story[6][0] == 0xFFu &&
         st.room.story[7][0] == 0xFFu;
    for (i = BLD_ACTIVE_UNITS + 2u; i < BLD_UNIT_CAP; i++) /* 8/9 spawn */
        ok = ok && st.units[i * BLD_UNIT_STRIDE] == 0xFFu;
    for (i = 0; i < BLD_SPAWN_N; i++)
        ok = ok && st.pos_393c[i] == 0u && st.pos_406a[i] == 0u &&
             st.pos_4036[i] == 0xFFFFu && st.pos_4004[i] == 0xFFFFu;
    ok = ok && st.pos_4074 == 1u && st.pos_4072 == 1u &&
         st.pos_3999 == 0u && st.pos_3998 == 0u;
    if (check(ok, "bld 104E: 24-slot clears")) return 1;

    ok = 1;
    for (i = 0; i < BLD_POS_RECS; i++)
        ok = ok && st.pos_rec[i].x == (u16)(0x100u + i) &&
             st.pos_rec[i].y == (u16)(0x200u + i) &&
             st.pos_rec[i].w4 == 0x44u && st.pos_rec[i].w6 == 0x66u &&
             st.pos_rec[i].b8 == 0x88u && st.pos_rec[i].b9 == 0x99u;
    if (check(ok, "bld 104E: position copy")) return 1;

    ok = st.units[8u * BLD_UNIT_STRIDE] == 0u &&
         st.units[8u * BLD_UNIT_STRIDE + 0x0Cu] == 8u &&
         st.units[8u * BLD_UNIT_STRIDE + 0x01u] == 9u &&
         st.units[8u * BLD_UNIT_STRIDE + 0x0Fu] == 90u &&
         st.units[8u * BLD_UNIT_STRIDE + 0x0Bu] == 3u &&
         st.d55e[16] == 0xFEu && st.d55e[17] == 0xFEu &&
         st.d55e[18] == 0u &&
         st.pos_40a2[8] == 0x1Cu && st.pos_3928[8] == 6u &&
         st.pos_3974[8] == 6u && st.pos_407a[8] == 1u &&
         st.stream_0216[8][0] == 0x02E0u &&
         st.stream_0216[8][1] == 0x2FE8u &&
         st.pos_4014[8] == 0xA72u && st.pos_4046[8] == 0x805Fu;
    for (i = 0; i < 6u; i++)
        ok = ok && st.units[8u * BLD_UNIT_STRIDE + 4u + i] ==
                   (i == 1u || i == 3u || i == 4u ? 1u : 0u);
    ok = ok && st.units[9u * BLD_UNIT_STRIDE + 0x01u] == 2u &&
         st.units[9u * BLD_UNIT_STRIDE + 0x0Fu] == 20u &&
         st.units[9u * BLD_UNIT_STRIDE + 0x0Bu] == 1u &&
         st.pos_4014[9] == 0xA73u && st.pos_4046[9] == 0x805Fu &&
         st.units[10u * BLD_UNIT_STRIDE] == 0xFFu; /* bound stops at 10 */
    for (i = 0; i < 6u; i++)
        ok = ok && st.units[9u * BLD_UNIT_STRIDE + 4u + i] == 1u;
    if (check(ok, "bld 104E: generated unit fields")) return 1;

    /* --- 2. Maximum bound: third base draw & 3 = 3 -> bound 0xD, five
     * generated units, 3 + 5*9 = 48 draws; slot 12 generated, 13 not. */
    {
        static const u8 seqmax[] = { 0u, 0u, 3u };
        bld_dispd2_begin(&st, &log);
        hosp_link(&st, &lk, &rs, seqmax, sizeof seqmax);
        (void)bld_dispatch_state(NULL, 0x1Eu, &st);
        if (check(lk.rng_draws == 48u && rs.calls == 48 &&
                  st.units[12u * BLD_UNIT_STRIDE] == 0u &&
                  st.units[13u * BLD_UNIT_STRIDE] == 0xFFu &&
                  st.d55e[20] == 0xFEu && st.d55e[21] == 0u &&
                  st.pos_4014[10] == 0xA74u && st.pos_4046[10] == 0x805Eu &&
                  st.pos_4014[11] == 0xA72u && st.pos_4046[11] == 0x805Fu &&
                  st.pos_4014[12] == 0xA73u &&
                  st.pos_4046[12] == 0x805Fu,
                  "bld 104E: max bound 5 units")) return 1;
    }

    /* --- 3. Slot search: first D452 == FF; slot < 4 keeps the incremented
     * counter and writes stored[slot]; all non-FF falls through to slot 4
     * where D452[4] aliases D456 (0x43 overwrites the post-increment). */
    bld_dispd2_begin(&st, &log);
    for (i = 0; i < BLD_ACTIVE_STORY; i++)
        st.room.stored[i] = 0xFFu;
    st.unit_id_counter = 5u;
    hosp_link(&st, &lk, &rs, NULL, 0u);
    (void)bld_dispatch_state(NULL, 0x1Eu, &st);
    if (check(st.room.stored[0] == 0x43u && st.unit_id_counter == 6u &&
              st.room.story[0][0] == 0xFFu &&
              st.room.story[0][0x79] == 1u &&
              bld_fnv(st.room.story[0], BLD_STORY_STRIDE) == 0x5248ffeeu &&
              st.d55e[0] == 0x92u && st.room.story[1][1] == 0u,
              "bld 104E: first FF slot 0")) return 1;

    bld_dispd2_begin(&st, &log);
    st.room.stored[0] = 0xAAu;
    st.room.stored[1] = 0xFFu;
    st.room.stored[2] = 0xFFu;
    st.room.stored[3] = 0xFFu;
    hosp_link(&st, &lk, &rs, NULL, 0u);
    (void)bld_dispatch_state(NULL, 0x1Eu, &st);
    if (check(st.room.stored[1] == 0x43u && st.room.stored[2] == 0xFFu &&
              st.room.story[1][0] == 0xFFu && st.room.story[1][0x79] == 1u &&
              st.d55e[1] == 0x92u,
              "bld 104E: first FF slot 1")) return 1;

    bld_dispd2_begin(&st, &log);
    st.room.stored[0] = 0xAAu;
    st.room.stored[1] = 0xBBu;
    st.room.stored[2] = 0xCCu;
    st.room.stored[3] = 0xDDu;
    st.unit_id_counter = 5u;
    hosp_link(&st, &lk, &rs, NULL, 0u);
    (void)bld_dispatch_state(NULL, 0x1Eu, &st);
    if (check(st.unit_id_counter == 0x43u &&
              st.room.stored[0] == 0xAAu && st.room.stored[3] == 0xDDu &&
              bld_fnv(st.room.story[4], BLD_STORY_STRIDE) == 0x5248ffeeu &&
              st.d55e[4] == 0x92u,
              "bld 104E: slot 4 D456 alias")) return 1;

    /* --- 4. Loop-guard snapshot covers every new staging field. */
    if (check(bld_104e_loop_run(0u) == BLD_HALT_LOOP,
              "bld 104E: snapshot control")) return 1;
    for (i = 1u; i <= 16u; i++)
        if (check(bld_104e_loop_run((u8)i) == BLD_ERR_STEPS,
                  "bld 104E: snapshot fields")) return 1;

    /* --- 5. The 26 pinned BLD replays are unchanged. */
    if (check(bld_replay_pins(0) != 1, "bld 104E: 26 replay pins"))
        return 1;

    return 0;
}

/* --- M4.2a: BLD/UI helper bodies, presentation staging and contracts.
 * In-code vectors for 11B8:137F/1441 staging, 11B8:152F, 11B8:1762,
 * 1467:0002 modes, 1543:0CDE erase geometry, 135D:0004 tail writes and
 * 183B:000A host dispatch. --- */
typedef struct {
    int arg;
    int calls;
    int ret;
} BldHelpersCbt;

static int bld_helpers_combat_cb(void *ctx, BldState *st, int arg)
{
    BldHelpersCbt *c = (BldHelpersCbt *)ctx;
    c->calls++;
    c->arg = arg;
    (void)st;
    return c->ret;
}

static unsigned bld_helpers_ev_count(const TwEvLog *log, BldEventKind kind,
                                     u16 arg0)
{
    unsigned n = 0, i;
    for (i = 0; i < log->count; i++)
        if (log->ev[i].kind == kind && log->ev[i].arg0 == arg0)
            n++;
    return n;
}

static int selftest_bld_helpers(void)
{
    BldState st;
    BldLink lk;
    BldRngSeq rs;
    BldKeySrc ks;
    BldMenuSel msel;
    BldHelpersCbt cbt;
    static TwEvLog log;
    unsigned i;
    int ok;

    /* --- 1. 11B8:137F/1441 staging writes: one draw & 3 selects the
     * constant header/footer writes, 1441 draws one & 3 | 0x40 per cell.
     * Value 3 is SEVEN cells (bx = 4..0x34 step 8), corrected from the
     * old 0/5/10/5 audit. Value 2 fills the 24-entry ledger exactly. --- */
    {
        static const u8 rngv[4][16] = {
            { 0u, 0u },
            { 0u, 1u, 1u, 1u, 1u, 1u, 1u },
            { 0u, 2u, 2u, 2u, 2u, 2u, 2u, 2u, 2u, 2u, 2u, 2u },
            { 0u, 3u, 3u, 3u, 3u, 3u, 3u, 3u, 3u }
        };
        static const unsigned want_draws[4] = { 2u, 7u, 12u, 9u };
        static const unsigned want_stage[4] = { 0u, 14u, 24u, 18u };
        for (i = 0; i < 4u; i++) {
            bld_dispd2_begin(&st, &log);
            hosp_link(&st, &lk, &rs, rngv[i], sizeof rngv[i]);
            (void)bld_dispatch_state(NULL, 0x23u, &st);
            if (check(lk.rng_draws == want_draws[i] &&
                      st.arena_render_10 == (u16)i &&
                      st.arena_stage_n == want_stage[i],
                      "helpers: 137F/1441 draws+stage")) return 1;
        }
        /* Exact ledger for value 1: 137F constants then 1441 header,
         * five drawn cells and trailer. */
        bld_dispd2_begin(&st, &log);
        hosp_link(&st, &lk, &rs, rngv[1], sizeof rngv[1]);
        (void)bld_dispatch_state(NULL, 0x23u, &st);
        ok = st.arena_stage_off[0] == 0x1C8Fu &&
             st.arena_stage_val[0] == 0x6Fu &&
             st.arena_stage_off[1] == 0x1C90u &&
             st.arena_stage_val[1] == 0x6Au &&
             st.arena_stage_off[5] == 0x1C94u &&
             st.arena_stage_off[6] == 0x1CCDu &&
             st.arena_stage_val[6] == 0x70u &&
             st.arena_stage_off[7] == 0x1C8Fu &&
             st.arena_stage_val[7] == 0x43u &&
             st.arena_stage_off[8] == 0x1C90u &&
             st.arena_stage_val[8] == 0x41u &&
             st.arena_stage_off[13] == 0x1CCDu &&
             st.arena_stage_val[13] == 0x42u;
        if (check(ok, "helpers: 137F/1441 ledger bytes")) return 1;
    }

    /* --- 2. 1467:0002 modes (F5 0x27 arg 1 / 0x1B arg 0). --- */
    bld_dispc_begin(&st, &log);
    st.units[0] = 0x11u;
    st.room.story[0][0] = 0x41u;
    st.room.story[0][0x79] = 0x55u;
    st.room.story[0][0x7A] = 0x66u;
    st.text_y = 0x0Du;
    (void)bld_dispatch_state(NULL, 0x27u, &st);
    ok = 1;
    for (i = 0; i < BLD_ACTIVE_UNITS; i++)
        ok = ok && st.units[i * BLD_UNIT_STRIDE + 0x0C] == 8u;
    for (i = 0; i < BLD_ACTIVE_STORY; i++)
        ok = ok && st.room.story[i][0x79] == 0xFFu &&
             st.room.story[i][0x7A] == 0xFFu;
    ok = ok && st.menu17_top == 0x0Du && st.menu17_rows == 2u &&
         st.text_y == 0x0Au && log.count == 1u &&
         log.ev[0].arg0 == BLD_UI_1467_0002 && log.ev[0].arg1 == 1u;
    if (check(ok, "helpers: 1467 arg1 reset")) return 1;

    bld_dispc_begin(&st, &log);
    st.units[0] = 0x11u;
    st.units[2 * BLD_UNIT_STRIDE] = 0x22u;
    st.room.story[0][0] = 0x41u;
    st.room.story[0][0x79] = 2u;
    st.room.story[0][0x7A] = 0xFFu;
    st.room.story[1][0] = 0x42u;
    st.room.story[1][0x79] = 0xFFu;
    st.room.story[1][0x7A] = 3u;
    st.text_y = 0x0Bu;
    (void)bld_dispatch_state(NULL, 0x1Bu, &st);
    if (check(st.units[2 * BLD_UNIT_STRIDE + 0x0C] == 0u &&
              st.units[3 * BLD_UNIT_STRIDE + 0x0C] == 1u &&
              st.units[0] == 0x11u &&
              st.menu17_top == 0x0Bu && st.menu17_rows == 3u &&
              st.text_y == 0x0Au &&
              log.ev[0].arg0 == BLD_UI_1467_0002 &&
              log.ev[0].arg1 == 0u,
              "helpers: 1467 arg0 rebuild")) return 1;

    /* --- 2b. 11B8:152F: party save/clear, cursor pair, 0629(9) request,
     * restore, then the STINGER template for the first empty slot when
     * [014A] != 0. [54F2]:03EA identity is inferred from the verified
     * 0x2F0 template array; the 0x7D bytes are checked against the EXE. */
    bld_dispc_begin(&st, &log);
    st.w014a = 1u;
    st.room.story[0][0] = 0x41u;
    st.room.story[1][0] = 0x42u;
    st.room.story[1][0x79] = 2u;
    st.units[BLD_UNIT_STRIDE] = 0x33u;
    (void)bld_dispatch_state(NULL, 0x28u, &st);
    /* story 0/1 were occupied, 2/3 empty: the first empty slot (2) gets the
     * template and the original's i=5/inc/exit quirk stops there. */
    if (check(st.room.story[0][0] == 0x41u &&
              st.room.story[1][0] == 0x42u &&
              st.room.story[2][0] == 'S' &&
              st.room.story[2][1] == 'T' &&
              st.room.story[3][0] == 0xFFu &&
              st.room.stored[0] == 0xFFu &&
              st.units[BLD_UNIT_STRIDE] == 0x33u &&
              st.cursor_x == 0xD00u && st.cursor_y == 0x7014u &&
              bld_fnv(st.room.story[2], BLD_STORY_STRIDE) == 0xCAC424B6u,
              "helpers: 152F STINGER template")) return 1;
    {
        FILE *tf = open_repo_file("original/exe/UNBTECH.exe");
        if (!tf) {
            selftest_skip("helpers STINGER bytes", "original/exe/UNBTECH.exe");
        } else {
            u8 tpl[BLD_STORY_STRIDE];
            int ok2;
            ok2 = fseek(tf, 0x2B66AL, SEEK_SET) == 0 &&
                  fread(tpl, 1, sizeof tpl, tf) == sizeof tpl;
            fclose(tf);
            if (check(ok2 && memcmp(tpl, st.room.story[2],
                                    sizeof tpl) == 0,
                      "helpers: STINGER EXE bytes")) return 1;
        }
    }

    /* --- 3. 11B8:1762 ammo purchase: LRM5 (0x1A) costs 0x0A per round
     * (DS:0x2046[0x1A] = DS:0x2060); capacity = story[0x6B] - story[0x27+i]. --- */
    bld_dispc_begin(&st, &log);
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = '3';
    ks.keys[1] = 0x0D;
    ks.nkeys = 2u;
    ks.fill = -1;
    lk.key_read = bld_key_read_cb;
    lk.key_ctx = &ks;
    st.link = &lk;
    st.room.story[0][0] = 0x41u;
    st.room.story[0][0x33] = 0x1Au;       /* weapon slot 0: LRM5 */
    st.room.story[0][0x27] = 2u;          /* rounds owned */
    st.room.story[0][0x6B] = 10u;         /* capacity ceiling */
    st.credits = 300u;
    (void)bld_dispatch_state(NULL, 0x2Cu, &st);
    if (check(st.credits == 270u && st.room.story[0][0x27] == 5u &&
              st.party_cur_story == 0u &&
              bld_helpers_ev_count(&log, BLD_EV_PRINT,
                                   BLD_PRINT_AMMO_TEXT) >= 1u,
              "helpers: 1762 buys until money runs out")) return 1;

    bld_dispc_begin(&st, &log);
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = '9';
    ks.keys[1] = '9';
    ks.keys[2] = 0x0D;
    ks.nkeys = 3u;
    ks.fill = -1;
    lk.key_read = bld_key_read_cb;
    lk.key_ctx = &ks;
    st.link = &lk;
    st.room.story[0][0] = 0x41u;
    st.room.story[0][0x33] = 0x1Au;
    st.room.story[0][0x27] = 2u;
    st.room.story[0][0x6B] = 10u;
    st.credits = 5000u;
    (void)bld_dispatch_state(NULL, 0x2Cu, &st);
    /* qty 99 > capacity 8: buys exactly 8 rounds at 10 = 80. */
    if (check(st.credits == 4920u && st.room.story[0][0x27] == 10u,
              "helpers: 1762 capacity clamp")) return 1;

    /* The price bytes are DS:0x2046[0x18..0x20] (file 0x3C20E), inside the
     * damaged-weapon message text: verify the embedded table vs the EXE. */
    {
        static const u8 want_price[9] = {
            0x2Eu, 0x00u, 0x0Au, 0x0Fu, 0x19u, 0x1Eu, 0x1Eu, 0x3Cu, 0x50u
        };
        FILE *pf = open_repo_file("original/exe/UNBTECH.exe");
        if (!pf) {
            selftest_skip("helpers ammo price bytes",
                          "original/exe/UNBTECH.exe");
        } else {
            u8 got[9];
            int okp = fseek(pf, 0x3C20EL, SEEK_SET) == 0 &&
                      fread(got, 1, sizeof got, pf) == sizeof got;
            fclose(pf);
            if (check(okp && memcmp(got, want_price, sizeof got) == 0,
                      "helpers: 1762 price EXE bytes")) return 1;
        }
    }

    /* --- 4. 1543:0CDE erase geometry: x1=(39A0+3748)<<3,
     * y1=(39A4+374E)<<3, x2=((39A0+3990)<<3)-1, y2=y1+7. --- */
    bld_dispc_begin(&st, &log);
    memset(&lk, 0, sizeof lk);
    memset(&ks, 0, sizeof ks);
    ks.keys[0] = '5';
    ks.keys[1] = 0x0D;
    ks.nkeys = 2u;
    ks.fill = -1;
    lk.key_read = bld_key_read_cb;
    lk.key_ctx = &ks;
    st.link = &lk;
    st.num_col_base = 1u;
    st.num_row_base = 2u;
    st.num_width = 5u;
    st.text_x = 3u;
    st.text_y = 4u;
    if (check(bld_number_input(&st) == 5u &&
              st.num_rect_x1 == 32u && st.num_rect_y1 == 48u &&
              st.num_rect_x2 == 47u && st.num_rect_y2 == 55u,
              "helpers: 0CDE geometry")) return 1;
    /* Buffer print events: "0" then the accepted digit. */
    {
        unsigned nbuf = 0;
        int first0 = 0, second5 = 0;
        for (i = 0; i < log.count; i++) {
            if (log.ev[i].kind == BLD_EV_PRINT &&
                log.ev[i].arg0 == BLD_PRINT_NUM_EDIT_BUF) {
                if (nbuf == 0u && strcmp(log.text[i], "0") == 0)
                    first0 = 1;
                if (nbuf == 1u && strcmp(log.text[i], "5") == 0)
                    second5 = 1;
                nbuf++;
            }
        }
        if (check(nbuf == 2u && first0 && second5,
                  "helpers: 0CDE buffer prints")) return 1;
    }

    /* --- 5. 135D:0004 tail provable writes (w4fbc, 3988, C620). --- */
    bld_dispc_begin(&st, &log);
    st.entry_index = 0x14u;
    st.state[0x36] = 1u;                /* D342 != 0 */
    st.room.story[0][0] = 0x41u;
    st.units[0] = 0x33u;
    bld_outer_cleanup(&st);
    if (check(st.w4fbc == 1u && st.pos_3988 == 2u &&
              st.units[0x0C] == 8u && st.units[1 * BLD_UNIT_STRIDE + 0x0C] == 8u &&
              st.cursor_x == 0x0C06u && st.cursor_y == 0xC07Eu &&
              st.story_saved_3248[0] == 0x41u &&
              st.room.story[0][0] == 0xFFu &&
              st.d118[0][0] == 0u && st.outer_135d_calls == 1u,
              "helpers: 135D tail writes")) return 1;

    /* --- 6. 183B:000A host dispatch from the 11B8:104E tail. --- */
    bld_dispc_begin(&st, &log);
    memset(&lk, 0, sizeof lk);
    memset(&cbt, 0, sizeof cbt);
    lk.combat_setup = bld_helpers_combat_cb;
    lk.combat_setup_ctx = &cbt;
    st.link = &lk;
    (void)bld_dispatch_state(NULL, 0x1Eu, &st);
    if (check(cbt.calls == 1 && cbt.arg == -1 &&
              st.battle_setup_arg == 0xFFFFu &&
              st.battle_setup_calls == 1u &&
              bld_helpers_ev_count(&log, BLD_EV_UI,
                                   BLD_UI_183B_000A) == 0u,
              "helpers: 183B host call")) return 1;
    bld_dispc_begin(&st, &log);
    memset(&lk, 0, sizeof lk);
    cbt.calls = 0;
    cbt.ret = 1;
    lk.combat_setup = bld_helpers_combat_cb;
    lk.combat_setup_ctx = &cbt;
    st.link = &lk;
    if (check(bld_dispatch_state(NULL, 0x1Eu, &st) == 1 &&
              cbt.calls == 1,
              "helpers: 183B host yield")) return 1;
    bld_dispc_begin(&st, &log);
    (void)bld_dispatch_state(NULL, 0x1Eu, &st);
    if (check(bld_helpers_ev_count(&log, BLD_EV_UI,
                                   BLD_UI_183B_000A) == 1u &&
              st.battle_setup_calls == 1u,
              "helpers: 183B legacy request")) return 1;

    /* --- 7. 0FDC:17B9 building-talk contract (F5 0x0C). --- */
    {
        /* Nobody in the group: count == 0 -> print + one key wait. */
        bld_dispc_begin(&st, &log);
        memset(&lk, 0, sizeof lk);
        memset(&ks, 0, sizeof ks);
        ks.keys[0] = 0x20;
        ks.nkeys = 1u;
        ks.fill = -1;
        lk.key_read = bld_key_read_cb;
        lk.key_ctx = &ks;
        st.link = &lk;
        st.state[0x0D] = 1u;              /* D319 */
        st.map4602[0] = 1u;
        if (check(bld_dispatch_state(NULL, 0x0Cu, &st) == 0 &&
                  bld_helpers_ev_count(&log, BLD_EV_PRINT,
                                       BLD_PRINT_NOBODY_INTERESTED) == 1u &&
                  ks.reads == 1,
                  "helpers: 0C nobody + keywait")) return 1;

        /* Special: D339 != 0, last active group 7, sel 0, flags[0].
         * No clear and no key wait. */
        bld_dispc_begin(&st, &log);
        memset(&lk, 0, sizeof lk);
        memset(&ks, 0, sizeof ks);
        ks.fill = -1;
        lk.key_read = bld_key_read_cb;
        lk.key_ctx = &ks;
        st.link = &lk;
        st.state[0x0D] = 1u;
        st.state[0x2D] = 1u;              /* D339 */
        st.map4602[0] = 1u;
        st.pos_rec[0].b9 = 1u;
        st.pos_rec[0].b8 = (u8)((0u << 4) | 2u);  /* matched group 0 */
        st.pos_rec[1].b9 = 1u;
        st.pos_rec[1].b8 = (u8)((7u << 4) | 3u);  /* last active group 7 */
        st.menu_cb = bld_menu_sel;
        st.cb_ctx = &msel;
        msel.idx = 0;
        msel.calls = 0;
        (void)bld_dispatch_state(NULL, 0x0Cu, &st);
        /* The routine's own initial 1E56:0388 is one CLEAR; the special
         * path returns before the second one. */
        if (check(st.state[0x2E] == 1u && st.pos_rec[0].b9 == 0u &&
                  bld_helpers_ev_count(&log, BLD_EV_CLEAR, 0u) == 1u &&
                  ks.reads == 0,
                  "helpers: 0C special no second clear")) return 1;

        /* Bump path: D310 != 0 -> one raw draw & 7 + print + key wait. */
        bld_dispc_begin(&st, &log);
        memset(&lk, 0, sizeof lk);
        memset(&ks, 0, sizeof ks);
        {
            static const u8 rngb[1] = { 5u };
            hosp_link(&st, &lk, &rs, rngb, 1u);
        }
        ks.keys[0] = 0x20;
        ks.nkeys = 1u;
        ks.fill = -1;
        lk.key_read = bld_key_read_cb;
        lk.key_ctx = &ks;
        st.link = &lk;
        st.state[0x04] = 1u;              /* D310 */
        st.state[0x0D] = 1u;
        st.map4602[0] = 1u;
        st.pos_rec[0].b9 = 1u;
        st.pos_rec[0].b8 = (u8)((0u << 4) | 2u);
        st.menu_cb = bld_menu_sel;
        st.cb_ctx = &msel;
        msel.idx = 0;
        (void)bld_dispatch_state(NULL, 0x0Cu, &st);
        if (check(lk.rng_draws == 1u && ks.reads == 1 &&
                  bld_helpers_ev_count(&log, BLD_EV_PRINT,
                                       BLD_PRINT_BUMP) == 1u &&
                  bld_helpers_ev_count(&log, BLD_EV_CLEAR, 0u) == 2u &&
                  st.state[0x2E] == 0u,
                  "helpers: 0C bump draw")) return 1;

        /* Cancel row: sel == count -> no clear, no D33A write, no wait. */
        bld_dispc_begin(&st, &log);
        memset(&lk, 0, sizeof lk);
        memset(&ks, 0, sizeof ks);
        ks.fill = -1;
        lk.key_read = bld_key_read_cb;
        lk.key_ctx = &ks;
        st.link = &lk;
        st.state[0x0D] = 1u;
        st.state[0x2E] = 0x77u;
        st.map4602[0] = 1u;
        st.pos_rec[0].b9 = 1u;
        st.pos_rec[0].b8 = (u8)((0u << 4) | 2u);
        st.menu_cb = bld_menu_sel;
        st.cb_ctx = &msel;
        msel.idx = 1;                    /* count == 1 */
        (void)bld_dispatch_state(NULL, 0x0Cu, &st);
        if (check(st.state[0x2E] == 0x77u &&
                  bld_helpers_ev_count(&log, BLD_EV_CLEAR, 0u) == 1u &&
                  ks.reads == 0,
                  "helpers: 0C cancel row")) return 1;
    }

    return 0;
}
/* --- M4.2b group 54 helpers (file scope: C has no nested functions) --- */
typedef struct {
    u8 k[16];
    unsigned n;
} M42bRec;

typedef struct {
    int keys[8];
    unsigned n, i;
    int fill;   /* returned when exhausted (<0 = no key) */
} M42bKeys;

/* One context serves both key source callbacks and the demo recorder store
 * (BldLink has a single key_ctx). */
typedef struct {
    M42bKeys keys;
    M42bRec rec;
    int pendings;   /* [0152] sets observed */
} M42bKeyCtx;

static void m42b_record(void *ctx, u8 key)
{
    M42bRec *r = &((M42bKeyCtx *)ctx)->rec;
    if (r->n < sizeof r->k)
        r->k[r->n] = key;
    r->n++;
}

static int m42b_key_read(void *ctx)
{
    M42bKeys *k = &((M42bKeyCtx *)ctx)->keys;
    if (k->i < k->n)
        return k->keys[k->i++];
    return k->fill;
}

static int m42b_key_ready(void *ctx)
{
    M42bKeys *k = &((M42bKeyCtx *)ctx)->keys;
    return k->i < k->n || k->fill >= 0;
}

static void m42b_key_pending(void *ctx)
{
    ((M42bKeyCtx *)ctx)->pendings++;
}

typedef struct {
    int cue;
    int count;
    int calls;
    u16 divisor[8];
} M42bCue;

static M42bCue s_m42b_cue;

static void m42b_cue_cb(void *user, int cue, const AudioTone *tones, int count)
{
    M42bCue *c = (M42bCue *)user;
    int i;
    c->calls++;
    c->cue = cue;
    c->count = count;
    for (i = 0; i < count && i < 8; i++)
        c->divisor[i] = tones[i].divisor;
}

static unsigned s_m42b_sink_n;

static void m42b_sink(void *ctx, const BldEvent *ev)
{
    (void)ctx;
    (void)ev;
    s_m42b_sink_n++;
}

/* Counts calls and waits: the first `waits` dispatch calls return 1. */
static int s_m42b_calls;
static int s_m42b_waits;
static u8 s_m42b_last_case;

static int bld_m42b_dispatch(void *ctx, u8 case_id, BldState *st)
{
    (void)ctx;
    s_m42b_calls++;
    s_m42b_last_case = case_id;
    (void)bld_dispatch_state(NULL, case_id, st);
    if (s_m42b_waits > 0) {
        s_m42b_waits--;
        return 1;
    }
    return 0;
}

/* --- M4.2b BLD runtime hardening + sound hooks (group 54) ---
 * In-code: strict dispatch pause (walk + deferred post-FF outer 0x0E,
 * default auto-resume unchanged, cancel, invalid/NULL states), the 458C
 * demo key recorder with the exact 0x68('h')->0x48('H') remap, [32AC]
 * retrace phase 0/1 wait counts, and the E4/19BF sound hooks with the
 * [015C] guard. Data: the shipped DS:0x5008 cue table and the unchanged
 * THEATER/FROB replay pins (loud skip when original data is absent). */
static int selftest_bld_runtime_m42b(void)
{
    static u8 img[BLD_BASE + 8];
    static u8 wstage[BLD_BASE + 0x2400];
    static const u8 FF_ONLY[1] = { 0xFFu };
    static const u8 WAIT_FF[2] = { 0xF2u, 0xFFu };
    static const u8 KEY_FF[2] = { 0xFBu, 0xFFu };
    static const u16 SYNTH[] = {
        2, 0x3E8, 3, 1, 0, 0,       /* cue 1: simple tone */
        1, 0x1F4, 2, 1, 0, 0,       /* cue 2 */
        0
    };
    BldState st;
    BldLink lk;
    M42bKeyCtx kc;
    BldStatus s;
    int guard;

    memset(img, 0, sizeof img);

    /* ================= 1. strict dispatch pause ================= */
    loop_unstage_bld();
    if (check(loop_bld_set_dispatch_wait(1) == 0 &&
              loop_bld_dispatch_wait() == 0 &&
              loop_bld_dispatch_pending() == 0 &&
              loop_bld_dispatch_case() == -1 &&
              loop_bld_dispatch_is_outer() == 0 &&
              loop_bld_complete_dispatch(1) == 0,
              "m42b: strict unstaged invalid")) return 1;
    img[BLD_BASE + 0] = 0xF5u;
    img[BLD_BASE + 1] = 0x0Eu;
    img[BLD_BASE + 2] = 0xFFu;
    if (check(loop_stage_bld(img, BLD_BASE + 3u, 1000) == 1,
              "m42b: strict stage")) return 1;
    s_m42b_calls = 0;
    s_m42b_waits = 1;
    s_m42b_last_case = 0;
    if (check(loop_bld_set_dispatcher(bld_m42b_dispatch, NULL) == 1 &&
              loop_bld_set_dispatch_wait(1) == 1 &&
              loop_bld_dispatch_wait() == 1,
              "m42b: strict install")) return 1;
    phase_bld();
    if (check(loop_bld_dispatch_pending() == 1 &&
              loop_bld_dispatch_case() == 0x0E &&
              loop_bld_dispatch_is_outer() == 0 &&
              s_m42b_calls == 1 && s_m42b_last_case == 0x0E,
              "m42b: strict walk pending")) return 1;
    /* Repeated phase calls neither resume nor re-run the case. */
    phase_bld();
    phase_bld();
    if (check(loop_bld_dispatch_pending() == 1 && s_m42b_calls == 1,
              "m42b: strict no auto resume")) return 1;
    if (check(loop_bld_complete_dispatch(0x1234) == 1 &&
              loop_bld_dispatch_pending() == 0 &&
              loop_bld_dispatch_case() == -1 &&
              loop_bld_dispatch_result() == 0x1234 &&
              loop_bld_complete_dispatch(0) == 0,
              "m42b: strict complete once")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    if (check(!loop_bld_active() && s_m42b_calls == 1 &&
              loop_bld_dispatch_pending() == 1 &&
              loop_bld_dispatch_case() == 0x0E &&
              loop_bld_dispatch_is_outer() == 1 &&
              loop_bld_post_ff_dispatches() == 0 &&
              loop_bld_outer_runs() == 0,
              "m42b: strict outer deferred")) return 1;
    phase_bld();
    if (check(loop_bld_outer_runs() == 0 &&
              loop_bld_post_ff_dispatches() == 0,
              "m42b: strict outer blocks epilogue")) return 1;
    if (check(loop_bld_complete_dispatch(9) == 1 &&
              loop_bld_post_ff_result() == 9 &&
              loop_bld_post_ff_dispatches() == 1 &&
              loop_bld_dispatch_pending() == 0,
              "m42b: strict outer result")) return 1;
    phase_bld();
    if (check(loop_bld_outer_runs() == 1 &&
              loop_bld_post_ff_dispatches() == 1,
              "m42b: strict epilogue after complete")) return 1;
    /* Unstage resets the wait mode and pending state. */
    loop_unstage_bld();
    if (check(loop_bld_dispatch_wait() == 0 &&
              loop_bld_dispatch_pending() == 0,
              "m42b: strict reset on unstage")) return 1;

    /* Default (OFF) auto-resume is the faithful behavior: the waiting F5 is
     * resumed on the next phase call, no host completion needed. */
    if (check(loop_stage_bld(img, BLD_BASE + 3u, 1000) == 1,
              "m42b: default stage")) return 1;
    s_m42b_calls = 0;
    s_m42b_waits = 1;
    if (check(loop_bld_set_dispatcher(bld_m42b_dispatch, NULL) == 1,
              "m42b: default install")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    phase_bld(); /* deferred epilogue */
    if (check(!loop_bld_active() && s_m42b_calls == 2 &&
              loop_bld_post_ff_dispatches() == 1 &&
              loop_bld_outer_runs() == 1,
              "m42b: default auto-resume unchanged")) return 1;
    loop_unstage_bld();

    /* Cancel while a walk dispatch is pending: back to auto-resume. */
    if (check(loop_stage_bld(img, BLD_BASE + 3u, 1000) == 1,
              "m42b: cancel stage")) return 1;
    s_m42b_calls = 0;
    s_m42b_waits = 1;
    (void)loop_bld_set_dispatcher(bld_m42b_dispatch, NULL);
    (void)loop_bld_set_dispatch_wait(1);
    phase_bld();
    if (check(loop_bld_dispatch_pending() == 1 &&
              loop_bld_set_dispatch_wait(0) == 1 &&
              loop_bld_dispatch_pending() == 0,
              "m42b: cancel pending")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    if (check(!loop_bld_active() && s_m42b_calls == 2,
              "m42b: cancel resumes")) return 1;
    loop_unstage_bld();

    /* Cancel while the outer 0x0E is deferred runs it exactly once. */
    memset(img, 0, sizeof img);
    memcpy(img + BLD_BASE, FF_ONLY, sizeof FF_ONLY);
    if (check(loop_stage_bld(img, BLD_BASE + sizeof FF_ONLY, 1000) == 1,
              "m42b: outer cancel stage")) return 1;
    s_m42b_calls = 0;
    s_m42b_waits = 0;
    (void)loop_bld_set_dispatcher(bld_m42b_dispatch, NULL);
    (void)loop_bld_set_dispatch_wait(1);
    phase_bld(); /* FF text yield */
    phase_bld(); /* HALT_FF -> deferred outer */
    if (check(loop_bld_dispatch_pending() == 1 &&
              loop_bld_dispatch_is_outer() == 1 &&
              loop_bld_post_ff_dispatches() == 0,
              "m42b: outer cancel pending")) return 1;
    (void)loop_bld_set_dispatch_wait(0);
    if (check(loop_bld_dispatch_pending() == 0 &&
              loop_bld_post_ff_dispatches() == 1 && s_m42b_calls == 1,
              "m42b: outer cancel runs once")) return 1;
    loop_unstage_bld();

    /* NULL dispatcher: the outer 0x0E still resolves (bld_dispatch_state). */
    if (check(loop_stage_bld(img, BLD_BASE + sizeof FF_ONLY, 1000) == 1,
              "m42b: null dispatcher stage")) return 1;
    (void)loop_bld_set_dispatch_wait(1);
    phase_bld();
    phase_bld();
    if (check(loop_bld_dispatch_pending() == 1 &&
              loop_bld_dispatch_is_outer() == 1 &&
              loop_bld_complete_dispatch(3) == 1 &&
              loop_bld_post_ff_result() == 3,
              "m42b: null dispatcher outer")) return 1;
    loop_unstage_bld();

    /* Deterministic twice: identical script/staging -> identical text and
     * trace (no hidden state in the new wait/recorder paths). */
    {
        unsigned long tf1, rf1, tf2, rf2;
        size_t tl1, rl1;
        s_m42b_waits = 0;
        bld_state_reset(&st);
        st.dispatch_cb = bld_m42b_dispatch;
        s = bld_run(img, BLD_BASE + sizeof FF_ONLY, &st, 1000);
        tl1 = st.text_len;
        rl1 = st.trace_len;
        tf1 = bld_fnv((const u8 *)st.text, st.text_len);
        rf1 = bld_fnv((const u8 *)st.trace, st.trace_len);
        if (check(s == BLD_HALT_FF, "m42b: twice first run")) return 1;
        bld_state_reset(&st);
        st.dispatch_cb = bld_m42b_dispatch;
        s = bld_run(img, BLD_BASE + sizeof FF_ONLY, &st, 1000);
        tf2 = bld_fnv((const u8 *)st.text, st.text_len);
        rf2 = bld_fnv((const u8 *)st.trace, st.trace_len);
        if (check(s == BLD_HALT_FF && st.text_len == tl1 &&
                  st.trace_len == rl1 && tf1 == tf2 && rf1 == rf2,
                  "m42b: deterministic twice")) return 1;
    }

    /* ================= 2. 458C demo key recorder ================= */
    memcpy(img + BLD_BASE, KEY_FF, sizeof KEY_FF);
    memset(&lk, 0, sizeof lk);
    memset(&kc, 0, sizeof kc);
    kc.rec.n = 0;
    kc.keys.keys[0] = 0x68;   /* 'h' */
    kc.keys.keys[1] = 0x41;   /* 'A' */
    kc.keys.n = 2;
    kc.keys.fill = -1;
    lk.key_read = m42b_key_read;
    lk.key_record = m42b_record;
    lk.demo_recorder = 1;
    lk.key_ctx = &kc;
    bld_state_reset(&st);
    st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &st, 1000) ==
                  BLD_HALT_FF &&
              lk.last_key == 0x41 && lk.keys_read == 2u &&
              lk.demo_keys_recorded == 2u && lk.demo_h_remaps == 1u &&
              kc.rec.n == 2u && kc.rec.k[0] == 0x48u && kc.rec.k[1] == 0x41u &&
              lk.frames_waited == 0u,
              "m42b: 458C record h->H then key")) return 1;
    /* Recorder off: the raw 0x68 key is returned, nothing stored. */
    memset(&lk, 0, sizeof lk);
    memset(&kc, 0, sizeof kc);
    kc.rec.n = 0;
    kc.keys.keys[0] = 0x68;
    kc.keys.n = 1;
    kc.keys.fill = -1;
    lk.key_read = m42b_key_read;
    lk.key_record = m42b_record;
    lk.key_ctx = &kc;
    bld_state_reset(&st);
    st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &st, 1000) ==
                  BLD_HALT_FF &&
              lk.last_key == 0x68 && kc.rec.n == 0u &&
              lk.demo_keys_recorded == 0u && lk.demo_h_remaps == 0u,
              "m42b: 458C off no record")) return 1;
    /* A stored 0x48 re-reads immediately (delay marker) and is recorded. */
    memset(&lk, 0, sizeof lk);
    memset(&kc, 0, sizeof kc);
    kc.rec.n = 0;
    kc.keys.keys[0] = 0x48;
    kc.keys.keys[1] = 0x42;
    kc.keys.n = 2;
    kc.keys.fill = -1;
    lk.key_read = m42b_key_read;
    lk.key_record = m42b_record;
    lk.demo_recorder = 1;
    lk.key_ctx = &kc;
    bld_state_reset(&st);
    st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &st, 1000) ==
                  BLD_HALT_FF &&
              lk.last_key == 0x42 && lk.demo_keys_recorded == 2u &&
              kc.rec.n == 2u && kc.rec.k[0] == 0x48u && kc.rec.k[1] == 0x42u &&
              lk.demo_h_remaps == 0u,
              "m42b: 458C 0x48 marker recorded")) return 1;
    /* No key: a timeout, not a hang, and nothing recorded. */
    memset(&lk, 0, sizeof lk);
    memset(&kc, 0, sizeof kc);
    kc.keys.fill = -1;
    lk.key_read = m42b_key_read;
    lk.key_record = m42b_record;
    lk.demo_recorder = 1;
    lk.key_ctx = &kc;
    bld_state_reset(&st);
    st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &st, 1000) ==
                  BLD_HALT_FF &&
              lk.last_key == -1 && lk.key_timeouts == 1u &&
              lk.demo_keys_recorded == 0u,
              "m42b: 458C timeout no hang")) return 1;
    /* Recorder without a store callback: counted, silent-safe. */
    memset(&lk, 0, sizeof lk);
    memset(&kc, 0, sizeof kc);
    kc.keys.keys[0] = 0x68;
    kc.keys.keys[1] = 0x41;
    kc.keys.n = 2;
    kc.keys.fill = -1;
    lk.key_read = m42b_key_read;
    lk.demo_recorder = 1;
    lk.key_ctx = &kc;
    bld_state_reset(&st);
    st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &st, 1000) ==
                  BLD_HALT_FF &&
              lk.last_key == 0x41 && lk.demo_keys_recorded == 2u,
              "m42b: 458C NULL store safe")) return 1;
    /* Scripted mode ignores the recorder ([3938] is checked first). */
    memset(&lk, 0, sizeof lk);
    memset(&kc, 0, sizeof kc);
    kc.rec.n = 0;
    kc.keys.keys[0] = 0x41;
    kc.keys.n = 1;
    kc.keys.fill = -1;
    lk.key_buffer_read = m42b_key_read;
    lk.key_record = m42b_record;
    lk.key_ctx = &kc;
    lk.scripted = 1;
    lk.demo_recorder = 1;
    bld_state_reset(&st);
    st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &st, 1000) ==
                  BLD_HALT_FF &&
              lk.last_key == 0x41 && kc.rec.n == 0u &&
              lk.demo_keys_recorded == 0u && lk.frames_waited == 1u,
              "m42b: scripted skips recorder")) return 1;
    /* Scripted pending key discard sets [0152]; a 0x50 byte sets it too. */
    memset(&lk, 0, sizeof lk);
    memset(&kc, 0, sizeof kc);
    kc.keys.keys[0] = 0x41;
    kc.keys.keys[1] = 0x99;
    kc.keys.n = 2;
    kc.keys.fill = -1;
    lk.key_buffer_read = m42b_key_read;
    lk.key_read = m42b_key_read;
    lk.key_ready = m42b_key_ready;
    lk.key_pending = m42b_key_pending;
    lk.key_ctx = &kc;
    lk.scripted = 1;
    bld_state_reset(&st);
    st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &st, 1000) ==
                  BLD_HALT_FF &&
              lk.last_key == 0x41 && lk.buffer_keys_read == 1u &&
              lk.keys_read == 1u && kc.pendings == 1 &&
              lk.frames_waited == 1u,
              "m42b: scripted pending key [0152]")) return 1;
    memset(&lk, 0, sizeof lk);
    memset(&kc, 0, sizeof kc);
    kc.keys.keys[0] = 0x50;
    kc.keys.keys[1] = 0x77;
    kc.keys.n = 2;
    kc.keys.fill = -1;
    lk.key_buffer_read = m42b_key_read;
    lk.key_read = m42b_key_read;
    lk.key_ready = m42b_key_ready;
    lk.key_pending = m42b_key_pending;
    lk.key_ctx = &kc;
    lk.scripted = 1;
    bld_state_reset(&st);
    st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &st, 1000) ==
                  BLD_HALT_FF &&
              lk.last_key == 0x50 && kc.pendings == 2,
              "m42b: scripted 0x50 [0152]")) return 1;

    /* ================= 3. [32AC] retrace phase ================= */
    memcpy(img + BLD_BASE, WAIT_FF, sizeof WAIT_FF);
    memset(&lk, 0, sizeof lk);
    lk.wait_phase = 0;
    bld_state_reset(&st);
    st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof WAIT_FF, &st, 1000) ==
                  BLD_HALT_FF &&
              lk.frames_waited == 50u && lk.frames_phase0 == 50u &&
              lk.frames_phase1 == 0u,
              "m42b: 32AC phase 0 wait")) return 1;
    memset(&lk, 0, sizeof lk);
    lk.wait_phase = 1;
    bld_state_reset(&st);
    st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof WAIT_FF, &st, 1000) ==
                  BLD_HALT_FF &&
              lk.frames_waited == 50u && lk.frames_phase0 == 0u &&
              lk.frames_phase1 == 50u,
              "m42b: 32AC phase 1 wait")) return 1;
    /* FB scripted marker 0x48 = 0x1E frames in the current phase + 1. */
    memcpy(img + BLD_BASE, KEY_FF, sizeof KEY_FF);
    memset(&lk, 0, sizeof lk);
    memset(&kc, 0, sizeof kc);
    kc.keys.keys[0] = 0x48;
    kc.keys.keys[1] = 0x41;
    kc.keys.n = 2;
    kc.keys.fill = -1;
    lk.key_buffer_read = m42b_key_read;
    lk.key_ctx = &kc;
    lk.scripted = 1;
    lk.wait_phase = 1;
    bld_state_reset(&st);
    st.link = &lk;
    if (check(bld_run(img, BLD_BASE + sizeof KEY_FF, &st, 1000) ==
                  BLD_HALT_FF &&
              lk.frames_waited == 0x1Eu + 1u &&
              lk.frames_phase1 == 0x1Eu + 1u && lk.frames_phase0 == 0u,
              "m42b: 32AC FB marker phase")) return 1;
    /* Loop APIs: phase staged on the loop-owned link, counts readable. */
    memcpy(img + BLD_BASE, WAIT_FF, sizeof WAIT_FF);
    loop_unstage_bld();
    if (check(loop_stage_bld(img, BLD_BASE + sizeof WAIT_FF, 1000) == 1 &&
              loop_bld_link_game_rng(1) == 1 &&
              loop_bld_set_wait_phase(1) == 1,
              "m42b: 32AC loop stage")) return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    {
        unsigned long p0 = 1u, p1 = 0u;
        loop_bld_wait_phases(&p0, &p1);
        if (check(loop_bld_wait_ticks() == 50u && p0 == 0u && p1 == 50u,
                  "m42b: 32AC loop counts")) return 1;
    }
    loop_unstage_bld();

    /* ================= 4. E4 / 19BF sound hooks ================= */
    if (check(audio_enabled() == 1, "m42b: 015C initial on")) return 1;
    audio_set_enabled(1);
    memset(&s_m42b_cue, 0, sizeof s_m42b_cue);
    audio_set_cue_cb(m42b_cue_cb, &s_m42b_cue);
    audio_set_play_cb(NULL, NULL);
    (void)audio_set_cue_table(SYNTH, (int)(sizeof SYNTH / sizeof SYNTH[0]));
    if (check(audio_play_cue(1) == 2 && s_m42b_cue.calls == 1 &&
              s_m42b_cue.cue == 1 && s_m42b_cue.count == 2 &&
              s_m42b_cue.divisor[0] == 0x3E8 &&
              s_m42b_cue.divisor[1] == 0x3E8 && audio_last_cue() == 1,
              "m42b: 19BF valid cue hook")) return 1;
    if (check(audio_play_cue(0) == 0 && s_m42b_cue.cue == 0 &&
              s_m42b_cue.count == 0 && audio_last_cue() == 0,
              "m42b: 19BF invalid cue 0")) return 1;
    if (check(audio_play_cue(99) == 0 && s_m42b_cue.cue == 99 &&
              s_m42b_cue.count == 0,
              "m42b: 19BF invalid cue 99")) return 1;
    {
        int calls = s_m42b_cue.calls;
        audio_set_enabled(0);   /* [015C] off: 0800:19BF skips the player */
        if (check(audio_play_cue(1) == 0 && s_m42b_cue.calls == calls &&
                  audio_last_cue() == 1,
                  "m42b: 015C guard off")) return 1;
        if (check(audio_enabled() == 0, "m42b: 015C off state")) return 1;
        audio_set_enabled(1);
    }
    /* No device/callback: the event list is still built safely. */
    audio_set_play_cb(NULL, NULL);
    if (check(audio_play_cue(2) == 1 && audio_last_cue() == 2,
              "m42b: no-device safe")) return 1;
    /* Legacy (no event sink) BLD E4 calls the sequencer directly. */
    memset(img, 0, sizeof img);
    img[BLD_BASE + 0] = 0xE4u;
    img[BLD_BASE + 1] = 0x02u;
    img[BLD_BASE + 2] = 0xFFu;
    bld_state_reset(&st);
    if (check(bld_run(img, BLD_BASE + 3u, &st, 1000) == BLD_HALT_FF &&
              audio_last_cue() == 2 && s_m42b_cue.cue == 2,
              "m42b: BLD E4 legacy cue")) return 1;
    /* With an event sink the bridge owns the cue (bld.c must not double). */
    {
        BldState st2;
        int calls = s_m42b_cue.calls;
        bld_state_reset(&st2);
        st2.event_sink = m42b_sink;
        st2.event_ctx = NULL;
        s_m42b_sink_n = 0;
        (void)audio_play_cue(1);
        if (check(bld_run(img, BLD_BASE + 3u, &st2, 1000) == BLD_HALT_FF &&
                  s_m42b_sink_n > 0u && s_m42b_cue.calls == calls + 1 &&
                  s_m42b_cue.cue == 1,
                  "m42b: BLD E4 sink no double")) return 1;
    }
    /* Loop bridge E4 -> audio_play_cue and 0 RNG draws (E4/19BF). */
    loop_unstage_bld();
    if (check(loop_stage_bld(img, BLD_BASE + 3u, 1000) == 1,
              "m42b: E4 loop stage")) return 1;
    g.rng_s0 = 0x25;
    g.rng_s1 = 0x13;
    g.rng_s2 = 0x90;
    if (check(loop_bld_link_game_rng(1) == 1, "m42b: E4 loop link"))
        return 1;
    guard = 0;
    while (loop_bld_active() && guard++ < 100)
        phase_bld();
    if (check(s_m42b_cue.cue == 2 && g.rng_s0 == 0x25 &&
              g.rng_s1 == 0x13 && g.rng_s2 == 0x90,
              "m42b: E4 bridge cue + 0 RNG")) return 1;
    loop_unstage_bld();
    audio_set_cue_cb(NULL, NULL);
    audio_set_play_cb(NULL, NULL);
    audio_clear_cue_table();
    audio_set_enabled(1);

    /* ================= 5. Data: shipped cue table + replay pins ===== */
    {
        u8 *exe = (u8 *)malloc(0x40000);
        size_t len = 0;
        if (!exe || !world_read_file("original/exe/UNBTECH.exe", exe,
                                     0x40000, &len)) {
            free(exe);
            selftest_skip("M4.2b shipped cue table",
                          "original/exe/UNBTECH.exe");
        } else {
            static const u16 WANT_FIRST[8] = {
                0x03EA, 1, 0x03E8, 0x1F4, 0x64, 1, 0x0A, 1
            };
            int i, ok = 1;
            if (check(len > (size_t)AUDIO_CUE_TABLE_FILE_OFF + 16u,
                      "m42b: EXE size")) {
                free(exe);
                return 1;
            }
            for (i = 0; i < 8; i++)
                ok = ok &&
                     (u16)(exe[AUDIO_CUE_TABLE_FILE_OFF + 2 * i] |
                           ((u16)exe[AUDIO_CUE_TABLE_FILE_OFF + 2 * i + 1]
                            << 8)) == WANT_FIRST[i];
            ok = ok && audio_load_cue_table(exe, len) == AUDIO_CUE_COUNT;
            ok = ok && audio_cue_count() == AUDIO_CUE_COUNT;
            ok = ok && audio_cue_entry(1) == 0 &&
                 audio_cue_entry(18) >= 0 && audio_cue_entry(19) == -1;
            ok = ok && audio_cue_commands(1, NULL, 0) > 0;
            audio_clear_cue_table();
            free(exe);
            if (check(ok, "m42b: shipped cue table")) return 1;
        }
    }
    /* THEATER and FROB replay pins unchanged (same staging as group 25). */
    {
        static const int THEATER_KEYS[] = { 'n' };
        BldRtKeys ks;
        size_t wlen = 0;
        if (!bld_rt_load("THEATER", wstage, sizeof wstage, &wlen)) {
            selftest_skip("M4.2b THEATER replay",
                          "original/bld/THEATER.BLD");
        } else {
            if (check(bld_rt_stage(wstage, wlen), "m42b: THEATER stage"))
                return 1;
            loop_bld_state_mut()->credits = 100u;
            ks.keys = THEATER_KEYS;
            ks.n = 1u;
            ks.pos = 0u;
            if (check(bld_rt_walk(&ks, 200) && ks.pos == ks.n &&
                      loop_bld_status() == BLD_HALT_FF &&
                      loop_bld_last_yesno_answer() == 0,
                      "m42b: THEATER walk")) return 1;
            {
                const BldState *ps = loop_bld_state();
                if (check(bld_fnv((const u8 *)ps->text, ps->text_len) ==
                              0xfa67682eu &&
                          bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                              0x1b5fc80bu,
                          "m42b: THEATER pin unchanged")) return 1;
            }
        }
        loop_unstage_bld();
        wlen = 0;
        if (!bld_rt_load("FROB", wstage, sizeof wstage, &wlen)) {
            selftest_skip("M4.2b FROB replay", "original/bld/FROB.BLD");
        } else {
            static const int FROB_KEYS[] = { KEY_ENTER, KEY_ENTER, 'y' };
            if (check(bld_rt_stage(wstage, wlen), "m42b: FROB stage"))
                return 1;
            loop_bld_state_mut()->credits = 10000u;
            ks.keys = FROB_KEYS;
            ks.n = 3u;
            ks.pos = 0u;
            if (check(bld_rt_walk(&ks, 300), "m42b: FROB walk")) return 1;
            {
                const BldState *ps = loop_bld_state();
                if (check(loop_bld_status() == BLD_HALT_FF &&
                          ks.pos == ks.n && ps->credits == 3000u &&
                          ps->state[0x30] == 1u &&
                          bld_fnv((const u8 *)ps->text, ps->text_len) ==
                              0x80f72c3au &&
                          bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                              0xae5e72c5u,
                          "m42b: FROB pin unchanged")) return 1;
            }
        }
        loop_unstage_bld();
    }

    return 0;
}

/* --- F3b: world map MTP parser + BLD entry tables/trigger/loader ---
 * In-code vectors always run; file-backed checks use original/ when present
 * (loud SKIP otherwise). Verified against original/mtp/MAP1/MAP2/MAP5 and
 * original/exe/UNBTECH.exe (DS:0x4EC2 at file 0x3F072). --- */
static int selftest_bld_world(void)
{
    static u8 mtp[WORLD_MTP_HEADER + 4u];
    WorldMap m;
    WorldTrigger trig;
    int slot = -1;

    /* --- Synthetic MTP: exact field offsets + mask-before-shift decode --- */
    memset(mtp, 0, sizeof mtp);
    mtp[0] = 0x11; mtp[1] = 0x22; mtp[2] = 0x33;
    mtp[3] = 2; mtp[4] = 2;
    memcpy(mtp + 0x05, "Npc", 4);
    memcpy(mtp + 0x85, "Alpha", 6);
    memcpy(mtp + 0x85 + 0x10, "Beta", 5);
    /* block0 X: slot0 0x0100, slot1 0x0200; block1 Y: 0x00C0 / 0x00D0 */
    mtp[0x185] = 0x00; mtp[0x186] = 0x01;
    mtp[0x187] = 0x00; mtp[0x188] = 0x02;
    mtp[0x1A5] = 0xC0; mtp[0x1A6] = 0x00;
    mtp[0x1A7] = 0xD0; mtp[0x1A8] = 0x00;
    /* alt blocks keep distinct sentinels so they cannot be confused */
    mtp[0x1C5] = 0xAA; mtp[0x1C6] = 0x0A;
    mtp[0x1E5] = 0xBB; mtp[0x1E6] = 0x0B;
    mtp[0x205] = 3; mtp[0x206] = 4;
    mtp[0x215] = 7;
    /* tiles: F6 01 80 7F -> (raw & 0x7F) >> 1 = 3B 00 00 3F
     * (mask-before-shift: F6>>1 would be 7B, 80>>1 would be 40). */
    mtp[0x21D] = 0xF6; mtp[0x21E] = 0x01;
    mtp[0x21F] = 0x80; mtp[0x220] = 0x7F;

    if (check(world_map_parse(mtp, sizeof mtp, &m), "world: synthetic parse"))
        return 1;
    if (check(m.header[0] == 0x11 && m.header[1] == 0x22 &&
              m.header[2] == 0x33 && m.width == 2 && m.height == 2 &&
              m.tile_count == 4u, "world: synthetic header/dims")) return 1;
    if (check(m.building_x[0] == 0x0100 && m.building_x[1] == 0x0200 &&
              m.building_y[0] == 0x00C0 && m.building_y[1] == 0x00D0 &&
              m.alt_x[0] == 0x0AAA && m.alt_y[0] == 0x0BBB &&
              m.slot_map[0] == 3 && m.slot_map[1] == 4 &&
              m.tail8[0] == 7, "world: synthetic tables")) return 1;
    if (check(m.tiles[0] == 0x3B && m.tiles[1] == 0x00 &&
              m.tiles[2] == 0x00 && m.tiles[3] == 0x3F &&
              world_tile_at(&m, 0, 0) == 0x3B &&
              world_tile_at(&m, 1, 1) == 0x3F &&
              world_tile_at(&m, 2, 0) == -1 &&
              world_tile_at(&m, 0, -1) == -1,
              "world: synthetic tile decode")) return 1;
    if (check(strcmp(world_building_name(&m, 0), "Alpha") == 0 &&
              strcmp(world_building_name(&m, 1), "Beta") == 0 &&
              strcmp(world_building_name(&m, 15), "") == 0,
              "world: synthetic names")) return 1;
    if (check(world_slot_active(&m, 0) && world_slot_active(&m, 1) &&
              !world_slot_active(&m, 2),
              "world: synthetic active slots")) return 1;

    /* Trigger: exact, +-1 X, Y exact only; first slot wins. */
    if (check(world_check_building_trigger(&m, 0x0100, 0x00C0, &slot) &&
              slot == 0, "world: trigger exact")) return 1;
    if (check(world_check_building_trigger(&m, 0x00FF, 0x00C0, &slot) &&
              slot == 0, "world: trigger X-1")) return 1;
    if (check(world_check_building_trigger(&m, 0x0101, 0x00C0, &slot) &&
              slot == 0, "world: trigger X+1")) return 1;
    if (check(!world_check_building_trigger(&m, 0x0102, 0x00C0, &slot),
              "world: trigger X+2 rejected")) return 1;
    if (check(!world_check_building_trigger(&m, 0x0100, 0x00C1, &slot),
              "world: trigger Y exact")) return 1;
    if (check(world_check_building_trigger(&m, 0x0200, 0x00D0, &slot) &&
              slot == 1, "world: trigger slot1")) return 1;
    if (check(!world_check_building_trigger(NULL, 0, 0, &slot),
              "world: trigger NULL map")) return 1;

    /* D55C latch: one prompt per attempt until the latch is cleared. */
    world_trigger_reset(&trig);
    if (check(world_trigger_step(&trig, &m, 0x0100, 0x00C0) == 0 &&
              trig.latch_d55c == 1 && trig.slot == 0,
              "world: latch first match")) return 1;
    if (check(world_trigger_step(&trig, &m, 0x0100, 0x00C0) == -1,
              "world: latch blocks repeat")) return 1;
    world_trigger_reset(&trig);
    if (check(world_trigger_step(&trig, &m, 0x0100, 0x00C0) == 0,
              "world: latch reset")) return 1;

    /* Unit0 staging: the 0x406A active gate must be nonzero. */
    {
        WorldUnit u;
        u.x = 0x0100; u.y = 0x00C0; u.active = 0;
        world_trigger_reset(&trig);
        if (check(world_trigger_unit(&trig, &m, &u) == -1 &&
                  trig.latch_d55c == 0,
                  "world: unit gate blocks")) return 1;
        u.active = 1;
        if (check(world_trigger_unit(&trig, &m, &u) == 0 &&
                  trig.latch_d55c == 1,
                  "world: unit gate fires")) return 1;
        if (check(world_trigger_unit(&trig, &m, &u) == -1,
                  "world: unit latch blocks")) return 1;
    }

    /* Slot -> name resolution (0FDC:0008): map table unless 0x12 or >=0x16. */
    if (check(world_bld_for_slot(&m, 0) != NULL &&
              strcmp(world_bld_for_slot(&m, 0), "WEAPON.BLD") == 0 &&
              strcmp(world_bld_for_slot(&m, 1), "ARMOR.BLD") == 0,
              "world: slot map resolution")) return 1;
    if (check(strcmp(world_bld_for_slot(NULL, 0x12), "VIEWDISK.BLD") == 0 &&
              strcmp(world_bld_for_slot(NULL, 22), "ENDMECH.BLD") == 0 &&
              strcmp(world_bld_for_slot(NULL, 23), "INSTRUCT.BLD") == 0 &&
              strcmp(world_bld_for_slot(NULL, 24), "FINDIT.BLD") == 0 &&
              strcmp(world_bld_for_slot(NULL, 25), "WINSCENE.BLD") == 0 &&
              world_bld_for_slot(NULL, 26) == NULL &&
              world_bld_for_slot(NULL, 16) == NULL,
              "world: direct slot resolution + guards")) return 1;
    if (check(world_bld_name(0) != NULL &&
              strcmp(world_bld_name(0), "TRAINING.BLD") == 0 &&
              world_bld_name(25) != NULL &&
              strcmp(world_bld_name(25), "WINSCENE.BLD") == 0 &&
              world_bld_name(-1) == NULL && world_bld_name(26) == NULL,
              "world: name table bounds")) return 1;
    if (check(world_bld_name_index("TRAINING") == 0 &&
              world_bld_name_index("training.bld") == 0 &&
              world_bld_name_index("Citadel") == 1 &&
              world_bld_name_index("WINSCENE") == 25 &&
              world_bld_name_index("NOPE") == -1 &&
              world_bld_name_index("") == -1 &&
              world_bld_name_index(NULL) == -1,
              "world: name lookup")) return 1;

    /* Release the synthetic map first: the rejection parses zero `m`, which
     * would drop the tiles pointer (LeakSanitizer). */
    world_map_free(&m);

    /* Parse rejection: NULL, short, zero dims, one tile short. */
    if (check(!world_map_parse(NULL, sizeof mtp, &m),
              "world: parse NULL")) return 1;
    if (check(!world_map_parse(mtp, WORLD_MTP_HEADER - 1u, &m),
              "world: parse short header")) return 1;
    mtp[3] = 0;
    if (check(!world_map_parse(mtp, sizeof mtp, &m),
              "world: parse zero width")) return 1;
    mtp[3] = 2;
    if (check(!world_map_parse(mtp, sizeof mtp - 1u, &m),
              "world: parse short tiles")) return 1;

    /* --- File-backed: MAP1/MAP2/MAP5 field tables + tile decode --- */
    {
        static u8 raw[0x2000];
        size_t raw_len = 0;
        if (!world_map_load("original/mtp/MAP1.MTP", &m)) {
            selftest_skip("BLD world MAP1 parse", "original/mtp/MAP1.MTP");
        } else {
            static const u16 X[8] = { 0x0C2E, 0x0C45, 0x0C66, 0x0C20,
                                      0x0C32, 0x0C0F, 0x0C11, 0x0C11 };
            static const u16 Y[8] = { 0xC072, 0xC014, 0xC014, 0xC02C,
                                      0xC07C, 0xC06D, 0xC00D, 0xC059 };
            static const u8 SM[16] = { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
                                       0x06, 0x07, 0x04, 0x02, 0x07, 0x05,
                                       0x06, 0x01, 0x03, 0x00 };
            int i;
            if (check(m.width == 64 && m.height == 64 &&
                      m.tile_count == 4096u, "world: MAP1 dims")) return 1;
            for (i = 0; i < 8; i++) {
                if (check(m.building_x[i] == X[i] &&
                          m.building_y[i] == Y[i],
                          "world: MAP1 position table")) return 1;
            }
            if (check(memcmp(m.slot_map, SM, sizeof SM) == 0,
                      "world: MAP1 slot map")) return 1;
            if (check(world_check_building_trigger(&m, 0x0C45, 0xC014,
                                                   &slot) && slot == 1 &&
                      world_check_building_trigger(&m, 0x0C66, 0xC014,
                                                   &slot) && slot == 2 &&
                      world_check_building_trigger(&m, 0x0C44, 0xC014,
                                                   &slot) && slot == 1 &&
                      !world_check_building_trigger(&m, 0x0C45, 0xC015,
                                                    &slot),
                      "world: MAP1 Citadel/ComStar trigger")) return 1;
            if (check(strcmp(world_building_name(&m, 0),
                             "Training Center") == 0 &&
                      strcmp(world_building_name(&m, 1), "Citadel") == 0 &&
                      strcmp(world_building_name(&m, 2),
                             "ComStar Station") == 0,
                      "world: MAP1 names")) return 1;
            if (check(strcmp(world_bld_for_slot(&m, 0),
                             "TRAINING.BLD") == 0 &&
                      strcmp(world_bld_for_slot(&m, 1),
                             "CITADEL.BLD") == 0 &&
                      strcmp(world_bld_for_slot(&m, 2),
                             "COMSTAR.BLD") == 0,
                      "world: MAP1 slot names")) return 1;
            /* Decode the real file independently: every tile equals
             * (raw & 0x7F) >> 1 and at least one raw byte has bit7 set
             * (so masking before shifting is observable). */
            if (world_read_file("original/mtp/MAP1.MTP", raw, sizeof raw,
                                &raw_len)) {
                size_t i;
                int high = 0;
                for (i = 0; i < m.tile_count; i++) {
                    u8 rb = raw[WORLD_MTP_HEADER + i];
                    if (rb & 0x80)
                        high = 1;
                    if (m.tiles[i] != (u8)((rb & 0x7F) >> 1)) {
                        fprintf(stderr, "world: MAP1 tile %u\n",
                                (unsigned)i);
                        return 1;
                    }
                }
                if (check(high, "world: MAP1 high-bit tiles")) return 1;
                if (check(m.tiles[0] == 0x3B,
                          "world: MAP1 tile0 0xF6 -> 0x3B")) return 1;
            }
            world_map_free(&m);
        }
    }
    {
        if (!world_map_load("original/mtp/MAP5.MTP", &m)) {
            selftest_skip("BLD world MAP5 parse", "original/mtp/MAP5.MTP");
        } else {
            static const u8 SM[8] = { 5, 5, 5, 9, 9, 15, 15, 4 };
            if (check(m.width == 32 && m.height == 32 &&
                      m.tile_count == 1024u, "world: MAP5 dims")) return 1;
            if (check(memcmp(m.slot_map, SM, sizeof SM) == 0,
                      "world: MAP5 slot map")) return 1;
            if (check(m.building_x[0] == 0x022C &&
                      m.building_y[0] == 0xC008 &&
                      m.building_x[2] == 0x0216 &&
                      m.building_y[2] == 0xC00E,
                      "world: MAP5 positions")) return 1;
            if (check(strcmp(world_bld_for_slot(&m, 2), "REPAIR.BLD") == 0 &&
                      strcmp(world_bld_for_slot(&m, 4),
                             "HOSPITAL.BLD") == 0 &&
                      strcmp(world_bld_for_slot(&m, 7), "ARMOR.BLD") == 0,
                      "world: MAP5 slot names")) return 1;
            world_map_free(&m);
        }
    }
    {
        if (!world_map_load("original/mtp/MAP2.MTP", &m)) {
            selftest_skip("BLD world MAP2 parse", "original/mtp/MAP2.MTP");
        } else {
            if (check(strcmp(world_building_name(&m, 0),
                             "Mech Garage") == 0 &&
                      strcmp(world_building_name(&m, 1), "Arena") == 0 &&
                      strcmp(world_building_name(&m, 11),
                             "Video Hut") == 0 &&
                      m.slot_map[0] == 8 && m.slot_map[1] == 10 &&
                      m.slot_map[3] == 5,
                      "world: MAP2 names/slot map")) return 1;
            world_map_free(&m);
        }
    }
    {
        /* MAP15.MTP is the 768-byte star map: invalid in this format. */
        u8 sm[1024];
        size_t sn = 0;
        if (!world_read_file("original/mtp/MAP15.MTP", sm, sizeof sm, &sn)) {
            selftest_skip("BLD world MAP15 rejection",
                          "original/mtp/MAP15.MTP");
        } else {
            if (check(!world_map_parse(sm, sn, &m),
                      "world: MAP15 rejected")) return 1;
        }
    }

    /* --- File-backed: 26-name table vs the EXE far-pointer table --- */
    {
        u8 *exe = (u8 *)malloc(0x40000);
        size_t exe_len = 0;
        if (!exe || !world_read_file("original/exe/UNBTECH.exe", exe,
                                    0x40000, &exe_len)) {
            free(exe);
            selftest_skip("BLD world EXE name table",
                          "original/exe/UNBTECH.exe");
        } else {
            size_t str_off = 0x3E93A;
            int i;
            if (check(exe_len >= 0x3EA63u, "world: EXE size")) {
                free(exe);
                return 1;
            }
            for (i = 0; i < WORLD_BLD_COUNT; i++) {
                const u8 *e = exe + 0x3F072 + (size_t)i * 4;
                unsigned off = (unsigned)e[0] | ((unsigned)e[1] << 8);
                unsigned seg = (unsigned)e[2] | ((unsigned)e[3] << 8);
                size_t file_off = (size_t)seg * 16u + off + 0x3400u;
                const char *nm = world_bld_name(i);
                if (check((seg == 0x36DBu || seg == 0x3858u) &&
                          file_off == str_off &&
                          strcmp((const char *)exe + file_off, nm) == 0,
                          "world: EXE name table")) {
                    fprintf(stderr, "world: name %d seg %04X off %04X\n",
                            i, seg, off);
                    free(exe);
                    return 1;
                }
                str_off += strlen(nm) + 1u;
            }
            if (check(str_off == 0x3EA63u,
                      "world: EXE name strings end")) {
                free(exe);
                return 1;
            }
            free(exe);
        }
    }

    /* --- File-backed: TRAINING entered through loop_enter_bld_slot --- */
    {
        int est;
        if (!world_map_load("original/mtp/MAP1.MTP", &m)) {
            selftest_skip("BLD world TRAINING entry",
                          "original/mtp/MAP1.MTP");
        } else if ((est = loop_enter_bld_slot(&m, 0)) ==
                   LOOP_BLD_ENTER_NO_FILE) {
            selftest_skip("BLD world TRAINING entry",
                          "original/bld/TRAINING.BLD");
            world_map_free(&m);
        } else {
            /* Bridge event counts for the MAP1 slot0 TRAINING run
             * (TEXT, WINDOW, CLEAR, FRAME, CURSOR, WAIT, DISPATCH, HALT,
             * SOUND, PRINT, WINDOW_FG, DRAW_TEXT, UI), observed from the
             * actual replay: 8 text segments, 4 windows, 6 clears,
             * 2 frames, 4 waits, 2 F5 dispatches, 1 FF halt. */
            static const unsigned WANT[BLD_EV_KIND_COUNT] =
                { 8, 4, 6, 2, 0, 4, 2, 1, 0, 0, 0, 0, 0 };
            const BldState *ps;
            int guard = 0;
            g.w014A = 1;
            g.w4FBA = 2;
            g.w4FBC = 0;
            g.rng_s0 = 0x25; g.rng_s1 = 0x13; g.rng_s2 = 0x90;
            if (check(est == LOOP_BLD_ENTER_OK,
                      "world: TRAINING enter")) {
                world_map_free(&m);
                return 1;
            }
            if (check(loop_bld_active() && loop_bld_interactive(),
                      "world: TRAINING staged interactive")) {
                world_map_free(&m);
                return 1;
            }
            while (loop_bld_active() && guard++ < 2000) {
                LoopBldPauseKind pk = loop_bld_pause_kind();
                if (pk == LOOP_BLD_PAUSE_MENU)
                    loop_bld_input_push(KEY_ENTER);
                else if (pk == LOOP_BLD_PAUSE_YESNO)
                    loop_bld_input_push('Y');
                phase_bld();
            }
            ps = loop_bld_state();
            if (check(!loop_bld_active() &&
                      loop_bld_status() == BLD_HALT_FF && ps != NULL,
                      "world: TRAINING terminal")) {
                world_map_free(&m);
                return 1;
            }
            if (check(bld_fnv((const u8 *)ps->text, ps->text_len) ==
                          0xec9bc5abu &&
                      bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                          0x3a8baee2u,
                      "world: TRAINING FNV pins")) {
                fprintf(stderr, "world: text %08X trace %08X\n",
                        bld_fnv((const u8 *)ps->text, ps->text_len),
                        bld_fnv((const u8 *)ps->trace, ps->trace_len));
                world_map_free(&m);
                return 1;
            }
            {
                unsigned i;
                unsigned got[BLD_EV_KIND_COUNT];
                int bad = 0;
                for (i = 0; i < (unsigned)BLD_EV_KIND_COUNT; i++) {
                    got[i] = loop_bld_event_count((BldEventKind)i);
                    if (got[i] != WANT[i])
                        bad = 1;
                }
                if (bad) {
                    fprintf(stderr, "world: events");
                    for (i = 0; i < (unsigned)BLD_EV_KIND_COUNT; i++)
                        fprintf(stderr, " %u", got[i]);
                    fprintf(stderr, "\n");
                    world_map_free(&m);
                    return 1;
                }
            }
            loop_unstage_bld();
            world_map_free(&m);
        }
    }
    return 0;
}


/* --- F4: world session -> loop key dispatch -> building prompt/entry ---
 * HARNESS session staging (loop.h): one unit + the [D55C] latch, bounded
 * steps and the verified prompt/entry chain. File-backed checks use
 * original/ when present (loud SKIP otherwise). The BLD pins below were
 * measured from the actual run through the live-loop configuration
 * (interactive + shared RNG link + bld_dispatch_state dispatcher), NOT taken
 * from the legacy F3b pins: installing the dispatcher changes the text.
 * The initial RNG seed (new-game 25 13 90) is set before each run. --- */

/* HARNESS driver: Enter at top-level menus, Yes at Yes/No prompts, bounded
 * by max_phases. Returns the number of phase_bld calls made. */
static int world_loop_drive(int max_phases)
{
    int guard = 0;
    while (loop_bld_active() && guard++ < max_phases) {
        LoopBldPauseKind pk = loop_bld_pause_kind();
        if (pk == LOOP_BLD_PAUSE_MENU)
            loop_bld_input_push(KEY_ENTER);
        else if (pk == LOOP_BLD_PAUSE_YESNO)
            loop_bld_input_push(KEY_YES);
        phase_bld();
    }
    return guard;
}

/* Compare a pinned BLD event-count vector; prints the actual vector on
 * mismatch. */
static int world_loop_events_ok(const unsigned want[BLD_EV_KIND_COUNT],
                                const char *what)
{
    unsigned got[BLD_EV_KIND_COUNT];
    unsigned i;
    int bad = 0;
    for (i = 0; i < (unsigned)BLD_EV_KIND_COUNT; i++) {
        got[i] = loop_bld_event_count((BldEventKind)i);
        if (got[i] != want[i])
            bad = 1;
    }
    if (bad) {
        fprintf(stderr, "world loop: %s events", what);
        for (i = 0; i < (unsigned)BLD_EV_KIND_COUNT; i++)
            fprintf(stderr, " %u", got[i]);
        fprintf(stderr, "\n");
        return 0;
    }
    return 1;
}

static int selftest_bld_world_loop(void)
{
    WorldUnit u;
    const WorldMap *m;

    /* No map loaded: the world path is inert (the SPACE menu stub stays). */
    g.w014A = 1;
    g.w4FBA = 2;
    g.w4FBC = 0;
    g.cursor_x = 0x1234;
    g.cursor_y = 0x5678;
    loop_world_unload();
    if (check(loop_world_map() == NULL && loop_world_prompt_pending() == 0 &&
              !loop_world_bld_active(),
              "world loop: clean session")) return 1;
    if (check(loop_world_step(1, 0) == LOOP_WORLD_STEP_NO_MAP,
              "world loop: step without map")) return 1;
    loop_dispatch_key(KEY_UP);
    if (check(g.cursor_x == 0x1234 && g.cursor_y == 0x5678,
              "world loop: inert dispatch without map")) return 1;

    if (!loop_world_load("MAP1")) {
        selftest_skip("BLD world loop session", "original/mtp/MAP1.MTP");
        return 0;
    }
    m = loop_world_map();
    if (check(m != NULL && m->width == 64 && m->height == 64,
              "world loop: MAP1 loaded")) return 1;
    if (check(loop_world_load("MAP1.MTP") && loop_world_map() != NULL,
              "world loop: reload by name.MTP")) return 1;
    if (check(!loop_world_load("NOPE") && loop_world_map() == NULL,
              "world loop: failed load clears session")) return 1;
    if (check(loop_world_load("MAP1"), "world loop: reload MAP1")) return 1;

    /* Citadel slot1: unit staged on the raw table words; a +1 X step is
     * inside the verified +-1 window (Y exact). */
    u.x = 0x0C45; u.y = 0xC014; u.active = 1;
    loop_world_set_unit(&u);
    if (check(g.cursor_x == 0x0C45 && g.cursor_y == 0xC016,
              "world loop: formation cursor")) return 1;
    if (check(loop_world_step(1, 0) == LOOP_WORLD_STEP_PROMPT &&
              loop_world_prompt_pending() && loop_world_prompt_slot() == 1 &&
              loop_world_trigger()->latch_d55c == 1,
              "world loop: Citadel prompt")) return 1;
    if (check(loop_world_step(-1, 0) == LOOP_WORLD_STEP_LATCHED &&
              loop_world_prompt_pending(),
              "world loop: latched step")) return 1;

    /* No: stays out of the BLD and the HARNESS re-arms the latch. */
    loop_dispatch_key(KEY_NO);
    if (check(!loop_world_prompt_pending() && !loop_bld_active() &&
              loop_world_trigger()->latch_d55c == 0,
              "world loop: No re-arms")) return 1;

    /* Y exact-only: a Y step moves the unit and does not prompt. */
    if (check(loop_world_step(0, 1) == LOOP_WORLD_STEP_MOVED &&
              loop_world_unit().y == 0xC015 &&
              loop_world_trigger()->latch_d55c == 0,
              "world loop: Y exact reject")) return 1;

    /* X exact from one word unit left. */
    u.x = 0x0C44; u.y = 0xC014; u.active = 1;
    loop_world_set_unit(&u);
    if (check(loop_world_step(1, 0) == LOOP_WORLD_STEP_PROMPT &&
              loop_world_prompt_slot() == 1,
              "world loop: X exact")) return 1;

    /* Yes: CITADEL staged with the live-loop configuration; the latch
     * stays set after entry (verified). */
    g.rng_s0 = 0x25; g.rng_s1 = 0x13; g.rng_s2 = 0x90;
    loop_dispatch_key(KEY_YES);
    if (check(loop_bld_active() && loop_world_bld_active() &&
              loop_bld_interactive() &&
              loop_world_trigger()->latch_d55c == 1,
              "world loop: CITADEL staged")) return 1;
    if (check(loop_bld_state() != NULL &&
              loop_bld_state()->dispatch_cb == bld_dispatch_state &&
              loop_bld_state()->link != NULL &&
              loop_bld_state()->number_cb != NULL,
              "world loop: CITADEL configured")) return 1;

    /* While the BLD is active the key goes to the BLD queue, not the
     * world unit. */
    {
        WorldUnit before = loop_world_unit();
        loop_dispatch_key(KEY_DOWN);
        if (check(loop_bld_input_pending() == 1,
                  "world loop: BLD owns key")) return 1;
        if (check(loop_world_unit().x == before.x &&
                  loop_world_unit().y == before.y,
                  "world loop: BLD key does not move unit")) return 1;
        loop_bld_input_clear();
    }

    /* CITADEL: Down x4 + Enter leaves the citadel menu (row 4). Pins
     * measured from this exact run: HALT_FF, text FNV 6E147638 (217
     * bytes), trace FNV D8E087D7 (405 bytes). */
    {
        static const unsigned WANT[BLD_EV_KIND_COUNT] =
            { 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0 };
        const BldState *ps;
        int guard, i;
        for (i = 0; i < 4; i++)
            loop_bld_input_push(KEY_DOWN);
        loop_bld_input_push(KEY_ENTER);
        guard = world_loop_drive(2000);
        ps = loop_bld_state();
        if (check(guard < 2000 && !loop_bld_active() &&
                  loop_bld_status() == BLD_HALT_FF && ps != NULL,
                  "world loop: CITADEL terminal")) return 1;
        if (check(bld_fnv((const u8 *)ps->text, ps->text_len) ==
                      0x6E147638u &&
                  bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                      0xD8E087D7u,
                  "world loop: CITADEL FNV pins")) return 1;
        if (check(world_loop_events_ok(WANT, "CITADEL"),
                  "world loop: CITADEL events")) return 1;
    }
    /* Deferred restore: terminal stays auditable for one call, then the
     * world session is back (unit/cursor preserved, latch re-armed). A
     * script clearing w014A (dispatch case 0x25) is simulated here; the
     * HARNESS restore puts it back to 1 (exact original path OPEN). */
    g.w014A = 0;
    phase_bld();
    if (check(loop_bld_state() == NULL && !loop_world_bld_active() &&
              loop_world_trigger()->latch_d55c == 0 && g.w014A == 1,
              "world loop: restored after CITADEL")) return 1;
    if (check(loop_world_unit().x == 0x0C44 &&
              loop_world_unit().y == 0xC014,
              "world loop: unit preserved")) return 1;

    /* Training Center slot0 through the same chain, then a full terminal
     * cycle. Pins: HALT_FF, text FNV 067A63DD (1031 bytes), trace FNV
     * BC4B4FC0 (2289 bytes), UI requests 7. */
    u.x = 0x0C2E; u.y = 0xC072; u.active = 1;
    loop_world_set_unit(&u);
    if (check(loop_world_step(1, 0) == LOOP_WORLD_STEP_PROMPT &&
              loop_world_prompt_slot() == 0,
              "world loop: Training prompt")) return 1;
    g.rng_s0 = 0x25; g.rng_s1 = 0x13; g.rng_s2 = 0x90;
    loop_dispatch_key(KEY_YES);
    if (check(loop_bld_active() && loop_world_bld_active(),
              "world loop: TRAINING staged")) return 1;
    {
        static const unsigned WANT[BLD_EV_KIND_COUNT] =
            { 8, 4, 6, 2, 0, 4, 2, 1, 0, 0, 0, 0, 7 };
        const BldState *ps;
        int guard = world_loop_drive(2000);
        ps = loop_bld_state();
        if (check(guard < 2000 && !loop_bld_active() &&
                  loop_bld_status() == BLD_HALT_FF && ps != NULL,
                  "world loop: TRAINING terminal")) return 1;
        if (check(bld_fnv((const u8 *)ps->text, ps->text_len) ==
                      0x067A63DDu &&
                  bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                      0xBC4B4FC0u,
                  "world loop: TRAINING FNV pins")) return 1;
        if (check(world_loop_events_ok(WANT, "TRAINING"),
                  "world loop: TRAINING events")) return 1;
    }
    phase_bld();
    if (check(loop_bld_state() == NULL && !loop_world_bld_active() &&
              loop_world_trigger()->latch_d55c == 0 && g.w014A == 1 &&
              loop_world_unit().x == 0x0C2E &&
              loop_world_unit().y == 0xC072,
              "world loop: restored after TRAINING")) return 1;

    /* MAP5 slot mapping through the loop path: slot2 -> REPAIR.BLD
     * (verified slot map 05 05 05 09 09 0F 0F 04), and bounds-only
     * blocking on the 32x32 map (tile 63 is outside). */
    if (!loop_world_load("MAP5")) {
        selftest_skip("BLD world loop MAP5", "original/mtp/MAP5.MTP");
    } else {
        m = loop_world_map();
        if (check(m != NULL && m->width == 32 && m->height == 32,
                  "world loop: MAP5 loaded")) return 1;
        u.x = 0x0216; u.y = 0xC00E; u.active = 1;
        loop_world_set_unit(&u);
        if (check(loop_world_step(1, 0) == LOOP_WORLD_STEP_PROMPT &&
                  loop_world_prompt_slot() == 2,
                  "world loop: MAP5 slot2 prompt")) return 1;
        loop_dispatch_key(KEY_NO);
        /* 32x32 map: tile index 63 (low 7 bits 0x7F >> 1) is outside. */
        u.x = 0x007E; u.y = 0x0000; u.active = 1;
        loop_world_set_unit(&u);
        if (check(loop_world_step(1, 0) == LOOP_WORLD_STEP_BLOCKED,
                  "world loop: bounds block")) return 1;
        loop_world_unload();
    }

    /* Direct slot resolution (0x12 and >= 0x16 bypass the map table and
     * need no loaded map): stage, then clean up through the world session. */
    if (check(loop_world_enter_slot(0x12) == LOOP_BLD_ENTER_OK &&
              loop_bld_active() && loop_world_bld_active() &&
              loop_bld_interactive(),
              "world loop: direct slot 0x12")) return 1;
    loop_world_unload();
    if (check(loop_world_enter_slot(22) == LOOP_BLD_ENTER_OK &&
              loop_bld_active(),
              "world loop: direct slot 22")) return 1;
    loop_world_unload();
    if (check(!loop_bld_active() && loop_bld_state() == NULL,
              "world loop: unload unstages")) return 1;

    /* A BLD staged directly (not from the world) still owns the keys. */
    if (loop_enter_bld_name("THEATER") == LOOP_BLD_ENTER_OK) {
        loop_dispatch_key(KEY_ENTER);
        if (check(loop_bld_input_pending() == 1,
                  "world loop: direct BLD key")) return 1;
        loop_bld_input_clear();
        loop_unstage_bld();
    }
    g.w014A = 1;
    return 0;
}

/* --- Phase B 9-patch window frame selftests (1E56:0004/01E7, 207F:275C,
 * 22F8/0AE5/0A3B/0313 BTBORDER cell page, BLD FRAME event bridge). --- */
static int selftest_text_frame(void)
{
    static const u16 SHP_012[TEXT_SHAPE_WORDS] = {
        0u, 1u, 6u, 7u, 4u, 0x00FFu, 5u, 0x00FFu,
        5u, 0x00FFu, 4u, 0x00FFu
    };
    static const u16 SHP_3[TEXT_SHAPE_WORDS] = {
        2u, 3u, 6u, 7u, 4u, 0x00FFu, 5u, 0x00FFu,
        5u, 0x00FFu, 4u, 0x00FFu
    };
    static const u16 SHP_4[TEXT_SHAPE_WORDS] = {
        0u, 1u, 2u, 3u, 4u, 0x00FFu, 5u, 0x00FFu,
        5u, 0x00FFu, 4u, 0x00FFu
    };
    static const u8 MINI_RLE[] = {
        0xFEu, 0xAAu, 0x02u, 0x11u, 0x22u, 0x00u, 0x03u, 0x00u, 0x55u
    };
    static const u8 BAD_FRAME_STREAM[8] = {
        0xFEu, 0x02u, 0xFDu, 0xFAu, 0x05u, 0xFAu, 0xFFu, 0xFFu
    };
    static const struct {
        int x, y;
        u8 color;
    } PROBES[12] = {
        { 104, 0, 0x0F },   /* id6 TL cell(13,0) cell0 (0,0) */
        { 106, 2, 0x07 },   /* id6 TL cell0 (2,2) */
        { 319, 0, 0x07 },   /* id6 TR cell(39,0) cell1 (7,0) */
        { 312, 0, 0x0F },   /* id6 TR cell1 (0,0) */
        { 104, 199, 0x07 }, /* id6 BL cell(13,24) cell6 (0,7) */
        { 106, 199, 0x08 }, /* id6 BL cell6 (2,7) */
        { 318, 199, 0x08 }, /* id6 BR cell(39,24) cell7 (6,7) */
        { 160, 2, 0x07 },   /* id6 top edge cell(20,0) cell4 (0,2) */
        { 104, 80, 0x0F },  /* id6 left edge cell(13,10) cell5 (0,0) */
        { 110, 80, 0x08 },  /* id6 left edge cell5 (6,0) */
        { 318, 80, 0x08 },  /* id6 right edge cell(39,10) cell5 (6,0) */
        { 160, 198, 0x08 }  /* id6 bottom edge cell(20,24) cell4 (0,6) */
    };
    static TextWindowTable twt;
    static u8 raw[4096];
    static u8 decoded[ASSET_FULL];
    static u8 cells[BORDER_CELL_PAGE_BYTES];
    static u8 tf_stage[32768];
    static u8 bad_img[BLD_BASE + sizeof BAD_FRAME_STREAM];
    TextWindow w;
    u8 rec[TEXT_WINDOW_RECORD_SIZE];
    u8 expect[12];
    size_t got, n, staged, i;
    int id, guard;
    FILE *f;

    bi_synth_font();

    /* 1) Exact shape/frame mapping (5 far pointers DS:0x4FA4 -> table
     * offsets) + 12-word arrays + sentinel 0x00FF + bounds guards. */
    text_descriptors_defaults(&twt);
    for (id = 0; id < (int)TEXT_FRAME_COUNT; id++) {
        u16 shape[TEXT_SHAPE_WORDS];
        const u16 *exp = (id <= 2) ? SHP_012 : (id == 3 ? SHP_3 : SHP_4);
        int off = (id <= 2) ? (int)TEXT_SHAPE_FRAME012_OFF
                            : (id == 3 ? (int)TEXT_SHAPE_FRAME3_OFF
                                       : (int)TEXT_SHAPE_FRAME4_OFF);
        if (check(text_frame_shape_offset((u16)id) == off,
                  "frame: shape offset mapping")) return 1;
        if (check(text_frame_shape(&twt, (u16)id, shape) == 1 &&
                  memcmp(shape, exp, sizeof shape) == 0,
                  "frame: exact shape array")) return 1;
    }
    {
        u16 shape[TEXT_SHAPE_WORDS];
        if (check(text_frame_shape_offset(5u) == -1 &&
                  text_frame_shape_offset(0xFFFFu) == -1 &&
                  text_frame_shape(&twt, 5u, shape) == 0 &&
                  text_frame_shape(&twt, 0u, NULL) == 0 &&
                  text_frame_shape(NULL, 0u, shape) == 0,
                  "frame: shape bounds guards")) return 1;
    }

    /* 2) Embedded BTBORDER cell page checksum + known decoded pixels. */
    if (check(r2_fnv(text_frame_cells, TEXT_FRAME_CELL_PAGE_BYTES) ==
                  0x014f3f93u,
              "frame: cell page fnv")) return 1;
    if (check(text_frame_cell_pixel(0u, 0u, 0u) == 0x0F &&
              text_frame_cell_pixel(0u, 2u, 2u) == 0x07 &&
              text_frame_cell_pixel(0u, 3u, 3u) == 0x0F &&
              text_frame_cell_pixel(1u, 7u, 0u) == 0x07 &&
              text_frame_cell_pixel(2u, 2u, 0u) == 0x07 &&
              text_frame_cell_pixel(3u, 6u, 0u) == 0x08 &&
              text_frame_cell_pixel(4u, 0u, 2u) == 0x07 &&
              text_frame_cell_pixel(4u, 0u, 6u) == 0x08 &&
              text_frame_cell_pixel(5u, 0u, 0u) == 0x0F &&
              text_frame_cell_pixel(5u, 2u, 0u) == 0x07 &&
              text_frame_cell_pixel(5u, 6u, 0u) == 0x08 &&
              text_frame_cell_pixel(6u, 0u, 7u) == 0x07 &&
              text_frame_cell_pixel(6u, 2u, 7u) == 0x08 &&
              text_frame_cell_pixel(7u, 0u, 7u) == 0x08 &&
              text_frame_cell_pixel(7u, 7u, 7u) == 0x08 &&
              text_frame_cell_pixel(8u, 0u, 0u) == 0 &&
              text_frame_cell_pixel(0u, 8u, 0u) == 0 &&
              text_frame_cell_pixel(0u, 0u, 8u) == 0,
              "frame: decoded cell pixels")) return 1;

    /* 3) Original 22F8 signed-repeat RLE (mini vector + optional real file
     * decode verified against the embedded cell page). */
    got = decode_row_major_22f8(MINI_RLE, sizeof MINI_RLE, decoded);
    if (check(got == 7u && decoded[0] == 0xAAu && decoded[1] == 0xAAu &&
              decoded[2] == 0x11u && decoded[3] == 0x22u &&
              decoded[4] == 0x55u && decoded[5] == 0x55u &&
              decoded[6] == 0x55u && decoded[7] == 0x00u &&
              decoded[ASSET_FULL - 1u] == 0x00u,
              "frame: 22f8 signed/zero/literal runs")) return 1;
    f = open_repo_file("original/cmp/BTBORDER.CMP");
    if (!f) {
        selftest_skip("frame BTBORDER.CMP 22F8 decode",
                      "original/cmp/BTBORDER.CMP");
    } else {
        n = fread(raw, 1, sizeof raw, f);
        fclose(f);
        if (check(n == 287u && raw[0] == 0x1Du && raw[1] == 0x01u &&
                  raw[2] == 0x01u,
                  "frame: BTBORDER header")) return 1;
        got = decode_row_major_22f8(raw + 3u, n - 3u, decoded);
        if (check(got == ASSET_FULL &&
                  r2_fnv(decoded, ASSET_FULL) == 0x06efbe26u,
                  "frame: BTBORDER 22F8 decode fnv")) return 1;
        border_cells_from_decoded(decoded, cells);
        if (check(memcmp(cells, text_frame_cells,
                         TEXT_FRAME_CELL_PAGE_BYTES) == 0,
                  "frame: embedded cells match original file")) return 1;
    }

    /* 4) 01E7 shape-run sentinel handling: 0x00FF restarts the run at the
     * call's start index; return index skips to the word after the next
     * sentinel (4->6, 6->8, 8->10, 10->12). */
    render_clear(0x05);
    if (check(text_frame_shape_run(&twt, 0u, 4u, 5, 5, 3u, 1) == 6,
              "frame: shape run top returns 6")) return 1;
    if (check(g_fb[(size_t)(5 * 8 + 2) * SCREEN_W + 5 * 8 + 0] == 0x07 &&
              g_fb[(size_t)(5 * 8 + 6) * SCREEN_W + 6 * 8 + 6] == 0x08 &&
              g_fb[(size_t)(5 * 8 + 0) * SCREEN_W + 7 * 8 + 0] == 0x0F,
              "frame: shape run sentinel repeats cell4")) return 1;
    if (check(text_frame_shape_run(&twt, 1u, 6u, 2, 8, 2u, 0) == 8 &&
              g_fb[(size_t)(8 * 8 + 0) * SCREEN_W + 2 * 8 + 0] == 0x0F &&
              g_fb[(size_t)(9 * 8 + 0) * SCREEN_W + 2 * 8 + 6] == 0x08,
              "frame: shape run left returns 8 cell5")) return 1;
    if (check(text_frame_shape_run(&twt, 2u, 8u, 0, 0, 1u, 0) == 10 &&
              text_frame_shape_run(&twt, 3u, 10u, 0, 0, 1u, 1) == 12,
              "frame: shape run returns 10/12")) return 1;
    if (check(text_frame_shape_run(&twt, 4u, 12u, 0, 0, 1u, 0) == -1 &&
              text_frame_shape_run(&twt, 5u, 4u, 0, 0, 1u, 0) == -1 &&
              text_frame_shape_run(NULL, 0u, 4u, 0, 0, 1u, 0) == -1,
              "frame: shape run guards")) return 1;

    /* 5) Synthetic window geometry: corners/edges at exact cells with
     * known decoded BTBORDER pixel values; interior/outside untouched. */
    render_clear(0x05);
    tw_test_record(rec, 2, 2, 4, 3, 0x0F, 0x00, 0, 0);
    text_window_load(&w, rec);
    if (check(text_frame_draw(&twt, &w, 0u) == 1,
              "frame: synthetic draw")) return 1;
    if (check(g_fb[(size_t)(1 * 8 + 2) * SCREEN_W + 1 * 8 + 2] == 0x07 &&
              g_fb[(size_t)(1 * 8 + 0) * SCREEN_W + 6 * 8 + 7] == 0x07 &&
              g_fb[(size_t)(5 * 8 + 7) * SCREEN_W + 1 * 8 + 0] == 0x07 &&
              g_fb[(size_t)(5 * 8 + 7) * SCREEN_W + 6 * 8 + 0] == 0x08 &&
              g_fb[(size_t)(1 * 8 + 2) * SCREEN_W + 3 * 8 + 0] == 0x07 &&
              g_fb[(size_t)(1 * 8 + 6) * SCREEN_W + 3 * 8 + 0] == 0x08 &&
              g_fb[(size_t)(3 * 8 + 0) * SCREEN_W + 1 * 8 + 0] == 0x0F &&
              g_fb[(size_t)(3 * 8 + 0) * SCREEN_W + 1 * 8 + 6] == 0x08 &&
              g_fb[(size_t)(3 * 8 + 0) * SCREEN_W + 6 * 8 + 2] == 0x07 &&
              g_fb[(size_t)(5 * 8 + 6) * SCREEN_W + 3 * 8 + 0] == 0x08 &&
              g_fb[(size_t)(2 * 8 + 0) * SCREEN_W + 2 * 8 + 0] == 0x05 &&
              g_fb[(size_t)(4 * 8 + 7) * SCREEN_W + 5 * 8 + 7] == 0x05 &&
              g_fb[(size_t)(10 * 8 + 0) * SCREEN_W + 10 * 8 + 0] == 0x05,
              "frame: synthetic corner/edge pixels")) return 1;

    /* 6) All five frame ids: exact corner cell selection (0/2 vs 1/3 vs
     * 6/7) and fixed edge cells 4 (horizontal) / 5 (vertical). */
    for (id = 0; id < (int)TEXT_FRAME_COUNT; id++) {
        u8 tl = (id == 3) ? 0x07 : 0x0F;
        u8 tr = (id == 3) ? 0x08 : 0x0F;
        u8 bl = (id == 4) ? 0x0F : 0x07;
        u8 br = (id == 4) ? 0x07 : 0x08;
        render_clear(0x05);
        if (check(text_frame_draw(&twt, &w, (u16)id) == 1,
                  "frame: draw id 0..4")) return 1;
        if (check(g_fb[(size_t)(1 * 8 + 0) * SCREEN_W + 1 * 8 + 2] == tl &&
                  g_fb[(size_t)(1 * 8 + 0) * SCREEN_W + 6 * 8 + 6] == tr &&
                  g_fb[(size_t)(5 * 8 + 7) * SCREEN_W + 1 * 8 + 0] == bl &&
                  g_fb[(size_t)(5 * 8 + 7) * SCREEN_W + 6 * 8 + 0] == br &&
                  g_fb[(size_t)(1 * 8 + 2) * SCREEN_W + 3 * 8 + 0] == 0x07 &&
                  g_fb[(size_t)(3 * 8 + 0) * SCREEN_W + 1 * 8 + 6] == 0x08 &&
                  g_fb[(size_t)(3 * 8 + 0) * SCREEN_W + 6 * 8 + 0] == 0x0F &&
                  g_fb[(size_t)(5 * 8 + 6) * SCREEN_W + 3 * 8 + 0] == 0x08,
                  "frame: per-id corners + edges")) return 1;
    }

    /* 7) Screen clipping (orig top/left, orig bottom/right) + invalid id. */
    render_clear(0x05);
    tw_test_record(rec, 0, 0, 3, 2, 0x0F, 0x00, 0, 0);
    text_window_load(&w, rec);
    if (check(text_frame_draw(&twt, &w, 0u) == 1 &&
              g_fb[(size_t)0 * SCREEN_W + 0] == 0x05 &&
              g_fb[(size_t)(1 * 8 + 7) * SCREEN_W + 1 * 8 + 7] == 0x05 &&
              g_fb[(size_t)(2 * 8 + 2) * SCREEN_W + 0] == 0x07 &&
              g_fb[(size_t)(1 * 8 + 0) * SCREEN_W + 3 * 8 + 6] == 0x08 &&
              g_fb[(size_t)(2 * 8 + 7) * SCREEN_W + 3 * 8 + 0] == 0x08,
              "frame: clip origin corner/edges")) return 1;
    render_clear(0x05);
    tw_test_record(rec, 38, 23, 5, 3, 0x0F, 0x00, 0, 0);
    text_window_load(&w, rec);
    if (check(text_frame_draw(&twt, &w, 0u) == 1 &&
              g_fb[(size_t)(22 * 8 + 0) * SCREEN_W + 37 * 8 + 0] == 0x0F &&
              g_fb[(size_t)(22 * 8 + 2) * SCREEN_W + 38 * 8 + 0] == 0x07 &&
              g_fb[(size_t)(22 * 8 + 6) * SCREEN_W + 39 * 8 + 0] == 0x08 &&
              g_fb[(size_t)(23 * 8 + 0) * SCREEN_W + 37 * 8 + 6] == 0x08 &&
              g_fb[(size_t)(24 * 8 + 0) * SCREEN_W + 37 * 8 + 0] == 0x0F &&
              g_fb[(size_t)(23 * 8 + 0) * SCREEN_W + 38 * 8 + 0] == 0x05 &&
              g_fb[(size_t)(24 * 8 + 7) * SCREEN_W + 39 * 8 + 7] == 0x05,
              "frame: clip bottom/right corner/edges")) return 1;
    render_clear(0x05);
    if (check(text_frame_draw(&twt, &w, 5u) == 0 &&
              text_frame_draw(&twt, &w, 0xFFFFu) == 0 &&
              text_frame_draw(NULL, &w, 0u) == 0 &&
              text_frame_draw(&twt, NULL, 0u) == 0 &&
              g_fb[(size_t)22 * 8 * SCREEN_W + 37 * 8] == 0x05,
              "frame: invalid id/args ignored")) return 1;

    /* 8) BLD FRAME event bridge: invalid ids (>4 and signed -1) are ignored
     * (screen stays untouched) while event/last_frame_id audit still works. */
    memset(bad_img, 0, sizeof bad_img);
    memcpy(bad_img + BLD_BASE, BAD_FRAME_STREAM, sizeof BAD_FRAME_STREAM);
    render_clear(0x05);
    loop_unstage_bld();
    if (check(loop_stage_bld(bad_img, sizeof bad_img, 100000) == 1,
              "frame: bad bridge stage")) return 1;
    phase_bld();
    if (check(loop_bld_status() == BLD_YIELD_TEXT &&
              loop_bld_event_count(BLD_EV_WINDOW) == 1u &&
              loop_bld_event_count(BLD_EV_CLEAR) == 1u &&
              loop_bld_event_count(BLD_EV_FRAME) == 2u &&
              loop_bld_event_count(BLD_EV_HALT) == 1u &&
              loop_bld_last_frame_id() == -1 &&
              g_fb[0] == 0x05u &&
              g_fb[(size_t)0 * SCREEN_W + 160] == 0x05u &&
              g_fb[(size_t)10 * SCREEN_W + 10] == 0x00u,
              "frame: invalid FA bridge events ignored")) return 1;
    loop_unstage_bld();

    /* 9) BARRACKS through bld_load_raw + phase_bld: FE 06 (id6 14,1,25x23),
     * FD clear, FA 00 frame0 at expected border cells, FC opening text inside
     * after frame; F9 yield + legacy FNV pins unchanged; direct helper
     * comparison and interactive pause both checked. */
    n = bld_load("BARRACKS");
    if (n == 0) {
        selftest_skip("frame BARRACKS FA bridge", "original/bld/BARRACKS.BLD");
        render_clear(0x00);
        return 0;
    }
    staged = bld_load_raw(tf_stage, sizeof tf_stage, bld_filebuf, n);
    if (check(staged != 0, "frame: BARRACKS stage loader")) return 1;
    {
        TextWindowTable dw;
        TextWindow dwin;
        text_descriptors_defaults(&dw);
        if (check(text_window_select(&dw, &dwin, 6u) == 1 &&
                  dwin.left_x == 14 && dwin.top_y == 1 &&
                  dwin.width == 25 && dwin.height == 23,
                  "frame: direct id6 descriptor")) return 1;
        render_clear(0x05);
        text_window_clear(&dwin);
        if (check(text_frame_draw(&dw, &dwin, 0u) == 1,
                  "frame: direct helper frame0")) return 1;
        for (i = 0; i < 12u; i++) {
            expect[i] = g_fb[(size_t)PROBES[i].y * SCREEN_W +
                             (size_t)PROBES[i].x];
            if (check(expect[i] == PROBES[i].color,
                      "frame: direct helper probes")) return 1;
        }
    }
    render_clear(0x05);
    loop_unstage_bld();
    loop_bld_set_interactive(0);
    if (check(loop_stage_bld(tf_stage, staged, 100000) == 1,
              "frame: BARRACKS stage")) return 1;
    phase_bld();
    {
        const BldState *ps = loop_bld_state();
        const TextWindow *bw = loop_bld_window();
        if (check(loop_bld_status() == BLD_YIELD_TEXT && ps != NULL &&
                  ps->yield_op == 0xFCu &&
                  loop_bld_last_frame_id() == 0 &&
                  loop_bld_event_count(BLD_EV_WINDOW) == 1u &&
                  loop_bld_event_count(BLD_EV_CLEAR) == 1u &&
                  loop_bld_event_count(BLD_EV_FRAME) == 1u &&
                  loop_bld_event_count(BLD_EV_TEXT) == 1u &&
                  loop_bld_event_count(BLD_EV_HALT) == 0u &&
                  bw != NULL && bw->left_x == 14 && bw->top_y == 1 &&
                  bw->width == 25 && bw->height == 23 &&
                  tw_test_px(bw, 0, 0, 0, 0) == 0x0Fu &&
                  tw_test_px(bw, 0, 0, 1, 0) == 0x00u,
                  "frame: BARRACKS FC yield opening text")) return 1;
        for (i = 0; i < 12u; i++) {
            u8 p = g_fb[(size_t)PROBES[i].y * SCREEN_W +
                        (size_t)PROBES[i].x];
            if (check(p == expect[i] && p == PROBES[i].color,
                      "frame: BARRACKS bridge frame pixels")) return 1;
        }
    }
    phase_bld();
    {
        const BldState *ps = loop_bld_state();
        const TextWindow *bw = loop_bld_window();
        if (check(loop_bld_status() == BLD_YIELD_INPUT && ps != NULL &&
                  ps->ip == 0x8Cu && ps->yield_op == 0xF9u &&
                  ps->yield_input_arg == 0x13u &&
                  ps->input_pending == 1u &&
                  loop_bld_last_frame_id() == 0 &&
                  loop_bld_event_count(BLD_EV_WINDOW) == 1u &&
                  loop_bld_event_count(BLD_EV_CLEAR) == 1u &&
                  loop_bld_event_count(BLD_EV_FRAME) == 1u &&
                  loop_bld_event_count(BLD_EV_TEXT) == 1u &&
                  bw != NULL && bw->left_x == 14 && bw->top_y == 1 &&
                  bw->width == 25 && bw->height == 23 &&
                  tw_test_px(bw, 0, 0, 0, 0) == 0x0Fu &&
                  tw_test_px(bw, 0, 0, 1, 0) == 0x00u &&
                  g_fb[(size_t)PROBES[0].y * SCREEN_W + PROBES[0].x] == 0x0Fu &&
                  !bld_trace_has(ps, "F9"),
                  "frame: BARRACKS F9 yield unchanged")) return 1;
    }
    guard = 0;
    while (loop_bld_active() && guard++ < 200)
        phase_bld();
    {
        const BldState *ps = loop_bld_state();
        if (check(!loop_bld_active() &&
                  loop_bld_status() == BLD_HALT_FF && ps != NULL &&
                  bld_text_has(ps, "Talk to others") &&
                  bld_fnv((const u8 *)ps->text, ps->text_len) ==
                      0x2889ccb5u &&
                  bld_fnv((const u8 *)ps->trace, ps->trace_len) ==
                      0xcd7c09dfu &&
                  loop_bld_event_count(BLD_EV_WINDOW) == 1u &&
                  loop_bld_event_count(BLD_EV_CLEAR) == 1u &&
                  loop_bld_event_count(BLD_EV_FRAME) == 1u &&
                  loop_bld_event_count(BLD_EV_TEXT) == 1u &&
                  loop_bld_event_count(BLD_EV_HALT) == 1u &&
                  loop_bld_last_frame_id() == 0,
                  "frame: BARRACKS legacy pins unchanged")) return 1;
    }
    render_clear(0x05);
    loop_unstage_bld();
    if (check(loop_stage_bld(tf_stage, staged, 100000) == 1,
              "frame: BARRACKS interactive stage")) return 1;
    loop_bld_set_interactive(1);
    guard = 0;
    while (loop_bld_active() &&
           loop_bld_pause_kind() == LOOP_BLD_PAUSE_NONE && guard++ < 50)
        phase_bld();
    {
        const TextWindow *bw = loop_bld_window();
        if (check(loop_bld_awaiting_input() &&
                  loop_bld_pause_kind() == LOOP_BLD_PAUSE_MENU &&
                  loop_bld_status() == BLD_YIELD_INPUT &&
                  bw != NULL && bw->left_x == 14 && bw->top_y == 1 &&
                  bw->width == 25 && bw->height == 23 &&
                  tw_test_px(bw, 0, 0, 0, 0) == 0x0Fu &&
                  tw_test_px(bw, 0, 0, 1, 0) == 0x00u &&
                  loop_bld_last_frame_id() == 0 &&
                  loop_bld_event_count(BLD_EV_FRAME) == 1u,
                  "frame: BARRACKS interactive F9 frame")) return 1;
        for (i = 0; i < 12u; i++) {
            u8 p = g_fb[(size_t)PROBES[i].y * SCREEN_W +
                        (size_t)PROBES[i].x];
            if (check(p == expect[i],
                      "frame: BARRACKS interactive frame pixels")) return 1;
        }
    }
    loop_bld_set_interactive(0);
    loop_unstage_bld();
    loop_bld_input_clear();
    render_clear(0x00);
    return 0;
}

/* --- HARNESS world/BLD CLI (--bld NAME, --map NAME --enter SLOT) ---
 * Drives a staged session with default answers (Enter at menus, Yes at
 * Yes/No prompts, FB waits auto-acked) and prints the audit summary.
 * Not ported behavior: the original is interactive. */
static void bld_cli_summary(const char *label)
{
    const BldState *ps = loop_bld_state();
    int i;
    printf("bld: %s: status %s pause %d interactive %d active %d\n",
           label, bld_stname(loop_bld_status()),
           (int)loop_bld_pause_kind(), loop_bld_interactive(),
           loop_bld_active());
    if (ps) {
        printf("bld: text %u bytes fnv %08X; trace %u bytes fnv %08X\n",
               (unsigned)ps->text_len,
               (unsigned)bld_fnv((const u8 *)ps->text, ps->text_len),
               (unsigned)ps->trace_len,
               (unsigned)bld_fnv((const u8 *)ps->trace, ps->trace_len));
    }
    printf("bld: events");
    for (i = 0; i < BLD_EV_KIND_COUNT; i++)
        printf(" %u", loop_bld_event_count((BldEventKind)i));
    printf(" (TEXT WINDOW CLEAR FRAME CURSOR WAIT DISPATCH HALT SOUND PRINT "
           "WINDOW_FG DRAW_TEXT UI)\n");
}

static int bld_cli_drive(int max_phases)
{
    int guard = 0;
    while (loop_bld_active() && guard++ < max_phases) {
        LoopBldPauseKind pk = loop_bld_pause_kind();
        if (pk == LOOP_BLD_PAUSE_MENU)
            loop_bld_input_push(KEY_ENTER);
        else if (pk == LOOP_BLD_PAUSE_YESNO)
            loop_bld_input_push('Y');
        phase_bld();
    }
    return !loop_bld_active();
}

static int bld_cli_session(const char *label, int enter_status)
{
    BldStatus st;
    int term;
    if (enter_status != LOOP_BLD_ENTER_OK) {
        fprintf(stderr, "btech-c: %s: %s\n", label,
                loop_bld_enter_str(enter_status));
        return 1;
    }
    term = bld_cli_drive(4000);
    st = loop_bld_status();
    bld_cli_summary(label);
    loop_unstage_bld();
    /* 0 only for a normal script terminal (FF / end / loop guard). */
    if (!term)
        return 1;
    return (st == BLD_HALT_FF || st == BLD_HALT_END || st == BLD_HALT_LOOP)
               ? 0 : 1;
}

static int bld_cli_run_name(const char *name)
{
    memset(&g, 0, sizeof g);
    g.w014A = 1;
    g.w4FBA = 2;
    g.rng_s0 = 0x25; g.rng_s1 = 0x13; g.rng_s2 = 0x90;
    render_clear(0);
    return bld_cli_session(name, loop_enter_bld_name(name));
}

static int bld_cli_run_map(const char *map_name, int slot, int do_enter)
{
    char rel[64];
    char base[32];
    WorldMap m;
    size_t n = 0;
    int i;
    while (map_name[n] && n < sizeof base - 1) {
        base[n] = map_name[n];
        n++;
    }
    base[n] = '\0';
    if (n > 4 && strcmp(base + n - 4, ".MTP") == 0)
        base[n - 4] = '\0';
    snprintf(rel, sizeof rel, "original/mtp/%s.MTP", base);
    if (!world_map_load(rel, &m)) {
        fprintf(stderr, "btech-c: cannot load %s\n", rel);
        return 1;
    }
    printf("map: %s %ux%u tiles %u\n", base, m.width, m.height,
           (unsigned)m.tile_count);
    printf("map: positions:");
    for (i = 0; i < WORLD_BUILDING_SLOTS; i++)
        printf(" %d=(%u,%u)", i,
               (unsigned)((m.building_x[i] & 0x7F) >> 1),
               (unsigned)((m.building_y[i] & 0x7F) >> 1));
    printf("\nmap: slot map:");
    for (i = 0; i < WORLD_SLOT_MAP_BYTES; i++)
        printf(" %02X", m.slot_map[i]);
    printf("\n");
    if (do_enter) {
        int tslot = -1;
        const char *name = world_bld_for_slot(&m, slot);
        int rc;
        if (!name) {
            fprintf(stderr, "btech-c: slot %d does not resolve\n", slot);
            world_map_free(&m);
            return 1;
        }
        if (slot >= 0 && slot < WORLD_BUILDING_SLOTS &&
            world_check_building_trigger(&m, (s16)m.building_x[slot],
                                         (s16)m.building_y[slot], &tslot))
            printf("map: trigger at slot %d -> %d (%s)\n", slot, tslot,
                   name);
        else
            printf("map: trigger not confirmed for slot %d (%s)\n", slot,
                   name);
        memset(&g, 0, sizeof g);
        g.w014A = 1;
        g.w4FBA = 2;
        g.rng_s0 = 0x25; g.rng_s1 = 0x13; g.rng_s2 = 0x90;
        render_clear(0);
        rc = bld_cli_session(name, loop_enter_bld_slot(&m, slot));
        world_map_free(&m);
        return rc;
    }
    world_map_free(&m);
    return 0;
}

/* HARNESS helpers for the save-container selftest: DS offset -> body index
 * (body_index = DS_offset - 0xC614; see savegame.h) and a little-endian u32
 * writer for building the synthetic vector. */
static size_t sg_off(u16 ds)
{
    return (size_t)(ds - SAVEGAME_DS_BASE);
}

static void sg_put32(SaveGame *sg, u16 ds, u32 v)
{
    sg->body[sg_off(ds) + 0] = (u8)(v & 0xFF);
    sg->body[sg_off(ds) + 1] = (u8)((v >> 8) & 0xFF);
    sg->body[sg_off(ds) + 2] = (u8)((v >> 16) & 0xFF);
    sg->body[sg_off(ds) + 3] = (u8)((v >> 24) & 0xFF);
}

/* --- C6a save container: HARNESS (not ported behavior) ---
 * Synthetic vector pins the container layout (version/cursor LE/body) and
 * every anchor accessor; file-backed checks pin parse -> write byte
 * identity against the real saves. DS offset formula:
 * body index = DS offset - 0xC614, file offset = 1 + body index
 * (docs/formats/memory-map.md §SAVE GAME LAYOUT). */
static int selftest_savegame(void)
{
    static u8 vec[SAVEGAME_TOTAL];
    static u8 out[SAVEGAME_TOTAL];
    static u8 raw[0x1000];
    SaveGame sg, back;
    size_t n, len;
    u32 w0, w1, w2;
    const u8 *p;
    u8 b;
    int i;

    /* --- Synthetic container: parse/write byte-exact --- */
    memset(vec, 0, sizeof vec);
    vec[0] = SAVEGAME_VERSION;
    for (i = 0; i < (int)SAVEGAME_BODY; i++)
        vec[1 + i] = (u8)(i * 7 + 3);
    /* cursor X 0x0215 / Y 0xC035 little-endian (GAME5 values) */
    vec[1 + SAVEGAME_BODY] = 0x15;
    vec[2 + SAVEGAME_BODY] = 0x02;
    vec[3 + SAVEGAME_BODY] = 0x35;
    vec[4 + SAVEGAME_BODY] = 0xC0;
    if (check(savegame_parse(vec, sizeof vec, &sg),
              "save: synthetic parse")) return 1;
    if (check(sg.version == SAVEGAME_VERSION &&
              sg.cursor_x == 0x0215 && sg.cursor_y == 0xC035 &&
              memcmp(sg.body, vec + 1, SAVEGAME_BODY) == 0,
              "save: synthetic fields")) return 1;
    n = savegame_write(&sg, out, sizeof out);
    if (check(n == SAVEGAME_TOTAL &&
              memcmp(out, vec, SAVEGAME_TOTAL) == 0,
              "save: synthetic byte-exact round-trip")) return 1;
    if (check(savegame_write(&sg, out, SAVEGAME_TOTAL - 1) == 0,
              "save: write short cap")) return 1;
    if (check(savegame_write(NULL, out, sizeof out) == 0,
              "save: write NULL sg")) return 1;
    if (check(savegame_write(&sg, NULL, sizeof out) == 0,
              "save: write NULL out")) return 1;
    if (check(!savegame_parse(NULL, SAVEGAME_TOTAL, &sg),
              "save: parse NULL data")) return 1;
    if (check(!savegame_parse(vec, SAVEGAME_TOTAL, NULL),
              "save: parse NULL out")) return 1;
    if (check(!savegame_parse(vec, 0, &sg), "save: parse empty")) return 1;
    if (check(!savegame_parse(vec, SAVEGAME_TOTAL - 1, &sg),
              "save: parse truncated")) return 1;
    if (check(!savegame_parse(vec, SAVEGAME_TOTAL + 1, &sg),
              "save: parse oversized")) return 1;
    vec[0] = 0x0B;
    if (check(!savegame_parse(vec, SAVEGAME_TOTAL, &sg),
              "save: parse bad version")) return 1;
    vec[0] = SAVEGAME_VERSION;

    /* --- Anchor accessors: distinct values at every verified anchor --- */
    memset(&sg, 0, sizeof sg);
    sg.version = SAVEGAME_VERSION;
    sg.cursor_x = 0x0215;
    sg.cursor_y = 0xC035;
    sg_put32(&sg, SAVEGAME_DS_CREDITS, 0x11223344u);
    sg_put32(&sg, SAVEGAME_DS_HOLDINGS, 0x55667788u);
    sg_put32(&sg, (u16)(SAVEGAME_DS_HOLDINGS + 4), 0x99AABBCCu);
    sg_put32(&sg, (u16)(SAVEGAME_DS_HOLDINGS + 8), 0xDEADBEEFu);
    memcpy(sg.body + sg_off(SAVEGAME_DS_STORY), "CHAMELEON", 9);
    sg.body[sg_off(SAVEGAME_DS_UNITS) + SAVEGAME_UNIT_STRIDE] = 0x5A;
    sg.body[sg_off(SAVEGAME_DS_VISIBILITY)] = 0xA5;
    sg.body[sg_off(SAVEGAME_DS_VISIBILITY) +
            SAVEGAME_VISIBILITY_BYTES - 1] = 0x5A;
    sg.body[sg_off(SAVEGAME_DS_STATE)] = 0x3C;
    sg.body[sg_off(SAVEGAME_DS_STATE) + SAVEGAME_STATE_BYTES - 1] = 0xC3;
    sg.body[sg_off(SAVEGAME_DS_SHARED) +
            7 * SAVEGAME_SHARED_STRIDE + SAVEGAME_SHARED_STRIDE - 1] = 0x77;
    sg.body[SAVEGAME_BODY - 1] = 0x40;   /* D557 marker index low byte */
    {
        static const u16 mk[SAVEGAME_MARKER_ARRAYS] = {
            SAVEGAME_DS_MARKER_ID, SAVEGAME_DS_MARKER_HI,
            SAVEGAME_DS_MARKER_X,  SAVEGAME_DS_MARKER_Y
        };
        for (i = 0; i < SAVEGAME_MARKER_ARRAYS; i++) {
            sg.body[sg_off(mk[i])] = (u8)(0x10 + i);
            sg.body[sg_off(mk[i]) + SAVEGAME_MARKER_COUNT - 1] =
                (u8)(0x20 + i);
        }
    }
    if (check(savegame_credits(&sg, &w0) && w0 == 0x11223344u,
              "save: credits LE")) return 1;
    if (check(savegame_holdings(&sg, 0, &w0) && w0 == 0x55667788u &&
              savegame_holdings(&sg, 1, &w1) && w1 == 0x99AABBCCu &&
              savegame_holdings(&sg, 2, &w2) && w2 == 0xDEADBEEFu,
              "save: holdings")) return 1;
    if (check(!savegame_holdings(&sg, 3, &w0) &&
              !savegame_holdings(&sg, -1, &w0) &&
              !savegame_holdings(&sg, 0, NULL),
              "save: holdings bounds")) return 1;
    p = savegame_story_slot(&sg, 0);
    if (check(p && strncmp((const char *)p, "CHAMELEON", 9) == 0,
              "save: story slot name")) return 1;
    if (check(savegame_story_slot(&sg, SAVEGAME_STORY_SLOTS) == NULL &&
              savegame_story_slot(&sg, -1) == NULL,
              "save: story slot bounds")) return 1;
    p = savegame_unit_record(&sg, 1);
    if (check(p && p[0] == 0x5A, "save: unit record")) return 1;
    if (check(savegame_unit_record(&sg, SAVEGAME_UNITS) == NULL,
              "save: unit record bounds")) return 1;
    p = savegame_visibility(&sg);
    if (check(p && p[0] == 0xA5 &&
              p[SAVEGAME_VISIBILITY_BYTES - 1] == 0x5A,
              "save: visibility span")) return 1;
    p = savegame_state_block(&sg);
    if (check(p && p[0] == 0x3C &&
              p[SAVEGAME_STATE_BYTES - 1] == 0xC3,
              "save: state block span")) return 1;
    p = savegame_shared_table_row(&sg, 7);
    if (check(p && p[SAVEGAME_SHARED_STRIDE - 1] == 0x77,
              "save: shared table row")) return 1;
    if (check(savegame_shared_table_row(&sg, SAVEGAME_SHARED_ROWS) == NULL,
              "save: shared table bounds")) return 1;
    for (i = 0; i < SAVEGAME_MARKER_ARRAYS; i++) {
        p = savegame_marker_array(&sg, i);
        if (check(p && p[0] == (u8)(0x10 + i) &&
                  p[SAVEGAME_MARKER_COUNT - 1] == (u8)(0x20 + i),
                  "save: marker array span")) return 1;
    }
    if (check(savegame_marker_array(&sg, SAVEGAME_MARKER_ARRAYS) == NULL,
              "save: marker array bounds")) return 1;
    if (check(savegame_byte(&sg, SAVEGAME_DS_BASE, &b) && b == 0 &&
              savegame_byte(&sg, SAVEGAME_DS_END, &b) && b == 0x40,
              "save: byte anchors")) return 1;
    if (check(!savegame_byte(&sg, (u16)(SAVEGAME_DS_BASE - 1), &b) &&
              !savegame_byte(&sg, (u16)(SAVEGAME_DS_END + 1), &b) &&
              !savegame_byte(&sg, SAVEGAME_DS_BASE, NULL) &&
              !savegame_byte(NULL, SAVEGAME_DS_BASE, &b),
              "save: byte bounds")) return 1;
    n = savegame_write(&sg, out, sizeof out);
    if (check(n == SAVEGAME_TOTAL && savegame_parse(out, n, &back),
              "save: accessor write/parse")) return 1;
    if (check(back.version == sg.version &&
              memcmp(back.body, sg.body, SAVEGAME_BODY) == 0 &&
              back.cursor_x == sg.cursor_x &&
              back.cursor_y == sg.cursor_y,
              "save: accessor round-trip")) return 1;

    /* --- File-backed: real saves must parse -> write byte-identically.
     * original/ is gitignored local data: skip loudly when absent.
     * GAME1 differs between original/saves and BATTLETECH_CHI (and
     * GAME1_ghidramcp), so only the bytes actually read are pinned,
     * never a GAME1 hash. GAME5 cross-checks the verified anchors. --- */
    for (i = 1; i <= 6; i++) {
        char rel[40];
        snprintf(rel, sizeof rel, "original/saves/GAME%d", i);
        if (!world_read_file(rel, raw, sizeof raw, &len)) {
            selftest_skip("save parse/write round-trip", rel);
            continue;
        }
        if (check(len == SAVEGAME_TOTAL, "save: file size 0xF49")) return 1;
        if (check(savegame_parse(raw, len, &sg), "save: file parse")) return 1;
        n = savegame_write(&sg, out, sizeof out);
        if (check(n == SAVEGAME_TOTAL, "save: file write length")) return 1;
        if (check(memcmp(raw, out, SAVEGAME_TOTAL) == 0,
                  "save: file byte identity")) return 1;
        if (i == 5) {
            if (check(savegame_credits(&sg, &w0) && w0 == 57u,
                      "save: GAME5 credits 57")) return 1;
            if (check(savegame_holdings(&sg, 0, &w0) && w0 == 0u &&
                      savegame_holdings(&sg, 1, &w1) && w1 == 13326u &&
                      savegame_holdings(&sg, 2, &w2) && w2 == 0u,
                      "save: GAME5 holdings {0,13326,0}")) return 1;
            if (check(sg.cursor_x == 0x0215 && sg.cursor_y == 0xC035,
                      "save: GAME5 cursor 0x0215/0xC035")) return 1;
            p = savegame_story_slot(&sg, 0);
            if (check(p && strncmp((const char *)p, "CHAMELEON", 9) == 0,
                      "save: GAME5 story0 CHAMELEON")) return 1;
        }
    }
    return 0;
}

/* --- W0/W1: 1DE9 map-window core + world-map composer/commit/chunky --------
 * Original: 207F:13D9/1314/1DF8 and 207F:18EF -> 1F3D:06C3 -> 207F:245C ->
 * 24D7 (docs/engine/viewport.md "Minimal world-map render slice plan").
 * The composer reference below is a literal transliteration of the ASM with
 * the registers kept as locals; it shares no code with render.c. --------- */

typedef struct {
    unsigned calls;               /* painter calls */
    unsigned side, top, body;      /* 1AA8 / 1ACE / 1AF4 */
    unsigned seen[4][RENDER_PLANE_BYTES]; /* per-plane write count */
} WorldRefCensus;

/* One EGA byte write with GC[5]=2/GC[8]=0: the latches loaded by the
 * preceding A400 read are stored into all four planes. */
static void world_ref_copy4(u8 dst[4][RENDER_PLANE_BYTES],
                            const u8 src[4][RENDER_PLANE_BYTES],
                            unsigned d, unsigned s, WorldRefCensus *cen)
{
    int p;
    for (p = 0; p < 4; p++) {
        dst[p][d] = src[p][s];
        cen->seen[p][d]++;
    }
}

/* 207F:1C83 (called from the 1AA8 wrapper). */
static void world_ref_1c83(u8 dst[4][RENDER_PLANE_BYTES],
                           const u8 src[4][RENDER_PLANE_BYTES],
                           u8 prop, unsigned di, int a44f, int a450,
                           int a451, WorldRefCensus *cen)
{
    unsigned s = (unsigned)prop * 32u;
    int rows = a44f ? 8 : 16;
    if (a451) s += 0x10;
    if (!a450) s += 1;
    cen->side++;
    while (rows-- > 0) {
        world_ref_copy4(dst, src, di, s, cen);
        s += 2;
        di += 40;
    }
}

/* 207F:1BDF (called from the 1ACE wrapper). */
static void world_ref_1bdf(u8 dst[4][RENDER_PLANE_BYTES],
                           const u8 src[4][RENDER_PLANE_BYTES],
                           u8 prop, unsigned di, WorldRefCensus *cen)
{
    unsigned s = (unsigned)prop * 32u + 0x10u;
    int rows;
    cen->top++;
    for (rows = 8; rows > 0; rows--) {
        world_ref_copy4(dst, src, di, s, cen);
        world_ref_copy4(dst, src, di + 1, s + 1, cen);
        s += 2;
        di += 40;
    }
}

/* 207F:1B71 (called from the 1AF4 wrapper). */
static void world_ref_1b71(u8 dst[4][RENDER_PLANE_BYTES],
                           const u8 src[4][RENDER_PLANE_BYTES],
                           u8 prop, unsigned di, int a44f, WorldRefCensus *cen)
{
    unsigned s = (unsigned)prop * 32u;
    int rows = a44f ? 8 : 16;
    cen->body++;
    while (rows-- > 0) {
        world_ref_copy4(dst, src, di, s, cen);
        world_ref_copy4(dst, src, di + 1, s + 1, cen);
        s += 2;
        di += 40;
    }
}

/* Literal 207F:18EF walk, EGA tB764==2 branch.  The 1AA8/1ACE/1AF4 wrappers
 * push/pop DI around the inner painter, so only the caller's DI updates
 * (A452 / A452>>1) survive.  Label comments cite the ASM addresses. */
static void world_ref_18ef(u8 dst[4][RENDER_PLANE_BYTES],
                           const u8 src[4][RENDER_PLANE_BYTES],
                           const u8 win[RENDER_PROP_WINDOW],
                           u16 cur_x, u16 cur_y, WorldRefCensus *cen)
{
    unsigned di = 0x0D;   /* 191E..192D: DI=0x0D, A452=2 */
    unsigned bx, xt, yt;
    int a44f = 0, a450 = 0, a451 = 0;
    int i, k;

    memset(cen, 0, sizeof *cen);
    /* 1959..197E: bx = xt + 24*yt, [09ED]=bx, bx += 0x7AD. */
    yt = (unsigned)(((cur_y & 0xFF) >> 1) & 7) + 2u;
    xt = (unsigned)(((cur_x & 0xFF) >> 1) & 7) + 2u;
    bx = xt + yt * 24u;
    /* 197F: mov [A44F],0 */
    a44f = 0;
    /* 1982: test [A44D],1 / jz 19F5 */
    if ((cur_y & 1u) != 0) {
        /* 1993: test [A44B],1 / jz 19B7 */
        if ((cur_x & 1u) != 0) {
            a450 = 0; a44f = 1; a451 = 1;             /* 198B..199B */
            world_ref_1c83(dst, src, win[bx], di, a44f, a450, a451, cen);
            bx++; di += 1;                            /* 19A0..19A5 */
        }
        for (i = 0; i < 0x0D; i++) {                  /* 19B7..19BA */
            world_ref_1bdf(dst, src, win[bx], di, cen);
            di += 2; bx++;                           /* 19B0..19B4 */
        }
        /* 19C8: test [A44B],1 / jnz 19EE */
        if ((cur_x & 1u) == 0) {
            a450 = 1; a44f = 1; a451 = 1;             /* 19D0..19D6 */
            world_ref_1c83(dst, src, win[bx], di, a44f, a450, a451, cen);
            di += 1; bx++;                           /* 19DB..19DD */
        }
        bx += 0x0A; di += 0x125;                      /* 19EE..19F2: A456 */
    }
    /* 19F5: A44F=A450=A451=0, A458=0x0C */
    a44f = a450 = a451 = 0;
    for (k = 0; k < 0x0C; k++) {                      /* 1A05..1A4A */
        if ((cur_x & 1u) != 0) {
            a450 = 0;                                /* 1A0D..1A0F */
            world_ref_1c83(dst, src, win[bx], di, a44f, a450, a451, cen);
            bx++; di += 1;                           /* 1A14..1A19 */
        }
        for (i = 0; i < 0x0D; i++) {                  /* 1A1F..1A22 */
            world_ref_1b71(dst, src, win[bx], di, a44f, cen);
            bx++; di += 2;                           /* 1A27..1A2C */
        }
        if ((cur_x & 1u) == 0) {
            a450 = 1;                                /* 1A38..1A3A */
            world_ref_1c83(dst, src, win[bx], di, a44f, a450, a451, cen);
            bx++; di += 1;
        }
        bx += 0x0A; di += 0x265;                      /* 1A4A..1A55: A454 */
    }
    /* 1A57: test [A44D],1 / jnz 1AA1 */
    if ((cur_y & 1u) == 0) {
        a44f = 1;                                    /* 1A5F */
        if ((cur_x & 1u) != 0) {
            a450 = 0;                                /* 1A6C..1A6E */
            world_ref_1c83(dst, src, win[bx], di, a44f, a450, a451, cen);
            bx++; di += 1;
        }
        for (i = 0; i < 0x0D; i++) {                  /* 1A7E..1A81 */
            world_ref_1b71(dst, src, win[bx], di, a44f, cen);
            di += 2; bx++;                           /* 1A86..1A89 */
        }
        if ((cur_x & 1u) == 0) {
            a450 = 1;                                /* 1A97..1A99 */
            world_ref_1c83(dst, src, win[bx], di, a44f, a450, a451, cen);
        }
    }
    cen->calls = cen->side + cen->top + cen->body;
}

static int selftest_world_compose(void)
{
    static u8 seg[MAP_WINDOW_SEG_BYTES];
    static u8 seg_ref[MAP_WINDOW_SEG_BYTES];
    static u8 a400[4][RENDER_PLANE_BYTES];
    static u8 ac00[4][RENDER_PLANE_BYTES];
    static u8 ac00_ref[4][RENDER_PLANE_BYTES];
    static u8 a000[4][RENDER_PLANE_BYTES];
    static u8 prop[RENDER_PROP_WINDOW];
    static u8 chunky[SCREEN_N];
    static const u16 cursors[][2] = {
        { 0x0000, 0x0000 }, { 0x0001, 0x0000 }, { 0x0000, 0x0001 },
        { 0x0001, 0x0001 }, { 0x1234, 0x5678 }
    };
    BattleState b;
    WorldRefCensus cen;
    RenderWorldStats st;
    int i, p, r, c, t;

    /* --- (A) W0: 64K segment support for world grid1 0x90..0x9F --- */
    for (i = 0; i < (int)MAP_WINDOW_SEG_BYTES; i++)
        seg[i] = (u8)(i * 13 + 7);
    /* block (al=5, bl=3) -> si=0x424+3*8+5=0x441; grid1=0x90 (template
     * 0x301D), grid2=0x80 (direct template-copy path). */
    seg[0x441] = 0x90;
    seg[0x441 + 0x240] = 0x80;
    {
        u16 di = 0x0100;
        u8 ret = map_window_13d9(seg, MAP_WINDOW_SEG_BYTES, &di, 5, 3);
        if (check(ret == 0x90 && di == 0x0108,
                  "w0: 13D9 64K return/di")) return 1;
        if (check(seg[0x273] == (u8)((5 + 3) & 3) &&
                  seg[0x272] == 0,
                  "w0: 13D9 parity bytes")) return 1;
        for (r = 0; r < 8; r++)
            for (c = 0; c < 8; c++)
                if (check(seg[0x100 + r * 0x18 + c] ==
                          (u8)((0x301D + r * 8 + c) * 13 + 7),
                          "w0: 13D9 reads template >0x3000 (64K)")) return 1;
    }
    {
        /* Same call capped at 0x3000: the template read is guarded -> 0. */
        u16 di = 0x0100;
        (void)map_window_13d9(seg, BATTLE_MAP_RAW_MAX, &di, 5, 3);
        for (r = 0; r < 8; r++)
            for (c = 0; c < 8; c++)
                if (check(seg[0x100 + r * 0x18 + c] == 0,
                          "w0: 13D9 0x3000 cap guarded")) return 1;
    }
    {
        /* grid1 0x9F -> template 0x33DD (the top of the world range). */
        u16 di = 0x0200;
        seg[0x441] = 0x9F;
        (void)map_window_13d9(seg, MAP_WINDOW_SEG_BYTES, &di, 5, 3);
        for (r = 0; r < 8; r++)
            for (c = 0; c < 8; c++)
                if (check(seg[0x200 + r * 0x18 + c] ==
                          (u8)((0x33DD + r * 8 + c) * 13 + 7),
                          "w0: 13D9 grid1 0x9F template")) return 1;
        seg[0x441] = 0x90;
    }
    /* --- (B) W0: battle wrappers delegate to the core --- */
    battle_init(&b);
    b.map.raw_len = BATTLE_MAP_RAW_MAX;
    memcpy(b.map.raw, seg, BATTLE_MAP_RAW_MAX);
    b.cursor_x = 0x0215;
    b.cursor_y = 0xC035;
    memcpy(seg_ref, seg, MAP_WINDOW_SEG_BYTES);
    battle_map_rebuild_1314(&b);
    map_window_rebuild_1314(seg_ref, BATTLE_MAP_RAW_MAX, 0x0215, 0xC035);
    if (check(memcmp(b.map.raw, seg_ref, BATTLE_MAP_RAW_MAX) == 0 &&
              memcmp(b.map.props, seg_ref + MAP_WINDOW_PROP_OFF,
                     BATTLE_MAP_MAX) == 0,
              "w0: battle 1314 wrapper parity")) return 1;
    {
        u16 di_b = 0x0300, di_c = 0x0300;
        u8 rb = battle_map_13d9(&b.map, &di_b, 3, 4);
        u8 rc = map_window_13d9(seg_ref, BATTLE_MAP_RAW_MAX, &di_c, 3, 4);
        if (check(rb == rc && di_b == di_c,
                  "w0: battle 13D9 wrapper parity")) return 1;
    }
    /* Edge block coordinates exercise the 0xFF/8 adjustments under bounds. */
    {
        static const u8 edges[][2] = {
            { 0xFF, 0xFF }, { 8, 8 }, { 1, 0xFF }, { 0xFF, 1 }, { 1, 8 }
        };
        for (t = 0; t < (int)(sizeof edges / sizeof edges[0]); t++) {
            u16 dib = 0x0400, dic = 0x0400;
            u8 rb, rc;
            memcpy(b.map.raw, seg, BATTLE_MAP_RAW_MAX);
            memcpy(seg_ref, seg, BATTLE_MAP_RAW_MAX);
            rb = battle_map_13d9(&b.map, &dib, edges[t][0], edges[t][1]);
            rc = map_window_13d9(seg_ref, BATTLE_MAP_RAW_MAX, &dic,
                                 edges[t][0], edges[t][1]);
            if (check(rb == rc && dib == dic &&
                      memcmp(b.map.raw, seg_ref, BATTLE_MAP_RAW_MAX) == 0,
                      "w0: 13D9 edge coords parity")) return 1;
        }
    }

    b.cursor_x = 0x001A;
    b.cursor_y = 0x000C;
    battle_map_update_base(&b);
    {
        MapWindowBase w = map_window_base_calc(0x001A, 0x000C);
        if (check(b.map.col == w.xt && b.map.row_off == w.row &&
                  b.map.base == w.base,
                  "w0: battle 1DF8 wrapper parity")) return 1;
    }

    /* --- (C) W0: 1DF8 writes [09F1]/[09EF]/[09ED] byte-guarded --- */
    memset(seg_ref, 0xEE, 0x9F4);
    map_window_base_1df8(seg_ref, 0x9ED, 0x1234, 0x5678);
    if (check(seg_ref[0x9ED] == 0xEE, "w0: 1DF8 nothing below 0x9ED")) return 1;
    map_window_base_1df8(seg_ref, 0x9EE, 0x1234, 0x5678);
    if (check(seg_ref[0x9ED] == 0x94 && seg_ref[0x9EE] == 0xEE,
              "w0: 1DF8 base low byte")) return 1;
    map_window_base_1df8(seg_ref, 0x9F0, 0x1234, 0x5678);
    if (check(seg_ref[0x9ED] == 0x94 && seg_ref[0x9EE] == 0x00 &&
              seg_ref[0x9EF] == 0x04 && seg_ref[0x9F0] == 0xEE,
              "w0: 1DF8 col low byte")) return 1;
    map_window_base_1df8(seg_ref, 0x9F3, 0x1234, 0x5678);
    if (check(seg_ref[0x9ED] == 0x94 && seg_ref[0x9EE] == 0x00 &&
              seg_ref[0x9EF] == 0x04 && seg_ref[0x9F0] == 0x00 &&
              seg_ref[0x9F1] == 0x90 && seg_ref[0x9F2] == 0x00,
              "w0: 1DF8 row/base words")) return 1;

    /* --- (D) W1: 18EF composer census/parity/coverage --- */
    for (p = 0; p < 4; p++)
        for (i = 0; i < (int)RENDER_PLANE_BYTES; i++)
            a400[p][i] = (u8)((i * 37 + p * 11 + 5) & 0xFF);
    for (i = 0; i < (int)RENDER_PROP_WINDOW; i++)
        prop[i] = (u8)(i * 7 + 3);
    for (t = 0; t < (int)(sizeof cursors / sizeof cursors[0]); t++) {
        u16 cx = cursors[t][0], cy = cursors[t][1];
        memset(ac00, 0xAA, sizeof ac00);
        memset(ac00_ref, 0xAA, sizeof ac00_ref);
        render_world_compose_stats(ac00, a400, prop, cx, cy, &st);
        world_ref_18ef(ac00_ref, a400, prop, cx, cy, &cen);
        if (check(memcmp(ac00, ac00_ref, sizeof ac00) == 0,
                  "w1: 18EF matches literal reference walk")) return 1;
        if (check(st.calls == 182 && st.side == 13 &&
                  st.top == ((cy & 1) ? 13u : 0u) &&
                  st.body == ((cy & 1) ? 156u : 169u) &&
                  st.bytes == 5400,
                  "w1: 18EF call census")) return 1;
        if (check(cen.calls == 182 && cen.side == 13 &&
                  cen.top == ((cy & 1) ? 13u : 0u) &&
                  cen.body == ((cy & 1) ? 156u : 169u),
                  "w1: reference census")) return 1;
        for (p = 0; p < 4; p++) {
            for (i = 0; i < (int)RENDER_PLANE_BYTES; i++) {
                unsigned row = (unsigned)i / RENDER_ROW_BYTES;
                unsigned col = (unsigned)i % RENDER_ROW_BYTES;
                unsigned want = (col >= RENDER_MAP_X && row < RENDER_MAP_ROWS)
                                    ? 1u : 0u;
                if (check(cen.seen[p][i] == want,
                          "w1: exact map-region coverage")) return 1;
                if (want == 0 && ac00[p][i] != 0xAA) {
                    check(0, "w1: non-map region untouched");
                    return 1;
                }
            }
        }
    }

    /* --- (E) W1: 06C3 commit = AC00 cols 13..39 -> A000, no strays --- */
    for (p = 0; p < 4; p++)
        for (i = 0; i < (int)RENDER_PLANE_BYTES; i++)
            ac00[p][i] = (u8)((i * 29 + p * 7 + 1) & 0xFF);
    memset(a000, 0x5A, sizeof a000);
    render_world_commit(a000, ac00);
    for (p = 0; p < 4; p++) {
        for (r = 0; r < (int)RENDER_MAP_ROWS; r++) {
            for (c = 0; c < (int)RENDER_MAP_W; c++) {
                unsigned o = (unsigned)r * RENDER_ROW_BYTES + RENDER_MAP_X + (unsigned)c;
                if (check(a000[p][o] == ac00[p][o],
                          "w1: commit copies map region")) return 1;
            }
            for (c = 0; c < (int)RENDER_MAP_X; c++)
                if (check(a000[p][(unsigned)r * RENDER_ROW_BYTES + (unsigned)c] == 0x5A,
                          "w1: commit leaves left panel")) return 1;
        }
        for (i = (int)RENDER_MAP_ROWS * (int)RENDER_ROW_BYTES;
             i < (int)RENDER_PLANE_BYTES; i++)
            if (check(a000[p][i] == 0x5A, "w1: commit leaves rows 200+")) return 1;
    }

    /* --- (F) W1: planar -> chunky, hand-computed pattern --- */
    memset(a000, 0, sizeof a000);
    a000[0][0] = 0x80;   /* (0,0) plane0 bit7 -> pixel 1 */
    a000[1][0] = 0x40;   /* (0,1) plane1 bit6 -> pixel 2 */
    a000[2][0] = 0x20;   /* (0,2) plane2 bit5 -> pixel 4 */
    a000[3][0] = 0x10;   /* (0,3) plane3 bit4 -> pixel 8 */
    a000[0][1] = 0x01;   /* (0,15) plane0 bit0 -> pixel 1 (MSB-first) */
    a000[3][40] = 0x80;  /* (1,0) plane3 bit7 -> pixel 8 */
    render_planar_to_chunky(chunky, a000);
    if (check(chunky[0] == 1 && chunky[1] == 2 && chunky[2] == 4 &&
              chunky[3] == 8 && chunky[15] == 1 && chunky[320] == 8,
              "w1: chunky hand pattern")) return 1;
    {
        int bad = 0;
        for (i = 0; i < SCREEN_N; i++)
            if (i != 0 && i != 1 && i != 2 && i != 3 && i != 15 && i != 320 &&
                chunky[i] != 0)
                bad = 1;
        if (check(!bad, "w1: chunky no strays")) return 1;
    }
    for (p = 0; p < 4; p++)
        memset(a000[p], 0xFF, RENDER_PLANE_BYTES);
    render_planar_to_chunky(chunky, a000);
    {
        int bad = 0;
        for (i = 0; i < SCREEN_N; i++)
            if (chunky[i] != 0x0F)
                bad = 1;
        if (check(!bad, "w1: chunky all-planes 0xF")) return 1;
    }
    return 0;
}

/* --- World render W1a: ICN load chain + 0260 expander (HARNESS) ---------
 * Original: 1F3D:063B (file 0x1AE0B) reads the u16 length prefix and then
 * exactly that many bytes (raw[2:]) into the nibble staging buffer;
 * 1F3D:049D (file 0x1AC6D) reads the format byte (raw[2]) and decodes the
 * stream at raw+3 for prefix-1 bytes: format 1 -> 207F:22F8 row-major
 * (file 0x1DEE8), anything else -> 207F:2368 column-major (file 0x1DF58).
 * 207F:0260 (file 0x1BE50) then expands 0x1F40 nibble bytes (4bpp, 2 px/byte,
 * high nibble = even pixel) into 4 EGA planes at offsets 0..0x1F3F with
 * GC[5]=2 (write mode 2) and per-pixel bit mask 0x80..0x01: source is
 * consumed linearly, 4 bytes per destination byte, and the destination is
 * tile-linear 32-byte planar chunks (= 128-byte nibble chunks, 250 tiles;
 * tiles 0xFA..0xFF stay stale).
 * Independently verified 2026-12-19: shipped BTTLTECH.ICN + this chain vs
 * the coherent live A400 page (viewport-live/map_plane{0..3}.bin at 0x4000)
 * differs 0/9/4/2 bytes in planes 0/1/2/3, all in animated tiles
 * 105/111/113 (DS:0x4B0 list members). */
#define WORLD_LIVE_A400_DIR "/mnt/data/opencode/viewport-live"

/* Literal transliteration of 207F:0260; shares no code with render.c.
 * Pixel q (left to right) is stored in bit 7-q; its colour is the high
 * (even q) / low (odd q) nibble of source byte di*4 + q/2. */
static void world_icn_ref_expand(const u8 nib[ASSET_FULL],
                                 u8 planes[4][RENDER_PLANE_BYTES])
{
    unsigned di, q, p;
    memset(planes, 0, 4u * RENDER_PLANE_BYTES);
    for (di = 0; di < 0x1F40u; di++) {
        for (q = 0; q < 8u; q++) {
            u8 src = nib[di * 4u + q / 2u];
            u8 pix = (q & 1u) ? (u8)(src & 0x0Fu) : (u8)(src >> 4);
            for (p = 0; p < 4u; p++)
                if (((pix >> p) & 1u) != 0)
                    planes[p][di] |= (u8)(0x80u >> q);
        }
    }
}

static int selftest_world_icn(void)
{
    static u8 nib[ASSET_FULL];
    static u8 planes[4][RENDER_PLANE_BYTES];
    static u8 planes_ref[4][RENDER_PLANE_BYTES];
    static u8 filebuf[65536];
    static u8 livebuf[65536];
    static const char *const LIVE[4] = {
        WORLD_LIVE_A400_DIR "/map_plane0.bin",
        WORLD_LIVE_A400_DIR "/map_plane1.bin",
        WORLD_LIVE_A400_DIR "/map_plane2.bin",
        WORLD_LIVE_A400_DIR "/map_plane3.bin"
    };
    FILE *f;
    size_t n, i;
    int p, tail_ok;

    /* --- (A) 0260: hand vectors + independent reference walk --- */
    /* Bit order: source bytes 10 20 40 80 -> pixels 1,0,2,0,4,0,8,0, so
     * pixel q sits in bit 7-q and plane p gets bit p of the colour:
     * plane0 0x80 (q0=1), plane1 0x20 (q2=2), plane2 0x08 (q4=4),
     * plane3 0x02 (q6=8) at destination byte 0. */
    memset(nib, 0, sizeof nib);
    nib[0] = 0x10; nib[1] = 0x20; nib[2] = 0x40; nib[3] = 0x80;
    memset(planes, 0xA5, sizeof planes);
    render_expand_0260(nib, planes);
    if (check(planes[0][0] == 0x80 && planes[1][0] == 0x20 &&
              planes[2][0] == 0x08 && planes[3][0] == 0x02,
              "w1a: 0260 bit order")) return 1;
    if (check(planes[0][1] == 0 && planes[1][1] == 0 &&
              planes[2][1] == 0 && planes[3][1] == 0,
              "w1a: 0260 only byte 0 from source 0..3")) return 1;
    tail_ok = 1;
    for (p = 0; p < 4; p++)
        for (i = 0x1F40; i < RENDER_PLANE_BYTES; i++)
            if (planes[p][i] != 0xA5) tail_ok = 0;
    if (check(tail_ok, "w1a: 0260 leaves 0x1F40..0x1FFF untouched")) return 1;
    /* Tile-linear stride: tile 1 row 0 byte 0 is source 128 -> plane byte
     * 0x20 (tile 1 = 32 planar bytes), NOT screen offset 2. */
    memset(nib, 0, sizeof nib);
    nib[128] = 0xF0;   /* pixels x=0,1 = 0xF,0x0 */
    memset(planes, 0, sizeof planes);
    render_expand_0260(nib, planes);
    if (check(planes[0][0x20] == 0x80 && planes[1][0x20] == 0x80 &&
              planes[2][0x20] == 0x80 && planes[3][0x20] == 0x80,
              "w1a: 0260 tile-linear 128-byte chunks")) return 1;
    if (check(planes[0][2] == 0 && planes[0][0x21] == 0,
              "w1a: 0260 not a 20-tile screen row")) return 1;
    /* Full reference walk on a pseudo-random buffer; tail sentinel. */
    for (i = 0; i < ASSET_FULL; i++)
        nib[i] = (u8)(i * 31u + 7u);
    memset(planes, 0x5A, sizeof planes);
    render_expand_0260(nib, planes);
    world_icn_ref_expand(nib, planes_ref);
    for (p = 0; p < 4; p++)
        if (check(memcmp(planes[p], planes_ref[p], 0x1F40) == 0,
                  "w1a: 0260 matches literal reference")) return 1;
    tail_ok = 1;
    for (p = 0; p < 4; p++)
        for (i = 0x1F40; i < RENDER_PLANE_BYTES; i++)
            if (planes[p][i] != 0x5A) tail_ok = 0;
    if (check(tail_ok, "w1a: 0260 reference tail untouched")) return 1;
    /* The last four source bytes feed the last written byte (0x1F3F). */
    nib[0x7CFC] = nib[0x7CFD] = nib[0x7CFE] = nib[0x7CFF] = 0xFF;
    render_expand_0260(nib, planes);
    if (check(planes[0][0x1F3F] == 0xFF && planes[3][0x1F3F] == 0xFF,
              "w1a: 0260 last source bytes -> 0x1F3F")) return 1;

    /* --- (B) ICN header validation (1F3D:063B + 049D) --- */
    memset(filebuf, 0, 16);
    if (check(render_icn_load(NULL, 10, nib) == 0 &&
              render_icn_load(filebuf, 10, NULL) == 0,
              "w1a: icn NULL guards")) return 1;
    if (check(render_icn_load(filebuf, 2, nib) == 0,
              "w1a: icn short header")) return 1;
    filebuf[2] = 1;   /* prefix 0: no format byte */
    if (check(render_icn_load(filebuf, 5, nib) == 0,
              "w1a: icn zero prefix")) return 1;
    filebuf[0] = 10; filebuf[1] = 0;
    if (check(render_icn_load(filebuf, 8, nib) == 0,
              "w1a: icn truncated payload")) return 1;
    filebuf[0] = 4; filebuf[1] = 0; filebuf[2] = 0;   /* unknown format */
    if (check(render_icn_load(filebuf, 6, nib) == 0 &&
              nib[0] == 0 && nib[ASSET_FULL - 1] == 0,
              "w1a: icn unknown format zeroes output")) return 1;
    /* The prefix bounds the stream: a literal count overrunning the payload
     * stops at prefix-1 bytes, not at raw_len. */
    memset(filebuf, 0, 16);
    filebuf[0] = 3;   /* payload: fmt + 2 stream bytes */
    filebuf[2] = 1;
    filebuf[3] = 0x05;   /* literal run 5 */
    filebuf[4] = 0xA1;
    filebuf[5] = 0xB2;   /* past the prefix: must not be read */
    if (check(render_icn_load(filebuf, 7, nib) == 1 &&
              nib[0] == 0xA1 && nib[1] == 0,
              "w1a: icn prefix bounds the stream")) return 1;
    /* Format 2 routes to the 2368 column walk. */
    memset(filebuf, 0, 16);
    filebuf[0] = 4; filebuf[1] = 0; filebuf[2] = 2;
    filebuf[3] = 0x02; filebuf[4] = 0x11; filebuf[5] = 0x22;
    if (check(render_icn_load(filebuf, 6, nib) == 1 &&
              nib[0] == 0x11 && nib[160] == 0x22,
              "w1a: icn fmt2 column walk")) return 1;
    /* 2368 column walk, 200-write wrap and negative-count repeat. */
    {
        static const u8 WRAP[] = { 0x80, 0xAA, 0xB8, 0xBB, 0x01, 0xCC };
        memset(nib, 0, sizeof nib);
        n = decode_col_major_2368(WRAP, sizeof WRAP, nib);
        if (check(n == 201 && nib[0] == 0xAA && nib[160 * 127] == 0xAA &&
                  nib[160 * 128] == 0xBB && nib[31840] == 0xBB &&
                  nib[1] == 0xCC && nib[2] == 0,
                  "w1a: 2368 walk/wrap/negative repeat")) return 1;
    }
    /* A zero run count is a 16-bit `loop` counter: 0x10000 writes, bounded
     * by the 0x7D00 output budget. */
    {
        static const u8 ZRUN[] = { 0x00, 0x00, 0x00, 0x77 };
        memset(nib, 0, sizeof nib);
        n = decode_col_major_2368(ZRUN, sizeof ZRUN, nib);
        if (check(n == ASSET_FULL && nib[0] == 0x77 && nib[1] == 0x77 &&
                  nib[ASSET_FULL - 1] == 0x77,
                  "w1a: 2368 zero count loops 0x10000")) return 1;
    }

    /* --- (C) Shipped ICNs: header + exact 22F8 decode + 0260 --- */
    f = open_repo_file("original/icn/BTTLTECH.ICN");
    if (!f) {
        selftest_skip("w1a BTTLTECH.ICN decode/expand",
                      "original/icn/BTTLTECH.ICN");
    } else {
        n = fread(filebuf, 1, sizeof filebuf, f);
        fclose(f);
        if (check(n == 28861 && filebuf[0] == 0xBB && filebuf[1] == 0x70 &&
                  filebuf[2] == 1,
                  "w1a: BTTLTECH header 28861/28859/fmt1")) return 1;
        if (check(render_icn_load(filebuf, n, nib) == 1,
                  "w1a: BTTLTECH load")) return 1;
        if (check(s_fnv(nib, ASSET_FULL) == 0xc3537ad1u,
                  "w1a: BTTLTECH 22F8 decode fnv")) return 1;
        memset(planes, 0x5A, sizeof planes);
        render_expand_0260(nib, planes);
        tail_ok = 1;
        for (p = 0; p < 4; p++)
            for (i = 0x1F40; i < RENDER_PLANE_BYTES; i++)
                if (planes[p][i] != 0x5A) tail_ok = 0;
        if (check(tail_ok, "w1a: BTTLTECH page tail untouched")) return 1;
        /* Gate vs the coherent live A400 page (map_plane*.bin is a 64K
         * per-plane dump of A000..; A400 lives at 0x4000). Expected diff
         * 0/9/4/2 in planes 0/1/2/3, only animated tiles 105/111/113. */
        {
            int have_live = 1;
            static const int WANT_DIFF[4] = { 0, 9, 4, 2 };
            for (p = 0; p < 4; p++) {
                f = fopen(LIVE[p], "rb");
                if (!f) { have_live = 0; break; }
                fclose(f);
            }
            if (!have_live) {
                selftest_skip("w1a live A400 diff",
                              WORLD_LIVE_A400_DIR "/map_plane*.bin");
            } else {
                for (p = 0; p < 4; p++) {
                    int diff = 0, bad_tile = 0;
                    unsigned tile;
                    f = fopen(LIVE[p], "rb");
                    n = fread(livebuf, 1, sizeof livebuf, f);
                    fclose(f);
                    if (check(n == sizeof livebuf,
                              "w1a: live plane size 64K")) return 1;
                    for (i = 0; i < 0x1F40; i++) {
                        if (livebuf[0x4000 + i] != planes[p][i]) {
                            diff++;
                            tile = (unsigned)i / 32u;
                            if (tile != 105u && tile != 111u && tile != 113u)
                                bad_tile = 1;
                        }
                    }
                    if (check(diff == WANT_DIFF[p],
                              "w1a: live A400 diff 0/9/4/2")) return 1;
                    if (check(!bad_tile,
                              "w1a: live A400 diffs only animated tiles"))
                        return 1;
                }
            }
        }
    }
    f = open_repo_file("original/icn/MAP.ICN");
    if (!f) {
        selftest_skip("w1a MAP.ICN decode", "original/icn/MAP.ICN");
    } else {
        n = fread(filebuf, 1, sizeof filebuf, f);
        fclose(f);
        if (check(n == 12135 && filebuf[0] == 0x65 && filebuf[1] == 0x2F &&
                  filebuf[2] == 1,
                  "w1a: MAP header 12135/12133/fmt1")) return 1;
        if (check(render_icn_load(filebuf, n, nib) == 1 &&
                  s_fnv(nib, ASSET_FULL) == 0x8c561185u,
                  "w1a: MAP 22F8 decode fnv")) return 1;
    }
    f = open_repo_file("original/icn/STARLEAG.ICN");
    if (!f) {
        selftest_skip("w1a STARLEAG.ICN decode", "original/icn/STARLEAG.ICN");
    } else {
        n = fread(filebuf, 1, sizeof filebuf, f);
        fclose(f);
        if (check(n == 27227 && filebuf[0] == 0x59 && filebuf[1] == 0x6A &&
                  filebuf[2] == 1,
                  "w1a: STARLEAG header 27227/27225/fmt1")) return 1;
        if (check(render_icn_load(filebuf, n, nib) == 1 &&
                  s_fnv(nib, ASSET_FULL) == 0xb83e5cdcu,
                  "w1a: STARLEAG 22F8 decode fnv")) return 1;
    }
    return 0;
}

/* --- M2.1/M2.2 world paint: block-grid derivation + full frame (HARNESS) ---
 * Original: 207F:104E/0BFB/0D07/0D79/0DF8 (block grids), 207F:1886/11BB
 * (shadow), 0800:2DA8 (ramp), 207F:1314 -> 18EF -> 1F3D:06C3/245C/24D7
 * (paint).  See docs/engine/viewport.md.  The 104E list-region check uses
 * the tracked runtime fixture (real artifact); the frame hash is a HARNESS
 * regression pin because no coherent fresh MAP1 capture exists yet (W3a
 * capture-first stays OPEN). */

#define WORLD_LIVE_DIR "/mnt/data/opencode/viewport-live"
#define WORLD_V2_FIXTURE "fixtures/runtime/ai_round_game5_v2.json"
#define WORLD_SEG_EXE_BASE 0x1FAC0u

/* Minimal JSON hex-field reader for the tracked v2 fixture (HARNESS). */
static int world_fixture_hex_field(FILE *f, const char *field,
                                   u8 *out, size_t cap, size_t *out_len)
{
    static char buf[70000];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    const char *p, *e;
    size_t k = 0;
    int hi = -1;
    buf[n] = '\0';
    p = strstr(buf, field);
    if (!p) return 0;
    p = strchr(p, ':');
    if (!p) return 0;
    p = strchr(p, '"');
    if (!p) return 0;
    p++;
    e = strchr(p, '"');
    if (!e) return 0;
    while (p < e) {
        int v;
        char ch = *p++;
        if (ch >= '0' && ch <= '9') v = ch - '0';
        else if (ch >= 'a' && ch <= 'f') v = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'F') v = ch - 'A' + 10;
        else return 0;
        if (hi < 0) {
            hi = v;
        } else {
            if (k >= cap) return 0;
            out[k++] = (u8)((hi << 4) | v);
            hi = -1;
        }
    }
    if (hi >= 0) return 0;
    *out_len = k;
    return 1;
}

static int selftest_world_paint(void)
{
    static u8 seg[MAP_WINDOW_SEG_BYTES];
    static u8 seg2[MAP_WINDOW_SEG_BYTES];
    static u8 v2seg[0x3000];
    static u8 v2props[0x800];
    static u8 a400[4][RENDER_PLANE_BYTES];
    static u8 ac00[4][RENDER_PLANE_BYTES];
    static u8 a000[4][RENDER_PLANE_BYTES];
    static u8 live[4][0x10000];
    static u8 exe[0x40000];
    static u8 dither[256];
    static u8 strip[21600];
    static u8 region[216 * 200];
    static u8 fb[SCREEN_N];
    u8 corners[16];
    size_t i, exe_len;
    int r, c, p, k, ok;
    u32 h1, h2;
    FILE *f;

    /* --- (A) 104E corner window: 4x4, row stride 0x10, bx = w-0x11 --- */
    memset(seg, 0, sizeof seg);
    for (i = 0; i < MAP_WINDOW_TILE_TYPES_BYTES; i++)
        seg[MAP_WINDOW_TILE_TYPES + i] = (u8)i;
    map_window_104e_corners(seg, sizeof seg, 0x21, corners);
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++)
            if (check(corners[r * 4 + c] == (u8)(0x10 + r * 0x10 + c),
                      "wp: 104E corner window stride 0x10")) return 1;
    map_window_104e_corners(seg, sizeof seg, 0x11, corners);
    if (check(corners[0] == seg[MAP_WINDOW_TILE_TYPES] &&
              corners[5] == seg[MAP_WINDOW_TILE_TYPES + 0x11],
              "wp: 104E corner base w-0x11")) return 1;
    map_window_104e_corners(seg, 0x10, 0x21, corners);
    if (check(corners[0] == 0,
              "wp: 104E corner short-segment guard")) return 1;

    /* --- (B) 0BFB: clear/restore, nibble mask, bounded scratch ---------- */
    memset(seg, 0, sizeof seg);
    seg[MAP_WINDOW_CORNER_OFF + 0] = 0x10;
    seg[MAP_WINDOW_CORNER_OFF + 8] = 0x20;
    seg[MAP_WINDOW_CORNER_OFF + 0x48] = 0x30;
    seg[MAP_WINDOW_CORNER_OFF + 0x50] = 0x40;
    for (i = 0; i < 256; i++)
        seg[MAP_WINDOW_DITHER_OFF + i] = (u8)(i * 7 + 1);
    memcpy(seg2, seg, sizeof seg);
    map_window_0bfb(seg, sizeof seg, MAP_WINDOW_CELLS_OFF);
    if (check(seg[MAP_WINDOW_CORNER_OFF + 0] == 0x10 &&
              seg[MAP_WINDOW_CORNER_OFF + 8] == 0x20 &&
              seg[MAP_WINDOW_CORNER_OFF + 0x48] == 0x30 &&
              seg[MAP_WINDOW_CORNER_OFF + 0x50] == 0x40,
              "wp: 0BFB corners restored")) return 1;
    ok = 1;
    for (i = 0; i < 0x48; i++)
        if ((seg[MAP_WINDOW_CELLS_OFF + i] & 0x0F) != 0) ok = 0;
    if (check(ok, "wp: 0BFB stores high nibbles only")) return 1;
    if (check(seg[MAP_WINDOW_DITHER_IDX] != 0,
              "wp: 0BFB consumes dither offsets")) return 1;
    ok = 1;
    for (i = 0; i < MAP_WINDOW_DITHER_BYTES; i++)
        if (seg[MAP_WINDOW_DITHER_OFF + i] != seg2[MAP_WINDOW_DITHER_OFF + i])
            ok = 0;
    if (check(ok, "wp: 0BFB leaves the dither table")) return 1;
    /* The subdivision list converges back to its base (root pair dist 1);
     * the bounded walk never reaches the static tables. */
    if (check((u8)(seg[0x27A] - seg[0x279]) == 1,
              "wp: 0BFB root pair converged")) return 1;

    /* --- (C) 104E: 9 cells keep corner high nibbles, B0B/dither intact --
     * B0B[r*0x10+c] = 9r + c + 0x3C makes every 4x4 window satisfy the edge
     * limits (top/bottom distance 1, left/right 9), so the edge walks pop
     * immediately and the staging corners survive the interior walk. */
    memset(seg, 0, sizeof seg);
    for (r = 0; r < 0x30; r++)
        for (c = 0; c < 0x10; c++)
            seg[MAP_WINDOW_TILE_TYPES + r * 0x10 + c] = (u8)(9 * r + c + 0x3C);
    for (i = 0; i < 256; i++)
        seg[MAP_WINDOW_DITHER_OFF + i] = (u8)(255 - i);
    memcpy(seg2, seg, sizeof seg);
    map_window_104e(seg, sizeof seg, 0x31);
    ok = 1;
    for (k = 0; k < 9; k++) {
        u16 cell = (u16)(MAP_WINDOW_CELLS_OFF + 0x40 * k);
        for (i = 0; i < 0x40; i++)
            if (seg[cell + i] == 0xEE) ok = 0;   /* never a sentinel write */
    }
    if (check(ok, "wp: 104E cell writes in range")) return 1;
    if (check(memcmp(seg + MAP_WINDOW_TILE_TYPES, seg2 + MAP_WINDOW_TILE_TYPES,
                     MAP_WINDOW_TILE_TYPES_BYTES) == 0,
              "wp: 104E leaves B0B")) return 1;
    if (check(memcmp(seg + MAP_WINDOW_DITHER_OFF, seg2 + MAP_WINDOW_DITHER_OFF,
                     MAP_WINDOW_DITHER_BYTES) == 0,
              "wp: 104E leaves the dither table")) return 1;

    /* --- (D) 0800:2DA8 ramp: 0x90++ row-major, 8-wide, into 0x664 ---- */
    memset(seg, 0, sizeof seg);
    if (check(map_window_block_ramp(seg, sizeof seg, MAP_WINDOW_GRID2_OFF,
                                   8, 8) == 0xD0,
              "wp: ramp returns 0xD0")) return 1;
    ok = 1;
    for (i = 0; i < 64; i++)
        if (seg[MAP_WINDOW_GRID2_OFF + i] != (u8)(0x90 + i)) ok = 0;
    if (check(ok, "wp: ramp 0x90..0xCF at 0x664")) return 1;
    memset(seg, 0, sizeof seg);
    (void)map_window_block_ramp(seg, sizeof seg, 0x700, 2, 3);
    if (check(seg[0x700] == 0x90 && seg[0x702] == 0x92 &&
              seg[0x708] == 0x93 && seg[0x70A] == 0x95 &&
              seg[0x70B] == 0x00,
              "wp: ramp row stride 8")) return 1;

    /* --- (E) 11BB shadow transform: hand cases ------------------------- */
    memset(seg, 0x10, sizeof seg);
    map_window_1886(seg, sizeof seg);
    if (check(seg[MAP_WINDOW_SHADOW_OFF + 0] == 0x0F &&
              seg[MAP_WINDOW_SHADOW_OFF + 9] == 0x0F &&
              seg[MAP_WINDOW_SHADOW_OFF + 0x3F] == 0x0F,
              "wp: 11BB all-equal = N/E/S/W")) return 1;
    memset(seg, 0x10, sizeof seg);
    seg[MAP_WINDOW_CELLS_OFF + 0] = 0x11;   /* NW corner differs */
    map_window_1886(seg, sizeof seg);
    if (check(seg[MAP_WINDOW_SHADOW_OFF + 0] == 0x00 &&
              seg[MAP_WINDOW_SHADOW_OFF + 1] == 0x07 &&
              seg[MAP_WINDOW_SHADOW_OFF + 8] == 0x0E &&
              seg[MAP_WINDOW_SHADOW_OFF + 9] == 0x0F,
              "wp: 11BB neighbour equality bits")) return 1;
    memset(seg, 0x10, sizeof seg);
    seg[MAP_WINDOW_CELLS_OFF + 0] = 0x90;   /* solid marker */
    map_window_1886(seg, sizeof seg);
    if (check(seg[MAP_WINDOW_SHADOW_OFF + 0] == 0x10,
              "wp: 11BB value >= 0x80 -> value-0x80")) return 1;
    memset(seg, 0x10, sizeof seg);
    seg[MAP_WINDOW_CELLS_OFF + 0] = 0x80;
    map_window_1886(seg, sizeof seg);
    if (check(seg[MAP_WINDOW_SHADOW_OFF + 0] == 0x00,
              "wp: 11BB 0x80 -> 0")) return 1;

    /* --- (F) render round trip: compose -> commit -> chunky ------------ */
    memset(a400, 0, sizeof a400);
    for (i = 0; i < 32; i++) {
        a400[0][0x0F * 32 + i] = 0xFF;
        a400[1][0x0F * 32 + i] = 0xFF;
    }
    memset(seg, 0, sizeof seg);
    memset(&seg[MAP_WINDOW_PROP_OFF], 0x0F, RENDER_PROP_WINDOW);
    render_world_compose(ac00, a400, seg + MAP_WINDOW_PROP_OFF, 0, 0);
    memset(a000, 0, sizeof a000);
    render_world_commit(a000, ac00);
    render_planar_to_chunky(fb, a000);
    if (check(fb[(size_t)0 * SCREEN_W + RENDER_MAP_X * 8] == 3 &&
              fb[(size_t)0 * SCREEN_W + RENDER_MAP_X * 8 + 1] == 3 &&
              fb[(size_t)0 * SCREEN_W + RENDER_MAP_X * 8 - 1] == 0,
              "wp: compose/commit/chunky round trip")) return 1;

    /* --- (G) Data: MAP1 + EXE + tracked v2 fixture --------------------- */
    f = open_repo_file("original/mtp/MAP1.MTP");
    if (!f) {
        selftest_skip("wp MAP1 block-grid derivation", "original/mtp/MAP1.MTP");
        return 0;
    }
    fclose(f);
    f = open_repo_file("original/exe/UNBTECH.exe");
    if (!f) {
        selftest_skip("wp MAP1 block-grid derivation", "original/exe/UNBTECH.exe");
        return 0;
    }
    exe_len = fread(exe, 1, sizeof exe, f);
    fclose(f);
    if (check(exe_len == 260528u &&
              exe_len >= (size_t)WORLD_SEG_EXE_BASE + MAP_WINDOW_SEG_BYTES,
              "wp: EXE size")) return 1;

    /* Fresh new-game dither: 0800:50C8 = 256 raw draws from seed 04 03 02. */
    {
        GameState gs;
        memset(&gs, 0, sizeof gs);
        gs.rng_s0 = 0x04; gs.rng_s1 = 0x03; gs.rng_s2 = 0x02;
        for (i = 0; i < 256; i++)
            dither[i] = (u8)rng_draw_from(&gs);
    }
    if (check(s_fnv(dither, 256) == 0xC4701A84u,
              "wp: new-game dither fnv C4701A84")) return 1;
    {
        static const u8 FIRST16[16] = {
            0x04, 0x8D, 0x58, 0x90, 0xB0, 0x28, 0xF5, 0xB8,
            0xD9, 0xE7, 0x65, 0x9F, 0x15, 0x3E, 0xF7, 0xAB
        };
        if (check(memcmp(dither, FIRST16, 16) == 0,
                  "wp: dither first16")) return 1;
    }

    /* Assemble the 1DE9 segment like the world load: static EXE image,
     * raw MTP tiles at 0x101D, dither, ramp, shadow. */
    memcpy(seg, exe + WORLD_SEG_EXE_BASE, MAP_WINDOW_SEG_BYTES);
    {
        WorldMap wm;
        if (!world_map_load("original/mtp/MAP1.MTP", &wm)) {
            selftest_skip("wp MAP1 block-grid derivation", "original/mtp/MAP1.MTP");
            return 0;
        }
        if (check(wm.width == 64 && wm.height == 64 && wm.tile_count == 4096 &&
                  wm.raw_tiles != NULL,
                  "wp: MAP1 dims + raw tiles retained")) return 1;
        memcpy(seg + 0x101D, wm.raw_tiles, 0x1000);
        world_map_free(&wm);
    }
    map_window_stage_dither(seg, sizeof seg, dither);
    (void)map_window_block_ramp(seg, sizeof seg, MAP_WINDOW_GRID2_OFF, 8, 8);
    map_window_1886(seg, sizeof seg);
    if (check(seg[MAP_WINDOW_GRID2_OFF] == 0x90 &&
              seg[MAP_WINDOW_GRID2_OFF + 63] == 0xCF,
              "wp: MAP1 ramp 0x90..0xCF")) return 1;
    if (check((seg[MAP_WINDOW_GRID1_OFF] & 0x80) == 0,
              "wp: shadow has no high bit")) return 1;

    /* 1314 reproduces the captured 24x24 property window (real artifact;
     * cursor from the v2 fixture: A44B/A44D = 0x0215/0xC033). */
    f = open_repo_file(WORLD_V2_FIXTURE);
    if (!f) {
        selftest_skip("wp v2 property window", WORLD_V2_FIXTURE);
    } else {
        size_t sn = 0, pn = 0;
        int got = world_fixture_hex_field(f, "\"segment_hex\"", v2seg,
                                          sizeof v2seg, &sn);
        rewind(f);
        got = got && world_fixture_hex_field(f, "\"props_hex\"", v2props,
                                            sizeof v2props, &pn);
        fclose(f);
        if (check(got && sn == 0x3000 && pn == 0x800,
                  "wp: v2 fixture fields")) return 1;
        memcpy(seg2, v2seg, 0x3000);
        memcpy(seg2 + 0x3000, exe + WORLD_SEG_EXE_BASE + 0x3000, 0xD000);
        map_window_rebuild_1314(seg2, MAP_WINDOW_SEG_BYTES, 0x0215, 0xC033);
        if (check(memcmp(seg2 + MAP_WINDOW_PROP_OFF, v2props,
                         MAP_WINDOW_PROP_BYTES) == 0,
                  "wp: v2 1314 prop window 576/576")) return 1;
        /* 104E LIFO list region matches the captured one byte-exactly and
         * the walk leaves B0B intact. */
        memcpy(seg2, v2seg, 0x3000);
        memcpy(seg2 + 0x3000, exe + WORLD_SEG_EXE_BASE + 0x3000, 0xD000);
        map_window_104e(seg2, MAP_WINDOW_SEG_BYTES,
                        (u16)((0x0215 | 0xC033) >> 8));
        if (check(memcmp(seg2 + 0x279, v2seg + 0x279, 0x50) == 0,
                  "wp: v2 104E subdivision list")) return 1;
        if (check(memcmp(seg2 + MAP_WINDOW_TILE_TYPES,
                         v2seg + MAP_WINDOW_TILE_TYPES,
                         MAP_WINDOW_TILE_TYPES_BYTES) == 0,
                  "wp: v2 104E leaves B0B")) return 1;
    }

    /* Deterministic fresh MAP1 frame through the real new-game path
     * (HARNESS pin; a coherent fresh capture is W3a/OPEN). */
    memset(&g, 0, sizeof g);
    g.w014A = 1;
    g.w4FBA = 2;
    if (check(loop_new_game(), "wp: new game on MAP1")) return 1;
    if (check(g.cursor_x == 0xC45 && g.cursor_y == 0xC019,
              "wp: new-game cursor C45/C019")) return 1;
    if (check(loop_world_paint(), "wp: paint")) return 1;
    h1 = s_fnv(g_fb, SCREEN_N);
    /* HARNESS regression pin (fresh MAP1, seed-04-03-02 dither, cursor
     * C45/C019).  A capture-first W3a differential is still OPEN. */
    if (check(h1 == 0x85A1485Eu, "wp: fresh MAP1 frame pinned fnv"))
        return 1;
    if (check(loop_world_paint(), "wp: paint twice")) return 1;
    h2 = s_fnv(g_fb, SCREEN_N);
    if (check(h1 == h2, "wp: paint deterministic")) return 1;
    {
        unsigned nonzero = 0, map_nonzero = 0;
        int colours[16] = { 0 };
        int distinct = 0;
        for (i = 0; i < SCREEN_N; i++) {
            colours[g_fb[i] & 0x0F]++;
            if (g_fb[i] != 0) nonzero++;
            if ((i % SCREEN_W) >= 104 && g_fb[i] != 0) map_nonzero++;
        }
        for (k = 0; k < 16; k++)
            if (colours[k]) distinct++;
        if (check(nonzero > 1000 && map_nonzero > 1000,
                  "wp: frame nontrivial")) return 1;
        if (check(distinct > 1, "wp: frame has multiple colours")) return 1;
    }
    /* Cursor change repaints differently; returning restores the frame. */
    g.cursor_x = 0x0215;
    g.cursor_y = 0xC033;
    if (check(loop_world_paint(), "wp: paint moved cursor")) return 1;
    if (check(s_fnv(g_fb, SCREEN_N) != h1, "wp: cursor changes paint")) return 1;
    g.cursor_x = 0xC45;
    g.cursor_y = 0xC019;
    if (check(loop_world_paint(), "wp: paint back")) return 1;
    if (check(s_fnv(g_fb, SCREEN_N) == h1, "wp: paint back is identical")) return 1;
    /* w014A gate: phase_render with the gate off must not repaint. */
    g.w014A = 0;
    render_clear(0x07);
    phase_render();
    if (check(g_fb[0] == 0x07 && g_fb[SCREEN_N - 1] == 0x07,
              "wp: phase_render gated off")) return 1;
    g.w014A = 1;
    loop_world_unload();
    fprintf(stderr, "selftest: world paint fresh MAP1 frame fnv %08X\n",
            (unsigned)h1);

    /* --- (H) Live 11:55 VRAM plane set (coherent; loud skip) ----------- */
    {
        int have = 1;
        for (p = 0; p < 4; p++) {
            char path[128];
            snprintf(path, sizeof path, WORLD_LIVE_DIR "/map_plane%d.bin", p);
            f = fopen(path, "rb");
            if (!f) { have = 0; break; }
            if (fread(live[p], 1, 0x10000, f) != 0x10000) have = 0;
            fclose(f);
            if (!have) break;
        }
        if (!have) {
            selftest_skip("wp live 11:55 planes", WORLD_LIVE_DIR "/map_plane*.bin");
        } else {
            static u8 cat[4 * 0x2000];
            static u8 icn[0x10000];
            size_t il, q;
            int y, x, diffs;
            for (p = 0; p < 4; p++)
                memcpy(cat + (size_t)p * 0x2000, live[p] + 0x4000, 0x2000);
            if (check(r2_fnv(cat, sizeof cat) == 0x65552D71u,
                      "wp: live A400 hash 65552D71")) return 1;
            for (p = 0; p < 4; p++)
                memcpy(a000[p], live[p], RENDER_PLANE_BYTES);
            render_planar_to_chunky(fb, a000);
            if (check(s_fnv(fb, SCREEN_N) == 0xFA1BAA06u,
                      "wp: live chunky A000 hash FA1BAA06")) return 1;
            q = 0;
            for (y = 0; y < 200; y++)
                for (x = 104; x < 320; x++)
                    region[q++] = fb[(size_t)y * SCREEN_W + x];
            if (check(s_fnv(region, q) == 0x3622A872u,
                      "wp: live map region hash 3622A872")) return 1;
            q = 0;
            for (y = 0; y < 200; y++)
                for (x = 0; x < 104; x++)
                    region[q++] = fb[(size_t)y * SCREEN_W + x];
            if (check(s_fnv(region, q) == 0xA50BCF3Du,
                      "wp: live left panel hash A50BCF3D")) return 1;
            {
                static const u32 PLANE_FNV[4] = {
                    0xF9E43459u, 0x3958C23Au, 0xB224948Fu, 0x81DDC098u
                };
                for (p = 0; p < 4; p++)
                    if (check(r2_fnv(live[p], 0x10000) == PLANE_FNV[p],
                              "wp: live 64K plane fnv")) return 1;
            }
            /* AC00 page = A0000+0xC000 in the per-plane dump. */
            q = 0;
            for (y = 0; y < 200; y++)
                for (p = 0; p < 4; p++)
                    for (k = 13; k < 40; k++)
                        strip[q++] = live[p][0xC000 + y * 40 + k];
            if (check(s_fnv(strip, q) == 0x97F0EE3Eu,
                      "wp: live AC strip hash 97F0EE3E")) return 1;
            ok = 1;
            for (y = 0; y < 200 && ok; y++)
                for (p = 0; p < 4; p++)
                    for (k = 13; k < 40; k++)
                        if (live[p][0xC000 + y * 40 + k] !=
                            live[p][y * 40 + k])
                            ok = 0;
            if (check(ok, "wp: 24D7 commit identity AC==A000 strip")) return 1;
            f = open_repo_file("original/icn/BTTLTECH.ICN");
            if (!f) {
                selftest_skip("wp live A400 compare", "original/icn/BTTLTECH.ICN");
            } else {
                il = fread(icn, 1, sizeof icn, f);
                fclose(f);
                memset(a400, 0, sizeof a400);
                if (check(render_a400_from_icn(icn, il, a400),
                          "wp: BTTLTECH A400")) return 1;
                diffs = 0;
                for (p = 0; p < 4; p++)
                    for (i = 0; i < 0x1F40; i++)
                        if (a400[p][i] != live[p][0x4000 + i])
                            diffs++;
                /* 0/9/4/2 plane diffs = 15 bytes, animated tiles only. */
                if (check(diffs == 15,
                          "wp: live A400 diff 15 animated bytes")) return 1;
            }
        }
    }
    return 0;
}


/* --- L-AI-3b1 death prompt + 0800:4DC7 restart (HARNESS) ---
 * The blocking text/key UI of 0800:0467..051B is a callback; the gate
 * ([014A]==0 || [01A8]!=0, [01A8] = BldState.menu_sel[0x11]), the
 * Jason/Rex choice (C614[0]==FF), Yes -> 4DC7, No -> [0152]=1 and the
 * [0152] loop exit are exact. The 4DC7 vector is checked field by field;
 * its 8 raw RNG draws are derived from the shared roller (never fitted):
 * the same seed is rolled 8 times on the side with the ASM-verified index
 * map i+k (i=0..3, k in {0,0xC}) and compared with the restart result. */
static int s_death_calls;
static int s_death_yes;
static int s_death_wipe;
static const char *s_death_name;

static int death_cb(int party_wipe, const char *name, void *user)
{
    (void)user;
    s_death_calls++;
    s_death_wipe = party_wipe;
    s_death_name = name;
    return s_death_yes;
}

#define RESTART_SEED0 0x04u
#define RESTART_SEED1 0x03u
#define RESTART_SEED2 0x02u
#define RESTART_SENTINEL 0x5Au

/* Fill every modelled field with a distinctive value so the restart's exact
 * writes (and the fields it must NOT touch) are observable. */
static void restart_sentinel(GameState *gs, BldState *bs)
{
    int i;
    memset(gs, 0, sizeof *gs);
    memset(bs, 0, sizeof *bs);
    gs->w014A = 1;
    gs->w0152 = 0x1234;
    gs->credits = 0xDEADBEEFu;
    gs->holdings[0] = 0x11111111u;
    gs->holdings[1] = 0x22222222u;
    gs->holdings[2] = 0x33333333u;
    gs->allow_thr_lo = 0xA5;
    gs->allow_thr_hi = 0xA6;
    gs->cursor_x = 0x1111;
    gs->cursor_y = 0x2222;
    gs->b4621 = 0xA5;
    gs->cooldown_a = 0xA5;
    gs->rng_s0 = RESTART_SEED0;
    gs->rng_s1 = RESTART_SEED1;
    gs->rng_s2 = RESTART_SEED2;
    for (i = 0; i < (int)(BLD_UNIT_CAP * BLD_UNIT_STRIDE); i++)
        bs->units[i] = RESTART_SENTINEL;
    memset(bs->state, RESTART_SENTINEL, sizeof bs->state);
    memset(bs->room.story, RESTART_SENTINEL, sizeof bs->room.story);
    for (i = 0; i < (int)BLD_ACTIVE_STORY; i++)
        bs->room.stored[i] = RESTART_SENTINEL;
    memset(bs->d457, RESTART_SENTINEL, sizeof bs->d457);
    memset(bs->d497, RESTART_SENTINEL, sizeof bs->d497);
    memset(bs->d4d7, RESTART_SENTINEL, sizeof bs->d4d7);
    memset(bs->d517, RESTART_SENTINEL, sizeof bs->d517);
    memset(bs->d55e, RESTART_SENTINEL, sizeof bs->d55e);
    memset(bs->cache_45de, RESTART_SENTINEL, sizeof bs->cache_45de);
    for (i = 0; i < 6; i++)
        bs->d138[i] = (u8)(0x80 + i);
    for (i = 0; i < (int)BLD_RESTART_SLOTS; i++) {
        bs->pos_396c[i] = RESTART_SENTINEL;
        bs->pos_3978[i] = RESTART_SENTINEL;
        bs->pos_409a[i] = RESTART_SENTINEL;
        bs->pos_40a6[i] = RESTART_SENTINEL;
    }
    bs->menu_sel[0x10] = 0x7777;
    bs->menu_sel[0x11] = 0x7777;   /* [01A8] */
    bs->training_complete = 1;
    bs->milestone = 1;
    bs->d557 = 0x77;
    bs->unit_id_counter = 0x77;
    bs->w014a = 0;
    bs->credits = 0xDEADBEEFu;
    bs->cursor_x = 0x1111;
    bs->cursor_y = 0x2222;
    bs->ui_53d0_64 = 0x77;
    bs->ui_53d0_fc = 0x77;
    bs->ui_53b0_398e = 0x77;
    bs->ui_53ec_374a = 0x7777;
    bs->pos_rec[0].x = 0x1234;
}

static int restart_check_vector(const GameState *gs, const BldState *bs,
                                const u8 exp_d55e[BLD_D55E_CAP],
                                const u8 exp_rng[3])
{
    int i, bad = 0;
    bad |= check(gs->credits == 0x14, "restart: credits = 0x14");
    bad |= check(gs->holdings[0] == 0 && gs->holdings[1] == 0 &&
                 gs->holdings[2] == 0, "restart: holdings cleared");
    bad |= check(gs->allow_thr_lo == 0x32 && gs->allow_thr_hi == 0,
                 "restart: D33F/D340");
    bad |= check(gs->cursor_x == 0xC45 && gs->cursor_y == 0xC019,
                 "restart: cursor A44B/A44D");
    bad |= check(gs->b4621 == 0, "restart: [0x4621]");
    bad |= check(gs->w014A == 1, "restart: [014A] = 1");
    bad |= check(gs->w0152 == 0x1234, "restart: [0152] untouched");
    bad |= check(gs->cooldown_a == 0xA5, "restart: unrelated GameState kept");
    bad |= check(gs->rng_s0 == exp_rng[0] && gs->rng_s1 == exp_rng[1] &&
                 gs->rng_s2 == exp_rng[2], "restart: exactly 8 RNG draws");
    for (i = 0; i < (int)BLD_ACTIVE_STORY; i++)
        bad |= check(bs->room.stored[i] == 0xFF, "restart: D452..D455 = FF");
    for (i = 0; i < (int)BLD_STORY_CAP; i++) {
        bad |= check(bs->room.story[i][0] == 0xFF,
                     "restart: story slots 0..7 byte0 = FF");
        bad |= check(bs->room.story[i][1] == RESTART_SENTINEL,
                     "restart: story tail untouched");
    }
    for (i = 1; i < (int)BLD_ACTIVE_UNITS; i++)
        bad |= check(bs->units[(size_t)i * BLD_UNIT_STRIDE] == 0xFF,
                     "restart: unit records 1..7 byte0 = FF");
    bad |= check(bs->units[(size_t)BLD_ACTIVE_UNITS * BLD_UNIT_STRIDE] ==
                 RESTART_SENTINEL, "restart: unit record 8 untouched");
    bad |= check(bs->units[0x00] == 0, "restart: C614[0] = 0");
    bad |= check(bs->units[0x01] == 8, "restart: C615 = 8");
    bad |= check(bs->units[0x02] == 9, "restart: C616 = 9");
    bad |= check(bs->units[0x03] == 7, "restart: C617 = 7");
    for (i = 4; i < 10; i++)
        bad |= check(bs->units[i] == 0, "restart: C618[0..5] = 0");
    bad |= check(bs->units[0x0A] == RESTART_SENTINEL,
                 "restart: C61E not in vector");
    bad |= check(bs->units[0x0B] == 0, "restart: C61F = 0");
    bad |= check(bs->units[0x0C] == 8, "restart: C620[0] = 8");
    bad |= check(bs->units[0x0D] == RESTART_SENTINEL,
                 "restart: C621 not in vector");
    bad |= check(bs->units[0x0E] == 0, "restart: C622 = 0");
    bad |= check(bs->units[0x0F] == 0x50, "restart: C623 = 0x50");
    bad |= check(bs->units[0x10] == 0, "restart: C624 = 0");
    for (i = 0; i < 0x64; i++)
        bad |= check(bs->state[i] == 0, "restart: D30C..D36F = 0");
    bad |= check(bs->state[0x64] == RESTART_SENTINEL,
                 "restart: D370.. state tail untouched");
    for (i = 0; i < (int)sizeof bs->cache_45de; i++)
        bad |= check(bs->cache_45de[i] == 0, "restart: 45DE[0..0x20] = 0");
    for (i = 0; i < 6; i++)
        bad |= check(bs->d138[i] == (u8)((0x80 + i) | 0x1F),
                     "restart: D138 + i*0x10 |= 0x1F");
    bad |= check(memcmp(bs->d55e, exp_d55e, BLD_D55E_CAP) == 0,
                 "restart: D55E (D562, [10..17]=FE, 8 draws)");
    for (i = 0; i < (int)BLD_MARK_N; i++)
        bad |= check(bs->d497[i] == 0 && bs->d4d7[i] == 0 &&
                     bs->d517[i] == 0, "restart: marker arrays cleared");
    bad |= check(bs->d457[0] == RESTART_SENTINEL,
                 "restart: D457 untouched");
    bad |= check(bs->d557 == 0, "restart: D557 = 0");
    bad |= check(bs->training_complete == 0 && bs->milestone == 0,
                 "restart: D450/D451 = 0");
    for (i = 0; i < 4; i++) {
        bad |= check(bs->pos_40a6[i] == 0 && bs->pos_409a[i] == 0,
                     "restart: 40A6/409A slots 0..3 = 0");
        bad |= check(bs->pos_3978[i] == 0xFF && bs->pos_396c[i] == 0xFF,
                     "restart: 3978/396C slots 0..3 = FF");
    }
    for (i = 4; i < (int)BLD_RESTART_SLOTS; i++) {
        bad |= check(bs->pos_40a6[i] == 0x10 && bs->pos_409a[i] == 0x10,
                     "restart: 40A6/409A slots 4..11 = 0x10");
        bad |= check(bs->pos_3978[i] == 0xFF && bs->pos_396c[i] == 0xFF,
                     "restart: 3978/396C slots 4..11 = FF");
    }
    bad |= check(bs->ui_53d0_64 == 0 && bs->ui_53d0_fc == 1,
                 "restart: [53D0]:64=0 :FC=1");
    bad |= check(bs->ui_53b0_398e == 0 && bs->ui_53ec_374a == 0,
                 "restart: [53B0]:398E / [53EC]:374A = 0");
    bad |= check(bs->menu_sel[0x11] == 0, "restart: [01A8] = 0");
    bad |= check(bs->menu_sel[0x10] == 0x7777,
                 "restart: menu_sel[0x10] untouched");
    bad |= check(bs->w014a == 1, "restart: BldState.w014a = 1");
    bad |= check(bs->cursor_x == 0xC45 && bs->cursor_y == 0xC019,
                 "restart: BldState cursor mirrors");
    bad |= check(bs->unit_id_counter == 1, "restart: D456 = 1");
    bad |= check(bs->credits == 0x14, "restart: BldState.credits mirror");
    bad |= check(bs->pos_rec[0].x == 0x1234, "restart: pos_rec untouched");
    return bad;
}

static int selftest_loop_restart(void)
{
    static GameState ga, gb;
    static BldState ba, bb;
    static u8 exp_d55e[BLD_D55E_CAP];
    u8 exp_rng[3];
    GameState roll;
    u8 g_rng_before[3];
    int i, k;

    /* --- Gate truth table (0800:0496) --- */
    memset(&ga, 0, sizeof ga);
    memset(&ba, 0, sizeof ba);
    s_death_calls = 0;
    s_death_yes = 0;
    ga.w014A = 1;
    if (check(loop_death_prompt(&ga, &ba, death_cb, NULL) == LOOP_DEATH_SKIP,
              "death: [014A]!=0 && [01A8]==0 skips")) return 1;
    if (check(s_death_calls == 0, "death: closed gate never prompts"))
        return 1;
    /* [01A8]!=0 opens the gate even with [014A]!=0 (no death text). */
    ba.menu_sel[0x11] = 7;
    if (check(loop_death_prompt(&ga, &ba, death_cb, NULL) == LOOP_DEATH_EXIT,
              "death: [01A8]!=0 opens gate; No exits")) return 1;
    if (check(s_death_calls == 1 && s_death_wipe == 0 && s_death_name == NULL,
              "death: no death text when [014A]!=0")) return 1;
    if (check(ga.w0152 == 1, "death: No sets [0152] = 1")) return 1;
    if (check(ba.menu_sel[0x11] == 7, "death: No does not restart"))
        return 1;
    /* [014A]==0 opens the gate and shows the death text. */
    ga.w0152 = 0;
    ba.menu_sel[0x11] = 0;
    ga.w014A = 0;
    ba.units[0] = 0xFF;
    if (check(loop_death_prompt(&ga, &ba, death_cb, NULL) == LOOP_DEATH_EXIT,
              "death: [014A]==0 opens gate")) return 1;
    if (check(s_death_wipe == 1 && s_death_name != NULL &&
              strcmp(s_death_name, "Jason") == 0,
              "death: empty C614[0] prints Jason")) return 1;
    /* Occupied slot -> Rex; Yes restarts and leaves [0152] untouched. */
    ba.units[0] = 0x12;
    ga.w0152 = 0;
    s_death_yes = 1;
    if (check(loop_death_prompt(&ga, &ba, death_cb, NULL) ==
              LOOP_DEATH_CONTINUE, "death: Yes continues")) return 1;
    if (check(s_death_name != NULL && strcmp(s_death_name, "Rex") == 0,
              "death: occupied C614[0] prints Rex")) return 1;
    if (check(ga.w0152 == 0, "death: Yes leaves [0152] untouched")) return 1;
    if (check(ba.units[0] == 0, "death: Yes ran the 4DC7 restart")) return 1;
    if (check(ga.w014A == 1, "death: restart sets [014A] = 1")) return 1;
    /* NULL callback = 1A13(1) entry default Yes. */
    ga.w014A = 0;
    ga.w0152 = 0;
    if (check(loop_death_prompt(&ga, &ba, NULL, NULL) ==
              LOOP_DEATH_CONTINUE, "death: NULL callback defaults to Yes"))
        return 1;

    /* --- Full 4DC7 vector --- */
    restart_sentinel(&ga, &ba);
    /* Expected D55E/RNG from the actual roller with the ASM index map:
     * j = 2*i + (k?1:0) -> D55E[i + (k?12:0)]. */
    roll = ga;
    memset(exp_d55e, RESTART_SENTINEL, sizeof exp_d55e);
    exp_d55e[4] = 0x96;                       /* D562 = D55E+4 */
    for (i = 0x10; i < 0x18; i++)
        exp_d55e[i] = 0xFE;
    for (i = 0; i < 4; i++) {
        for (k = 0; k <= 0xC; k += 0xC) {
            u16 draw = rng_draw_from(&roll);
            if (draw & 1)
                exp_d55e[i + k] = 0x92;
        }
    }
    exp_rng[0] = roll.rng_s0;
    exp_rng[1] = roll.rng_s1;
    exp_rng[2] = roll.rng_s2;
    g_rng_before[0] = g.rng_s0;
    g_rng_before[1] = g.rng_s1;
    g_rng_before[2] = g.rng_s2;
    loop_restart_new_game(&ga, &ba);
    if (restart_check_vector(&ga, &ba, exp_d55e, exp_rng)) return 1;
    if (check(g.rng_s0 == g_rng_before[0] && g.rng_s1 == g_rng_before[1] &&
              g.rng_s2 == g_rng_before[2],
              "restart: explicit GameState, global RNG untouched")) return 1;
    /* The same seed must produce the same writes twice (by-value twin). */
    restart_sentinel(&gb, &bb);
    loop_restart_new_game(&gb, &bb);
    if (check(memcmp(&ga, &gb, sizeof ga) == 0,
              "restart: twin GameState identical")) return 1;
    if (check(memcmp(&ba, &bb, sizeof ba) == 0,
              "restart: twin BldState identical")) return 1;
    return 0;
}

/* --- Slice 1A: exact new-game startup on MAP1 (HARNESS file access) ---
 * Re-verified against reko/segments/UNBTECH_0800.asm: 50C8 dither fill,
 * 4DC7 vector, 2DA8(4,1) stock/ramp tail, 051B unit projection, 48B7(0x0F)
 * entry draw. All file-backed checks SKIP without original/mtp/MAP1.MTP. */
static int selftest_new_game(void)
{
    static const u8 DITHER16[16] = {
        0x04, 0x8D, 0x58, 0x90, 0xB0, 0x28, 0xF5, 0xB8,
        0xD9, 0xE7, 0x65, 0x9F, 0x15, 0x3E, 0xF7, 0xAB
    };
    /* 0800:2DA8 stock loop: one raw draw per slot (audited cold boot). */
    static const u8 STOCK_DRAWS[8] =
        { 0xB6, 0x4D, 0x0B, 0x5E, 0x99, 0x20, 0x48, 0x94 };
    static const u8 AFTER_RESTART[3] = { 0x2A, 0xD1, 0xC0 };
    static const u8 AFTER_MAP[3] = { 0x54, 0xC0, 0xA8 };
    static const u8 RNG_END[3] = { 0xAA, 0x81, 0x50 };
    static GameState ga, gb;
    static BldState ba, bb;
    static LoopWorldRuntime ra, rb;
    static u8 raw_mtp[0x3000];
    const WorldMap *m;
    size_t raw_len = 0;
    u8 g_before[3];
    int i, slot, bad = 0;

    if (!loop_world_load("MAP1")) {
        selftest_skip("new game MAP1 startup", "original/mtp/MAP1.MTP");
        return 0;
    }
    m = loop_world_map();
    if (check(m != NULL, "new game: MAP1 loaded")) return 1;

    /* Explicit state: the global roller must not move. */
    g_before[0] = g.rng_s0;
    g_before[1] = g.rng_s1;
    g_before[2] = g.rng_s2;
    if (check(loop_new_game_state(&ga, &ba, m, &ra), "new game: init"))
        return 1;
    if (check(g.rng_s0 == g_before[0] && g.rng_s1 == g_before[1] &&
              g.rng_s2 == g_before[2],
              "new game: explicit state, global RNG untouched"))
        return 1;

    /* --- 0800:4DC7 startup vector. --- */
    bad |= check(ga.cursor_x == 0xC45 && ga.cursor_y == 0xC019,
                 "new game: cursor A44B/A44D");
    bad |= check(ba.cursor_x == 0xC45 && ba.cursor_y == 0xC019,
                 "new game: BldState cursor mirrors");
    bad |= check(ga.w014A == 1 && ba.w014a == 1, "new game: w014A = 1");
    bad |= check(ga.credits == 20 && ga.holdings[0] == 0 &&
                 ga.holdings[1] == 0 && ga.holdings[2] == 0,
                 "new game: credits 20, holdings 0");
    bad |= check(ga.allow_thr_lo == 0x32 && ga.allow_thr_hi == 0,
                 "new game: allowance threshold 50");
    bad |= check(ba.training_complete == 0 && ba.milestone == 0,
                 "new game: D450/D451 = 0");
    for (i = 0; i < 0x64; i++)
        bad |= check(ba.state[i] == 0, "new game: D30C..D36F = 0");
    for (i = 0; i < 8; i++)
        bad |= check(ba.room.story[i][0] == 0xFF,
                     "new game: story byte0 = FF");
    bad |= check(ba.units[0] == 0 && ba.units[0xC] == 8 &&
                 ba.units[1] == 8 && ba.units[2] == 9 && ba.units[3] == 7 &&
                 ba.units[0xB] == 0 && ba.units[0xE] == 0 &&
                 ba.units[0xF] == 0x50 && ba.units[0x10] == 0,
                 "new game: unit0 C614/C620/C615..C624");
    for (i = 1; i < 8; i++)
        bad |= check(ba.units[(size_t)i * BLD_UNIT_STRIDE] == 0xFF,
                     "new game: records 1..7 byte0 = FF");
    bad |= check(ba.d55e[4] == 0x96 && ba.d55e[0xD] == 0x92 &&
                 ba.d55e[0xF] == 0x92,
                 "new game: D562 + 4DC7 D55E draws");

    /* --- 0800:50C8 dither fill (256 raw draws). --- */
    bad |= check(s_fnv(ra.dither, LOOP_WORLD_DITHER_BYTES) == 0xC4701A84u,
                 "new game: dither FNV c4701a84");
    bad |= check(memcmp(ra.dither, DITHER16, sizeof DITHER16) == 0,
                 "new game: dither first 16 bytes");

    /* --- Roller phase states (273 draws total). --- */
    bad |= check(memcmp(ra.rng_after_restart, AFTER_RESTART, 3) == 0,
                 "new game: 4DC7 end state 2A D1 C0");
    bad |= check(memcmp(ra.rng_after_map, AFTER_MAP, 3) == 0,
                 "new game: 2DA8 end state 54 C0 A8");
    bad |= check(memcmp(ra.rng_end, RNG_END, 3) == 0,
                 "new game: 48B7 entry draw -> AA 81 50");
    bad |= check(ra.rng_draws == 273, "new game: 273 startup draws");

    /* --- MAP1 tables (WorldMap) and the block-grid ramp. --- */
    /* fn0800_2EF0 keeps (raw & 0x7F) >> 1; cross-check the raw MTP byte so a
     * loader offset/decode change cannot pass unnoticed. */
    if (check(world_read_file("original/mtp/MAP1.MTP", raw_mtp,
                              sizeof raw_mtp, &raw_len),
              "new game: MAP1 raw read")) return 1;
    bad |= check(raw_mtp[0x21D + 12 * 64 + 34] == 0x46,
                 "new game: MAP1 raw tile (34,12) = 0x46");
    bad |= check(world_tile_at(m, 34, 12) ==
                 (u8)((raw_mtp[0x21D + 12 * 64 + 34] & 0x7F) >> 1),
                 "new game: MAP1 tile (34,12) = (raw & 0x7F) >> 1");
    bad |= check(m->building_x[1] == 0xC45 && m->building_y[1] == 0xC014,
                 "new game: MAP1 Citadel position");
    bad |= check(m->slot_map[0] == 0 && m->slot_map[7] == 7,
                 "new game: MAP1 slot map identity");
    bad |= check(m->tail8[3] == 5 && m->tail8[5] == 1 && m->tail8[6] == 3,
                 "new game: MAP1 tail8");
    for (i = 0; i < LOOP_WORLD_BLOCK_GRID; i++)
        bad |= check(ra.block_grid[i] == (u8)(0x90 + i),
                     "new game: 1DE9:664 ramp 0x90..0xCF");
    bad |= check(ra.block_grid_base == 0x664 && ra.block_grid_len == 64,
                 "new game: block grid base/len");

    /* --- 0800:2DA8 stock rows: independent reference walk. --- */
    for (i = 0; i < 8; i++) {
        u8 dir = (u8)(STOCK_DRAWS[i] & 7u);
        u8 tail = m->tail8[dir];
        bad |= check(ba.pos_rec[i].b9 == 1,
                     "new game: stock D399 = 1");
        bad |= check(ba.pos_rec[i].b8 == (u8)((dir << 4) | tail),
                     "new game: stock D398 = (dir<<4)|tail");
        bad |= check(ba.pos_rec[i].x == m->building_x[tail] &&
                     ba.pos_rec[i].y == m->building_y[tail],
                     "new game: stock D390/D392 = X/Y[tail]");
        bad |= check(ba.pos_rec[i].w4 == m->building_x[tail] &&
                     ba.pos_rec[i].w6 == m->building_y[tail],
                     "new game: stock D394/D396 = X/Y[tail]");
        bad |= check(ba.pos_save_x[i] == m->building_x[tail] &&
                     ba.pos_save_y[i] == m->building_y[tail],
                     "new game: stock 4024/4056 = X/Y[tail]");
        bad |= check(ba.pos_397c[i] == 0xFF && ba.pos_40aa[i] == 0x10,
                     "new game: stock 397C/40AA");
    }
    /* Live cross-check: Price X / PC Y / Trend for the first three rows. */
    bad |= check(ba.pos_rec[0].x == 0xC20 && ba.pos_rec[0].y == 0xC02C &&
                 ba.pos_rec[0].b8 == 0x63,
                 "new game: stock row0 live cross-check");
    bad |= check(ba.pos_rec[1].x == 0xC45 && ba.pos_rec[1].y == 0xC014 &&
                 ba.pos_rec[1].b8 == 0x51,
                 "new game: stock row1 live cross-check");
    bad |= check(ba.pos_rec[2].x == 0xC0F && ba.pos_rec[2].y == 0xC06D &&
                 ba.pos_rec[2].b8 == 0x35,
                 "new game: stock row2 live cross-check");

    /* --- 0800:051B party/unit projection. Party record 0 lives at the
     * 400C/403E/4072 words = pos_4004/4036/406a indices 4..11; story slots
     * 0..3 at indices 0..3 (none on a new game). --- */
    bad |= check(ba.pos_4004[4] == 0xC45 && ba.pos_4036[4] == 0xC019 &&
                 ba.pos_406a[4] == 1,
                 "new game: 051B unit0 at 400C/403E/4072");
    for (i = 0; i < 4; i++)
        bad |= check(ba.pos_406a[i] == 0,
                     "new game: no story units (406A = 0)");
    bad |= check(ra.unit_count == 1 && ra.disp_x[0] == 0xD0 &&
                 ra.disp_y[0] == 0x60,
                 "new game: 051B unit count/icon offsets");
    bad |= check(ba.w0150 == 0x55 && ga.starmap_flag == 0,
                 "new game: [0150] = 55, D346 = 0");
    /* Unit0 starts at MAP1 tile (34,12); the Citadel is (34,10) and the
     * Training Center (23,57), so no building prompt fires at startup. */
    bad |= check(world_check_building_trigger(
                     m, (s16)ba.pos_4004[4], (s16)ba.pos_4036[4],
                     &slot) == 0,
                 "new game: unit0 not on a trigger tile");

    /* --- Determinism twin. --- */
    if (check(loop_new_game_state(&gb, &bb, m, &rb), "new game: twin init"))
        return 1;
    bad |= check(memcmp(&ga, &gb, sizeof ga) == 0,
                 "new game: twin GameState identical");
    bad |= check(memcmp(&ba, &bb, sizeof ba) == 0,
                 "new game: twin BldState identical");
    bad |= check(memcmp(&ra, &rb, sizeof ra) == 0,
                 "new game: twin runtime identical");

    /* --- App startup + default world key dispatch. --- */
    if (check(loop_new_game(), "new game: app startup")) return 1;
    bad |= check(loop_new_game_active() && loop_new_game_bld() != NULL,
                 "new game: app state active");
    bad |= check(g.cursor_x == 0xC45 && g.cursor_y == 0xC019 &&
                 g.w014A == 1, "new game: app cursor/render gate");
    bad |= check(loop_world_unit().x == 0xC45 &&
                 loop_world_unit().y == 0xC019 &&
                 loop_world_unit().active == 1,
                 "new game: app unit0");
    /* Five Up steps: four move, the fifth tentatively reaches the Citadel Y
     * (0xC014) and opens the verified Yes/No prompt for slot 1. */
    for (i = 0; i < 5; i++)
        loop_dispatch_key(KEY_UP);
    bad |= check(loop_world_prompt_pending() &&
                 loop_world_prompt_slot() == 1,
                 "new game: arrow dispatch reaches Citadel prompt");
    bad |= check(g.cursor_x == loop_world_unit().x &&
                 g.cursor_y == loop_world_unit().y,
                 "new game: exact cursor follows unit");
    loop_dispatch_key(KEY_NO);
    bad |= check(!loop_world_prompt_pending() &&
                 loop_world_trigger()->latch_d55c == 0,
                 "new game: No re-arms trigger");
    return bad;
}

/* --- M1.2/M1.3 title startup driver (SDL) ----------------------------
 * Steps the presentation-free startup state machine one retrace at a time,
 * presents g_fb and plays the SIF tone list through the rudimentary SDL2
 * square-wave backend. All audio is silent-safe (--mute/headless/no device).
 * When the startup reaches O15's end the staged new game is handed to
 * loop_run on MAP1. */
typedef struct {
    int starts;
    int stops;
    int last_count;
} StartupMusicLog;

static PlatTone s_plat_tones[STARTUP_MAX_TONES];
static StartupMusicLog s_music_log;

static void startup_music_play_cb(void *user, const StartupTone *tones,
                                  int count)
{
    StartupMusicLog *log = (StartupMusicLog *)user;
    int i, cap = (int)(sizeof s_plat_tones / sizeof s_plat_tones[0]);
    log->starts++;
    log->last_count = count;
    if (count > cap)
        count = cap;
    for (i = 0; i < count; i++) {
        s_plat_tones[i].hz = tones[i].hz;
        s_plat_tones[i].ms = tones[i].ms;
    }
    plat_audio_play(s_plat_tones, count);
}

static void startup_music_stop_cb(void *user)
{
    StartupMusicLog *log = (StartupMusicLog *)user;
    log->stops++;
    plat_audio_stop();
}

/* 0800:32B3 load-menu slot callback: rows 0..5 -> Game1..Game6. The loaded
 * state replaces the pre-load 4DC7/2DA8 state in place; the O15 hand-off
 * then runs on it. The RNG is deliberately not restored (the save has no
 * RNG state; the original keeps the running roller). */
static int startup_load_slot_cb(void *user, int slot)
{
    Startup *s = (Startup *)user;
    return saveload_load_slot(slot, s->gs, s->bs);
}

/* --- M6.2a: cue sound at the game hand-off ----------------------------
 * 0800:19BF(cue) plays the DS:0x5008 entries decoded by audio.c. The E4
 * BLD bridge calls audio_play_cue; this host sink forwards the projected
 * tone list to the rudimentary SDL2 square-wave backend (platform.c).
 * Single voice: a cue replaces whatever the title music queued, which is
 * correct at the hand-off because the music stops on key. --mute and
 * headless/no-device stay silent because plat_audio_play is a no-op
 * without an open device. */
static PlatTone s_cue_tones[AUDIO_MAX_EVENTS];

static void game_cue_play_cb(void *user, const AudioTone *tones, int count)
{
    int i;
    (void)user;
    if (count > (int)(sizeof s_cue_tones / sizeof s_cue_tones[0]))
        count = (int)(sizeof s_cue_tones / sizeof s_cue_tones[0]);
    for (i = 0; i < count; i++) {
        s_cue_tones[i].hz = tones[i].hz;
        s_cue_tones[i].ms = tones[i].ms;
    }
    plat_audio_play(s_cue_tones, count);
}

/* Load the DS:0x5008 cue stream from the original EXE (file 0x3F1B8) and
 * install the playback sink. A missing EXE leaves the sequencer table-less:
 * E4 stays a silent no-op. */
static void audio_attach_game_cues(void)
{
    u8 *exe = (u8 *)malloc(0x40000);
    size_t len = 0;
    if (exe && world_read_file("original/exe/UNBTECH.exe", exe, 0x40000, &len))
        (void)audio_load_cue_table(exe, len);
    free(exe);
    audio_set_play_cb(game_cue_play_cb, NULL);
}

static int run_startup_driver(u32 frames, const char *dump, int mute)
{
    static Startup st;
    u32 presented = 0;
    GameKey key;
    int rc = 0;

    memset(&s_music_log, 0, sizeof s_music_log);
    if (!startup_init(&st, loop_game_state(), loop_new_game_bld_mut())) {
        fprintf(stderr, "btech-c: startup init failed\n");
        return 1;
    }
    startup_set_music_cb(&st, startup_music_play_cb,
                         startup_music_stop_cb, &s_music_log);
    startup_set_load_cb(&st, startup_load_slot_cb, &st);
    if (!mute)
        (void)plat_audio_init();   /* false = silent fallback, never fatal */

    while (!startup_done(&st)) {
        u8 map[16];
        if (!plat_pump(&key))
            break;                /* window close / ESC */
        if (key != KEY_NONE)
            (void)startup_key(&st, (int)key);
        startup_tick(&st, 1);
        startup_present(&st);
        startup_palette_map(startup_palette_attrs(&st), map);
        plat_set_palette(map);
        plat_present(g_fb);
        presented++;
        if (frames && presented >= frames)
            break;
        plat_wait_retrace();
    }

    if (dump && render_save_ppm(dump) != 0) {
        fprintf(stderr, "btech-c: cannot write %s\n", dump);
        rc = 1;
    }
    fprintf(stderr, "btech-c: startup %u frames, phase %s, music %d/%d\n",
            presented, startup_phase_name(startup_phase(&st)),
            s_music_log.starts, s_music_log.stops);
    if (startup_phase(&st) == STARTUP_PHASE_ERROR) {
        fprintf(stderr, "btech-c: startup failed (original data missing? "
                "pass --workdir)\n");
        return 1;
    }
    if (startup_phase(&st) == STARTUP_PHASE_DONE) {
        (void)loop_new_game_stage_unit(startup_runtime(&st));
        plat_set_palette(NULL);
        audio_attach_game_cues();
        if (!frames || presented < frames) {
            g.max_frames = frames ? frames - presented : 0;
            loop_run();
        }
    }
    return rc;
}

int main(int argc, char **argv)
{
    u32 frames = 0;
    const char *dump = NULL;
    int scale = 3;
    const char *bld_name = NULL;
    const char *map_name = NULL;
    const char *world_name = NULL;
    const char *anm_name = NULL;
    const char *anm_out = NULL;
    const char *world_render = NULL;
    int anm_frame = 0;
    int enter_slot = -1;
    int has_enter = 0;
    int new_game = 0;
    int mute = 0;
    int i;

    /* Pre-scan for --workdir so it applies no matter where it appears
     * on the command line (e.g. after --selftest). */
    for (i = 1; i + 1 < argc; i++) {
        if (!strcmp(argv[i], "--workdir")) {
            snprintf(g_workdir, sizeof g_workdir, "%s", argv[i + 1]);
            break;
        }
    }
    world_set_repo_root(g_workdir);

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = (u32)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--dump-fb") && i + 1 < argc) dump = argv[++i];
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--workdir")) { i++; continue; }
        else if (!strcmp(argv[i], "--bld") && i + 1 < argc) bld_name = argv[++i];
        else if (!strcmp(argv[i], "--map") && i + 1 < argc) map_name = argv[++i];
        else if (!strcmp(argv[i], "--world") && i + 1 < argc) world_name = argv[++i];
        else if (!strcmp(argv[i], "--render-anm") && i + 1 < argc) anm_name = argv[++i];
        else if (!strcmp(argv[i], "--render-world") && i + 1 < argc) world_render = argv[++i];
        else if (!strcmp(argv[i], "--frame") && i + 1 < argc) anm_frame = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--out") && i + 1 < argc) anm_out = argv[++i];
        else if (!strcmp(argv[i], "--new-game")) new_game = 1;
        else if (!strcmp(argv[i], "--mute")) mute = 1;
        else if (!strcmp(argv[i], "--quiz-cracked")) loop_set_quiz_cracked(1);
        else if (!strcmp(argv[i], "--enter") && i + 1 < argc) {
            enter_slot = atoi(argv[++i]);
            has_enter = 1;
        }
        else if (!strcmp(argv[i], "--selftest")) return selftest();
        else if (!strcmp(argv[i], "--shot") && i + 1 < argc) return combat_shot_cli(argv[++i]);
        else if (!strcmp(argv[i], "--render-scene") && i + 2 < argc) {
            const char *dir = argv[++i];
            const char *out = argv[++i];
            return scene_render_capture(dir, out);
        }
        else if (!strcmp(argv[i], "--render-text") && i + 2 < argc) {
            const char *s = argv[++i];
            const char *out = argv[++i];
            return render_text_file(s, out);
        }
        else { usage(argv[0]); return 2; }
    }

    if (bld_name && map_name) {
        usage(argv[0]);
        return 2;
    }
    if (anm_name)
        return render_anm_cli(anm_name, anm_frame, anm_out);
    if (world_render) {
        if (!anm_out) {
            usage(argv[0]);
            return 2;
        }
        return loop_render_world_cli(world_render, anm_out);
    }
    if (world_name && (bld_name || map_name)) {
        usage(argv[0]);
        return 2;
    }
    if (new_game && (world_name || bld_name || map_name)) {
        usage(argv[0]);
        return 2;
    }
    if (bld_name)
        return bld_cli_run_name(bld_name);
    if (map_name)
        return bld_cli_run_map(map_name, enter_slot, has_enter);
    if (has_enter) {
        usage(argv[0]);
        return 2;
    }

    memset(&g, 0, sizeof g);
    render_clear(0);
    /* --world: stage the map before the window so a bad name fails clean.
     * --new-game: start the exact MAP1 new game directly (tests/tools).
     * No mode argument: run the original title/presentation startup below. */
    if (world_name) {
        if (!loop_world_load(world_name)) {
            fprintf(stderr, "btech-c: cannot load world %s "
                    "(original/mtp/<NAME>.MTP; pass --workdir?)\n", world_name);
            return 1;
        }
    } else if (new_game && !loop_new_game()) {
        fprintf(stderr, "btech-c: cannot start the new game on MAP1 "
                "(original/mtp/MAP1.MTP; pass --workdir?)\n");
        return 1;
    }

    if (!plat_init(scale)) {
        fprintf(stderr, "btech-c: SDL init failed: %s\n", SDL_GetError());
        fprintf(stderr, "btech-c: headless? use --selftest or xvfb-run.\n");
        return 1;
    }
    /* Normal app path: install the live 8x8 font before the loop. Without it
     * font_table stays zero and every text draw is blank (the selftest and
     * --render-text install it themselves). */
    if (!load_live_font())
        fprintf(stderr, "btech-c: WARNING: btech-c/testdata/font_live.bin "
                "not found; text will not render\n");
    /* Real player: FB wait-key pauses block until a key instead of the
     * headless one-phase auto-ack. */
    loop_bld_set_wait_hold(1);
    if (!world_name && !new_game) {
        /* Default no-argument launch: original title/presentation sequence
         * (INFOCOM -> BTTITLE/music -> first-time/load prompts -> O15). */
        int rc = run_startup_driver(frames, dump, mute);
        plat_quit();
        return rc;
    }
    if (!mute)
        (void)plat_audio_init();   /* direct --world/--new-game: no title init */
    g.max_frames = frames;
    audio_attach_game_cues();
    loop_run();

    int rc = 0;
    if (dump && render_save_ppm(dump) != 0) {
        fprintf(stderr, "btech-c: cannot write %s\n", dump);
        rc = 1;
    }
    fprintf(stderr, "btech-c: exit after %u frames\n", g.frames);
    plat_quit();
    return rc;
}

/* --- Slice 1B: Training Center written quiz + TRAINING opening ----------
 * Part A pins the pure 1467:08A8 logic (RNG picks/dedup, menu 0x25, the
 * silhouette pixels, pristine fail vs cracked pass). Part B plays the real
 * new-game user path through loop.c: walk MAP1 to the Training Center
 * trigger, answer Yes, take the quiz, then drive TRAINING.BLD's opening
 * (window 6 Yes/No, briefing, menu 7) to F5 01 and back to the map.
 * File-backed checks skip loud without original/ data. */

typedef struct {
    char buf[16384];
    size_t len;
} T42TextCap;

static void t42_text_hook(void *ctx, const BldEvent *ev)
{
    T42TextCap *c = (T42TextCap *)ctx;
    if (!c || !ev || !ev->str || ev->str_len == 0)
        return;
    if (ev->kind != BLD_EV_TEXT && ev->kind != BLD_EV_PRINT)
        return;
    if (c->len + ev->str_len + 1u >= sizeof c->buf)
        return;
    memcpy(c->buf + c->len, ev->str, ev->str_len);
    c->len += ev->str_len;
    c->buf[c->len] = '\0';
}

static int t42_rng_is(const GameState *st, u8 a, u8 b, u8 c)
{
    return st->rng_s0 == a && st->rng_s1 == b && st->rng_s2 == c;
}

/* Feed a menu answer through the quiz: Down to `row`, then Enter. */
static int t42_quiz_answer(TrainingQuiz *q, int row)
{
    int cur = (int)q->menu.selection;
    int n = (row - cur + TRAINING_QUIZ_ANSWERS) % TRAINING_QUIZ_ANSWERS;
    int i, r = 0;
    for (i = 0; i < n; i++)
        (void)training_quiz_key(q, KEY_DOWN);
    r = training_quiz_key(q, KEY_ENTER);
    return r;
}

static void t42_quiz_skip_intro(TrainingQuiz *q)
{
    int i;
    for (i = 0; i < TRAINING_QUIZ_DELAY_FRAMES; i++)
        training_quiz_tick(q);
    (void)training_quiz_key(q, KEY_ENTER);   /* any key at 1F3D:0259 */
}

/* Part A: pure quiz vectors on explicit GameState/BldState. */
static int t42_quiz_vectors(void)
{
    static GameState ga;
    static BldState ba;
    static TrainingQuiz q;
    static u8 raw[0x8000];
    static u8 nib[ASSET_FULL];
    static u8 bg[SCREEN_N];
    static u8 exp[SCREEN_N];
    size_t len = 0;
    int i, x, y, bad = 0;
    int pick, x0, y0, mism = 0;

    /* --- Intro: 50-frame delay drains keys, then any key starts Q0. --- */
    memset(&ga, 0, sizeof ga);
    ga.w4FBA = 2;
    ga.rng_s0 = 0xAA; ga.rng_s1 = 0x81; ga.rng_s2 = 0x50;
    memset(&ba, 0, sizeof ba);
    bld_state_reset(&ba);
    if (check(training_quiz_begin(&q, &ga, &ba, 0) == 1,
              "training: quiz begin")) return 1;
    bad |= check(q.phase == TRAINING_QUIZ_INTRO_DELAY &&
                 q.delay == TRAINING_QUIZ_DELAY_FRAMES,
                 "training: intro delay armed");
    bad |= check(training_quiz_key(&q, KEY_ENTER) == 0 &&
                 q.phase == TRAINING_QUIZ_INTRO_DELAY,
                 "training: key drained during delay");
    for (i = 0; i < TRAINING_QUIZ_DELAY_FRAMES; i++)
        training_quiz_tick(&q);
    bad |= check(q.phase == TRAINING_QUIZ_INTRO_KEY,
                 "training: delay expires to key wait");
    bad |= check(training_quiz_key(&q, KEY_ENTER) == 0 &&
                 q.phase == TRAINING_QUIZ_QUESTION,
                 "training: key starts Q0");

    /* Seeded AA 81 50: picks 7, 5, 3 (three draws, no duplicates). */
    bad |= check(training_quiz_pick(&q, 0) == 7 && q.draws == 1,
                 "training: Q0 pick 7, one draw");
    bad |= check(q.menu.rec.y_off == 4 && q.menu.rec.width == 0x10 &&
                 q.menu.rec.rows == 0x14 && q.menu.rec.colour == 0x0E &&
                 q.menu.selection == 0,
                 "training: menu 0x25 record yoff4 width16 rows20 sel0 col0E");
    bad |= check(q.window.left_x == 0 && q.window.top_y == 0 &&
                 q.window.width == 16 && q.window.height == 25,
                 "training: window 8 geometry");

    /* --- Silhouette pixel check against an independent BTSTATS decode. --- */
    if (!world_read_file("original/cmp/BTSTATS.CMP", raw, sizeof raw, &len)) {
        selftest_skip("training quiz background", "original/cmp/BTSTATS.CMP");
    } else if (check(render_icn_load(raw, len, nib) == 1,
                     "training: BTSTATS 063B/049D decode")) {
        return 1;
    } else {
        scene_unpack(nib, bg);
        /* Exact 207F:2368 walk (not the non-robust Python format-02 walker):
         * the C decode of the shipped BTSTATS stream pins here. */
        bad |= check(s_fnv(bg, sizeof bg) == 0xC88B673Cu,
                     "training: BTSTATS chunky FNV c88b673c");
        pick = training_quiz_pick(&q, 0);
        x0 = (int)training_quiz_part_x[pick] - 3;
        y0 = (int)training_quiz_part_y[pick] - 3;
        memcpy(exp, bg, sizeof exp);
        for (y = 0; y <= 0xC0; y++)
            exp[(size_t)y * SCREEN_W + 0x80] = 9;   /* adapter 2 -> colour 9 */
        for (y = y0 + 2; y <= y0 + 6; y++)
            for (x = 0x80; x <= x0; x++)
                exp[(size_t)y * SCREEN_W + (size_t)x] = 15;
        for (x = x0; x <= x0 + 8; x++) {
            exp[(size_t)y0 * SCREEN_W + (size_t)x] = 15;
            exp[(size_t)(y0 + 8) * SCREEN_W + (size_t)x] = 15;
        }
        for (y = y0; y <= y0 + 8; y++) {
            exp[(size_t)y * SCREEN_W + (size_t)x0] = 15;
            exp[(size_t)y * SCREEN_W + (size_t)(x0 + 8)] = 15;
        }
        for (y = 0; y < SCREEN_H; y++)
            for (x = 0x80; x < SCREEN_W; x++)
                if (g_fb[(size_t)y * SCREEN_W + (size_t)x] !=
                    exp[(size_t)y * SCREEN_W + (size_t)x])
                    mism++;
        bad |= check(mism == 0, "training: silhouette/mask/divider pixels exact");
    }

    /* --- Three correct answers pass; RNG end D5 0A 85. --- */
    bad |= check(t42_quiz_answer(&q, training_quiz_answer_for(7)) == 0,
                 "training: Q0 correct continues");
    bad |= check(training_quiz_pick(&q, 1) == 5 && q.draws == 2,
                 "training: Q1 pick 5");
    bad |= check(t42_quiz_answer(&q, training_quiz_answer_for(5)) == 0,
                 "training: Q1 correct continues");
    bad |= check(training_quiz_pick(&q, 2) == 3 && q.draws == 3,
                 "training: Q2 pick 3");
    bad |= check(t42_quiz_answer(&q, training_quiz_answer_for(3)) == 1,
                 "training: Q2 correct passes");
    bad |= check(training_quiz_result(&q) == 1 &&
                 q.phase == TRAINING_QUIZ_PASSED,
                 "training: passed result");
    bad |= check(ba.state[0x14] == 0 && ba.state[1] == 0,
                 "training: pass leaves D320/D30C[1]");
    bad |= check(ba.menu_sel[TRAINING_QUIZ_MENU_ID] == 7,
                 "training: menu 0x25 selection mirror");
    bad |= check(t42_rng_is(&ga, 0xD5, 0x0A, 0x85),
                 "training: quiz RNG end D5 0A 85");

    /* --- Pristine wrong answers fail: D320=FF + failure message. --- */
    memset(&ga, 0, sizeof ga);
    ga.w4FBA = 2;
    ga.rng_s0 = 0xAA; ga.rng_s1 = 0x81; ga.rng_s2 = 0x50;
    bld_state_reset(&ba);
    (void)training_quiz_begin(&q, &ga, &ba, 0);
    t42_quiz_skip_intro(&q);
    for (i = 0; i < TRAINING_QUIZ_QUESTIONS; i++) {
        int p = training_quiz_pick(&q, i);
        int wrong = (training_quiz_answer_for(p) + 1) %
                    TRAINING_QUIZ_ANSWERS;
        (void)t42_quiz_answer(&q, wrong);
    }
    bad |= check(q.phase == TRAINING_QUIZ_FAIL_MESSAGE && q.failed == 1 &&
                 ba.state[0x14] == 0xFF,
                 "training: wrong answer marks fail + D320=FF");
    bad |= check(training_quiz_key(&q, KEY_ENTER) == -1 &&
                 training_quiz_result(&q) == -1,
                 "training: failure key wait returns nonzero");
    bad |= check(ba.state[1] == 0, "training: fail leaves D30C[1]");

    /* --- Cracked working copy: the same wrong answers pass. --- */
    memset(&ga, 0, sizeof ga);
    ga.w4FBA = 2;
    ga.rng_s0 = 0xAA; ga.rng_s1 = 0x81; ga.rng_s2 = 0x50;
    bld_state_reset(&ba);
    (void)training_quiz_begin(&q, &ga, &ba, 1);
    t42_quiz_skip_intro(&q);
    for (i = 0; i < TRAINING_QUIZ_QUESTIONS; i++) {
        int p = training_quiz_pick(&q, i);
        int wrong = (training_quiz_answer_for(p) + 1) %
                    TRAINING_QUIZ_ANSWERS;
        (void)t42_quiz_answer(&q, wrong);
    }
    bad |= check(training_quiz_result(&q) == 1 && ba.state[0x14] == 0,
                 "training: cracked toggle passes wrong answers");

    /* --- Duplicate redraw: seed 0F 00 00 -> 5, 5(dup), 7, 8. --- */
    memset(&ga, 0, sizeof ga);
    ga.w4FBA = 2;
    ga.rng_s0 = 0x0F; ga.rng_s1 = 0; ga.rng_s2 = 0;
    bld_state_reset(&ba);
    (void)training_quiz_begin(&q, &ga, &ba, 0);
    t42_quiz_skip_intro(&q);
    bad |= check(training_quiz_pick(&q, 0) == 5 && q.draws == 1,
                 "training: dedup Q0 5");
    (void)t42_quiz_answer(&q, 0);
    bad |= check(training_quiz_pick(&q, 1) == 7 && q.draws == 3,
                 "training: dedup redraws 5 then 7");
    (void)t42_quiz_answer(&q, 0);
    bad |= check(training_quiz_pick(&q, 2) == 8 && q.draws == 4,
                 "training: dedup Q2 8, four draws");
    return bad;
}

/* Exact opening bytes of the decrypted TRAINING.BLD payload. */
static int t42_bld_opening(void)
{
    static u8 raw[0x4000];
    static u8 img[BLD_BASE + 0x2400];
    size_t raw_len = 0, len;
    const u8 *p;
    int bad = 0;

    if (!world_read_file("original/bld/TRAINING.BLD", raw, sizeof raw,
                         &raw_len)) {
        selftest_skip("training opening bytes", "original/bld/TRAINING.BLD");
        return 0;
    }
    len = bld_load_raw(img, sizeof img, raw, raw_len);
    if (check(len > BLD_BASE + 0x1BEB, "training: BLD load")) return 1;
    p = img + BLD_BASE;
    bad |= check(p[0] == 0xFE && p[1] == 0x06 && p[2] == 0xFD &&
                 p[3] == 0xFA && p[4] == 0x00 && p[5] == 0xFC,
                 "training: opening FE 06 FD FA 00 FC");
    bad |= check(memcmp(p + 0x06, "Greetings, cadet Youngblood.", 28) == 0,
                 "training: opening greeting bytes");
    bad |= check(p[0x1C5] == 0xF6 && p[0x1C6] == 0x16 && p[0x1C7] == 0x02,
                 "training: Yes/No F6 target 0x0216");
    bad |= check(p[0x1BE6] == 0xF4 && p[0x1BE7] == 0x0D &&
                 p[0x1BE8] == 0x00 && p[0x1BE9] == 0xF5 &&
                 p[0x1BEA] == 0x0C && p[0x1BEB] == 0xFF,
                 "training: No tail F4 0D 00 F5 0C FF");
    bad |= check(p[0xA87] == 0xF5 && p[0xA88] == 0x01 &&
                 p[0xA89] == 0xF4 && p[0xA8A] == 0x14 &&
                 p[0xA8B] == 0xFF,
                 "training: F5 01 then F4 14 FF");
    bad |= check(p[0xA42] == 0xFC &&
                 memcmp(p + 0xA43,
                        "Select a 'Mech to use:\rLocust\rWasp\rChameleon",
                        sizeof "Select a 'Mech to use:\rLocust\rWasp\rChameleon"
                        - 1u) == 0,
                 "training: mech menu text bytes");
    bad |= check(p[0xA70] == 0xF9 && p[0xA71] == 0x07 &&
                 p[0xA72] == 0x78 && p[0xA73] == 0x0A &&
                 p[0xA74] == 0x7E && p[0xA75] == 0x0A &&
                 p[0xA76] == 0x84 && p[0xA77] == 0x0A,
                 "training: menu 7 jump table 0A78/0A7E/0A84");
    return bad;
}

/* Part B: real new-game path from MAP1 to the TRAINING opening and back. */
static int t42_quiz_playthrough(void)
{
    static T42TextCap cap;
    static u8 raw[0x8000];
    const TrainingQuiz *z;
    const BldState *ps;
    const TextWindow *w;
    GameState *gs = &g;
    size_t len = 0;
    int i, k, reached, bad = 0;

    loop_set_quiz_cracked(0);
    loop_set_quiz_ui_flags(0, 0);
    if (!loop_new_game()) {
        selftest_skip("training playthrough", "original/mtp/MAP1.MTP");
        return 0;
    }
    if (!world_read_file("original/bld/TRAINING.BLD", raw, sizeof raw,
                         &len)) {
        selftest_skip("training playthrough", "original/bld/TRAINING.BLD");
        return 0;
    }
    if (!world_read_file("original/cmp/BTSTATS.CMP", raw, sizeof raw,
                         &len)) {
        selftest_skip("training playthrough", "original/cmp/BTSTATS.CMP");
        return 0;
    }

    /* 23 Left + 89 Down packed-word steps from C45/C019: the 89th Down
     * tentatively reaches Y C072 and fires the slot-0 prompt (the unit is
     * not committed on the prompt step). */
    for (i = 0; i < 23; i++)
        loop_dispatch_key(KEY_LEFT);
    for (i = 0; i < 89; i++)
        loop_dispatch_key(KEY_DOWN);
    bad |= check(loop_world_prompt_pending() &&
                 loop_world_prompt_slot() == 0,
                 "training: 112 arrow steps reach the Training prompt");
    bad |= check(loop_world_unit().x == 0xC2E &&
                 loop_world_unit().y == 0xC071,
                 "training: unit one word short of the trigger");

    loop_dispatch_key(KEY_YES);
    bad |= check(loop_quiz_active() && !loop_bld_active(),
                 "training: Yes starts the quiz before BLD staging");

    /* First quiz: pass with correct answers. */
    for (i = 0; i < TRAINING_QUIZ_DELAY_FRAMES; i++)
        loop_quiz_tick();
    loop_dispatch_key(KEY_ENTER);
    for (i = 0; i < TRAINING_QUIZ_QUESTIONS; i++) {
        z = loop_quiz_state();
        if (!z) { bad |= check(0, "training: quiz vanished"); return 1; }
        k = training_quiz_answer_for(training_quiz_pick(z, z->question));
        k = (k - (int)z->menu.selection + TRAINING_QUIZ_ANSWERS) %
            TRAINING_QUIZ_ANSWERS;
        while (k-- > 0)
            loop_dispatch_key(KEY_DOWN);
        loop_dispatch_key(KEY_ENTER);
    }
    bad |= check(!loop_quiz_active() && loop_bld_active() &&
                 loop_world_bld_active(),
                 "training: quiz pass stages TRAINING");
    ps = loop_bld_state();
    bad |= check(ps && ps->state[0] == 0 && ps->units[0] == 0 &&
                 ps->room.story[0][0] == 0xFF && ps->credits == 20 &&
                 ps->state[0x14] == 0,
                 "training: persistent new-game state carried into session");

    /* Opening Yes/No prompt: window 6, frame 0, default Yes, exact text. */
    memset(&cap, 0, sizeof cap);
    loop_bld_set_event_hook(t42_text_hook, &cap);
    reached = 0;
    for (i = 0; i < 600 && loop_bld_active(); i++) {
        if (loop_bld_pause_kind() == LOOP_BLD_PAUSE_YESNO) {
            reached = 1;
            break;
        }
        phase_bld();
    }
    bad |= check(reached, "training: opening reaches the Yes/No prompt");
    w = loop_bld_window();
    bad |= check(w && w->left_x == 14 && w->top_y == 1 &&
                 w->width == 25 && w->height == 23,
                 "training: first pause window 6 (14,1,25,23)");
    bad |= check(loop_bld_last_frame_id() == 0, "training: frame 0");
    bad |= check(loop_bld_last_yesno_default() == 1,
                 "training: Yes/No default is Yes");
    bad |= check(strstr(cap.buf, "Greetings, cadet Youngblood.") != NULL,
                 "training: greeting text");
    bad |= check(strstr(cap.buf,
                 "You look like you're ready to begin your MechWarrior "
                 "training.") != NULL,
                 "training: ready text");
    bad |= check(strstr(cap.buf,
                 "Are you ready to accept your first training mission?") !=
                 NULL,
                 "training: offer text");

    /* No branch: decline, wait key, F4 0D 00, F5 0C, FF; back to MAP1. */
    loop_dispatch_key(KEY_NO);
    phase_bld();
    for (i = 0; i < 200 && loop_bld_active(); i++) {
        if (loop_bld_pause_kind() == LOOP_BLD_PAUSE_WAIT_KEY)
            loop_bld_input_push(KEY_ENTER);
        phase_bld();
    }
    bad |= check(!loop_bld_active() && loop_bld_status() == BLD_HALT_FF,
                 "training: No branch terminal FF");
    bad |= check(strstr(cap.buf,
                 "Well, you'll never graduate if you don't go on the "
                 "training missions.") != NULL,
                 "training: decline text");
    phase_bld();   /* deferred outer epilogue + world restore */
    bad |= check(!loop_world_bld_active() &&
                 loop_world_trigger()->latch_d55c == 0 && g.w014A == 1,
                 "training: world restored after No");

    /* Re-enter: D320 is still 0, so the quiz runs again. */
    loop_dispatch_key(KEY_DOWN);
    bad |= check(loop_world_prompt_pending(),
                 "training: re-entry prompt");
    loop_dispatch_key(KEY_YES);
    bad |= check(loop_quiz_active(), "training: second quiz starts");
    for (i = 0; i < TRAINING_QUIZ_DELAY_FRAMES; i++)
        loop_quiz_tick();
    loop_dispatch_key(KEY_ENTER);
    for (i = 0; i < TRAINING_QUIZ_QUESTIONS; i++) {
        z = loop_quiz_state();
        if (!z) { bad |= check(0, "training: second quiz vanished"); return 1; }
        k = training_quiz_answer_for(training_quiz_pick(z, z->question));
        k = (k - (int)z->menu.selection + TRAINING_QUIZ_ANSWERS) %
            TRAINING_QUIZ_ANSWERS;
        while (k-- > 0)
            loop_dispatch_key(KEY_DOWN);
        loop_dispatch_key(KEY_ENTER);
    }
    bad |= check(loop_bld_active(), "training: second quiz pass stages BLD");

    /* Yes path: Yes at the prompt, key at the briefing, menu 7 Down+Enter. */
    memset(&cap, 0, sizeof cap);
    loop_bld_set_event_hook(t42_text_hook, &cap);
    reached = 0;
    for (i = 0; i < 600 && loop_bld_active(); i++) {
        if (loop_bld_pause_kind() == LOOP_BLD_PAUSE_YESNO) {
            reached = 1;
            break;
        }
        phase_bld();
    }
    bad |= check(reached, "training: second opening Yes/No");
    loop_dispatch_key(KEY_YES);
    phase_bld();
    reached = 0;
    for (i = 0; i < 600 && loop_bld_active(); i++) {
        if (loop_bld_pause_kind() == LOOP_BLD_PAUSE_WAIT_KEY) {
            reached = 1;
            break;
        }
        phase_bld();
    }
    bad |= check(reached, "training: briefing key wait");
    loop_dispatch_key(KEY_ENTER);
    phase_bld();
    reached = 0;
    for (i = 0; i < 600 && loop_bld_active(); i++) {
        if (loop_bld_pause_kind() == LOOP_BLD_PAUSE_MENU) {
            reached = 1;
            break;
        }
        phase_bld();
    }
    bad |= check(reached, "training: mech menu pause");
    bad |= check(loop_bld_last_menu_id() == 7 &&
                 loop_bld_current_selection() == 0,
                 "training: menu 7 default Locust");
    {
        const TextMenuState *mst = loop_bld_menu_state();
        bad |= check(mst && mst->rec.rows == 3, "training: menu 7 rows 3");
    }
    loop_dispatch_key(KEY_DOWN);
    phase_bld();
    bad |= check(loop_bld_current_selection() == 1,
                 "training: Down selects Wasp");
    loop_dispatch_key(KEY_ENTER);
    phase_bld();
    ps = loop_bld_state();
    bad |= check(ps && ps->state[2] == 1 && ps->state[0x14] == 0xFF &&
                 ps->room.story[0][0] == 'W',
                 "training: F5 01 dispatches the WASP template + D320=FF");
    /* Startup AA 81 50 -> first quiz D5 0A 85 -> second quiz FA 54 2A ->
     * F5 01 48B7 one more raw draw FD A8 55 (no other draws). */
    bad |= check(t42_rng_is(gs, 0xFD, 0xA8, 0x55),
                 "training: one 48B7 raw draw after the quizzes");

    /* Finish the fail path: FB key wait, F5 03, FF, outer epilogue. */
    for (i = 0; i < 400 && loop_bld_active(); i++) {
        if (loop_bld_pause_kind() == LOOP_BLD_PAUSE_WAIT_KEY)
            loop_bld_input_push(KEY_ENTER);
        else if (loop_bld_pause_kind() == LOOP_BLD_PAUSE_MENU)
            loop_bld_input_push(KEY_ENTER);
        else if (loop_bld_pause_kind() == LOOP_BLD_PAUSE_YESNO)
            loop_bld_input_push(KEY_YES);
        phase_bld();
    }
    bad |= check(!loop_bld_active() && loop_bld_status() == BLD_HALT_FF,
                 "training: mission-select fail path terminal FF");
    phase_bld();
    {
        const BldState *ng = loop_new_game_bld();
        /* Fail epilogue jumps to 0x1C69 (F2 FB F5 03 FF) and skips the
         * mission-index increment at 0x1C66: state[0] stays 0. Case 0x03
         * clears story slot 0 and restores C620. */
        bad |= check(ng && ng->state[2] == 1 && ng->state[0x14] == 0xFF &&
                     ng->room.story[0][0] == 0xFF && ng->units[0xC] == 8 &&
                     ng->menu_sel[7] == 1 && ng->state[0] == 0 &&
                     ng->state[3] == 1,
                     "training: session state synced back to new game");
        bad |= check(g.timer_d == 0xFF, "training: D320 timer alias");
    }

    /* Fail abort on a fresh game: three wrong answers keep TRAINING
     * unstaged, write D320=0xFF and re-arm the world trigger. */
    loop_world_unload();
    if (!loop_new_game()) {
        selftest_skip("training fail abort", "original/mtp/MAP1.MTP");
        return bad;
    }
    {
        WorldUnit u;
        u.x = 0x0C2E; u.y = 0xC071; u.active = 1;
        loop_world_set_unit(&u);
        loop_dispatch_key(KEY_DOWN);
        bad |= check(loop_world_prompt_pending(),
                     "training: fail-abort prompt");
        loop_dispatch_key(KEY_YES);
        bad |= check(loop_quiz_active(), "training: fail-abort quiz starts");
        for (i = 0; i < TRAINING_QUIZ_DELAY_FRAMES; i++)
            loop_quiz_tick();
        loop_dispatch_key(KEY_ENTER);
        for (i = 0; i < TRAINING_QUIZ_QUESTIONS; i++) {
            z = loop_quiz_state();
            if (!z) { bad |= check(0, "training: fail-abort quiz gone"); return 1; }
            k = (training_quiz_answer_for(training_quiz_pick(z, z->question))
                 + 1) % TRAINING_QUIZ_ANSWERS;
            k = (k - (int)z->menu.selection + TRAINING_QUIZ_ANSWERS) %
                TRAINING_QUIZ_ANSWERS;
            while (k-- > 0)
                loop_dispatch_key(KEY_DOWN);
            loop_dispatch_key(KEY_ENTER);
        }
        bad |= check(loop_quiz_active() &&
                     loop_quiz_state()->phase == TRAINING_QUIZ_FAIL_MESSAGE,
                     "training: fail-abort message shown");
        loop_dispatch_key(KEY_ENTER);
        bad |= check(!loop_quiz_active() && !loop_bld_active() &&
                     loop_world_trigger()->latch_d55c == 0,
                     "training: failed quiz aborts entry and re-arms");
        bad |= check(loop_new_game_bld() &&
                     loop_new_game_bld()->state[0x14] == 0xFF,
                     "training: failed quiz writes D320=FF");
    }
    loop_world_unload();

    /* The (3938|458C) UI flags skip the quiz (0FDC:0064..006C). */
    if (!loop_new_game()) {
        selftest_skip("training UI-flag gate", "original/mtp/MAP1.MTP");
        return bad;
    }
    {
        WorldUnit u;
        loop_set_quiz_ui_flags(1, 0);
        u.x = 0x0C2E; u.y = 0xC071; u.active = 1;
        loop_world_set_unit(&u);
        loop_dispatch_key(KEY_DOWN);
        loop_dispatch_key(KEY_YES);
        bad |= check(!loop_quiz_active() && loop_bld_active(),
                     "training: 3938 gate skips the quiz");
        loop_set_quiz_ui_flags(0, 0);
    }
    loop_world_unload();
    return bad;
}

static int selftest_new_game_training(void)
{
    static u8 exe[0x40000];
    FILE *f;
    size_t n = 0;
    const size_t ds = 0x3A1B0;
    const size_t tab = 0x2B9B0;
    int i, bad = 0;

    /* Embedded quiz data against the EXE image (never fit). */
    f = open_repo_file("original/exe/UNBTECH.exe");
    if (!f) {
        selftest_skip("training quiz EXE data", "original/exe/UNBTECH.exe");
    } else {
        n = fread(exe, 1, sizeof exe, f);
        fclose(f);
        if (check(n > ds + 0x5000 && n > tab + TEXT_DESC_TABLE_LEN,
                  "training: EXE image size")) return 1;
        bad |= check(strcmp((const char *)exe + ds + 0x27F2,
                            training_quiz_intro) == 0,
                     "training: intro bytes match DS:27F2");
        bad |= check(strcmp((const char *)exe + ds + 0x286C,
                            training_quiz_question) == 0,
                     "training: question bytes match DS:286C");
        bad |= check(strcmp((const char *)exe + ds + 0x2886,
                            training_quiz_fail) == 0,
                     "training: failure bytes match DS:2886");
        for (i = 0; i < TRAINING_QUIZ_PARTS; i++) {
            u16 vx = (u16)(exe[ds + 0x28C4 + 2 * i] |
                           (exe[ds + 0x28C5 + 2 * i] << 8));
            u16 vy = (u16)(exe[ds + 0x28D8 + 2 * i] |
                           (exe[ds + 0x28D9 + 2 * i] << 8));
            bad |= check(vx == training_quiz_part_x[i] &&
                         vy == training_quiz_part_y[i],
                         "training: silhouette coord tables");
            bad |= check((u16)(exe[ds + 0x28EC + 2 * i] |
                               (exe[ds + 0x28ED + 2 * i] << 8)) ==
                         (u16)training_quiz_correct[i],
                         "training: correct answer table");
        }
        for (i = 0; i < TRAINING_QUIZ_ANSWERS; i++) {
            u16 off = (u16)(exe[ds + 0x4DE2 + 4 * i] |
                           (exe[ds + 0x4DE3 + 4 * i] << 8));
            u16 seg = (u16)(exe[ds + 0x4DE4 + 4 * i] |
                           (exe[ds + 0x4DE5 + 4 * i] << 8));
            bad |= check(seg == 0x36DB && /* link segment of DS 0x3858 */
                         strcmp((const char *)exe + ds + off,
                                training_quiz_answers[i]) == 0,
                         "training: answer name table 4DE2");
        }
        /* Window 6 record and menu 0x25 record in the static 1E56 table. */
        bad |= check((exe[tab + 6 * 16] | (exe[tab + 6 * 16 + 1] << 8)) == 14 &&
                     (exe[tab + 6 * 16 + 2] | (exe[tab + 6 * 16 + 3] << 8)) == 1 &&
                     (exe[tab + 6 * 16 + 4] | (exe[tab + 6 * 16 + 5] << 8)) == 25 &&
                     (exe[tab + 6 * 16 + 6] | (exe[tab + 6 * 16 + 7] << 8)) == 23,
                     "training: window 6 record 14,1,25,23");
        {
            const u8 *r = exe + tab + 0x90 + TRAINING_QUIZ_MENU_ID * 16;
            bad |= check((r[2] | (r[3] << 8)) == 4 &&
                         (r[4] | (r[5] << 8)) == 0x10 &&
                         (r[6] | (r[7] << 8)) == 0x14 &&
                         (r[8] | (r[9] << 8)) == 0 &&
                         (r[0x0C] | (r[0x0D] << 8)) == 0x0E,
                         "training: menu 0x25 record 4/10/14/0/0E");
        }
    }

    if (t42_quiz_vectors() != 0)
        return 1;
    if (t42_bld_opening() != 0)
        return 1;
    if (t42_quiz_playthrough() != 0)
        return 1;
    return bad;
}

/* --- C1a: enemy spawner 0DAB:0D3D subset (v44) --------------------------
 * Static EXE data + exact stage/placement pins + an independent literal
 * reference walk of the ASM (plain arrays only: it shares just the verified
 * 0BC0 roller, never a spawner.c helper) compared on every staged scenario. */

typedef struct {
    u32 draws;
    u8 rng_end[3];
    u16 record_mask;
    u16 story_mask;
    u32 active_mask;
    u16 x[BATTLE_UNITS];
    u16 y[BATTLE_UNITS];
    u8 alive[BATTLE_UNITS];
    u8 d55e[BATTLE_UNITS];
    u8 records[BATTLE_INFANTRY_RECORDS][BATTLE_INFANTRY_STRIDE];
    u8 story[BATTLE_STORY_SLOTS][BATTLE_STORY_STRIDE];
    u8 unit40a2[BATTLE_INFANTRY_RECORDS];
    int cap_hit;
    u32 candidates;
} SpawnRef;

static int sref_s16(int v)
{
    v &= 0xFFFF;
    return (v >= 0x8000) ? v - 0x10000 : v;
}

static u8 sref_raw(u8 rng[3], u32 *draws)
{
    (*draws)++;
    return combat_rng_next(rng);
}

static u8 sref_die(u8 rng[3], u32 *draws)
{
    for (;;) {
        u8 v = (u8)(sref_raw(rng, draws) & 7);
        if (v <= 5)
            return (u8)(v + 1);
    }
}

static u8 sref_2d6(u8 rng[3], u32 *draws)
{
    u8 a = sref_die(rng, draws);
    u8 b = sref_die(rng, draws);
    return (u8)(a + b);
}

static u8 sref_prop(const u8 *props, int idx)
{
    return (idx >= 0 && idx < BATTLE_MAP_WINDOW) ? props[idx] : 0;
}

static void sref_cell(u16 cx, u16 cy, u16 base, u16 xt, u16 yt,
                      int x, int y, int *idx_out, int *col_out, int *row_out)
{
    int sx = sref_s16((u16)x - 0x0D);
    int idx = (sref_s16(y) >> 1) * 0x18 + (sx >> 1) + base;
    int col = (sx >> 1) + xt;
    int row = (sref_s16(y) >> 1) * 0x18 + yt;
    if (!(x & 1) && (cx & 1)) { idx++; col++; }
    if ((y & 1) && (cy & 1)) { idx += 0x18; row += 0x18; }
    *idx_out = sref_s16(idx);
    *col_out = sref_s16(col);
    *row_out = sref_s16(row);
}

static u16 sref_pack_x(u16 cx, int x)
{
    u16 v = (u16)((u16)x + cx - 0x1A);
    if (v & 0x80) {
        if (sref_s16(x) < 0x1A)
            v &= 0x0F7F;
        else
            v = (u16)(v + 0x80);
    }
    return v;
}

static u16 sref_pack_y(u16 cy, int y)
{
    u16 v = (u16)((u16)y + cy - 0x0C);
    if (v & 0x80) {
        if (sref_s16(y) < 0x0C)
            v &= 0xF07F;
        else
            v = (u16)(v + 0xF80);
    }
    return v;
}

static void sref_advance_17(int *x, int *y, int *counter, int ox)
{
    (*x)++;
    (*counter)++;
    if (*counter > 0x10) {
        *counter = 0;
        *x = ox;
        (*y)++;
    }
}

/* Literal reference walk of 0DAB:0D3D over the staged props window. */
static void spawn_ref_walk(const BattleState *in, u8 rng[3], SpawnRef *o,
                           u32 cap)
{
    int x, y, ox, counter = 0;
    int i, k, cap_hit = 0;
    u32 draws = 0, cand = 0;
    const u8 *props = in->map.props;
    u16 cx = in->cursor_x, cy = in->cursor_y;
    u16 base = in->map.base, xt = in->map.col, yt = in->map.row_off;
    u8 gate = in->map.gate;
    int dx, dy;

    memset(o, 0, sizeof *o);
    for (i = 0; i < BATTLE_UNITS; i++) {
        o->x[i] = (u16)in->units[i].x;
        o->y[i] = (u16)in->units[i].y;
        o->alive[i] = (u8)in->units[i].alive;
        o->d55e[i] = in->units[i].d55e;
    }
    memcpy(o->records, in->infantry_records, sizeof o->records);
    memcpy(o->story, in->story, sizeof o->story);
    memcpy(o->unit40a2, in->unit_40a2, sizeof o->unit40a2);

    /* 0D4E..0DA6: origin. */
    dx = (sref_raw(rng, &draws) & 7) + 0x0A;
    if (sref_raw(rng, &draws) & 1)
        dx = -dx;
    dy = (sref_raw(rng, &draws) & 7) + 0x0A;
    if (sref_raw(rng, &draws) & 1)
        dy = -dy;
    x = (u16)(26 + dx);
    y = (u16)(12 + dy);
    ox = x;

    /* 0DC3..0DE9: clear slots 12..23. */
    for (i = 12; i < BATTLE_UNITS; i++) {
        o->alive[i] = 0;
        o->y[i] = 0xFFFF;
        o->x[i] = 0xFFFF;
    }

    /* 0DF1..0F08: records 8..15. */
    for (i = 8; i < 16; i++) {
        u8 *rec = o->records[i];
        int wsum = 0;
        rec[0] = 0xFF;
        if (!(sref_raw(rng, &draws) & 1))
            continue;
        rec[0] = 1;
        rec[0x0C] = 8;
        for (k = 0; k < 7; k++)
            wsum += sref_raw(rng, &draws) & 3;
        rec[0x0B] = battle_spawn_equip_index[wsum];
        rec[0x01] = sref_2d6(rng, &draws);
        rec[0x0F] = (u8)(10 * rec[0x01]);
        rec[0x02] = sref_2d6(rng, &draws);
        for (k = 0; k < 7; k++)
            rec[0x04 + k] = sref_raw(rng, &draws) & 3;
        rec[0x0D] = sref_raw(rng, &draws) & 3;
        {
            u8 first = sref_2d6(rng, &draws);
            u8 second = sref_2d6(rng, &draws);
            rec[0x0E] = (u8)(first + second);
        }
    }

    /* 0F0B..0FBF: story 4..7 (C530 guard = party story i-4 byte0). */
    for (i = 4; i < 8; i++) {
        u8 *sl = o->story[i];
        sl[0] = 0xFF;
        if (!(sref_raw(rng, &draws) & 1))
            continue;
        if (o->story[i - 4][0] == 0xFF)
            continue;
        {
            int sel = sref_raw(rng, &draws) % BATTLE_SPAWN_TEMPLATE_COUNT;
            memcpy(sl, battle_spawn_templates[sel], BATTLE_STORY_STRIDE);
            o->d55e[8 + i] = (u8)((sel == 0) ? 0 : 0x92);
        }
    }

    /* 0FBF..11F5: infantry placement, records 8..15. */
    for (i = 8; i < 16; i++) {
        if (o->records[i][0] == 0xFF)
            continue;
        if (cap_hit) {
            o->x[i + 8] = 0xFFFF;
            o->y[i + 8] = 0xFFFF;
            o->records[i][0] = 0xFF;
            o->alive[i + 8] = 0;
            continue;
        }
        for (;;) {
            int col, row, idx, prop;
            if (cand >= cap) {
                cap_hit = 1;
                break;
            }
            cand++;
            sref_cell(cx, cy, base, xt, yt, x, y, &idx, &col, &row);
            if (col < 0 || col >= 0x18 || row < 0 || row >= 0x240) {
                sref_advance_17(&x, &y, &counter, ox);
                continue;
            }
            prop = sref_prop(props, idx);
            if (prop <= 0x0F || gate <= prop || idx < 0) {
                sref_advance_17(&x, &y, &counter, ox);
                continue;
            }
            o->x[i + 8] = sref_pack_x(cx, x);
            o->y[i + 8] = sref_pack_y(cy, y);
            o->unit40a2[i] = 0x10;
            o->alive[i + 8] = 1;
            break;
        }
        if (cap_hit) {
            o->x[i + 8] = 0xFFFF;
            o->y[i + 8] = 0xFFFF;
            o->records[i][0] = 0xFF;
            o->alive[i + 8] = 0;
            continue;
        }
        sref_advance_17(&x, &y, &counter, ox);
    }

    /* 11F5..1462: mech placement, story 4..7. */
    x = (u16)(x + 1);
    counter++;
    for (i = 4; i < 8; i++) {
        if (o->story[i][0] == 0xFF)
            continue;
        if (cap_hit) {
            o->x[i + 8] = 0xFFFF;
            o->y[i + 8] = 0xFFFF;
            o->story[i][0] = 0xFF;
            o->alive[i + 8] = 0;
            continue;
        }
        for (;;) {
            int col, row, idx, second, p1, p2;
            if (cand >= cap) {
                cap_hit = 1;
                break;
            }
            cand++;
            sref_cell(cx, cy, base, xt, yt, x, y, &idx, &col, &row);
            second = ((x ^ cx) & 1) ? sref_s16(idx - 1) : sref_s16(idx + 1);
            p1 = sref_prop(props, idx);
            p2 = sref_prop(props, (u16)second);
            if (p1 > 0x0F && gate > p1 && idx >= 0 && p2 > 0x0F && gate > p2 &&
                second >= 0)
                break;
            x = (u16)(x + 1);
            counter++;
            if (counter > 0x10) {
                counter = 0;
                x = ox;
                y = (u16)(y + 1);
            }
        }
        if (cap_hit) {
            o->x[i + 8] = 0xFFFF;
            o->y[i + 8] = 0xFFFF;
            o->story[i][0] = 0xFF;
            o->alive[i + 8] = 0;
            continue;
        }
        o->x[i + 8] = sref_pack_x(cx, x);
        o->y[i + 8] = sref_pack_y(cy, y);
        o->unit40a2[i] = 0;
        o->alive[i + 8] = 1;
        x = (u16)(x + 3);
        counter += 3;
        if (counter > 8) {
            counter = 0;
            x = ox;
            y = (u16)(y + 1);
        }
    }

    for (i = 8; i < 16; i++)
        if (o->records[i][0] != 0xFF)
            o->record_mask |= (u16)(1u << (i - 8));
    for (i = 4; i < 8; i++)
        if (o->story[i][0] != 0xFF)
            o->story_mask |= (u16)(1u << (i - 4));
    for (i = 12; i < BATTLE_UNITS; i++)
        if (o->alive[i])
            o->active_mask |= 1u << i;
    o->draws = draws;
    memcpy(o->rng_end, rng, 3);
    o->cap_hit = cap_hit;
    o->candidates = cand;
}

typedef enum {
    SPAWN_MAP_BLOCK = 0,
    SPAWN_MAP_PASS,
    SPAWN_MAP_GATE,
    SPAWN_MAP_MIXED
} SpawnMapMode;

/* Stage a BattleState for a spawner run: cursor pin, party story guard,
 * observable clear-stage junk in slots 12..23 and a props-window mode. */
static void spawn_stage(BattleState *b, SpawnMapMode mode, const u8 party[4])
{
    int i;
    battle_init(b);
    b->cursor_x = 0x0215;
    b->cursor_y = 0xC035;
    b->map.len = BATTLE_MAP_MAX;
    b->map.gate = BATTLE_SPAWN_TERRAIN_GATE;
    for (i = 0; i < 24; i++) {
        b->units[i].x = (int)(u16)(0x1111 + i);
        b->units[i].y = (int)(u16)(0x2222 + i);
        b->units[i].alive = 1;
        b->units[i].d55e = 0xAA;
    }
    for (i = 0; i < 4; i++)
        b->story[i][0] = party[i];
    switch (mode) {
    case SPAWN_MAP_PASS:
        for (i = 0; i < BATTLE_MAP_WINDOW; i++)
            b->map.props[i] = 0x20;
        break;
    case SPAWN_MAP_GATE:
        /* Same passable window but the gate equals the property: the
         * 0x0150 > prop test must block everything. */
        for (i = 0; i < BATTLE_MAP_WINDOW; i++)
            b->map.props[i] = 0x20;
        b->map.gate = 0x20;
        break;
    case SPAWN_MAP_MIXED:
        /* Deterministic mixed window: long scans, blocked and passable
         * runs, both parity branches. */
        for (i = 0; i < BATTLE_MAP_WINDOW; i++)
            b->map.props[i] = (u8)((i * 7 + 3) & 0x3F);
        break;
    case SPAWN_MAP_BLOCK:
    default:
        break;
    }
    battle_map_update_base(b);
}

static int spawn_ref_compare(const BattleState *b, const BattleSpawnResult *res,
                             const SpawnRef *ref)
{
    int i;
    if (check(res->draws == ref->draws, "v44 ref draws")) return 1;
    if (check(memcmp(res->rng_end, ref->rng_end, 3) == 0,
              "v44 ref end RNG")) return 1;
    if (res->record_mask != ref->record_mask) {
        fprintf(stderr, "v44 ref mismatch record_mask actual=%04X ref=%04X "
                "story actual=%04X ref=%04X active actual=%08X ref=%08X "
                "draws %u/%u cap %d/%d cand %u/%u\n",
                res->record_mask, ref->record_mask, res->story_mask,
                ref->story_mask, res->active_mask, ref->active_mask,
                res->draws, ref->draws, res->cap_hit, ref->cap_hit,
                res->candidates, ref->candidates);
        return 1;
    }
    if (check(res->story_mask == ref->story_mask,
              "v44 ref story mask")) return 1;
    if (check(res->active_mask == ref->active_mask,
              "v44 ref active mask")) return 1;
    if (check(res->cap_hit == ref->cap_hit, "v44 ref cap")) return 1;
    if (check(res->candidates == ref->candidates,
              "v44 ref candidates")) return 1;
    if (check(res->x[12] == ref->x[12] && res->x[23] == ref->x[23] &&
              res->y[12] == ref->y[12] && res->y[23] == ref->y[23] &&
              memcmp(res->x, ref->x, sizeof ref->x) == 0 &&
              memcmp(res->y, ref->y, sizeof ref->y) == 0,
              "v44 ref positions")) return 1;
    if (check(memcmp(b->infantry_records, ref->records,
                     sizeof ref->records) == 0,
              "v44 ref C614 records")) return 1;
    if (check(memcmp(b->story, ref->story, sizeof ref->story) == 0,
              "v44 ref story slots")) return 1;
    if (check(memcmp(b->unit_40a2, ref->unit40a2,
                     sizeof ref->unit40a2) == 0,
              "v44 ref 40A2")) return 1;
    for (i = 0; i < BATTLE_UNITS; i++) {
        if (check((u16)b->units[i].x == ref->x[i] &&
                  (u16)b->units[i].y == ref->y[i],
                  "v44 ref unit X/Y")) return 1;
        if (check((u8)b->units[i].alive == ref->alive[i],
                  "v44 ref unit 406A")) return 1;
        if (check(b->units[i].d55e == ref->d55e[i],
                  "v44 ref unit D55E")) return 1;
    }
    return 0;
}

/* One scenario: stage, run the reference on the staged state, run the
 * spawner, compare every modeled output. */
static int spawn_scenario(SpawnMapMode mode, const u8 party[4],
                          const u8 seed[3])
{
    BattleState b;
    BattleSpawnResult res;
    SpawnRef ref;
    u8 rng[3], rng_ref[3];

    memcpy(rng, seed, 3);
    memcpy(rng_ref, seed, 3);
    spawn_stage(&b, mode, party);
    spawn_ref_walk(&b, rng_ref, &ref, BATTLE_SPAWN_CANDIDATE_CAP);
    if (battle_spawn_enemies(&b, rng, &res) != 0) {
        fprintf(stderr, "selftest: v44 spawn call failed\n");
        return 1;
    }
    if (spawn_ref_compare(&b, &res, &ref)) {
        fprintf(stderr, "v44 scenario mode=%d party=%02X%02X%02X%02X "
                "seed=%02X%02X%02X\n",
                (int)mode, party[0], party[1], party[2], party[3],
                seed[0], seed[1], seed[2]);
        return 1;
    }
    return 0;
}

static int selftest_combat_spawner(void)
{
    static BattleState b, b2;
    BattleSpawnResult res, res2;
    SpawnRef ref;
    u8 rng[3], rng_ref[3];
    static const u8 PARTY_FULL[4] = { 0x4C, 0x4C, 0x4C, 0x4C };
    static const u8 PARTY_0_EMPTY[4] = { 0xFF, 0x4C, 0x4C, 0x4C };
    static const u8 PARTY_3_EMPTY[4] = { 0x4C, 0x4C, 0x4C, 0xFF };
    static const u8 SEED[3] = { 0x04, 0x03, 0x02 };
    static const u8 SEED_B[3] = { 0x00, 0x00, 0x01 };
    static const u8 SEED_C[3] = { 0x11, 0x22, 0x33 };
    int i, k;

    /* --- (A) static data: in-code FNV + shape --- */
    if (check(s_fnv(battle_spawn_templates[0], BATTLE_STORY_STRIDE) ==
              0x74BF06D6u, "v44 A LOCUST FNV")) return 1;
    if (check(s_fnv(battle_spawn_templates[1], BATTLE_STORY_STRIDE) ==
              0x1059981Cu, "v44 A WASP FNV")) return 1;
    if (check(s_fnv(battle_spawn_templates[2], BATTLE_STORY_STRIDE) ==
              0xCAC424B6u, "v44 A STINGER FNV")) return 1;
    for (i = 0; i < BATTLE_SPAWN_TEMPLATE_COUNT; i++) {
        if (check(battle_spawn_templates[i][0x7B] == i &&
                  battle_spawn_templates[i][0x10] == 20,
                  "v44 A template mech id/tonnage")) return 1;
    }
    if (check(battle_spawn_templates[0][0] == 'L' &&
              battle_spawn_templates[1][0] == 'W' &&
              battle_spawn_templates[2][0] == 'S',
              "v44 A template names")) return 1;
    if (check(battle_spawn_equip_index[0] == 0x0A &&
              battle_spawn_equip_index[9] == 0x07 &&
              battle_spawn_equip_index[21] == 0x0B,
              "v44 A equipment table")) return 1;

    /* --- (A2) file-backed: exact EXE bytes when original/ is present --- */
    {
        u8 *exe = (u8 *)malloc(0x40000);
        size_t exe_len = 0;
        if (!exe || !world_read_file("original/exe/UNBTECH.exe", exe,
                                     0x40000, &exe_len)) {
            free(exe);
            selftest_skip("C1a spawner EXE anchors",
                          "original/exe/UNBTECH.exe");
        } else {
            if (check(exe_len >= 0x3F9B0u, "v44 A2 EXE size")) {
                free(exe);
                return 1;
            }
            if (check(memcmp(exe + 0x2B570, battle_spawn_templates,
                             BATTLE_SPAWN_TEMPLATE_COUNT *
                                 BATTLE_STORY_STRIDE) == 0,
                      "v44 A2 templates at 0x2B570")) {
                free(exe);
                return 1;
            }
            if (check(memcmp(exe + 0x3CEA4, battle_spawn_equip_index,
                             BATTLE_SPAWN_EQUIP_COUNT) == 0,
                      "v44 A2 equipment at 0x3CEA4")) {
                free(exe);
                return 1;
            }
            if (check(exe[0x3A300] == 0x55 && exe[0x3A301] == 0x00,
                      "v44 A2 t0150 0x55")) {
                free(exe);
                return 1;
            }
            if (check(exe[0x3F170] == 0x04 && exe[0x3F171] == 0x03 &&
                      exe[0x3F172] == 0x02,
                      "v44 A2 RNG image seed")) {
                free(exe);
                return 1;
            }
            for (k = 0; k < BATTLE_SPAWN_TEMPLATE_COUNT; k++) {
                const u8 *p = exe + 0x3CFA8 + (size_t)k * 4;
                unsigned off = (unsigned)p[0] | ((unsigned)p[1] << 8);
                unsigned seg = (unsigned)p[2] | ((unsigned)p[3] << 8);
                size_t fo = (size_t)seg * 16u + off + 0x3400u;
                if (check(seg == 0x27E8u &&
                          fo == 0x2B570u + (size_t)k * BATTLE_STORY_STRIDE,
                          "v44 A2 2DF8 template pointers")) {
                    free(exe);
                    return 1;
                }
            }
            free(exe);
        }
    }

    /* --- (B) audit pin on a raw 0x3000 map: 1314 rebuilds an all-0x20
     * property window (block grids 0x424=0, 0x664 sources=0x30, template
     * 0xC1D=0 -> every byte (0 & 0xF)+0x20). Seed 04 03 02, cursor
     * 0x0215/0xC035, party story 0..3 occupied. Expected values are the
     * documented derived pin (combat-system.md 20.3e) reproduced by the
     * independent reference walk below - not fitted. --- */
    battle_init(&b);
    b.cursor_x = 0x0215;
    b.cursor_y = 0xC035;
    b.map.len = BATTLE_MAP_MAX;
    b.map.gate = BATTLE_SPAWN_TERRAIN_GATE;
    b.map.raw_len = BATTLE_MAP_RAW_MAX;
    for (i = 0; i < 3; i++)
        for (k = 0; k < 3; k++)
            b.map.raw[0x674 + i * 8 + k] = 0x30;
    for (i = 0; i < 4; i++)
        b.story[i][0] = PARTY_FULL[i];
    for (i = 12; i < 24; i++) {
        b.units[i].x = (int)(u16)(0x1111 + i);
        b.units[i].y = (int)(u16)(0x2222 + i);
        b.units[i].alive = 1;
        b.units[i].d55e = 0xAA;
    }
    /* Stage 0 once by hand so the reference sees the rebuilt window; the
     * spawner's own 1314 call is idempotent on the same block grids. */
    battle_map_rebuild_1314(&b);
    battle_map_update_base(&b);
    for (i = 0; i < BATTLE_MAP_WINDOW; i++)
        if (b.map.raw[0x7AD + i] != 0x20)
            break;
    if (check(i == BATTLE_MAP_WINDOW, "v44 B crafted window 0x20")) return 1;
    memcpy(&b2, &b, sizeof b2); /* same staged state for the twin run */
    memcpy(rng, SEED, 3);
    memcpy(rng_ref, SEED, 3);
    spawn_ref_walk(&b, rng_ref, &ref, BATTLE_SPAWN_CANDIDATE_CAP);
    if (check(battle_spawn_enemies(&b, rng, &res) == 0,
              "v44 B spawn call")) return 1;
    if (spawn_ref_compare(&b, &res, &ref)) return 1;

    if (check(res.draws == 92 && res.rejections == 6,
              "v44 B 92 draws / 6 rejection re-rolls")) return 1;
    if (check(rng[0] == 0xDB && rng[1] == 0xD6 && rng[2] == 0x35,
              "v44 B end RNG DB D6 35")) return 1;
    if (check(res.record_mask == 0x00A4, "v44 B records 10/13/15")) return 1;
    if (check(res.story_mask == 0x08, "v44 B story 7 only")) return 1;
    if (check(res.active_mask == 0xA48000u,
              "v44 B active slots {15,18,21,23}")) return 1;
    if (check(res.x[15] == 0x020B && res.y[15] == 0xC03F &&
              res.x[18] == 0x0207 && res.y[18] == 0xC03F &&
              res.x[21] == 0x0208 && res.y[21] == 0xC03F &&
              res.x[23] == 0x0209 && res.y[23] == 0xC03F,
              "v44 B pinned positions")) return 1;
    if (check(b.map.base == 0x64 && b.map.col == 4 && b.map.row_off == 0x60,
              "v44 B 1DF8 base/col/row_off")) return 1;
    /* records 10/13/15: C615/C616/C621/C622/C623 */
    if (check(b.infantry_records[10][0x01] == 9 &&
              b.infantry_records[10][0x02] == 2 &&
              b.infantry_records[10][0x0D] == 0 &&
              b.infantry_records[10][0x0E] == 16 &&
              b.infantry_records[10][0x0F] == 90 &&
              b.infantry_records[13][0x01] == 4 &&
              b.infantry_records[13][0x02] == 4 &&
              b.infantry_records[13][0x0D] == 1 &&
              b.infantry_records[13][0x0E] == 12 &&
              b.infantry_records[13][0x0F] == 40 &&
              b.infantry_records[15][0x01] == 4 &&
              b.infantry_records[15][0x02] == 10 &&
              b.infantry_records[15][0x0D] == 2 &&
              b.infantry_records[15][0x0E] == 18 &&
              b.infantry_records[15][0x0F] == 40,
              "v44 B record stats")) return 1;
    if (check(memcmp(b.story[7], battle_spawn_templates[1],
                     BATTLE_STORY_STRIDE) == 0 &&
              b.story[7][0x7B] == 1 && b.units[15].d55e == 0x92 &&
              res.selector[3] == 1,
              "v44 B story7 WASP selector 1")) return 1;
    if (check(b.story[4][0] == 0xFF && b.story[5][0] == 0xFF &&
              b.story[6][0] == 0xFF, "v44 B story 4..6 cleared")) return 1;

    /* --- (C) twin determinism on the identical staged state --- */
    memcpy(rng, SEED, 3);
    if (check(battle_spawn_enemies(&b2, rng, &res2) == 0,
              "v44 C twin call")) return 1;
    if (check(res2.draws == res.draws &&
              memcmp(res2.rng_end, res.rng_end, 3) == 0 &&
              res2.record_mask == res.record_mask &&
              res2.story_mask == res.story_mask &&
              res2.active_mask == res.active_mask &&
              memcmp(res2.x, res.x, sizeof res.x) == 0 &&
              memcmp(res2.y, res.y, sizeof res.y) == 0,
              "v44 C twin deterministic")) return 1;

    /* --- (D) independent reference walk over staged scenarios --- */
    if (spawn_scenario(SPAWN_MAP_PASS, PARTY_FULL, SEED)) return 1;
    if (spawn_scenario(SPAWN_MAP_PASS, PARTY_FULL, SEED_B)) return 1;
    if (spawn_scenario(SPAWN_MAP_PASS, PARTY_0_EMPTY, SEED)) return 1;
    if (spawn_scenario(SPAWN_MAP_PASS, PARTY_3_EMPTY, SEED)) return 1;
    if (spawn_scenario(SPAWN_MAP_BLOCK, PARTY_FULL, SEED)) return 1;
    if (spawn_scenario(SPAWN_MAP_GATE, PARTY_FULL, SEED)) return 1;
    if (spawn_scenario(SPAWN_MAP_MIXED, PARTY_FULL, SEED)) return 1;
    if (spawn_scenario(SPAWN_MAP_MIXED, PARTY_0_EMPTY, SEED_C)) return 1;

    /* --- (E) party guard variation: only the party slot guarding a
     * populated enemy slot changes the draw count. The pin's story gates are
     * 0,0,0,1, so party story 3 controls the selector: emptying it skips
     * that draw (91). Emptying party story 0 changes nothing (92) because
     * story 4's gate was even. (The audit note said "party story 0 empty ->
     * 91"; the exact walk shows it is the slot-3 guard. Reported, not
     * fitted.) --- */
    spawn_stage(&b, SPAWN_MAP_PASS, PARTY_3_EMPTY);
    memcpy(rng, SEED, 3);
    if (check(battle_spawn_enemies(&b, rng, &res) == 0,
              "v44 E party3 empty call")) return 1;
    if (check(res.draws == 91 && res.story_mask == 0 &&
              b.story[7][0] == 0xFF && b.units[15].alive == 0,
              "v44 E party3 empty -> 91 draws, no story spawn")) return 1;
    spawn_stage(&b, SPAWN_MAP_PASS, PARTY_0_EMPTY);
    memcpy(rng, SEED, 3);
    if (check(battle_spawn_enemies(&b, rng, &res) == 0,
              "v44 E party0 empty call")) return 1;
    if (check(res.draws == 92, "v44 E party0 empty -> still 92 draws"))
        return 1;

    /* --- (F) all-blocked map -> HARNESS candidate cap, no active units,
     * gated records/story marked 0xFF, RNG unchanged by placement. --- */
    spawn_stage(&b, SPAWN_MAP_BLOCK, PARTY_FULL);
    memcpy(rng, SEED, 3);
    if (check(battle_spawn_enemies(&b, rng, &res) == 0,
              "v44 F blocked call")) return 1;
    if (check(res.cap_hit && res.candidates == BATTLE_SPAWN_CANDIDATE_CAP,
              "v44 F HARNESS cap hit")) return 1;
    if (check(res.active_mask == 0 && res.record_mask == 0 &&
              res.story_mask == 0,
              "v44 F no active/records/story")) return 1;
    if (check(res.draws == 92 && rng[0] == 0xDB && rng[1] == 0xD6 &&
              rng[2] == 0x35,
              "v44 F placement consumes no RNG")) return 1;
    if (check(b.infantry_records[10][0] == 0xFF &&
              b.infantry_records[13][0] == 0xFF &&
              b.infantry_records[15][0] == 0xFF &&
              b.story[7][0] == 0xFF && b.units[15].alive == 0 &&
              b.units[18].alive == 0 && b.units[21].alive == 0 &&
              b.units[23].alive == 0,
              "v44 F failures marked FF/inactive")) return 1;
    /* Every non-gated slot stays cleared (406A=0, 4036/4004=FFFF). */
    if (check(b.units[12].alive == 0 && b.units[12].x == 0xFFFF &&
              b.units[12].y == 0xFFFF && b.units[16].alive == 0,
              "v44 F clear-stage leftovers")) return 1;

    /* --- (G) second-cell check: blocking the pinned second cell changes the
     * placed positions while keeping the draw count. --- */
    spawn_stage(&b, SPAWN_MAP_PASS, PARTY_FULL);
    b.map.props[0x16D] = 0;
    memcpy(rng, SEED, 3);
    if (check(battle_spawn_enemies(&b, rng, &res) == 0,
              "v44 G second-cell call")) return 1;
    if (check(res.draws == 92 && res.story_mask == 0x08 &&
              res.x[15] == 0x020D && res.y[15] == 0xC03F &&
              res.x[23] == 0x020B && res.y[23] == 0xC03F,
              "v44 G second-cell rejected -> derived positions")) return 1;

    return 0;
}

/* --- L-AI-3b2: 0DAB:04F9 salvage grant + 0DAB:094B weapons flag/swap
 * (v45) -----------------------------------------------------------------
 * Exact state pins plus an independent literal reference walk of the ASM
 * (plain arrays only; it shares just the verified 19FC:0BC0 roller).
 * Byte anchors (file offsets, verified against the ASM listings):
 *   0DAB:04F9 -> 0x93A9  55 8b ec b8 14 00 9a dc 2f 7f 18 (0DAB base 0x8EB0)
 *   0DAB:094B -> 0x97FB  55 8b ec b8 0e 00 9a dc 2f 7f 18
 *   0DAB:09A1 C6EB cmp -> 0x9851  26 80 bf eb c6 00 74 05
 *   0FDC:15E6 -> 0xC7A6  55 8b ec b8 1e 00 9a dc 2f 7f 18 (0FDC base 0xB1C0)
 *   183B:117C -> 0x1492C c7 46 c6 00 00 c7 46 d4 00 00 (183B base 0x137B0)
 * The C6EB instruction anchor is file 0x9851; the audit note said 0x9852
 * (one byte off, the 0x80 byte instead of the 0x26 prefix). */

typedef struct {
    int gate;
    int actor, max_tech;
    int records_processed, yes_count, attempts, draws, refusals, grants;
    int no_destination, marker_no_marker;
    int prompt_n, prompt_rec[8];
    int grant_n;
    int gsrc[8], gdst[8], grec[8], gmark[8];
    u8 rng_end[3];
    u8 story[12][BATTLE_STORY_STRIDE];
    u16 mark[16];
    u8 rec[8][BATTLE_INFANTRY_STRIDE];
    u8 d55e[24];
} SalvRef;

static int s45_fail(const char *what, const char *tag)
{
    fprintf(stderr, "selftest: v45 %s [%s]\n", what, tag);
    return 1;
}

static int s45_gate_is(const BattleState *b, unsigned want, const char *tag)
{
    unsigned got = battle_salvage_gate(b);
    if (got != want) {
        fprintf(stderr, "v45 gate %s actual=%X want=%X\n", tag, got, want);
        return 1;
    }
    return 0;
}

/* Literal reference walk of 0DAB:04F9 over a staged BattleState: story is
 * modeled as the full 12-slot window (8 mirrored + 4 HARNESS staging),
 * markers as 16 plain words, records as 8 x 0x11 bytes. */
static void salvage_ref_walk(const BattleState *in, u8 rng[3],
                             unsigned yes_mask, SalvRef *o)
{
    int i, j;
    memset(o, 0, sizeof *o);
    for (i = 0; i < 8; i++)
        memcpy(o->rec[i], in->infantry_records[i], BATTLE_INFANTRY_STRIDE);
    for (i = 0; i < 12; i++) {
        if (i < BATTLE_STORY_SLOTS)
            memcpy(o->story[i], in->story[i], BATTLE_STORY_STRIDE);
        else
            memcpy(o->story[i], in->story_hi[i - BATTLE_STORY_SLOTS],
                   BATTLE_STORY_STRIDE);
    }
    for (i = 0; i < 16; i++)
        o->mark[i] = in->units[i].marker_393c;
    for (i = 0; i < BATTLE_UNITS; i++)
        o->d55e[i] = in->units[i].d55e;

    /* 183B:117C..124C gate. */
    {
        int g1 = 0, g2 = 0, g3 = 0, g4 = 1;
        for (i = 0; i < 4; i++)
            if (o->mark[i] != 0 || o->mark[i + 12] != 0)
                g1 = 1;
        for (i = 0; i < 8; i++)
            if (o->rec[i][0] != 0xFF && o->rec[i][8] != 0 &&
                (int)(s8)o->rec[i][0xC] >= 8)
                g2 = 1;
        for (i = 0; i < 4; i++)
            if (o->story[i][0] == 0xFF)
                g3 = 1;
        for (i = 0; i < 9; i++) {
            u8 w = (in->map.raw_len >= 0x7AD) ? in->map.raw[0x7A4 + i]
                                             : in->block_window[i];
            if (w & 0x80)
                g4 = 0;
        }
        o->gate = g1 | (g2 << 1) | (g3 << 2) | (g4 << 3);
    }
    if (o->gate != 0xF) {
        memcpy(o->rng_end, rng, 3);
        return;
    }

    /* 0511..0544 actor. */
    o->max_tech = 0;
    o->actor = 0;
    for (i = 0; i < 8; i++) {
        int v;
        if (o->rec[i][0] == 0xFF)
            continue;
        v = (s8)o->rec[i][9];
        if (o->max_tech < v) {
            o->max_tech = v;
            o->actor = i;
        }
    }

    i = 0;
    while (i < 8) {
        int remaining = 1;
        if (o->rec[i][0] == 0xFF || o->rec[i][8] == 0 ||
            (int)(s8)o->rec[i][0xC] < 8) {
            i++;
            continue;
        }
        o->records_processed++;
        if (o->prompt_n < 8)
            o->prompt_rec[o->prompt_n++] = i;
        if (!((yes_mask >> i) & 1u)) {
            i++;
            continue;
        }
        o->yes_count++;
        for (;;) {
            int k, tries = 0, src, refuse, dst;
            u8 d1, d2;
            o->draws += 2;
            o->attempts++;
            d1 = combat_rng_next(rng);
            d2 = combat_rng_next(rng);
            k = (int)((d1 & 3) + 12 * (d2 & 1));
            while (o->mark[k] == 0) {
                k = (k + 1) & 15;
                if (++tries >= 16) {
                    o->marker_no_marker = 1;
                    goto done;
                }
            }
            o->mark[k] = 0;
            remaining = 0;
            for (j = 0; j < 16; j++)
                if (o->mark[j] != 0)
                    remaining++;
            src = (k >= 12) ? k - 8 : k;
            refuse = 0;
            if ((o->story[src][0x75] == 3 || o->story[src][0x76] == 2 ||
                 o->story[src][0x1F] == 0) && o->max_tech < 4)
                refuse = 1;
            if (refuse) {
                o->refusals++;
                if (remaining == 0)
                    goto done;
                continue;
            }
            dst = 4;
            for (j = 0; j < 4; j++)
                if (o->story[j][0] == 0xFF) {
                    dst = j;
                    break;
                }
            if (dst >= 4) {
                o->no_destination++;
                if (remaining == 0)
                    goto done;
                break;
            }
            for (j = 1; j < BATTLE_STORY_STRIDE; j++)
                o->story[dst][j] = o->story[src][j];
            o->story[dst][0] = in->wreck_type[src];
            o->story[dst][0x79] = (u8)i;
            o->rec[i][0xC] = (u8)dst;
            o->d55e[dst] = (o->story[dst][0] == 0x4C) ? 0 : 0x92;
            o->story[dst][0x76] = 1;
            o->story[dst][0x75] = 1;
            if (o->story[dst][0x20] == 0)
                o->story[dst][0x20] = 1;
            if (o->story[dst][0x1F] == 0)
                o->story[dst][0x1F] = 1;
            o->grants++;
            if (o->grant_n < 8) {
                o->gsrc[o->grant_n] = src;
                o->gdst[o->grant_n] = dst;
                o->grec[o->grant_n] = i;
                o->gmark[o->grant_n] = k;
                o->grant_n++;
            }
            if (remaining == 0)
                goto done;
            break;
        }
        i++;
    }
done:
    memcpy(o->rng_end, rng, 3);
}

static int salvage_ref_compare(const BattleState *b,
                               const BattleSalvageResult *r,
                               const SalvRef *o, const char *tag)
{
    int i;
    if (r->gate != o->gate)
        return s45_fail("ref gate", tag);
    if (r->actor != o->actor || r->max_tech != o->max_tech)
        return s45_fail("ref actor/max tech", tag);
    if (r->records_processed != o->records_processed)
        return s45_fail("ref records", tag);
    if (r->yes_count != o->yes_count)
        return s45_fail("ref yes", tag);
    if (r->attempts != o->attempts || r->draws != o->draws)
        return s45_fail("ref attempts/draws", tag);
    if (r->refusals != o->refusals || r->grants != o->grants)
        return s45_fail("ref refusals/grants", tag);
    if (r->no_destination != o->no_destination)
        return s45_fail("ref no destination", tag);
    if (r->marker_no_marker != o->marker_no_marker)
        return s45_fail("ref no marker guard", tag);
    if (memcmp(r->rng_end, o->rng_end, 3) != 0)
        return s45_fail("ref rng end", tag);
    if (r->grant_list_len != o->grant_n)
        return s45_fail("ref grant count", tag);
    for (i = 0; i < o->grant_n; i++) {
        if (r->grant_list[i].src != o->gsrc[i] ||
            r->grant_list[i].dst != o->gdst[i] ||
            r->grant_list[i].record != o->grec[i] ||
            r->grant_list[i].marker != o->gmark[i])
            return s45_fail("ref grant detail", tag);
    }
    for (i = 0; i < BATTLE_STORY_SLOTS; i++)
        if (memcmp(b->story[i], o->story[i], BATTLE_STORY_STRIDE) != 0)
            return s45_fail("ref story slot", tag);
    for (i = 0; i < 16; i++)
        if (b->units[i].marker_393c != o->mark[i])
            return s45_fail("ref marker", tag);
    for (i = 0; i < 8; i++)
        if (memcmp(b->infantry_records[i], o->rec[i],
                   BATTLE_INFANTRY_STRIDE) != 0)
            return s45_fail("ref record", tag);
    for (i = 0; i < 4; i++)
        if (b->units[i].d55e != o->d55e[i])
            return s45_fail("ref D55E", tag);
    return 0;
}

/* Gate-open staging: one marker, one qualified record, one empty story slot,
 * clear 3x3 window. */
static void s45_open_gate(BattleState *b)
{
    b->units[0].marker_393c = 1;
    memset(b->infantry_records[0], 0, BATTLE_INFANTRY_STRIDE);
    b->infantry_records[0][8] = 1;
    b->infantry_records[0][0xC] = 8;
    b->story[0][0] = 0xFF;
}

typedef struct {
    int calls;
    int records[8];
    int actors[8];
    unsigned yes_mask;
} SalvLog;

static int s45_salvage_cb(void *user, int record, int actor, int attempt)
{
    SalvLog *l = user;
    (void)attempt;
    if (l->calls < 8) {
        l->records[l->calls] = record;
        l->actors[l->calls] = actor;
    }
    l->calls++;
    return (int)((l->yes_mask >> record) & 1u);
}

/* Run the implementation and the literal reference on the same staged state
 * and compare every modeled output. b is not modified. */
static int salvage_run(BattleState *b, unsigned yes_mask, const u8 seed[3],
                       const char *tag, BattleSalvageResult *res_out)
{
    BattleState bt;
    BattleSalvageResult res;
    SalvRef ref;
    SalvLog log;
    u8 rng[3], rng_ref[3];
    int i;

    memcpy(&bt, b, sizeof bt);
    memcpy(rng, seed, 3);
    memcpy(rng_ref, seed, 3);
    salvage_ref_walk(b, rng_ref, yes_mask, &ref);
    memset(&log, 0, sizeof log);
    log.yes_mask = yes_mask;
    if (battle_salvage_wrecks(&bt, rng, s45_salvage_cb, &log, &res) != 1)
        return s45_fail("salvage call", tag);
    if (salvage_ref_compare(&bt, &res, &ref, tag))
        return 1;
    if (log.calls != ref.prompt_n)
        return s45_fail("callback count", tag);
    for (i = 0; i < ref.prompt_n && i < 8; i++) {
        if (log.records[i] != ref.prompt_rec[i] || log.actors[i] != ref.actor)
            return s45_fail("callback record/actor", tag);
    }
    memcpy(b, &bt, sizeof bt); /* expose the post-run state to the caller */
    if (res_out)
        *res_out = res;
    return 0;
}

typedef struct {
    int asks, menus;
    int ask_yes;
    int sel_seq[8];
    int menu_count[8];
    int menu_arg[8];
    int menu_occ[8][8];
    int menu_weapons[8][8];
} SwapLog;

static int s45_swap_cb(void *user, const BattleSwapCtx *ctx)
{
    SwapLog *l = user;
    int idx, j;
    if (ctx->kind == BATTLE_SWAP_ASK) {
        l->asks++;
        return l->ask_yes;
    }
    idx = l->menus++;
    if (idx < 8) {
        l->menu_count[idx] = ctx->count;
        l->menu_arg[idx] = ctx->arg;
        for (j = 0; j < ctx->count && j < 8; j++) {
            l->menu_occ[idx][j] = ctx->occupied[j];
            l->menu_weapons[idx][j] = ctx->weapons[j];
        }
        return l->sel_seq[idx];
    }
    return 8; /* cancel */
}

static int selftest_battle_salvage(void)
{
    static BattleState b, b2;
    BattleSalvageResult sres, sres2;
    BattleLootResult loot;
    BattleLootSwapResult lsw;
    BattleWeaponSwapResult wsw;
    SwapLog slog;
    u8 rng[3];
    static const u8 SEED[3] = { 0x04, 0x03, 0x02 };
    static const u8 SEED_B[3] = { 0x00, 0x00, 0x01 };
    int i, j;

    /* ================= (A) 183B:117C..124C gate ================= */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    for (i = 0; i < 4; i++)
        b.story[i][0] = 0x4C;
    /* base: cond1/2/3 false, cond4 true (window all zero) -> 0x8 */
    if (s45_gate_is(&b, 0x8u, "base")) return 1;
    b.units[0].marker_393c = 1;
    if (s45_gate_is(&b, 0x9u, "marker slot0")) return 1;
    b.units[0].marker_393c = 0;
    b.units[3].marker_393c = 1;
    if (s45_gate_is(&b, 0x9u, "marker slot3")) return 1;
    b.units[3].marker_393c = 0;
    b.units[12].marker_393c = 1;
    if (s45_gate_is(&b, 0x9u, "3954 slot0")) return 1;
    b.units[12].marker_393c = 0;
    b.units[15].marker_393c = 1;
    if (s45_gate_is(&b, 0x9u, "3954 slot3")) return 1;
    b.units[15].marker_393c = 0;
    b.units[4].marker_393c = 1; /* slots 4..11 are not in cond1 */
    if (s45_gate_is(&b, 0x8u, "marker slot4 excluded")) return 1;
    b.units[16].marker_393c = 0;
    b.units[4].marker_393c = 0;
    /* cond2: byte0 != FF, +8 != 0, signed +0xC >= 8 */
    memset(b.infantry_records[0], 0, BATTLE_INFANTRY_STRIDE);
    b.infantry_records[0][0] = 0;
    b.infantry_records[0][8] = 1;
    b.infantry_records[0][0xC] = 8;
    if (s45_gate_is(&b, 0xAu, "record byte0 0")) return 1;
    b.infantry_records[0][0] = 0xFF;
    if (s45_gate_is(&b, 0x8u, "record byte0 FF")) return 1;
    b.infantry_records[0][0] = 0;
    b.infantry_records[0][8] = 0;
    if (s45_gate_is(&b, 0x8u, "record +8 zero")) return 1;
    b.infantry_records[0][8] = 1;
    b.infantry_records[0][0xC] = 7;
    if (s45_gate_is(&b, 0x8u, "record C620 7")) return 1;
    b.infantry_records[0][0xC] = 0x88; /* signed -120 < 8 */
    if (s45_gate_is(&b, 0x8u, "record C620 0x88 signed")) return 1;
    b.infantry_records[0][0xC] = 8;
    if (s45_gate_is(&b, 0xAu, "record C620 8 boundary")) return 1;
    b.infantry_records[0][0] = 0xFF;
    b.infantry_records[8][0] = 0; /* record 8 not counted (0..7 only) */
    b.infantry_records[8][8] = 1;
    b.infantry_records[8][0xC] = 8;
    if (s45_gate_is(&b, 0x8u, "record 8 excluded")) return 1;
    b.infantry_records[8][0] = 0xFF;
    /* cond3: story 0..3 byte0 FF */
    b.story[0][0] = 0xFF;
    if (s45_gate_is(&b, 0xCu, "story slot0")) return 1;
    b.story[0][0] = 0x4C;
    b.story[3][0] = 0xFF;
    if (s45_gate_is(&b, 0xCu, "story slot3")) return 1;
    b.story[3][0] = 0x4C;
    b.story[4][0] = 0xFF;
    if (s45_gate_is(&b, 0x8u, "story slot4 excluded")) return 1;
    b.story[4][0] = 0x4C;
    /* cond4: all 9 bytes bit7 clear; each position matters */
    for (i = 0; i < 9; i++)
        b.block_window[i] = 0x7F;
    if (s45_gate_is(&b, 0x8u, "window 0x7F")) return 1;
    for (i = 0; i < 9; i++) {
        b.block_window[i] = 0x80;
        if (s45_gate_is(&b, 0x0u, "window bit7")) return 1;
        b.block_window[i] = 0x7F;
    }
    /* map.raw takes precedence when staged */
    b.map.raw_len = 0x7AD;
    b.map.raw[0x7A4 + 2] = 0x80;
    if (s45_gate_is(&b, 0x0u, "raw window bit7")) return 1;
    b.map.raw[0x7A4 + 2] = 0x7F;
    if (s45_gate_is(&b, 0x8u, "raw window clear")) return 1;
    b.map.raw_len = 0;
    memset(b.block_window, 0, sizeof b.block_window);
    /* combined: all four conditions set together */
    b.units[1].marker_393c = 1;
    memset(b.infantry_records[3], 0, BATTLE_INFANTRY_STRIDE);
    b.infantry_records[3][8] = 1;
    b.infantry_records[3][0xC] = 8;
    b.story[2][0] = 0xFF;
    b.block_window[4] = 0x7F;
    if (s45_gate_is(&b, 0xFu, "combined all four")) return 1;

    /* ================= (B) actor selection ================= */
    /* No/No/No prompts: no draws and no writes; actor is exposed. */
    {
        static const struct { int tech[3]; u8 byte0[3]; int want_actor, want_max; } CASES[] = {
            { { 5, 3, 5 }, { 0, 0, 0 }, 0, 5 },   /* tie keeps first */
            { { 0, 2, 2 }, { 0xFF, 0, 0 }, 1, 2 },/* empty rec0 skipped */
            { { -5, -1, 0 }, { 0, 0, 0xFF }, 0, 0 }, /* negatives < start 0 */
            { { 0, 1, 0 }, { 0, 0, 0 }, 1, 1 },   /* strict > */
            { { 0, 0, 0 }, { 0xFF, 0, 0xFF }, 0, 0 } /* only tech 0 -> default 0 */
        };
        for (i = 0; i < (int)(sizeof CASES / sizeof CASES[0]); i++) {
            battle_init(&b);
            memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
            for (j = 0; j < 4; j++)
                b.story[j][0] = 0x4C;
            s45_open_gate(&b); /* marker+rec0+story0 FF+window */
            for (j = 0; j < 3; j++) {
                memset(b.infantry_records[j], 0, BATTLE_INFANTRY_STRIDE);
                b.infantry_records[j][0] = CASES[i].byte0[j];
                b.infantry_records[j][8] = 1;
                b.infantry_records[j][9] = (u8)CASES[i].tech[j];
                b.infantry_records[j][0xC] = 8;
            }
            memcpy(rng, SEED, 3);
            if (check(battle_salvage_wrecks(&b, rng, NULL, NULL, &sres) == 1,
                      "v45 B salvage call")) return 1;
            if (check(sres.actor == CASES[i].want_actor &&
                      sres.max_tech == CASES[i].want_max,
                      "v45 B actor/max tech")) return 1;
            if (check(sres.draws == 0 && sres.attempts == 0 &&
                      rng[0] == SEED[0] && rng[1] == SEED[1] &&
                      rng[2] == SEED[2],
                      "v45 B No draws none")) return 1;
        }
    }

    /* ================= (C) 04F9 body ================= */
    /* C1: No path: no draws, no writes, no marker consumed. */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
        memset(b.story[i], 0x11, BATTLE_STORY_STRIDE);
        b.story[i][0] = 0x4C;
        b.story[i][0x1F] = 1;
        b.story[i][0x20] = 1;
    }
    b.story[0][0] = 0xFF;
    b.units[12].marker_393c = 1;
    b.infantry_records[0][0] = 0;
    b.infantry_records[0][8] = 1;
    b.infantry_records[0][0xC] = 8;
    {
        BattleState before = b;
        memcpy(rng, SEED, 3);
        if (check(battle_salvage_wrecks(&b, rng, NULL, NULL, &sres) == 1,
                  "v45 C1 call")) return 1;
        if (check(sres.records_processed == 1 && sres.yes_count == 0 &&
                  sres.draws == 0 && sres.grants == 0 &&
                  rng[0] == SEED[0] && rng[1] == SEED[1] &&
                  rng[2] == SEED[2], "v45 C1 No no draws")) return 1;
        if (check(memcmp(&before, &b, sizeof b) == 0,
                  "v45 C1 No no writes")) return 1;
    }

    /* C2: Yes -> exactly 2 draws, k=(d1&3)+12*(d2&1), marker cleared,
     * grant copies story 1..0x7C and writes every field. Seed 04 03 02:
     * first pair (4,141) -> k=12 -> src=4. */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
        memset(b.story[i], (u8)(0x30 + i), BATTLE_STORY_STRIDE);
        b.story[i][0] = 0x4C;
        b.story[i][0x1F] = 1;
        b.story[i][0x20] = 1;
    }
    b.story[0][0] = 0xFF;
    b.story[0][0x20] = 0; /* set-if-zero */
    b.story[4][0x1F] = 5; /* copied, stays */
    b.story[4][0x20] = 0; /* copied 0 -> set to 1 */
    b.units[12].marker_393c = 1;
    b.infantry_records[0][0] = 0;
    b.infantry_records[0][8] = 1;
    b.infantry_records[0][0xC] = 8;
    b.wreck_type[4] = 0x4C;
    b.credits = 77;
    if (salvage_run(&b, 1u << 0, SEED, "C2", &sres)) return 1;
    if (check(sres.attempts == 1 && sres.draws == 2 && sres.grants == 1,
              "v45 C2 draw/grant counts")) return 1;
    if (check(sres.grant_list_len == 1 && sres.grant_list[0].marker == 12 &&
              sres.grant_list[0].src == 4 && sres.grant_list[0].dst == 0 &&
              sres.grant_list[0].record == 0, "v45 C2 grant detail")) return 1;
    if (check(b.units[12].marker_393c == 0, "v45 C2 marker cleared")) return 1;
    if (check(b.story[0][0] == 0x4C && b.story[0][0x79] == 0 &&
              b.story[0][0x75] == 1 && b.story[0][0x76] == 1 &&
              b.story[0][0x20] == 1 && b.story[0][0x1F] == 5,
              "v45 C2 grant field writes")) return 1;
    {
        int okcopy = 1;
        for (i = 1; i < BATTLE_STORY_STRIDE; i++) {
            if (i == 0x1F || i == 0x20 || i == 0x75 || i == 0x76 || i == 0x79)
                continue; /* overwritten after the copy */
            if (b.story[0][i] != b.story[4][i]) {
                okcopy = 0;
                break;
            }
        }
        if (check(okcopy, "v45 C2 story copy 1..7C")) return 1;
    }    if (check(b.infantry_records[0][0xC] == 0 && b.units[0].d55e == 0,
              "C620/D55E writes")) return 1;
    if (check(b.credits == 77, "v45 C2 no credits")) return 1;
    if (check(sres.rng_end[0] == 0x81 && sres.rng_end[1] == 0x0C &&
              sres.rng_end[2] == 0x09,
              "v45 C2 rng end after 2 draws")) return 1;

    /* C3: non-L wreck type -> D55E 0x92; second seed marker formula. */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
        memset(b.story[i], 0x40, BATTLE_STORY_STRIDE);
        b.story[i][0] = 0x4C;
        b.story[i][0x1F] = 1;
        b.story[i][0x20] = 3;
    }
    b.story[0][0] = 0xFF;
    b.units[0].marker_393c = 1;
    b.infantry_records[0][0] = 0;
    b.infantry_records[0][8] = 1;
    b.infantry_records[0][0xC] = 8;
    b.wreck_type[0] = 0x57;
    if (salvage_run(&b, 1u << 0, SEED_B, "C3", &sres)) return 1;
    if (check(sres.grants == 1 && b.story[0][0] == 0x57 &&
              b.units[0].d55e == 0x92, "v45 C3 D55E non-L")) return 1;
    {
        u8 shadow[3];
        int d1, d2, k;
        memcpy(shadow, SEED_B, 3);
        d1 = combat_rng_next(shadow);
        d2 = combat_rng_next(shadow);
        k = (d1 & 3) + 12 * (d2 & 1);
        if (check(sres.grant_list[0].marker == k,
                  "v45 C3 marker formula from roller")) return 1;
    }

    /* C4: refusal (C799==3) with maxTech<4 retries in the same record.
     * Gate marker 15 is the first scanned (k=12), src 7 refuses; the retry
     * pair (k=0) finds marker 4 and grants. */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
        memset(b.story[i], 0x50, BATTLE_STORY_STRIDE);
        b.story[i][0] = 0x4C;
        b.story[i][0x1F] = 1;
        b.story[i][0x20] = 1;
    }
    b.story[0][0] = 0xFF;
    b.story[7][0x75] = 3; /* refusal on src 7 */
    b.units[15].marker_393c = 1;
    b.units[4].marker_393c = 1;
    b.infantry_records[0][0] = 0;
    b.infantry_records[0][8] = 1;
    b.infantry_records[0][0xC] = 8;
    b.wreck_type[4] = 0x4C;
    if (salvage_run(&b, 1u << 0, SEED, "C4", &sres)) return 1;
    if (check(sres.refusals == 1 && sres.attempts == 2 && sres.draws == 4 &&
              sres.grants == 1 && sres.grant_list[0].src == 4,
              "v45 C4 refusal retry")) return 1;
    /* maxTech >= 4 disables the refusal */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
        memset(b.story[i], 0x50, BATTLE_STORY_STRIDE);
        b.story[i][0] = 0x4C;
        b.story[i][0x1F] = 1;
        b.story[i][0x20] = 1;
    }
    b.story[0][0] = 0xFF;
    b.story[7][0x75] = 3;
    b.units[15].marker_393c = 1;
    b.infantry_records[0][0] = 0;
    b.infantry_records[0][8] = 1;
    b.infantry_records[0][9] = 4;
    b.infantry_records[0][0xC] = 8;
    if (salvage_run(&b, 1u << 0, SEED, "C4b", &sres)) return 1;
    if (check(sres.refusals == 0 && sres.attempts == 1 && sres.grants == 1,
              "v45 C4 maxTech 4 no refusal")) return 1;

    /* C5: refusal with no markers left exits (2 draws, no grant). */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
        memset(b.story[i], 0x50, BATTLE_STORY_STRIDE);
        b.story[i][0] = 0x4C;
        b.story[i][0x1F] = 1;
    }
    b.story[0][0] = 0xFF;
    b.story[7][0x76] = 2;
    b.units[15].marker_393c = 1;
    b.infantry_records[0][0] = 0;
    b.infantry_records[0][8] = 1;
    b.infantry_records[0][0xC] = 8;
    if (salvage_run(&b, 1u << 0, SEED, "C5", &sres)) return 1;
    if (check(sres.refusals == 1 && sres.grants == 0 && sres.draws == 2,
              "v45 C5 refusal exit")) return 1;

    /* C6: story[src][0x1F]==0 refuses (third clause) unless maxTech>=4. */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
        memset(b.story[i], 0x50, BATTLE_STORY_STRIDE);
        b.story[i][0] = 0x4C;
        b.story[i][0x20] = 1;
    }
    b.story[0][0] = 0xFF;
    b.story[7][0x1F] = 0;
    b.units[15].marker_393c = 1;
    b.infantry_records[0][0] = 0;
    b.infantry_records[0][8] = 1;
    b.infantry_records[0][0xC] = 8;
    if (salvage_run(&b, 1u << 0, SEED, "C6", &sres)) return 1;
    if (check(sres.refusals == 1 && sres.grants == 0,
              "v45 C6 C743 zero refusal")) return 1;

    /* C7: no destination after a grant fills the last empty slot; with one
     * marker left the next record is prompted (080E [bp-12h]=1 path). */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
        memset(b.story[i], 0x50, BATTLE_STORY_STRIDE);
        b.story[i][0] = 0x4C;
        b.story[i][0x1F] = 1;
        b.story[i][0x20] = 1;
    }
    b.story[0][0] = 0xFF;
    b.units[12].marker_393c = 1;
    b.units[13].marker_393c = 1;
    b.units[14].marker_393c = 1;
    for (i = 0; i < 3; i++) {
        b.infantry_records[i][0] = 0;
        b.infantry_records[i][8] = 1;
        b.infantry_records[i][0xC] = 8;
    }
    b.infantry_records[0][9] = 0;
    if (salvage_run(&b, 0x3u, SEED, "C7", &sres)) return 1;
    if (check(sres.grants == 1 && sres.no_destination == 1 &&
              sres.draws == 4 && sres.records_processed == 3,
              "v45 C7 no destination next record")) return 1;
    /* C7b: no marker left -> exit immediately after the no-dst attempt. */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
        memset(b.story[i], 0x50, BATTLE_STORY_STRIDE);
        b.story[i][0] = 0x4C;
        b.story[i][0x1F] = 1;
        b.story[i][0x20] = 1;
    }
    b.story[0][0] = 0xFF;
    b.units[12].marker_393c = 1;
    b.units[13].marker_393c = 1;
    for (i = 0; i < 2; i++) {
        b.infantry_records[i][0] = 0;
        b.infantry_records[i][8] = 1;
        b.infantry_records[i][0xC] = 8;
    }
    if (salvage_run(&b, 0x3u, SEED, "C7b", &sres)) return 1;
    if (check(sres.grants == 1 && sres.no_destination == 1 &&
              sres.draws == 4 && sres.records_processed == 2,
              "v45 C7b no destination exit")) return 1;

    /* C8 (no-marker scan guard) is NOT reachable through the gated entry:
     * the gate requires a nonzero 393C/3954 marker and every scan is entered
     * with at least one marker still set (a scan that clears the last one
     * exits instead of retrying). The guard is defensive HARNESS only. */

    /* C9: source 8..11 reads the HARNESS staging (story_hi[0] = CB0C
     * visibility area). Gate marker 15, marker 8; seed [0,0,1] gives
     * k=0 so the scan finds marker 8 first. */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
        memset(b.story[i], 0x60, BATTLE_STORY_STRIDE);
        b.story[i][0] = 0x4C;
        b.story[i][0x1F] = 1;
        b.story[i][0x20] = 1;
    }
    b.story[0][0] = 0xFF;
    memset(b.story_hi[0], 0x70, BATTLE_STORY_STRIDE);
    b.story_hi[0][0x1F] = 1;
    b.units[8].marker_393c = 1;
    b.units[15].marker_393c = 1;
    b.infantry_records[0][0] = 0;
    b.infantry_records[0][8] = 1;
    b.infantry_records[0][0xC] = 8;
    b.wreck_type[8] = 0x4C;
    if (salvage_run(&b, 1u << 0, SEED_B, "C9", &sres)) return 1;
    {
        int okcopy = 1;
        if (sres.grant_list_len != 1 || sres.grant_list[0].src != 8)
            return s45_fail("C9 src 8", "C9");
        for (i = 1; i < BATTLE_STORY_STRIDE; i++) {
            if (i == 0x75 || i == 0x76 || i == 0x79)
                continue; /* overwritten after the copy */
            if (b.story[0][i] != b.story_hi[0][i]) {
                okcopy = 0;
                break;
            }
        }
        if (check(okcopy, "v45 C9 story_hi staging")) return 1;
    }

    /* C10 twin determinism on an identical staged state. */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
        memset(b.story[i], 0x33, BATTLE_STORY_STRIDE);
        b.story[i][0] = 0x4C;
        b.story[i][0x1F] = 1;
        b.story[i][0x20] = 1;
    }
    b.story[0][0] = 0xFF;
    b.units[12].marker_393c = 1;
    b.units[13].marker_393c = 1;
    b.infantry_records[0][0] = 0;
    b.infantry_records[0][8] = 1;
    b.infantry_records[0][0xC] = 8;
    memcpy(&b2, &b, sizeof b2);
    {
        u8 rng2[3];
        memcpy(rng, SEED, 3);
        memcpy(rng2, SEED, 3);
        if (check(battle_salvage_wrecks(&b, rng, NULL, NULL, &sres) == 1 &&
                  battle_salvage_wrecks(&b2, rng2, NULL, NULL, &sres2) == 1,
                  "v45 C10 twin calls")) return 1;
        if (check(memcmp(&b, &b2, sizeof b) == 0 &&
                  memcmp(&sres, &sres2, sizeof sres) == 0 &&
                  memcmp(rng, rng2, 3) == 0,
                  "v45 C10 twin deterministic")) return 1;
    }

    /* ================= (D) 094B weapons flag ================= */
    /* D1: flag off. Two 3954 markers: 2 draws (4,141), sum 7+16 = 23,
     * RNG end 81 0C 09. */
    battle_init(&b);
    b.units[16].marker_393c = 1;
    b.units[18].marker_393c = 1;
    memcpy(rng, SEED, 3);
    if (check(battle_pocket_loot(&b, rng, &loot) == 1, "v45 D1 loot")) return 1;
    if (check(loot.gate == 1 && loot.count == 2 && loot.draws == 2 &&
              loot.sum == 23 && b.credits == 23,
              "v45 D1 cash pin")) return 1;
    if (check(rng[0] == 0x81 && rng[1] == 0x0C && rng[2] == 0x09,
              "v45 D1 rng end")) return 1;
    if (check(loot.weapons_flag == 0, "v45 D1 weapons flag off")) return 1;
    /* D2: same cash pins with the weapons flag on (story[0][0xB] != 0). */
    battle_init(&b);
    b.units[16].marker_393c = 1;
    b.units[18].marker_393c = 1;
    b.story[0][0xB] = 0x20;
    memcpy(rng, SEED, 3);
    if (check(battle_pocket_loot(&b, rng, &loot) == 1, "v45 D2 loot")) return 1;
    if (check(loot.gate == 1 && loot.count == 2 && loot.draws == 2 &&
              loot.sum == 23 && loot.weapons_flag == 1,
              "v45 D2 cash pin unchanged, flag on")) return 1;
    if (check(rng[0] == 0x81 && rng[1] == 0x0C && rng[2] == 0x09,
              "v45 D2 rng end unchanged")) return 1;
    /* D3: literal C6EB+0x11*slot walk: story[0][0xB+0x11*(slot-4)] crosses
     * into story[1][5] at slot 11; story[slot-4][0xB] is NOT the source. */
    battle_init(&b);
    for (i = 0; i < 8; i++)
        b.units[16 + i].marker_393c = 1;
    b.story[0][0xB] = 1;
    b.story[0][0x1C] = 2;
    b.story[0][0x2D] = 3;
    b.story[0][0x3E] = 4;
    b.story[0][0x4F] = 5;
    b.story[0][0x60] = 6;
    b.story[0][0x71] = 7;
    b.story[1][0x05] = 8;
    b.story[1][0x0B] = 0xAA; /* audit shortcut would read this for slot 5 */
    memcpy(rng, SEED, 3);
    if (check(battle_pocket_loot(&b, rng, &loot) == 1, "v45 D3 loot")) return 1;
    if (check(loot.count == 8 && loot.draws == 8 && loot.sum == 70 &&
              loot.weapons_flag == 1, "v45 D3 counts")) return 1;
    if (check(rng[0] == 0xBA && rng[1] == 0x02 && rng[2] == 0x40,
              "v45 D3 8-draw rng end")) return 1;
    for (i = 0; i < 8; i++)
        if (check(loot.c6eb_bytes[i] == (u8)(i + 1),
                  "v45 D3 C6EB literal walk")) return 1;

    /* ================= (E) 15E6 ================= */
    /* E1: <=1 occupied writes record0 +0xB (C61F) literally, even when the
     * only occupied record is not 0. */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    b.infantry_records[3][0] = 0;
    b.infantry_records[3][0xB] = 0x44;
    battle_weapon_swap_15e6(&b, 7, NULL, NULL, &wsw);
    if (check(wsw.occupied_count == 1 && b.infantry_records[0][0xB] == 7 &&
              b.infantry_records[3][0xB] == 0x44,
              "v45 E1 single occupied -> C61F literal")) return 1;
    /* E2: multi-unit chain with duplicate and cancel. */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    b.infantry_records[0][0] = 1; b.infantry_records[0][0xB] = 1;
    b.infantry_records[2][0] = 1; b.infantry_records[2][0xB] = 2;
    b.infantry_records[5][0] = 1; b.infantry_records[5][0xB] = 3;
    memset(&slog, 0, sizeof slog);
    slog.sel_seq[0] = 1; /* record 2, old == arg -> duplicate */
    slog.sel_seq[1] = 0; /* record 0 */
    slog.sel_seq[2] = 2; /* record 5 */
    slog.sel_seq[3] = 3; /* == count -> cancel */
    battle_weapon_swap_15e6(&b, 2, s45_swap_cb, &slog, &wsw);
    if (check(wsw.occupied_count == 3 && slog.menus == 4 &&
              wsw.swaps == 3 && wsw.duplicates == 1 &&
              wsw.chain_len == 3 && wsw.chain[0] == 2 && wsw.chain[1] == 0 &&
              wsw.chain[2] == 5 && wsw.arg_out == 3 && wsw.cancelled == 1,
              "v45 E2 chain/duplicate/cancel")) return 1;
    if (check(b.infantry_records[0][0xB] == 2 &&
              b.infantry_records[2][0xB] == 2 &&
              b.infantry_records[5][0xB] == 1,
              "v45 E2 swapped record values")) return 1;
    if (check(slog.menu_count[0] == 3 && slog.menu_arg[0] == 2 &&
              slog.menu_occ[0][0] == 0 && slog.menu_occ[0][1] == 2 &&
              slog.menu_occ[0][2] == 5 && slog.menu_weapons[0][0] == 1 &&
              slog.menu_weapons[0][1] == 2 && slog.menu_weapons[0][2] == 3,
              "v45 E2 menu ctx")) return 1;
    /* E3: arg 0 is a no-op; NULL menu callback cancels. */
    battle_weapon_swap_15e6(&b, 0, NULL, NULL, &wsw);
    if (check(wsw.swaps == 0 && wsw.arg_out == 0, "v45 E3 arg0 noop")) return 1;
    battle_weapon_swap_15e6(&b, 5, NULL, NULL, &wsw);
    if (check(wsw.cancelled == 1 && wsw.arg_out == 5,
              "v45 E3 NULL menu cancels")) return 1;

    /* ================= (F) 094B swap tail ================= */
    /* F1: C625 != FF -> 15E6 per 395C marker slot. */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    b.infantry_records[1][0] = 1; /* C625 */
    b.infantry_records[0][0] = 0;
    b.infantry_records[2][0] = 0;
    b.infantry_records[0][0xB] = 0x0B;
    b.infantry_records[8][0xB] = 4;
    b.infantry_records[9][0xB] = 6;
    b.units[16].marker_393c = 1;
    b.units[17].marker_393c = 1;
    loot.gate = 1;
    loot.weapons_flag = 1;
    memset(&slog, 0, sizeof slog);
    for (i = 0; i < 8; i++)
        slog.sel_seq[i] = 8; /* cancel every menu */
    if (check(battle_loot_apply_swaps(&b, &loot, s45_swap_cb, &slog, &lsw) == 1,
              "v45 F1 swaps ran")) return 1;
    if (check(lsw.slots == 2 && lsw.calls_15e6 == 2 && lsw.asks == 0 &&
              slog.menus == 2 && slog.menu_arg[0] == 4 && slog.menu_arg[1] == 6 &&
              slog.menu_count[0] == 3 && slog.menu_count[1] == 3,
              "v45 F1 15E6 calls")) return 1;
    /* F2: C625 == FF -> interactive compare; zero candidate skipped. */
    battle_init(&b);
    memset(b.infantry_records, 0xFF, sizeof b.infantry_records);
    b.infantry_records[1][0] = 0xFF;
    b.infantry_records[0][0xB] = 3;
    b.infantry_records[8][0xB] = 5;
    b.infantry_records[9][0xB] = 0;
    b.units[16].marker_393c = 1;
    b.units[17].marker_393c = 1;
    memset(&slog, 0, sizeof slog);
    slog.ask_yes = 1;
    if (check(battle_loot_apply_swaps(&b, &loot, s45_swap_cb, &slog, &lsw) == 1,
              "v45 F2 swaps ran")) return 1;
    if (check(lsw.asks == 1 && lsw.yes_count == 1 &&
              b.infantry_records[0][0xB] == 5 && slog.asks == 1,
              "v45 F2 ask yes")) return 1;
    /* F3: no swap pass without gate or weapons flag. */
    loot.gate = 0;
    loot.weapons_flag = 1;
    if (check(battle_loot_apply_swaps(&b, &loot, NULL, NULL, &lsw) == 0 &&
              lsw.ran == 0, "v45 F3 gate gate")) return 1;
    loot.gate = 1;
    loot.weapons_flag = 0;
    if (check(battle_loot_apply_swaps(&b, &loot, NULL, NULL, &lsw) == 0,
              "v45 F3 flag gate")) return 1;

    /* ================= (G) file-backed GAME5 vector ================= */
    {
        u8 *raw = (u8 *)malloc(SAVEGAME_TOTAL);
        size_t len = 0;
        SaveGame sg;
        static const u8 want[8] = { 0x20, 0x00, 0xFF, 0x22,
                                    0x22, 0x02, 0xFF, 0x4E };
        if (!raw || !world_read_file("original/saves/GAME5", raw,
                                     SAVEGAME_TOTAL, &len)) {
            free(raw);
            selftest_skip("L-AI-3b2 GAME5 C6EB vector", "original/saves/GAME5");
        } else {
            const u8 *p;
            if (check(len == SAVEGAME_TOTAL && savegame_parse(raw, len, &sg),
                      "v45 G GAME5 parses")) {
                free(raw);
                return 1;
            }
            free(raw);
            battle_init(&b);
            for (i = 0; i < BATTLE_INFANTRY_RECORDS; i++) {
                p = savegame_unit_record(&sg, i);
                if (!p) return s45_fail("GAME5 record", "G");
                memcpy(b.infantry_records[i], p, BATTLE_INFANTRY_STRIDE);
            }
            for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
                p = savegame_story_slot(&sg, i);
                if (!p) return s45_fail("GAME5 story", "G");
                memcpy(b.story[i], p, BATTLE_STORY_STRIDE);
            }
            for (i = 0; i < 8; i++)
                b.units[16 + i].marker_393c = 1;
            memcpy(rng, SEED, 3);
            if (check(battle_pocket_loot(&b, rng, &loot) == 1,
                      "v45 G GAME5 loot")) return 1;
            if (check(memcmp(loot.c6eb_bytes, want, 8) == 0,
                      "v45 G GAME5 literal C6EB bytes")) return 1;
            if (check(loot.weapons_flag == 1 && loot.count == 8 &&
                      loot.draws == 8, "v45 G GAME5 flag/count")) return 1;
            memset(&slog, 0, sizeof slog);
            for (i = 0; i < 8; i++)
                slog.sel_seq[i] = 8;
            if (check(battle_loot_apply_swaps(&b, &loot, s45_swap_cb, &slog,
                                             &lsw) == 1,
                      "v45 G GAME5 swaps")) return 1;
            if (check(lsw.calls_15e6 == 8 && lsw.asks == 0,
                      "v45 G GAME5 C625!=FF 15E6 x8")) return 1;
        }
    }

    return 0;
}

/* Crafted ANM image for the in-code vectors: 0x33 header with per-frame
 * delay-code bytes `codes`, delay table all 1, global multiplier `mult`,
 * then `data`. Returns the total image length. */
static size_t anm_craft(u8 *img, const char *codes, u8 mult,
                       const u8 *data, size_t data_len)
{
    size_t i;
    memset(img, 0, ANM_HEADER_BYTES);
    for (i = 0; codes[i] != '\0' && i < ANM_HEADER_SLOTS; i++)
        img[i] = (u8)codes[i];
    for (i = 0; i < ANM_DELAY_CODES; i++)
        img[0x20 + i] = 1;
    img[0x32] = mult;
    if (data && data_len)
        memcpy(img + ANM_HEADER_BYTES, data, data_len);
    return ANM_HEADER_BYTES + data_len;
}

/* Extended-count run: control 0, big-endian count, one data byte. */
static size_t anm_put_ext(u8 *d, unsigned count, u8 v)
{
    d[0] = 0x00;
    d[1] = (u8)(count >> 8);
    d[2] = (u8)count;
    d[3] = v;
    return 4;
}

/* --- Group 43: M1.1 ANM decoder/player ---------------------------------
 * Exact fn207F_23EC per-frame XOR-delta RLE, the 0800:48B7/1AFD player
 * timing and the verified O15 placement (window 4: 88x88 at (8,8)).
 * Data expectations come from an INDEPENDENT Python reference decoder
 * written from the Reko ASM of 207F:23EC (not from this C code): per-file
 * frame count, FNV-1a over the concatenated running frames, and the stream
 * end offset. In-code vectors below use crafted streams. */
static int selftest_anm(void)
{
    /* Independent reference: frames, FNV-1a of all decoded frames, end. */
    static const struct {
        int frames;
        u32 stream_fnv;
        size_t end;
    } REF[ANM_FILE_COUNT] = {
        { 18, 0x226C1535u, 0x138C }, { 14, 0xCC674120u, 0x16D8 },
        { 29, 0xFD8FDB2Eu, 0x18D3 }, { 12, 0x0ED66E87u, 0x1A8B },
        { 13, 0x2EF7B375u, 0x1141 }, {  8, 0xE09AF6A3u, 0x1A3E },
        { 31, 0x64A82F74u, 0x0CE1 }, {  6, 0xADA10E7Eu, 0x1ABD },
        {  3, 0x50ED0458u, 0x0845 }, { 12, 0x033EA8A5u, 0x3EA0 },
        {  5, 0x39634424u, 0x17F0 }, {  6, 0x237B4E1Fu, 0x0DA4 },
        { 11, 0xE6910087u, 0x1C0B }, {  3, 0x56C13B91u, 0x144B },
        {  9, 0xF49ECBDDu, 0x133F }, {  6, 0x29132665u, 0x31D8 },
        {  7, 0x4FBA4165u, 0x2028 }, {  1, 0x5E17696Eu, 0x0C74 },
        {  1, 0xD88D7AFDu, 0x0D5A }, {  1, 0xF097FFFAu, 0x0ED2 },
        {  1, 0x7A08F228u, 0x0C1C }, {  1, 0x9FFC7A11u, 0x0C91 }
    };
    /* docs/formats/anm-format.md "Frames" column (corrected 2026-12-22):
     * complete/playable frames = leading nonzero header-byte run = player
     * frames. The old table was run+1 (counted an attempted trailing frame). */
    static const int DOC_FRAMES[ANM_FILE_COUNT] = {
        18, 14, 29, 12, 13, 8, 31, 6, 3, 12, 5, 6, 11, 3, 9, 6, 7,
        1, 1, 1, 1, 1
    };
    static const u32 O15_FRAME_FNV[6] = {
        0xEB75A3A3u, 0x3730B70Fu, 0x9E1FD873u,
        0x01713B2Fu, 0xB45117FFu, 0x9D81C397u
    };
    static const u32 O15_FB_FNV[6] = {
        0xEC7E19DAu, 0x59695752u, 0x0700883Au,
        0x74F4E6B2u, 0xF7590032u, 0xB61BCA3Au
    };
    static u8 filebuf[65536];
    static u8 fb[SCREEN_N];
    static AnmPlayer player;
    AnmFile f;
    int i;

    /* --- (A) shipped O0..O21: exact stream counts, bytes and header --- */
    for (i = 0; i < ANM_FILE_COUNT; i++) {
        char rel[40];
        FILE *fp;
        size_t n, total = 0, consumed = 0;
        int frames = 0, hdr = 0, k, delays_ok = 1;
        u32 h = 0x811c9dc5u;
        AnmStream st;
        snprintf(rel, sizeof rel, "original/anm/O%d.ANM", i);
        fp = open_repo_file(rel);
        if (!fp) {
            selftest_skip("anm O0..O21 decode/player", rel);
            continue;
        }
        n = fread(filebuf, 1, sizeof filebuf, fp);
        fclose(fp);
        if (check(anm_parse(&f, filebuf, n) == 1, "anm: parse"))
            return 1;
        anm_stream_init(&st, &f);
        while (anm_stream_next(&st, &consumed)) {
            size_t q;
            for (q = 0; q < ANM_FRAME_BYTES; q++)
                h = (h ^ st.frame[q]) * 0x01000193u;
            total += consumed;
            frames++;
        }
        if (check(frames == REF[i].frames,
                  "anm: stream frame count vs independent reference"))
            return 1;
        if (check(h == REF[i].stream_fnv,
                  "anm: stream FNV vs independent reference"))
            return 1;
        if (check(total + ANM_HEADER_BYTES == REF[i].end,
                  "anm: consumed bytes end at the last complete frame"))
            return 1;
        if (check(anm_stream_frames(&f) == frames,
                  "anm: stream_frames matches the walk"))
            return 1;
        if (check(anm_play_frames(&f) == frames,
                  "anm: player shows every complete frame"))
            return 1;
        while (hdr < ANM_HEADER_SLOTS && f.data[hdr] != 0)
            hdr++;
        if (check(hdr == frames,
                  "anm: leading nonzero header run == stream frames"))
            return 1;
        if (check(DOC_FRAMES[i] == frames,
                  "anm: docs table matches complete/playable frames"))
            return 1;
        for (k = 0; k < frames; k++) {
            int d = anm_frame_delay(&f, k);
            if (d < 0 || d > 225)
                delays_ok = 0;
        }
        if (check(delays_ok, "anm: per-frame delay range"))
            return 1;
    }

    /* --- (B) O15: placement, per-frame hashes, 6-frame play, 146 retraces --- */
    {
        FILE *fp = open_repo_file("original/anm/O15.ANM");
        if (!fp) {
            selftest_skip("anm O15 frames/timing/placement",
                          "original/anm/O15.ANM");
        } else {
            size_t n = fread(filebuf, 1, sizeof filebuf, fp);
            AnmTiming tm;
            fclose(fp);
            if (check(anm_parse(&f, filebuf, n) == 1, "anm: O15 parse"))
                return 1;
            anm_clip_timing(&f, 15, 0, &tm);
            if (check(tm.passes == 1 && tm.frames == 6 &&
                      tm.frame_retraces == 36 && tm.pre_retraces == 50 &&
                      tm.post_retraces == 60 && tm.total_retraces == 146,
                      "anm: O15 timing 6x6 + 50 pre + 60 post = 146"))
                return 1;
            for (i = 0; i < 6; i++)
                if (check(anm_frame_delay(&f, i) == 6,
                          "anm: O15 per-frame delay 6"))
                    return 1;
            if (check(anm_player_start(&player, &f, 15, 0, 0, 0) == 1,
                      "anm: O15 player start"))
                return 1;
            memset(fb, 0, sizeof fb);
            {
                int ticks = 0, ready = 0, done = 0;
                while (!done && ticks < 1000) {
                    AnmTick t = anm_player_tick(&player);
                    ticks++;
                    if (t.frames_ready) {
                        ready += t.frames_ready;
                        if (check(ready <= 6 &&
                                  s_fnv(player.display, ANM_FRAME_BYTES) ==
                                      O15_FRAME_FNV[ready - 1],
                                  "anm: O15 frame FNV"))
                            return 1;
                        if (check(anm_player_draw(&player, fb, SCREEN_W,
                                                  SCREEN_H) ==
                                      ANM_FRAME_W * ANM_FRAME_H,
                                  "anm: O15 draw 88x88 pixels"))
                            return 1;
                        if (check(s_fnv(fb, SCREEN_N) == O15_FB_FNV[ready - 1],
                                  "anm: O15 framebuffer FNV at (8,8)"))
                            return 1;
                    }
                    done = t.done;
                }
                if (check(ticks == 146 && done && ready == 6,
                          "anm: O15 player 146 retraces / 6 frames"))
                    return 1;
            }
            if (check(player.retraces == 146, "anm: O15 retrace counter"))
                return 1;
            {
                AnmStream st;
                anm_stream_init(&st, &f);
                if (check(anm_stream_next(&st, NULL) == 1,
                          "anm: O15 frame 0 decode"))
                    return 1;
                for (i = 0; i < 16; i++)
                    if (check(st.frame[i] == 0x77,
                              "anm: O15 frame 0 first bytes 0x77"))
                        return 1;
            }
        }
    }

    /* --- (C) flag byte 0x32 is not a gate (O0 0x07 vs O21 0x00) --- */
    {
        FILE *fp = open_repo_file("original/anm/O0.ANM");
        if (!fp) {
            selftest_skip("anm O0/O21 flag handling", "original/anm/O0.ANM");
        } else {
            size_t n = fread(filebuf, 1, sizeof filebuf, fp);
            fclose(fp);
            if (check(anm_parse(&f, filebuf, n) == 1, "anm: O0 parse"))
                return 1;
            if (check(f.data[0x32] == 7 && anm_stream_frames(&f) >= 1 &&
                      anm_frame_delay(&f, 0) == 5,
                      "anm: O0 multiplier 7, frame 0 delay 5"))
                return 1;
            fp = open_repo_file("original/anm/O21.ANM");
            if (!fp) {
                selftest_skip("anm O0/O21 flag handling",
                              "original/anm/O21.ANM");
            } else {
                n = fread(filebuf, 1, sizeof filebuf, fp);
                fclose(fp);
                if (check(anm_parse(&f, filebuf, n) == 1, "anm: O21 parse"))
                    return 1;
                if (check(f.data[0x32] == 0 && anm_stream_frames(&f) == 1 &&
                          anm_play_frames(&f) == 1 && anm_frame_delay(&f, 0) == 0,
                          "anm: O21 multiplier 0 still decodes/plays"))
                    return 1;
                if (check(anm_play_gate(21, 0, 0xFFFF, 0xFFFF) == 1,
                          "anm: O21 play gate (index > 7)"))
                    return 1;
            }
        }
    }

    /* --- (D) window 4 descriptor is the verified O15 draw rect --- */
    {
        TextWindowTable twt;
        TextWindow w;
        text_descriptors_defaults(&twt);
        if (check(text_window_select(&twt, &w, ANM_WINDOW_ID) == 1 &&
                  w.left_x == 1 && w.top_y == 1 && w.width == 0x0B &&
                  w.height == 0x0B,
                  "anm: window 4 descriptor (1,1,11,11)"))
            return 1;
        if (check(ANM_DRAW_X == (int)w.left_x * 8 &&
                  ANM_DRAW_Y == (int)w.top_y * 8 &&
                  ANM_FRAME_W == (int)w.width * 8 &&
                  ANM_FRAME_H == (int)w.height * 8,
                  "anm: O15 draw rect 88x88 at (8,8)"))
            return 1;
    }

    /* --- (E) in-code crafted streams --- */
    {
        u8 *img = filebuf;
        u8 *dat = filebuf + 4096;   /* data area, far from the header copy */
        u8 px[ANM_FRAME_W * ANM_FRAME_H];
        AnmStream st;
        size_t len, clen, dl;

        /* literal run + running XOR delta across two frames */
        dl = 0;
        dat[dl++] = 0x02; dat[dl++] = 0x11; dat[dl++] = 0x22;
        dl += anm_put_ext(dat + dl, ANM_FRAME_BYTES - 2, 0x33);
        dat[dl++] = 0x01; dat[dl++] = 0x44;
        dl += anm_put_ext(dat + dl, ANM_FRAME_BYTES - 1, 0x00);
        len = anm_craft(img, "A", 4, dat, dl);
        if (check(anm_parse(&f, img, len) == 1, "anm: craft parse"))
            return 1;
        anm_stream_init(&st, &f);
        if (check(anm_stream_next(&st, &clen) == 1 &&
                  clen == 7, "anm: literal consumed"))
            return 1;
        if (check(st.frame[0] == 0x11 && st.frame[1] == 0x22 &&
                  st.frame[2] == 0x33 &&
                  st.frame[ANM_FRAME_BYTES - 1] == 0x33,
                  "anm: literal run fills the frame"))
            return 1;
        if (check(anm_stream_next(&st, &clen) == 1 && clen == 6,
                  "anm: delta frame consumed"))
            return 1;
        if (check(st.frame[0] == 0x55 && st.frame[1] == 0x22,
                  "anm: XOR delta accumulates across frames"))
            return 1;

        /* extended count is BIG-endian (mov ax,[si]; xchg al,ah) */
        dl = 0;
        dl += anm_put_ext(dat + dl, 0x0100, 0xAA);
        dl += anm_put_ext(dat + dl, ANM_FRAME_BYTES - 0x100, 0xBB);
        len = anm_craft(img, "A", 4, dat, dl);
        if (check(anm_parse(&f, img, len) == 1, "anm: BE parse"))
            return 1;
        anm_stream_init(&st, &f);
        if (check(anm_stream_next(&st, NULL) == 1,
                  "anm: BE frame decode"))
            return 1;
        if (check(st.frame[0] == 0xAA && st.frame[0xFF] == 0xAA &&
                  st.frame[0x100] == 0xBB,
                  "anm: extended count 0x0100 big-endian"))
            return 1;

        /* negative control byte = repeat */
        dl = 0;
        dat[dl++] = 0x80; dat[dl++] = 0xCC;
        dl += anm_put_ext(dat + dl, ANM_FRAME_BYTES - 128, 0xDD);
        len = anm_craft(img, "A", 4, dat, dl);
        if (check(anm_parse(&f, img, len) == 1, "anm: repeat parse"))
            return 1;
        anm_stream_init(&st, &f);
        if (check(anm_stream_next(&st, NULL) == 1,
                  "anm: repeat frame decode"))
            return 1;
        if (check(st.frame[0] == 0xCC && st.frame[127] == 0xCC &&
                  st.frame[128] == 0xDD,
                  "anm: negative count repeats 128"))
            return 1;

        /* extended count 0 is the 16-bit `loop` wrap (0x10000 writes) */
        dat[0] = 0x00; dat[1] = 0x00; dat[2] = 0x00; dat[3] = 0xEE;
        len = anm_craft(img, "A", 4, dat, 4);
        if (check(anm_parse(&f, img, len) == 1, "anm: zero-count parse"))
            return 1;
        anm_stream_init(&st, &f);
        if (check(anm_stream_next(&st, &clen) == 1 && clen == 4,
                  "anm: zero count consumed 4"))
            return 1;
        if (check(st.frame[0] == 0xEE &&
                  st.frame[ANM_FRAME_BYTES - 1] == 0xEE,
                  "anm: zero count loops 0x10000"))
            return 1;

        /* a run longer than the frame is truncated at 0xF20; the leftover
         * run is discarded and the next frame starts at the data byte + 1 */
        dat[0] = 0x00; dat[1] = 0x0F; dat[2] = 0x00; dat[3] = 0x11;
        dat[4] = 0x00; dat[5] = 0x00; dat[6] = 0xFF; dat[7] = 0x22;
        dat[8] = 0x00; dat[9] = 0x0F; dat[10] = 0x20; dat[11] = 0x33;
        len = anm_craft(img, "A", 4, dat, 12);
        if (check(anm_parse(&f, img, len) == 1, "anm: boundary parse"))
            return 1;
        anm_stream_init(&st, &f);
        if (check(anm_stream_next(&st, &clen) == 1 && clen == 8,
                  "anm: truncated run consumed to data byte"))
            return 1;
        if (check(st.frame[0xF1F] == 0x22 &&
                  anm_stream_next(&st, NULL) == 1 &&
                  st.frame[0] == 0x22 && st.frame[0xF1F] == 0x11,
                  "anm: leftover run discarded"))
            return 1;

        /* truncation: incomplete literal run */
        dat[0] = 0x02; dat[1] = 0x11;
        len = anm_craft(img, "A", 4, dat, 2);
        if (check(anm_parse(&f, img, len) == 1, "anm: trunc parse"))
            return 1;
        anm_stream_init(&st, &f);
        if (check(anm_stream_next(&st, &clen) == 0 && clen == 2,
                  "anm: truncated stream reports consumed 2"))
            return 1;

        /* nibble -> pixel, high nibble first */
        memset(filebuf, 0, ANM_FRAME_BYTES);
        filebuf[0] = 0x5A;
        filebuf[1] = 0x0F;
        anm_frame_pixels(filebuf, px);
        if (check(px[0] == 5 && px[1] == 0x0A && px[2] == 0 &&
                  px[3] == 0x0F, "anm: nibble -> pixel"))
            return 1;

        /* draw placement + clipping */
        memset(filebuf, 0, ANM_FRAME_BYTES);
        filebuf[0] = 0x12;
        memset(fb, 0, sizeof fb);
        if (check(anm_draw_frame(fb, SCREEN_W, SCREEN_H, filebuf, 8, 8) ==
                      ANM_FRAME_W * ANM_FRAME_H, "anm: draw full count"))
            return 1;
        if (check(fb[8 * SCREEN_W + 8] == 1 && fb[8 * SCREEN_W + 9] == 2 &&
                  fb[9 * SCREEN_W + 8] == 0, "anm: draw placement"))
            return 1;
        if (check(anm_draw_frame(fb, SCREEN_W, SCREEN_H, filebuf, 318, 198)
                      == 4, "anm: clip bottom-right 2x2"))
            return 1;
        if (check(anm_draw_frame(fb, SCREEN_W, SCREEN_H, filebuf, -86, -86)
                      == 4, "anm: clip top-left 2x2"))
            return 1;
        if (check(anm_draw_frame(fb, SCREEN_W, SCREEN_H, filebuf, -87, -87)
                      == 1, "anm: clip top-left 1x1"))
            return 1;
        if (check(anm_draw_frame(fb, SCREEN_W, SCREEN_H, filebuf, 320, 0)
                      == 0 &&
                  anm_draw_frame(fb, SCREEN_W, SCREEN_H, filebuf, 0, 200)
                      == 0, "anm: fully off-screen draws nothing"))
            return 1;

        /* delay formula: ((table[hdr-'A'] * 0x32) * 3) >> 2 */
        len = anm_craft(img, "ABC", 8, NULL, 0);
        img[0x20] = 1; img[0x21] = 4; img[0x22] = 20;
        if (check(anm_parse(&f, img, len) == 1, "anm: delay parse"))
            return 1;
        if (check(anm_frame_delay(&f, 0) == 6 &&
                  anm_frame_delay(&f, 1) == 24 &&
                  anm_frame_delay(&f, 2) == 120,
                  "anm: delay formula"))
            return 1;

        /* header-stop rule: 1 + run of nonzero hdr[1..] */
        len = anm_craft(img, "AB", 4, NULL, 0);
        if (check(anm_parse(&f, img, len) == 1 && anm_play_frames(&f) == 2,
                  "anm: play frames AB = 2"))
            return 1;
        len = anm_craft(img, "A", 4, NULL, 0);
        if (check(anm_parse(&f, img, len) == 1 && anm_play_frames(&f) == 1,
                  "anm: play frames A = 1"))
            return 1;
        len = anm_craft(img, "", 4, NULL, 0);
        if (check(anm_parse(&f, img, len) == 1 && anm_play_frames(&f) == 1,
                  "anm: play frames empty = 1 (hdr[0] never checked)"))
            return 1;
        memset(img, 'A', ANM_HEADER_BYTES);
        memset(img + 0x20, 1, ANM_DELAY_CODES);
        img[0x32] = 4;
        if (check(anm_parse(&f, img, ANM_HEADER_BYTES + 1) == 1 &&
                  anm_play_frames(&f) == ANM_HEADER_SLOTS,
                  "anm: play frames caps at 32"))
            return 1;

        /* clip timing (crafted 2-frame clip, delays 6 + 24) */
        len = anm_craft(img, "AB", 8, NULL, 0);
        img[0x20] = 1; img[0x21] = 4;
        if (check(anm_parse(&f, img, len) == 1, "anm: timing parse"))
            return 1;
        {
            AnmTiming tm;
            anm_clip_timing(&f, 0, 0, &tm);
            if (check(tm.passes == 1 && tm.frames == 2 &&
                      tm.frame_retraces == 30 && tm.pre_retraces == 50 &&
                      tm.post_retraces == 60 && tm.total_retraces == 140,
                      "anm: timing index 0 mode 0"))
                return 1;
            anm_clip_timing(&f, 8, 0, &tm);
            if (check(tm.passes == 7 && tm.pre_retraces == 0 &&
                      tm.total_retraces == 7 * 30 + 60,
                      "anm: timing index 8 repeats 7 passes, no pre"))
                return 1;
            anm_clip_timing(&f, 0, 1, &tm);
            if (check(tm.post_retraces == 0 && tm.total_retraces == 80,
                      "anm: timing mode 1 has no post delay"))
                return 1;
        }

        /* play gate: one draw already taken by the caller */
        if (check(anm_play_gate(1, 0, 0xFFFF, 0xFFFF) == 0 &&
                  anm_play_gate(1, 0, 0x0002, 0x0001) == 1 &&
                  anm_play_gate(1, 2, 0xFFFF, 0xFFFF) == 1,
                  "anm: gate rng/mode 2"))
            return 1;
        if (check(anm_play_gate(0, 0, 0xFFFF, 0xFFFF) == 1 &&
                  anm_play_gate(2, 0, 0xFFFF, 0xFFFF) == 1 &&
                  anm_play_gate(6, 0, 0xFFFF, 0xFFFF) == 1 &&
                  anm_play_gate(7, 0, 0xFFFF, 0xFFFF) == 0 &&
                  anm_play_gate(8, 0, 0xFFFF, 0xFFFF) == 1 &&
                  anm_play_gate(15, 0, 0xFFFF, 0xFFFF) == 1,
                  "anm: gate index rules"))
            return 1;
        if (check(anm_play_gate(0x10, 0, 0xFFFF, 0xFFFF) == 0 &&
                  anm_play_gate(0x10, 0, 0, 0xFFFF) == 1 &&
                  anm_play_gate(0x10, 2, 0xFFFF, 0xFFFF) == 1,
                  "anm: gate index 0x10 keeps the rng flag"))
            return 1;

        /* player state machine on a crafted 2-frame clip:
         * ticks == retraces, one frame per delay, done at the last retrace */
        dl = 0;
        dl += anm_put_ext(dat + dl, ANM_FRAME_BYTES, 0x10);
        dl += anm_put_ext(dat + dl, ANM_FRAME_BYTES, 0x20);
        len = anm_craft(img, "AB", 8, dat, dl);
        img[0x20] = 1; img[0x21] = 4;
        if (check(anm_parse(&f, img, len) == 1, "anm: player parse"))
            return 1;
        if (check(anm_player_start(&player, &f, 0, 0, 0, 0) == 1,
                  "anm: player start"))
            return 1;
        {
            int ticks = 0, ready = 0, done = 0;
            while (!done && ticks < 1000) {
                AnmTick t = anm_player_tick(&player);
                ticks++;
                ready += t.frames_ready;
                done = t.done;
            }
            if (check(ticks == 140 && done && ready == 2 &&
                      player.retraces == 140,
                      "anm: player 140 retraces, 2 frames"))
                return 1;
        }
        /* gate skip: no frames, no retraces, immediately done */
        if (check(anm_player_start(&player, &f, 1, 0, 0xFFFF, 0xFFFF) == 0 &&
                  player.done == 1 &&
                  anm_player_tick(&player).done == 1 &&
                  player.retraces == 0,
                  "anm: gated-off player is done with 0 retraces"))
            return 1;
        /* index 8 pass repeat: 7 passes of the same 2 frames */
        if (check(anm_player_start(&player, &f, 8, 0, 0, 0) == 1,
                  "anm: player index 8 start"))
            return 1;
        {
            int ticks = 0, done = 0;
            while (!done && ticks < 2000) {
                done = anm_player_tick(&player).done;
                ticks++;
            }
            if (check(ticks == 7 * 30 + 60 && done,
                      "anm: index 8 repeats 7 passes"))
                return 1;
        }

        /* invalid / missing handling */
        if (check(anm_parse(NULL, img, 100) == 0 &&
                  anm_parse(&f, NULL, 100) == 0 &&
                  anm_parse(&f, img, ANM_HEADER_BYTES - 1) == 0,
                  "anm: parse rejects NULL/short"))
            return 1;
        if (check(anm_load_index(&f, -1, img, 65536) == 0 &&
                  anm_load_index(&f, ANM_FILE_COUNT, img, 65536) == 0 &&
                  anm_load_index(&f, 0, img, 16) == 0,
                  "anm: load rejects bad index/too-small cap"))
            return 1;
        if (check(anm_stream_frames(NULL) == 0 &&
                  anm_play_frames(NULL) == 0 &&
                  anm_frame_delay(NULL, 0) == 0 &&
                  anm_frame_delay(&f, -1) == 0 &&
                  anm_frame_delay(&f, ANM_HEADER_SLOTS) == 0,
                  "anm: NULL/range guards"))
            return 1;
        if (check(anm_player_start(NULL, &f, 0, 0, 0, 0) == 0 &&
                  anm_player_tick(NULL).done == 1 &&
                  anm_player_draw(NULL, fb, SCREEN_W, SCREEN_H) == 0 &&
                  anm_draw_frame(NULL, SCREEN_W, SCREEN_H, fb, 0, 0) == 0,
                  "anm: player NULL guards"))
            return 1;
    }
    return 0;
}

/* --- Group 44: M1.2/M1.3 title/boot presentation + startup prompts -----
 * Driven through startup.c exactly like the SDL driver: keys and retraces
 * are fed explicitly, the text engine draws into the shared g_fb. The
 * no-data half runs the whole state machine with a synthetic MAP1-shaped
 * WorldMap and a synthetic 8x8 font whose glyph row 0 is the character
 * code, so printed rows can be decoded back to exact strings without any
 * original file. The data half compares the decoded INFOCOM/BTTITLE/
 * border/TINYLAND/atlas/SIF/O15 images and the full RNG/state sequence.
 * Canonical layout/provenance: docs/engine/main-loop.md (2026-12-22
 * boot/title and prompt audits) and startup.h. */

#define T44_PROMPT_ROWS 18
static const char *const T44_PROMPT_LINES[T44_PROMPT_ROWS] = {
    "\"BattleTech\" is a",
    "registered trademark of",
    "FASA corporation,  (C)",
    "1988 and is used under",
    "exclusive license.",
    "",
    "Board game, design,",
    "characters and universe",
    "(C) 1988 FASA.",
    "",
    "Computer program (C) 1988",
    "Infocom, Inc.",
    "",
    "Computer program by",
    "Westwood Associates.",
    "",
    "Is this your first time",
    "playing BattleTech?"
};
static const u8 T44_DITHER16[16] = {
    0x04, 0x8D, 0x58, 0x90, 0xB0, 0x28, 0xF5, 0xB8,
    0xD9, 0xE7, 0x65, 0x9F, 0x15, 0x3E, 0xF7, 0xAB
};
static const u8 T44_AFTER_RESTART[3] = { 0x2A, 0xD1, 0xC0 };
static const u8 T44_AFTER_MAP[3]     = { 0x54, 0xC0, 0xA8 };
static const u8 T44_RNG_END[3]       = { 0xAA, 0x81, 0x50 };

/* Synthetic glyphs: row 0 = character code, other rows are filler. */
static void t44_font(void)
{
    u8 t[FONT_TABLE_SIZE];
    int ch, row;
    memset(t, 0, sizeof t);
    for (ch = 0; ch < 128; ch++) {
        t[ch * 8] = (u8)ch;
        for (row = 1; row < 8; row++)
            t[ch * 8 + row] = (u8)(0xA0 | (ch >> 4));
    }
    font_table_set(t);
}

/* Decode one 8x8 text cell from row 0 (the synthetic glyph's identifier).
 * The colour pair is recovered from the pixels: 0x0E present = selected /
 * XOR-highlighted cell (bit = pixel != 0x0E), else normal fg15/bg0 cell
 * (bit = pixel == 0x0F). A cell with no lit pixels is a blank. */
static void t44_cell(int col, int row, u8 *out)
{
    int x, ch = 0, selected = 0, any = 0;
    u8 pix[8];
    for (x = 0; x < 8; x++) {
        pix[x] = g_fb[(size_t)(row * 8) * SCREEN_W + (size_t)col * 8 + x];
        if (pix[x] != 0) any = 1;
        if (pix[x] == 0x0E) selected = 1;
    }
    if (!any) { *out = 0; return; }
    for (x = 0; x < 8; x++) {
        int bit = selected ? (pix[x] != 0x0E) : (pix[x] == 15);
        ch = (ch << 1) | bit;
    }
    *out = (u8)ch;
}

/* Exact string of text cells [x0,x1) on screen row `row`, trailing spaces
 * trimmed. */
static void t44_text(int x0, int x1, int row, char *out, size_t cap)
{
    int col, n = 0;
    if (!out || cap == 0)
        return;
    for (col = x0; col < x1 && (size_t)n + 1u < cap; col++) {
        u8 ch;
        t44_cell(col, row, &ch);
        out[n++] = ch ? (char)ch : ' ';
    }
    while (n > 0 && out[n - 1] == ' ')
        n--;
    out[n] = '\0';
}

static int t44_text_eq(int x0, int x1, int row, const char *want)
{
    char got[64];
    t44_text(x0, x1, row, got, sizeof got);
    return strcmp(got, want) == 0;
}

static int t44_count_color(int x0, int y0, int x1, int y1, u8 color)
{
    int x, y, n = 0;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
            if (g_fb[(size_t)y * SCREEN_W + x] == color)
                n++;
    return n;
}

static void t44_cell_save(int col, int row, u8 out[64])
{
    int x, y;
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++)
            out[y * 8 + x] = g_fb[(size_t)(row * 8 + y) * SCREEN_W +
                                  (size_t)col * 8 + x];
}

static int t44_cell_same(int col, int row, const u8 in[64])
{
    int x, y;
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++)
            if (g_fb[(size_t)(row * 8 + y) * SCREEN_W +
                     (size_t)col * 8 + x] != in[y * 8 + x])
                return 0;
    return 1;
}

/* Synthetic MAP1-shaped map: 8x8 tiles, eight defined building slots. */
static void t44_map(WorldMap *m, u8 *tiles)
{
    int i;
    memset(m, 0, sizeof *m);
    m->width = 8;
    m->height = 8;
    m->tiles = tiles;
    m->tile_count = 64;
    memset(tiles, 0, 64);
    for (i = 0; i < 8; i++) {
        m->tail8[i] = (u8)i;
        m->building_x[i] = (u16)(0x100 + i * 8);
        m->building_y[i] = (u16)(0x80 + i * 4);
    }
    m->slot_map[0] = 0;
}

static int t44_rng_is(const GameState *st, u8 a, u8 b, u8 c)
{
    return st->rng_s0 == a && st->rng_s1 == b && st->rng_s2 == c;
}

typedef struct {
    int calls;
    int last_slot;
    int result;
} T44Load;

static int t44_load_cb(void *user, int slot)
{
    T44Load *l = (T44Load *)user;
    l->calls++;
    l->last_slot = slot;
    return l->result;
}

typedef struct {
    int starts;
    int stops;
    int last_count;
} T44Music;

static void t44_music_cb(void *user, const StartupTone *tones, int count)
{
    T44Music *m = (T44Music *)user;
    (void)tones;
    m->starts++;
    m->last_count = count;
}

static void t44_music_stop_cb(void *user)
{
    ((T44Music *)user)->stops++;
}

static int t44_have(const char *rel)
{
    static u8 probe[65536];
    size_t len = 0;
    return world_read_file(rel, probe, sizeof probe, &len);
}

static void t44_start(Startup *s, GameState *gs, BldState *bs, WorldMap *m)
{
    (void)startup_init(s, gs, bs);
    startup_set_map(s, m);
    startup_set_gate_458c(s, 0);
}

/* INFOCOM key + music key: reaches the first-time prompt. */
static void t44_to_prompt(Startup *s)
{
    (void)startup_key(s, KEY_ENTER);
    startup_present(s);
    (void)startup_key(s, KEY_ENTER);
}

static int selftest_startup_title(void)
{
    static Startup s;
    static GameState ga, gb;
    static BldState ba, bb;
    static LoopWorldRuntime rt2;
    static WorldMap smap;
    static u8 stiles[64];
    static u8 probe[65536];
    static u8 exe[0x40000];
    static u8 nib[ASSET_FULL];
    static u8 px[SCREEN_N];
    static u8 scratch[SCREEN_N];
    static u8 anmbuf[65536];
    static u8 corner[64];
    T44Load load;
    T44Music music;
    AnmFile af;
    AnmStream ast;
    size_t len = 0, consumed;
    int bad = 0, i, rem;

    t44_font();
    t44_map(&smap, stiles);

    /* --- 0D27:0207 INFOCOM countdown (pure). --- */
    rem = STARTUP_INFOCOM_RETRACES;
    bad |= check(!startup_info_com_wait(&rem, 699, 0) && rem == 1,
                 "startup: 699 of 700 waits");
    bad |= check(startup_info_com_wait(&rem, 1, 0) && rem == 0,
                 "startup: 700th retrace ends INFOCOM");
    rem = STARTUP_INFOCOM_RETRACES;
    bad |= check(startup_info_com_wait(&rem, 10, 1) && rem == 0,
                 "startup: key skips INFOCOM");
    rem = STARTUP_INFOCOM_RETRACES;
    bad |= check(!startup_info_com_wait(&rem, 0, 0) && rem == 700,
                 "startup: zero retraces no-op");
    bad |= check(startup_info_com_wait(NULL, 1, 0) == 1,
                 "startup: NULL countdown guard");

    /* --- No-data full branch: title dither, 4DC7/2DA8, prompt. --- */
    t44_start(&s, &ga, &ba, &smap);
    bad |= check(startup_phase(&s) == STARTUP_PHASE_INFOCOM,
                 "startup: begins at INFOCOM");
    (void)startup_key(&s, KEY_ENTER);
    bad |= check(startup_phase(&s) == STARTUP_PHASE_MUSIC_WAIT,
                 "startup: INFOCOM key -> title/music");
    bad |= check(s.rt.rng_draws == 256,
                 "startup: title dither exactly 256 draws");
    bad |= check(s_fnv(s.rt.dither, LOOP_WORLD_DITHER_BYTES) == 0xC4701A84u,
                 "startup: dither FNV C4701A84");
    bad |= check(memcmp(s.rt.dither, T44_DITHER16, sizeof T44_DITHER16) == 0,
                 "startup: dither first 16 bytes");
    (void)startup_key(&s, KEY_ENTER);
    bad |= check(startup_phase(&s) == STARTUP_PHASE_PROMPT_FIRST,
                 "startup: music key -> first-time prompt");
    bad |= check(s.rt.rng_draws == 272 && t44_rng_is(&ga, 0x54, 0xC0, 0xA8),
                 "startup: 4DC7+2DA8 end 54 C0 A8 (272 draws)");
    bad |= check(memcmp(s.rt.rng_after_restart, T44_AFTER_RESTART, 3) == 0,
                 "startup: 4DC7 end state 2A D1 C0");
    bad |= check(memcmp(s.rt.rng_after_map, T44_AFTER_MAP, 3) == 0,
                 "startup: 2DA8 end state 54 C0 A8");
    bad |= check(s.win.left_x == 14 && s.win.top_y == 1 &&
                 s.win.width == 25 && s.win.height == 23,
                 "startup: window 6 descriptor (14,1,25,23)");
    for (i = 0; i < T44_PROMPT_ROWS; i++)
        bad |= check(t44_text_eq(14, 39, 1 + i, T44_PROMPT_LINES[i]),
                     "startup: window 6 exact 18-row wrap");
    bad |= check(s.first_text_cur_x == 19 && s.first_text_cur_y == 17,
                 "startup: cursor after DS:0C0D (19,17)");
    bad |= check(s.win.cur_x == 6 && s.win.cur_y == 18,
                 "startup: first prompt cursor (6,18)");
    bad |= check(t44_text_eq(14, 39, 19, "Yes No"),
                 "startup: Yes/No at relative row 18");
    bad |= check(t44_count_color(14 * 8, 19 * 8, 15 * 8, 20 * 8, 0x0E) > 0,
                 "startup: default Yes highlighted");
    bad |= check(t44_count_color(18 * 8, 19 * 8, 19 * 8, 20 * 8, 0x0E) == 0,
                 "startup: No not highlighted");
    (void)startup_key(&s, KEY_RIGHT);
    bad |= check(t44_count_color(14 * 8, 19 * 8, 15 * 8, 20 * 8, 0x0E) == 0 &&
                 t44_count_color(18 * 8, 19 * 8, 19 * 8, 20 * 8, 0x0E) > 0,
                 "startup: Right selects No");
    (void)startup_key(&s, KEY_ENTER);   /* confirm No */
    bad |= check(startup_phase(&s) == STARTUP_PHASE_PROMPT_LOAD,
                 "startup: No -> load-old-game question");
    bad |= check(t44_text_eq(14, 39, 19, "You can load a previously") &&
                 t44_text_eq(14, 39, 20, "saved game, or start a") &&
                 t44_text_eq(14, 39, 21, "new game.  Do you want to") &&
                 t44_text_eq(14, 39, 22, "load an old game?"),
                 "startup: load question rows 19-22");
    bad |= check(t44_text_eq(14, 39, 23, "Yes No"),
                 "startup: second Yes/No at relative row 22");
    bad |= check(s.load_text_cur_x == 17 && s.load_text_cur_y == 22,
                 "startup: cursor after DS:0C39 (17,22)");
    bad |= check(s.win.cur_y == 22,
                 "startup: second prompt cursor row 22 (second scroll)");

    /* --- Load menu 0800:32B3: window 3, menu 0x28, bar, keys. --- */
    t44_cell_save(0, 12, corner);   /* frame-0 corner cell if 0004(0) ran */
    (void)startup_key(&s, KEY_ENTER);   /* Yes -> load menu */
    bad |= check(startup_phase(&s) == STARTUP_PHASE_LOAD_MENU,
                 "startup: load-menu phase");
    bad |= check(t44_cell_same(0, 12, corner),
                 "startup: load menu draws no frame (no 0004(0))");
    bad |= check(s.win.left_x == 1 && s.win.top_y == 13 &&
                 s.win.width == 11 && s.win.height == 11,
                 "startup: window 3 descriptor (1,13,11,11)");
    bad |= check(t44_text_eq(1, 12, 13, "Load Game:") &&
                 t44_text_eq(1, 12, 14, "One") &&
                 t44_text_eq(1, 12, 15, "Two") &&
                 t44_text_eq(1, 12, 16, "Three") &&
                 t44_text_eq(1, 12, 17, "Four") &&
                 t44_text_eq(1, 12, 18, "Five") &&
                 t44_text_eq(1, 12, 19, "Six") &&
                 t44_text_eq(1, 12, 20, "Cancel"),
                 "startup: DS:05C7 rows 13-20");
    bad |= check(s.menu.rec.y_off == 1 && s.menu.rec.width == 11 &&
                 s.menu.rec.rows == 7 && s.menu.rec.colour == 0x0E,
                 "startup: menu 0x28 y_off/width/rows/colour");
    bad |= check(t44_count_color(8, 112, 96, 120, 0x0E) > 0 &&
                 t44_count_color(8, 120, 96, 128, 0x0E) == 0,
                 "startup: highlight bar y112..119 (One)");
    (void)startup_key(&s, KEY_DOWN);
    bad |= check(s.menu.selection == 1 &&
                 t44_count_color(8, 112, 96, 120, 0x0E) == 0 &&
                 t44_count_color(8, 120, 96, 128, 0x0E) > 0,
                 "startup: Down -> bar y120..127");
    (void)startup_key(&s, KEY_UP);
    bad |= check(s.menu.selection == 0, "startup: Up -> One");
    (void)startup_key(&s, KEY_UP);
    bad |= check(s.menu.selection == 6 &&
                 t44_count_color(8, 160, 96, 168, 0x0E) > 0,
                 "startup: Up wraps to Cancel (header not selectable)");
    (void)startup_key(&s, KEY_DOWN);
    bad |= check(s.menu.selection == 0, "startup: Down wraps to One");
    {
        u16 sel = s.menu.selection;
        memcpy(scratch, g_fb, SCREEN_N);
        (void)startup_key(&s, 0x1B);
        bad |= check(s.menu.selection == sel &&
                     memcmp(scratch, g_fb, SCREEN_N) == 0,
                     "startup: ESC ignored in load menu");
    }
    memset(&load, 0, sizeof load);
    startup_set_load_cb(&s, t44_load_cb, &load);
    (void)startup_key(&s, KEY_DOWN);    /* selection 1 */
    (void)startup_key(&s, KEY_ENTER);   /* slot 1, callback says 0 */
    bad |= check(load.calls == 1 && load.last_slot == 1 &&
                 s.load_attempts == 1 && s.load_handled == 0 &&
                 startup_phase(&s) == STARTUP_PHASE_LOAD_MENU,
                 "startup: unhandled slot stays in menu (no fake load)");
    {
        TextMenuRecord rec;
        bad |= check(text_menu_read(&s.table, 0x28, &rec) &&
                     rec.selection == 1,
                     "startup: menu 0x28 confirm writes selection back");
    }
    (void)startup_key(&s, KEY_UP);      /* back to One */
    (void)startup_key(&s, KEY_ENTER);   /* slot 0, callback says 0 */
    bad |= check(load.calls == 2 && load.last_slot == 0 &&
                 s.load_attempts == 2,
                 "startup: second slot selection reaches callback");
    load.result = 1;
    (void)startup_key(&s, KEY_ENTER);
    bad |= check(load.calls == 3 && s.load_handled == 1 &&
                 s.loaded_from_save == 1 &&
                 startup_phase(&s) == STARTUP_PHASE_NEW_GAME,
                 "startup: handled slot -> O15 hand-off");

    /* --- Cancel row -> 35AD -> new game. --- */
    t44_start(&s, &ga, &ba, &smap);
    t44_to_prompt(&s);
    (void)startup_key(&s, KEY_NO);      /* first-time No */
    (void)startup_key(&s, KEY_ENTER);   /* load question Yes */
    for (i = 0; i < 6; i++)
        (void)startup_key(&s, KEY_DOWN);
    bad |= check(s.menu.selection == 6, "startup: Cancel selected");
    (void)startup_key(&s, KEY_ENTER);
    bad |= check(s.load_choice == 6 && s.cancel_tail == 1 &&
                 startup_phase(&s) == STARTUP_PHASE_NEW_GAME,
                 "startup: Cancel -> 35AD tail -> new game");

    /* --- Full-flow state/RNG equality with loop_new_game_state. --- */
    t44_start(&s, &ga, &ba, &smap);
    t44_to_prompt(&s);
    (void)startup_key(&s, KEY_ENTER);   /* first-time Yes -> O15 */
    bad |= check(startup_phase(&s) == STARTUP_PHASE_NEW_GAME,
                 "startup: Yes -> O15 phase");
    bad |= check(s.rt.rng_draws == 273 && t44_rng_is(&ga, 0xAA, 0x81, 0x50),
                 "startup: O15 entry draw -> AA 81 50 (273 draws)");
    bad |= check(memcmp(s.rt.rng_end, T44_RNG_END, 3) == 0,
                 "startup: final roller snapshot AA 81 50");
    bad |= check(loop_new_game_state(&gb, &bb, &smap, &rt2),
                 "startup: twin loop_new_game_state");
    /* 0800:50C8 stages [4FBC] 0 then 1 on the title path; slice 1A's
     * loop_new_game_state documents w4FBC as unstaged, so align the twin
     * for this one boot-presentation byte before comparing. */
    bad |= check(ga.w4FBC == 1, "startup: 50C8 stages w4FBC = 1");
    gb.w4FBC = ga.w4FBC;
    bad |= check(memcmp(&ga, &gb, sizeof ga) == 0,
                 "startup: GameState identical to loop_new_game_state");
    bad |= check(memcmp(&ba, &bb, sizeof ba) == 0,
                 "startup: BldState identical to loop_new_game_state");
    bad |= check(memcmp(&s.rt, &rt2, sizeof rt2) == 0,
                 "startup: RNG/runtime identical to loop_new_game_state");
    bad |= check(ga.cursor_x == 0xC45 && ga.cursor_y == 0xC019,
                 "startup: cursor C45/C019");

    /* --- 458C gate: nonzero skips the prompts. --- */
    t44_start(&s, &ga, &ba, &smap);
    startup_set_gate_458c(&s, 1);
    (void)startup_key(&s, KEY_ENTER);   /* title */
    (void)startup_key(&s, KEY_ENTER);   /* branch */
    bad |= check(startup_phase(&s) == STARTUP_PHASE_NEW_GAME,
                 "startup: 458C gate skips prompts");
    loop_set_quiz_ui_flags(0, 0);

    /* --- Data: exact palette sources (2FE8 -> EXE 0x2B280). --- */
    if (!world_read_file("original/exe/UNBTECH.exe", exe, sizeof exe, &len)) {
        selftest_skip("startup palette sources", "original/exe/UNBTECH.exe");
    } else {
        static const u16 OFF[3] = { 0x000, 0x130, 0x230 };
        for (i = 0; i < 3; i++) {
            u8 a[16];
            bad |= check(startup_palette_source(OFF[i], a) &&
                         memcmp(exe + 0x2B280 + OFF[i], a, 16) == 0,
                         "startup: 2FE8 palette bytes match EXE");
        }
        {
            u8 a[16], map[16];
            bad |= check(startup_palette_source(0, a), "startup: palette 0");
            startup_palette_map(a, map);
            /* 00 00 02 03 04 09 06 07 08 01 0A 0B 0C 0D 0E 0F
             * -> >7 adds 8: 5->0x11 -> index 9, 8->0x10 -> index 8,
             * 9->0x11 -> index 1 (HARNESS DAC fold). */
            bad |= check(map[0] == 0 && map[5] == 9 && map[8] == 8 &&
                         map[9] == 1 && map[15] == 15,
                         "startup: 1F3D:0525 attribute mapping");
            bad |= check(startup_palette_source(0x777, a) == 0,
                         "startup: palette source range guard");
        }
    }

    /* --- Data: INFOCOM screen + exact 700-retrace/key-skip waits. --- */
    if (!t44_have("original/cmp/INFOCOM.CMP")) {
        selftest_skip("startup INFOCOM screen", "original/cmp/INFOCOM.CMP");
    } else {
        t44_start(&s, &ga, &ba, &smap);
        bad |= check(startup_palette_attrs(&s) != NULL &&
                     startup_palette_source(0x000, px) &&
                     memcmp(startup_palette_attrs(&s), px, 16) == 0,
                     "startup: INFOCOM palette 2FE8:0 (1F3D:0525; 0x230 is 00D1 CGA table)");
        if (world_read_file("original/cmp/INFOCOM.CMP", probe,
                            sizeof probe, &len) &&
            render_icn_load(probe, len, nib)) {
            scene_unpack(nib, px);
            bad |= check(memcmp(s.info_com_px, px, SCREEN_N) == 0 &&
                         s_fnv(px, SCREEN_N) == 0x251046CEu,
                         "startup: INFOCOM full 320x200 decode");
        } else {
            bad |= check(0, "startup: INFOCOM decode");
        }
        startup_tick(&s, 699);
        bad |= check(startup_phase(&s) == STARTUP_PHASE_INFOCOM,
                     "startup: 699 retraces keep INFOCOM");
        startup_tick(&s, 1);
        bad |= check(startup_phase(&s) == STARTUP_PHASE_MUSIC_WAIT,
                     "startup: 700 retraces end INFOCOM");
        t44_start(&s, &ga, &ba, &smap);
        (void)startup_key(&s, KEY_ENTER);
        bad |= check(s.info_com_left == 0 &&
                     startup_phase(&s) == STARTUP_PHASE_MUSIC_WAIT,
                     "startup: key skips INFOCOM");
    }

    /* --- Data: BTTITLE + border + TINYLAND + MECHSHAP + atlas. --- */
    if (!t44_have("original/cmp/BTTITLE.CMP") ||
        !t44_have("original/cmp/BTBORDER.CMP") ||
        !t44_have("original/cmp/TINYLAND.CMP") ||
        !t44_have("original/cmp/MECHSHAP.CMP") ||
        !t44_have("original/icn/ANIMATE.ICN") ||
        !t44_have("original/icn/BTTLTECH.ICN")) {
        selftest_skip("startup title assets", "original/cmp/BTTITLE.CMP");
    } else {
        t44_start(&s, &ga, &ba, &smap);
        (void)startup_key(&s, KEY_ENTER);
        if (world_read_file("original/cmp/BTTITLE.CMP", probe,
                            sizeof probe, &len) &&
            render_icn_load(probe, len, nib)) {
            scene_unpack(nib, px);
            bad |= check(memcmp(s.title_px, px, SCREEN_N) == 0 &&
                         s_fnv(px, SCREEN_N) == 0x38464BE9u,
                         "startup: BTTITLE full 320x200 decode");
        } else {
            bad |= check(0, "startup: BTTITLE decode");
        }
        bad |= check(s_fnv(s.border_cells, BORDER_CELL_PAGE_BYTES) ==
                     0x014F3F93u, "startup: BTBORDER 8x8 cells");
        bad |= check(s_fnv(s.tinyland_cells, sizeof s.tinyland_cells) ==
                     0xB0E2BB09u, "startup: TINYLAND 0x42 cells");
        bad |= check(s.mechshap_ranges == STARTUP_MECHSHAP_RANGES &&
                     s.mechshap_ids == STARTUP_MECHSHAP_IDS &&
                     s.mechshap[0].id_first == 0 &&
                     s.mechshap[0].id_last == 0x0B &&
                     s.mechshap[0].cols == 3 && s.mechshap[0].rows == 24 &&
                     s.mechshap[STARTUP_MECHSHAP_RANGES - 1].id_first == 0x176 &&
                     s.mechshap[STARTUP_MECHSHAP_RANGES - 1].id_last == 0x177 &&
                     s.mechshap[STARTUP_MECHSHAP_RANGES - 1].cols == 2 &&
                     s.mechshap[STARTUP_MECHSHAP_RANGES - 1].rows == 11,
                     "startup: MECHSHAP 27 range descriptors (376 ids)");
        bad |= check(s.animate_fnv == 0xE5423B21u,
                     "startup: ANIMATE.ICN decode");
        bad |= check(s.a400_nib_fnv == 0xC3537AD1u,
                     "startup: BTTLTECH.ICN decode");
        bad |= check(s.rt.rng_draws == 256 &&
                     s_fnv(s.rt.dither, LOOP_WORLD_DITHER_BYTES) == 0xC4701A84u,
                     "startup: title dither after asset setup");
        {
            u8 a[16];
            bad |= check(startup_palette_source(0x000, a) &&
                         memcmp(startup_palette_attrs(&s), a, 16) == 0,
                         "startup: title/prompt palette stays 2FE8:0 (0x130 is 00D1 CGA table)");
        }
    }

    /* --- Data: WWOODBT.SIF parse + music wait key/end. --- */
    if (!t44_have("original/other/WWOODBT.SIF")) {
        selftest_skip("startup title music", "original/other/WWOODBT.SIF");
    } else {
        u8 ev[STARTUP_SIF_MAX_EVENTS];
        StartupTone tones[16];
        if (world_read_file("original/other/WWOODBT.SIF", probe,
                            sizeof probe, &len)) {
            int cnt = startup_sif_parse(probe, len, ev, STARTUP_SIF_MAX_EVENTS);
            bad |= check(cnt == 4352 && s_fnv(ev, 4352) == 0xBF4A0E9Fu,
                         "startup: SIF 4352 events FNV BF4A0E9F");
            bad |= check(ev[0] == 0x80 && ev[3] == 0x4C,
                         "startup: SIF first events");
            bad |= check(startup_note_hz(0x80) == 0 &&
                         startup_note_hz(0x4C) == 1318,
                         "startup: SIF note Hz (204B:0121 table)");
            bad |= check(startup_sif_tones(ev, 16, tones, 16) == 16 &&
                         tones[0].hz == 0 && tones[3].hz == 1318 &&
                         tones[3].ms == 220,
                         "startup: SIF tone expansion (4 IRQ ticks)");
        }
        memset(&music, 0, sizeof music);
        t44_start(&s, &ga, &ba, &smap);
        startup_set_music_cb(&s, t44_music_cb, t44_music_stop_cb, &music);
        (void)startup_key(&s, KEY_ENTER);
        bad |= check(s.sif_events == 4352 && music.starts == 1 &&
                     music.last_count == 4352,
                     "startup: music starts with 4352 tones");
        startup_tick(&s, 1000000);
        bad |= check(s.attract_count == 1 && music.stops == 1 &&
                     startup_phase(&s) == STARTUP_PHASE_ATTRACT,
                     "startup: music end -> attract (DEMOFILE HARNESS)");
        startup_tick(&s, 1);
        bad |= check(startup_phase(&s) == STARTUP_PHASE_MUSIC_WAIT &&
                     music.starts == 2,
                     "startup: attract restarts title music");
        (void)startup_key(&s, KEY_ENTER);
        bad |= check(music.stops == 2 &&
                     startup_phase(&s) == STARTUP_PHASE_PROMPT_FIRST,
                     "startup: key stops music and opens prompt");
    }

    /* --- Data: full O15 presentation (6 frames, 146 retraces, 8,8). --- */
    if (!t44_have("original/anm/O15.ANM") ||
        !t44_have("original/mtp/MAP1.MTP")) {
        selftest_skip("startup O15 presentation", "original/anm/O15.ANM");
    } else {
        memset(scratch, 0, sizeof scratch);
        t44_start(&s, &ga, &ba, NULL);
        (void)startup_key(&s, KEY_ENTER);
        (void)startup_key(&s, KEY_ENTER);
        bad |= check(startup_phase(&s) == STARTUP_PHASE_PROMPT_FIRST,
                     "startup: MAP1 staged before prompt");
        (void)startup_key(&s, KEY_ENTER);
        bad |= check(s.anm_started == 1 &&
                     s.rt.rng_draws == 273 &&
                     t44_rng_is(&ga, 0xAA, 0x81, 0x50),
                     "startup: O15 starts after one draw");
        startup_tick(&s, 145);
        bad |= check(!startup_done(&s),
                     "startup: O15 still running at retrace 145");
        startup_tick(&s, 1);
        bad |= check(startup_done(&s) && s.anm_frames == 6 &&
                     s.anm_retraces == 146,
                     "startup: O15 6 frames / 146 retraces");
        startup_present(&s);
        if (anm_load_index(&af, 15, anmbuf, sizeof anmbuf)) {
            int k, mism = 0, x, y;
            anm_stream_init(&ast, &af);
            for (k = 0; k < 6; k++)
                (void)anm_stream_next(&ast, &consumed);
            (void)anm_draw_frame(scratch, SCREEN_W, SCREEN_H, ast.frame,
                                 ANM_DRAW_X, ANM_DRAW_Y);
            for (y = 0; y < ANM_FRAME_H; y++)
                for (x = 0; x < ANM_FRAME_W; x++)
                    if (scratch[(size_t)(ANM_DRAW_Y + y) * SCREEN_W +
                                ANM_DRAW_X + x] !=
                        g_fb[(size_t)(ANM_DRAW_Y + y) * SCREEN_W +
                             ANM_DRAW_X + x])
                        mism++;
            bad |= check(mism == 0,
                         "startup: O15 final frame drawn at (8,8)");
        } else {
            selftest_skip("startup O15 reference", "original/anm/O15.ANM");
        }
    }

    return bad;
}

/* --- M1.4 live save/load: HARNESS (not ported behavior) ------------------
 * Maps the verified C614..D557 body + cursor footer onto GameState/BldState
 * and back (saveload.h). Synthetic containers pin every mapping, the
 * unknown-byte preservation and the no-mutation-on-failure rule; the six
 * original saves are loaded through the real slot path and must capture
 * back byte-identically. The last data block drives the real title flow
 * (No -> load question Yes -> load menu -> Five/GAME5 -> O15 -> loop
 * hand-off) on MAP1. */

static u8 sl8(const u8 *body, u16 ds)
{
    return body[ds - SAVEGAME_DS_BASE];
}

static u16 sl16(const u8 *body, u16 ds)
{
    return (u16)((u16)sl8(body, ds) | ((u16)sl8(body, (u16)(ds + 1)) << 8));
}

static u32 sl32(const u8 *body, u16 ds)
{
    return (u32)sl16(body, ds) | ((u32)sl16(body, (u16)(ds + 2)) << 16);
}

/* Every mapped C field must equal the raw container bytes. */
static int sl_verify_state(const SaveGame *sg, const GameState *gs,
                           const BldState *bs)
{
    const u8 *b = sg->body;
    const u8 *st = savegame_state_block(sg);
    const u8 *arr[SAVEGAME_MARKER_ARRAYS];
    static const u16 MK[SAVEGAME_MARKER_ARRAYS] = {
        SAVEGAME_DS_MARKER_ID, SAVEGAME_DS_MARKER_HI,
        SAVEGAME_DS_MARKER_X, SAVEGAME_DS_MARKER_Y
    };
    int i, bad = 0;

    bad |= check(memcmp(bs->units, b + sg_off(SAVEGAME_DS_UNITS),
                        SAVEGAME_UNITS * SAVEGAME_UNIT_STRIDE) == 0,
                 "save-live: units C614..C723");
    for (i = 0; i < (int)SAVEGAME_STORY_SLOTS; i++)
        bad |= check(memcmp(bs->room.story[i],
                            b + sg_off(SAVEGAME_DS_STORY) +
                                (size_t)i * SAVEGAME_STORY_STRIDE,
                            SAVEGAME_STORY_STRIDE) == 0,
                     "save-live: story slots C724..CB0B");
    bad |= check(memcmp(bs->state, st, SAVEGAME_STATE_BYTES) == 0,
                 "save-live: D30C state block");
    for (i = 0; i < (int)BLD_POS_RECS; i++) {
        u16 base = (u16)(SAVEGAME_DS_SHARED +
                        (unsigned)i * SAVEGAME_SHARED_STRIDE);
        bad |= check(bs->pos_rec[i].x == sl16(b, base) &&
                     bs->pos_rec[i].y == sl16(b, (u16)(base + 2)) &&
                     bs->pos_rec[i].w4 == sl16(b, (u16)(base + 4)) &&
                     bs->pos_rec[i].w6 == sl16(b, (u16)(base + 6)) &&
                     bs->pos_rec[i].b8 == sl8(b, (u16)(base + 8)) &&
                     bs->pos_rec[i].b9 == sl8(b, (u16)(base + 9)),
                     "save-live: D390 row fields");
    }
    bad |= check(gs->credits == sl32(b, SAVEGAME_DS_CREDITS) &&
                 bs->credits == gs->credits, "save-live: D370 credits");
    for (i = 0; i < (int)SAVEGAME_HOLDINGS_COUNT; i++)
        bad |= check(gs->holdings[i] ==
                     sl32(b, (u16)(SAVEGAME_DS_HOLDINGS + 4 * i)),
                     "save-live: D374/D378/D37C holdings");
    bad |= check(bs->training_complete == sl8(b, SAVEGAME_DS_TRAINING) &&
                 bs->milestone == sl8(b, SAVEGAME_DS_MILESTONE),
                 "save-live: D450/D451 flags");
    for (i = 0; i < (int)BLD_ACTIVE_STORY; i++)
        bad |= check(bs->room.stored[i] ==
                     sl8(b, (u16)(SAVEGAME_DS_PARTY + i)),
                     "save-live: D452 stored party");
    bad |= check(bs->unit_id_counter == sl8(b, SAVEGAME_DS_UNIT_ID),
                 "save-live: D456 unit id");
    arr[0] = bs->d457; arr[1] = bs->d497;
    arr[2] = bs->d4d7; arr[3] = bs->d517;
    for (i = 0; i < (int)SAVEGAME_MARKER_ARRAYS; i++)
        bad |= check(memcmp(arr[i], b + sg_off(MK[i]),
                            SAVEGAME_MARKER_COUNT) == 0,
                     "save-live: D457/D497/D4D7/D517 markers");
    bad |= check(bs->d557 == sl8(b, SAVEGAME_DS_MARKER_IDX),
                 "save-live: D557 marker index");
    bad |= check(gs->cursor_x == sg->cursor_x &&
                 gs->cursor_y == sg->cursor_y &&
                 bs->cursor_x == sg->cursor_x &&
                 bs->cursor_y == sg->cursor_y,
                 "save-live: cursor footer A44B/A44D");
    bad |= check(gs->econ_gate == st[0x04] && gs->timer_d == st[0x14] &&
                 gs->timer_e == st[0x15] && gs->timer_f == st[0x16] &&
                 gs->econ_cycle == st[0x17] && gs->timer_c == st[0x1D] &&
                 gs->rng_mask == st[0x24] && gs->cooldown_a == st[0x29] &&
                 gs->allow_thr_lo == st[0x33] &&
                 gs->allow_thr_hi == st[0x34] &&
                 gs->timer_b_gate == st[0x37] &&
                 gs->timer_b_lo == st[0x38] && gs->timer_b_hi == st[0x39] &&
                 gs->starmap_flag == st[0x3A],
                 "save-live: D30C -> GameState aliases");
    bad |= check(bs->pos_4004[4] == sg->cursor_x &&
                 bs->pos_4036[4] == sg->cursor_y &&
                 bs->pos_406a[4] == 1,
                 "save-live: 051B party record 0 staged at cursor");
    return bad;
}

static int selftest_save_live(void)
{
    static SaveGame sg, cap, want;
    static u8 raw[SAVEGAME_TOTAL];
    static u8 out[SAVEGAME_TOTAL];
    static GameState ga, gsnap;
    static BldState ba, bsnap;
    static const char TMP[] = "btech-c-save-selftest.tmp";
    size_t len;
    int i, j, bad = 0;

    /* --- No-data A: synthetic body -> apply -> capture identity. --- */
    saveload_session_reset();
    memset(&ga, 0, sizeof ga);
    ga.w4FBA = 2; ga.w014A = 1; ga.w4FBC = 1;
    ga.rng_s0 = 0xAB; ga.rng_s1 = 0xCD; ga.rng_s2 = 0xEF;
    bld_state_reset(&ba);
    /* Sentinels outside the body or overwritten by the verified fix-ups. */
    ba.room.story_backup[0] = 0x22;
    ba.room.saved_primary[0] = 0x33;
    ba.pos_save_x[0] = 0x4455;
    ba.menu_sel[0] = 0x6677;
    ba.d118[0][0] = 0x88;
    ba.d138[0] = 0x99;
    ba.w0150 = 0x00AA;
    ba.pos_409a[0] = 0x77;
    ba.pos_396c[0] = 0x77;
    ba.stream_0216[0][0] = 0x1111;
    ba.stream_0216[0][1] = 0x2222;
    ba.d55e[0] = 0x11;
    ba.ui_53d0_fc = 0x55;
    ba.ui_53d0_64 = 0x55;
    ba.ui_53ec_374a = 0x55;

    memset(&sg, 0, sizeof sg);
    sg.version = SAVEGAME_VERSION;
    for (i = 0; i < (int)SAVEGAME_BODY; i++)
        sg.body[i] = (u8)(i * 13 + 7);
    for (i = 0; i < (int)SAVEGAME_UNITS; i++)
        for (j = 0; j < (int)SAVEGAME_UNIT_STRIDE; j++)
            sg.body[sg_off(SAVEGAME_DS_UNITS) +
                    (size_t)i * SAVEGAME_UNIT_STRIDE + (size_t)j] =
                (u8)(0x40 + i + j);
    for (i = 0; i < (int)SAVEGAME_STORY_SLOTS; i++)
        for (j = 0; j < (int)SAVEGAME_STORY_STRIDE; j++)
            sg.body[sg_off(SAVEGAME_DS_STORY) +
                    (size_t)i * SAVEGAME_STORY_STRIDE + (size_t)j] =
                (u8)(i * 5 + j);
    for (i = 0; i < (int)SAVEGAME_STATE_BYTES; i++)
        sg.body[sg_off(SAVEGAME_DS_STATE) + (size_t)i] = (u8)(0x30 + i);
    for (i = 0; i < (int)SAVEGAME_SHARED_ROWS; i++)
        for (j = 0; j < (int)SAVEGAME_SHARED_STRIDE; j++)
            sg.body[sg_off(SAVEGAME_DS_SHARED) +
                    (size_t)i * SAVEGAME_SHARED_STRIDE + (size_t)j] =
                (u8)(i * 0x20 + j);
    sg.body[sg_off(SAVEGAME_DS_TRAINING)] = 0x5A;
    sg.body[sg_off(SAVEGAME_DS_MILESTONE)] = 0x5B;
    for (i = 0; i < (int)BLD_ACTIVE_STORY; i++)
        sg.body[sg_off(SAVEGAME_DS_PARTY) + (size_t)i] = (u8)(0x60 + i);
    sg.body[sg_off(SAVEGAME_DS_UNIT_ID)] = 0x6F;
    /* D457..D557: the four 64-byte marker arrays + the index byte. */
    for (i = 0; i < 0x101; i++)
        sg.body[sg_off(SAVEGAME_DS_MARKER_ID) + (size_t)i] =
            (u8)(0x70 + i);
    sg_put32(&sg, SAVEGAME_DS_CREDITS, 0x12345678u);
    sg_put32(&sg, SAVEGAME_DS_HOLDINGS, 0x0AABBCCDu);
    sg_put32(&sg, (u16)(SAVEGAME_DS_HOLDINGS + 4), 0x11223344u);
    sg_put32(&sg, (u16)(SAVEGAME_DS_HOLDINGS + 8), 0x55667788u);
    sg.cursor_x = 0x0215;
    sg.cursor_y = 0xC035;

    bad |= check(saveload_apply(&sg, &ga, &ba),
                 "save-live: synthetic apply");
    bad |= sl_verify_state(&sg, &ga, &ba);
    bad |= check(ga.rng_s0 == 0xAB && ga.rng_s1 == 0xCD &&
                 ga.rng_s2 == 0xEF,
                 "save-live: RNG is not restored from the save");
    bad |= check(ba.d55e[0] == 0x92 && ba.room.story_backup[0] == 0x22 &&
                 ba.room.saved_primary[0] == 0x33 &&
                 ba.pos_save_x[0] == 0x4455 &&
                 ba.menu_sel[0] == 0x6677 && ba.d118[0][0] == 0x88 &&
                 ba.d138[0] == 0x99 && ba.w0150 == 0x00AA,
                 "save-live: fields outside the body untouched");
    bad |= check(ba.pos_409a[0] == 0 && ba.pos_396c[0] == 0 &&
                 ba.stream_0216[0][0] == 0x0270 &&
                 ba.stream_0216[0][1] == 0x2FE8 &&
                 ba.ui_53ec_374a == 0 && ba.ui_53d0_fc == 0x0B &&
                 ba.ui_53d0_64 == 0x0C,
                 "save-live: 34D3 post-load fix-ups");
    bad |= check(saveload_capture_base(&cap, &sg, &ga, &ba),
                 "save-live: synthetic capture");
    bad |= check(cap.version == sg.version &&
                 cap.cursor_x == sg.cursor_x &&
                 cap.cursor_y == sg.cursor_y &&
                 memcmp(cap.body, sg.body, SAVEGAME_BODY) == 0,
                 "save-live: apply -> capture byte identity");

    /* Mutating a mapped GameState field changes exactly its body bytes. */
    ga.credits = 0x12345678u + 0x100u;
    ga.cursor_x = (u16)(0x0215u ^ 0x40u);
    bad |= check(saveload_capture_base(&cap, &sg, &ga, &ba),
                 "save-live: mutated capture");
    want = sg;
    sg_put32(&want, SAVEGAME_DS_CREDITS, ga.credits);
    want.cursor_x = ga.cursor_x;
    bad |= check(cap.version == want.version &&
                 cap.cursor_x == want.cursor_x &&
                 cap.cursor_y == want.cursor_y &&
                 memcmp(cap.body, want.body, SAVEGAME_BODY) == 0,
                 "save-live: only credits/cursor bytes changed");

    /* Failed applies mutate nothing. */
    gsnap = ga; bsnap = ba;
    bad |= check(!saveload_apply(NULL, &ga, &ba) &&
                 !saveload_apply(&sg, NULL, &ba) &&
                 !saveload_apply(&sg, &ga, NULL),
                 "save-live: NULL arguments rejected");
    bad |= check(memcmp(&ga, &gsnap, sizeof ga) == 0 &&
                 memcmp(&ba, &bsnap, sizeof ba) == 0,
                 "save-live: failed apply mutates nothing");

    /* --- No-data B: file-level write/load/reject through load_path. --- */
    bad |= check(saveload_write_path(TMP, &sg),
                 "save-live: write synthetic container");
    if (check(savegame_write(&sg, out, sizeof out) == SAVEGAME_TOTAL &&
              world_read_file(TMP, raw, sizeof raw, &len) &&
              len == SAVEGAME_TOTAL &&
              memcmp(raw, out, SAVEGAME_TOTAL) == 0,
              "save-live: written container bytes")) {
        remove(TMP);
        return 1;
    }
    memset(&ga, 0, sizeof ga);
    ga.w014A = 1; ga.w4FBA = 2;
    ga.rng_s0 = 0x01; ga.rng_s1 = 0x02; ga.rng_s2 = 0x03;
    bld_state_reset(&ba);
    saveload_session_reset();
    bad |= check(saveload_load_path(TMP, &ga, &ba),
                 "save-live: load synthetic file");
    bad |= check(saveload_session()->valid &&
                 saveload_session()->slot == -1,
                 "save-live: session retains the raw body");
    bad |= check(saveload_capture(&cap, &ga, &ba) &&
                 savegame_write(&cap, out, sizeof out) == SAVEGAME_TOTAL &&
                 memcmp(out, raw, SAVEGAME_TOTAL) == 0,
                 "save-live: file load -> capture identity");
    want = sg;
    want.version = 0x0B;
    bad |= check(saveload_write_path(TMP, &want),
                 "save-live: write bad-version container");
    gsnap = ga; bsnap = ba;
    bad |= check(!saveload_load_path(TMP, &ga, &ba),
                 "save-live: bad version rejected");
    bad |= check(memcmp(&ga, &gsnap, sizeof ga) == 0 &&
                 memcmp(&ba, &bsnap, sizeof ba) == 0 &&
                 saveload_session()->valid &&
                 memcmp(saveload_session()->sg.body, sg.body,
                        SAVEGAME_BODY) == 0,
                 "save-live: rejected load mutates nothing");
    {
        FILE *f = fopen(TMP, "wb");
        if (check(f != NULL, "save-live: truncated temp open")) {
            remove(TMP);
            return 1;
        }
        (void)fwrite(out, 1, 100, f);
        (void)fclose(f);
    }
    bad |= check(!saveload_load_path(TMP, &ga, &ba),
                 "save-live: truncated file rejected");
    bad |= check(!saveload_load_path("original/saves/NO_SUCH_SAVE",
                                     &ga, &ba),
                 "save-live: missing file rejected");
    remove(TMP);

    /* Slot 0..5 -> Game1..Game6 candidate names, in search order. */
    {
        char path[SAVELOAD_PATH_CAP];
        bad |= check(saveload_candidate(0, 0, path, sizeof path) &&
                     strcmp(path, "original/saves/GAME1") == 0,
                     "save-live: slot0 candidate 0 GAME1");
        bad |= check(saveload_candidate(5, 0, path, sizeof path) &&
                     strcmp(path, "original/saves/GAME6") == 0,
                     "save-live: slot5 candidate 0 GAME6");
        bad |= check(saveload_candidate(0, 1, path, sizeof path) &&
                     strcmp(path, "original/saves/Game1") == 0 &&
                     saveload_candidate(0, 2, path, sizeof path) &&
                     strcmp(path, "GAME1") == 0 &&
                     saveload_candidate(0, 3, path, sizeof path) &&
                     strcmp(path, "Game1") == 0,
                     "save-live: candidate search order");
        bad |= check(!saveload_candidate(0, 4, path, sizeof path) &&
                     !saveload_candidate(6, 0, path, sizeof path) &&
                     !saveload_candidate(-1, 0, path, sizeof path) &&
                     !saveload_candidate(0, 0, NULL, 0),
                     "save-live: candidate bounds");
    }

    /* --- Data: the six original saves through the real slot path. --- */
    for (i = 1; i <= 6; i++) {
        char rel[40];
        snprintf(rel, sizeof rel, "original/saves/GAME%d", i);
        if (!world_read_file(rel, raw, sizeof raw, &len)) {
            selftest_skip("save-live original saves", rel);
            continue;
        }
        memset(&ga, 0, sizeof ga);
        ga.w4FBA = 2; ga.w014A = 1;
        ga.rng_s0 = 0x9A; ga.rng_s1 = 0xBC; ga.rng_s2 = 0xDE;
        bld_state_reset(&ba);
        saveload_session_reset();
        bad |= check(saveload_load_slot(i - 1, &ga, &ba),
                     "save-live: original slot load");
        bad |= check(saveload_session()->valid &&
                     saveload_session()->slot == i - 1 &&
                     strcmp(saveload_session()->path, rel) == 0,
                     "save-live: slot N maps to GAME<N>");
        bad |= check(savegame_parse(raw, len, &sg),
                     "save-live: original file parse");
        bad |= sl_verify_state(&sg, &ga, &ba);
        bad |= check(ga.rng_s0 == 0x9A && ga.rng_s1 == 0xBC &&
                     ga.rng_s2 == 0xDE,
                     "save-live: load keeps the running RNG");
        bad |= check(saveload_capture(&cap, &ga, &ba) &&
                     savegame_write(&cap, out, sizeof out) == SAVEGAME_TOTAL &&
                     memcmp(out, raw, SAVEGAME_TOTAL) == 0,
                     "save-live: original load -> save byte identity");
        if (i == 5) {
            bad |= check(ga.credits == 57u && ga.holdings[0] == 0u &&
                         ga.holdings[1] == 13326u &&
                         ga.holdings[2] == 0u &&
                         ga.cursor_x == 0x0215u &&
                         ga.cursor_y == 0xC035u,
                         "save-live: GAME5 credits/holdings/cursor");
            bad |= check(strncmp((const char *)ba.room.story[0],
                                 "CHAMELEON", 9) == 0,
                         "save-live: GAME5 story0 CHAMELEON");
            bad |= check(ba.training_complete == 1 && ba.milestone == 0 &&
                         ba.unit_id_counter == 4 && ba.d557 == 14,
                         "save-live: GAME5 D450/D451/D456/D557");
            bad |= check(ga.econ_gate == 1 && ga.econ_cycle == 0x58 &&
                         ga.rng_mask == 0x7F &&
                         ga.allow_thr_lo == 0xB8 &&
                         ga.allow_thr_hi == 0x0B &&
                         ga.starmap_flag == 0,
                         "save-live: GAME5 state aliases");
            bad |= check(ba.ui_53d0_fc == 0x0B && ba.ui_53d0_64 == 0x0C,
                         "save-live: GAME5 post-load UI bytes");
            /* Unknown bytes survive a mapped-field mutation. */
            ga.credits += 1000u;
            ga.cursor_y = (u16)(ga.cursor_y ^ 0x0100u);
            bad |= check(saveload_capture(&cap, &ga, &ba),
                         "save-live: GAME5 mutated capture");
            want = sg;
            sg_put32(&want, SAVEGAME_DS_CREDITS, ga.credits);
            want.cursor_x = ga.cursor_x;
            want.cursor_y = ga.cursor_y;
            bad |= check(cap.version == want.version &&
                         cap.cursor_x == want.cursor_x &&
                         cap.cursor_y == want.cursor_y &&
                         memcmp(cap.body, want.body, SAVEGAME_BODY) == 0,
                         "save-live: GAME5 only credits/cursor bytes changed");
        }
    }

    /* --- Data: real title flow -> GAME5 -> O15 -> loop hand-off. --- */
    if (!t44_have("original/saves/GAME5") ||
        !t44_have("original/mtp/MAP1.MTP") ||
        !t44_have("original/anm/O15.ANM") ||
        !t44_have("original/cmp/INFOCOM.CMP")) {
        selftest_skip("save-live startup load", "original/saves/GAME5");
    } else if (!loop_world_load("MAP1")) {
        selftest_skip("save-live startup load", "original/mtp/MAP1.MTP");
    } else {
        static Startup st2;
        int k;
        saveload_session_reset();
        bad |= check(startup_init(&st2, loop_game_state(),
                                  loop_new_game_bld_mut()),
                     "save-live: startup init");
        startup_set_map(&st2, loop_world_map());
        startup_set_load_cb(&st2, startup_load_slot_cb, &st2);
        (void)startup_key(&st2, KEY_ENTER);   /* INFOCOM */
        (void)startup_key(&st2, KEY_ENTER);   /* title/music */
        bad |= check(startup_phase(&st2) == STARTUP_PHASE_PROMPT_FIRST,
                     "save-live: first-time prompt");
        (void)startup_key(&st2, KEY_NO);      /* not first time */
        (void)startup_key(&st2, KEY_ENTER);   /* load old game: Yes */
        bad |= check(startup_phase(&st2) == STARTUP_PHASE_LOAD_MENU,
                     "save-live: load menu");
        for (k = 0; k < 4; k++)
            (void)startup_key(&st2, KEY_DOWN);   /* Five = GAME5 */
        (void)startup_key(&st2, KEY_ENTER);
        bad |= check(startup_phase(&st2) == STARTUP_PHASE_NEW_GAME,
                     "save-live: handled slot -> O15 hand-off");
        bad |= check(saveload_session()->slot == 4 &&
                     g.credits == 57u && g.holdings[1] == 13326u &&
                     g.cursor_x == 0x0215u && g.cursor_y == 0xC035u,
                     "save-live: GAME5 live state after selection");
        bad |= check(g.rng_s0 == 0xAA && g.rng_s1 == 0x81 &&
                     g.rng_s2 == 0x50 && st2.rt.rng_draws == 273,
                     "save-live: RNG continues the boot roller (273 draws)");
        startup_tick(&st2, 146);
        bad |= check(startup_done(&st2), "save-live: O15 finished");
        bad |= check(g.credits == 57u && g.cursor_x == 0x0215u &&
                     g.cursor_y == 0xC035u,
                     "save-live: loaded state survives O15");
        bad |= check(loop_new_game_stage_unit(startup_runtime(&st2)) &&
                     loop_world_unit().x == 0x0215u &&
                     loop_world_unit().y == 0xC035u &&
                     loop_world_unit().active == 1,
                     "save-live: loop unit staged at saved cursor");
        bad |= check(loop_new_game_bld() != NULL &&
                     loop_new_game_bld()->credits == 57u &&
                     g.cursor_x == loop_world_unit().x &&
                     g.cursor_y == loop_world_unit().y,
                     "save-live: loop session mirrors the loaded state");
        bad |= check(world_tile_at(loop_world_map(),
                                   (0x0215 & 0x7F) >> 1,
                                   (0xC035 & 0x7F) >> 1) >= 0,
                     "save-live: saved cursor tile exists on MAP1");
        loop_world_unload();
        g.w014A = 1;
    }
    return bad;
}

/* --- M2.3a: world left EGA panel + O15 window-4 persistence ----------
 * In-code vectors: descriptor layout, credits formatting/alignment, bar
 * geometry (fill/clamps/negative/CGA), 031C/01FB primitive shape, O15
 * packing/composite, panel/map column boundary and determinism.
 * Data gates are FNV-1a over the 104x200 left panel with the verified boot
 * palette fold (startup_palette_source(0) + startup_palette_map):
 *   map_mcp       fresh game, 35cr             A50BCF3D
 *   game5_loaded  GAME5 (Jason/Rex/Russ) 57cr   76B828F9
 *   title_key     fresh 20cr + O15 frame 3     FA254EA7
 *   walk1         GAME5 + "South" label         AF82112F -> SKIP (OPEN)
 * The constants are capture-derived (read-only PNGs under /mnt/data/
 * opencode, cross-checked with the exact fold); the C side rebuilds each
 * state from original data (MAP1.MTP / O15.ANM / GAME5), so no PNG decoder
 * is needed.  map_mcp also equals the 11:55 A000-plane panel hash pinned in
 * group 46. */
static u32 wp_left_panel_fnv(const u8 *fb)
{
    u8 attrs[16], map[16];
    u8 buf[WORLD_PANEL_W * WORLD_PANEL_H];
    int x, y;
    size_t k = 0;
    if (!startup_palette_source(0, attrs))
        memset(attrs, 0, sizeof attrs);
    startup_palette_map(attrs, map);
    for (y = 0; y < WORLD_PANEL_H; y++)
        for (x = 0; x < WORLD_PANEL_W; x++)
            buf[k++] = map[fb[(size_t)y * SCREEN_W + x] & 0x0F];
    return s_fnv(buf, sizeof buf);
}

/* Deterministic synthetic glyph table for the in-code pixel vectors. */
static void wp_synth_font(void)
{
    u8 ft[FONT_TABLE_SIZE];
    int i;
    memset(ft, 0, sizeof ft);
    for (i = 0; i < 128; i++) {
        ft[i * 8] = (u8)i;
        ft[i * 8 + 1] = 0xFF;
        ft[i * 8 + 7] = 0xFF;
    }
    font_table_set(ft);
}

static int selftest_world_panel(void)
{
    static u8 fb[SCREEN_W * SCREEN_H];
    WorldPanel p;
    TextWindowTable table;
    TextWindow win;
    char txt[WORLD_PANEL_CREDIT_CAP];
    u32 h1;
    int bad = 0, i, x, y, ok;

    wp_synth_font();

    /* --- Layout: window 3/4 descriptors and geometry constants --------- */
    text_descriptors_defaults(&table);
    bad |= check(text_window_select(&table, &win, 3) &&
                 win.left_x == 1 && win.top_y == 13 &&
                 win.width == 11 && win.height == 11,
                 "wpanel: window 3 descriptor (1,13,11,11)");
    bad |= check(text_window_select(&table, &win, 4) &&
                 win.left_x == 1 && win.top_y == 1 &&
                 win.width == 11 && win.height == 11,
                 "wpanel: window 4 descriptor (1,1,11,11)");
    bad |= check(WORLD_PANEL_W == 104 && WORLD_PANEL_MAP_X == 104 &&
                 ANM_DRAW_X == 8 && ANM_DRAW_Y == 8 &&
                 ANM_FRAME_W == 88 && ANM_FRAME_H == 88,
                 "wpanel: panel/map/window4 geometry constants");
    bad |= check(world_panel_pilot_name(0) != NULL &&
                 strcmp(world_panel_pilot_name(0), "Jason") == 0 &&
                 strcmp(world_panel_pilot_name(3), "Russ") == 0 &&
                 strcmp(world_panel_pilot_name(10), "Hawk") == 0 &&
                 world_panel_pilot_name(11) == NULL &&
                 world_panel_pilot_name(-1) == NULL,
                 "wpanel: pilot name table 0..10, OPEN range");

    /* --- 207F:3BD2 base-10 + 1631:1FDF width-10 pad -------------------- */
    bad |= check(world_panel_format_credits(0, txt) == 10 &&
                 strcmp(txt, "0         ") == 0,
                 "wpanel: credits 0 -> width-10");
    bad |= check(world_panel_format_credits(20, txt) == 10 &&
                 strcmp(txt, "20        ") == 0,
                 "wpanel: credits 20 -> width-10");
    bad |= check(world_panel_format_credits(57, txt) == 10 &&
                 strcmp(txt, "57        ") == 0,
                 "wpanel: credits 57 -> width-10");
    bad |= check(world_panel_format_credits(1234567890u, txt) == 10 &&
                 strcmp(txt, "1234567890") == 0,
                 "wpanel: credits 10 digits no pad");
    bad |= check(world_panel_format_credits(0xFFFFFFFFu, txt) == 10 &&
                 strcmp(txt, "-1        ") == 0,
                 "wpanel: credits signed -1 (3BD2 neg path)");
    bad |= check(world_panel_format_credits(0x80000000u, txt) == 11 &&
                 strcmp(txt, "-2147483648") == 0,
                 "wpanel: credits INT_MIN 11 chars");

    /* --- 0800:4BC1 bar geometry --------------------------------------- */
    memset(fb, 0, sizeof fb);
    world_panel_draw_bar(fb, SCREEN_W, SCREEN_H, 8, 9, 16, 2);
    bad |= check(fb[16 * SCREEN_W + 73] == 0x0E &&
                 fb[16 * SCREEN_W + 72] == 0x00 &&
                 fb[17 * SCREEN_W + 72] == 0x0E &&
                 fb[29 * SCREEN_W + 72] == 0x0E &&
                 fb[30 * SCREEN_W + 73] == 0x0E,
                 "wpanel: 4BC1 6x14 box outline at col 9");
    bad |= check(fb[22 * SCREEN_W + 75] == 0x0A &&
                 fb[21 * SCREEN_W + 75] == 0x00 &&
                 fb[29 * SCREEN_W + 75] == 0x0A &&
                 fb[30 * SCREEN_W + 75] == 0x0E,
                 "wpanel: 4BC1 fill y+14-value..y+13");
    memset(fb, 0, sizeof fb);
    world_panel_draw_bar(fb, SCREEN_W, SCREEN_H, 0, 9, 16, 2);
    ok = 1;
    for (y = 17; y <= 29; y++)
        if (fb[y * SCREEN_W + 75] != 0) ok = 0;
    bad |= check(ok, "wpanel: value 0 draws no fill");
    memset(fb, 0, sizeof fb);
    world_panel_draw_bar(fb, SCREEN_W, SCREEN_H, 13, 9, 16, 2);
    bad |= check(fb[17 * SCREEN_W + 75] == 0x0A,
                 "wpanel: value 13 fills above the box (no clamp)");
    memset(fb, 0, sizeof fb);
    world_panel_draw_bar(fb, SCREEN_W, SCREEN_H, -1, 9, 16, 2);
    ok = 1;
    for (y = 0; y < SCREEN_H; y++)
        for (x = 0; x < SCREEN_W; x++)
            if (fb[y * SCREEN_W + x] == 0x0A) ok = 0;
    bad |= check(ok, "wpanel: negative value draws no fill");
    memset(fb, 0, sizeof fb);
    world_panel_draw_bar(fb, SCREEN_W, SCREEN_H, 8, 9, 16, 0);
    bad |= check(fb[16 * SCREEN_W + 73] == 0x03 &&
                 fb[22 * SCREEN_W + 75] == 0x01,
                 "wpanel: CGA colours 3/1 when adapter 0");

    /* --- 0800:4CAC layout rows/cols/colours from one staged record ---- */
    {
        static BldState bsl;
        bld_state_reset(&bsl);
        bsl.units[0] = 0;        /* pilot id 0 = Jason */
        bsl.units[1] = 8;        /* C615 */
        bsl.units[2] = 9;        /* C616 */
        bsl.units[3] = 7;        /* C617 */
        bsl.units[0x0F] = 0x50;  /* C623 = 10*C615 (healthy, no damage) */
        memset(&g, 0, sizeof g);
        g.w4FBA = 2;
        g.credits = 20;
        world_panel_init(&p);
        memset(g_fb, 0, sizeof g_fb);
        bad |= check(world_panel_draw(&p, &g, &bsl, 1), "wpanel: layout draw");
        bad |= check(g_fb[(13 * 8 + 1) * SCREEN_W + 9 * 8] == 0x0F,
                     "wpanel: BDC glyph at cell (9,13) fg 15");
        bad |= check(g_fb[(14 * 8 + 1) * SCREEN_W + 1 * 8] == 0x0F,
                     "wpanel: pilot name at cell (1,14) fg 15");
        bad |= check(g_fb[(22 * 8 + 1) * SCREEN_W + 1 * 8] == 0x0F,
                     "wpanel: C-Bills text at cell (1,22) fg 15");
        bad |= check(g_fb[(23 * 8 + 1) * SCREEN_W + 1 * 8] == 0x0A,
                     "wpanel: credit value row 23 colour 0x0A");
        bad |= check(g_fb[14 * 8 * SCREEN_W + 73] == 0x0E &&
                     g_fb[(14 * 8 + 1) * SCREEN_W + 72] == 0x0E,
                     "wpanel: armour box outline at (73,112)/(72,113)");
        bad |= check(g_fb[0] != 0 && g_fb[13 * 8 * SCREEN_W + 0] != 0,
                     "wpanel: window 4/3 frames drawn");
    }

    /* --- 1F3D:031C / 01FB primitive shape and clamps ------------------- */
    memset(fb, 0, sizeof fb);
    world_panel_outline_rect(fb, SCREEN_W, SCREEN_H, -5, 10, -5, 10, 0x0E);
    bad |= check(fb[10 * SCREEN_W + 0] == 0x0E,
                 "wpanel: 031C clamps negative x to 0");
    world_panel_outline_rect(fb, SCREEN_W, SCREEN_H, 319, 199, 400, 400, 0x0E);
    bad |= check(fb[199 * SCREEN_W + 319] == 0x0E,
                 "wpanel: 031C clamps high x/y");
    world_panel_outline_rect(fb, SCREEN_W, SCREEN_H, 10, 10, 20, 20, 0x0E);
    bad |= check(fb[10 * SCREEN_W + 10] == 0 &&
                 fb[10 * SCREEN_W + 11] == 0,
                 "wpanel: 031C draws nothing when both pairs differ");
    memset(fb, 0, sizeof fb);
    world_panel_fill_rect(fb, SCREEN_W, SCREEN_H, 2, 3, 4, 5, 0x0A);
    bad |= check(fb[3 * SCREEN_W + 2] == 0x0A &&
                 fb[5 * SCREEN_W + 4] == 0x0A &&
                 fb[3 * SCREEN_W + 1] == 0x00 &&
                 fb[6 * SCREEN_W + 2] == 0x00,
                 "wpanel: 01FB inclusive filled rect");
    memset(fb, 0, sizeof fb);
    world_panel_fill_rect(fb, SCREEN_W, SCREEN_H, 2, 6, 4, 5, 0x0A);
    bad |= check(fb[5 * SCREEN_W + 3] == 0x00,
                 "wpanel: 01FB y2<y1 draws nothing");
    memset(fb, 0, sizeof fb);
    world_panel_fill_rect(fb, SCREEN_W, SCREEN_H, -5, -5, 2, 2, 0x0A);
    bad |= check(fb[0] == 0x0A && fb[2 * SCREEN_W + 2] == 0x0A &&
                 fb[3 * SCREEN_W + 0] == 0x00,
                 "wpanel: 01FB clips to the framebuffer");

    /* --- O15 packing + window-4 composite ----------------------------- */
    memset(&g, 0, sizeof g);
    g.w4FBA = 2;
    {
        static BldState bs0;
        static u8 packed[ANM_FRAME_BYTES];
        static u8 px[ANM_FRAME_W * ANM_FRAME_H];
        bld_state_reset(&bs0);
        memset(packed, 0x12, sizeof packed);
        world_panel_init(&p);
        world_panel_set_o15_frame(&p, packed);
        bad |= check(p.win4[0] == 1 && p.win4[1] == 2 &&
                     p.win4[sizeof p.win4 - 1] == 2,
                     "wpanel: ANM high-nibble-first expansion");
        for (i = 0; i < (int)sizeof px; i++)
            px[i] = (u8)(1 + (i % 15));
        world_panel_set_win4_pixels(&p, px);
        memset(g_fb, 0x07, sizeof g_fb);
        bad |= check(world_panel_draw(&p, &g, &bs0, 1),
                     "wpanel: draw with empty state");
        ok = 1;
        for (y = 0; y < ANM_FRAME_H; y++)
            for (x = 0; x < ANM_FRAME_W; x++)
                if (g_fb[(size_t)(ANM_DRAW_Y + y) * SCREEN_W +
                         (size_t)(ANM_DRAW_X + x)] !=
                    px[(size_t)y * ANM_FRAME_W + (size_t)x])
                    ok = 0;
        bad |= check(ok, "wpanel: window4 composite exact 88x88");
        bad |= check(g_fb[150 * SCREEN_W + 20] == 0,
                     "wpanel: window3 interior cleared");
        world_panel_clear_win4(&p);
        bad |= check(world_panel_draw(&p, &g, &bs0, 1) &&
                     g_fb[(ANM_DRAW_Y + 40) * SCREEN_W + ANM_DRAW_X + 40] == 0,
                     "wpanel: window4 clear -> black interior");
        /* Column boundary: only cols 0..103 are panel territory. */
        memset(g_fb, 0x0F, sizeof g_fb);
        bad |= check(world_panel_draw(&p, &g, &bs0, 1), "wpanel: boundary draw");
        ok = 1;
        for (y = 0; y < SCREEN_H; y++)
            for (x = WORLD_PANEL_MAP_X; x < SCREEN_W; x++)
                if (g_fb[(size_t)y * SCREEN_W + (size_t)x] != 0x0F) ok = 0;
        bad |= check(ok, "wpanel: cols 104..319 untouched");
        bad |= check(g_fb[50 * SCREEN_W + 50] == 0,
                     "wpanel: cols 0..103 rewritten");
        /* Determinism. */
        memset(g_fb, 0, sizeof g_fb);
        (void)world_panel_draw(&p, &g, &bs0, 1);
        h1 = s_fnv(g_fb, SCREEN_N);
        (void)world_panel_draw(&p, &g, &bs0, 1);
        bad |= check(h1 == s_fnv(g_fb, SCREEN_N),
                     "wpanel: draw deterministic");
    }

    /* --- Data gates ---------------------------------------------------- */
    {
        static u8 fontbuf[FONT_TABLE_SIZE];
        FILE *ff = open_repo_file("btech-c/testdata/font_live.bin");
        int have_font = 0;
        if (ff) {
            have_font = fread(fontbuf, 1, sizeof fontbuf, ff) == sizeof fontbuf;
            fclose(ff);
        }
        if (!have_font) {
            selftest_skip("wpanel data gates", "btech-c/testdata/font_live.bin");
        } else {
            static u8 anm_buf[65536];
            AnmFile af;
            AnmStream ast;
            size_t consumed = 0;
            int have_o15 = 0, k;
            font_table_set(fontbuf);
            if (anm_load_index(&af, 15, anm_buf, sizeof anm_buf)) {
                anm_stream_init(&ast, &af);
                for (k = 0; k <= 3; k++)
                    if (!anm_stream_next(&ast, &consumed)) { k = 99; break; }
                have_o15 = (k == 4);
            }
            memset(&g, 0, sizeof g);
            if (!loop_new_game()) {
                selftest_skip("wpanel fresh/map_mcp/title_key gates",
                              "original/mtp/MAP1.MTP");
            } else {
                static WorldPanel pw;
                const BldState *bs = loop_new_game_bld();
                g.w4FBA = 2;
                world_panel_init(&pw);
                memset(g_fb, 0, sizeof g_fb);
                bad |= check(world_panel_draw(&pw, &g, bs, 1),
                             "wpanel: data fresh draw");
                bad |= check(wp_left_panel_fnv(g_fb) == 0x7DF2D70Bu,
                             "wpanel: fresh 20cr panel pin (HARNESS)");
                g.credits = 35;   /* one +15 allowance tick (map_mcp) */
                memset(g_fb, 0, sizeof g_fb);
                bad |= check(world_panel_draw(&pw, &g, bs, 1),
                             "wpanel: map_mcp draw");
                bad |= check(wp_left_panel_fnv(g_fb) == 0xA50BCF3Du,
                             "wpanel: map_mcp gate A50BCF3D");
                if (!have_o15) {
                    selftest_skip("wpanel title_key gate", "original/anm/O15.ANM");
                } else {
                    g.credits = 20;
                    world_panel_set_o15_frame(&pw, ast.frame);
                    memset(g_fb, 0, sizeof g_fb);
                    bad |= check(world_panel_draw(&pw, &g, bs, 1),
                                 "wpanel: title_key draw");
                    bad |= check(wp_left_panel_fnv(g_fb) == 0xFA254EA7u,
                                 "wpanel: title_key gate FA254EA7");
                }
                /* walk1 = GAME5 state + the direction label "South"; the
                 * label consumer is OPEN (not faked). */
                fprintf(stderr, "selftest: SKIP wpanel walk1 gate "
                        "(GAME5 + \"South\" direction label): consumer "
                        "OPEN, not faked\n");
                g_selftest_skipped++;
                loop_world_unload();
            }
            g.w014A = 1;
            g.w4FBA = 2;

            /* GAME5 loaded panel (window 4 black). */
            {
                static GameState gs;
                static BldState bs5;
                static WorldPanel p5;
                saveload_session_reset();
                memset(&gs, 0, sizeof gs);
                gs.w4FBA = 2;
                gs.w014A = 1;
                bld_state_reset(&bs5);
                if (!saveload_load_path("original/saves/GAME5", &gs, &bs5)) {
                    selftest_skip("wpanel GAME5 gate", "original/saves/GAME5");
                } else {
                    bad |= check(gs.credits == 57u,
                                 "wpanel: GAME5 credits 57");
                    world_panel_init(&p5);
                    memset(g_fb, 0, sizeof g_fb);
                    bad |= check(world_panel_draw(&p5, &gs, &bs5, 1),
                                 "wpanel: GAME5 draw");
                    bad |= check(wp_left_panel_fnv(g_fb) == 0x76B828F9u,
                                 "wpanel: game5_loaded gate 76B828F9");
                }
            }

            /* Real panel through loop_new_game + world paint; map-only pin
             * unchanged, full-frame pin new, window 4 survives scrolling. */
            memset(&g, 0, sizeof g);
            if (!loop_new_game()) {
                selftest_skip("wpanel loop paint", "original/mtp/MAP1.MTP");
            } else {
                g.w4FBA = 2;
                bad |= check(loop_world_paint(), "wpanel: map paint");
                bad |= check(s_fnv(g_fb, SCREEN_N) == 0x85A1485Eu,
                             "wpanel: map-only frame pin 85A1485E");
                bad |= check(loop_world_paint_full(), "wpanel: full paint");
                bad |= check(wp_left_panel_fnv(g_fb) == 0x7DF2D70Bu,
                             "wpanel: loop full left panel == fresh");
                h1 = s_fnv(g_fb, SCREEN_N);
                /* M2.3b: the full frame now includes the 051B/2A93 overlay
                 * (map-only pin 85A1485E stays in selftest_world_paint). */
                bad |= check(h1 == 0x2D44F422u,
                             "wpanel: full map+overlay+panel frame pin");
                if (have_o15) {
                    static u8 o15px[ANM_FRAME_W * ANM_FRAME_H];
                    anm_frame_pixels(ast.frame, o15px);
                    bad |= check(loop_world_panel_set_o15(ast.frame),
                                 "wpanel: stage O15 frame");
                    bad |= check(loop_world_paint_full(),
                                 "wpanel: paint with O15");
                    ok = 1;
                    for (y = 0; y < ANM_FRAME_H; y++)
                        for (x = 0; x < ANM_FRAME_W; x++)
                            if (g_fb[(size_t)(ANM_DRAW_Y + y) * SCREEN_W +
                                     (size_t)(ANM_DRAW_X + x)] !=
                                o15px[(size_t)y * ANM_FRAME_W + (size_t)x])
                                ok = 0;
                    bad |= check(ok, "wpanel: window4 O15 exact after paint");
                    g.cursor_x = (u16)(g.cursor_x + 0x40);
                    bad |= check(loop_world_paint_full(),
                                 "wpanel: paint after scroll");
                    ok = 1;
                    for (y = 0; y < ANM_FRAME_H; y++)
                        for (x = 0; x < ANM_FRAME_W; x++)
                            if (g_fb[(size_t)(ANM_DRAW_Y + y) * SCREEN_W +
                                     (size_t)(ANM_DRAW_X + x)] !=
                                o15px[(size_t)y * ANM_FRAME_W + (size_t)x])
                                ok = 0;
                    bad |= check(ok, "wpanel: window4 survives map scroll");
                    loop_world_panel_clear_o15();
                    bad |= check(loop_world_paint_full() &&
                                 g_fb[ANM_DRAW_Y * SCREEN_W + ANM_DRAW_X] == 0,
                                 "wpanel: window4 clear after O15");
                }
                loop_world_unload();
            }
            g.w014A = 1;
        }
    }
    return bad;
}

/* --- M6.2a: cue sequencer + E4 audio hook ----------------------------
 * In-code vectors always run; the EXE-backed cue table check reads
 * original/exe/UNBTECH.exe (DS:0x5008 at file 0x3F1B8) and loudly skips
 * when absent. Command order/divisors come from the decoded table; leaf
 * durations are the documented HARNESS projection (see audio.h). */
typedef struct {
    int count;
    u16 divisor[64];
    u16 ms[64];
    u8 flags[64];
} T47Capture;

static T47Capture s_t47cap;

static void t47_capture_cb(void *user, const AudioTone *tones, int count)
{
    T47Capture *c = (T47Capture *)user;
    int i;
    c->count = count;
    for (i = 0; i < count && i < 64; i++) {
        c->divisor[i] = tones[i].divisor;
        c->ms[i] = tones[i].ms;
        c->flags[i] = tones[i].flags;
    }
}

static int selftest_audio_cues(void)
{
    int bad = 0;
    static AudioTone tones[AUDIO_MAX_EVENTS];
    AudioCommand cmds[16];
    int trunc = 0;

    /* Synthetic cue stream: every command length/op, op >= 5 no-ops,
     * terminator pairs, a rest, and the degenerate step-0 guards. */
    static const u16 SYNTH[80] = {
        /* 00: cue1  simple count=2 freq=0x3E8 delay=3 */
        2, 0x3E8, 3, 1, 0, 0,
        /* 06: cue2  op1 p1..p5 = 1 2 3 4 5 */
        0x3E9, 1, 2, 3, 4, 5, 1, 0, 0,
        /* 15: cue3  op2 p1..p6 = 1 100 50 2 1 10 */
        0x3EA, 1, 100, 50, 2, 1, 10, 1, 0, 0,
        /* 25: cue4  op3 p1..p6 = 1 100 20 5 2 10 */
        0x3EB, 1, 100, 20, 5, 2, 10, 1, 0, 0,
        /* 35: cue5  op4 p1..p6 = 1 100 200 5 2 40 */
        0x3EC, 1, 100, 200, 5, 2, 40, 1, 0, 0,
        /* 45: cue6  op5 (0x3ED): one-word no-op */
        0x3ED, 1, 0, 0,
        /* 49: cue7  op6 (0x3EE): one-word no-op */
        0x3EE, 1, 0, 0,
        /* 53: cue8  simple rest count=1 freq=0 delay=1 */
        1, 0, 1, 1, 0, 0,
        /* 59: cue9  op2 step=0 guard */
        0x3EA, 1, 10, 5, 1, 1, 0, 1, 0, 0,
        /* 69: cue10 op3 step=0 guard */
        0x3EB, 1, 100, 20, 5, 2, 0, 1, 0, 0,
        0
    };

    if (check(audio_cue_count() == 0, "audio: empty table")) return 1;
    if (check(audio_cue_entry(1) == -1 && audio_play_cue(1) == 0,
              "audio: empty resolve")) return 1;
    if (check(audio_set_cue_table(SYNTH, 80) == 10,
              "audio: synthetic entries")) return 1;
    if (check(audio_cue_count() == 10, "audio: synthetic count")) return 1;
    {
        static const int WANT[10] = { 0, 6, 15, 25, 35, 45, 49, 53, 59, 69 };
        int i;
        for (i = 0; i < 10; i++)
            bad |= check(audio_cue_entry(i + 1) == WANT[i],
                         "audio: synthetic entry map");
    }
    bad |= check(audio_cue_entry(0) == -1 && audio_cue_entry(11) == -1 &&
                 audio_cue_entry(0xFFFF) == -1,
                 "audio: synthetic invalid cue");

    /* Command decode: lengths 3/6/7/1, param staging, delay field. */
    bad |= check(audio_cue_commands(1, cmds, 16) == 1 &&
                 cmds[0].op == 0 && cmds[0].count == 2 &&
                 cmds[0].param[0] == 0x3E8 && cmds[0].param[1] == 3 &&
                 cmds[0].delay == 3 && cmds[0].len == 3,
                 "audio: cue1 command");
    bad |= check(audio_cue_commands(2, cmds, 16) == 1 &&
                 cmds[0].op == 1 && cmds[0].count == 1 &&
                 cmds[0].param[0] == 1 && cmds[0].param[1] == 2 &&
                 cmds[0].param[2] == 3 && cmds[0].param[3] == 4 &&
                 cmds[0].param[4] == 5 && cmds[0].delay == 5 &&
                 cmds[0].len == 6, "audio: cue2 op1");
    bad |= check(audio_cue_commands(3, cmds, 16) == 1 &&
                 cmds[0].op == 2 && cmds[0].param[0] == 1 &&
                 cmds[0].param[1] == 100 && cmds[0].param[2] == 50 &&
                 cmds[0].param[3] == 2 && cmds[0].param[4] == 1 &&
                 cmds[0].param[5] == 10 && cmds[0].delay == 10 &&
                 cmds[0].len == 7, "audio: cue3 op2");
    bad |= check(audio_cue_commands(4, cmds, 16) == 1 &&
                 cmds[0].op == 3 && cmds[0].len == 7,
                 "audio: cue4 op3");
    bad |= check(audio_cue_commands(5, cmds, 16) == 1 &&
                 cmds[0].op == 4 && cmds[0].delay == 40,
                 "audio: cue5 op4");
    bad |= check(audio_cue_commands(6, cmds, 16) == 1 &&
                 cmds[0].op == 5 && cmds[0].len == 1,
                 "audio: cue6 op5 no-op");
    bad |= check(audio_cue_commands(7, cmds, 16) == 1 && cmds[0].op == 5,
                 "audio: cue7 op6 no-op");
    bad |= check(audio_cue_commands(6, NULL, 0) == 1,
                 "audio: command count without buffer");

    /* Tone projection. */
    bad |= check(audio_cue_events(1, tones, AUDIO_MAX_EVENTS, &trunc) == 2 &&
                 !trunc && tones[0].divisor == 0x3E8 &&
                 tones[1].divisor == 0x3E8 && tones[0].hz == 1193 &&
                 tones[0].ms == 2 && tones[0].flags == 0 &&
                 tones[0].op == 0, "audio: cue1 tones");
    bad |= check(audio_cue_events(2, tones, AUDIO_MAX_EVENTS, &trunc) == 4 &&
                 tones[0].flags == (AUDIO_EV_CLICK | AUDIO_EV_APPROX) &&
                 tones[0].divisor == 0x200 && tones[0].hz == 2330,
                 "audio: cue2 clicks");
    bad |= check(audio_cue_events(3, tones, AUDIO_MAX_EVENTS, &trunc) == 10 &&
                 tones[0].divisor == 50 && tones[9].divisor == 140 &&
                 tones[0].hz == 23863, "audio: cue3 sweep");
    bad |= check(audio_cue_events(6, tones, AUDIO_MAX_EVENTS, &trunc) == 0,
                 "audio: op5 no events");
    bad |= check(audio_cue_events(8, tones, AUDIO_MAX_EVENTS, &trunc) == 1 &&
                 tones[0].flags == AUDIO_EV_REST && tones[0].divisor == 0 &&
                 tones[0].hz == 0, "audio: rest");
    bad |= check(audio_cue_events(9, tones, AUDIO_MAX_EVENTS, &trunc) == 1 &&
                 tones[0].divisor == 5, "audio: op2 step0 guard");
    bad |= check(audio_cue_events(10, tones, AUDIO_MAX_EVENTS, &trunc) == 1,
                 "audio: op3 step0 guard");
    bad |= check(audio_cue_events(3, tones, 3, &trunc) == 3 && trunc,
                 "audio: caller cap");

    /* Invalid/NULL arguments are safe no-ops. */
    bad |= check(audio_cue_events(0, tones, 16, &trunc) == 0 &&
                 audio_cue_events(-1, tones, 16, NULL) == 0 &&
                 audio_cue_events(11, tones, 16, &trunc) == 0 &&
                 audio_cue_commands(11, cmds, 16) == 0,
                 "audio: invalid cue");
    bad |= check(audio_hz_from_divisor(0) == 0 &&
                 audio_hz_from_divisor(0x7D0) == 596 &&
                 audio_hz_from_divisor(0x2710) == 119 &&
                 audio_hz_from_divisor(0xFFFF) == 18 &&
                 audio_hz_from_divisor(1) == 0xFFFF,
                 "audio: hz from divisor");

    /* E4 BLD event -> cue hook (no audio device): the bridge calls
     * audio_play_cue with the operand; a host callback captures the tones. */
    {
        static const u16 E4TAB[] = {
            2, 0x3E8, 3, 1, 0, 0,   /* cue 1 */
            1, 0x1F4, 2, 1, 0, 0,   /* cue 2 */
            0
        };
        u8 img[BLD_BASE + 1];
        BldEvent ev;
        (void)audio_set_cue_table(E4TAB, 13);
        memset(&s_t47cap, 0, sizeof s_t47cap);
        audio_set_play_cb(t47_capture_cb, &s_t47cap);
        memset(img, 0, sizeof img);
        img[BLD_BASE] = 0xFF;
        bad |= check(loop_stage_bld(img, BLD_BASE + 1u, 1000) == 1,
                     "audio: E4 stage");
        memset(&ev, 0, sizeof ev);
        ev.kind = BLD_EV_SOUND;
        ev.op = 0xE4u;
        ev.arg0 = 2u;
        bad |= check(loop_bld_feed_event(&ev) == 1 && s_t47cap.count == 1 &&
                     s_t47cap.divisor[0] == 0x1F4 && s_t47cap.ms[0] == 2,
                     "audio: E4 cue 2 hook");
        bad |= check(loop_bld_event_count(BLD_EV_SOUND) == 1,
                     "audio: E4 counted once");
        /* Invalid cue ids: the bridge counts the event, no tones play. */
        memset(&s_t47cap, 0, sizeof s_t47cap);
        ev.arg0 = 0u;
        bad |= check(loop_bld_feed_event(&ev) == 1 && s_t47cap.count == 0,
                     "audio: E4 cue 0 silent");
        ev.arg0 = 99u;
        bad |= check(loop_bld_feed_event(&ev) == 1 && s_t47cap.count == 0,
                     "audio: E4 unknown cue silent");
        bad |= check(loop_bld_event_count(BLD_EV_SOUND) == 3,
                     "audio: E4 events counted");
        {
            int n = 0;
            const AudioTone *last = audio_last_tones(&n);
            bad |= check(last != NULL && n == 0,
                         "audio: last tones cleared");
        }
        loop_unstage_bld();
        audio_set_play_cb(NULL, NULL);
        audio_clear_cue_table();
    }

    /* Data: the shipped DS:0x5008 cue table in UNBTECH.exe. */
    {
        u8 *exe = (u8 *)malloc(0x40000);
        size_t len = 0;
        if (!exe || !world_read_file("original/exe/UNBTECH.exe", exe,
                                     0x40000, &len)) {
            free(exe);
            selftest_skip("M6.2a cue table", "original/exe/UNBTECH.exe");
        } else if (check(len > (size_t)AUDIO_CUE_TABLE_FILE_OFF + 8u,
                         "audio: EXE size")) {
            free(exe);
        } else {
            static const u16 WANT_WORDS[10] = {
                0x03EA, 1, 0x03E8, 0x1F4, 0x64, 1, 0x0A, 1, 0, 0
            };
            static const u16 WANT_ENTRY[18] = {
                0, 10, 20, 30, 40, 50, 71, 88, 112,
                122, 132, 156, 173, 200, 252, 273, 294, 304
            };
            static const u16 WANT_DIV6[6] = {
                0x7D0, 0xBB8, 0xFA0, 0x1388, 0x1B58, 0x2710
            };
            static const u16 WANT_CNT6[6] = { 1, 2, 2, 1, 1, 1 };
            static const u16 WANT_DIV15[6] = {
                830, 680, 600, 830, 680, 600
            };
            static const u16 WANT_DIV16[6] = {
                550, 450, 390, 500, 400, 340
            };
            static const int WANT_EV[18] = {
                100, 1400, 480, 6, 40, 8, 64, 138, 400,
                4096, 600, 38, 40, 14, 120, 180, 520, 5
            };
            int i;
            /* DS:0x5006 (busy bound) sits right before the stream: the
             * static EXE value is 5; the runtime recalibrates it. */
            bad |= check(exe[0x3F1B6] == 5 && exe[0x3F1B7] == 0,
                         "audio: EXE DS:5006 static bound");
            for (i = 0; i < 10; i++) {
                u16 w = (u16)(exe[AUDIO_CUE_TABLE_FILE_OFF + 2 * i] |
                              (exe[AUDIO_CUE_TABLE_FILE_OFF + 2 * i + 1] << 8));
                bad |= check(w == WANT_WORDS[i], "audio: EXE cue words");
            }
            bad |= check(audio_load_cue_table(exe, len) == 18,
                         "audio: EXE 18 entries");
            bad |= check(audio_cue_count() == 18, "audio: EXE count");
            for (i = 0; i < 18; i++)
                bad |= check(audio_cue_entry(i + 1) == WANT_ENTRY[i],
                             "audio: EXE entry map");
            bad |= check(audio_cue_entry(19) == -1,
                         "audio: EXE cue 19 empty");
            /* cue 1: one op2 command 03EA(0001 03E8 01F4 0064 0001 000A) */
            bad |= check(audio_cue_commands(1, cmds, 16) == 1 &&
                         cmds[0].op == 2 && cmds[0].count == 1 &&
                         cmds[0].param[0] == 1 && cmds[0].param[1] == 0x3E8 &&
                         cmds[0].param[2] == 0x1F4 &&
                         cmds[0].param[3] == 0x64 &&
                         cmds[0].param[4] == 1 && cmds[0].param[5] == 0x0A,
                         "audio: EXE cue1 op2 args");
            bad |= check(audio_cue_events(1, tones, AUDIO_MAX_EVENTS,
                                          &trunc) == 100 &&
                         !trunc && tones[0].divisor == 500 &&
                         tones[1].divisor == 510 &&
                         tones[99].divisor == 1490 &&
                         tones[0].hz == 2386 && tones[99].hz == 800,
                         "audio: EXE cue1 sweep");
            /* cue 6: six tone commands, divisors 07D0..2710, counts
             * 1/2/2/1/1/1 -> 8 events; f = 1193182/divisor. */
            bad |= check(audio_cue_commands(6, cmds, 16) == 6,
                         "audio: EXE cue6 six commands");
            for (i = 0; i < 6; i++)
                bad |= check(cmds[i].op == 0 &&
                             cmds[i].param[0] == WANT_DIV6[i] &&
                             cmds[i].count == WANT_CNT6[i] &&
                             cmds[i].delay == 2,
                             "audio: EXE cue6 command");
            bad |= check(audio_cue_events(6, tones, 64, &trunc) == 8 &&
                         !trunc && tones[0].divisor == 0x7D0 &&
                         tones[1].divisor == 0xBB8 &&
                         tones[2].divisor == 0xBB8 &&
                         tones[3].divisor == 0xFA0 &&
                         tones[4].divisor == 0xFA0 &&
                         tones[5].divisor == 0x1388 &&
                         tones[6].divisor == 0x1B58 &&
                         tones[7].divisor == 0x2710 &&
                         tones[0].hz == 596 && tones[7].hz == 119,
                         "audio: EXE cue6 arpeggio");
            /* cue 15/16: six tone commands each (w0 = 0x14 / 0x1E). */
            bad |= check(audio_cue_commands(15, cmds, 16) == 6 &&
                         audio_cue_commands(16, cmds, 16) == 6,
                         "audio: EXE cue15/16 commands");
            bad |= check(audio_cue_events(15, tones, AUDIO_MAX_EVENTS,
                                          &trunc) == 120 &&
                         tones[0].divisor == WANT_DIV15[0] &&
                         tones[20].divisor == WANT_DIV15[1] &&
                         tones[119].divisor == WANT_DIV15[5],
                         "audio: EXE cue15 tones");
            bad |= check(audio_cue_events(16, tones, AUDIO_MAX_EVENTS,
                                          &trunc) == 180 &&
                         tones[0].divisor == WANT_DIV16[0] &&
                         tones[179].divisor == WANT_DIV16[5],
                         "audio: EXE cue16 tones");
            /* cue 13: four op1 commands with rising p2 00C8/012C/0190/01F4. */
            bad |= check(audio_cue_commands(13, cmds, 16) == 4 &&
                         cmds[0].op == 1 && cmds[1].param[1] == 0x12C &&
                         cmds[2].param[1] == 0x190 &&
                         cmds[3].param[1] == 0x1F4,
                         "audio: EXE cue13 op1 rising");
            /* Per-cue projected event counts + exact 18-cue total. */
            {
                int total = 0;
                for (i = 0; i < 18; i++) {
                    int n = audio_cue_events(i + 1, tones, AUDIO_MAX_EVENTS,
                                             &trunc);
                    bad |= check(n == WANT_EV[i],
                                 "audio: EXE cue event count");
                    total += n;
                }
                bad |= check(total == 8249, "audio: EXE total events");
                bad |= check(audio_cue_events(10, tones, AUDIO_MAX_EVENTS,
                                              &trunc) == AUDIO_MAX_EVENTS &&
                             trunc, "audio: EXE cue10 truncation");
            }
            audio_clear_cue_table();
            free(exe);
        }
    }

    /* The 26 pinned BLD replays are unchanged: E4 only feeds audio (no RNG,
     * text or state writes). */
    bad |= check(bld_replay_pins(0) != 1, "audio: 26 replay pins");

    /* Optional SDL dummy-device smoke: init/play/stop/shutdown must not
     * crash. Audible tone and timing are HARNESS (no audio capture). */
    {
        PlatTone pt[2];
        bool a, b;
        SDL_SetHint(SDL_HINT_AUDIODRIVER, "dummy");
        pt[0].hz = 440; pt[0].ms = 5;
        pt[1].hz = 0;   pt[1].ms = 5;
        a = plat_audio_init();
        b = plat_audio_init();
        bad |= check(a == b, "audio: init idempotent");
        plat_audio_play(pt, 2);
        plat_audio_play(NULL, 0);
        plat_audio_stop();
        plat_audio_shutdown();
        plat_audio_play(pt, 2);   /* after shutdown: silent no-op */
        SDL_ResetHint(SDL_HINT_AUDIODRIVER);
    }
    return bad;
}

/* --- M2.3b: MECHSHAP 376 sprites + 207F:0377 blit + 0800:051B/2A93 -----
 * In-code vectors use a synthetic 32000-byte expanded sheet so extraction
 * geometry, blit clipping/plane order, marker ring/cull/toggle and the 191B
 * formation mapping gate without game data.  The data half (real
 * MECHSHAP.CMP + MAP1) is a loud skip when original/ is absent. */

/* PPM (P6) -> 320x200 chunky EGA indices via the canonical palette. */
static int wo_read_ppm(const char *path, u8 *out)
{
    FILE *f = fopen(path, "rb");
    int w = 0, h = 0, maxv = 0, i, k;
    u8 rgb[SCREEN_N * 3];
    if (!f)
        return 0;
    if (fscanf(f, "P6 %d %d %d", &w, &h, &maxv) != 3 ||
        w != SCREEN_W || h != SCREEN_H || maxv != 255) {
        fclose(f);
        return 0;
    }
    (void)fgetc(f);
    if (fread(rgb, 1, sizeof rgb, f) != sizeof rgb) {
        fclose(f);
        return 0;
    }
    fclose(f);
    for (i = 0; i < SCREEN_N; i++) {
        int hit = -1;
        for (k = 0; k < 16; k++) {
            if (EGA_PALETTE[k][0] == rgb[i * 3] &&
                EGA_PALETTE[k][1] == rgb[i * 3 + 1] &&
                EGA_PALETTE[k][2] == rgb[i * 3 + 2]) {
                hit = k;
                break;
            }
        }
        if (hit < 0)
            return 0;
        out[i] = (u8)hit;
    }
    return 1;
}

/* FNV-1a of the map region (x >= 104) of a chunky framebuffer. */
static u32 wo_map_region_fnv(const u8 *fb)
{
    static u8 region[SCREEN_H * (SCREEN_W - 104)];
    int y, x;
    for (y = 0; y < SCREEN_H; y++)
        for (x = 104; x < SCREEN_W; x++)
            region[(size_t)y * (SCREEN_W - 104) + (size_t)(x - 104)] =
                fb[(size_t)y * SCREEN_W + (size_t)x];
    return s_fnv(region, sizeof region);
}

static int selftest_world_overlay(void)
{
    int bad = 0;
    int i;
    static u8 sheet[MECHSHAP_SHEET_BYTES];
    static u8 page[4][RENDER_PLANE_BYTES];
    static u8 sprite[16];

    /* ---------------- in-code: 1F3D:070A extraction ---------------- */
    bad |= check(!mechshap_load_sheet(NULL, 0), "wo: NULL sheet rejected");
    for (i = 0; i < (int)MECHSHAP_SHEET_BYTES; i++)
        sheet[i] = (u8)(0x40u + (((unsigned)i * 7u +
                                  ((unsigned)i >> 8) * 3u) & 0x3Fu));
    bad |= check(mechshap_load_sheet(sheet, sizeof sheet),
                 "wo: synthetic sheet load");
    bad |= check(mechshap_loaded() && mechshap_desc(MECHSHAP_IDS) == NULL &&
                 mechshap_desc(0) != NULL, "wo: table bounds/loaded");
    {
        const MechshapDesc *d = mechshap_desc(0x92);
        bad |= check(d && d->rows == 24 && d->cols == 3 &&
                     d->data[0] == sheet[0x30 * 0xA0 + 0] &&
                     d->data[4] == sheet[0x30 * 0xA0 + 4],
                     "wo: 0x92 24x24 at (0,0x30)");
        d = mechshap_desc(0x9D);
        bad |= check(d && d->rows == 24 && d->cols == 3 &&
                     d->data[0] == sheet[0x30 * 0xA0 + 0x21 * 4],
                     "wo: 0x9D 24x24 at (0x21,0x30)");
        d = mechshap_desc(0x18);   /* column loop 0x10..0x23 */
        bad |= check(d && d->rows == 8 && d->cols == 1 &&
                     d->data[0] == sheet[0x18 * 0xA0 + 0x14 * 4],
                     "wo: 0x18 from column loop");
        d = mechshap_desc(0x24);   /* first write of the 0x24..0x77 grid */
        bad |= check(d && d->rows == 8 && d->cols == 1 &&
                     d->data[0] == sheet[0x48 * 0xA0 + 0x0C * 4],
                     "wo: 0x24 first grid entry");
        d = mechshap_desc(0x17);   /* column loop */
        bad |= check(d && d->rows == 8 && d->cols == 1 &&
                     d->data[0] == sheet[0x18 * 0xA0 + 0x13 * 4],
                     "wo: 0x17 from column loop");
        d = mechshap_desc(0x77);
        bad |= check(d && d->data[0] == sheet[0x78 * 0xA0 + 0x17 * 4],
                     "wo: 0x77 grid last entry");
        d = mechshap_desc(0x121);
        bad |= check(d && d->data[0] == sheet[0x28 * 0xA0 + 0x1F * 4],
                     "wo: 0x121 i=0x11D");
        d = mechshap_desc(0x122);
        bad |= check(d && d->data[0] == sheet[0x80 * 0xA0 + 0x0C * 4],
                     "wo: 0x122 first of last grid");
        d = mechshap_desc(0x175);
        bad |= check(d && d->data[0] == sheet[0xB0 * 0xA0 + 0x17 * 4],
                     "wo: 0x175 last of last grid");
        d = mechshap_desc(0x176);
        bad |= check(d && d->rows == 11 && d->cols == 2 &&
                     d->data[0] == sheet[0x90 * 0xA0],
                     "wo: 0x176 16x11");
    }
    {
        int all = 1;
        for (i = 0; i < (int)MECHSHAP_IDS; i++) {
            const MechshapDesc *d = mechshap_desc((unsigned)i);
            if (!d || d->rows <= 0 || d->cols <= 0 || d->data == NULL)
                all = 0;
        }
        bad |= check(all, "wo: all 376 ids extracted");
    }

    /* ---------------- in-code: 207F:0377 blit ---------------- */
    {
        MechshapDesc d;
        memset(page, 0, sizeof page);
        sprite[0] = 0x80; sprite[1] = 0x40; sprite[2] = 0x20;
        sprite[3] = 0x10;
        sprite[4] = 0xFF; sprite[5] = 0x00; sprite[6] = 0x00;
        sprite[7] = 0x00;
        d.rows = 2; d.cols = 1; d.data = sprite;
        world_overlay_blit(page, &d, 0, 0, 0);
        bad |= check(page[0][0] == 0x80 && page[1][0] == 0x40 &&
                     page[2][0] == 0x20 && page[3][0] == 0x10,
                     "wo: 0377 plane bytes");
        bad |= check(page[0][40] == 0xFF && page[1][40] == 0 &&
                     page[2][40] == 0 && page[3][40] == 0,
                     "wo: 0377 row 2 mask");
        /* Bit offset 3 spans two bytes; di+1 is OR'ed without a mask. */
        memset(page, 0, sizeof page);
        sprite[0] = 0xFF; sprite[1] = 0xFF; sprite[2] = 0xFF;
        sprite[3] = 0xFF;
        d.rows = 1;
        world_overlay_blit(page, &d, 3, 1, 0);
        bad |= check(page[0][40] == 0x1F && page[0][41] == 0xE0 &&
                     page[3][40] == 0x1F && page[3][41] == 0xE0,
                     "wo: 0377 bit offset 3 spans 2 bytes");
        /* Mask clears only the combined-mask bits. */
        memset(page, 0xAA, sizeof page);
        sprite[0] = 0x0F; sprite[1] = 0; sprite[2] = 0; sprite[3] = 0;
        world_overlay_blit(page, &d, 0, 0, 0);
        bad |= check(page[0][0] == 0xAF && page[1][0] == 0xA0,
                     "wo: 0377 transparent mask");
        /* y clip */
        memset(page, 0, sizeof page);
        sprite[0] = 0x11; sprite[1] = 0; sprite[2] = 0; sprite[3] = 0;
        sprite[4] = 0x22; sprite[5] = 0; sprite[6] = 0; sprite[7] = 0;
        d.rows = 2;
        world_overlay_blit(page, &d, 0, -1, 0);
        bad |= check(page[0][0] == 0x22 && page[0][40] == 0,
                     "wo: 0377 y=-1 skips first row");
        memset(page, 0, sizeof page);
        world_overlay_blit(page, &d, 0, -2, 0);
        bad |= check(page[0][0] == 0, "wo: 0377 y=-rows draws nothing");
        memset(page, 0, sizeof page);
        world_overlay_blit(page, &d, 0, 199, 0);
        bad |= check(page[0][199 * 40] == 0x11,
                     "wo: 0377 y=199 clips to 1 row");
        memset(page, 0, sizeof page);
        world_overlay_blit(page, &d, 0, 200, 0);
        bad |= check(page[0][0] == 0 && page[0][199 * 40] == 0,
                     "wo: 0377 y=200 draws nothing");
        /* x clip (cols = 2: row 0 is 0x11 then 0x22) */
        d.cols = 2;
        memset(page, 0, sizeof page);
        world_overlay_blit(page, &d, -8, 0, 0);
        bad |= check(page[0][0] == 0x22, "wo: 0377 x=-8 drops first column");
        memset(page, 0, sizeof page);
        world_overlay_blit(page, &d, -16, 0, 0);
        bad |= check(page[0][0] == 0, "wo: 0377 x=-16 aborts");
        memset(page, 0, sizeof page);
        world_overlay_blit(page, &d, 312, 0, 0);
        bad |= check(page[0][39] == 0x11, "wo: 0377 x=312 clips to col 39");
        memset(page, 0, sizeof page);
        world_overlay_blit(page, &d, 320, 0, 0);
        bad |= check(page[0][0] == 0 && page[0][39] == 0,
                     "wo: 0377 x=320 draws nothing");
        /* row trim = the 051B header byte edit */
        d.cols = 1;
        memset(page, 0, sizeof page);
        world_overlay_blit(page, &d, 0, 0, 1);
        bad |= check(page[0][0] == 0x11 && page[0][40] == 0,
                     "wo: 0377 row trim 1 draws one row");
        /* NULL arguments are no-ops */
        world_overlay_blit(NULL, &d, 0, 0, 0);
        world_overlay_blit(page, NULL, 0, 0, 0);
    }

    /* ---------------- in-code: 183B:27C9 marker writer ---------------- */
    {
        static BldState bs;
        bld_state_reset(&bs);
        bs.d557 = 0;
        world_overlay_marker_add(&bs, 0x10, 0x1234, 0x0567);
        bad |= check(bs.d457[0] == 0x10 && bs.d497[0] == 0x17 &&
                     bs.d4d7[0] == 0x34 && bs.d517[0] == 0x67 &&
                     bs.d557 == 1, "wo: 27C9 fields");
        bs.d557 = 0x3F;
        world_overlay_marker_add(&bs, 0x11, 0, 0);
        bad |= check(bs.d457[0x3F] == 0x11 && bs.d557 == 0,
                     "wo: 27C9 ring wraps 3F->0");
    }

    /* ---------------- in-code: 0800:2A93 marker layer ---------------- */
    {
        static BldState bs;
        static GameState gs;
        bld_state_reset(&bs);
        memset(&gs, 0, sizeof gs);
        gs.cursor_x = 0x00F0;
        gs.cursor_y = 0x1000;
        bs.d457[0] = 0x00;
        bs.d497[0] = 0x01;   /* X high nibble 1, Y high nibble 0 */
        bs.d4d7[0] = 0x70;   /* X = 0x170 */
        bs.d517[0] = 0x74;   /* Y = 0x074: relY = -0xF80 -> masked 0 */
        memset(page, 0, sizeof page);
        world_overlay_markers(page, &bs, gs.cursor_x, gs.cursor_y);
        bad |= check(page[0][26] != 0 || page[1][26] != 0 ||
                     page[2][26] != 0 || page[3][26] != 0,
                     "wo: 2A93 marker paints at (0xD0,0)");
        bs.d457[0] = 0x7C;
        memset(page, 0, sizeof page);
        world_overlay_markers(page, &bs, gs.cursor_x, gs.cursor_y);
        bad |= check(bs.d457[0] == 0x7D, "wo: 2A93 0x7C->0x7D");
        memset(page, 0, sizeof page);
        world_overlay_markers(page, &bs, gs.cursor_x, gs.cursor_y);
        bad |= check(bs.d457[0] == 0x7C, "wo: 2A93 0x7D->0x7C");
        /* The walk reaches entry 63 too. */
        bs.d457[0] = 0x00;
        bs.d457[BLD_MARK_N - 1] = 0x7C;
        bs.d497[BLD_MARK_N - 1] = 0x01;
        bs.d4d7[BLD_MARK_N - 1] = 0x70;
        bs.d517[BLD_MARK_N - 1] = 0x74;
        memset(page, 0, sizeof page);
        world_overlay_markers(page, &bs, gs.cursor_x, gs.cursor_y);
        bad |= check(bs.d457[BLD_MARK_N - 1] == 0x7D,
                     "wo: 2A93 reaches entry 63");

        /* Window passes but the borrow-flag compare rejects. */
        bld_state_reset(&bs);
        bs.d457[0] = 0x00;
        bs.d497[0] = 0x00;
        bs.d4d7[0] = 0xB8;   /* X = 0x0B8 */
        bs.d517[0] = 0x80;   /* Y = 0x080 */
        gs.cursor_x = 0x0045;
        gs.cursor_y = 0x1000;
        memset(page, 0, sizeof page);
        world_overlay_markers(page, &bs, gs.cursor_x, gs.cursor_y);
        bad |= check(page[0][0x60 * 40 + 13] == 0 &&
                     page[1][0x60 * 40 + 13] == 0,
                     "wo: 2A93 borrow flag culls");
    }

    /* ---------------- in-code: formation 191B tables ---------------- */
    {
        static BldState bs;
        static GameState gs;
        bld_state_reset(&bs);
        memset(&gs, 0, sizeof gs);
        gs.cursor_x = 0x0080;
        gs.cursor_y = 0x0080;
        bs.units[0] = 0;
        bs.units[0x0C] = 8;
        bs.units[0x11] = 0;
        bs.units[0x11 + 0x0C] = 8;
        bs.units[0x22] = 0;
        bs.units[0x22 + 0x0C] = 8;
        bs.room.story[0][0] = 0x4C;
        world_overlay_formation(&bs, &gs);
        bad |= check(bs.pos_4004[4] == 0x80 && bs.pos_4036[4] == 0x80 &&
                     bs.pos_406a[4] == 1,
                     "wo: formation party0 no delta");
        bad |= check(bs.pos_4004[5] == 0x80 && bs.pos_4036[5] == 0x7F,
                     "wo: formation party1 dy=-1");
        bad |= check(bs.pos_4004[6] == 0x80 && bs.pos_4036[6] == 0x1001,
                     "wo: formation party2 dy=+1 packed carry");
        bad |= check(bs.pos_4004[0] == 0x80 && bs.pos_4036[0] == 0x7E &&
                     bs.pos_406a[0] == 1, "wo: formation story0 dy=-2");
    }

    /* ---------------- in-code: 0800:051B gating/layers ---------------- */
    {
        static BldState bs;
        static GameState gs;
        static WorldOverlayState st;
        WorldOverlayCounts cnt;
        bld_state_reset(&bs);
        memset(&gs, 0, sizeof gs);
        gs.cursor_x = 0x0F0;
        gs.cursor_y = 0x1000;
        world_overlay_state_reset(&st);
        memset(page, 0, sizeof page);
        cnt = world_overlay_units(page, &bs, &gs, &st, NULL, 0);
        bad |= check(cnt.party == 0 && st.unit_count == 0,
                     "wo: 051B empty party");
        bs.units[0] = 0;
        bs.units[0x0C] = 8;
        bs.pos_409a[0] = 0;
        bs.d55e[0] = 0x92;
        cnt = world_overlay_units(page, &bs, &gs, &st, NULL, 0);
        bad |= check(cnt.party == 1 && st.unit_count == 1 &&
                     st.frame_32b2[0] == 0, "wo: 051B party0 drawn");
        bs.units[0x0C] = 7;
        cnt = world_overlay_units(page, &bs, &gs, &st, NULL, 0);
        bad |= check(cnt.party == 0 && st.unit_count == 0,
                     "wo: 051B C620<8 gate");
        bld_state_reset(&bs);
        world_overlay_state_reset(&st);
        bs.room.story[0][0] = 0x4C;
        st.d1f9[0] = 1;
        bs.pos_4004[0x10] = 0x170;
        bs.pos_4036[0x10] = 0x0080;
        cnt = world_overlay_units(page, &bs, &gs, &st, NULL, 0);
        bad |= check(cnt.story == 1, "wo: 051B story slot drawn");
        bad |= check(cnt.fade == 1, "wo: 051B fade descriptor drawn");
        bad |= check(bs.pos_4004[0] == 0x0F0 && bs.pos_4036[0] == 0x007E,
                     "wo: 051B formation tail rewrites story0");
        st.d1f9[0] = 0;
        cnt = world_overlay_units(page, &bs, &gs, &st, NULL, 0);
        bad |= check(cnt.story == 0 && cnt.fade == 1,
                     "wo: 051B D1F9 gate");
        /* D346 suppresses the 2A93 marker layer inside 051B. */
        bs.d457[0] = 0x7C;
        bs.d497[0] = 0x01;
        bs.d4d7[0] = 0x70;
        bs.d517[0] = 0x74;
        gs.starmap_flag = 1;
        (void)world_overlay_units(page, &bs, &gs, &st, NULL, 0);
        bad |= check(bs.d457[0] == 0x7C, "wo: 051B D346 skips 2A93");
        gs.starmap_flag = 0;
        (void)world_overlay_units(page, &bs, &gs, &st, NULL, 0);
        bad |= check(bs.d457[0] == 0x7D, "wo: 051B runs 2A93 when D346=0");
    }

    /* ---------------- in-code: commit never touches the panel --------- */
    {
        static u8 ac[4][RENDER_PLANE_BYTES];
        static u8 a0[4][RENDER_PLANE_BYTES];
        memset(ac, 0x33, sizeof ac);
        memset(a0, 0xAA, sizeof a0);
        render_world_commit(a0, ac);
        bad |= check(a0[0][0] == 0xAA && a0[0][12] == 0xAA &&
                     a0[0][13] == 0x33 && a0[0][39] == 0x33 &&
                     a0[3][199 * 40 + 39] == 0x33,
                     "wo: commit leaves panel cols 0..12");
    }

    /* ---------------- data: MECHSHAP + fresh MAP1 frame ------------- */
    {
        static u8 raw[65536];
        size_t len = 0;
        if (!world_read_file("original/cmp/MECHSHAP.CMP", raw, sizeof raw,
                             &len)) {
            selftest_skip("wo MECHSHAP sprites", "original/cmp/MECHSHAP.CMP");
        } else if (!check(mechshap_load(raw, len), "wo: MECHSHAP load")) {
            static const u32 SPRITE_FNV[12] = {
                0xA27BCEB3u, 0x5975933Cu, 0x238852B5u, 0x0F5DB4A0u,
                0x62498916u, 0x9DD87C5Eu, 0xD4A37CB5u, 0x4D55563Du,
                0x42F3275Bu, 0x4E98E02Bu, 0xB43A780Bu, 0x0197D600u
            };
            int sprites_ok = 1;
            for (i = 0; i < 12; i++) {
                const MechshapDesc *d = mechshap_desc((unsigned)(0x92 + i));
                if (!d || d->rows != 24 || d->cols != 3 ||
                    s_fnv(d->data, (size_t)d->rows * (size_t)d->cols * 4) !=
                        SPRITE_FNV[i])
                    sprites_ok = 0;
            }
            bad |= check(sprites_ok,
                         "wo: 0x92..0x9D 12x 24x24 sprite fnv pins");
            bad |= check(mechshap_desc(0x176)->rows == 11 &&
                         mechshap_desc(0x176)->cols == 2 &&
                         mechshap_desc(0x177)->rows == 11 &&
                         mechshap_desc(0x177)->cols == 2,
                         "wo: 0x176/0x177 16x11 geometry");
        }
    }
    {
        static u8 basefb[SCREEN_N];
        u32 hbase = 0, hov = 0, hfull = 0;
        memset(&g, 0, sizeof g);
        g.w014A = 1;
        g.w4FBA = 2;
        if (!loop_new_game()) {
            selftest_skip("wo fresh MAP1 overlay", "original/mtp/MAP1.MTP");
        } else {
            bad |= check(loop_world_paint(), "wo: base paint");
            memcpy(basefb, g_fb, sizeof basefb);
            hbase = s_fnv(g_fb, SCREEN_N);
            bad |= check(hbase == 0x85A1485Eu,
                         "wo: base frame pin unchanged 85A1485E");
            bad |= check(loop_world_paint_overlay(loop_new_game_bld_mut()),
                         "wo: overlay paint");
            hov = s_fnv(g_fb, SCREEN_N);
            {
                int minx = SCREEN_W, miny = SCREEN_H, maxx = -1, maxy = -1;
                int ndiff = 0;
                for (i = 0; i < SCREEN_N; i++) {
                    if (g_fb[i] == basefb[i])
                        continue;
                    ndiff++;
                    if (i % SCREEN_W < minx) minx = i % SCREEN_W;
                    if (i % SCREEN_W > maxx) maxx = i % SCREEN_W;
                    if (i / SCREEN_W < miny) miny = i / SCREEN_W;
                    if (i / SCREEN_W > maxy) maxy = i / SCREEN_W;
                }
                bad |= check(ndiff > 0 && minx >= 208 && maxx <= 231 &&
                             miny >= 96 && maxy <= 119,
                             "wo: fresh overlay diff inside 24x24 at (208,96)");
            }
            /* Exact reconstruction: base frame -> planes -> one 0377 blit of
             * descriptor 0x92 at (208,96) -> commit -> chunky must equal the
             * overlay frame byte for byte (proves it is the ONLY sprite and
             * that no frame trim applies in the fresh state). */
            {
                static u8 b0[4][RENDER_PLANE_BYTES];
                static u8 ac2[4][RENDER_PLANE_BYTES];
                static u8 cmpfb[SCREEN_N];
                int y, xx, p;
                memset(b0, 0, sizeof b0);
                for (y = 0; y < SCREEN_H; y++) {
                    for (xx = 0; xx < SCREEN_W; xx++) {
                        u8 v = basefb[(size_t)y * SCREEN_W + (size_t)xx];
                        for (p = 0; p < 4; p++)
                            if ((v & (1u << p)) != 0)
                                b0[p][(size_t)y * 40 + (size_t)(xx >> 3)] |=
                                    (u8)(0x80u >> (xx & 7));
                    }
                }
                /* The fresh 4DC7 vector leaves D55E[0] = 0 (the roller's
                 * first post-dither draw is even), so 051B draws descriptor
                 * 0 (409A[0] + D55E[0]); id 0x92 needs D55E[0] = 0x92 (e.g.
                 * the BLD 0x1B tail).  The audit's "id 0x92" is corrected
                 * here - never fit. */
                unsigned id0 = (unsigned)(loop_new_game_bld()->pos_409a[0] +
                                          loop_new_game_bld()->d55e[0]);
                bad |= check(id0 == 0u, "wo: fresh party sprite id 0");
                memcpy(ac2, b0, sizeof ac2);
                world_overlay_blit(ac2, mechshap_desc(id0), 208, 96, 0);
                render_world_commit(b0, ac2);
                render_planar_to_chunky(cmpfb, b0);
                bad |= check(memcmp(cmpfb, g_fb, SCREEN_N) == 0,
                             "wo: overlay == base + one party blit");
            }
            bad |= check(loop_world_paint_overlay(loop_new_game_bld_mut()),
                         "wo: overlay paint twice");
            bad |= check(s_fnv(g_fb, SCREEN_N) == hov,
                         "wo: overlay deterministic");
            bad |= check(hov == 0x6508C370u,
                         "wo: overlay frame pin 6508C370");
            bad |= check(loop_world_paint_full(), "wo: full paint");
            hfull = s_fnv(g_fb, SCREEN_N);
            bad |= check(hfull == 0x2D44F422u,
                         "wo: full map+overlay+panel pin 2D44F422");
            bad |= check(wp_left_panel_fnv(g_fb) == 0x7DF2D70Bu,
                         "wo: panel pin unchanged 7DF2D70B");
            fprintf(stderr, "selftest: wo base %08X overlay %08X full %08X\n",
                    (unsigned)hbase, (unsigned)hov, (unsigned)hfull);
            /* --render-world CLI parity for the map region (last: it
             * resets the world session). */
            {
                static u8 clifb[SCREEN_N];
                const char *path = "/tmp/opencode/wo_cli.ppm";
                u32 map_fnv = wo_map_region_fnv(g_fb);
                bad |= check(loop_render_world_cli("MAP1", path) == 0,
                             "wo: --render-world CLI");
                if (wo_read_ppm(path, clifb))
                    bad |= check(wo_map_region_fnv(clifb) == map_fnv,
                                 "wo: CLI map region == overlay paint");
                else
                    bad |= check(0, "wo: CLI PPM read");
            }
        }
    }
    return bad;
}

/* --- M2.3c world animation: 1732 streams, 240B tiles, 24C2 wander ------- */
static u16 wa_scripted_rng(void *ctx)
{
    unsigned *n = (unsigned *)ctx;
    (*n)++;
    return 0x15u;
}

struct WaMoveRec {
    int calls;
    int unit;
    u16 dest_x, dest_y;
    s16 dx, dy;
    u16 flag;
};

static int wa_capture_move(void *ctx, int unit, u16 dest_x, u16 dest_y,
                           s16 dx, s16 dy, u16 flag, u16 *out_x, u16 *out_y)
{
    struct WaMoveRec *r = (struct WaMoveRec *)ctx;
    r->calls++;
    r->unit = unit;
    r->dest_x = dest_x;
    r->dest_y = dest_y;
    r->dx = dx;
    r->dy = dy;
    r->flag = flag;
    *out_x = dest_x;
    *out_y = dest_y;
    return 1;
}

static int selftest_world_anim(void)
{
    int bad = 0;
    int i;

    /* ---------------- in-code: 0800:1732 stream reader -------------- */
    {
        WorldAnimStream s;
        u8 marker = 0xAA;
        int id = -1;
        world_anim_stream_init(&s, NULL, 0);
        bad |= check(!world_anim_stream_next(&s, &marker, &id),
                     "wa: 1732 NULL stream ends");
        bad |= check(!world_anim_stream_next(NULL, &marker, &id),
                     "wa: 1732 NULL state");
        world_anim_stream_init(&s, WORLD_ANIM_STREAMS_BYTES[0],
                               WORLD_ANIM_STREAM_LEN);
        bad |= check(world_anim_stream_next(&s, &marker, &id) && id == 0 &&
                     marker == 0, "wa: 1732 FD 00 marker then id 0");
        bad |= check(world_anim_stream_next(&s, &marker, &id) && id == 1 &&
                     world_anim_stream_next(&s, &marker, &id) && id == 2 &&
                     world_anim_stream_next(&s, &marker, &id) && id == 3,
                     "wa: 1732 slot0 dir0 cycles 1,2,3");
        bad |= check(world_anim_stream_next(&s, &marker, &id) && id == 0,
                     "wa: 1732 FE 05 rewinds to 0");
        bad |= check(world_anim_stream_next(&s, &marker, &id) && id == 1,
                     "wa: 1732 cycle re-entered at 1");
    }
    {
        /* 0xFE n rewinds n from the byte after the count. */
        static const u8 S[] = { 0x05, 0x06, 0x07, 0xFE, 0x02 };
        WorldAnimStream s;
        u8 marker = 0;
        int id = -1;
        world_anim_stream_init(&s, S, sizeof S);
        bad |= check(world_anim_stream_next(&s, &marker, &id) && id == 5 &&
                     world_anim_stream_next(&s, &marker, &id) && id == 6 &&
                     world_anim_stream_next(&s, &marker, &id) && id == 7,
                     "wa: 1732 literal run 5,6,7");
        bad |= check(world_anim_stream_next(&s, &marker, &id) && id == 7 &&
                     s.pos == 3, "wa: 1732 FE 02 pointer 4->2");
        /* 0xFE underflow is an API guard (16-bit offset would wrap). */
        {
            static const u8 BAD[] = { 0xFE, 0x09 };
            WorldAnimStream b;
            world_anim_stream_init(&b, BAD, sizeof BAD);
            bad |= check(!world_anim_stream_next(&b, &marker, &id),
                         "wa: 1732 FE underflow guarded");
        }
    }
    {
        /* 0x80..0xFC ignored; 0xFF cannot progress (latent ASM loop). */
        static const u8 S[] = { 0x80, 0xFC, 0x07 };
        static const u8 F[] = { 0xFF, 0x05 };
        WorldAnimStream s;
        u8 marker = 0;
        int id = -1;
        world_anim_stream_init(&s, S, sizeof S);
        bad |= check(world_anim_stream_next(&s, &marker, &id) && id == 7,
                     "wa: 1732 0x80/0xFC ignored");
        world_anim_stream_init(&s, F, sizeof F);
        bad |= check(!world_anim_stream_next(&s, &marker, &id) && s.pos == 0,
                     "wa: 1732 0xFF rewind-one loop bounded");
    }
    {
        /* Every shipped stream: FD marker, four ids, FE rewind. */
        int ok = 1;
        for (i = 0; i < WORLD_ANIM_STREAMS; i++) {
            WorldAnimStream s;
            u8 marker = 0xFF;
            int id = -1, k;
            world_anim_stream_init(&s, WORLD_ANIM_STREAMS_BYTES[i],
                                   WORLD_ANIM_STREAM_LEN);
            if (!world_anim_stream_next(&s, &marker, &id) ||
                marker != (u8)(i & 7))
                ok = 0;
            for (k = 0; k < 4; k++)
                if (!world_anim_stream_next(&s, &marker, &id) || id > 0x1F)
                    ok = 0;
            if (!world_anim_stream_next(&s, &marker, &id))
                ok = 0;
        }
        bad |= check(ok, "wa: 16 streams FD+4 ids+FE cycle");
    }

    /* ---------------- in-code: 0800:231D facing dispatch ------------- */
    {
        WorldAnimState st;
        BldState bs;
        int n;
        bld_state_reset(&bs);
        world_anim_reset(&st);
        bs.room.story[0][0] = 0x4C;   /* slot 0 active; 1..3 stay 0xFF */
        n = world_anim_facing_key(&st, &bs, 4);
        bad |= check(n == 9, "wa: 231D advances slot0 + slots 4..B");
        bad |= check(st.sprite_409a[0] == 8 && st.marker_396c[0] == 4,
                     "wa: 231D slot0 south id 8");
        bad |= check(st.sprite_409a[4] == 0x10 && st.marker_396c[4] == 4,
                     "wa: 231D slot4 south id 0x10");
        bad |= check(st.sprite_409a[0xB] == 0x10,
                     "wa: 231D slot0xB south id 0x10");
        world_anim_sync_party(&st, &bs);
        bad |= check(bs.pos_409a[0] == 8 && bs.pos_396c[0] == 4 &&
                     bs.pos_409a[4] == 0x10,
                     "wa: 231D sync pos_409a/pos_396c");
        (void)world_anim_facing_key(&st, &bs, 4);
        bad |= check(st.sprite_409a[0] == 9, "wa: 231D slot0 next id 9");
        (void)world_anim_facing_key(&st, &bs, 6);
        bad |= check(st.sprite_409a[0] == 0x0F && st.marker_396c[0] == 6,
                     "wa: 231D west resets to stream 6");
        bs.room.story[0][0] = 0xFF;
        st.sprite_409a[0] = 0x55;
        (void)world_anim_facing_key(&st, &bs, 2);
        bad |= check(st.sprite_409a[0] == 0x55 && st.marker_396c[0] == 6,
                     "wa: 231D story FF gate skips slot0");
        bad |= check(world_anim_direction_stream(0, 4) ==
                     WORLD_ANIM_STREAMS_BYTES[4] &&
                     world_anim_direction_stream(4, 4) ==
                     WORLD_ANIM_STREAMS_BYTES[12] &&
                     world_anim_direction_stream(0xB, 0) ==
                     WORLD_ANIM_STREAMS_BYTES[8],
                     "wa: direction stream slot groups");
        bad |= check(world_anim_direction_for_key(KEY_UP) == 0 &&
                     world_anim_direction_for_key(KEY_RIGHT) == 2 &&
                     world_anim_direction_for_key(KEY_DOWN) == 4 &&
                     world_anim_direction_for_key(KEY_LEFT) == 6 &&
                     world_anim_direction_for_key(KEY_PGDN) == 3 &&
                     world_anim_direction_for_key(KEY_ENTER) == -1,
                     "wa: DS:0x160 key -> direction");
    }

    /* ---------------- in-code: 207F:0572 / 0A9F / 240B -------------- */
    {
        u8 v[8] = { 0x10, 0x20, 0x40, 0x80, 0xAA, 0xBB, 0xCC, 0xDD };
        bad |= check(world_anim_expand_0572(v, 8) == 8,
                     "wa: 0572 processes 8 bytes");
        bad |= check(v[0] == 0x80 && v[1] == 0x20 && v[2] == 0x08 &&
                     v[3] == 0x02, "wa: 0572 10 20 40 80 -> 80 20 08 02");
        bad |= check(world_anim_expand_0572(v, 6) == 4,
                     "wa: 0572 complete groups only");
        bad |= check(world_anim_expand_0572(NULL, 4) == 0,
                     "wa: 0572 NULL");
    }
    {
        static u8 src[WORLD_ANIM_SRC_BYTES];
        u8 page[4][RENDER_PLANE_BYTES];
        u8 frame[128];
        WorldAnimState st;
        unsigned base = 0x57u * WORLD_ANIM_TILE_PLANE;
        for (i = 0; i < 128; i++)
            frame[i] = (u8)i;
        memset(page, 0, sizeof page);
        world_anim_tile_0a9f(page, 0x57, frame);
        bad |= check(page[0][base] == 0 && page[1][base] == 1 &&
                     page[2][base] == 2 && page[3][base] == 3 &&
                     page[0][base + 1] == 4 && page[3][base + 1] == 7,
                     "wa: 0A9F plane interleave");
        bad |= check(page[0][base + 2] == 8 && page[0][base + 31] == 0x7C &&
                     page[3][base + 31] == 0x7F && page[0][base + 32] == 0,
                     "wa: 0A9F 32 B/plane, bounded");
        for (i = 0; i < (int)sizeof src; i++)
            src[i] = (u8)(i * 13 + 1);
        memset(page, 0, sizeof page);
        bad |= check(world_anim_tile_apply(src, sizeof src, 1, page),
                     "wa: tile apply phase 1");
        bad |= check(page[0][0x57 * 32] == src[0x80] &&
                     page[1][0x57 * 32] == src[0x81] &&
                     page[0][0x58 * 32] == src[0x80 + 0x180],
                     "wa: tile phase offset + 0x180 stride");
        bad |= check(!world_anim_tile_apply(src, 0x100, 0, page),
                     "wa: tile short source rejected before writes");
        bad |= check(!world_anim_tile_apply(src, sizeof src, 3, page),
                     "wa: tile phase 3 rejected");
        world_anim_reset(&st);
        bad |= check(st.w5800 == 0, "wa: 240B phase starts 0");
        bad |= check(world_anim_tile_240b(&st, src, sizeof src, page, 0, 2) &&
                     st.w5800 == 1, "wa: 240B phase 0->1");
        bad |= check(world_anim_tile_240b(&st, src, sizeof src, page, 0, 2) &&
                     st.w5800 == 2, "wa: 240B phase 1->2");
        bad |= check(world_anim_tile_240b(&st, src, sizeof src, page, 0, 2) &&
                     st.w5800 == 0, "wa: 240B phase 2->0 wrap");
        bad |= check(!world_anim_tile_240b(&st, src, sizeof src, page, 1, 2) &&
                     st.w5800 == 0, "wa: 240B 3988 guard no phase");
        bad |= check(!world_anim_tile_240b(&st, src, sizeof src, page, 0, 0) &&
                     st.w5800 == 1, "wa: 240B non-EGA phase only");
        bad |= check(!world_anim_tile_240b(NULL, src, sizeof src, page, 0, 2),
                     "wa: 240B NULL state");
    }

    /* ---------------- in-code: 0800:24C2 NPC wander ----------------- */
    {
        BldState bs;
        GameState gs;
        WorldAnimState st;
        bld_state_reset(&bs);
        memset(&gs, 0, sizeof gs);
        world_anim_reset(&st);
        world_anim_npc_24c2(NULL, &gs, &st, NULL, NULL, NULL, NULL);
        world_anim_npc_24c2(&bs, &gs, &st, NULL, NULL, NULL, NULL);
        bad |= check(gs.cursor_x == 0 && gs.cursor_y == 0,
                     "wa: 24C2 cursor restored");
        /* Timer decrement, expiry staging and the D339 forced expiry. */
        bs.pos_rec[0].b9 = 2;
        bs.pos_rec[0].b8 = 0x30;
        bs.pos_x_table[3] = 0x1234;
        bs.pos_y_table[3] = 0x2345;
        world_anim_npc_24c2(&bs, &gs, &st, NULL, NULL, NULL, NULL);
        bad |= check(bs.pos_rec[0].b9 == 1, "wa: 24C2 timer decrement");
        world_anim_npc_24c2(&bs, &gs, &st, NULL, NULL, NULL, NULL);
        bad |= check(bs.pos_rec[0].b9 == 0 && bs.pos_save_x[0] == 0x1234 &&
                     bs.pos_save_y[0] == 0x2345,
                     "wa: 24C2 timer expiry stages waypoints");
        bs.pos_rec[0].b9 = 1;
        bs.state[0x2D] = 1;
        world_anim_npc_24c2(&bs, &gs, &st, NULL, NULL, NULL, NULL);
        bad |= check(bs.pos_rec[0].b9 == 0xFE,
                     "wa: 24C2 D339 forces slot0 expiry");
    }
    {
        /* Visibility window, captured 1631 args, arrival RNG and retarget. */
        BldState bs;
        GameState gs;
        WorldAnimState st;
        struct WaMoveRec rec;
        unsigned rng_calls = 0;
        int j;
        bld_state_reset(&bs);
        memset(&gs, 0, sizeof gs);
        world_anim_reset(&st);
        memset(&rec, 0, sizeof rec);
        bs.pos_rec[0].b8 = 0x03;
        bs.pos_rec[0].b9 = 0;
        bs.pos_rec[0].w4 = 0x100;
        bs.pos_rec[0].w6 = 0x108;
        for (j = 1; j < 8; j++)
            bs.pos_rec[j].w4 = 0x7777;   /* no arrival for the other slots */
        bs.pos_4004[0x10] = 0x100;
        bs.pos_4036[0x10] = 0x108;
        bs.pos_cell_lookup[3] = 6;
        bs.pos_x_table[6] = 0x210;
        bs.pos_y_table[6] = 0x310;
        gs.cursor_x = 0x100;
        gs.cursor_y = 0x100;
        st.facing_3920[0x10] = 4;
        st.marker_396c[0x10] = 0;
        world_anim_npc_24c2(&bs, &gs, &st, wa_capture_move, &rec,
                            wa_scripted_rng, &rng_calls);
        bad |= check(rec.calls == 1 && rec.unit == 0x10 &&
                     rec.dest_x == 0x100 && rec.dest_y == 0x108 &&
                     rec.flag == 1, "wa: 24C2 1631 call unit/dest/flag");
        bad |= check(rec.dx == 0x9A && rec.dy == 0x14,
                     "wa: 24C2 1631 dx/dy wrap + 0x1A/0x0C");
        bad |= check(rng_calls == 1 && bs.pos_rec[0].b9 == 0x15,
                     "wa: 24C2 arrival RNG&0x1F timer");
        bad |= check(bs.pos_4004[0x10] == 0 && bs.pos_4036[0x10] == 0,
                     "wa: 24C2 arrival clears position");
        bad |= check(bs.pos_rec[0].b8 == 0x36 && bs.pos_rec[0].w4 == 0x210 &&
                     bs.pos_rec[0].w6 == 0x310,
                     "wa: 24C2 arrival remaps facing/waypoints");
        bad |= check(st.sprite_409a[0x10] == 0x10 &&
                     st.marker_396c[0x10] == 4,
                     "wa: 24C2 advances 1732 stream");
        bad |= check(st.npc_visible[0] == 1, "wa: 24C2 42F6 visible set");
        bad |= check(gs.cursor_x == 0x100 && gs.cursor_y == 0x100,
                     "wa: 24C2 cursor restore after arrival");
    }
    {
        /* No arrival while the unit is away from its destination. */
        BldState bs;
        GameState gs;
        WorldAnimState st;
        unsigned rng_calls = 0;
        bld_state_reset(&bs);
        memset(&gs, 0, sizeof gs);
        world_anim_reset(&st);
        bs.pos_rec[0].w4 = 0x140;
        bs.pos_rec[0].w6 = 0x140;
        bs.pos_4004[0x10] = 0x100;
        bs.pos_4036[0x10] = 0x108;
        gs.cursor_x = 0x100;
        gs.cursor_y = 0x100;
        world_anim_npc_24c2(&bs, &gs, &st, NULL, NULL,
                            wa_scripted_rng, &rng_calls);
        bad |= check(rng_calls == 0 && bs.pos_rec[0].b9 == 0,
                     "wa: 24C2 no arrival away from destination");
    }

    /* ---------------- data: EXE tables (loud skip) ------------------ */
    {
        static u8 exe[0x40000];
        FILE *f = open_repo_file("original/exe/UNBTECH.exe");
        if (!f) {
            selftest_skip("wa EXE tables", "original/exe/UNBTECH.exe");
        } else {
            size_t exe_len = fread(exe, 1, sizeof exe, f);
            fclose(f);
            if (check(exe_len == 260528u, "wa: EXE size")) return 1;
            bad |= check(memcmp(exe + 0x2B4F0, WORLD_ANIM_STREAMS_BYTES,
                                WORLD_ANIM_STREAMS *
                                WORLD_ANIM_STREAM_LEN) == 0,
                         "wa: facing streams == EXE 0x2B4F0");
            bad |= check(memcmp(exe + 0x3A660, WORLD_ANIM_TILES,
                                WORLD_ANIM_TILE_COUNT) == 0,
                         "wa: 240B tile ids == DS:0x4B0");
            {
                static const int KEYS[5] = { KEY_UP, KEY_RIGHT, KEY_DOWN,
                                             KEY_LEFT, KEY_PGDN };
                static const int DIRS[5] = { 0, 2, 4, 6, 3 };
                int ok = 1;
                for (i = 0; i < 5; i++) {
                    u16 k = (u16)(exe[0x3A310 + DIRS[i] * 2] |
                                  (exe[0x3A311 + DIRS[i] * 2] << 8));
                    if (k != (u16)(s16)(s8)(u8)KEYS[i] ||
                        world_anim_direction_for_key(KEYS[i]) != DIRS[i])
                        ok = 0;
                }
                bad |= check(ok, "wa: DS:0x160 key words == GameKey mapping");
            }
            {
                int ok = 1;
                for (i = 0; i < 8; i++) {
                    u16 o0 = (u16)(exe[0x3A40A + i * 4] |
                                   (exe[0x3A40B + i * 4] << 8));
                    u16 o1 = (u16)(exe[0x3A42A + i * 4] |
                                   (exe[0x3A42B + i * 4] << 8));
                    u16 g0 = (u16)(exe[0x3A40C + i * 4] |
                                   (exe[0x3A40D + i * 4] << 8));
                    u16 g1 = (u16)(exe[0x3A42C + i * 4] |
                                   (exe[0x3A42D + i * 4] << 8));
                    if (o0 != 0x270 + i * 8 || o1 != 0x2B0 + i * 8 ||
                        g0 != 0x27E8 || g1 != 0x27E8)
                        ok = 0;
                }
                bad |= check(ok, "wa: DS:0x25A/0x27A point at stream table");
            }
        }
    }

    /* ---------------- data: ANIMATE source vs live A400 ------------- */
    {
        static u8 raw[65536];
        static u8 nib[ASSET_FULL];
        static u8 src[WORLD_ANIM_SRC_BYTES];
        static u8 page[4][RENDER_PLANE_BYTES];
        static u8 live[65536];
        size_t len = 0;
        int have = 1, p;
        for (p = 0; p < 4; p++) {
            char path[160];
            FILE *f;
            snprintf(path, sizeof path, "%s/map_plane%d.bin",
                     WORLD_LIVE_A400_DIR, p);
            f = fopen(path, "rb");
            if (!f) { have = 0; break; }
            fclose(f);
        }
        memset(page, 0, sizeof page);
        if (!world_read_file("original/icn/BTTLTECH.ICN", raw, sizeof raw,
                             &len)) {
            selftest_skip("wa ANIMATE source", "original/icn/BTTLTECH.ICN");
        } else if (!have) {
            selftest_skip("wa live A400",
                          WORLD_LIVE_A400_DIR "/map_plane*.bin");
        } else if (check(render_a400_from_icn(raw, len, page),
                         "wa: BTTLTECH A400 for live diff")) {
            if (!world_read_file("original/icn/ANIMATE.ICN", raw,
                                 sizeof raw, &len) ||
                !render_icn_load(raw, len, nib) ||
                !world_anim_source_from_animate(nib, ASSET_FULL, src)) {
                bad |= check(0, "wa: ANIMATE source derivation");
            } else {
                bad |= check(world_anim_tile_apply(src, sizeof src, 0, page),
                             "wa: ANIMATE phase 0 applies");
                for (p = 0; p < 4; p++) {
                    char path[160];
                    FILE *f;
                    size_t n;
                    snprintf(path, sizeof path, "%s/map_plane%d.bin",
                             WORLD_LIVE_A400_DIR, p);
                    f = fopen(path, "rb");
                    n = fread(live, 1, sizeof live, f);
                    fclose(f);
                    if (n != sizeof live) {
                        bad |= check(0, "wa: live plane size 64K");
                        break;
                    }
                    bad |= check(memcmp(live + 0x4000, page[p], 0x1F40) == 0,
                                 "wa: ANIMATE phase 0 == live A400 plane");
                }
            }
        }
    }

    /* ---------------- data: fresh pins + movement repaint ----------- */
    {
        static u8 basefb[SCREEN_N];
        memset(&g, 0, sizeof g);
        g.w014A = 1;
        g.w4FBA = 2;
        if (!loop_new_game()) {
            selftest_skip("wa fresh MAP1 pins", "original/mtp/MAP1.MTP");
        } else {
            bad |= check(loop_world_paint(), "wa: base paint");
            bad |= check(s_fnv(g_fb, SCREEN_N) == 0x85A1485Eu,
                         "wa: fresh map-only pin unchanged");
            bad |= check(loop_world_paint_overlay(loop_new_game_bld_mut()),
                         "wa: overlay paint");
            bad |= check(s_fnv(g_fb, SCREEN_N) == 0x6508C370u,
                         "wa: fresh overlay pin unchanged");
            bad |= check(loop_world_paint_full(), "wa: full paint");
            bad |= check(s_fnv(g_fb, SCREEN_N) == 0x2D44F422u,
                         "wa: fresh full pin unchanged");
            bad |= check(wp_left_panel_fnv(g_fb) == 0x7DF2D70Bu,
                         "wa: fresh panel pin unchanged");
            /* D55E context bases after the 4DC7 vector: party slot0 is the
             * port's 0 (M2.3b pin), D55E+4 = D562 = 0x96, and the random
             * fill leaves 0xD/0xF at 0x92 (verified live). */
            bad |= check(loop_new_game_bld()->d55e[0] == 0 &&
                         loop_new_game_bld()->d55e[4] == 0x96 &&
                         loop_new_game_bld()->d55e[0xD] == 0x92 &&
                         loop_new_game_bld()->d55e[0xF] == 0x92,
                         "wa: fresh D55E context bases");
            memcpy(basefb, g_fb, sizeof basefb);
            /* 0800:231D gates party slots 0..3 on story byte0 != 0xFF; the
             * fresh 4DC7 vector leaves every story slot 0xFF, so the party
             * stream stays idle while the ungated slots 4..0xB advance. */
            loop_dispatch_key(KEY_DOWN);
            bad |= check(loop_new_game_bld()->pos_409a[4] == 0x10 &&
                         loop_new_game_bld()->pos_396c[4] == 4,
                         "wa: Down advances slot4 stream");
            bad |= check(loop_new_game_bld()->pos_409a[0] == 0 &&
                         loop_new_game_bld()->pos_396c[0] == 0xFF,
                         "wa: 231D story FF gate keeps party idle");
            loop_dispatch_key(KEY_DOWN);
            bad |= check(loop_new_game_bld()->pos_409a[4] == 0x11,
                         "wa: second Down advances slot4 to 0x11");
            /* Stage one story slot (HARNESS) to exercise the party path. */
            loop_new_game_bld_mut()->room.story[0][0] = 0x4C;
            loop_dispatch_key(KEY_DOWN);
            bad |= check(loop_new_game_bld()->pos_409a[0] == 8 &&
                         loop_new_game_bld()->pos_396c[0] == 4,
                         "wa: Down updates party facing/sprite id");
            bad |= check(loop_world_paint_full(), "wa: walk repaint");
            bad |= check(s_fnv(g_fb, SCREEN_N) != 0x2D44F422u,
                         "wa: walk repaint differs");
            /* phase_render runs 240B every spin and 24C2 every third: the
             * A400 animated tile must change with the phase and the 57FE
             * counter must wrap 2 -> 0. */
            {
                u8 before[32];
                u16 ph = loop_world_anim_phase();
                memcpy(before, loop_world_a400_plane(0) + 0x57 * 32,
                       sizeof before);
                phase_render();
                bad |= check(loop_world_anim_phase() ==
                             (u16)((ph + 1u) % WORLD_ANIM_PHASES),
                             "wa: phase_render advances 240B phase");
                bad |= check(memcmp(before,
                                    loop_world_a400_plane(0) + 0x57 * 32,
                                    sizeof before) != 0,
                             "wa: phase_render rewrites animated tile");
                bad |= check(loop_world_anim_spin() == 1,
                             "wa: 57FE counts spins");
                phase_render();
                phase_render();
                bad |= check(loop_world_anim_spin() == 0,
                             "wa: 57FE wraps after the third spin");
            }
            (void)basefb;
            loop_world_unload();
            /* Outside the world no animation runs: phase_render keeps the
             * cleared framebuffer (only the heartbeat pixel may change). */
            render_clear(0x05);
            phase_render();
            bad |= check(g_fb[1] == 0x05,
                         "wa: no world animation outside the world");
        }
    }
    return bad;
}

/* --- M2.4 exact world-map traversal (group 51) --------------------------
 * Sources (all byte-verified 2026-12-23):
 *   0800:218F  arrow handler: 1C12 then 207F:158C/163B/16E3/17C5, then the
 *              2DA8/1DA8 queue drain, then 1314 + 1DF8 (always).
 *   0800:1C12  deep-water block (DS:0x4A0 -> 1DE9:7A4), party trigger
 *              (exact X/Y) + property gate, story trigger (X+-1) + gate.
 *   0800:051B  formation tail (191B with DS:0x464/0x47C/0x45C/0x474).
 *   0800:191B  packed cursor delta step (wrap masks 0xF7F/0xF07F/0x80/0xF80).
 *   0800:00B3  direction label table (DS:0x160 keys, DS:0x1AA far pointers).
 *   207F:1314/1DF8/158C/163B/16E3/17C5/18D8  property window, base words,
 *              cursor scroll + block-grid shift/rebuild + 0x9F3 queue.
 *   1631:0006  passability: prop < [0150] is passable (strict).
 * Data tables from DS (file = DS + 0x3A1B0): 0x160 keys, 0x1AA labels,
 * 0x410 deep-water message, 0x45C/0x464/0x474/0x47C formation,
 * 0x48C row offsets, 0x4A0 direction slots.
 */
static int selftest_world_traverse(void)
{
    static u8 seg[MAP_WINDOW_SEG_BYTES];
    static u8 seg2[MAP_WINDOW_SEG_BYTES];
    static u8 seg3[MAP_WINDOW_SEG_BYTES];
    static const u8 live_tab[9] = { 0x1F, 0x19, 0x07, 0x19, 0x06,
                                   0x0F, 0x06, 0x0F, 0x0F };
    u16 cx, cy, w;
    int i, bad = 0;
    MapWindowBase b;

    /* (A) 1631:0006 passability is a strict magnitude threshold. */
    bad |= check(world_passable(0x00, 0x55) && world_passable(0x54, 0x55),
                 "wt: passable prop<gate");
    bad |= check(!world_passable(0x55, 0x55) && !world_passable(0x56, 0x55),
                 "wt: blocked prop>=gate");
    bad |= check(!world_passable(0x00, 0x00) &&
                 world_passable(0x8A, 0x8B) && !world_passable(0x8B, 0x8B) &&
                 !world_passable(0xFF, 0x8B),
                 "wt: gate magnitude 0x00/0x8B");

    /* (B) property window read + 16-bit offset wrap + guards. */
    memset(seg, 0, sizeof seg);
    for (i = 0; i < 0x240; i++)
        seg[MAP_WINDOW_PROP_OFF + i] = (u8)i;
    bad |= check(world_tile_prop(seg, sizeof seg, 0) == 0 &&
                 world_tile_prop(seg, sizeof seg, 0x23) == 0x23,
                 "wt: prop window read");
    bad |= check(world_tile_prop(seg, sizeof seg, (u16)(0x10000 - 0x7AD)) ==
                 seg[0],
                 "wt: prop 16-bit wrap");
    bad |= check(world_tile_prop(NULL, sizeof seg, 0) == 0 &&
                 world_tile_prop(seg, MAP_WINDOW_PROP_OFF, 0) == 0,
                 "wt: prop NULL/short guard");

    /* (C) 1C12 direction mask: only on the 8-tile block edge. */
    bad |= check(world_deep_mask(1, 0, 0x000F, 0x0000) == 1 &&
                 world_deep_mask(1, 0, 0x000E, 0x0000) == 0,
                 "wt: right mask needs X&0xF==0xF");
    bad |= check(world_deep_mask(-1, 0, 0x0000, 0x0000) == 2 &&
                 world_deep_mask(-1, 0, 0x0001, 0x0000) == 0,
                 "wt: left mask needs X&0xF==0");
    bad |= check(world_deep_mask(0, 1, 0x0000, 0x000F) == 4 &&
                 world_deep_mask(0, 1, 0x0000, 0x000E) == 0,
                 "wt: down mask needs Y&0xF==0xF");
    bad |= check(world_deep_mask(0, -1, 0x0000, 0x0000) == 8 &&
                 world_deep_mask(0, -1, 0x0000, 0x0001) == 0,
                 "wt: up mask needs Y&0xF==0");
    bad |= check(world_deep_mask(1, -1, 0x000F, 0x0000) == 9 &&
                 world_deep_mask(-1, 1, 0x0000, 0x000F) == 6 &&
                 world_deep_mask(1, 1, 0x000F, 0x000F) == 5,
                 "wt: diagonal masks 9/6/5");
    bad |= check(world_deep_slot(1) == 5 && world_deep_slot(2) == 3 &&
                 world_deep_slot(4) == 7 && world_deep_slot(8) == 1 &&
                 world_deep_slot(5) == 8 && world_deep_slot(6) == 6 &&
                 world_deep_slot(9) == 2 && world_deep_slot(0xA) == 0 &&
                 world_deep_slot(0) == 0,
                 "wt: DS:4A0 slot mapping");

    /* (D) 1C12 deep-water check against the live 3x3 block table
     * `1f 19 07 19 06 0f 06 0f 0f` (GAME5 coast, cursor 0x034F/0xC044,
     * block (4,4), Right -> slot 5 = E = 0x0F). */
    memset(seg, 0, sizeof seg);
    memcpy(seg + 0x7A4, live_tab, 9);
    bad |= check(world_deep_water(seg, sizeof seg, 0x034F, 0xC044, 1, 0) == 1,
                 "wt: live table east is deep");
    bad |= check(world_deep_water(seg, sizeof seg, 0x034F, 0xC044, -1, 0) == 0 &&
                 world_deep_water(seg, sizeof seg, 0x034F, 0xC044, 0, 1) == 0 &&
                 world_deep_water(seg, sizeof seg, 0x034F, 0xC044, 0, -1) == 0,
                 "wt: off-edge directions skip the check");
    bad |= check(world_deep_water(seg, sizeof seg, 0x034F, 0xC04F, 0, 1) == 1,
                 "wt: live table south from Y edge is deep");
    seg[0x7A4 + 5] = 0x06;
    bad |= check(world_deep_water(seg, sizeof seg, 0x034F, 0xC044, 1, 0) == 0,
                 "wt: patched east code is not deep");
    seg[0x7A4 + 5] = 0x0F;
    bad |= check(world_deep_water(NULL, sizeof seg, 0x034F, 0xC044, 1, 0) == 0,
                 "wt: deep NULL segment");

    /* (E) packed cursor word step (207F scroll coordinate rules). */
    w = 0x0C44;
    bad |= check(map_window_cursor_word_step(&w, 1, 0) == 0 && w == 0x0C45,
                 "wt: X in-page step");
    w = 0x0C7F;
    bad |= check(map_window_cursor_word_step(&w, 1, 0) == 1 && w == 0x0D00,
                 "wt: X page carry");
    w = 0x0D00;
    bad |= check(map_window_cursor_word_step(&w, -1, 0) == 1 && w == 0x0C7F,
                 "wt: X page borrow");
    w = 0x0000;
    bad |= check(map_window_cursor_word_step(&w, -1, 0) == -1 && w == 0x0000,
                 "wt: X low page clamp");
    w = 0x0F7F;
    bad |= check(map_window_cursor_word_step(&w, 1, 0) == -1 && w == 0x0F7F,
                 "wt: X high page clamp");
    w = 0xC07F;
    bad |= check(map_window_cursor_word_step(&w, 1, 1) == 1 && w == 0xD000,
                 "wt: Y page carry 0x10");
    w = 0xC000;
    bad |= check(map_window_cursor_word_step(&w, -1, 1) == 1 && w == 0xB07F,
                 "wt: Y page borrow 0x10");
    w = 0xF07F;
    bad |= check(map_window_cursor_word_step(&w, 1, 1) == -1 && w == 0xF07F,
                 "wt: Y high page clamp");
    w = 0x0000;
    bad |= check(map_window_cursor_word_step(&w, -1, 1) == -1 && w == 0x0000,
                 "wt: Y low page clamp");

    /* (F) 207F scroll grid handling.  The static table uses values < 0x40
     * so the dither index high byte stays 0 (zero dither makes every
     * adjustment index-independent).  A Y page change rebuilds the BOTTOM
     * row, which is the last cell row: its 0BFB 9-row write does not feed
     * another cell, so the result equals a full 104E rebuild for the new
     * w_arg.  An X page change rebuilds the right column whose 9th row
     * spills into the next cell, exactly like the original's shift-then-
     * rebuild order (so only the copied left cells are compared there). */
    memset(seg, 0, sizeof seg);
    for (i = 0; i < 0x30 * 0x10; i++)
        seg[MAP_WINDOW_TILE_TYPES + i] = (u8)((i * 3) & 0x3F);
    map_window_104e(seg, sizeof seg, 0x44);      /* window at w0 = 0x44 */
    memcpy(seg2, seg, sizeof seg);
    cx = 0x0400;
    cy = 0x407F;
    bad |= check(map_window_cursor_step(seg2, sizeof seg2, &cx, &cy, 0, 1) == 2,
                 "wt: Y page change reported");
    bad |= check(cy == 0x5000 && cx == 0x0400, "wt: Y wraps to page 0x50");
    memset(seg3, 0, sizeof seg3);
    for (i = 0; i < 0x30 * 0x10; i++)
        seg3[MAP_WINDOW_TILE_TYPES + i] = (u8)((i * 3) & 0x3F);
    map_window_104e(seg3, sizeof seg3, 0x54);
    bad |= check(memcmp(seg2 + MAP_WINDOW_CELLS_OFF,
                        seg3 + MAP_WINDOW_CELLS_OFF, 9 * 0x40) == 0,
                 "wt: Y shift equals 104E rebuild");
    bad |= check(seg2[MAP_WINDOW_QUEUE_OFF + 0] == 6 &&
                 seg2[MAP_WINDOW_QUEUE_OFF + 1] == 7 &&
                 seg2[MAP_WINDOW_QUEUE_OFF + 2] == 8 &&
                 seg2[MAP_WINDOW_QUEUE_OFF + 3] == 0x63 &&
                 seg2[MAP_WINDOW_QUEUE_OFF + 4] == 0x64 &&
                 seg2[MAP_WINDOW_QUEUE_OFF + 5] == 0x65,
                 "wt: down refresh queue 06/07/08 + p+0F/p+10/p+11");
    /* X page change: cells 0,1 are the old cells 1,2; queue exact. */
    memset(seg, 0, sizeof seg);
    for (i = 0; i < 0x30 * 0x10; i++)
        seg[MAP_WINDOW_TILE_TYPES + i] = (u8)((i * 3) & 0x3F);
    map_window_104e(seg, sizeof seg, 0x44);
    memcpy(seg2, seg, sizeof seg);
    cx = 0x047F;
    cy = 0x4000;
    bad |= check(map_window_cursor_step(seg2, sizeof seg2, &cx, &cy, 1, 0) == 1,
                 "wt: X page change reported");
    bad |= check(cx == 0x0500 && cy == 0x4000, "wt: X wraps to page 5");
    bad |= check(memcmp(seg2 + 0x564, seg + 0x5A4, 0x40) == 0 &&
                 memcmp(seg2 + 0x5A4, seg + 0x5E4, 0x40) == 0,
                 "wt: X shift keeps the left cells");
    bad |= check(seg2[MAP_WINDOW_QUEUE_OFF + 0] == 2 &&
                 seg2[MAP_WINDOW_QUEUE_OFF + 1] == 5 &&
                 seg2[MAP_WINDOW_QUEUE_OFF + 2] == 8 &&
                 seg2[MAP_WINDOW_QUEUE_OFF + 3] == 0x36 &&
                 seg2[MAP_WINDOW_QUEUE_OFF + 4] == 0x46 &&
                 seg2[MAP_WINDOW_QUEUE_OFF + 5] == 0x56,
                 "wt: right refresh queue 02/05/08 + p-0F/p+1/p+11");

    /* (G) 1C12 property index: base+rel is exactly the cursor cell for even
     * cursor words; an odd cursor X adds the verified +1 parity nudge. */
    cx = 0x0C44;
    cy = 0xC018;
    b = map_window_base_calc(cx, cy);
    {
        u16 cursor_cell = (u16)((8 + (((cx & 0x7F) >> 1) & 7)) +
                               (8 + (((cy & 0x7F) >> 1) & 7)) * 24);
        bad |= check((u16)(b.base + world_step_prop_index(0, 0, 0, 0, cx, cy)) ==
                     cursor_cell,
                     "wt: unit0 prop index is the cursor cell");
    }
    cx = 0x0C45;
    cy = 0xC019;
    b = map_window_base_calc(cx, cy);
    {
        u16 cursor_cell = (u16)((8 + (((cx & 0x7F) >> 1) & 7)) +
                               (8 + (((cy & 0x7F) >> 1) & 7)) * 24);
        bad |= check((u16)(b.base + world_step_prop_index(0, 0, 0, 0, cx, cy)) ==
                     (u16)(cursor_cell + 1),
                     "wt: odd cursor X parity nudge");
    }
    {
        u16 rel = world_step_prop_index(1, 0, 0, 0, 0x0C44, 0xC018);
        u16 rel2 = world_step_prop_index(0, 0, 1, 0, 0x0C44, 0xC018);
        bad |= check(rel == rel2 && rel == (u16)(0x96 + 1),
                     "wt: formation and pending deltas share the index");
    }

    /* (H) formation deltas (file 0x3DBC6) and 191B wrap. */
    {
        static const s8 px[8] = { 0, 0, 0, 1, -1, 1, -1, 1 };
        static const s8 py[8] = { 0, -1, 1, 0, 0, -1, 1, 1 };
        static const s8 sx[4] = { 0, 0, 3, -3 };
        static const s8 sy[4] = { -2, 4, 1, 1 };
        int dx, dy;
        for (i = 0; i < 8; i++) {
            bad |= check(world_formation_delta(0, i, &dx, &dy) &&
                         dx == px[i] && dy == py[i],
                         "wt: party formation deltas");
        }
        for (i = 0; i < 4; i++) {
            bad |= check(world_formation_delta(1, i, &dx, &dy) &&
                         dx == sx[i] && dy == sy[i],
                         "wt: story formation deltas");
        }
        bad |= check(!world_formation_delta(0, 8, &dx, &dy) &&
                     !world_formation_delta(1, 4, &dx, &dy) &&
                     world_formation_delta(0, 0, &dx, &dy) && dx == 0 && dy == 0,
                     "wt: formation bounds and unit0 origin");
    }
    {
        u16 x = 0x0C45, y = 0xC019;
        battle_coord_step(&x, &y, 0, 0);
        bad |= check(x == 0x0C45 && y == 0xC019, "wt: 191B zero delta");
        battle_coord_step(&x, &y, 1, 0);
        bad |= check(x == 0x0C46, "wt: 191B X step");
        x = 0x0C7F;
        battle_coord_step(&x, &y, 1, 0);
        bad |= check(x == 0x0D00, "wt: 191B X carry +0x80");
        x = 0x0C00;
        battle_coord_step(&x, &y, -1, 0);
        bad |= check(x == 0x0B7F, "wt: 191B X borrow mask 0xF7F");
        y = 0xC07F;
        battle_coord_step(&x, &y, 0, 1);
        bad |= check(y == 0xD000, "wt: 191B Y carry +0xF80");
        y = 0xC000;
        battle_coord_step(&x, &y, 0, -1);
        bad |= check(y == 0xB07F, "wt: 191B Y borrow mask 0xF07F");
    }

    /* (I) direction labels (0800:00B3). */
    bad |= check(world_direction_label(0xFFB8) &&
                 strcmp(world_direction_label(0xFFB8), "\rNorth") == 0 &&
                 strcmp(world_direction_label(0xFFB3), "\rEast") == 0 &&
                 strcmp(world_direction_label(0xFFB0), "\rSouth") == 0 &&
                 strcmp(world_direction_label(0xFFB5), "\rWest") == 0 &&
                 strcmp(world_direction_label(0xFFB9), "\rNorthwest") == 0 &&
                 world_direction_label(0x20) == NULL,
                 "wt: direction labels");

    /* (J) party trigger is exact X/Y; the story/NPC rule keeps +-1 X. */
    {
        WorldMap m;
        int slot = -1;
        memset(&m, 0, sizeof m);
        m.building_x[1] = 0x0C45;
        m.building_y[1] = 0xC014;
        bad |= check(world_check_building_trigger_exact(&m, 0x0C45, 0xC014,
                                                        &slot) && slot == 1,
                     "wt: exact trigger match");
        bad |= check(!world_check_building_trigger_exact(&m, 0x0C46, 0xC014,
                                                         NULL) &&
                     !world_check_building_trigger_exact(&m, 0x0C45, 0xC015,
                                                         NULL),
                     "wt: exact trigger rejects +-1 X and Y");
        bad |= check(world_check_building_trigger(&m, 0x0C46, 0xC014, NULL) &&
                     world_check_building_trigger(&m, 0x0C44, 0xC014, NULL) &&
                     !world_check_building_trigger(&m, 0x0C47, 0xC014, NULL) &&
                     !world_check_building_trigger(&m, 0x0C45, 0xC015, NULL),
                     "wt: story trigger +-1 X, exact Y");
    }

    /* ---- Data-dependent checks (loud skip) ---- */
    if (!loop_new_game()) {
        selftest_skip("wt MAP1 traversal", "original/mtp/MAP1.MTP");
        return bad;
    }

    /* (K) 5 Up from the fresh start (A44B/A44D = 0xC45/0xC019) reaches the
     * Citadel prompt at the 5th step; the trigger halts the step, so the
     * cursor stays one raw unit short (0xC015). */
    bad |= check(loop_world_render_init(), "wt: MAP1 render segment");
    {
        u8 prop = 0;
        u8 *s = loop_world_segment_mut();
        bad |= check(!world_step_blocked(s, MAP_WINDOW_SEG_BYTES, 0x0C45,
                                         0xC019, 0, 0, 0, 0,
                                         WORLD_GATE_DEFAULT, &prop) &&
                     prop < WORLD_GATE_DEFAULT,
                     "wt: MAP1 start tile passable");
        /* The Citadel entrance tile (Y 0xC014) is passable too: the prompt
         * fires from the tentative position while the tile itself is open. */
        bad |= check(!world_step_blocked(s, MAP_WINDOW_SEG_BYTES, 0x0C45,
                                         0xC015, 0, 0, 0, -1,
                                         WORLD_GATE_DEFAULT, &prop),
                     "wt: Citadel entrance tile passable");
        bad |= check(!world_deep_water(s, MAP_WINDOW_SEG_BYTES, 0x0C45,
                                       0xC019, 1, 0) &&
                     !world_deep_water(s, MAP_WINDOW_SEG_BYTES, 0x0C45,
                                       0xC019, -1, 0) &&
                     !world_deep_water(s, MAP_WINDOW_SEG_BYTES, 0x0C45,
                                       0xC019, 0, 1) &&
                     !world_deep_water(s, MAP_WINDOW_SEG_BYTES, 0x0C45,
                                       0xC019, 0, -1),
                     "wt: no deep water at the start");
    }
    for (i = 0; i < 5; i++)
        loop_dispatch_key(KEY_UP);
    bad |= check(loop_world_prompt_pending() && loop_world_prompt_slot() == 1 &&
                 loop_world_trigger()->latch_d55c == 1,
                 "wt: 5 Up Citadel prompt");
    bad |= check(g.cursor_x == 0x0C45 && g.cursor_y == 0xC015,
                 "wt: 5 Up cursor one unit short");
    loop_dispatch_key(KEY_NO);
    /* Yes on the re-armed prompt stages the Citadel from the exact path. */
    loop_dispatch_key(KEY_UP);
    bad |= check(loop_world_prompt_pending() &&
                 loop_world_prompt_slot() == 1,
                 "wt: Citadel prompt re-arms after No");
    loop_dispatch_key(KEY_YES);
    bad |= check(loop_bld_active() && loop_world_bld_active(),
                 "wt: exact prompt Yes stages the Citadel");
    loop_world_unload();

    /* (L) 23 Left + 89 Down from a fresh start reaches the Training Center
     * prompt (slot 0) with X 0xC2E and Y 0xC071. */
    bad |= check(loop_new_game(), "wt: fresh MAP1 reload");
    for (i = 0; i < 23; i++)
        loop_dispatch_key(KEY_LEFT);
    bad |= check(!loop_world_prompt_pending() && g.cursor_x == 0x0C2E,
                 "wt: 23 Left cursor");
    for (i = 0; i < 89; i++)
        loop_dispatch_key(KEY_DOWN);
    bad |= check(loop_world_prompt_pending() && loop_world_prompt_slot() == 0,
                 "wt: 89 Down Training Center prompt");
    bad |= check(g.cursor_x == 0x0C2E && g.cursor_y == 0xC071,
                 "wt: 23L+89D cursor one unit short");
    loop_dispatch_key(KEY_NO);

    /* (M) deep-water live recipe: cursor 0x034F/0xC044, live 3x3 block table,
     * Right -> message + no move; patched non-deep code -> moves. */
    if (!loop_world_render_init()) {
        selftest_skip("wt MAP1 deep water", "original/exe + icn");
    } else {
        u8 *s = loop_world_segment_mut();
        loop_world_reset_trigger();
        loop_world_set_cursor(0x034F, 0xC044);
        memcpy(s + 0x7A4, live_tab, 9);
        loop_dispatch_key(KEY_RIGHT);
        bad |= check(g.cursor_x == 0x034F && g.cursor_y == 0xC044,
                     "wt: deep water does not move");
        bad |= check(loop_world_deep_latched() == 1,
                     "wt: deep water latches D55C");
        bad |= check(loop_world_message() != NULL &&
                     strcmp(loop_world_message(), WORLD_DEEP_WATER_MESSAGE) == 0,
                     "wt: deep water message");
        s = loop_world_segment_mut();
        s[0x7A4 + 5] = 0x06;
        loop_dispatch_key(KEY_RIGHT);
        bad |= check(g.cursor_x == 0x0350 && g.cursor_y == 0xC044,
                     "wt: east moves when the block is not deep");

        /* (N) [015A] repeat: 4 steps per key; a deep block breaks after 1. */
        loop_world_reset_trigger();
        loop_world_set_cursor(0x0C45, 0xC019);
        loop_world_set_repeat(4);
        loop_dispatch_key(KEY_RIGHT);
        bad |= check(g.cursor_x == 0x0C49,
                     "wt: repeat 4 moves 4 units");
        loop_world_set_cursor(0x034F, 0xC044);
        s = loop_world_segment_mut();
        memcpy(s + 0x7A4, live_tab, 9);
        loop_dispatch_key(KEY_RIGHT);
        bad |= check(g.cursor_x == 0x034F && loop_world_deep_latched() == 1,
                     "wt: repeat breaks on the deep latch");
        loop_world_set_repeat(1);
    }

    /* (O) south page wrap through the real scroll path (0xC07F Down ->
     * 0xD000); the east block is patched clear so no deep check fires. */
    {
        u8 *s;
        loop_world_reset_trigger();
        loop_world_set_cursor(0x0C45, 0xC07F);
        s = loop_world_segment_mut();
        if (s)
            s[0x7A4 + 7] = 0x06;
        loop_world_set_gate(0xFF);   /* isolate the wrap from the gate */
        loop_dispatch_key(KEY_DOWN);
        loop_world_set_gate(WORLD_GATE_DEFAULT);
        bad |= check(g.cursor_y == 0xD000 && g.cursor_x == 0x0C45,
                     "wt: south edge wraps the Y page");
    }

    /* (P) v2 live fixture: the captured GAME5 segment reproduces the property
     * window and the cursor cell; the gate flips passability on real data. */
    {
        FILE *f = open_repo_file(WORLD_V2_FIXTURE);
        if (!f) {
            selftest_skip("wt v2 property window", WORLD_V2_FIXTURE);
        } else {
            size_t sn = 0, pn = 0;
            int got;
            got = world_fixture_hex_field(f, "\"segment_hex\"", seg2,
                                          sizeof seg2, &sn);
            rewind(f);
            got = got && world_fixture_hex_field(f, "\"props_hex\"", seg3,
                                                sizeof seg3, &pn);
            fclose(f);
            if (check(got && sn == 0x3000 && pn == 0x800,
                      "wt: v2 fixture fields")) {
                bad = 1;
            } else {
                u8 props[0x800];
                memcpy(props, seg3, sizeof props);
                map_window_rebuild_1314(seg2, 0x3000, 0x0215, 0xC033);
                if (check(memcmp(seg2 + MAP_WINDOW_PROP_OFF, props,
                                 MAP_WINDOW_PROP_BYTES) == 0,
                          "wt: v2 1314 window 576/576")) {
                    bad = 1;
                } else {
                    u16 idx = (u16)(map_window_base_calc(0x0215, 0xC033).base +
                                    world_step_prop_index(0, 0, 0, 0,
                                                          0x0215, 0xC033));
                    bad |= check(world_tile_prop(seg2, 0x3000, idx) ==
                                 props[idx],
                                 "wt: v2 cursor cell property");
                    bad |= check(world_deep_water(seg2, 0x3000, 0x0215,
                                                  0xC033, 1, 0) == 0,
                                 "wt: v2 cursor has no deep-water block");
                }
            }
        }
    }

    /* (Q) a real shipped save's cursor words stage and decode. */
    {
        static u8 raw[SAVEGAME_TOTAL];
        size_t len = 0;
        if (!world_read_file("original/saves/GAME5", raw, sizeof raw, &len)) {
            selftest_skip("wt GAME5 cursor", "original/saves/GAME5");
        } else {
            SaveGame sg;
            bad |= check(savegame_parse(raw, len, &sg) &&
                         sg.cursor_x == 0x0215 && sg.cursor_y == 0xC035,
                         "wt: GAME5 save cursor 0215/C035");
            loop_world_set_cursor(sg.cursor_x, sg.cursor_y);
            bad |= check(world_cursor_tile_x(g.cursor_x) == 10 &&
                         world_cursor_tile_y(g.cursor_y) == 0x1A,
                         "wt: GAME5 cursor tile 10/26");
        }
    }

    loop_world_unload();
    return bad;
}

/* --- M4.1 mission engine 0FDC:0629 + TRAINING.BLD routing ------------
 * Deterministic host: scripted RNG draws/keys, counters for every host
 * call.  Expected values come from the verified ASM (see mission.c
 * citations), never from running the code under test. */
typedef struct {
    u8 draws[1024];
    unsigned draw_n, draw_i;
    int keys[128];
    unsigned key_n, key_i;
    unsigned prints, last_print;
    unsigned draw_kind[8];
    unsigned scene_setups, actions, unit_draws, reloads, frames;
    u16 reload_arg;
    u16 once_4594;
    u16 flag_3992;
    s8 terrain;
    unsigned set398e_calls;
    u16 last_398e;
} MissionT;

static u8 mt_rng(void *ctx)
{
    MissionT *t = (MissionT *)ctx;
    u8 v = t->draw_i < t->draw_n ? t->draws[t->draw_i] : 0u;
    t->draw_i++;         /* count every call, even past the scripted tail */
    return v;
}
static int mt_key_ready(void *ctx)
{
    MissionT *t = (MissionT *)ctx;
    return t->key_i < t->key_n;
}
static int mt_key_read(void *ctx)
{
    MissionT *t = (MissionT *)ctx;
    return t->key_i < t->key_n ? t->keys[t->key_i++] : -1;
}
static int mt_key_norm(void *ctx, int key) { (void)ctx; return key; }
static void mt_key_drain(void *ctx) { (void)ctx; }
static void mt_key_dispatch(void *ctx, int key) { (void)ctx; (void)key; }
static void mt_key_move(void *ctx, int key) { (void)ctx; (void)key; }
static int mt_wait_key(void *ctx)
{
    MissionT *t = (MissionT *)ctx;
    return t->key_i < t->key_n ? t->keys[t->key_i++] : -1;
}
static void mt_wait_frame(void *ctx) { ((MissionT *)ctx)->frames++; }
static void mt_draw(void *ctx, MissionDraw what)
{
    MissionT *t = (MissionT *)ctx;
    if ((unsigned)what < 8u)
        t->draw_kind[(unsigned)what]++;
}
static void mt_clear(void *ctx) { (void)ctx; }
static void mt_print(void *ctx, u16 off)
{
    MissionT *t = (MissionT *)ctx;
    t->prints++;
    t->last_print = off;
}
static void mt_window(void *ctx, u16 id) { (void)ctx; (void)id; }
static void mt_window_clear(void *ctx) { (void)ctx; }
static void mt_frame(void *ctx, u16 id) { (void)ctx; (void)id; }
static void mt_action(void *ctx, u16 x, u16 y)
{
    (void)x; (void)y;
    ((MissionT *)ctx)->actions++;
}
static void mt_scene(void *ctx, u16 n)
{
    (void)n;
    ((MissionT *)ctx)->scene_setups++;
}
static void mt_unit_draw(void *ctx, u16 i)
{
    (void)i;
    ((MissionT *)ctx)->unit_draws++;
}
static s8 mt_terrain(void *ctx) { return ((MissionT *)ctx)->terrain; }
static u16 mt_3992(void *ctx) { return ((MissionT *)ctx)->flag_3992; }
static u16 mt_4594(void *ctx) { return ((MissionT *)ctx)->once_4594; }
static u16 mt_3ff8(void *ctx) { (void)ctx; return 0x1234u; }
static void mt_reload(void *ctx, u16 arg)
{
    MissionT *t = (MissionT *)ctx;
    t->reloads++;
    t->reload_arg = arg;
    t->once_4594 = 0u;       /* 0FDC:1D30 clears [4594] */
}
static void mt_set398e(void *ctx, u16 v)
{
    MissionT *t = (MissionT *)ctx;
    t->set398e_calls++;
    t->last_398e = v;
}
static u16 mt_get398e(void *ctx) { return ((MissionT *)ctx)->last_398e; }

static void mt_host(MissionHost *h, MissionT *t)
{
    memset(h, 0, sizeof *h);
    h->ctx = t;
    h->rng = mt_rng;
    h->key_ready = mt_key_ready;
    h->key_read = mt_key_read;
    h->key_normalize = mt_key_norm;
    h->key_drain = mt_key_drain;
    h->key_dispatch = mt_key_dispatch;
    h->key_move = mt_key_move;
    h->wait_key = mt_wait_key;
    h->wait_frame = mt_wait_frame;
    h->draw = mt_draw;
    h->clear_text = mt_clear;
    h->print_ds = mt_print;
    h->window = mt_window;
    h->window_clear = mt_window_clear;
    h->frame = mt_frame;
    h->action = mt_action;
    h->scene_setup = mt_scene;
    h->unit_draw = mt_unit_draw;
    h->terrain_32ae = mt_terrain;
    h->flag_3992 = mt_3992;
    h->once_4594 = mt_4594;
    h->arg_3ff8 = mt_3ff8;
    h->reload = mt_reload;
}

/* Scripted BldLink.mission host for the TRAINING routing test: run one real
 * mission grade on the interpreter's BldState, then let the script continue
 * (returns 1 once so the dispatch yield is observable). */
typedef struct {
    int result;      /* 1 = mission pass, 0 = fail */
    int called;
    int arg;
    MissionT t;
} MissionBldCtx;

static u8 s_mission_bld_world[MAP_WINDOW_SEG_BYTES];

static int mission_bld_cb(void *ctx, BldState *st, int arg)
{
    MissionBldCtx *c = (MissionBldCtx *)ctx;
    Mission m;
    MissionHost h;
    c->called++;
    c->arg = arg;
    if (c->called > 1)
        return 0;
    memset(&m, 0, sizeof m);
    mt_host(&h, &c->t);
    if (!mission_begin(&m, &h, st, s_mission_bld_world, arg))
        return 0;
    m.done = c->result ? 1u : 0u;
    m.ticks = c->result ? 0 : 0xD7;
    mission_grade(&m);
    return 1;        /* ask the resumable walk to yield once */
}

/* Advance the common loop until the mission grades (bounded). */
static int mt_run_to_done(Mission *m, int cap)
{
    int i;
    for (i = 0; i < cap; i++) {
        if (mission_step(m) == MISSION_DONE)
            return 1;
    }
    return 0;
}

static int selftest_mission(void)
{
    static BldState bs;
    static Mission m;
    static MissionT t;
    static MissionHost h;
    static u8 world[MAP_WINDOW_SEG_BYTES];
    static u8 bldimg[BLD_BASE + 0x2400];
    int i;

    /* ================= 19F3 rejection / 19DD ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    if (!mission_begin(&m, &h, &bs, world, 0)) return 1; /* arg0 setup */
    t.draws[0] = 7; t.draws[1] = 7; t.draws[2] = 5;
    t.draw_n = 3; t.draw_i = 0;
    if (check(mission_roll_19f3(&m) == 6u, "mission: 19F3 rejects >5"))
        return 1;
    if (check(t.draw_i == 3u, "mission: 19F3 draw count")) return 1;
    t.draws[0] = 7; t.draws[1] = 0; t.draws[2] = 2;
    t.draw_n = 3; t.draw_i = 0;
    if (check(mission_roll_19dd(&m) == 4u, "mission: 19DD = 1+3")) return 1;
    if (check(t.draw_i == 3u, "mission: 19DD draw count")) return 1;

    /* ================= arg0 timed walk ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    memset(world, 0, sizeof world);
    world[0x200A] = 7;
    if (check(mission_begin(&m, &h, &bs, world, 0), "mission: arg0 begin"))
        return 1;
    if (check(m.saved_200a == 7 && world[0x200A] == 0,
              "mission: arg0 saves/clears 200A")) return 1;
    /* No key: first idle frame forces a redraw (idle starts 0 -> -1). */
    if (check(mission_step(&m) == MISSION_RUNNING, "mission: arg0 runs"))
        return 1;
    if (check(m.ticks == 1, "mission: arg0 first redraw tick")) return 1;
    for (i = 0; i < 10; i++)
        if (mission_step(&m) != MISSION_RUNNING) return 1;
    if (check(m.ticks == 1, "mission: arg0 idle 10 frames no tick")) return 1;
    if (check(mission_step(&m) == MISSION_RUNNING && m.ticks == 2,
              "mission: arg0 11th frame redraw tick")) return 1;
    /* 32AE >> 3 (signed) adds to the tick. */
    h.terrain_32ae = NULL;   /* default host returns 0 */
    /* Corner gate: X >= C78 and Y >= C07C. */
    bs.cursor_x = 0xC77; bs.cursor_y = 0xC07C;
    for (i = 0; i < 11; i++) (void)mission_step(&m);
    if (check(m.done == 0, "mission: arg0 corner X gate")) return 1;
    bs.cursor_x = 0xC78; bs.cursor_y = 0xC07B;
    for (i = 0; i < 11; i++) (void)mission_step(&m);
    if (check(m.done == 0, "mission: arg0 corner Y gate")) return 1;
    bs.cursor_x = 0xC78; bs.cursor_y = 0xC07C;
    for (i = 0; i < 11; i++) (void)mission_step(&m);
    if (check(m.done == 1, "mission: arg0 corner reached")) return 1;
    if (check(t.last_print == MISSION_TEXT_CORNER,
              "mission: arg0 corner text")) return 1;
    /* Back to the training center gate -> grade pass. */
    bs.cursor_x = 0xC3D; bs.cursor_y = 0xC04C;
    if (check(mt_run_to_done(&m, 20), "mission: arg0 grades")) return 1;
    if (check(bs.state[0x01] == 1, "mission: arg0 pass")) return 1;
    if (check(world[0x200A] == 7, "mission: arg0 restores 200A")) return 1;

    /* Boundary: ticks < 0xD7 (Locust gets -0x32 first). */
    memset(&bs, 0, sizeof bs);
    mt_host(&h, &t);
    bs.room.story[0][0] = 'W';
    bs.state[0x01] = 9;
    m.host = h; m.bld = &bs; m.world = world; m.arg = 0;
    m.done = 1; m.ticks = 0xD7;
    mission_grade(&m);
    if (check(bs.state[0x01] == 0, "mission: arg0 ticks 215 fails"))
        return 1;
    memset(&bs, 0, sizeof bs);
    bs.room.story[0][0] = 'W';
    m.bld = &bs; m.done = 1; m.ticks = 0xD6;
    mission_grade(&m);
    if (check(bs.state[0x01] == 1, "mission: arg0 ticks 214 passes"))
        return 1;
    memset(&bs, 0, sizeof bs);
    bs.room.story[0][0] = 'L';
    m.bld = &bs; m.done = 1; m.ticks = 0xD7;
    mission_grade(&m);
    if (check(bs.state[0x01] == 1, "mission: arg0 Locust -50 passes 215"))
        return 1;
    memset(&bs, 0, sizeof bs);
    bs.room.story[0][0] = 'L';
    m.bld = &bs; m.done = 1; m.ticks = 0x109;   /* 265-50 = 215 */
    mission_grade(&m);
    if (check(bs.state[0x01] == 0, "mission: arg0 Locust 265 fails"))
        return 1;

    /* ================= arg1 rubble ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    memset(world, 0, sizeof world);
    bs.room.story[0][0] = 'W';
    t.draws[0] = 5;   /* DS:1632[5]=0x30, DS:163A[5]=0x2E */
    t.draw_n = 1;
    if (check(mission_begin(&m, &h, &bs, world, 1), "mission: arg1 begin"))
        return 1;
    {
        u16 tile = (u16)(((0x2Eu & 0x78u) << 6) +
                         ((0x2Eu & 7u) << 3) +
                         ((0x30u & 0x78u) << 3) + (0x30u & 7u));
        if (check(m.tile_idx == tile, "mission: arg1 tile index")) return 1;
        world[0x101D + tile] = 0x33;
        /* redo with the staged tile byte */
        memset(&bs, 0, sizeof bs);
        bs.room.story[0][0] = 'W';
        t.draw_i = 0;
        if (!mission_begin(&m, &h, &bs, world, 1)) return 1;
        if (check(world[0x101D + tile] == 0x50,
                  "mission: arg1 writes 0x50")) return 1;
        if (check(m.saved_200a == 0x33, "mission: arg1 saves tile"))
            return 1;
        /* target: X in {X-1,X}, Y == Y+1 at half coordinates */
        bs.cursor_x = 0x60; bs.cursor_y = 0x5E;
        for (i = 0; i < 12; i++)
            (void)mission_step(&m);
        if (check(m.done == 1, "mission: arg1 target reached")) return 1;
        if (check(t.last_print == MISSION_TEXT_HANDS,
                  "mission: arg1 hands text")) return 1;
        if (check(world[0x101D + tile] == 0x33,
                  "mission: arg1 restores tile")) return 1;
        bs.cursor_x = 0xC3D; bs.cursor_y = 0xC04C;
        if (check(mt_run_to_done(&m, 20), "mission: arg1 grades")) return 1;
        if (check(bs.state[0x01] == 1, "mission: arg1 pass")) return 1;
        if (check(bs.units[8] == 1, "mission: arg1 C61C += 1")) return 1;
    }
    /* Locust: no-hands text, body does not restore, grade restores, fail. */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    bs.room.story[0][0] = 'L';
    t.draws[0] = 5; t.draw_n = 1; t.draw_i = 0;
    if (!mission_begin(&m, &h, &bs, world, 1)) return 1;
    if (check(t.last_print == MISSION_TEXT_SNICKER,
              "mission: arg1 Locust snicker")) return 1;
    {
        u16 tile = m.tile_idx;
        world[0x101D + tile] = 0x50;
        bs.cursor_x = 0x60; bs.cursor_y = 0x5E;
        for (i = 0; i < 12; i++)
            (void)mission_step(&m);
        if (check(t.last_print == MISSION_TEXT_NO_HANDS,
                  "mission: arg1 no-hands text")) return 1;
        if (check(world[0x101D + tile] == 0x50,
                  "mission: arg1 Locust keeps tile in body")) return 1;
        bs.cursor_x = 0xC3D; bs.cursor_y = 0xC04C;
        if (!mt_run_to_done(&m, 20)) return 1;
        if (check(bs.state[0x01] == 0, "mission: arg1 Locust fails"))
            return 1;
        if (check(world[0x101D + tile] == 0x33,
                  "mission: arg1 grade restores tile")) {
            /* saved byte was 0x33 from the earlier staging */
            return 1;
        }
    }

    /* ================= arg2 setup/clears ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    bs.units[0x0C] = 4;   /* C620[0] */
    bs.pos_save_x[0] = 0x1111; bs.pos_save_y[0] = 0x2222;
    bs.room.story[4][0x24] = 9; bs.room.story[4][0x25] = 9;
    for (i = 0x27; i <= 0x30; i++) bs.room.story[4][i] = 9;
    bs.room.story[4][0x31] = 9; bs.room.story[4][0x32] = 9;
    if (!mission_begin(&m, &h, &bs, world, 2)) return 1;
    if (check(bs.pos_rec[0].x == 0x1111 && bs.pos_rec[0].y == 0x2222,
              "mission: arg2 saves positions")) return 1;
    if (check(bs.pos_406a[0] == 1 && bs.pos_4036[0] == 0xFFFF &&
              bs.pos_4004[0] == 0xFFFF, "mission: arg2 position slots"))
        return 1;
    if (check(bs.room.story[4][0x24] == 0 &&
              bs.room.story[4][0x25] == 0 &&
              bs.room.story[4][0x31] == 0 && bs.room.story[4][0x32] == 0,
              "mission: arg2 clears story[4] bytes")) return 1;
    for (i = 0x27; i <= 0x30; i++)
        if (check(bs.room.story[4][i] == 0, "mission: arg2 clears 27..30"))
            return 1;
    if (check(bs.units[8 * BLD_UNIT_STRIDE] == 0 &&
              bs.units[8 * BLD_UNIT_STRIDE + 0x0C] == 8,
              "mission: arg2 reserve unit 8")) return 1;
    if (check(bs.d55e[16] == 0xFE && bs.pos_40a2[8] == 0x1C,
              "mission: arg2 D566/40A2")) return 1;
    if (check(bs.units[8 * BLD_UNIT_STRIDE + 1] == 2 &&
              bs.units[8 * BLD_UNIT_STRIDE + 0x0F] == 20,
              "mission: arg2 19DD hp")) return 1;
    if (check(t.scene_setups == 1, "mission: arg2 scene 1")) return 1;
    if (check(bs.cursor_x == 0xFFFF && bs.cursor_y == 0x0001,
              "mission: arg2 134B cursor")) return 1;
    /* 134B: bit7 of Y adds 0xF80 (16-bit modular):
     * 0xFF80 + 2 = 0xFF82 -> + 0xF80 = 0x10F02 -> 0x0F02. */
    bs.pos_4036[0] = 0xFF80;
    mission_place_cursor(&m);
    if (check(bs.cursor_y == 0x0F02, "mission: 134B 0x80 wrap")) return 1;
    /* C620[0] == 8 -> entries 4. */
    bs.units[0x0C] = 8;
    bs.pos_4004[4] = 0x0ABC; bs.pos_4036[4] = 0x0DEF;
    mission_place_cursor(&m);
    if (check(bs.cursor_x == 0x0ABC && bs.cursor_y == 0x0DEF,
              "mission: 134B C620==8 entries 4")) return 1;

    /* ================= arg3 RNG &3 + 3 ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    t.draws[0] = 2;   /* a = 5 */
    t.draw_n = 1;
    if (!mission_begin(&m, &h, &bs, world, 3)) return 1;
    if (check(t.draw_i == 3, "mission: arg3 draws 1+2")) return 1;
    if (check(bs.room.story[4][0] == 'L' && bs.room.story[7][0] == 'L',
              "mission: arg3 first group templates")) return 1;
    if (check(bs.units[8 * BLD_UNIT_STRIDE + 0x0C] == 4 &&
              bs.units[12 * BLD_UNIT_STRIDE + 0x0C] == 8,
              "mission: arg3 C620 4..8")) return 1;

    /* ================= args 4..7 invasion/setup ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    if (!mission_begin(&m, &h, &bs, world, 4)) return 1;
    if (check(t.draw_i == 11, "mission: arg4 draws 2+9")) return 1;
    if (check(m.ui_0090 == 0 && bs.invasion_3772 == 0,
              "mission: arg4 0090 cleared/3772 off")) return 1;
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    t.draws[0] = 1;   /* arg6 coin = 1 -> arm */
    t.draw_n = 1;
    if (!mission_begin(&m, &h, &bs, world, 6)) return 1;
    if (check(bs.invasion_3772 == 1, "mission: arg6 coin arms 3772"))
        return 1;
    if (check(t.draw_i == 30, "mission: arg6 draws 1+2+3*9")) return 1;
    for (i = 0xFF0; i < 0x1000; i++)
        if (check(world[0x101D + i] == 0x40, "mission: 3772 fills 0xFF0"))
            return 1;
    if (check(bs.room.story[4][0] == 'J', "mission: 3772 JENNER"))
        return 1;
    if (check(bs.units[8 * BLD_UNIT_STRIDE + 0x0C] == 4 &&
              bs.units[11 * BLD_UNIT_STRIDE + 0x0C] == 7,
              "mission: 3772 first group 4")) return 1;
    if (check(bs.units[12 * BLD_UNIT_STRIDE + 0x0C] == 8,
              "mission: arg6 reserve at 12")) return 1;
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    if (!mission_begin(&m, &h, &bs, world, 7)) return 1;
    if (check(bs.invasion_3772 == 1 && t.draw_i == 38,
              "mission: arg7 arms without coin (2+4*9)")) return 1;

    /* ================= arg8 forced grade ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    if (!mission_begin(&m, &h, &bs, world, 8)) return 1;
    if (check(bs.pos_4072 == 1 && bs.units[8 * BLD_UNIT_STRIDE + 0x0C] == 8,
              "mission: arg8 0D49(0,0x81)")) return 1;
    if (check(t.scene_setups == 1, "mission: arg8 scene 2")) return 1;
    if (check(mission_step(&m) == MISSION_DONE, "mission: arg8 forced grade"))
        return 1;
    if (check(bs.state[0x01] == 0 && bs.ui_53b0_398e == 0,
              "mission: arg8 no grade case/epilogue")) return 1;

    /* ================= arg9 selection ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    if (!mission_begin(&m, &h, &bs, world, 9)) return 1;
    if (check(bs.ui_53b0_398e == 1, "mission: arg9 sets 398E"))
        return 1;
    if (check(t.draw_kind[MISSION_DRAW_1314] == 1 &&
              t.draw_kind[MISSION_DRAW_18EF] == 1 &&
              t.draw_kind[MISSION_DRAW_051B] == 1 &&
              t.draw_kind[MISSION_DRAW_06C3] == 1,
              "mission: arg9 setup draw order")) return 1;
    bs.w014a = 1;
    bs.cursor_y = 0x702D;
    bs.cursor_x = 0xD1C;   /* sel 2 */
    for (i = 0; i < 12; i++) t.keys[i] = 0x20;
    t.key_n = 12; t.key_i = 0;
    m.ticks = 0;   /* no spawn this step */
    m.idle = 0;    /* force the redraw block */
    (void)mission_step(&m);
    if (check(m.pick_flag[2] == 1 && m.picks == 1,
              "mission: arg9 first pick")) return 1;
    bs.cursor_x = 0xD20;   /* sel 3 */
    m.idle = 0;
    (void)mission_step(&m);
    if (check(m.pick_flag[3] == 1 && m.picks == 2,
              "mission: arg9 second pick")) return 1;
    bs.cursor_x = 0xD14;   /* sel 0 */
    m.idle = 0;
    if (check(mission_step(&m) == MISSION_DONE,
              "mission: arg9 third pick grades")) return 1;
    if (check(m.picks == 3 && t.actions == 1 && t.unit_draws == 2,
              "mission: arg9 action after third")) return 1;
    /* 0x50-frame spawn boundary and w014A == 0 latch. */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    if (!mission_begin(&m, &h, &bs, world, 9)) return 1;
    bs.w014a = 1;
    m.ticks = 0x50;
    (void)mission_step(&m);
    if (check(m.ticks == 0 && t.scene_setups == 1,
              "mission: arg9 0x50 spawn")) return 1;
    bs.w014a = 0;
    m.ticks = 0x50;   /* spawn boundary with w014A == 0 latches the grade */
    m.idle = 0;
    if (check(mission_step(&m) == MISSION_DONE,
              "mission: arg9 w014A=0 grades")) return 1;

    /* ================= gate warning once ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    if (!mission_begin(&m, &h, &bs, world, 0)) return 1;
    bs.cursor_x = 0xC3D; bs.cursor_y = 0xC049;
    (void)mission_step(&m);
    (void)mission_step(&m);
    if (check(t.prints == 1 && t.last_print == MISSION_TEXT_GATE,
              "mission: gate warning once")) return 1;
    /* outside the region (X == 0xC3C is not >) no warning */
    memset(&t, 0, sizeof t);
    bs.cursor_x = 0xC3C; bs.cursor_y = 0xC04C;
    (void)mission_step(&m);
    if (check(t.prints == 0, "mission: gate X strict")) return 1;

    /* ================= grading pass gates ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    m.host = h; m.bld = &bs; m.world = world; m.arg = 2;
    bs.room.story[0][0] = 0x22;
    m.done = 0; m.invasion = 0;
    mission_grade(&m);
    if (check(bs.state[0x01] == 1, "mission: grade arg2 pass")) return 1;
    memset(&bs, 0, sizeof bs);
    bs.room.story[0][0] = 0xFF;
    m.bld = &bs;
    mission_grade(&m);
    if (check(bs.state[0x01] == 0, "mission: grade arg2 mech FF fails"))
        return 1;
    memset(&bs, 0, sizeof bs);
    bs.room.story[0][0] = 0x22;
    t.flag_3992 = 1;
    m.bld = &bs;
    mission_grade(&m);
    if (check(bs.state[0x01] == 0, "mission: grade arg2 3992 gate")) return 1;
    t.flag_3992 = 0;

    /* ================= D310/D311 + coin flips ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    m.host = h; m.bld = &bs; m.world = world; m.arg = 5;
    bs.room.story[0][0] = 0x22;
    bs.units[7] = 1;    /* C61B */
    bs.units[8] = 2;    /* C61C */
    bs.invasion_3772 = 1;
    t.draws[0] = 1; t.draws[1] = 0; t.draw_n = 2; t.draw_i = 0;
    mission_grade(&m);
    if (check(bs.units[7] == 2 && bs.units[8] == 2,
              "mission: coin flips +1/+0")) return 1;
    if (check(t.draw_i == 2, "mission: two coin draws")) return 1;
    if (check(bs.state[0x04] == 1 && bs.state[0x05] == 1 &&
              bs.invasion_3772 == 0, "mission: D310/D311/3772 clear"))
        return 1;
    memset(&bs, 0, sizeof bs);
    m.bld = &bs; m.arg = 5;
    bs.room.story[0][0] = 0xFF;
    bs.units[7] = 4; bs.units[8] = 5;   /* both >=4: no draws */
    bs.invasion_3772 = 1;
    t.draw_i = 0; t.draw_n = 0;
    mission_grade(&m);
    if (check(t.draw_i == 0 && bs.units[7] == 4 && bs.units[8] == 5,
              "mission: coin flip bounds 4")) return 1;
    if (check(bs.state[0x04] == 1 && bs.state[0x05] == 0,
              "mission: D311 skipped on mech FF")) return 1;

    /* ================= epilogue 398E/reload ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    m.host = h; m.bld = &bs; m.world = world; m.arg = 9;
    bs.ui_53b0_398e = 1;
    t.once_4594 = 1;
    mission_grade(&m);
    if (check(bs.ui_53b0_398e == 0, "mission: epilogue clears 398E"))
        return 1;
    if (check(t.reloads == 1 && t.reload_arg == 0x1234 && t.once_4594 == 0,
              "mission: epilogue reload 3FF8")) return 1;
    /* callback 398E override path (arg9 setup sets 1, epilogue clears). */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    h.set_398e = mt_set398e;
    h.get_398e = mt_get398e;
    if (!mission_begin(&m, &h, &bs, world, 9)) return 1;
    if (check(t.set398e_calls == 1 && t.last_398e == 1 &&
              bs.ui_53b0_398e == 0,
              "mission: 398E callback set")) return 1;
    m.arg = 9;
    mission_grade(&m);
    if (check(t.last_398e == 0, "mission: 398E callback clear")) return 1;

    /* ================= 32AE tick penalty ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    t.terrain = 0x18;   /* >>3 = 3 */
    mt_host(&h, &t);
    if (!mission_begin(&m, &h, &bs, world, 0)) return 1;
    m.idle = 0;   /* force a redraw on this step */
    (void)mission_step(&m);
    if (check(m.ticks == 4, "mission: arg0 32AE>>3 tick add")) return 1;
    t.terrain = -8;   /* sar -8>>3 = -1 */
    m.idle = 0;
    (void)mission_step(&m);
    if (check(m.ticks == 4, "mission: arg0 32AE negative sar")) return 1;

    /* ================= TRAINING routing tables ================= */
    for (i = 0; i < (int)MISSION_COUNT; i++) {
        u8 stt[256];
        MissionRoute r;
        memset(stt, 0, sizeof stt);
        stt[0] = (u8)i;
        r = mission_training_route(stt);
        if (check(r.kind == MISSION_ROUTE_FAIL &&
                  r.target == mission_training_fail[i],
                  "mission: route fail table")) return 1;
        stt[1] = 1;
        r = mission_training_route(stt);
        if (check(r.kind == MISSION_ROUTE_PASS &&
                  r.target == mission_training_pass[i],
                  "mission: route pass table")) return 1;
        stt[4] = 1;
        r = mission_training_route(stt);
        if (check(r.kind == MISSION_ROUTE_RAID &&
                  r.target == MISSION_TRAIN_RAID,
                  "mission: route raid")) return 1;
    }
    {
        u8 stt[256];
        MissionRoute r;
        memset(stt, 0, sizeof stt);
        stt[0] = 9;
        r = mission_training_route(stt);
        if (check(r.kind == MISSION_ROUTE_INVALID,
                  "mission: route index 9 OPEN guard")) return 1;
        r = mission_training_route(NULL);
        if (check(r.kind == MISSION_ROUTE_INVALID,
                  "mission: route NULL")) return 1;
    }

    /* ================= text table ================= */
    if (check(mission_text(MISSION_TEXT_GATE) != NULL &&
              strcmp(mission_text(MISSION_TEXT_GATE),
                     "Don't come back here until you complete your mission!")
                  == 0, "mission: text gate")) return 1;
    if (check(mission_text(0x1234) == NULL, "mission: text unknown"))
        return 1;

    /* ================= NULL / bounds ================= */
    if (check(mission_begin(NULL, &h, &bs, world, 0) == 0,
              "mission: begin NULL")) return 1;
    if (check(mission_begin(&m, NULL, &bs, world, 0) == 0,
              "mission: begin NULL host")) return 1;
    if (check(mission_begin(&m, &h, NULL, world, 0) == 0,
              "mission: begin NULL bld")) return 1;
    if (check(mission_begin(&m, &h, &bs, NULL, 0) == 0,
              "mission: begin arg0 needs world")) return 1;
    if (check(mission_step(NULL) == MISSION_DONE,
              "mission: step NULL")) return 1;
    mission_spawn(NULL, 0, 0);
    mission_place_cursor(NULL);
    mission_grade(NULL);
    if (check(mission_mech_template(11) == NULL &&
              mission_mech_template(0) != NULL,
              "mission: mech template bounds")) return 1;
    /* arg > 9 and negative args fall into the common loop (no setup). */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    if (check(mission_begin(&m, &h, &bs, world, 10), "mission: arg10 begins"))
        return 1;
    bs.invasion_3772 = 1;
    if (check(mission_step(&m) == MISSION_DONE, "mission: arg10 grades"))
        return 1;
    if (check(mission_begin(&m, &h, &bs, world, -1),
              "mission: negative arg begins")) return 1;
    bs.invasion_3772 = 1;
    if (check(mission_step(&m) == MISSION_DONE, "mission: negative arg grades"))
        return 1;

    /* ================= 0D49 armour/crit RNG ================= */
    memset(&bs, 0, sizeof bs);
    memset(&t, 0, sizeof t);
    mt_host(&h, &t);
    h.rng = mt_rng;
    if (!mission_begin(&m, &h, &bs, world, 0)) return 1;
    bs.state[0x03] = 5;         /* D30F: 5 crit draws, no coin flips */
    t.draw_i = 0; t.draw_n = 0;
    mission_spawn(&m, 1, 0);    /* one first-group unit */
    /* 2 (x/y) + 5 crit draws */
    if (check(t.draw_i == 7, "mission: D30F=5 draws 2+5")) return 1;
    {
        int z = 1;
        for (i = 0x11; i <= 0x1B; i++) z &= bs.room.story[4][i] == 0;
        if (check(z, "mission: D30F armour reduction zeroes <=cut"))
            return 1;
    }
    memset(&bs, 0, sizeof bs);
    t.draw_i = 0;
    t.draws[0] = 0; t.draws[1] = 0;         /* x/y */
    for (i = 0; i < 5; i++) t.draws[2 + i] = (u8)i;  /* crit offsets */
    t.draws[7] = 1; t.draws[8] = 0; t.draws[9] = 1;  /* coin flips */
    t.draw_n = 10;
    bs.state[0x03] = 6;
    mission_spawn(&m, 1, 0);
    if (check(t.draw_i == 10, "mission: D30F=6 draws 2+5+3")) return 1;
    if (check(bs.room.story[4][0x69] == 1 &&
              bs.room.story[4][0x6B] == 0 &&
              bs.room.story[4][0x6A] == 1,
              "mission: coin flip order 69/6B/6A")) return 1;
    /* clamp > 6: table[6] = 20, 5 crit + 3 coin draws */
    memset(&bs, 0, sizeof bs);
    t.draw_i = 0;
    bs.state[0x03] = 9;
    mission_spawn(&m, 1, 0);
    if (check(bs.state[0x03] == 6,
              "mission: D30F clamp 6")) return 1;
    if (check(t.draw_i == 10, "mission: D30F=9 draws after clamp")) return 1;
    /* reserve limit clamp: b 0x8F -> slots 8..15 exactly. */
    memset(&bs, 0, sizeof bs);
    t.draw_i = 0; t.draw_n = 0;
    mission_spawn(&m, 0, 0x8F);
    if (check(bs.units[15 * BLD_UNIT_STRIDE + 0x0C] == 8 &&
              bs.d55e[23] == 0xFE,
              "mission: 0D49 reserve clamp 16")) return 1;

    /* ================= data: TRAINING.BLD routing ================= */
    {
        static u8 raw[0x4000];
        size_t raw_len = 0;
        if (!world_read_file("original/bld/TRAINING.BLD", raw, sizeof raw,
                             &raw_len)) {
            selftest_skip("mission TRAINING routing",
                          "original/bld/TRAINING.BLD");
        } else {
            size_t len = bld_load_raw(bldimg, sizeof bldimg, raw, raw_len);
            const u8 *p = bldimg + BLD_BASE;
            static const u16 BRIEF[8] =
                { 0x229, 0x40E, 0x4F3, 0x6F1, 0x812, 0x9AB, 0x9AB, 0x9AB };
            static const u16 FAIL[8] =
                { 0xAB4, 0xC17, 0xC91, 0xDB8, 0xEBA, 0xF44, 0xF44, 0xF44 };
            static const u16 PASS[8] =
                { 0xFF0, 0x10B3, 0x1142, 0x1318, 0x13E8, 0x167D, 0x167D,
                  0x167D };
            if (check(len == BLD_BASE + raw_len - 2u,
                      "mission: TRAINING payload length")) return 1;
            for (i = 0; i < 8; i++) {
                if (check((u16)(p[0x219 + 2 * i] |
                                (p[0x21A + 2 * i] << 8)) == BRIEF[i] &&
                          mission_training_brief[i] == BRIEF[i],
                          "mission: briefing table")) return 1;
                if (check((u16)(p[0xAA4 + 2 * i] |
                                (p[0xAA5 + 2 * i] << 8)) == FAIL[i] &&
                          mission_training_fail[i] == FAIL[i],
                          "mission: fail table")) return 1;
                if (check((u16)(p[0xFE0 + 2 * i] |
                                (p[0xFE1 + 2 * i] << 8)) == PASS[i] &&
                          mission_training_pass[i] == PASS[i],
                          "mission: pass table")) return 1;
            }
            if (check(p[0xA3F] == 0xF2 && p[0xA40] == 0xFB &&
                      p[0xA41] == 0xFD && p[0xA42] == 0xFC,
                      "mission: mech menu prefix")) return 1;
            if (check(p[0xA70] == 0xF9 && p[0xA71] == 0x07 &&
                      p[0xA72] == 0x78 && p[0xA73] == 0x0A &&
                      p[0xA74] == 0x7E && p[0xA75] == 0x0A &&
                      p[0xA76] == 0x84 && p[0xA77] == 0x0A &&
                      p[0xA78] == 0xF4 && p[0xA79] == 0x02,
                      "mission: mech menu table")) return 1;
            if (check(p[0xA87] == 0xF5 && p[0xA88] == 0x01 &&
                      p[0xA89] == 0xF4 && p[0xA8A] == 0x14 &&
                      p[0xA8B] == 0xFF && p[0xA92] == 0xF7 &&
                      p[0xA93] == 0x04 && p[0xA94] == 0x1F &&
                      p[0xA95] == 0x17 && p[0xA9B] == 0xF7 &&
                      p[0xA9C] == 0x01 && p[0xA9D] == 0xDB &&
                      p[0xA9E] == 0x0F && p[0xA9F] == 0xF1 &&
                      p[0xAA0] == 0x03 && p[0xAA1] == 0x01 &&
                      p[0xAA2] == 0xF3 && p[0xAA3] == 0x00,
                      "mission: F5 01 routing bytes")) return 1;
            if (check(p[0x171F] == 0xFE && p[0x1720] == 0x06 &&
                      p[0x1721] == 0xFD && p[0x1722] == 0xFA &&
                      p[0x1723] == 0x00 && p[0x1724] == 0xFC,
                      "mission: raid branch bytes")) return 1;
            if (check(p[0x1C66] == 0xF1 && p[0x1C67] == 0x00 &&
                      p[0x1C68] == 0x01 && p[0x1C69] == 0xF2 &&
                      p[0x1C6A] == 0xFB && p[0x1C6B] == 0xF5 &&
                      p[0x1C6C] == 0x03 && p[0x1C6D] == 0xFF,
                      "mission: epilogue bytes")) return 1;
            /* Drive the real script through F5 01 and check both routings. */
            {
                int pass;
                for (pass = 0; pass <= 1; pass++) {
                    BldState st;
                    BldLink link;
                    MissionBldCtx ctx;
                    BldStatus s;
                    int guard = 0;
                    memset(&st, 0, sizeof st);
                    memset(&link, 0, sizeof link);
                    memset(&ctx, 0, sizeof ctx);
                    ctx.result = pass;
                    link.mission = mission_bld_cb;
                    link.mission_ctx = &ctx;
                    bld_state_reset(&st);
                    st.link = &link;
                    st.dispatch_cb = bld_dispatch_state;
                    st.dispatch_ctx = NULL;
                    s = bld_run_yield(bldimg, len, &st, 20000);
                    while ((s == BLD_YIELD_INPUT || s == BLD_YIELD_TEXT ||
                            s == BLD_YIELD_DISPATCH) && guard++ < 4000) {
                        if (s == BLD_YIELD_DISPATCH &&
                            ctx.called > 1)
                            break;
                        s = bld_resume(bldimg, len, &st, 20000);
                    }
                    if (check(ctx.called >= 1, "mission: script hit F5 01"))
                        return 1;
                    if (pass) {
                        if (check(st.state[0x00] == 1 && st.state[0x01] == 1 &&
                                  st.state[0x03] == 0,
                                  "mission: pass routing state[0]++"))
                            return 1;
                    } else {
                        if (check(st.state[0x00] == 0 &&
                                  st.state[0x01] == 0 && st.state[0x03] == 1,
                                  "mission: fail routing retries"))
                            return 1;
                    }
                }
            }
        }
    }

    /* ================= data: embedded DS tables vs UNBTECH.exe ========= */
    {
        static u8 exe[0x40000];
        size_t exe_len = 0;
        if (!world_read_file("original/exe/UNBTECH.exe", exe, sizeof exe,
                             &exe_len)) {
            selftest_skip("mission DS tables", "original/exe/UNBTECH.exe");
        } else {
            const size_t ds = 0x3A1B0;
            static const u16 TEXTS[] = {
                MISSION_TEXT_SNICKER, MISSION_TEXT_GATE, MISSION_TEXT_CORNER,
                MISSION_TEXT_NO_HANDS, MISSION_TEXT_HANDS,
                MISSION_TEXT_LADDER, MISSION_TEXT_HOPE, MISSION_TEXT_SWITCH,
                MISSION_TEXT_STARTED, MISSION_TEXT_REFUSED
            };
            if (exe_len < 0x2C000) return 1;
            if (check(memcmp(exe + ds + 0x1632, mission_spawn_x, 8) == 0,
                      "mission: DS 1632 spawn X")) return 1;
            if (check(memcmp(exe + ds + 0x163A, mission_spawn_y, 8) == 0,
                      "mission: DS 163A spawn Y")) return 1;
            if (check(memcmp(exe + ds + 0x1642, mission_spawn_off_x, 24) == 0,
                      "mission: DS 1642 off X")) return 1;
            if (check(memcmp(exe + ds + 0x164E, mission_spawn_off_y, 24) == 0,
                      "mission: DS 164E off Y")) return 1;
            if (check(memcmp(exe + ds + 0x165A, mission_fail_armor, 7) == 0,
                      "mission: DS 165A fail armour")) return 1;
            for (i = 0; i < 11; i++) {
                u16 off = (u16)(exe[ds + 0x13E2 + 4 * i] |
                                (exe[ds + 0x13E3 + 4 * i] << 8));
                const u8 *tpl = mission_mech_template((unsigned)i);
                if (check(tpl != NULL && off >= 0x2F0 && off < 0x700 &&
                          memcmp(exe + 0x2B280 + off, tpl, 0x7D) == 0,
                          "mission: mech template table")) return 1;
                if (check(exe[ds + 0x140E + i] ==
                          mission_mech_140e((unsigned)i),
                          "mission: DS 140E byte")) return 1;
            }
            for (i = 0; i < (int)(sizeof TEXTS / sizeof TEXTS[0]); i++) {
                const char *txt = mission_text(TEXTS[i]);
                const char *orig = (const char *)(exe + ds + TEXTS[i]);
                if (check(txt != NULL &&
                          strcmp(txt, orig) == 0,
                          "mission: DS text matches EXE")) return 1;
            }
        }
    }

    /* Existing BLD replay pins must not move (2 = original/bld absent;
     * the bld group already gates them loudly when data is present). */
    {
        int pr = bld_replay_pins(0);
        if (check(pr != 1, "mission: 26 BLD pins unchanged"))
            return 1;
    }
    return 0;
}
