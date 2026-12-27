/* BattleTech CHI C recreation — the main loop (ring 0: structure only).
 * Each phase mirrors its original counterpart's ORDER and GATING; bodies fill in
 * over later rings. Function numbers are the original far-call targets. */
#include "loop.h"
#include "state.h"
#include "render.h"
#include "platform.h"
#include "audio.h"
#include "battle.h"
#include "spawner.h"
#include "combat.h"
#include "world.h"
#include "map_window.h"
#include "world_overlay.h"
#include "world_anim.h"
#include "saveload.h"
#include "scene.h"
#include "assets.h"
#include "anm.h"

#include <stdio.h>
#include <string.h>

GameState g;

/* Runtime-only bytes of the 0800:051B overlay ([D1F9], [32B2], [32AE],
 * [5390]:006A); marker arrays and D55E live in the session BldState. */
static WorldOverlayState s_world_overlay;

/* M2.3c world animation state: 1732 stream pointers/markers/ids (1F6/396C/
 * 409A/3920), 240B phase w5800 and the 57FE every-third-spin counter. */
static WorldAnimState s_world_anim;
/* 0x2892:D582 animation source (10 tiles x 3 frames x 0x80) derived from
 * ANIMATE.ICN at world render init (0800:320B chain). */
static u8 s_world_anim_src[WORLD_ANIM_SRC_BYTES];
static int s_mission_enabled;   /* install the BldLink.mission host */
static int s_mission_active;    /* a Mission owns the BLD walk */
static int s_world_anim_src_ok;

static GameKey s_key = KEY_NONE;

/* F4 key routing helpers (defined with their subsystems below). */
static int bld_dispatch_key(int key);
static int quiz_dispatch_key(int key);
static int menu_dispatch_key(int key);
static int world_dispatch_key(int key);
/* M2.4 exact traversal (defined after the world paint block, where the
 * staged 1DE9 segment lives). */
static LoopWorldStep world_traverse_exact(int dx, int dy);
static int loop_world_repeat_key(int dx, int dy);
/* M2.3c per-spin animation (240B every spin, 24C2 every third); defined with
 * the world subsystems below. */
static void loop_world_anim_step(void);
/* M3.3a battle presentation hook (defined with the combat block below). */
static void combat_present(const BattleState *b, int message,
                           const char *text);
static void world_facing_key(int dir);
static int loop_mission_begin(void *ctx, BldState *st, int arg);
/* Reset the lazily staged world render page (defined with the world
 * statics below; called when a world session is dropped so a later map
 * gets a fresh 1DE9 segment/A400 atlas instead of the previous one). */
static void world_render_reset(void);
/* D320 (D30C[0x14]) is shared by the main-loop timer and the quiz gate;
 * the alias helper lives with the new-game state below. */
static void d320_alias_from_timer(void);

/* Poll wall-clock/keys: timer tick or scancode into the key latch.
 * Original: fn1F3D_002F (timer check), fn1F3D_0259 (scancode read). */
void phase_input(void)
{
    if (!plat_pump(&s_key))
        g.quit = true;
}

/* Route the latched key: normalized 8-way directions (arrows + Home/End/
 * PgUp/PgDn + 0D1D ASCII/numpad aliases) scroll + move cursor and print the
 * DS:0x1AA direction label into window 4 (0800:00B3..00E3), SPACE opens the
 * menu.  Original: fn0800_2A2B, fn1E56_0D1D/0281, fn0800_218F, fn0800_051B,
 * fn0800_231D; SPACE (0x20) -> fn0800_2C50 action menu.
 * F4 HARNESS: an active BLD session owns the keyboard (queued into the
 * interactive bridge), then a staged world session (arrows / Yes-No prompt).
 * Without either, behavior is unchanged. */
void phase_dispatch(void)
{
    int key = (int)s_key;
    s_key = KEY_NONE;
    if (key == KEY_NONE)
        return;
    if (bld_dispatch_key(key))
        return;
    if (quiz_dispatch_key(key))
        return;
    if (menu_dispatch_key(key))
        return;
    if (world_dispatch_key(key))
        return;
    if (key == KEY_SPACE) {
        /* 0800:2C50 action menu (window1/menu1; Load 32B3 / Save 35D3). */
        (void)loop_menu_open_action();
    }
}

/* HARNESS key injection (loop.h): set the latched key and run the same
 * dispatch phase_input would feed. */
void loop_dispatch_key(int key)
{
    s_key = (GameKey)key;
    phase_dispatch();
}

/* Per-stock ticker tables (game DS statics, cf. reko/segments/UNBTECH_0800.asm).
 * Masks at +0x2A2 (file 0x3A452); price divisors at +0x2A8 (file 0x3A458). */
static const u16 TICKER_MASK[3]  = { 255, 7, 1 };
static const u16 TICKER_PRICE[3] = { 96, 90, 48 };

/* Forward: the 0800 main-loop body is suspended while a BLD session, the
 * training quiz, the world Yes/No prompt or a mission owns the flow (the
 * original runs those synchronously inside 0800, so its timer/encounter
 * block does not iterate meanwhile). Defined after the session statics. */
static int loop_encounter_suspended(void);

/* 0800:0287..02B5 encounter gate, pure: ((RNG & (s16)bD330) == 0) &&
 * bD310 != 0 && bD346 == 0. The mask byte is sign-extended (cbw) but the
 * roller returns AH=0 (207F:0BC0 xor ah,ah; al = s0^s1), so the high mask
 * bits never match. Verified UNBTECH_0800.asm:287-302.
 * bD310 is D30C[4]: the mission engine's invasion flag (0FDC:0629 sets it
 * when [3772] is armed; r2 0x8ABE is the only EXE writer). The older
 * "world-map active flag" label is NOT verified - the encounter gate just
 * tests the byte. bD346 is the star-map/alternate-view flag (0800:2DA8
 * arg 0x0E). bD335 (cooldown) is decremented before the roll but never
 * tested; w014A, D33D, b0057 and D30C[0] are not encounter gates. */
int loop_encounter_gate(const GameState *gs, u16 draw)
{
    if (!gs)
        return 0;
    return (u16)(draw & (u16)(s16)(s8)gs->rng_mask) == 0x00 &&
           gs->econ_gate != 0x00 && gs->starmap_flag == 0x00;
}

/* One per-iteration 0800:0287 roll: the raw 19FC:0BC0 draw is UNCONDITIONAL
 * (it happens before every gate), then the gate decides. Returns 1 when the
 * encounter should fire; the draw is returned via draw_out (optional). */
int loop_encounter_roll(GameState *gs, u16 *draw_out)
{
    u16 draw;
    if (!gs)
        return 0;
    draw = rng_draw_from(gs);
    if (draw_out)
        *draw_out = draw;
    return loop_encounter_gate(gs, draw);
}

/* Allowance threshold: 16-bit word from bytes bD33F (lo) | bD340<<8, dx = 0.
 * Original: fn0800_29F5 (0800:29F5; new-game init bD33F=0x32, bD340=0x00 = 50). */
static u32 allowance_threshold(void)
{
    return (u32)g.allow_thr_lo | ((u32)g.allow_thr_hi << 8);
}

/* One RNG draw, zero-extended byte (AH stays 0 through fn19FC_0BC0).
 * Original: fn19FC_0BC0 (runtime 19FC:0BC0 = file 0x1C7B0; state bytes
 * seg 0x3858:0x4FC0); cf. BattleTechCHI/Scripts/Combat/CombatRng.cs
 * (live-verified E1; identical algorithm, verified line-for-line).
 * Non-static for HARNESS selftest access (see loop.h). */
u16 rng_draw_from(GameState *st)
{
    u8 s0 = st->rng_s0, s1 = st->rng_s1, s2 = st->rng_s2;
    int carry = (s0 >> 1) & 1;
    int al = s0 >> 2;
    int nc = (s2 >> 7) & 1;          /* rcl s2,1 */
    s2 = (u8)(((s2 << 1) & 0xFF) | (u8)carry); carry = nc;
    nc = (s1 >> 7) & 1;              /* rcl s1,1 */
    s1 = (u8)(((s1 << 1) & 0xFF) | (u8)carry); carry = nc;
    carry ^= 1;                      /* cmc */
    al = (al - s0 - carry) & 0xFF;   /* sbb al,[si] */
    int c = al & 1;
    al >>= 1;
    s0 = (u8)((s0 >> 1) | (u8)(c << 7)); /* rcr s0,1 */
    st->rng_s0 = s0; st->rng_s1 = s1; st->rng_s2 = s2;
    return (u16)(s0 ^ s1);
}

u16 rng_draw(void)
{
    return rng_draw_from(&g);
}

/* 0800:4DC7 new-game restart PRE-2DA8 part (exact vector in §20.3f).
 * Every write below was re-checked against reko/segments/UNBTECH_0800.asm
 * (4DC7..4FF5); the presentation UI calls (2FDC(6)/1FBE/4CAC(1)/0388/
 * 104E(0xCC)/1DA8/1314/18EF) are HARNESS/presentation and skipped, as are
 * the 2DA8(4,1) tail and the 051B projection (modeled by loop_new_game_map
 * and run by loop_restart_new_game_full). bs may be
 * NULL: only the BldState-backed stores are skipped, the shared RNG still
 * advances by exactly 8 raw draws. [0152] is never touched. */
void loop_restart_new_game(GameState *gs, BldState *bs)
{
    int i, k;

    if (gs == NULL)
        return;

    if (bs != NULL) {
        /* D455..D452 = FF (0800:4DD0, written 455 down to 452). */
        for (i = 0; i < (int)BLD_ACTIVE_STORY; i++)
            bs->room.stored[i] = 0xFF;
        /* Story slots 0..7 byte0 = FF (0800:4DDC..4E0A, slots 7..0). */
        for (i = 0; i < (int)BLD_STORY_CAP; i++)
            bs->room.story[i][0] = 0xFF;
        /* Unit records 1..7 byte0 = FF (0800:4E0D). */
        for (i = 1; i < (int)BLD_ACTIVE_UNITS; i++)
            bs->units[(size_t)i * BLD_UNIT_STRIDE] = 0xFF;
        /* C618[0..5] = 0; C618 = C614+4 (0800:4E2D). */
        for (i = 0; i < 6; i++)
            bs->units[4 + i] = 0;
        /* D30C..D36F = 0 (0800:4E48, 0x64 bytes). */
        memset(bs->state, 0, 0x64);
        /* [53EA]:45DE[0..0x20] = 0 (0800:4E63, 0x21 bytes). */
        memset(bs->cache_45de, 0, sizeof bs->cache_45de);
        /* C614[0] = 0; C620[0] = 8 (0800:4E79). */
        bs->units[0x00] = 0;
        bs->units[0x0C] = 8;
        /* D138 + i*0x10 |= 0x1F, i = 0..5 (0800:4EC5; OR, not store). */
        for (i = 0; i < 6; i++)
            bs->d138[i] |= 0x1F;
        /* C615/C623/C616/C617/C61F/C624/C622 (0800:4EDF..4F0B). */
        bs->units[0x01] = 8;    /* C615 */
        bs->units[0x0F] = 0x50; /* C623 */
        bs->units[0x02] = 9;    /* C616 */
        bs->units[0x03] = 7;    /* C617 */
        bs->units[0x0B] = 0;    /* C61F */
        bs->units[0x10] = 0;    /* C624 */
        bs->units[0x0E] = 0;    /* C622 */
        /* D562 = 0x96: [539C]:D562 is the same segment as D55E (0800:068F
         * and 0946 read both via es:[si+...]), so this is D55E+4. */
        bs->d55e[4] = 0x96;
        /* D55E[0x10..0x17] = FE (0800:4F1A). */
        for (i = 0x10; i < 0x18; i++)
            bs->d55e[i] = 0xFE;
    }

    /* 8 raw draws (0800:4F37..4F65): i = 0..3, k = 0 then 0xC. */
    for (i = 0; i < 4; i++) {
        for (k = 0; k <= 0xC; k += 0xC) {
            u16 draw = rng_draw_from(gs);
            if (bs != NULL && (draw & 1))
                bs->d55e[i + k] = 0x92;
        }
    }

    /* D33F = 0x32, D340 = 0 (0800:4F6C). */
    gs->allow_thr_lo = 0x32;
    gs->allow_thr_hi = 0;

    if (bs != NULL) {
        /* D451/D450/D557 = 0 (0800:4F71..4F84). */
        bs->milestone = 0;
        bs->training_complete = 0;
        bs->d557 = 0;
        /* D517/D4D7/D497[0..0x3F] = 0 (0800:4F8F). */
        memset(bs->d517, 0, sizeof bs->d517);
        memset(bs->d4d7, 0, sizeof bs->d4d7);
        memset(bs->d497, 0, sizeof bs->d497);
    }

    /* Cursor A44B = 0xC45, A44D = 0xC019 (0800:4FBF, via [538C]/[538E]). */
    gs->cursor_x = 0xC45;
    gs->cursor_y = 0xC019;

    if (bs != NULL) {
        /* BldState.cursor_x/y stage the same named A44B/A44D words used by
         * the interpreter opcodes; segment identity vs [538C]/[538E] is
         * OPEN, so both C mirrors are kept consistent. */
        bs->cursor_x = 0xC45;
        bs->cursor_y = 0xC019;
        /* Slots 0..3: 40A6/409A = 0, 3978/396C = FF (0800:5025).
         * Slots 4..11: 40A6/409A = 0x10, 3978/396C = FF (0800:505F). */
        for (i = 0; i < 4; i++) {
            bs->pos_40a6[i] = 0;
            bs->pos_409a[i] = 0;
            bs->pos_3978[i] = 0xFF;
            bs->pos_396c[i] = 0xFF;
        }
        for (i = 4; i < (int)BLD_RESTART_SLOTS; i++) {
            bs->pos_40a6[i] = 0x10;
            bs->pos_409a[i] = 0x10;
            bs->pos_3978[i] = 0xFF;
            bs->pos_396c[i] = 0xFF;
        }
        /* 0800:505F writes 40A6[4..11]=0x10, which is the same memory as
         * 409A[16..23] (and 40AA[0..7]); 40A6[0..3]/409A[12..15] are 0
         * from the 5025 loop.  Mirror the aliased bytes for the 051B NPC
         * layer and 24C2 sprite-id updates. */
        memset(bs->pos_409a + 12, 0, 4);
        memset(bs->pos_409a + 16, 0x10, 8);
        bld_pos_409a_aliases(bs);
        /* [53D0]:0x64 = 0, :0xFC = 1; [53B0]:398E = 0; [53EC]:374A = 0
         * (0800:5094). */
        bs->ui_53d0_64 = 0;
        bs->ui_53d0_fc = 1;
        bs->ui_53b0_398e = 0;
        bs->ui_53ec_374a = 0;
        /* [01A8] = 0 ([56B6]:01A8 = menu_sel[0x11]) and [014A] = 1. */
        bs->menu_sel[BLD_MENU_SEL_01A8] = 0;
        bs->w014a = 1;
    }

    /* D370/D372 = 0x14/0; D374/D378/D37C = 0; D456 = 1 (0800:4E79..4EBC). */
    gs->credits = 0x14;
    gs->holdings[0] = 0;
    gs->holdings[1] = 0;
    gs->holdings[2] = 0;
    if (bs != NULL) {
        bs->credits = 0x14;          /* same tD370 word as gs->credits */
        bs->unit_id_counter = 1;     /* D456 */
    }
    gs->b4621 = 0;                  /* [0x4621] */
    gs->w014A = 1;                  /* [014A] = 1 */
}

/* --- New-game startup (slice 1A; contract in loop.h) --- */

/* 0800:051B first icon loop tables DS:0x2AE / DS:0x2BE (EXE file 0x3A45E /
 * 0x3A46E): icon screen X/Y per occupied-unit order. Screen coordinates,
 * not formation deltas (unit0 = 0xD0/0x60). */
static const u16 NEWGAME_DISP_X[LOOP_WORLD_UNITS] =
    { 0xD0, 0xD0, 0xD0, 0xD8, 0xC8, 0xD8, 0xC8, 0xD8 };
static const u16 NEWGAME_DISP_Y[LOOP_WORLD_UNITS] =
    { 0x60, 0x58, 0x68, 0x60, 0x60, 0x58, 0x68, 0x68 };

static void newgame_rng_snap(u8 out[3], const GameState *gs)
{
    out[0] = gs->rng_s0;
    out[1] = gs->rng_s1;
    out[2] = gs->rng_s2;
}

/* --- Split cold-boot phases (M1.2; contracts in loop.h) ---
 * loop_new_game_state below composes these in the original order, so the
 * title/prompt driver can run the dither fill on the title screen and the
 * 4DC7/2DA8 staging after the key without changing any state or RNG draw. */

int loop_new_game_seed(GameState *gs, BldState *bs)
{
    if (!gs || !bs)
        return 0;
    memset(gs, 0, sizeof *gs);
    bld_state_reset(bs);
    /* C startup platform policy (docs/engine/main-loop.md): the hardware
     * prompts are skipped and EGA/VGA is fixed, so the boot adapter constant
     * is 2 from cold boot (the original 0D27 sets it before any drawing). */
    gs->w4FBA = 2;
    /* Menu 0x17's row count is live memory shared with 1E56:0B5E; a fresh
     * game starts from the static record value (loop_stage_bld seeds the
     * staged session the same way). */
    {
        TextWindowTable t;
        TextMenuRecord rec;
        text_descriptors_defaults(&t);
        if (text_menu_read(&t, 0x17u, &rec))
            bs->menu17_rows = rec.rows;
    }
    /* The shared roller's DS image seed (EXE file 0x3F170: 04 03 02). */
    gs->rng_s0 = 0x04;
    gs->rng_s1 = 0x03;
    gs->rng_s2 = 0x02;
    return 1;
}

int loop_new_game_dither(GameState *gs, LoopWorldRuntime *rt)
{
    int i;
    if (!gs || !rt)
        return 0;
    /* 0800:50C8: fill 1DE9:9FB with 256 raw draws (runs before 4DC7). */
    for (i = 0; i < LOOP_WORLD_DITHER_BYTES; i++) {
        rt->dither[i] = (u8)rng_draw_from(gs);
        rt->rng_draws++;
    }
    newgame_rng_snap(rt->rng_after_dither, gs);
    return 1;
}

static void world_exact_build_new_game(const WorldMap *m,
                                       const LoopWorldRuntime *rt,
                                       u16 cursor_x, u16 cursor_y);

int loop_new_game_restart(GameState *gs, BldState *bs, LoopWorldRuntime *rt)
{
    if (!gs || !rt)
        return 0;
    /* 0800:4DC7: exact state vector + its eight inline D55E draws. */
    loop_restart_new_game(gs, bs);
    rt->rng_draws += 8u;
    newgame_rng_snap(rt->rng_after_restart, gs);
    return 1;
}

int loop_new_game_map(GameState *gs, BldState *bs, const WorldMap *m,
                      LoopWorldRuntime *rt)
{
    int i, n, row, col, written;
    u8 ramp = 0x90;

    if (!gs || !bs || !m || !rt)
        return 0;
    /* 0800:2DA8(4,1) tail. The map file itself is already parsed in m
     * (world_map_load); the runtime writes below are the audited subset. */
    bs->w0150 = 0x55;          /* [0150] = 0x55 (arg2 != 0x0E) */
    gs->starmap_flag = 0;      /* D346 = 0 */
    /* Block-grid ramp (runs before the [014C] gate). */
    {
        int off = ((int)m->header[2] << 3) + (int)m->header[1];
        rt->block_grid_base = (u16)(0x664 + off);
        written = 0;
        for (row = 0; row < (int)m->height / 8; row++) {
            for (col = 0; col < (int)m->width / 8; col++) {
                int pos = off + row * 8 + col;
                if (pos >= 0 && pos < LOOP_WORLD_BLOCK_GRID) {
                    rt->block_grid[pos] = ramp;
                    written++;
                }
                ramp++;
            }
        }
        rt->block_grid_len = written;
    }
    /* Eight NPC stock rows; skipped when [014C] != 0 (stats overview). */
    if (bs->w014c == 0) {
        for (i = 0; i < LOOP_WORLD_UNITS; i++) {
            u8 dir = (u8)(rng_draw_from(gs) & 7u);
            rt->rng_draws++;
            u8 tail = m->tail8[dir];
            BldPosRec *r = &bs->pos_rec[i];
            /* D399 = 1; D398 = (dir<<4)|tail[dir]; the D390 row's four
             * words are building X/Y of tail[dir]; 4024/4056 mirror it. */
            r->b9 = 1;
            r->b8 = (u8)((dir << 4) | tail);
            r->w4 = m->building_x[tail];
            r->w6 = m->building_y[tail];
            r->x = m->building_x[tail];
            r->y = m->building_y[tail];
            bs->pos_save_x[i] = m->building_x[tail];
            bs->pos_save_y[i] = m->building_y[tail];
            /* 4024/4056 are 4004/4036 entries 0x10..0x17 (and the 4014
             * view's 8..15 words). Keep the unified aliases in step. */
            bs->pos_4004[0x10u + (unsigned)i] = m->building_x[tail];
            bs->pos_4036[0x10u + (unsigned)i] = m->building_y[tail];
            bs->pos_4014[8u + (unsigned)i] = m->building_x[tail];
            bs->pos_4046[8u + (unsigned)i] = m->building_y[tail];
            bs->pos_397c[i] = 0xFF;
            bs->pos_409a[16u + (unsigned)i] = 0x10;   /* 40AA[i] */
        }
        bld_pos_409a_aliases(bs);
    }
    newgame_rng_snap(rt->rng_after_map, gs);

    /* MTP-derived tables the BLD talk flow reads: 246C:A461 NPC names
     * (MTP 0x05), 246C:A561 building names (0x85), [5460]:4602 slot map
     * (0x205). The original world loader stages them; the persistent
     * new-game state carries them into the BLD session. */
    memcpy(bs->npc_name, m->npc_names, sizeof bs->npc_name);
    memcpy(bs->bldg_name, m->building_names, sizeof bs->bldg_name);
    memcpy(bs->map4602, m->slot_map, sizeof bs->map4602);
    /* 0800:2DA8 also reads the MTP 0x20-byte X/Y tables into 3092:4564/
     * 4596 and the 8-byte tail into 3092:3768 (the alt X/Y pair at
     * 39B4/39D4 is not modelled in BldState). The 24C2 NPC wander reads
     * 4564/4596/3768, so stage the three verified copies here. */
    memcpy(bs->pos_x_table, m->building_x, sizeof m->building_x);
    memcpy(bs->pos_y_table, m->building_y, sizeof m->building_y);
    memcpy(bs->pos_cell_lookup, m->tail8, sizeof m->tail8);
    memcpy(bs->alt_x_table, m->alt_x, sizeof m->alt_x);
    memcpy(bs->alt_y_table, m->alt_y, sizeof m->alt_y);
    /* Exact parallel 1DE9 model for the 4DC7 104E(0xCC) -> 2DA8(4,1) ->
     * 1DA8 -> 1314 grid/codes (paint page pins stay untouched). */
    world_exact_build_new_game(m, rt, gs->cursor_x, gs->cursor_y);

    /* 0800:051B state projection. Party records are the 400C/403E/4072
     * arrays, story slots 0..3 the 4004/4036/406A arrays. New game:
     * record 0 only, no story slots. */
    n = 0;
    for (i = 0; i < 8; i++) {
        const u8 *rec = &bs->units[(size_t)i * BLD_UNIT_STRIDE];
        if (rec[0] == 0xFF || rec[0xC] < 8)   /* C614 byte0 / C620 */
            continue;
        rt->disp_x[n] = NEWGAME_DISP_X[n];
        rt->disp_y[n] = NEWGAME_DISP_Y[n];
        BLD_REC_X(bs, n) = gs->cursor_x;
        BLD_REC_Y(bs, n) = gs->cursor_y;
        BLD_REC_ACTIVE(bs, n) = 1;
        n++;
    }
    rt->unit_count = (u16)n;
    n = 0;
    for (i = 0; i < 4; i++) {
        if (bs->room.story[i][0] == 0xFF)
            continue;
        bs->pos_4004[n] = gs->cursor_x;
        bs->pos_4036[n] = gs->cursor_y;
        bs->pos_406a[n] = 1;
        n++;
    }

    return 1;
}

/* Full 0800:4DC7 restart (M3.3c): the pre-2DA8 part (loop_restart_new_game:
 * exact state vector, its 8 inline D55E draws, cursor A44B/A44D,
 * slot zeroing and the 5094 flag writes), then the 2DA8(4,1) tail +
 * 051B projection (loop_new_game_map: 8 NPC stock draws, block-grid
 * ramp, map name/table staging, unit projection). The loaded world map
 * and session runtime are used when available; missing map (or NULL bs)
 * skips the tail and the projection (guard). loop_restart_new_game
 * remains the pre-2DA8 helper for startup composition; loop_new_game_state
 * keeps its exact 273-draw pin. Used by the death prompt Yes path. */
int loop_restart_new_game_full(GameState *gs, BldState *bs)
{
    const WorldMap *m;
    LoopWorldRuntime *rt;

    if (!gs)
        return 0;
    loop_restart_new_game(gs, bs);
    m = loop_world_map();
    rt = loop_world_runtime();
    if (!m || !rt || !bs)
        return 1;   /* guard: no loaded map / no BldState / no runtime */
    return loop_new_game_map(gs, bs, m, rt);
}

int loop_new_game_entry_draw(GameState *gs, LoopWorldRuntime *rt,
                             u16 *out_draw)
{
    u16 draw;
    if (!gs || !rt)
        return 0;
    /* 0800:0000 entry: 0800:48B7(0x0F,0) takes one raw draw (the ANM
     * presentation itself is driven by the startup/M1.2 player). */
    draw = rng_draw_from(gs);
    if (out_draw)
        *out_draw = draw;
    rt->rng_draws++;
    newgame_rng_snap(rt->rng_end, gs);
    return 1;
}

int loop_new_game_state(GameState *gs, BldState *bs, const WorldMap *m,
                        LoopWorldRuntime *rt)
{
    if (!gs || !bs || !m || !rt)
        return 0;
    memset(rt, 0, sizeof *rt);
    if (!loop_new_game_seed(gs, bs))
        return 0;
    if (!loop_new_game_dither(gs, rt))
        return 0;
    if (!loop_new_game_restart(gs, bs, rt))
        return 0;
    if (!loop_new_game_map(gs, bs, m, rt))
        return 0;
    if (!loop_new_game_entry_draw(gs, rt, NULL))
        return 0;
    return 1;
}

/* 0800:0467..051B death prompt (see loop.h). The blocking text/key UI is the
 * callback; the gate, name choice, Yes/No consequence and [0152] exit are
 * exact. */
LoopDeathPromptResult loop_death_prompt(GameState *gs, BldState *bs,
                                        LoopDeathPromptCb cb, void *user)
{
    int party_wipe;
    const char *name = NULL;
    int yes;

    if (gs == NULL)
        return LOOP_DEATH_SKIP;
    /* 0800:0496 gate: [014A]==0 || [01A8]!=0. */
    if (!(gs->w014A == 0 || (bs != NULL && bs->menu_sel[BLD_MENU_SEL_01A8] != 0)))
        return LOOP_DEATH_SKIP;

    party_wipe = (gs->w014A == 0);
    if (party_wipe) {
        /* 0800:04B0: C614[0]==FF -> DS:F1 "Jason", else DS:F7 "Rex",
         * followed by the DS:FB death text. NULL bs behaves like a fresh
         * (empty-slot) state. */
        name = (bs == NULL || bs->units[0] == 0xFF) ? "Jason" : "Rex";
    }
    /* 0800:04E5: DS:12F prompt + 0800:1A13(1); NULL cb = entry default Yes. */
    yes = cb != NULL ? cb(party_wipe, name, user) : 1;
    if (yes)
        /* 0800:4DC7 full restart (M3.3c): pre-2DA8 vector + its 8 inline
         * draws, then the 2DA8(4,1) tail (8 NPC draws + map staging) and
         * the 051B unit projection, using the loaded world map/runtime
         * when available. */
        loop_restart_new_game_full(gs, bs);
    else
        gs->w0152 = 1;

    /* 0800:050D: continue iff [0152]==0. */
    return gs->w0152 != 0 ? LOOP_DEATH_EXIT : LOOP_DEATH_CONTINUE;
}

/* Format credits as left-justified width-10 decimal (trailing spaces + NUL).
 * Original: fn1631_1FDF credit-display tail (1631:1FDF via 207F:3BD2/3B9E;
 * buffer 0x3092:0x12, pad loop 1631:2060..2076). Display path is Ring 2/3. */
static void format_credits(void)
{
    int n = snprintf(g.credit_text, sizeof g.credit_text, "%u", g.credits);
    if (n < 0) n = 0;
    while (n < 10 && n < (int)sizeof(g.credit_text) - 1)
        g.credit_text[n++] = ' ';
    g.credit_text[n] = '\0';
}

/* Decrement game timers; unconditional econ_cycle decrement + wrap detection.
 * Original: fn0800_0000 timer block (0800:0213..02FB). */
void phase_timer(void)
{
    if (loop_encounter_suspended())
        return; /* the 0800 body does not iterate while a synchronous
                 * callee (BLD/quiz/prompt/mission) owns the flow */
    if (g.cooldown_a != 0)            /* 0800:0235: if (bD335 != 0) bD335-- */
        g.cooldown_a--;
    if (g.timer_b_gate != 0) {        /* 0800:0243: 16-bit borrow chain */
        u8 old_lo = g.timer_b_lo;
        g.timer_b_lo--;
        if (old_lo == 0x00)
            g.timer_b_hi--;
        g.timer_b_gate = (u8)(g.timer_b_lo | g.timer_b_hi);
        if (g.timer_b_gate == 0x00) {
            /* Map-window check (tA44B in [0x800,0xD00), tA44D in
             * [0x6000,0xB000)); 0800:024F..0285. */
            if (g.cursor_x >= 0x0800 && g.cursor_x < 0x0D00 &&
                g.cursor_y >= 0x6000 && g.cursor_y < 0xB000)
                /* OPEN (ring-1): callee fn1543_0C72(1) is unported (ring 4/5);
                 * latch preserves the condition + call site. */
                g.region_event = true;
        }
    }
    {   /* Random-encounter roll: (RNG & (s16)bD330)==0, gated on
         * bD310!=0 && bD346==0; 0800:0287..02B5. The draw is unconditional
         * in the 0800 body; while another owner (BLD/quiz/prompt/mission)
         * holds the flow the original body does not iterate, so the roll is
         * skipped entirely (no RNG advance). */
        u16 r;
        if (!loop_encounter_suspended() &&
            loop_encounter_roll(&g, &r)) {
            /* OPEN (ring-1): callee fn183B_000A(0) is combat (ring 5);
             * latch preserves the roll outcome + gate. */
            g.encounter_pending = true;
        }
    }
    if (g.timer_c != 0)               /* 0800:02B6: bD329 */
        g.timer_c--;
    if (g.timer_d != 0)               /* 0800:02C7: bD320 */
        g.timer_d--;
    d320_alias_from_timer();
    if (g.timer_e != 0)               /* 0800:02D4: bD321 */
        g.timer_e--;
    if (g.timer_f != 0)               /* 0800:02E1: bD322 */
        g.timer_f--;
    {   /* 0800:02EE: UNCONDITIONAL decrement; economy fires when the
         * pre-decrement value is 0 (wrap 0x00 -> 0xFF, the jz 02FE edge). */
        u8 old = g.econ_cycle;
        g.econ_cycle--;
        g.economy_due = (old == 0x00);
    }
}

/* On econ_cycle wrap with econ_gate==0: allowance +15, credit format, tickers.
 * Original: fn0800_0000 economy block (0800:02FE..0448). */
void phase_economy(void)
{
    size_t i;
    u32 wealth, thr;
    if (!g.economy_due)
        return;
    g.economy_due = false;
    /* 0800:0348: wealth = D370+D372 + D374+D376 + D378+D37A + D37C+D37E
     * (three adc-chained u32 adds; plain u32 + wraps identically). */
    wealth = g.credits + g.holdings[0] + g.holdings[1] + g.holdings[2];
    /* RESOLVED 2026-12-15 (was flagged as a live contradiction): the gate below
     * is exactly what the machine does (JNE skips on bD310!=0; unsigned
     * JL/JG/JBE + JGE/JG/JA chains; verified byte-for-byte at image
     * 0x329-0x37A via r2 disasm). The contradiction dissolved on two facts:
     * (a) the threshold is the full D340:D33F WORD and is SAVE-DEPENDENT —
     * 50 at new-game init but 0x0BB8 = 3000 in the GAME5 save (single writer
     * is the init; the progression writer is unmapped). GAME5 wealth 14863
     * (resp. 16508 at observation time) >= 3000, i.e. firmly on the growth
     * side — exactly where the observed x100/90 ticks land;
     * (b) bD310 has exactly ONE writer (0FDC:0629 sets =1 on the armed
     * invasion flag; see loop_encounter_gate - the old "world-map entry"
     * reading is unverified); both gates open only PRE-ENTRY
     * (boot/title/load windows), which is when the observed growth ticks
     * fired (load-sequence ticks with the save's holdings already loaded).
     * Fresh-boot allowance (20->35->50, cap holds) runs in the same pre-entry
     * window with T=50. No Unicorn run needed: every branch in the gate
     * region is an unambiguous JNE/Jcc (the old ambiguity was Reko-level).
     * OPEN micro-items: what raises T 50->3000 (scripted writer unmapped);
     * a mid-session D378 14806->13326 dip (mechanism unmapped; credits
     * untouched; needs a controlled battle with pre/post holding reads). */
    if (g.econ_gate == 0x00) {
        /* First threshold pass (0800:0333..0353): +15 iff threshold > wealth. */
        thr = allowance_threshold();
        if (thr > wealth)
            g.credits += 15u;
        format_credits();
    }
    if (g.econ_gate == 0x00) {
        /* Second threshold pass (0800:0358..0377): skip tickers iff
         * threshold <= wealth (the jge/jg/ja skip chain to 044Ah). */
        thr = allowance_threshold();
        if (thr <= wealth)
            return;
        /* Ticker loop (0800:037A..0448): per stock, RNG-masked multiply/
         * divide into the scratch shadow (3D1C = u32*=, 3D44 = u32/=,
         * 3D6C->3EC4 = u32>>=; cf. UNBTECH_207F.asm 3E2E/3E62/3EC4). */
        for (i = 0; i < 3; i++) {
            u16 cx = (u16)(TICKER_MASK[i] & rng_draw());
            if (cx == 0x00) {
                g.ticker_shadow[i] = g.ticker_shadow[i] * (u32)TICKER_PRICE[i];
                g.ticker_shadow[i] = g.ticker_shadow[i] / 110u;
            } else {
                g.ticker_shadow[i] = g.ticker_shadow[i] * 100u;
                g.ticker_shadow[i] = g.ticker_shadow[i] / (u32)TICKER_PRICE[i];
            }
            /* i==2 BakPhar clamp (0800:0422..0437): condition reads LIVE
             * holdings; the >>=2 lands on the shadow. */
            if (i == 2) {
                u16 bak_hi = (u16)(g.holdings[2] >> 16);
                u16 bak_lo = (u16)g.holdings[2];
                if (bak_hi != 0x00 || bak_lo > 18000u)
                    g.ticker_shadow[2] >>= 2;
            }
        }
    }
    /* OPEN (ring-1): scratch-shadow seeding is unconfirmed -- the image at
     * 0x3092:D374 is zero and no holdings->shadow copy is mapped yet, so the
     * shadow persists across ticks as plain RAM. T3 differential (ring 2+
     * harness) must settle whether 0x3092 aliases live DS at runtime or a
     * copy runs in new-game/spawn flows (fn0800_4DC7 / 2DA8-tail candidates).
     * Display consumption of the shadow is render work (ring 2/3). */
}

/* Animate + repaint the frame (tile grid + border) when w014A != 0.
 * Original: fn0800_240B (w5800 page 0->1->2), fn0800_24C2 (NPC anim, 8 slots),
 * fn207F_1314(tA44D, tA44B); fn207F_18EF [live 0x1B8AF]; fn1F3D_06C3 [live
 * 0x19263, adapter dispatch]. Ring 0: heartbeat pixel proves the phase runs. */
void phase_render(void)
{
    loop_visibility_reveal();
    if (g.w014A != 0) {
        /* Paint the world map when a world session is live and no text/UI
         * screen owns g_fb (world prompt, Training quiz, staged BLD).
         * Original: fn0800_240B/24C2/1314/18EF/06C3; the paint chain is
         * HARNESS-wired here (left panel/overlays still OPEN). */
        if (!loop_quiz_active() && loop_bld_state() == NULL &&
            !loop_world_prompt_pending() && !loop_menu_active()) {
            /* 0800:044A..0467 run before the map composition:
             * 240B every spin, 24C2 when [57FE] hits its third value. */
            loop_world_anim_step();
            if (loop_world_paint_full())
                return;
            /* Fallback heartbeat while no world session is renderable. */
            g_fb[(g.frames / 30) % SCREEN_N] =
                (u8)(((g.frames / 30) % 16));
        }
    }
}

/* Building/story layer: dispatcher text + room continuation.
 * Original: fn1CD3_17C6(); fn1E56_03F5(text_id, ds); fn1E56_0388();
 * fn0800_1A13(1); continue ? fn0800_4DC7 : w0152 = 1. Ring 4.
 * HARNESS-only resumable page path: advances a staged BLD session one
 * yield/terminal step per call; no-op when nothing is staged. Verified
 * render events from the interpreter drive a synchronous bridge into the
 * static descriptor table + TextWindow (input/F5 noted in loop.h; FA now
 * draws the 9-patch frame pixels). */
#define LOOP_BLD_CAP 32768u
static u8 s_bld_img[LOOP_BLD_CAP];
static size_t s_bld_len;
static int s_bld_step_cap;
static BldState s_bld_state;
static BldLink *s_bld_link;      /* opt-in link attached to s_bld_state */
static BldLink s_bld_game_link;  /* loop-owned link drawing from g.rng_* */
static BldStatus s_bld_status = BLD_ERR_NULL;
static int s_bld_active;
static int s_bld_started;
static int s_bld_done;
static unsigned s_bld_post_ff_count; /* outer 0FDC:0008 1CD3:0004(0x0E) */
static int s_bld_post_ff_done;
static int s_bld_post_ff_result;    /* recorded AX of that outer 0x0E call */

/* Opt-in strict dispatch pause (HARNESS extension, loop.h): when enabled a
 * BLD_YIELD_DISPATCH waits for loop_bld_complete_dispatch instead of
 * auto-resuming, and the post-FF outer 0x0E call is deferred the same way. */
static int s_bld_dispatch_wait;
static int s_bld_dispatch_pending;
static int s_bld_dispatch_outer;   /* pending is the post-FF outer 0x0E */
static int s_bld_dispatch_case = -1;
static int s_bld_dispatch_result;

/* Outer 0FDC:0008 epilogue (0FDC:015D..01BA): ordered ledger of the
 * window/UI steps plus the once-per-session guard (see loop.h). */
#define LOOP_BLD_OUTER_STEPS 4u
static LoopBldOuterStep s_bld_outer[LOOP_BLD_OUTER_STEPS];
static unsigned s_bld_outer_n;
static unsigned s_bld_outer_runs;
static int s_bld_outer_done;

/* Optional host event hook (loop.h): observed synchronously at the end of
 * bld_event_bridge; caller-owned, never stored past stage/unstage. */
static LoopBldEventHook s_bld_event_hook;
static void *s_bld_event_hook_ctx;

/* Render-bridge state (HARNESS wiring of verified interpreter events). */
static TextWindowTable s_bld_table;
static TextWindow s_bld_window;
static int s_bld_last_frame_id = -1;
static int s_bld_last_ui_id = -1;
static int s_bld_last_ui_arg = -1;
static unsigned s_bld_ev_counts[BLD_EV_KIND_COUNT];

/* Interactive BLD input bridge state (HARNESS wiring of verified 1E56:0B5E,
 * 0800:1A13, 1F3D:0259 wait behavior; see loop.h). */
#define LOOP_BLD_INPUT_CAP 256u
static int s_bld_interactive;
static int s_bld_wait_hold;   /* 1 = FB wait-key blocks for a real key */
static LoopBldPauseKind s_bld_pause;
static int s_bld_in_keys[LOOP_BLD_INPUT_CAP];
static unsigned s_bld_in_head;
static unsigned s_bld_in_tail;
static unsigned s_bld_in_count;
static TextMenuState s_bld_menu;
static TextYesNoState s_bld_yesno;
static struct {
    int menu_ready;
    int menu_answer;
    int yesno_ready;
    int yesno_answer;
    unsigned menu_calls;
    unsigned yesno_calls;
} s_bld_cb;
static unsigned s_bld_in_ev_counts[LOOP_BLD_INPUT_EVENT_COUNT];
static int s_bld_last_input_event = -1;
static int s_bld_last_menu_id = -1;
static int s_bld_menu_selection = -1;
static int s_bld_menu_returned = -1;
static int s_bld_yesno_default = -1;
static int s_bld_yesno_answer = -1;
/* 1543:0CDE numeric editor saved text cursor [554E]:3748/[5550]:374E
 * (shared by the stock and ammo blocking numeric waits). */
static u16 s_bld_num_x, s_bld_num_y;

static void bld_input_event(LoopBldInputEvent ev)
{
    if ((unsigned)ev >= (unsigned)LOOP_BLD_INPUT_EVENT_COUNT)
        return;
    s_bld_in_ev_counts[(unsigned)ev]++;
    s_bld_last_input_event = (int)ev;
}

static void bld_input_queue_reset(void)
{
    s_bld_in_head = 0u;
    s_bld_in_tail = 0u;
    s_bld_in_count = 0u;
}

static int bld_input_pop(int *out)
{
    if (s_bld_in_count == 0u)
        return 0;
    if (out)
        *out = s_bld_in_keys[s_bld_in_head];
    s_bld_in_head = (s_bld_in_head + 1u) % LOOP_BLD_INPUT_CAP;
    s_bld_in_count--;
    return 1;
}

static void bld_bridge_input_reset(void)
{
    unsigned i;
    s_bld_pause = LOOP_BLD_PAUSE_NONE;
    bld_input_queue_reset();
    memset(&s_bld_menu, 0, sizeof s_bld_menu);
    memset(&s_bld_yesno, 0, sizeof s_bld_yesno);
    memset(&s_bld_cb, 0, sizeof s_bld_cb);
    for (i = 0; i < (unsigned)LOOP_BLD_INPUT_EVENT_COUNT; i++)
        s_bld_in_ev_counts[i] = 0u;
    s_bld_last_input_event = -1;
    s_bld_last_menu_id = -1;
    s_bld_menu_selection = -1;
    s_bld_menu_returned = -1;
    s_bld_yesno_default = -1;
    s_bld_yesno_answer = -1;
    s_bld_num_x = 0u;
    s_bld_num_y = 0u;
}

/* The original menu records are live memory shared between the BLD
 * interpreter and 1E56:0B5E: menu 0x17's row count is [56B6]:0206 and its
 * selection word is [56B6]:0208, staged here as BldState.menu17_rows and
 * menu_sel[0x17], while the render bridge keeps the static EXE table copy in
 * TextWindowTable. 1CD3:0B46-0B5C writes top=[374E], rows=D31A+1 and
 * selection=0 into the shared record right before 1E56:0B5E(0x17); top,
 * row and selection writes are all mirrored here. Make the runtime values
 * visible to the menu engine before it reads the record. */
static void bld_menu_cells_in(u16 menu_id)
{
    if (menu_id == 0x07u) {
        /* COMSTAR uses the shared menu-7 record both for its Buy/Sell/Cancel
         * submenu (1CD3:0378) and the stock picker inside cases 0x07/0x08:
         * 0B5E reads the previously confirmed row from +8 and the two uses
         * therefore share the live selection (Buy defaults DefHes row 0,
         * Sell defaults NasDiv row 1, then the last pick persists). */
        (void)text_menu_set_selection(&s_bld_table, 0x07u,
                                      s_bld_state.menu_sel[0x07u]);
    }
    if (menu_id == 0x14u) {
        (void)text_menu_set_rows(&s_bld_table, 0x14u,
                                 s_bld_state.menu14_rows);
        (void)text_menu_set_selection(&s_bld_table, 0x14u,
                                      s_bld_state.menu_sel[0x14u]);
    }
    if (menu_id == 0x17u) {
        (void)text_menu_set_top(&s_bld_table, 0x17u,
                                s_bld_state.menu17_top);
        (void)text_menu_set_rows(&s_bld_table, 0x17u,
                                 s_bld_state.menu17_rows);
        (void)text_menu_set_selection(&s_bld_table, 0x17u,
                                      s_bld_state.menu_sel[0x17u]);
    }
}

/* 0B5E stores the confirmed row at record +8; BldState.menu_sel is the
 * staged mirror of that shared word (cases 0x09/0x0B/0x0D read it). */
static void bld_menu_cells_out(u16 menu_id, u16 sel)
{
    if ((unsigned)menu_id < (unsigned)BLD_MENU_SEL_N)
        s_bld_state.menu_sel[menu_id] = sel;
}

/* The live window block (1E56:0281/0388/03F5/0D1D) owns the shared text
 * cursor [3748]/[374E] and geometry [39A0]/[39A4]/[3990]; mirror those words
 * into BldState after every event that changes them so F5 cases that read
 * text_x/text_y/draw_col/num_* see the true live values (e.g. COMSTAR case
 * 0x06's holdings rows, stock account draw column, 1543:0CDE erase band). */
static void bld_bridge_sync_window_state(void)
{
    s_bld_state.text_x = s_bld_window.cur_x;
    s_bld_state.text_y = s_bld_window.cur_y;
    s_bld_state.num_col_base = s_bld_window.left_x;
    s_bld_state.num_row_base = s_bld_window.top_y;
    s_bld_state.num_width = s_bld_window.width;
    s_bld_state.draw_col = s_bld_window.left_x;
}

/* 1631:1FDF credit refresh (left-panel C-Bills field). The original F5
 * cases call it after every credit change; redraw the persistent panel with
 * the live session credits (the persistent world copy syncs on exit). */
static void bld_refresh_credits_panel(void)
{
    u32 saved = g.credits;
    g.credits = s_bld_state.credits;
    (void)loop_world_panel_draw(&g, &s_bld_state, 0);
    g.credits = saved;
}

/* Synchronous HARNESS model of the original blocking 1E56:0B5E menu for
 * nested F5 dispatch callbacks (bld_loop_menu_cb when no top-level pause
 * answer is staged). Drives the same verified begin/step engine as the pause
 * path with keys popped from the staged input queue, and updates the same
 * audit fields/counters. Never blocks: with no (further) key it returns the
 * current selection. */
static int bld_loop_menu_sync(u8 menu_id)
{
    int key;
    s_bld_last_menu_id = (int)menu_id;
    s_bld_menu_returned = -1;
    bld_menu_cells_in(menu_id);
    if (text_menu_begin(&s_bld_table, &s_bld_window, menu_id,
                        &s_bld_menu) != 1) {
        s_bld_menu_selection = 0;
        return 0;
    }
    s_bld_menu_selection = (int)s_bld_menu.selection;
    bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_OPEN);
    while (bld_input_pop(&key)) {
        unsigned prev_keys = s_bld_menu.key_count;
        unsigned prev_moves = s_bld_menu.move_count;
        unsigned prev_conf = s_bld_menu.confirm_count;
        int r = text_menu_step(&s_bld_table, &s_bld_window, &s_bld_menu,
                               key);
        if (s_bld_menu.key_count > prev_keys)
            bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_KEY);
        if (s_bld_menu.move_count > prev_moves)
            bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_MOVE);
        if (s_bld_menu.confirm_count > prev_conf)
            bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_CONFIRM);
        if (r < 0) {
            s_bld_menu_returned = 0;
            return 0;
        }
        s_bld_menu_selection = (int)s_bld_menu.selection;
        if (r == 1) {
            s_bld_menu_returned = (int)s_bld_menu.returned;
            bld_menu_cells_out(menu_id, s_bld_menu.returned);
            return (int)s_bld_menu.returned;
        }
    }
    return (int)s_bld_menu.selection;
}

/* Synchronous HARNESS model of 0800:1A13 for nested dispatch callbacks.
 * The dispatch call sites use the verified default-Yes argument shape
 * 0800:1A13(1); keys come from the staged queue and the audit fields match
 * the pause path. Never blocks: with no (further) key it returns the
 * current/default answer. */
static int bld_loop_yesno_sync(void)
{
    int key;
    int def = 1;
    s_bld_yesno_default = def;
    s_bld_yesno_answer = -1;
    if (text_yesno_begin(&s_bld_window, def, &s_bld_yesno) != 1) {
        s_bld_yesno_answer = def;
        return def;
    }
    bld_input_event(LOOP_BLD_INPUT_EVENT_YESNO_OPEN);
    while (bld_input_pop(&key)) {
        unsigned prev_keys = s_bld_yesno.key_count;
        unsigned prev_conf = s_bld_yesno.confirm_count;
        int r = text_yesno_step(&s_bld_window, &s_bld_yesno, key);
        if (s_bld_yesno.key_count > prev_keys)
            bld_input_event(LOOP_BLD_INPUT_EVENT_YESNO_KEY);
        if (s_bld_yesno.confirm_count > prev_conf)
            bld_input_event(LOOP_BLD_INPUT_EVENT_YESNO_CONFIRM);
        if (r < 0) {
            s_bld_yesno_answer = def;
            return def;
        }
        if (r == 1) {
            s_bld_yesno_answer = (int)s_bld_yesno.returned;
            return (int)s_bld_yesno.returned;
        }
    }
    s_bld_yesno_answer = s_bld_yesno.answer;
    return s_bld_yesno.answer;
}

static int bld_loop_menu_cb(void *ctx, u8 menu_id)
{
    if (!ctx || ctx != (void *)&s_bld_cb || !s_bld_interactive)
        return 0;
    s_bld_cb.menu_calls++;
    if (s_bld_cb.menu_ready) {
        int ans = s_bld_cb.menu_answer;
        s_bld_cb.menu_ready = 0;
        return ans;
    }
    return bld_loop_menu_sync(menu_id);
}

static int bld_loop_yesno_cb(void *ctx)
{
    if (!ctx || !s_bld_interactive)
        return 1;
    if (ctx != (void *)&s_bld_cb)
        return 1;
    s_bld_cb.yesno_calls++;
    if (s_bld_cb.yesno_ready) {
        int ans = s_bld_cb.yesno_answer;
        s_bld_cb.yesno_ready = 0;
        return ans;
    }
    return bld_loop_yesno_sync();
}

static void bld_bridge_set_callbacks(void)
{
    if (s_bld_interactive) {
        s_bld_state.menu_cb = bld_loop_menu_cb;
        s_bld_state.yesno_cb = bld_loop_yesno_cb;
        s_bld_state.cb_ctx = &s_bld_cb;
    } else {
        s_bld_state.menu_cb = NULL;
        s_bld_state.yesno_cb = NULL;
        s_bld_state.cb_ctx = NULL;
    }
}

static void bld_bridge_reset(void)
{
    unsigned i;
    text_descriptors_defaults(&s_bld_table);
    memset(&s_bld_window, 0, sizeof s_bld_window);
    s_bld_last_frame_id = -1;
    s_bld_last_ui_id = -1;
    s_bld_last_ui_arg = -1;
    for (i = 0; i < (unsigned)BLD_EV_KIND_COUNT; i++)
        s_bld_ev_counts[i] = 0;
    s_bld_post_ff_count = 0;
    s_bld_post_ff_done = 0;
    s_bld_post_ff_result = 0;
    s_bld_dispatch_wait = 0;
    s_bld_dispatch_pending = 0;
    s_bld_dispatch_outer = 0;
    s_bld_dispatch_case = -1;
    s_bld_dispatch_result = 0;
    s_bld_outer_n = 0;
    s_bld_outer_runs = 0;
    s_bld_outer_done = 0;
    s_bld_event_hook = NULL;
    s_bld_event_hook_ctx = NULL;
    bld_bridge_input_reset();
}

static void bld_event_bridge(void *ctx, const BldEvent *ev)
{
    (void)ctx;
    if (!ev)
        return;
    if ((unsigned)ev->kind < (unsigned)BLD_EV_KIND_COUNT)
        s_bld_ev_counts[(unsigned)ev->kind]++;
    switch (ev->kind) {
    case BLD_EV_WINDOW:
        /* FE: 1E56:0281 descriptor select + [4FA2] save-back. */
        (void)text_window_select(&s_bld_table, &s_bld_window, ev->arg0);
        bld_bridge_sync_window_state();
        break;
    case BLD_EV_CLEAR:
        /* FD: 1E56:0388 fill current window + reset cursor. */
        text_window_clear(&s_bld_window);
        bld_bridge_sync_window_state();
        break;
    case BLD_EV_CURSOR:
        /* F0: original writes text cursor 2A0F:3748/374E. */
        s_bld_window.cur_x = ev->arg0;
        s_bld_window.cur_y = ev->arg1;
        bld_bridge_sync_window_state();
        break;
    case BLD_EV_TEXT:
    case BLD_EV_PRINT:
        /* FC inline text / F5 dispatch slice B 03F5 calls: render the exact
         * bytes via 1E56:03F5. The length-bounded variant is the faithful
         * one: str_len is the exact byte count the original passes, so a
         * control byte's 0x00 operand inside the string is consumed as an
         * operand instead of being mistaken for the terminator (the same
         * reason 0800:1A13's prompt uses 03F5_len). A NUL inside the range
         * still stops rendering, exactly like the original's terminator
         * test. PRINT with str == NULL is the documented OPEN pilot-table
         * read (nothing is invented). */
        if (ev->str && ev->str_len > 0) {
            (void)text_03f5_len(&s_bld_window, ev->str, ev->str_len);
            bld_bridge_sync_window_state();
        }
        break;
    case BLD_EV_WINDOW_FG:
        /* F5 case 0x0A writes the window attribute word [2A0F:37FE]. */
        s_bld_window.fg = (u8)ev->arg0;
        break;
    case BLD_EV_DRAW_TEXT:
        /* F5 case 0x04: direct 1F3D:00D5 draw at (arg0 col, arg1 row) with
         * fg arg2 / bg arg3. */
        if (ev->str && ev->str_len <= (size_t)LOOP_BLD_CAP) {
            (void)font_draw_00d5((u16)ev->arg0, (u16)ev->arg1,
                                (u8)ev->arg2, (u8)ev->arg3, ev->str,
                                ev->str_len);
        }
        break;
    case BLD_EV_FRAME:
        /* FA: 1E56:0004(id) 9-patch frame drawn immediately via the static
         * shape table + embedded BTBORDER cell page; ids > 4 are ignored by
         * text_frame_draw (bounds guard; original [4FA4] has 5 entries).
         * last_frame_id still records the signed operand for audit. */
        s_bld_last_frame_id = (int)(s16)ev->arg0;
        (void)text_frame_draw(&s_bld_table, &s_bld_window, ev->arg0);
        break;
    case BLD_EV_WAIT:
        /* F2 wait delay (1F3D:086A) / FB wait key (1F3D:0259): audit the
         * WAIT event kind. Interactive FB key consumption happens when the
         * resumable yield is observed in phase_bld (legacy mode ignores). */
        if (ev->op == 0xF2u)
            bld_input_event(LOOP_BLD_INPUT_EVENT_WAIT_DELAY);
        else if (ev->op == 0xFBu)
            bld_input_event(LOOP_BLD_INPUT_EVENT_WAIT_KEY);
        break;
    case BLD_EV_DISPATCH:
        /* F5 synchronous 1CD3:0004(case): executed by the interpreter via
         * BldState.dispatch_cb (loop_bld_set_dispatcher); the bridge only
         * counts the event. */
        break;
    case BLD_EV_SOUND:
        /* E4 = 0800:19BF(sound id): the cue sequencer resolves the id as a
         * 1-based cue and plays the DS:0x5008 entry (audio.c). Silent-safe:
         * with no cue table / no host sink this only builds the event list;
         * it never touches RNG, text or interpreter state. */
        (void)audio_play_cue((int)ev->arg0);
        break;
    case BLD_EV_UI:
        /* F5 dispatch slice C: the original UI/mode routine is delegated to
         * the host; record the request for audit. 1631:1FDF refreshes the
         * left-panel C-Bills field from the live credit word (world_panel). */
        s_bld_last_ui_id = (int)ev->arg0;
        s_bld_last_ui_arg = (int)ev->arg1;
        if (ev->arg0 == (u16)BLD_UI_1631_1FDF)
            bld_refresh_credits_panel();
        break;
    case BLD_EV_HALT:
        /* FF exit flag: the outer 0FDC:0008 1CD3:0004(0x0E) call runs once
         * from bld_bridge_after_status when the terminal status is seen. */
        break;
    default:
        break;
    }
    /* Host event hook last: the bridge has already handled the event (the
     * hook is an observer, never a second sink; see loop.h for the
     * synchronous/borrowed-string/reentry contract). */
    if (s_bld_event_hook)
        s_bld_event_hook(s_bld_event_hook_ctx, ev);
}

int loop_stage_bld(const u8 *decrypted_img, size_t len, int step_cap)
{
    if (!decrypted_img || len == 0 || len > sizeof s_bld_img) {
        loop_unstage_bld();
        return 0;
    }
    memcpy(s_bld_img, decrypted_img, len);
    s_bld_len = len;
    s_bld_step_cap = step_cap;
    s_bld_link = NULL;   /* fresh session: no link (pins stay default) */
    s_bld_interactive = 0; /* fresh session: interactive OFF (same as
                           * unstage); the caller re-enables after staging.
                           * A pre-stage loop_bld_set_interactive(1) does
                           * not survive into the new session. */
    bld_state_reset(&s_bld_state);
    s_bld_state.blocking_ui = (u8)(s_bld_wait_hold ? 1u : 0u);
    bld_bridge_reset();
    /* Menu 0x17's row count is live memory shared with 1E56:0B5E; a fresh
     * session starts from the static record value (BLD cases 0x0D/0x22
     * overwrite it when they run). */
    {
        TextMenuRecord rec;
        if (text_menu_read(&s_bld_table, 0x17u, &rec))
            s_bld_state.menu17_rows = rec.rows;
    }
    s_bld_state.event_sink = bld_event_bridge;
    s_bld_state.event_ctx = NULL;
    bld_bridge_set_callbacks();
    s_bld_status = BLD_ERR_NULL;   /* no page advanced yet */
    s_bld_active = 1;
    s_bld_started = 0;
    s_bld_done = 0;
    return 1;
}

void loop_unstage_bld(void)
{
    s_mission_active = 0;   /* an abandoned mission never resumes */
    s_bld_active = 0;
    s_bld_started = 0;
    s_bld_done = 0;
    s_bld_interactive = 0;
    s_bld_len = 0;
    s_bld_link = NULL;
    s_bld_status = BLD_ERR_NULL;
    bld_state_reset(&s_bld_state);
    bld_bridge_reset();
}

/* Shared loader for the F3b entry helpers: decrypt original/bld/<name> and
 * stage it as a fresh interactive session. HARNESS file access via
 * world_read_file; no dispatcher/link/hook is installed. */
static int loop_enter_bld_image(const char *name)
{
    char rel[64];
    static u8 raw[0x4000];
    static u8 img[BLD_BASE + 0x2400];
    size_t raw_len = 0, len;
    int n;
    if (!name)
        return LOOP_BLD_ENTER_BAD_NAME;
    n = snprintf(rel, sizeof rel, "original/bld/%s", name);
    if (n <= 0 || (size_t)n >= sizeof rel)
        return LOOP_BLD_ENTER_NO_FILE;
    loop_unstage_bld();   /* clear any prior session first */
    if (!world_read_file(rel, raw, sizeof raw, &raw_len))
        return LOOP_BLD_ENTER_NO_FILE;
    len = bld_load_raw(img, sizeof img, raw, raw_len);
    if (len == 0)
        return LOOP_BLD_ENTER_BAD_IMAGE;
    if (!loop_stage_bld(img, len, 100000))
        return LOOP_BLD_ENTER_STAGE_FAILED;
    /* The BLD index fn0FDC_0008 receives in [bp+6] is the resolved file
     * index; the outer cleanup conditional compares it with 0x14. */
    bld_set_entry_index(&s_bld_state, world_bld_name_index(name));
    loop_bld_set_interactive(1);
    return LOOP_BLD_ENTER_OK;
}

int loop_enter_bld_slot(const WorldMap *map, int slot)
{
    const char *name;
    if (!map)
        return LOOP_BLD_ENTER_BAD_MAP;
    name = world_bld_for_slot(map, slot);
    if (!name)
        return LOOP_BLD_ENTER_BAD_SLOT;
    return loop_enter_bld_image(name);
}

int loop_enter_bld_name(const char *name)
{
    int idx = world_bld_name_index(name);
    if (idx < 0)
        return LOOP_BLD_ENTER_BAD_NAME;
    return loop_enter_bld_image(world_bld_name(idx));
}

const char *loop_bld_enter_str(int status)
{
    switch (status) {
    case LOOP_BLD_ENTER_OK:           return "OK";
    case LOOP_BLD_ENTER_BAD_MAP:      return "bad map";
    case LOOP_BLD_ENTER_BAD_SLOT:     return "bad slot";
    case LOOP_BLD_ENTER_NO_FILE:      return "BLD file not found";
    case LOOP_BLD_ENTER_BAD_IMAGE:    return "bad BLD image";
    case LOOP_BLD_ENTER_STAGE_FAILED: return "stage failed";
    case LOOP_BLD_ENTER_BAD_NAME:     return "unknown BLD name";
    default:                         return "?";
    }
}

/* --- World session (F4 HARNESS staging; contract in loop.h) --- */

/* Verified EXE string DS:0x430 (file 0x3A5E0): "Will you enter the" + CR.
 * The following NUL then '?' (DS:0x441) suggest the caller prints this lead,
 * the MTP building name and the question mark in sequence (order inferred
 * from the string layout: OPEN, not byte-verified as call sequence). */
static const char LOOP_WORLD_PROMPT_LEAD[] = "Will you enter the\r";

static WorldMap s_world_map;
static int s_world_loaded;
static WorldUnit s_world_unit;
static WorldTrigger s_world_trig;
static int s_world_prompt;
static int s_world_prompt_slot = -1;
static int s_world_bld;            /* BLD session entered from the world */
/* M2.4 traversal fields: [0150] passability gate, [015A] arrow repeat
 * count, the transient [D55C] mirror used to break the repeat loop and the
 * last message printed through the world text window. */
static u16 s_world_gate = WORLD_GATE_DEFAULT;
static u16 s_world_repeat = 1;
static int s_world_deep_latch;
static const char *s_world_message;
static TextWindowTable s_world_table;
static TextWindow s_world_window;
static TextYesNoState s_world_yesno;

/* Slice 1A new-game state (contract in loop.h). The runtime tables belong
 * to the world session; the persistent game BldState is separate from the
 * staged BLD session state (s_bld_state). */
static LoopWorldRuntime s_world_runtime;
static BldState s_game_bld;
static int s_game_bld_valid;
/* The original party record positions (400C/403E) equal the cursor words
 * A44B/A44D after 0800:051B, while the icon is drawn two sub-tiles up. The
 * F4 HARNESS `loop_world_set_unit` API treats WorldUnit as the icon position
 * and derives cursor = unit + 2 (the one walk-tracked display offset). An
 * exact new-game session sets this flag so the cursor follows the trigger
 * position (unit == cursor) instead. */
static int s_world_cursor_exact;

/* 0FDC:008E..00AC: per-BLD interior scene clip index (DS:0x141A, EXE file
 * 0x3B5CA, 26 bytes in world_bld_name order).  A nonzero byte calls
 * 0800:48B7(byte, 1) before the BLD script: O17 (Citadel), O18 (Repair/
 * Garage), O19 (Party), O20 (Arena), O21 (Weapon/Armor/Weapon2). */
static const u8 s_bld_scene_anm[WORLD_BLD_COUNT] = {
    0, 17, 0, 21, 21, 18, 0, 0, 18, 0, 20, 19, 0,
    0, 0, 21, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};
static unsigned s_world_scene_plays;
static int s_world_scene_last = -1;

/* Slice 1B Training Center written quiz (contract in loop.h). The quiz runs
 * between the world Yes prompt and BLD staging; while active it owns keys. */
static TrainingQuiz s_quiz;
static int s_quiz_active;
static int s_quiz_slot = -1;
static int s_quiz_cracked;
/* [56E8]:3938 / [56EA]:458C staged UI words tested by the quiz gate. The
 * real writers are unported; 0 is the normal in-game value (both are
 * demo/replay flags in 1E56 paths). */
static int s_quiz_ui_3938;
static int s_quiz_ui_458c;

/* 0800 body suspension for the per-iteration timer/encounter block: while a
 * BLD session, the training quiz, the world Yes/No prompt or an F5 mission
 * owns the flow, the original is inside a synchronous callee and does not
 * spin fn0800_0000, so no encounter draw happens. (The world render gate
 * w014A and the D33D/D346 marker block are NOT encounter gates: the roll
 * always runs in the 0800 body and is gated only by RNG&D330, D310, D346.) */
static int loop_encounter_suspended(void)
{
    if (s_bld_active)
        return 1;
    if (s_quiz_active)
        return 1;
    if (s_world_prompt)
        return 1;
    if (loop_menu_active())
        return 1;
    if (loop_mission_active())
        return 1;
    return 0;
}

/* --- Persistent new-game state <-> staged BLD session ---
 * The original interpreter runs directly on the global game memory, so the
 * new-game BldState and the BLD session state are one. This recreation keeps
 * the persistent game state (s_game_bld) separate from the staged session
 * (s_bld_state), so a new-game entry copies the shared game fields in and the
 * terminal return copies them back. Session-runtime fields (callbacks, link,
 * ip/yield, text/trace buffers) and per-entry fields (entry index, outer
 * cleanup) stay session-owned; w014a/w4fbc/adapter are mirrored by phase_bld
 * from GameState. */
static void new_game_carry_fields(BldState *d, const BldState *s)
{
#define CP(f)  (d->f = s->f)
#define CPM(f) (memcpy(&d->f, &s->f, sizeof d->f))
    CPM(state); CPM(visibility); CPM(units); CP(credits); CP(cursor_x); CP(cursor_y);
    CP(stream_01f6); CP(stream_01f8); CP(render_3ff4);
    CP(margin_l); CP(margin_r); CP(training_complete); CP(milestone);
    CPM(heat); CPM(room); CP(w014c); CP(w0150); CP(arena_render_10);
    CPM(pos_4036); CPM(pos_406a); CPM(arena_grid);
    CPM(pos_393c); CPM(pos_4004); CPM(pos_407a); CPM(pos_4014);
    CPM(pos_4046); CPM(stream_0216); CPM(pos_40a2); CPM(pos_3928);
    CPM(pos_3974); CP(pos_4074); CP(pos_3999); CP(pos_3998);
    CP(unit_id_counter); CPM(d457); CPM(d497); CPM(d4d7); CPM(d517);
    CP(d557); CPM(d55e); CPM(d118); CPM(story_saved_3248);
    CPM(pos_rec); CPM(map4602); CPM(npc_name); CPM(bldg_name);
    CPM(pos_save_x); CPM(pos_save_y); CPM(pos_397c); CPM(pos_40aa);
    CPM(pos_cell_lookup); CPM(pos_x_table); CPM(pos_y_table);
    CP(pos_src_x); CP(pos_src_y); CP(pos_src_w4); CP(pos_src_w6);
    CPM(cache_45de); CPM(d138); CPM(pos_396c); CPM(pos_3978);
    CPM(pos_409a); CPM(pos_40a6); CP(ui_53d0_64); CP(ui_53d0_fc);
    CP(ui_53b0_398e); CP(ui_53ec_374a); CP(invasion_3772);
    CPM(menu_sel); CP(menu17_top);
    CP(menu17_rows); CP(menu14_rows); CP(text_x); CP(text_y);
    CP(draw_col); CP(stock_count);
#undef CP
#undef CPM
}

/* The main-loop timer decrements the shared D320 byte; mirror it into the
 * persistent new-game state while no BLD session owns the state. A staged
 * session keeps its own copy until new_game_session_out (the alias across
 * an active session is OPEN). */
static void d320_alias_from_timer(void)
{
    if (s_game_bld_valid && !s_bld_active)
        s_game_bld.state[0x14] = (u8)g.timer_d;
}

static void new_game_session_in(void)
{
    if (!s_game_bld_valid || !s_bld_active)
        return;
    /* The live world cursor and credits are the same memory in the original
     * (A44B/A44D, D370); refresh the persistent copy from the running world
     * before carrying it into the session. */
    s_game_bld.cursor_x = g.cursor_x;
    s_game_bld.cursor_y = g.cursor_y;
    s_game_bld.credits = g.credits;
    s_game_bld.state[0x14] = (u8)g.timer_d;   /* D320 alias */
    /* Shared game-state bytes mirrored in GameState: the original has one
     * memory image, so the session must see the live values and the live
     * mirrors must see the session's writes. D310 = D30C[4] (invasion /
     * encounter gate), D330 = [0x24] encounter mask, D335 = [0x29]
     * cooldown, D346 = [0x3A] star-map flag. */
    s_game_bld.state[0x04] = (u8)g.econ_gate;    /* D310 */
    s_game_bld.state[0x24] = g.rng_mask;         /* D330 */
    s_game_bld.state[0x29] = g.cooldown_a;       /* D335 */
    s_game_bld.state[0x3A] = (u8)g.starmap_flag; /* D346 */
    new_game_carry_fields(&s_bld_state, &s_game_bld);
}

static void new_game_session_out(void)
{
    if (!s_game_bld_valid || !s_bld_active)
        return;
    new_game_carry_fields(&s_game_bld, &s_bld_state);
    g.credits = s_game_bld.credits;           /* shared D370 */
    g.cursor_x = s_game_bld.cursor_x;         /* shared A44B/A44D */
    g.cursor_y = s_game_bld.cursor_y;
    g.timer_d = s_game_bld.state[0x14];       /* shared D320 */
    g.econ_gate = s_game_bld.state[0x04];     /* D310 */
    g.rng_mask = s_game_bld.state[0x24];      /* D330 */
    g.cooldown_a = s_game_bld.state[0x29];    /* D335 */
    g.starmap_flag = s_game_bld.state[0x3A];  /* D346 */
}

/* "MAP1"/"MAP1.MTP" -> "original/mtp/MAP1.MTP"; anything with a '/' is used
 * as given (HARNESS file access, world_read_file rules). */
static int world_rel_path(const char *name, char *rel, size_t cap)
{
    char base[64];
    size_t n = 0;
    int len;
    if (!name || !name[0] || !rel || cap == 0)
        return 0;
    if (strchr(name, '/')) {
        if (strlen(name) >= cap)
            return 0;
        strcpy(rel, name);
        return 1;
    }
    while (name[n]) {
        char c = name[n];
        if (n >= sizeof base - 5)
            return 0;
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        base[n] = c;
        n++;
    }
    base[n] = '\0';
    if (n > 4 && strcmp(base + n - 4, ".MTP") == 0) {
        n -= 4;
        base[n] = '\0';
    }
    len = snprintf(rel, cap, "original/mtp/%s.MTP", base);
    return len > 0 && (size_t)len < cap;
}

void loop_world_unload(void)
{
    loop_menu_reset();   /* drop any open action/load/save menu */
    s_quiz_active = 0;   /* a pending quiz belongs to the world session */
    s_quiz_slot = -1;
    if (s_world_bld) {
        /* Only a session entered from the world is torn down here; a
         * directly staged BLD session is left alone (loop.h). */
        loop_unstage_bld();
        s_world_bld = 0;
    }
    world_map_free(&s_world_map);
    s_world_loaded = 0;
    memset(&s_world_unit, 0, sizeof s_world_unit);
    world_trigger_reset(&s_world_trig);
    s_world_prompt = 0;
    s_world_prompt_slot = -1;
    memset(&s_world_yesno, 0, sizeof s_world_yesno);
    memset(&s_world_window, 0, sizeof s_world_window);
    s_world_cursor_exact = 0;
    s_world_gate = WORLD_GATE_DEFAULT;
    s_world_repeat = 1;
    s_world_deep_latch = 0;
    s_world_message = NULL;
    s_game_bld_valid = 0;
    memset(&s_world_runtime, 0, sizeof s_world_runtime);
    world_overlay_state_reset(&s_world_overlay);
    world_anim_reset(&s_world_anim);
    s_world_anim_src_ok = 0;
    world_render_reset();
    /* A new world session starts with a fresh window-4 interior (the panel
     * state is repainted by 0800:4CAC and cleared by 0800:4DC7). */
    loop_world_panel_reset();
}

void loop_visibility_reveal(void)
{
    BldState *bs;
    if (!s_world_loaded || !s_game_bld_valid)
        return;
    if (loop_menu_active() || loop_bld_active() || loop_mission_active() ||
        s_world_prompt || s_quiz_active)
        return;
    bs = &s_game_bld;
    if (bs->state[0x31] != 0u && bs->state[0x3A] == 0u) {
        u32 base = (u32)(((g.cursor_y & 0xF000u) >> 5)) +
                   (u32)(g.cursor_x >> 8);
        int i;
        for (i = 0; i < 0x80; i += 0x10) {
            u32 k = base + (u32)i;
            if (k < BLD_VISIBILITY_BYTES)
                bs->visibility[k] = 0xFFu;
        }
    } else {
        static const u8 reveal_mask[8] = {
            0xE0u,0xE0u,0x70u,0x38u,0x1Cu,0x0Eu,0x07u,0x07u
        };
        u8 mask = reveal_mask[(g.cursor_x & 0x70u) >> 4];
        u32 base = (u32)(((g.cursor_y & 0xF000u) >> 5)) +
                   (u32)(g.cursor_y & 0x70u) + (u32)(g.cursor_x >> 8);
        if (base < BLD_VISIBILITY_BYTES)
            bs->visibility[base] |= mask;
        if (g.cursor_y != 0u && base >= 0x10u &&
            base - 0x10u < BLD_VISIBILITY_BYTES)
            bs->visibility[base - 0x10u] |= mask;
        if (g.cursor_y < 0xF07Fu && base + 0x10u < BLD_VISIBILITY_BYTES)
            bs->visibility[base + 0x10u] |= mask;
    }
}

int loop_world_load(const char *name_or_path)
{
    char rel[128];
    WorldMap m;
    loop_world_unload();   /* a failed load leaves no stale session */
    if (!world_rel_path(name_or_path, rel, sizeof rel))
        return 0;
    if (!world_map_load(rel, &m))
        return 0;
    s_world_map = m;
    s_world_loaded = 1;
    /* HARNESS defaults for a fresh session: unit0 at the origin with the
     * 0x406A gate armed (the party leader is active in the original). The
     * real save/new-game unit staging is OPEN (save loading is unported). */
    s_world_unit.x = 0;
    s_world_unit.y = 0;
    s_world_unit.active = 1;
    g.cursor_x = s_world_unit.x;
    g.cursor_y = (u16)(s_world_unit.y + 2u);   /* cursor = unit - (0,-2) */
    world_trigger_reset(&s_world_trig);
    s_world_prompt = 0;
    s_world_prompt_slot = -1;
    text_descriptors_defaults(&s_world_table);
    memset(&s_world_window, 0, sizeof s_world_window);
    (void)text_window_select(&s_world_table, &s_world_window, 0);
    text_window_clear(&s_world_window);
    s_world_cursor_exact = 0;
    return 1;
}

const WorldMap *loop_world_map(void)
{
    return s_world_loaded ? &s_world_map : NULL;
}

void loop_world_set_unit(const WorldUnit *unit)
{
    if (!unit)
        return;
    s_world_unit = *unit;
    s_world_cursor_exact = 0;
    /* Invert the one verified formation offset: unit0 = cursor+(0,-2). */
    g.cursor_x = s_world_unit.x;
    g.cursor_y = (u16)(s_world_unit.y + 2u);
}

WorldUnit loop_world_unit(void)
{
    return s_world_unit;
}

const WorldTrigger *loop_world_trigger(void)
{
    return &s_world_trig;
}

void loop_world_reset_trigger(void)
{
    world_trigger_reset(&s_world_trig);
}

int loop_world_prompt_pending(void)
{
    return s_world_prompt;
}

int loop_world_prompt_slot(void)
{
    return s_world_prompt_slot;
}

int loop_world_bld_active(void)
{
    return s_world_bld;
}

/* Headless numeric-editor default (1543:0CDE): no keys staged, returns 0
 * like the NULL-callback path in bld.c. Keeps a world-entered session
 * self-contained and never blocking. */
static u32 bld_number_headless(void *ctx)
{
    (void)ctx;
    return 0u;
}

/* Configure a world-entered BLD session like the live loop (F4 HARNESS):
 * interactive input bridge, shared game RNG, the slice-A dispatcher and an
 * explicit headless numeric default. The event bridge is already installed by
 * loop_stage_bld; no host event hook is installed. */
static void world_configure_bld(void)
{
    s_world_bld = 1;
    loop_bld_set_interactive(1);
    (void)loop_bld_link_game_rng(1);
    (void)loop_bld_set_dispatcher(bld_dispatch_state, NULL);
    (void)loop_bld_set_number_cb(bld_number_headless, NULL);
    /* 0FDC:0629 mission host for F5 case 0x01 (M4.1).  Off by default so
     * HARNESS BLD replays keep their pinned text/trace; loop_run and the
     * mission tests enable it explicitly. */
    if (s_mission_enabled && s_bld_link) {
        s_bld_link->mission = loop_mission_begin;
        s_bld_link->mission_ctx = NULL;
    }
}

/* 0800:48B7 entry scene animation for a BLD entered from the world
 * (0FDC:008E..00AC).  Builds "O<scene>.ANM", consumes exactly one raw
 * 207F:0BC0 draw, applies the verified 0800:4900..494D gate with the
 * DS:0xAC4[D35B] outtake mask, decodes/plays the shown frames and leaves
 * the last frame on screen at window 4 (8,8) + in the persistent panel
 * slot.  The blocking 50-retrace pre-delay / per-frame waits are collapsed
 * to the final displayed frame (timing HARNESS; pixels and RNG exact). */
static int world_entry_scene(int bld_index)
{
    static u8 filebuf[0x4000];
    static u8 last[ANM_FRAME_BYTES];
    AnmFile f;
    AnmStream st;
    WorldPanel *p;
    u16 draw, mask, outtake;
    int scene, frames, k, got = 0;
    if (bld_index < 0 || bld_index >= WORLD_BLD_COUNT)
        return 0;
    scene = (int)s_bld_scene_anm[bld_index];
    if (scene == 0)
        return 0;
    /* 0800:4900: entry always draws once before the gate. */
    draw = rng_draw_from(&g);
    outtake = (u16)(s_game_bld_valid ? s_game_bld.state[0x4F]
                                     : s_bld_state.state[0x4F]);
    mask = loop_settings_outtake_mask((int)outtake);
    if (!anm_play_gate(scene, 1, draw, mask))
        return 0;
    if (!anm_load_index(&f, scene, filebuf, sizeof filebuf))
        return 0;
    frames = anm_play_frames(&f);
    anm_stream_init(&st, &f);
    for (k = 0; k < frames; k++) {
        if (!anm_stream_next(&st, NULL))
            break;
        memcpy(last, st.frame, sizeof last);
        got++;
    }
    if (got == 0)
        return 0;
    p = loop_world_panel_mut();
    world_panel_set_o15_frame(p, last);
    (void)anm_draw_frame(g_fb, SCREEN_W, SCREEN_H, last,
                         ANM_DRAW_X, ANM_DRAW_Y);
    s_world_scene_plays++;
    s_world_scene_last = scene;
    return 1;
}

/* Render the verified prompt strings into window 7 (1CD3:17C6: select 7,
 * clear, 9-patch frame 0) and start the 0800:1A13(1) default-Yes session. */
static void world_prompt_begin(int slot)
{
    const char *name = world_building_name(&s_world_map, slot);
    size_t n = name ? strlen(name) : 0;
    if (text_window_select(&s_world_table, &s_world_window, 7u)) {
        text_window_clear(&s_world_window);
        (void)text_frame_draw(&s_world_table, &s_world_window, 0u);
    }
    (void)text_03f5_len(&s_world_window,
                       (const u8 *)LOOP_WORLD_PROMPT_LEAD,
                       sizeof LOOP_WORLD_PROMPT_LEAD - 1u);
    if (n)
        (void)text_03f5_len(&s_world_window, (const u8 *)name, n);
    (void)text_03f5_len(&s_world_window, (const u8 *)"?", 1u);
    (void)text_yesno_begin(&s_world_window, 1, &s_world_yesno);
}

/* 0FDC:0041..0085 gate for the written quiz: BLD index 0 (TRAINING),
 * D320 (D30C[0x14]) == 0 and (3938|458C) == 0. Only a running new game
 * models the shared persistent state; the F4/--world HARNESS session keeps
 * its direct staging. */
static int training_quiz_gate(int slot)
{
    if (!s_game_bld_valid || s_quiz_active || !s_world_loaded)
        return 0;
    if (world_bld_index_for_slot(&s_world_map, slot) != 0)
        return 0;
    if (s_game_bld.state[0x14] != 0u)
        return 0;
    if ((s_quiz_ui_3938 | s_quiz_ui_458c) != 0)
        return 0;
    return 1;
}

int loop_world_prompt_answer(int yes)
{
    int slot;
    if (!s_world_prompt)
        return LOOP_WORLD_ANSWER_NONE;
    slot = s_world_prompt_slot;
    s_world_prompt = 0;
    s_world_prompt_slot = -1;
    /* No full-screen clear here: 1CD3:17C6 keeps the prompt in window 7
     * (right side); the world map repaint or the BLD script's window 6
     * clear overwrites that window, while the left panel and map survive. */
    if (yes) {
        /* fn0FDC_0008 runs the quiz before loading TRAINING.BLD; a nonzero
         * result aborts the entry ([bp-8]=0 -> jmp 01BC). */
        if (training_quiz_gate(slot)) {
            if (!training_quiz_begin(&s_quiz, &g, &s_game_bld,
                                     s_quiz_cracked))
                return LOOP_WORLD_ANSWER_YES_FAILED;
            s_quiz_slot = slot;
            s_quiz_active = 1;
            return LOOP_WORLD_ANSWER_QUIZ;
        }
        if (loop_world_enter_slot(slot) != LOOP_BLD_ENTER_OK) {
            /* Nothing was entered: re-arm so the player can retry. */
            world_trigger_reset(&s_world_trig);
            return LOOP_WORLD_ANSWER_YES_FAILED;
        }
        /* The latch stays SET after entry (verified): the game clears it
         * before a new attempt, not here. */
        return LOOP_WORLD_ANSWER_YES;
    }
    /* No: HARNESS re-arm. The exact original clear site is OPEN; the
     * observed trigger-spot re-fire quirk is consistent with clearing on
     * prompt/exit (loop.h). */
    world_trigger_reset(&s_world_trig);
    return LOOP_WORLD_ANSWER_NO;
}

LoopWorldStep loop_world_step(int dx, int dy)
{
    WorldUnit t;
    int slot, tx, ty;
    if (!s_world_loaded)
        return LOOP_WORLD_STEP_NO_MAP;
    /* Exact new-game session: the cursor is the master (0800:218F/1C12).
     * The HARNESS staged-unit session keeps the legacy path below. */
    if (s_world_cursor_exact)
        return world_traverse_exact(dx, dy);
    if (s_world_prompt || s_world_bld || s_world_trig.latch_d55c != 0)
        return LOOP_WORLD_STEP_LATCHED;
    t = s_world_unit;
    t.x = (u16)(t.x + (u16)(s16)dx);
    t.y = (u16)(t.y + (u16)(s16)dy);
    /* Bounds only: tile passability ([0x7AD]/t0150), the 8x8-block deep
     * water check and the original scroll/wrap behavior are OPEN. */
    tx = (t.x & 0x7Fu) >> 1;
    ty = (t.y & 0x7Fu) >> 1;
    if (tx >= (int)s_world_map.width || ty >= (int)s_world_map.height)
        return LOOP_WORLD_STEP_BLOCKED;
    slot = world_trigger_unit(&s_world_trig, &s_world_map, &t);
    if (slot >= 0) {
        s_world_prompt_slot = slot;
        world_prompt_begin(slot);
        s_world_prompt = 1;
        return LOOP_WORLD_STEP_PROMPT;
    }
    s_world_unit = t;
    g.cursor_x = s_world_unit.x;
    g.cursor_y = (u16)(s_world_unit.y +
                      (s_world_cursor_exact ? 0u : 2u));
    return LOOP_WORLD_STEP_MOVED;
}

int loop_world_enter_slot(int slot)
{
    /* Slots 0x12 and >=0x16 resolve directly and do not need a loaded map
     * (world_bld_for_slot handles a NULL map for them). */
    const char *name = world_bld_for_slot(
        s_world_loaded ? &s_world_map : NULL, slot);
    if (!name)
        return LOOP_BLD_ENTER_BAD_SLOT;
    return loop_world_enter_name(name);
}

int loop_world_enter_name(const char *name)
{
    int idx = world_bld_name_index(name);
    int st;
    if (idx < 0)
        return LOOP_BLD_ENTER_BAD_NAME;
    st = loop_enter_bld_image(world_bld_name(idx));
    if (st != LOOP_BLD_ENTER_OK)
        return st;
    (void)world_entry_scene(idx);
    world_configure_bld();
    /* A running new game: the staged session sees the persistent game
     * state (the original shares one memory image). */
    new_game_session_in();
    return LOOP_BLD_ENTER_OK;
}

/* --- M2.2 world paint (HARNESS wiring of the verified render chain) -----
 * Original per-frame world path (docs/engine/viewport.md): 207F:1314 ->
 * 207F:18EF -> 1F3D:06C3 -> 207F:245C/24D7 -> planar->chunky.  The 1DE9
 * render segment is owned here as one 64K MapWindow; the A400 atlas is
 * BTTLTECH.ICN through render_icn_load/0260 (cached per world session). */
static u8 s_world_seg[MAP_WINDOW_SEG_BYTES];
static u8 s_world_a400[4][RENDER_PLANE_BYTES];
static int s_world_render_inited;
static int s_world_render_ok;
static int s_world_paint_w = -1;
static u32 s_world_paint_frames;
static void world_refresh_block_window(u16 w);
static void world_process_refresh_queue(BldState *bs);
static void world_sync_exact_from_paint(void);

static void world_render_reset(void)
{
    s_world_render_inited = 0;
    s_world_render_ok = 0;
    s_world_paint_w = -1;
    memset(&s_world_seg[MAP_WINDOW_CODES_OFF], 0, 9u);
    loop_world_exact_reset();
}

/* Original 1DE9 EXE image base in UNBTECH.exe (runtime_phys = file - 0x1C30). */
#define WORLD_SEG_EXE_BASE 0x1FAC0u

static void world_stage_render_segment(void)
{
    static u8 exe_buf[0x40000];
    size_t exe_len = 0;
    size_t i;
    memset(s_world_seg, 0, sizeof s_world_seg);
    if (world_read_file("original/exe/UNBTECH.exe", exe_buf, sizeof exe_buf,
                        &exe_len) &&
        exe_len >= (size_t)WORLD_SEG_EXE_BASE + MAP_WINDOW_SEG_BYTES)
        memcpy(s_world_seg, exe_buf + WORLD_SEG_EXE_BASE,
               MAP_WINDOW_SEG_BYTES);
    /* Raw MTP tile bytes -> 0x101D (0800:2EF0's 207F:3580 file read of
     * 0x1000 bytes; the buffer beyond the map's tile data keeps the static
     * image, like the original's stale tail). */
    if (s_world_map.raw_tiles != NULL) {
        size_t n = s_world_map.tile_count;
        if (n > 0x1000u)
            n = 0x1000u;
        for (i = 0; i < n; i++)
            s_world_seg[0x101D + i] = s_world_map.raw_tiles[i];
    }
    /* 0800:50C8 dither table (from the new-game runtime; zero when no new
     * game ran, e.g. the --world/--render-world HARNESS path). */
    if (s_world_runtime.rng_draws != 0)
        map_window_stage_dither(s_world_seg, sizeof s_world_seg,
                                s_world_runtime.dither);
    /* Exact 0800:4DC7/2DA8/32B3 order (M4.4b1): 104E(cursor block window)
     * FIRST, then the 2DA8(4,1) block ramp into the centre cell, then
     * 1DA8/1886.  The old staging ran the ramp before 104E, which
     * regenerated cell 4 from B0B and wiped the ramp (corrupting the
     * freshly composed map). */
    {
        u16 w = (u16)((g.cursor_x | g.cursor_y) >> 8);
        map_window_104e(s_world_seg, sizeof s_world_seg, w);
        s_world_paint_w = (int)w;
    }
    /* 0800:2DA8 block ramp into DS:0x170[arg6]; world arg6=4 -> 0x664 +
     * (header[2]<<3)+header[1].  rows/cols = height/8, width/8. */
    if (s_world_map.width != 0 && s_world_map.height != 0) {
        int off = ((int)s_world_map.header[2] << 3) +
                  (int)s_world_map.header[1];
        (void)map_window_block_ramp(s_world_seg, sizeof s_world_seg,
                                   (u16)(MAP_WINDOW_GRID2_OFF + off),
                                   (unsigned)(s_world_map.height / 8u),
                                   (unsigned)(s_world_map.width / 8u));
    }
    map_window_1886(s_world_seg, sizeof s_world_seg);
}

int loop_world_render_init(void)
{
    static u8 icn[0x20000];
    static u8 mech[65536];
    size_t icn_len = 0, mech_len = 0;
    u16 w;
    s_world_render_inited = 1;
    s_world_render_ok = 0;
    s_world_paint_w = -1;
    s_world_paint_frames = 0;
    if (!s_world_loaded)
        return 0;
    world_stage_render_segment();
    memset(s_world_a400, 0, sizeof s_world_a400);
    if (world_read_file("original/icn/BTTLTECH.ICN", icn, sizeof icn,
                        &icn_len))
        (void)render_a400_from_icn(icn, icn_len, s_world_a400);
    /* MECHSHAP.CMP -> [56FC]:39FA 376-sprite descriptor table (1F3D:070A).
     * Absent data leaves any previously loaded table untouched; overlays
     * then draw nothing (loud data-test skip). */
    if (world_read_file("original/cmp/MECHSHAP.CMP", mech, sizeof mech,
                        &mech_len))
        (void)mechshap_load(mech, mech_len);
    /* 0800:320B boot chain: ANIMATE.ICN -> 1F3D:049D nibble image ->
     * 207F:0572 permutation -> 0x2892:D582 (207F:0A76). The live A400 page
     * is reproduced exactly by phase 0 of this source (see world_anim.h). */
    s_world_anim_src_ok = 0;
    if (world_read_file("original/icn/ANIMATE.ICN", icn, sizeof icn,
                        &icn_len)) {
        static u8 nib[ASSET_FULL];
        if (render_icn_load(icn, icn_len, nib))
            s_world_anim_src_ok = world_anim_source_from_animate(
                nib, ASSET_FULL, s_world_anim_src);
    }
    world_overlay_state_reset(&s_world_overlay);
    w = (u16)((g.cursor_x | g.cursor_y) >> 8);
    /* world_stage_render_segment already ran 104E(w) before the 2DA8 ramp
     * (exact 4DC7 order); do NOT re-run 104E here or it wipes cell 4. */
    s_world_paint_w = (int)w;
    s_world_render_ok = 1;
    return 1;
}

/* --- M4.4b1 exact 0800:2DA8 / 32B3 / 3D40 map-cell model ---------------
 * Parallel 1DE9 page (0x3000 covers cells 0x564.., shadow 0x324.., codes
 * 0x7A4.., prop window 0x7AD.., dither 0x9FB.., B0B tile types 0xB0B..,
 * raw MTP tile buffer 0x101D..0x201D and the 13D9 templates used by 1314).
 * The pinned paint/deep-water page s_world_seg is left in its historical
 * staging order; this page follows the decoded 0800:4DC7/32B3/3D40 order:
 * 104E(cursor) -> 2DA8 3x3 cell-table block (MAP<n>.MTP file read, DS:170
 * cell ramp) -> 1DA8/1886 shadow -> 1314 codes/prop.  Its 0x7A4..0x7AC
 * codes are what loop_world_block_codes returns (Allocate 4D57 gate). */
static u8 s_world_exact_seg[0x3000];
static u8 s_loop_mtp_raw[0x2000];
static u8 s_loop_icn_buf[0x20000];
static int s_world_exact_ready;

static void world_exact_static_base(void)
{
    static u8 exe_buf[0x40000];
    size_t exe_len = 0;
    memset(s_world_exact_seg, 0, sizeof s_world_exact_seg);
    if (world_read_file("original/exe/UNBTECH.exe", exe_buf, sizeof exe_buf,
                        &exe_len) &&
        exe_len >= (size_t)WORLD_SEG_EXE_BASE + 0x3000u)
        memcpy(s_world_exact_seg, exe_buf + WORLD_SEG_EXE_BASE, 0x3000u);
}

void loop_world_exact_reset(void)
{
    memset(s_world_exact_seg, 0, sizeof s_world_exact_seg);
    s_world_exact_ready = 0;
}

int loop_world_exact_prepare(void)
{
    size_t i, n;
    if (s_world_exact_ready)
        return 1;
    world_exact_static_base();
    if (s_world_runtime.rng_draws != 0)
        map_window_stage_dither(s_world_exact_seg, sizeof s_world_exact_seg,
                                s_world_runtime.dither);
    if (s_world_map.raw_tiles != NULL) {
        n = s_world_map.tile_count;
        if (n > 0x1000u)
            n = 0x1000u;
        for (i = 0; i < n; i++)
            s_world_exact_seg[0x101D + i] = s_world_map.raw_tiles[i];
    }
    s_world_exact_ready = 1;
    return 1;
}

u8 *loop_world_exact_segment_mut(void)
{
    return s_world_exact_ready ? s_world_exact_seg : NULL;
}

static void world_exact_build_new_game(const WorldMap *m,
                                       const LoopWorldRuntime *rt,
                                       u16 cursor_x, u16 cursor_y)
{
    size_t i, n;
    u16 w;
    world_exact_static_base();
    if (rt != NULL)
        map_window_stage_dither(s_world_exact_seg, sizeof s_world_exact_seg,
                                rt->dither);
    if (m != NULL && m->raw_tiles != NULL) {
        n = m->tile_count;
        if (n > 0x1000u)
            n = 0x1000u;
        for (i = 0; i < n; i++)
            s_world_exact_seg[0x101D + i] = m->raw_tiles[i];
    }
    w = (u16)((cursor_x | cursor_y) >> 8);
    map_window_104e(s_world_exact_seg, sizeof s_world_exact_seg, w);
    if (m != NULL && m->width != 0 && m->height != 0) {
        int off = ((int)m->header[2] << 3) + (int)m->header[1];
        (void)map_window_block_ramp(s_world_exact_seg,
                                    sizeof s_world_exact_seg,
                                    (u16)(0x564+0x40*4+off),
                                    (unsigned)(m->height / 8u),
                                    (unsigned)(m->width / 8u));
    }
    map_window_1886(s_world_exact_seg, sizeof s_world_exact_seg);
    map_window_rebuild_1314(s_world_exact_seg, sizeof s_world_exact_seg,
                            cursor_x, cursor_y);
    s_world_exact_ready = 1;
}

static int loop_2da8_read_mtp(void *ctx, const char *file_name,
                              int map_number, const u8 **raw,
                              size_t *raw_len)
{
    char rel[128];
    size_t n = 0;
    (void)ctx;
    (void)map_number;
    snprintf(rel, sizeof rel, "original/mtp/%s", file_name);
    if (!world_read_file(rel, s_loop_mtp_raw, sizeof s_loop_mtp_raw, &n))
        return 0;
    *raw = s_loop_mtp_raw;
    *raw_len = n;
    return 1;
}

static int loop_2da8_icn_load(void *ctx, int destruct)
{
    const char *name = destruct ? "original/icn/DESTRUCT.ICN"
                                : "original/icn/BTTLTECH.ICN";
    size_t n = 0;
    (void)ctx;
    if (!world_read_file(name, s_loop_icn_buf, sizeof s_loop_icn_buf, &n))
        return 0;
    memset(s_world_a400, 0, sizeof s_world_a400);
    return render_a400_from_icn(s_loop_icn_buf, n, s_world_a400) ? 1 : 0;
}

static void loop_2da8_grid_ramp(void *ctx, int cell_index, int col_origin,
                                int row_origin, int rows, int cols,
                                const u8 *raw_tiles, size_t raw_len)
{
    size_t n;
    u16 dst;
    (void)ctx;
    (void)loop_world_exact_prepare();
    if (raw_tiles != NULL && raw_len > 0u) {
        n = raw_len;
        if (n > 0x1000u)
            n = 0x1000u;
        /* Original has ONE 1DE9 segment: 2DA8 writes raw tiles into both
         * the exact model page and the active paint page. */
        memcpy(s_world_exact_seg + 0x101D, raw_tiles, n);
        memcpy(s_world_seg + 0x101D, raw_tiles, n);
    }
    /* 2DA8 also refreshes the runtime MTP tables (246C:A461/A561,
     * 3092:4564/4596/4602/3768, alt X/Y) from the map file it just read;
     * the C WorldMap is the active runtime-table view used by triggers
     * and building names, so keep it in sync too. */
    if (raw_tiles == s_loop_mtp_raw + WORLD_MTP_HEADER &&
        raw_len <= sizeof s_loop_mtp_raw - WORLD_MTP_HEADER)
        (void)world_map_apply_raw(&s_world_map, s_loop_mtp_raw,
                                  raw_len + WORLD_MTP_HEADER);
    if (cell_index < 0 || cell_index >= 9)
        return;
    dst = (u16)(0x564 + 0x40 * cell_index +
                (u16)((row_origin << 3) + col_origin));
    (void)map_window_block_ramp(s_world_exact_seg,
                                sizeof s_world_exact_seg, dst,
                                (unsigned)rows, (unsigned)cols);
    (void)map_window_block_ramp(s_world_seg, sizeof s_world_seg, dst,
                                (unsigned)rows, (unsigned)cols);
}

static const Bld2da8Host s_loop_2da8_host = {
    loop_2da8_read_mtp,
    loop_2da8_icn_load,
    loop_2da8_grid_ramp,
    NULL
};

void loop_world_invoke_2da8(BldState *bs, u8 v, u8 cell)
{
    if (!bs)
        return;
    (void)loop_world_exact_prepare();
    bld_invoke_0800_2da8_host(bs, v, cell, &s_loop_2da8_host, NULL);
}

/* 0800:051B overlay hook on the AC00 composition: 2A93 markers (inside
 * 051B when [D346]==0), party/story/fade sprite layers, [398E] pass and the
 * formation recompute.  bs is the session BldState (mutable: marker
 * animation toggles D457; formation rewrites 4004/4036/406A). */
static void loop_world_overlay_cb(u8 ac00[4][RENDER_PLANE_BYTES], void *user)
{
    BldState *bs = (BldState *)user;
    if (!bs)
        return;
    (void)world_overlay_units(ac00, bs, &g, &s_world_overlay, s_world_seg,
                              sizeof s_world_seg);
}

static int world_paint_common(BldState *overlay_bs)
{
    int w;
    if (!s_world_loaded)
        return 0;
    if (!s_world_render_inited && !loop_world_render_init())
        return 0;
    if (!s_world_render_ok)
        return 0;
    w = (int)((g.cursor_x | g.cursor_y) >> 8);
    if (w != s_world_paint_w) {
        /* Exact 0800:32B3/3D40 refresh order: 104E(w), then 2DA8 for each
         * nonzero static cell-table entry of the 3x3 window, then 1DA8. */
        world_refresh_block_window((u16)w);
        s_world_paint_w = w;
    }
    if (overlay_bs != NULL)
        render_world_paint_overlay(g_fb, s_world_seg, sizeof s_world_seg,
                                   s_world_a400, g.cursor_x, g.cursor_y,
                                   loop_world_overlay_cb, overlay_bs);
    else
        render_world_paint(g_fb, s_world_seg, sizeof s_world_seg,
                           s_world_a400, g.cursor_x, g.cursor_y);
    s_world_paint_frames++;
    return 1;
}

int loop_world_paint(void)
{
    return world_paint_common(NULL);
}

int loop_world_paint_overlay(BldState *bs)
{
    return world_paint_common(bs);
}

u32 loop_world_paint_frames(void)
{
    return s_world_paint_frames;
}

/* M2.3c 0800:240B/24C2 per-spin step.  The original calls both
 * unconditionally; this port runs them on the live world-render path with
 * the same gates as the paint.  24C2's 1631:0006 pathfinder is not ported
 * (move callback NULL keeps unit positions; OPEN). */
static u16 world_anim_rng(void *ctx)
{
    (void)ctx;
    return rng_draw();
}

/* 1631:0006 / 1631:16AB world path step for the NPC slots 0x10..0x17.
 * The tables and branches are the verified ones shared with combat.c's
 * battle_step_0006; positions/occupancy come from the unified 4004/4036
 * arrays and map properties from the live 1DE9 window. */
typedef struct {
    BldState *bs;
    WorldAnimState *st;
    GameState *gs;
    const u8 *seg;
    size_t seg_len;
    u16 gate;
} LoopWorldMoveCtx;

static int loop_world_blocker_16ab(const BldState *bs, int slot,
                                   u16 cand_x, u16 cand_y)
{
    int i, k;
    if (!bs)
        return 0;
    /* 1631:16D2 infantry branch (slot 4..0xB or >=0x10): exact-position
     * occupancy across the paired 4..0xB / 16..23 arrays, self skipped. */
    for (i = 4; i < 0xC; i++) {
        if (i != slot && bs->pos_4004[i] == cand_x &&
            bs->pos_4036[i] == cand_y)
            return 1;
        if (i + 0xC != slot && bs->pos_4004[i + 0xC] == cand_x &&
            bs->pos_4036[i + 0xC] == cand_y)
            return 1;
    }
    /* 1631:1786..184B second scan: paired mech slots 0..3 / 12..15 with
     * the same Y and X one packed 191B step either side of their position. */
    for (i = 0; i < 4; i++) {
        for (k = 0; k < 2; k++) {
            int j = i + k * 0xC;
            u16 x, y;
            if (bs->pos_4036[j] != cand_y)
                continue;
            x = bs->pos_4004[j];
            y = bs->pos_4036[j];
            battle_coord_step(&x, &y, -1, 0);
            if (x == cand_x)
                return 1;
            battle_coord_step(&x, &y, 2, 0);
            if (x == cand_x)
                return 1;
        }
    }
    return 0;
}

static int loop_world_move_0006(void *vctx, int unit, u16 dest_x,
                                u16 dest_y, s16 dx, s16 dy, u16 flag,
                                u16 *out_x, u16 *out_y)
{
    static const s16 dx_tab[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
    static const s16 dy_tab[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
    static const s16 xcarry[8] = { 0, 128, 128, 128, 0, -128, -128, -128 };
    static const s16 ycarry[8] = { -3968, -3968, 0, 3968, 3968, 3968, 0,
                                   -3968 };
    static const s8 turn_tab[16] = {
        7, -6, 5, -4, 3, -2, 1, 0, -7, 6, -5, 4, -3, 2, -1, 0
    };
    LoopWorldMoveCtx *ctx = (LoopWorldMoveCtx *)vctx;
    BldState *bs;
    WorldAnimState *st;
    GameState *gs;
    u16 cur_x, cur_y, base;
    int dir, nd, k, mech;
    int table_slot = unit & 0x7F;

    if (!ctx || !ctx->bs || !ctx->st || !ctx->gs || !ctx->seg)
        return 0;
    bs = ctx->bs;
    st = ctx->st;
    gs = ctx->gs;
    if (unit < 0 || (unsigned)unit >= BLD_SPAWN_N)
        return 0;
    cur_x = bs->pos_4004[unit];
    cur_y = bs->pos_4036[unit];
    if (out_x)
        *out_x = cur_x;
    if (out_y)
        *out_y = cur_y;
    if (table_slot >= WORLD_ANIM_SLOTS)
        return 0;

    if (flag != 0u) {
        if (--st->step_anim_timer == 0u) {
            st->step_anim_timer = 0x001Eu;
            st->step_anim_parity ^= 8u;
        }
    } else {
        st->step_anim_parity = 0u;
    }
    dir = (s8)st->facing_3920[table_slot];
    mech = (table_slot < 4) ||
           (table_slot >= 0x0C && table_slot < 0x10);
    nd = battle_dir8(cur_x, cur_y, dest_x, dest_y);
    if (nd < 0)
        return 0;
    {
        int diff = nd - dir;
        if (diff) {
            diff &= 7;
            if (diff < 5)
                dir = (dir + 1) & 7;
            else
                dir = (dir - 1) & 7;
        }
    }
    base = map_window_base_calc(gs->cursor_x, gs->cursor_y).base;
    for (k = 7; k >= 0; k--) {
        int d = (dir + turn_tab[(st->step_anim_parity & 8u) + k]) & 7;
        u16 cand_x = (u16)(cur_x + (u16)dx_tab[d]);
        u16 cand_y = (u16)(cur_y + (u16)dy_tab[d]);
        u16 trace_x = (u16)((u16)dx + (u16)dx_tab[d]);
        u16 trace_y = (u16)((u16)dy + (u16)dy_tab[d]);
        int idx, accepted = 1;
        u8 prop;

        if (((u8)cand_x) & 0x80)
            cand_x = (u16)(cand_x + (u16)xcarry[d]);
        if (((u8)cand_y) & 0x80)
            cand_y = (u16)(cand_y + (u16)ycarry[d]);
        idx = (int)(((s16)trace_y >> 1) * 0x18) +
              (((int)(s16)trace_x - 0x0D) >> 1);
        if (!(trace_x & 1u) && (gs->cursor_x & 1u))
            idx++;
        if ((trace_y & 1u) && (gs->cursor_y & 1u))
            idx += 0x18;
        prop = map_window_prop(ctx->seg, ctx->seg_len, (u16)(base + idx));
        if ((int)ctx->gate <= (int)prop) {
            dir = d;
            continue;   /* prop >= gate: blocked, try next direction */
        }
        if (mech) {
            int idx2 = (((trace_x ^ gs->cursor_x) & 1u) != 0u)
                           ? idx - 1 : idx + 1;
            u8 prop2 = map_window_prop(ctx->seg, ctx->seg_len,
                                       (u16)(base + idx2));
            if ((int)ctx->gate <= (int)prop2)
                accepted = 0;
        }
        if (accepted &&
            loop_world_blocker_16ab(bs, unit, cand_x, cand_y))
            accepted = 0;
        if (accepted) {
            st->facing_3920[table_slot] = (u8)d;
            if (out_x)
                *out_x = cand_x;
            if (out_y)
                *out_y = cand_y;
            return 1;
        }
        dir = d;
    }
    return 0;
}

static void loop_world_anim_step(void)
{
    BldState *bs;
    if (!s_world_loaded || !s_world_render_ok)
        return;
    if (s_world_anim_src_ok)
        (void)world_anim_tile_240b(&s_world_anim, s_world_anim_src,
                                  sizeof s_world_anim_src, s_world_a400,
                                  0, (int)g.w4FBA);
    /* 0800:0455: al = [57FE]; inc [57FE]; if al == 2 -> 24C2, [57FE] = 0. */
    if (s_world_anim.spin_57fe == 2) {
        LoopWorldMoveCtx mctx;
        int i;
        bs = loop_new_game_active() ? loop_new_game_bld_mut() : NULL;
        if (bs) {
            for (i = 0; i < (int)BLD_RESTART_SLOTS; i++)
                s_world_anim.marker_396c[i] = bs->pos_396c[i];
            for (i = 0; i < (int)BLD_SPAWN_N; i++)
                s_world_anim.sprite_409a[i] = bs->pos_409a[i];
        }
        /* Keep the 1DE9 property window anchored to the current cursor
         * (207F:1314) so 1631:0006 sees the same bytes the original's
         * previous render pass rebuilt. */
        map_window_rebuild_1314(s_world_seg, sizeof s_world_seg,
                                g.cursor_x, g.cursor_y);
        world_sync_exact_from_paint();
        memset(&mctx, 0, sizeof mctx);
        mctx.bs = bs;
        mctx.st = &s_world_anim;
        mctx.gs = &g;
        mctx.seg = s_world_seg;
        mctx.seg_len = sizeof s_world_seg;
        mctx.gate = bs != NULL ? bs->w0150 : s_world_gate;
        world_anim_npc_24c2(bs, &g, &s_world_anim, loop_world_move_0006,
                            &mctx, world_anim_rng, NULL);
        if (bs)
            world_anim_sync_party(&s_world_anim, bs);
        s_world_anim.spin_57fe = 0;
    } else {
        s_world_anim.spin_57fe++;
    }
}

/* [53C8]:0x7A4..0x7AC = the 1DE9 render-segment 3x3 block-code table
 * (1DE9 live segment; live GAME5 bytes verified in
 * /mnt/data/opencode/live-capture4/ev028_03AB_map.bin at offset 0x7A4:
 * 9d 9e 9f 3e 3c 26 3f 39 27). */
const u8 *loop_world_block_codes(void)
{
    return &s_world_exact_seg[MAP_WINDOW_CODES_OFF];
}

int loop_world_block_codes_set(const u8 codes[9])
{
    if (!codes)
        return 0;
    memcpy(&s_world_exact_seg[MAP_WINDOW_CODES_OFF], codes, 9u);
    memcpy(&s_world_seg[MAP_WINDOW_CODES_OFF], codes, 9u);
    return 1;
}

const u8 *loop_world_a400_plane(int plane)
{
    if (plane < 0 || plane >= 4)
        return NULL;
    return s_world_a400[plane];
}

u16 loop_world_anim_phase(void)
{
    return s_world_anim.w5800;
}

u8 loop_world_anim_spin(void)
{
    return s_world_anim.spin_57fe;
}

/* --- M2.4 exact traversal (0800:218F/1C12, 207F scroll, 051B formation) --
 * The original cursor words (1DE9:A44B/A44D) are the master; 218F moves them
 * through 207F:158C/163B/16E3/17C5 and 051B recomputes the unit formation
 * from them.  This port keeps the HARNESS staged-unit session (loop.h) and
 * runs the exact model only when loop_new_game staged cursor == unit0. */

static void world_refresh_window(void)
{
    if (!s_world_render_ok)
        return;
    /* 0800:218F tail (22FA): 207F:1314 then 207F:1DF8, every key. */
    map_window_rebuild_1314(s_world_seg, sizeof s_world_seg,
                            g.cursor_x, g.cursor_y);
    map_window_base_1df8(s_world_seg, sizeof s_world_seg,
                         g.cursor_x, g.cursor_y);
}

static void world_follow_formation(BldState *bs)
{
    if (bs)
        world_overlay_formation(bs, &g);
    /* Unit0 delta is (0,0): unit0 == cursor. */
    s_world_unit.x = g.cursor_x;
    s_world_unit.y = g.cursor_y;
    s_world_unit.active = 1;
}

static LoopWorldStep world_traverse_exact(int dx, int dy)
{
    BldState *bs = loop_new_game_active() ? loop_new_game_bld_mut() : NULL;
    int slot = -1;
    int i, have_render;

    if (!s_world_loaded)
        return LOOP_WORLD_STEP_NO_MAP;
    if (s_world_prompt || s_world_bld)
        return LOOP_WORLD_STEP_LATCHED;
    if (!s_world_render_inited)
        (void)loop_world_render_init();
    have_render = s_world_render_ok;

    /* 0800:1C12 prefix (1C12..1CC7): the 8x8-block deep-water check.  It only
     * builds a mask on a block edge and reads the 13D9 code table. */
    if (have_render &&
        world_deep_water(s_world_seg, sizeof s_world_seg,
                         g.cursor_x, g.cursor_y, dx, dy)) {
        size_t n = strlen(WORLD_DEEP_WATER_MESSAGE);
        s_world_deep_latch = 1;
        s_world_message = WORLD_DEEP_WATER_MESSAGE;
        (void)text_03f5_len(&s_world_window,
                            (const u8 *)WORLD_DEEP_WATER_MESSAGE, n);
        return LOOP_WORLD_STEP_DEEP_WATER;
    }

    if (bs != NULL) {
        /* First loop (1D22..1E6F): party slots 400C/403E gated by 4072;
         * trigger is exact X/Y, then the property gate. */
        for (i = 0; i < 8; i++) {
            int fdx = 0, fdy = 0;
            if (BLD_REC_ACTIVE(bs, i) == 0)
                continue;
            (void)world_formation_delta(0, i, &fdx, &fdy);
            if (world_check_building_trigger_exact(
                    &s_world_map,
                    (s16)(u16)(BLD_REC_X(bs, i) + (u16)(s16)dx),
                    (s16)(u16)(BLD_REC_Y(bs, i) + (u16)(s16)dy),
                    &slot))
                goto trigger;
            if (have_render &&
                world_step_blocked(s_world_seg, sizeof s_world_seg,
                                   g.cursor_x, g.cursor_y, fdx, fdy, dx, dy,
                                   s_world_gate, NULL))
                goto blocked;
        }
        /* Second loop (1FCF..20DB): story slots 4004/4036 gated by 406A;
         * the property gate is read first but the trigger still runs. */
        for (i = 0; i < 4; i++) {
            int fdx = 0, fdy = 0, blk = 0;
            if (bs->pos_406a[i] == 0)
                continue;
            (void)world_formation_delta(1, i, &fdx, &fdy);
            if (have_render)
                blk = world_step_blocked(s_world_seg, sizeof s_world_seg,
                                         g.cursor_x, g.cursor_y, fdx, fdy,
                                         dx, dy, s_world_gate, NULL);
            if (world_check_building_trigger(
                    &s_world_map,
                    (s16)(u16)(bs->pos_4004[i] + (u16)(s16)dx),
                    (s16)(u16)(bs->pos_4036[i] + (u16)(s16)dy),
                    &slot))
                goto trigger;
            if (blk)
                goto blocked;
        }
    }

    {
        /* Exact 0800:218F order: vertical scroll -> drain the three-cell
         * queue (2DA8 per nonzero static-table map + 1DA8/1886) -> horizontal
         * scroll -> drain again -> 1314/1DF8.  The queue is drained even
         * when an axis does not scroll (clears stale 00/FF slots). */
        if (dy != 0)
            (void)map_window_scroll_step(s_world_seg, sizeof s_world_seg,
                                         &g.cursor_x, &g.cursor_y, 1, dy);
        world_process_refresh_queue(bs);
        if (dx != 0)
            (void)map_window_scroll_step(s_world_seg, sizeof s_world_seg,
                                         &g.cursor_x, &g.cursor_y, 0, dx);
        world_process_refresh_queue(bs);
        world_refresh_window();
        world_sync_exact_from_paint();
        s_world_paint_w = (int)(((g.cursor_x | g.cursor_y) >> 8) & 0xFF);
    }
    world_follow_formation(bs);
    return LOOP_WORLD_STEP_MOVED;

trigger:
    s_world_trig.latch_d55c = 1;
    s_world_trig.slot = slot;
    s_world_prompt_slot = slot;
    world_prompt_begin(slot);
    s_world_prompt = 1;
    world_refresh_window();
    world_follow_formation(bs);
    return LOOP_WORLD_STEP_PROMPT;

blocked:
    world_refresh_window();
    world_follow_formation(bs);
    return LOOP_WORLD_STEP_BLOCKED;
}

/* 0800:0070..009A repeat loop for the exact session: [015A] steps per key
 * (default 1), broken as soon as [D55C] is set by a prompt or the deep-water
 * check.  The latch is cleared after the key (0800:00EC). */
/* --- M4.1 0FDC:0629 mission host (see loop.h) -----------------------
 * The mission engine (mission.c) owns the exact 0FDC:0629 control flow;
 * this block supplies the runtime services: shared RNG, staged keys, world
 * cursor movement, render refresh and the host bytes staged from runtime
 * segments.  Bodies that are still OPEN are recorded, never faked:
 *   0800:48B7 / 183B:000A / 11B8:16B2 keep counters only.
 */
static Mission s_mission;
static s16 s_mission_32ae;
static u16 s_mission_3992;
static u16 s_mission_4594;
static u16 s_mission_3ff8;
static u16 s_mission_398e;
static unsigned s_mission_actions;
static unsigned s_mission_scene_setups;
static unsigned s_mission_unit_draws;

void loop_mission_set_enabled(int on)
{
    s_mission_enabled = on ? 1 : 0;
}

int loop_mission_enabled(void)
{
    return s_mission_enabled;
}

void loop_mission_stage(s16 terrain_32ae, u16 flag_3992, u16 once_4594,
                        u16 arg_3ff8)
{
    s_mission_32ae = terrain_32ae;
    s_mission_3992 = flag_3992;
    s_mission_4594 = once_4594;
    s_mission_3ff8 = arg_3ff8;
}

int loop_mission_active(void)
{
    return s_mission_active;
}

const Mission *loop_mission(void)
{
    return s_mission_active ? &s_mission : NULL;
}

Mission *loop_mission_mut(void)
{
    return &s_mission;
}

/* 0800:218F direction words -> (dx,dy).  The 1C12 arguments are the
 * last two words pushed at 0800:21FE: first arg = [bp-2] (X step), second =
 * [bp-4] (Y step), matching the world-dispatch convention
 * (Up 0,-1 / Down 0,+1 / Left -1,0 / Right +1,0):
 *   B8/B7/B9 -> Y -1;  B0/AF/B1 -> Y +1
 *   B3/B7/AF -> X +1;  B5/B9/B1 -> X -1
 * (arrows: 48 -> FFB8 up, 50 -> FFB0 down, 4B -> FFB5 left,
 * 4D -> FFB3 right).  The ASCII alias table of 1E56:0D1D is OPEN. */
static int loop_mission_dir(int norm, int *dx, int *dy)
{
    *dx = 0;
    *dy = 0;
    switch (norm & 0xFFFF) {
    case 0xFFB8: *dy = -1; break;
    case 0xFFB0: *dy = 1; break;
    case 0xFFB5: *dx = -1; break;
    case 0xFFB3: *dx = 1; break;
    case 0xFFB7: *dx = -1; *dy = -1; break;
    case 0xFFAF: *dx = 1; *dy = 1; break;
    case 0xFFB9: *dx = 1; *dy = -1; break;
    case 0xFFB1: *dx = -1; *dy = 1; break;
    default: return 0;
    }
    return 1;
}

/* Facing index for 0800:231D (world_facing_key): Up 0, UpRight 1,
 * Right 2, DownRight 3, Down 4, DownLeft 5, Left 6, UpLeft 7. */
static int loop_mission_facing(int norm)
{
    int dx, dy;
    if (!loop_mission_dir(norm, &dx, &dy))
        return -1;
    if (dy < 0) return dx > 0 ? 1 : (dx < 0 ? 7 : 0);
    if (dy > 0) return dx > 0 ? 3 : (dx < 0 ? 5 : 4);
    return dx > 0 ? 2 : 6;
}

/* Mission movement: the verified 0800:218F path without the C-side
 * "BLD active" latch (the original 218F has no such condition).  A
 * building trigger during a mission is suppressed because the world
 * prompt would compete with the BLD session for keys; that interaction is
 * OPEN (not modelled). */
static LoopWorldStep world_mission_move(int dx, int dy)
{
    LoopWorldStep st;
    int saved_bld, saved_prompt;
    if (!s_world_loaded)
        return LOOP_WORLD_STEP_NO_MAP;
    saved_bld = s_world_bld;
    saved_prompt = s_world_prompt;
    s_world_bld = 0;
    st = world_traverse_exact(dx, dy);
    s_world_bld = saved_bld;
    if (st == LOOP_WORLD_STEP_PROMPT) {
        s_world_prompt = saved_prompt;
        s_world_prompt_slot = -1;
        world_trigger_reset(&s_world_trig);
        st = LOOP_WORLD_STEP_BLOCKED;
    }
    return st;
}

static u8 loop_mission_rng(void *ctx)
{
    (void)ctx;
    return (u8)rng_draw();
}

/* Host sound hook for modeled combat 0800:19BF sites (battle.h); the cue
 * sequencer is audio.c. Sound-only: consumes no RNG. */
static void loop_battle_sound_cb(void *ctx, int cue)
{
    (void)ctx;
    (void)audio_play_cue(cue);
}

static int loop_mission_key_ready(void *ctx)
{
    (void)ctx;
    return s_bld_in_count > 0u;
}

static int loop_mission_key_read(void *ctx)
{
    int key;
    (void)ctx;
    return bld_input_pop(&key) ? key : -1;
}

static int loop_mission_key_normalize(void *ctx, int key)
{
    (void)ctx;
    return key;   /* keys already arrive in original 16-bit space */
}

static void loop_mission_key_drain(void *ctx)
{
    int key;
    (void)ctx;
    while (bld_input_pop(&key))
        ;
}

static void loop_mission_key_dispatch(void *ctx, int norm)
{
    int dir = loop_mission_facing(norm);
    (void)ctx;
    if (dir >= 0)
        world_facing_key(dir);        /* 0800:231D facing step */
}

static void loop_mission_key_move(void *ctx, int norm)
{
    int dx, dy;
    (void)ctx;
    if (loop_mission_dir(norm, &dx, &dy)) {
        (void)world_mission_move(dx, dy);
        /* A44B/A44D is one shared word: mirror the moved world cursor
         * back into the BldState staging the mission engine reads. */
        if (s_mission.bld) {
            s_mission.bld->cursor_x = g.cursor_x;
            s_mission.bld->cursor_y = g.cursor_y;
        }
    }
}

static int loop_mission_wait_key(void *ctx)
{
    int key;
    (void)ctx;
    /* Non-blocking HARNESS form: a wait with no staged key returns -1 and
     * the mission continues on the next frame (the original blocks in
     * 1F3D:0259; interactive waits stay OPEN). */
    return bld_input_pop(&key) ? key : -1;
}

static void loop_mission_wait_frame(void *ctx)
{
    (void)ctx;   /* one mission_step call is one display frame */
}

static void loop_mission_draw(void *ctx, MissionDraw what)
{
    (void)ctx;
    if (!s_mission_active)
        return;
    switch (what) {
    case MISSION_DRAW_1314:
        if (s_mission.bld) {
            g.cursor_x = s_mission.bld->cursor_x;
            g.cursor_y = s_mission.bld->cursor_y;
        }
        if (s_world_loaded)
            map_window_rebuild_1314(s_world_seg, sizeof s_world_seg,
                                    g.cursor_x, g.cursor_y);
        break;
    case MISSION_DRAW_18EF:
    case MISSION_DRAW_051B:
        break;   /* coalesced into the 06C3 full paint below */
    case MISSION_DRAW_06C3:
        (void)world_paint_common(s_mission.bld);
        break;
    case MISSION_DRAW_240B:
    case MISSION_DRAW_24C2:
        loop_world_anim_step();
        break;
    case MISSION_DRAW_086A:
        break;   /* 1F3D:086A delay: the step cadence is the frame */
    }
}

static void loop_mission_clear_text(void *ctx)
{
    (void)ctx;
    text_window_clear(&s_bld_window);       /* 1CD3:17C6 */
}

static void loop_mission_print(void *ctx, u16 ds_off)
{
    const char *txt = mission_text(ds_off);
    (void)ctx;
    if (txt)
        (void)text_03f5_len(&s_bld_window, (const u8 *)txt, strlen(txt));
}

static void loop_mission_window(void *ctx, u16 id)
{
    (void)ctx;
    (void)text_window_select(&s_bld_table, &s_bld_window, id);
}

static void loop_mission_window_clear(void *ctx)
{
    (void)ctx;
    text_window_clear(&s_bld_window);
}

static void loop_mission_frame(void *ctx, u16 id)
{
    (void)ctx;
    (void)text_frame_draw(&s_bld_table, &s_bld_window, id);
}

static void loop_mission_action(void *ctx, u16 x, u16 y)
{
    (void)ctx;
    (void)x;
    (void)y;
    s_mission_actions++;   /* 0800:48B7 body OPEN */
}

/* 183B:000A(arg) from the mission engine.  Only arg 2 is wired to the combat
 * engine: 0FDC:07F7 (0629 arg 8) calls it exactly once and the original
 * returns after the whole arena bout resolved (183B:136D writes the D32D
 * verdict).  Args 1/3 keep the counter HARNESS: their battles are not staged
 * by the mission tests and their presentation bodies are OPEN. */
static void loop_mission_scene_setup(void *ctx, u16 n)
{
    (void)ctx;
    s_mission_scene_setups++;
    if (n == 2u) {
        u8 rng[3];
        rng[0] = g.rng_s0;
        rng[1] = g.rng_s1;
        rng[2] = g.rng_s2;
        (void)loop_combat_arena(2, rng);   /* 183B:000A(2) */
        g.rng_s0 = rng[0];
        g.rng_s1 = rng[1];
        g.rng_s2 = rng[2];
    }
}

static void loop_mission_unit_draw(void *ctx, u16 index)
{
    (void)ctx;
    (void)index;
    s_mission_unit_draws++;    /* 11B8:16B2 body OPEN */
}

static s8 loop_mission_terrain(void *ctx)
{
    (void)ctx;
    return s_mission_32ae;
}

static u16 loop_mission_flag_3992(void *ctx)
{
    (void)ctx;
    /* [547C]:3992 is one shared UI word ([55F8]/[559E] are the same
     * segment).  Combat writes it (183B:056B clear, 06D1 flee, 1631:06EC
     * attacker side) and combat_bld_return mirrors BattleState.flag_3992
     * into BldState.ui_3992; the staged value is the fallback when no BLD
     * session is active. */
    if (s_bld_active)
        return s_bld_state.ui_3992;
    return s_mission_3992;
}

static u16 loop_mission_once_4594(void *ctx)
{
    (void)ctx;
    return s_mission_4594;
}

static u16 loop_mission_arg_3ff8(void *ctx)
{
    (void)ctx;
    return s_mission_3ff8;
}

static void loop_mission_reload(void *ctx, u16 arg)
{
    (void)ctx;
    (void)arg;
    /* 0FDC:1D30 re-reads/decrypts the BLD image; the C session's image is
     * already decrypted, so only the verified [4594] clear and [3FF8]
     * store are modelled. */
    s_mission_4594 = 0;
}

static void loop_mission_set_398e(void *ctx, u16 value)
{
    (void)ctx;
    s_mission_398e = value;
    s_bld_state.ui_53b0_398e = (u8)value;
}

static u16 loop_mission_get_398e(void *ctx)
{
    (void)ctx;
    return s_mission_398e;
}

/* BldLink.mission hook: start the engine for F5 case 0x01 (or arena 8/9)
 * and ask the resumable BLD walk to yield until loop_mission_step() grades
 * it.  Returns 0 when the mission cannot start (the script then continues
 * legacy-style). */
static int loop_mission_begin(void *ctx, BldState *st, int arg)
{
    MissionHost host;
    (void)ctx;
    if (!st || s_mission_active)
        return 1;
    memset(&host, 0, sizeof host);
    host.rng = loop_mission_rng;
    host.key_ready = loop_mission_key_ready;
    host.key_read = loop_mission_key_read;
    host.key_normalize = loop_mission_key_normalize;
    host.key_drain = loop_mission_key_drain;
    host.key_dispatch = loop_mission_key_dispatch;
    host.key_move = loop_mission_key_move;
    host.wait_key = loop_mission_wait_key;
    host.wait_frame = loop_mission_wait_frame;
    host.draw = loop_mission_draw;
    host.clear_text = loop_mission_clear_text;
    host.print_ds = loop_mission_print;
    host.window = loop_mission_window;
    host.window_clear = loop_mission_window_clear;
    host.frame = loop_mission_frame;
    host.action = loop_mission_action;
    host.scene_setup = loop_mission_scene_setup;
    host.unit_draw = loop_mission_unit_draw;
    host.terrain_32ae = loop_mission_terrain;
    host.flag_3992 = loop_mission_flag_3992;
    host.once_4594 = loop_mission_once_4594;
    host.arg_3ff8 = loop_mission_arg_3ff8;
    host.reload = loop_mission_reload;
    host.set_398e = loop_mission_set_398e;
    host.get_398e = loop_mission_get_398e;
    if (!mission_begin(&s_mission, &host, st,
                       s_world_loaded ? s_world_seg : NULL, arg))
        return 0;
    s_mission_398e = st->ui_53b0_398e;
    s_mission_active = 1;
    if (arg == 8) {
        /* 0FDC:0894 forces [bp-10]=1 for arg 8, so 0FDC:0629(8) never runs
         * the world inner loop: after 0D49(0x81,0) + 183B:000A(2) it grades
         * (no arg-8 grade case) and runs the epilogue in the same far call.
         * Drive it to completion here and return 0 so the caller (the
         * arena case 0x23 suffix) continues in order, exactly like the
         * synchronous original. */
        (void)loop_mission_step();
        return 0;
    }
    return 1;
}

int loop_mission_start(BldState *st, int arg)
{
    return loop_mission_begin(NULL, st, arg);
}

int loop_mission_step(void)
{
    MissionStatus st;
    if (!s_mission_active)
        return 0;
    if (s_mission.bld) {
        s_mission.bld->cursor_x = g.cursor_x;
        s_mission.bld->cursor_y = g.cursor_y;
    }
    st = mission_step(&s_mission);
    if (s_mission.bld) {
        g.cursor_x = s_mission.bld->cursor_x;
        g.cursor_y = s_mission.bld->cursor_y;
    }
    if (st == MISSION_DONE) {
        s_mission_active = 0;
        return 0;
    }
    return 1;
}

static int loop_world_repeat_key(int dx, int dy)
{
    int n = s_world_repeat ? (int)s_world_repeat : 1;
    int i, steps = 0;
    if (!s_world_loaded || !s_world_cursor_exact)
        return -1;
    /* 0800:00EC clears [D55C] after the previous key. */
    s_world_deep_latch = 0;
    for (i = 0; i < n; i++) {
        LoopWorldStep st = world_traverse_exact(dx, dy);
        steps++;
        if (st == LOOP_WORLD_STEP_PROMPT || st == LOOP_WORLD_STEP_DEEP_WATER)
            break;
    }
    return steps;
}

void loop_world_set_cursor(u16 cursor_x, u16 cursor_y)
{
    g.cursor_x = cursor_x;
    g.cursor_y = cursor_y;
    s_world_unit.x = cursor_x;
    s_world_unit.y = cursor_y;
    s_world_unit.active = 1;
    s_world_cursor_exact = 1;
    /* 0800:191B/17BB keep the party/story formation anchored to the cursor;
     * sync the persistent BldState so a following trigger check uses the
     * new cursor rather than a stale position. */
    if (loop_new_game_active())
        world_follow_formation(loop_new_game_bld_mut());
    if (s_world_render_inited)
        world_refresh_window();
}

u16 loop_world_gate(void)
{
    return s_world_gate;
}

void loop_world_set_gate(u16 gate)
{
    s_world_gate = gate;
}

u16 loop_world_repeat(void)
{
    return s_world_repeat;
}

void loop_world_set_repeat(u16 count)
{
    s_world_repeat = count ? count : 1;
}

int loop_world_deep_latched(void)
{
    return s_world_deep_latch;
}

const char *loop_world_message(void)
{
    return s_world_message;
}

u8 *loop_world_segment_mut(void)
{
    return s_world_render_inited ? s_world_seg : NULL;
}

/* --- M2.3a left EGA panel + persistent window 4 (see loop.h) ----------- */

static WorldPanel s_world_panel;
static int s_world_panel_ready;

void loop_world_panel_reset(void)
{
    world_panel_init(&s_world_panel);
    s_world_panel_ready = 1;
}

WorldPanel *loop_world_panel_mut(void)
{
    if (!s_world_panel_ready)
        loop_world_panel_reset();
    return &s_world_panel;
}

const WorldPanel *loop_world_panel(void)
{
    return loop_world_panel_mut();
}

int loop_world_panel_draw(GameState *gs, const BldState *bs, int clear)
{
    if (!gs)
        return 0;
    return world_panel_draw(loop_world_panel_mut(), gs, bs, clear);
}

int loop_world_panel_set_o15(const u8 frame[ANM_FRAME_BYTES])
{
    if (!frame)
        return 0;
    world_panel_set_o15_frame(loop_world_panel_mut(), frame);
    return 1;
}

void loop_world_panel_clear_o15(void)
{
    world_panel_clear_win4(loop_world_panel_mut());
}

int loop_world_bld_scene_index(int bld_index)
{
    if (bld_index < 0 || bld_index >= WORLD_BLD_COUNT)
        return -1;
    return (int)s_bld_scene_anm[bld_index];
}

unsigned loop_world_scene_plays(void)
{
    return s_world_scene_plays;
}

int loop_world_scene_last(void)
{
    return s_world_scene_last;
}

int loop_world_paint_full(void)
{
    BldState *bs = loop_new_game_active() ? loop_new_game_bld_mut() : NULL;
    if (!loop_world_paint_overlay(bs))
        return 0;
    (void)loop_world_panel_draw(&g, bs, 1);
    return 1;
}

int loop_render_world_cli(const char *map_name, const char *out_path)
{
    static BldState bs;
    int rc;
    if (!map_name || !out_path || !loop_world_load(map_name))
        return 1;
    /* Deterministic fresh new-game diagnostic frame: first the exact 50C8
     * 256-draw dither from the image seed 04 03 02 (without it block grids
     * derive from a zero table and paint garbage), then the exact 0800:4DC7
     * new-game vector (fresh party/credits, cursor A44B/A44D = 0xC45/0xC019,
     * MAP1 tile 34,12), the map chain and the left EGA panel. */
    memset(&g, 0, sizeof g);
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    if (!loop_new_game_dither(&g, &s_world_runtime)) {
        loop_world_unload();
        return 1;
    }
    bld_state_reset(&bs);
    if (!loop_new_game_restart(&g, &bs, &s_world_runtime)) {
        loop_world_unload();
        return 1;
    }
    g.w4FBA = 2;   /* EGA adapter (constant in-game; cf. state.h) */
    /* Panel text needs the live 8x8 glyph table; the SDL app loads it too.
     * The vendored table is the live 2048-byte render-seg image (256
     * entries); font_table_set keeps the first FONT_TABLE_SIZE bytes.
     * Missing file = blank text (frames/bars still render). */
    {
        static u8 fontbuf[2048];
        size_t flen = 0;
        if (world_read_file("btech-c/testdata/font_live.bin", fontbuf,
                            sizeof fontbuf, &flen) && flen == sizeof fontbuf)
            font_table_set(fontbuf);
    }
    if (!loop_world_render_init()) {
        loop_world_unload();
        return 1;
    }
    (void)loop_world_paint_overlay(&bs);
    (void)loop_world_panel_draw(&g, &bs, 1);
    rc = render_save_ppm(out_path) == 0 ? 0 : 1;
    loop_world_unload();
    return rc;
}

/* --- M5.3a in-game SPACE action menu + Load/Save menus (0800:2C50/32B3/35D3)
 * Exact ASM anchors (files/strings verified against UNBTECH.exe DS+0x3A1B0):
 *   DS:051F "Return to game\rChange game settings" (35 B)
 *   DS:0543 "\rAllocate men in 'Mechs" (23 B)
 *   DS:055B "\rInspect Character\rHeal Characters\rLoad Game\rSave Game" (54 B)
 *   DS:0592 "\rShow Overhead Map" (18 B)
 *   DS:05C7 "Load Game:\rOne..Six\rCancel" (45 B)
 *   DS:0601 invalid-save message (62 B)
 *   DS:0640 "Load game failed! File " (23 B)
 *   DS:0658 "\x06\x0f not found. Press a key." (26 B)
 *   DS:0673 "Save Game:\rOne..Six\rCancel" (45 B)
 *   DS:06AD "Save game failed! Check your disk.\x06\x0f" (36 B)
 *   DS:06D2 "You can't save the game inside the map room." (44 B)
 * Static descriptor/menu table (file 0x2B9B0): window 1 base (14,15,25,9),
 * 2C50 overrides top/height to 0x0D/7 fresh or 0x0C/8 party; menu 1
 * (yoff 0,width 25,rows 7/8,colour 0x0E); window 3 (1,13,11,11); menu
 * 0x28 record at 0x2BCC0 (yoff 1,width 11,rows 7,colour 0x0E); window 7
 * (14,10,25,5). 2C50 draws frame 1; 35D3 refusal draws window7 frame 0;
 * 32B3/35D3 menus draw NO frame. */

static const u8 MENU_S_ACT_TOP[] =
    "Return to game\rChange game settings";
static const u8 MENU_S_ACT_ALLOC[] = "\rAllocate men in 'Mechs";
static const u8 MENU_S_ACT_MID[] =
    "\rInspect Character\rHeal Characters\rLoad Game\rSave Game";
static const u8 MENU_S_ACT_SHOW[] = "\rShow Overhead Map";
static const u8 MENU_S_LOAD[] =
    "Load Game:\rOne\rTwo\rThree\rFour\rFive\rSix\rCancel";
static const u8 MENU_S_SAVE[] =
    "Save Game:\rOne\rTwo\rThree\rFour\rFive\rSix\rCancel";
static const u8 MENU_S_LOAD_FAIL_LEAD[] = "Load game failed! File ";
static const u8 MENU_S_LOAD_FAIL_TAIL[] =
    "\x06\x0f not found. Press a key.";
static const u8 MENU_S_LOAD_INVALID[] =
    "Game saved is invalid. Use only games saved from this version.";
static const u8 MENU_S_SAVE_FAIL[] =
    "Save game failed! Check your disk.\x06\x0f";
static const u8 MENU_S_MAP_ROOM[] =
    "You can't save the game inside the map room.";

/* M5.3b 0800:3BD0/1A13(0) settings strings (exact DS bytes, file =
 * DS+0x3A1B0; verified 2026-12-25 against UNBTECH.exe):
 *   0x896 "Change movement rate\rSet combat speed\rTurn Sound O" (45 B)
 *   0x8C9 "ff" (2 B) / 0x8CC "n" (1 B)  dynamic sound suffix
 *   0x8CE "\rChange Outtake Frequency\rQuit game\rCancel" (43 B)
 *   0x8F9 "Set movement rate to...\rOne step\rTwo steps\rFour steps"
 *   0x92F "Fastest\rFaster\rNormal\rSlower\rSlowest\rKeypress"
 *   0x95D "Show Outtakes\rVery Frequently\rFrequently\rInfrequently"
 *   0x993 "Quitting will exit the game and return you to the system.  "
 *   0x9CF "Are you sure you want to quit?"
 * Menus: 0x21 (yoff0,width25,rows6,col0E), 0x22 (0,25,6,0E), 0x26
 * (yoff1,width25,rows3,col0E), 0x27 (yoff0 statically; 3BD0 sets rows3/yoff1/
 * selection then restores yoff0 after 0x0B5E, width25, col0E). 3BD0/3CEB/
 * 3D13 use the current window (window 1 from 2C50, no 0281/0004 call) and
 * only 1E56:0388 clear + 03F5 prints; speed/outtake tails call 0800:4CAC(1)
 * (world_panel_draw clear=1). Movement row stores [015A] = result+1 (result
 * 2 becomes 4, skipping 3) unless BldState D34E (state[0x42]) != 0, which
 * forces 1. Combat speed stores [015E] = result 0..5 (boot default 2).
 * Main row2 XORs [015C] (audio_enabled/audio_set_enabled). Outtake stores
 * BldState.state[0x4F] (D35B) = result 0..2; DS:0xAC4 words 3/0xF/0x3F
 * tested by 0800:48B7 with (draw & mask) == 0 triggering. Main row4 prints both DS:0x993/0x9CF
 * strings then 0800:1A13(0) (default No): answer 1 writes w0152=1, 0 keeps 0.
 * Heal row (2D72) pushes 0 -> 1431:000A(0) (bld_hospital_free) sharing g RNG
 * through a temporary BldLink; 2D9F tail is the border repaint (menu close
 * repaint). */
static const u8 MENU_S_SET_TOP[] =
    "Change movement rate\rSet combat speed\rTurn Sound O";
static const u8 MENU_S_SOUND_ON[] = "ff";
static const u8 MENU_S_SOUND_OFF[] = "n";
static const u8 MENU_S_SET_TAIL[] =
    "\rChange Outtake Frequency\rQuit game\rCancel";
static const u8 MENU_S_MOVE_LIST[] =
    "Set movement rate to...\rOne step\rTwo steps\rFour steps";
static const u8 MENU_S_SPEED_LIST[] =
    "Fastest\rFaster\rNormal\rSlower\rSlowest\rKeypress";
static const u8 MENU_S_OUTTAKE_LIST[] =
    "Show Outtakes\rVery Frequently\rFrequently\rInfrequently";
static const u8 MENU_S_QUIT_LEAD[] =
    "Quitting will exit the game and return you to the system.  ";
static const u8 MENU_S_QUIT_Q[] =
    "Are you sure you want to quit?";

#define MENU_WINDOW_ACTION 1u
#define MENU_WINDOW_LOAD   3u
#define MENU_WINDOW_ROOM   7u
#define MENU_ID_ACTION     1u
#define MENU_ID_LOADSAVE   0x28u
#define MENU_ID_SETTINGS   0x21u
#define MENU_ID_SPEED      0x22u
#define MENU_ID_OUTTAKE    0x26u
#define MENU_ID_MOVE       0x27u

/* 0800:3BD0 writes [015E] directly in the main DS; boot image word is 2
 * (Normal). 0800:4CAC(1) tails run from the speed/outtake submenus. */
static u16 s_settings_speed = 2u;

static LoopMenuKind s_menu_kind;
static LoopMenuMessage s_menu_message;
static LoopSettingsKind s_settings_kind;
static LoopMenuAudit s_menu_audit;
static TextWindowTable s_menu_table;
static TextWindow s_menu_window;
static TextMenuState s_menu_state;
static TextYesNoState s_menu_yesno;
static int s_menu_table_init;
static int s_menu_window_id;
static int s_menu_menu_id;
static int s_menu_frame_id;
static LoopInspectDetail s_inspect_detail;
static LoopInspectCharacter s_inspect_char;
static u8 s_inspect_bg[SCREEN_N];
static int s_inspect_bg_loaded;
static int s_inspect_bg_ok;

static void menu_put16(u8 *p, u16 v)
{
    p[0] = (u8)(v & 0xFFu);
    p[1] = (u8)(v >> 8);
}

static void menu_ensure_table(void)
{
    if (s_menu_table_init)
        return;
    text_descriptors_defaults(&s_menu_table);
    memset(&s_menu_window, 0, sizeof s_menu_window);
    s_menu_table_init = 1;
}

static void menu_set_window_geom(u16 id, u16 top, u16 height)
{
    u8 *rec;
    if (!s_menu_table_init || id >= TEXT_DESC_WINDOW_RECORDS)
        return;
    rec = s_menu_table.records + (size_t)id * TEXT_WINDOW_RECORD_SIZE;
    menu_put16(rec + 2u, top);
    menu_put16(rec + 6u, height);
}

static void menu_sync_audit(void)
{
    TextMenuRecord rec;
    s_menu_audit.active = s_menu_kind != LOOP_MENU_NONE;
    s_menu_audit.kind = s_menu_kind;
    s_menu_audit.message = s_menu_message;
    s_menu_audit.window_id = s_menu_window_id;
    s_menu_audit.frame_id = s_menu_frame_id;
    s_menu_audit.menu_id = s_menu_menu_id;
    s_menu_audit.win_x = s_menu_window.left_x;
    s_menu_audit.win_y = s_menu_window.top_y;
    s_menu_audit.win_w = s_menu_window.width;
    s_menu_audit.win_h = s_menu_window.height;
    s_menu_audit.win_cur_x = s_menu_window.cur_x;
    s_menu_audit.win_cur_y = s_menu_window.cur_y;
    s_menu_audit.win_fg = s_menu_window.fg;
    s_menu_audit.win_bg = s_menu_window.bg;
    if (s_menu_menu_id >= 0 &&
        text_menu_read(&s_menu_table, (u16)s_menu_menu_id, &rec)) {
        s_menu_audit.menu_yoff = rec.y_off;
        s_menu_audit.menu_width = rec.width;
        s_menu_audit.menu_rows = rec.rows;
        s_menu_audit.menu_sel = rec.selection;
        s_menu_audit.menu_colour = rec.colour;
    } else {
        s_menu_audit.menu_yoff = 0;
        s_menu_audit.menu_width = 0;
        s_menu_audit.menu_rows = 0;
        s_menu_audit.menu_sel = 0;
        s_menu_audit.menu_colour = 0;
    }
    if (s_menu_kind == LOOP_MENU_ACTION || s_menu_kind == LOOP_MENU_LOAD ||
        s_menu_kind == LOOP_MENU_SAVE ||
        s_menu_kind == LOOP_MENU_SETTINGS ||
        s_menu_kind == LOOP_MENU_SETTINGS_MOVE ||
        s_menu_kind == LOOP_MENU_SETTINGS_SPEED ||
        s_menu_kind == LOOP_MENU_SETTINGS_OUTTAKE ||
        s_menu_kind == LOOP_MENU_INSPECT_MECH ||
        s_menu_kind == LOOP_MENU_INSPECT_CHAR) {
        s_menu_audit.selection = s_menu_state.selection;
        s_menu_audit.menu_sel = s_menu_state.selection;
    }
    /* M5.3b live settings snapshot (movement [015A] = s_world_repeat,
     * combat speed [015E] = s_settings_speed, sound [015C] = audio_enabled,
     * outtake D35B = BldState.state[0x4F]). */
    s_menu_audit.settings_kind = s_settings_kind;
    s_menu_audit.settings_movement = (int)loop_world_repeat();
    s_menu_audit.settings_speed = (int)s_settings_speed;
    s_menu_audit.settings_sound = audio_enabled();
    s_menu_audit.settings_outtake = (int)s_game_bld.state[BLD_STATE_35B];
}

static void menu_repaint_world(void)
{
    if (s_world_loaded && g.w014A != 0) {
        if (!loop_world_paint_full())
            render_clear(0);
    } else {
        render_clear(0);
    }
}

static void menu_close_repaint(void)
{
    s_menu_kind = LOOP_MENU_NONE;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_audit.active = 0;
    s_menu_audit.kind = LOOP_MENU_NONE;
    s_menu_audit.message = LOOP_MENU_MSG_NONE;
    menu_sync_audit();
    menu_repaint_world();
}

static BldState *menu_bld(void)
{
    return &s_game_bld;
}

/* 0800:2C50 party gate: any story slot 0..3 byte0 != 0xFF. */
static int menu_party_present(void)
{
    BldState *bs;
    int i;
    if (!s_game_bld_valid)
        return 0;
    bs = menu_bld();
    if (!bs)
        return 0;
    for (i = 0; i < (int)BLD_ACTIVE_STORY; i++) {
        if (bs->room.story[i][0] != 0xFFu)
            return 1;
    }
    return 0;
}

static const char *menu_action_name(int party, int row)
{
    switch (row) {
    case 0: return "Return to game";
    case 1: return "Change game settings";
    case 2: return party ? "Allocate men in 'Mechs" : "Inspect Character";
    case 3: return party ? "Inspect Character" : "Heal Characters";
    case 4: return party ? "Heal Characters" : "Load Game";
    case 5: return party ? "Load Game" : "Save Game";
    case 6: return party ? "Save Game" : "Show Overhead Map";
    case 7: return party ? "Show Overhead Map" : NULL;
    default: return NULL;
    }
}

enum {
    MENU_ACT_RETURN = 0,
    MENU_ACT_CHANGE,
    MENU_ACT_ALLOC,
    MENU_ACT_INSPECT,
    MENU_ACT_HEAL,
    MENU_ACT_LOAD,
    MENU_ACT_SAVE,
    MENU_ACT_SHOW
};

static int menu_action_id(int party, int row)
{
    if (row == 0)
        return MENU_ACT_RETURN;
    if (row == 1)
        return MENU_ACT_CHANGE;
    if (!party) {
        switch (row) {
        case 2: return MENU_ACT_INSPECT;
        case 3: return MENU_ACT_HEAL;
        case 4: return MENU_ACT_LOAD;
        case 5: return MENU_ACT_SAVE;
        case 6: return MENU_ACT_SHOW;
        default: break;
        }
    } else {
        switch (row) {
        case 2: return MENU_ACT_ALLOC;
        case 3: return MENU_ACT_INSPECT;
        case 4: return MENU_ACT_HEAL;
        case 5: return MENU_ACT_LOAD;
        case 6: return MENU_ACT_SAVE;
        case 7: return MENU_ACT_SHOW;
        default: break;
        }
    }
    return -1;
}

static void menu_open_load(void);
static void menu_overhead_key(int key);

static void menu_open_message(LoopMenuMessage msg, const char *plain)
{
    s_menu_kind = LOOP_MENU_MESSAGE;
    s_menu_message = msg;
    s_menu_audit.message_opens++;
    s_menu_audit.open_count++;
    if (plain)
        snprintf(s_menu_audit.message_text, sizeof s_menu_audit.message_text,
                 "%s", plain);
    else
        s_menu_audit.message_text[0] = '\0';
    menu_sync_audit();
}

static void menu_open_map_room_refusal(void)
{
    menu_ensure_table();
    (void)text_window_select(&s_menu_table, &s_menu_window,
                             MENU_WINDOW_ROOM);
    text_window_clear(&s_menu_window);
    (void)text_frame_draw(&s_menu_table, &s_menu_window, 0);
    (void)text_03f5(&s_menu_window, MENU_S_MAP_ROOM);
    s_menu_window_id = (int)MENU_WINDOW_ROOM;
    s_menu_menu_id = -1;
    s_menu_frame_id = 0;
    s_menu_audit.save_refused = 1;
    menu_open_message(LOOP_MENU_MSG_SAVE_MAP_ROOM,
                      "You can't save the game inside the map room.");
}

static void menu_open_save(void)
{
    BldState *bs = menu_bld();
    if (bs && bs->state[0x42] != 0u) {   /* DS:0xD34E map-room flag */
        menu_open_map_room_refusal();
        return;
    }
    menu_ensure_table();
    (void)text_window_select(&s_menu_table, &s_menu_window,
                             MENU_WINDOW_LOAD);
    text_window_clear(&s_menu_window);
    (void)text_03f5(&s_menu_window, MENU_S_SAVE);
    (void)text_menu_begin(&s_menu_table, &s_menu_window, MENU_ID_LOADSAVE,
                          &s_menu_state);
    s_menu_kind = LOOP_MENU_SAVE;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_window_id = (int)MENU_WINDOW_LOAD;
    s_menu_menu_id = (int)MENU_ID_LOADSAVE;
    s_menu_frame_id = -1;
    s_menu_audit.save_menu_opens++;
    s_menu_audit.open_count++;
    menu_sync_audit();
}

static void menu_open_load(void)
{
    menu_ensure_table();
    (void)text_window_select(&s_menu_table, &s_menu_window,
                             MENU_WINDOW_LOAD);
    text_window_clear(&s_menu_window);
    (void)text_03f5(&s_menu_window, MENU_S_LOAD);
    (void)text_menu_begin(&s_menu_table, &s_menu_window, MENU_ID_LOADSAVE,
                          &s_menu_state);
    s_menu_kind = LOOP_MENU_LOAD;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_window_id = (int)MENU_WINDOW_LOAD;
    s_menu_menu_id = (int)MENU_ID_LOADSAVE;
    s_menu_frame_id = -1;
    s_menu_audit.load_menu_opens++;
    s_menu_audit.open_count++;
    menu_sync_audit();
}

static void menu_open_load_not_found(int slot)
{
    char gname[16];
    char plain[96];
    if (s_menu_window_id != (int)MENU_WINDOW_LOAD)
        (void)text_window_select(&s_menu_table, &s_menu_window,
                                 MENU_WINDOW_LOAD);
    text_window_clear(&s_menu_window);
    (void)text_03f5(&s_menu_window, MENU_S_LOAD_FAIL_LEAD);
    s_menu_window.fg = 2u;   /* 0800:35A3 [5388]:37FE = 2 */
    snprintf(gname, sizeof gname, "Game%d", slot + 1);
    (void)text_03f5(&s_menu_window, (const u8 *)gname);
    (void)text_03f5(&s_menu_window, MENU_S_LOAD_FAIL_TAIL);
    snprintf(plain, sizeof plain,
             "Load game failed! File %s not found. Press a key.", gname);
    s_menu_window_id = (int)MENU_WINDOW_LOAD;
    s_menu_menu_id = -1;
    s_menu_frame_id = -1;
    menu_open_message(LOOP_MENU_MSG_LOAD_NOT_FOUND, plain);
}

static void menu_open_load_invalid(void)
{
    if (s_menu_window_id != (int)MENU_WINDOW_LOAD)
        (void)text_window_select(&s_menu_table, &s_menu_window,
                                 MENU_WINDOW_LOAD);
    text_window_clear(&s_menu_window);
    (void)text_03f5(&s_menu_window, MENU_S_LOAD_INVALID);
    s_menu_window_id = (int)MENU_WINDOW_LOAD;
    s_menu_menu_id = -1;
    s_menu_frame_id = -1;
    menu_open_message(LOOP_MENU_MSG_LOAD_INVALID,
                      "Game saved is invalid. Use only games saved from this version.");
}

static void menu_open_save_failed(void)
{
    if (s_menu_window_id != (int)MENU_WINDOW_LOAD)
        (void)text_window_select(&s_menu_table, &s_menu_window,
                                 MENU_WINDOW_LOAD);
    text_window_clear(&s_menu_window);
    /* 0800:3723: [5388]:37FE = 4; adapter 0 (CGA) uses 2. */
    s_menu_window.fg = (g.w4FBA == 0) ? 2u : 4u;
    (void)text_03f5(&s_menu_window, MENU_S_SAVE_FAIL);
    s_menu_window_id = (int)MENU_WINDOW_LOAD;
    s_menu_menu_id = -1;
    s_menu_frame_id = -1;
    menu_open_message(LOOP_MENU_MSG_SAVE_FAILED,
                      "Save game failed! Check your disk.");
}

/* 32B3 34D3/34CE/34D3 map refresh + live world render invalidation. C
 * reproduces the observable post-load state (saved cursor/party/credits in
 * g + BldState) and drops the lazily staged render/prompt/trigger state so
 * the next paint rebuilds from the loaded cursor (MAP1 assumed). */
static void menu_after_load(GameState *gs, BldState *bs)
{
    world_render_reset();
    s_world_paint_w = -1;
    s_world_prompt = 0;
    s_world_prompt_slot = -1;
    s_world_bld = 0;
    s_world_deep_latch = 0;
    s_world_message = NULL;
    world_trigger_reset(&s_world_trig);
    s_world_anim.spin_57fe = 0;
    if (s_world_loaded) {
        s_world_unit.x = gs->cursor_x;
        s_world_unit.y = gs->cursor_y;
        s_world_unit.active = 1;
        s_world_cursor_exact = 1;
        world_follow_formation(bs);
        /* 0800:32B3 load tail: 104E + 3x3 cell-table 2DA8 block + 1DA8 +
         * 1314 so the 1DE9:0x7A4 block codes are live before SPACE. */
        (void)loop_world_refresh_after_load(bs, gs);
    }
    /* 0800:33FE: after the loaded body (which includes D35B at save offset
     * 0xD47), copy D35B into menu record 0x26 selection word [53E6]:02F8
     * so the outtake submenu shows the saved frequency. */
    if (bs && s_menu_table_init)
        (void)text_menu_set_selection(&s_menu_table, MENU_ID_OUTTAKE,
                                      (u16)bs->state[BLD_STATE_35B]);
}

/* --- M5.3b settings submenus + heal result screen --------------------- */

static void menu_settings_open_main(void)
{
    menu_ensure_table();
    /* 3BD0 uses the current window (window 1 from 2C50): 1E56:0388 clear,
     * then DS:0x896 + dynamic DS:0x8C9/0x8CC sound suffix + DS:0x8CE. No
     * 0281/0004 call (the action frame stays). */
    text_window_clear(&s_menu_window);
    (void)text_03f5(&s_menu_window, MENU_S_SET_TOP);
    (void)text_03f5(&s_menu_window,
                    audio_enabled() ? MENU_S_SOUND_ON : MENU_S_SOUND_OFF);
    (void)text_03f5(&s_menu_window, MENU_S_SET_TAIL);
    if (!text_menu_begin(&s_menu_table, &s_menu_window, MENU_ID_SETTINGS,
                         &s_menu_state)) {
        menu_close_repaint();
        return;
    }
    s_menu_kind = LOOP_MENU_SETTINGS;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_window_id = (int)MENU_WINDOW_ACTION;
    s_menu_menu_id = (int)MENU_ID_SETTINGS;
    s_menu_frame_id = -1;
    s_settings_kind = LOOP_SETTINGS_MAIN;
    s_menu_audit.settings_main_opens++;
    s_menu_audit.open_count++;
    menu_sync_audit();
}

static void menu_settings_open_move(void)
{
    /* 3BD0 axis-0 submenu: clear, DS:0x8F9, record 0x27 rows=3 yoff=1
     * selection = [015A]-1 (4 subtracts one more -> One/Two/Four). */
    u16 v = loop_world_repeat();
    u16 sel = (u16)(v - 1u);
    menu_ensure_table();
    if (v == 4u)
        sel--;
    text_window_clear(&s_menu_window);
    (void)text_03f5(&s_menu_window, MENU_S_MOVE_LIST);
    (void)text_menu_set_rows(&s_menu_table, MENU_ID_MOVE, 3u);
    (void)text_menu_set_top(&s_menu_table, MENU_ID_MOVE, 1u);
    (void)text_menu_set_selection(&s_menu_table, MENU_ID_MOVE, sel);
    if (!text_menu_begin(&s_menu_table, &s_menu_window, MENU_ID_MOVE,
                         &s_menu_state)) {
        menu_close_repaint();
        return;
    }
    s_menu_kind = LOOP_MENU_SETTINGS_MOVE;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_window_id = (int)MENU_WINDOW_ACTION;
    s_menu_menu_id = (int)MENU_ID_MOVE;
    s_menu_frame_id = -1;
    s_settings_kind = LOOP_SETTINGS_MOVE;
    s_menu_audit.settings_move_opens++;
    s_menu_audit.open_count++;
    menu_sync_audit();
}

static void menu_settings_open_speed(void)
{
    /* 3BD0 axis-1 submenu: clear, DS:0x92F, menu 0x22. */
    menu_ensure_table();
    text_window_clear(&s_menu_window);
    (void)text_03f5(&s_menu_window, MENU_S_SPEED_LIST);
    if (!text_menu_begin(&s_menu_table, &s_menu_window, MENU_ID_SPEED,
                         &s_menu_state)) {
        menu_close_repaint();
        return;
    }
    s_menu_kind = LOOP_MENU_SETTINGS_SPEED;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_window_id = (int)MENU_WINDOW_ACTION;
    s_menu_menu_id = (int)MENU_ID_SPEED;
    s_menu_frame_id = -1;
    s_settings_kind = LOOP_SETTINGS_SPEED;
    s_menu_audit.settings_speed_opens++;
    s_menu_audit.open_count++;
    menu_sync_audit();
}

static void menu_settings_open_outtake(void)
{
    /* 3BD0 axis-3 submenu: clear, DS:0x95D, menu 0x26. The shared record
     * selection tracks D35B (3CEB stores the result there and 33FE copies
     * D35B back on load). */
    menu_ensure_table();
    text_window_clear(&s_menu_window);
    (void)text_03f5(&s_menu_window, MENU_S_OUTTAKE_LIST);
    if (!text_menu_begin(&s_menu_table, &s_menu_window, MENU_ID_OUTTAKE,
                         &s_menu_state)) {
        menu_close_repaint();
        return;
    }
    s_menu_kind = LOOP_MENU_SETTINGS_OUTTAKE;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_window_id = (int)MENU_WINDOW_ACTION;
    s_menu_menu_id = (int)MENU_ID_OUTTAKE;
    s_menu_frame_id = -1;
    s_settings_kind = LOOP_SETTINGS_OUTTAKE;
    s_menu_audit.settings_outtake_opens++;
    s_menu_audit.open_count++;
    menu_sync_audit();
}

static void menu_settings_open_quit(void)
{
    /* 3BD0 row 4: clear, DS:0x993 then DS:0x9CF (same text cursor), then
     * 0800:1A13(0) default-No. */
    menu_ensure_table();
    text_window_clear(&s_menu_window);
    (void)text_03f5(&s_menu_window, MENU_S_QUIT_LEAD);
    (void)text_03f5(&s_menu_window, MENU_S_QUIT_Q);
    (void)text_yesno_begin(&s_menu_window, 0, &s_menu_yesno);
    s_menu_kind = LOOP_MENU_QUIT;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_window_id = (int)MENU_WINDOW_ACTION;
    s_menu_menu_id = -1;
    s_menu_frame_id = -1;
    s_settings_kind = LOOP_SETTINGS_QUIT;
    s_menu_audit.settings_quit_opens++;
    s_menu_audit.settings_quit_answer = -1;
    s_menu_audit.open_count++;
    menu_sync_audit();
}

static void menu_settings_main_confirm(int sel)
{
    s_menu_audit.settings_choice = sel;
    s_menu_audit.selection = sel;
    switch (sel) {
    case 0:
        menu_settings_open_move();
        return;
    case 1:
        menu_settings_open_speed();
        return;
    case 2:
        /* 0800:3CE4: xor byte [015C],1 (sound On/Off). */
        audio_set_enabled(audio_enabled() ? 0 : 1);
        s_menu_audit.settings_sound_toggles++;
        menu_close_repaint();
        return;
    case 3:
        menu_settings_open_outtake();
        return;
    case 4:
        menu_settings_open_quit();
        return;
    default:
        /* row 5 Cancel (and any out-of-range result) -> exit 3D3F. */
        s_menu_audit.settings_cancelled++;
        menu_close_repaint();
        return;
    }
}

static void menu_settings_move_confirm(int sel)
{
    u16 v = (u16)(sel + 1);
    if (sel == 2)
        v++;                       /* skip 3: 0->1, 1->2, 2->4 */
    loop_world_set_repeat(v);
    (void)text_menu_set_top(&s_menu_table, MENU_ID_MOVE, 0u); /* restore yoff */
    if (s_game_bld_valid && s_game_bld.state[0x42] != 0u)
        loop_world_set_repeat(1u); /* D34E map-room guard */
    s_menu_audit.settings_move_choice = sel;
    s_menu_audit.settings_moved++;
    menu_close_repaint();
}

static void menu_settings_speed_confirm(int sel)
{
    s_settings_speed = (u16)sel;
    s_menu_audit.settings_speed_choice = sel;
    /* 0800:3CD7: push 1; call 0800:4CAC (window3/frame3/clear, BDC, party
     * rows, C-Bills, select/frame window4). */
    s_menu_audit.settings_4cac_arg = 1;
    s_menu_audit.settings_panel_draws++;
    (void)loop_world_panel_draw(&g, menu_bld(), 1);
    menu_close_repaint();
}

static void menu_settings_outtake_confirm(int sel)
{
    menu_bld()->state[BLD_STATE_35B] = (u8)sel;
    s_menu_audit.settings_outtake_choice = sel;
    s_menu_audit.settings_4cac_arg = 1;
    s_menu_audit.settings_panel_draws++;
    (void)loop_world_panel_draw(&g, menu_bld(), 1);
    menu_close_repaint();
}

static void menu_settings_quit_confirm(int answer)
{
    s_menu_audit.settings_quit_answer = answer ? 1 : 0;
    if (answer)
        s_menu_audit.settings_quit_confirmed++;
    else
        s_menu_audit.settings_quit_cancelled++;
    /* 0800:3D35: mov [0152], ax (1 Yes / 0 No). */
    g.w0152 = answer ? 1u : 0u;
    s_menu_audit.settings_w0152_after = g.w0152;
    menu_close_repaint();
}

typedef struct {
    LoopHealResult result;
    int panel_draws;
    int fourcac_arg;
    char text[192];
    size_t text_len;
} MenuHealCtx;

static void menu_heal_text_append(MenuHealCtx *c, const u8 *str, size_t n)
{
    size_t i;
    if (!c || !str)
        return;
    for (i = 0; i < n && c->text_len + 1u < sizeof c->text; i++) {
        u8 ch = str[i];
        if (ch == 0x0Du)
            ch = '\n';
        else if (ch < 0x20u || ch >= 0x7Fu)
            continue;
        c->text[c->text_len++] = (char)ch;
    }
    c->text[c->text_len] = '\0';
}

static void menu_heal_event(void *ctx, const BldEvent *ev)
{
    MenuHealCtx *c = (MenuHealCtx *)ctx;
    if (!ev)
        return;
    switch (ev->kind) {
    case BLD_EV_WINDOW:
        (void)text_window_select(&s_menu_table, &s_menu_window, ev->arg0);
        s_menu_window_id = (int)ev->arg0;
        s_menu_menu_id = -1;
        s_menu_frame_id = -1;
        break;
    case BLD_EV_CLEAR:
        text_window_clear(&s_menu_window);
        break;
    case BLD_EV_FRAME:
        (void)text_frame_draw(&s_menu_table, &s_menu_window, ev->arg0);
        s_menu_frame_id = (int)(s16)ev->arg0;
        break;
    case BLD_EV_PRINT:
    case BLD_EV_TEXT:
        if (ev->str && ev->str_len > 0) {
            (void)text_03f5_len(&s_menu_window, ev->str, ev->str_len);
            menu_heal_text_append(c, ev->str, ev->str_len);
        }
        if (ev->kind == BLD_EV_PRINT && c) {
            switch (ev->arg0) {
            case BLD_PRINT_HOSP_MORE_TIME:
                c->result = LOOP_HEAL_COOLDOWN_WOUNDED;
                break;
            case BLD_PRINT_HOSP_NOBODY_CF:
                c->result = LOOP_HEAL_COOLDOWN_NOBODY;
                break;
            case BLD_PRINT_HOSP_NOBODY_91:
                c->result = LOOP_HEAL_NOBODY;
                break;
            case BLD_PRINT_HOSP_HEALING:
            case BLD_PRINT_HOSP_USES_HIS:
            case BLD_PRINT_HOSP_FUMBLES:
                c->result = LOOP_HEAL_TREATED;
                break;
            default:
                break;
            }
        }
        break;
    case BLD_EV_WINDOW_FG:
        s_menu_window.fg = (u8)ev->arg0;
        break;
    case BLD_EV_DRAW_TEXT:
        if (ev->str && ev->str_len > 0)
            (void)font_draw_00d5((u16)ev->arg0, (u16)ev->arg1,
                                (u8)ev->arg2, (u8)ev->arg3, ev->str,
                                ev->str_len);
        break;
    case BLD_EV_UI:
        /* 1431:000A tail 0800:4CAC(0): the M2.3a panel composer
         * (world_panel_draw, clear = arg 0). */
        if (ev->arg0 == (u16)BLD_UI_0800_4CAC && c) {
            c->panel_draws++;
            c->fourcac_arg = (int)ev->arg1;
            (void)loop_world_panel_draw(&g, menu_bld(), (int)ev->arg1);
        }
        break;
    default:
        break;
    }
}

static u8 menu_heal_rng(void *ctx)
{
    (void)ctx;
    /* 207F:0BC0 shared roller: live game 3-byte RNG state. */
    return (u8)rng_draw_from(&g);
}

/* 0800:2D72 -> 1431:000A(0): run the free field heal on the live BldState
 * and leave the final message/treatment window active until any key (the
 * original blocks in 1F3D:0259). The helper's own BldLink/event sink are
 * temporarily swapped and restored; only the helper's 1D6 rolls draw RNG. */
static void menu_open_heal(void)
{
    BldState *bs = menu_bld();
    BldEventSink old_sink = bs->event_sink;
    void *old_ctx = bs->event_ctx;
    BldLink *old_link = bs->link;
    BldLink lk;
    MenuHealCtx hc;
    int prev_cooldown;
    int prev_targets = 0;
    int before_hp = 0, after_hp = 0;
    unsigned i;

    menu_ensure_table();
    memset(&lk, 0, sizeof lk);
    lk.rng_next = menu_heal_rng;
    memset(&hc, 0, sizeof hc);
    hc.fourcac_arg = -1;
    prev_cooldown = bs->state[BLD_STATE_335] != 0u;
    for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
        const u8 *rec = bs->units + (size_t)i * BLD_UNIT_STRIDE;
        if (rec[0] == (u8)BLD_UNIT_EMPTY)
            continue;
        before_hp += (int)(s8)rec[0x0Fu];
        if ((s16)(s8)rec[0x0Fu] != (s16)(10 * (s8)rec[1]))
            prev_targets++;
    }
    bs->event_sink = menu_heal_event;
    bs->event_ctx = &hc;
    bs->link = &lk;
    s_menu_audit.heal_calls++;
    (void)bld_hospital_free(bs);
    bs->event_sink = old_sink;
    bs->event_ctx = old_ctx;
    bs->link = old_link;
    for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
        const u8 *rec = bs->units + (size_t)i * BLD_UNIT_STRIDE;
        if (rec[0] == (u8)BLD_UNIT_EMPTY)
            continue;
        after_hp += (int)(s8)rec[0x0Fu];
    }
    s_menu_audit.heal_result =
        hc.result != LOOP_HEAL_NONE ? hc.result : LOOP_HEAL_NONE;
    s_menu_audit.heal_was_cooldown = prev_cooldown ? 1 : 0;
    s_menu_audit.heal_wounded_before = prev_targets ? 1 : 0;
    s_menu_audit.heal_targets = prev_targets;
    s_menu_audit.heal_hp_delta = after_hp - before_hp;
    s_menu_audit.heal_rng_draws = (int)lk.rng_draws;
    s_menu_audit.heal_frames_waited = (int)lk.frames_waited;
    s_menu_audit.heal_key_timeouts = (int)lk.key_timeouts;
    s_menu_audit.heal_d335_after = (int)bs->state[BLD_STATE_335];
    s_menu_audit.heal_panel_draws = hc.panel_draws;
    s_menu_audit.heal_4cac_arg = hc.fourcac_arg;
    snprintf(s_menu_audit.heal_text, sizeof s_menu_audit.heal_text, "%s",
             hc.text);
    s_menu_kind = LOOP_MENU_HEAL;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_audit.open_count++;
    menu_sync_audit();
}

int loop_menu_open_action(void)
{
    int party;
    u16 rows, top, height;
    if (s_menu_kind != LOOP_MENU_NONE)
        return 0;
    menu_ensure_table();
    /* 0800:33FE: the outtake submenu selection word tracks D35B (loaded save
     * body or the last 3CEB choice; Table is lazily initialized here so
     * mirror the value now). */
    if (s_game_bld_valid)
        (void)text_menu_set_selection(&s_menu_table, MENU_ID_OUTTAKE,
                                      (u16)s_game_bld.state[BLD_STATE_35B]);
    party = menu_party_present();
    rows = party ? 8u : 7u;
    top = party ? 0x0Cu : 0x0Du;
    height = party ? 8u : 7u;
    menu_set_window_geom(MENU_WINDOW_ACTION, top, height);
    (void)text_menu_set_rows(&s_menu_table, MENU_ID_ACTION, rows);
    (void)text_window_select(&s_menu_table, &s_menu_window,
                             MENU_WINDOW_ACTION);
    text_window_clear(&s_menu_window);
    (void)text_frame_draw(&s_menu_table, &s_menu_window, 1);
    (void)text_03f5(&s_menu_window, MENU_S_ACT_TOP);
    if (party)
        (void)text_03f5(&s_menu_window, MENU_S_ACT_ALLOC);
    (void)text_03f5(&s_menu_window, MENU_S_ACT_MID);
    (void)text_03f5(&s_menu_window, MENU_S_ACT_SHOW);
    if (!text_menu_begin(&s_menu_table, &s_menu_window, MENU_ID_ACTION,
                         &s_menu_state))
        return 0;
    s_menu_kind = LOOP_MENU_ACTION;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_window_id = (int)MENU_WINDOW_ACTION;
    s_menu_menu_id = (int)MENU_ID_ACTION;
    s_menu_frame_id = 1;
    s_menu_audit.action_party = party;
    s_menu_audit.action_rows = (int)rows;
    s_menu_audit.action_result = -1;
    s_menu_audit.action_name = NULL;
    s_menu_audit.action_unsupported = 0;
    s_menu_audit.action_menu_opens++;
    s_menu_audit.open_count++;
    menu_sync_audit();
    return 1;
}

/* --- M5.3c Allocate (0800:4D57) + Inspect Character (0800:378D) --------
 * All strings below are byte-verified from original/exe/UNBTECH.exe at
 * DS offset + 0x3A1B0 (file offsets in the comments). */
static const char MI_S_Q_MECH[] =
    "You can inspect a man or a 'Mech.  Do you want to inspect a 'Mech?"; /* DS:06FF file 0x3A8AF */
static const char MI_S_MECH_PROMPT[] = "Examine which 'Mech?\r"; /* DS:0742 */
static const char MI_S_CHAR_PROMPT[] = "Examine which character?\r"; /* DS:0758 */
static const char MI_S_CHAR_LABELS1[] =
    "Name  :\rWeapon:\rArmor :\r\rHealth:\r\r\r\r\r\r\rSkills:\r\r"; /* DS:0772 */
static const char MI_S_CHAR_LABELS2[] =
    "Bow & Blade\rPistol\rRifle\rGunnery\rPiloting\rTech\rMedical\r\r"
    "MedKit:\t\x0c" "Mapper:\rField Surgery Kit:"; /* DS:07A3 (0x09 0x0C) */
static const char MI_S_TELL[] =
    "You don't like the way he's acting.  He makes you uneasy."; /* DS:07FF */
static const char MI_S_ARMOR_LABEL[] = "Armor "; /* DS:0839 */
static const char MI_S_ARMOR_OK[] = "has not been injured."; /* DS:0840 */
static const char MI_S_ARMOR_LOST[] = "has lost "; /* DS:0856 */
static const char MI_S_ARMOR_ALL[] = "all"; /* DS:0860 */
static const char MI_S_ARMOR_OF[] = " of its "; /* DS:0864 */
static const char MI_S_ARMOR_PTS[] = " protective points."; /* DS:086D */
static const char MI_S_YES[] = "Yes"; /* DS:0881/0888/088F */
static const char MI_S_NO[] = "No";   /* DS:0885/088C/0893 */
static const char MI_S_ALLOC_DANGER[] =
    "It would be dangerous to dismount so close to a populated area."; /* DS:0ACE */

static const char MI_S_DETAIL_HEADER[] =
    "Type :\rTons :\rPilot:\rRider:\r\rArmament   Loc"; /* DS:127E */
static const char MI_S_NONE[] = "None"; /* DS:12AA */
static const char MI_S_UNKNOWN[] = "Unknown\rUnknown"; /* DS:12AF */
static const char MI_S_ACTUATORS[] = "Actuators"; /* DS:12D6 */
static const char MI_S_ACT_LABELS[] =
    "Left Leg\rRight Leg\rLeft Arm\rRight Arm"; /* DS:12E0 */
static const char *const MI_S_ACT_STATE[3] = { " OK", "Hit", "Gone" };
static const char *const MI_S_LOC[8] = {
    "LA", "LT", "RA", "RT", "LL", "RL", "CT", "H" /* DS:12BF.. */
};
static const char *const MI_S_SKILL[5] = {
    "Unskilled", "Amateur", "Adequate", "Good", "Excellent" /* DS:0194 */
};
/* DS:2E0C far-pointer table (0x2BB4..0x2CC5): 1631:02E4 health phrase,
 * indexed by (s8)C623 / (s8)C615. */
static const char *const MI_S_HEALTH[11] = {
    " looks like Death himself.",
    " amazingly, is still standing.",
    " can't take another hit.",
    " is bleeding pretty hard.",
    " has definitely been injured.",
    " is grimacing in pain.",
    " is showing some wear and tear.",
    " could use some bandages.",
    " is starting to get mad.",
    " is just getting warmed up.",
    " is the picture of health."
};
/* DS:131C / DS:1332 / DS:1306 (verified fixture tables). */
static const u16 MI_ARMOR_X[11] = {
    248u, 208u, 224u, 192u, 192u, 136u, 176u, 160u, 272u, 288u, 304u
};
static const u16 MI_ARMOR_Y[11] = {
    87u, 55u, 151u, 31u, 71u, 87u, 55u, 151u, 135u, 143u, 135u
};
static const u16 MI_AUX_OFF[11] = {
    0x1Cu, 0x1Du, 0x1Eu, 0x1Fu, 0x20u, 0x21u, 0x22u, 0x23u, 0u, 0u, 0u
};

/* 2867: set window cursor / fg 0F, then 03F5 the value at (x,y). */
static void mi_print_at(u16 x, u16 y, u8 fg, const u8 *s, size_t n)
{
    s_menu_window.cur_x = x;
    s_menu_window.cur_y = y;
    s_menu_window.fg = fg;
    if (s != NULL && n != 0u)
        (void)text_03f5_len(&s_menu_window, s, n);
}

/* 1F3D:0053 (207F:3BB6 signed 16-bit decimal) at the current window cursor. */
static void mi_print_num16(s16 v)
{
    char num[16];
    size_t n = bld_format_num16(num, sizeof num, (u16)v, 10u);
    if (n != 0u)
        (void)text_03f5_len(&s_menu_window, (const u8 *)num, n);
}

/* 1F3D:01FB inclusive filled rect (shared chunky helper). */
static void mi_fill_rect(int x1, int y1, int x2, int y2, u8 color)
{
    world_panel_fill_rect(g_fb, SCREEN_W, SCREEN_H, x1, y1, x2, y2, color);
}

/* 0DAB:174C armour/aux (and heat) bar: bottom aux colour 4/2 then upper
 * armour colour 2/1, exact heights, stacked without gap. The y==0xB7 heat
 * blink timer (1218/121A/121C) and palette cycling are HARNESS/OPEN: the
 * bar is drawn once with the steady colours (heat bottom aux colour4). */
static void mi_draw_174c(int x, int y, int armor, int aux)
{
    int cy = y;
    if (aux != 0) {
        u8 c = (g.w4FBA == 0u) ? 2u : 4u;
        int top = cy;
        if (aux > 1)
            top = cy - aux + 1;
        mi_fill_rect(x, top, x + 5, cy, c);
        cy = top - 1;
    }
    if (armor != 0) {
        u8 c = (g.w4FBA == 0u) ? 1u : 2u;
        int top = cy;
        if (armor > 1)
            top = cy - armor + 1;
        mi_fill_rect(x, top, x + 5, cy, c);
    }
}

/* 0DAB:1858: count 3x3-px cells, 5 per row, switching from colour 2 (1 on
 * CGA) to colour 4 (2 on CGA) at idx == fill. */
static void mi_draw_1858(int x, int y, int count, int fill)
{
    int idx;
    int cx = x, cy = y;
    u8 color = (g.w4FBA == 0u) ? 1u : 2u;
    for (idx = 0; idx < count; idx++) {
        if (idx == 5) {
            cx -= 5;
            cy += 1;
        }
        if (idx == fill)
            color = (g.w4FBA == 0u) ? 2u : 4u;
        mi_fill_rect((cx << 3) + 2, (cy << 3) + 3,
                     (cx << 3) + 4, (cy << 3) + 5, color);
        cx++;
    }
}

static const char *mi_loc_name(int prop_index)
{
    if (prop_index >= 0x55)
        return MI_S_LOC[7];
    if (prop_index >= 0x53)
        return MI_S_LOC[6];
    if (prop_index >= 0x51)
        return MI_S_LOC[5];
    if (prop_index >= 0x4F)
        return MI_S_LOC[4];
    if (prop_index >= 0x48)
        return MI_S_LOC[3];
    if (prop_index >= 0x41)
        return MI_S_LOC[2];
    if (prop_index >= 0x3A)
        return MI_S_LOC[1];
    return MI_S_LOC[0];
}

/* BTSTATS.CMP background for 0DAB:1AFE (load-once [5454]:4594; 063B/049D
 * decode shared with training.c). Missing/invalid data leaves black. */
static int mi_load_bg(void)
{
    static u8 raw[0x8000];
    u8 nib[ASSET_FULL];
    size_t len = 0;
    if (s_inspect_bg_loaded)
        return s_inspect_bg_ok;
    s_inspect_bg_loaded = 1;
    s_inspect_bg_ok = 0;
    memset(s_inspect_bg, 0, sizeof s_inspect_bg);
    if (!world_read_file("original/cmp/BTSTATS.CMP", raw, sizeof raw, &len))
        return 0;
    if (!render_icn_load(raw, len, nib))
        return 0;
    scene_unpack(nib, s_inspect_bg);
    s_inspect_bg_ok = 1;
    return 1;
}

/* Gate: [53C8]:0x7A4..0x7AC (1DE9 block codes) bit7 scan (bx=0..8). */
static int mi_allocate_gate(u8 codes[9])
{
    const u8 *src = loop_world_block_codes();
    int i, pass = 1;
    for (i = 0; i < 9; i++) {
        codes[i] = src ? src[i] : 0u;
        if ((codes[i] & 0x80u) != 0u)
            pass = 0;
    }
    return pass;
}

/* 0DAB:1AFE detail view into g_fb + LoopInspectDetail snapshot. */
static void mi_render_mech_detail(BldState *bs, unsigned slot)
{
    const u8 *story;
    char dec[16];
    size_t n, len;
    int i, y, p;
    int user_slot = (int)slot;

    if (!bs)
        return;
    if (slot >= BLD_STORY_CAP)
        slot = 0;
    story = bs->room.story[slot];
    memset(&s_inspect_detail, 0, sizeof s_inspect_detail);
    s_inspect_detail.valid = 1;
    s_inspect_detail.slot = user_slot;
    s_inspect_detail.pilot_id = -1;
    s_inspect_detail.rider_id = -1;

    /* 1AFE prefix: 1E56:0281(4); 0388. */
    menu_ensure_table();
    (void)text_window_select(&s_menu_table, &s_menu_window, 4u);
    text_window_clear(&s_menu_window);
    s_menu_audit.inspect_clear_calls++;
    s_menu_window_id = 4;
    s_menu_menu_id = -1;
    s_menu_frame_id = -1;

    s_inspect_detail.bg_ok = mi_load_bg();
    memcpy(g_fb, s_inspect_bg, sizeof s_inspect_bg);

    /* Header DS:127E at (0,0) fg 0F. */
    (void)font_draw_00d5(0, 0, 0x0F, 0x00,
                         (const u8 *)MI_S_DETAIL_HEADER,
                         sizeof MI_S_DETAIL_HEADER - 1u);

    /* Unit name: copy NUL-terminated story name, draw at (6,0) fg 0E. */
    len = 0;
    while (len < BLD_STORY_STRIDE && story[len] != 0u &&
           len + 1u < sizeof s_inspect_detail.name)
        len++;
    memcpy(s_inspect_detail.name, story, len);
    s_inspect_detail.name[len] = '\0';
    (void)font_draw_00d5(6, 0, 0x0E, 0x00, (const u8 *)s_inspect_detail.name,
                         len);

    /* Tons: story +0x10 unsigned decimal at (6,1) fg 0E. */
    s_inspect_detail.tons = (int)story[0x10];
    n = (size_t)snprintf(dec, sizeof dec, "%u",
                         (unsigned)s_inspect_detail.tons);
    (void)font_draw_00d5(6, 1, 0x0E, 0x00, (const u8 *)dec, n);

    /* Pilot / Rider: slot < 4 uses roster links story+0x79/+0x7A. */
    if (slot < 4u) {
        u8 pidx = story[0x79];
        const char *pn = NULL;
        if (pidx < BLD_UNIT_CAP) {
            s_inspect_detail.pilot_id =
                (int)(s8)bs->units[(size_t)pidx * BLD_UNIT_STRIDE];
            pn = world_panel_pilot_name(s_inspect_detail.pilot_id);
        }
        if (pn != NULL) {
            snprintf(s_inspect_detail.pilot, sizeof s_inspect_detail.pilot,
                     "%s", pn);
            (void)font_draw_00d5(6, 2, 0x02, 0x00, (const u8 *)pn,
                                 strlen(pn));
        }
        if (story[0x7A] == 0xFFu) {
            snprintf(s_inspect_detail.rider, sizeof s_inspect_detail.rider,
                     "%s", MI_S_NONE);
            (void)font_draw_00d5(6, 3, 0x03, 0x00,
                                 (const u8 *)s_inspect_detail.rider,
                                 strlen(s_inspect_detail.rider));
        } else if (story[0x7A] < BLD_UNIT_CAP) {
            const char *rn;
            s_inspect_detail.rider_id =
                (int)(s8)bs->units[(size_t)story[0x7A] * BLD_UNIT_STRIDE];
            rn = world_panel_pilot_name(s_inspect_detail.rider_id);
            if (rn != NULL) {
                snprintf(s_inspect_detail.rider,
                         sizeof s_inspect_detail.rider, "%s", rn);
                (void)font_draw_00d5(6, 3, 0x03, 0x00, (const u8 *)rn,
                                     strlen(rn));
            }
        }
    } else {
        snprintf(s_inspect_detail.pilot, sizeof s_inspect_detail.pilot,
                 "Unknown");
        snprintf(s_inspect_detail.rider, sizeof s_inspect_detail.rider,
                 "Unknown");
        (void)font_draw_00d5(6, 2, 0x02, 0x00,
                             (const u8 *)MI_S_UNKNOWN,
                             sizeof MI_S_UNKNOWN - 1u);
    }

    /* 3 skill bars: fills 3-C799, 2-C79A, 2-C79B at x=0x25 y=0..2. */
    for (i = 0; i < 3; i++) {
        int count = (i == 0) ? 3 : 2;
        s_inspect_detail.story_skill[i] = story[0x75 + i];
        s_inspect_detail.skill_bar_count[i] = count;
        s_inspect_detail.skill_bar_fill[i] =
            count - (int)s_inspect_detail.story_skill[i];
        mi_draw_1858(0x25, i, count, s_inspect_detail.skill_bar_fill[i]);
    }

    /* Armament bar: fill = story+0x26 + count(story[0x33..0x55]==0x22). */
    s_inspect_detail.arm_fill = (int)story[0x26];
    for (p = 0x33; p <= 0x55; p++) {
        if (story[p] == 0x22u)
            s_inspect_detail.arm_fill++;
    }
    mi_draw_1858(0x22, 6, 10, s_inspect_detail.arm_fill);

    /* Armament rows y=6+: val=raw&0x7F in 0x10..0x20; name idx = val-1. */
    y = 6;
    for (p = 0x33; p <= 0x55; p++) {
        u8 raw = story[p];
        int v = (int)(raw & 0x7Fu);
        if (v < 0x10 || v > 0x20)
            continue;
        {
            u8 fg = (g.w4FBA == 0u) ? 1u : 0x0Eu;
            const char *wn;
            const char *loc = mi_loc_name(p);
            if ((raw & 0x80u) != 0u)
                fg = (g.w4FBA == 0u) ? 2u : 8u;
            wn = battle_weapon_name(v - 1);
            if (wn != NULL)
                (void)font_draw_00d5(0, (u16)y, fg, 0x00,
                                     (const u8 *)wn, strlen(wn));
            (void)font_draw_00d5(0x0B, (u16)y, fg, 0x00,
                                 (const u8 *)loc, strlen(loc));
            if (s_inspect_detail.arm_count < LOOP_INSPECT_ARMS_MAX) {
                LoopInspectArm *a =
                    &s_inspect_detail.arms[s_inspect_detail.arm_count++];
                a->prop_index = p;
                a->raw = raw;
                a->weapon_id = v;
                a->weapon = wn;
                a->loc = loc;
                a->fg = fg;
                a->row = y;
            }
            y++;
        }
    }

    /* Actuators block: header (0,0x14) + labels rows 0x14..0x17; conditions
     * at x=0x0A. Legs: low nibble vs 0xF/0; arms: high nibble vs story
     * +0x69/+0x6A high nibble. */
    (void)font_draw_00d5(0, 0x13, 0x0F, 0x00,
                         (const u8 *)MI_S_ACTUATORS,
                         sizeof MI_S_ACTUATORS - 1u);
    (void)font_draw_00d5(0, 0x14, 0x0F, 0x00,
                         (const u8 *)MI_S_ACT_LABELS,
                         sizeof MI_S_ACT_LABELS - 1u);
    for (i = 0; i < 4; i++) {
        u8 val, mx;
        int state;
        u8 fg;
        if (i < 2) {
            val = (u8)(story[0x24 + i] & 0x0Fu);
            mx = 0x0Fu;
            state = (val == mx) ? 0 : (val == 0u ? 2 : 1);
        } else {
            val = (u8)((story[0x24 + (i - 2)] & 0xF0u) >> 4);
            mx = (u8)((story[0x69 + (i - 2)] & 0xF0u) >> 4);
            state = (val == mx) ? 0 : (val == 0u ? 2 : 1);
        }
        s_inspect_detail.actuator_nibble[i] = val;
        s_inspect_detail.actuator_max[i] = mx;
        s_inspect_detail.actuator_state[i] = state;
        fg = (state == 2)
                 ? ((g.w4FBA == 0u) ? 2u : 8u)
                 : 0x0Fu;
        (void)font_draw_00d5(0x0A, (u16)(0x14 + i), fg, 0x00,
                             (const u8 *)MI_S_ACT_STATE[state],
                             strlen(MI_S_ACT_STATE[state]));
    }

    /* 11 location bars: armor story+0x11+i, aux via DS:1306 table. */
    for (i = 0; i < 11; i++) {
        u8 aux = 0;
        if (MI_AUX_OFF[i] != 0u)
            aux = story[MI_AUX_OFF[i]];
        s_inspect_detail.armor[i] = story[0x11 + i];
        s_inspect_detail.aux[i] = aux;
        mi_draw_174c((int)MI_ARMOR_X[i], (int)MI_ARMOR_Y[i],
                     (int)s_inspect_detail.armor[i], (int)aux);
    }

    /* Heat bar: signed clamp 0..0x1E of [5458]:slot+0x6E (BldState.heat). */
    {
        int heat = (int)(s8)bs->heat[slot];
        if (heat < 0)
            heat = 0;
        if (heat > 0x1E)
            heat = 0x1E;
        bs->heat[slot] = (u8)heat;
        s_inspect_detail.heat = heat;
        mi_draw_174c(0x100, 0xB7, 0x1E - heat, heat);
    }

    s_menu_window.fg = 0x0F;
    s_menu_kind = LOOP_MENU_INSPECT_MECH_DETAIL;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_window_id = 4;
    s_menu_menu_id = -1;
    s_menu_frame_id = -1;
    s_menu_audit.inspect_detail_opens++;
    s_menu_audit.inspect_stage = LOOP_INSPECT_MECH_DETAIL;
    s_menu_audit.open_count++;
    menu_sync_audit();
}

/* 1467:0B98 interactive party-mech picker for 378D (menu 0x17). */
static void mi_begin_mech(BldState *bs)
{
    u8 list[BLD_ACTIVE_STORY];
    unsigned count, i;

    text_window_clear(&s_menu_window);   /* 1E56:0388 */
    s_menu_audit.inspect_clear_calls++;
    (void)text_03f5_len(&s_menu_window, (const u8 *)MI_S_MECH_PROMPT,
                        sizeof MI_S_MECH_PROMPT - 1u);
    bs->text_y = s_menu_window.cur_y;    /* [374E] after the trailing CR */
    bs->menu17_top = bs->text_y;
    count = bld_party_menu_candidates(bs, list);
    bs->room.cur_story = count ? list[0] : 0u;
    for (i = 0; i < count; i++) {
        unsigned slot = list[i];
        const u8 *s = bs->room.story[slot];
        size_t len = 0;
        bs->room.cur_story = (u16)slot;
        while (len < BLD_STORY_STRIDE && s[len] != 0u)
            len++;
        (void)text_03f5_len(&s_menu_window, s, len);
        (void)text_03f5_len(&s_menu_window, (const u8 *)"\r", 1u);
    }
    bs->text_y = s_menu_window.cur_y;
    bs->menu17_rows = (u16)count;
    bs->menu_sel[0x17] = 0u;
    bs->menu17_top = 1u;                 /* 0B98 tail sets top=1 */
    (void)text_menu_set_top(&s_menu_table, 0x17u, bs->menu17_top);
    (void)text_menu_set_rows(&s_menu_table, 0x17u, bs->menu17_rows);
    (void)text_menu_set_selection(&s_menu_table, 0x17u, bs->menu_sel[0x17]);
    if (!text_menu_begin(&s_menu_table, &s_menu_window, 0x17u,
                         &s_menu_state)) {
        menu_close_repaint();
        return;
    }
    s_menu_kind = LOOP_MENU_INSPECT_MECH;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_window_id = 6;
    s_menu_menu_id = 0x17;
    s_menu_frame_id = 0;
    s_menu_audit.inspect_mech_opens++;
    s_menu_audit.inspect_stage = LOOP_INSPECT_MECH_LIST;
    s_menu_audit.open_count++;
    menu_sync_audit();
}

static unsigned mi_char_list(const BldState *bs, u8 list[BLD_ACTIVE_UNITS])
{
    unsigned i, n = 0;
    memset(list, 0, BLD_ACTIVE_UNITS);
    if (!bs)
        return 0;
    for (i = 0; i < BLD_ACTIVE_UNITS; i++) {
        if (bs->units[(size_t)i * BLD_UNIT_STRIDE] != BLD_UNIT_EMPTY)
            list[n++] = (u8)i;
    }
    return n;
}

/* 0800:378D character status screen (clear, DS:0772/07A3, 2867 fields,
 * 1631:02E4 health phrase, armor paragraph / traitor tell, skills, flags). */
static void mi_show_char(BldState *bs, unsigned slot)
{
    const u8 *rec;
    int pid, wid, atype;
    const char *pname, *wname, *aname;
    int hmax, health, tier;
    int i;

    if (!bs)
        return;
    if (slot >= BLD_ACTIVE_UNITS)
        slot = 0;
    rec = bs->units + (size_t)slot * BLD_UNIT_STRIDE;
    memset(&s_inspect_char, 0, sizeof s_inspect_char);
    s_inspect_char.valid = 1;
    s_inspect_char.slot = (int)slot;

    /* 1E56:0388; 0800:28A2 fg = 0x0A (1 on CGA); DS:0772 then DS:07A3. */
    text_window_clear(&s_menu_window);
    s_menu_audit.inspect_clear_calls++;
    s_menu_window.fg = (g.w4FBA == 0u) ? 0x01u : 0x0Au;
    (void)text_03f5_len(&s_menu_window, (const u8 *)MI_S_CHAR_LABELS1,
                        sizeof MI_S_CHAR_LABELS1 - 1u);
    (void)text_03f5_len(&s_menu_window, (const u8 *)MI_S_CHAR_LABELS2,
                        sizeof MI_S_CHAR_LABELS2 - 1u);

    /* Name (8,0) fg 0F: pilot id units[slot].byte0 -> DS:01CA. */
    pid = (int)(s8)rec[0];
    s_inspect_char.pilot_id = pid;
    pname = world_panel_pilot_name(pid);
    if (pname != NULL) {
        snprintf(s_inspect_char.name, sizeof s_inspect_char.name, "%s", pname);
        mi_print_at(8, 0, 0x0F, (const u8 *)pname, strlen(pname));
    } else {
        mi_print_at(8, 0, 0x0F, NULL, 0u);
    }

    /* Weapon (8,1) fg 0F: signed units[slot].+0x0B -> DS:2ED8 + 0x11*id. */
    wid = (int)(s8)rec[0x0B];
    s_inspect_char.weapon_id = wid;
    wname = battle_weapon_name(wid);
    if (wname != NULL) {
        snprintf(s_inspect_char.weapon, sizeof s_inspect_char.weapon, "%s",
                 wname);
        mi_print_at(8, 1, 0x0F, (const u8 *)wname, strlen(wname));
    } else {
        mi_print_at(8, 1, 0x0F, NULL, 0u);
    }

    /* Armor type (8,2) fg 0F: signed units[slot].+0x0D -> DS:4E8A. */
    atype = (int)(s8)rec[0x0D];
    s_inspect_char.armor_type = atype;
    aname = battle_armor_type_name(atype);
    if (aname != NULL) {
        snprintf(s_inspect_char.armor_name,
                 sizeof s_inspect_char.armor_name, "%s", aname);
        mi_print_at(8, 2, 0x0F, (const u8 *)aname, strlen(aname));
    } else {
        mi_print_at(8, 2, 0x0F, NULL, 0u);
    }

    /* Pilot again at (0,4) fg 0F, then 1631:02E4 health phrase continues at
     * the current cursor: (s8)C623 / (s8)C615 -> DS:2E0C far-pointer table. */
    if (pname != NULL)
        mi_print_at(0, 4, 0x0F, (const u8 *)pname, strlen(pname));
    else
        mi_print_at(0, 4, 0x0F, NULL, 0u);
    hmax = (int)(s8)rec[0x01];
    health = (int)(s8)rec[0x0F];
    s_inspect_char.health = health;
    s_inspect_char.health_max = hmax;
    tier = (hmax != 0) ? (health / hmax) : 0;
    s_inspect_char.health_tier = tier;
    if (tier >= 0 && tier < 11) {
        const char *ht = MI_S_HEALTH[tier];
        snprintf(s_inspect_char.health_text,
                 sizeof s_inspect_char.health_text, "%s", ht);
        (void)text_03f5_len(&s_menu_window, (const u8 *)ht, strlen(ht));
    }

    /* Traitor tell: D333 (state[0x27]) != 0 && D331 (state[0x25]) == slot;
     * prints DS:07FF at (0,8) fg 0E, 1F3D:086A delay, 374A=1, and skips the
     * armour paragraph. */
    if (bs->state[0x27] != 0u &&
        (int)(s8)bs->state[0x25] == (int)slot) {
        s_inspect_char.traitor_tell = 1;
        mi_print_at(0, 8, 0x0E, (const u8 *)MI_S_TELL,
                    sizeof MI_S_TELL - 1u);
        s_menu_window.fg = 0x0F;
        s_menu_audit.inspect_delays++;
        s_inspect_char.delay_count++;
        bs->ui_53ec_374a = 1u;
        s_menu_audit.inspect_traitor_tells++;
    } else if (atype != 0) {
        int amax = battle_armor_type_max(atype);
        int cur = (int)(s8)rec[0x0E];
        int diff = amax - cur;
        s_inspect_char.armor_max = amax;
        s_inspect_char.armor_cur = cur;
        s_inspect_char.armor_diff = diff;
        mi_print_at(0, 8, 0x0F, (const u8 *)MI_S_ARMOR_LABEL,
                    sizeof MI_S_ARMOR_LABEL - 1u);
        if (diff == 0) {
            s_inspect_char.armor_status = 1;
            (void)text_03f5_len(&s_menu_window,
                                (const u8 *)MI_S_ARMOR_OK,
                                sizeof MI_S_ARMOR_OK - 1u);
        } else {
            (void)text_03f5_len(&s_menu_window,
                                (const u8 *)MI_S_ARMOR_LOST,
                                sizeof MI_S_ARMOR_LOST - 1u);
            if (cur == 0) {
                s_inspect_char.armor_status = 2;
                (void)text_03f5_len(&s_menu_window,
                                    (const u8 *)MI_S_ARMOR_ALL,
                                    sizeof MI_S_ARMOR_ALL - 1u);
            } else {
                s_inspect_char.armor_status = 3;
                s_menu_window.fg = (g.w4FBA == 0u) ? 0x01u : 0x0Au;
                mi_print_num16((s16)diff);
                s_menu_window.fg = 0x0F;
            }
            (void)text_03f5_len(&s_menu_window,
                                (const u8 *)MI_S_ARMOR_OF,
                                sizeof MI_S_ARMOR_OF - 1u);
            mi_print_num16((s16)amax);
            (void)text_03f5_len(&s_menu_window,
                                (const u8 *)MI_S_ARMOR_PTS,
                                sizeof MI_S_ARMOR_PTS - 1u);
        }
    }

    /* 7 skills: (s16)(s8)C618[slot*0x11+i] -> upper clamp 4; 2867 name at
     * (0x0C, 0x0D+i) fg 0F (DS:0194 Unskilled..Excellent). */
    for (i = 0; i < LOOP_INSPECT_SKILLS; i++) {
        u8 raw = rec[4 + i];
        int val = (int)(s8)raw;
        int lvl = val;
        s_inspect_char.skills[i] = raw;
        if (lvl > 4)
            lvl = 4;
        if (lvl < 0) {
            s_inspect_char.skill_level[i] = -1;
            s_inspect_char.skill_name[i] = NULL;
            continue;
        }
        s_inspect_char.skill_level[i] = lvl;
        s_inspect_char.skill_name[i] = MI_S_SKILL[lvl];
        mi_print_at(0x0C, (u16)(0x0D + i), 0x0F,
                    (const u8 *)MI_S_SKILL[lvl], strlen(MI_S_SKILL[lvl]));
    }

    /* MedKit/Mapper/Field Surgery Kit flags. */
    s_inspect_char.medkit = bs->training_complete != 0u;
    s_inspect_char.mapper = bs->state[0x31] != 0u;
    s_inspect_char.field_surgery = bs->milestone != 0u;
    mi_print_at(8, 0x15, 0x0F,
                (const u8 *)(s_inspect_char.medkit ? MI_S_YES : MI_S_NO),
                strlen(s_inspect_char.medkit ? MI_S_YES : MI_S_NO));
    mi_print_at(0x14, 0x15, 0x0F,
                (const u8 *)(s_inspect_char.mapper ? MI_S_YES : MI_S_NO),
                strlen(s_inspect_char.mapper ? MI_S_YES : MI_S_NO));
    mi_print_at(0x13, 0x16, 0x0F,
                (const u8 *)(s_inspect_char.field_surgery ? MI_S_YES
                                                         : MI_S_NO),
                strlen(s_inspect_char.field_surgery ? MI_S_YES : MI_S_NO));

    /* Tail 1F3D:086A delay (counted) + 1F3D:0259 any-key state. */
    s_menu_audit.inspect_delays++;
    s_inspect_char.delay_count++;
    s_menu_kind = LOOP_MENU_INSPECT_CHAR_DETAIL;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_window_id = 6;
    s_menu_menu_id = -1;
    s_menu_frame_id = 0;
    s_menu_audit.inspect_char_detail_opens++;
    s_menu_audit.inspect_stage = LOOP_INSPECT_CHAR_DETAIL;
    s_menu_audit.open_count++;
    menu_sync_audit();
}

/* 378D character phase: 1CD3:000E count -> optional DS:0758 prompt +
 * 1CD3:000D picker -> slot0 or picked slot -> status screen. */
static void mi_begin_char(BldState *bs)
{
    (void)bld_dispatch_state(NULL, 0x0Eu, bs);   /* D31A = slots 1..7 count */
    if (bs->state[BLD_STATE_31A] != 0u) {
        u8 list[BLD_ACTIVE_UNITS];
        unsigned n, i;
        text_window_clear(&s_menu_window);
        s_menu_audit.inspect_clear_calls++;
        (void)text_03f5_len(&s_menu_window, (const u8 *)MI_S_CHAR_PROMPT,
                            sizeof MI_S_CHAR_PROMPT - 1u);
        bs->text_y = s_menu_window.cur_y;
        bs->menu17_top = bs->text_y;
        bs->menu17_rows =
            (u16)((s16)(s8)bs->state[BLD_STATE_31A] + 1);
        bs->menu_sel[0x17] = 0u;
        n = mi_char_list(bs, list);
        for (i = 0; i < n; i++) {
            const char *pn = world_panel_pilot_name(
                (int)(s8)bs->units[(size_t)list[i] * BLD_UNIT_STRIDE]);
            if (pn != NULL)
                (void)text_03f5_len(&s_menu_window, (const u8 *)pn,
                                    strlen(pn));
            (void)text_03f5_len(&s_menu_window, (const u8 *)"\r", 1u);
        }
        bs->text_y = s_menu_window.cur_y;
        (void)text_menu_set_top(&s_menu_table, 0x17u, bs->menu17_top);
        (void)text_menu_set_rows(&s_menu_table, 0x17u, bs->menu17_rows);
        (void)text_menu_set_selection(&s_menu_table, 0x17u,
                                      bs->menu_sel[0x17]);
        s_menu_audit.inspect_char_prompts++;
        if (!text_menu_begin(&s_menu_table, &s_menu_window, 0x17u,
                             &s_menu_state)) {
            menu_close_repaint();
            return;
        }
        s_menu_kind = LOOP_MENU_INSPECT_CHAR;
        s_menu_message = LOOP_MENU_MSG_NONE;
        s_menu_window_id = 6;
        s_menu_menu_id = 0x17;
        s_menu_frame_id = 0;
        s_menu_audit.inspect_char_roster_opens++;
        s_menu_audit.inspect_stage = LOOP_INSPECT_CHAR_ROSTER;
        s_menu_audit.open_count++;
        menu_sync_audit();
        return;
    }
    s_menu_audit.inspect_char_selected = 0;
    mi_show_char(bs, 0u);
}

static void mi_confirm_mech(int sel)
{
    BldState *bs = menu_bld();
    u8 list[BLD_ACTIVE_STORY];
    unsigned count = bld_party_menu_candidates(bs, list);
    unsigned slot;
    if (sel < 0 || (unsigned)sel >= count)
        sel = 0;
    slot = count ? list[sel] : 0u;
    bs->menu_sel[0x17] = (u16)sel;
    bs->menu17_top = 1u;
    bs->room.cur_story = (u16)slot;
    s_menu_audit.inspect_mech_selected = (int)slot;
    if (bs->heat[slot] != 0u)
        s_menu_audit.inspect_heat_zeroed++;
    bs->heat[slot] = 0u;               /* [53F0]:cur_story+0x6E = 0 */
    mi_render_mech_detail(bs, slot);
}

static void mi_confirm_char(int sel)
{
    BldState *bs = menu_bld();
    u8 list[BLD_ACTIVE_UNITS];
    unsigned slot;
    (void)mi_char_list(bs, list);
    if (sel < 0 || sel >= (int)BLD_ACTIVE_UNITS)
        sel = 0;
    slot = list[sel];                  /* list[8] initialized zero -> slot0 */
    bs->state[BLD_STATE_31A] = (u8)slot;
    bs->menu_sel[0x17] = (u16)sel;
    s_menu_audit.inspect_char_selected = (int)slot;
    mi_show_char(bs, slot);
}

/* 0800:378D entry (action row Inspect Character). */
static void menu_open_inspect(void)
{
    BldState *bs = menu_bld();
    s_menu_audit.inspect_calls++;
    if (!s_game_bld_valid) {
        s_menu_audit.inspect_stage = LOOP_INSPECT_NONE;
        menu_close_repaint();
        return;
    }
    menu_ensure_table();
    /* 1E56:0281(6); 0388; 1E56:0004(0). */
    (void)text_window_select(&s_menu_table, &s_menu_window, 6u);
    text_window_clear(&s_menu_window);
    s_menu_audit.inspect_clear_calls++;
    (void)text_frame_draw(&s_menu_table, &s_menu_window, 0u);
    s_menu_window_id = 6;
    s_menu_menu_id = -1;
    s_menu_frame_id = 0;
    /* 1CD3:0004(0x11) -> D31C count of story slots 0..3. */
    (void)bld_dispatch_state(NULL, 0x11u, bs);
    if (bs->state[BLD_STATE_31C] != 0u) {
        (void)text_03f5_len(&s_menu_window, (const u8 *)MI_S_Q_MECH,
                            sizeof MI_S_Q_MECH - 1u);
        (void)text_yesno_begin(&s_menu_window, 1, &s_menu_yesno);
        s_menu_kind = LOOP_MENU_INSPECT_PROMPT;
        s_menu_message = LOOP_MENU_MSG_NONE;
        s_menu_window_id = 6;
        s_menu_menu_id = -1;
        s_menu_frame_id = 0;
        s_menu_audit.inspect_prompt_opens++;
        s_menu_audit.inspect_prompt_answer = -1;
        s_menu_audit.inspect_stage = LOOP_INSPECT_PROMPT;
        s_menu_audit.open_count++;
        menu_sync_audit();
        return;
    }
    mi_begin_char(bs);
}

/* 0800:4D57 entry (action row Allocate men in 'Mechs). */
static void menu_open_allocate(void)
{
    BldState *bs = menu_bld();
    u8 codes[9];
    int i, pass;
    s_menu_audit.allocate_calls++;
    s_menu_audit.allocate_gate_checks++;
    pass = mi_allocate_gate(codes);
    s_menu_audit.allocate_gate_pass = pass;
    for (i = 0; i < 9; i++)
        s_menu_audit.allocate_gate_codes[i] = codes[i];
    if (!s_game_bld_valid) {
        menu_close_repaint();
        return;
    }
    if (pass) {
        /* 1467:0002(0), 0800:4CAC(1), 1E56:0388, return. */
        bld_assign_1467_0002(bs, 0u);
        s_menu_audit.allocate_1467_0002_calls++;
        s_menu_audit.allocate_1467_0002_arg = 0;
        (void)loop_world_panel_draw(&g, bs, 1);
        s_menu_audit.allocate_4cac_calls++;
        s_menu_audit.allocate_4cac_arg = 1;
        menu_ensure_table();
        (void)text_window_select(&s_menu_table, &s_menu_window, 4u);
        text_window_clear(&s_menu_window);
        s_menu_window_id = 4;
        s_menu_menu_id = -1;
        s_menu_frame_id = -1;
        s_menu_audit.allocate_clear_calls++;
        s_menu_audit.inspect_stage = LOOP_INSPECT_NONE;
        menu_close_repaint();
        return;
    }
    /* Fail: 1CD3:17C6 window7/clear/frame0; 1CD3:17EA DS:0ACE + 086A;
     * 1F3D:0259 any-key wait -> message state. */
    menu_ensure_table();
    (void)text_window_select(&s_menu_table, &s_menu_window, 7u);
    text_window_clear(&s_menu_window);
    (void)text_frame_draw(&s_menu_table, &s_menu_window, 0u);
    s_menu_window_id = 7;
    s_menu_menu_id = -1;
    s_menu_frame_id = 0;
    (void)text_03f5_len(&s_menu_window, (const u8 *)MI_S_ALLOC_DANGER,
                        sizeof MI_S_ALLOC_DANGER - 1u);
    s_menu_audit.allocate_delays++;
    s_menu_audit.allocate_refusals++;
    s_menu_audit.message_opens++;
    s_menu_audit.open_count++;
    s_menu_kind = LOOP_MENU_MESSAGE;
    s_menu_message = LOOP_MENU_MSG_ALLOCATE_DANGER;
    snprintf(s_menu_audit.message_text, sizeof s_menu_audit.message_text,
             "%s", MI_S_ALLOC_DANGER);
    menu_sync_audit();
}

/* --- M5.3d Show Overhead Map (0800:3D40 -> 0800:3FAE) -------------------
 * Exact control flow and decoded render subset:
 *   0800:3D40 (file 0x7140): [014C]=1; save cursor twice (working bp-4/6,
 *     originals bp-A/E); optional 135D:0327 when D346!=0; loop
 *     0800:3FAE(args original X/Y) -> 1E56:0D1D normalize key.
 *     SPACE(0x20) exits. Non-SPACE restores working cursor, applies arrow
 *     deltas (Up/PgUp/Home Y-0x2000 if Y>=0x2000; Down/PgDn/End Y+0x2000
 *     if Y<0xE000; Left/Home/End X-0x200 if X>=0x300; Right/PgUp/PgDn
 *     X+0x200 if X<0xD00) and stores working bp-4/6. Loop repeats only when
 *     bp-8==0, i.e. D346==0 && D310!=0; otherwise any key takes the exit
 *     path after applying the delta. Exit restores originals; if D346==0
 *     refreshes 3x3: 104E((X|Y)>>8 &0xFF), base-=0x11, for row/col 0..2
 *     if static cell table nonzero call 2DA8(cellByte,3*row+col); clear
 *     render-seg 9F3..9F5 to FF, 1DA8(1886); then 1314/18EF/051B/06C3/
 *     4CAC(1)/0388; [014C]=0; optional 135D:0327 if D346!=0.
 *   0800:3FAE (file 0x73AE): 1FBE clear; colBase = clamp(((A44B&0F00)>>8)-2,
 *     0,0xB); rowBase = clamp(((A44D&F000)>>8)-0x10,0,0xD0); fogBase =
 *     rowBase*8+colBase. D346!=0: copy 0x1080 from render seg 0x101D to
 *     0x644B, fill 0x3C0 at 0x244B with (D34E-0x30), 1F04(0x150).
 *     Else 3 bands (0,0x10,0x20) x 5 strips: 104E(colBase|(rowBase+band)),
 *     3x3 cell blocks (static cell table 2965:30; descriptor grids
 *     0x564..0x763 at DS:0x170; width/height tables; center cell writes
 *     sequential 0x90 fill bytes, others only bytes <0x90), 1DA8 if any
 *     cell in block, 1F04(0x14*band+8*strip), 17C5 strip advance (A44B
 *     |=0x7F -> page-change scroll/rebuild). Center cell (row=1,col=1):
 *     builds "MAP<cellByte>.MTP" via 3B68/3BB6/3B22, 28CC(1), extra
 *     28CC(2) for v==0/10/>=13, opens/reads header 0x21D then 0A70[v]
 *     tile bytes at render seg 0x644B + bp-1E (bp-1E starts 0x4000, adds
 *     0A70[v]). Then 24x40 fog-gated tile pass: tile=seg[244B+row*0x28+col],
 *     mask 0x80 sar/reload+inc fog index each 8 cols, row +=0x0B
 *     (5 consumed + 11 = 16-byte/128-bit visibility row); tile<0x90 ->
 *     TINYLAND cell [state:4588]+tile*0x20 via 275C; tile>=0x90 ->
 *     1F51(64-byte chunk at 644B+(tile-0x90)*0x40 -> nibble bytes via
 *     xlat table 215D -> 642B) + 0572(0x10 words nibble->4-plane in place)
 *     + 275C(246C:642B). Then direction glyph via 0971(start cursor,
 *     0x0A38,0x8038) when D346==0 && D33B!=0 && high-page !=0x8A:
 *     glyph r+1 at DS:0A8A/0A92[r], r=-1 empty. Black rect 01FB(0,0xC0,
 *     0x13F,0xC7,0); hint 00D5(x=0,y=0x18,fg0F,bg0): DS:09F7 if D346==0
 *     && D310!=0 else DS:0A16. Restore globals A44B/A44D = args; blink
 *     2x2 rect at ((A44B&0F00)>>8-colBase)*64+((A44B&0x7F)>>1),
 *     ((A44D&F000)>>8-rowBase)*4+((A44D&0x7F)>>1), guarded 0<=x<0x140,
 *     0<=y<0xC0, clamped x<=0x13E/y<=0xBF, colour 207F:0BC0()&0x0F.
 * HARNESS/OPEN: one 3FAE render per open/key (timed blink redraws and
 * 1F3D:002F/0006/3938 pacing collapsed); 135D:0327 table swap and D178&=
 * 0x7F target byte not stored (counted); DOS drive-select 207F:014C no-op;
 * missing MAPn.MTP error retry 2913 breaks instead of looping; TINYLAND
 * cells past 0x42 are HARNESS/OPEN (original heap overread); palette/animation
 * timing and exact capture-frame W3 remain OPEN. */

static const u8 OV_CELL_TABLE[256] = {
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x09u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x08u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x0Au, 0x00u, 0x00u, 0x00u, 0x0Du, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x03u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x07u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x04u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x05u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x06u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u
};

/* Stage one MTP cell into the 64K paint segment like 0800:2DA8's host read:
 * copy the file's raw tile bytes to 1DE9:101D and write the 0x90++ ramp into
 * block-grid cell cell_idx at 0x564+0x40*cell_idx+(header[2]<<3)+header[1].
 * Returns 1 when the MAP<map_num>.MTP file was read. */
static int world_stage_mtp_cell(u8 *seg, size_t seg_len, u8 map_num,
                                u8 cell_idx)
{
    static u8 raw[0x2000];
    char name[64];
    size_t n = 0;
    int sv = (int)(s8)map_num;
    int off, rows, cols;
    size_t copy;
    snprintf(name, sizeof name, "original/mtp/MAP%d.MTP", sv);
    if (!seg || !world_read_file(name, raw, sizeof raw, &n) ||
        n < WORLD_MTP_HEADER)
        return 0;
    copy = n - WORLD_MTP_HEADER;
    if (copy > 0x1000u)
        copy = 0x1000u;
    memcpy(seg + 0x101D, raw + WORLD_MTP_HEADER, copy);
    off = ((int)raw[2] << 3) + (int)raw[1];
    rows = (int)raw[4] >> 3;
    cols = (int)raw[3] >> 3;
    if (rows > 0 && cols > 0 && cell_idx < 9u) {
        (void)map_window_block_ramp(seg, seg_len,
                                    (u16)(MAP_WINDOW_CELLS_OFF +
                                          0x40u * (u16)cell_idx + (u16)off),
                                    (unsigned)rows, (unsigned)cols);
    }
    return 1;
}

/* Exact 0800:32B3/3D40 3x3 refresh on the paint segment.  The static cell
 * table 2965:30 / OV_CELL_TABLE maps page offsets to MAP<n>.MTP numbers;
 * fresh w=0xCC selects map 1 at centre cell 4 (matching 4DC7 2DA8(4,1)),
 * and GAME5's w=0xC2 selects map 5. */
static void world_refresh_block_window(u16 w)
{
    int row, col;
    int any = 0;
    map_window_104e(s_world_seg, sizeof s_world_seg, w);
    for (row = 0; row < 3; row++) {
        for (col = 0; col < 3; col++) {
            s16 si = (s16)(u16)((u16)(w - 0x11u) +
                                (u16)(row * 0x10) + (u16)col);
            u8 v;
            if (si < 0 || si >= 0x100)
                continue;
            v = OV_CELL_TABLE[(u16)si & 0xFFu];
            if (v != 0u) {
                any |= world_stage_mtp_cell(s_world_seg, sizeof s_world_seg,
                                            v, (u8)(3 * row + col));
            }
        }
    }
    (void)any;
    map_window_1886(s_world_seg, sizeof s_world_seg);
}

/* Runtime 2DA8 RNG: the world-map queue/scroll path draws from the shared
 * 3-byte game roller (207F:0BC0 over g), not a BldState private roller. */
static u8 world_runtime_2da8_rng(void *ctx)
{
    (void)ctx;
    return (u8)rng_draw();
}

/* 0800:218F queue drain: for each of the three exposed-cell queue slots
 * (9F3..9F5 cell index, 9F6..9F8 static-table index) look up the map number
 * in OV_CELL_TABLE; if nonzero call the full 0800:2DA8 body (MTP read,
 * runtime table copies, grid ramp, 8 stock-row draws) and 207F:1DA8
 * (1886 shadow), then clear the slot to FF. */
static void world_process_refresh_queue(BldState *bs)
{
    int k;
    for (k = 0; k < 3; k++) {
        u8 cell = s_world_seg[MAP_WINDOW_QUEUE_OFF + k];
        u8 mapnum;
        if (cell == 0xFFu)
            continue;
        mapnum = OV_CELL_TABLE[s_world_seg[MAP_WINDOW_QUEUE_OFF + 3 + k]];
        if (mapnum != 0u) {
            BldState local;
            BldState *st = bs;
            BldLink *saved_link;
            BldLink link;
            if (st == NULL) {
                bld_state_reset(&local);
                st = &local;
            }
            saved_link = st->link;
            memset(&link, 0, sizeof link);
            link.rng_next = world_runtime_2da8_rng;
            st->link = &link;
            bld_invoke_0800_2da8_host(st, mapnum, cell,
                                      &s_loop_2da8_host, NULL);
            st->link = saved_link;
            map_window_1886(s_world_seg, sizeof s_world_seg);
        }
        s_world_seg[MAP_WINDOW_QUEUE_OFF + k] = 0xFFu;
    }
}

/* Keep the parallel exact 1DE9 page (block codes/props model) equal to the
 * paint segment after cursor scrolling and 1314 updates. */
static void world_sync_exact_from_paint(void)
{
    if (!s_world_exact_ready)
        return;
    memcpy(s_world_exact_seg + 0x272, s_world_seg + 0x272,
           (size_t)(0xAFA - 0x272 + 1));
}

int loop_world_refresh_after_load(BldState *bs, GameState *gs)
{
    BldState tmp;
    u16 cell;
    s16 base;
    int row, col;
    if (!bs || !gs)
        return 0;
    if (bs->state[0x3A] != 0u)
        return 0;   /* 0800:343B D346!=0 -> 135D:0004 instead */
    (void)loop_world_exact_prepare();
    cell = (u16)(((u16)gs->cursor_x | (u16)gs->cursor_y) >> 8) & 0x00FFu;
    map_window_104e(s_world_exact_seg, sizeof s_world_exact_seg, cell);
    base = (s16)(u16)(cell - 0x0011u);
    /* Run the 3x3 2DA8 block on a mirror so the save-body fields the M5.3a
     * load pin checks (D390 rows/state) are not rewritten; the exact grid,
     * runtime MTP tables, latch and draw ledger are copied back below. */
    tmp = *bs;
    /* Keep the 32B3 refresh draw ledger off the shared game roller/event
     * sink on the mirror (M5.3a RNG/save pins; see loop.h). */
    tmp.link = NULL;
    tmp.event_sink = NULL;
    tmp.event_ctx = NULL;
    for (row = 0; row < 3; row++) {
        for (col = 0; col < 3; col++) {
            s16 si = (s16)(u16)(base + row * 0x10 + col);
            u8 v;
            if (si < 0 || si >= 0x100)
                continue;
            v = OV_CELL_TABLE[(u16)si & 0xFFu];
            if (v != 0u)
                bld_invoke_0800_2da8_host(&tmp, v, (u8)(3 * row + col),
                                          &s_loop_2da8_host, NULL);
        }
    }
    map_window_1886(s_world_exact_seg, sizeof s_world_exact_seg);
    map_window_rebuild_1314(s_world_exact_seg, sizeof s_world_exact_seg,
                            gs->cursor_x, gs->cursor_y);
    if (tmp.state[0x3A] == 0u && tmp.pos_3988 == 2u)
        (void)bld_invoke_0800_4621(&tmp, &s_loop_2da8_host, NULL);
    /* Copy back the runtime-only MTP tables, latch/w4fbc and audit. */
    memcpy(bs->npc_name, tmp.npc_name, sizeof bs->npc_name);
    memcpy(bs->bldg_name, tmp.bldg_name, sizeof bs->bldg_name);
    memcpy(bs->map4602, tmp.map4602, sizeof bs->map4602);
    memcpy(bs->pos_x_table, tmp.pos_x_table, sizeof bs->pos_x_table);
    memcpy(bs->pos_y_table, tmp.pos_y_table, sizeof bs->pos_y_table);
    memcpy(bs->alt_x_table, tmp.alt_x_table, sizeof bs->alt_x_table);
    memcpy(bs->alt_y_table, tmp.alt_y_table, sizeof bs->alt_y_table);
    memcpy(bs->pos_cell_lookup, tmp.pos_cell_lookup,
           sizeof bs->pos_cell_lookup);
    bs->w0150 = tmp.w0150;
    bs->w4fbc = tmp.w4fbc;
    bs->pos_3988 = tmp.pos_3988;
    bs->map2da8_calls = tmp.map2da8_calls;
    bs->map2da8_attempts = tmp.map2da8_attempts;
    bs->map2da8_loads = tmp.map2da8_loads;
    bs->map2da8_failures = tmp.map2da8_failures;
    bs->map2da8_grid_calls = tmp.map2da8_grid_calls;
    bs->map2da8_rng_draws = tmp.map2da8_rng_draws;
    bs->drive_select_calls = tmp.drive_select_calls;
    memcpy(bs->drive_select_count, tmp.drive_select_count,
           sizeof bs->drive_select_count);
    bs->drive_select_other = tmp.drive_select_other;
    bs->drive_select_last = tmp.drive_select_last;
    bs->icn_destruct_loads = tmp.icn_destruct_loads;
    bs->icn_restore_loads = tmp.icn_restore_loads;
    bs->icn_load_failures = tmp.icn_load_failures;
    bs->d1_2da8_calls = tmp.d1_2da8_calls;
    bs->map2da8_last_found = tmp.map2da8_last_found;
    bs->map2da8_last_map = tmp.map2da8_last_map;
    bs->map2da8_last_cell = tmp.map2da8_last_cell;
    bs->map2da8_last_width = tmp.map2da8_last_width;
    bs->map2da8_last_height = tmp.map2da8_last_height;
    memcpy(bs->map2da8_last_header, tmp.map2da8_last_header,
           sizeof bs->map2da8_last_header);
    memcpy(bs->map2da8_file, tmp.map2da8_file, sizeof bs->map2da8_file);
    return 1;
}

static const u8 OV_XOFF[14] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0};
static const u8 OV_YOFF[14] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0};
static const u8 OV_WIDTH[14] = {
    0x08u,0x08u,0x04u,0x04u,0x04u,0x04u,0x04u,0x04u,0x04u,0x04u,
    0x08u,0x01u,0x01u,0x00u
};
static const u8 OV_HEIGHT[14] = {
    0x08u,0x08u,0x04u,0x04u,0x04u,0x04u,0x04u,0x04u,0x04u,0x04u,
    0x08u,0x01u,0x01u,0x00u
};
static const u16 OV_DESC_OFF[9] = {
    0x0564u,0x05A4u,0x05E4u,0x0624u,0x0664u,0x06A4u,0x06E4u,0x0724u,
    0x0764u
};
static const u16 OV_LEN[13] = {
    0x1000u,0x1000u,0x0400u,0x0400u,0x0400u,0x0400u,0x0400u,
    0x0400u,0x0400u,0x0400u,0x1000u,0x0200u,0x0200u
};
static const u8 OV_LABEL_X[8] = { 0x14u,0x17u,0x17u,0x17u,0x14u,0x10u,0x10u,0x10u };
static const u8 OV_LABEL_Y[8] = { 0x08u,0x08u,0x0Cu,0x0Fu,0x0Fu,0x0Fu,0x0Cu,0x08u };
static const u8 OV_DIR16[16] = {
    0xFFu,0x06u,0x02u,0xFFu,0x04u,0x05u,0x03u,0xFFu,
    0x00u,0x07u,0x01u,0xFFu,0xFFu,0xFFu,0xFFu,0xFFu
};
static const u8 OV_HINT_LT[] = "Arrows to move, space to exit.";
static const u8 OV_HINT_GE[] = "Press any key to return to game.";

static u8 s_ov_tinyland[0x42u * 32u];
static int s_ov_tinyland_loaded;
static struct {
    int active;
    u16 work_x, work_y;
    u16 orig_x, orig_y;
    u16 temp_x, temp_y;
} s_overhead;

static u32 ov_fnv1a(const u8 *p, size_t n)
{
    u32 h = 2166136261u;
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static void ov_extract_tinyland(const u8 *decoded, int count, u8 *cells)
{
    int cell, row, bit, plane;
    for (cell = 0; cell < count; cell++) {
        unsigned cx = (unsigned)cell % 40u;
        unsigned cy = (unsigned)cell / 40u;
        for (row = 0; row < 8; row++) {
            u8 row_bytes[4] = { 0, 0, 0, 0 };
            for (bit = 0; bit < 8; bit++) {
                unsigned x = cx * 8u + (unsigned)bit;
                unsigned y = cy * 8u + (unsigned)row;
                u8 packed = decoded[y * 160u + (x / 2u)];
                u8 color = (u8)((x & 1u) ? (packed & 0x0Fu) : (packed >> 4));
                for (plane = 0; plane < 4; plane++)
                    if (color & (u8)(1u << plane))
                        row_bytes[plane] |= (u8)(0x80u >> bit);
            }
            memcpy(cells + (size_t)cell * 32u + (size_t)row * 4u,
                   row_bytes, 4u);
        }
    }
}

static void ov_load_tinyland(void)
{
    static u8 raw[0x8000];
    static u8 nib[ASSET_FULL];
    size_t len = 0;
    if (s_ov_tinyland_loaded)
        return;
    s_ov_tinyland_loaded = 1;
    memset(s_ov_tinyland, 0, sizeof s_ov_tinyland);
    if (world_read_file("original/cmp/TINYLAND.CMP", raw, sizeof raw, &len) &&
        render_icn_load(raw, len, nib))
        ov_extract_tinyland(nib, 0x42, s_ov_tinyland);
}

static void ov_prepare_seg(void)
{
    if (s_world_loaded) {
        if (!s_world_render_inited)
            (void)loop_world_render_init();
    } else {
        memset(s_world_seg, 0, sizeof s_world_seg);
    }
}

static void ov_1f04(u8 *seg, u16 arg)
{
    u16 di = (u16)(0x244Bu + arg);
    u16 si = 0x0664u;
    u16 bx = 0x0424u;
    int r, c;
    s_menu_audit.overhead_1f04_calls++;
    for (r = 0; r < 8; r++) {
        for (c = 0; c < 8; c++) {
            u8 al = seg[si++];
            u8 mask = seg[bx++];
            if (al >= 0x90u) {
                /* copy unchanged */
            } else if (al == 0x10u) {
                al = 0x40u;
            } else {
                if (al >= 0x20u)
                    al = (u8)(al - 0x10u);
                al = (u8)(al | mask);
            }
            seg[di++] = al;
        }
        di = (u16)(di + 0x20u);   /* 8 stored + 0x20 skip = 0x28 row stride */
    }
}

static void ov_1f51(u8 *seg, u16 tile)
{
    u16 v, ax, si, di, i;
    s_menu_audit.overhead_1f51_calls++;
    v = (u16)(tile - 0x0090u);
    ax = (u16)((v >> 8) | ((v & 0x00FFu) << 8));   /* xchg al,ah */
    ax = (u16)(ax >> 1);
    ax = (u16)(ax >> 1);
    ax = (u16)((ax & 0x00FFu) | (((u16)((ax >> 8) + 0x40u) & 0x00FFu) << 8));
    si = (u16)(0x244Bu + ax);
    di = 0x642Bu;
    for (i = 0; i < 0x20u; i++) {
        u8 al = seg[si++];
        u8 ah;
        al = seg[(u16)(0x215Du + al)];
        ah = (u8)(al << 4);
        al = seg[si++];
        al = seg[(u16)(0x215Du + al)];
        seg[di++] = (u8)(ah | al);
    }
}

static void ov_05bf(u8 *al, u8 *dh, u8 *dl, u8 *bh, u8 *bl)
{
    int k;
    for (k = 0; k < 4; k++) {
        u8 bit = (u8)((*al >> 7) & 1u);
        *al = (u8)(*al << 1);
        if (k == 0)
            *dh = (u8)((*dh << 1) | bit);
        else if (k == 1)
            *dl = (u8)((*dl << 1) | bit);
        else if (k == 2)
            *bh = (u8)((*bh << 1) | bit);
        else
            *bl = (u8)((*bl << 1) | bit);
    }
}

static void ov_0572(u8 *seg, u16 off, u16 len)
{
    u16 si = off, di = off;
    u16 cx = (u16)(len >> 1);
    s_menu_audit.overhead_0572_calls++;
    while (cx != 0u) {
        u8 al, dh = 0, dl = 0, bh = 0, bl = 0;
        int k;
        for (k = 0; k < 4; k++) {
            al = seg[si++];
            ov_05bf(&al, &dh, &dl, &bh, &bl);
            ov_05bf(&al, &dh, &dl, &bh, &bl);
        }
        /* mov ax,bx; stosw (BL then BH), mov ax,dx; stosw (DL then DH) */
        seg[di++] = bl;
        seg[di++] = bh;
        seg[di++] = dl;
        seg[di++] = dh;
        cx--;
    }
}

/* 207F:0971 exact direction code from (x,y) to (tx,ty). Returns -1..7. */
static int ov_0971(u16 x, u16 y, u16 tx, u16 ty)
{
    u16 dx;
    u16 di;
    u16 cx;
    int bx;
    u8 al = (u8)((u8)y - (u8)ty);
    dx = (u16)(s16)(s8)al;           /* xor dx,dx; mov dl,al; jns; dec dh */
    {
        u8 ah = (u8)((u8)(y >> 8) & 0xF0u);
        u8 bh = (u8)((u8)(ty >> 8) & 0xF0u);
        if (bh != ah) {
            if (bh < ah)
                dx = (u16)(dx & 0x007Fu);
            else
                dx = (u16)(dx | 0x0080u);
        }
    }
    di = dx;
    dx = 0;                     /* xor dx,dx before direction bit build */
    {
        u16 ax = x, bxw = tx;
        u8 ah = (u8)(ax >> 8);
        u8 bh = (u8)(bxw >> 8);
        cx = (u16)(bxw - ax);
        if (bh != ah) {
            if (bh < ah)
                cx = (u16)(cx | 0x0080u);
            else
                cx = (u16)(cx & 0x007Fu);
        }
    }
    bx = (int)(s16)cx;
    if (bx < 0)
        bx = -bx;
    {
        s16 d2 = (s16)(di << 1);
        if (d2 < (s16)bx)
            dx = (u16)(dx | 0x0008u);
        if ((s16)(-d2) < (s16)bx)
            dx = (u16)(dx | 0x0004u);
    }
    {
        int ab = (int)(s16)di;
        if (ab < 0)
            ab = -ab;
        if ((s16)(cx << 1) < (s16)ab)
            dx = (u16)(dx | 0x0002u);
        if ((s16)(-(cx << 1)) < (s16)ab)
            dx = (u16)(dx | 0x0001u);
    }
    if (dx >= 16u)
        return -1;
    return (int)(s8)OV_DIR16[dx & 0x0Fu];
}

static void ov_stamp_cell_planar(const u8 cell[32], int tile_col, int tile_row)
{
    int y, x, p;
    for (y = 0; y < 8; y++) {
        int py = tile_row * 8 + y;
        const u8 *row = cell + y * 4;
        if (py < 0 || py >= SCREEN_H)
            continue;
        for (x = 0; x < 8; x++) {
            int px = tile_col * 8 + x;
            u8 color = 0;
            if (px < 0 || px >= SCREEN_W)
                continue;
            for (p = 0; p < 4; p++)
                if (row[p] & (u8)(0x80u >> x))
                    color |= (u8)(1u << p);
            g_fb[(size_t)py * SCREEN_W + (size_t)px] = color;
        }
    }
}

static void ov_build_map_name(int cell_value, char *out, size_t cap)
{
    snprintf(out, cap, "MAP%d.MTP", cell_value);
}

/* Center-cell MAP<cellValue>.MTP loader (3B68/3BB6/3B22 + 28CC/33D0/3580/
 * 3336). Missing file: 2913 retry loop represented by a counted failure. */
static void ov_load_center_map(const BldState *bs, int v, int cell_value,
                               u16 *bp1e, int *loaded)
{
    char name[24];
    char rel[64];
    static u8 raw[0x9000];
    size_t len = 0;
    u16 dest = (u16)(0x244Bu + *bp1e);
    u32 n1, n2;

    s_menu_audit.overhead_center_map_attempts++;
    ov_build_map_name(cell_value, name, sizeof name);
    snprintf(s_menu_audit.overhead_last_map_file,
             sizeof s_menu_audit.overhead_last_map_file, "%s", name);
    s_menu_audit.overhead_28cc_1_calls++;
    if (v == 0 || v == 0x0A || v >= 0x0D)
        s_menu_audit.overhead_28cc_2_calls++;
    (void)bs;
    snprintf(rel, sizeof rel, "original/mtp/%s", name);
    if (!world_read_file(rel, raw, sizeof raw, &len)) {
        s_menu_audit.overhead_map_read_failures++;
        return;
    }
    n1 = (len < 0x21Du) ? (u32)len : 0x21Du;
    {
        u32 i;
        for (i = 0; i < n1; i++)
            s_world_seg[(u16)(dest + i)] = raw[i];
    }
    n2 = (len > n1) ? (u32)(len - n1) : 0u;
    {
        u32 lim = (v >= 0 && v < 13) ? (u32)OV_LEN[v] : 0u;
        u32 i;
        if (n2 > lim)
            n2 = lim;
        for (i = 0; i < n2; i++)
            s_world_seg[(u16)(dest + i)] = raw[n1 + i];
    }
    s_menu_audit.overhead_center_map_loads++;
    s_menu_audit.overhead_map_bytes_loaded += (long)(n1 + n2);
    if (v >= 0 && v < 13 && !*loaded)
        *loaded = 1;
    *bp1e = (u16)(*bp1e + ((v >= 0 && v < 13) ? OV_LEN[v] : 0u));
}

/* One 3x3 map-cell block for strip/band base index (bp-0A). Returns 1 if
 * any cell in the block was nonzero (the 1DA8 condition). */
static int ov_block_3x3(u8 *seg, u16 base_si, int band_val, int strip_val,
                        u8 *fill, u16 *bp1e)
{
    int row, col, resp = 0;
    for (row = 0; row < 3; row++) {
        for (col = 0; col < 3; col++) {
            s16 si = (s16)(u16)(base_si + (u16)(row * 0x10) + (u16)col);
            u8 vbyte;
            int v, w, h, xo, yo;
            u16 desc;
            int r, c;
            if (si < 0 || si >= 0x100)
                continue;
            vbyte = OV_CELL_TABLE[(u16)si & 0xFFu];
            if (vbyte == 0u)
                continue;
            resp = 1;
            s_menu_audit.overhead_center_cells++;
            v = (int)(s8)vbyte - 1;
            desc = OV_DESC_OFF[3 * row + col];
            if (v < 0 || v >= 14) {
                w = 0; h = 0; xo = 0; yo = 0;
            } else {
                xo = (int)(s8)OV_XOFF[v];
                yo = (int)(s8)OV_YOFF[v];
                w = (int)(s8)OV_WIDTH[v];
                h = (int)(s8)OV_HEIGHT[v];
            }
            {
                u16 base_off = (u16)(desc + (u16)(yo << 3) + (u16)xo);
                for (r = 0; r < h; r++) {
                    for (c = 0; c < w; c++) {
                        u16 idx = (u16)(base_off + (u16)(r * 8 + c));
                        if (row == 1 && col == 1) {
                            seg[idx] = (*fill)++;
                        } else if (seg[idx] < 0x90u) {
                            seg[idx] = *fill;
                        }
                    }
                }
            }
            if (row == 1 && col == 1) {
                int loaded = (*fill != 0u);
                ov_load_center_map(NULL, v, (int)(u8)(v + 1), bp1e, &loaded);
            }
            (void)band_val; (void)strip_val;
        }
    }
    return resp;
}

/* 3FAE primitive: map tile value -> 8x8 pixels at (tile_col,tile_row). */
static void ov_stamp_tile(u8 *seg, u8 tile, int tile_col, int tile_row)
{
    s_menu_audit.overhead_275c_calls++;
    if (tile < 0x90u) {
        s_menu_audit.overhead_tile_lt90++;
        if ((unsigned)tile < 0x42u) {
            ov_load_tinyland();
            ov_stamp_cell_planar(s_ov_tinyland + (size_t)tile * 32u,
                                 tile_col, tile_row);
        } else {
            s_menu_audit.overhead_tile_oob++;
        }
    } else {
        s_menu_audit.overhead_tile_ge90++;
        ov_1f51(seg, (u16)tile);
        ov_0572(seg, 0x642Bu, 0x0010u);
        ov_stamp_cell_planar(seg + 0x642Bu, tile_col, tile_row);
    }
}

static BldState *ov_bld(void)
{
    return s_game_bld_valid ? &s_game_bld : NULL;
}

/* 0800:3FAE (see header block). args are the original cursor words passed by
 * 3D40 (the blink cursor uses them); globals g.cursor on entry are the
 * working cursor used for centering/label. */
static void ov_render_3fae(u16 arg_x, u16 arg_y)
{
    BldState *bs = ov_bld();
    const u8 *vis = (bs != NULL) ? bs->visibility : NULL;
    static const u8 zero_vis[2048];
    u16 start_x = g.cursor_x, start_y = g.cursor_y; /* bp-2/bp-6 */
    int colBase, rowBase;
    int fog_enabled = bs != NULL && bs->state[0x04] != 0u; /* D310 */
    int d346 = bs != NULL ? (int)bs->state[0x3A] : 0;
    int d33b = bs != NULL ? (int)bs->state[0x2F] : 0;
    int d34e = bs != NULL ? (int)bs->state[0x42] : 0;
    u16 fogBase;
    u16 bp1e = 0x4000u;
    u8 fill = 0x90u;
    int i, row, col;

    if (vis == NULL)
        vis = zero_vis;
    s_menu_audit.overhead_draws++;
    render_clear(0);
    s_menu_audit.overhead_d346 = d346;
    s_menu_audit.overhead_d310 = fog_enabled;
    s_menu_audit.overhead_d33b = d33b;
    s_menu_audit.overhead_d34e = d34e;

    colBase = (int)((start_x & 0x0F00u) >> 8) - 2;
    if (colBase < 0)
        colBase = 0;
    if (colBase > 0x0B)
        colBase = 0x0B;
    rowBase = (int)((start_y & 0xF000u) >> 8) - 0x10;
    if (rowBase < 0)
        rowBase = 0;
    if (rowBase > 0xD0)
        rowBase = 0xD0;
    fogBase = (u16)(((u16)rowBase << 3) + (u16)colBase);
    s_menu_audit.overhead_col_base = (u16)colBase;
    s_menu_audit.overhead_row_base = (u16)rowBase;
    s_menu_audit.overhead_fog_base = fogBase;

    if (d346 != 0) {
        for (i = 0; i < 0x1080; i++)
            s_world_seg[(u16)(0x644Bu + (u16)i)] =
                s_world_seg[(u16)(0x101Du + (u16)i)];
        for (i = 0; i < 0x3C0; i++)
            s_world_seg[(u16)(0x244Bu + (u16)i)] =
                (u8)((u8)d34e - 0x30u);
        ov_1f04(s_world_seg, 0x0150u);
    } else {
        int band;
        for (band = 0; band < 0x30; band += 0x10) {
            int strip;
            s_overhead.temp_x = (u16)((u16)colBase << 8);
            {
                u16 si = (u16)((u16)rowBase + (u16)band);
                s_overhead.temp_y = (u16)(si << 8);
                map_window_104e(s_world_seg, sizeof s_world_seg,
                                (u16)((u16)colBase | si));
                s_menu_audit.overhead_104e_calls++;
            }
            for (strip = 0; strip < 5; strip++) {
                u16 base_si;
                int block_hit;
                base_si = (u16)(((u16)(colBase + strip) |
                                (u16)(rowBase + band)) - 0x0011u);
                block_hit = ov_block_3x3(s_world_seg, base_si, band, strip,
                                         &fill, &bp1e);
                if (block_hit) {
                    map_window_1886(s_world_seg, sizeof s_world_seg);
                    s_menu_audit.overhead_1da8_calls++;
                }
                ov_1f04(s_world_seg,
                        (u16)(0x14 * (u16)band + 8 * (u16)strip));
                s_overhead.temp_x = (u16)(s_overhead.temp_x | 0x007Fu);
                (void)map_window_cursor_step(s_world_seg, sizeof s_world_seg,
                                             &s_overhead.temp_x,
                                             &s_overhead.temp_y, 1, 0);
                s_menu_audit.overhead_17c5_calls++;
            }
        }
    }

    /* 24x40 fog-gated tile pass. */
    {
        u16 fog_idx = fogBase;
        for (row = 0; row < 0x18; row++) {
            u16 mask = 0x0080u;
            for (col = 0; col < 0x28; col++) {
                u8 tile = s_world_seg[(u16)(0x244Bu + (u16)(row * 0x28 + col))];
                u8 fog = vis[(u16)(fog_idx & 0x07FFu)];
                s_menu_audit.overhead_fog_bits_tested++;
                if (((u16)(s16)mask & (u16)(s16)(s8)fog) == 0u) {
                    s_menu_audit.overhead_fog_bits_blocked++;
                } else {
                    s_menu_audit.overhead_tiles_drawn++;
                    ov_stamp_tile(s_world_seg, tile, col, row);
                }
                mask = (u16)((s16)mask >> 1);
                if (mask == 0u) {
                    mask = 0x0080u;
                    fog_idx++;
                }
            }
            fog_idx = (u16)(fog_idx + 0x0Bu);
        }
    }

    /* Direction glyph via 0971 when D346==0 && D33B!=0 && (start high page
     * |) != 0x8A, printed at DS:0A8A/0A92[r] with glyph r+1. */
    s_menu_audit.overhead_dir_valid = 0;
    s_menu_audit.overhead_dir_index = -1;
    {
        u16 hx = (u16)((start_x >> 8) & 0x00FFu);
        u16 hy = (u16)((start_y >> 8) & 0x00FFu);
        if (d346 == 0 && d33b != 0 && (u16)(hx | hy) != 0x008Au) {
            int r = ov_0971(start_x, start_y, 0x0A38u, 0x8038u);
            s_menu_audit.overhead_dir_index = r;
            if (r >= 0 && r < 8) {
                u8 ch = (u8)(r + 1);
                s_menu_audit.overhead_dir_valid = 1;
                s_menu_audit.overhead_dir_char = (int)ch;
                s_menu_audit.overhead_dir_x = (int)OV_LABEL_X[r];
                s_menu_audit.overhead_dir_y = (int)OV_LABEL_Y[r];
                (void)font_draw_00d5(OV_LABEL_X[r], OV_LABEL_Y[r], 0x0F, 0,
                                     &ch, 1u);
            }
        }
    }

    /* Black bottom 8 rows + hint string. */
    world_panel_fill_rect(g_fb, SCREEN_W, SCREEN_H, 0, 0xC0, 0x13F, 0xC7, 0);
    {
        const u8 *hint;
        int hint_id;
        if (d346 == 0 && fog_enabled) {
            hint = OV_HINT_LT;
            hint_id = 0;
        } else {
            hint = OV_HINT_GE;
            hint_id = 1;
        }
        s_menu_audit.overhead_hint_id = hint_id;
        s_menu_audit.overhead_hint_col = 0;
        s_menu_audit.overhead_hint_row = 0x18;
        s_menu_audit.overhead_hint_fg = 0x0F;
        s_menu_audit.overhead_hint_bg = 0;
        snprintf(s_menu_audit.overhead_hint,
                 sizeof s_menu_audit.overhead_hint, "%s", (const char *)hint);
        (void)font_draw_00d5(0u, 0x18u, 0x0Fu, 0u, hint, strlen((const char *)hint));
    }

    /* Cursor blink: globals restored to args first (44A9..44B7). */
    g.cursor_x = arg_x;
    g.cursor_y = arg_y;
    s_menu_audit.overhead_cursor_visible = 0;
    s_menu_audit.overhead_cursor_color = 0;
    {
        s16 bx, by;
        int bxv, byv;
        bxv = (int)((arg_x & 0x0F00u) >> 8) - colBase;
        byv = (int)((arg_y & 0xF000u) >> 8) - rowBase;
        bx = (s16)((int)((arg_x & 0x007Fu) >> 1) + bxv * 64);
        by = (s16)((int)((arg_y & 0x007Fu) >> 1) + byv * 4);
        if (bx >= 0 && bx < 0x140 && by >= 0 && by < 0xC0) {
            int cx = bx, cy = by;
            u16 raw;
            u8 color;
            if (cx > 0x13E)
                cx = 0x13E;
            if (cy > 0xBF)
                cy = 0xBF;
            s_menu_audit.overhead_cursor_seed = (int)g.rng_s0;
            raw = rng_draw_from(&g);
            color = (u8)(raw & 0x000Fu);
            s_menu_audit.overhead_rng_draws++;
            s_menu_audit.overhead_cursor_raw = (int)raw;
            s_menu_audit.overhead_cursor_color = (int)color;
            s_menu_audit.overhead_cursor_visible = 1;
            s_menu_audit.overhead_cursor_x = cx;
            s_menu_audit.overhead_cursor_y = cy;
            s_menu_audit.overhead_cursor_w = 2;
            s_menu_audit.overhead_cursor_h = 2;
            world_panel_fill_rect(g_fb, SCREEN_W, SCREEN_H,
                                  cx, cy, cx + 1, cy + 1, color);
        }
    }
    s_menu_audit.overhead_fnv = ov_fnv1a(g_fb, SCREEN_N);
}

static void ov_135d_0327_call(int exit_side)
{
    /* 135D:0327 swaps two 0xFA-byte tables ([5510]:215D/[5514]:2257 at
     * D34E==0 else [5512]:2351); table bytes/roles OPEN, HARNESS counts. */
    if (exit_side)
        s_menu_audit.overhead_135d_0327_exit_calls++;
    else
        s_menu_audit.overhead_135d_0327_calls++;
}

static void ov_render_dispatch(void)
{
    BldState *bs = ov_bld();
    /* 3D40 calls 3FAE(originals); globals hold working cursor. */
    g.cursor_x = s_overhead.work_x;
    g.cursor_y = s_overhead.work_y;
    s_menu_audit.overhead_work_x = s_overhead.work_x;
    s_menu_audit.overhead_work_y = s_overhead.work_y;
    ov_render_3fae(s_overhead.orig_x, s_overhead.orig_y);
    s_menu_audit.overhead_orig_x = s_overhead.orig_x;
    s_menu_audit.overhead_orig_y = s_overhead.orig_y;
    (void)bs;
}

static void ov_exit(int exit_kind)
{
    BldState *bs = ov_bld();
    int d346 = (bs != NULL) ? (int)bs->state[0x3A] : 0;

    s_menu_audit.overhead_exit_keys = exit_kind;
    /* Restore original cursor (A44B/A44D = bp-A/E). */
    g.cursor_x = s_overhead.orig_x;
    g.cursor_y = s_overhead.orig_y;
    s_menu_audit.overhead_work_x = s_overhead.work_x;
    s_menu_audit.overhead_work_y = s_overhead.work_y;
    s_menu_audit.overhead_orig_x = s_overhead.orig_x;
    s_menu_audit.overhead_orig_y = s_overhead.orig_y;

    if (d346 == 0 && bs != NULL) {
        u16 cell = (u16)(((u16)g.cursor_x | (u16)g.cursor_y) >> 8) & 0x00FFu;
        u16 base;
        int row, col, k = 0;
        ov_prepare_seg();
        map_window_104e(s_world_seg, sizeof s_world_seg, cell);
        (void)loop_world_exact_prepare();
        map_window_104e(s_world_exact_seg, sizeof s_world_exact_seg, cell);
        s_menu_audit.overhead_104e_calls++;
        base = (u16)(cell - 0x0011u);
        for (row = 0; row < 3; row++) {
            for (col = 0; col < 3; col++) {
                s16 si = (s16)(u16)(base + (u16)col + (u16)(row * 0x10));
                u8 v = 0;
                if (si >= 0 && si < 0x100)
                    v = OV_CELL_TABLE[(u16)si & 0xFFu];
                if (k < 9)
                    s_menu_audit.overhead_exit_cells[k] = v;
                if (v != 0u) {
                    int n = s_menu_audit.overhead_2da8_calls;
                    if (n < 9) {
                        s_menu_audit.overhead_2da8_cells[n] =
                            (u8)(3 * row + col);
                        s_menu_audit.overhead_2da8_values[n] = v;
                    }
                    s_menu_audit.overhead_2da8_calls++;
                    if (bs != NULL)
                        s_menu_audit.overhead_w014c_during_2da8 =
                            (int)bs->w014c;
                    /* Original has ONE 1DE9 segment: mirror 2DA8's MTP
                     * raw-tile + ramp effect on the paint segment too. */
                    (void)world_stage_mtp_cell(s_world_seg,
                                               sizeof s_world_seg, v,
                                               (u8)(3 * row + col));
                    if (bs != NULL)
                        bld_invoke_0800_2da8_host(bs, v,
                                                  (u8)(3 * row + col),
                                                  &s_loop_2da8_host, NULL);
                }
                k++;
            }
        }
        s_world_seg[0x09F3] = 0xFFu;
        s_world_seg[0x09F4] = 0xFFu;
        s_world_seg[0x09F5] = 0xFFu;
        s_world_exact_seg[0x09F3] = 0xFFu;
        s_world_exact_seg[0x09F4] = 0xFFu;
        s_world_exact_seg[0x09F5] = 0xFFu;
        s_menu_audit.overhead_queue_clears += 3;
        map_window_1886(s_world_seg, sizeof s_world_seg);
        map_window_1886(s_world_exact_seg, sizeof s_world_exact_seg);
        s_menu_audit.overhead_1da8_exit_calls++;
    }

    /* 1314(cursor) -> 18EF -> 051B -> 06C3 -> 4CAC(1) -> 0388. */
    ov_prepare_seg();
    map_window_rebuild_1314(s_world_seg, sizeof s_world_seg,
                            g.cursor_x, g.cursor_y);
    map_window_rebuild_1314(s_world_exact_seg, sizeof s_world_exact_seg,
                            g.cursor_x, g.cursor_y);
    s_menu_audit.overhead_1314_calls++;
    memcpy(s_menu_audit.overhead_block_codes,
           &s_world_exact_seg[MAP_WINDOW_CODES_OFF], 9u);
    if (s_world_loaded && g.w014A != 0u) {
        (void)loop_world_paint_full();  /* 18EF + 051B overlay + 06C3 commit */
    }
    s_menu_audit.overhead_18ef_calls++;
    s_menu_audit.overhead_051b_calls++;
    s_menu_audit.overhead_06c3_calls++;
    if (bs != NULL) {
        (void)loop_world_panel_draw(&g, bs, 1);   /* 0800:4CAC(1) */
        s_menu_audit.overhead_4cac_calls++;
        s_menu_audit.overhead_4cac_arg = 1;
    }
    menu_ensure_table();
    (void)text_window_select(&s_menu_table, &s_menu_window, 4u);
    text_window_clear(&s_menu_window);            /* 1E56:0388 */
    s_menu_audit.overhead_0388_calls++;
    if (bs != NULL) {
        bs->w014c = 0u;                           /* [014C] = 0 */
        s_menu_audit.overhead_w014c_after = (int)bs->w014c;
    }
    if (d346 != 0)
        ov_135d_0327_call(1);
    s_overhead.active = 0;
    menu_close_repaint();
}

static void menu_open_overhead(void)
{
    BldState *bs = ov_bld();
    int d346;
    int persist;

    menu_ensure_table();
    s_overhead.active = 1;
    s_overhead.work_x = g.cursor_x;
    s_overhead.work_y = g.cursor_y;
    s_overhead.orig_x = g.cursor_x;
    s_overhead.orig_y = g.cursor_y;
    s_overhead.temp_x = g.cursor_x;
    s_overhead.temp_y = g.cursor_y;
    s_menu_audit.overhead_opens++;
    s_menu_audit.overhead_dir_index = -1;
    if (bs != NULL) {
        s_menu_audit.overhead_w014c_before = (int)bs->w014c;
        bs->w014c = 1u;                           /* [014C] = 1 */
        s_menu_audit.overhead_w014c_after = 1;
    }
    s_menu_kind = LOOP_MENU_OVERHEAD;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_menu_audit.open_count++;
    s_menu_audit.action_unsupported = 0;
    ov_prepare_seg();
    d346 = (bs != NULL) ? (int)bs->state[0x3A] : 0;
    persist = d346 == 0 && bs != NULL && bs->state[0x04] != 0u;
    if (d346 != 0)
        ov_135d_0327_call(0);
    if (bs != NULL) {
        s_menu_audit.overhead_d346 = d346;
        s_menu_audit.overhead_d310 = (int)bs->state[0x04];
        s_menu_audit.overhead_d33b = (int)bs->state[0x2F];
        s_menu_audit.overhead_d34e = (int)bs->state[0x42];
    }
    /* 3D40 loop start: bp-8 = 1 iff D346!=0 || D310==0; D178&=7F when
     * D346!=0 (unmodeled DS byte, counted HARNESS). */
    if (!persist) {
        if (d346 != 0)
            s_menu_audit.overhead_d178_clears++;
    }
    s_menu_audit.overhead_force_mode = persist ? 0 : 1;
    menu_sync_audit();
    ov_render_dispatch();
}

static void menu_overhead_key(int key)
{
    BldState *bs = ov_bld();
    int k;
    int persist;
    int d346;

    if (!s_overhead.active) {
        menu_close_repaint();
        return;
    }
    s_menu_audit.overhead_keys++;
    s_menu_audit.overhead_orig_key = key;
    k = text_key_normalize(text_key_canonical(key));
    s_menu_audit.overhead_last_key = k;
    d346 = (bs != NULL) ? (int)bs->state[0x3A] : 0;
    persist = d346 == 0 && bs != NULL && bs->state[0x04] != 0u;

    if (k == 0x20) {
        s_menu_audit.overhead_space_exits++;
        ov_exit(1);
        return;
    }

    /* Non-SPACE: restore working cursor from bp-4/6 then apply deltas. */
    g.cursor_x = s_overhead.work_x;
    g.cursor_y = s_overhead.work_y;
    if (k == 0xFFB8 || k == 0xFFB7 || k == 0xFFB9) {   /* up group */
        if (g.cursor_y >= 0x2000u) {
            g.cursor_y = (u16)(g.cursor_y - 0x2000u);
            s_menu_audit.overhead_arrow_moves++;
        } else {
            s_menu_audit.overhead_arrow_skips++;
        }
    }
    if (k == 0xFFB0 || k == 0xFFAF || k == 0xFFB1) {   /* down group */
        if (g.cursor_y < 0xE000u) {
            /* orig: add byte [A44E],0x20 (word += 0x2000) */
            g.cursor_y = (u16)(g.cursor_y + 0x2000u);
            s_menu_audit.overhead_arrow_moves++;
        } else {
            s_menu_audit.overhead_arrow_skips++;
        }
    }
    if (k == 0xFFB5 || k == 0xFFB9 || k == 0xFFB1) {   /* left group */
        if (g.cursor_x >= 0x0300u) {
            g.cursor_x = (u16)(g.cursor_x - 0x0200u);
            s_menu_audit.overhead_arrow_moves++;
        } else {
            s_menu_audit.overhead_arrow_skips++;
        }
    }
    if (k == 0xFFB3 || k == 0xFFB7 || k == 0xFFAF) {   /* right group */
        if (g.cursor_x < 0x0D00u) {
            /* orig: add byte [A44C],2 (word += 0x200) */
            g.cursor_x = (u16)(g.cursor_x + 0x0200u);
            s_menu_audit.overhead_arrow_moves++;
        } else {
            s_menu_audit.overhead_arrow_skips++;
        }
    }
    if (!(k == 0xFFB8 || k == 0xFFB7 || k == 0xFFB9 ||
          k == 0xFFB0 || k == 0xFFAF || k == 0xFFB1 ||
          k == 0xFFB5 || k == 0xFFB3)) {
        s_menu_audit.overhead_ignored_keys++;
    }
    s_overhead.work_x = g.cursor_x;
    s_overhead.work_y = g.cursor_y;
    s_menu_audit.overhead_work_x = s_overhead.work_x;
    s_menu_audit.overhead_work_y = s_overhead.work_y;
    menu_sync_audit();

    /* 3E8F: bp-8 != 0 -> exit path after applying the delta. */
    if (!persist) {
        s_menu_audit.overhead_force_exits++;
        ov_exit(2);
        return;
    }
    ov_render_dispatch();
}

static void menu_action_confirm(int row)
{
    int party = s_menu_audit.action_party;
    int act = menu_action_id(party, row);
    s_menu_audit.action_result = row;
    s_menu_audit.action_name = menu_action_name(party, row);
    s_menu_audit.selection = row;
    if (act == MENU_ACT_LOAD) {
        s_menu_audit.action_unsupported = 0;
        menu_open_load();
        return;
    }
    if (act == MENU_ACT_SAVE) {
        s_menu_audit.action_unsupported = 0;
        menu_open_save();
        return;
    }
    if (act == MENU_ACT_CHANGE) {
        s_menu_audit.action_unsupported = 0;
        menu_settings_open_main();
        return;
    }
    if (act == MENU_ACT_HEAL) {
        s_menu_audit.action_unsupported = 0;
        menu_open_heal();
        return;
    }
    if (act == MENU_ACT_ALLOC) {
        s_menu_audit.action_unsupported = 0;
        menu_open_allocate();
        return;
    }
    if (act == MENU_ACT_INSPECT) {
        s_menu_audit.action_unsupported = 0;
        menu_open_inspect();
        return;
    }
    if (act == MENU_ACT_SHOW) {
        s_menu_audit.action_unsupported = 0;
        menu_open_overhead();
        return;
    }
    /* Return closes. */
    if (act == MENU_ACT_RETURN) {
        s_menu_audit.action_unsupported = 0;
    } else {
        s_menu_audit.action_unsupported = 1;
    }
    menu_close_repaint();
}

static void menu_load_confirm(int choice)
{
    SaveLoadStatus st;
    s_menu_audit.load_choice = choice;
    s_menu_audit.selection = choice;
    if (choice == SAVELOAD_SLOTS) {   /* row 6 Cancel -> 0800:35AD */
        s_menu_audit.load_cancels++;
        s_menu_audit.load_slot = -1;
        menu_close_repaint();
        return;
    }
    if (choice < 0 || choice >= SAVELOAD_SLOTS) {
        menu_close_repaint();
        return;
    }
    s_menu_audit.load_attempts++;
    s_menu_audit.load_slot = choice;
    st = saveload_load_slot_status(choice, &g, menu_bld());
    s_menu_audit.load_error = (int)st;
    if (st == SAVELOAD_LOAD_OK) {
        s_game_bld_valid = 1;
        s_menu_audit.load_ok = 1;
        snprintf(s_menu_audit.load_path, sizeof s_menu_audit.load_path, "%s",
                 saveload_session()->path);
        menu_after_load(&g, menu_bld());
        menu_close_repaint();
        return;
    }
    s_menu_audit.load_ok = 0;
    if (st == SAVELOAD_LOAD_NO_FILE) {
        menu_open_load_not_found(choice);
    } else if (st == SAVELOAD_LOAD_NO_INFOCOM) {
        /* M1.4 HARNESS boundary: missing INFOCOM.CMP keeps the menu open. */
        text_menu_draw_bar(&s_menu_window, &s_menu_state.rec,
                           s_menu_state.selection);
        (void)text_menu_begin(&s_menu_table, &s_menu_window,
                              MENU_ID_LOADSAVE, &s_menu_state);
        s_menu_kind = LOOP_MENU_LOAD;
        s_menu_message = LOOP_MENU_MSG_NONE;
        s_menu_window_id = (int)MENU_WINDOW_LOAD;
        s_menu_menu_id = (int)MENU_ID_LOADSAVE;
        s_menu_frame_id = -1;
        menu_sync_audit();
    } else {
        menu_open_load_invalid();
    }
}

static void menu_save_confirm(int choice)
{
    SaveGame sg;
    char path[128];
    int ok = 0;
    s_menu_audit.save_choice = choice;
    s_menu_audit.selection = choice;
    if (choice == SAVELOAD_SLOTS) {   /* row 6 Cancel -> 0800:376B */
        s_menu_audit.save_cancels++;
        s_menu_audit.save_slot = -1;
        menu_close_repaint();
        return;
    }
    if (choice < 0 || choice >= SAVELOAD_SLOTS) {
        menu_close_repaint();
        return;
    }
    s_menu_audit.save_attempts++;
    s_menu_audit.save_slot = choice;
    s_menu_audit.save_refused = 0;
    path[0] = '\0';
    if (saveload_capture(&sg, &g, menu_bld()))
        ok = saveload_save_slot(choice, &sg, path, sizeof path);
    snprintf(s_menu_audit.save_path, sizeof s_menu_audit.save_path, "%s",
             path[0] ? path : "");
    if (ok) {
        s_menu_audit.save_ok = 1;
        s_menu_audit.save_failed = 0;
        menu_close_repaint();
        return;
    }
    s_menu_audit.save_ok = 0;
    s_menu_audit.save_failed = 1;
    menu_open_save_failed();
}

static void menu_audit_step_delta(unsigned old_key, unsigned old_move,
                                  unsigned old_confirm, unsigned old_ignored)
{
    if (s_menu_state.key_count > old_key)
        s_menu_audit.key_count += s_menu_state.key_count - old_key;
    if (s_menu_state.move_count > old_move)
        s_menu_audit.move_count += s_menu_state.move_count - old_move;
    if (s_menu_state.confirm_count > old_confirm)
        s_menu_audit.confirm_count +=
            s_menu_state.confirm_count - old_confirm;
    if (s_menu_state.ignored_count > old_ignored)
        s_menu_audit.ignored_count +=
            s_menu_state.ignored_count - old_ignored;
    s_menu_audit.last_key = s_menu_state.last_key;
}

static int menu_dispatch_key(int key)
{
    unsigned old_key, old_move, old_confirm, old_ignored;
    int r;
    if (s_menu_kind == LOOP_MENU_NONE)
        return 0;
    if (s_menu_kind == LOOP_MENU_OVERHEAD) {
        menu_overhead_key(key);
        return 1;
    }
    if (s_menu_kind == LOOP_MENU_MESSAGE) {
        s_menu_audit.key_count++;
        s_menu_audit.last_key = key;
        s_menu_audit.message_dismissed++;
        if (s_menu_message == LOOP_MENU_MSG_ALLOCATE_DANGER)
            s_menu_audit.allocate_key_waits++;
        menu_close_repaint();
        return 1;
    }
    if (s_menu_kind == LOOP_MENU_HEAL) {
        /* 1431:000A key wait (1F3D:0259): any key dismisses then repaint. */
        s_menu_audit.key_count++;
        s_menu_audit.last_key = key;
        s_menu_audit.heal_dismissed++;
        menu_close_repaint();
        return 1;
    }
    if (s_menu_kind == LOOP_MENU_INSPECT_CHAR_DETAIL) {
        /* 378D tail 1F3D:0259 (any key) -> return to game / repaint. */
        s_menu_audit.key_count++;
        s_menu_audit.last_key = key;
        s_menu_audit.inspect_key_waits++;
        s_menu_audit.inspect_char_dismissed++;
        menu_close_repaint();
        return 1;
    }
    if (s_menu_kind == LOOP_MENU_INSPECT_MECH_DETAIL) {
        /* 0DAB:1AFE 1F3D:0259 -> 378D tail 0800:4CAC(1), 1E56:0388. */
        s_menu_audit.key_count++;
        s_menu_audit.last_key = key;
        s_menu_audit.inspect_key_waits++;
        s_menu_audit.inspect_detail_dismissed++;
        (void)loop_world_panel_draw(&g, menu_bld(), 1);
        s_menu_audit.inspect_4cac_calls++;
        s_menu_audit.inspect_4cac_arg = 1;
        menu_ensure_table();
        (void)text_window_select(&s_menu_table, &s_menu_window, 4u);
        text_window_clear(&s_menu_window);
        s_menu_audit.inspect_clear_calls++;
        menu_close_repaint();
        return 1;
    }
    if (s_menu_kind == LOOP_MENU_INSPECT_PROMPT) {
        /* 0800:1A13(1) party prompt: Yes -> 'Mech picker, No -> character. */
        s_menu_audit.key_count++;
        r = text_yesno_step(&s_menu_window, &s_menu_yesno, key);
        s_menu_audit.last_key = s_menu_yesno.last_key;
        if (r < 0) {
            menu_close_repaint();
            return 1;
        }
        if (r == 1) {
            int ans = s_menu_yesno.returned ? 1 : 0;
            s_menu_audit.confirm_count++;
            s_menu_audit.inspect_prompt_answer = ans;
            if (ans)
                s_menu_audit.inspect_prompt_yes++;
            else
                s_menu_audit.inspect_prompt_no++;
            if (ans)
                mi_begin_mech(menu_bld());
            else
                mi_begin_char(menu_bld());
            return 1;
        }
        menu_sync_audit();
        return 1;
    }
    if (s_menu_kind == LOOP_MENU_QUIT) {
        /* 0800:1A13(0) Yes/No engine: Y/y/Left answer Yes, N/n/Right No,
         * Enter/Space confirms; every key decrements cursorY + redraws. */
        s_menu_audit.key_count++;
        r = text_yesno_step(&s_menu_window, &s_menu_yesno, key);
        s_menu_audit.last_key = s_menu_yesno.last_key;
        if (r < 0) {
            menu_close_repaint();
            return 1;
        }
        if (r == 1) {
            s_menu_audit.confirm_count++;
            menu_settings_quit_confirm((int)s_menu_yesno.returned);
            return 1;
        }
        s_menu_audit.settings_quit_answer = s_menu_yesno.answer;
        menu_sync_audit();
        return 1;
    }
    old_key = s_menu_state.key_count;
    old_move = s_menu_state.move_count;
    old_confirm = s_menu_state.confirm_count;
    old_ignored = s_menu_state.ignored_count;
    r = text_menu_step(&s_menu_table, &s_menu_window, &s_menu_state, key);
    menu_audit_step_delta(old_key, old_move, old_confirm, old_ignored);
    if (r < 0) {
        menu_close_repaint();
        return 1;
    }
    if (r == 1) {
        int sel = (int)s_menu_state.returned;
        s_menu_audit.selection = sel;
        if (s_menu_kind == LOOP_MENU_ACTION)
            menu_action_confirm(sel);
        else if (s_menu_kind == LOOP_MENU_LOAD)
            menu_load_confirm(sel);
        else if (s_menu_kind == LOOP_MENU_SAVE)
            menu_save_confirm(sel);
        else if (s_menu_kind == LOOP_MENU_SETTINGS)
            menu_settings_main_confirm(sel);
        else if (s_menu_kind == LOOP_MENU_SETTINGS_MOVE)
            menu_settings_move_confirm(sel);
        else if (s_menu_kind == LOOP_MENU_SETTINGS_SPEED)
            menu_settings_speed_confirm(sel);
        else if (s_menu_kind == LOOP_MENU_SETTINGS_OUTTAKE)
            menu_settings_outtake_confirm(sel);
        else if (s_menu_kind == LOOP_MENU_INSPECT_MECH)
            mi_confirm_mech(sel);
        else if (s_menu_kind == LOOP_MENU_INSPECT_CHAR)
            mi_confirm_char(sel);
        return 1;
    }
    if (s_menu_kind == LOOP_MENU_ACTION || s_menu_kind == LOOP_MENU_LOAD ||
        s_menu_kind == LOOP_MENU_SAVE ||
        s_menu_kind == LOOP_MENU_SETTINGS ||
        s_menu_kind == LOOP_MENU_SETTINGS_MOVE ||
        s_menu_kind == LOOP_MENU_SETTINGS_SPEED ||
        s_menu_kind == LOOP_MENU_SETTINGS_OUTTAKE ||
        s_menu_kind == LOOP_MENU_INSPECT_MECH ||
        s_menu_kind == LOOP_MENU_INSPECT_CHAR)
        s_menu_audit.selection = s_menu_state.selection;
    menu_sync_audit();
    return 1;
}

void loop_menu_reset(void)
{
    memset(&s_menu_audit, 0, sizeof s_menu_audit);
    s_menu_audit.action_result = -1;
    s_menu_audit.load_choice = -1;
    s_menu_audit.save_choice = -1;
    s_menu_audit.load_slot = -1;
    s_menu_audit.save_slot = -1;
    s_menu_audit.settings_choice = -1;
    s_menu_audit.settings_move_choice = -1;
    s_menu_audit.settings_speed_choice = -1;
    s_menu_audit.settings_outtake_choice = -1;
    s_menu_audit.settings_quit_answer = -1;
    s_menu_audit.settings_4cac_arg = -1;
    s_menu_audit.heal_4cac_arg = -1;
    s_menu_audit.allocate_1467_0002_arg = -1;
    s_menu_audit.allocate_4cac_arg = -1;
    s_menu_audit.inspect_prompt_answer = -1;
    s_menu_audit.inspect_mech_selected = -1;
    s_menu_audit.inspect_char_selected = -1;
    s_menu_audit.inspect_4cac_arg = -1;
    s_menu_audit.inspect_stage = LOOP_INSPECT_NONE;
    s_menu_audit.overhead_dir_index = -1;
    s_menu_audit.overhead_exit_keys = 0;
    memset(&s_overhead, 0, sizeof s_overhead);
    s_menu_audit.menu_id = -1;
    s_menu_audit.frame_id = -1;
    s_menu_kind = LOOP_MENU_NONE;
    s_menu_message = LOOP_MENU_MSG_NONE;
    s_settings_kind = LOOP_SETTINGS_NONE;
    s_settings_speed = 2u;   /* [015E] boot default (Normal) */
    s_menu_table_init = 0;
    s_menu_window_id = 0;
    s_menu_menu_id = -1;
    s_menu_frame_id = -1;
    memset(&s_menu_table, 0, sizeof s_menu_table);
    memset(&s_menu_window, 0, sizeof s_menu_window);
    memset(&s_menu_state, 0, sizeof s_menu_state);
    memset(&s_menu_yesno, 0, sizeof s_menu_yesno);
    memset(&s_inspect_detail, 0, sizeof s_inspect_detail);
    memset(&s_inspect_char, 0, sizeof s_inspect_char);
    memset(s_inspect_bg, 0, sizeof s_inspect_bg);
    s_inspect_bg_loaded = 0;
    s_inspect_bg_ok = 0;
}

int loop_menu_active(void)
{
    return s_menu_kind != LOOP_MENU_NONE;
}

LoopMenuKind loop_menu_kind(void)
{
    return s_menu_kind;
}

const LoopMenuAudit *loop_menu_audit(void)
{
    return &s_menu_audit;
}

const TextWindow *loop_menu_window(void)
{
    return (s_menu_kind == LOOP_MENU_NONE) ? NULL : &s_menu_window;
}

const TextMenuState *loop_menu_state(void)
{
    if (s_menu_kind == LOOP_MENU_ACTION || s_menu_kind == LOOP_MENU_LOAD ||
        s_menu_kind == LOOP_MENU_SAVE ||
        s_menu_kind == LOOP_MENU_SETTINGS ||
        s_menu_kind == LOOP_MENU_SETTINGS_MOVE ||
        s_menu_kind == LOOP_MENU_SETTINGS_SPEED ||
        s_menu_kind == LOOP_MENU_SETTINGS_OUTTAKE ||
        s_menu_kind == LOOP_MENU_INSPECT_MECH ||
        s_menu_kind == LOOP_MENU_INSPECT_CHAR)
        return &s_menu_state;
    return NULL;
}

const TextYesNoState *loop_menu_yesno_state(void)
{
    if (s_menu_kind == LOOP_MENU_QUIT ||
        s_menu_kind == LOOP_MENU_INSPECT_PROMPT)
        return &s_menu_yesno;
    return NULL;
}

const LoopInspectDetail *loop_menu_inspect_detail(void)
{
    return s_inspect_detail.valid ? &s_inspect_detail : NULL;
}

const LoopInspectCharacter *loop_menu_inspect_character(void)
{
    return s_inspect_char.valid ? &s_inspect_char : NULL;
}

LoopSettingsKind loop_settings_kind(void)
{
    return s_settings_kind;
}

int loop_settings_speed_value(void)
{
    return (int)s_settings_speed;
}

int loop_settings_outtake_value(void)
{
    return (int)s_game_bld.state[BLD_STATE_35B];
}

int loop_settings_sound_value(void)
{
    return audio_enabled();
}

u16 loop_settings_outtake_mask(int level)
{
    /* DS:0xAC4 file 0x3A1B0+0xAC4: three 16-bit bitmask words read by
     * 0800:48B7 (`test [bx+0AC4h], cx` with bx = D35B*2). The next words
     * at 0xACA are the "BDC" string bytes and are not part of the table.
     * Outtake path taken when (raw 207F:0BC0 draw & mask) == 0. */
    static const u16 masks[3] = { 0x0003u, 0x000Fu, 0x003Fu };
    if (level < 0 || level > 2)
        return 0xFFFFu;
    return masks[level];
}

/* --- Slice 1B: Training Center quiz routing/API (contract in loop.h) --- */
void loop_set_quiz_cracked(int on)
{
    s_quiz_cracked = on ? 1 : 0;
}

int loop_quiz_cracked(void)
{
    return s_quiz_cracked;
}

void loop_set_quiz_ui_flags(int ui_3938, int ui_458c)
{
    s_quiz_ui_3938 = ui_3938;
    s_quiz_ui_458c = ui_458c;
}

int loop_quiz_active(void)
{
    return s_quiz_active;
}

const TrainingQuiz *loop_quiz_state(void)
{
    return s_quiz_active ? &s_quiz : NULL;
}

/* One display retrace of the quiz (the 50-frame intro delay). */
static void quiz_tick(void)
{
    if (!s_quiz_active)
        return;
    training_quiz_tick(&s_quiz);
    if (s_game_bld.state[0x14] != (u8)g.timer_d)
        g.timer_d = s_game_bld.state[0x14];
}

void loop_quiz_tick(void)
{
    quiz_tick();
}

/* Route one key to the running quiz. On pass the pending building entry runs
 * (training_quiz_key confirms the last menu row); on fail the world trigger
 * is re-armed and the player stays on the map. Returns 1 when the key was
 * consumed. */
static int quiz_dispatch_key(int key)
{
    int r;
    if (!s_quiz_active)
        return 0;
    r = training_quiz_key(&s_quiz, key);
    if (s_game_bld.state[0x14] != (u8)g.timer_d)
        g.timer_d = s_game_bld.state[0x14];   /* D320 alias */
    if (r > 0) {
        int slot = s_quiz_slot;
        s_quiz_active = 0;
        s_quiz_slot = -1;
        if (loop_world_enter_slot(slot) != LOOP_BLD_ENTER_OK)
            world_trigger_reset(&s_world_trig);
    } else if (r < 0) {
        s_quiz_active = 0;
        s_quiz_slot = -1;
        world_trigger_reset(&s_world_trig);
        render_clear(0);   /* W2/W3 map renderer OPEN: map placeholder */
    }
    return 1;
}

/* Deferred world restore after a world-entered BLD terminal (phase_bld). */
static void world_bld_return(void)
{
    new_game_session_out();   /* sync the session back into the new game */
    loop_unstage_bld();
    s_world_bld = 0;
    render_clear(0);          /* W2/W3 map renderer OPEN: map placeholder */
    /* HARNESS re-arm: the latch stays set after entry and the game clears
     * it before each new attempt; the exact clear site on exit is OPEN. */
    world_trigger_reset(&s_world_trig);
    /* The world map renders with w014A nonzero (new-game init sets 1);
     * interiors clear it (dispatch case 0x25, 1CD3:139A). The exact restore
     * path on leaving a building is OPEN; HARNESS restores 1. */
    g.w014A = 1;
}

/* 0800:231D facing step for one arrow direction: advance the stream of the
 * active party/story slots and copy the ids the 051B overlay reads into the
 * persistent BldState (pos_396c/pos_409a). */
static void world_facing_key(int dir)
{
    BldState *bs;
    int i;
    if (!s_world_loaded || dir < 0)
        return;
    bs = loop_new_game_active() ? loop_new_game_bld_mut() : NULL;
    if (bs) {
        /* 396C/409A are single arrays in the original; the port splits them
         * between BldState and WorldAnimState, so mirror the live values in
         * before advancing (a BLD session may have changed them). */
        for (i = 0; i < (int)BLD_RESTART_SLOTS; i++)
            s_world_anim.marker_396c[i] = bs->pos_396c[i];
        for (i = 0; i < (int)BLD_SPAWN_N; i++)
            s_world_anim.sprite_409a[i] = bs->pos_409a[i];
    }
    (void)world_anim_facing_key(&s_world_anim, bs, dir);
    if (bs)
        world_anim_sync_party(&s_world_anim, bs);
}

/* Prompt / movement key routing for a staged world session. Returns 1 when
 * the key was consumed. */
static int world_dispatch_key(int key)
{
    if (!s_world_loaded)
        return 0;
    if (s_world_prompt) {
        int r = text_yesno_step(&s_world_window, &s_world_yesno, key);
        if (r == 1)
            (void)loop_world_prompt_answer(s_world_yesno.returned);
        return 1;
    }
    {
        /* 1E56:0D1D normalizes ASCII/numpad aliases and arrows to the
         * sign-extended direction words DS:0x160 compares (0xFFB8 etc).
         * 0800:218F maps the eight keys to dx/dy: Up/Down/Left/Right and
         * the four Diagonals Home/PgUp/End/PgDn. */
        static const struct {
            u16 norm;
            int dx, dy, dir;
        } DIRS[8] = {
            { 0xFFB8u,  0, -1, 0 }, /* Up    North     */
            { 0xFFB7u,  1, -1, 1 }, /* PgUp  Northeast */
            { 0xFFB3u,  1,  0, 2 }, /* Right East      */
            { 0xFFAFu,  1,  1, 3 }, /* PgDn  Southeast */
            { 0xFFB0u,  0,  1, 4 }, /* Down  South     */
            { 0xFFB1u, -1,  1, 5 }, /* End   Southwest */
            { 0xFFB5u, -1,  0, 6 }, /* Left  West      */
            { 0xFFB9u, -1, -1, 7 }  /* Home  Northwest */
        };
        int nk = text_key_normalize(text_key_canonical(key));
        const char *label = world_direction_label((u16)nk);
        int idx;
        for (idx = 0; idx < 8; idx++)
            if ((u16)nk == DIRS[idx].norm)
                break;
        if (idx >= 8)
            return 0;
        world_facing_key(DIRS[idx].dir);
        if (s_world_cursor_exact)
            (void)loop_world_repeat_key(DIRS[idx].dx, DIRS[idx].dy);
        else
            (void)loop_world_step(DIRS[idx].dx, DIRS[idx].dy);
        /* 0800:00A2..00E3: if the transient latch D55C is clear (no trigger
         * prompt and no deep-water block), print the matching DS:0x1AA label
         * into window 4 at fg 0x0F.  C keeps the deep and trigger latches
         * separate; either one suppresses the label like original D55C. */
        if (label != NULL && !s_world_deep_latch &&
            s_world_trig.latch_d55c == 0 && !s_world_bld && !s_world_prompt) {
            (void)world_panel_print_direction(loop_world_panel_mut(), label);
        }
        return 1;
    }
}

/* Slice 1A app startup (contract in loop.h): the exact MAP1 cold boot. */
int loop_new_game(void)
{
    LoopWorldRuntime rt;
    if (!loop_world_load("MAP1"))
        return 0;
    memset(&s_game_bld, 0, sizeof s_game_bld);
    if (!loop_new_game_state(&g, &s_game_bld, loop_world_map(), &rt))
        return 0;
    return loop_new_game_stage_unit(&rt);
}

/* Startup (M1.2) hands the staged new game to the main loop: publish the
 * runtime audit record, mark the persistent BldState valid and stage the
 * single world unit on the 051B party position. */
int loop_new_game_stage_unit(const LoopWorldRuntime *rt)
{
    if (rt == NULL)
        return 0;
    s_world_runtime = *rt;
    s_game_bld_valid = 1;
    /* Unit0 = 0800:051B party record 0 (400C/403E/4072). The cursor words
     * are the same values in the original; the exact-cursor flag stops the
     * HARNESS icon-offset inversion from re-adding two sub-tiles. */
    s_world_unit.x = BLD_REC_X(&s_game_bld, 0);
    s_world_unit.y = BLD_REC_Y(&s_game_bld, 0);
    s_world_unit.active = BLD_REC_ACTIVE(&s_game_bld, 0) != 0;
    g.cursor_x = s_world_unit.x;
    g.cursor_y = s_world_unit.y;
    s_world_cursor_exact = 1;
    return 1;
}

GameState *loop_game_state(void)
{
    return &g;
}

BldState *loop_new_game_bld_mut(void)
{
    return &s_game_bld;
}

int loop_new_game_active(void)
{
    return s_game_bld_valid;
}

const BldState *loop_new_game_bld(void)
{
    return s_game_bld_valid ? &s_game_bld : NULL;
}

LoopWorldRuntime *loop_world_runtime(void)
{
    return &s_world_runtime;
}

int loop_bld_active(void)
{
    return s_bld_active && !s_bld_done;
}

BldStatus loop_bld_status(void)
{
    return s_bld_status;
}

const BldState *loop_bld_state(void)
{
    return s_bld_active ? &s_bld_state : NULL;
}

BldState *loop_bld_state_mut(void)
{
    return s_bld_active ? &s_bld_state : NULL;
}

const TextWindow *loop_bld_window(void)
{
    return s_bld_active ? &s_bld_window : NULL;
}

int loop_bld_last_frame_id(void)
{
    return s_bld_last_frame_id;
}

int loop_bld_last_ui_id(void)
{
    return s_bld_last_ui_id;
}

int loop_bld_last_ui_arg(void)
{
    return s_bld_last_ui_arg;
}

unsigned loop_bld_event_count(BldEventKind kind)
{
    if ((unsigned)kind >= (unsigned)BLD_EV_KIND_COUNT)
        return 0;
    return s_bld_ev_counts[(unsigned)kind];
}

int loop_bld_feed_event(const BldEvent *ev)
{
    if (!s_bld_active || !ev)
        return 0;
    bld_event_bridge(NULL, ev);
    return 1;
}

int loop_bld_set_dispatcher(BldDispatchCb cb, void *ctx)
{
    if (!s_bld_active)
        return 0;
    s_bld_state.dispatch_cb = cb;
    s_bld_state.dispatch_ctx = ctx;
    return 1;
}

int loop_bld_set_event_hook(LoopBldEventHook hook, void *ctx)
{
    if (!s_bld_active)
        return 0;
    s_bld_event_hook = hook;
    s_bld_event_hook_ctx = hook ? ctx : NULL;
    return 1;
}

/* 207F:0BC0 shared draw over the game's 3-byte state (g.rng_s0..2, the same
 * roller map/economy/combat use). */
static u8 bld_game_rng(void *ctx)
{
    (void)ctx;
    return (u8)rng_draw();
}

int loop_bld_set_link(BldLink *link)
{
    if (!s_bld_active)
        return 0;
    s_bld_link = link;
    s_bld_state.link = link;
    return 1;
}

int loop_bld_set_number_cb(BldNumberCb cb, void *ctx)
{
    if (!s_bld_active)
        return 0;
    s_bld_state.number_cb = cb;
    s_bld_state.number_ctx = ctx;
    return 1;
}

int loop_bld_link_game_rng(int on)
{
    if (!s_bld_active)
        return 0;
    if (!on)
        return loop_bld_set_link(NULL);
    memset(&s_bld_game_link, 0, sizeof s_bld_game_link);
    s_bld_game_link.rng_next = bld_game_rng;
    s_bld_game_link.host_2da8 = &s_loop_2da8_host;
    return loop_bld_set_link(&s_bld_game_link);
}

unsigned long loop_bld_wait_ticks(void)
{
    return s_bld_link ? s_bld_link->frames_waited : 0u;
}

int loop_bld_set_wait_phase(int phase)
{
    if (!s_bld_link)
        return 0;
    s_bld_link->wait_phase = phase ? 1 : 0;
    return s_bld_link->wait_phase;
}

void loop_bld_wait_phases(unsigned long *phase0, unsigned long *phase1)
{
    if (phase0)
        *phase0 = s_bld_link ? s_bld_link->frames_phase0 : 0u;
    if (phase1)
        *phase1 = s_bld_link ? s_bld_link->frames_phase1 : 0u;
}

unsigned loop_bld_post_ff_dispatches(void)
{
    return s_bld_post_ff_count;
}

int loop_bld_post_ff_result(void)
{
    return s_bld_post_ff_result;
}

/* --- strict dispatch pause (HARNESS extension; loop.h) --- */
static int s_bld_run_outer_dispatch(void);
int loop_bld_set_dispatch_wait(int enable)
{
    if (!s_bld_active)
        return 0;
    s_bld_dispatch_wait = enable ? 1 : 0;
    if (!s_bld_dispatch_wait && s_bld_dispatch_pending) {
        /* Cancelling returns to the faithful auto path: a walk dispatch was
         * already executed (just resume), the outer 0x0E was deferred and
         * must run exactly once now. */
        int outer = s_bld_dispatch_outer;
        s_bld_dispatch_pending = 0;
        s_bld_dispatch_outer = 0;
        s_bld_dispatch_case = -1;
        if (outer)
            (void)s_bld_run_outer_dispatch();
    }
    return 1;
}

int loop_bld_dispatch_wait(void)
{
    return s_bld_dispatch_wait;
}

int loop_bld_dispatch_pending(void)
{
    return s_bld_dispatch_pending;
}

int loop_bld_dispatch_case(void)
{
    return s_bld_dispatch_pending ? s_bld_dispatch_case : -1;
}

int loop_bld_dispatch_is_outer(void)
{
    return s_bld_dispatch_pending ? s_bld_dispatch_outer : 0;
}

int loop_bld_dispatch_result(void)
{
    return s_bld_dispatch_result;
}

int loop_bld_complete_dispatch(int result)
{
    if (!s_bld_active || !s_bld_dispatch_pending)
        return 0;
    s_bld_dispatch_pending = 0;
    s_bld_dispatch_result = result;
    if (s_bld_dispatch_outer) {
        s_bld_dispatch_outer = 0;
        s_bld_dispatch_case = -1;
        s_bld_post_ff_done = 1;
        s_bld_post_ff_result = result;
        s_bld_post_ff_count++;
        return 1;
    }
    s_bld_dispatch_case = -1;
    return 1;
}

unsigned loop_bld_outer_ledger(const LoopBldOuterStep **steps)
{
    if (steps)
        *steps = s_bld_outer;
    return s_bld_outer_n;
}

unsigned loop_bld_outer_runs(void)
{
    return s_bld_outer_runs;
}

int loop_bld_set_entry_index(int index)
{
    if (!s_bld_active)
        return 0;
    bld_set_entry_index(&s_bld_state, index);
    return 1;
}

int loop_bld_entry_index(void)
{
    if (!s_bld_active || s_bld_state.entry_index == BLD_ENTRY_INDEX_NONE)
        return -1;
    return (int)s_bld_state.entry_index;
}

static int bld_bridge_enter_pause(void);
static int bld_bridge_process_pause(void);
static void bld_bridge_after_status(void);
static int s_bld_run_outer_dispatch(void);
static int bld_bridge_enter_nested_talk(void);
static int bld_bridge_enter_stock(void);
static int bld_bridge_enter_ammo(void);

void loop_bld_set_interactive(int on)
{
    int want = on ? 1 : 0;
    s_bld_interactive = want;
    if (!s_bld_active)
        return;
    bld_bridge_set_callbacks();
    if (want) {
        /* If a legacy call already stopped at an unconsumed F9/F6 yield,
         * enter the interactive prompt now without touching the callback. */
        if (s_bld_status == BLD_YIELD_INPUT &&
            s_bld_pause == LOOP_BLD_PAUSE_NONE && !s_bld_done)
            (void)bld_bridge_enter_pause();
    } else {
        s_bld_pause = LOOP_BLD_PAUSE_NONE;
        s_bld_cb.menu_ready = 0;
        s_bld_cb.yesno_ready = 0;
        s_bld_menu.active = 0;
        s_bld_yesno.active = 0;
    }
}

int loop_bld_interactive(void)
{
    return s_bld_interactive;
}

void loop_bld_set_wait_hold(int on)
{
    s_bld_wait_hold = on ? 1 : 0;
    if (s_bld_active)
        s_bld_state.blocking_ui = (u8)(s_bld_wait_hold ? 1 : 0);
}

int loop_bld_wait_hold(void)
{
    return s_bld_wait_hold;
}

int loop_bld_input_push(int key)
{
    int k;
    if (s_bld_in_count >= LOOP_BLD_INPUT_CAP)
        return 0;
    k = text_key_canonical(key);
    s_bld_in_keys[s_bld_in_tail] = k;
    s_bld_in_tail = (s_bld_in_tail + 1u) % LOOP_BLD_INPUT_CAP;
    s_bld_in_count++;
    return 1;
}

size_t loop_bld_input_keys(const int *keys, size_t n)
{
    size_t i, pushed = 0;
    if (!keys)
        return 0;
    for (i = 0; i < n; i++) {
        if (!loop_bld_input_push(keys[i]))
            break;
        pushed++;
    }
    return pushed;
}

void loop_bld_input_clear(void)
{
    bld_input_queue_reset();
}

size_t loop_bld_input_pending(void)
{
    return (size_t)s_bld_in_count;
}

LoopBldPauseKind loop_bld_pause_kind(void)
{
    return s_bld_active ? s_bld_pause : LOOP_BLD_PAUSE_NONE;
}

int loop_bld_awaiting_input(void)
{
    return s_bld_active && !s_bld_done &&
           s_bld_pause != LOOP_BLD_PAUSE_NONE;
}

int loop_bld_last_menu_id(void)
{
    return s_bld_active ? s_bld_last_menu_id : -1;
}

int loop_bld_current_selection(void)
{
    return s_bld_active ? s_bld_menu_selection : -1;
}

int loop_bld_menu_selection(void)
{
    return loop_bld_current_selection();
}

int loop_bld_last_menu_returned(void)
{
    return s_bld_active ? s_bld_menu_returned : -1;
}

int loop_bld_last_returned(void)
{
    return loop_bld_last_menu_returned();
}

int loop_bld_last_yesno_default(void)
{
    return s_bld_active ? s_bld_yesno_default : -1;
}

int loop_bld_last_yesno_answer(void)
{
    return s_bld_active ? s_bld_yesno_answer : -1;
}

unsigned loop_bld_input_event_count(LoopBldInputEvent ev)
{
    if ((unsigned)ev >= (unsigned)LOOP_BLD_INPUT_EVENT_COUNT)
        return 0;
    return s_bld_in_ev_counts[(unsigned)ev];
}

int loop_bld_last_input_event(void)
{
    return s_bld_last_input_event;
}

const TextMenuState *loop_bld_menu_state(void)
{
    return s_bld_active ? &s_bld_menu : NULL;
}

const TextYesNoState *loop_bld_yesno_state(void)
{
    return s_bld_active ? &s_bld_yesno : NULL;
}

/* Enter the interactive pause for an F9/F6 BLD_YIELD_INPUT without running
 * the interpreter callback. Returns 1 when paused waiting keys, 0 when not
 * an interactive site (or invalid menu id answered 0 immediately). */
static int bld_bridge_enter_pause(void)
{
    if (!s_bld_interactive || !s_bld_active || s_bld_done ||
        s_bld_status != BLD_YIELD_INPUT ||
        s_bld_pause != LOOP_BLD_PAUSE_NONE)
        return 0;
    if (s_bld_state.yield_op == 0xF9u) {
        u16 id = (u16)(s_bld_state.yield_input_arg & 0xFFu);
        s_bld_last_menu_id = (int)id;
        s_bld_menu_selection = 0;
        s_bld_menu_returned = -1;
        bld_menu_cells_in(id);
        if (text_menu_begin(&s_bld_table, &s_bld_window, id,
                            &s_bld_menu) == 1) {
            s_bld_pause = LOOP_BLD_PAUSE_MENU;
            s_bld_menu_selection = (int)s_bld_menu.selection;
            bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_OPEN);
            return 1;
        }
        /* Safety for a record id outside the static 0x90..0x31F menu area:
         * the original would index adjacent memory; answer index 0 through
         * the callback on the next resume without pausing. */
        s_bld_menu_selection = 0;
        s_bld_menu_returned = 0;
        s_bld_cb.menu_answer = 0;
        s_bld_cb.menu_ready = 1;
        return 0;
    }
    if (s_bld_state.yield_op == 0xF6u) {
        int def = s_bld_state.yield_input_arg ? 1 : 0;
        s_bld_yesno_default = def;
        s_bld_yesno_answer = -1;
        if (text_yesno_begin(&s_bld_window, def, &s_bld_yesno) == 1) {
            s_bld_pause = LOOP_BLD_PAUSE_YESNO;
            bld_input_event(LOOP_BLD_INPUT_EVENT_YESNO_OPEN);
            return 1;
        }
        s_bld_cb.yesno_answer = def;
        s_bld_cb.yesno_ready = 1;
        return 0;
    }
    return 0;
}

/* Enter the host pause for a nested F5 0x0C talk continuation (wait_hold
 * interactive mode). Returns 1 when a pause is active. */
static int bld_bridge_enter_nested_talk(void)
{
    int kind = bld_talk_wait_kind(&s_bld_state);
    if (kind == 0)
        return 0;
    if (kind == (int)BLD_TALK_WAIT_KEY) {
        s_bld_pause = LOOP_BLD_PAUSE_WAIT_KEY;
        bld_input_event(LOOP_BLD_INPUT_EVENT_WAIT_KEY);
        return 1;
    }
    if (kind == (int)BLD_TALK_WAIT_MENU14) {
        u16 id = 0x14u;
        s_bld_last_menu_id = (int)id;
        s_bld_menu_selection = (int)s_bld_state.menu_sel[0x14];
        s_bld_menu_returned = -1;
        bld_menu_cells_in(id);
        if (text_menu_begin(&s_bld_table, &s_bld_window, id,
                            &s_bld_menu) == 1) {
            s_bld_pause = LOOP_BLD_PAUSE_MENU;
            s_bld_menu_selection = (int)s_bld_menu.selection;
            bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_OPEN);
            return 1;
        }
        /* Safety for a record outside the static menu table: answer the
         * current selection through the continuation without pausing. */
        bld_talk_continue(&s_bld_state, (int)s_bld_state.menu_sel[0x14]);
        return bld_bridge_enter_nested_talk();
    }
    return 0;
}

/* 1543:0CDE render pass for a blocking quantity (stock or ammo). Restores
 * the saved text cursor (3748/374E), prints the live buffer via 1E56:03F5
 * in the current window fg (2 / CGA 1), then erases the band from the
 * post-print cursor to the window right edge via 1F3D:01FB colour 0
 * (geometry recorded in BldState.num_rect_*). This clears stale trailing
 * digits after Backspace/ESC while leaving the digits themselves. */
static void bld_bridge_number_render(const char *buf, unsigned len)
{
    BldState *st = &s_bld_state;
    u16 x1, y1, x2, y2;
    s_bld_window.cur_x = s_bld_num_x;
    s_bld_window.cur_y = s_bld_num_y;
    if (buf && len > 0u && buf[0] != '\0') {
        (void)text_03f5_len(&s_bld_window, (const u8 *)buf, len);
    }
    x1 = (u16)((u32)(s_bld_window.left_x + s_bld_window.cur_x) << 3);
    y1 = (u16)((u32)(s_bld_window.top_y + s_bld_window.cur_y) << 3);
    x2 = (u16)(((u32)(s_bld_window.left_x + s_bld_window.width) << 3) - 1u);
    y2 = (u16)((u32)y1 + 7u);
    st->num_rect_x1 = x1;
    st->num_rect_y1 = y1;
    st->num_rect_x2 = x2;
    st->num_rect_y2 = y2;
    text_fill_rect_1fb(x1, y1, x2, y2, 0u);
    bld_bridge_sync_window_state();
}

/* Enter the host pause for a blocking F5 0x07/0x08 stock continuation
 * (wait_hold interactive mode). Returns 1 when a pause is active. */
static int bld_bridge_enter_stock(void)
{
    int kind = bld_stock_wait_kind(&s_bld_state);
    if (kind == 0)
        return 0;
    if (kind == (int)BLD_STOCK_WAIT_MENU7) {
        u16 id = 0x07u;
        s_bld_last_menu_id = (int)id;
        s_bld_menu_returned = -1;
        bld_menu_cells_in(id);
        if (text_menu_begin(&s_bld_table, &s_bld_window, id,
                            &s_bld_menu) == 1) {
            s_bld_pause = LOOP_BLD_PAUSE_STOCK_MENU;
            s_bld_menu_selection = (int)s_bld_menu.selection;
            bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_OPEN);
            return 1;
        }
        /* Safety outside the static menu table: answer the current shared
         * menu-7 selection without pausing (0B5E wrap applies in bld.c). */
        bld_stock_continue_menu(&s_bld_state,
                                (int)s_bld_state.menu_sel[0x07u]);
        return bld_bridge_enter_stock();
    }
    if (kind == (int)BLD_STOCK_WAIT_NUMBER) {
        s_bld_num_x = s_bld_window.cur_x;
        s_bld_num_y = s_bld_window.cur_y;
        s_bld_pause = LOOP_BLD_PAUSE_STOCK_NUMBER;
        bld_bridge_number_render(s_bld_state.stock_num_buf,
                                 (unsigned)s_bld_state.stock_num_len);
        return 1;
    }
    return 0;
}

/* Enter the host pause for a blocking F5 0x2C ammo-purchase continuation
 * (wait_hold interactive mode). Returns 1 when a pause is active. */
static int bld_bridge_enter_ammo(void)
{
    int kind = bld_ammo_wait_kind(&s_bld_state);
    if (kind == 0)
        return 0;
    if (kind == (int)BLD_AMMO_WAIT_MENU17) {
        u16 id = 0x17u;
        s_bld_last_menu_id = (int)id;
        s_bld_menu_selection = (int)s_bld_state.menu_sel[0x17];
        s_bld_menu_returned = -1;
        bld_menu_cells_in(id);
        if (text_menu_begin(&s_bld_table, &s_bld_window, id,
                            &s_bld_menu) == 1) {
            s_bld_pause = LOOP_BLD_PAUSE_AMMO_MENU;
            s_bld_menu_selection = (int)s_bld_menu.selection;
            bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_OPEN);
            return 1;
        }
        bld_ammo_continue_menu(&s_bld_state,
                               (int)s_bld_state.menu_sel[0x17]);
        return bld_bridge_enter_ammo();
    }
    if (kind == (int)BLD_AMMO_WAIT_NUMBER) {
        s_bld_num_x = s_bld_window.cur_x;
        s_bld_num_y = s_bld_window.cur_y;
        s_bld_pause = LOOP_BLD_PAUSE_AMMO_NUMBER;
        bld_bridge_number_render(s_bld_state.ammo_num_buf,
                                 (unsigned)s_bld_state.ammo_num_len);
        return 1;
    }
    if (kind == (int)BLD_AMMO_WAIT_KEY) {
        s_bld_pause = LOOP_BLD_PAUSE_AMMO_KEY;
        bld_input_event(LOOP_BLD_INPUT_EVENT_WAIT_KEY);
        return 1;
    }
    return 0;
}

/* Consume queued keys for the active pause. Returns 1 when the callback
 * answer is ready (pause cleared), 0 while still waiting for keys. */
static int bld_bridge_process_pause(void)
{
    if (s_bld_pause == LOOP_BLD_PAUSE_WAIT_KEY) {
        int key;
        if (bld_input_pop(&key)) {
            bld_input_event(LOOP_BLD_INPUT_EVENT_WAIT_KEY_CONSUMED);
        } else if (s_bld_wait_hold) {
            return 0;   /* SDL app: 1F3D:0259 blocks until a real key */
        } else {
            bld_input_event(LOOP_BLD_INPUT_EVENT_WAIT_KEY_AUTO);
        }
        s_bld_pause = LOOP_BLD_PAUSE_NONE;
        return 1;
    }
    if (s_bld_pause == LOOP_BLD_PAUSE_MENU) {
        while (s_bld_pause == LOOP_BLD_PAUSE_MENU && s_bld_in_count > 0u) {
            int key, r;
            unsigned prev_keys = s_bld_menu.key_count;
            unsigned prev_moves = s_bld_menu.move_count;
            unsigned prev_conf = s_bld_menu.confirm_count;
            (void)bld_input_pop(&key);
            r = text_menu_step(&s_bld_table, &s_bld_window, &s_bld_menu,
                               key);
            if (s_bld_menu.key_count > prev_keys)
                bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_KEY);
            if (s_bld_menu.move_count > prev_moves)
                bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_MOVE);
            if (s_bld_menu.confirm_count > prev_conf)
                bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_CONFIRM);
            if (r < 0) {
                s_bld_menu_returned = 0;
                s_bld_cb.menu_answer = 0;
                s_bld_cb.menu_ready = 1;
                s_bld_pause = LOOP_BLD_PAUSE_NONE;
                break;
            }
            s_bld_menu_selection = (int)s_bld_menu.selection;
            if (r == 1) {
                s_bld_menu_returned = (int)s_bld_menu.returned;
                s_bld_cb.menu_answer = (int)s_bld_menu.returned;
                s_bld_cb.menu_ready = 1;
                bld_menu_cells_out(s_bld_menu.menu_id, s_bld_menu.returned);
                s_bld_pause = LOOP_BLD_PAUSE_NONE;
                break;
            }
        }
        return s_bld_pause == LOOP_BLD_PAUSE_NONE;
    }
    if (s_bld_pause == LOOP_BLD_PAUSE_YESNO) {
        while (s_bld_pause == LOOP_BLD_PAUSE_YESNO && s_bld_in_count > 0u) {
            int key, r;
            unsigned prev_keys = s_bld_yesno.key_count;
            unsigned prev_conf = s_bld_yesno.confirm_count;
            (void)bld_input_pop(&key);
            r = text_yesno_step(&s_bld_window, &s_bld_yesno, key);
            if (s_bld_yesno.key_count > prev_keys)
                bld_input_event(LOOP_BLD_INPUT_EVENT_YESNO_KEY);
            if (s_bld_yesno.confirm_count > prev_conf)
                bld_input_event(LOOP_BLD_INPUT_EVENT_YESNO_CONFIRM);
            if (r < 0) {
                int def = s_bld_yesno_default < 0 ? 1
                                                  : s_bld_yesno_default;
                s_bld_yesno_answer = def;
                s_bld_cb.yesno_answer = def;
                s_bld_cb.yesno_ready = 1;
                s_bld_pause = LOOP_BLD_PAUSE_NONE;
                break;
            }
            if (r == 1) {
                s_bld_yesno_answer = (int)s_bld_yesno.returned;
                s_bld_cb.yesno_answer = (int)s_bld_yesno.returned;
                s_bld_cb.yesno_ready = 1;
                s_bld_pause = LOOP_BLD_PAUSE_NONE;
                break;
            }
        }
        return s_bld_pause == LOOP_BLD_PAUSE_NONE;
    }
    if (s_bld_pause == LOOP_BLD_PAUSE_STOCK_MENU) {
        while (s_bld_pause == LOOP_BLD_PAUSE_STOCK_MENU &&
               s_bld_in_count > 0u) {
            int key, r;
            unsigned prev_keys = s_bld_menu.key_count;
            unsigned prev_moves = s_bld_menu.move_count;
            unsigned prev_conf = s_bld_menu.confirm_count;
            (void)bld_input_pop(&key);
            r = text_menu_step(&s_bld_table, &s_bld_window, &s_bld_menu,
                               key);
            if (s_bld_menu.key_count > prev_keys)
                bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_KEY);
            if (s_bld_menu.move_count > prev_moves)
                bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_MOVE);
            if (s_bld_menu.confirm_count > prev_conf)
                bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_CONFIRM);
            if (r < 0) {
                /* Safety: confirm row 0 through the continuation. */
                s_bld_menu_returned = 0;
                bld_menu_cells_out(0x07u, 0u);
                s_bld_pause = LOOP_BLD_PAUSE_NONE;
                bld_stock_continue_menu(&s_bld_state, 0);
                break;
            }
            s_bld_menu_selection = (int)s_bld_menu.selection;
            if (r == 1) {
                s_bld_menu_returned = (int)s_bld_menu.returned;
                bld_menu_cells_out(0x07u, s_bld_menu.returned);
                s_bld_pause = LOOP_BLD_PAUSE_NONE;
                bld_stock_continue_menu(&s_bld_state,
                                        (int)s_bld_menu.returned);
                break;
            }
        }
        return s_bld_pause == LOOP_BLD_PAUSE_NONE;
    }
    if (s_bld_pause == LOOP_BLD_PAUSE_STOCK_NUMBER) {
        while (s_bld_pause == LOOP_BLD_PAUSE_STOCK_NUMBER &&
               s_bld_in_count > 0u) {
            int key;
            (void)bld_input_pop(&key);
            if (bld_stock_number_key(&s_bld_state, key)) {
                s_bld_pause = LOOP_BLD_PAUSE_NONE;
                break;
            }
            bld_bridge_number_render(s_bld_state.stock_num_buf,
                                     (unsigned)s_bld_state.stock_num_len);
        }
        return s_bld_pause == LOOP_BLD_PAUSE_NONE;
    }
    if (s_bld_pause == LOOP_BLD_PAUSE_AMMO_MENU) {
        while (s_bld_pause == LOOP_BLD_PAUSE_AMMO_MENU &&
               s_bld_in_count > 0u) {
            int key, r;
            unsigned prev_keys = s_bld_menu.key_count;
            unsigned prev_moves = s_bld_menu.move_count;
            unsigned prev_conf = s_bld_menu.confirm_count;
            (void)bld_input_pop(&key);
            r = text_menu_step(&s_bld_table, &s_bld_window, &s_bld_menu,
                               key);
            if (s_bld_menu.key_count > prev_keys)
                bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_KEY);
            if (s_bld_menu.move_count > prev_moves)
                bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_MOVE);
            if (s_bld_menu.confirm_count > prev_conf)
                bld_input_event(LOOP_BLD_INPUT_EVENT_MENU_CONFIRM);
            if (r < 0) {
                s_bld_menu_returned = 0;
                bld_menu_cells_out(0x17u, 0u);
                s_bld_pause = LOOP_BLD_PAUSE_NONE;
                bld_ammo_continue_menu(&s_bld_state, 0);
                break;
            }
            s_bld_menu_selection = (int)s_bld_menu.selection;
            if (r == 1) {
                s_bld_menu_returned = (int)s_bld_menu.returned;
                bld_menu_cells_out(0x17u, s_bld_menu.returned);
                s_bld_pause = LOOP_BLD_PAUSE_NONE;
                bld_ammo_continue_menu(&s_bld_state,
                                       (int)s_bld_menu.returned);
                break;
            }
        }
        return s_bld_pause == LOOP_BLD_PAUSE_NONE;
    }
    if (s_bld_pause == LOOP_BLD_PAUSE_AMMO_NUMBER) {
        while (s_bld_pause == LOOP_BLD_PAUSE_AMMO_NUMBER &&
               s_bld_in_count > 0u) {
            int key;
            (void)bld_input_pop(&key);
            if (bld_ammo_number_key(&s_bld_state, key)) {
                s_bld_pause = LOOP_BLD_PAUSE_NONE;
                break;
            }
            bld_bridge_number_render(s_bld_state.ammo_num_buf,
                                     (unsigned)s_bld_state.ammo_num_len);
        }
        return s_bld_pause == LOOP_BLD_PAUSE_NONE;
    }
    if (s_bld_pause == LOOP_BLD_PAUSE_AMMO_KEY) {
        int key;
        if (bld_input_pop(&key)) {
            bld_input_event(LOOP_BLD_INPUT_EVENT_WAIT_KEY_CONSUMED);
        } else if (s_bld_wait_hold) {
            return 0;
        } else {
            bld_input_event(LOOP_BLD_INPUT_EVENT_WAIT_KEY_AUTO);
        }
        s_bld_pause = LOOP_BLD_PAUSE_NONE;
        return 1;
    }
    return 1;
}

static void bld_bridge_after_status(void)
{
    if (!s_bld_active)
        return;
    if (s_bld_status == BLD_YIELD_INPUT) {
        if (s_bld_interactive && s_bld_pause == LOOP_BLD_PAUSE_NONE)
            (void)bld_bridge_enter_pause();
        return;
    }
    if (s_bld_status == BLD_YIELD_TEXT) {
        if (s_bld_interactive && s_bld_state.yield_op == 0xFBu &&
            !(s_bld_state.link && s_bld_state.link->key_read) &&
            !(s_bld_state.link && s_bld_state.link->scripted &&
              s_bld_state.link->key_buffer_read)) {
            int key;
            /* 1F3D:0259 wait-key: consume one staged key if supplied,
             * otherwise pause for one phase (LOOP_BLD_PAUSE_WAIT_KEY); the
             * next phase call consumes a late key or auto-acknowledges so a
             * bounded headless walk never hangs (WAIT_KEY_AUTO). A BldLink
             * with key_read (interactive) or scripted key_buffer_read owns
             * FB input (the verified wait/key path already ran in bld.c),
             * so the bridge does not pause or consume a second key. */
            if (bld_input_pop(&key))
                bld_input_event(LOOP_BLD_INPUT_EVENT_WAIT_KEY_CONSUMED);
            else
                s_bld_pause = LOOP_BLD_PAUSE_WAIT_KEY;
        }
        return;
    }
    if (s_bld_status == BLD_YIELD_DISPATCH) {
        /* F5 dispatcher asked to wait. A blocking stock continuation
         * (cases 0x07/0x08, wait_hold mode) owns the next menu/number wait;
         * likewise the blocking talk continuation (case 0x0C). */
        if (s_bld_interactive && !s_mission_active &&
            bld_stock_wait_kind(&s_bld_state) != 0) {
            (void)bld_bridge_enter_stock();
            return;
        }
        if (s_bld_interactive && !s_mission_active &&
            bld_ammo_wait_kind(&s_bld_state) != 0) {
            (void)bld_bridge_enter_ammo();
            return;
        }
        if (s_bld_interactive && bld_talk_wait_kind(&s_bld_state) != 0 &&
            !s_mission_active) {
            (void)bld_bridge_enter_nested_talk();
            return;
        }
        /* Faithful default: the next
         * phase_bld call resumes after the F5 (the original F5 is a plain
         * synchronous far call that ignores AX, 0FDC:01C0 0x355-0x363).
         * Opt-in strict pause: record the pending case and wait for
         * loop_bld_complete_dispatch. A mission-owned dispatch is a real
         * host-driven wait already (loop_mission_step resumes it), so it
         * keeps that path and is not double-paused. */
        if (s_bld_dispatch_wait && !s_mission_active) {
            s_bld_dispatch_pending = 1;
            s_bld_dispatch_outer = 0;
            s_bld_dispatch_case = (int)s_bld_state.yield_dispatch_case;
        }
        return;
    }
    s_bld_done = 1;
    /* Outer 0FDC:0008: after fn0FDC_01C0 returns on the FF exit flag it
     * calls 1CD3:0004(0x0E) once (file 0xb274: mov ax,0Eh; push ax;
     * call far 1CD3:0004; add sp,2). The rest of that outer function
     * (window/room post-processing) is out of scope. The original ignores
     * this call's AX; loop_bld_post_ff_result records it for audit only. */
    if (s_bld_status == BLD_HALT_FF && !s_bld_post_ff_done) {
        if (s_bld_dispatch_wait) {
            /* Strict pause: defer the outer call until the host completes
             * it (the epilogue also waits; see phase_bld). */
            s_bld_dispatch_pending = 1;
            s_bld_dispatch_outer = 1;
            s_bld_dispatch_case = 0x0E;
            return;
        }
        s_bld_run_outer_dispatch();
    }
}

/* 0FDC:0008 outer 1CD3:0004(0x0E) call, exactly once per terminal FF.
 * Returns the dispatcher AX (recorded for audit; the original discards it). */
static int s_bld_run_outer_dispatch(void)
{
    int ax;
    s_bld_post_ff_done = 1;
    if (s_bld_state.dispatch_cb)
        ax = s_bld_state.dispatch_cb(s_bld_state.dispatch_ctx, 0x0Eu,
                                     &s_bld_state);
    else
        ax = bld_dispatch_state(NULL, 0x0Eu, &s_bld_state);
    s_bld_post_ff_result = ax;
    s_bld_post_ff_count++;
    return ax;
}

/* Apply one outer-cleanup window step to the bridge window and append it to
 * the ledger (HARNESS audit; the original calls 1E56 directly outside the
 * interpreter, so no BLD_EV_* events are synthesized here - see loop.h). */
static void bld_outer_window_step(u8 kind, u16 arg, u16 arg2)
{
    if (s_bld_outer_n < LOOP_BLD_OUTER_STEPS) {
        s_bld_outer[s_bld_outer_n].kind = kind;
        s_bld_outer[s_bld_outer_n].arg = arg;
        s_bld_outer[s_bld_outer_n].arg2 = arg2;
        s_bld_outer_n++;
    }
    if (kind == (u8)LOOP_BLD_OUTER_WINDOW)
        (void)text_window_select(&s_bld_table, &s_bld_window, arg);
    else if (kind == (u8)LOOP_BLD_OUTER_CLEAR) {
        text_window_clear(&s_bld_window);
        /* 0FDC:015D 1E56:0281(4); 0FDC:0162 1E56:0388 clears window 4,
         * erasing the BLD entry scene image before 0800:4CAC(1) repaints. */
        if (s_bld_outer_n >= 2u &&
            s_bld_outer[s_bld_outer_n - 2u].kind ==
                (u8)LOOP_BLD_OUTER_WINDOW &&
            s_bld_outer[s_bld_outer_n - 2u].arg == 4u)
            world_panel_clear_win4(loop_world_panel_mut());
    }
}

/* Outer 0FDC:0008 epilogue (0FDC:015D..01BA), once per terminal FF on the
 * deferred outer boundary (loop.h). */
static void bld_outer_epilogue(void)
{
    if (s_bld_outer_done)
        return;
    s_bld_outer_done = 1;
    s_bld_outer_runs++;
    bld_outer_window_step((u8)LOOP_BLD_OUTER_WINDOW, 4u, 0u); /* 0FDC:015D */
    bld_outer_window_step((u8)LOOP_BLD_OUTER_CLEAR, 0u, 0u);  /* 0FDC:0162 */
    bld_outer_window_step((u8)LOOP_BLD_OUTER_WINDOW, 3u, 0u); /* 0FDC:0167 */
    bld_outer_cleanup(&s_bld_state);                          /* 0FDC:0172 */
    bld_outer_window_step((u8)LOOP_BLD_OUTER_UI,
                          s_bld_state.outer_ui_id,
                          s_bld_state.outer_ui_arg);
    /* 0FDC:017A: 0800:4CAC(1). The routine is the M2.3a panel composer
     * (`world_panel_draw`, clear = arg), so the body is not OPEN: run it.
     * It keeps the party rows, C-Bills field and window 4 interior. */
    if (s_bld_state.outer_ui_id == (u16)BLD_UI_0800_4CAC)
        (void)loop_world_panel_draw(&g, &s_bld_state,
                                    (int)s_bld_state.outer_ui_arg);
}

/* F4 key routing: an active BLD session owns the keyboard; keys are queued
 * for the interactive bridge (menus, Yes/No, wait-key) and never reach the
 * world. Returns 1 when consumed. */
static int bld_dispatch_key(int key)
{
    if (!s_bld_active)
        return 0;
    /* A terminal session is about to be unstaged by the deferred world
     * return; swallow the key rather than moving the world. A full input
     * queue also drops the key: while a BLD is active it never leaks to the
     * world. */
    if (!s_bld_done)
        (void)loop_bld_input_push(key);
    return 1;
}

void phase_bld(void)
{
    u16 w014a, w4fbc;
    /* Phase gate (verified, intentional): the original 0800 main loop runs
     * its Phase 6 BLD/text block only when w014A == 0 || w01A8 != 0, but
     * phase_bld models the SYNCHRONOUS 0FDC:01C0 interpreter that block
     * enters: once inside, the gate is not re-tested, w014A may still be 1
     * (the world map stays rendered), and dispatch case 0x25 clears w014A
     * from inside the script. Adding the 0800 gate here would be wrong;
     * w01A8 belongs to the deferred outer UI phase. Existing tests pin both
     * (case 0x25 clears GameState.w014A; a staged session runs with
     * g.w014A == 1). */
    if (!s_bld_active)
        return;
    /* M4.1: the F5 01 mission owns the world/key inner loop while the BLD
     * walk waits in BLD_YIELD_DISPATCH.  Step it once per phase; only when
     * it grades do we resume the script after the F5. */
    if (s_mission_active && loop_mission_step())
        return;
    /* Strict dispatch pause: the F5 dispatcher (or the deferred post-FF
     * outer 0x0E) is waiting for loop_bld_complete_dispatch. Do not resume
     * and do not run the outer epilogue yet. */
    if (s_bld_dispatch_pending)
        return;
    if (s_bld_done) {
        /* F4: a world-entered session is restored on the call AFTER its
         * terminal status, so the terminal status and text/trace FNV stay
         * auditable for one call (loop.h). The outer 0FDC:0008 epilogue
         * (window/UI sequence + conditional 135D:0004 state subset) rides
         * the same deferred boundary. */
        if (s_bld_status == BLD_HALT_FF)
            bld_outer_epilogue();
        if (s_world_bld)
            world_bld_return();
        return;
    }
    /* Staged mirror of the world-render gate [2A0F:014A]: case 0x25 clears
     * it inside the dispatcher; copy changes back after the walk. The
     * adapter mirror (w4FBA) feeds dispatch case 0x0A's colour select, and
     * w4FBC mirrors [56CE]:4FBC so case 0x2D's persistent 0 -> 1 write pair
     * is observable (same copy-in/copy-back shape as w014A). */
    w014a = g.w014A;
    w4fbc = g.w4FBC;
    s_bld_state.w014a = w014a;
    s_bld_state.w4fbc = w4fbc;
    s_bld_state.adapter = g.w4FBA;
    if (s_bld_interactive && s_bld_pause != LOOP_BLD_PAUSE_NONE) {
        int nested_kind = bld_talk_wait_kind(&s_bld_state);
        int stock_kind = bld_stock_wait_kind(&s_bld_state);
        int ammo_kind = bld_ammo_wait_kind(&s_bld_state);
        if (!bld_bridge_process_pause())
            return;   /* still waiting for keys; callback/ip untouched */
        if (stock_kind != 0) {
            /* A confirmed stock picker may stage the 0CDE numeric wait;
             * otherwise the trade is complete and BLD resumes after F5. */
            if (bld_bridge_enter_stock())
                return;
        } else if (ammo_kind != 0) {
            /* Ammo key waits advance the next weapon/end stage after the
             * key; menu/number continuations already ran in process_pause.
             * Any continuation may stage the next wait. */
            if (ammo_kind == (int)BLD_AMMO_WAIT_KEY)
                bld_ammo_key_dismiss(&s_bld_state);
            if (bld_bridge_enter_ammo())
                return;
        } else if (nested_kind != 0) {
            int ans = 0;
            if (nested_kind == (int)BLD_TALK_WAIT_MENU14)
                ans = s_bld_cb.menu_ready ? s_bld_cb.menu_answer
                                          : s_bld_menu_returned;
            s_bld_cb.menu_ready = 0;
            bld_talk_continue(&s_bld_state, ans);
            if (bld_bridge_enter_nested_talk())
                return;   /* next nested wait staged; keep IP parked */
        }
        s_bld_status = bld_resume(s_bld_img, s_bld_len, &s_bld_state,
                                  s_bld_step_cap);
        bld_bridge_after_status();
    } else {
        if (!s_bld_started) {
            s_bld_status = bld_run_yield(s_bld_img, s_bld_len, &s_bld_state,
                                         s_bld_step_cap);
            s_bld_started = 1;
        } else {
            s_bld_status = bld_resume(s_bld_img, s_bld_len, &s_bld_state,
                                      s_bld_step_cap);
        }
        bld_bridge_after_status();
    }
    if (s_bld_state.w014a != w014a)
        g.w014A = s_bld_state.w014a;
    if (s_bld_state.w4fbc != w4fbc)
        g.w4FBC = s_bld_state.w4fbc;
}

/* HARNESS staging for phase_combat (not ported behavior). Persists until
 * restaged; NULL clears to unstaged. */
static u8 s_combat_story[8 * BATTLE_STORY_STRIDE];
static int s_combat_has_story;
static BattleOrder s_combat_orders[BATTLE_UNITS];
static int s_combat_has_orders;
static u8 s_combat_records[BATTLE_INFANTRY_RECORDS][BATTLE_INFANTRY_STRIDE];
static int s_combat_has_records;
static LoopCombatMap s_combat_map;
static int s_combat_has_map;
static LoopCombatPos s_combat_party_pos[4];
static LoopCombatPos s_combat_enemy_pos[4];
static int s_combat_has_positions;
static LoopCombatPlan s_combat_plan = LOOP_COMBAT_PLAN_SCRIPTED;
static BattleState s_combat_start;
static BattleState s_combat_last;
static int s_combat_rounds;
static int s_combat_shots;
static LoopCombatTraitor s_combat_traitor;
static LoopCombatSetupCb s_combat_setup_cb;
static void *s_combat_setup_user;
static BattleHealCb s_combat_heal_cb;
static void *s_combat_heal_user;
static BattleSalvageCb s_combat_salvage_cb;
static void *s_combat_salvage_user;
static BattleSwapCb s_combat_swap_cb;
static void *s_combat_swap_user;
static LoopCombatResult s_combat_result;
static BattleSalvageResult s_combat_salvage;
static BattleLootSwapResult s_combat_loot_swap;
static int s_combat_salvage_ran;
static int s_combat_loot_swap_ran;
static int s_combat_death_pending;
/* M3.3a battle presentation bridge (headless default). */
static LoopBattlePresentFn s_battle_present_cb;
static void *s_battle_present_user;
static const char *s_battle_shot_path;
static LoopBattleViewAudit s_battle_view;
/* Fire-FX stream index (DS:0x41D8 7C 7D 7C FF), advanced once per battle
 * view draw and reset with the view. */
static int s_battle_fx_step;

void loop_stage_combat_story(const u8 *story, size_t stride)
{
    int i;
    if (!story) {
        s_combat_has_story = 0;
        return;
    }
    for (i = 0; i < 8; i++) {
        size_t n = stride < BATTLE_STORY_STRIDE ? stride
                                                : BATTLE_STORY_STRIDE;
        memset(s_combat_story + (size_t)i * BATTLE_STORY_STRIDE, 0,
               BATTLE_STORY_STRIDE);
        memcpy(s_combat_story + (size_t)i * BATTLE_STORY_STRIDE,
               story + (size_t)i * stride, n);
    }
    s_combat_has_story = 1;
}

void loop_stage_combat_orders(const BattleOrder orders[BATTLE_UNITS])
{
    if (!orders) {
        s_combat_has_orders = 0;
        return;
    }
    memcpy(s_combat_orders, orders, sizeof s_combat_orders);
    s_combat_has_orders = 1;
}

void loop_stage_combat_records(
    const u8 records[BATTLE_INFANTRY_RECORDS][BATTLE_INFANTRY_STRIDE])
{
    if (!records) {
        s_combat_has_records = 0;
        return;
    }
    memcpy(s_combat_records, records, sizeof s_combat_records);
    s_combat_has_records = 1;
}

void loop_stage_combat_map(const LoopCombatMap *map)
{
    if (!map) {
        s_combat_has_map = 0;
        return;
    }
    s_combat_map = *map;
    if (s_combat_map.segment_len > BATTLE_MAP_RAW_MAX)
        s_combat_map.segment_len = BATTLE_MAP_RAW_MAX;
    if (s_combat_map.window_len > BATTLE_MAP_MAX)
        s_combat_map.window_len = BATTLE_MAP_MAX;
    s_combat_has_map = 1;
}

void loop_stage_combat_positions(const LoopCombatPos party[4],
                                 const LoopCombatPos enemy[4])
{
    if (!party || !enemy) {
        s_combat_has_positions = 0;
        return;
    }
    memcpy(s_combat_party_pos, party, sizeof s_combat_party_pos);
    memcpy(s_combat_enemy_pos, enemy, sizeof s_combat_enemy_pos);
    s_combat_has_positions = 1;
}

void loop_stage_combat_traitor(const LoopCombatTraitor *t)
{
    if (!t) {
        memset(&s_combat_traitor, 0, sizeof s_combat_traitor);
        return;
    }
    s_combat_traitor = *t;
}

void loop_stage_combat_setup_cb(LoopCombatSetupCb cb, void *user)
{
    s_combat_setup_cb = cb;
    s_combat_setup_user = cb ? user : NULL;
}

void loop_stage_combat_heal_cb(BattleHealCb cb, void *user)
{
    s_combat_heal_cb = cb;
    s_combat_heal_user = cb ? user : NULL;
}

void loop_stage_combat_salvage_cb(BattleSalvageCb cb, void *user)
{
    s_combat_salvage_cb = cb;
    s_combat_salvage_user = cb ? user : NULL;
}

void loop_stage_combat_swap_cb(BattleSwapCb cb, void *user)
{
    s_combat_swap_cb = cb;
    s_combat_swap_user = cb ? user : NULL;
}

void loop_set_combat_plan(LoopCombatPlan plan)
{
    s_combat_plan = plan;
}

LoopCombatPlan loop_combat_plan(void)
{
    return s_combat_plan;
}

const BattleState *loop_combat_last(void)
{
    return &s_combat_last;
}

const BattleState *loop_combat_start(void)
{
    return &s_combat_start;
}

int loop_combat_rounds(void)
{
    return s_combat_rounds;
}

int loop_combat_shots(void)
{
    return s_combat_shots;
}

const LoopCombatResult *loop_combat_result(void)
{
    return &s_combat_result;
}

/* Apply the final BattleState to an 8-slot story snapshot per the verified
 * field mapping (slots occupied at staging only), then emit 8 slots of
 * stride bytes. snapshot may be NULL (all slots treated as empty). */
static void combat_storyout_apply(u8 *story, size_t stride,
                                  const u8 *snapshot, const BattleState *b)
{
    u8 buf[8 * BATTLE_STORY_STRIDE];
    int i;
    if (!story || stride == 0 || !b)
        return;
    memset(buf, 0, sizeof buf);
    if (snapshot)
        memcpy(buf, snapshot, sizeof buf);
    for (i = 0; i < 8; i++) {
        const BattleUnit *u = &b->units[(i < 4) ? i : 12 + (i - 4)];
        u8 *sl = buf + (size_t)i * BATTLE_STORY_STRIDE;
        if (sl[0] == 0x00 || sl[0] == 0xFF)
            continue; /* empty at staging: no unit was set up */
        sl[0] = u->story_byte0; /* 0xFF when killed (A6 0EC0:0A35) */
        memcpy(sl + 0x11, u->armor, BATTLE_LOCS);
        memcpy(sl + 0x1C, u->structure, BATTLE_STRUCT);
        memcpy(sl + 0x24, u->actuators, 4);
        memcpy(sl + 0x33, u->crit_slots, 35);
        /* Ammo base is C74B = story +0x27 (1AE8:0245 verified); written
         * after the actuators because +0x27 overlaps the unverified
         * actuator[3] byte (memory-map Mech Data). */
        memcpy(sl + 0x27, u->ammo_stage, BATTLE_TARGET_STAGES);
    }
    for (i = 0; i < 8; i++) {
        size_t n = stride < BATTLE_STORY_STRIDE ? stride : BATTLE_STORY_STRIDE;
        memcpy(story + (size_t)i * stride, buf + (size_t)i * BATTLE_STORY_STRIDE,
               n);
    }
}

/* Out-of-band story writeback: copy the staged snapshot into a local buffer
 * (never mutate s_combat_story), apply the final BattleState per verified
 * field mapping for slots occupied at staging, then emit 8 slots of stride
 * bytes. See loop.h. */
void loop_combat_story_out(u8 *story, size_t stride)
{
    combat_storyout_apply(story, stride,
                          s_combat_has_story ? s_combat_story : NULL,
                          &s_combat_last);
}

/* Count alive non-fled units on a side (harness loop predicate). */
static int combat_side_up(const BattleState *b, BattleSide side)
{
    int i, n = 0;
    for (i = 0; i < BATTLE_UNITS; i++) {
        if (b->units[i].alive && !b->units[i].fled &&
            b->units[i].side == (u8)side)
            n++;
    }
    return n;
}

/* 183B:000A formation deltas, read as signed bytes at DS:0x3A26/0x3A2A
 * (4 entries) and DS:0x3A16/0x3A1E (8 entries); file 0x3DBC6 in the frozen
 * UNBTECH.exe (unique byte signature). Verified mapping (UNBTECH_183B.asm:
 * 185-274):
 *   - story slots 0..3 (non-empty, stride 0x7D at C724) -> combat slots
 *     0..3 (4004/4036/406A) use the 4-entry 3A26/3A2A table;
 *   - C614 records 0..7 with record byte +0xC >= 8 -> combat slots 4..11
 *     (400C/403E/4072) use the 8-entry 3A16/3A1E table;
 *   - enemy slots 12..15 (4014/4046/407A) come from the spawner 0DAB:0D3D,
 *     not from these tables.
 * Each delta is applied to the saved cursor through 0800:191B packed
 * stepping (battle_coord_step), exactly like the init loop, and the cursor
 * is restored via 0800:186F for the next unit. */
static const s8 FORMATION_STORY_DX[4] = { 0, 0, 3, -3 };
static const s8 FORMATION_STORY_DY[4] = { -2, 4, 1, 1 };
static const s8 FORMATION_RECORD_DX[8] = { 0, 0, 0, 1, -1, 1, -1, 1 };
static const s8 FORMATION_RECORD_DY[8] = { 0, -1, 1, 0, 0, -1, 1, 1 };

/* AI plan positions (HARNESS staging; the AI path never starts units all at
 * 0). Explicit staged positions win; otherwise the verified formation
 * deltas are applied around the saved game cursor (A44B/A44D copied from
 * g.cursor_x/y into b.cursor_x/y by phase_combat). */
static void combat_stage_positions(BattleState *b)
{
    int i, k;
    u16 cx, cy;
    if (s_combat_has_positions) {
        for (i = 0; i < 4; i++) {
            if (b->units[i].alive) {
                b->units[i].x = (int)s_combat_party_pos[i].x;
                b->units[i].y = (int)s_combat_party_pos[i].y;
            }
            if (b->units[12 + i].alive) {
                b->units[12 + i].x = (int)s_combat_enemy_pos[i].x;
                b->units[12 + i].y = (int)s_combat_enemy_pos[i].y;
            }
        }
        return;
    }
    cx = b->cursor_x;
    cy = b->cursor_y;
    /* 4-entry table: story slots 0..3 -> units 0..3 (C maps story i<4 to
     * unit i). k advances only for non-empty slots, as in the original. */
    k = 0;
    for (i = 0; i < 4; i++) {
        u16 x = cx, y = cy;
        if (!b->units[i].alive)
            continue;
        battle_coord_step(&x, &y, FORMATION_STORY_DX[k], FORMATION_STORY_DY[k]);
        b->units[i].x = (int)x;
        b->units[i].y = (int)y;
        k++;
    }
    /* 8-entry table: C614 records 0..7 -> unit slots 4..11. C models the
     * records (infantry_records) but those slots are never alive from
     * battle_setup_story, so the position writes mirror the original
     * 400C/403E arrays without changing AI targeting (OPEN until C1
     * spawner/infantry units are modeled). */
    k = 0;
    for (i = 0; i < 8; i++) {
        u16 x = cx, y = cy;
        if (b->infantry_records[i][0] == 0xFF)
            continue;
        if (b->infantry_records[i][0x0C] < 8)
            continue;
        battle_coord_step(&x, &y, FORMATION_RECORD_DX[k], FORMATION_RECORD_DY[k]);
        b->units[4 + i].x = (int)x;
        b->units[4 + i].y = (int)y;
        k++;
    }
    /* Enemy slots 12..15: spawner 0DAB:0D3D is C1 (OPEN). HARNESS default
     * is the saved cursor, overridden by explicit position staging. */
    for (i = 12; i < 16; i++) {
        if (!b->units[i].alive)
            continue;
        b->units[i].x = (int)cx;
        b->units[i].y = (int)cy;
    }
}

/* --- M3.1 natural encounters + spawner integration -------------------
 * Decoded from reko/segments/UNBTECH_183B.asm (000A setup 1..0xA1/01B8..0356,
 * 28DB 4519..4685), UNBTECH_0800.asm (encounter roll 287..302), the 0DAB:0D3D
 * spawner audit (docs/combat-system.md 20.3e) and docs/world-map.md 17. */
static LoopCombatSource s_combat_source = LOOP_COMBAT_SOURCE_STAGED;
static LoopNaturalResult s_natural;
static LoopNaturalResult s_arena;

void loop_set_combat_source(LoopCombatSource source)
{
    s_combat_source = source;
}

LoopCombatSource loop_combat_source(void)
{
    return s_combat_source;
}

const LoopNaturalResult *loop_natural_result(void)
{
    return &s_natural;
}

int loop_stage_natural_bld(const BldState *bs)
{
    if (!bs) {
        s_game_bld_valid = 0;
        memset(&s_game_bld, 0, sizeof s_game_bld);
        return 0;
    }
    s_game_bld = *bs;
    s_game_bld_valid = 1;
    return 1;
}

const BldState *loop_natural_bld(void)
{
    return s_game_bld_valid ? &s_game_bld : NULL;
}

const LoopNaturalResult *loop_arena_result(void)
{
    return &s_arena;
}

/* Stage the [1DE9] tile map for a battle: explicit HARNESS staging wins;
 * otherwise the live world render segment is used, exactly like the original
 * encounter (183B:000A arg 0 loads no map, it runs on the world renderer's
 * segment). With neither, battle_init's open-map default stays. */
static void combat_stage_map(BattleState *b)
{
    if (s_combat_has_map) {
        u16 seg = s_combat_map.segment_len;
        u16 win = s_combat_map.window_len
                      ? s_combat_map.window_len : BATTLE_MAP_MAX;
        memcpy(b->map.raw, s_combat_map.segment, seg);
        b->map.raw_len = seg;
        memset(b->map.props, 0, sizeof b->map.props);
        if (seg > MAP_WINDOW_PROP_OFF) {
            u16 n = (u16)(seg - MAP_WINDOW_PROP_OFF);
            if (n > win)
                n = win;
            memcpy(b->map.props, s_combat_map.segment + MAP_WINDOW_PROP_OFF, n);
        }
        b->map.len = win;
        b->map.gate = s_combat_map.gate;
        b->map.base = 0;
        return;
    }
    {
        u8 *seg = loop_world_segment_mut();
        if (seg) {
            memcpy(b->map.raw, seg, BATTLE_MAP_RAW_MAX);
            b->map.raw_len = BATTLE_MAP_RAW_MAX;
            memcpy(b->map.props, seg + MAP_WINDOW_PROP_OFF, BATTLE_MAP_MAX);
            b->map.len = BATTLE_MAP_MAX;
            b->map.gate = (u8)loop_world_gate(); /* [0150] */
            b->map.base = 0;
        }
    }
}

/* 183B:000A story staging: slots 0..3 are the party (aC724), slots 4..7 are
 * enemy room slots (FF for a normal encounter; the spawner fills them).
 * all_slots=1 is the arena/mission path, which uses all 8 live slots. */
static void combat_bld_story(u8 *out, const BldState *bs, int all_slots)
{
    int i;
    memset(out, 0xFF, BATTLE_STORY_SLOTS * BATTLE_STORY_STRIDE);
    if (!bs)
        return;
    for (i = 0; i < BATTLE_STORY_SLOTS; i++) {
        if (!all_slots && i >= 4)
            continue;
        memcpy(out + (size_t)i * BATTLE_STORY_STRIDE, bs->room.story[i],
               BATTLE_STORY_STRIDE);
    }
}

/* 183B:000A setup subset (1..0xA1 clear, 01B8..02D2 placement, 02E4 spawner,
 * 0312..0356 active scan + 28DB). Fills the BattleState from bs and the live
 * cursor; aud (required) records the observable result. Returns 1 on success.
 * The cursor is left unchanged (the original restores it with 0800:186F
 * after each formation unit). */
static int combat_stage_from_bld(BattleState *b, BldState *bs, int spawn,
                                 int all_story, int arg, u8 rng[3],
                                 LoopNaturalResult *aud)
{
    u8 storybuf[BATTLE_STORY_SLOTS * BATTLE_STORY_STRIDE];
    BattleSpawnResult sr;
    int i, k, any;

    if (!b || !bs || !rng || !aud)
        return 0;
    memset(aud, 0, sizeof *aud);
    aud->ran = 1;
    aud->spawn = spawn;
    aud->scene_arg = arg;
    /* 183B:056B: [55F8]:3992 = 0 at entry (the shared UI word the flee
     * and attack paths rewrite).  [bp+6] arg is kept for 06D1. */
    b->flag_3992 = 0;
    b->setup_arg = (u16)arg;
    /* 183B:0057/0062: only arg 0 saves 4024/4056 into the D390/D392 rows
     * (arena/mission args 1..3 skip the loop entirely). */
    if (arg == 0) {
        for (i = 0; i < 8; i++) {
            bs->pos_rec[i].x = bs->pos_save_x[i];
            bs->pos_rec[i].y = bs->pos_save_y[i];
        }
        aud->saved_positions = 1;
    }
    combat_bld_story(storybuf, bs, all_story);
    {
        /* battle_setup_story calls battle_init, which zeroes the whole
         * state including the caller-staged cursor A44B/A44D (183B:000A
         * saves it at 01B8 and the spawner/28DB read it). */
        u16 cx = b->cursor_x, cy = b->cursor_y;
        battle_setup_story(b, storybuf, BATTLE_STORY_STRIDE);
        b->cursor_x = cx;
        b->cursor_y = cy;
    }
    memcpy(b->infantry_records, bs->units, sizeof b->infantry_records);
    b->c620 = bs->units[0x0C];
    b->d346 = (u8)g.starmap_flag;
    for (i = 0; i < BATTLE_UNITS; i++) {
        if (i < (int)BLD_D55E_CAP)
            b->units[i].d55e = bs->d55e[i];
        if (i < (int)BLD_SPAWN_N)
            b->units[i].display_409a = bs->pos_409a[i];
    }
    /* Records 0..7 occupy combat slots 4..11 (the 4072 gate): alive when the
     * record is occupied and C620 >= 8, exactly the 183B:01DC filter. */
    for (i = 0; i < 8; i++) {
        BattleUnit *u = &b->units[4 + i];
        const u8 *rec = b->infantry_records[i];
        u->x = 0xFFFF;
        u->y = 0xFFFF;
        if (rec[0] != 0xFF && rec[0x0C] >= 8) {
            u->alive = 1;
            u->side = SIDE_PARTY;
            u->kind = KIND_HUMAN;
            u->occupied = 1;
            u->inf_armor = rec[0x0D];
            u->inf_move_mp = rec[0x02];
        }
    }
    /* Records 8..15 mirror combat slots 16..23 (the spawner clears/replaces
     * slots 12..23 in a normal encounter; the arena path keeps them). */
    for (i = 8; i < 16; i++) {
        BattleUnit *u = &b->units[8 + i];
        const u8 *rec = b->infantry_records[i];
        u->x = 0xFFFF;
        u->y = 0xFFFF;
        if (rec[0] != 0xFF && rec[0x0C] >= 8) {
            u->alive = 1;
            u->side = SIDE_ENEMY;
            u->kind = KIND_HUMAN;
            u->occupied = 1;
            u->inf_armor = rec[0x0D];
            u->inf_move_mp = rec[0x02];
        }
    }
    {   /* 183B:01B8..02D2 placement with the verified formation tables. */
        u16 cx = b->cursor_x, cy = b->cursor_y;
        k = 0;
        for (i = 0; i < 8; i++) {
            BattleUnit *u = &b->units[4 + i];
            u16 x, y;
            if (!u->alive)
                continue;
            x = cx;
            y = cy;
            battle_coord_step(&x, &y, FORMATION_RECORD_DX[k],
                              FORMATION_RECORD_DY[k]);
            u->x = (int)x;
            u->y = (int)y;
            /* 183B:01F8: 400C/403E = cursor, inc 4072 (the cursor is
             * restored by 0800:186F after each placement). */
            BLD_REC_X(bs, i) = cx;
            BLD_REC_Y(bs, i) = cy;
            BLD_REC_ACTIVE(bs, i)++;
            k++;
        }
        k = 0;
        for (i = 0; i < 4; i++) {
            BattleUnit *u = &b->units[i];
            u16 x, y;
            if (!u->alive)
                continue; /* original tests only byte0 != FF; 00 is unused */
            x = cx;
            y = cy;
            battle_coord_step(&x, &y, FORMATION_STORY_DX[k],
                              FORMATION_STORY_DY[k]);
            u->x = (int)x;
            u->y = (int)y;
            bs->pos_4004[i] = cx;      /* 183B:025E writes 4004/4036 */
            bs->pos_4036[i] = cy;
            bs->pos_406a[i]++;
            k++;
        }
    }
    b->d330 = g.rng_mask;
    b->d335 = g.cooldown_a;
    b->d331 = bs->state[0x25];
    b->d332 = bs->state[0x26];
    b->d333 = bs->state[0x27];
    b->w374a = bs->ui_53ec_374a;
    b->credits = g.credits;
    combat_stage_map(b);
    /* 183B:04E6: arg 2 repaints the map (1314/18EF/0E4B/06C3). The state
     * side (1314 + 1DF8) runs; the presentation calls are HARNESS. */
    if (arg == 2) {
        battle_map_rebuild_1314(b);
        battle_map_update_base(b);
        aud->render_map = 1;
    }
    /* 183B:04BE: [5474]:3772 invasion word prints DS:3452 and waits for a
     * key before the unit loop (presentation HARNESS; the latch is exact). */
    if (bs->invasion_3772 != 0)
        aud->invasion_prompt = 1;
    if (spawn) {
        if (battle_spawn_enemies(b, rng, &sr) != 0)
            return 0;
        b->death_anim_type = 0x000F; /* 183B:02F4 [55EC]:37FE = 0F */
        aud->spawn_draws = sr.draws;
        aud->spawn_rejections = sr.rejections;
        memcpy(aud->spawn_rng_end, sr.rng_end, 3);
        aud->record_mask = sr.record_mask;
        aud->story_mask = sr.story_mask;
        aud->active_mask = sr.active_mask;
        memcpy(aud->x, sr.x, sizeof aud->x);
        memcpy(aud->y, sr.y, sizeof aud->y);
        memcpy(aud->selector, sr.selector, sizeof aud->selector);
        aud->cap_hit = sr.cap_hit;
    }
    any = 0;
    for (i = 12; i < BATTLE_UNITS; i++) {
        if (!spawn) {
            /* Arena path: the extended slots come from the live 4014/4046
             * arrays staged before the synchronous 183B call (exact
             * provenance OPEN; HARNESS uses the session mirrors). */
            if (b->units[i].alive) {
                b->units[i].x = (int)bs->pos_4014[i];
                b->units[i].y = (int)bs->pos_4046[i];
            }
        }
        if (b->units[i].alive && (u16)b->units[i].x != 0xFFFF &&
            (u16)b->units[i].y != 0xFFFF)
            any = 1;
    }
    aud->active_ext = any;
    if (spawn) {
        aud->scan_28db = any ? battle_setup_scan_28db(b) : 0;
        aud->engaged = aud->scan_28db;
    } else {
        aud->engaged = 1; /* 183B:047C: arg != 0 forces [bp-0Ah] = 1 */
        aud->forced_engaged = 1;
    }
    return 1;
}

/* 183B:000A round loop (0x458C shape) with the AI plan. The presentation
 * sink (M3.3a) is called at setup and after every round; NULL keeps the
 * engine headless with no state or RNG effect. */
static void combat_run_ai(BattleState *b, u8 rng[3], int *rounds_out,
                          int *shots_out)
{
    int rounds = 0, shots = 0;
    char line[24];
    battle_set_sound_cb(loop_battle_sound_cb, NULL);
    combat_present(b, LOOP_BATTLE_MSG_SETUP, NULL);
    while (rounds < 64 && b->combat_active &&
           combat_side_up(b, SIDE_PARTY) > 0 &&
           combat_side_up(b, SIDE_ENEMY) > 0) {
        shots += battle_run_round_ai(b, rng, combat_weapons);
        rounds++;
        /* 183B:08A0 gate before the rout check; 0CA1 cleanup. */
        if (b->combat_active && b->d333 != 0 && b->w374a != 0)
            battle_traitor_cleanup(b);
        snprintf(line, sizeof line, "ROUND %d", rounds);
        combat_present(b, LOOP_BATTLE_MSG_ROUND, line);
        if (battle_post_round_rout(b, rng))
            break;
    }
    battle_set_sound_cb(NULL, NULL);
    if (rounds_out)
        *rounds_out = rounds;
    if (shots_out)
        *shots_out = shots;
}

/* 183B finish/outcome subset (see loop.h phase_combat): fled -> ELUDE;
 * [014A]==0 -> PARTY_WIPE; else the victory path in exact epilogue order:
 * 117C..124C 04F9 salvage gate/body -> 1081 wrap-up -> 1251 tail
 * (0DAB:094B cash -> 094B swap tail -> D335=0 at 125A -> 127B heal sum and
 * 1431:000A(0) request at 12B4). */
static void combat_apply_outcome(BattleState *b, u8 rng[3])
{
    s_combat_salvage_ran = 0;
    s_combat_loot_swap_ran = 0;
    memset(&s_combat_salvage, 0, sizeof s_combat_salvage);
    memset(&s_combat_loot_swap, 0, sizeof s_combat_loot_swap);
    if (b->fled) {
        battle_wrap_up(b, OUTCOME_ELUDE, rng);
        return;
    }
    if (!b->combat_active) {
        b->party_wipe = 1;
        s_combat_death_pending = 1; /* 0800:0496 prompt is a main-loop block */
        battle_wrap_up(b, OUTCOME_PARTY_WIPE, rng); /* no-op */
        return;
    }
    /* 183B:117C..124C: four-condition gate, then 0DAB:04F9. The helper
     * records the gate mask even when it is not all four bits. */
    s_combat_salvage_ran = battle_salvage_wrecks(b, rng, s_combat_salvage_cb,
                                                s_combat_salvage_user,
                                                &s_combat_salvage);
    battle_wrap_up(b, OUTCOME_VICTORY, rng);
    /* 183B:1251 tail subset: 0DAB:094B pocket loot, its 094B swap tail,
     * D335=0 (125A), missing-HP sum + 1431:000A(0) request (127B..12B4). */
    battle_pocket_loot(b, rng, &b->loot);
    s_combat_loot_swap_ran = battle_loot_apply_swaps(
        b, &b->loot, s_combat_swap_cb, s_combat_swap_user, &s_combat_loot_swap);
    b->d335 = 0;
    b->heal_sum = battle_heal_sum(b);
    if (b->heal_sum != 0) {
        b->heal_request = 1;
        if (s_combat_heal_cb)
            s_combat_heal_cb(0, s_combat_heal_user);
    }
}

/* 183B:141A epilogue: for i < 8, 4024/4056 <- D390/D392 saved words,
 * 397C/396C = FF, 40AA = 10. The D390 rows were filled from 4024/4056 at
 * 183B:0067..00A1 for arg 0 (arena args 1/2 skip the save, so they restore
 * whatever the rows hold). */
static void combat_restore_141a(BldState *bs)
{
    int i;
    if (!bs)
        return;
    for (i = 0; i < 8; i++) {
        bs->pos_save_x[i] = bs->pos_rec[i].x;
        bs->pos_save_y[i] = bs->pos_rec[i].y;
        bs->pos_4004[16 + i] = bs->pos_rec[i].x;
        bs->pos_4036[16 + i] = bs->pos_rec[i].y;
        bs->pos_4014[8 + i] = bs->pos_rec[i].x;
        bs->pos_4046[8 + i] = bs->pos_rec[i].y;
        bs->pos_397c[i] = 0xFF;
        bs->pos_396c[i] = 0xFF;
        bs->pos_409a[16u + (unsigned)i] = 0x10;   /* 40AA[i] */
    }
    bld_pos_409a_aliases(bs);
}

/* Mirror the battle-mutated shared arrays back into bs (the original runs on
 * one memory image). story is the post-setup 8x0x7D snapshot so enemy slots
 * filled by the spawner are written back too. */
static void combat_bld_return(BattleState *b, BldState *bs,
                              const u8 *story_snapshot)
{
    int i;
    if (!b || !bs)
        return;
    combat_storyout_apply(&bs->room.story[0][0], BLD_STORY_STRIDE,
                          story_snapshot, b);
    memcpy(bs->units, b->infantry_records, sizeof bs->units);
    for (i = 0; i < BATTLE_UNITS; i++) {
        /* 4004/4036/406A are the story+enemy arrays (slots 0..3 and
         * 12..23); slots 4..11 use 400C/403E/4072, which BldState does not
         * model (OPEN). */
        if (i < 4 || i >= 12) {
            bs->pos_4004[i] = (u16)b->units[i].x;
            bs->pos_4036[i] = (u16)b->units[i].y;
            bs->pos_406a[i] = (u16)(b->units[i].alive ? 1 : 0);
        } else {
            /* record slots 0..7 -> 400C/403E/4072 (183B:0CA1 clears 4072
             * when a record is destroyed; 0A49 sets it on activation). */
            BLD_REC_X(bs, i - 4) = (u16)b->units[i].x;
            BLD_REC_Y(bs, i - 4) = (u16)b->units[i].y;
            BLD_REC_ACTIVE(bs, i - 4) = (u16)(b->units[i].alive ? 1 : 0);
        }
        bs->pos_393c[i] = b->units[i].marker_393c;
        if (i >= 12) {
            bs->pos_4014[i] = (u16)b->units[i].x;
            bs->pos_4046[i] = (u16)b->units[i].y;
            bs->pos_407a[i] = (u16)(b->units[i].alive ? 1 : 0);
        }
    }
    for (i = 0; i < BATTLE_INFANTRY_RECORDS && i < (int)BLD_SPAWN_N; i++)
        bs->pos_40a2[i] = b->unit_40a2[i];
    for (i = 0; i < BATTLE_UNITS && i < (int)BLD_D55E_CAP; i++)
        bs->d55e[i] = b->units[i].d55e;
    for (i = 0; i < (int)BLD_SPAWN_N && i < BATTLE_UNITS; i++)
        bs->pos_409a[i] = b->units[i].display_409a;
    bld_pos_409a_aliases(bs);
    for (i = 0; i < (int)BLD_MARK_N && i < 64; i++) {
        bs->d457[i] = b->marker_d457[i];
        bs->d497[i] = b->marker_d497[i];
        bs->d4d7[i] = b->marker_d4d7[i];
        bs->d517[i] = b->marker_d517[i];
    }
    bs->d557 = (u8)b->marker_d557;
    bs->ui_3992 = b->flag_3992;            /* [55F8]:3992 shared UI word */
    bs->state[0x24] = b->d330;             /* D330 */
    bs->state[0x25] = b->d331;             /* D331 */
    bs->state[0x26] = b->d332;             /* D332 */
    bs->state[0x27] = b->d333;             /* D333 */
    bs->state[0x29] = b->d335;             /* D335 */
    bs->ui_53ec_374a = b->w374a;           /* [53EC]:374A */
    combat_restore_141a(bs);              /* 183B:141A */
}

/* 183B:136D..13D5 arena verdict subset (zero RNG).  Entry from the finish
 * epilogue only when a battle ran and the 183B arg is 1 or 2 (1037/1057);
 * arg 1 only prints DS:0x398B ("return to base"), so the state write is
 * arg 2's:
 *   [55FC]:014A == 0            -> 1379 no write
 *   [55EE]:3772 != 0            -> 13E2 eluded path, no write
 *   [bp-0Ch] != 0               -> 141A no write, where [bp-0Ch] is set at
 *                                  183B:0D09 iff D32F != 0 && 406A[0] != 0
 *                                  && 0x900 < 4004[0] < 0xA07 (escaped)
 *   else D32D (D30C[0x21]) = 1, and 0 when C724[0] == 0xFF (boos text).
 * D32D is the arena win/loss byte ARENA.BLD reads with F7 21 to pay the
 * 500-credit award or run the loss branch. */
static void combat_arena_verdict(BldState *bs)
{
    int escaped;
    if (!bs || bs->w014a == 0u)
        return;
    if (bs->invasion_3772 != 0u)
        return;
    escaped = bs->state[0x23] != 0u && bs->pos_406a[0] != 0u &&
              bs->pos_4004[0] > 0x900u && bs->pos_4004[0] < 0xA07u;
    if (escaped)
        return;
    bs->state[0x21] = (bs->room.story[0][0] == 0xFFu) ? 0u : 1u;
}

/* Shared natural/arena driver: stage from bs, run AI rounds, apply the
 * outcome and mirror back. Returns 1 when a battle ran. */
static int combat_run_from_bld(BattleState *b, BldState *bs, int spawn,
                               int all_story, int arg, u8 rng[3],
                               LoopNaturalResult *aud)
{
    u8 snapshot[BATTLE_STORY_SLOTS * BATTLE_STORY_STRIDE];
    u16 saved_cx, saved_cy;
    if (!b || !bs || !rng || !aud)
        return 0;
    saved_cx = b->cursor_x;
    saved_cy = b->cursor_y;
    if (!combat_stage_from_bld(b, bs, spawn, all_story, arg, rng, aud))
        return 0;
    memcpy(snapshot, b->story, sizeof snapshot);
    if (aud->engaged) {
        combat_run_ai(b, rng, &aud->rounds, &aud->shots);
        combat_apply_outcome(b, rng);
        combat_present(b, b->fled ? LOOP_BATTLE_MSG_ELUDE
                       : b->party_wipe ? LOOP_BATTLE_MSG_WIPE
                       : LOOP_BATTLE_MSG_VICTORY, NULL);
    }
    if (b->party_wipe) {
        /* 183B:0F41..0F4D finish on [014A]==0: the battle cleared the render
         * gate when the party died (1631:1A9F/1AE8:1BD7/1CD3:139A are the
         * live writers). The 0800:0496 death prompt runs in the main loop,
         * so only latch it here (loop_combat_death_restart). */
        g.w014A = 0;
        bs->w014a = 0;
    }
    combat_bld_return(b, bs, snapshot);
    if (arg == 2)
        combat_arena_verdict(bs);         /* 183B:136D arena win/loss */
    b->cursor_x = saved_cx;
    b->cursor_y = saved_cy;
    aud->party_wipe = b->party_wipe;
    aud->credits = b->credits;
    aud->d330 = b->d330;
    aud->d331 = b->d331;
    aud->d332 = b->d332;
    aud->d333 = b->d333;
    aud->d335 = b->d335;
    aud->w374a = b->w374a;
    aud->cursor_x = saved_cx;
    aud->cursor_y = saved_cy;
    return aud->engaged;
}

/* Sync the shared D330/D335/credits mirrors after a battle (the original has
 * one memory word for each). */
static void combat_sync_shared(BattleState *b, BldState *bs, u8 d330_in)
{
    g.credits = b->credits;
    if (b->d330 != d330_in)
        g.rng_mask = b->d330; /* only 183B:0CD5 traitor cleanup */
    g.cooldown_a = b->d335;
    if (bs) {
        /* tD370 is one word in the original: the BLD session and the
         * battle share it, so the script sees post-battle credits. */
        bs->credits = b->credits;
        bs->state[0x24] = g.rng_mask;
        bs->state[0x29] = g.cooldown_a;
    }
}

/* --- M3.3a battle presentation bridge (see loop.h) -------------------
 * Draws the battle the combat engine is running: the 1DE9 map region
 * through the verified world composer (18EF/06C3) with MECHSHAP unit
 * sprites at (rel & 0x7F) * 8 (the 051B/2A93 placement formula), and the
 * left panel (unit/target armour/structure/heat bars + fixed 1000:458C
 * messages). The exact original combat panel layout and the per-class
 * sprite-id composition are presentation-only and stay OPEN; this bridge
 * is deterministic and headless-safe (no RNG, no game-state writes beyond
 * the documented 0E4B render caches). */
static u8 s_battle_seg[MAP_WINDOW_SEG_BYTES];

static u32 battle_view_fnv(const u8 *p, size_t n)
{
    u32 h = 0x811C9DC5u;
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= p[i];
        h *= 0x01000193u;
    }
    return h;
}

/* Left-panel-only hash (x < panel width): independent of the map segment,
 * A400 atlas and MECHSHAP data, so it pins across data/no-data runs. */
static u32 battle_view_panel_fnv(const u8 *fb)
{
    u32 h = 0x811C9DC5u;
    int y, x;
    for (y = 0; y < SCREEN_H; y++) {
        for (x = 0; x < 104; x++) {
            h ^= fb[y * SCREEN_W + x];
            h *= 0x01000193u;
        }
    }
    return h;
}

void loop_battle_view_reset(void)
{
    memset(&s_battle_view, 0, sizeof s_battle_view);
    s_battle_fx_step = 0;
}

const LoopBattleViewAudit *loop_battle_view_audit(void)
{
    return &s_battle_view;
}

void loop_set_battle_present_cb(LoopBattlePresentFn cb, void *user)
{
    s_battle_present_cb = cb;
    s_battle_present_user = cb ? user : NULL;
}

void loop_set_battle_shot_path(const char *path)
{
    s_battle_shot_path = path;
}

static void combat_present(const BattleState *b, int message,
                           const char *text)
{
    if (s_battle_present_cb)
        s_battle_present_cb(b, message, text, s_battle_present_user);
}

/* 8x8 cell text into g_fb (1F3D:00D5 shape via font_draw_00d5). */
static void battle_view_text(u16 col, u16 row, u8 fg, u8 bg, const char *s)
{
    if (s != NULL && s[0] != '\0')
        (void)font_draw_00d5(col, row, fg, bg, (const u8 *)s, strlen(s));
}

/* The battle 1DE9 segment: b->map.raw (0x3000 bytes max) when staged,
 * otherwise the live world render segment; the template/MTP tail beyond
 * 0x3000 always comes from the world segment when it is staged (the battle
 * map struct only models the first 0x3000 bytes). */
static void battle_build_segment(const BattleState *b)
{
    int have_world = s_world_render_ok;
    size_t n;
    memset(s_battle_seg, 0, sizeof s_battle_seg);
    if (b->map.raw_len > 0) {
        n = b->map.raw_len;
        if (n > BATTLE_MAP_RAW_MAX)
            n = BATTLE_MAP_RAW_MAX;
        memcpy(s_battle_seg, b->map.raw, n);
        if (n < MAP_WINDOW_PROP_OFF + b->map.len) {
            size_t k = b->map.len;
            if (k > MAP_WINDOW_PROP_BYTES)
                k = MAP_WINDOW_PROP_BYTES;
            memcpy(s_battle_seg + MAP_WINDOW_PROP_OFF, b->map.props, k);
        }
        if (have_world)
            memcpy(s_battle_seg + BATTLE_MAP_RAW_MAX,
                   s_world_seg + BATTLE_MAP_RAW_MAX,
                   MAP_WINDOW_SEG_BYTES - BATTLE_MAP_RAW_MAX);
    } else if (have_world) {
        memcpy(s_battle_seg, s_world_seg, sizeof s_battle_seg);
    } else {
        n = b->map.len;
        if (n > MAP_WINDOW_PROP_BYTES)
            n = MAP_WINDOW_PROP_BYTES;
        memcpy(s_battle_seg + MAP_WINDOW_PROP_OFF, b->map.props, n);
        memcpy(s_battle_seg + MAP_WINDOW_BASE_OFF, &b->map.base, 2);
    }
}

typedef struct {
    BattleState *b;
    int drawn;
    int fx_step;     /* fire-FX stream index 0..2, 3 = done */
    int fx_sprite;   /* fire-FX descriptor id drawn this frame or -1 */
} BattleViewOverlay;

static int battle_view_sprite_id(const BattleState *b, int slot)
{
    const BattleUnit *u = &b->units[slot];
    unsigned id = u->display_409a;
    if (id != 0xFFu && mechshap_desc(id) != NULL)
        return (int)id;
    /* HARNESS fallback while no 1732 stream has run: verified Locust walk
     * pair for mech slots, the first 8x8 id for infantry. The exact
     * per-class composition (1000:5EDB base 0x68 acting / 6022 base 0xFA
     * target) is OPEN (docs/combat-system.md 28.1). */
    if (battle_is_mech_slot(slot))
        return u->side == SIDE_PARTY ? BATTLE_SPRITE_LOCUST_RIGHT0
                                     : BATTLE_SPRITE_LOCUST_LEFT1;
    return 0x18;
}

/* 051B/2A93 placement: packed map coordinate -> relative cell, culled to the
 * visible map window (rx <= 0x27, ry <= 0x1A). Returns 1 when visible. */
static int battle_view_cell(const BattleState *b, u16 X, u16 Y,
                           u16 *rx_out, u16 *ry_out)
{
    s16 relx = (s16)(u16)(X - b->cursor_x + 0x1Au);
    s16 rely = (s16)(u16)(Y - b->cursor_y + 0x0Cu);
    u16 rx = (u16)relx & 0x7Fu;
    u16 ry = (u16)rely & 0x7Fu;
    if (rx > 0x27u || ry > 0x1Au)
        return 0;
    *rx_out = rx;
    *ry_out = ry;
    return 1;
}

/* First live target in the unit's 0x3800 stage row (masked 0x7F). Used only
 * to place the fire-FX sprite; the original uses the 324C/327C position
 * arrays of the target unit, which hold the same tile coordinates. HARNESS
 * target-selection detail. */
static int battle_view_first_target(const BattleState *b, int unit)
{
    int st;
    if (unit < 0 || unit >= BATTLE_UNITS)
        return -1;
    for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
        int t = (int)(b->target_table[unit][st] & 0x7Fu);
        if (t < BATTLE_UNITS && b->units[t].alive && t != unit)
            return t;
    }
    return -1;
}

static void battle_view_overlay_cb(u8 ac00[4][RENDER_PLANE_BYTES], void *user)
{
    BattleViewOverlay *o = (BattleViewOverlay *)user;
    const BattleState *b;
    int i;
    if (o == NULL || o->b == NULL)
        return;
    b = o->b;
    for (i = 0; i < BATTLE_UNITS; i++) {
        const BattleUnit *u = &b->units[i];
        u16 X = (u16)u->x;
        u16 Y, rx, ry;
        int id, trim;
        const MechshapDesc *d;
        if (X == 0xFFFFu || !b->visible[i])
            continue;
        Y = (u16)u->y;
        if (Y == 0xFFFFu || !battle_view_cell(b, X, Y, &rx, &ry))
            continue;
        id = battle_view_sprite_id(b, i);
        d = mechshap_desc((unsigned)id);
        if (d == NULL)
            continue;
        /* 0800:2AF7/2B0C: the two-frame impact/marker animation toggles
         * bit0 when (id & 0x7E) == 0x7C. */
        trim = ((id & 0x7E) == 0x7C) ? (int)(s_battle_view.frames & 1u) : 0;
        world_overlay_blit(ac00, d, (int)rx << 3, (int)ry << 3, trim);
        o->drawn++;
    }
    /* Fire-FX stream: DS:0x41D8 7C 7D 7C FF consumed by the 1000:5847
     * target-unit loop (1000:5FBB re-arms 1F6[0x18]); the blitted descriptor
     * id is stream + 0xFA (1000:601E). The art identity of that descriptor
     * is OPEN; the stream and base are exact. Drawn on the first three
     * presentation passes of a hit/kill shot. */
    if (b->last_shot_msg == BATTLE_MSG_HIT ||
        b->last_shot_msg == BATTLE_MSG_KILL) {
        int t = battle_view_first_target(b, b->current_unit);
        int raw = battle_fire_stream(o->fx_step);
        int fid = battle_unit_blit_id(raw, 1);
        u16 frx, fry;
        if (t >= 0 && fid >= 0 &&
            b->units[t].x != 0xFFFF && b->units[t].y != 0xFFFF &&
            battle_view_cell(b, (u16)b->units[t].x, (u16)b->units[t].y,
                             &frx, &fry)) {
            const MechshapDesc *fd = mechshap_desc((unsigned)fid);
            if (fd != NULL) {
                world_overlay_blit(ac00, fd, (int)frx << 3, (int)fry << 3, 0);
                o->fx_sprite = fid;
            }
        }
    }
}

static u8 battle_view_armor_bar(const BattleUnit *u)
{
    unsigned sum = 0, max = 0;
    int i;
    for (i = 0; i < BATTLE_LOCS; i++) {
        sum += u->armor[i];
        max += u->maxarmor[i];
    }
    if (max == 0)
        max = BATTLE_LOCS * 0xFFu;
    return (u8)((sum * 14u) / max);
}

static u8 battle_view_struct_bar(const BattleUnit *u)
{
    unsigned sum = 0, max = 0;
    int i;
    for (i = 0; i < BATTLE_STRUCT; i++) {
        sum += u->structure[i];
        max += u->max_structure[i];
    }
    if (max == 0)
        max = BATTLE_STRUCT * BATTLE_DEFAULT_STRUCTURE;
    return (u8)((sum * 14u) / max);
}

static u8 battle_view_heat_bar(const BattleUnit *u)
{
    unsigned h = u->heat > 0x1E ? 0x1Eu : u->heat;
    return (u8)((h * 14u) / 0x1Eu);
}

static void battle_view_bar_values(const BattleUnit *u,
                                   u8 *armor_out, u8 *struct_out,
                                   u8 *heat_out)
{
    if (armor_out) *armor_out = battle_view_armor_bar(u);
    if (struct_out) *struct_out = battle_view_struct_bar(u);
    if (heat_out) *heat_out = battle_view_heat_bar(u);
}

/* --- M3.3b exact combat HUD -------------------------------------------
 * Window geometry comes from the pinned 1E56 descriptor table (EXE file
 * 0x2B9B0; records 0..8):
 *   window 4 = char (1,1)  11x11 chars = pixels (8,8)..(95,95)
 *   window 3 = char (1,13) 11x11 chars = pixels (8,104)..(95,191)
 * 183B:000A selects window 4 for the attacking-force text and window 3 for
 * the engage prompt; 183B:14C3 selects window 4 for the unit display
 * (0DAB:18E8) and window 3 for the command menu (1E56:0B5E). The panel
 * background outside the windows is HARNESS (the original left-panel writer
 * is 1F3D:06C3 border art, still OPEN in C). Frame shape id is HARNESS: the
 * only combat frame call decoded is 1E56:0004(0) at 183B:08BE for window 6. */
#define BATTLE_HUD_WIN_UNIT 4u
#define BATTLE_HUD_WIN_MENU 3u
#define BATTLE_HUD_FRAME_ID 0u

/* 183B:14C3 command menu strings (DS:0x3A6F / DS:0x3ABC), CR-separated.
 * The 10-item list is printed only for slots 0..3 (party mechs); every other
 * slot gets the 8-item list (183B:15A4 cmp slot,4 / jge). */
static const char s_battle_menu_mech[] =
    "Walk\rRun\rJump\rUse Weapons\rKick\rComputer\rScan Unit\rNext Unit\r"
    "Flee\rBegin Fight";
static const char s_battle_menu_other[] =
    "Move\rClear Moves\rUse Weapon\rComputer\rScan Unit\rNext Unit\rFlee\r"
    "Begin Fight";

static unsigned battle_hud_hash(unsigned h, const char *s)
{
    if (s == NULL)
        return h;
    while (*s != '\0') {
        h ^= (u8)*s++;
        h *= 0x01000193u;
    }
    return h;
}

/* Select a window id, clear it and run 1E56:03F5 over the string. */
static void battle_hud_window(TextWindowTable *t, TextWindow *w, u16 id,
                              const char *text)
{
    (void)text_window_select(t, w, id);
    text_window_clear(w);
    if (text != NULL && text[0] != '\0')
        (void)text_03f5(w, (const u8 *)text);
}

static int battle_hud_count_side(const BattleState *b, int lo, int hi)
{
    int i, n = 0;
    for (i = lo; i <= hi && i < BATTLE_UNITS; i++) {
        const BattleUnit *u = &b->units[i];
        if (u->alive && u->x != 0xFFFF && u->y != 0xFFFF)
            n++;
    }
    return n;
}

static void battle_view_panel(const BattleState *b, int message,
                              const char *text)
{
    int unit = b->current_unit;
    const BattleUnit *u;
    TextWindowTable t;
    TextWindow w;
    TextMenuRecord rec;
    char line[96];
    u32 hud = 0x811C9DC5u;
    int items, sel;

    if (unit < 0 || unit >= BATTLE_UNITS || !b->units[unit].alive)
        unit = (b->c620 < BATTLE_UNITS) ? (int)b->c620 : 0;
    u = &b->units[unit];
    text_descriptors_defaults(&t);
    battle_view_bar_values(u, &s_battle_view.panel_armor,
                           &s_battle_view.panel_structure,
                           &s_battle_view.panel_heat);

    /* Surrounding panel: HARNESS fill only (original 1F3D:06C3 border art
     * writer is OPEN in C). Windows are the exact descriptors above. */
    world_panel_fill_rect(g_fb, SCREEN_W, SCREEN_H, 0, 0, 103, 199, 0);
    world_panel_fill_rect(g_fb, SCREEN_W, SCREEN_H, 103, 0, 103, 199, 0);

    /* Window 4: attacking-force text at setup, else the unit display. */
    line[0] = '\0';
    if (message == LOOP_BATTLE_MSG_SETUP) {
        int mechs = battle_hud_count_side(b, 12, 15);
        int humans = battle_hud_count_side(b, 16, 23);
        if (battle_setup_force_text(mechs, humans, line, sizeof line) < 0)
            line[0] = '\0';
    } else if (b->last_shot_msg != BATTLE_MSG_NONE) {
        const char *m = battle_shot_text(b->last_shot_msg);
        if (m != NULL)
            snprintf(line, sizeof line, "%s", m);
    } else if (message == LOOP_BATTLE_MSG_ELUDE) {
        snprintf(line, sizeof line, "%s",
                 battle_setup_text(BATTLE_TEXT_ELUDED));
    } else {
        /* 0DAB:18E8 party header: pilot + "'s\r" + mech name. The C unit
         * record carries one staged name; use it for both fields (name
         * source identity OPEN) but the exact layout. */
        if (unit < 4) {
            if (battle_hud_party_text(u->name, u->name, line,
                                      sizeof line) < 0)
                line[0] = '\0';
        } else {
            snprintf(line, sizeof line, "%s", u->name);
        }
        if (text != NULL && text[0] != '\0') {
            size_t n = strlen(line);
            snprintf(line + n, sizeof line - n, "\r%s", text);
        }
    }
    hud = battle_hud_hash(hud, line);
    /* 0x4586 crit notification word: 0FAE:11AB sets it when the critical
     * text DS:0x315E is printed; 1AE8:0D09 clears it after the shot. Show
     * the exact string while it is set. */
    if (b->flag_4586 != 0) {
        size_t n = strlen(line);
        if (n < sizeof line)
            snprintf(line + n, sizeof line - n, "%s",
                     battle_critical_text());
        hud = battle_hud_hash(hud, battle_critical_text());
    }
    battle_hud_window(&t, &w, BATTLE_HUD_WIN_UNIT, line);
    (void)text_frame_draw(&t, &w, BATTLE_HUD_FRAME_ID);

    /* Window 3: engage prompt at setup, else the 183B:14C3 command menu. */
    if (message == LOOP_BATTLE_MSG_SETUP) {
        snprintf(line, sizeof line, "%s",
                 battle_setup_text(BATTLE_TEXT_ENGAGE));
        hud = battle_hud_hash(hud, line);
        battle_hud_window(&t, &w, BATTLE_HUD_WIN_MENU, line);
        (void)text_frame_draw(&t, &w, BATTLE_HUD_FRAME_ID);
        items = 0;
        sel = 0;
    } else {
        items = (unit < 4) ? 10 : 8;
        sel = 0; /* HARDWARE default selection not decoded: HARNESS */
        battle_hud_window(&t, &w, BATTLE_HUD_WIN_MENU,
                          (unit < 4) ? s_battle_menu_mech
                                     : s_battle_menu_other);
        (void)text_menu_set_rows(&t, BATTLE_HUD_WIN_MENU, (u16)items);
        (void)text_menu_set_selection(&t, BATTLE_HUD_WIN_MENU, (u16)sel);
        if (text_menu_read(&t, BATTLE_HUD_WIN_MENU, &rec))
            text_menu_draw_bar(&w, &rec, (u16)sel);
        (void)text_frame_draw(&t, &w, BATTLE_HUD_FRAME_ID);
        hud = battle_hud_hash(hud, (unit < 4) ? s_battle_menu_mech
                                              : s_battle_menu_other);
    }

    s_battle_view.panel_unit = unit;
    s_battle_view.hud_fnv = hud;
    s_battle_view.hud_windows = 2;
    s_battle_view.hud_menu_items = items;
    s_battle_view.hud_menu_sel = sel;
    s_battle_view.win_unit_x = 8;
    s_battle_view.win_unit_y = 8;
    s_battle_view.win_unit_w = 88;
    s_battle_view.win_unit_h = 88;
    s_battle_view.win_menu_x = 8;
    s_battle_view.win_menu_y = 104;
    s_battle_view.win_menu_w = 88;
    s_battle_view.win_menu_h = 88;
}

int loop_battle_view_draw(const BattleState *b, int message, const char *text)
{
    BattleViewOverlay ov;
    if (b == NULL)
        return 0;
    battle_build_segment(b);
    /* Refresh the 42F6 visibility caches for this cursor (0800:0E4B cache
     * part; no RNG, no game state). The cast is deliberate: the caches are
     * presentation state on an otherwise read-only battle. */
    battle_present_0e4b((BattleState *)b, b->cursor_x, b->cursor_y);
    ov.b = (BattleState *)b;
    ov.drawn = 0;
    ov.fx_step = s_battle_fx_step;
    ov.fx_sprite = -1;
    render_world_paint_overlay(g_fb, s_battle_seg, sizeof s_battle_seg,
                               s_world_a400, b->cursor_x, b->cursor_y,
                               battle_view_overlay_cb, &ov);
    if (s_battle_fx_step < 3)
        s_battle_fx_step++;
    battle_view_panel(b, message, text);
    s_battle_view.frames++;
    s_battle_view.units_drawn += (unsigned)ov.drawn;
    s_battle_view.last_message = message;
    s_battle_view.fx_sprite = ov.fx_sprite;
    s_battle_view.last_fnv = battle_view_fnv(g_fb, SCREEN_N);
    s_battle_view.panel_fnv = battle_view_panel_fnv(g_fb);
    return 1;
}

/* --- M3.3a death prompt/restart latch (0800:0467..051B) --- */

int loop_combat_death_pending(void)
{
    return s_combat_death_pending;
}

void loop_combat_aftermath_reset(void)
{
    s_combat_death_pending = 0;
}

/* 0800:4DC7 returns into the main loop with a new cursor; drop the lazily
 * staged render window, prompt and unit session so the next paint rebuilds
 * around it (207F:1314/1DF8 run again from phase_render). */
static void loop_world_after_restart(BldState *bs)
{
    world_render_reset();
    s_world_paint_w = -1;
    s_world_prompt = 0;
    s_world_prompt_slot = -1;
    s_world_bld = 0;
    s_world_deep_latch = 0;
    s_world_message = NULL;
    world_trigger_reset(&s_world_trig);
    s_world_anim.spin_57fe = 0;
    if (s_world_loaded)
        world_follow_formation(bs);
}

LoopCombatDeathAudit loop_combat_death_restart(GameState *gs, BldState *bs,
                                               LoopDeathPromptCb cb,
                                               void *user)
{
    LoopCombatDeathAudit out;
    LoopDeathPromptResult r;
    memset(&out, 0, sizeof out);
    if (gs == NULL || !s_combat_death_pending)
        return out;
    s_combat_death_pending = 0;
    r = loop_death_prompt(gs, bs, cb, user);
    out.prompted = (r != LOOP_DEATH_SKIP);
    out.yes = (r == LOOP_DEATH_CONTINUE && gs->w014A != 0);
    if (r == LOOP_DEATH_EXIT) {
        out.exited = 1;
    } else if (out.yes) {
        out.restarted = 1;
        loop_world_after_restart(bs);
        out.world_reset = 1;
    }
    out.rng_end[0] = gs->rng_s0;
    out.rng_end[1] = gs->rng_s1;
    out.rng_end[2] = gs->rng_s2;
    return out;
}

int loop_combat_arena(int arg, u8 rng[3])
{
    BattleState b;
    BldState *bs;
    u8 d330_in;
    if (!rng)
        return 0;
    bs = s_bld_active ? &s_bld_state
                      : (s_game_bld_valid ? &s_game_bld : NULL);
    if (!bs)
        return 0;
    memset(&b, 0, sizeof b);
    b.cursor_x = g.cursor_x;
    b.cursor_y = g.cursor_y;
    d330_in = g.rng_mask;
    (void)combat_run_from_bld(&b, bs, 0, 1, arg, rng, &s_arena);
    combat_sync_shared(&b, bs, d330_in);
    s_combat_last = b;
    s_combat_rounds = s_arena.rounds;
    s_combat_shots = s_arena.shots;
    return s_arena.engaged;
}


/* Combat phase (harness-gated on g.encounter_pending).
 * Original: fn183B_000A (combat init) + 1000:458C (combat loop shape);
 * trigger latch 0800:0287..02B5. */
void phase_combat(void)
{
    BattleState b;
    BattleOrder orders[BATTLE_UNITS];
    u8 rng[3];
    u8 d330_in;
    int i, rounds = 0, shots = 0;
    if (!g.encounter_pending)
        return;
    /* The death-prompt latch reflects the battle that just ran; a new battle
     * discards a stale one (the main loop consumes it after this phase). */
    s_combat_death_pending = 0;
    rng[0] = g.rng_s0;
    rng[1] = g.rng_s1;
    rng[2] = g.rng_s2;
    /* M3.1 natural encounter: 183B:000A(0) subset over the persistent
     * new-game state (spawner + 28DB + AI rounds + 141A epilogue). */
    if (s_combat_source == LOOP_COMBAT_SOURCE_NATURAL && s_game_bld_valid) {
        memset(&b, 0, sizeof b);
        b.cursor_x = g.cursor_x;
        b.cursor_y = g.cursor_y;
        d330_in = g.rng_mask;
        (void)combat_run_from_bld(&b, &s_game_bld, 1, 0, 0, rng, &s_natural);
        g.rng_s0 = rng[0];
        g.rng_s1 = rng[1];
        g.rng_s2 = rng[2];
        combat_sync_shared(&b, &s_game_bld, d330_in);
        g.cursor_x = s_natural.cursor_x;
        g.cursor_y = s_natural.cursor_y;
        s_combat_last = b;
        s_combat_rounds = s_natural.rounds;
        s_combat_shots = s_natural.shots;
        memset(&s_combat_result, 0, sizeof s_combat_result);
        s_combat_result.d330 = b.d330;
        s_combat_result.d331 = b.d331;
        s_combat_result.d332 = b.d332;
        s_combat_result.d333 = b.d333;
        s_combat_result.d335 = b.d335;
        s_combat_result.w374a = b.w374a;
        s_combat_result.w014a = b.combat_active;
        s_combat_result.party_wipe = b.party_wipe;
        s_combat_result.credits = b.credits;
        s_combat_result.heal_sum = b.heal_sum;
        s_combat_result.heal_request = b.heal_request;
        s_combat_result.loot = b.loot;
        s_combat_result.salvage_gate = (u8)s_combat_salvage.gate;
        s_combat_result.salvage_ran = (u8)s_combat_salvage_ran;
        s_combat_result.salvage = s_combat_salvage;
        s_combat_result.loot_swap_ran = (u8)s_combat_loot_swap_ran;
        s_combat_result.loot_swap = s_combat_loot_swap;
        g.encounter_pending = false;
        return;
    }
    battle_init(&b);
    if (s_combat_has_story)
        battle_setup_story(&b, s_combat_story, BATTLE_STORY_STRIDE);
    /* Else: empty battle (no alive units) — terminates immediately. */
    if (s_combat_has_records)
        memcpy(b.infantry_records, s_combat_records,
               sizeof b.infantry_records);
    /* 183B:000A saves the live cursor A44B/A44D; 1631:1BFE, 183B:28DB and
     * the 0DAB:0D3D spawner read it (via 207F:1314/1DF8 and 0800:17BB). */
    b.cursor_x = g.cursor_x;
    b.cursor_y = g.cursor_y;
    /* Host-staged [1DE9] map segment (HARNESS), else the live world segment;
     * base stays 0: arg-0 183B:000A does not call 207F:1314/1DF8;
     * 1BFE/spawner/28DB do. No map keeps battle_init's open-map default
     * (raw_len 0, len 0x800, gate 1). */
    combat_stage_map(&b);
    /* D370:D372 is one 32-bit word shared by the fight and the game state;
     * battle_wrap_up's A7 scrap adds to b->credits. */
    b.credits = g.credits;
    /* Shared [558E] game-state bytes + staged traitor fields. d330 is only
     * written back when something changed it (183B:0CD5), d335 always
     * mirrors the final byte (victory tail 183B:125A clears it). */
    b.d330 = g.rng_mask;
    b.d335 = g.cooldown_a;
    b.d331 = s_combat_traitor.d331;
    b.d332 = s_combat_traitor.d332;
    b.d333 = s_combat_traitor.d333;
    b.w374a = s_combat_traitor.w374a;
    if (s_combat_plan == LOOP_COMBAT_PLAN_AI)
        combat_stage_positions(&b);
    if (s_combat_setup_cb)
        s_combat_setup_cb(&b, s_combat_setup_user);
    d330_in = b.d330; /* post-staging: only the 0CA1 cleanup writes it back */
    if (s_combat_plan == LOOP_COMBAT_PLAN_AI) {
        s_combat_start = b;
        /* 183B:000A round loop shape: plan -> paths -> 1AE8:000C executor,
         * then the [014A] guard, 183B:08A0 traitor gate and 0CDB..0ED2
         * remainder-rout. The original outer loop also walks presentation/
         * story branches; the C loop stops on combat_active, a wiped side,
         * rout or the harness cap. */
        combat_run_ai(&b, rng, &rounds, &shots);
    } else {
        if (s_combat_has_orders) {
            memcpy(orders, s_combat_orders, sizeof orders);
        } else {
            memset(orders, 0, sizeof orders);
            for (i = 0; i < BATTLE_UNITS; i++)
                orders[i].kind = ORDER_HOLD; /* default: hold (scripted
                                              * plan is caller-staged) */
        }
        s_combat_start = b;
        battle_set_sound_cb(loop_battle_sound_cb, NULL);
        /* Harness round cap 64. battle_run_round is the legacy single-stage
         * wrapper over battle_run_round_staged's 12-pass engine (commands are
         * placed at stage 0); the original 0x3800 target/weapon producer and
         * first-pass movement unit loop are still open, and the cap only
         * guarantees termination for order sets that never strip, e.g. all
         * HOLD. The [014A] guard ends the loop after a party wipe, exactly
         * like 183B's per-round check. */
        while (rounds < 64 && b.combat_active && !b.fled &&
               combat_side_up(&b, SIDE_PARTY) > 0 &&
               combat_side_up(&b, SIDE_ENEMY) > 0) {
            shots += battle_run_round(&b, orders, rng, combat_weapons);
            rounds++;
            if (b.combat_active && b.d333 != 0 && b.w374a != 0)
                battle_traitor_cleanup(&b);
        }
    }
    battle_set_sound_cb(NULL, NULL);
    /* Outcome (183B finish conditions): fled -> ELUDE; [014A]==0 ->
     * PARTY_WIPE; else VICTORY + 1251 tail. The 0800:0496 death
     * prompt/0800:4DC7 restart subset lives in
     * loop_death_prompt/loop_restart_new_game (not wired into loop_run);
     * g.w014A (world-render gate) is not touched by combat. */
    combat_apply_outcome(&b, rng);
    g.rng_s0 = rng[0];
    g.rng_s1 = rng[1];
    g.rng_s2 = rng[2];
    g.credits = b.credits;
    if (b.d330 != d330_in)
        g.rng_mask = b.d330; /* only 183B:0CD5 traitor cleanup */
    g.cooldown_a = b.d335;
    s_combat_last = b;
    s_combat_rounds = rounds;
    s_combat_shots = shots;
    memset(&s_combat_result, 0, sizeof s_combat_result);
    s_combat_result.d330 = b.d330;
    s_combat_result.d331 = b.d331;
    s_combat_result.d332 = b.d332;
    s_combat_result.d333 = b.d333;
    s_combat_result.d335 = b.d335;
    s_combat_result.w374a = b.w374a;
    s_combat_result.w014a = b.combat_active;
    s_combat_result.party_wipe = b.party_wipe;
    s_combat_result.credits = b.credits;
    s_combat_result.heal_sum = b.heal_sum;
    s_combat_result.heal_request = b.heal_request;
    s_combat_result.loot = b.loot;
    s_combat_result.salvage_gate = (u8)s_combat_salvage.gate;
    s_combat_result.salvage_ran = (u8)s_combat_salvage_ran;
    s_combat_result.salvage = s_combat_salvage;
    s_combat_result.loot_swap_ran = (u8)s_combat_loot_swap_ran;
    s_combat_result.loot_swap = s_combat_loot_swap;
    g.encounter_pending = false;
}

/* --- Live death prompt UI (HARNESS text/key; loop_run only) ----------
 * 0800:04E5 "Do you want to play again?" + 0800:1A13(1) Yes/No menu.
 * Returns nonzero for Yes (default selection at entry). */
static int loop_death_prompt_keys(int party_wipe, const char *name, void *user)
{
    int sel = 0; /* 0 = Yes (entry default), 1 = No */
    char line[64];
    (void)user;
    for (;;) {
        GameKey k;
        render_clear(0);
        if (party_wipe) {
            snprintf(line, sizeof line, "%s has died.", name ? name : "Jason");
            battle_view_text(2, 4, 0x0F, 0, line);
            battle_view_text(2, 6, 0x0F, 0,
                             "You cannot finish the game without him.");
        }
        battle_view_text(2, 9, 0x0F, 0, "Do you want to play again?");
        battle_view_text(6, 12, sel == 0 ? 0x0F : 0x07,
                         sel == 0 ? 0x01 : 0x00, "Yes");
        battle_view_text(16, 12, sel == 1 ? 0x0F : 0x07,
                         sel == 1 ? 0x01 : 0x00, "No");
        plat_present(g_fb);
        if (!plat_pump(&k))
            return 0; /* window closed: treat as No */
        if (k == KEY_NONE) {
            plat_wait_retrace();
            continue;
        }
        if (k == (GameKey)'y' || k == KEY_YES || k == (GameKey)'Y')
            return 1;
        if (k == (GameKey)'n' || k == KEY_NO || k == (GameKey)'N')
            return 0;
        if (k == KEY_UP || k == KEY_LEFT)
            sel = 0;
        else if (k == KEY_DOWN || k == KEY_RIGHT)
            sel = 1;
        else if (k == KEY_ENTER || k == KEY_SPACE)
            return sel == 0;
    }
}

/* Live battle presentation sink (M3.3a): draw the battle frame and show it
 * while the synchronous combat runs, so a natural encounter is visible
 * instead of silently running to completion. */
static void loop_battle_present_live(const BattleState *b, int message,
                                     const char *text, void *user)
{
    (void)user;
    if (!loop_battle_view_draw(b, message, text))
        return;
    if (s_battle_shot_path != NULL)
        (void)render_save_ppm(s_battle_shot_path);
    plat_present(g_fb);
    plat_wait_retrace();
}

/* HARNESS scripted death-prompt answer (NULL = live Yes/No key UI). */
static LoopDeathPromptCb s_death_prompt_cb;
static void *s_death_prompt_user;

void loop_set_death_prompt_cb(LoopDeathPromptCb cb, void *user)
{
    s_death_prompt_cb = cb;
    s_death_prompt_user = cb ? user : NULL;
}

/* 0800 main-loop idle cadence (fn0800_0000 0800:002D..0514).
 *
 * Every iteration clears the activity flag [bp-0x12].  If fn1F3D_002F()
 * reports no key (and no scripted [3938] input) the loop calls
 * fn1F3D_0006(1) -> 207F:0B40([32AC]) for ONE vertical retrace, decrements
 * the idle counter [bp-0x1A], and skips timer/economy/anim/render/BLD as
 * long as the decremented value is non-negative (JNS 0800:020A).  l0800_044A
 * reloads [bp-0x1A] = 0x0A after every active spin, so an idle world advances
 * 240B/24C2/render once every 11 vertical retraces (~157 ms at 70.086 Hz),
 * while any key press forces an immediate spin.  Initial counter is 0
 * (0800:000E), so the first no-key iteration renders immediately.
 *
 * 0x0A reload + dec-before-test => 11 retraces = the original "10" idle
 * iterations plus the releasing iteration.  Static proof: 0800.asm
 * 0013..002B, 01F4..020C, 044A..0467; live Spice86 fresh MAP1 measured
 * w5800 transitions ~0.19 s apart (render CPU time included).
 */
#define LOOP_IDLE_RELOAD 0x0A
int loop_idle_spin_step(int *counter, int had_input)
{
    if (had_input)
        return 1;
    if (!counter)
        return 1;
    --*counter;
    return *counter < 0;
}

/* The main loop proper: init state, run phases until w0152 or quit.
 * Original: fn0800_0000 (init: fn207F_2FDC(0x30) save context +
 * fn0800_48B7(0x0F) init state machine). */
void loop_run(void)
{
    int idle_counter = 0;   /* [bp-0x1A] initial value 0 (0800:000E) */
    loop_mission_set_enabled(1);   /* real play drives F5 01 missions */
    loop_set_combat_source(LOOP_COMBAT_SOURCE_NATURAL); /* 183B:000A(0) */
    loop_set_battle_present_cb(loop_battle_present_live, NULL);
    g.w014A = 1;    /* suspended-refresh off: render path active, as in-game */
    g.w4FBA = 2;    /* EGA/VGA adapter (constant; cf. state.h) */
    while (!g.quit && g.w0152 == 0) {
        int modal = loop_encounter_suspended();
        int had_input = 0;
        phase_input();
        if (g.quit) break;
        if (modal) {
            /* While a synchronous callee owns the flow (BLD/quiz/prompt/
             * menu/mission) its own retrace waits/timers run; keep the
             * per-retrace service cadence C uses for those inner loops. */
            phase_dispatch();
            phase_timer();
            phase_combat();
            phase_economy();
            phase_render();
            quiz_tick();
            phase_bld();
        } else {
            if (s_key != KEY_NONE) {
                had_input = 1;
                phase_dispatch();
                if (g.quit) break;
            }
            if (!had_input) {
                /* fn1F3D_002F()==0 path: fn1F3D_0006(1) waits one retrace;
                 * DEC [bp-0x1A]; JNS skips all active phases. */
                plat_wait_retrace();
                if (!loop_idle_spin_step(&idle_counter, 0)) {
                    g.frames++;
                    if (g.max_frames && g.frames >= g.max_frames)
                        break;
                    continue;
                }
            }
            phase_timer();
            phase_combat(); /* 0800:0287..02B5 calls 183B:000A(0)
                             * synchronously before economy 0800:02FE */
            phase_economy();
            /* l0800_044A: reload idle counter before 240B/render. */
            idle_counter = LOOP_IDLE_RELOAD;
            phase_render();
            quiz_tick();
            phase_bld();
        }
        /* 0800:0467..051B death prompt, after the synchronous BLD/combat
         * call stack has returned. Yes -> 0800:4DC7 restart; No -> exit. */
        if (loop_combat_death_pending() && !loop_bld_active()) {
            BldState *bs = loop_new_game_active() ? loop_new_game_bld_mut()
                                                 : NULL;
            LoopCombatDeathAudit da =
                loop_combat_death_restart(&g, bs,
                    s_death_prompt_cb != NULL ? s_death_prompt_cb
                                              : loop_death_prompt_keys,
                    s_death_prompt_user);
            if (da.exited)
                break;
        }
        plat_present(g_fb);
        g.frames++;
        if (g.max_frames && g.frames >= g.max_frames) break;
        if (loop_encounter_suspended())
            plat_wait_retrace();
    }
}