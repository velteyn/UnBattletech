/* BattleTech CHI C recreation - live save/load session (M1.4).
 * Original: 0800:32B3 (load) / 0800:35D3 (save). The complete mapping,
 * opaque list and boundary notes are in saveload.h. */
#include "saveload.h"

#include <stdio.h>
#include <string.h>

#include "world.h"

/* The container accessors and the BldState storage must agree. */
typedef char saveload_layout_must_match[
    (BLD_UNIT_CAP == SAVEGAME_UNITS &&
     BLD_UNIT_STRIDE == SAVEGAME_UNIT_STRIDE &&
     BLD_STORY_CAP == SAVEGAME_STORY_SLOTS &&
     BLD_STORY_STRIDE == SAVEGAME_STORY_STRIDE &&
     BLD_STATE_N == SAVEGAME_STATE_BYTES &&
     BLD_MARK_N == SAVEGAME_MARKER_COUNT &&
     BLD_ACTIVE_STORY == 4) ? 1 : -1];

/* D30C state-block offsets of the GameState aliases (D30C + off = DS). */
#define SL_D310 0x04u   /* econ_gate            */
#define SL_D320 0x14u   /* timer_d              */
#define SL_D321 0x15u   /* timer_e              */
#define SL_D322 0x16u   /* timer_f              */
#define SL_D323 0x17u   /* econ_cycle           */
#define SL_D329 0x1Du   /* timer_c              */
#define SL_D330 0x24u   /* rng_mask             */
#define SL_D335 0x29u   /* cooldown_a           */
#define SL_D33E 0x32u   /* (UI load state; not a GameState field) */
#define SL_D33F 0x33u   /* allow_thr_lo         */
#define SL_D340 0x34u   /* allow_thr_hi         */
#define SL_D343 0x37u   /* timer_b_gate         */
#define SL_D344 0x38u   /* timer_b_lo           */
#define SL_D345 0x39u   /* timer_b_hi           */
#define SL_D346 0x3Au   /* starmap_flag         */

/* Anchors outside the 256-byte state window (all inside the body). */
#define SL_D390   0xD390u
#define SL_D450   0xD450u
#define SL_D452   0xD452u
#define SL_D456   0xD456u

static SaveLoadSession s_session;
static char s_save_override[SAVELOAD_PATH_CAP];
static int s_save_override_on;
static char s_load_override[SAVELOAD_PATH_CAP];
static int s_load_override_on;

static size_t sl_off(u16 ds)
{
    return (size_t)(ds - SAVEGAME_DS_BASE);
}

/* Body reads of compile-time-constant in-range offsets. */
static u8 sl_rd8(const SaveGame *sg, u16 ds)
{
    return sg->body[sl_off(ds)];
}

static u16 sl_rd16(const SaveGame *sg, u16 ds)
{
    size_t k = sl_off(ds);
    return (u16)((u16)sg->body[k] | ((u16)sg->body[k + 1] << 8));
}

static void sl_wr16(SaveGame *sg, u16 ds, u16 v)
{
    size_t k = sl_off(ds);
    sg->body[k] = (u8)(v & 0xFFu);
    sg->body[k + 1] = (u8)(v >> 8);
}

static void sl_wr32(SaveGame *sg, u16 ds, u32 v)
{
    size_t k = sl_off(ds);
    sg->body[k] = (u8)(v & 0xFFu);
    sg->body[k + 1] = (u8)((v >> 8) & 0xFFu);
    sg->body[k + 2] = (u8)((v >> 16) & 0xFFu);
    sg->body[k + 3] = (u8)((v >> 24) & 0xFFu);
}

static int sl_anchors_ok(const SaveGame *sg)
{
    u32 w;
    int i;
    if (!sg)
        return 0;
    if (!savegame_unit_record(sg, 0) ||
        !savegame_unit_record(sg, SAVEGAME_UNITS - 1) ||
        !savegame_story_slot(sg, 0) ||
        !savegame_story_slot(sg, SAVEGAME_STORY_SLOTS - 1) ||
        !savegame_visibility(sg) || !savegame_state_block(sg) ||
        !savegame_shared_table_row(sg, 0) ||
        !savegame_shared_table_row(sg, SAVEGAME_SHARED_ROWS - 1) ||
        !savegame_credits(sg, &w))
        return 0;
    for (i = 0; i < SAVEGAME_HOLDINGS_COUNT; i++)
        if (!savegame_holdings(sg, i, &w))
            return 0;
    for (i = 0; i < SAVEGAME_MARKER_ARRAYS; i++)
        if (!savegame_marker_array(sg, i))
            return 0;
    return 1;
}

