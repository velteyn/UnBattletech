/* BattleTech CHI C recreation - C1a enemy spawner (0DAB:0D3D) subset.
 * See spawner.h for the stage map and HARNESS/OPEN notes. */
#include "spawner.h"
#include "combat.h"
#include "map_window.h"

#include <string.h>

/* Static EXE data (frozen fixture anchors in fixtures/unbtech_exe.json).
 *
 * LOCUST/WASP/STINGER: [DS:0x2DF8] far pointers -> 27E8:02F0/036D/03EA ->
 * runtime 2965 file 0x2B570/0x2B5ED/0x2B66A (125 B each; FNV-1a32
 * 74BF06D6/1059981C/CAC424B6; fixture MECH_TEMPLATES_27E8 covers 500 B
 * including the COMMANDO at 0x2B6E7). Mech ids at +0x7B are 0/1/2. */
const u8 battle_spawn_templates[BATTLE_SPAWN_TEMPLATE_COUNT]
                               [BATTLE_STORY_STRIDE] = {
    /* LOCUST (selector 0) */
    {
        0x4C, 0x4F, 0x43, 0x55, 0x53, 0x54, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20,
        0x20, 0x20, 0x20, 0x00, 0x14, 0x04, 0x08, 0x08, 0x08, 0x0A, 0x04, 0x08,
        0x08, 0x02, 0x02, 0x02, 0x03, 0x05, 0x04, 0x03, 0x06, 0x03, 0x05, 0x04,
        0xCF, 0xCF, 0x06, 0x64, 0x64, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x08, 0x00, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x22, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x22, 0x00, 0x22, 0x00, 0x11,
        0x00, 0x00, 0x04, 0x08, 0x08, 0x08, 0x0A, 0x04, 0x08, 0x08, 0x02, 0x02,
        0x02, 0x03, 0x05, 0x04, 0x03, 0x06, 0x03, 0x05, 0x04, 0xCF, 0xCF, 0x64,
        0x64, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0xFF, 0x00, 0x00
    },
    /* WASP (selector 1) */
    {
        0x57, 0x41, 0x53, 0x50, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20,
        0x20, 0x20, 0x20, 0x00, 0x14, 0x04, 0x06, 0x05, 0x04, 0x06, 0x04, 0x06,
        0x05, 0x02, 0x04, 0x02, 0x03, 0x05, 0x04, 0x03, 0x06, 0x03, 0x05, 0x04,
        0xFF, 0xFF, 0x04, 0xFF, 0x32, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x06, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x22, 0x22,
        0x22, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x22, 0x22, 0x22, 0x00, 0x00, 0x00, 0x00, 0x1E, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x04, 0x06, 0x05, 0x04, 0x06, 0x04, 0x06, 0x05, 0x02, 0x04,
        0x02, 0x03, 0x05, 0x04, 0x03, 0x06, 0x03, 0x05, 0x04, 0xFF, 0xFF, 0xFF,
        0x32, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0xFF, 0x01, 0x00
    },
    /* STINGER (selector 2) */
    {
        0x53, 0x54, 0x49, 0x4E, 0x47, 0x45, 0x52, 0x20, 0x20, 0x20, 0x20, 0x20,
        0x20, 0x20, 0x20, 0x00, 0x14, 0x04, 0x06, 0x05, 0x04, 0x06, 0x04, 0x06,
        0x05, 0x02, 0x04, 0x02, 0x03, 0x05, 0x04, 0x03, 0x06, 0x03, 0x05, 0x04,
        0xFF, 0xFF, 0x04, 0x64, 0xFF, 0x64, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x06, 0x06, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x22, 0x22,
        0x22, 0x00, 0x00, 0x00, 0x00, 0x11, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x22, 0x22, 0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x04, 0x06, 0x05, 0x04, 0x06, 0x04, 0x06, 0x05, 0x02, 0x04,
        0x02, 0x03, 0x05, 0x04, 0x03, 0x06, 0x03, 0x05, 0x04, 0xFF, 0xFF, 0x64,
        0xFF, 0x64, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0xFF, 0x02, 0x00
    }
};

/* [DS:0x2CF4] equipment-index table, file 0x3CEA4 (fixture
 * DS_2CF4_equip_index): wsum = 7 x (RNG&3) is 0..21 and indexes it directly. */
const u8 battle_spawn_equip_index[BATTLE_SPAWN_EQUIP_COUNT] = {
    0x0A, 0x0C, 0x09, 0x07, 0x00, 0x08, 0x01, 0x03, 0x05, 0x07, 0x07,
    0x08, 0x06, 0x04, 0x03, 0x02, 0x00, 0x00, 0x08, 0x09, 0x0D, 0x0B
};