/* The D30C block and GameState are two C copies of one original memory
 * image; fill the modeled aliases from the block after a load. */
static void sl_aliases_from_state(GameState *gs, const u8 st[BLD_STATE_N])
{
    gs->econ_gate    = st[SL_D310];
    gs->timer_d      = st[SL_D320];
    gs->timer_e      = st[SL_D321];
    gs->timer_f      = st[SL_D322];
    gs->econ_cycle   = st[SL_D323];
    gs->timer_c      = st[SL_D329];
    gs->rng_mask     = st[SL_D330];
    gs->cooldown_a   = st[SL_D335];
    gs->allow_thr_lo = st[SL_D33F];
    gs->allow_thr_hi = st[SL_D340];
    gs->timer_b_gate = st[SL_D343];
    gs->timer_b_lo   = st[SL_D344];
    gs->timer_b_hi   = st[SL_D345];
    gs->starmap_flag = st[SL_D346];
}

/* Capture: GameState owns the live alias bytes outside a BLD session. */
static void sl_aliases_to_body(SaveGame *sg, const GameState *gs)
{
    size_t b = sl_off(SAVEGAME_DS_STATE);
    sg->body[b + SL_D310] = gs->econ_gate;
    sg->body[b + SL_D320] = gs->timer_d;
    sg->body[b + SL_D321] = gs->timer_e;
    sg->body[b + SL_D322] = gs->timer_f;
    sg->body[b + SL_D323] = gs->econ_cycle;
    sg->body[b + SL_D329] = gs->timer_c;
    sg->body[b + SL_D330] = gs->rng_mask;
    sg->body[b + SL_D335] = gs->cooldown_a;
    sg->body[b + SL_D33F] = gs->allow_thr_lo;
    sg->body[b + SL_D340] = gs->allow_thr_hi;
    sg->body[b + SL_D343] = gs->timer_b_gate;
    sg->body[b + SL_D344] = gs->timer_b_lo;
    sg->body[b + SL_D345] = gs->timer_b_hi;
    sg->body[b + SL_D346] = gs->starmap_flag;
}

int saveload_apply(const SaveGame *sg, GameState *gs, BldState *bs)
{
    const u8 *p;
    u32 w;
    int i, which;

    if (!sg || !gs || !bs || !sl_anchors_ok(sg))
        return 0;

    /* C614..C723: 16 x 0x11 unit/pilot records. */
    for (i = 0; i < SAVEGAME_UNITS; i++) {
        p = savegame_unit_record(sg, i);
        memcpy(bs->units + (size_t)i * BLD_UNIT_STRIDE, p, BLD_UNIT_STRIDE);
    }
    /* C724..CB0B: 8 x 0x7D story slots. */
    for (i = 0; i < SAVEGAME_STORY_SLOTS; i++) {
        p = savegame_story_slot(sg, i);
        memcpy(bs->room.story[i], p, BLD_STORY_STRIDE);
    }
    /* CB0C..D30B (2048 B visibility) -> BldState.visibility (overhead fog). */
    memcpy(bs->visibility, savegame_visibility(sg), BLD_VISIBILITY_BYTES);
    /* D30C..D40B: the 256-byte state block. */
    p = savegame_state_block(sg);
    memcpy(bs->state, p, BLD_STATE_N);
    /* D390..D44F: modeled fields of the eight 0x1A saved-position rows.
     * Rows 0..4 overlap the state block above in the original memory image;
     * the C split keeps both interpretations (aliasing documented OPEN). */
    for (i = 0; i < (int)BLD_POS_RECS; i++) {
        u16 base = (u16)(SL_D390 + (unsigned)i * SAVEGAME_SHARED_STRIDE);
        bs->pos_rec[i].x = sl_rd16(sg, base);
        bs->pos_rec[i].y = sl_rd16(sg, (u16)(base + 2u));
        bs->pos_rec[i].w4 = sl_rd16(sg, (u16)(base + 4u));
        bs->pos_rec[i].w6 = sl_rd16(sg, (u16)(base + 6u));
        bs->pos_rec[i].b8 = sl_rd8(sg, (u16)(base + 8u));
        bs->pos_rec[i].b9 = sl_rd8(sg, (u16)(base + 9u));
    }
    /* D370 credits + D374/D378/D37C holdings (shared with BldState). */
    if (!savegame_credits(sg, &w))
        return 0;
    gs->credits = w;
    bs->credits = w;
    for (i = 0; i < SAVEGAME_HOLDINGS_COUNT; i++) {
        if (!savegame_holdings(sg, i, &w))
            return 0;
        gs->holdings[i] = w;
    }
    /* D450/D451 training + milestone flags. */
    bs->training_complete = sl_rd8(sg, SL_D450);
    bs->milestone = sl_rd8(sg, (u16)(SL_D450 + 1u));
    /* D452..D455 stored party, D456 unit-id counter. */
    for (i = 0; i < (int)BLD_ACTIVE_STORY; i++)
        bs->room.stored[i] = sl_rd8(sg, (u16)(SL_D452 + (unsigned)i));
    bs->unit_id_counter = sl_rd8(sg, SL_D456);
    /* D457/D497/D4D7/D517 marker arrays + D557 index low byte. */
    for (which = 0; which < SAVEGAME_MARKER_ARRAYS; which++) {
        p = savegame_marker_array(sg, which);
        switch (which) {
        case 0: memcpy(bs->d457, p, BLD_MARK_N); break;
        case 1: memcpy(bs->d497, p, BLD_MARK_N); break;
        case 2: memcpy(bs->d4d7, p, BLD_MARK_N); break;
        default: memcpy(bs->d517, p, BLD_MARK_N); break;
        }
    }
    bs->d557 = sl_rd8(sg, SAVEGAME_DS_MARKER_IDX);
    /* Cursor footer -> A44B/A44D (both C mirrors). */
    gs->cursor_x = sg->cursor_x;
    gs->cursor_y = sg->cursor_y;
    bs->cursor_x = sg->cursor_x;
    bs->cursor_y = sg->cursor_y;
    /* GameState aliases of the state block. */
    sl_aliases_from_state(gs, bs->state);
    /* Staged mirrors the loop bridge normally copies from GameState. */
    bs->w014a = gs->w014A;
    bs->w4fbc = gs->w4FBC;
    bs->adapter = gs->w4FBA;

    /* Verified post-load fix-ups (0800:32B3 at 34D3..3549). D35B lives
     * inside the copied state block (state[0x4F]); [53E6]:02F8 (menu 0x26
     * selection) is synced from it by loop.c menu_after_load / menu open.
     * The original also writes [53D8]:3920[i] = 0 (unmodeled C-side) and
     * runs the 104E/2DA8/1DA8 map redraw (presentation OPEN, W2/W3).
     * D346 != 0 runs 135D:0004 instead of that redraw; its state prefix is
     * the outer-cleanup subset (OPEN). */
    for (i = 0; i < (int)BLD_ACTIVE_STORY; i++) {
        bs->d55e[i] = bs->room.story[i][0] != 0x4Cu ? 0x92u : 0u;
        bs->pos_409a[i] = 0;
        bs->pos_396c[i] = 0;
        bs->stream_0216[i][0] = 0x0270u;
        bs->stream_0216[i][1] = 0x2FE8u;
    }
    bs->ui_53ec_374a = 0;
    bs->ui_53d0_fc = 1;
    bs->ui_53d0_64 = 0;
    if (bs->state[SL_D310] != 0)
        bs->ui_53d0_fc = 0x0B;
    if (bs->state[SL_D33E] != 0)
        bs->ui_53d0_64 = 0x0C;

    /* HARNESS 051B staging: 0800:051B re-projects 4004/4036/4072 from the
     * unit/story arrays every frame (callers 0800:0000/...), and the
     * original load re-syncs the map window from the saved cursor. C stages
     * party record 0 at the saved cursor so the O15 -> loop hand-off
     * (loop_new_game_stage_unit) starts at the saved position. */
    BLD_REC_X(bs, 0) = sg->cursor_x;
    BLD_REC_Y(bs, 0) = sg->cursor_y;
    BLD_REC_ACTIVE(bs, 0) = 1;
    return 1;
}

int saveload_capture(SaveGame *out, const GameState *gs, const BldState *bs)
{
    return saveload_capture_base(out, s_session.valid ? &s_session.sg : NULL,
                                 gs, bs);
}