/* Draw context: the spawner's own 0BC0 counter plus the 19F3/19DD helpers.
 * The roller itself is combat.c's verified combat_rng_next (207F:0BC0). */
typedef struct {
    u8 *rng;
    u32 draws;
    u32 rejections;
} SpawnCtx;

static u8 spawn_rng(SpawnCtx *c)
{
    c->draws++;
    return combat_rng_next(c->rng);
}

/* 0800:19F3: do v=RNG&7 while v>5; return v+1. */
static u8 spawn_die(SpawnCtx *c)
{
    for (;;) {
        u8 v = (u8)(spawn_rng(c) & 7);
        if (v <= 5)
            return (u8)(v + 1);
        c->rejections++;
    }
}

/* 0800:19DD: die()+die(). */
static u8 spawn_2d6(SpawnCtx *c)
{
    u8 a = spawn_die(c);
    return (u8)(a + spawn_die(c));
}

/* 16-bit signed view of a word (the ASM's sar/jl/jge operate on words). */
static int spawn_s16(int v)
{
    v &= 0xFFFF;
    return (v >= 0x8000) ? v - 0x10000 : v;
}

/* 1DE9:7AD[idx] byte read.
 * The original addresses one 64K segment and wraps: address = (0x7AD+idx)
 * mod 0x10000.  C model: when a raw segment is staged use that wrapped
 * address (out-of-range reads are blocked, like map_window's guard); with no
 * raw segment fall back to the props mirror at signed idx.  0 is a blocked
 * property, so an out-of-range read never passes the 0x0F < prop test. */
static u8 spawn_prop(const BattleState *b, int idx)
{
    if (b->map.raw_len != 0) {
        u16 addr = (u16)(MAP_WINDOW_PROP_OFF + (u16)idx);
        if (addr < b->map.raw_len)
            return b->map.raw[addr];
        return 0;
    }
    if (idx >= 0 && idx < (int)b->map.len)
        return b->map.props[idx];
    return 0;
}

/* Shared scan-cell arithmetic (0FF5..10C0 / 1174..11BF / 127A..1348 /
 * 13F8..1443): idx/[bp-2]/[bp-4] with the cursor-parity adjustments.
 * Returns idx (the entry prop address) and fills col/row. */
static int spawn_cell(const BattleState *b, int x, int y,
                      int *col_out, int *row_out)
{
    int dx = spawn_s16((u16)x - 0x0D);
    int idx = (spawn_s16(y) >> 1) * 0x18 + (dx >> 1) + b->map.base;
    int col = (dx >> 1) + b->map.col;
    int row = (spawn_s16(y) >> 1) * 0x18 + b->map.row_off;
    if (!(x & 1) && (b->cursor_x & 1)) {
        idx++;
        col++;
    }
    if ((y & 1) && (b->cursor_y & 1)) {
        idx += 0x18;
        row += 0x18;
    }
    *col_out = spawn_s16(col);
    *row_out = spawn_s16(row);
    return spawn_s16(idx);
}

/* Packed X/Y transforms (106F..10C3 / 12F4..1348). */
static u16 spawn_pack_x(const BattleState *b, int x)
{
    u16 v = (u16)((u16)x + b->cursor_x - 0x1A);
    if (v & 0x80) {
        if (spawn_s16(x) < 0x1A)
            v &= 0x0F7F;
        else
            v = (u16)(v + 0x80);
    }
    return v;
}

static u16 spawn_pack_y(const BattleState *b, int y)
{
    u16 v = (u16)((u16)y + b->cursor_y - 0x0C);
    if (v & 0x80) {
        if (spawn_s16(y) < 0x0C)
            v &= 0xF07F;
        else
            v = (u16)(v + 0xF80);
    }
    return v;
}

/* 10FD failure writes for infantry record i (slots 16..23). */
static void spawn_fail_inf(BattleState *b, int i)
{
    int slot = i + 8;
    b->units[slot].x = 0xFFFF;
    b->units[slot].y = 0xFFFF;
    b->infantry_records[i][0] = 0xFF;
    b->units[slot].alive = 0;
}

/* 137F failure writes for story slot i (combat slots 12..15). */
static void spawn_fail_mech(BattleState *b, int i)
{
    int slot = i + 8;
    b->units[slot].x = 0xFFFF;
    b->units[slot].y = 0xFFFF;
    b->story[i][0] = 0xFF;
    b->units[slot].alive = 0;
}