int saveload_capture_base(SaveGame *out, const SaveGame *base,
                          const GameState *gs, const BldState *bs)
{
    SaveGame sg;
    const u8 *p;
    int i, which;

    if (!out || !gs || !bs)
        return 0;
    if (base) {
        sg = *base;   /* keep every unmapped byte for save-back */
    } else {
        memset(&sg, 0, sizeof sg);
    }
    sg.version = SAVEGAME_VERSION;
    for (i = 0; i < SAVEGAME_UNITS; i++)
        memcpy(sg.body + sl_off((u16)(SAVEGAME_DS_UNITS +
                                      (unsigned)i * SAVEGAME_UNIT_STRIDE)),
               bs->units + (size_t)i * BLD_UNIT_STRIDE, BLD_UNIT_STRIDE);
    for (i = 0; i < SAVEGAME_STORY_SLOTS; i++)
        memcpy(sg.body + sl_off((u16)(SAVEGAME_DS_STORY +
                                      (unsigned)i * SAVEGAME_STORY_STRIDE)),
               bs->room.story[i], BLD_STORY_STRIDE);
    memcpy(sg.body + sl_off(SAVEGAME_DS_VISIBILITY), bs->visibility,
           BLD_VISIBILITY_BYTES);
    memcpy(sg.body + sl_off(SAVEGAME_DS_STATE), bs->state, BLD_STATE_N);
    for (i = 0; i < (int)BLD_POS_RECS; i++) {
        u16 base = (u16)(SL_D390 + (unsigned)i * SAVEGAME_SHARED_STRIDE);
        sl_wr16(&sg, base, bs->pos_rec[i].x);
        sl_wr16(&sg, (u16)(base + 2u), bs->pos_rec[i].y);
        sl_wr16(&sg, (u16)(base + 4u), bs->pos_rec[i].w4);
        sl_wr16(&sg, (u16)(base + 6u), bs->pos_rec[i].w6);
        sg.body[sl_off((u16)(base + 8u))] = bs->pos_rec[i].b8;
        sg.body[sl_off((u16)(base + 9u))] = bs->pos_rec[i].b9;
    }
    sl_wr32(&sg, SAVEGAME_DS_CREDITS, gs->credits);
    for (i = 0; i < SAVEGAME_HOLDINGS_COUNT; i++)
        sl_wr32(&sg, (u16)(SAVEGAME_DS_HOLDINGS + 4u * (unsigned)i),
                gs->holdings[i]);
    sg.body[sl_off(SL_D450)] = bs->training_complete;
    sg.body[sl_off((u16)(SL_D450 + 1u))] = bs->milestone;
    for (i = 0; i < (int)BLD_ACTIVE_STORY; i++)
        sg.body[sl_off((u16)(SL_D452 + (unsigned)i))] = bs->room.stored[i];
    sg.body[sl_off(SL_D456)] = bs->unit_id_counter;
    for (which = 0; which < SAVEGAME_MARKER_ARRAYS; which++) {
        u8 *dst = sg.body + sl_off((u16)(SAVEGAME_DS_MARKER_ID +
                                        (unsigned)which * SAVEGAME_MARKER_COUNT));
        switch (which) {
        case 0: p = bs->d457; break;
        case 1: p = bs->d497; break;
        case 2: p = bs->d4d7; break;
        default: p = bs->d517; break;
        }
        memcpy(dst, p, SAVEGAME_MARKER_COUNT);
    }
    sg.body[sl_off(SAVEGAME_DS_MARKER_IDX)] = bs->d557;
    sl_aliases_to_body(&sg, gs);
    sg.cursor_x = gs->cursor_x;
    sg.cursor_y = gs->cursor_y;
    *out = sg;
    return 1;
}

int saveload_write_path(const char *path, const SaveGame *sg)
{
    u8 raw[SAVEGAME_TOTAL];
    size_t n;
    FILE *f;

    if (!path || !sg)
        return 0;
    n = savegame_write(sg, raw, sizeof raw);
    if (n != SAVEGAME_TOTAL)
        return 0;
    f = fopen(path, "wb");
    if (!f)
        return 0;
    if (fwrite(raw, 1, n, f) != n) {
        fclose(f);
        return 0;
    }
    return fclose(f) == 0;
}

int saveload_candidate(int slot, int which, char *out, size_t cap)
{
    static const char *const FORMATS[] = {
        "original/saves/GAME%d",
        "original/saves/Game%d",
        "GAME%d",
        "Game%d"
    };
    int n;

    if (slot < 0 || slot >= SAVELOAD_SLOTS || which < 0 ||
        which >= (int)(sizeof FORMATS / sizeof FORMATS[0]) ||
        !out || cap == 0)
        return 0;
    n = snprintf(out, cap, FORMATS[which], slot + 1);
    return n > 0 && (size_t)n < cap;
}

int saveload_find_slot(int slot, char *out, size_t cap)
{
    static u8 probe[SAVEGAME_TOTAL];
    char cand[SAVELOAD_PATH_CAP];
    size_t len;
    int which;

    if (!out || cap == 0)
        return 0;
    for (which = 0; saveload_candidate(slot, which, cand, sizeof cand);
         which++) {
        if (world_read_file(cand, probe, sizeof probe, &len)) {
            snprintf(out, cap, "%s", cand);
            return 1;
        }
    }
    return 0;
}

int saveload_load_path(const char *rel, GameState *gs, BldState *bs)
{
    static u8 raw[SAVEGAME_TOTAL];
    SaveGame sg;
    size_t len = 0;

    if (!rel || !gs || !bs)
        return 0;
    if (!world_read_file(rel, raw, sizeof raw, &len))
        return 0;
    if (!savegame_parse(raw, len, &sg))
        return 0;
    if (!saveload_apply(&sg, gs, bs))
        return 0;
    s_session.sg = sg;
    s_session.valid = 1;
    s_session.slot = -1;
    snprintf(s_session.path, sizeof s_session.path, "%s", rel);
    return 1;
}

SaveLoadStatus saveload_load_slot_status(int slot, GameState *gs,
                                         BldState *bs)
{
    static u8 probe[0x10000];
    char rel[SAVELOAD_PATH_CAP];
    size_t len = 0;

    if (!gs || !bs)
        return SAVELOAD_LOAD_BAD_SAVE;
    if (s_load_override_on) {
        snprintf(rel, sizeof rel, "%s", s_load_override);
        if (!world_read_file(rel, probe, sizeof probe, &len))
            return SAVELOAD_LOAD_NO_FILE;
    } else if (!saveload_find_slot(slot, rel, sizeof rel)) {
        return SAVELOAD_LOAD_NO_FILE;
    }
    /* 0800:32B3 opens INFOCOM.CMP before the save and retries forever via
     * the 2913 disk service when it is missing. C fails the load instead
     * (menu stays; documented HARNESS boundary). */
    if (!world_read_file("original/cmp/INFOCOM.CMP", probe, sizeof probe,
                         &len))
        return SAVELOAD_LOAD_NO_INFOCOM;
    if (!saveload_load_path(rel, gs, bs))
        return SAVELOAD_LOAD_BAD_SAVE;
    s_session.slot = slot;
    return SAVELOAD_LOAD_OK;
}

int saveload_load_slot(int slot, GameState *gs, BldState *bs)
{
    return saveload_load_slot_status(slot, gs, bs) == SAVELOAD_LOAD_OK;
}

void saveload_set_load_override(const char *path)
{
    if (!path || !path[0]) {
        s_load_override[0] = '\0';
        s_load_override_on = 0;
        return;
    }
    snprintf(s_load_override, sizeof s_load_override, "%s", path);
    s_load_override_on = 1;
}

void saveload_set_save_override(const char *path)
{
    if (!path || !path[0]) {
        s_save_override[0] = '\0';
        s_save_override_on = 0;
        return;
    }
    snprintf(s_save_override, sizeof s_save_override, "%s", path);
    s_save_override_on = 1;
}

int saveload_save_slot_path(int slot, char *out, size_t cap)
{
    int n;
    if (slot < 0 || slot >= SAVELOAD_SLOTS || !out || cap == 0)
        return 0;
    if (s_save_override_on) {
        if (strchr(s_save_override, '%'))
            n = snprintf(out, cap, s_save_override, slot + 1);
        else
            n = snprintf(out, cap, "%s", s_save_override);
        return n > 0 && (size_t)n < cap;
    }
    if (saveload_find_slot(slot, out, cap))
        return 1;
    return saveload_candidate(slot, 3, out, cap);
}

int saveload_save_slot(int slot, const SaveGame *sg,
                       char *path_out, size_t path_cap)
{
    static u8 raw[SAVEGAME_TOTAL];
    char path[SAVELOAD_PATH_CAP];
    size_t n;
    int ok;

    if (!sg || !saveload_save_slot_path(slot, path, sizeof path))
        return 0;
    if (path_out && path_cap)
        snprintf(path_out, path_cap, "%s", path);
    n = savegame_write(sg, raw, sizeof raw);
    if (n != SAVEGAME_TOTAL)
        return 0;
    if (s_save_override_on)
        ok = saveload_write_path(path, sg);
    else
        ok = world_write_file(path, raw, n);
    return ok;
}

const SaveLoadSession *saveload_session(void)
{
    return &s_session;
}

void saveload_session_reset(void)
{
    memset(&s_session, 0, sizeof s_session);
    s_session.slot = -1;
}