int battle_spawn_enemies(BattleState *b, u8 rng[3], BattleSpawnResult *out)
{
    BattleSpawnResult res;
    SpawnCtx c;
    u16 x, y, ox, oy;
    int dx, dy, counter = 0;
    int i, k, slot;
    int cap_hit = 0;
    u32 candidates = 0;

    if (!b || !rng)
        return -1;
    memset(&res, 0, sizeof res);
    for (slot = 0; slot < BATTLE_UNITS; slot++) {
        res.x[slot] = (u16)b->units[slot].x;
        res.y[slot] = (u16)b->units[slot].y;
    }
    c.rng = rng;
    c.draws = 0;
    c.rejections = 0;

    /* Stage 0: 207F:1314(A44B,A44D) + 207F:1DF8. The original always calls
     * both; C runs the window rebuild only when a property window is staged
     * (raw_len >= 0x9ED) and 1314's own full-segment guard passes, while the
     * pure 1DF8 base derivation always runs. */
    if (b->map.raw_len >= MAP_WINDOW_PROP_OFF + MAP_WINDOW_PROP_BYTES)
        battle_map_rebuild_1314(b); /* 207F:1314 */
    battle_map_update_base(b);      /* 207F:1DF8 */

    /* Stage 1: scan origin from 4 raw draws (0D4E..0DA6). */
    dx = (spawn_rng(&c) & 7) + 0x0A;
    if (spawn_rng(&c) & 1)
        dx = -dx;
    dy = (spawn_rng(&c) & 7) + 0x0A;
    if (spawn_rng(&c) & 1)
        dy = -dy;
    x = ox = (u16)(26 + dx);
    y = oy = (u16)(12 + dy);

    /* Stage 2: clear combat slots 12..23 only (0DC3..0DE9). */
    for (slot = 12; slot < BATTLE_UNITS; slot++) {
        b->units[slot].alive = 0;  /* 406A */
        b->units[slot].y = 0xFFFF; /* 4036 */
        b->units[slot].x = 0xFFFF; /* 4004 */
    }

    /* Stage 3: unit records 8..15 (0DF1..0F08). */
    for (i = 8; i < 16; i++) {
        u8 *rec = b->infantry_records[i];
        int wsum = 0;
        rec[0] = 0xFF;
        if (!(spawn_rng(&c) & 1))
            continue;
        rec[0] = 1;
        rec[0x0C] = 8;
        for (k = 0; k < 7; k++)
            wsum += spawn_rng(&c) & 3;
        rec[0x0B] = battle_spawn_equip_index[wsum];
        rec[0x01] = spawn_2d6(&c);
        rec[0x0F] = (u8)(10 * rec[0x01]);
        rec[0x02] = spawn_2d6(&c);
        for (k = 0; k < 7; k++)
            rec[0x04 + k] = spawn_rng(&c) & 3;
        rec[0x0D] = spawn_rng(&c) & 3;
        {
            /* Explicit sequencing: the ASM draws the first 2D6, keeps it,
             * then draws the second (C operand order is unspecified). */
            u8 first = spawn_2d6(&c);
            u8 second = spawn_2d6(&c);
            rec[0x0E] = (u8)(first + second);
        }
    }

    /* Stage 4: story slots 4..7 (0F0B..0FBF).  C530+0x7D*i aliases party
     * story slot i-4, so the guard reads b->story[i-4] byte0. */
    for (i = 4; i < 8; i++) {
        u8 *sl = b->story[i];
        int sel;
        sl[0] = 0xFF;
        if (!(spawn_rng(&c) & 1))
            continue;
        if (b->story[i - 4][0] == 0xFF)
            continue;
        /* 207F:0BC0 returns AX with AH=0 (0..255), so the ASM's cwd/idiv 3
         * remainder equals the unsigned % 3. */
        sel = spawn_rng(&c) % BATTLE_SPAWN_TEMPLATE_COUNT;
        memcpy(sl, battle_spawn_templates[sel], BATTLE_STORY_STRIDE);
        b->units[8 + i].d55e = (sel == 0) ? 0 : 0x92; /* D566[i] */
        res.selector[i - 4] = (u8)sel;
    }

    /* Stage 5: infantry placement, records 8..15 (0FBF..11F5). Shared
     * 17-column scan (counter resets when > 0x10); every candidate advances
     * one cell whether it succeeds or fails. */
    for (i = 8; i < 16; i++) {
        if (b->infantry_records[i][0] == 0xFF)
            continue;
        if (cap_hit) {
            spawn_fail_inf(b, i); /* HARNESS: no original termination */
            continue;
        }
        for (;;) {
            int col, row, idx, prop;
            if (candidates >= BATTLE_SPAWN_CANDIDATE_CAP) {
                cap_hit = 1;
                break;
            }
            candidates++;
            idx = spawn_cell(b, x, y, &col, &row);
            if (col < 0 || col >= 0x18 || row < 0 || row >= 0x240) {
                /* advance (0FD2) */
                x = (u16)(x + 1);
                if (++counter > 0x10) { counter = 0; x = ox; y = (u16)(y + 1); }
                continue;
            }
            prop = spawn_prop(b, idx);
            if (prop <= 0x0F || b->map.gate <= prop ||
                spawn_s16(idx) < 0) {
                /* advance (0FD2) */
                x = (u16)(x + 1);
                if (++counter > 0x10) { counter = 0; x = ox; y = (u16)(y + 1); }
                continue;
            }
            slot = i + 8;
            b->units[slot].x = spawn_pack_x(b, x);
            b->units[slot].y = spawn_pack_y(b, y);
            b->unit_40a2[i] = 0x10;
            b->units[slot].alive = 1;
            b->units[slot].side = SIDE_ENEMY;   /* C mirror staging */
            b->units[slot].kind = KIND_HUMAN;   /* C mirror staging */
            break;
        }
        if (cap_hit) {
            spawn_fail_inf(b, i); /* HARNESS */
            continue;
        }
        /* 1135: advance one cell after success too. */
        x = (u16)(x + 1);
        if (++counter > 0x10) { counter = 0; x = ox; y = (u16)(y + 1); }
    }

    /* Stage 6: mech placement, story 4..7 (11F5..1462). Extra initial
     * x++/counter++ (11F5) continues the shared scan; success advances
     * x+=3/counter+=3 on a 9-column grid, failures advance one cell on the
     * 17-column grid. */
    if (!cap_hit) {
        x = (u16)(x + 1);
        counter++;
        for (i = 4; i < 8; i++) {
            if (b->story[i][0] == 0xFF)
                continue;
            if (cap_hit) {
                spawn_fail_mech(b, i); /* HARNESS */
                continue;
            }
            for (;;) {
                int col, row, idx, second, p1, p2;
                if (candidates >= BATTLE_SPAWN_CANDIDATE_CAP) {
                    cap_hit = 1;
                    break;
                }
                candidates++;
                idx = spawn_cell(b, x, y, &col, &row);
                second = idx;
                if ((x ^ b->cursor_x) & 1)
                    second = spawn_s16(second - 1);
                else
                    second = spawn_s16(second + 1);
                p1 = spawn_prop(b, idx);
                p2 = spawn_prop(b, (u16)second);
                if (p1 > 0x0F && b->map.gate > p1 &&
                    spawn_s16(idx) >= 0 && p2 > 0x0F &&
                    b->map.gate > p2 && second >= 0)
                    break;
                /* 1257: advance one cell, 17-column wrap. */
                x = (u16)(x + 1);
                if (++counter > 0x10) { counter = 0; x = ox; y = (u16)(y + 1); }
            }
            if (cap_hit) {
                spawn_fail_mech(b, i); /* HARNESS */
                continue;
            }
            slot = i + 8;
            b->units[slot].x = spawn_pack_x(b, x);
            b->units[slot].y = spawn_pack_y(b, y);
            b->unit_40a2[i] = 0;
            b->units[slot].alive = 1;
            b->units[slot].side = SIDE_ENEMY;  /* C mirror staging */
            b->units[slot].kind = KIND_MECH;   /* C mirror staging */
            /* 13B7: success advance on the 9-column grid. */
            x = (u16)(x + 3);
            counter += 3;
            if (counter > 8) { counter = 0; x = ox; y = (u16)(y + 1); }
        }
    } else {
        for (i = 4; i < 8; i++)
            if (b->story[i][0] != 0xFF)
                spawn_fail_mech(b, i); /* HARNESS */
    }

    /* Audit: post-run mirrors. */
    res.draws = c.draws;
    res.rejections = c.rejections;
    memcpy(res.rng_end, rng, 3);
    for (i = 8; i < 16; i++) {
        if (b->infantry_records[i][0] != 0xFF)
            res.record_mask |= (u16)(1u << (i - 8));
    }
    for (i = 4; i < 8; i++) {
        if (b->story[i][0] != 0xFF)
            res.story_mask |= (u16)(1u << (i - 4));
    }
    for (slot = 12; slot < BATTLE_UNITS; slot++) {
        res.x[slot] = (u16)b->units[slot].x;
        res.y[slot] = (u16)b->units[slot].y;
        if (b->units[slot].alive)
            res.active_mask |= 1u << slot;
    }
    res.cap_hit = cap_hit;
    res.candidates = candidates;
    if (out)
        *out = res;
    return 0;
}
