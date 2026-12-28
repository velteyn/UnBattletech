/* BattleTech CHI C recreation — battle encounter scaffold (library only).
 * Scripted round runner over the Ring 5a core: setup, movement, targeting,
 * single-shot resolution, kill marking, heat stub, wrap-up. Library only,
 * no main-loop wiring.
 *
 * Original: fn0728_xxxx (encounter/wrap-up region) + 1000:458C combat loop
 *   shape; resolution primitives in combat.h (fn19FC_0BC0, 1465:093F-0BC2,
 *   1000:481A-48CC, weapon records ES:0x2EE3).
 */
#include "battle.h"
#include "story.h"
/* The combat differential gates (tools/playtest replay helpers) link
 * battle.c + combat.c without map_window.c; embed the map-window core
 * privately so this TU stays self-contained there.  The normal build also
 * links map_window.c (external definitions) for world/main callers. */
#define MAP_WINDOW_EMBEDDED
#include "map_window.c"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Draw-order ledger (RESOLVED 2026-12-14; v3 target-class dispatch
 * 2026-12-16): per-shot draws are ALL in 1465 on TWO disjoint paths,
 * dispatched by TARGET slot class, not one linear order.
 * Path B (mech targets 0-3/12-15): 0971 hitloc 2D6 (always) ->
 * 09D9 raw (exactly 1, kick widx==0x20 only) -> 0A12 gate (flag&0x80
 * exit, flag&0x7F<=1 single-shot) -> 0A1A cluster 2D6 (masked col>1
 * only) -> 0A42 to-hit 2D6 (always) -> damage loop: one 0FAE:11AB crit
 * 2D6 per structure-band pass (site-1 main path / site-2 Route-B), plus
 * conditional 1E46-via-miss-scratch tail. Path A (infantry targets
 * 4-11/16-23): pre-roll pool FIRST (bit-7 records consume one
 * combat_rng_die per high-nibble count on EVERY shot, hit or miss; else
 * fixed 0x7F, no dice) -> 07D9 TN-confirm 2D6 -> on hit, §23.2b block
 * repeated (flags&0x7F) passes with the same mutated pool -> hp==0 kill
 * marker; + conditional 0839-scratch tail; zero hitloc/cluster dice.
 * Compositions land EXACT on corpus records: X1 solo-ML-hit-flag1 =
 * 0971+0A42 (D=4); X2 ML+SRM2-1-hit-flag2 = 0971+0A42 +
 * 0971+0A1A+0A42 (D=16). Each 19DD = 2 dice + R rejections (200-seed max
 * 7 raw draws/site). 1000: ZERO dice (4889-4C3F = TN/messages/strings).
 * 0728 (x4) + 0FAE (x1) draws are wrap-up-phase. Per-round sequencing:
 * battle_run_round_staged implements the outer 12-pass x 24-unit x
 * 12-stage scan over target_table (0x3800); open micro-items are the
 * 0x3800 producer/AI, first-pass movement unit loop, tile loop and BP-120 counter
 * (see WIP). Tail
 * gate now derives from target [0x32AE]/[0x3750] (legacy C names
 * heat_vis/heat_range; 32AE is the 0800:0E4B render-derived terrain/cover
 * modifier, 3750 the raw map tile property — not heat state);
 * tn_scratch derives from target 32AE (>>3 mech / >>1 non-mech).
 * Live scratch values remain optional confirmation (corpus keeps a
 * +1x2D6 ambiguity on miss rounds until then). Crit/structure handler
 * (0FAE:11AB) models the 2D6 budget, overkill 0x80 crit-band marking,
 * actuator nibble clears, the location jump-table effects, and the
 * DS:2E38-gated critical side effect (set 0x4586 when messages enabled;
 * bands/actuators/aux loaded from story).
 * Scripted dice order here = the verified order above. */

/* --- Optional draw ledger (HARNESS; disabled by default) ---
 * Wraps the library's combat_rng_next/die calls so every raw 0BC0 advance is
 * attributed to its resolved draw site without changing RNG values/order. */
static BattleDrawLedger *g_battle_draw_ledger;

static void battle_ledger_record(int site, int kind, int draws, u8 value)
{
    BattleDrawLedger *l = g_battle_draw_ledger;
    if (!l || site < 0 || site >= BATTLE_DRAW_SITE_COUNT)
        return;
    l->site_calls[site]++;
    l->site_draws[site] += (u32)draws;
    l->total_calls++;
    l->total_draws += (u32)draws;
    if (l->event_count < BATTLE_DRAW_MAX_EVENTS) {
        BattleDrawEvent *e = &l->events[l->event_count++];
        e->site = (u8)site;
        e->kind = (u8)kind;
        e->draws = (u8)(draws > 255 ? 255 : draws);
        e->value = value;
        e->shot = (u16)(l->shot_count > 0xFFFFu ? 0xFFFFu : l->shot_count);
    } else {
        l->events_dropped++;
    }
}

static u8 battle_draw_raw(u8 rng[3], int site)
{
    u8 v;
    if (!g_battle_draw_ledger)
        return combat_rng_next(rng);
    v = combat_rng_next(rng);
    battle_ledger_record(site, 0, 1, v);
    return v;
}

/* Optional host sound hook (battle.h): exact 0800:19BF cue ids at modeled
 * sites, no audio dependency in this TU (differential tools link battle.c
 * without audio.c). */
static BattleSoundCb s_sound_cb;
static void *s_sound_ctx;

void battle_set_sound_cb(BattleSoundCb cb, void *ctx)
{
    s_sound_cb = cb;
    s_sound_ctx = cb ? ctx : NULL;
}

static void battle_play_cue(int cue)
{
    if (s_sound_cb)
        s_sound_cb(s_sound_ctx, cue);
}

static u8 battle_draw_die(u8 rng[3], int site)
{
    u8 before[3], shadow[3], v;
    int n;
    if (!g_battle_draw_ledger)
        return combat_rng_die(rng);
    memcpy(before, rng, 3);
    v = combat_rng_die(rng);
    /* Count raw advances by replaying the roller on a shadow copy until it
     * matches the post-call state; fall back to the verified rejection rule. */
    memcpy(shadow, before, 3);
    for (n = 1; n <= 255; n++) {
        (void)combat_rng_next(shadow);
        if (memcmp(shadow, rng, 3) == 0)
            break;
    }
    if (n > 255) {
        memcpy(shadow, before, 3);
        for (n = 1; n <= 255; n++) {
            u8 t = (u8)(combat_rng_next(shadow) & 7);
            if (t <= 5)
                break;
        }
    }
    battle_ledger_record(site, 1, n, v);
    return v;
}

void battle_draw_ledger_set(BattleDrawLedger *ledger)
{
    g_battle_draw_ledger = ledger;
    if (ledger)
        memset(ledger, 0, sizeof *ledger);
}

void battle_draw_ledger_reset(void)
{
    if (g_battle_draw_ledger)
        memset(g_battle_draw_ledger, 0, sizeof *g_battle_draw_ledger);
}

const BattleDrawLedger *battle_draw_ledger_get(void)
{
    return g_battle_draw_ledger;
}

const char *battle_draw_site_name(int site)
{
    static const char *const names[BATTLE_DRAW_SITE_COUNT] = {
        "hitloc", "kick", "cluster", "tohit", "tail",
        "crit_roll", "crit_die", "crit_mark",
        "path_a_pool", "path_a_confirm", "rout", "wrap_scrap",
        "present_48b7", "pocket_loot", "salvage"
    };
    if (site < 0 || site >= BATTLE_DRAW_SITE_COUNT)
        return "?";
    return names[site];
}

/* [569A]:0x65B room/dummy teardown source.  [569A] holds the link-time
 * segment 0x27E8 (EXE file 0x3F84A; runtime 0x2965 = the mech-definition
 * segment, identical to [54F2] at file 0x3F6A2 and to the far pointers in
 * [DS:0x2DF8]).  0x65B is the eighth 0x7D-byte record at 0x2F0 + 7*0x7D,
 * i.e. URBANMECH (EXE file 0x2B8DB).  1AE8:1D32 copies it into story slots
 * 6/7 ([5648]:0xCA12/0xCA8F).  This is the exact default; harnesses may
 * still stage room_story_src.  FNV-1a32 0x0824F0ED. */
static const u8 s_urbanmech[125] = {
    0x55,0x52,0x42,0x41,0x4E,0x4D,0x45,0x43,0x48,0x20,0x20,0x20,0x20,
    0x20,0x20,0x00,0x1E,0x0A,0x08,0x0C,0x09,0x0B,0x0A,0x08,0x0C,0x04,
    0x08,0x04,0x05,0x07,0x07,0x03,0x0A,0x05,0x07,0x07,0xCF,0xCF,0x02,
    0xFF,0x14,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x02,0x10,
    0x22,0x22,0x00,0x00,0x00,0x00,0x22,0x22,0x00,0x00,0x00,0x00,0x00,
    0x16,0x22,0x22,0x00,0x00,0x00,0x00,0x22,0x22,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x0A,0x08,0x0C,0x09,0x0B,
    0x0A,0x08,0x0C,0x04,0x08,0x04,0x05,0x07,0x07,0x03,0x0A,0x05,0x07,
    0x07,0xCF,0xCF,0xFF,0x14,0xFF,0xFF,0x19,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x01,0x00,0xFF,0x06,0x00,
};

void battle_init(BattleState *b)
{
    int i;
    memset(b, 0, sizeof *b);
    for (i = 0; i < BATTLE_UNITS; i++) {
        b->units[i].slot = i;
        b->units[i].story_79 = 0xFF;
        b->units[i].story_7a = 0xFF;
        /* 183B:000A clears combat positions 4004/4036 to 0xFFFF. */
        b->units[i].x = (int)(u16)0xFFFF;
        b->units[i].y = (int)(u16)0xFFFF;
        b->units[i].anim_ptr = 0x270; /* stream 0 fallback until first move */
    }
    memset(b->target_table, 0xFF, sizeof b->target_table);
    memset(b->order_queue, 0xFF, sizeof b->order_queue);
    memset(b->path_steps, 0x02, sizeof b->path_steps); /* 183B:000A path sentinel */
    b->combat_active = 1;
    b->plan_source = BATTLE_PLAN_SCRIPTED;
    b->picker_cursor = 0x0C; /* [55CA]:2B20 init 0x0C */
    memset(b->facing, 0xFF, sizeof b->facing); /* empty 3920 slots */
    b->anim_timer = 0x0064; /* image DS:315A = 64 00 */
    b->anim_parity = 0;     /* image DS:315C = 00 00 */
    b->c620 = 0;            /* live GAME5: C620=0 (center slot 0) */
    b->combat_graphics = 1; /* live GAME5: [2E3A]=1 */
    b->combat_messages = 0; /* BSS None; 183B:24F0 prompt wiring OPEN */
    /* Harness-neutral open map default: all props 0 passable with gate=1;
     * callers/tests override map.len/base/gate/props for real tile data. */
    b->map.len = BATTLE_MAP_MAX;
    b->map.base = 0;
    b->map.gate = 1;
    memcpy(b->room_story_src, s_urbanmech, sizeof s_urbanmech); /* [569A]:0x65B */
    b->phase = BATTLE_INIT;
}

int battle_add_unit(BattleState *b, int slot, u8 side, u8 kind,
                    const char *name, const u8 armor[BATTLE_LOCS],
                    const u8 maxarmor[BATTLE_LOCS], int x, int y)
{
    BattleUnit *u;
    size_t n;
    if (slot < 0 || slot >= BATTLE_UNITS)
        return -1;
    u = &b->units[slot];
    u->slot = slot;
    u->side = side;
    u->kind = kind;
    memset(u->name, 0, sizeof u->name);
    if (name) {
        n = strlen(name);
        if (n > sizeof u->name - 1)
            n = sizeof u->name - 1;
        memcpy(u->name, name, n);
    }
    memcpy(u->armor, armor, BATTLE_LOCS);
    memcpy(u->maxarmor, maxarmor, BATTLE_LOCS);
    memset(u->structure, BATTLE_DEFAULT_STRUCTURE, BATTLE_STRUCT);
    memset(u->max_structure, BATTLE_DEFAULT_STRUCTURE, BATTLE_STRUCT);
    memset(u->actuators, 0, sizeof u->actuators);
    memset(u->crit_slots, 0, sizeof u->crit_slots);
    memset(u->crit_aux, 0, sizeof u->crit_aux);
    memset(u->ammo_stage, 0xFF, sizeof u->ammo_stage); /* harness default: all stages valid */
    u->path_index = 0;
    u->equipped_weapon = 0x10;
    u->walk_mp = 4;
    u->jump_mp = 0;
    u->inf_move_mp = 4;
    u->inf_armor = 1;
    u->tonnage = BATTLE_DEFAULT_TONNAGE;
    u->x = x;
    u->y = y;
    u->alive = 1;
    u->fled = 0;
    u->action = 0;
    u->skill = 0;
    u->move_mode = 0xFF; /* order queue init 183B:000A: no move -> stationary TN/heat base 0 */
    u->heat = 0;
    u->heat_pool = 0;
    u->heat_surge = 0;
    u->round_count = 0;
    u->heat_vis = 0;
    u->heat_range = 0;
    u->story_byte = 0;
    u->link = 0x11;
    u->link_base = 0x11;
    u->link_fallback = 0x15;
    u->occupied = 1;
    u->marker_393c = 0;
    u->story_7b = 0;
    u->story_byte0 = (u8)(name && name[0] ? (u8)name[0] : 0);
    u->story_79 = 0xFF;
    u->story_7a = 0xFF;
    return slot;
}

int battle_set_unit_structure(BattleState *b, int slot,
                              const u8 structure[BATTLE_STRUCT])
{
    if (!b || !structure || slot < 0 || slot >= BATTLE_UNITS)
        return -1;
    memcpy(b->units[slot].structure, structure, BATTLE_STRUCT);
    return 0;
}

int battle_set_unit_tonnage(BattleState *b, int slot, u8 tonnage)
{
    if (!b || slot < 0 || slot >= BATTLE_UNITS)
        return -1;
    b->units[slot].tonnage = tonnage;
    return 0;
}

int battle_infantry_record_index(int slot)
{
    if (slot >= 4 && slot <= 11)
        return slot - 4;
    if (slot >= 16 && slot <= 23)
        return slot - 8;
    return -1;
}

void battle_setup_story(BattleState *b, const u8 *story, size_t stride)
{
    int i;
    battle_init(b);
    for (i = 0; i < 8; i++) {
        const u8 *sl = story + (size_t)i * stride;
        int unit = (i < 4) ? i : 12 + (i - 4);
        BattleUnit *u = &b->units[unit];
        /* Story mirror: keeps the full 125-byte records (spawner reads the
         * party guard byte0 and writes enemy slots 4..7). */
        memcpy(b->story[i], sl, BATTLE_STORY_STRIDE);
        if (sl[0] == 0x00 || sl[0] == 0xFF)
            continue; /* empty slot (status-byte offset assumed 0) */
        u->slot = unit;
        u->side = (i < 4) ? SIDE_PARTY : SIDE_ENEMY;
        u->kind = KIND_MECH; /* default; human/mech split open */
        memset(u->name, 0, sizeof u->name);
        memcpy(u->armor, sl + 0x11, BATTLE_LOCS);
        memcpy(u->maxarmor, sl + 0x56, BATTLE_LOCS);
        memcpy(u->structure, sl + 0x1C, BATTLE_STRUCT);
        memcpy(u->max_structure, sl + 0x61, BATTLE_STRUCT);
        memcpy(u->actuators, sl + 0x24, 4);
        memcpy(u->crit_slots, sl + 0x33, 35);
        memcpy(u->crit_aux, sl + 0x75, 4);
        memcpy(u->ammo_stage, sl + 0x27, BATTLE_TARGET_STAGES);
        u->path_index = 0;
        u->equipped_weapon = 0x10;
        u->walk_mp = sl[0x31]; /* C755 */
        u->jump_mp = sl[0x32]; /* C756 */
        u->inf_move_mp = 4;
        u->inf_armor = 1;
        u->tonnage = sl[0x10];
        u->x = 0;
        u->y = 0;
        u->alive = 1;
        u->fled = 0;
        u->action = 0;
        u->skill = 0;
        u->move_mode = 0xFF; /* order queue init 183B:000A: no move -> stationary TN/heat base 0 */
        u->heat = 0;
        u->heat_pool = 0;
        u->heat_surge = 0;
        u->round_count = 0;
        u->heat_vis = 0;
        u->heat_range = 0;
        u->story_byte = 0;
        u->link = 0x11;
        u->link_base = 0x11;
        u->link_fallback = 0x15;
        u->occupied = 1;
        u->marker_393c = 0;
        u->story_7b = 0;
        u->story_byte0 = sl[0];
        u->story_79 = sl[0x79];
        u->story_7a = sl[0x7A];
        }
    b->phase = BATTLE_INIT;
}

int battle_distance_octile(int x1, int y1, int x2, int y2)
{
    /* 1631:0BB5 unpacks both packed words then computes octile; C stores the
     * packed 4004/4036 words directly in BattleUnit.x/y. */
    int dx, dy;
    u16 ax = (u16)x1, ay = (u16)y1, bx = (u16)x2, by = (u16)y2;
    dx = battle_unpack_x(ax) - battle_unpack_x(bx);
    if (dx < 0)
        dx = -dx;
    dy = battle_unpack_y(ay) - battle_unpack_y(by);
    if (dy < 0)
        dy = -dy;
    if (dx > dy)
        return (dx >> 1) + dy;
    return (dy >> 1) + dx;
}

int battle_mp_budget(const BattleState *b, int slot, int mode)
{
    const BattleUnit *u;
    int mp;
    if (!b || slot < 0 || slot >= BATTLE_UNITS)
        return 0;
    u = &b->units[slot];
    if (slot < 4 || (slot >= 12 && slot < 16)) {
        /* 183B:22BC mech MP. */
        int flag = 0;
        u8 a0, a1;
        int bit;
        if (mode == 2) {
            mp = (int)u->jump_mp; /* mode2 skips actuators/heat/run path */
        } else {
            mp = (int)u->walk_mp;
            a0 = u->actuators[0];
            a1 = u->actuators[1];
            if (((a0 | a1) & 0x08) == 0) {
                mp = 1;
                flag = 1;
            } else {
                if (((a0 & 0x08) && (a1 & 0x08)) == 0) {
                    mp >>= 1;
                    if (u->walk_mp & 1)
                        mp++;
                    flag = 1;
                }
                for (bit = 4; bit > 0; bit >>= 1) {
                    if (!(a0 & bit)) {
                        mp--;
                        flag = 1;
                    }
                    if (!(a1 & bit)) {
                        mp--;
                        flag = 1;
                    }
                    if (flag && mp == 0)
                        mp = 1;
                }
            }
            /* signed idiv heat/5 then mode1 run 50% + odd walk bit */
            mp -= (int)((s8)u->heat) / 5;
            if (mode == 1) {
                mp += mp >> 1;
                if (u->walk_mp & 1)
                    mp++;
            }
        }
        if ((u8)u->heat == 0x1E)
            mp = 0;
        if (mp < 0)
            mp = 0;
        return mp; /* 22BC has no upper clamp */
    }
    /* 183B:2474 infantry MP. 03AB calls 2474(local+bp36): party infantry
     * slots 4-11 -> arg 4-11 (record arg-4 = slot-4); enemy infantry
     * slots 16-19 -> arg 8-11 (record arg-4 = slot-12); slots 20-23 ->
     * arg 12-15 >=0xC -> flat 6. Staged inf_move_mp/inf_armor carry the
     * corresponding record bytes (+2/+0x0D). */
    mp = 6;
    if ((slot >= 4 && slot < 12) || (slot >= 16 && slot < 20)) {
        mp = (3 * (int)(s8)u->inf_move_mp) >> 2;
        if (mp < 3)
            mp = 3;
        if ((int)(s8)u->inf_armor > 1)
            mp >>= 1;
    }
    if (mp > 8)
        mp = 8;
    return mp;
}

int battle_range_band(const BattleState *b, int attacker_slot, int target_slot,
                      int widx, const CombatWeapon *weapons)
{
    const BattleUnit *a, *t;
    const CombatWeapon *w;
    u16 ux, uy, cx, cy;
    int dist, band, medium, shortr;
    u8 bands;
    if (!b || !weapons || attacker_slot < 0 || attacker_slot >= BATTLE_UNITS ||
        target_slot < 0 || target_slot >= BATTLE_UNITS ||
        widx < 0 || widx >= 33)
        return 3;
    a = &b->units[attacker_slot];
    t = &b->units[target_slot];
    w = &weapons[widx];
    ux = (u16)t->x;
    uy = (u16)t->y;
    cx = (u16)a->x; /* 1AE8 snaps cursor to actor pos before 0F24 */
    cy = (u16)a->y;
    /* 0F24 mech-target packed nudge when dist > 3 (cursor vs target). */
    if (battle_is_mech_slot(target_slot) &&
        battle_distance_octile(ux, uy, cx, cy) > 3) {
        if (cx < ux) {
            ux--;
            if (((u8)ux) & 0x80)
                ux &= 0x0F7F;
        }
        if (cx > ux) {
            ux++;
            if (((u8)ux) & 0x80)
                ux = (u16)(ux + 0x80);
        }
        if (cy < uy) {
            uy = (u16)(uy - 2);
            if (((u8)uy) & 0x80)
                uy &= 0x0F07F;
        }
    }
    dist = battle_distance_octile(ux, uy, cx, cy);
    band = 3;
    if ((int)w->b4 > dist) /* weapon +0x0F long range */
        band = 2;
    bands = w->b3; /* weapon +0x0E range bands */
    medium = (int)(bands & 0x1F);
    shortr = (int)(bands >> 5);
    if ((w->flags & 0x80) == 0 && widx != 0x20) {
        medium *= 3;
        shortr *= 3;
    }
    if (dist < medium)
        band = 1;
    if (dist < shortr)
        band = 0;
    return band;
}

void battle_order_queue_consume(BattleState *b)
{
    int row;
    if (!b)
        return;
    for (row = 0; row < 12; row++) { /* 1AE8:0F08 loops rows 0..0xB only */
        u8 *e = b->order_queue[row][0];
        const BattleUnit *u = &b->units[row];
        u8 hi, xlo, ylo;
        if (e[0] == 0xFF)
            continue;
        hi = (u8)((((u->y >> 12) & 0x0F) << 4) | ((u->x >> 8) & 0x0F));
        xlo = (u8)(u->x & 0x7F);
        ylo = (u8)(u->y & 0x7F);
        if (e[1] != hi || e[2] != xlo || e[3] != ylo)
            continue;
        /* shift entries 1..11 left by 4 bytes (44 bytes), then entry11
         * byte0 at row offset 0x2C = 0xFF. */
        memmove(&b->order_queue[row][0][0], &b->order_queue[row][1][0],
                44);
        b->order_queue[row][11][0] = 0xFF;
        b->units[row].move_mode = b->order_queue[row][0][0];
    }
}

void battle_build_path(BattleState *b, int slot)
{
    static const u8 path_masks[4] = { 0x09, 0x03, 0x0C, 0x06 }; /* 3B12 */
    BattleUnit *u;
    u8 entry_facing;
    u16 trace_x = 0x1A, trace_y = 0x0C; /* 193B bp-8/bp-0E fixed origin */
    size_t order_total = sizeof b->order_queue;
    size_t path_total = sizeof b->path_steps;
    size_t path_base;
    u8 *order_flat = &b->order_queue[0][0][0];
    u8 *path_flat = &b->path_steps[0][0];
    int order_off = 0, path_off = 0;
    if (!b || slot < 0 || slot >= BATTLE_UNITS)
        return;
    memset(b->path_steps[slot], 0x02, BATTLE_PATH_ROW);
    u = &b->units[slot];
    if (!u->alive)
        return;
    /* Caller 183B/03AB centers A44B/A44D on the unit (0800:17BB); 193B copies
     * them into step cursor E486/E488. */
    b->cursor_x = (u16)u->x;
    b->cursor_y = (u16)u->y;
    b->step_cursor_x = b->cursor_x;
    b->step_cursor_y = b->cursor_y;
    entry_facing = b->facing[slot];
    b->move_mp = (s16)battle_mp_budget(b, slot, u->move_mode == 0xFF ? 0 :
                                       (int)u->move_mode);
    if (b->move_mp <= 0)
        return;
    path_base = (size_t)slot * BATTLE_PATH_ROW;
    /* 193B order scan: base 0x32C6 + 0x30*slot plus an UNBOUNDED running
     * byte offset (bp-20), so a 12-entry non-FF row reads the next slot's
     * order row.  order_queue[24][12][4] is contiguous with the original
     * 24x0x30 layout, so model the cross-row read inside the array; at the
     * array end the original would read following runtime globals with a
     * different C layout, so stop safely (residual documented). */
    for (;;) {
        size_t idx = (size_t)slot * BATTLE_ORDER_BYTES + (size_t)order_off;
        u8 mode;
        u16 tx, ty;
        if (idx >= order_total || idx + 3 >= order_total)
            break; /* C boundary guard (original reads next globals) */
        mode = order_flat[idx];
        if (mode == 0xFF)
            break; /* 193B stops at first FF mode */
        tx = (u16)(order_flat[idx + 2] |
                   ((order_flat[idx + 1] & 0x0F) << 8));
        ty = (u16)(order_flat[idx + 3] |
                   ((order_flat[idx + 1] & 0xF0) << 8));
        order_off += 4;
        if ((slot < 0x0C && b->order_clear_flag[slot] == 0) ||
            entry_facing == 0xFF) {
            int d = battle_dir8(b->step_cursor_x, b->step_cursor_y, tx, ty);
            b->facing[slot & 0x7F] = (u8)d;
        }
        b->step_blocked = 0;
        while (b->move_mp > 0 &&
               !(b->step_cursor_x == tx && b->step_cursor_y == ty) &&
               !b->step_blocked) {
            int idx_tile, prop, cost = 1;
            u8 mask;
            size_t w;
            battle_step_0006(b, slot, tx, ty, trace_x, trace_y, 0);
            trace_x = (u16)(trace_x + (u16)b->step_dx);
            trace_y = (u16)(trace_y + (u16)b->step_dy);
            /* 193B writes pair at 0x40B4 + 0x18*slot + bp-12; bp-12 is
             * unbounded, so step 13 overwrites the next slot's path row.
             * path_steps[24][24] is contiguous with the original 24x0x18
             * layout: model cross-row writes inside the array, skip writes
             * past the array end (original writes following globals). */
            w = path_base + (size_t)path_off;
            if (w + 1 < path_total) {
                path_flat[w] = (u8)b->step_dx;
                path_flat[w + 1] = (u8)b->step_dy;
            }
            path_off += 2;
            idx_tile = (int)(((s16)trace_y >> 1) * 0x18) +
                       (((int)(s16)trace_x - 0x0D) >> 1);
            mask = path_masks[((trace_y & 1) << 1) | (trace_x & 1)];
            if ((trace_x & 1) && (b->cursor_x & 1)) {
                idx_tile++;
                mask ^= 0x0A;
            }
            if ((trace_y & 1) && (b->cursor_y & 1)) {
                idx_tile += 0x18;
                mask ^= 0x05;
            }
            prop = (int)battle_map_prop(b, (int)b->map.base + idx_tile);
            if (mode != 2 && prop < 0x40) {
                if (prop & mask)
                    cost = 2;
                if ((prop & 0xF0) == 0x20 && (prop & mask))
                    cost = 3;
            }
            b->move_mp -= cost;
            if (b->move_mp < 0)
                b->move_mp = 0;
        }
    }
    b->facing[slot & 0x7F] = entry_facing; /* 1C0A writeback quirk */
}

void battle_manual_move_prepare(BattleState *b, int slot)
{
    if (!b || slot < 0 || slot >= BATTLE_UNITS)
        return;
    if (slot < 0x0C && b->order_clear_flag[slot] != 0) {
        memset(b->order_queue[slot], 0xFF, BATTLE_ORDER_BYTES);
        b->order_clear_flag[slot] = 0;
        b->units[slot].move_mode = 0xFF;
    }
}

int battle_manual_move_check(const BattleState *b, int slot, int sel)
{
    const u8 *e;
    if (!b || slot < 0 || slot >= BATTLE_UNITS)
        return 1;
    if (slot >= 4)
        return 2; /* bypass mode/Jump/same-mode/confirm checks */
    e = b->order_queue[slot][0];
    if (e[0] == 0xFF && e[1] == 0xFF)
        return 1; /* entry0 word == 0xFFFF (empty row) */
    if (sel == 2 && b->units[slot].jump_mp == 0)
        return 1; /* Jump gate C756 */
    if (e[0] == (u8)sel)
        return 1; /* same-mode exit */
    return 0;
}

int battle_manual_order_insert(BattleState *b, int slot, u8 sel, int x, int y)
{
    u8 hi, xlo, ylo;
    u8 *row;
    int off;
    if (!b || slot < 0 || slot >= BATTLE_UNITS)
        return -1;
    hi = (u8)((((y >> 12) & 0x0F) << 4) | ((x >> 8) & 0x0F));
    xlo = (u8)(x & 0x7F);
    ylo = (u8)(y & 0x7F);
    row = &b->order_queue[slot][0][0];
    /* duplicate compare is on bytes +1..+3 (packed coords), not mode */
    for (off = 0; off < BATTLE_ORDER_BYTES; off += 4) {
        const u8 *e = row + off;
        if (e[0] != 0xFF && e[1] == hi && e[2] == xlo && e[3] == ylo)
            return 0;
    }
    for (off = 0; off < BATTLE_ORDER_BYTES; off += 4) {
        u8 *e = row + off;
        if (e[0] == 0xFF) {
            e[0] = sel;
            e[1] = hi;
            e[2] = xlo;
            e[3] = ylo;
            b->units[slot].move_mode = sel;
            return 1;
        }
    }
    return -1; /* original would write into next row at +0x30; C guards */
}

void battle_manual_attack_prepare(BattleState *b, int slot)
{
    if (!b || slot < 0 || slot >= BATTLE_UNITS)
        return;
    if (slot < 0x0C)
        b->order_clear_flag[slot] = 0; /* 1543:0004 clears 3994 only */
}

int battle_manual_attack_list(const BattleState *b, int slot, u8 out[12])
{
    int i, n = 0;
    if (!b || !out || slot < 0 || slot >= BATTLE_UNITS)
        return 0;
    for (i = 0; i < 35 && n < 12; i++) {
        u8 raw = b->units[slot].crit_slots[i];
        u8 low = (u8)(raw & 0x7F);
        if (low >= 0x10 && low <= 0x20)
            out[n++] = raw;
    }
    return n;
}

int battle_manual_attack_heat_cap(BattleState *b, int slot)
{
    int i;
    if (!b || slot < 0 || slot >= BATTLE_UNITS)
        return 0;
    if (!battle_is_mech_slot(slot) || b->units[slot].heat != 0x1E)
        return 0; /* 1543 compares == 0x1E, not >= */
    for (i = 0; i < BATTLE_TARGET_STAGES; i++)
        b->target_table[slot][i] |= 0x80;
    return 1;
}

int battle_manual_attack_stage(BattleState *b, int slot, int stage, u8 raw)
{
    u8 cell;
    int t;
    if (!b || slot < 0 || slot >= BATTLE_UNITS || stage < 0 ||
        stage >= BATTLE_TARGET_STAGES)
        return 0;
    if (raw & 0x80) {
        b->target_table[slot][stage] = 0xFF;
        return 0; /* personal-flag raw -> FF */
    }
    cell = b->target_table[slot][stage];
    if (cell == 0xFF)
        return 0;
    t = (int)(cell & 0x7F);
    if (t >= BATTLE_UNITS || !b->units[t].alive) {
        b->target_table[slot][stage] = 0xFF;
        return 0;
    }
    b->target_table[slot][stage] = (u8)(cell & 0x7F);
    return 1;
}

int battle_manual_attack_can_fire(const BattleState *b, int slot, int stage)
{
    if (!b || slot < 0 || slot >= BATTLE_UNITS || stage < 0 ||
        stage >= BATTLE_TARGET_STAGES)
        return 0;
    return b->units[slot].ammo_stage[stage] != 0;
}

int battle_picker_step(BattleState *b, int slot, int stage, int choice)
{
    int cur, tries = 0;
    if (!b || slot < 0 || slot >= BATTLE_UNITS || stage < 0 ||
        stage >= BATTLE_TARGET_STAGES)
        return 0;
    cur = b->picker_cursor;
    if (cur < 0x0C || cur > 0x17)
        cur = 0x0C;
    /* dead cursor target advances and continues (C bounds the asm's
     * unbounded loop to 12 entries, one full sweep of 0x0C..0x17) */
    while (cur >= BATTLE_UNITS || !b->units[cur].alive) {
        cur = (cur >= 0x17) ? 0x0C : cur + 1;
        tries++;
        if (tries >= 12) {
            b->picker_cursor = (u8)cur;
            return 0; /* bound: no live target */
        }
    }
    b->picker_cursor = (u8)cur;
    if (choice == 0) {
        b->target_table[slot][stage] = (u8)cur;
        return 0;
    }
    if (choice == 2) {
        b->target_table[slot][stage] = 0xFF;
        return 0;
    }
    if (choice == 1) {
        b->picker_cursor = (u8)((cur >= 0x17) ? 0x0C : cur + 1);
        return 1;
    }
    return 0;
}

/* 207F:0971 direction helper. Table bytes ff 06 02 ff 04 05 03 ff 00 07 01 ff ff
 * ff ff ff (file 0x1FD00 = runtime DS:246C:0240 = live 1DE9:0240). Algorithm
 * ports the exact 16-bit comparisons/masks at UNBTECH_207F.asm:1553-1671. */
int battle_dir8(u16 x1, u16 y1, u16 x2, u16 y2)
{
    static const s8 dir_tab[16] = {
        -1, 6, 2, -1, 4, 5, 3, -1, 0, 7, 1, -1, -1, -1, -1, -1
    };
    u16 dxv, cx, bx, ax, di;
    u8 ah, bh, al;
    int code = 0;
    al = (u8)((y1 & 0xFF) - (y2 & 0xFF));
    dxv = (u16)(s16)(s8)al;
    ah = (u8)(((y1 >> 8) & 0xFF) & 0xF0);
    bh = (u8)(((y2 >> 8) & 0xFF) & 0xF0);
    if (bh != ah) {
        if (bh < ah)
            dxv &= 0x007F;
        else
            dxv |= 0x0080;
    }
    di = dxv;
    cx = (u16)(x2 - x1);
    ah = (u8)((x1 >> 8) & 0xFF);
    bh = (u8)((x2 >> 8) & 0xFF);
    if (bh != ah) {
        if (bh < ah)
            cx |= 0x0080;
        else
            cx &= 0x007F;
    }
    bx = cx;
    if (bx & 0x8000)
        bx = (u16)(-(s16)bx);
    ax = (u16)(di << 1);
    if (!((s16)ax < (s16)bx))
        code |= 8;
    ax = (u16)((u16)(-(s16)di) << 1);
    if (!((s16)ax < (s16)bx))
        code |= 4;
    bx = di;
    if (bx & 0x8000)
        bx = (u16)(-(s16)bx);
    ax = (u16)(cx << 1);
    if (!((s16)ax < (s16)bx))
        code |= 2;
    ax = (u16)((u16)(-(s16)cx) << 1);
    if (!((s16)ax < (s16)bx))
        code |= 1;
    return dir_tab[code];
}

int battle_unpack_x(u16 w)
{
    return (int)(((w >> 8) & 0x0F) * 0x80 + (w & 0x7F));
}

int battle_unpack_y(u16 w)
{
    return (int)(((w >> 12) & 0x0F) * 0x80 + (w & 0x7F));
}

u8 battle_map_prop(const BattleState *b, int idx)
{
    if (!b || idx < 0 || (u32)idx >= (u32)b->map.len)
        return 0xFF; /* C bounds guard: out-of-range treated blocked */
    return b->map.props[idx];
}

/* 0800:191B cursor delta step: dx/dy loop counts with packed carry fixes
 * (X: clear 0x0F80 / add 0x0080, Y: clear 0x0F80 / add 0x0F80 on low-byte
 * bit 7). Used by the executor and by 183B:000A formation positioning. */
void battle_coord_step(u16 *x, u16 *y, int dx, int dy)
{
    while (dx < 0) {
        *x = (u16)(*x - 1);
        if (((u8)*x) & 0x80)
            *x &= 0x0F7F;
        dx++;
    }
    while (dx > 0) {
        *x = (u16)(*x + 1);
        if (((u8)*x) & 0x80)
            *x = (u16)(*x + 0x80);
        dx--;
    }
    while (dy < 0) {
        *y = (u16)(*y - 1);
        if (((u8)*y) & 0x80)
            *y &= 0x0F07F;
        dy++;
    }
    while (dy > 0) {
        *y = (u16)(*y + 1);
        if (((u8)*y) & 0x80)
            *y = (u16)(*y + 0x0F80);
        dy--;
    }
}

/* 1631:16AB movement-step blocker (occupancy/adjacency + flag attack branch).
 * dx/dy args are dead in the original (never read). Returns 1 blocked / 0 clear. */
static int battle_move_blocker_16ab(BattleState *b, int slot, int dx, int dy,
                                    int flag)
{
    int found = 0;
    u16 cx, cy;
    (void)dx;
    (void)dy;
    if (!b)
        return 0;
    cx = b->cursor_x;
    cy = b->cursor_y;
    if (slot < 4 || (slot >= 12 && slot < 16)) {
        u16 cx1;
        int ucx1, outer, k;
        /* mech scan: slots 0-3/12-15, alive, self excluded, same Y, X within 2 */
        cx1 = (u16)(cx + 1);
        if (((u8)cx1) & 0x80)
            cx1 = (u16)(cx1 + 0x80);
        ucx1 = battle_unpack_x(cx1);
        for (outer = 0; outer < 4 && !found; outer++) {
            for (k = 0; k < 2; k++) {
                int si = outer + k * 12;
                u16 ux1;
                int uux1;
                if (si == slot || !b->units[si].alive)
                    continue;
                if ((u16)b->units[si].y != cy)
                    continue;
                ux1 = (u16)(b->units[si].x + 1);
                if (((u8)ux1) & 0x80)
                    ux1 = (u16)(ux1 + 0x80);
                uux1 = battle_unpack_x(ux1);
                if (abs(uux1 - ucx1) < 3) {
                    found = 1;
                    break;
                }
            }
        }
        if (found)
            return 1;
        /* second scan 192C: same-side infantry (4-11 party mech / 16-23 enemy
         * mech), alive, same Y, |unpack(cursorX) - unpack(X)| < 2 */
        {
            int base = (slot < 0x0C) ? 4 : 0x10;
            int ucx = battle_unpack_x(cx);
            for (k = 0; k < 8; k++) {
                int si = base + k;
                int ux;
                if (si >= BATTLE_UNITS || !b->units[si].alive)
                    continue;
                if ((u16)b->units[si].y != cy)
                    continue;
                ux = battle_unpack_x((u16)b->units[si].x);
                if (abs(ucx - ux) < 2) {
                    found = 1;
                    break;
                }
            }
        }
        if (found)
            return 1;
        if (flag == 0)
            return 0;
        /* attack branch 19C0: opposite infantry group, alive, same Y,
         * |unpack(cursorX)-unpack(X)| < 2 -> kill + record/C614/C623 writes;
         * does not set found/exit; sets 014A=0 when rec < 2. */
        {
            int base = ((slot < 0x0C) ? 4 : 0x10) ^ 0x14;
            int ucx = battle_unpack_x(cx);
            for (k = 0; k < 8; k++) {
                int si = base + k;
                int ux, rec;
                if (si >= BATTLE_UNITS || !b->units[si].alive)
                    continue;
                if ((u16)b->units[si].y != cy)
                    continue;
                ux = battle_unpack_x((u16)b->units[si].x);
                if (abs(ucx - ux) >= 2)
                    continue;
                rec = battle_infantry_record_index(si);
                b->units[si].alive = 0;
                b->units[si].display_409a = 0x7E;
                b->units[si].d55e = 0;
                if (rec >= 0 && rec < BATTLE_INFANTRY_RECORDS) {
                    b->infantry_records[rec][0x0F] = 0;
                    b->infantry_records[rec][0x00] = 0xFF;
                    if (rec < 2)
                        b->combat_active = 0;
                }
            }
        }
        return 0;
    } else {
        /* infantry path 16D2: exact-position occupancy slots 4-11 and 16-23
         * (self excluded), then second pass scans mech slots 0-3/12-15 for
         * same Y and |X diff|<=1 via 191B-style packed ±1 comparison. */
        int si, k;
        u16 orig_cx = cx;
        u16 orig_cy = cy;
        for (si = 4; si < 12; si++) {
            if (si != slot) {
                if ((u16)b->units[si].x == cx &&
                    (u16)b->units[si].y == cy) {
                    found = 1;
                    break;
                }
            }
            if (si + 12 != slot) {
                if ((u16)b->units[si + 12].x == cx &&
                    (u16)b->units[si + 12].y == cy) {
                    found = 1;
                    break;
                }
            }
        }
        if (found)
            return 1;
        for (si = 0; si < 4 && !found; si++) {
            for (k = 0; k < 2 && !found; k++) {
                int mj = si + k * 12;
                u16 tx, txm1, txp1;
                if ((u16)b->units[mj].y != orig_cy)
                    continue;
                tx = (u16)b->units[mj].x;
                if (tx == orig_cx) {
                    found = 1;
                    break;
                }
                txm1 = (u16)(tx - 1);
                if (((u8)txm1) & 0x80)
                    txm1 &= 0x0F7F;
                if (txm1 == orig_cx) {
                    found = 1;
                    break;
                }
                txp1 = (u16)(tx + 1);
                if (((u8)txp1) & 0x80)
                    txp1 = (u16)(txp1 + 0x80);
                if (txp1 == orig_cx) {
                    found = 1;
                    break;
                }
            }
        }
        return found ? 1 : 0;
    }
}

void battle_step_0006(BattleState *b, int slot, u16 tx, u16 ty,
                      u16 trace_x, u16 trace_y, int anim)
{
    static const s16 dx_tab[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
    static const s16 dy_tab[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
    static const s16 xcarry[8] = { 0, 128, 128, 128, 0, -128, -128, -128 };
    static const s16 ycarry[8] = { -3968, -3968, 0, 3968, 3968, 3968, 0, -3968 };
    static const s8 turn_tab[16] = {
        7, -6, 5, -4, 3, -2, 1, 0, -7, 6, -5, 4, -3, 2, -1, 0
    };
    int dir, mech, k, nd, diff;
    if (!b)
        return;
    if (anim) {
        if (--b->anim_timer == 0) {
            b->anim_timer = 0x1E;
            b->anim_parity ^= 8;
        }
    } else {
        b->anim_parity = 0;
    }
    dir = (s8)b->facing[slot & 0x7F];
    mech = 0;
    if ((slot & 0x7F) < 4)
        mech = 1;
    else if (slot >= 0x0C && slot < 0x10)
        mech = 1;
    b->step_dx = 0;
    b->step_dy = 0;
    nd = battle_dir8(b->step_cursor_x, b->step_cursor_y, tx, ty);
    if (nd < 0)
        return;
    diff = nd - dir;
    if (diff) {
        diff &= 7;
        if (diff < 5)
            dir = (dir + 1) & 7;
        else
            dir = (dir - 1) & 7;
    }
    for (k = 7; k >= 0; k--) {
        int d = (dir + turn_tab[(b->anim_parity & 8) + k]) & 7;
        u16 candx = (u16)(b->step_cursor_x + dx_tab[d]);
        u16 candy = (u16)(b->step_cursor_y + dy_tab[d]);
        u16 x2 = (u16)(trace_x + dx_tab[d]);
        u16 y2 = (u16)(trace_y + dy_tab[d]);
        int idx, blocked;
        if (((u8)candx) & 0x80)
            candx = (u16)(candx + xcarry[d]);
        if (((u8)candy) & 0x80)
            candy = (u16)(candy + ycarry[d]);
        idx = (int)(((s16)y2 >> 1) * 0x18) +
              (((int)(s16)x2 - 0x0D) >> 1);
        if (!(x2 & 1) && (b->cursor_x & 1))
            idx++;
        if ((y2 & 1) && (b->cursor_y & 1))
            idx += 0x18;
        blocked = ((int)battle_map_prop(b, (int)b->map.base + idx) >=
                   (int)b->map.gate);
        if (!blocked && mech) {
            idx += (((x2 & 1) == (b->cursor_x & 1)) ? 1 : -1);
            blocked = ((int)battle_map_prop(b, (int)b->map.base + idx) >=
                       (int)b->map.gate);
        }
        if (!blocked && slot < 0x80) {
            u16 sx = b->cursor_x, sy = b->cursor_y;
            int br;
            b->cursor_x = candx;
            b->cursor_y = candy;
            br = battle_move_blocker_16ab(b, slot, (int)dx_tab[d],
                                          (int)dy_tab[d], 0);
            b->cursor_x = sx;
            b->cursor_y = sy;
            if (br) {
                blocked = 1;
                if (candx == tx && candy == ty)
                    b->step_blocked = 1;
            }
        }
        if (!blocked) {
            b->step_cursor_x = candx;
            b->step_cursor_y = candy;
            b->facing[slot & 0x7F] = (u8)d;
            b->step_dx = dx_tab[d];
            b->step_dy = dy_tab[d];
            return;
        }
        dir = d;
    }
}

/* 183B:28DB setup scan/path trace (verified UNBTECH_183B.asm:4519-4685).
 * Called by 183B:000A after the spawner when some extended slot is active;
 * its return value REPLACES the "enemies active" flag, so a trace that does
 * not reach the first active unit aborts the encounter.
 *   1. save cursor A44B/A44D;
 *   2. unit = slot 4 X/Y, or slot (s8)C620 when C620 != 8 (17BB seek copies
 *      the coordinate into the cursor, 1314 rebuilds the window, 1DF8 the
 *      base words); [5614]:E486/E488 = cursor (= step_cursor);
 *   3. first active slot 12..23 gives the trace target; no target -> 0;
 *   4. budget [561A]:3770 = 0x1E; trace origin (26,12); each iteration
 *      calls 1631:0006(0x80, targetX, targetY, originX, originY, 0),
 *      adds [561C]:458E/[561E]:4590 to the origin, decrements the budget;
 *      reaching the target sets budget 0 and returns 1;
 *   5. restore cursor (2AA3 = 17BB + 1314) and return [bp-2].
 * Quirk kept exactly: an immediate match at the loop top returns 0 (the
 * [bp-2] flag is cleared at 29F5 before the loop; only the in-loop reach at
 * 2A6F sets it). Out-of-range C620 indexes read outside the array in the
 * original; C clamps to 0xFFFF coordinates (OPEN). */
int battle_setup_scan_28db(BattleState *b)
{
    u16 saved_x, saved_y, ux, uy, tx = 0, ty = 0, mx, my;
    int i, slot, budget, ret = 0, found = 0;

    if (!b)
        return 0;
    saved_x = b->cursor_x;
    saved_y = b->cursor_y;
    ux = (u16)b->units[4].x;
    uy = (u16)b->units[4].y;
    slot = (s8)b->c620;
    if (slot != 8) {
        if (slot >= 0 && slot < BATTLE_UNITS) {
            ux = (u16)b->units[slot].x;
            uy = (u16)b->units[slot].y;
        } else {
            ux = 0xFFFF; /* original reads before/after the array (OPEN) */
            uy = 0xFFFF;
        }
    }
    b->cursor_x = ux;
    b->cursor_y = uy;
    battle_map_rebuild_1314(b); /* 207F:1314 */
    battle_map_update_base(b);  /* 207F:1DF8 */
    b->step_cursor_x = b->cursor_x;
    b->step_cursor_y = b->cursor_y;
    for (i = 12; i < BATTLE_UNITS; i++) {
        if (b->units[i].alive) {
            tx = (u16)b->units[i].x;
            ty = (u16)b->units[i].y;
            found = 1;
            break;
        }
    }
    if (found) {
        budget = 0x1E;
        mx = 0x1A;
        my = 0x0C;
        while (budget > 0) {
            if (b->step_cursor_x == tx && b->step_cursor_y == ty)
                break; /* 2A0B: immediate match returns the cleared flag */
            battle_step_0006(b, 0x80, tx, ty, mx, my, 0);
            mx = (u16)(mx + (u16)b->step_dx);
            my = (u16)(my + (u16)b->step_dy);
            budget--;
            if (b->step_cursor_x == tx && b->step_cursor_y == ty) {
                budget = 0;
                ret = 1;
            }
        }
    }
    /* 2AA3: restore the saved cursor (17BB seek), then 1314. */
    b->cursor_x = saved_x;
    b->cursor_y = saved_y;
    battle_map_rebuild_1314(b);
    return ret;
}

/* 0800:1732 animation stream scripts (16 x 8 bytes at file 0x2B4F0 =
 * runtime seg 0x2965 offsets 0x270..0x2EF; pointer table at 0x3858:0x25A
 * selects stream idx 0..7 for mechs (dir) or 8..15 for infantry (dir+8)).
 * Ops: 0xFD <val> -> [53BE]:slot+0x396C = val (stored in weapon_map[]);
 * 0xFE <N> -> rewind stream pointer by N; 0xFF -> back up one; 0x80..0xFC
 * skipped; non-negative byte returned (caller stores into 409A). */
static const u8 battle_facing_streams[16][8] = {
    { 0xFD, 0x00, 0x00, 0x01, 0x02, 0x03, 0xFE, 0x05 },
    { 0xFD, 0x01, 0x04, 0x05, 0x06, 0x07, 0xFE, 0x05 },
    { 0xFD, 0x02, 0x06, 0x07, 0x04, 0x05, 0xFE, 0x05 },
    { 0xFD, 0x03, 0x05, 0x06, 0x07, 0x04, 0xFE, 0x05 },
    { 0xFD, 0x04, 0x08, 0x09, 0x0A, 0x0B, 0xFE, 0x05 },
    { 0xFD, 0x05, 0x0C, 0x0D, 0x0E, 0x0F, 0xFE, 0x05 },
    { 0xFD, 0x06, 0x0F, 0x0C, 0x0D, 0x0E, 0xFE, 0x05 },
    { 0xFD, 0x07, 0x0E, 0x0F, 0x0C, 0x0D, 0xFE, 0x05 },
    { 0xFD, 0x00, 0x18, 0x19, 0x1A, 0x1B, 0xFE, 0x05 },
    { 0xFD, 0x01, 0x14, 0x15, 0x16, 0x17, 0xFE, 0x05 },
    { 0xFD, 0x02, 0x14, 0x15, 0x16, 0x17, 0xFE, 0x05 },
    { 0xFD, 0x03, 0x14, 0x15, 0x16, 0x17, 0xFE, 0x05 },
    { 0xFD, 0x04, 0x10, 0x11, 0x12, 0x13, 0xFE, 0x05 },
    { 0xFD, 0x05, 0x1C, 0x1D, 0x1E, 0x1F, 0xFE, 0x05 },
    { 0xFD, 0x06, 0x1C, 0x1D, 0x1E, 0x1F, 0xFE, 0x05 },
    { 0xFD, 0x07, 0x1C, 0x1D, 0x1E, 0x1F, 0xFE, 0x05 }
};

static u8 battle_anim_1732(BattleState *b, int slot)
{
    const u8 *st = &battle_facing_streams[0][0];
    u16 ptr = b->units[slot].anim_ptr;
    int guard = 0;
    for (;;) {
        int idx;
        u8 v;
        if (ptr < 0x270 || ptr >= 0x270 + 0x80)
            return 0xFF; /* defensive: original is unbounded */
        idx = (int)(ptr - 0x270);
        v = st[idx];
        ptr++;
        b->units[slot].anim_ptr = ptr;
        if (v < 0x80)
            return v;
        if (v == 0xFD) { /* -3 */
            if (ptr < 0x270 || ptr >= 0x270 + 0x80)
                return 0xFF;
            b->weapon_map[slot] = st[ptr - 0x270];
            b->units[slot].anim_ptr = (u16)(ptr + 1);
            ptr++;
        } else if (v == 0xFE) { /* -2 */
            int n;
            if (ptr < 0x270 || ptr >= 0x270 + 0x80)
                return 0xFF;
            n = st[ptr - 0x270];
            ptr = (u16)(ptr - n);
            b->units[slot].anim_ptr = ptr;
        } else if (v == 0xFF) { /* -1 */
            ptr--;
            b->units[slot].anim_ptr = ptr;
        }
        if (++guard > 64)
            return 0xFF;
    }
}

/* 1AE8:113C step-direction table at 0x3858:2ED1 (signed index dy*4+dx):
 * N=0,NE=1,E=2,SE=3,S=4,SW=5,W=6,NW=7 (matches 0971 numbering). */
static int battle_step_direction(int dx, int dy)
{
    static const s8 dtab[3][3] = {
        { 7, 0, 1 },
        { 6, 0, 2 },
        { 5, 4, 3 }
    };
    if (dx < -1 || dx > 1 || dy < -1 || dy > 1 || (dx == 0 && dy == 0))
        return -1;
    return dtab[dy + 1][dx + 1];
}

/* 207F:13D9 - render one 8x8 block of tile-property bytes into the map
 * window at *di_io (stride 0x18 rows), from the block grids at DS:424/664
 * and tile-pattern/template data at DS:C1D/209D/211D/213D; scratch 20DD.
 * Returns AL = grid1_code | grid2_code (stored by 1314 at 7A4..7AC).
 * The exact port now lives in map_window.c (64K segment model); this
 * wrapper feeds the staged 1DE9 image (raw/raw_len). */
u8 battle_map_13d9(BattleTileMap *m, u16 *di_io, u8 al, u8 bl)
{
    if (!m)
        return 0;
    return map_window_13d9(m->raw, m->raw_len, di_io, al, bl);
}

void battle_map_rebuild_1314(BattleState *b)
{
    BattleTileMap *m;
    if (!b)
        return;
    m = &b->map;
    if (m->raw_len < BATTLE_MAP_RAW_MAX)
        return; /* open-map selftest default: no dynamic window source */
    map_window_rebuild_1314(m->raw, m->raw_len, b->cursor_x, b->cursor_y);
    memcpy(m->props, m->raw + MAP_WINDOW_PROP_OFF, BATTLE_MAP_MAX);
}

void battle_map_update_base(BattleState *b)
{
    MapWindowBase w;
    if (!b)
        return;
    /* 207F:1DF8: derive map tile base [09ED] from cursor [A44B]/[A44D]
     * (low bytes): xt=((x&0xFF)>>1 & 7)+2, yt=((y&0xFF)>>1 & 7)+2,
     * [09EF]=xt, [09F1]=yt*0x18, [09ED]=xt+yt*0x18. 1BFE calls
     * 1314/1DF8 before the E48E/target==0xD check.
     * The three words are mirrored into the struct fields only: the
     * 0x800-byte props mirror (raw+0x7AD) covers [09ED], so writing the
     * segment here would desynchronize it after 1314's copy.  Native
     * callers that own a full 1DE9 segment call map_window_base_1df8. */
    w = map_window_base_calc(b->cursor_x, b->cursor_y);
    b->map.col = w.xt;
    b->map.row_off = w.row;
    b->map.base = w.base;
}

/* --- 1AE8 presentation wiring (0800:0E4B call sites, verified 2026-12-18) ---
 * Original 17BB centers cursor A44B/A44D on the slot_clamped coordinate:
 * slot = ([C620] < 8) ? [C620] : 4; coords from ES:[4004+2*slot] /
 * ES:[4036+2*slot]. Presentation calls the map-rebuild / save-restore /
 * 0E4B cache chain only; paint/anim/06C3 calls are presentation-only. */
static int battle_present_center_slot(const BattleState *b)
{
    int slot = (int)b->c620;
    if (slot >= 8)
        slot = 4;
    if (slot < 0 || slot >= BATTLE_UNITS)
        slot = 0;
    return slot;
}

/* 207F:1ECE staging buffer copy: mode 0 saves the 0x240-byte 07AD window
 * to 3092:4314; mode 1 restores it into the map segment (and props mirror). */
static void battle_present_save_window(BattleState *b)
{
    if (b->map.raw_len >= BATTLE_MAP_RAW_MAX)
        memcpy(b->map_window_save, b->map.raw + 0x7AD, BATTLE_MAP_WINDOW);
    else
        memcpy(b->map_window_save, b->map.props, BATTLE_MAP_WINDOW);
}

static void battle_present_restore_window(BattleState *b)
{
    if (b->map.raw_len >= BATTLE_MAP_RAW_MAX)
        memcpy(b->map.raw + 0x7AD, b->map_window_save, BATTLE_MAP_WINDOW);
    memcpy(b->map.props, b->map_window_save, BATTLE_MAP_WINDOW);
}

/* 1AE8:11DF-1286 movement presentation: only when moved_any && [2E3A]!=0.
 * 17BB center cursor -> 207F:1314 rebuild window -> 1ECE(0) save buffer ->
 * 240B (presentation-only tile anim) -> 18EF base update -> 0E4B caches ->
 * 06C3 (paint). */
static void battle_present_movement(BattleState *b)
{
    int slot;
    u16 saved_x = b->cursor_x, saved_y = b->cursor_y;
    if (!b || !b->combat_graphics)
        return;
    slot = battle_present_center_slot(b);
    b->cursor_x = (u16)b->units[slot].x;
    b->cursor_y = (u16)b->units[slot].y;
    battle_map_rebuild_1314(b); /* 207F:1314 */
    battle_present_save_window(b); /* 207F:1ECE mode 0 */
    battle_map_update_base(b); /* 207F:18EF */
    battle_present_0e4b(b, b->cursor_x, b->cursor_y);
    b->cursor_x = saved_x;
    b->cursor_y = saved_y;
}

/* 1AE8:12C7 post-shot ANM index [bp-24h] (init 0 at 12C7 entry; set at
 * 1AE8:1452 / 1632 / 1648 / 164F).  The 48B7 call at 1AD6 plays
 * O<index>.ANM when nonzero; 0800:48B7 entry always consumes exactly one raw
 * 0BC0 byte (0800:4900 -> 207F:0BC0, reko/UNBTECH_0800.asm:8680).
 * - weapon 0x0F..0x12 (1AE8:1608): party-side firer (<0xC) -> 4, or 7 when
 *   D55E[firer] != 0; enemy firer (>=0xC) -> 3 only when the target slot is
 *   0 and D55E[firer] != 0, else 0.
 * - weapon 0x0A/0x0B (1AE8:143B): 1 for target slot <4 or 0xC..0xF.
 * All other weapons leave it 0.  The clip identity does not change the draw
 * count; D55E is not staged from the live capture (zero default, OPEN exact
 * live value). */
static int battle_present_anm_index(const BattleState *b, int attacker,
                                    int target, u8 widx)
{
    if (!b)
        return 0;
    if (widx >= 0x0F && widx <= 0x12) {
        if (attacker < 0x0C)
            return b->units[attacker].d55e == 0 ? 4 : 7;
        if (target == 0)
            return b->units[attacker].d55e != 0 ? 3 : 0;
        return 0;
    }
    if ((widx == 0x0A || widx == 0x0B) &&
        (target < 4 || (target >= 0x0C && target < 0x10)))
        return 1;
    return 0;
}

/* 1AE8:12C7 post-shot presentation 1631:1F09: 1ECE(1) restore window ->
 * 17BB center cursor -> 240B -> 18EF base update -> 0E4B caches.  The
 * original runs before 12C7:1B0C/1E03 target status/coord clearing, so a
 * killed target is presented at its pre-clear coordinates (its dead slot
 * then keeps these stale caches).
 * After 1F09 the original may call 0800:48B7 at 1AD6 (the ANM player) with
 * [bp-24h]; it is reached only for a HIT with weapon index >= 7 when
 * 42F6[target] (the 0E4B visible cache) is set, and its entry consumes one
 * raw 0BC0 byte regardless of the clip index.  The two outer post-shot
 * 48B7 calls at 1AE8:0D39/0D6E are modeled separately by
 * battle_present_post_shot (called after this one by the executor).
 */
static void battle_present_shot(BattleState *b, int attacker, int target,
                                int target_killed, int post_x, int post_y,
                                u16 pre_x, u16 pre_y, u8 widx, int hit,
                                u8 rng[3])
{
    int slot;
    u8 target_visible;
    u16 saved_x = b->cursor_x, saved_y = b->cursor_y;
    if (!b)
        return;
    /* 1AE8:1A10-1A14: on a hit the original plays cue 4 (0800:19BF) before
     * the weapon-index / 42F6 checks. Wired exactly here; the remaining
     * 19BF combat sites are presentation paths this C model does not run
     * (audit: 1AE8:1527/154B/155D/1575/158D range cues 0D/03/05/06/0B,
     * 19FE cue 9-or-2, 1C7A cue 8, 1CA3 cue 7 room UI, 0800:4A7A cue 0C
     * 48B7(0,0), 11B8:1739 cue 0E, 135D:0977/0A33/0A58/0C6B cues
     * 0F/10/11/0A, 1631:1A13 cue 12), so they stay OPEN. Cue playback is
     * sound-only (0 RNG draws). */
    if (hit)
        battle_play_cue(4);
    if (!b->combat_graphics)
        return;
    if (target_killed && target >= 0 && target < BATTLE_UNITS) {
        b->units[target].x = (int)pre_x;
        b->units[target].y = (int)pre_y;
    }
    battle_present_restore_window(b); /* 207F:1ECE mode 1 */
    slot = battle_present_center_slot(b);
    b->cursor_x = (u16)b->units[slot].x;
    b->cursor_y = (u16)b->units[slot].y;
    battle_map_update_base(b); /* 207F:18EF */
    /* 1AE8:1A25 (EXE 0x17CAC) reads 42F6[target] BEFORE the 1F09 refresh
     * at 1AE8:1A8D (EXE 0x17D0D) inside the ANM-name print loop; the
     * 1AD6 draw below therefore uses this pre-refresh snapshot, not the
     * value battle_present_0e4b is about to write. */
    target_visible = (target >= 0 && target < BATTLE_UNITS)
                         ? b->visible[target] : 0;
    battle_present_0e4b(b, b->cursor_x, b->cursor_y);
    if (target_killed && target >= 0 && target < BATTLE_UNITS) {
        b->units[target].x = post_x;
        b->units[target].y = post_y;
    }
    /* 1AE8:1A07-1AD6: hit -> 19BF(4) -> weapon >= 7 -> 42F6[target] ->
     * name print -> 1ABE(5) -> if [bp-24h] != 0 call 48B7 (entry raw draw). */
    if (hit && widx >= 7 && target >= 0 && target < BATTLE_UNITS &&
        target_visible &&
        battle_present_anm_index(b, attacker, target, widx) != 0) {
        (void)battle_draw_raw(rng, BATTLE_DRAW_PRESENT_48B7);
    }
    b->cursor_x = saved_x;
    b->cursor_y = saved_y;
}

/* 1AE8:0D09..0D76 outer post-shot 0800:48B7 calls (after 12C7 returns).
 * Verified against file 0x16280+0xCFA..0xD80:
 *   0D01: if byte[3986]==0 -> 0D41
 *   0D09: word[4586]=0
 *   0D18: if word[2E3A]==0 -> 0D41
 *   0D20: if target slot [bp-28h]==0x0D:
 *   0D2A:   if word[E48E]!=0 -> 0D41
 *   0D39: 48B7(0x10, 0)   (push 0; push 0x10)
 *   0D41: if word[4586]==0 -> 0D76
 *   0D4D: if (s8)byte[C620] != mapped target idx [bp-0Ch] -> 0D76
 *   0D5F: if word[2E3A]==0 -> 0D76
 *   0D6E: 48B7(5, 0)      (push 0; push 5)
 * 0800:48B7 entry (0800:4900 -> 207F:0BC0) consumes exactly one raw byte
 * before any argument use, so each call = one raw draw.  The 3986 byte is
 * the internal-structure flag (0BA4 sets it when structure 0x1C/0x21 is
 * exactly consumed; 1543:0A35 clears it on room kill cleanup) and 4586 is
 * the crit-notification word.  Neither gate fires in the tracked live4
 * capture.  The C620 read is record 0's byte at [5648]:0xC620 (aliased by
 * b->infantry_records[0][0x0C] and b->c620; the presentation field is used
 * here, exact alias OPEN).  Mapped idx = Path A target-4 (-4 more if >=0xC)
 * or Path B target (-8 if >=0xC), per 0758/091D. */
static int battle_shot_story_idx(int target)
{
    int idx;
    if (target < 0)
        return -1;
    if (battle_is_mech_slot(target))
        return (target >= 0x0C) ? target - 8 : target;
    idx = target - 4;
    if (idx >= 0x0C)
        idx -= 4;
    return idx;
}

static void battle_present_post_shot(BattleState *b, int target, u8 rng[3])
{
    int mapped;
    if (!b || target < 0 || target >= BATTLE_UNITS)
        return;
    mapped = battle_shot_story_idx(target);
    if ((u8)(b->flag_3986 & 0xFFu) != 0) {
        b->flag_4586 = 0;
        if (b->combat_graphics != 0 &&
            !(target == 0x0D && b->room_active != 0))
            (void)battle_draw_raw(rng, BATTLE_DRAW_PRESENT_48B7);
    }
    if (b->flag_4586 != 0 && (int)(s8)b->c620 == mapped &&
        b->combat_graphics != 0)
        (void)battle_draw_raw(rng, BATTLE_DRAW_PRESENT_48B7);
    /* 1AE8:0D76/0D99 (EXE 0x17015/0x17019): unconditional byte clear
     * after the 0D39/0D6E 48B7 calls, before the stage advance. Not
     * gated by 2E3A or by the target: the flag lives for at most one
     * actioned shot. */
    b->flag_3986 = 0;
}

/* 1AE8:1C82..1D58 room/dummy teardown (inside 12C7): runs only when the
 * dummy flag arg7 [bp+12] != 0, E48E != 0 and target slot [bp+8] == 0x0D.
 * Zero RNG.  Calls modeled: 0800:17BB(slot0 Y,X) -> 207F:1314(cursor) ->
 * 207F:1ECE(0,0x2A02,0x4314) save -> 0800:240B -> 207F:18EF ->
 * 0800:0E4B (1D0C, battle_present_0e4b) -> 1F3D:06C3.  UI calls
 * (1CD3:17C6/17EA with DS:0x4209 "Arena" line + DS:0x4235 Kurita UrbanMech
 * line, 0800:19BF(7), 1F3D:0259 key wait) are presentation-only and not
 * modeled.  The 0x7D copy at 1D32 writes story slots 6 and 7
 * ([5648]:0xCA12/0xCA8F; verified by 0800:4DC7 new-game init clearing
 * C724,C7A1,...,CA12,CA8F in 0x7D steps) from [569A]:0x65B (segment
 * identity OPEN).  Raw writes at 1D58: 40A8/40A9=0 (409A slots 14/15),
 * D56C/D56D=0 (D55E slots 14/15), 392E=4 / 397A=4 and 392F=0 / 397B=0
 * (3920/396C slots 14/15), [5640]:0x232/0x234 and 0x22E/0x230 =
 * 0x02A0/0x27E8, 4088/4086=1 (406A slots 15/14 alive), E48E=0, D32F=1,
 * 4022/4020=0x097D (4004 slots 15/14 X), 4052=0x8030 / 4054=0x8070
 * (4036 slots 14/15 Y), then 1E56:0281(4) select window 4.
 * The cursor is left at slot0's coords by 17BB in the original; the outer
 * 0D9F/0DC4 restores A44B/A44D afterwards, so C restores it here. */
static void battle_present_room_dummy(BattleState *b, int target_slot)
{
    u16 saved_x, saved_y;
    int i;
    if (!b || !b->room_active || !b->dummy_flag || target_slot != 0x0D)
        return;
    saved_x = b->cursor_x;
    saved_y = b->cursor_y;
    b->cursor_x = (u16)b->units[0].x; /* 0800:17BB reads 4036/4004 slot 0 */
    b->cursor_y = (u16)b->units[0].y;
    battle_map_rebuild_1314(b);              /* 207F:1314 */
    battle_present_save_window(b);           /* 207F:1ECE mode 0 */
    battle_map_update_base(b);               /* 207F:18EF */
    battle_present_0e4b(b, b->cursor_x, b->cursor_y); /* 1D0C 0800:0E4B */
    b->cursor_x = saved_x;
    b->cursor_y = saved_y;
    for (i = 0; i < BATTLE_STORY_STRIDE; i++) {
        b->room_story_slot7[i] = b->room_story_src[i]; /* [5648]:0xCA8F */
        b->room_story_slot6[i] = b->room_story_src[i]; /* [5648]:0xCA12 */
    }
    b->units[15].display_409a = 0; /* [5642]:0x40A9 */
    b->units[14].display_409a = 0; /* [5642]:0x40A8 */
    b->units[15].d55e = 0;         /* [567A]:0xD56D */
    b->units[14].d55e = 0;         /* [567A]:0xD56C */
    b->facing[14] = 4;             /* [5644]:0x392E */
    b->weapon_map[14] = 4;         /* [563C]:0x397A */
    b->facing[15] = 0;             /* [5644]:0x392F */
    b->weapon_map[15] = 0;         /* [563C]:0x397B */
    b->room_stream[1][0] = 0x02A0; /* [5640]:0x232 */
    b->room_stream[1][1] = 0x27E8; /* [5640]:0x234 */
    b->room_stream[0][0] = 0x02A0; /* [5640]:0x22E */
    b->room_stream[0][1] = 0x27E8; /* [5640]:0x230 */
    b->units[15].alive = 1;        /* [5632]:0x4088 */
    b->units[14].alive = 1;        /* [5632]:0x4086 */
    b->room_active = 0;           /* [5660]:0xE48E */
    b->d32f = 1;                  /* [5648]:0xD32F */
    b->units[15].x = 0x097D;       /* [5638]:0x4022 */
    b->units[14].x = 0x097D;       /* [5638]:0x4020 */
    b->units[14].y = 0x8030;       /* [5636]:0x4052 */
    b->units[15].y = 0x8070;       /* [5636]:0x4054 */
    b->room_window = 4;           /* 1E56:0281(4) */
}

/* --- 0800:0E4B render-cache tables (raw EXE DS file base 0x3A1B0) ---
 * Mask table DS:0x372 = file 0x3A522: words {0009,0003,000C,0006}
 * (index 2*((ry^cursorY)&1)+((d^cursorX)&1)).
 * DS:[0x364+2*rx] and DS:[0x39E+2*rx] are accessed only for rx in
 * 0x0B..0x27 (accepted normalized packed-coord geometry: relX in
 * [-0x75,0xA7] / same-high [0x0B,0x27] -> relX&0x7F in 0x0B..0x27;
 * infantry same-high 0x0D..0x27 and broad min -0x73 -> 0x0D..0x27).
 * The raw 29-word tables are contiguous at file 0x3A52A..0x3A563
 * (t364; base 0x364+2*rx) and 0x3A564..0x3A59D (t39E; base 0x39E+2*rx),
 * i.e. the nominal bases include the 0x0B index bias. Outside that range
 * the original would read adjacent DS tables; C guards explicitly to 0. */
static const u16 battle_present_t364[29] = {
    0x0000, 0x0000, 0x0000, 0x0000, 0x0001, 0x0001, 0x0002, 0x0002,
    0x0003, 0x0003, 0x0004, 0x0004, 0x0005, 0x0005, 0x0006, 0x0006,
    0x0007, 0x0007, 0x0008, 0x0008, 0x0009, 0x0009, 0x000A, 0x000A,
    0x000B, 0x000B, 0x000C, 0x000C, 0x000D
};
static const u16 battle_present_t39e[29] = {
    0x0000, 0x0000, 0x0000, 0x0001, 0x0000, 0x0001, 0x0000, 0x0001,
    0x0000, 0x0001, 0x0000, 0x0001, 0x0000, 0x0001, 0x0000, 0x0001,
    0x0000, 0x0001, 0x0000, 0x0001, 0x0000, 0x0001, 0x0000, 0x0001,
    0x0000, 0x0001, 0x0000, 0x0001, 0x0000
};
static const u16 battle_present_mask372[4] = {
    0x0009, 0x0003, 0x000C, 0x0006
};

static int battle_present_s16(u16 v)
{
    return (v & 0x8000u) ? (int)v - 0x10000 : (int)v;
}

/* 16-bit SAR ax,1 (floor toward -infinity for negative values). */
static int battle_present_sar1(int v)
{
    if (v >= 0)
        return v / 2;
    return -(((-v) + 1) / 2);
}

static u16 battle_present_t364_at(u16 rx)
{
    if (rx < 0x0Bu || rx > 0x27u)
        return 0;
    return battle_present_t364[rx - 0x0Bu];
}

static u16 battle_present_t39e_at(u16 rx)
{
    if (rx < 0x0Bu || rx > 0x27u)
        return 0;
    return battle_present_t39e[rx - 0x0Bu];
}

/* Map segment byte at offset raw_off (original [5394]/[5396] segment).
 * Prefer full raw[] when staged; fall back to the props[] 0x7AD window;
 * out-of-range returns 0xFF (blocked/prop>=F6 convention, no OOB). */
static u8 battle_present_map_byte(const BattleState *b, u32 raw_off)
{
    if (raw_off < BATTLE_MAP_RAW_MAX && raw_off < b->map.raw_len)
        return b->map.raw[raw_off];
    if (raw_off >= 0x7ADu) {
        u32 idx = raw_off - 0x7ADu;
        if (idx < BATTLE_MAP_MAX && idx < b->map.len)
            return b->map.props[idx];
    }
    return 0xFF;
}

void battle_present_0e4b(BattleState *b, u16 cursor_x, u16 cursor_y)
{
    int grp, k;
    if (!b)
        return;
    /* 0800:0E8F: 42F6[0..23] = 0 */
    memset(b->visible, 0, sizeof b->visible);

    /* PHASE 1 (0800:0EA5-118D): infantry slots 4..11 then 16..23.
     * Outer group offset 0 / 0x0C; inner 0..7; slot = inner + outer + 4. */
    for (grp = 0; grp < 2; grp++) {
        int group = grp ? 0x0C : 0;
        for (k = 0; k < 8; k++) {
            int slot = group + k + 4;
            BattleUnit *u = &b->units[slot];
            u16 X = (u16)u->x;
            u16 Y, relx, rely, rx, ry, off, cell, mask;
            int sx, sy, d, rej = 0, idx;
            u8 prop, res = 0;
            if (X == 0xFFFFu)
                continue; /* dead/empty slot: retain all stale caches */
            Y = (u16)u->y;
            relx = (u16)(X - cursor_x + 0x1Au);
            rely = (u16)(Y - cursor_y + 0x0Cu);
            sx = battle_present_s16(relx);
            sy = battle_present_s16(rely);
            /* Top-byte-equality rejection windows (same cursor block):
             * relX 0x0D..0x27, relY 0..0x18. */
            if ((X & 0xFF00u) == (cursor_x & 0xFF00u) &&
                (sx < 0x0D || sx > 0x27))
                rej = 1;
            if ((Y & 0xFF00u) == (cursor_y & 0xFF00u) &&
                (sy < 0 || sy > 0x18))
                rej = 1;
            /* Broad signed screen windows: relX [-0x73,0xA7],
             * relY [-0xF80,0xF98]. */
            if (sx < -0x73 || sx > 0xA7 ||
                sy < -0x0F80 || sy > 0x0F98)
                continue;
            if (rej)
                continue;
            b->visible[slot] = 1;
            rx = (u16)(relx & 0x7Fu);
            ry = (u16)(rely & 0x7Fu);
            d = battle_present_s16((u16)(rx - 0x0Du));
            off = (u16)(((u32)(ry >> 1)) * 0x18u);
            off = (u16)(off + (u16)battle_present_sar1(d));
            if ((d & 1) && (cursor_x & 1u))
                off = (u16)(off + 1u);
            if ((ry & 1u) && (cursor_y & 1u))
                off = (u16)(off + 0x18u);
            idx = 2 * (int)((ry ^ cursor_y) & 1u) +
                  (int)(((u16)d ^ cursor_x) & 1u);
            mask = battle_present_mask372[idx & 3];
            cell = (u16)(b->map.base + off);
            prop = battle_present_map_byte(b, (u32)cell + 0x7ADu);
            u->heat_range = prop;
            if (b->d346 == 0 && prop < 0xF6u &&
                ((u16)prop & mask) != 0) {
                u8 cls = (u8)(prop & 0xF0u);
                if (cls < 0x30u)
                    res = (cls == 0x20u) ? 4 : 2;
            }
            u->heat_vis = res;
        }
    }

    /* PHASE 2 (0800:119F-1408): mech slots 0..3 then 12..15. */
    for (grp = 0; grp < 2; grp++) {
        int group = grp ? 0x0C : 0;
        for (k = 0; k < 4; k++) {
            int slot = group + k;
            BattleUnit *u = &b->units[slot];
            u16 X = (u16)u->x;
            u16 Y, relx, rely, rx, ry, off, cell, mask;
            int sx, sy, rej = 0;
            u8 prop, res = 0;
            if (X == 0xFFFFu)
                continue; /* dead/empty: retain 4554/45CE/3750/32AE */
            Y = (u16)u->y;
            relx = (u16)(X - cursor_x + 0x1Au);
            rely = (u16)(Y - cursor_y + 0x0Cu);
            sx = battle_present_s16(relx);
            sy = battle_present_s16(rely);
            /* Top-byte-equality windows: relX 0x0B..0x27, relY 0..0x1A. */
            if ((X & 0xFF00u) == (cursor_x & 0xFF00u) &&
                (sx < 0x0B || sx > 0x27))
                rej = 1;
            if ((Y & 0xFF00u) == (cursor_y & 0xFF00u) &&
                (sy < 0 || sy > 0x1A))
                rej = 1;
            /* 0800:1258 clears 4554/45CE before the range checks (alive
             * slots only; dead slots skipped above retain stale values). */
            b->mech_y_parity[slot] = 0;
            b->mech_row_above[slot] = 0;
            /* Broad signed windows: relX [-0x75,0xA7],
             * relY [-0xF80,0xF9A]. */
            if (sx < -0x75 || sx > 0xA7 ||
                sy < -0x0F80 || sy > 0x0F9A)
                continue;
            if (rej)
                continue;
            b->visible[slot] = 1;
            rx = (u16)(relx & 0x7Fu);
            ry = (u16)(rely & 0x7Fu);
            off = (u16)(((u32)(ry >> 1)) * 0x18u);
            if ((ry & 1u) && (cursor_y & 1u))
                off = (u16)(off + 0x18u);
            mask = 1;
            if (((ry ^ cursor_y) & 1u) != 0) {
                mask = 4;
                b->mech_y_parity[slot] = 1;
            }
            off = (u16)(off + battle_present_t364_at(rx));
            if (cursor_x & 1u)
                off = (u16)(off + battle_present_t39e_at(rx));
            cell = (u16)(b->map.base + off);
            b->mech_row_above[slot] =
                battle_present_map_byte(b, (u32)cell + 0x795u);
            prop = battle_present_map_byte(b, (u32)cell + 0x7ADu);
            u->heat_range = prop;
            if (b->d346 == 0 && prop < 0xF6u &&
                ((u16)prop & mask) != 0) {
                u8 cls = (u8)(prop & 0xF0u);
                if (cls < 0x30u) {
                    res = 8;
                    if ((cls == 0x20u || cls == 0x00u) &&
                        (prop & 0x0Fu) == 0x0Fu)
                        res = 0x10;
                }
            }
            u->heat_vis = res;
        }
    }
}

int battle_los_1bfe(BattleState *b, int target_slot, u16 tx, u16 ty)
{
    static const s16 dx_tab[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
    static const s16 dy_tab[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };
    static const s16 xcarry[8] = { 0, 128, 128, 128, 0, -128, -128, -128 };
    static const s16 ycarry[8] = { -3968, -3968, 0, 3968, 3968, 3968, 0, -3968 };
    static const s16 rowstep[8] = { -24, -24, 0, 24, 24, 24, 0, -24 };
    int cx, cy, dir, can = 1;
    int idx, xpar, ypar;
    if (!b)
        return 0;
    /* 1BFE:1314/1DF8 run before the E48E dummy-target check; 1314
     * rebuilds the 24x24 tile-property window (3x3 8x8 blocks from
     * block grids/templates when raw map segment loaded), then 1DF8
     * recomputes [09ED] base from cursor. */
    battle_map_rebuild_1314(b);
    battle_map_update_base(b);
    if (b->room_active && target_slot == 0x0D)
        return 1; /* E48E dummy early-out */
    cx = (int)b->cursor_x;
    cy = (int)b->cursor_y;
    idx = (int)b->map.base + 0x96;
    xpar = 1;
    ypar = cy & 1;
    if (cx & 1) {
        idx++;
        xpar = 0;
    }
    dir = battle_dir8((u16)cx, (u16)cy, tx, ty);
    /* start cell check: passable iff gate > prop; blocked iff prop >= gate */
    if ((int)battle_map_prop(b, idx) >= (int)b->map.gate)
        return 0;
    for (;;) {
        int nd, diff, dx, dy;
        if ((u16)cx == tx && (u16)cy == ty)
            return can;
        nd = battle_dir8((u16)cx, (u16)cy, tx, ty);
        if (nd < 0)
            return can;
        diff = (nd - dir) & 7;
        if (diff) {
            if (diff < 5)
                dir = (dir + 1) & 7;
            else
                dir = (dir - 1) & 7;
        }
        dx = dx_tab[dir];
        dy = dy_tab[dir];
        cx = (int)(u16)(cx + dx);
        if (((u8)cx & 0x80))
            cx = (int)(u16)(cx + xcarry[dir]);
        cy = (int)(u16)(cy + dy);
        if (((u8)cy & 0x80))
            cy = (int)(u16)(cy + ycarry[dir]);
        if (dx != 0) {
            xpar = (xpar + dx) & 1;
            if (!xpar)
                idx += dx;
        }
        if (dy != 0) {
            ypar = (ypar + dy) & 1;
            if (!ypar)
                idx += rowstep[dir];
        }
        if ((int)battle_map_prop(b, idx) >= (int)b->map.gate) {
            cx = (int)tx;
            cy = (int)ty;
            can = 0;
        }
    }
}

static int battle_ai_select_target_ex(BattleState *b, int slot, int *out_dist)
{
    int enemy, local, start, count, phases = 0;
    int best = -1, bestdist = 0x7FFF, found = 0;
    u16 cx, cy;
    if (!b || slot < 0 || slot >= BATTLE_UNITS || !b->units[slot].alive)
        return -1;
    cx = (u16)b->units[slot].x;
    cy = (u16)b->units[slot].y;
    enemy = (slot >= 12);
    local = enemy ? slot - 12 : slot;
    if (local < 4) {
        count = 4;
        start = enemy ? 0 : 0xC;
    } else {
        count = 8;
        start = enemy ? 4 : 0x10;
    }
    /* 03AB target scan: initial class group, then one wrap to the other
     * group when the sentinel (bp-2==FFFF) survives. Original wrap loops
     * unbounded; C bounds to 2 phases and skips out-of-range candidates. */
    while (phases < 2) {
        int i;
        for (i = 0; i < count; i++) {
            int cand = start + i;
            int d;
            if (cand < 0 || cand >= BATTLE_UNITS)
                continue;
            if (!b->units[cand].alive)
                continue;
            if (b->room_active && cand == 0x0D)
                continue;
            if (enemy && b->d333 != 0 &&
                (int)(s8)b->d331 + 4 == cand)
                continue;
            d = battle_distance_octile((u16)b->units[cand].x,
                                       (u16)b->units[cand].y, cx, cy);
            if (d < bestdist) {
                bestdist = d;
                best = cand;
                found = 1;
            }
        }
        start += count;
        if (found)
            break;
        if (start == 0x0C || start == 0x18)
            start -= 0x0C;
        count = 8;
        phases++;
    }
    if (out_dist)
        *out_dist = found ? bestdist : 0x7FFF; /* 03AB bp-0A init 0x7FFF */
    return best;
}

int battle_ai_select_target(const BattleState *b, int slot)
{
    return battle_ai_select_target_ex((BattleState *)b, slot, NULL);
}

u8 battle_ai_pick_weapon(const BattleState *b, int slot, int stage)
{
    const BattleUnit *u;
    int i, count = 0;
    if (!b || slot < 0 || slot >= BATTLE_UNITS || stage < 0 ||
        stage >= BATTLE_TARGET_STAGES)
        return 0xFF;
    u = &b->units[slot];
    for (i = 0; i < 35; i++) {
        u8 raw = u->crit_slots[i];
        u8 low = (u8)(raw & 0x7F);
        if (low < 0x10 || low > 0x20)
            continue;
        if (count == stage) {
            if (u->ammo_stage[stage] == 0)
                return 0xFF;
            return (u8)(raw - 1); /* DI-1; bit7 preserved (10A2) */
        }
        count++;
    }
    return 0xFF;
}

static void battle_order_entry0(BattleState *b, int slot, u8 mode,
                                 int x, int y)
{
    u8 *e = b->order_queue[slot][0];
    e[0] = mode;
    e[1] = (u8)((((y >> 12) & 0x0F) << 4) | ((x >> 8) & 0x0F));
    e[2] = (u8)(x & 0x7F);
    e[3] = (u8)(y & 0x7F);
    b->units[slot].move_mode = mode;
}

static void battle_ai_plan_unit_ex(BattleState *b, int slot,
                                   const CombatWeapon *weapons)
{
    BattleUnit *u;
    int target, no_target, is_mech, mode = 0, st;
    int bestdist = 0, score = 0, los = 0, write_order = 0;
    u16 tx, ty, destx = 0, desty = 0;
    u16 old_cx, old_cy;
    if (!b || !weapons || slot < 0 || slot >= BATTLE_UNITS)
        return;
    u = &b->units[slot];
    memset(b->order_queue[slot], 0xFF, sizeof b->order_queue[slot]);
    memset(b->target_table[slot], 0xFF, sizeof b->target_table[slot]);
    u->move_mode = 0xFF;
    if (slot < 0x0C)
        b->order_clear_flag[slot] = 1; /* 03AB:04A6 sets 3994[slot]=1 */
    old_cx = b->cursor_x;
    old_cy = b->cursor_y;
    b->cursor_x = (u16)u->x;
    b->cursor_y = (u16)u->y;
    if (!u->alive) {
        battle_build_path(b, slot);
        b->cursor_x = old_cx;
        b->cursor_y = old_cy;
        return;
    }
    target = battle_ai_select_target_ex(b, slot, &bestdist);
    no_target = (target < 0);
    if (no_target) {
        /* 03AB no-target edge: bp-12 is initialized to 0x17 and the wrap
         * test is a word compare bp-2 == 0x00FF (normally false for the
         * 0xFFFF sentinel), so the target slot stays 0x17.  LoS/plan read
         * slot 0x17's 4004/4036 coords even with no live candidate, while
         * the destination sentinel bp-2/bp-4 remains 0xFFFF (until 07EB
         * steps from the cursor).  Slot 0x17 is in-model (23 < 24). */
        target = 0x17;
    }
    is_mech = (slot < 4) || (slot >= 12 && slot < 16);
    mode = is_mech ? ((u->heat == 0) ? 1 : 0) : 0;
    tx = (u16)b->units[target].x;
    ty = (u16)b->units[target].y;
    /* Range score is computed before the always-executed 1BFE call
     * (03AB:05BD-0688). */
    if (is_mech) {
        int best = 0xFF;
        int i;
        for (i = 0; i < 35; i++) {
            u8 raw = u->crit_slots[i];
            int v;
            if (raw == 0 || (raw & 0x80) || raw < 0x10 || raw > 0x20)
                continue;
            v = (int)weapons[raw].b3 & 0xE0;
            if (v < best)
                best = v;
        }
        score = (best == 0xFF) ? 0 : (best >> 3);
    } else {
        int w = (int)u->equipped_weapon;
        score = (w >= 0 && w < 33) ?
                (((int)weapons[w].b3 >> 5) & 7) : 0;
    }
    /* 1BFE is called for every target at 03AB:06A5, before the ±6 branch;
     * it also runs 1314/1DF8 updating map.base from the actor-centered
     * cursor. */
    los = battle_los_1bfe(b, target, tx, ty);
    if (!is_mech && battle_is_mech_slot(target)) {
        /* 06DF +/-6 far-side destination branch; resets score/LoS. */
        destx = tx;
        desty = ty;
        if (b->cursor_x > destx) {
            destx = (u16)(b->cursor_x + 6);
            if (((u8)destx) & 0x80)
                destx = (u16)(destx + 0x80);
        } else if (b->cursor_x < destx) {
            destx = (u16)(b->cursor_x - 6);
            if (((u8)destx) & 0x80)
                destx &= 0x0F7F;
        }
        if (b->cursor_y > desty) {
            desty = (u16)(b->cursor_y + 6);
            if (((u8)desty) & 0x80)
                desty = (u16)(desty + 0x0F80);
        } else if (b->cursor_y < desty) {
            desty = (u16)(b->cursor_y - 6);
            if (((u8)desty) & 0x80)
                desty &= 0x0F07F;
        }
        b->flag_3992 = (slot < 0x0C) ? 1 : 0;
        if (slot >= 0x10)
            b->flag_374c = 1;
        score = 0;
        los = 0;
        write_order = 1;
    } else {
        /* Normal target destination base = target coords; no-target edge
         * keeps the bp-2/bp-4 0xFFFF sentinel (only slot 0x17's coords were
         * read by 1BFE above, not used as the destination). */
        u16 base_x = no_target ? (u16)0xFFFF : tx;
        u16 base_y = no_target ? (u16)0xFFFF : ty;
        if (score == 0 || los == 0) {
            destx = base_x;
            desty = base_y;
            write_order = 1;
        } else if (bestdist > score) {
            int sx = 0, sy = 0, old = bestdist;
            u16 px = b->cursor_x, py = b->cursor_y;
            if (px > base_x)
                sx = -1;
            else if (px < base_x)
                sx = 1;
            if (py > base_y)
                sy = -1;
            else if (py < base_y)
                sy = 1;
            while (old > score) {
                battle_coord_step(&px, &py, sx, sy);
                old--;
            }
            destx = px;
            desty = py;
            write_order = 1;
        } else {
            write_order = 0;
        }
    }
    if (write_order)
        battle_order_entry0(b, slot, (u8)mode, destx, desty);
    /* 097C melee check: party mech target<0x10 or enemy mech target<4,
     * LoS clear, |unpack X diff| <=3, |unpack Y diff| <2 -> order byte0 FF,
     * facing actor->target, weapon_map[slot]=FF. */
    {
        int melee_candidate = 0;
        if (slot < 4) {
            if (target < 0x10)
                melee_candidate = 1;
        } else if (slot >= 0x0C && slot < 0x10) {
            if (target < 4)
                melee_candidate = 1;
        }
        if (melee_candidate && los != 0) {
            int ax = battle_unpack_x((u16)u->x);
            int ay = battle_unpack_y((u16)u->y);
            int txx = battle_unpack_x(tx);
            int tyy = battle_unpack_y(ty);
            if (abs(txx - ax) <= 3 && abs(tyy - ay) < 2) {
                b->weapon_map[slot] = 0xFF;
                b->order_queue[slot][0][0] = 0xFF;
                u->move_mode = 0xFF;
                b->facing[slot] = (u8)battle_dir8((u16)u->x, (u16)u->y,
                                                   tx, ty);
            }
        }
    }
    if (is_mech) {
        if ((s8)u->heat >= 0x1E) {
            b->order_queue[slot][0][0] = 0xFF;
            u->move_mode = 0xFF;
            for (st = 0; st < BATTLE_TARGET_STAGES; st++)
                b->target_table[slot][st] |= 0x80;
        } else {
            for (st = 0; st < 10; st++) {
                if (battle_ai_pick_weapon(b, slot, st) != 0xFF)
                    b->target_table[slot][st] = (u8)target;
            }
            b->target_table[slot][11] = (u8)target;
        }
    } else {
        b->target_table[slot][0] = (u8)target;
        if (b->d333 != 0 && (int)(s8)b->d331 + 4 == slot)
            b->target_table[slot][0] = 0xFF;
    }
    battle_build_path(b, slot);
    b->cursor_x = old_cx;
    b->cursor_y = old_cy;
}

void battle_ai_plan_unit(BattleState *b, int slot)
{
    battle_ai_plan_unit_ex(b, slot, combat_weapons);
}

static void battle_ai_plan_all_ex(BattleState *b, const CombatWeapon *weapons)
{
    int i;
    if (!b)
        return;
    /* 183B:082F clears [GAME:374C] before enemy planning (1631:06FA sets it
     * for enemy infantry in the ±6 vs-mech branch); party slots <0x10
     * never set it, so clearing before the sweep is equivalent. */
    b->flag_374c = 0;
    for (i = 0; i < BATTLE_UNITS; i++)
        battle_ai_plan_unit_ex(b, i, weapons);
}

void battle_ai_plan_all(BattleState *b)
{
    battle_ai_plan_all_ex(b, combat_weapons);
}

int battle_nearest_enemy(const BattleState *b, int slot)
{
    int i, best = -1, bestd = 0;
    if (slot < 0 || slot >= BATTLE_UNITS || !b->units[slot].alive)
        return -1;
    for (i = 0; i < BATTLE_UNITS; i++) {
        const BattleUnit *u = &b->units[i];
        int d;
        if (!u->alive || u->side == b->units[slot].side)
            continue;
        d = abs(u->x - b->units[slot].x) + abs(u->y - b->units[slot].y);
        if (best < 0 || d < bestd) {
            best = i;
            bestd = d;
        }
    }
    return best;
}

void battle_move_toward(BattleState *b, int slot, int tx, int ty)
{
    BattleUnit *u = &b->units[slot];
    if (tx > u->x)
        u->x++;
    else if (tx < u->x)
        u->x--;
    if (ty > u->y)
        u->y++;
    else if (ty < u->y)
        u->y--;
}

/* A6 kill cleanup — 0EC0:0A35 (verified 2026-12-17). */
static void battle_unlink_owned_unit(BattleState *b, u8 unit_slot,
                                     u16 src_x, u16 src_y, int secondary)
{
    u16 x;
    if (unit_slot == 0xFF)
        return;
    if (unit_slot < BATTLE_INFANTRY_RECORDS)
        b->infantry_records[unit_slot][0x0C] = 8; /* C620 unlink */
    if (unit_slot >= BATTLE_OWNED_UNITS)
        return;
    b->owned_status[unit_slot] = 1;
    x = secondary ? (u16)(src_x + 1) : src_x;
    if (secondary && (x & 0x0080)) /* test low byte bit7, then add 0x80 */
        x = (u16)(x + 0x0080);
    b->owned_x[unit_slot] = x;
    b->owned_y[unit_slot] = src_y;
}

void battle_kill_cleanup(BattleState *b, int slot)
{
    BattleUnit *u;
    int idx, i, st;
    if (!b || slot < 0 || slot >= BATTLE_UNITS)
        return;
    u = &b->units[slot];
    u->alive = 0;
    u->marker_393c = 1;
    /* 0x3800 table: 24 rows (units) x 12 stages, stride 12; any cell equal
     * to the dead slot becomes 0xFF (24x12 scan, original order outer row
     * then inner col). */
    for (i = 0; i < BATTLE_UNITS; i++) {
        for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
            if (b->target_table[i][st] == (u8)slot)
                b->target_table[i][st] = 0xFF;
        }
    }
    /* Story-slot mapping: idx = slot - 8 when slot >= 0x0C, else slot. */
    idx = (slot >= 0x0C) ? slot - 8 : slot;
    if (idx >= 0 && idx < (int)(sizeof b->wreck_type))
        b->wreck_type[idx] = u->story_byte0; /* 0x323E save */
    u->story_byte0 = 0xFF;
    u->occupied = 0;
    /* 0x4586 (crit notification) / 0x3986 (internal structure flag). */
    b->flag_4586 = 0;
    b->flag_3986 = 0;
    /* Party-mech cleanup (mapped story idx 0..3): owned primary/secondary
     * unit slots at story +0x79/+0x7A. */
    if (idx < 4) {
        battle_unlink_owned_unit(b, u->story_79, (u16)u->x, (u16)u->y, 0);
        battle_unlink_owned_unit(b, u->story_7a, (u16)u->x, (u16)u->y, 1);
    }
    /* 0x37FE death animation type = 0x000F. */
    b->death_anim_type = 0x000F;
    /* Dead units lose combat coordinates (live full-loop capture: killed
     * enemy mech slots show 4004/4036 cleared to 0xFFFF at EXECRET). */
    u->x = (int)(u16)0xFFFF;
    u->y = (int)(u16)0xFFFF;
}

void battle_mark_kill_if_stripped(BattleState *b, int slot, int kill_flag)
{
    int i;
    BattleUnit *u;
    if (!b || slot < 0 || slot >= BATTLE_UNITS)
        return;
    u = &b->units[slot];
    if (!u->alive)
        return;
    if (!kill_flag) {
        /* Structure-strip rule: armor alone never kills; only a zeroed
         * CurrentStructure[8] (or the Head/CT kill flag) marks death. */
        for (i = 0; i < BATTLE_STRUCT; i++) {
            if (u->structure[i] != 0)
                return;
        }
    }
    battle_kill_cleanup(b, slot);
    b->kills++;
    b->last_killer = (u8)b->current_unit;
    b->last_victim = (u8)slot;
}

/* Target-slot path dispatch (mech-class targets -> Path B).
 * Original: 1465:0743-0758 (thresholds 4/0x0C/0x10). */
int battle_is_mech_slot(int slot)
{
    if (slot < 4)
        return 1;
    if (slot >= 12 && slot < 16)
        return 1;
    return 0;
}

/* Arithmetic right shift of a signed 8-bit value (cbw + sar). */
static s16 battle_asr_s8(s8 v, int n)
{
    if (v >= 0)
        return (s16)(v >> n);
    return (s16)(-((((int)(-v)) + ((1 << n) - 1)) >> n));
}

/* Tail-gate predicate (miss path only, 1465:0A64/0839):
 * target [0x32AE] (heat_vis) != 0, weapon {0x0B,0x10,0x11,0x12}, target
 * [0x3750] (heat_range) in unsigned 0x10..0x3F. */
static int battle_tail_armed(const BattleUnit *d, u8 widx)
{
    int in_set;
    if ((s8)d->heat_vis == 0)
        return 0;
    if (d->heat_range < 0x10 || d->heat_range > 0x3F)
        return 0;
    in_set = (widx == 0x0B || widx == 0x10 || widx == 0x11 ||
              widx == 0x12);
    return in_set;
}

/* 183B:27C9 object-layer append (EXE call at 1AE8:1EA7; writer body
 * verified by Reko UNBTECH_183B.c:2636-2663 and docs/world-map.md):
 *   D457[next]=id; D497[next]=high byte of (wordA|wordB);
 *   D4D7[next]=wordA&0x7F; bl=next; next++; D517[bl]=wordB&0x7F;
 *   if (next > 0x3F) next = 0.
 * The marker id identity is OPEN (0x7C is an animated overlay entry). */
static void battle_marker_append(BattleState *b, u8 id, u16 word_a, u16 word_b)
{
    story_marker_append(b->marker_d457, b->marker_d497, b->marker_d4d7,
                        b->marker_d517, &b->marker_d557, id, word_a,
                        word_b);
}

/* 183B:27C9 object-layer marker append (public wrapper over the verified
 * ring writer used by the combat epilogue). */
void battle_marker_27c9(BattleState *b, u8 id, u16 word_a, u16 word_b)
{
    if (b)
        battle_marker_append(b, id, word_a, word_b);
}

/* Consume one tail 2D6 and run the 1E46 marker epilogue (EXE 0x180C6):
 * roll [bp-2] = 19DD 2D6; roll in [5,9] -> return; else x = unit[target].x +
 * dx, y = unit[target].y + dy (Path A pushes dx=0xFFFF,dy=0 at 0x839;
 * Path B pushes dx=0,dy=0xFFFF at 0xA99), then if (x&0x80) x &= 0xF7F and
 * if (y&0x80) y &= 0xF07F, and 183B:27C9(0x7C, x, y). No further RNG. */
static void battle_fire_tail(BattleState *b, BattleShot *s, int target,
                             int path_b, u8 rng[3])
{
    u8 roll;
    s->d_tail[0] = battle_draw_die(rng, BATTLE_DRAW_TAIL);
    s->d_tail[1] = battle_draw_die(rng, BATTLE_DRAW_TAIL);
    s->tail_fired = 1;
    roll = (u8)(s->d_tail[0] + s->d_tail[1]);
    if (roll >= 5 && roll <= 9)
        return;
    if (!b || target < 0 || target >= BATTLE_UNITS)
        return; /* HARNESS guard; original slot is always valid */
    {
        u16 x = (u16)((u16)b->units[target].x + (path_b ? 0 : 0xFFFF));
        u16 y = (u16)((u16)b->units[target].y + (path_b ? 0xFFFF : 0));
        if (x & 0x80)
            x &= 0xF7F;
        if (y & 0x80)
            y &= 0xF07F;
        battle_marker_append(b, 0x7C, x, y);
    }
}

/* Crit/structure handler (0FAE:11AB, file 0x128BB). Called on every
 * structure-band pass after the structure byte is reduced: (unit, loc)
 * with loc 0x1C..0x23. Rolls 2D6; budget = ((roll-8)>>1)+1 for roll>=8
 * else 1. If the location byte is now 0 (overkill) budget is forced 0,
 * every nonzero byte of the location's crit band is OR'd 0x80, and the
 * CT/head actuator nibbles are cleared. Otherwise the location jump table
 * runs the equipment/actuator effects (19F3 rolls, 163E 0x80 marking,
 * 0x1C/0x21/0x1E/0x23 nibble clears, 0x1F/0x20 destruction counters).
 * Tables live at DS:0x318A/0x3192 (band start/len), 0x316A/0x3172 (low
 * nibble mask/clear), 0x317A/0x3182 (high nibble mask/clear); read from
 * EXE file 0x3D31A..0x3D33A. Crit slots = record +0x33..+0x55 (35 B),
 * actuators +0x24..0x27, aux +0x75..+0x78. */
static const u8 battle_crit_band_start[8] = {
    0x33, 0x3A, 0x4F, 0x55, 0x53, 0x41, 0x48, 0x51
};
static const u8 battle_crit_band_len[8] = {
    7, 7, 2, 1, 2, 7, 7, 2
};
static const u8 battle_crit_lo_mask[7] = { 0, 0, 0, 0x08, 0x04, 0x02, 0x01 };
static const u8 battle_crit_lo_clear[7] = { 0, 0, 0, 0xF7, 0xFB, 0xFD, 0xFE };
static const u8 battle_crit_hi_mask[7] = { 0, 0, 0, 0x80, 0x40, 0x20, 0x10 };
static const u8 battle_crit_hi_clear[7] = { 0, 0, 0, 0x7F, 0xBF, 0xDF, 0xEF };

static int battle_crit_unprotected(const BattleUnit *d, u8 start, u8 len)
{
    int i, n = 0;
    for (i = 0; i < (int)len; i++) {
        u8 b = d->crit_slots[(start - 0x33) + i];
        if (b != 0 && !(b & 0x80))
            n++;
    }
    return n;
}

/* 163E: count unprotected bytes; if any, start at RNG&3, scan cyclically
 * and set bit 7 on the first nonzero unmarked byte (one RNG draw). */
static int battle_crit_mark_one(BattleUnit *d, u8 start, u8 len, u8 rng[3])
{
    int i;
    if (battle_crit_unprotected(d, start, len) == 0)
        return 0;
    i = (int)(battle_draw_raw(rng, BATTLE_DRAW_CRIT_MARK) & 3);
    for (;;) {
        u8 *p;
        if (i >= (int)len)
            i = 0;
        p = &d->crit_slots[(start - 0x33) + i];
        if (*p != 0 && !(*p & 0x80)) {
            *p |= 0x80;
            return 1;
        }
        i++;
    }
}

static int battle_crit_handler(BattleState *b, BattleUnit *d, u8 loc,
                               BattleShot *s, u8 rng[3], int site)
{
    int budget = 1;
    int overkill;
    int kill_flag = 0;
    u8 d1, d2, roll;
    if (loc < 0x1C || loc > 0x23)
        return 0;
    overkill = (d->structure[loc - 0x1C] == 0);
    d1 = battle_draw_die(rng, BATTLE_DRAW_CRIT_ROLL);
    d2 = battle_draw_die(rng, BATTLE_DRAW_CRIT_ROLL);
    roll = (u8)(d1 + d2);
    if (s->crit_calls < BATTLE_CRIT_LOG) {
        s->crit_dice[s->crit_calls][0] = d1;
        s->crit_dice[s->crit_calls][1] = d2;
    }
    s->crit_calls++;
    if (site == 1)
        s->crit_site1++;
    else
        s->crit_site2++;
    if (roll >= 8)
        budget = ((roll - 8) >> 1) + 1;
    /* 0FAE:11AB message path: DS:[2E38] != 0 and budget != 0 selects
     * window 4, prints DS:0x315E "\rCritical!" via 0FAE:1DAB, and sets
     * [55B4]:0x4586 = 1. At this point budget is always >= 1 (starts 1
     * and only grows on roll >= 8), before the overkill branch clears it.
     * C stores the flag; loop_battle_view_draw renders DS:0x315E while
     * flag_4586 is set (post-shot 1AE8:0D09/0D41 consumes the flag gate). */
    if (b && b->combat_messages != 0u && budget != 0)
        b->flag_4586 = 1;
    if (overkill) {
        int i;
        u8 start = battle_crit_band_start[loc - 0x1C];
        u8 len = battle_crit_band_len[loc - 0x1C];
        budget = 0;
        for (i = 0; i < (int)len; i++) {
            u8 *p = &d->crit_slots[(start - 0x33) + i];
            if (*p != 0)
                *p |= 0x80;
        }
        switch (loc) {
        case 0x1C: d->actuators[0] &= 0x0F; break;
        case 0x1E: d->actuators[0] &= 0xF0; break;
        case 0x21: d->actuators[1] &= 0x0F; break;
        case 0x23: d->actuators[1] &= 0xF0; break;
        default: break;
        }
    }
    while (budget != 0) {
        int idx = loc - 0x1C;
        switch (idx) {
        case 0: case 5: { /* 0x1C / 0x21: high nibble actuator, band 7 */
            u8 band = (idx == 5) ? 0x41 : 0x33;
            int ai = (idx == 5) ? 1 : 0;
            u8 r;
            if ((d->actuators[ai] & 0xF0) == 0 &&
                battle_crit_unprotected(d, band, 7) == 0) {
                budget = 0;
                break;
            }
            r = battle_draw_die(rng, BATTLE_DRAW_CRIT_DIE);
            if (r < 3 || (d->actuators[ai] & 0xF0) == 0)
                budget -= battle_crit_mark_one(d, band, 7, rng);
            else if ((d->actuators[ai] & battle_crit_hi_mask[r]) == 0)
                ; /* retry without budget change */
            else {
                d->actuators[ai] &= battle_crit_hi_clear[r];
                budget--;
            }
            break;
        }
        case 1: case 6: { /* 0x1D / 0x22: band 7 mark only */
            u8 band = (idx == 6) ? 0x48 : 0x3A;
            if (battle_crit_unprotected(d, band, 7) == 0)
                budget = 0;
            else
                budget -= battle_crit_mark_one(d, band, 7, rng);
            break;
        }
        case 2: case 7: { /* 0x1E / 0x23: low nibble actuator, band 2 */
            u8 band = (idx == 7) ? 0x51 : 0x4F;
            int ai = (idx == 7) ? 1 : 0;
            u8 r;
            if ((d->actuators[ai] & 0x0F) == 0 &&
                battle_crit_unprotected(d, band, 2) == 0) {
                budget = 0;
                break;
            }
            r = battle_draw_die(rng, BATTLE_DRAW_CRIT_DIE);
            if (r < 3 || (d->actuators[ai] & 0x0F) == 0)
                budget -= battle_crit_mark_one(d, band, 2, rng);
            else if ((d->actuators[ai] & battle_crit_lo_mask[r]) == 0)
                ; /* retry without budget change */
            else {
                d->actuators[ai] &= battle_crit_lo_clear[r];
                budget--;
            }
            break;
        }
        case 3: { /* 0x1F: aux 0x78/0x77, +0x55 mark, head destruction */
            u8 r = battle_draw_die(rng, BATTLE_DRAW_CRIT_DIE);
            if (r == 1 || r == 6) {
                if (d->crit_aux[3] == 0)
                    break; /* retry */
                d->crit_aux[3] = 0xFF;
                budget--;
            } else if (r == 2 || r == 5) {
                if (d->crit_aux[2] >= 2)
                    break;
                d->crit_aux[2]++;
                budget--;
            } else if (r == 3) {
                budget = 0;
                d->structure[0x1F - 0x1C] = 0;
                kill_flag = 1;
            } else if (r == 4) {
                budget -= battle_crit_mark_one(d, 0x55, 1, rng);
            }
            break;
        }
        case 4: { /* 0x20: aux 0x76/0x75 counters, +0x53 mark, CT destroy */
            u8 r1 = battle_draw_die(rng, BATTLE_DRAW_CRIT_DIE);
            if (r1 > 3) {
                budget -= battle_crit_mark_one(d, 0x53, 2, rng);
            } else {
                u8 r2 = battle_draw_die(rng, BATTLE_DRAW_CRIT_DIE);
                if (r2 <= 3) {
                    budget--;
                    d->crit_aux[1]++;
                    if (d->crit_aux[1] >= 2) {
                        budget = 0;
                        d->structure[0x20 - 0x1C] = 0;
                        kill_flag = 1;
                    }
                } else {
                    budget--;
                    d->crit_aux[0]++;
                    if (d->crit_aux[0] >= 3) {
                        budget = 0;
                        d->structure[0x20 - 0x1C] = 0;
                        kill_flag = 1;
                    }
                }
            }
            break;
        }
        default:
            budget = 0;
            break;
        }
    }
    return kill_flag;
}

/* Decoded Path B damage-transfer loop (memory-map §33.1 step 9 + 0x1122
 * map). Returns 1 when a Route-B pass hits Head/CT structure (0x1F/0x20)
 * and raises the kill flag. Pool is consumed in place by value; armor and
 * structure are written on BattleUnit.
 * 1AE8:0BA4/0C71 (EXE 0x16E24/0x16EF1, store of the byte [5676]:0x3986
 * at 0x16E28/0x16EF5) is the internal-structure flag setter: after the
 * location byte [bp-0x52] = C724[loc] is compared with the pool
 * [bp-0x7C], it sets 3986=1 iff loc is 0x1C or 0x21 AND either the pool
 * exactly equals the location value (0x0B8E jng -> 0x0B96 jnz) or the
 * pool exceeds it with a nonzero old value (0x0C44 path, 0x0C5F jz /
 * 0x0C65/0x0C6B loc checks). The byte is cleared unconditionally after
 * the post-shot 48B7 block (1AE8:0D76/0D99) and by kill cleanup
 * (1543:0A35). */
static int battle_apply_damage_loop(BattleState *b, BattleUnit *d, u8 code,
                                    u16 pool, BattleShot *s, u8 rng[3])
{
    int kill_flag = 0;
    int iter;
    /* Bound: the transfer graph is acyclic; 64 is a defensive guard. */
    for (iter = 0; pool > 0 && iter < 64; iter++) {
        if (code >= 0x11 && code <= 0x1B) {
            int idx = code - 0x11;
            u16 cur = d->armor[idx];
            if (pool <= cur) {
                d->armor[idx] = (u8)(cur - pool);
                pool = 0;
                break;
            }
            pool -= cur;
            d->armor[idx] = 0;
            code = combat_damage_transfer_code(code);
            if (!code)
                break;
            continue;
        }
        if (code >= 0x1C && code <= 0x23) {
            int idx = code - 0x1C;
            u16 cur = d->structure[idx];
            if (pool <= cur) {
                /* 0x0B96: pool == old (loop pool>0 implies old>0) ->
                 * 0x0BA4 sets 3986 for loc 0x1C/0x21. */
                if (pool == cur && (code == 0x1C || code == 0x21))
                    b->flag_3986 = 1;
                d->structure[idx] = (u8)(cur - pool);
                pool = 0;
                kill_flag |= battle_crit_handler(b, d, code, s, rng, 1);
                break;
            }
            /* 0x0C44: pool -= old; location zeroed; 0x0C71 sets 3986
             * for loc 0x1C/0x21 only when the old value was nonzero. */
            if (cur != 0 && (code == 0x1C || code == 0x21))
                b->flag_3986 = 1;
            pool -= cur;
            d->structure[idx] = 0;
            kill_flag |= battle_crit_handler(b, d, code, s, rng, 2);
            if (code == 0x1F || code == 0x20) {
                kill_flag = 1;
                break;
            }
            code = combat_damage_transfer_code(code);
            if (!code)
                break;
            continue;
        }
        break;
    }
    return kill_flag;
}

/* Path A damage pool (static decode, memory-map §33.1 phase 3): records
 * with flag bit 7 set use low-nibble damage plus (high-nibble count) dice;
 * every other weapon uses the fixed 0x7F pool (live E-site frame). */
static u16 battle_path_a_pool(const CombatWeapon *w, BattleShot *s, u8 rng[3])
{
    u16 pool;
    if (w->flags & 0x80) {
        int count = w->dmg >> 4;
        int i;
        pool = (u16)(w->dmg & 0x0F);
        for (i = 0; i < count; i++) {
            u8 die = battle_draw_die(rng, BATTLE_DRAW_PATH_A_POOL);
            if (s->inf_dice < BATTLE_CRIT_LOG)
                s->d_inf[s->inf_dice] = die;
            s->inf_dice++;
            pool += die;
        }
    } else {
        pool = 0x7F;
    }
    if (pool == 0)
        pool = 1;
    return pool;
}

/* §23.2b infantry armor->health resolution (1000:4DF0-4E8A) against the
 * 16x0x11 record array (armor +0x0E, health +0x0F). Runs [BP-0x34] =
 * weapon flags & 0x7F passes (0x13614/0x1364C; loop 0x13771 dec/or/je
 * 0x136DB); each pass reloads armor/health from the record and reuses the
 * SAME mutated pool (strong armor halves it in place, weak armor subtracts
 * and shatters it; a zero-pass weapon applies nothing). After the loop
 * hp==0 sets the kill marker (0x1377E). Health 0 -> dead. */
static void battle_apply_infantry_damage(BattleState *b, BattleUnit *d,
                                         int target, u16 pool, int passes)
{
    int idx = battle_infantry_record_index(target);
    u8 *rec;
    int pass;
    if (idx < 0)
        return; /* Path A guarantee; HARNESS guard */
    if (passes < 0)
        passes = 0;
    if (passes > 64)
        passes = 64; /* defensive bound; table low-7 max is small */
    rec = b->infantry_records[idx];
    for (pass = 0; pass < passes; pass++) {
        u16 arm = rec[0x0E];
        u16 hp = rec[0x0F];
        if (arm != 0) {
            if (arm < pool / 2) {
                pool -= arm;
                arm = 0;
            } else {
                pool >>= 1;
                arm -= pool;
            }
            rec[0x0E] = (u8)arm;
        }
        if (hp > pool)
            hp -= pool;
        else
            hp = 0;
        rec[0x0F] = (u8)hp;
    }
    if (rec[0x0F] == 0 && d->alive) {
        int i, st;
        d->alive = 0;
        d->marker_393c = 1;      /* 393C[target]=1 (1AE8:1B15) */
        d->display_409a = 0x7E;  /* 409A[target]=0x7E */
        d->d55e = 0;             /* D55E[target]=0 */
        rec[0] = 0xFF;           /* C614 + 0x11*record byte0 = FF */
        for (i = 0; i < BATTLE_UNITS; i++)
            for (st = 0; st < BATTLE_TARGET_STAGES; st++)
                if (b->target_table[i][st] == (u8)target)
                    b->target_table[i][st] = 0xFF;
        if (idx < 2)
            b->combat_active = 0; /* 1AE8:1BD1 */
        d->x = (int)(u16)0xFFFF;  /* 1AE8:1BE2 clears 4036/4004 */
        d->y = (int)(u16)0xFFFF;
        b->kills++;
        b->last_killer = (u8)b->current_unit;
        b->last_victim = (u8)target;
    }
}

/* Path B hit-location row (1AE8:091D-0990, verified 2026-12-18):
 * link = 396C[target] (FF -> fallback 45B6[target]); signed index
 * link - dir into static table at 3858:2D11; bytes before 2D11 are valid
 * rows for negative indices (-7..-1). Direction is 207F:0971(actor,target),
 * FFFF -> 0. The static 18-byte window covers index -7..+10 (link/dir 0..7
 * in valid states); out-of-range is guarded to the legacy row 2. */
static int battle_hitloc_row_live(const BattleState *b, int target, int dir)
{
    static const s8 rows_signed[18] = {
        1, 1, 0, 0, 0, 3, 3, 2, 1, 1, 0, 0, 0, 3, 3, 0, 0, 0
    };
    int link, idx;
    if (!b || target < 0 || target >= BATTLE_UNITS)
        return 2;
    link = b->weapon_map[target];
    if (link == 0xFF)
        link = b->link45b6[target];
    idx = link - dir;
    if (idx < -7 || idx > 10)
        return 2;
    return rows_signed[idx + 7];
}

/* 1AE8:12C7 post-shot side effect: copy 396C[slot] -> 45B6[slot] when
 * 396C != FF, for actor then target. */
static void battle_sync_link45b6(BattleState *b, int actor, int target)
{
    if (actor >= 0 && actor < BATTLE_UNITS &&
        b->weapon_map[actor] != 0xFF)
        b->link45b6[actor] = b->weapon_map[actor];
    if (target >= 0 && target < BATTLE_UNITS &&
        b->weapon_map[target] != 0xFF)
        b->link45b6[target] = b->weapon_map[target];
}

static BattleShot battle_fire_shot_core(BattleState *b, int attacker,
                                       int target, u8 widx, u8 rng[3],
                                       const CombatWeapon *weapons,
                                       u8 tn_action, u8 kb1, u8 kb2,
                                       u8 target_move, int live_row,
                                       int tn_override)
{
    BattleShot s;
    BattleUnit *a;
    BattleUnit *d;
    const CombatWeapon *w;
    memset(&s, 0, sizeof s);
    /* HARNESS guards (never in corpus). */
    if (attacker < 0 || attacker >= BATTLE_UNITS || target < 0 ||
        target >= BATTLE_UNITS || widx >= 33 || !weapons) {
        return s;
    }
    if (g_battle_draw_ledger)
        g_battle_draw_ledger->shot_count++;
    a = &b->units[attacker];
    d = &b->units[target];
    w = &weapons[widx];
    b->current_unit = attacker;
    b->phase = BATTLE_TARGETING;
    /* TN value is draw-free (slice A 1465:0297-0428 draws 0, re-proven):
     * compute any time. Slot-aware: story/heat addends apply only to
     * party slots 0-3 and enemy slots 12-15 (slice 0330-0428); kick bytes
     * are unmodeled pool bytes (OPEN, staged 0). Target scratch addend
     * (1465:0924/0771): target [0x32AE] signed >>3 for mech targets
     * 0-3/12-15, >>1 for non-mech targets. */
    if (tn_override >= 0) {
        s.tn = (u16)tn_override; /* replay harness: observed final TN */
    } else {
        s.tn = combat_target_number_ex(tn_action, widx == 0x20,
                                       target_move, a->move_mode, a->heat,
                                       a->story_byte, (u8)attacker, kb1, kb2);
        s.tn = (u16)(s.tn + battle_asr_s8((s8)d->heat_vis,
                                          battle_is_mech_slot(target) ? 3 : 1));
        /* Pilot skill subtraction (1AE8:071B-0747): weapon record +0x10 is
         * a skill class (0 blades,1 pistol,2 rifle,3 gunnery,4 kick); read
         * the pilot/infantry record byte +4+class from the 16x0x11 array at
         * C614 and subtract it from TN before the Path A/B fork. Record
         * index: mechs (0-3/12-15) use story slot +0x79 (owned-unit slot),
         * party infantry 4-11 -> slot-4, enemy infantry 16-23 -> slot-8.
         * The struct field `heat` in combat_weapons holds this +0x10 skill
         * class; the +0x0D heat byte is `b2`. */
        {
            int ridx = -1;
            if (attacker >= 0 && attacker < BATTLE_UNITS) {
                if (attacker < 4 || (attacker >= 12 && attacker < 16))
                    ridx = (int)a->story_79;
                else if (attacker >= 4 && attacker < 12)
                    ridx = attacker - 4;
                else if (attacker >= 16)
                    ridx = attacker - 8;
            }
            if (ridx >= 0 && ridx < BATTLE_INFANTRY_RECORDS) {
                int sc = (int)w->heat; /* +0x10 skill class */
                if (sc >= 0 && sc <= 4)
                    s.tn = (u16)(s.tn - b->infantry_records[ridx][4 + sc]);
            }
        }
    }
    /* Weapon heat generation (1465:0330-03F6): every shot by a mech slot
     * (party 0-3 / enemy 12-15) adds weapon record +0x0D low nibble to the
     * unit's pool; slots 4-11/16-23 generate no heat. TN above uses the
     * current penalty, not the freshly added pool. */
    if (attacker < 4 || (attacker >= 12 && attacker < 16))
        a->heat_pool = (u8)(a->heat_pool + (w->b2 & 0x0F));
    /* Dispatch is by TARGET slot class (memory-map §33.1 step 2): mech
     * targets 0-3/12-15 -> Path B; infantry targets 4-11/16-23 -> Path A. */
    s.path_b = battle_is_mech_slot(target);
    if (s.path_b) {
        u8 d1, d2, row;
        u8 col;
        u16 total;
        int kill_flag;
        /* (1) Hitloc 2D6 first (Path B ALWAYS). No TN involved yet. */
        if (live_row) {
            int dir = battle_dir8((u16)a->x, (u16)a->y,
                                  (u16)d->x, (u16)d->y);
            if (dir < 0)
                dir = 0;
            row = (u8)battle_hitloc_row_live(b, target, dir);
        } else {
            row = combat_link_row(combat_link_rows, d->link, d->link_base,
                                  d->link_fallback);
        }
        d1 = battle_draw_die(rng, BATTLE_DRAW_HITLOC);
        d2 = battle_draw_die(rng, BATTLE_DRAW_HITLOC);
        s.d_hit[0] = d1;
        s.d_hit[1] = d2;
        s.hitloc = combat_hitloc(combat_hitloc_table, row, d1, d2);
        /* (2) Kick slice (widx==0x20 only): one raw + override + idiv-5
         * quotient (presentation-side, draws exactly the 1 raw). The
         * override replaces the rolled hitloc ([BP-96]); the quotient
         * (defender link/5; OPEN dividend note in battle.h) feeds
         * presentation only. Damage pool comes from attacker tonnage/5. */
        if (widx == 0x20) {
            u8 raw = battle_draw_raw(rng, BATTLE_DRAW_KICK);
            u8 eff = (d->link == 0xFF) ? d->link_fallback : d->link;
            s.kick_raw = raw;
            s.kick_quot = (u8)(eff / 5);
            s.hitloc = combat_kick_override(combat_kick_window, raw);
        }
        /* (3) si = 0x11*widx index; flag bit 7 SET -> EXIT immediately
         * (original 0A03/0A05 jmp 0CD3 wrap-up). Consumed exactly the
         * hitloc 2D6 (+ raw if kick). NO to-hit roll, NO message,
         * NO damage (silent-shot path). */
        if (w->flags & 0x80) {
            s.exited = 1;
            s.hit = 0;
            s.damage = 0;
            b->phase = BATTLE_POSTFIRE;
            return s;
        }
        /* (4) Cluster gate on the MASKED column (flag&0x7F; CRITICAL:
         * a 0x81 Rifle must take the single-shot path, never cluster). */
        col = (u8)(w->flags & 0x7F);
        if (col <= 1) {
            total = w->dmg; /* JBE single-shot path: no draw */
        } else {
            d1 = battle_draw_die(rng, BATTLE_DRAW_CLUSTER);
            d2 = battle_draw_die(rng, BATTLE_DRAW_CLUSTER);
            s.d_clu[0] = d1;
            s.d_clu[1] = d2;
            total = combat_cluster_total(combat_cluster_table, w->dmg,
                                        col, d1, d2);
        }
        /* (5) To-hit 2D6 AFTER hitloc/cluster dice (order fix). Hit iff
         * sum >= TN (replay_corpus check_shot rule). */
        b->phase = BATTLE_TOHIT;
        d1 = battle_draw_die(rng, BATTLE_DRAW_TOHIT);
        d2 = battle_draw_die(rng, BATTLE_DRAW_TOHIT);
        s.d_tn[0] = d1;
        s.d_tn[1] = d2;
        s.hit = ((u16)d1 + (u16)d2 >= s.tn) ? 1 : 0;
        if (!s.hit) {
            /* (6m) Miss: tail check, no damage (Path B 1E46 site 0xA99:
             * marker at target + (0,-1)). */
            if (battle_tail_armed(d, widx))
                battle_fire_tail(b, &s, target, 1, rng);
            b->phase = BATTLE_POSTFIRE;
            return s;
        }
        /* (6h) Hit: pool = kick tonnage/5 when widx==0x20 (1000:4F10-
         * 4F55), else record/cluster total; decoded transfer loop. */
        b->phase = BATTLE_FIRE;
        if (widx == 0x20)
            total = (u16)(a->tonnage / 5);
        s.damage = total;
        kill_flag = battle_apply_damage_loop(b, d, s.hitloc, total, &s, rng);
        b->phase = BATTLE_POSTFIRE;
        battle_mark_kill_if_stripped(b, target, kill_flag);
        s.killed = !d->alive;
        return s;
    }
    /* Path A (infantry targets 4-11/16-23): (1) NO hitloc dice at all.
     * (2) Pre-roll pool BEFORE the E-site 2D6 (0x13601-0x1364A): bit-7
     * records consume high-nibble 19F3 dice on EVERY shot, hit or miss;
     * other records use fixed 0x7F with zero dice. (3) Confirm 2D6 at the
     * TN-roll position (0x13659). */
    {
        u16 pool = battle_path_a_pool(w, &s, rng);
        u8 d1 = battle_draw_die(rng, BATTLE_DRAW_PATH_A_CONFIRM);
        u8 d2 = battle_draw_die(rng, BATTLE_DRAW_PATH_A_CONFIRM);
        s.d_tn[0] = d1;
        s.d_tn[1] = d2;
        s.hit = ((u16)d1 + (u16)d2 >= s.tn) ? 1 : 0;
        b->phase = BATTLE_TOHIT;
        if (!s.hit) {
            /* Path A 1E46 site 0x839: marker at target + (-1,0). */
            if (battle_tail_armed(d, widx))
                battle_fire_tail(b, &s, target, 0, rng);
            b->phase = BATTLE_POSTFIRE;
            return s;
        }
        /* (4) Hit: §23.2b loop passes = weapon flags & 0x7F (same pool
         * mutated across passes); hp==0 after loop -> kill marker. */
        b->phase = BATTLE_FIRE;
        s.damage = pool;
        battle_apply_infantry_damage(b, d, target, pool,
                                     (int)(w->flags & 0x7F));
        b->phase = BATTLE_POSTFIRE;
        s.killed = !d->alive;
        return s;
    }
}

BattleShot battle_fire_shot(BattleState *b, int attacker, int target,
                            u8 widx, u8 rng[3],
                            const CombatWeapon *weapons)
{
    BattleUnit *a;
    if (!b || attacker < 0 || attacker >= BATTLE_UNITS || !weapons)
        return battle_fire_shot_core(b, attacker, target, widx, rng,
                                     weapons, 0, 0, 0, 0, 0, -1);
    a = &b->units[attacker];
    /* Legacy/public staged entry preserved byte-for-byte for corpus and
     * selftest compatibility: a->action base, zero kick bytes, a->skill
     * as the historical 2D1A index. */
    return battle_fire_shot_core(b, attacker, target, widx, rng, weapons,
                                 a->action, 0, 0, a->skill, 0, -1);
}

BattleShot battle_fire_shot_exec(BattleState *b, int attacker, int target,
                                 u8 widx, u8 rng[3],
                                 const CombatWeapon *weapons,
                                 u8 range_band, u8 target_move_steps)
{
    BattleUnit *a;
    BattleShot s;
    if (!b || attacker < 0 || attacker >= BATTLE_UNITS || !weapons) {
        s = battle_fire_shot_core(b, attacker, target, widx, rng,
                                  weapons, range_band, 0, 0,
                                  target_move_steps, 1, -1);
    } else {
        a = &b->units[attacker];
        s = battle_fire_shot_core(b, attacker, target, widx, rng, weapons,
                                  range_band, a->actuators[0],
                                  a->actuators[1], target_move_steps, 1, -1);
    }
    if (b) {
        /* 1000:4FCF/50A3/4E95 message record (presentation only). */
        b->last_shot_msg = s.exited ? BATTLE_MSG_NONE
                          : !s.hit ? BATTLE_MSG_MISS
                          : s.killed ? BATTLE_MSG_KILL : BATTLE_MSG_HIT;
    }
    return s;
}

BattleShot battle_fire_shot_replay(BattleState *b, int attacker, int target,
                                   u8 widx, u8 rng[3],
                                   const CombatWeapon *weapons,
                                   u16 tn_override)
{
    BattleUnit *a;
    if (!b || attacker < 0 || attacker >= BATTLE_UNITS || !weapons)
        return battle_fire_shot_core(b, attacker, target, widx, rng,
                                     weapons, 0, 0, 0, 0, 1,
                                     (int)tn_override);
    a = &b->units[attacker];
    return battle_fire_shot_core(b, attacker, target, widx, rng, weapons,
                                 0, a->actuators[0], a->actuators[1], 0, 1,
                                 (int)tn_override);
}

/* 0FAE:0C63 part 1 (0C6F-0CCE): 24x12 0x3800 table cleanup — skip 0xFF,
 * else clear the high 0x80 mark and if the target slot is dead set 0xFF.
 * This runs before the heat dissipation loop (part 2). */
static void battle_clear_target_marks(BattleState *b)
{
    int i, st;
    for (i = 0; i < BATTLE_UNITS; i++) {
        for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
            u8 cell = b->target_table[i][st];
            if (cell == 0xFF)
                continue;
            cell = (u8)(cell & 0x7F);
            if (cell < BATTLE_UNITS && !b->units[cell].alive)
                cell = 0xFF;
            b->target_table[i][st] = cell;
        }
    }
}

/* 0FAE:0C63 part 3 (0EA5-0F1F): trailing C614 cleanup. For each of the 16
 * C614 records whose status byte is 0xFF (empty record), the mapped unit
 * j = i + 4 (+4 when j >= 0xC, so i 0..7 -> units 4..11 and i 8..15 ->
 * units 16..23) is reset: when i != 0 its 0x4036/0x4004 packed coords
 * (BattleUnit.x/y) become 0xFFFF; units >= 0x10 get D55E = 0xFE; record 0
 * forces D55E[4] = 0x96. Occupied records are skipped entirely. Order of
 * writes is 0x4036, 0x4004, then D55E. Structural bounds: i < 16 and
 * j <= 23 < BATTLE_UNITS, so no runtime guard is needed. */
static void battle_clear_empty_c614(BattleState *b)
{
    int i;
    for (i = 0; i < BATTLE_INFANTRY_RECORDS; i++) {
        int unit;
        if (b->infantry_records[i][0] != 0xFF)
            continue;
        unit = i + 4;
        if (unit >= 0x0C)
            unit += 4;
        if (i != 0) {
            b->units[unit].x = (int)(u16)0xFFFF;
            b->units[unit].y = (int)(u16)0xFFFF;
        }
        if (unit >= 0x10)
            b->units[unit].d55e = 0xFE;
        if (i == 0)
            b->units[unit].d55e = 0x96;
    }
}

void battle_dissipate_heat(BattleState *b)
{
    int g, gi;
    if (!b)
        return;
    battle_clear_target_marks(b);
    /* End-of-round dissipation (0FAE:0C63; file 0x128? pseudocode fn1631_0C63):
     * per story slot (party 0-3 -> units 0-3; enemy 4-7 -> units 12-15)
     * wLoc06 = (s8)move_mode + 1 [raw move_mode byte; 0x32C6/0x3506 stride
     *   0x30], replaced by round_count if wLoc06==3 and round_count>3;
     * then + 5*crit_aux[0] (+0x75) - actuators[2] (+0x26) - count(crit_slots
     * == 0x22, raw, +0x33..+0x55); add sign-extended pool (+0x92/0x8A);
     * penalty (+0x6E) += low byte. Then surge +6/counter--, -4 relief
     * (vis != 0 && range < 0x10), clamps 0..0x1E (original upper clamp
     * indexes only outer party slot g), pool cleared. */
    for (g = 0; g < 4; g++) {
        for (gi = 0; gi < 2; gi++) {
            int s = g + (gi ? 4 : 0);
            BattleUnit *u = &b->units[(s < 4) ? s : 12 + (s - 4)];
            u16 w;
            int i;
            if (!u->alive) {
                /* Original 0FAE:0C63 clears the pool for empty mapped story
                 * slots too (0CFE->0E81); keep the stale pool from surviving
                 * a dead slot (audit 2026-12-18). */
                u->heat_pool = 0;
                continue;
            }
            w = (u16)((s16)(s8)u->move_mode + 1);
            if (w == 3 && u->round_count > 3)
                w = (u16)(s8)u->round_count;
            w = (u16)(w + (u16)(5u * u->crit_aux[0]));
            w = (u16)(w - (u16)u->actuators[2]);
            for (i = 0; i < 35; i++) {
                if (u->crit_slots[i] == 0x22)
                    w--;
            }
            w = (u16)(w + (u16)(s16)(s8)u->heat_pool);
            u->heat = (u8)(u->heat + (u8)w);
            if (u->heat_surge != 0) {
                u->heat = (u8)(u->heat + 6);
                u->heat_surge--;
            }
            if ((s8)u->heat_vis != 0 && u->heat_range < 0x10)
                u->heat = (u8)(u->heat - 4);
            if ((s8)u->heat < 0)
                u->heat = 0;
            if (b->units[g].heat > 0x1E)
                b->units[g].heat = 0x1E;
            u->heat_pool = 0;
        }
    }
    battle_clear_empty_c614(b);
}

/* 183B:273D prop-index -> mech-record location mapping:
 * thresholds 0x3A/0x41/0x48/0x4F/0x51/0x53/0x55 map crit offsets
 * 0x33..0x55 to structure locations 0x1C..0x23. */
static int battle_wrap_loc_from_prop(int prop)
{
    int loc = 0x1C;
    if (prop >= 0x3A) loc = 0x1D;
    if (prop >= 0x41) loc = 0x21;
    if (prop >= 0x48) loc = 0x22;
    if (prop >= 0x4F) loc = 0x1E;
    if (prop >= 0x51) loc = 0x23;
    if (prop >= 0x53) loc = 0x20;
    if (prop >= 0x55) loc = 0x1F;
    return loc;
}

/* 183B:273D probe: returns 1 (early-out) when story slot +0x7B == 0xC8,
 * else the story byte at the resolved structure location; caller tests
 * nonzero (so current structure at that location must exist). In C the
 * story_7b field and structure[] carry those bytes. */
static int battle_wrap_probe(const BattleUnit *u, int prop)
{
    int loc;
    if (u->story_7b == 0xC8)
        return 1;
    loc = battle_wrap_loc_from_prop(prop);
    return u->structure[loc - 0x1C] != 0;
}

void battle_wrap_up(BattleState *b, BattleOutcome outcome, u8 rng[3])
{
    int i, s, loc;
    u16 pool = 0;
    u16 wrecks = 0;
    u16 holder = 0;
    s16 max_tech = 0;
    if (!b)
        return;
    if (outcome != OUTCOME_VICTORY)
        return; /* elude (proven live E4) and party wipe ([014A]==0 finish,
                 * 183B:12E2 -> 141A) skip wrap-up entirely */

    /* Prologue (0DAB:001D-004E): scan unit records 0..7 (C614, stride
     * 0x11) skipping status 0xFF; signed max Tech at +0x09 (C61D). */
    for (i = 0; i < 8; i++) {
        const u8 *rec = b->infantry_records[i];
        s16 tech;
        if (rec[0] == 0xFF)
            continue;
        tech = (s16)(s8)rec[0x09];
        if (max_tech < tech) {
            holder = (u16)i;
            max_tech = tech;
        }
    }

    /* Armor pool + wreck count: enemy slots 12..15 with marker 393C != 0. */
    for (i = 0x0C; i < 0x10; i++) {
        BattleUnit *e = &b->units[i];
        if (e->marker_393c == 0)
            continue;
        for (loc = 0x11; loc <= 0x1B; loc++)
            pool = (u16)(pool + e->armor[loc - 0x11]);
        wrecks++;
    }

    /* Armor distribution (0DAB:0115-018D): locations descending 0x1B..0x11,
     * party slots 0..3 (occupied) ascending; need = max - current; skip 0;
     * clamp to pool; pool -= need; current += need. Signed compare mirrors
     * the original cmp/jle. */
    for (loc = 0x1B; loc >= 0x11; loc--) {
        for (s = 0; s < 4; s++) {
            BattleUnit *p = &b->units[s];
            u16 need;
            if (!p->occupied)
                continue;
            need = (u16)((u16)p->maxarmor[loc - 0x11] -
                         (u16)p->armor[loc - 0x11]);
            if (need == 0)
                continue;
            if ((s16)need > (s16)pool)
                need = pool;
            pool = (u16)(pool - need);
            p->armor[loc - 0x11] =
                (u8)(p->armor[loc - 0x11] + (u8)need);
        }
    }

    /* Structure repair (0DAB:0196-0257): only when max Tech >= 4. Fresh
     * pool from marked enemies' structure 0x1C..0x23; same distribution
     * over locations 0x23..0x1C with max_structure +0x61..0x68. */
    if (max_tech >= 4) {
        pool = 0;
        for (i = 0x0C; i < 0x10; i++) {
            BattleUnit *e = &b->units[i];
            if (e->marker_393c == 0)
                continue;
            for (loc = 0x1C; loc <= 0x23; loc++)
                pool = (u16)(pool + e->structure[loc - 0x1C]);
        }
        for (loc = 0x23; loc >= 0x1C; loc--) {
            for (s = 0; s < 4; s++) {
                BattleUnit *p = &b->units[s];
                u16 need;
                if (!p->occupied)
                    continue;
                need = (u16)((u16)p->max_structure[loc - 0x1C] -
                             (u16)p->structure[loc - 0x1C]);
                if (need == 0)
                    continue;
                if ((s16)need > (s16)pool)
                    need = pool;
                pool = (u16)(pool - need);
                p->structure[loc - 0x1C] =
                    (u8)(p->structure[loc - 0x1C] + (u8)need);
            }
        }
    }

    /* Tech >= 2 (0DAB:0259-031F): repair party crit 0xA2 -> 0x22 when the
     * probe passes. Enemy 0x22 count is computed and decremented but never
     * read as a gate (original quirk; kept for fidelity). */
    if (max_tech >= 2) {
        s16 count = 0;
        for (i = 0; i < 4; i++) {
            BattleUnit *e = &b->units[12 + i];
            if (e->marker_393c == 0)
                continue;
            for (loc = 0x33; loc <= 0x55; loc++) {
                if (e->crit_slots[loc - 0x33] == 0x22)
                    count++;
            }
        }
        for (s = 0; s < 4; s++) {
            BattleUnit *p = &b->units[s];
            if (!p->occupied)
                continue;
            for (loc = 0x33; loc <= 0x55; loc++) {
                if (p->crit_slots[loc - 0x33] != 0xA2)
                    continue;
                if (!battle_wrap_probe(p, loc))
                    continue;
                p->crit_slots[loc - 0x33] = 0x22;
                count--;
            }
        }
        (void)count;
    }

    /* Tech >= 3 (0DAB:031F-042A): count clean enemy crit bytes 0x10..0x20
     * in marked wrecks, then clear bit 0x80 on party crit bytes of the same
     * value (bounded by that count) when the probe passes. The original
     * clears only 16 stack bytes but indexes 0x10..0x20 (17 entries); the
     * C port zero-initializes all 33 entries deterministically. */
    if (max_tech >= 3) {
        u8 counts[0x21];
        memset(counts, 0, sizeof counts);
        for (i = 0; i < 4; i++) {
            BattleUnit *e = &b->units[12 + i];
            if (e->marker_393c == 0)
                continue;
            for (loc = 0x33; loc <= 0x55; loc++) {
                u8 v = e->crit_slots[loc - 0x33];
                if (v >= 0x10 && v <= 0x20)
                    counts[v]++;
            }
        }
        for (s = 0; s < 4; s++) {
            BattleUnit *p = &b->units[s];
            u8 v, val;
            if (!p->occupied)
                continue;
            for (loc = 0x33; loc <= 0x55; loc++) {
                v = p->crit_slots[loc - 0x33];
                if ((v & 0x80) == 0)
                    continue;
                val = (u8)(v & 0x7F);
                if (val < 0x10 || val > 0x20)
                    continue;
                if (counts[val] == 0)
                    continue;
                if (!battle_wrap_probe(p, loc))
                    continue;
                p->crit_slots[loc - 0x33] = (u8)(v & 0x7F);
                counts[val]--;
            }
        }
    }

    /* Scrap (0DAB:042A-04F3): only when wrecks != 0 AND holder != 0 (a
     * record-0 max-Tech holder skips, original quirk). Each wreck draws
     * (RNG & 0x7F) + 90; sum * holder (16-bit), cwd sign-extended, added
     * to credits D370:D372. Presentation calls omitted. */
    if (wrecks != 0 && holder != 0) {
        u16 sum = 0;
        u16 total;
        if (!rng)
            return; /* HARNESS guard; scrap requires RNG */
        for (i = 0; i < (int)wrecks; i++)
            sum = (u16)(sum + ((u16)(battle_draw_raw(rng, BATTLE_DRAW_WRAP_SCRAP) & 0x7F) + 0x5A));
        total = (u16)((u16)holder * sum); /* imul low word */
        b->credits += (u32)(s32)(s16)total; /* cwd + add/adc to D370 */
    }
}

/* Literal byte at offset off from C614 in the mirrored DS image (records
 * 0..15 then story 0..7). Used by the C6EB+0x11*slot address arithmetic;
 * offsets past the mirror return 0 (identity OPEN). */
static u8 battle_c614_byte(const BattleState *b, int off)
{
    if (!b || off < 0)
        return 0;
    if (off < BATTLE_INFANTRY_RECORDS * BATTLE_INFANTRY_STRIDE)
        return b->infantry_records[off / BATTLE_INFANTRY_STRIDE]
                                  [off % BATTLE_INFANTRY_STRIDE];
    off -= BATTLE_INFANTRY_RECORDS * BATTLE_INFANTRY_STRIDE;
    if (off < BATTLE_STORY_SLOTS * BATTLE_STORY_STRIDE)
        return b->story[off / BATTLE_STORY_STRIDE]
                       [off % BATTLE_STORY_STRIDE];
    return 0;
}

int battle_pocket_loot(BattleState *b, u8 rng[3], BattleLootResult *out)
{
    BattleLootResult local;
    int slot, i, gate = 0, n = 0;
    u16 sum = 0;
    if (!out)
        out = &local;
    memset(out, 0, sizeof *out);
    if (!b)
        return 0;
    out->credits_before = b->credits;
    out->credits_after = b->credits;
    /* 0DAB:096A..09B1: slots 4..11; [BP-0Ah]=1 when 393C[slot] or
     * 3954[slot] (= 393C[slot+12]) is nonzero; [BP-4h] counts 3954 and
     * [BP-0Ch] is set when the literal C6EB+0x11*slot byte is nonzero. */
    for (slot = 4; slot <= 11; slot++) {
        if (b->units[slot].marker_393c != 0 ||
            b->units[slot + 12].marker_393c != 0)
            gate = 1;
        if (b->units[slot + 12].marker_393c != 0) {
            u8 v = battle_c614_byte(b, 0xD7 + 0x11 * slot);
            n++;
            out->c6eb_bytes[slot - 4] = v;
            if (v != 0)
                out->weapons_flag = 1;
        }
    }
    out->gate = gate;
    out->count = n;
    if (!gate)
        return 0; /* 0DAB:09C0 -> 0B59: no draws, no credits */
    if (n > 0 && !rng)
        return 0; /* HARNESS guard: loot draws need the RNG state */
    /* 0DAB:09FC/09EE do-while shape: test old N, decrement, draw only when
     * the old value was nonzero -> exactly N draws (0 when N == 0). */
    for (i = 0; i < n; i++) {
        u8 raw = battle_draw_raw(rng, BATTLE_DRAW_POCKET_LOOT);
        sum = (u16)(sum + (u16)((raw & 0x0F) + 3));
    }
    if ((s16)sum < 2) /* 0DAB:0A06 cmp 2 / jge signed */
        sum = 2;
    out->draws = n;
    out->sum = sum;
    b->credits += (u32)(s32)(s16)sum; /* cwd + add/adc to D370 */
    out->credits_after = b->credits;
    return 1;
}

/* Story slot pointer for the 0DAB:04F9 mirror: slots 0..7 are story[],
 * 8..11 the HARNESS staging for C724+0x7D*8..11 (identity OPEN). */
static u8 *battle_story_slot(BattleState *b, int slot)
{
    if (!b || slot < 0)
        return NULL;
    if (slot < BATTLE_STORY_SLOTS)
        return b->story[slot];
    if (slot < BATTLE_STORY_SLOTS + 4)
        return b->story_hi[slot - BATTLE_STORY_SLOTS];
    return NULL;
}

unsigned battle_salvage_gate(const BattleState *b)
{
    unsigned mask = 0;
    int i;
    if (!b)
        return 0;
    /* (1) 1186..11A4: 393C[i] or 3954[i] for i=0..3 (party mech slots 0..3
     * and enemy mech slots 12..15). */
    for (i = 0; i < 4; i++) {
        if (b->units[i].marker_393c != 0 ||
            b->units[i + 12].marker_393c != 0) {
            mask |= BATTLE_SALVAGE_GATE_MARKERS;
            break;
        }
    }
    /* (2) 11C0..11E9: record 0..7 with byte0 != FF, +8 != 0 and signed
     * byte +0xC >= 8 (jl is signed). */
    for (i = 0; i < 8; i++) {
        const u8 *r = b->infantry_records[i];
        if (r[0] != 0xFF && r[8] != 0 && (int)(s8)r[0xC] >= 8) {
            mask |= BATTLE_SALVAGE_GATE_RECORD;
            break;
        }
    }
    /* (3) 1202..121B: any story slot 0..3 byte0 == FF. */
    for (i = 0; i < 4; i++) {
        if (b->story[i][0] == 0xFF) {
            mask |= BATTLE_SALVAGE_GATE_STORY;
            break;
        }
    }
    /* (4) 122A..1246: all 9 bytes [55D0]:0x7A4..0x7AC have bit7 clear. */
    {
        const u8 *win = (b->map.raw_len >= 0x7AD) ? &b->map.raw[0x7A4]
                                                 : b->block_window;
        int clear = 1;
        for (i = 0; i < 9; i++) {
            if (win[i] & 0x80) {
                clear = 0;
                break;
            }
        }
        if (clear)
            mask |= BATTLE_SALVAGE_GATE_WINDOW;
    }
    return mask;
}

int battle_salvage_wrecks(BattleState *b, u8 rng[3], BattleSalvageCb cb,
                          void *user, BattleSalvageResult *out)
{
    BattleSalvageResult local;
    int i, max_tech, actor;

    if (!out)
        out = &local;
    memset(out, 0, sizeof *out);
    out->gate = (int)battle_salvage_gate(b);
    if (!b || out->gate != (int)BATTLE_SALVAGE_GATE_ALL)
        return 0;

    /* 0511..0544 actor: signed max of record +9 over records 0..7 with
     * byte0 != FF; strict > starting from 0 (record 0 default), ties keep
     * the first. Negative values never beat the initial 0. */
    max_tech = 0;
    actor = 0;
    for (i = 0; i < 8; i++) {
        const u8 *r = b->infantry_records[i];
        int v;
        if (r[0] == 0xFF)
            continue;
        v = (int)(s8)r[9];
        if (max_tech < v) {
            actor = i;
            max_tech = v;
        }
    }
    out->actor = actor;
    out->max_tech = max_tech;

    i = 0;
    while (i < 8) {
        u8 *rec = b->infantry_records[i];
        int remaining;
        if (rec[0] == 0xFF || rec[8] == 0 || (int)(s8)rec[0xC] < 8) {
            i++;
            continue;
        }
        out->records_processed++;
        /* 087D..08D2 Yes/No; No -> 082B -> 084D next record. */
        if (!cb || !cb(user, i, actor, out->attempts)) {
            i++;
            continue;
        }
        out->yes_count++;
        remaining = 1; /* [bp-0Ch] = 1 at 087D */
        for (;;) {
            int k, tries, src, refuse, dst, j;
            u8 *ss;
            if (!rng) {
                out->rng_missing = 1;
                goto done;
            }
            /* 0926: exactly two raw draws per marker attempt. */
            {
                u8 d1 = battle_draw_raw(rng, BATTLE_DRAW_SALVAGE);
                u8 d2 = battle_draw_raw(rng, BATTLE_DRAW_SALVAGE);
                out->draws += 2;
                out->attempts++;
                k = (int)((d1 & 3) + 12 * (d2 & 1));
            }
            /* 055A/054C wrap scan over the 16 marker words. HARNESS: the
             * original loops forever when no marker exists; stop after a
             * full 16-word wrap with a recorded guard flag. */
            tries = 0;
            while (b->units[k].marker_393c == 0) {
                k = (k + 1) & 15;
                if (++tries >= 16) {
                    out->marker_no_marker = 1;
                    goto done;
                }
            }
            b->units[k].marker_393c = 0; /* 056B: clear the found marker */
            out->marker_cleared++;
            remaining = 0;              /* 0581..0595 count the rest */
            for (j = 0; j < 16; j++)
                if (b->units[j].marker_393c != 0)
                    remaining++;
            src = (k >= 12) ? k - 8 : k; /* 059E */
            ss = battle_story_slot(b, src);
            if (!ss)
                goto done;
            /* 05AD..05E7 refusal gate. */
            refuse = 0;
            if ((ss[0x75] == 3 || ss[0x76] == 2 || ss[0x1F] == 0) &&
                max_tech < 4)
                refuse = 1;
            if (refuse) {
                out->refusals++;
                /* 07B5 text HARNESS. 080E with [bp-12h] == 0: retry while
                 * markers remain, else exit (0814 sets record 9). */
                if (remaining == 0)
                    goto done;
                continue;
            }
            /* 05EA..06C6: print source name (HARNESS) and find the first
             * empty story slot 0..3. */
            dst = 4;
            for (j = 0; j < 4; j++) {
                if (b->story[j][0] == 0xFF) {
                    dst = j;
                    break;
                }
            }
            if (dst >= 4) {
                out->no_destination++;
                /* 080E with [bp-12h] == 1: next record while markers
                 * remain, else exit. */
                if (remaining == 0)
                    goto done;
                break;
            }
            /* 06DD..07AD grant. */
            {
                u8 *sd = b->story[dst];
                for (j = 1; j < BATTLE_STORY_STRIDE; j++)
                    sd[j] = ss[j];
                sd[0] = b->wreck_type[src];
                sd[0x79] = (u8)i;
                rec[0xC] = (u8)dst;
                b->units[dst].d55e = (sd[0] == 0x4C) ? 0 : 0x92;
                sd[0x76] = 1;
                sd[0x75] = 1;
                if (sd[0x20] == 0)
                    sd[0x20] = 1;
                if (sd[0x1F] == 0)
                    sd[0x1F] = 1;
                out->grants++;
                if (out->grant_list_len < BATTLE_SALVAGE_MAX_GRANTS) {
                    BattleSalvageGrant *g =
                        &out->grant_list[out->grant_list_len++];
                    g->src = src;
                    g->dst = dst;
                    g->record = i;
                    g->marker = k;
                    g->wreck_type = b->wreck_type[src];
                } else {
                    out->grant_list_overflow++;
                }
            }
            if (remaining == 0)
                goto done;
            break; /* next record */
        }
        i++;
    }
done:
    if (rng)
        memcpy(out->rng_end, rng, 3);
    return 1;
}

void battle_weapon_swap_15e6(BattleState *b, int arg, BattleSwapCb cb,
                             void *user, BattleWeaponSwapResult *out)
{
    BattleWeaponSwapResult local;
    int occ[8], count = 0, i;

    if (!out)
        out = &local;
    memset(out, 0, sizeof *out);
    if (!b)
        return;
    /* 15F7..163F: occupied records 0..7, in record order. */
    for (i = 0; i < 8; i++)
        if (b->infantry_records[i][0] != 0xFF)
            occ[count++] = i;
    out->occupied_count = count;
    for (;;) {
        BattleSwapCtx ctx;
        int sel, rec, old;
        if (arg == 0) {
            out->arg_out = 0;
            return;
        }
        if (count <= 1) {
            /* 1734: C61F (record 0 +0xB) = arg; arg = 0. */
            b->infantry_records[0][0xB] = (u8)arg;
            out->arg_out = 0;
            return;
        }
        memset(&ctx, 0, sizeof ctx);
        ctx.kind = BATTLE_SWAP_MENU;
        ctx.arg = arg;
        ctx.count = count;
        for (i = 0; i < count; i++) {
            ctx.occupied[i] = occ[i];
            ctx.weapons[i] = (int)(s8)b->infantry_records[occ[i]][0xB];
        }
        sel = cb ? cb(user, &ctx) : count;
        if (sel < 0 || sel >= count) {
            out->cancelled = 1;
            out->arg_out = arg;
            return;
        }
        rec = occ[sel];
        old = (int)(s8)b->infantry_records[rec][0xB];
        b->infantry_records[rec][0xB] = (u8)arg;
        if (old == arg)
            out->duplicates++;
        out->swaps++;
        if (out->chain_len < BATTLE_SWAP_MAX_CHAIN)
            out->chain[out->chain_len++] = rec;
        else
            out->chain_overflow++;
        arg = old;
    }
}

int battle_loot_apply_swaps(BattleState *b, const BattleLootResult *loot,
                            BattleSwapCb cb, void *user,
                            BattleLootSwapResult *out)
{
    BattleLootSwapResult local;
    int slot;

    if (!out)
        out = &local;
    memset(out, 0, sizeof *out);
    if (!b || !loot)
        return 0;
    /* 09BA/0A73: gate must have opened; 0A76 only when [bp-0Ch] != 0. */
    if (!loot->gate || !loot->weapons_flag)
        return 0;
    out->ran = 1;
    for (slot = 0; slot < 8; slot++) {
        int weapon, cur;
        BattleSwapCtx ctx;
        if (b->units[16 + slot].marker_393c == 0) /* 395C[slot] */
            continue;
        out->slots++;
        weapon = (int)(s8)b->infantry_records[8 + slot][0xB]; /* C6A7 */
        if (b->infantry_records[1][0] != 0xFF) {              /* C625 */
            BattleWeaponSwapResult wr;
            out->calls_15e6++;
            battle_weapon_swap_15e6(b, weapon, cb, user, &wr);
            out->swaps += wr.swaps;
            out->duplicates += wr.duplicates;
            continue;
        }
        /* 0A7E..0B17 interactive compare (C625 == FF). */
        if (weapon == 0)
            continue;
        cur = (int)(s8)b->infantry_records[0][0xB]; /* C61F */
        memset(&ctx, 0, sizeof ctx);
        ctx.kind = BATTLE_SWAP_ASK;
        ctx.slot = slot;
        ctx.current = cur;
        ctx.candidate = weapon;
        out->asks++;
        if (cb && cb(user, &ctx)) {
            out->yes_count++;
            b->infantry_records[0][0xB] = (u8)weapon;
        }
    }
    return 1;
}

s16 battle_heal_sum(const BattleState *b)
{
    u16 sum = 0;
    int i;
    if (!b)
        return 0;
    for (i = 0; i < 8; i++) {
        const u8 *rec = b->infantry_records[i];
        if (rec[0] == 0xFF)
            continue;
        /* 183B:127B: AL=0Ah; imul byte [C615]; CX=cbw [C623]; sub; add. */
        sum = (u16)(sum + (u16)(s16)(((s16)0x0A * (s16)(s8)rec[1]) -
                                     (s16)(s8)rec[0x0F]));
    }
    return (s16)sum;
}

void battle_traitor_cleanup(BattleState *b)
{
    if (!b)
        return;
    /* 183B:0CA1: C614[D331].byte0 = FF; 4072[D331] = 0; D333 = 0; D330 = 7F. */
    if (b->d331 < BATTLE_INFANTRY_RECORDS)
        b->infantry_records[b->d331][0] = 0xFF;
    if (b->d331 < BATTLE_OWNED_UNITS)
        b->owned_status[b->d331] = 0;
    b->d333 = 0;
    b->d330 = 0x7F;
}

int battle_run_round_staged(BattleState *b,
                            const BattleOrder plan[BATTLE_UNITS][BATTLE_TARGET_STAGES],
                            u8 rng[3], const CombatWeapon *weapons)
{
    int pass, i, st, shots = 0;
    if (!b || !plan)
        return 0;
    b->phase = BATTLE_UNIT_LOOP;

    /* Fill the 0x3800 table (24 units x 12 stages) from the scripted plan
     * at call start; consumed cells are marked 0x80 during the passes and
     * stay high-bit tagged until the next call/round plan rebuild. */
    for (i = 0; i < BATTLE_UNITS; i++) {
        for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
            const BattleOrder *o = &plan[i][st];
            u8 tgt = 0xFF;
            if (o->kind == ORDER_FLEE) {
                tgt = (u8)i; /* cell validity only; FLEE ignores target */
            } else if (o->kind == ORDER_MOVE) {
                int nt = battle_nearest_enemy(b, i);
                if (nt >= 0)
                    tgt = (u8)nt;
            } else if (o->kind == ORDER_FIRE) {
                int t = (o->target == BATTLE_NO_TARGET)
                            ? battle_nearest_enemy(b, i) : (int)o->target;
                if (t >= 0 && t < BATTLE_UNITS)
                    tgt = (u8)t;
            }
            b->target_table[i][st] = tgt;
        }
    }

    /* Outer 0..0xB (12 passes). Guard [0x14A] (combat_active) is checked
     * per pass; when zero the pass does no work but still advances. */
    for (pass = 0; pass < 12; pass++) {
        if (!b->combat_active)
            continue;
        for (i = 0; i < BATTLE_UNITS; i++) {
            BattleUnit *u = &b->units[i];
            if (!u->alive || u->fled)
                continue;
            b->current_unit = i;
            /* Stage scan 0..0xB; a unit performs at most one action per
             * pass (or skips a dead target cell and continues scanning). */
            for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
                const BattleOrder *o = &plan[i][st];
                u8 cell = b->target_table[i][st];
                int tgt, dist;
                u8 widx;
                if (cell & 0x80)
                    continue; /* consumed / 0xFF invalid cell */
                if (o->kind == ORDER_HOLD)
                    continue;
                if (o->kind == ORDER_FLEE) {
                    u->fled = 1;
                    b->fled = 1;
                    /* 183B:06CB/06D1: a fled 14C3 result sets 3992 only
                     * when the 183B argument is > 0. */
                    if (b->setup_arg > 0u)
                        b->flag_3992 = 1u;
                    b->target_table[i][st] = (u8)(cell | 0x80);
                    break;
                }
                if (o->kind == ORDER_MOVE) {
                    tgt = battle_nearest_enemy(b, i);
                    if (tgt < 0) {
                        b->target_table[i][st] = 0xFF;
                        continue;
                    }
                    b->phase = BATTLE_MOVEMENT;
                    battle_move_toward(b, i, b->units[tgt].x,
                                       b->units[tgt].y);
                    b->target_table[i][st] = (u8)(cell | 0x80);
                    break;
                }
                if (o->kind != ORDER_FIRE) {
                    b->target_table[i][st] = 0xFF;
                    continue; /* unknown order: hold/purge */
                }
                tgt = (int)cell;
                if (tgt < 0 || tgt >= BATTLE_UNITS) {
                    b->target_table[i][st] = 0xFF;
                    continue;
                }
                if (!b->units[tgt].alive ||
                    b->units[tgt].side == u->side) {
                    /* Original 0DAF: dead/invalid target cell -> 0xFF and
                     * continue scanning stages in the same pass. */
                    b->target_table[i][st] = 0xFF;
                    continue;
                }
                widx = o->weapon_stats_idx;
                if (st == 0x0B && battle_is_mech_slot(i)) {
                    /* Stage 0xB kick/skip: both actuators +0x24/+0x25 bit3
                     * set -> weapon 0x20, else cell=0xFF and no action. */
                    if (!((u->actuators[0] & 0x08) &&
                          (u->actuators[1] & 0x08))) {
                        b->target_table[i][st] = 0xFF;
                        continue;
                    }
                    widx = 0x20;
                }
                dist = abs(b->units[tgt].x - u->x) +
                       abs(b->units[tgt].y - u->y);
                if (dist > o->range) {
                    b->phase = BATTLE_MOVEMENT;
                    battle_move_toward(b, i, b->units[tgt].x,
                                       b->units[tgt].y);
                    b->target_table[i][st] = (u8)(cell | 0x80);
                    break;
                }
                battle_fire_shot(b, i, tgt, widx, rng, weapons);
                shots++;
                b->target_table[i][st] = (u8)(cell | 0x80);
                break;
            }
        }
    }

    if (b->combat_active) {
        b->phase = BATTLE_HEAT;
        battle_dissipate_heat(b);
    }
    b->phase = BATTLE_COMPLETE;
    return shots;
}

int battle_run_round(BattleState *b, const BattleOrder orders[BATTLE_UNITS],
                     u8 rng[3], const CombatWeapon *weapons)
{
    BattleOrder plan[BATTLE_UNITS][BATTLE_TARGET_STAGES];
    int i, st;
    if (!b || !orders)
        return 0;
    for (i = 0; i < BATTLE_UNITS; i++) {
        for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
            plan[i][st].kind = ORDER_HOLD;
            plan[i][st].weapon_stats_idx = 0;
            plan[i][st].target = BATTLE_NO_TARGET;
            plan[i][st].range = 0;
        }
        plan[i][0] = orders[i];
    }
    return battle_run_round_staged(b, plan, rng, weapons);
}

void battle_round_begin(BattleState *b)
{
    int i;
    if (!b)
        return;
    /* 1AE8:0034-004C: for slot=0..0x17 clear accepted-step byte [bp-78h+slot]
     * and path cursor [562E]:[slot+0x78]. */
    for (i = 0; i < BATTLE_UNITS; i++) {
        b->units[i].path_index = 0;
        b->units[i].round_count = 0;
    }
}

void battle_consume_ammo(BattleUnit *u, int stage)
{
    if (!u || stage < 0 || stage >= 0x0B)
        return; /* 1AE8:023F/026B: stage < 0xB only */
    if (!(u->slot < 4 || (u->slot >= 12 && u->slot < 16)))
        return; /* 1AE8:0239/0265: party mechs 0-3 / enemy mechs 12-15 */
    /* 1AE8:0239-0297 verified enemy base alias: player operand is
     * C74B + slot*0x7D + stage (= C724 + slot*0x7D + 0x27 + stage);
     * enemy operand C363 + slot*0x7D + stage for slots 12-15 equals
     * C74B + (slot-8)*0x7D + stage = C724 + (slot-8)*0x7D + 0x27 + stage
     * because C363 = C74B - 8*0x7D.  Thus enemy mechs 12-15 map to story
     * slots 4-7 at +0x27+stage, exactly the staged ammo_stage[] field. */
    if (u->ammo_stage[stage] != 0xFF)
        u->ammo_stage[stage]--; /* 1AE8:0262/0294 */
}

static int battle_run_round_exec_core(BattleState *b, u8 rng[3],
                                     const CombatWeapon *weapons)
{
    int pass, i, st, shots = 0;
    for (pass = 0; pass < 12; pass++) {
        int moved_any = 0;
        if (!b->combat_active)
            continue;
        /* Movement loop (1AE8:100E-11D3), simplified occupancy blocker:
         * terrain/tile-cost/16AB adjacency and 0006 parity are OPEN. */
        for (i = 0; i < BATTLE_UNITS; i++) {
            BattleUnit *u = &b->units[i];
            u8 dxb, dyb;
            int dx, dy, br;
            u16 saved_cx, saved_cy;
            if (!u->alive || u->fled || u->path_index >= 12)
                continue;
            dxb = b->path_steps[i][u->path_index * 2];
            dyb = b->path_steps[i][u->path_index * 2 + 1];
            if (dxb == 0x02 || dyb == 0x02 || (dxb == 0 && dyb == 0))
                continue;
            dx = (int)(s8)dxb;
            dy = (int)(s8)dyb;
            saved_cx = b->cursor_x;
            saved_cy = b->cursor_y;
            b->cursor_x = (u16)u->x;
            b->cursor_y = (u16)u->y;
            battle_coord_step(&b->cursor_x, &b->cursor_y, dx, dy);
            br = battle_move_blocker_16ab(b, i, dx, dy, 1);
            if (br != 0) {
                b->cursor_x = saved_cx;
                b->cursor_y = saved_cy;
                continue;
            }
            /* 1AE8:10DE sets moved_any [bp-44h]=1 on every accepted step
             * (before the dx==0&&dy==0 animation skip at 1139). */
            moved_any = 1;
            u->x = (int)b->cursor_x;
            u->y = (int)b->cursor_y;
            b->cursor_x = saved_cx;
            b->cursor_y = saved_cy;
            u->path_index++; /* [562E]:slot+0x78 */
            if (dx != 0 || dy != 0) {
                int dir = battle_step_direction(dx, dy);
                u->round_count++; /* [bp-78h] accepted non-zero step */
                /* 1AE8:113C-1191: compare 396C to step dir; if changed choose
                 * stream idx (mech dir 0..7; infantry dir+8 8..15) and load
                 * its far pointer; call 1732 -> 409A return, 396C side-fx;
                 * copy 396C to facing 3920. */
                if (dir >= 0) {
                    if ((int)b->weapon_map[i] != dir) {
                        int sidx = dir;
                        if (!((i < 4) || (i >= 12 && i < 16)))
                            sidx += 8;
                        u->anim_ptr = (u16)(0x270 + 8 * sidx);
                    }
                    u->display_409a = battle_anim_1732(b, i);
                    b->facing[i & 0x7F] = b->weapon_map[i];
                }
            }
        }
        /* 1AE8:11DF-1286 movement presentation after each pass with any
         * accepted step while [2E3A]!=0. */
        if (moved_any)
            battle_present_movement(b);
        /* Attack stage loop (1AE8:0DDD-0F03). */
        for (i = 0; i < BATTLE_UNITS; i++) {
            BattleUnit *u = &b->units[i];
            int band;
            if (!b->combat_active)
                break; /* 1AE8:0EDE-0EEA per-unit [014A] guard */
            if (!u->alive || u->fled)
                continue;
            b->current_unit = i;
            for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
                u8 cell = b->target_table[i][st];
                int t = (int)cell;
                int widx;
                if ((i < 4 || (i >= 12 && i < 16)) &&
                    (s8)u->heat >= 0x1E)
                    t = 0xFFFF; /* 1AE8:0E1F/0E3F signed jl compare */
                if (t & 0x80)
                    continue;
                if (t < 0 || t >= BATTLE_UNITS) {
                    b->target_table[i][st] = 0xFF;
                    continue;
                }
                if (!b->units[t].alive) {
                    b->target_table[i][st] = 0xFF;
                    continue;
                }
                if (battle_is_mech_slot(i)) {
                    if (st == 0x0B) {
                        if (!((u->actuators[0] & 0x08) &&
                              (u->actuators[1] & 0x08))) {
                            b->target_table[i][st] = 0xFF;
                            continue;
                        }
                        widx = 0x20;
                    } else {
                        widx = battle_ai_pick_weapon(b, i, st);
                        if (widx == 0xFF) {
                            b->target_table[i][st] = 0xFF;
                            continue;
                        }
                    }
                } else {
                    widx = (int)u->equipped_weapon;
                }
                if (widx & 0x80)
                    continue;
                band = battle_range_band(b, i, t, widx, weapons);
                if (band >= 3)
                    continue; /* range band >=3 skips stage, cell unchanged */
                /* 1AE8:011F-01C1: 0971 direction, 17BB centers cursor on
                 * the attacker, 1BFE LoS(actor,target,tx,ty); blocked ->
                 * 0D9F restore cursor / no ammo / no fire / cell unchanged.
                 * 1BFE also runs 1314/1DF8 updating map.base. */
                {
                    u16 saved_cx = (u16)b->cursor_x;
                    u16 saved_cy = (u16)b->cursor_y;
                    int los;
                    b->cursor_x = (u16)u->x;
                    b->cursor_y = (u16)u->y;
                    los = battle_los_1bfe(b, t, (u16)b->units[t].x,
                                          (u16)b->units[t].y);
                    b->cursor_x = saved_cx;
                    b->cursor_y = saved_cy;
                    if (!los)
                        continue;
                }
                /* 1AE8:0239-0297 ammo decrement after LoS/range checks. */
                battle_consume_ammo(u, st);
                {
                    int active_at_entry = b->combat_active;
                    int was_alive = b->units[t].alive;
                    u16 pre_tx = (u16)b->units[t].x;
                    u16 pre_ty = (u16)b->units[t].y;
                    int post_x, post_y, killed;
                    BattleShot res;
                    res = battle_fire_shot_exec(b, i, t, (u8)widx, rng,
                                                weapons, (u8)band,
                                                b->units[t].round_count);
                    battle_sync_link45b6(b, i, t);
                    killed = was_alive && !b->units[t].alive;
                    post_x = b->units[t].x;
                    post_y = b->units[t].y;
                    /* 1AE8:0CD3 -> 12C7 post-shot presentation (2E3A!=0,
                     * 014A was nonzero at 12C7 entry; 1631:1F09 chain +
                     * 1AD6 0800:48B7 ANM entry draw on hit). */
                    if (active_at_entry)
                        battle_present_shot(b, i, t, killed, post_x, post_y,
                                            pre_tx, pre_ty, (u8)widx,
                                            (int)res.hit, rng);
                    /* 1AE8:1C82..1D58 room/dummy teardown runs inside
                     * 12C7 (dummy flag + E48E + target 0x0D), before the
                     * 1E28 actor 396C clear. */
                    if (active_at_entry)
                        battle_present_room_dummy(b, t);
                    /* 1AE8:1E28-1E34: after presentation (gated on
                     * [3858:2E3A]!=0; live capture had combat graphics
                     * enabled) clear actor 396C direction to 0xFF. */
                    b->weapon_map[i] = 0xFF;
                    /* 1AE8:0D09..0D76 outer post-shot 48B7 calls (after
                     * 12C7 returns; each entry = one raw draw). */
                    if (active_at_entry)
                        battle_present_post_shot(b, t, rng);
                }
                shots++;
                b->target_table[i][st] = (u8)(cell | 0x80);
                break; /* one action per unit per pass */
            }
        }
        battle_order_queue_consume(b);
    }
    if (b->combat_active) {
        b->phase = BATTLE_HEAT;
        battle_dissipate_heat(b);
    }
    b->phase = BATTLE_COMPLETE;
    return shots;
}

int battle_run_round_exec(BattleState *b, u8 rng[3], const CombatWeapon *weapons)
{
    /* 1AE8:000C with the plan/path rows already prepared (no 03AB/193B). */
    if (!b || !weapons || !rng)
        return 0;
    b->phase = BATTLE_UNIT_LOOP;
    battle_round_begin(b);
    return battle_run_round_exec_core(b, rng, weapons);
}

int battle_run_round_ai(BattleState *b, u8 rng[3], const CombatWeapon *weapons)
{
    if (!b || !weapons || !rng)
        return 0;
    b->phase = BATTLE_UNIT_LOOP;
    b->plan_source = BATTLE_PLAN_AI;
    battle_round_begin(b);
    /* 03AB tail calls 193B for each slot, so plan_unit_ex already built the
     * per-slot path rows. */
    battle_ai_plan_all_ex(b, weapons);
    return battle_run_round_exec_core(b, rng, weapons);
}


int battle_run_round_manual(BattleState *b, u8 rng[3],
                            const CombatWeapon *weapons)
{
    int i;
    if (!b || !weapons || !rng)
        return 0;
    b->phase = BATTLE_UNIT_LOOP;
    b->plan_source = BATTLE_PLAN_MANUAL;
    battle_round_begin(b);
    for (i = 0; i < BATTLE_UNITS; i++) {
        if (b->order_queue[i][0][0] != 0xFF)
            battle_build_path(b, i);
    }
    return battle_run_round_exec_core(b, rng, weapons);
}

/* 183B:0CDB..0ED2 remainder-rout check after 1AE8:000C returns (field
 * battle arg [bp+6]==0; arena/other callers skip). Returns 1 when the
 * enemy rout draw is odd ("The enemy humans have fled!") and the battle
 * ends to wrap-up, 0 to continue to the next planning/round.
 *
 * Exact path decoded 2026-12-18 (file offsets: 0x1451D 0D6D flag check,
 * 0x1453C 0D85 mech scan, 0x1457? 0DB7-0EA0 straggler branch,
 * 0x14672 0EC2 RNG call):
 *   - no active enemy slots 12..23 -> no draw, return 0;
 *   - [374C]==0 -> jump 0EF6, no draw;
 *   - enemy mech 12..15 active -> 0DDB clears [374C]=0, no 0EC2 draw
 *     (straggler-rout 0DB7-0EA0 presentation remains unmodeled);
 *   - otherwise one 19FC draw: [374C] = draw_byte & 1 (word store in
 *     original); 1 -> return 1, 0 -> continue.
 */
int battle_post_round_rout(BattleState *b, u8 rng[3])
{
    int any_enemy = 0;
    int any_enemy_mech = 0;
    int s;
    if (!b || !rng)
        return 0;
    for (s = 12; s < BATTLE_UNITS; s++) {
        if (b->units[s].alive && !b->units[s].fled) {
            any_enemy = 1;
            if (s < 16)
                any_enemy_mech = 1;
        }
    }
    if (!any_enemy)
        return 0;
    if (b->flag_374c == 0)
        return 0;
    if (any_enemy_mech) {
        /* 183B:0DDB: saving cursor precedes the flag clear; cursor itself
         * is not changed by this check in C. */
        b->flag_374c = 0;
        return 0;
    }
    {
        u8 v = battle_draw_raw(rng, BATTLE_DRAW_ROUT);
        b->flag_374c = (u8)(v & 1u);
        if (b->flag_374c != 0)
            return 1;
    }
    return 0;
}

/* --- HARNESS below: in-code self-test vectors (not ported behavior) --- */

static int bbad(const char *msg)
{
    fprintf(stderr, "selftest: battle: %s\n", msg);
    return 1;
}

/* Live vector (a) nat_r1: ML text -> record 0x10 (dmg 5, flags 1, single,
 * unhalved) -> Right Rear Torso loc10 (story 0x1B): armor[10] 20 -> 15.
 * Scripted 1-round scenario: party WASP unit 0 fires rec 0x10 at enemy
 * mech WASP unit 12 (Path B target class; enemy mech slots are 12-15
 * under the verified target-slot dispatch/mapping). Seed {24,3,2}: hitloc
 * dice 3,3 = 6 -> row 2 (link 0x11) -> 0x1B; to-hit dice 4,2 = 6 (TN 5
 * -> hit). */
static int battle_selftest_nat_r1(void)
{
    BattleState b;
    BattleOrder orders[BATTLE_UNITS];
    u8 rng[3] = { 24, 3, 2 };
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    int i, shots;
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    orders[0].kind = ORDER_FIRE;
    orders[0].weapon_stats_idx = 0x10;
    orders[0].target = 12;
    orders[0].range = 10;
    shots = battle_run_round(&b, orders, rng, combat_weapons);
    if (shots != 1)
        return bbad("nat_r1 shots");
    if (rng[0] != 17 || rng[1] != 48 || rng[2] != 35)
        return bbad("nat_r1 rng end");
    for (i = 0; i < 10; i++) {
        if (b.units[12].armor[i] != 20)
            return bbad("nat_r1 armor stray");
    }
    if (b.units[12].armor[10] != 15)
        return bbad("nat_r1 armor[10] 20->15");
    if (b.units[0].x != 0 || b.units[0].y != 0)
        return bbad("nat_r1 no step in range");
    if (!b.units[12].alive || b.kills != 0)
        return bbad("nat_r1 no kill");
    if (b.phase != BATTLE_COMPLETE)
        return bbad("nat_r1 phase");
    return 0;
}

/* Live vector (b) srm nat_r2: SRM2 text -> record 0x1D (dmg 2, flags 2,
 * 1 hit) -> loc8 (story 0x19): armor[8] 18 -> 16.
 * Seed {0,1,2} under the corrected hitloc-first order: hitloc dice 3,5
 * = 8 -> row 2 (link 0x11) -> 0x19; cluster dice 1,1 = 2 ->
 * table[7*2+2] = 1 hit x dmg 2 = 2; to-hit dice 1,5 = 6 (TN 5 -> hit).
 * Enemy mech staged at unit 12 (enemy mech slot; target 16 would be Path A
 * infantry under the v3 target-class dispatch).
 * Uses default targeting (target = NO_TARGET -> nearest enemy). */
static int battle_selftest_srm_r2(void)
{
    BattleState b;
    BattleOrder orders[BATTLE_UNITS];
    u8 rng[3] = { 0, 1, 2 };
    static const u8 ARM18[BATTLE_LOCS] =
        { 18, 18, 18, 18, 18, 18, 18, 18, 18, 18, 18 };
    int i, shots;
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "LOCUST", ARM18, ARM18,
                    0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM18, ARM18,
                    5, 0);
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    orders[0].kind = ORDER_FIRE;
    orders[0].weapon_stats_idx = 0x1D;
    orders[0].target = BATTLE_NO_TARGET;
    orders[0].range = 10;
    shots = battle_run_round(&b, orders, rng, combat_weapons);
    if (shots != 1)
        return bbad("srm_r2 shots");
    if (rng[0] != 252 || rng[1] != 64 || rng[2] != 128)
        return bbad("srm_r2 rng end");
    for (i = 0; i < BATTLE_LOCS; i++) {
        if (i == 8)
            continue;
        if (b.units[12].armor[i] != 18)
            return bbad("srm_r2 armor stray");
    }
    if (b.units[12].armor[8] != 16)
        return bbad("srm_r2 armor[8] 18->16");
    if (!b.units[12].alive)
        return bbad("srm_r2 no kill");
    return 0;
}

/* Live vector (c) E4 elude: post-elude story armor identical to pre-elude
 * (no template restore); victory runs A7 pool repair (staged wreck pool
 * fills max; max-Tech holder 0 skips scrap). */
static int battle_selftest_elude(void)
{
    BattleState b;
    static const u8 ARM[BATTLE_LOCS] =
        { 9, 13, 15, 20, 18, 11, 18, 8, 12, 8, 11 };
    static const u8 MAX[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    u8 rng[3] = { 0, 0, 0 };
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM, MAX, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", MAX, MAX, 5, 0);
    memset(b.units[0].structure, 3, BATTLE_STRUCT);
    /* A7: repair needs marked wrecks (pool) and Tech; max-Tech holder 0
     * skips the scrap path (holder==0 quirk). */
    b.units[12].marker_393c = 1;
    b.infantry_records[0][0] = 0;    /* occupied C614 record */
    b.infantry_records[0][0x09] = 4; /* max Tech 4: structure gate */
    battle_wrap_up(&b, OUTCOME_ELUDE, rng);
    if (memcmp(b.units[0].armor, ARM, BATTLE_LOCS) != 0)
        return bbad("elude skips wrap-up");
    if (b.units[0].structure[0] != 3)
        return bbad("elude skips structure wrap-up");
    battle_wrap_up(&b, OUTCOME_VICTORY, rng);
    if (memcmp(b.units[0].armor, MAX, BATTLE_LOCS) != 0)
        return bbad("victory restores from max");
    if (b.units[0].structure[0] != BATTLE_DEFAULT_STRUCTURE)
        return bbad("victory restores structure from max");
    return 0;
}

static int battle_selftest_setup_move_kill(void)
{
    BattleState b;
    BattleOrder orders[BATTLE_UNITS];
    u8 story[8 * BATTLE_STORY_STRIDE];
    u8 rng[3] = { 24, 3, 2 };
    static const u8 ARM[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    int i;
    /* Story mapping: slots 0,1 occupied + 4,5 occupied, rest empty. */
    memset(story, 0xFF, sizeof story);
    story[0 * BATTLE_STORY_STRIDE] = 'W';
    story[1 * BATTLE_STORY_STRIDE] = 'C';
    story[4 * BATTLE_STORY_STRIDE] = 'L';
    story[5 * BATTLE_STORY_STRIDE] = 'S';
    for (i = 0; i < 8; i++) {
        if (story[i * BATTLE_STORY_STRIDE] == 0xFF)
            continue;
        memset(story + (size_t)i * BATTLE_STORY_STRIDE + 0x11, 20,
               BATTLE_LOCS);
        memset(story + (size_t)i * BATTLE_STORY_STRIDE + 0x56, 20,
               BATTLE_LOCS);
        memset(story + (size_t)i * BATTLE_STORY_STRIDE + 0x1C, 12,
               BATTLE_STRUCT);
        memset(story + (size_t)i * BATTLE_STORY_STRIDE + 0x61, 14,
               BATTLE_STRUCT);
        story[i * BATTLE_STORY_STRIDE + 0x10] = 55;
    }
    battle_setup_story(&b, story, BATTLE_STORY_STRIDE);
    if (!b.units[0].alive || !b.units[1].alive)
        return bbad("setup party lanes");
    if (!b.units[12].alive || !b.units[13].alive)
        return bbad("setup enemy lanes");
    if (b.units[0].side != SIDE_PARTY || b.units[12].side != SIDE_ENEMY)
        return bbad("setup sides");
    if (b.units[2].alive || b.units[16].alive || b.units[14].alive)
        return bbad("setup empty slots dead");
    if (b.units[0].armor[10] != 20 || b.units[13].maxarmor[0] != 20)
        return bbad("setup armor copy");
    if (b.units[0].structure[7] != 12 || b.units[13].structure[0] != 12)
        return bbad("setup structure copy");
    if (b.units[0].max_structure[7] != 14 ||
        b.units[13].max_structure[0] != 14)
        return bbad("setup max structure copy");
    if (b.units[0].tonnage != 55 || b.units[13].tonnage != 55)
        return bbad("setup tonnage copy");
    /* Movement: MOVE steps one 8-dir tile toward nearest enemy. */
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    b.units[0].x = 0;
    b.units[0].y = 0;
    b.units[12].x = 5;
    b.units[12].y = 3;
    b.units[1].x = 9; /* park non-combatants far: nearest of 0 must be 12 */
    b.units[1].y = 9;
    b.units[13].x = 9;
    b.units[13].y = 8;
    orders[0].kind = ORDER_MOVE;
    if (battle_run_round(&b, orders, rng, combat_weapons) != 0)
        return bbad("move no shots");
    if (b.units[0].x != 1 || b.units[0].y != 1)
        return bbad("move sign step");
    /* Out-of-range FIRE steps instead of shooting. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM, ARM, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM, ARM, 5, 0);
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    orders[0].kind = ORDER_FIRE;
    orders[0].weapon_stats_idx = 0x10;
    orders[0].target = 12;
    orders[0].range = 2;
    rng[0] = 24;
    rng[1] = 3;
    rng[2] = 2;
    if (battle_run_round(&b, orders, rng, combat_weapons) != 0)
        return bbad("oor no shots");
    if (b.units[0].x != 1 || b.units[12].armor[10] != 20)
        return bbad("oor step no fire");
    if (rng[0] != 24 || rng[1] != 3 || rng[2] != 2)
        return bbad("oor no draws");
    /* Kill marking v3: armor-only strip does NOT kill; zero structure
     * does; the Head/CT kill flag does. */
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM, ARM, 5,
                    0);
    memset(b.units[12].armor, 0, BATTLE_LOCS);
    b.current_unit = 0;
    battle_mark_kill_if_stripped(&b, 12, 0);
    if (!b.units[12].alive || b.kills != 0)
        return bbad("kill armor-only survives");
    memset(b.units[12].structure, 0, BATTLE_STRUCT);
    battle_mark_kill_if_stripped(&b, 12, 0);
    if (b.units[12].alive || b.kills != 1)
        return bbad("kill structure strip");
    if (b.last_killer != 0 || b.last_victim != 12)
        return bbad("kill chain");
    /* Double kill is a no-op; kill_flag kills with live structure. */
    battle_mark_kill_if_stripped(&b, 12, 0);
    if (b.kills != 1)
        return bbad("kill double bump");
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM, ARM, 5,
                    0);
    b.current_unit = 3;
    battle_mark_kill_if_stripped(&b, 12, 1);
    if (b.units[12].alive || b.kills != 1)
        return bbad("kill flag");
    if (b.last_killer != 3 || b.last_victim != 12)
        return bbad("kill flag chain");
    return 0;
}

/* (V1, the killer gate) dr1 5-shot direct sequence, verified live
 * 2026-12-14 (supersedes everything older). Seed {8,198,28}, attacker
 * slot 12 (091D path), target slot 0 (armor all 20), weapons in order
 * [0x17,0x07,0x05,0x17,0x10], TN 8 each (action 2, skill 0, move_mode
 * 0xFF, heat/story/scratch 0; exits ignore TN).
 * The seed's eight 2D6 sums are [4,4,7,7,10,9,2,9] (17 raw draws, one
 * rejection in the third 2D6): shot 1 (0x17 MG-mech, flag 0x01) hitloc
 * 4 / to-hit 4 -> 4<8 MISS; shots 2-3 (Rifle 0x07 / Crossbow 0x05,
 * flag 0x81) hitloc 7,7 -> 0x80 EXIT (no to-hit); shot 4 (0x17) hitloc
 * 10 -> row R1 -> 0x11 (idx0), to-hit 9>=8 HIT, dmg 2 -> armor[0]
 * 20->18; shot 5 (0x10 ML, flag 0x01) hitloc 2 -> R1 -> 0x15 (idx4),
 * to-hit 9>=8 HIT, dmg 5 -> armor[4] 20->15.
 * NOTE on the brief's wording: it says "shot 1 lands idx0 ... and shot
 * 4 lands idx4", but with TN 8 shot 1 (to-hit 4) MUST miss — and the
 * brief's own "any TN1>=5 works" pins exactly that (any TN>=5 keeps
 * shot 1 missing). The shot numbering in the brief is off by comment;
 * the hard assertions (armor idx0=18 from MG dmg2 / idx4=15 from ML
 * dmg5, only those differ; rng {106,65,160}; TN parenthetical) are
 * satisfied here by shots 4+5 hitting. This comment surfaces the slip;
 * the assertions below are the byte-exact substance.
 * Assert: EXACT final armor, EXACT rng end {106,65,160} (17 draws — any
 * extra/missing draw breaks it), hit/exit flags [miss,exit,exit,hit,
 * hit], 091D path, TN 8 on every shot (exits compute it draw-free).
 * Perturbation twin: flip weapon[1] 0x07->0x10 (exit -> direct: +1
 * 2D6, shifts everything downstream) -> rng end AND armor must BOTH
 * change. HARNESS. */
static int battle_selftest_v1_dr1(void)
{
    BattleState b;
    u8 rng[3] = { 8, 198, 28 };
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    static const u8 WANT[BATTLE_LOCS] =
        { 18, 20, 20, 20, 15, 20, 20, 20, 20, 20, 20 };
    static const u8 WEAPONS[5] = { 0x17, 0x07, 0x05, 0x17, 0x10 };
    static const int WANT_HIT[5] = { 0, 0, 0, 1, 1 };
    static const int WANT_EXIT[5] = { 0, 1, 1, 0, 0 };
    BattleShot s;
    int i;
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    /* TN 8 staging: action 2 -> base 8; skill 0 -> +0; move_mode 0xFF ->
     * (s8)-1+1 = +0; heat/story/scratch 0 (slot 12 in scope, adds 0). */
    b.units[12].action = 2;
    b.units[12].skill = 0;
    b.units[12].move_mode = 0xFF;
    b.units[12].heat = 0;
    b.units[12].story_byte = 0;
    /* Hitloc row R1 staging: link 0x12, base 0x11 -> row 1 via
     * combat_link_row (R1[10]=0x11 idx0 for shot-4 sum 10;
     * R1[2]=0x15 idx4 for shot-5 sum 2). */
    b.units[0].link = 0x12;
    b.units[0].link_base = 0x11;
    b.units[0].link_fallback = 0x15;
    for (i = 0; i < 5; i++) {
        s = battle_fire_shot(&b, 12, 0, WEAPONS[i], rng, combat_weapons);
        if (s.hit != WANT_HIT[i] || s.exited != WANT_EXIT[i])
            return bbad("v1 hit/exit flags");
        if (!s.path_b)
            return bbad("v1 path B");
        if (s.tn != 8)
            return bbad("v1 tn staged 8");
        if (s.crit_calls != 0 || s.crit_site1 != 0 || s.crit_site2 != 0)
            return bbad("v1 armor hits no crit rolls");
    }
    if (rng[0] != 106 || rng[1] != 65 || rng[2] != 160)
        return bbad("v1 rng end");
    if (memcmp(b.units[0].armor, WANT, BATTLE_LOCS) != 0)
        return bbad("v1 armor");
    /* Anti-tautology perturbation twin: weapon[1] exit -> direct. */
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 2;
    b.units[12].move_mode = 0xFF;
    b.units[0].link = 0x12;
    b.units[0].link_base = 0x11;
    b.units[0].link_fallback = 0x15;
    rng[0] = 8;
    rng[1] = 198;
    rng[2] = 28;
    for (i = 0; i < 5; i++) {
        u8 wx = (i == 1) ? 0x10 : WEAPONS[i];
        s = battle_fire_shot(&b, 12, 0, wx, rng, combat_weapons);
    }
    (void)s;
    if (rng[0] == 106 && rng[1] == 65 && rng[2] == 160)
        return bbad("v1 perturb rng moved");
    if (memcmp(b.units[0].armor, WANT, BATTLE_LOCS) == 0)
        return bbad("v1 perturb armor moved");
    return 0;
}

/* (V2) 0x80-exit: attacker 12 (091D), Rifle record 0x07 (flag 0x81).
 * Seed {4,3,2}: exactly one hitloc 2D6 consumed (dice 5,6 = 11, 2 raw
 * draws — counted by hand from the roller) -> rng end {129,12,9};
 * flag bit 7 SET -> silent exit before the to-hit roll (original
 * 0A03/0A05 jmp 0CD3): armor untouched, no TN dice, no cluster dice,
 * no damage. Perturbation twin: weapon 0x10 (flag 0x01 direct) -> exit
 * clears, one more 2D6 consumed (rng {160,48,36}), proving the gate
 * (and the mask fix: 0x10 is direct, never cluster). HARNESS. */
static int battle_selftest_v2_exit(void)
{
    BattleState b;
    u8 rng[3] = { 4, 3, 2 };
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleShot s;
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 2;
    b.units[12].move_mode = 0xFF;
    s = battle_fire_shot(&b, 12, 0, 0x07, rng, combat_weapons);
    if (!s.exited || s.hit || s.damage || s.tail_fired)
        return bbad("v2 silent exit");
    if (!s.path_b)
        return bbad("v2 091d path");
    if (s.tn != 8)
        return bbad("v2 tn staged 8");
    if (s.d_tn[0] || s.d_tn[1] || s.d_clu[0] || s.d_clu[1])
        return bbad("v2 no tn/cluster dice");
    if (s.d_hit[0] != 5 || s.d_hit[1] != 6)
        return bbad("v2 hitloc dice");
    if (rng[0] != 129 || rng[1] != 12 || rng[2] != 9)
        return bbad("v2 rng end");
    if (memcmp(b.units[0].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("v2 armor untouched");
    /* Perturbation twin: direct record proceeds past the gate. */
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 2;
    b.units[12].move_mode = 0xFF;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    if (s.exited)
        return bbad("v2 perturb gate cleared");
    if (rng[0] != 160 || rng[1] != 48 || rng[2] != 36)
        return bbad("v2 perturb rng end");
    return 0;
}

/* (V3) Kick: weapon record 0x20 (flag 0x01, kick), attacker 12 (091D).
 * Seed {4,3,2}: hitloc 2D6 (dice 5,6 = 11 -> row R1 -> 0x11, then
 * overridden) + exactly 1 raw (88 -> 88&8==8 ->
 * combat_kick_window[8] = 0x18) + kick idiv-5 quotient (defender link
 * 0x12 / 5 = 3; OPEN dividend note in battle.h) + to-hit 2D6 (dice
 * 1,1 = 2 < TN 9 -> MISS): exact rng end {208,96,72} (5 raw draws),
 * armor untouched (kick record dmg is 0, and a miss besides).
 * TN kick shape: 3 + pop(0)+pop(0) = 9 + skill 0 + move_mode 0 = 9.
 * Perturbation twin: weapon 0x10 (non-kick) -> no raw
 * (rng {160,48,36}), no override (hitloc stays table 0x11),
 * kick_quot 0. HARNESS. */
static int battle_selftest_v3_kick(void)
{
    BattleState b;
    u8 rng[3] = { 4, 3, 2 };
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleShot s;
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 2; /* ignored for kick; TN = 3+3+3+0+0 = 9 */
    b.units[12].skill = 0;
    b.units[12].move_mode = 0xFF;
    b.units[0].link = 0x12;
    b.units[0].link_base = 0x11;
    b.units[0].link_fallback = 0x15;
    s = battle_fire_shot(&b, 12, 0, 0x20, rng, combat_weapons);
    if (!s.path_b || s.exited || s.tail_fired)
        return bbad("v3 path/exit/tail");
    if (s.tn != 9)
        return bbad("v3 tn kick 9");
    if (s.d_hit[0] != 5 || s.d_hit[1] != 6)
        return bbad("v3 hitloc dice");
    if (s.kick_raw != 88 || s.kick_quot != 3)
        return bbad("v3 raw+quotient");
    if (s.hitloc != 0x18)
        return bbad("v3 override 0x18");
    if (s.hit || s.damage)
        return bbad("v3 miss no damage");
    if (s.d_tn[0] != 1 || s.d_tn[1] != 1)
        return bbad("v3 to-hit dice");
    if (rng[0] != 208 || rng[1] != 96 || rng[2] != 72)
        return bbad("v3 rng end");
    if (memcmp(b.units[0].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("v3 armor untouched");
    /* Perturbation twin: non-kick record draws no raw, no override. */
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 2;
    b.units[12].move_mode = 0xFF;
    b.units[0].link = 0x12;
    b.units[0].link_base = 0x11;
    b.units[0].link_fallback = 0x15;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    if (s.kick_raw || s.kick_quot)
        return bbad("v3 perturb no kick fields");
    if (s.hitloc != 0x11)
        return bbad("v3 perturb table hitloc");
    if (rng[0] != 160 || rng[1] != 48 || rng[2] != 36)
        return bbad("v3 perturb rng end");
    return 0;
}

/* (V4) Tail gate: same shot twice — ML 0x10 (IN the weapon set), seed
 * {4,3,2}, TN 8, to-hit dice 1,1 = 2 -> forced MISS every time.
 * Gate uses target [0x32AE] (heat_vis != 0) and [0x3750] (heat_range
 * 0x10..0x3F) per 1465:0A64. Off (heat_vis=0): no extra dice, exact rng
 * end {160,48,36} (hitloc + to-hit 2D6s only). On (heat_vis=4, range
 * 0x20): exactly one extra tail 2D6 (dice 1,1) -> exact rng end
 * {232,192,144}; target mech heat_vis>>3=0 so TN stays 8.
 * Twins: heat_vis=0 == off; weapon 0x17 (MG-mech, NOT in the set) with
 * gate all-set -> no tail; range 0x0F/0x40 -> no tail. HARNESS. */
static int battle_selftest_v4_tail(void)
{
    BattleState b;
    u8 rng[3] = { 4, 3, 2 };
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleShot s;
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 2;
    b.units[12].move_mode = 0xFF;
    b.units[0].link = 0x12;
    b.units[0].link_base = 0x11;
    b.units[0].link_fallback = 0x15;
    /* Gated-off (target heat_vis=0): miss consumes hitloc + to-hit only. */
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    if (s.hit || s.tail_fired || s.exited)
        return bbad("v4 off miss no tail");
    if (rng[0] != 160 || rng[1] != 48 || rng[2] != 36)
        return bbad("v4 off rng end");
    if (memcmp(b.units[0].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("v4 off armor");
    /* Gated-on: exactly one extra tail 2D6. */
    b.units[0].heat_vis = 4;
    b.units[0].heat_range = 0x20;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    if (s.hit || !s.tail_fired)
        return bbad("v4 on miss + tail");
    if (s.d_tail[0] != 1 || s.d_tail[1] != 1)
        return bbad("v4 on tail dice");
    if (rng[0] != 232 || rng[1] != 192 || rng[2] != 144)
        return bbad("v4 on rng end");
    if (memcmp(b.units[0].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("v4 on armor");
    /* Zeroed vis behaves as off (pins target [0x32AE] condition). */
    b.units[0].heat_vis = 0;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    if (s.tail_fired)
        return bbad("v4 zero gate no tail");
    if (rng[0] != 160 || rng[1] != 48 || rng[2] != 36)
        return bbad("v4 zero gate rng end");
    /* Out-of-set weapon (0x17 MG-mech) with gate all-set: no tail. */
    b.units[0].heat_vis = 4;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x17, rng, combat_weapons);
    if (s.tail_fired)
        return bbad("v4 MG never tails");
    if (rng[0] != 160 || rng[1] != 48 || rng[2] != 36)
        return bbad("v4 MG rng end");
    if (memcmp(b.units[0].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("v4 MG armor");
    /* Range bounds: 0x0F and 0x40 are outside 0x10..0x3F. */
    b.units[0].heat_range = 0x0F;
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    if (s.tail_fired)
        return bbad("v4 range 0x0F no tail");
    b.units[0].heat_range = 0x40;
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    if (s.tail_fired)
        return bbad("v4 range 0x40 no tail");
    return 0;
}

/* (V5) Path A (anti-infantry) v3: target slot 16 (16-23 -> Path A, record
 * index 16-8 = 8), weapon 0x10 (flag 0x01 -> fixed pool 0x7F), seed
 * {4,3,2}, TN 8 (attacker 0 action 2, move_mode 0xFF). Exactly one confirm
 * 2D6 consumed (dice 5,6 = 11 -> rng {129,12,9}; NO hitloc dice — d_hit
 * stays zero; 0781-07D6 19F3-loop runs zero draws) -> hit. §23.2b with
 * record8 armor=10 health=20: weak armor (10 < 127/2) absorbs/shatters
 * (pool 127-10=117, arm=0); health 20 <= 117 -> 0 -> target killed,
 * record armor/health zero, mech armor untouched.
 * Twins: miss (target infantry heat_vis=20 -> >>1=10, TN 18, same
 * dice/rng, records untouched);
 * strong armor (arm=100 >= 63 -> pool halves 63, arm=37, hp 100-63=37);
 * record-index mapping (target 5 -> record 1, record 8 stays staged);
 * bit-7 personal rifle (0x07 dmg 35=0x23, flags 0x81): pre-roll pool
 * BEFORE confirm: 2 pool dice (2,1) + low nibble 3 = pool 6, then confirm
 * d6 (2,6)=8 >= TN8 hit, 1 pass -> hp 10 -> 4, NO 0x80 exit, rng end
 * {53,8,33}; miss twin seed {4,3,2}: pool dice (5,6) still consumed, then
 * confirm d6 (1,1)=2 miss, record untouched, rng end {160,48,36}.
 * HARNESS. */
static int battle_selftest_v5_path_a(void)
{
    BattleState b;
    u8 rng[3] = { 4, 3, 2 };
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleShot s;
    /*
     * NOTE: record 8 armor/health = 10/20, pool 0x7F -> dead.
     */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.infantry_records[8][0x0E] = 10;
    b.infantry_records[8][0x0F] = 20;
    s = battle_fire_shot(&b, 0, 16, 0x10, rng, combat_weapons);
    if (s.path_b || s.exited || s.tail_fired)
        return bbad("v5 path A");
    if (s.tn != 8)
        return bbad("v5 tn staged 8");
    if (s.d_tn[0] != 5 || s.d_tn[1] != 6)
        return bbad("v5 confirm dice");
    if (s.d_hit[0] || s.d_hit[1] || s.d_clu[0] || s.d_clu[1])
        return bbad("v5 no hitloc/cluster dice");
    if (rng[0] != 129 || rng[1] != 12 || rng[2] != 9)
        return bbad("v5 rng end");
    if (!s.hit || s.hitloc != 0 || s.damage != 0x7F || !s.killed)
        return bbad("v5 hit pool/kill");
    if (b.infantry_records[8][0x0E] != 0 ||
        b.infantry_records[8][0x0F] != 0)
        return bbad("v5 record zeroed");
    if (b.units[16].alive || b.kills != 1)
        return bbad("v5 target dead");
    if (memcmp(b.units[16].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("v5 mech armor untouched");
    /* Miss twin: same dice, same rng end, no damage. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.units[16].heat_vis = 20; /* TN term 20>>1=10 -> TN 18: 11<18 miss */
    b.infantry_records[8][0x0E] = 10;
    b.infantry_records[8][0x0F] = 20;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 0, 16, 0x10, rng, combat_weapons);
    if (s.hit || s.damage)
        return bbad("v5 miss twin");
    if (rng[0] != 129 || rng[1] != 12 || rng[2] != 9)
        return bbad("v5 miss rng end");
    if (b.infantry_records[8][0x0E] != 10 ||
        b.infantry_records[8][0x0F] != 20 || !b.units[16].alive)
        return bbad("v5 miss record");
    /* Strong armor twin: pool halved, armor reduced, health survives. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.infantry_records[8][0x0E] = 100;
    b.infantry_records[8][0x0F] = 100;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 0, 16, 0x10, rng, combat_weapons);
    if (!s.hit || s.damage != 0x7F || s.killed)
        return bbad("v5 strong armor pool");
    if (b.infantry_records[8][0x0E] != 37 ||
        b.infantry_records[8][0x0F] != 37)
        return bbad("v5 strong armor values");
    if (!b.units[16].alive)
        return bbad("v5 strong survives");
    /* Slot -> record mapping twin: target 5 -> record 1. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 5, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.infantry_records[1][0x0E] = 10;
    b.infantry_records[1][0x0F] = 20;
    b.infantry_records[8][0x0E] = 77;
    b.infantry_records[8][0x0F] = 88;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 0, 5, 0x10, rng, combat_weapons);
    if (!s.hit || b.infantry_records[1][0x0F] != 0)
        return bbad("v5 slot5 record1");
    if (b.infantry_records[8][0x0E] != 77 ||
        b.infantry_records[8][0x0F] != 88)
        return bbad("v5 record8 stray");
    /* Bit-7 personal rifle: pre-roll pool BEFORE confirm. Seed {8,1,8}:
     * pool dice 2,1 + low nibble 3 = 6; confirm d6 2,6 = 8 >= TN8 hit;
     * pass count = flags&0x7F = 1 -> hp 10 -> 4. Path A has no 0x80
     * silent exit. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.infantry_records[8][0x0E] = 0;
    b.infantry_records[8][0x0F] = 10;
    rng[0] = 8;
    rng[1] = 1;
    rng[2] = 8;
    s = battle_fire_shot(&b, 0, 16, 0x07, rng, combat_weapons);
    if (s.exited || !s.hit || s.damage != 6 || s.inf_dice != 2)
        return bbad("v5 rifle pool");
    if (s.d_inf[0] != 2 || s.d_inf[1] != 1)
        return bbad("v5 rifle pool dice");
    if (s.d_tn[0] != 2 || s.d_tn[1] != 6)
        return bbad("v5 rifle confirm dice after pool");
    if (b.infantry_records[8][0x0F] != 4)
        return bbad("v5 rifle hp 10->4");
    if (rng[0] != 53 || rng[1] != 8 || rng[2] != 33)
        return bbad("v5 rifle rng end");
    /* Miss twin: pool dice (5,6) are STILL consumed before confirm d6
     * (1,1)=2 < TN8; pool 14 ignored, record untouched. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.infantry_records[8][0x0E] = 0;
    b.infantry_records[8][0x0F] = 10;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 0, 16, 0x07, rng, combat_weapons);
    if (s.hit || s.damage || s.inf_dice != 2)
        return bbad("v5 rifle miss consumes pool dice");
    if (s.d_inf[0] != 5 || s.d_inf[1] != 6)
        return bbad("v5 rifle miss pool dice");
    if (s.d_tn[0] != 1 || s.d_tn[1] != 1)
        return bbad("v5 rifle miss confirm dice");
    if (b.infantry_records[8][0x0E] != 0 ||
        b.infantry_records[8][0x0F] != 10 || !b.units[16].alive)
        return bbad("v5 rifle miss record untouched");
    if (rng[0] != 160 || rng[1] != 48 || rng[2] != 36)
        return bbad("v5 rifle miss rng end");
    return 0;
}

/* (V6) Dispatch is by TARGET slot class, not attacker slot (memory-map
 * §33.1 step 2). Vectors:
 *   - attacker 5 (non-mech slot) -> target 0 (mech): Path B (hitloc 2D6
 *     consumed, d_hit=(5,5), hitloc 0x11, to-hit (3,2)=5>=TN4, ML pool 5
 *     reduces armor[0] 20->15).
 *   - attacker 0 (mech slot) -> target 16 (infantry): Path A (no hitloc
 *     dice, confirm (5,6)=11>=TN8, record8 zeroed/killed, mech arrays
 *     untouched). HARNESS. */
static int battle_selftest_v6_dispatch(void)
{
    BattleState b;
    u8 rng[3] = { 16, 2, 0 };
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleShot s;
    battle_init(&b);
    battle_add_unit(&b, 5, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[5].action = 0;
    b.units[5].move_mode = 0xFF; /* TN 4 */
    s = battle_fire_shot(&b, 5, 0, 0x10, rng, combat_weapons);
    if (!s.path_b || !s.hit || s.hitloc != 0x11)
        return bbad("v6 attacker5->target0 path B");
    if (s.d_hit[0] != 5 || s.d_hit[1] != 5)
        return bbad("v6 path B hitloc dice");
    if (s.d_tn[0] != 3 || s.d_tn[1] != 2)
        return bbad("v6 path B to-hit dice");
    if (s.tn != 4 || s.damage != 5 || s.crit_calls != 0)
        return bbad("v6 path B tn/dmg");
    if (b.units[0].armor[0] != 15 || b.units[0].structure[0] != 10)
        return bbad("v6 path B armor write");
    if (rng[0] != 177 || rng[1] != 32 || rng[2] != 1)
        return bbad("v6 path B rng end");
    /* Attacker 0 -> target 16: Path A. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF; /* TN 8 */
    b.infantry_records[8][0x0E] = 10;
    b.infantry_records[8][0x0F] = 20;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 0, 16, 0x10, rng, combat_weapons);
    if (s.path_b || s.d_hit[0] || s.d_hit[1])
        return bbad("v6 attacker0->target16 path A");
    if (!s.hit || s.d_tn[0] != 5 || s.d_tn[1] != 6)
        return bbad("v6 path A confirm");
    if (b.units[16].alive || b.infantry_records[8][0x0F] != 0)
        return bbad("v6 path A kill");
    if (memcmp(b.units[16].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("v6 path A mech untouched");
    if (rng[0] != 129 || rng[1] != 12 || rng[2] != 9)
        return bbad("v6 path A rng end");
    return 0;
}

/* (V7) Path B damage-transfer chain + crit hooks + kill rules.
 * (a) Chain: hitloc 0x11 (armor idx0), pool 5 (ML). armor[0]=2,
 *     armor[1]=1, structure[0]=1, structure[1]=2:
 *     armor0 5>2 -> 0 rem3 -> 0x1C struct0 (crit site2, dice 1,5) pool3>1
 *     -> 0 rem2 struct0=0 -> 0x12 armor1 (5>1) -> rem1 armor1=0 ->
 *     0x1D struct1 pool1<=2 -> struct1=1 rem0 (crit site1, dice 4,6).
 *     crit_calls 2 (site1=1, site2=1), rng end {53,0,35}, alive.
 * (b) Head kill flag: hitloc 0x14 (row2 sum12 -> armor idx3), armor[3]=1,
 *     structure[3]=1 -> Route-B 0x14 -> 0x1F: struct3=0, crit site2
 *     (dice 2,1), kill_flag -> killed/alive=0, rng end {64,192,50}.
 * (c) All-structure-zero kill via main path: hitloc 0x11, armor[0]=0,
 *     structure[0]=5 (all other structure zero), pool5<=cur -> struct0=0,
 *     crit site1 (dice 1,5) -> all structure zero -> killed, rng end
 *     {172,128,4}. HARNESS. */
static int battle_selftest_v7_transfer(void)
{
    BattleState b;
    u8 rng[3];
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleShot s;
    /* (a) armor -> structure -> adjacent armor -> adjacent structure. */
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 0;
    b.units[12].move_mode = 0xFF; /* TN 4 */
    b.units[0].armor[0] = 2;
    b.units[0].armor[1] = 1;
    b.units[0].structure[0] = 1;
    b.units[0].structure[1] = 2;
    rng[0] = 16;
    rng[1] = 2;
    rng[2] = 0;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    if (!s.hit || s.hitloc != 0x11 || s.damage != 5)
        return bbad("v7a hit");
    if (s.crit_calls != 2 || s.crit_site1 != 1 || s.crit_site2 != 1)
        return bbad("v7a crit accounting");
    if (s.crit_dice[0][0] != 1 || s.crit_dice[0][1] != 5 ||
        s.crit_dice[1][0] != 4 || s.crit_dice[1][1] != 6)
        return bbad("v7a crit dice");
    if (b.units[0].armor[0] != 0 || b.units[0].armor[1] != 0)
        return bbad("v7a armor chain");
    if (b.units[0].armor[2] != 20 || b.units[0].armor[10] != 20)
        return bbad("v7a armor stray");
    if (b.units[0].structure[0] != 0 || b.units[0].structure[1] != 1)
        return bbad("v7a structure chain");
    if (b.units[0].structure[2] != 10 || b.units[0].alive != 1)
        return bbad("v7a survives");
    if (rng[0] != 53 || rng[1] != 0 || rng[2] != 35)
        return bbad("v7a rng end");
    /* (b) Head 0x1F Route-B kill flag. */
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 0;
    b.units[12].move_mode = 0xFF; /* TN 4 */
    b.units[0].armor[3] = 1;
    b.units[0].structure[3] = 1;
    rng[0] = 38;
    rng[1] = 3;
    rng[2] = 0;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    if (!s.hit || s.hitloc != 0x14)
        return bbad("v7b hitloc 0x14");
    if (s.crit_calls != 1 || s.crit_site2 != 1 || s.crit_site1 != 0)
        return bbad("v7b crit site2");
    if (s.crit_dice[0][0] != 2 || s.crit_dice[0][1] != 1)
        return bbad("v7b crit dice");
    if (!s.killed || b.units[0].alive || b.kills != 1)
        return bbad("v7b kill flag");
    if (b.units[0].armor[3] != 0 || b.units[0].structure[3] != 0 ||
        b.units[0].structure[0] != 10)
        return bbad("v7b writes");
    if (rng[0] != 64 || rng[1] != 192 || rng[2] != 50)
        return bbad("v7b rng end");
    /* (c) Main-path exact structure depletion -> all-structure-zero kill. */
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 0;
    b.units[12].move_mode = 0xFF; /* TN 4 */
    memset(b.units[0].structure, 0, BATTLE_STRUCT);
    b.units[0].structure[0] = 5;
    b.units[0].armor[0] = 0;
    rng[0] = 16;
    rng[1] = 2;
    rng[2] = 0;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    if (!s.hit || s.crit_calls != 1 || s.crit_site1 != 1 ||
        s.crit_site2 != 0)
        return bbad("v7c crit site1");
    if (s.crit_dice[0][0] != 1 || s.crit_dice[0][1] != 5)
        return bbad("v7c crit dice");
    if (b.units[0].structure[0] != 0 || !s.killed || b.units[0].alive)
        return bbad("v7c structure-zero kill");
    if (rng[0] != 172 || rng[1] != 128 || rng[2] != 4)
        return bbad("v7c rng end");
    return 0;
}

/* (V8) Kick damage pool = attacker tonnage / 5 (memory-map §27.1:
 * 1000:4F10-4F55 reads the acting mech's +0x10 tonnage, idiv 5, writes
 * the kick record damage byte). Attacker 12 tonnage 55, target 0 tonnage
 * 99 (must not be used), weapon 0x20, seed {8,1,2}: hitloc (2,1)=3 ->
 * 0x16, raw 136 -> override 0x18 (armor idx7), to-hit (5,4)=9 >= TN 9
 * hit, pool = 55/5 = 11 -> armor[7] 20->9, no crit draw, rng end
 * {106,129,16}. Twin: tonnage 20 -> pool 4 -> armor[7] 20->16, same rng
 * end. HARNESS. */
static int battle_selftest_v8_kick_damage(void)
{
    BattleState b;
    u8 rng[3] = { 8, 1, 2 };
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleShot s;
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].move_mode = 0xFF;
    b.units[12].tonnage = 55;
    b.units[0].tonnage = 99;
    s = battle_fire_shot(&b, 12, 0, 0x20, rng, combat_weapons);
    if (!s.path_b || !s.hit || s.hitloc != 0x18 || s.damage != 11)
        return bbad("v8 kick pool/dmg");
    if (s.tn != 9 || s.kick_raw != 136 || s.kick_quot != 3)
        return bbad("v8 kick fields");
    if (s.crit_calls != 0)
        return bbad("v8 kick no crit");
    if (b.units[0].armor[7] != 9 || b.units[0].armor[6] != 20)
        return bbad("v8 kick armor");
    if (b.units[0].structure[7] != 10 || !b.units[0].alive)
        return bbad("v8 kick structure");
    if (rng[0] != 106 || rng[1] != 129 || rng[2] != 16)
        return bbad("v8 kick rng end");
    /* Perturbation twin: tonnage 20 -> pool 4, same draw count. */
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].move_mode = 0xFF;
    b.units[12].tonnage = 20;
    rng[0] = 8;
    rng[1] = 1;
    rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x20, rng, combat_weapons);
    if (!s.hit || s.damage != 4 || b.units[0].armor[7] != 16)
        return bbad("v8 kick perturb pool");
    if (rng[0] != 106 || rng[1] != 129 || rng[2] != 16)
        return bbad("v8 kick perturb rng");
    return 0;
}

/* (V9) Path A extras: slot >=16 record index = slot-8 (target 23 ->
 * record 15), fixed pool 0x7F kill; the "ensure >=1" clamp with synthetic
 * flag-0x81 record dmg 0 (count 0, low nibble 0 -> pool 1, 1 pass), and
 * the zero-pass twin flag 0x80 (pool computed/clamped but loop runs 0
 * times, record untouched). HARNESS. */
static int battle_selftest_v9_path_a_edges(void)
{
    BattleState b;
    u8 rng[3] = { 4, 3, 2 };
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    CombatWeapon swapped[33];
    BattleShot s;
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 23, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.infantry_records[15][0x0E] = 10;
    b.infantry_records[15][0x0F] = 20;
    b.infantry_records[8][0x0E] = 77;
    b.infantry_records[8][0x0F] = 88;
    s = battle_fire_shot(&b, 0, 23, 0x10, rng, combat_weapons);
    if (!s.hit || s.path_b || !s.killed)
        return bbad("v9 slot23 path A");
    if (b.infantry_records[15][0x0F] != 0 || b.units[23].alive)
        return bbad("v9 record15 killed");
    if (b.infantry_records[8][0x0E] != 77 ||
        b.infantry_records[8][0x0F] != 88)
        return bbad("v9 record8 stray");
    /* Synthetic zero damage + flag 0x81 -> pool clamped to 1; one pass. */
    memcpy(swapped, combat_weapons, sizeof swapped);
    swapped[0x10].dmg = 0;
    swapped[0x10].flags = 0x81;
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.infantry_records[8][0x0E] = 0;
    b.infantry_records[8][0x0F] = 10;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 0, 16, 0x10, rng, swapped);
    if (!s.hit || s.damage != 1 || s.inf_dice != 0)
        return bbad("v9 clamp pool 1");
    if (b.infantry_records[8][0x0F] != 9)
        return bbad("v9 clamp hp 10->9");
    /* Zero-pass twin: flags 0x80 -> flags&0x7F == 0, loop applies nothing. */
    swapped[0x10].flags = 0x80;
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.infantry_records[8][0x0E] = 5;
    b.infantry_records[8][0x0F] = 10;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 0, 16, 0x10, rng, swapped);
    if (!s.hit || s.damage != 1 || b.infantry_records[8][0x0E] != 5 ||
        b.infantry_records[8][0x0F] != 10 || !b.units[16].alive)
        return bbad("v9 zero-pass no-op");
    return 0;
}

/* (V10) Path A damage-loop repeat count = weapon flags & 0x7F; passes
 * reuse/mutate the same pool.
 * (a) Real SRMissile6 record 0x1E (flags 0x03 -> 3 passes; bit-7 clear
 *     so pool 0x7F, no dice), seed {4,3,2} confirm (5,6)=11 >= TN8 hit,
 *     record armor=100 health=200:
 *     pass1: 100>=63 -> pool=63, arm=37, hp=137;
 *     pass2: 37>=31 -> pool=31, arm=6, hp=106;
 *     pass3: 6<15 -> pool=25, arm=0, hp=81. Alive.
 * (b) Synthetic flags 0x03 same pool 0x7F, weak armor rec arm=10 hp=250:
 *     pass1 10<63 -> pool=117 arm=0 hp=133; pass2 hp=16; pass3 hp=0 ->
 *     killed (same mutated pool reused, not reset).
 * (c) Synthetic flags 0x84 (bit-7 set, count=4 passes, dmg=3 low nibble 3,
 *     high nibble 0 -> no pool dice): seed {4,3,2} hit, armor=0 hp=200
 *     -> 4 passes x pool 3 -> hp=188. HARNESS. */
static int battle_selftest_v10_path_a_passes(void)
{
    BattleState b;
    u8 rng[3] = { 4, 3, 2 };
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    CombatWeapon swapped[33];
    BattleShot s;
    /* (a) 3 passes, strong armor, pool halves in place. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.infantry_records[8][0x0E] = 100;
    b.infantry_records[8][0x0F] = 200;
    s = battle_fire_shot(&b, 0, 16, 0x1E, rng, combat_weapons);
    if (!s.hit || s.damage != 0x7F || s.inf_dice != 0 || s.killed)
        return bbad("v10a hit/pool");
    if (b.infantry_records[8][0x0E] != 0 ||
        b.infantry_records[8][0x0F] != 81)
        return bbad("v10a 3-pass mutation");
    if (!b.units[16].alive)
        return bbad("v10a survives");
    if (rng[0] != 129 || rng[1] != 12 || rng[2] != 9)
        return bbad("v10a rng end");
    /* (b) 3 passes, weak armor shatters then reuses reduced pool. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.infantry_records[8][0x0E] = 10;
    b.infantry_records[8][0x0F] = 250;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 0, 16, 0x1E, rng, combat_weapons);
    if (!s.hit || !s.killed || b.units[16].alive)
        return bbad("v10b weak-armor 3-pass kill");
    if (b.infantry_records[8][0x0E] != 0 ||
        b.infantry_records[8][0x0F] != 0)
        return bbad("v10b record zero");
    /* (c) flags 0x84 -> 4 passes, pool low nibble 3 (no high-nibble dice). */
    memcpy(swapped, combat_weapons, sizeof swapped);
    swapped[0x10].dmg = 3;
    swapped[0x10].flags = 0x84;
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.infantry_records[8][0x0E] = 0;
    b.infantry_records[8][0x0F] = 200;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 0, 16, 0x10, rng, swapped);
    if (!s.hit || s.damage != 3 || s.inf_dice != 0)
        return bbad("v10c flags84 pool");
    if (b.infantry_records[8][0x0F] != 188 || !b.units[16].alive)
        return bbad("v10c 4-pass hp 200->188");
    if (rng[0] != 129 || rng[1] != 12 || rng[2] != 9)
        return bbad("v10c rng end");
    return 0;
}

/* (V11) Crit/structure handler 0FAE:11AB (2026-12-17 static decode):
 *   (a) overkill (loc byte 0) forces budget 0: marks every nonzero byte
 *       of the location's crit band 0x80 and clears the CT/head actuator
 *       nibbles (+0x24 high/low for 0x1C/0x1E; +0x25 for 0x21/0x23);
 *   (b) non-overkill loc 0x1D marks one unprotected band byte via 163E
 *       (one extra raw 0BC0 draw for RNG&3); empty band exits budget 0.
 * HARNESS. */
static int battle_selftest_v11_crit(void)
{
    BattleState b;
    BattleShot s;
    BattleUnit *d;
    u8 rng[3];
    u8 after_roll[3];
    int i;
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", (const u8[11]){20,20,20,20,20,20,20,20,20,20,20},
                    (const u8[11]){20,20,20,20,20,20,20,20,20,20,20}, 0, 0);
    d = &b.units[0];
    memset(&s, 0, sizeof s);
    /* (a) loc 0x1C overkill: band 0x33 len7, actuator +0x24 high nibble. */
    memset(d->crit_slots, 0, sizeof d->crit_slots);
    d->crit_slots[0x33 - 0x33] = 0x00;
    d->crit_slots[0x34 - 0x33] = 0x22;
    d->crit_slots[0x35 - 0x33] = 0x80;
    d->crit_slots[0x36 - 0x33] = 0x11;
    d->actuators[0] = 0xF5;
    d->actuators[1] = 0xAA;
    d->structure[0] = 0; /* loc 0x1C already zero -> overkill */
    b.combat_messages = 1u; /* 183B:24F0 Brief/Verbose gate enabled */
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    battle_crit_handler(&b, d, 0x1C, &s, rng, 1);
    if (s.crit_calls != 1 || s.crit_site1 != 1)
        return bbad("v11a crit accounting");
    /* 0FAE:11AB message path: DS:2E38 nonzero sets 0x4586 even on the
     * overkill branch (message precedes the overkill budget=0). */
    if (b.combat_messages == 0u || b.flag_4586 != 1u)
        return bbad("v11a crit notification flag");
    if (d->crit_slots[0] != 0x00 || d->crit_slots[1] != 0xA2 ||
        d->crit_slots[2] != 0x80 || d->crit_slots[3] != 0x91)
        return bbad("v11a overkill band marks");
    if (d->actuators[0] != 0x05)
        return bbad("v11a actuator high nibble clear");
    if (d->actuators[1] != 0xAA)
        return bbad("v11a other actuator untouched");
    /* loc 0x1E overkill clears low nibble of +0x24, band 0x4F len2. */
    memset(d->crit_slots, 0, sizeof d->crit_slots);
    d->crit_slots[0x4F - 0x33] = 0x33;
    d->crit_slots[0x50 - 0x33] = 0x44;
    d->actuators[0] = 0xF5;
    d->structure[0x1E - 0x1C] = 0;
    memset(&s, 0, sizeof s);
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    battle_crit_handler(&b, d, 0x1E, &s, rng, 1);
    if (d->crit_slots[0x4F - 0x33] != 0xB3 ||
        d->crit_slots[0x50 - 0x33] != 0xC4)
        return bbad("v11b loc1E band marks");
    if (d->actuators[0] != 0xF0)
        return bbad("v11b actuator low nibble clear");
    /* (b) non-overkill loc 0x1D: band 0x3A len7 marks one unprotected
     * byte, consuming extra raw RNG draw beyond the entry 2D6. */
    memset(d->crit_slots, 0, sizeof d->crit_slots);
    d->crit_slots[0x3A - 0x33] = 0x22;
    d->crit_slots[0x3B - 0x33] = 0x00;
    d->crit_slots[0x3C - 0x33] = 0x80;
    d->crit_slots[0x3D - 0x33] = 0x11;
    d->structure[0x1D - 0x1C] = 5; /* nonzero -> not overkill */
    memset(&s, 0, sizeof s);
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    after_roll[0] = rng[0]; after_roll[1] = rng[1]; after_roll[2] = rng[2];
    (void)combat_rng_die(after_roll);
    (void)combat_rng_die(after_roll);
    battle_crit_handler(&b, d, 0x1D, &s, rng, 1);
    {
        int newly = 0;
        if (d->crit_slots[0x3A - 0x33] == 0xA2) newly++;
        if (d->crit_slots[0x3B - 0x33] == 0x80) newly++;
        if (d->crit_slots[0x3D - 0x33] == 0x91) newly++;
        if (newly < 1)
            return bbad("v11c mark unprotected byte");
        if (d->crit_slots[0x3C - 0x33] != 0x80)
            return bbad("v11c premarked byte preserved");
    }
    if (rng[0] == after_roll[0] && rng[1] == after_roll[1] &&
        rng[2] == after_roll[2])
        return bbad("v11c extra 163E raw draw");
    /* empty band -> budget 0, no extra draw beyond the entry 2D6. */
    memset(d->crit_slots, 0, sizeof d->crit_slots);
    memset(&s, 0, sizeof s);
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    after_roll[0] = rng[0]; after_roll[1] = rng[1]; after_roll[2] = rng[2];
    (void)combat_rng_die(after_roll);
    (void)combat_rng_die(after_roll);
    battle_crit_handler(&b, d, 0x1D, &s, rng, 1);
    if (rng[0] != after_roll[0] || rng[1] != after_roll[1] ||
        rng[2] != after_roll[2])
        return bbad("v11d empty band no extra draw");
    /* Message gate: 0=None suppresses the print/flag; verbose (2) also
     * sets it (gate is DS:2E38 != 0). */
    b.combat_messages = 0u;
    b.flag_4586 = 0u;
    memset(&s, 0, sizeof s);
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    battle_crit_handler(&b, d, 0x1D, &s, rng, 1);
    if (b.flag_4586 != 0u)
        return bbad("v11e messages off suppresses flag");
    b.combat_messages = 2u;
    b.flag_4586 = 0u;
    memset(&s, 0, sizeof s);
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    battle_crit_handler(&b, d, 0x1D, &s, rng, 1);
    if (b.flag_4586 != 1u)
        return bbad("v11e verbose sets flag");
    (void)i;
    return 0;
}

/* (V12) Heat generation + end-of-round dissipation (0FAE:0C63):
 *   weapon heat adds to party 0-3 / enemy 12-15 pools only;
 *   dissipation computes wLoc06 (move_mode/round_count/record fields),
 *   adds pool, surge +6/decrement, -4 relief iff vis != 0 && range <
 *   0x10, lower clamp 0, original upper clamp quirk indexes only party
 *   slot g (enemy stays >0x1E), pool cleared. HARNESS. */
static int battle_selftest_v12_heat(void)
{
    BattleState b;
    BattleShot s;
    u8 rng[3];
    u8 wh = (u8)(combat_weapons[0x10].heat & 0x0F);
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    if (wh == 0)
        return bbad("v12 weapon heat fixture");
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 4, SIDE_PARTY, KIND_HUMAN, "HUMAN", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20, 5, 0);
    b.units[0].move_mode = 0xFF;
    b.units[12].move_mode = 0xFF;
    b.units[4].move_mode = 0xFF;
    rng[0] = 8; rng[1] = 198; rng[2] = 28;
    s = battle_fire_shot(&b, 0, 12, 0x10, rng, combat_weapons);
    (void)s;
    if (b.units[0].heat_pool != wh)
        return bbad("v12 party mech heat gen");
    rng[0] = 8; rng[1] = 198; rng[2] = 28;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    (void)s;
    if (b.units[12].heat_pool != wh)
        return bbad("v12 enemy mech heat gen");
    rng[0] = 8; rng[1] = 198; rng[2] = 28;
    s = battle_fire_shot(&b, 4, 12, 0x10, rng, combat_weapons);
    (void)s;
    if (b.units[4].heat_pool != 0)
        return bbad("v12 infantry no heat gen");
    /* dissipation mechanics (move_mode 0xFF -> wLoc06 0) */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20, 5, 0);
    b.units[0].move_mode = 0xFF;
    b.units[12].move_mode = 0xFF;
    b.units[0].heat = 5;
    b.units[0].heat_pool = 3;
    b.units[12].heat = 2;
    b.units[12].heat_pool = 4;
    b.units[12].heat_surge = 1;
    b.units[12].heat_vis = 1;
    b.units[12].heat_range = 0x0F;
    battle_dissipate_heat(&b);
    if (b.units[0].heat != 8 || b.units[0].heat_pool != 0)
        return bbad("v12 party pool->penalty");
    /* enemy: 2+4=6, surge +6=12, -4=8, pool clear */
    if (b.units[12].heat != 8 || b.units[12].heat_pool != 0 ||
        b.units[12].heat_surge != 0)
        return bbad("v12 enemy surge/relief");
    /* wLoc06 formula: move_mode raw 0 -> w=1; +5*crit_aux[0]=10;
     * -actuators[2]=1; -count(crit==0x22)=1; +pool 2 -> 11. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0, 0);
    b.units[0].move_mode = 0;
    b.units[0].crit_aux[0] = 2;
    b.units[0].actuators[2] = 1;
    b.units[0].crit_slots[0] = 0x22;
    b.units[0].heat_pool = 2;
    battle_dissipate_heat(&b);
    if (b.units[0].heat != 11)
        return bbad("v12 wLoc06 formula");
    /* 0xA2 is NOT counted (raw == 0x22 only) */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0, 0);
    b.units[0].move_mode = 0;
    b.units[0].crit_slots[0] = 0xA2;
    battle_dissipate_heat(&b);
    if (b.units[0].heat != 1)
        return bbad("v12 0xA2 not counted");
    /* move_mode+1 == 3 replaced by round_count when >3 */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0, 0);
    b.units[0].move_mode = 2;
    b.units[0].round_count = 4;
    battle_dissipate_heat(&b);
    if (b.units[0].heat != 4)
        return bbad("v12 move_mode->round_count replace");
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0, 0);
    b.units[0].move_mode = 2;
    b.units[0].round_count = 3;
    battle_dissipate_heat(&b);
    if (b.units[0].heat != 3)
        return bbad("v12 move_mode/round_count <=3");
    /* pool byte is sign-extended: heat 5 + pool 0xFE (-2) + w(1) = 4 */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0, 0);
    b.units[0].heat = 5;
    b.units[0].heat_pool = 0xFE;
    b.units[0].move_mode = 0;
    battle_dissipate_heat(&b);
    if (b.units[0].heat != 4)
        return bbad("v12 signed pool");
    /* negative clamp: 2 - 4 -> 0 (w=0) */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0, 0);
    b.units[0].move_mode = 0xFF;
    b.units[0].heat = 2;
    b.units[0].heat_vis = 1;
    b.units[0].heat_range = 0;
    battle_dissipate_heat(&b);
    if (b.units[0].heat != 0)
        return bbad("v12 negative clamp");
    /* upper clamp: party clamps at 0x1E; enemy second-group stays >0x1E
     * (original upper clamp indexes outer group only). */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20, 5, 0);
    b.units[0].move_mode = 0xFF;
    b.units[12].move_mode = 0xFF;
    b.units[0].heat = 0x1F;
    b.units[12].heat = 0x1F;
    battle_dissipate_heat(&b);
    if (b.units[0].heat != 0x1E)
        return bbad("v12 party upper clamp");
    if (b.units[12].heat != 0x1F)
        return bbad("v12 enemy upper clamp quirk");
    /* 0FAE:0C63 clears pools for dead mapped story slots too. */
    b.units[3].alive = 0;
    b.units[3].heat_pool = 5;
    battle_dissipate_heat(&b);
    if (b.units[3].heat_pool != 0)
        return bbad("v12 dead slot heat pool clear");
    return 0;
}

/* A7 wrap-up (0DAB:0002): armor/structure pool repair, Tech>=2/3 crit
 * salvage gates, scrap credit formula/guards, marker and occupancy gates.
 * The original listing uses story bytes C724 (party mechs), C918 (enemy
 * story slots 4..7), C614 records (Tech +0x09) and 393C markers; the C
 * port maps these to BattleUnit fields + infantry_records. HARNESS. */
static int battle_selftest_v13_wrap_up(void)
{
    BattleState b;
    u8 rng[3];
    u8 arm20[BATTLE_LOCS];
    u8 zero[33];
    int i;

    memset(zero, 0, sizeof zero);
    memset(arm20, 20, sizeof arm20);

    /* (a) Armor pool from marked enemies only; locations descending
     * 0x1B..0x11, party slots ascending; need clamped to pool. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 1, SIDE_PARTY, KIND_MECH, "B", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 5, 0);
    battle_add_unit(&b, 13, SIDE_ENEMY, KIND_MECH, "E2", arm20, arm20, 6, 0);
    b.units[0].armor[10] = 10; /* loc 0x1B need 10 */
    b.units[0].armor[0] = 5;   /* loc 0x11 need 15 */
    b.units[1].armor[0] = 18;  /* loc 0x11 need 2 */
    memset(b.units[12].armor, 0, BATTLE_LOCS);
    b.units[12].armor[0] = 17; /* pool = 17 */
    b.units[12].marker_393c = 1;
    b.units[13].marker_393c = 0; /* excluded even though armor=20 */
    memset(&b.infantry_records[0][0], 0xFF, BATTLE_INFANTRY_STRIDE);
    for (i = 1; i < 8; i++)
        memset(&b.infantry_records[i][0], 0xFF, BATTLE_INFANTRY_STRIDE);
    rng[0] = rng[1] = rng[2] = 0;
    battle_wrap_up(&b, OUTCOME_VICTORY, rng);
    if (b.units[0].armor[10] != 20) /* 10 need paid first (descending) */
        return bbad("v13 armor loc order");
    if (b.units[0].armor[0] != 12) /* 5 + min(15, pool 7) */
        return bbad("v13 armor pool clamp");
    if (b.units[1].armor[0] != 18) /* pool exhausted at loc 0x11 */
        return bbad("v13 armor second slot");
    if (rng[0] != 0 || rng[1] != 0 || rng[2] != 0)
        return bbad("v13 armor scrap skipped (holder 0)");
    /* Perturbation: unmarked enemy excluded -> no pool, no repair. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 5, 0);
    b.units[0].armor[0] = 5;
    b.units[12].marker_393c = 0;
    battle_wrap_up(&b, OUTCOME_VICTORY, rng);
    if (b.units[0].armor[0] != 5)
        return bbad("v13 armor marker gate");

    /* (b) Structure repair only when max Tech >= 4; fresh pool from marked
     * enemies' structure; max_tech holder 0 skips scrap. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 5, 0);
    memcpy(b.units[0].max_structure, arm20, BATTLE_STRUCT);
    memset(b.units[0].structure, 20, BATTLE_STRUCT);
    b.units[0].structure[7] = 10; /* loc 0x23 need 10 */
    b.units[0].structure[0] = 5;  /* loc 0x1C need 15 */
    memset(b.units[12].structure, 0, BATTLE_STRUCT);
    b.units[12].structure[4] = 17; /* fresh pool = 17 */
    b.units[12].marker_393c = 1;
    b.infantry_records[0][0x09] = 4;
    rng[0] = rng[1] = rng[2] = 0;
    battle_wrap_up(&b, OUTCOME_VICTORY, rng);
    if (b.units[0].structure[7] != 20 || b.units[0].structure[0] != 12)
        return bbad("v13 structure pool/order");
    if (rng[0] || rng[1] || rng[2])
        return bbad("v13 structure holder0 no scrap");
    /* Perturbation: Tech 3 gates the whole structure branch. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 5, 0);
    memcpy(b.units[0].max_structure, arm20, BATTLE_STRUCT);
    memset(b.units[0].structure, 20, BATTLE_STRUCT);
    b.units[0].structure[7] = 10;
    b.units[0].structure[0] = 5;
    b.units[12].marker_393c = 1;
    b.infantry_records[0][0x09] = 3;
    battle_wrap_up(&b, OUTCOME_VICTORY, rng);
    if (b.units[0].structure[7] != 10 || b.units[0].structure[0] != 5)
        return bbad("v13 structure tech gate");

    /* (c) Tech >= 2: party 0xA2 -> 0x22 only when 183B:273D probe passes
     * (structure at mapped location nonzero OR story_7b == 0xC8). */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 1, SIDE_PARTY, KIND_MECH, "B", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 5, 0);
    b.units[12].marker_393c = 1;
    memset(b.units[0].structure, 0, BATTLE_STRUCT);
    b.units[0].structure[0] = 1; /* loc 0x1C alive */
    memset(b.units[1].structure, 0, BATTLE_STRUCT);
    b.units[1].story_7b = 0xC8;
    memset(b.units[0].crit_slots, 0, sizeof b.units[0].crit_slots);
    memset(b.units[1].crit_slots, 0, sizeof b.units[1].crit_slots);
    b.units[0].crit_slots[0] = 0xA2;  /* prop 0x33 -> loc 0x1C alive */
    b.units[0].crit_slots[7] = 0xA2;  /* prop 0x3A -> loc 0x1D dead */
    b.units[1].crit_slots[0] = 0xA2;  /* story_7b C8 early-out */
    b.infantry_records[0][0x09] = 2;
    rng[0] = rng[1] = rng[2] = 0;
    battle_wrap_up(&b, OUTCOME_VICTORY, rng);
    if (b.units[0].crit_slots[0] != 0x22)
        return bbad("v13 tech2 probe pass");
    if (b.units[0].crit_slots[7] != 0xA2)
        return bbad("v13 tech2 probe fail");
    if (b.units[1].crit_slots[0] != 0x22)
        return bbad("v13 tech2 c8 early-out");
    /* Perturbation: Tech 1 skips the branch. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    b.units[0].crit_slots[0] = 0xA2;
    b.infantry_records[0][0x09] = 1;
    battle_wrap_up(&b, OUTCOME_VICTORY, rng);
    if (b.units[0].crit_slots[0] != 0xA2)
        return bbad("v13 tech2 gate");

    /* (d) Tech >= 3: clear high bit on party crit bytes 0x10..0x20 using
     * counts from marked wrecks' clean crit bytes; bounded by count;
     * unmarked enemies excluded. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 5, 0);
    battle_add_unit(&b, 13, SIDE_ENEMY, KIND_MECH, "E2", arm20, arm20, 6, 0);
    b.units[12].marker_393c = 1; /* marked: supplies one 0x15 */
    memset(b.units[12].crit_slots, 0, sizeof b.units[12].crit_slots);
    memset(b.units[13].crit_slots, 0, sizeof b.units[13].crit_slots);
    b.units[12].crit_slots[0] = 0x15;
    b.units[13].crit_slots[0] = 0x16; /* unmarked: not counted */
    memset(b.units[0].structure, 1, BATTLE_STRUCT);
    memset(b.units[0].crit_slots, 0, sizeof b.units[0].crit_slots);
    b.units[0].crit_slots[0] = 0x95;  /* prop 0x33 val 0x15 -> repair */
    b.units[0].crit_slots[7] = 0x95;  /* prop 0x3A val 0x15 -> count 0 */
    b.units[0].crit_slots[14] = 0x96; /* prop 0x41 val 0x16 -> unmarked */
    b.units[0].crit_slots[21] = 0x97; /* prop 0x48 val 0x17 -> none */
    b.infantry_records[0][0x09] = 3;
    rng[0] = rng[1] = rng[2] = 0;
    battle_wrap_up(&b, OUTCOME_VICTORY, rng);
    if (b.units[0].crit_slots[0] != 0x15)
        return bbad("v13 tech3 repair first");
    if (b.units[0].crit_slots[7] != 0x95)
        return bbad("v13 tech3 count bound");
    if (b.units[0].crit_slots[14] != 0x96)
        return bbad("v13 tech3 unmarked enemy excluded");
    if (b.units[0].crit_slots[21] != 0x97)
        return bbad("v13 tech3 missing value");
    /* Probe failure skips high-bit clear. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 5, 0);
    battle_add_unit(&b, 13, SIDE_ENEMY, KIND_MECH, "E2", arm20, arm20, 6, 0);
    b.units[12].marker_393c = 1;
    memset(b.units[12].crit_slots, 0, sizeof b.units[12].crit_slots);
    memset(b.units[13].crit_slots, 0, sizeof b.units[13].crit_slots);
    b.units[12].crit_slots[0] = 0x15;
    b.units[13].crit_slots[0] = 0x16;
    memset(b.units[0].structure, 0, BATTLE_STRUCT); /* probe fails */
    memset(b.units[0].crit_slots, 0, sizeof b.units[0].crit_slots);
    b.units[0].crit_slots[0] = 0x95;
    b.units[0].crit_slots[14] = 0x96;
    b.infantry_records[0][0x09] = 3;
    battle_wrap_up(&b, OUTCOME_VICTORY, rng);
    if (b.units[0].crit_slots[0] != 0x95 ||
        b.units[0].crit_slots[14] != 0x96)
        return bbad("v13 tech3 probe fail");
    (void)zero;

    /* (e) Scrap: wrecks=2 marked enemies, max-Tech holder record 3; seed
     * {4,3,2} first raw draws 4,141 -> (4&7F)+90=94, (13)+90=103,
     * sum 197 * holder 3 = 591 credits. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 5, 0);
    battle_add_unit(&b, 13, SIDE_ENEMY, KIND_MECH, "E2", arm20, arm20, 6, 0);
    memset(b.units[12].armor, 0, BATTLE_LOCS);
    memset(b.units[13].armor, 0, BATTLE_LOCS);
    b.units[12].marker_393c = 1;
    b.units[13].marker_393c = 1;
    b.infantry_records[3][0] = 0;
    b.infantry_records[3][0x09] = 2; /* holder 3 (no scrap gate from 0) */
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    battle_wrap_up(&b, OUTCOME_VICTORY, rng);
    if (b.credits != 591)
        return bbad("v13 scrap formula");
    if (rng[0] == 4 && rng[1] == 3 && rng[2] == 2)
        return bbad("v13 scrap consumed rng");
    /* Perturbations: holder record 0 => scrap skipped; no wrecks => skipped. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 5, 0);
    battle_add_unit(&b, 13, SIDE_ENEMY, KIND_MECH, "E2", arm20, arm20, 6, 0);
    memset(b.units[12].armor, 0, BATTLE_LOCS);
    memset(b.units[13].armor, 0, BATTLE_LOCS);
    b.units[12].marker_393c = 1;
    b.units[13].marker_393c = 1;
    b.infantry_records[0][0x09] = 2; /* holder stays 0 */
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    battle_wrap_up(&b, OUTCOME_VICTORY, rng);
    if (b.credits != 0 || rng[0] != 4 || rng[1] != 3 || rng[2] != 2)
        return bbad("v13 scrap holder0 guard");
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    b.infantry_records[3][0x09] = 2;
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    battle_wrap_up(&b, OUTCOME_VICTORY, rng);
    if (b.credits != 0 || rng[0] != 4 || rng[1] != 3 || rng[2] != 2)
        return bbad("v13 scrap wrecks0 guard");
    /* Elude remains a complete no-op even with wrecks/Tech staged. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 5, 0);
    b.units[0].armor[0] = 1;
    b.units[0].crit_slots[0] = 0xA2;
    b.units[12].marker_393c = 1;
    b.infantry_records[3][0x09] = 4;
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    battle_wrap_up(&b, OUTCOME_ELUDE, rng);
    if (b.units[0].armor[0] != 1 || b.units[0].crit_slots[0] != 0xA2 ||
        b.credits != 0)
        return bbad("v13 elude no-op");
    return 0;
}

/* A6 kill cleanup (0EC0:0A35): status/marker, 0x3800 target-table scan,
 * 0x323E story-byte save + C724 byte0=0xFF, 0x4586/0x3986 clears, 0x37FE
 * anim type, party primary/secondary owned-unit cleanup. HARNESS. */
static int battle_selftest_v14_kill_cleanup(void)
{
    BattleState b;
    u8 arm20[BATTLE_LOCS];
    int i, st;

    memset(arm20, 20, sizeof arm20);

    /* (a) Enemy mech slot 12 (mapped story idx 4): full cleanup writes. */
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "LCT", arm20, arm20,
                    3, 4);
    b.units[12].story_byte0 = 'L';
    b.target_table[0][0] = 12;
    b.target_table[5][11] = 12;
    b.target_table[23][11] = 12;
    b.target_table[12][0] = 12;
    b.target_table[0][1] = 11; /* different target: untouched */
    b.target_table[1][0] = 0xFF;
    b.flag_4586 = 7;
    b.flag_3986 = 9;
    b.death_anim_type = 0;
    battle_kill_cleanup(&b, 12);
    if (b.units[12].alive)
        return bbad("v14 enemy alive");
    if (b.units[12].marker_393c != 1)
        return bbad("v14 enemy marker");
    if (b.target_table[0][0] != 0xFF || b.target_table[5][11] != 0xFF ||
        b.target_table[23][11] != 0xFF || b.target_table[12][0] != 0xFF)
        return bbad("v14 target table clear");
    if (b.target_table[0][1] != 11 || b.target_table[1][0] != 0xFF)
        return bbad("v14 target table untouched");
    if (b.wreck_type[4] != 'L')
        return bbad("v14 wreck_type save idx4");
    if (b.units[12].story_byte0 != 0xFF || b.units[12].occupied)
        return bbad("v14 story byte0 clear");
    if (b.flag_4586 != 0 || b.flag_3986 != 0)
        return bbad("v14 flags clear");
    if (b.death_anim_type != 0x000F)
        return bbad("v14 death anim type");
    if (b.owned_status[0] != 0)
        return bbad("v14 enemy no owned cleanup");

    /* (b) Party mech slot 0 (mapped idx 0): primary/secondary links. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", arm20, arm20,
                    5, 7);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "LCT", arm20, arm20,
                    9, 9);
    b.units[0].story_byte0 = 'W';
    b.units[0].story_79 = 2;
    b.units[0].story_7a = 5;
    b.infantry_records[2][0x0C] = 3;
    b.infantry_records[5][0x0C] = 3;
    b.units[12].story_byte0 = 'L';
    battle_kill_cleanup(&b, 0);
    if (b.wreck_type[0] != 'W' || b.units[0].story_byte0 != 0xFF)
        return bbad("v14 party story save");
    if (b.infantry_records[2][0x0C] != 8 ||
        b.infantry_records[5][0x0C] != 8)
        return bbad("v14 party unlink records");
    if (b.owned_status[2] != 1 || b.owned_status[5] != 1)
        return bbad("v14 owned status");
    if (b.owned_x[2] != 5 || b.owned_y[2] != 7)
        return bbad("v14 primary pos copy");
    if (b.owned_x[5] != 6 || b.owned_y[5] != 7)
        return bbad("v14 secondary x+1");
    if (b.wreck_type[4] != 0 || b.units[12].story_byte0 != 'L')
        return bbad("v14 party kill leaves enemy");
    /* Secondary x+1 carry adjust: 0x7F+1=0x80 sets low-byte bit7, then
     * +0x80 -> 0x100 (original test byte [0x400C],0x80 / add 0x0080). */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20,
                    0x7F, 9);
    b.units[0].story_79 = 0xFF;
    b.units[0].story_7a = 1;
    battle_kill_cleanup(&b, 0);
    if (b.owned_status[0] != 0 || b.owned_status[1] != 1)
        return bbad("v14 unlinked primary");
    if (b.owned_x[1] != 0x0100 || b.owned_y[1] != 9)
        return bbad("v14 secondary carry adjust");

    /* (c) battle_mark_kill_if_stripped routes through A6 exactly once. */
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "LCT", arm20, arm20,
                    3, 4);
    b.units[12].story_byte0 = 'L';
    b.target_table[7][3] = 12;
    memset(b.units[12].structure, 0, BATTLE_STRUCT);
    battle_mark_kill_if_stripped(&b, 12, 0);
    if (b.units[12].alive || b.units[12].marker_393c != 1 ||
        b.kills != 1)
        return bbad("v14 mark kill route");
    if (b.wreck_type[4] != 'L' || b.target_table[7][3] != 0xFF)
        return bbad("v14 mark kill cleanup");
    b.units[12].story_byte0 = 'Z';
    battle_mark_kill_if_stripped(&b, 12, 0); /* dead -> no re-cleanup */
    if (b.wreck_type[4] != 'L' || b.kills != 1)
        return bbad("v14 mark kill double");
    (void)st;
    (void)i;
    return 0;
}

/* Per-round sequencing (1465:000C): 12 outer passes x 24 units x 12
 * stages; stage table 0x3800 scan/consume (high bit 0x80), dead-target cell
 * 0xFF continuation, stage 0xB mech kick/skip, combat_active 0x14A guard,
 * heat once after passes. HARNESS. */
static int battle_selftest_v15_sequence(void)
{
    BattleState b;
    BattleOrder plan[BATTLE_UNITS][BATTLE_TARGET_STAGES];
    u8 rng[3];
    u8 arm20[BATTLE_LOCS];
    int i, st, shots;

    memset(arm20, 20, sizeof arm20);

    /* (a) Two stages on one unit fire across pass 0 and pass 1 in order;
     * used cells get high bit 0x80; heat dissipation runs once. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 1, 0);
    battle_add_unit(&b, 13, SIDE_ENEMY, KIND_MECH, "E2", arm20, arm20, 2, 0);
    for (i = 0; i < BATTLE_UNITS; i++)
        for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
            plan[i][st].kind = ORDER_HOLD;
            plan[i][st].weapon_stats_idx = 0;
            plan[i][st].target = BATTLE_NO_TARGET;
            plan[i][st].range = 0;
        }
    plan[0][0].kind = ORDER_FIRE;
    plan[0][0].weapon_stats_idx = 0x10;
    plan[0][0].target = 12;
    plan[0][0].range = 10;
    plan[0][1].kind = ORDER_FIRE;
    plan[0][1].weapon_stats_idx = 0x10;
    plan[0][1].target = 13;
    plan[0][1].range = 10;
    b.units[0].heat_pool = 5;
    rng[0] = 24; rng[1] = 3; rng[2] = 2;
    shots = battle_run_round_staged(&b, plan, rng, combat_weapons);
    if (shots != 2)
        return bbad("v15 two-stage shots");
    /* After the round, 0FAE:0C63 part 1 clears 0x80 marks (alive targets
     * return to plain target values; dead targets become 0xFF). */
    if (b.target_table[0][0] != 12)
        return bbad("v15 stage0 cell cleared to target");
    if (b.target_table[0][1] != 13)
        return bbad("v15 stage1 cell cleared to target");
    if (b.units[0].heat_pool != 0)
        return bbad("v15 heat once after passes");
    if (b.phase != BATTLE_COMPLETE)
        return bbad("v15 phase complete");

    /* (b) Dead target cell becomes 0xFF and stage scan continues to the
     * next stage within the same pass (one action max). */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 1, 0);
    battle_add_unit(&b, 13, SIDE_ENEMY, KIND_MECH, "E2", arm20, arm20, 2, 0);
    b.units[12].alive = 0; /* dead target in stage 0 */
    for (i = 0; i < BATTLE_UNITS; i++)
        for (st = 0; st < BATTLE_TARGET_STAGES; st++)
            plan[i][st].kind = ORDER_HOLD;
    plan[0][0].kind = ORDER_FIRE;
    plan[0][0].target = 12;
    plan[0][0].weapon_stats_idx = 0x10;
    plan[0][0].range = 10;
    plan[0][1].kind = ORDER_FIRE;
    plan[0][1].target = 13;
    plan[0][1].weapon_stats_idx = 0x10;
    plan[0][1].range = 10;
    rng[0] = 24; rng[1] = 3; rng[2] = 2;
    shots = battle_run_round_staged(&b, plan, rng, combat_weapons);
    if (shots != 1)
        return bbad("v15 dead-target continue shots");
    if (b.target_table[0][0] != 0xFF)
        return bbad("v15 dead-target cell 0xFF");
    if (b.target_table[0][1] != 13)
        return bbad("v15 dead-target next stage cleared");

    /* (c) Stage 0xB mech kick/skip: both actuator bytes bit3 set -> kick
     * weapon 0x20; one clear -> cell=0xFF and no action. */
    for (i = 0; i < BATTLE_UNITS; i++)
        for (st = 0; st < BATTLE_TARGET_STAGES; st++)
            plan[i][st].kind = ORDER_HOLD;
    plan[0][11].kind = ORDER_FIRE;
    plan[0][11].target = 12;
    plan[0][11].weapon_stats_idx = 0x00; /* overridden by kick 0x20 */
    plan[0][11].range = 10;
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 1, 0);
    b.units[0].actuators[0] = 0x08;
    b.units[0].actuators[1] = 0x08;
    rng[0] = 24; rng[1] = 3; rng[2] = 2;
    shots = battle_run_round_staged(&b, plan, rng, combat_weapons);
    if (shots != 1)
        return bbad("v15 stage11 kick shot");
    if (b.target_table[0][11] != 12)
        return bbad("v15 stage11 kick cell cleared");
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 1, 0);
    b.units[0].actuators[0] = 0x08;
    b.units[0].actuators[1] = 0x00; /* one bit clear -> skip */
    rng[0] = 24; rng[1] = 3; rng[2] = 2;
    shots = battle_run_round_staged(&b, plan, rng, combat_weapons);
    if (shots != 0)
        return bbad("v15 stage11 skip no shot");
    if (b.target_table[0][11] != 0xFF)
        return bbad("v15 stage11 skip cell FF");

    /* (d) 0x014A combat_active guard 0: no actions, no rng, no heat. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 1, 0);
    for (i = 0; i < BATTLE_UNITS; i++)
        for (st = 0; st < BATTLE_TARGET_STAGES; st++)
            plan[i][st].kind = ORDER_HOLD;
    plan[0][0].kind = ORDER_FIRE;
    plan[0][0].target = 12;
    plan[0][0].weapon_stats_idx = 0x10;
    plan[0][0].range = 10;
    b.units[0].heat_pool = 7;
    b.combat_active = 0;
    rng[0] = 24; rng[1] = 3; rng[2] = 2;
    shots = battle_run_round_staged(&b, plan, rng, combat_weapons);
    if (shots != 0)
        return bbad("v15 guard no shots");
    if (rng[0] != 24 || rng[1] != 3 || rng[2] != 2)
        return bbad("v15 guard no rng");
    if (b.units[0].heat_pool != 7)
        return bbad("v15 guard skips heat");
    if (memcmp(b.units[12].armor, arm20, BATTLE_LOCS) != 0)
        return bbad("v15 guard armor untouched");

    /* (e) All 12 stages fire over exactly 12 outer passes (stage 0..10
     * normal, stage 11 kick with actuators bit3); all cells consumed. */
    battle_init(&b);
    for (i = 0; i < BATTLE_UNITS; i++)
        for (st = 0; st < BATTLE_TARGET_STAGES; st++)
            plan[i][st].kind = ORDER_HOLD;
    for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
        plan[0][st].kind = ORDER_FIRE;
        plan[0][st].target = 12;
        plan[0][st].weapon_stats_idx = 0x10;
        plan[0][st].range = 10;
    }
    memset(arm20, 200, sizeof arm20);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", arm20, arm20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", arm20, arm20, 1, 0);
    memset(b.units[12].structure, 100, BATTLE_STRUCT);
    b.units[0].actuators[0] = 0x08;
    b.units[0].actuators[1] = 0x08;
    rng[0] = 24; rng[1] = 3; rng[2] = 2;
    shots = battle_run_round_staged(&b, plan, rng, combat_weapons);
    if (shots != 12)
        return bbad("v15 12-stage shots");
    for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
        if (b.target_table[0][st] != 12)
            return bbad("v15 12-stage cells cleared");
    }
    return 0;
}

static int battle_selftest_v30_live_row_skill(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    BattleShot s;
    u8 rng[3] = { 0x04, 0x03, 0x02 };
    battle_init(&b);
    /* Path B live row: link=4 - dir, plus 45B6 fallback when 396C==FF. */
    b.weapon_map[1] = 4;
    if (battle_hitloc_row_live(&b, 1, 0) != 0 ||
        battle_hitloc_row_live(&b, 1, 6) != 3)
        return bbad("v30 live link-dir row");
    b.weapon_map[13] = 0xFF;
    b.link45b6[13] = 0;
    if (battle_hitloc_row_live(&b, 13, 1) != 3 ||
        battle_hitloc_row_live(&b, 13, 0) != 2)
        return bbad("v30 live 45b6 fallback row");
    /* Pilot skill subtraction (weapon +0x10 class indexes unit record). */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", ARM20, ARM20,
                    0x0215, 0xC035);
    battle_add_unit(&b, 1, SIDE_PARTY, KIND_MECH, "B", ARM20, ARM20,
                    0x0210, 0xC045);
    b.units[0].move_mode = 0xFF;
    b.units[0].story_79 = 0;
    memset(b.infantry_records[0], 0, 17);
    b.infantry_records[0][4 + 3] = 2; /* gunnery skill class 3 */
    b.weapon_map[1] = 4;
    s = battle_fire_shot_exec(&b, 0, 1, 0x10, rng, combat_weapons, 0, 0);
    if (s.tn != 2)
        return bbad("v30 pilot skill subtraction");
    /* Weapon heat is +0x0D (b2) low nibble, not +0x10 skill class. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", ARM20, ARM20,
                    0x0215, 0xC035);
    battle_add_unit(&b, 1, SIDE_PARTY, KIND_MECH, "B", ARM20, ARM20,
                    0x0210, 0xC045);
    b.units[0].move_mode = 0xFF;
    b.units[0].heat_pool = 0;
    rng[0] = 0x04; rng[1] = 0x03; rng[2] = 0x02;
    s = battle_fire_shot_exec(&b, 0, 1, 0x0F, rng, combat_weapons, 0, 0);
    (void)s;
    if (b.units[0].heat_pool != 1)
        return bbad("v30 weapon heat +0x0D low nibble");
    return 0;
}

static int battle_selftest_perturb(void)
{
    /* Anti-tautology: each perturbation must move the outcome, proving
     * the scenario vectors are not vacuous. */
    BattleState b;
    BattleOrder orders[BATTLE_UNITS];
    CombatWeapon swapped[33];
    u8 rng[3];
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    int i;
    memcpy(swapped, combat_weapons, sizeof swapped);
    swapped[0x10].dmg ^= 0xFF; /* weapon dmg byte swap: 5 -> 250 */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0,
                    0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    orders[0].kind = ORDER_FIRE;
    orders[0].weapon_stats_idx = 0x10;
    orders[0].target = 12;
    orders[0].range = 10;
    rng[0] = 24;
    rng[1] = 3;
    rng[2] = 2;
    battle_run_round(&b, orders, rng, swapped);
    if (b.units[12].armor[10] == 15)
        return bbad("perturb weapon dmg byte");
    /* Altered scripted order: HOLD fires nothing, armor stays pristine. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0,
                    0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD; /* attacker order altered to HOLD */
    rng[0] = 24;
    rng[1] = 3;
    rng[2] = 2;
    if (battle_run_round(&b, orders, rng, combat_weapons) != 0)
        return bbad("perturb order shots");
    if (memcmp(b.units[12].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("perturb order holds fire");
    return 0;
}

static int battle_selftest_v16_ai_plan(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "MECH", ARM20, ARM20,
                    10, 10);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    40, 40);
    battle_add_unit(&b, 13, SIDE_ENEMY, KIND_MECH, "STINGER", ARM20, ARM20,
                    120, 10);
    battle_add_unit(&b, 4, SIDE_PARTY, KIND_HUMAN, "INF", ARM20, ARM20,
                    10, 11);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUM", ARM20, ARM20,
                    30, 11);
    /* Octile distance: (10,10)->(13,14) = max(3,4)+min/2 = 5; (20,10)=10. */
    if (battle_distance_octile(10, 10, 13, 14) != 5)
        return bbad("v16 0BB5 distance (3,4)");
    if (battle_distance_octile(0, 0, 10, 0) != 5 ||
        battle_distance_octile(0, 0, 0, 10) != 5 ||
        battle_distance_octile(0, 0, 7, 2) != 5)
        return bbad("v16 0BB5 distance max>>1+min");
    if (battle_ai_select_target(&b, 0) != 12)
        return bbad("v16 mech nearest target");
    if (battle_ai_select_target(&b, 4) != 16)
        return bbad("v16 infantry class-paired target");
    /* Stage gating: crit_slots raw 0x11/0x12 -> 10A2 returns raw-1; stage1
     * ammo gate 0 -> 0xFF; other stages no matching weapon -> 0xFF. */
    b.units[0].crit_slots[0] = 0x11;
    b.units[0].crit_slots[1] = 0x12;
    b.units[0].ammo_stage[0] = 1;
    b.units[0].ammo_stage[1] = 0;
    battle_ai_plan_unit(&b, 0);
    /* score24, target dist45 > score -> 07EB k=21 steps (10,10)->(31,31) */
    if (b.units[0].move_mode != 1 || b.order_queue[0][0][0] != 1 ||
        b.order_queue[0][0][1] != 0 || b.order_queue[0][0][2] != 0x1F ||
        b.order_queue[0][0][3] != 0x1F)
        return bbad("v16 mech order entry Run/pack");
    if (battle_ai_pick_weapon(&b, 0, 0) != 0x10 ||
        battle_ai_pick_weapon(&b, 0, 1) != 0xFF ||
        battle_ai_pick_weapon(&b, 0, 12) != 0xFF)
        return bbad("v16 10A2 stage pick/ammo gate");
    if (b.target_table[0][0] != 12 || b.target_table[0][1] != 0xFF ||
        b.target_table[0][2] != 0xFF || b.target_table[0][10] != 0xFF ||
        b.target_table[0][11] != 12)
        return bbad("v16 mech target table stages");
    if (battle_ai_pick_weapon(&b, 0, 0) != 0x10)
        return bbad("v16 pick stage0 again");
    /* Weapon bit7: raw 0x91 -> DI-1 = 0x90 (bit7 preserved); target cell
     * still filled when 10A2 != 0xFF. */
    b.units[12].crit_slots[0] = 0x91;
    if (battle_ai_pick_weapon(&b, 12, 0) != 0x90)
        return bbad("v16 weapon bit7 preserved");
    battle_ai_plan_unit(&b, 12);
    if (b.target_table[12][0] != 0 || b.target_table[12][11] != 0)
        return bbad("v16 enemy mech plan target 0");
    /* Heat cap (>=0x1E): order byte0 FF, 12 empty target cells. */
    b.units[0].heat = 0x1F;
    battle_ai_plan_unit(&b, 0);
    {
        int st;
        if (b.order_queue[0][0][0] != 0xFF || b.units[0].move_mode != 0xFF ||
            b.order_queue[0][0][2] != 0x1F || b.order_queue[0][0][3] != 0x1F)
            return bbad("v16 heat cap order row");
        for (st = 0; st < BATTLE_TARGET_STAGES; st++)
            if (b.target_table[0][st] != 0xFF)
                return bbad("v16 heat cap target row");
    }
    /* Hot mech with heat <0x1E uses Walk (0). */
    b.units[0].heat = 1;
    battle_ai_plan_unit(&b, 0);
    if (b.units[0].move_mode != 0 || b.order_queue[0][0][0] != 0)
        return bbad("v16 hot mech Walk mode");
    /* Infantry: Walk order + stage0 target only. */
    battle_ai_plan_unit(&b, 4);
    /* inf score4, target dist10 > score -> 07EB k=6 (10,11)->(16,11) */
    if (b.order_queue[4][0][0] != 0 || b.order_queue[4][0][2] != 16 ||
        b.order_queue[4][0][3] != 11 || b.target_table[4][0] != 16 ||
        b.target_table[4][1] != 0xFF || b.target_table[4][11] != 0xFF)
        return bbad("v16 infantry order/stage0");
    /* Dead target falls to the next; party mech wrap then finds enemy
     * infantry slot16; all enemies dead -> no-target edge keeps target
     * slot 0x17 (03AB bp-12 default), so the sentinel destination writes
     * {Run,FF,7F,7F} and the mech fill writes 0x17 at stage 0xB. */
    b.units[0].heat = 0;
    b.units[12].alive = 0;
    if (battle_ai_select_target(&b, 0) != 13)
        return bbad("v16 skip dead target");
    b.units[13].alive = 0;
    if (battle_ai_select_target(&b, 0) != 16)
        return bbad("v16 wrap to enemy infantry");
    b.units[16].alive = 0;
    memset(b.units[0].crit_slots, 0, sizeof b.units[0].crit_slots);
    battle_ai_plan_unit(&b, 0);
    if (battle_ai_select_target(&b, 0) != -1 ||
        b.order_queue[0][0][0] != 0x01 ||
        b.order_queue[0][0][1] != 0xFF ||
        b.order_queue[0][0][2] != 0x7F ||
        b.order_queue[0][0][3] != 0x7F ||
        b.target_table[0][10] != 0xFF ||
        b.target_table[0][11] != 0x17)
        return bbad("v16 no target slot 0x17 rows");
    return 0;
}

static int battle_selftest_v17_executor_helpers(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "MECH", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 4, SIDE_PARTY, KIND_HUMAN, "INF", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUM", ARM20, ARM20, 0, 0);
    /* 22BC mech MP. */
    b.units[0].walk_mp = 4;
    b.units[0].jump_mp = 3;
    b.units[0].actuators[0] = 0x0F;
    b.units[0].actuators[1] = 0x0F;
    b.units[0].heat = 0;
    if (battle_mp_budget(&b, 0, 0) != 4 ||
        battle_mp_budget(&b, 0, 1) != 6 ||
        battle_mp_budget(&b, 0, 2) != 3)
        return bbad("v17 mech walk/run/jump MP");
    b.units[0].heat = 5;
    if (battle_mp_budget(&b, 0, 0) != 3 ||
        battle_mp_budget(&b, 0, 2) != 3)
        return bbad("v17 mech heat5 MP (jump skips heat/5)");
    b.units[0].heat = 0x1E;
    if (battle_mp_budget(&b, 0, 2) != 0)
        return bbad("v17 mech heat cap MP");
    b.units[0].heat = 0;
    b.units[0].actuators[0] = 0;
    b.units[0].actuators[1] = 0;
    if (battle_mp_budget(&b, 0, 0) != 1 ||
        battle_mp_budget(&b, 0, 1) != 1)
        return bbad("v17 mech no actuator bit8 MP");
    b.units[0].walk_mp = 6;
    b.units[0].actuators[0] = 0x0C;
    b.units[0].actuators[1] = 0x0F;
    if (battle_mp_budget(&b, 0, 0) != 4)
        return bbad("v17 mech clear-bit MP");
    b.units[0].walk_mp = 5;
    b.units[0].actuators[0] = 0x0F;
    b.units[0].actuators[1] = 0x07;
    if (battle_mp_budget(&b, 0, 0) != 3 ||
        battle_mp_budget(&b, 0, 1) != 5)
        return bbad("v17 mech one-bit8/run odd bit");
    /* 2474 infantry MP. */
    b.units[4].inf_move_mp = 8;
    b.units[4].inf_armor = 1;
    if (battle_mp_budget(&b, 4, 0) != 6)
        return bbad("v17 inf MP 8");
    b.units[4].inf_armor = 2;
    if (battle_mp_budget(&b, 4, 0) != 3)
        return bbad("v17 inf armor halve");
    b.units[4].inf_move_mp = 1;
    b.units[4].inf_armor = 1;
    if (battle_mp_budget(&b, 4, 0) != 3)
        return bbad("v17 inf MP floor3");
    b.units[16].inf_move_mp = 8;
    if (battle_mp_budget(&b, 16, 0) != 6)
        return bbad("v17 enemy inf flat6");
    /* Order entry high-nibble packing: Xhi bits 8-11 at low nibble of byte1,
     * Yhi bits 12-15 at high nibble (193B unpack). */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "MECH", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    0x245, 0x3067);
    battle_ai_plan_unit(&b, 0);
    if (b.order_queue[0][0][1] != 0x32 ||
        b.order_queue[0][0][2] != 0x45 || b.order_queue[0][0][3] != 0x67)
        return bbad("v17 order entry high-nibble packing");
    b.units[0].x = 0x245; b.units[0].y = 0x3067;
    battle_order_queue_consume(&b);
    if (b.order_queue[0][0][0] != 0xFF)
        return bbad("v17 order queue consume high-nibble match");
    /* 0F24 range band (Med Laser index 0x0F: short 6/med 9/long 12; target
     * slot 4 is infantry class so no mech-target sub-tile nudge). */
    b.units[0].x = 0; b.units[0].y = 0;
    b.units[4].x = 11; b.units[4].y = 0;
    if (battle_range_band(&b, 0, 4, 0x0F, combat_weapons) != 0)
        return bbad("v17 range band short");
    b.units[4].x = 13;
    if (battle_range_band(&b, 0, 4, 0x0F, combat_weapons) != 1)
        return bbad("v17 range band medium");
    b.units[4].x = 18;
    if (battle_range_band(&b, 0, 4, 0x0F, combat_weapons) != 2)
        return bbad("v17 range band long");
    b.units[4].x = 25;
    if (battle_range_band(&b, 0, 4, 0x0F, combat_weapons) != 3)
        return bbad("v17 range band out");
    /* 1AE8:0F08 order queue consume rows 0..0xB only. */
    battle_init(&b);
    b.units[0].x = 13; b.units[0].y = 14;
    b.order_queue[0][0][0] = 1; b.order_queue[0][0][1] = 0;
    b.order_queue[0][0][2] = 13; b.order_queue[0][0][3] = 14;
    b.order_queue[0][1][0] = 0; b.order_queue[0][1][2] = 5;
    b.order_queue[0][1][3] = 6;
    b.order_queue[0][2][0] = 2; b.order_queue[0][2][2] = 7;
    b.order_queue[0][2][3] = 8;
    b.units[12].x = 1; b.units[12].y = 2;
    b.order_queue[12][0][0] = 1; b.order_queue[12][0][2] = 1;
    b.order_queue[12][0][3] = 2;
    battle_order_queue_consume(&b);
    if (b.order_queue[0][0][0] != 0 || b.order_queue[0][0][2] != 5 ||
        b.order_queue[0][0][3] != 6 || b.order_queue[0][1][0] != 2 ||
        b.order_queue[0][1][2] != 7 || b.order_queue[0][11][0] != 0xFF)
        return bbad("v17 order queue shift/pop");
    if (b.order_queue[12][0][0] != 1)
        return bbad("v17 order queue rows>=12 untouched");
    return 0;
}

static int battle_selftest_v18_ai_round(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    u8 rng[3] = { 4, 3, 2 };
    int shots;
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "MECH", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20, 20, 0);
    b.units[0].crit_slots[0] = 0x18; /* raw -> weapon idx 0x17; score8 */
    b.units[0].ammo_stage[0] = 1;
    b.units[0].walk_mp = 4;
    b.units[0].actuators[0] = 0x07; /* bits 4/2/1 set, bit8 clear -> MP1, no kick */
    b.units[0].actuators[1] = 0x07;
    b.units[12].walk_mp = 4;
    b.units[12].actuators[0] = 0;
    b.units[12].actuators[1] = 0;
    battle_ai_plan_all(&b);
    if (b.target_table[0][0] != 12 || b.target_table[0][11] != 12 ||
        b.target_table[12][11] != 0)
        return bbad("v18 AI plan target rows");
    battle_build_path(&b, 0);
    if ((s8)b.path_steps[0][0] != 1 || b.path_steps[0][1] != 0 ||
        b.path_steps[0][2] != 0x02)
        return bbad("v18 AI path build (MP1 step)");
    shots = battle_run_round_ai(&b, rng, combat_weapons);
    if (shots < 1)
        return bbad("v18 AI round fired");
    /* End-of-round 0FAE:0C63 cleanup clears the 0x80 consume mark (alive
     * target remains 12; dead target would become FF). */
    if (b.target_table[0][0] != 12)
        return bbad("v18 stage cell cleanup");
    if (b.units[0].x != 1 || b.units[0].y != 0 ||
        b.units[0].round_count != 1 || b.units[0].path_index != 1)
        return bbad("v18 movement/path cursor");
    if (b.target_table[0][11] != 0xFF)
        return bbad("v18 stage11 kick skip actuator bit8");
    return 0;
}

static int battle_selftest_v19_executor_semantics(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    BattleShot s;
    u8 rng[3] = { 4, 3, 2 };
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "MECH", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20, 20, 0);
    b.units[0].crit_slots[0] = 0x18; /* score8, weapon idx0x17 range band2 */
    b.units[0].ammo_stage[0] = 2;
    b.units[0].walk_mp = 4;
    b.units[0].actuators[0] = 0x07; /* bit8 clear -> MP1, no kick */
    b.units[0].actuators[1] = 0x07;
    b.units[0].round_count = 3; /* stale; battle_round_begin must clear */
    b.units[12].walk_mp = 4;
    b.units[12].heat_vis = 0;
    if (battle_run_round_ai(&b, rng, combat_weapons) < 1)
        return bbad("v19 AI round1 fired");
    if (b.units[0].round_count != 1)
        return bbad("v19 round_count reset per round (G1)");
    if (b.units[0].ammo_stage[0] != 1)
        return bbad("v19 ammo gate decrement (G3)");
    /* battle_round_begin clears both per-call arrays (1AE8:0034). */
    b.units[0].round_count = 5;
    b.units[0].path_index = 3;
    battle_round_begin(&b);
    if (b.units[0].round_count != 0 || b.units[0].path_index != 0)
        return bbad("v19 round_begin clears per-call counters (G1)");
    b.units[0].round_count = 4; /* stale again; round2 must reset before use */
    if (battle_run_round_ai(&b, rng, combat_weapons) < 1)
        return bbad("v19 AI round2 fired");
    if (b.units[0].ammo_stage[0] != 0)
        return bbad("v19 ammo gate reaches 0");
    /* Third round: stage 0 now blocked by ammo_stage[0]==0 (picker FF) and
     * actuators lack bit8 so stage 0xB kick is skipped -> no shot. */
    if (battle_run_round_ai(&b, rng, combat_weapons) != 0)
        return bbad("v19 depleted ammo blocks fire");

    /* Direct exec TN pins: band*2+4 (not a->action), target 2D1A term,
     * actuator popcounts on kick. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "D", ARM20, ARM20, 4, 0);
    b.units[0].move_mode = 0; /* Walk: +1 */
    b.units[0].heat = 0;
    b.units[0].story_byte = 0;
    b.units[0].skill = 7; /* exec must ignore legacy a->skill for 2D1A */
    b.units[12].heat_vis = 0;
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    s = battle_fire_shot_exec(&b, 0, 12, 0x10, rng, combat_weapons, 1, 4);
    /* base 1*2+4=6; 2D1A[4]=1; move_mode+1=+1 -> 8 */
    if (s.tn != 8)
        return bbad("v19 exec TN band+target-move term (G4/G6)");
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    s = battle_fire_shot_exec(&b, 0, 12, 0x10, rng, combat_weapons, 1, 10);
    /* base 6; 2D1A[10]=4; +1 -> 11 */
    if (s.tn != 11)
        return bbad("v19 exec 2D1A ladder index 10 (G6)");
    b.units[0].move_mode = 0xFF; /* stationary +0 */
    b.units[0].actuators[0] = 0x00; /* popcount 3 */
    b.units[0].actuators[1] = 0x00; /* popcount 3 */
    b.units[12].round_count = 0;
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    s = battle_fire_shot_exec(&b, 0, 12, 0x20, rng, combat_weapons, 3, 0);
    /* kick: 3 + 3 + 3 = 9 (+ move_mode 0 + 2D1A[0]=0) */
    if (s.tn != 9)
        return bbad("v19 exec kick actuator popcounts (G5)");
    if (combat_target_move_tn(0) != 0 || combat_target_move_tn(4) != 1 ||
        combat_target_move_tn(10) != 4 || combat_target_move_tn(12) != 4)
        return bbad("v19 combat_target_move_tn ladder");

    /* Signed heat cap/plan edge (G7): 0x80 is negative -> not >=0x1E. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "MECH", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20, 4, 0);
    b.units[0].crit_slots[0] = 0x10;
    b.units[0].ammo_stage[0] = 1;
    b.units[0].heat = 0x80;
    battle_ai_plan_unit(&b, 0);
    if (b.target_table[0][0] != 12)
        return bbad("v19 signed heat cap edge (G7)");
    return 0;
}

static int battle_selftest_v20_manual_plan(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    u8 list[12];
    u8 rng[3] = { 4, 3, 2 };
    int i, n, shots;
    /* F1/F2 move_prepare */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "B", ARM20, ARM20, 4, 0);
    b.order_clear_flag[0] = 1;
    b.order_queue[0][0][0] = 0; b.order_queue[0][0][1] = 0;
    b.order_queue[0][0][2] = 5; b.order_queue[0][0][3] = 6;
    b.order_queue[0][1][0] = 1;
    battle_manual_move_prepare(&b, 0);
    for (i = 0; i < BATTLE_ORDER_BYTES; i++)
        if (b.order_queue[0][i / 4][i % 4] != 0xFF)
            return bbad("v20 F1 move_prepare clear row");
    if (b.order_clear_flag[0] != 0)
        return bbad("v20 F1 move_prepare clear flag");
    b.order_clear_flag[11] = 1;
    b.order_queue[12][0][0] = 1;
    battle_manual_move_prepare(&b, 12);
    if (b.order_queue[12][0][0] != 1 || b.order_clear_flag[11] != 1)
        return bbad("v20 F2 move_prepare slot>=0xC no-op");
    /* F3/F4/F5 move_check */
    battle_init(&b);
    b.units[0].jump_mp = 0;
    b.order_queue[0][0][0] = 0;
    if (battle_manual_move_check(&b, 0, 2) != 1)
        return bbad("v20 F3a jump gate C756=0");
    b.units[0].jump_mp = 6;
    if (battle_manual_move_check(&b, 0, 2) != 0)
        return bbad("v20 F3b jump allowed");
    b.order_queue[0][0][0] = 1;
    if (battle_manual_move_check(&b, 0, 1) != 1)
        return bbad("v20 F4 same-mode exit");
    if (battle_manual_move_check(&b, 4, 2) != 2)
        return bbad("v20 F5 slot>=4 bypass");
    /* F6/F7/F8 order_insert */
    battle_init(&b);
    b.units[0].move_mode = 0xFF;
    if (battle_manual_order_insert(&b, 0, 1, 0x245, 0x3067) != 1)
        return bbad("v20 F6 insert return");
    if (b.order_queue[0][0][0] != 0x01 ||
        b.order_queue[0][0][1] != 0x32 ||
        b.order_queue[0][0][2] != 0x45 ||
        b.order_queue[0][0][3] != 0x67)
        return bbad("v20 F6 insert packed bytes");
    if (b.units[0].move_mode != 0x01)
        return bbad("v20 F6 move_mode mirror sync");
    if (battle_manual_order_insert(&b, 0, 0, 0x245, 0x3067) != 0)
        return bbad("v20 F7 duplicate suppress");
    if (b.order_queue[0][0][0] != 0x01 || b.order_queue[0][1][0] != 0xFF)
        return bbad("v20 F7 duplicate keeps entry0");
    for (i = 0; i < 12; i++) {
        b.order_queue[1][i][0] = 1;
        b.order_queue[1][i][1] = 0;
        b.order_queue[1][i][2] = (u8)(i + 1);
        b.order_queue[1][i][3] = 0;
    }
    if (battle_manual_order_insert(&b, 1, 0, 0x99, 0x99) != -1)
        return bbad("v20 F8 row-full guard");
    if (b.order_queue[2][0][0] != 0xFF)
        return bbad("v20 F8 row-full no next-row write");
    /* F9/F10 heat cap */
    battle_init(&b);
    b.units[0].heat = 0x1E;
    b.target_table[0][0] = 12;
    b.target_table[0][1] = 0xFF;
    if (battle_manual_attack_heat_cap(&b, 0) != 1 ||
        b.target_table[0][0] != 0x8C || b.target_table[0][1] != 0xFF)
        return bbad("v20 F9 heat cap ==0x1E OR 0x80");
    b.units[0].heat = 0x1D;
    if (battle_manual_attack_heat_cap(&b, 0) != 0)
        return bbad("v20 F10 heat cap !=0x1D");
    /* F11 attack_list */
    battle_init(&b);
    b.units[0].crit_slots[0] = 0x11;
    b.units[0].crit_slots[1] = 0x92;
    b.units[0].crit_slots[2] = 0x0F;
    b.units[0].crit_slots[3] = 0x21;
    n = battle_manual_attack_list(&b, 0, list);
    if (n != 2 || list[0] != 0x11 || list[1] != 0x92)
        return bbad("v20 F11 attack_list");
    /* F12/F13/F14 attack_stage + can_fire */
    battle_init(&b);
    b.units[12].alive = 1;
    b.target_table[0][0] = 12;
    if (battle_manual_attack_stage(&b, 0, 0, 0x91) != 0 ||
        b.target_table[0][0] != 0xFF)
        return bbad("v20 F12 raw bit7 -> FF");
    b.units[12].alive = 0;
    b.target_table[0][0] = 12;
    if (battle_manual_attack_stage(&b, 0, 0, 0x11) != 0 ||
        b.target_table[0][0] != 0xFF)
        return bbad("v20 F13 dead target -> FF");
    b.units[12].alive = 1;
    b.target_table[0][0] = 0x8C;
    b.units[0].ammo_stage[0] = 1;
    if (battle_manual_attack_stage(&b, 0, 0, 0x11) != 1 ||
        b.target_table[0][0] != 0x0C)
        return bbad("v20 F14 stage clears 0x80");
    if (battle_manual_attack_can_fire(&b, 0, 0) != 1)
        return bbad("v20 F14 can_fire ammo!=0");
    b.units[0].ammo_stage[0] = 0;
    if (battle_manual_attack_can_fire(&b, 0, 0) != 0)
        return bbad("v20 F14 can_fire ammo==0");
    /* F15/F16 picker */
    battle_init(&b);
    b.units[13].alive = 1;
    b.units[12].alive = 1;
    b.units[23].alive = 1;
    b.target_table[0][0] = 0xFF;
    b.picker_cursor = 0x0D;
    if (battle_picker_step(&b, 0, 0, 0) != 0 ||
        b.target_table[0][0] != 0x0D || b.picker_cursor != 0x0D)
        return bbad("v20 F15 picker select");
    b.picker_cursor = 0x17;
    if (battle_picker_step(&b, 0, 0, 1) != 1 || b.picker_cursor != 0x0C)
        return bbad("v20 F16 picker next wrap");
    if (battle_picker_step(&b, 0, 0, 2) != 0 ||
        b.target_table[0][0] != 0xFF)
        return bbad("v20 F16 picker cancel FF");
    /* Manual round executor: manual order is preserved (no AI plan), moves,
     * fires, consumes order and decrements ammo. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", ARM20, ARM20, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "B", ARM20, ARM20, 4, 0);
    b.units[0].crit_slots[0] = 0x10;
    b.units[0].ammo_stage[0] = 2;
    b.units[0].walk_mp = 4;
    b.units[0].actuators[0] = 0x07;
    b.units[0].actuators[1] = 0x07;
    b.units[12].heat_vis = 0;
    b.target_table[0][0] = 12;
    if (battle_manual_order_insert(&b, 0, 1, 1, 0) != 1)
        return bbad("v20 manual order insert");
    shots = battle_run_round_manual(&b, rng, combat_weapons);
    if (shots < 1)
        return bbad("v20 manual round fired");
    if (b.plan_source != BATTLE_PLAN_MANUAL || b.units[0].x != 1 ||
        b.units[0].round_count != 1 || b.units[0].ammo_stage[0] != 1)
        return bbad("v20 manual round state");
    if (b.order_queue[0][0][0] != 0xFF)
        return bbad("v20 manual order consumed at destination");
    return 0;
}

static int battle_selftest_v21_map_los(void)
{
    BattleState b;
    int i;
    /* dir8 direction mapping (207F:0971 + table) */
    if (battle_dir8(26, 12, 28, 12) != 2 ||
        battle_dir8(26, 12, 26, 14) != 4 ||
        battle_dir8(26, 12, 24, 12) != 6 ||
        battle_dir8(26, 12, 26, 10) != 0 ||
        battle_dir8(26, 12, 28, 10) != 1 ||
        battle_dir8(0x0215, 0xC03A, 0x0224, 0xC046) != 3 ||
        battle_dir8(26, 12, 26, 12) != -1)
        return bbad("v21 dir8 mapping");
    /* packed word unpack helpers */
    if (battle_unpack_x(0x0215) != 277 || battle_unpack_y(0xC03A) != 1594)
        return bbad("v21 unpack base-128");

    /* L1 dummy early-out */
    battle_init(&b);
    b.map.len = BATTLE_MAP_MAX;
    b.map.gate = 1;
    b.room_active = 1;
    b.cursor_x = 0x1A; b.cursor_y = 0x0C;
    battle_map_update_base(&b);
    if (b.map.base != 0xC7)
        return bbad("v21 1DF8 base");
    b.map.props[b.map.base + 0x96] = 1;
    if (battle_los_1bfe(&b, 0x0D, 0x1E, 0x0C) != 1)
        return bbad("v21 L1 dummy early-out");
    /* L2 start blocked */
    b.room_active = 0;
    if (battle_los_1bfe(&b, 12, 0x1E, 0x0C) != 0)
        return bbad("v21 L2 start blocked");
    /* L3 clear east */
    b.map.props[b.map.base + 0x96] = 0;
    if (battle_los_1bfe(&b, 12, 0x1C, 0x0C) != 1)
        return bbad("v21 L3 clear east");
    /* L4 mid blocked */
    b.map.props[b.map.base + 0x97] = 1;
    if (battle_los_1bfe(&b, 12, 0x1C, 0x0C) != 0)
        return bbad("v21 L4 mid blocked");
    b.map.props[b.map.base + 0x97] = 0;
    /* L5 rowstep */
    if (battle_los_1bfe(&b, 12, 0x1A, 0x0E) != 1)
        return bbad("v21 L5a rowstep clear");
    b.map.props[b.map.base + 0xAE] = 1;
    if (battle_los_1bfe(&b, 12, 0x1A, 0x0E) != 0)
        return bbad("v21 L5b rowstep blocked");
    b.map.props[b.map.base + 0xAE] = 0;
    /* L6 carry 0x7F -> 0x100 */
    b.cursor_x = 0x7F; b.cursor_y = 12;
    if (battle_los_1bfe(&b, 12, 0x100, 12) != 1)
        return bbad("v21 L6 carry");
    /* L7 no iteration cap: 230 steps */
    b.cursor_x = 26; b.cursor_y = 12;
    if (battle_los_1bfe(&b, 12, 0x100, 12) != 1)
        return bbad("v21 L7 no cap");
    /* gate edge: prop == gate is blocked */
    b.cursor_x = 26; b.cursor_y = 12;
    for (i = 0; i < BATTLE_MAP_MAX; i++)
        b.map.props[i] = 0;
    b.map.props[b.map.base + 0x96] = 5;
    b.map.gate = 5;
    if (battle_los_1bfe(&b, 12, 0x1E, 0x0C) != 0)
        return bbad("v21 blocked iff prop>=gate");
    return 0;
}

static int battle_selftest_v22_step_path(void)
{
    BattleState b;
    int i;
    /* S1 anim off: keeps 315A, clears 315C; non-mech slot 0xA0 skips 16AB */
    battle_init(&b);
    b.facing[0x20] = 2;
    b.cursor_x = 26; b.cursor_y = 12;
    b.step_cursor_x = 26; b.step_cursor_y = 12;
    b.anim_timer = 5; b.anim_parity = 8;
    battle_step_0006(&b, 0xA0, 28, 12, 26, 12, 0);
    if (b.anim_timer != 5 || b.anim_parity != 0 ||
        b.facing[0x20] != 2 || b.step_cursor_x != 27 ||
        b.step_cursor_y != 12 || b.step_dx != 1 || b.step_dy != 0)
        return bbad("v22 S1 0006 anim=0 commit");
    /* S2 countdown: anim=1 decrements; 0 -> 0x1E and parity ^= 8 */
    battle_init(&b);
    b.facing[0x20] = 2;
    b.cursor_x = 26; b.cursor_y = 12;
    b.step_cursor_x = 26; b.step_cursor_y = 12;
    b.anim_timer = 2; b.anim_parity = 0;
    battle_step_0006(&b, 0xA0, 28, 12, 26, 12, 1);
    if (b.anim_timer != 1 || b.anim_parity != 0)
        return bbad("v22 S2a countdown decrement");
    b.step_cursor_x = 26; b.step_cursor_y = 12;
    battle_step_0006(&b, 0xA0, 28, 12, 26, 12, 1);
    if (b.anim_timer != 0x1E || b.anim_parity != 8)
        return bbad("v22 S2b countdown reload/parity");
    /* S3 ring order: facing0 target west (dir6, lerp dir7); only 0x96 passable
     * among candidates -> cumulative k5 dir6 commits; then only 0x97 passable
     * -> k4 dir1 commits. */
    battle_init(&b);
    b.map.gate = 1;
    for (i = 0; i < BATTLE_MAP_MAX; i++) b.map.props[i] = 1;
    b.map.props[0x96] = 0;
    b.facing[0x20] = 0;
    b.cursor_x = 26; b.cursor_y = 12;
    b.step_cursor_x = 26; b.step_cursor_y = 12;
    battle_step_0006(&b, 0xA0, 24, 12, 26, 12, 0);
    if (b.facing[0x20] != 6 || b.step_cursor_x != 25 ||
        b.step_dy != 0 || b.step_dx != -1)
        return bbad("v22 S3a ring cumulative commit dir6");
    battle_init(&b);
    b.map.gate = 1;
    for (i = 0; i < BATTLE_MAP_MAX; i++) b.map.props[i] = 1;
    b.map.props[0x7F] = 0;
    b.facing[0x20] = 0;
    b.cursor_x = 26; b.cursor_y = 12;
    b.step_cursor_x = 26; b.step_cursor_y = 12;
    battle_step_0006(&b, 0xA0, 24, 12, 26, 12, 0);
    if (b.facing[0x20] != 1 || b.step_cursor_x != 27 ||
        b.step_cursor_y != 11 || b.step_dx != 1 || b.step_dy != -1)
        return bbad("v22 S3b ring cumulative commit dir1");
    /* S4 mech recheck: slot 0x80 (mech flag via &0x7F<4, skips 16AB);
     * candidate 0x97 passable but recheck 0x96 blocked -> reject all; then
     * unblock 0x96 -> commits. */
    battle_init(&b);
    b.map.gate = 1;
    for (i = 0; i < BATTLE_MAP_MAX; i++) b.map.props[i] = 1;
    b.map.props[0x97] = 0;
    b.facing[0x00] = 1;
    b.cursor_x = 26; b.cursor_y = 12;
    b.step_cursor_x = 26; b.step_cursor_y = 12;
    battle_step_0006(&b, 0x80, 28, 12, 26, 12, 0);
    if (b.facing[0x00] != 1 || b.step_cursor_x != 26 ||
        b.step_cursor_y != 12 || b.step_dx != 0 || b.step_dy != 0)
        return bbad("v22 S4a mech recheck reject");
    b.map.props[0x96] = 0;
    battle_step_0006(&b, 0x80, 28, 12, 26, 12, 0);
    if (b.facing[0x00] != 2 || b.step_cursor_x != 27 ||
        b.step_cursor_y != 12 || b.step_dx != 1 || b.step_dy != 0)
        return bbad("v22 S4b mech recheck accept");
    /* S8 all blocked -> no writes */
    battle_init(&b);
    b.map.gate = 1;
    for (i = 0; i < BATTLE_MAP_MAX; i++) b.map.props[i] = 1;
    b.facing[0x20] = 3;
    b.cursor_x = 26; b.cursor_y = 12;
    b.step_cursor_x = 26; b.step_cursor_y = 12;
    battle_step_0006(&b, 0xA0, 28, 12, 26, 12, 0);
    if (b.facing[0x20] != 3 || b.step_cursor_x != 26 ||
        b.step_dx != 0 || b.step_dy != 0)
        return bbad("v22 S8 all-blocked no writes");

    /* P1 193B cost 2 per step, MP floor: walk_mp 3, prop 0x01 at idx 0x97 */
    battle_init(&b);
    b.map.gate = 0x55;
    for (i = 0; i < BATTLE_MAP_MAX; i++) b.map.props[i] = 0;
    b.map.props[0x97] = 0x01;
    b.units[0].alive = 1;
    b.units[0].x = 26; b.units[0].y = 12;
    b.units[0].walk_mp = 3;
    b.units[0].actuators[0] = 0x0F;
    b.units[0].actuators[1] = 0x0F;
    b.order_queue[0][0][0] = 0; /* Walk */
    b.order_queue[0][0][1] = 0;
    b.order_queue[0][0][2] = 30; b.order_queue[0][0][3] = 12;
    battle_build_path(&b, 0);
    if (b.path_steps[0][0] != 1 || b.path_steps[0][1] != 0 ||
        b.path_steps[0][2] != 1 || b.path_steps[0][3] != 0 ||
        b.path_steps[0][4] != 0x02 || b.move_mp != 0)
        return bbad("v22 P1 193B cost2/floor");
    /* P2 parity XOR: cursor_x odd + trace_x odd -> mask 0x03^0x0A=0x09;
     * prop 0x02 at idx 0x98 -> mask&prop ==0 -> cost 1. */
    battle_init(&b);
    b.map.gate = 0x55;
    for (i = 0; i < BATTLE_MAP_MAX; i++) b.map.props[i] = 0;
    b.map.props[0x98] = 0x02;
    b.units[0].alive = 1;
    b.units[0].x = 27; b.units[0].y = 12;
    b.units[0].walk_mp = 2;
    b.units[0].actuators[0] = 0x0F;
    b.units[0].actuators[1] = 0x0F;
    b.order_queue[0][0][0] = 0;
    b.order_queue[0][0][1] = 0;
    b.order_queue[0][0][2] = 40; b.order_queue[0][0][3] = 12;
    battle_build_path(&b, 0);
    /* mp2: cost1 first step -> second step fits (2 pairs); without XOR the
     * first step would cost 2 and only 1 pair would fit. */
    if (b.path_steps[0][0] != 1 || b.path_steps[0][2] != 1 ||
        b.path_steps[0][4] != 0x02 || b.move_mp != 0)
        return bbad("v22 P2 parity mask XOR cost");
    /* P3 Jump ignores terrain cost: mode2, prop 0x21 -> cost 1 each */
    battle_init(&b);
    b.map.gate = 0x55;
    for (i = 0; i < BATTLE_MAP_MAX; i++) b.map.props[i] = 0;
    b.map.props[0x97] = 0x21;
    b.units[0].alive = 1;
    b.units[0].x = 26; b.units[0].y = 12;
    b.units[0].jump_mp = 3;
    b.units[0].move_mode = 2;
    b.order_queue[0][0][0] = 2; /* Jump */
    b.order_queue[0][0][1] = 0;
    b.order_queue[0][0][2] = 30; b.order_queue[0][0][3] = 12;
    battle_build_path(&b, 0);
    if (b.path_steps[0][0] != 1 || b.path_steps[0][2] != 1 ||
        b.path_steps[0][4] != 1 || b.path_steps[0][6] != 0x02 ||
        b.move_mp != 0)
        return bbad("v22 P3 jump terrain ignore");
    /* P5 first FF stops scan (entry2 after FF ignored) */
    battle_init(&b);
    b.units[0].alive = 1;
    b.units[0].x = 26; b.units[0].y = 12;
    b.units[0].walk_mp = 6;
    b.units[0].actuators[0] = 0x0F;
    b.units[0].actuators[1] = 0x0F;
    b.order_queue[0][0][0] = 0;
    b.order_queue[0][0][1] = 0;
    b.order_queue[0][0][2] = 26; b.order_queue[0][0][3] = 12; /* current */
    b.order_queue[0][1][0] = 0xFF;
    b.order_queue[0][2][0] = 0;
    b.order_queue[0][2][1] = 0;
    b.order_queue[0][2][2] = 30; b.order_queue[0][2][3] = 12;
    battle_build_path(&b, 0);
    if (b.path_steps[0][0] != 0x02)
        return bbad("v22 P5 first FF stops order scan");
    /* P6 facing writeback quirk: entry facing 5 restored after recompute */
    battle_init(&b);
    b.facing[0] = 5;
    b.units[0].alive = 1;
    b.units[0].x = 26; b.units[0].y = 12;
    b.units[0].walk_mp = 2;
    b.units[0].actuators[0] = 0x0F;
    b.units[0].actuators[1] = 0x0F;
    b.order_queue[0][0][0] = 0;
    b.order_queue[0][0][1] = 0;
    b.order_queue[0][0][2] = 28; b.order_queue[0][0][3] = 12;
    battle_build_path(&b, 0);
    if (b.facing[0] != 5 || b.path_steps[0][0] != 1 || b.path_steps[0][1] != 0)
        return bbad("v22 P6 facing writeback quirk");
    return 0;
}

static int battle_selftest_v23_planner_dest(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    static const u8 CRIT0[9] =
        { 0x11, 0x10, 0x10, 0x12, 0x11, 0x10, 0x10, 0x18, 0x18 };
    static const u8 CRIT1[3] = { 0x11, 0x1F, 0x20 };
    BattleState b;
    int i;
    battle_init(&b);
    /* v1 live GAME5 round-1 plan replay (open map -> LoS clear) */
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "CHAMELEON", ARM20, ARM20,
                    0x0215, 0xC03A);
    battle_add_unit(&b, 1, SIDE_PARTY, KIND_MECH, "COMMANDO", ARM20, ARM20,
                    0x0215, 0xC040);
    battle_add_unit(&b, 17, SIDE_ENEMY, KIND_HUMAN, "H", ARM20, ARM20,
                    0x0224, 0xC046);
    battle_add_unit(&b, 20, SIDE_ENEMY, KIND_HUMAN, "H2", ARM20, ARM20,
                    0x0225, 0xC046);
    battle_add_unit(&b, 22, SIDE_ENEMY, KIND_HUMAN, "H3", ARM20, ARM20,
                    0x0226, 0xC046);
    for (i = 0; i < 9; i++)
        b.units[0].crit_slots[i] = CRIT0[i];
    b.units[0].heat = 0;
    b.units[0].ammo_stage[0] = 1; /* stage9 blocked via no 10th weapon */
    for (i = 0; i < 9; i++)
        b.units[0].ammo_stage[i] = 1;
    b.units[0].ammo_stage[9] = 0;
    battle_ai_plan_unit(&b, 0);
    if (b.order_queue[0][0][0] != 0x01 ||
        b.order_queue[0][0][1] != 0xC2 ||
        b.order_queue[0][0][2] != 0x20 ||
        b.order_queue[0][0][3] != 0x45)
        return bbad("v23 live slot0 order 01 c2 20 45");
    for (i = 0; i < 12; i++) {
        u8 want = (i < 9 || i == 11) ? 0x11 : 0xFF;
        if (b.target_table[0][i] != want)
            return bbad("v23 live slot0 target row");
    }
    for (i = 0; i < 3; i++)
        b.units[1].crit_slots[i] = CRIT1[i];
    for (i = 0; i < 3; i++)
        b.units[1].ammo_stage[i] = 1;
    b.units[1].heat = 0;
    battle_ai_plan_unit(&b, 1);
    if (b.order_queue[1][0][0] != 0x01 ||
        b.order_queue[1][0][1] != 0xC2 ||
        b.order_queue[1][0][2] != 0x1E ||
        b.order_queue[1][0][3] != 0x49)
        return bbad("v23 live slot1 order 01 c2 1e 49");
    for (i = 0; i < 12; i++) {
        u8 want = (i < 3 || i == 11) ? 0x11 : 0xFF;
        if (b.target_table[1][i] != want)
            return bbad("v23 live slot1 target row");
    }
    /* enemy infantry 17 -> target slot1, +/-6 branch order 00 c2 2a 4c */
    battle_ai_plan_unit(&b, 17);
    if (b.order_queue[17][0][0] != 0x00 ||
        b.order_queue[17][0][1] != 0xC2 ||
        b.order_queue[17][0][2] != 0x2A ||
        b.order_queue[17][0][3] != 0x4C)
        return bbad("v23 live infantry17 order 00 c2 2a 4c");
    if (b.target_table[17][0] != 0x01 || b.target_table[17][1] != 0xFF)
        return bbad("v23 live infantry17 target row");
    battle_ai_plan_unit(&b, 20);
    if (b.order_queue[20][0][2] != 0x2B ||
        b.order_queue[20][0][3] != 0x4C)
        return bbad("v23 live infantry20 order 00 c2 2b 4c");
    battle_ai_plan_unit(&b, 22);
    if (b.order_queue[22][0][2] != 0x2C ||
        b.order_queue[22][0][3] != 0x4C)
        return bbad("v23 live infantry22 order 00 c2 2c 4c");

    /* +/-6 carry vector: cursor 0x027F,0xC07F +6 -> 0x0305,0xD005 */
    battle_init(&b);
    battle_add_unit(&b, 4, SIDE_PARTY, KIND_HUMAN, "INF", ARM20, ARM20,
                    0x027F, 0xC07F);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "M", ARM20, ARM20,
                    0x0215, 0xC03A);
    b.units[4].equipped_weapon = 0x10;
    battle_ai_plan_unit(&b, 4);
    if (b.order_queue[4][0][0] != 0x00 ||
        b.order_queue[4][0][1] != 0xD3 ||
        b.order_queue[4][0][2] != 0x05 ||
        b.order_queue[4][0][3] != 0x05)
        return bbad("v23 +/-6 carry 0x0305,0xD005");
    if (b.target_table[4][0] != 12)
        return bbad("v23 +/-6 target12");

    /* 0F24 range band vectors (packed) */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "A", ARM20, ARM20,
                    0x0215, 0xC03A);
    battle_add_unit(&b, 17, SIDE_ENEMY, KIND_HUMAN, "H", ARM20, ARM20,
                    0x0224, 0xC046);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "M", ARM20, ARM20,
                    0x0226, 0xC048);
    if (battle_range_band(&b, 0, 17, 0x10, combat_weapons) != 1)
        return bbad("v23 0F24 band med Laser dist19");
    if (battle_range_band(&b, 0, 17, 0x18, combat_weapons) != 3)
        return bbad("v23 0F24 band long12 dist19 out");
    if (battle_range_band(&b, 0, 17, 0x20, combat_weapons) != 3)
        return bbad("v23 0F24 kick special out");
    if (battle_range_band(&b, 0, 12, 0x10, combat_weapons) != 1)
        return bbad("v23 0F24 mech nudge 22->20 band1");

    /* 16AB occupancy/adjacency and attack branch */
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "M", ARM20, ARM20, 11, 10);
    b.cursor_x = 10; b.cursor_y = 10;
    if (battle_move_blocker_16ab(&b, 0, 3, -2, 0) != 1)
        return bbad("v23 16AB mech adjacency blocked");
    b.units[12].y = 11;
    if (battle_move_blocker_16ab(&b, 0, 0, 0, 0) != 0)
        return bbad("v23 16AB mech diff Y clear");
    b.units[12].y = 10;
    b.units[12].alive = 0;
    if (battle_move_blocker_16ab(&b, 0, 0, 0, 0) != 0)
        return bbad("v23 16AB mech dead skip");
    /* infantry exact occupancy and mech-adjacency second pass */
    battle_init(&b);
    battle_add_unit(&b, 4, SIDE_PARTY, KIND_HUMAN, "I", ARM20, ARM20, 20, 20);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "E", ARM20, ARM20, 20, 20);
    b.cursor_x = 20; b.cursor_y = 20;
    if (battle_move_blocker_16ab(&b, 4, 0, 0, 0) != 1)
        return bbad("v23 16AB infantry occupancy");
    b.units[16].alive = 0;
    b.units[16].x = 0xFFFF; b.units[16].y = 0xFFFF;
    if (battle_move_blocker_16ab(&b, 4, 0, 0, 0) != 0)
        return bbad("v23 16AB infantry self exclude");
    b.units[12].alive = 1;
    b.units[12].x = 21; b.units[12].y = 20;
    if (battle_move_blocker_16ab(&b, 4, 0, 0, 0) != 1)
        return bbad("v23 16AB infantry mech-adjacent");
    b.units[12].x = 18;
    if (battle_move_blocker_16ab(&b, 4, 0, 0, 0) != 0)
        return bbad("v23 16AB infantry mech-distance2 clear");
    /* attack branch (mech actor kills adjacent enemy infantry; rec>=2 keeps guard) */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20, 10, 10);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "E", ARM20, ARM20, 11, 10);
    b.cursor_x = 10; b.cursor_y = 10;
    b.combat_active = 1;
    if (battle_move_blocker_16ab(&b, 0, 0, 0, 1) != 0)
        return bbad("v23 16AB attack branch returns clear");
    if (b.units[16].alive != 0 || b.units[16].display_409a != 0x7E ||
        b.units[16].d55e != 0 || b.units[16].alive != 0 ||
        b.infantry_records[8][0x00] != 0xFF ||
        b.infantry_records[8][0x0F] != 0 || b.combat_active != 1)
        return bbad("v23 16AB attack kill writes rec>=2");
    /* enemy mech actor kills party infantry record0 -> 014A cleared */
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "M", ARM20, ARM20, 10, 10);
    battle_add_unit(&b, 4, SIDE_PARTY, KIND_HUMAN, "I", ARM20, ARM20, 11, 10);
    b.cursor_x = 10; b.cursor_y = 10;
    b.combat_active = 1;
    if (battle_move_blocker_16ab(&b, 12, 0, 0, 1) != 0)
        return bbad("v23 16AB attack2 returns clear");
    if (b.units[4].alive != 0 || b.infantry_records[0][0x00] != 0xFF ||
        b.infantry_records[0][0x0F] != 0 || b.combat_active != 0)
        return bbad("v23 16AB attack rec<2 clears 014A");
    return 0;
}

static int battle_selftest_v24_live_round4(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    u8 rng[3] = { 0x69, 0x0D, 0x0B };
    int i;
    /* 1DF8 map.base from cursor low bytes (capture4 GAME5 map bases). */
    battle_init(&b);
    b.cursor_x = 0x0215; b.cursor_y = 0xC033;
    battle_map_update_base(&b);
    if (b.map.base != 0x4C) return bbad("v24 1DF8 base 4c");
    b.cursor_x = 0x0215; b.cursor_y = 0xC039;
    battle_map_update_base(&b);
    if (b.map.base != 0x94) return bbad("v24 1DF8 base 94");
    b.cursor_x = 0x021F; b.cursor_y = 0xC041;
    battle_map_update_base(&b);
    if (b.map.base != 0x39) return bbad("v24 1DF8 base 39");
    b.cursor_x = 0x0220; b.cursor_y = 0xC041;
    battle_map_update_base(&b);
    if (b.map.base != 0x32) return bbad("v24 1DF8 base 32");
    b.cursor_x = 0x0223; b.cursor_y = 0xC042;
    battle_map_update_base(&b);
    if (b.map.base != 0x4B) return bbad("v24 1DF8 base 4b");

    /* 03AB calls 1BFE before the infantry->mech +-6 branch; map.base must
     * update to the actor-centered base even though score/LoS reset. */
    battle_init(&b);
    b.map.len = BATTLE_MAP_MAX; b.map.gate = 1;
    memset(b.map.props, 0, sizeof b.map.props);
    battle_add_unit(&b, 1, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                    0x0215, 0xC039);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "H", ARM20, ARM20,
                    0x021F, 0xC041);
    for (i = 0; i < BATTLE_LOCS; i++) {
        b.units[1].armor[i] = 20;
        b.units[1].maxarmor[i] = 20;
        b.units[16].armor[i] = 20;
        b.units[16].maxarmor[i] = 20;
    }
    b.units[16].equipped_weapon = 7;
    battle_ai_plan_unit(&b, 16);
    if (b.map.base != 0x39)
        return bbad("v24 03AB 1BFE base before +-6 branch");

    /* Path A kill cleanup (1AE8:1B15): active byte FF, hp 0, 393C=1,
     * 409A=0x7E, D55E=0, target table cell clear, x/y FFFF; idx<2
     * clears 0x14A combat_active. */
    battle_init(&b);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "H", ARM20, ARM20,
                    0x021F, 0xC041);
    b.units[16].alive = 1;
    b.infantry_records[8][0] = 1;
    b.infantry_records[8][0x0E] = 0;
    b.infantry_records[8][0x0F] = 10;
    b.target_table[0][0] = 16;
    b.current_unit = 1;
    battle_apply_infantry_damage(&b, &b.units[16], 16, 50, 1);
    if (b.units[16].alive || b.kills != 1 || b.last_killer != 1 ||
        b.last_victim != 16 || b.infantry_records[8][0] != 0xFF ||
        b.infantry_records[8][0x0F] != 0 || b.units[16].marker_393c != 1 ||
        b.units[16].display_409a != 0x7E || b.units[16].d55e != 0 ||
        (u16)b.units[16].x != 0xFFFF || b.target_table[0][0] != 0xFF)
        return bbad("v24 Path A kill cleanup");
    battle_init(&b);
    battle_add_unit(&b, 4, SIDE_ENEMY, KIND_HUMAN, "H4", ARM20, ARM20,
                    0x021F, 0xC041);
    b.units[4].alive = 1;
    b.infantry_records[0][0] = 1;
    b.infantry_records[0][0x0E] = 0;
    b.infantry_records[0][0x0F] = 1;
    b.current_unit = 0;
    battle_apply_infantry_damage(&b, &b.units[4], 4, 50, 1);
    if (b.units[4].alive || b.infantry_records[0][0] != 0xFF ||
        b.combat_active != 0)
        return bbad("v24 Path A kill idx<2 clears 014A");

    /* battle_run_round_exec uses the prebuilt plan (no 193B rebuild) and
     * runs 1BFE before ammo/fire: blocked LoS -> no shot, no rng/ammo. */
    battle_init(&b);
    b.map.len = BATTLE_MAP_MAX; b.map.gate = 1;
    memset(b.map.props, 5, sizeof b.map.props);
    for (i = 0; i < BATTLE_LOCS; i++) {
        b.units[1].armor[i] = 20; b.units[1].maxarmor[i] = 20;
        b.units[16].armor[i] = 20; b.units[16].maxarmor[i] = 20;
    }
    battle_add_unit(&b, 1, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                    0x0215, 0xC039);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "H", ARM20, ARM20,
                    0x021F, 0xC041);
    b.units[1].crit_slots[0] = 0x11;
    b.units[1].ammo_stage[0] = 1;
    b.target_table[1][0] = 16;
    b.order_queue[1][0][0] = 0x00;
    b.path_steps[1][0] = 0x02;
    if (battle_run_round_exec(&b, rng, combat_weapons) != 0 ||
        rng[0] != 0x69 || rng[1] != 0x0D || rng[2] != 0x0B ||
        b.units[1].ammo_stage[0] != 1 || b.units[16].alive != 1 ||
        b.path_steps[1][0] != 0x02)
        return bbad("v24 exec LoS block skips fire");
    return 0;
}

static int battle_selftest_v25_map_window(void)
{
    BattleState b;
    int r, c;
    battle_init(&b);
    b.map.props[0] = 0x11;
    battle_map_rebuild_1314(&b);
    if (b.map.props[0] != 0x11)
        return bbad("v25 1314 no-op without raw map");
    memset(b.map.raw, 0, sizeof b.map.raw);
    b.map.raw_len = BATTLE_MAP_RAW_MAX;
    for (r = 0; r < 8; r++)
        for (c = 0; c < 8; c++)
            b.map.raw[0x0C1D + r * 8 + c] = (u8)(0x40 + r * 8 + c);
    for (r = 0; r < 3; r++)
        for (c = 0; c < 3; c++) {
            b.map.raw[0x424 + r * 8 + c] = 0;
            b.map.raw[0x664 + r * 8 + c] = 0x80; /* negative -> direct copy */
        }
    b.cursor_x = 0x0010; b.cursor_y = 0x0010; /* blocks 1,1 */
    battle_map_rebuild_1314(&b);
    for (r = 0; r < 9; r++)
        if (b.map.raw[0x7A4 + r] != 0x80)
            return bbad("v25 1314 block-code store");
    for (r = 0; r < 24; r++)
        for (c = 0; c < 24; c++)
            if (b.map.props[r * 24 + c] !=
                b.map.raw[0x0C1D + (r & 7) * 8 + (c & 7)])
                return bbad("v25 1314 3x3 block window");
    if (memcmp(b.map.props, b.map.raw + 0x7AD, 0x240) != 0)
        return bbad("v25 1314 props mirror");
    return 0;
}

static int battle_selftest_v26_facing_stream(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    u8 rng[3] = { 0x69, 0x0D, 0x0B };
    u8 r;
    int i;
    battle_init(&b);
    b.units[0].anim_ptr = 0x270; /* stream 0: fd 00 | 00 01 02 03 fe 05 */
    b.weapon_map[0] = 0xFF;
    r = battle_anim_1732(&b, 0);
    if (r != 0 || b.weapon_map[0] != 0 || b.units[0].anim_ptr != 0x273)
        return bbad("v26 1732 FD/frame0");
    if (battle_anim_1732(&b, 0) != 1 ||
        battle_anim_1732(&b, 0) != 2 ||
        battle_anim_1732(&b, 0) != 3 ||
        battle_anim_1732(&b, 0) != 0)
        return bbad("v26 1732 frame cycle FE rewind");
    /* executor movement accepted step: dir 3, mech stream 3 (fd 03 05...),
     * two moves -> facing/396C=3, 409A frames 5 then 6. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                    0x0215, 0xC033);
    for (i = 0; i < BATTLE_LOCS; i++) {
        b.units[0].armor[i] = 20;
        b.units[0].maxarmor[i] = 20;
    }
    b.units[0].alive = 1;
    b.facing[0] = 0xFF;
    b.weapon_map[0] = 0xFF;
    b.path_steps[0][0] = 1; b.path_steps[0][1] = 1;
    b.path_steps[0][2] = 1; b.path_steps[0][3] = 1;
    if (battle_run_round_exec(&b, rng, combat_weapons) != 0)
        return bbad("v26 exec no shots");
    if (b.units[0].path_index != 2 || b.units[0].round_count != 2 ||
        b.facing[0] != 3 || b.weapon_map[0] != 3 ||
        b.units[0].display_409a != 6 ||
        (u16)b.units[0].x != 0x0217 || (u16)b.units[0].y != 0xC035)
        return bbad("v26 exec facing stream update");
    return 0;
}

static int battle_selftest_v27_ammo_alias(void)
{
    BattleState b;
    u8 story[8 * BATTLE_STORY_STRIDE];
    int i, st;
    memset(story, 0xFF, sizeof story);
    for (i = 0; i < 8; i++) {
        story[(size_t)i * BATTLE_STORY_STRIDE] = (u8)('A' + i);
        for (st = 0; st < BATTLE_TARGET_STAGES; st++)
            story[(size_t)i * BATTLE_STORY_STRIDE + 0x27 + st] =
                (u8)(0x20 + i * 0x10 + st);
    }
    story[4 * BATTLE_STORY_STRIDE + 0x27 + 0] = 0xFF; /* sentinel */
    for (i = 0; i < 4; i++) {
        for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
            int player_operand = 0xC74B + i * 0x7D + st;
            int player_story = 0xC724 + i * 0x7D + 0x27 + st;
            int enemy_operand = 0xC363 + (12 + i) * 0x7D + st;
            int enemy_alias = 0xC74B + (4 + i) * 0x7D + st;
            int enemy_story = 0xC724 + (4 + i) * 0x7D + 0x27 + st;
            if (player_operand != player_story)
                return bbad("v27 player C74B alias");
            if (enemy_operand != enemy_alias ||
                enemy_operand != enemy_story)
                return bbad("v27 enemy C363 alias story 4-7 +0x27");
        }
    }
    battle_setup_story(&b, story, BATTLE_STORY_STRIDE);
    for (i = 0; i < 8; i++) {
        int unit = (i < 4) ? i : 12 + (i - 4);
        if (!b.units[unit].alive)
            return bbad("v27 story slot active");
        for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
            u8 want = story[(size_t)i * BATTLE_STORY_STRIDE + 0x27 + st];
            if (b.units[unit].ammo_stage[st] != want)
                return bbad("v27 setup ammo_stage mapping");
        }
    }
    if (b.units[12].ammo_stage[0] != 0xFF)
        return bbad("v27 enemy slot12 stage0 sentinel");
    battle_consume_ammo(&b.units[12], 0);
    if (b.units[12].ammo_stage[0] != 0xFF)
        return bbad("v27 0xFF sentinel skip decrement");
    {
        u8 before = b.units[12].ammo_stage[2];
        battle_consume_ammo(&b.units[12], 2);
        if (b.units[12].ammo_stage[2] != (u8)(before - 1))
            return bbad("v27 enemy unit12 stage2 decrement");
    }
    {
        u8 before = b.units[12].ammo_stage[0x0B];
        battle_consume_ammo(&b.units[12], 0x0B);
        if (b.units[12].ammo_stage[0x0B] != before)
            return bbad("v27 stage 0xB no decrement");
    }
    {
        u8 before = b.units[3].ammo_stage[1];
        battle_consume_ammo(&b.units[3], 1);
        if (b.units[3].ammo_stage[1] != (u8)(before - 1))
            return bbad("v27 party unit3 decrement");
    }
    b.units[4].slot = 4;
    b.units[4].ammo_stage[1] = 5;
    battle_consume_ammo(&b.units[4], 1);
    if (b.units[4].ammo_stage[1] != 5)
        return bbad("v27 non-mech slot no decrement");
    return 0;
}

static int battle_selftest_v28_notarget_edge(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    int i, st;
    /* A: party mech no target, zero range score -> direct 07A3 writes the
     * bp-2/bp-4 0xFFFF destination sentinel as {Run,FF,7F,7F}; target
     * slot stays 0x17 and mech fill writes 0x17 at stage 0xB. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                    10, 10);
    b.units[23].x = 0x0224; /* slot 0x17 coords defined, inactive */
    b.units[23].y = 0xC046;
    b.units[23].alive = 0;
    battle_ai_plan_unit(&b, 0);
    if (battle_ai_select_target(&b, 0) != -1)
        return bbad("v28 helper still reports no target");
    if (b.order_queue[0][0][0] != 0x01 ||
        b.order_queue[0][0][1] != 0xFF ||
        b.order_queue[0][0][2] != 0x7F ||
        b.order_queue[0][0][3] != 0x7F)
        return bbad("v28 no-target sentinel order bytes");
    for (st = 0; st < BATTLE_TARGET_STAGES; st++) {
        u8 want = (st == 11) ? 0x17 : 0xFF;
        if (b.target_table[0][st] != want)
            return bbad("v28 no-target mech target row 0x17");
    }
    /* B: score=16 (weapon raw 0x10), LoS clear against slot 0x17's defined
     * coords -> 07EB steps 0x7FFF-16 times from cursor with sx=sy=+1 to
     * packed sentinel 0xFFFF; final order bytes {Run,C2,04,29}. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                    0x0215, 0xC03A);
    b.units[0].crit_slots[0] = 0x10;
    b.units[0].ammo_stage[0] = 1;
    b.units[0].heat = 0;
    b.units[23].x = 0x0224;
    b.units[23].y = 0xC046;
    b.units[23].alive = 0;
    battle_ai_plan_unit(&b, 0);
    if (b.map.base != 0xAC)
        return bbad("v28 no-target 1BFE actor map base 0xAC");
    if (b.order_queue[0][0][0] != 0x01 ||
        b.order_queue[0][0][1] != 0xC2 ||
        b.order_queue[0][0][2] != 0x04 ||
        b.order_queue[0][0][3] != 0x29)
        return bbad("v28 no-target 07EB sentinel step order");
    if (b.target_table[0][0] != 0x17 ||
        b.target_table[0][10] != 0xFF ||
        b.target_table[0][11] != 0x17)
        return bbad("v28 no-target mech staged target row");
    /* C: infantry no target with blocked LoS -> direct sentinel order
     * {Walk,FF,7F,7F}; stage0 cell is 0x17. */
    battle_init(&b);
    battle_add_unit(&b, 4, SIDE_PARTY, KIND_HUMAN, "I", ARM20, ARM20,
                    26, 12);
    for (i = 0; i < BATTLE_MAP_MAX; i++)
        b.map.props[i] = 1;
    b.map.gate = 1;
    b.units[23].x = 0x0224;
    b.units[23].y = 0xC046;
    b.units[23].alive = 0;
    battle_ai_plan_unit(&b, 4);
    if (b.order_queue[4][0][0] != 0x00 ||
        b.order_queue[4][0][1] != 0xFF ||
        b.order_queue[4][0][2] != 0x7F ||
        b.order_queue[4][0][3] != 0x7F)
        return bbad("v28 no-target infantry sentinel order bytes");
    if (b.target_table[4][0] != 0x17 ||
        b.target_table[4][1] != 0xFF ||
        b.target_table[4][11] != 0xFF)
        return bbad("v28 no-target infantry stage0 0x17");
    return 0;
}

static int battle_selftest_v29_193b_edges(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    int i;
    /* A: 12 non-FF order entries in row0 -> scan reads row1 entry0; target
     * (28,12) yields two (1,0) path pairs from MP2. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                    26, 12);
    b.units[0].walk_mp = 2;
    b.units[0].actuators[0] = 0x0F;
    b.units[0].actuators[1] = 0x0F;
    b.units[0].heat = 0;
    b.units[0].move_mode = 0;
    for (i = 0; i < 12; i++) {
        b.order_queue[0][i][0] = 0x00;
        b.order_queue[0][i][1] = 0x00;
        b.order_queue[0][i][2] = 26;
        b.order_queue[0][i][3] = 12;
    }
    b.order_queue[1][0][0] = 0x00;
    b.order_queue[1][0][1] = 0x00;
    b.order_queue[1][0][2] = 28;
    b.order_queue[1][0][3] = 12;
    battle_build_path(&b, 0);
    if (b.path_steps[0][0] != 1 || b.path_steps[0][1] != 0 ||
        b.path_steps[0][2] != 1 || b.path_steps[0][3] != 0 ||
        b.path_steps[0][4] != 0x02 || b.move_mp != 0)
        return bbad("v29 193B order scan crosses into row1");
    /* B: 14-step path (row stride 24 B) -> step 13 overwrites row1 bytes
     * 0..3 with pairs 13 and 14. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                    26, 12);
    b.units[0].walk_mp = 14;
    b.units[0].actuators[0] = 0x0F;
    b.units[0].actuators[1] = 0x0F;
    b.units[0].heat = 0;
    b.units[0].move_mode = 0;
    b.order_queue[0][0][0] = 0x00;
    b.order_queue[0][0][1] = 0x00;
    b.order_queue[0][0][2] = 40;
    b.order_queue[0][0][3] = 12;
    battle_build_path(&b, 0);
    for (i = 0; i < BATTLE_PATH_ROW; i++) {
        u8 want = (u8)((i & 1) ? 0 : 1);
        if (b.path_steps[0][i] != want)
            return bbad("v29 193B row0 12 pairs");
    }
    if (b.path_steps[1][0] != 1 || b.path_steps[1][1] != 0 ||
        b.path_steps[1][2] != 1 || b.path_steps[1][3] != 0 ||
        b.path_steps[1][4] != 0x02 || b.move_mp != 0)
        return bbad("v29 193B step13-14 overwrite next path row");
    /* C: array-end guard: slot15 with MP150 would write past path_steps
     * after row23; in-model rows 15..23 fill and no write leaks into the
     * following order_queue field (original writes following globals). */
    battle_init(&b);
    battle_add_unit(&b, 15, SIDE_ENEMY, KIND_MECH, "M", ARM20, ARM20,
                    0x0215, 0xC03A);
    b.units[15].walk_mp = 150;
    b.units[15].actuators[0] = 0x0F;
    b.units[15].actuators[1] = 0x0F;
    b.units[15].heat = 0;
    b.units[15].move_mode = 0;
    b.order_queue[15][0][0] = 0x00;
    b.order_queue[15][0][1] = 0xC4;
    b.order_queue[15][0][2] = 0x15;
    b.order_queue[15][0][3] = 0x3A;
    b.order_queue[0][0][0] = 0xAB; /* sentinel immediately after path_steps */
    battle_build_path(&b, 15);
    if (b.path_steps[15][0] == 0x02 && b.path_steps[15][1] == 0x02)
        return bbad("v29 slot15 path did not write");
    if (b.path_steps[23][22] == 0x02 && b.path_steps[23][23] == 0x02)
        return bbad("v29 path overflow did not reach last row");
    if (b.order_queue[0][0][0] != 0xAB)
        return bbad("v29 path array-end guard leaked into order_queue");
    return 0;
}

static int battle_selftest_v31_post_round_rout(void)
{
    BattleState b;
    u8 rng[3], exp[3], seed_even[3], seed_odd[3], v;
    int i, have_even = 0, have_odd = 0;
    /* 1) Enemy mech alive: 183B:0DDB clears [374C]=0, no draw. */
    battle_init(&b);
    b.units[0].alive = 1; b.units[0].side = SIDE_PARTY;
    b.units[12].alive = 1; b.units[12].side = SIDE_ENEMY;
    b.units[16].alive = 1; b.units[16].side = SIDE_ENEMY;
    b.flag_374c = 1;
    rng[0] = 0x04; rng[1] = 0x03; rng[2] = 0x02;
    if (battle_post_round_rout(&b, rng) != 0 || b.flag_374c != 0 ||
        rng[0] != 0x04 || rng[1] != 0x03 || rng[2] != 0x02)
        return bbad("v31 enemy-mech clear/no draw");
    /* 2) Flag zero: no draw, flag remains zero. */
    b.units[12].alive = 0;
    b.flag_374c = 0;
    if (battle_post_round_rout(&b, rng) != 0 || b.flag_374c != 0 ||
        rng[0] != 0x04 || rng[1] != 0x03 || rng[2] != 0x02)
        return bbad("v31 flag zero no draw");
    /* 3) No active enemies: no draw, flag untouched. */
    b.units[16].alive = 0;
    b.flag_374c = 1;
    if (battle_post_round_rout(&b, rng) != 0 || b.flag_374c != 1 ||
        rng[0] != 0x04 || rng[1] != 0x03 || rng[2] != 0x02)
        return bbad("v31 no enemy no draw");
    /* 4) Infantry-only enemy, flag set: exactly one draw; result/flag/rng
     * match combat_rng_next & 1 for both parity outcomes. */
    b.units[16].alive = 1;
    for (i = 0; i < 256 && !(have_even && have_odd); i++) {
        u8 initial[3];
        initial[0] = (u8)i; initial[1] = 0x03; initial[2] = 0x02;
        memcpy(exp, initial, 3);
        v = combat_rng_next(exp);
        if ((v & 1u) == 0 && !have_even) {
            memcpy(seed_even, initial, 3);
            have_even = 1;
        } else if ((v & 1u) != 0 && !have_odd) {
            memcpy(seed_odd, initial, 3);
            have_odd = 1;
        }
    }
    if (!have_even || !have_odd)
        return bbad("v31 parity seed search");
    memcpy(rng, seed_even, 3);
    b.flag_374c = 1;
    memcpy(exp, rng, 3);
    v = combat_rng_next(exp);
    if ((v & 1u) != 0 || battle_post_round_rout(&b, rng) != 0 ||
        b.flag_374c != 0 || memcmp(rng, exp, 3) != 0)
        return bbad("v31 infantry even draw");
    memcpy(rng, seed_odd, 3);
    b.flag_374c = 1;
    memcpy(exp, rng, 3);
    v = combat_rng_next(exp);
    if ((v & 1u) == 0 || battle_post_round_rout(&b, rng) != 1 ||
        b.flag_374c != 1 || memcmp(rng, exp, 3) != 0)
        return bbad("v31 infantry odd draw/flee");
    return 0;
}

static void battle_selftest_v32_cell(BattleState *b, u16 cell,
                                     u8 above, u8 prop)
{
    if ((u32)cell + 0x795u < BATTLE_MAP_RAW_MAX)
        b->map.raw[(u32)cell + 0x795u] = above;
    if ((u32)cell + 0x7ADu < BATTLE_MAP_RAW_MAX)
        b->map.raw[(u32)cell + 0x7ADu] = prop;
}

static int battle_selftest_v32_present_0e4b(void)
{
    BattleState b;
    int i;
    /* 1) Live-like mech parity/table vector (cursor centered slot0):
     * slot0 rx=0x1A ry=0x0C -> off 0x96 (cell 0x7F+0x96=0x115),
     * slot1 rx=0x20 ry=0x17 -> 4554=1/mask4, off 0x111 (cell 0x190). */
    battle_init(&b);
    b.map.raw_len = BATTLE_MAP_RAW_MAX;
    b.map.base = 0x7F;
    battle_selftest_v32_cell(&b, 0x115, 0x46, 0x42);
    battle_selftest_v32_cell(&b, 0x190, 0x42, 0x2C);
    b.units[0].x = 0x020A; b.units[0].y = 0xC036;
    b.units[1].x = 0x0210; b.units[1].y = 0xC041;
    /* dead slot2 retains stale; live offscreen slot13 clears 4554/45CE
     * but retains 3750/32AE (0800:1258 clear precedes range rejection). */
    b.units[2].heat_vis = 0xAA; b.units[2].heat_range = 0xBB;
    b.mech_row_above[2] = 0xCC; b.mech_y_parity[2] = 1;
    b.visible[2] = 1;
    b.units[13].x = 0x0240; b.units[13].y = 0xC036;
    b.units[13].heat_vis = 0xAC; b.units[13].heat_range = 0xBD;
    b.mech_row_above[13] = 0xCE; b.mech_y_parity[13] = 1;
    b.visible[13] = 1;
    battle_present_0e4b(&b, 0x020A, 0xC036);
    for (i = 0; i < BATTLE_UNITS; i++) {
        u8 want = (i == 0 || i == 1) ? 1 : 0;
        if (b.visible[i] != want)
            return bbad("v32 42F6 visible clear/set");
    }
    if (b.units[0].heat_vis != 0 || b.units[0].heat_range != 0x42 ||
        b.mech_row_above[0] != 0x46 || b.mech_y_parity[0] != 0)
        return bbad("v32 mech slot0 table/parity/prop");
    if (b.units[1].heat_vis != 8 || b.units[1].heat_range != 0x2C ||
        b.mech_row_above[1] != 0x42 || b.mech_y_parity[1] != 1)
        return bbad("v32 mech slot1 4554/mask4/32AE=8");
    if (b.units[2].heat_vis != 0xAA || b.units[2].heat_range != 0xBB ||
        b.mech_row_above[2] != 0xCC || b.mech_y_parity[2] != 1)
        return bbad("v32 dead slot stale retain");
    if (b.units[13].heat_vis != 0xAC ||
        b.units[13].heat_range != 0xBD ||
        b.mech_row_above[13] != 0 || b.mech_y_parity[13] != 0)
        return bbad("v32 offscreen mech clear 45CE/4554 retain 3750/32AE");

    /* 2) Infantry (cursor 0x0215/0xC037 odd): four mask-table entries,
     * parity cell adds (+1 d&cx, +0x18 ry&cy), classes 0x00/0x10/0x20. */
    battle_init(&b);
    b.map.raw_len = BATTLE_MAP_RAW_MAX;
    b.map.base = 0x100;
    battle_selftest_v32_cell(&b, 0x119, 0x00, 0x11); /* slot4 off 0x19 */
    battle_selftest_v32_cell(&b, 0x132, 0x00, 0x1C); /* slot5 off 0x32 */
    battle_selftest_v32_cell(&b, 0x14A, 0x1C, 0x03); /* slot6 off 0x4A; above=slot5 prop */
    battle_selftest_v32_cell(&b, 0x14B, 0x00, 0x2A); /* slot7 off 0x4B */
    b.units[4].x = 0x020A; b.units[4].y = 0xC02D;
    b.units[5].x = 0x020B; b.units[5].y = 0xC02F;
    b.units[6].x = 0x020C; b.units[6].y = 0xC030;
    b.units[7].x = 0x020D; b.units[7].y = 0xC030;
    b.units[9].heat_vis = 0x55; b.units[9].heat_range = 0x66;
    b.visible[9] = 1; /* dead */
    b.units[10].x = 0x0230; b.units[10].y = 0xC036;
    b.units[10].heat_vis = 0x77; b.units[10].heat_range = 0x88;
    b.visible[10] = 1; /* alive but relX 0x35 > 0x27 -> rejected */
    battle_present_0e4b(&b, 0x0215, 0xC037);
    if (b.visible[4] != 1 || b.visible[5] != 1 ||
        b.visible[6] != 1 || b.visible[7] != 1)
        return bbad("v32 infantry visible");
    if (b.units[4].heat_vis != 0 || b.units[4].heat_range != 0x11)
        return bbad("v32 infantry mask6 fail -> 0");
    if (b.units[5].heat_vis != 2 || b.units[5].heat_range != 0x1C)
        return bbad("v32 infantry maskC class10 -> 2");
    if (b.units[6].heat_vis != 2 || b.units[6].heat_range != 0x03)
        return bbad("v32 infantry mask3 class00 -> 2");
    if (b.units[7].heat_vis != 4 || b.units[7].heat_range != 0x2A)
        return bbad("v32 infantry mask9 class20 -> 4");
    if (b.visible[9] != 0 || b.units[9].heat_vis != 0x55 ||
        b.units[9].heat_range != 0x66)
        return bbad("v32 infantry dead stale retain");
    if (b.visible[10] != 0 || b.units[10].heat_vis != 0x77 ||
        b.units[10].heat_range != 0x88)
        return bbad("v32 infantry offscreen stale retain");

    /* 3) Mech 32AE classes (0x10, 8, 0), D346 gate. */
    battle_init(&b);
    b.map.raw_len = BATTLE_MAP_RAW_MAX;
    b.map.base = 0x7F;
    battle_selftest_v32_cell(&b, 0x115, 0x11, 0x0F);
    battle_selftest_v32_cell(&b, 0x190, 0x22, 0x2F);
    b.units[0].x = 0x020A; b.units[0].y = 0xC036;
    b.units[1].x = 0x0210; b.units[1].y = 0xC041;
    battle_present_0e4b(&b, 0x020A, 0xC036);
    if (b.units[0].heat_vis != 0x10 || b.units[1].heat_vis != 0x10 ||
        b.units[0].heat_range != 0x0F ||
        b.units[1].heat_range != 0x2F ||
        b.mech_row_above[0] != 0x11 || b.mech_row_above[1] != 0x22 ||
        b.mech_y_parity[0] != 0 || b.mech_y_parity[1] != 1)
        return bbad("v32 mech class00/20 lowF -> 0x10");
    battle_selftest_v32_cell(&b, 0x115, 0x33, 0x1D);
    battle_selftest_v32_cell(&b, 0x190, 0x44, 0x1C);
    battle_present_0e4b(&b, 0x020A, 0xC036);
    if (b.units[0].heat_vis != 8 || b.units[1].heat_vis != 8 ||
        b.units[0].heat_range != 0x1D ||
        b.units[1].heat_range != 0x1C ||
        b.mech_row_above[0] != 0x33 || b.mech_row_above[1] != 0x44)
        return bbad("v32 mech class10 -> 8");
    battle_selftest_v32_cell(&b, 0x115, 0x55, 0xF5);
    battle_selftest_v32_cell(&b, 0x190, 0x66, 0x34);
    battle_present_0e4b(&b, 0x020A, 0xC036);
    if (b.units[0].heat_vis != 0 || b.units[1].heat_vis != 0 ||
        b.units[0].heat_range != 0xF5 ||
        b.units[1].heat_range != 0x34 ||
        b.mech_row_above[0] != 0x55 || b.mech_row_above[1] != 0x66)
        return bbad("v32 mech class>=30/prop boundary -> 0");
    b.d346 = 1;
    battle_selftest_v32_cell(&b, 0x115, 0x77, 0x0F);
    battle_selftest_v32_cell(&b, 0x190, 0x88, 0x2F);
    battle_present_0e4b(&b, 0x020A, 0xC036);
    if (b.units[0].heat_vis != 0 || b.units[1].heat_vis != 0 ||
        b.units[0].heat_range != 0x0F ||
        b.units[1].heat_range != 0x2F ||
        b.mech_row_above[0] != 0x77 || b.mech_row_above[1] != 0x88 ||
        b.visible[0] != 1 || b.visible[1] != 1)
        return bbad("v32 D346 gate forces 32AE=0");

    /* 4) Broad cross-block lower edge: relX -0x75 accepted (rx=0x0B),
     * -0x76 rejected; rejected live mech still clears 4554/45CE. */
    battle_init(&b);
    b.map.raw_len = BATTLE_MAP_RAW_MAX;
    b.map.base = 0x7F;
    battle_selftest_v32_cell(&b, 0x10F, 0x5A, 0x0F);
    b.units[12].x = 0x017B; b.units[12].y = 0xC036;
    b.units[13].x = 0x017A; b.units[13].y = 0xC036;
    b.units[13].heat_vis = 0xD1; b.units[13].heat_range = 0xD2;
    b.mech_row_above[13] = 0xD3; b.mech_y_parity[13] = 1;
    b.visible[13] = 1;
    battle_present_0e4b(&b, 0x020A, 0xC036);
    if (b.visible[12] != 1 || b.units[12].heat_vis != 0x10 ||
        b.units[12].heat_range != 0x0F ||
        b.mech_row_above[12] != 0x5A || b.mech_y_parity[12] != 0)
        return bbad("v32 broad relX -0x75 rx=0x0B accepted");
    if (b.visible[13] != 0 || b.units[13].heat_vis != 0xD1 ||
        b.units[13].heat_range != 0xD2 ||
        b.mech_row_above[13] != 0 || b.mech_y_parity[13] != 0)
        return bbad("v32 broad relX -0x76 rejected + clear");

    /* 5) Map bounds/fallback guards and rx table guard. */
    battle_init(&b);
    b.map.raw_len = 0;
    b.map.len = BATTLE_MAP_MAX;
    b.map.base = 0x7F;
    b.map.props[0x115 - 0x18] = 0x46;
    b.map.props[0x115] = 0x42;
    b.units[0].x = 0x020A; b.units[0].y = 0xC036;
    battle_present_0e4b(&b, 0x020A, 0xC036);
    if (b.visible[0] != 1 || b.mech_row_above[0] != 0x46 ||
        b.units[0].heat_range != 0x42 || b.units[0].heat_vis != 0)
        return bbad("v32 props-window fallback");
    b.map.len = 0;
    battle_present_0e4b(&b, 0x020A, 0xC036);
    if (b.visible[0] != 1 || b.mech_row_above[0] != 0xFF ||
        b.units[0].heat_range != 0xFF || b.units[0].heat_vis != 0)
        return bbad("v32 map out-of-range guard 0xFF");
    /* Malformed packed cursor low-bit7 can make accepted rx=0x08 outside
     * table range 0x0B..0x27; guarded table word returns 0 (offset 0x90). */
    battle_init(&b);
    b.map.raw_len = BATTLE_MAP_RAW_MAX;
    b.map.base = 0x7F;
    battle_selftest_v32_cell(&b, 0x10F, 0x6B, 0x0F);
    b.units[0].x = 0x0100; b.units[0].y = 0xC036;
    battle_present_0e4b(&b, 0x0092, 0xC037);
    if (b.visible[0] != 1 || b.mech_row_above[0] != 0x6B ||
        b.units[0].heat_range != 0x0F || b.units[0].heat_vis != 0x10 ||
        b.mech_y_parity[0] != 0)
        return bbad("v32 RX table bounds guard");
    return 0;
}

static int battle_selftest_v33_present_wiring(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    u8 rng[3];
    int i, shots;
    /* A) Presentation helpers honor the [2E3A] graphics gate. */
    battle_init(&b);
    b.map.raw_len = 0;
    b.map.gate = 0xFF;
    memset(b.map.props, 0x11, sizeof b.map.props);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                    0x020A, 0xC036);
    battle_add_unit(&b, 1, SIDE_ENEMY, KIND_MECH, "E", ARM20, ARM20,
                    0x0210, 0xC041);
    b.combat_graphics = 0;
    b.cursor_x = 0x1234; b.cursor_y = 0x5678;
    b.map.base = 0x33;
    b.visible[0] = 1; b.units[0].heat_range = 0x77;
    battle_present_movement(&b);
    battle_present_shot(&b, 0, 1, 0, 0, 0, 0, 0, 0x10, 0, rng);
    if (b.map.base != 0x33 || b.cursor_x != 0x1234 ||
        b.cursor_y != 0x5678 || b.visible[0] != 1 ||
        b.units[0].heat_range != 0x77 || b.map_window_save[0] != 0)
        return bbad("v33 gfx gate");

    /* B) Movement presentation: evaluate base on C620<8?C620:4 slot0,
     * save 0x240-byte window via 1ECE(0), run 0E4B, restore caller cursor. */
    battle_init(&b);
    b.map.raw_len = 0;
    b.map.gate = 0xFF;
    memset(b.map.props, 0x11, sizeof b.map.props);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                    0x020A, 0xC036);
    battle_add_unit(&b, 1, SIDE_ENEMY, KIND_MECH, "E", ARM20, ARM20,
                    0x0210, 0xC041);
    b.cursor_x = 0x1234; b.cursor_y = 0x5678;
    battle_present_movement(&b);
    if (b.map.base != 0x7F || b.cursor_x != 0x1234 ||
        b.cursor_y != 0x5678)
        return bbad("v33 movement base/cursor");
    if (!b.visible[0] || !b.visible[1] ||
        b.units[0].heat_vis != 8 || b.units[0].heat_range != 0x11 ||
        b.units[1].heat_range != 0x11 ||
        b.mech_row_above[0] != 0x11 || b.mech_row_above[1] != 0x11 ||
        b.mech_y_parity[0] != 0 || b.mech_y_parity[1] != 1)
        return bbad("v33 movement 0E4B cache updates");
    for (i = 0; i < BATTLE_MAP_WINDOW; i++)
        if (b.map_window_save[i] != 0x11)
            return bbad("v33 1ECE(0) window save");

    /* C) C620 >= 8 clamps center slot to 4 (17BB/1F09 4-slot cap). */
    battle_add_unit(&b, 4, SIDE_PARTY, KIND_HUMAN, "H", ARM20, ARM20,
                    0x0215, 0xC035);
    b.c620 = 8;
    battle_present_movement(&b);
    if (b.map.base != 0x64)
        return bbad("v33 C620>=8 clamps center slot 4");
    b.c620 = 0;

    /* D) Post-shot presentation 1ECE(1) restores 07AD window from buffer,
     * updates 18EF base from center cursor, writes 32AE/3750/45CE/4554. */
    battle_init(&b);
    b.map.raw_len = BATTLE_MAP_RAW_MAX;
    memset(b.map.raw + 0x7AD, 0x99, BATTLE_MAP_WINDOW);
    memset(b.map.props, 0x99, sizeof b.map.props);
    memset(b.map_window_save, 0, sizeof b.map_window_save);
    b.map_window_save[0x115] = 0x4F;        /* slot0 cell prop */
    b.map_window_save[0x115 - 0x18] = 0x46; /* slot0 45CE row */
    b.map_window_save[0x190] = 0x2F;        /* slot1 cell prop class20 lowF */
    b.map_window_save[0x190 - 0x18] = 0x42; /* slot1 45CE row */
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                    0x020A, 0xC036);
    battle_add_unit(&b, 1, SIDE_ENEMY, KIND_MECH, "E", ARM20, ARM20,
                    0x0210, 0xC041);
    b.cursor_x = 0x1111; b.cursor_y = 0x2222;
    battle_present_shot(&b, 0, 1, 0, 0, 0, 0, 0, 0x10, 0, rng);
    if (b.map.base != 0x7F || b.cursor_x != 0x1111 ||
        b.cursor_y != 0x2222)
        return bbad("v33 shot base/cursor");
    if (b.map.raw[0x7AD + 0x115] != 0x4F ||
        b.map.raw[0x7AD + 0x190] != 0x2F ||
        b.map.raw[0x7AD + 0x10] != b.map_window_save[0x10] ||
        b.map.props[0x115] != 0x4F ||
        b.units[0].heat_vis != 0 || b.units[0].heat_range != 0x4F ||
        b.mech_row_above[0] != 0x46 || b.mech_y_parity[0] != 0 ||
        b.units[1].heat_vis != 0x10 || b.units[1].heat_range != 0x2F ||
        b.mech_row_above[1] != 0x42 || b.mech_y_parity[1] != 1)
        return bbad("v33 1ECE(1) restore + 0E4B outputs");

    /* E) Killed target presented before 12C7:1E03 coord clear: pre-clear
     * coords used by 0E4B, post coordinates (FFFF) retained after. */
    b.units[1].alive = 0;
    b.units[1].x = 0xFFFF; b.units[1].y = 0xFFFF;
    b.units[1].heat_vis = 0; b.units[1].heat_range = 0;
    b.mech_row_above[1] = 0; b.mech_y_parity[1] = 0;
    battle_present_shot(&b, 0, 1, 1, 0xFFFF, 0xFFFF, 0x0210, 0xC041,
                        0x10, 0, rng);
    if ((u16)b.units[1].x != 0xFFFF || (u16)b.units[1].y != 0xFFFF)
        return bbad("v33 killed target post coords retained");
    if (b.units[1].heat_vis != 0x10 || b.units[1].heat_range != 0x2F ||
        b.mech_row_above[1] != 0x42 || b.mech_y_parity[1] != 1 ||
        !b.visible[1])
        return bbad("v33 killed target presented at pre-clear coords");

    /* F) Executor wiring: pass-0 movement -> presentation chain, then shot
     * -> post-shot presentation chain; graphics 0 suppresses both. */
    for (i = 0; i < 2; i++) {
        battle_init(&b);
        b.map.raw_len = 0;
        b.map.gate = 0xFF;
        memset(b.map.props, 0x11, sizeof b.map.props);
        b.combat_graphics = (u8)(i == 0);
        battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                        0x0209, 0xC036);
        battle_add_unit(&b, 1, SIDE_ENEMY, KIND_MECH, "E", ARM20, ARM20,
                        0x0210, 0xC041);
        b.units[0].crit_slots[0] = 0x11; /* pick stage0 -> widx 0x10 */
        b.units[0].ammo_stage[0] = 0xFF;
        b.target_table[0][0] = 1;
        b.path_steps[0][0] = 1; b.path_steps[0][1] = 0;
        b.cursor_x = 0x0123; b.cursor_y = 0x0456;
        rng[0] = 4; rng[1] = 3; rng[2] = 2;
        shots = battle_run_round_exec(&b, rng, combat_weapons);
        if (shots != 1 || (u16)b.units[0].x != 0x020A ||
            (u16)b.units[0].y != 0xC036)
            return bbad("v33 exec shot/move setup");
        if (b.cursor_x != 0x0123 || b.cursor_y != 0x0456)
            return bbad("v33 exec cursor restore");
        if (i == 0) {
            if (b.map.base != 0x7F || !b.visible[0] || !b.visible[1] ||
                b.units[0].heat_range != 0x11 ||
                b.units[1].heat_range != 0x11 ||
                b.mech_row_above[0] != 0x11 ||
                b.mech_row_above[1] != 0x11 ||
                b.mech_y_parity[0] != 0 || b.mech_y_parity[1] != 1 ||
                b.map_window_save[0] != 0x11)
                return bbad("v33 exec presentation wiring");
        } else {
            if (b.visible[0] || b.visible[1] ||
                b.units[0].heat_range != 0 ||
                b.units[1].heat_range != 0 ||
                b.mech_row_above[0] != 0 ||
                b.mech_y_parity[1] != 0 || b.map_window_save[0] != 0)
                return bbad("v33 exec graphics-off gating");
        }
    }
    return 0;
}

/* V34: optional draw ledger.  Verifies per-site raw 0BC0 counts, ordered
 * events, shot indexing, reset/disable neutrality and known selftest-vector
 * totals against their pinned RNG end states.  Full-loop strict state/RNG
 * parity is gated externally by tools/playtest/full_loop_diff.py (ledger
 * instrumentation is behavior-neutral; the same RNG ends are asserted here
 * with the ledger enabled).  HARNESS. */
static int battle_selftest_v34_draw_ledger(void)
{
    BattleState b;
    BattleDrawLedger l;
    BattleShot s;
    u8 rng[3];
    u8 test[3];
    static const u8 ARM20[BATTLE_LOCS] = {
        20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20
    };
    static const u8 ARM18[BATTLE_LOCS] = {
        18, 18, 18, 18, 18, 18, 18, 18, 18, 18, 18
    };
    if (battle_draw_ledger_get() != NULL)
        return bbad("v34 ledger disabled by default");
    if (strcmp(battle_draw_site_name(BATTLE_DRAW_HITLOC), "hitloc") != 0 ||
        strcmp(battle_draw_site_name(BATTLE_DRAW_ROUT), "rout") != 0)
        return bbad("v34 site names");
    battle_draw_ledger_set(&l);
    if (battle_draw_ledger_get() != &l)
        return bbad("v34 ledger set/get");

    /* 1) Path B ML hit (nat_r1-style seed {24,3,2}): HITLOC 2D6 then
     * TOHIT 2D6, no cluster/tail/crit; 4 raw draws, RNG -> {17,48,35}. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    rng[0] = 24; rng[1] = 3; rng[2] = 2;
    s = battle_fire_shot(&b, 0, 12, 0x10, rng, combat_weapons);
    if (!s.hit || rng[0] != 17 || rng[1] != 48 || rng[2] != 35)
        return bbad("v34 pathB shot");
    if (l.total_draws != 4 || l.total_calls != 4 || l.shot_count != 1 ||
        l.event_count != 4 || l.events_dropped != 0)
        return bbad("v34 pathB totals");
    if (l.site_draws[BATTLE_DRAW_HITLOC] != 2 ||
        l.site_calls[BATTLE_DRAW_HITLOC] != 2 ||
        l.site_draws[BATTLE_DRAW_TOHIT] != 2 ||
        l.site_calls[BATTLE_DRAW_TOHIT] != 2)
        return bbad("v34 pathB site counts");
    if (l.events[0].site != BATTLE_DRAW_HITLOC || l.events[0].value != 3 ||
        l.events[1].site != BATTLE_DRAW_HITLOC || l.events[1].value != 3 ||
        l.events[2].site != BATTLE_DRAW_TOHIT || l.events[2].value != 4 ||
        l.events[3].site != BATTLE_DRAW_TOHIT || l.events[3].value != 2 ||
        l.events[0].shot != 1 || l.events[3].shot != 1)
        return bbad("v34 pathB event order/values");

    /* 2) Kick vector (v3 {4,3,2}): HITLOC, raw KICK, TOHIT; 5 draws,
     * RNG -> {208,96,72}, raw byte 88 at event 2 (kind 0). */
    battle_draw_ledger_reset();
    if (battle_draw_ledger_get()->total_draws != 0)
        return bbad("v34 reset");
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 2;
    b.units[12].move_mode = 0xFF;
    b.units[0].link = 0x12;
    b.units[0].link_base = 0x11;
    b.units[0].link_fallback = 0x15;
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x20, rng, combat_weapons);
    if (s.hit || rng[0] != 208 || rng[1] != 96 || rng[2] != 72)
        return bbad("v34 kick shot");
    if (l.total_draws != 5 || l.total_calls != 5 || l.shot_count != 1 ||
        l.site_draws[BATTLE_DRAW_KICK] != 1 ||
        l.site_calls[BATTLE_DRAW_KICK] != 1)
        return bbad("v34 kick totals");
    if (l.events[2].site != BATTLE_DRAW_KICK || l.events[2].kind != 0 ||
        l.events[2].value != 88 || l.events[2].draws != 1)
        return bbad("v34 kick raw event");

    /* 3) Tail miss vector (v4): hitloc+tohit then tail 2D6; 6 draws,
     * RNG -> {232,192,144}. */
    battle_draw_ledger_reset();
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 2;
    b.units[12].move_mode = 0xFF;
    b.units[0].link = 0x12;
    b.units[0].link_base = 0x11;
    b.units[0].link_fallback = 0x15;
    b.units[0].heat_vis = 4;
    b.units[0].heat_range = 0x20;
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    if (s.hit || !s.tail_fired ||
        rng[0] != 232 || rng[1] != 192 || rng[2] != 144)
        return bbad("v34 tail shot");
    if (l.total_draws != 6 || l.total_calls != 6 ||
        l.site_draws[BATTLE_DRAW_TAIL] != 2 ||
        l.site_calls[BATTLE_DRAW_TAIL] != 2 ||
        l.events[4].site != BATTLE_DRAW_TAIL ||
        l.events[5].site != BATTLE_DRAW_TAIL ||
        l.events[4].value != 1 || l.events[5].value != 1)
        return bbad("v34 tail ledger");

    /* 4) Path A confirm (v5-style seed {4,3,2}): confirm 2D6 only;
     * 2 draws, RNG -> {129,12,9}. */
    battle_draw_ledger_reset();
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    b.infantry_records[8][0x0E] = 10;
    b.infantry_records[8][0x0F] = 20;
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    s = battle_fire_shot(&b, 0, 16, 0x10, rng, combat_weapons);
    if (s.path_b || !s.hit ||
        rng[0] != 129 || rng[1] != 12 || rng[2] != 9)
        return bbad("v34 pathA shot");
    if (l.total_draws != 2 || l.total_calls != 2 || l.event_count != 2 ||
        l.site_draws[BATTLE_DRAW_PATH_A_CONFIRM] != 2 ||
        l.site_calls[BATTLE_DRAW_PATH_A_CONFIRM] != 2 ||
        l.site_draws[BATTLE_DRAW_PATH_A_POOL] != 0 ||
        l.events[0].value != 5 || l.events[1].value != 6)
        return bbad("v34 pathA ledger");

    /* 5) Cluster vector (srm_r2 seed {0,1,2}): HITLOC, CLUSTER, TOHIT;
     * 6 draws, RNG -> {252,64,128}. */
    battle_draw_ledger_reset();
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "LOCUST", ARM18, ARM18,
                    0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM18, ARM18,
                    5, 0);
    rng[0] = 0; rng[1] = 1; rng[2] = 2;
    s = battle_fire_shot(&b, 0, 12, 0x1D, rng, combat_weapons);
    if (!s.hit || rng[0] != 252 || rng[1] != 64 || rng[2] != 128)
        return bbad("v34 cluster shot");
    if (l.total_draws != 6 || l.total_calls != 6 ||
        l.site_draws[BATTLE_DRAW_CLUSTER] != 2 ||
        l.site_calls[BATTLE_DRAW_CLUSTER] != 2 ||
        l.events[2].site != BATTLE_DRAW_CLUSTER ||
        l.events[3].site != BATTLE_DRAW_CLUSTER ||
        l.events[2].value != 1 || l.events[3].value != 1)
        return bbad("v34 cluster ledger");

    /* 6) Crit transfer vector (v7a): 2 crit-flag 2D6 rolls (one rejected
     * raw draw) + crit effect draw; 9 raw draws, 8 events, RNG -> {53,0,35}. */
    battle_draw_ledger_reset();
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 0;
    b.units[12].move_mode = 0xFF;
    b.units[0].armor[0] = 2;
    b.units[0].armor[1] = 1;
    b.units[0].structure[0] = 1;
    b.units[0].structure[1] = 2;
    rng[0] = 16; rng[1] = 2; rng[2] = 0;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons);
    if (!s.hit || s.crit_calls != 2 ||
        rng[0] != 53 || rng[1] != 0 || rng[2] != 35)
        return bbad("v34 crit shot");
    if (l.total_draws != 9 || l.total_calls != 8 || l.event_count != 8 ||
        l.site_draws[BATTLE_DRAW_CRIT_ROLL] != 5 ||
        l.site_calls[BATTLE_DRAW_CRIT_ROLL] != 4 ||
        l.events[6].site != BATTLE_DRAW_CRIT_ROLL ||
        l.events[6].draws != 2 || l.events[6].value != 4)
        return bbad("v34 crit ledger rejection count");

    /* 7) Post-round rout site (183B:0EC2): exactly one raw draw, shot=0. */
    battle_init(&b);
    b.units[0].alive = 1; b.units[0].side = SIDE_PARTY;
    b.units[16].alive = 1; b.units[16].side = SIDE_ENEMY;
    b.flag_374c = 1;
    {
        int i, found = 0;
        for (i = 0; i < 256 && !found; i++) {
            test[0] = (u8)i; test[1] = 0x03; test[2] = 0x02;
            rng[0] = test[0]; rng[1] = test[1]; rng[2] = test[2];
            {
                u8 exp[3];
                memcpy(exp, test, 3);
                if ((combat_rng_next(exp) & 1u) != 0)
                    found = 1;
            }
        }
        if (!found)
            return bbad("v34 rout seed search");
    }
    battle_draw_ledger_reset();
    {
        u8 exp[3];
        u8 v;
        memcpy(exp, rng, 3);
        v = combat_rng_next(exp);
        if (battle_post_round_rout(&b, rng) != 1 ||
            rng[0] != exp[0] || rng[1] != exp[1] || rng[2] != exp[2])
            return bbad("v34 rout rng");
        if (l.total_draws != 1 || l.total_calls != 1 ||
            l.shot_count != 0 || l.event_count != 1 ||
            l.site_draws[BATTLE_DRAW_ROUT] != 1 ||
            l.events[0].site != BATTLE_DRAW_ROUT ||
            l.events[0].kind != 0 || l.events[0].value != v ||
            l.events[0].shot != 0)
            return bbad("v34 rout ledger");
    }

    /* 8) Disable -> getter NULL and no observation, RNG behavior unchanged. */
    battle_draw_ledger_set(NULL);
    if (battle_draw_ledger_get() != NULL)
        return bbad("v34 ledger disable");
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_HUMAN, "HUMAN", ARM20, ARM20,
                    5, 0);
    b.units[0].action = 2;
    b.units[0].move_mode = 0xFF;
    rng[0] = 4; rng[1] = 3; rng[2] = 2;
    s = battle_fire_shot(&b, 0, 16, 0x10, rng, combat_weapons);
    if (!s.hit || rng[0] != 129 || rng[1] != 12 || rng[2] != 9)
        return bbad("v34 disabled behavior neutral");
    if (l.total_draws != 1)
        return bbad("v34 disabled wrote active ledger");
    return 0;
}

/* V35: post-shot 0800:48B7 ANM entry raw draw (1AE8:1AD6).  Verified static
 * gate: hit + weapon index >= 7 + 42F6[target] visible + [bp-24h] != 0; the
 * 48B7 entry then consumes exactly one raw 0BC0 byte.  Geometry below is the
 * captured live4 round2 shot1 (unit0 020C/C037 center, target12 020F/C043 ->
 * visible), the only draw the round ledger previously left known-open.
 * HARNESS. */
static int battle_selftest_v35_present_48b7(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    BattleDrawLedger l;
    u8 rng[3], exp[3];
    int i;

    /* [bp-24h] decode: only the verified 1AE8 branches set it. */
    battle_init(&b);
    if (battle_present_anm_index(&b, 1, 12, 0x10) != 4 ||
        battle_present_anm_index(&b, 1, 12, 0x0F) != 4 ||
        battle_present_anm_index(&b, 1, 12, 0x12) != 4)
        return bbad("v35 index party 4");
    b.units[1].d55e = 1;
    if (battle_present_anm_index(&b, 1, 12, 0x10) != 7)
        return bbad("v35 index party 7");
    if (battle_present_anm_index(&b, 12, 0, 0x10) != 0 ||
        battle_present_anm_index(&b, 12, 1, 0x10) != 0)
        return bbad("v35 index enemy d55e0");
    b.units[12].d55e = 1;
    if (battle_present_anm_index(&b, 12, 0, 0x10) != 3 ||
        battle_present_anm_index(&b, 12, 1, 0x10) != 0)
        return bbad("v35 index enemy d55e1");
    if (battle_present_anm_index(&b, 1, 2, 0x0A) != 1 ||
        battle_present_anm_index(&b, 1, 13, 0x0B) != 1 ||
        battle_present_anm_index(&b, 1, 4, 0x0A) != 0 ||
        battle_present_anm_index(&b, 1, 16, 0x0B) != 0 ||
        battle_present_anm_index(&b, 1, 12, 0x1F) != 0)
        return bbad("v35 index 0a0b/other");

    battle_draw_ledger_set(&l);
    for (i = 0; i < 5; i++) {
        int hit = (i == 0 || i == 2 || i == 3 || i == 4) ? 1 : 0;
        u8 widx = (u8)(i == 3 ? 0x1F : 0x10);
        /* i==0: target visible only AFTER the 1F09/0E4B refresh -> the
         * 1AD6 gate reads the STALE 42F6[target] (1AE8:1A25 before
         * 1A8D) -> no draw. i==4: same geometry with 42F6[target]
         * already set pre-call -> draw (the live-capture pre-state). */
        int want = (i == 4) ? 1 : 0;
        battle_init(&b);
        b.map.raw_len = 0;
        b.map.gate = 0xFF;
        memset(b.map.props, 0x11, sizeof b.map.props);
        b.combat_graphics = 1;
        b.c620 = 0;
        battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                        0x020C, 0xC037);
        battle_add_unit(&b, 1, SIDE_PARTY, KIND_MECH, "A", ARM20, ARM20,
                        0x0213, 0xC03E);
        battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", ARM20, ARM20,
                        (i == 2) ? 0xFFFF : 0x020F,
                        (i == 2) ? 0xFFFF : 0xC043);
        if (i == 4)
            b.visible[12] = 1;
        battle_draw_ledger_reset();
        rng[0] = 0x05; rng[1] = 0x97; rng[2] = 0x5F; /* live round2 pre */
        memcpy(exp, rng, 3);
        if (want)
            (void)combat_rng_next(exp);
        battle_present_shot(&b, 1, 12, 0, 0, 0, 0, 0, widx, hit, rng);
        if (i != 2 && !b.visible[12])
            return bbad("v35 captured geometry visible");
        if (l.site_draws[BATTLE_DRAW_PRESENT_48B7] != (u32)want ||
            l.site_calls[BATTLE_DRAW_PRESENT_48B7] != (u32)want)
            return bbad("v35 present draw ledger");
        if (want) {
            const BattleDrawEvent *e = &l.events[l.event_count - 1];
            if (e->site != BATTLE_DRAW_PRESENT_48B7 || e->kind != 0 ||
                e->draws != 1)
                return bbad("v35 present event kind");
        } else if (l.total_draws != 0) {
            return bbad("v35 present neutral");
        }
        if (rng[0] != exp[0] || rng[1] != exp[1] || rng[2] != exp[2])
            return bbad("v35 present rng");
    }

    /* Ledger neutrality: disabled ledger, same hit geometry with the
     * target already visible pre-call -> RNG still advances exactly one
     * raw step (the draw is real behavior). */
    battle_draw_ledger_set(NULL);
    battle_init(&b);
    b.map.raw_len = 0;
    b.map.gate = 0xFF;
    memset(b.map.props, 0x11, sizeof b.map.props);
    b.combat_graphics = 1;
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "M", ARM20, ARM20,
                    0x020C, 0xC037);
    battle_add_unit(&b, 1, SIDE_PARTY, KIND_MECH, "A", ARM20, ARM20,
                    0x0213, 0xC03E);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "E", ARM20, ARM20,
                    0x020F, 0xC043);
    b.visible[12] = 1;
    rng[0] = 0x05; rng[1] = 0x97; rng[2] = 0x5F;
    memcpy(exp, rng, 3);
    (void)combat_rng_next(exp);
    battle_present_shot(&b, 1, 12, 0, 0, 0, 0, 0, 0x10, 1, rng);
    if (rng[0] != exp[0] || rng[1] != exp[1] || rng[2] != exp[2])
        return bbad("v35 disabled behavior neutral");
    return 0;
}

/* V36: 0FAE:0C63 trailing C614 cleanup (0EA5-0F1F). For each empty C614
 * record (byte0 0xFF) the mapped unit j = i+4 (+4 if >= 0xC) gets
 * x/y = 0xFFFF (i != 0), D55E = 0xFE (j >= 0x10) and D55E[4] = 0x96
 * (i == 0); occupied records are skipped entirely. */
static void battle_selftest_v36_seed(BattleState *b)
{
    int k;
    for (k = 0; k < BATTLE_UNITS; k++) {
        b->units[k].x = 0x1000 + k;
        b->units[k].y = 0x2000 + k;
        b->units[k].d55e = 0x55;
    }
}

static int battle_selftest_v36_empty_c614(void)
{
    BattleState b;
    int i, k;

    /* A) Every record empty: i=0 -> unit 4 keeps coords, D55E=0x96;
     * i=1..7 -> units 5..11 coords FFFF, D55E untouched;
     * i=8..15 -> units 16..23 coords FFFF, D55E=0xFE. */
    battle_init(&b);
    battle_selftest_v36_seed(&b);
    for (i = 0; i < BATTLE_INFANTRY_RECORDS; i++)
        b.infantry_records[i][0] = 0xFF;
    battle_dissipate_heat(&b);
    if (b.units[4].x != 0x1004 || b.units[4].y != 0x2004 ||
        b.units[4].d55e != 0x96)
        return bbad("v36 i=0 unit4 coords kept + D55E 0x96");
    for (k = 5; k <= 11; k++) {
        if (b.units[k].x != 0xFFFF || b.units[k].y != 0xFFFF ||
            b.units[k].d55e != 0x55)
            return bbad("v36 i=1..7 units 5..11");
    }
    for (k = 16; k <= 23; k++) {
        if (b.units[k].x != 0xFFFF || b.units[k].y != 0xFFFF ||
            b.units[k].d55e != 0xFE)
            return bbad("v36 i=8..15 units 16..23");
    }
    for (k = 0; k < 4; k++) {
        if (b.units[k].x != 0x1000 + k || b.units[k].y != 0x2000 + k ||
            b.units[k].d55e != 0x55)
            return bbad("v36 mechs 0..3 untouched");
    }
    for (k = 12; k < 16; k++) {
        if (b.units[k].x != 0x1000 + k || b.units[k].y != 0x2000 + k ||
            b.units[k].d55e != 0x55)
            return bbad("v36 mechs 12..15 untouched");
    }

    /* B) Occupied records are skipped entirely (record 0 -> no D55E[4]
     * write), empty ones still act on their mapped unit. */
    battle_init(&b);
    battle_selftest_v36_seed(&b);
    for (i = 0; i < BATTLE_INFANTRY_RECORDS; i++)
        b.infantry_records[i][0] = 0; /* occupied */
    b.infantry_records[5][0] = 0xFF;  /* -> unit 9  */
    b.infantry_records[12][0] = 0xFF; /* -> unit 20 */
    b.infantry_records[15][0] = 0xFF; /* -> unit 23 */
    battle_dissipate_heat(&b);
    if (b.units[4].x != 0x1004 || b.units[4].y != 0x2004 ||
        b.units[4].d55e != 0x55)
        return bbad("v36 occupied record 0 untouched");
    if (b.units[9].x != 0xFFFF || b.units[9].y != 0xFFFF ||
        b.units[9].d55e != 0x55)
        return bbad("v36 record 5 -> unit 9");
    if (b.units[20].x != 0xFFFF || b.units[20].y != 0xFFFF ||
        b.units[20].d55e != 0xFE)
        return bbad("v36 record 12 -> unit 20");
    if (b.units[23].x != 0xFFFF || b.units[23].y != 0xFFFF ||
        b.units[23].d55e != 0xFE)
        return bbad("v36 record 15 -> unit 23");
    for (k = 0; k < BATTLE_UNITS; k++) {
        if (k == 9 || k == 20 || k == 23)
            continue;
        if (b.units[k].x != 0x1000 + k || b.units[k].y != 0x2000 + k ||
            b.units[k].d55e != 0x55)
            return bbad("v36 occupied/no-write slots untouched");
    }

    /* C) The C614 records themselves are read-only here. */
    if (b.infantry_records[5][0] != 0xFF ||
        b.infantry_records[12][0] != 0xFF || b.infantry_records[0][0] != 0 ||
        b.infantry_records[8][0] != 0)
        return bbad("v36 C614 records unchanged");
    return 0;
}

/* V37: outer post-shot 0800:48B7 gates (1AE8:0D09..0D76, file
 * 0x16280+0xCFA..0xD80).  Both calls enter 0800:48B7, whose entry always
 * consumes exactly one raw 0BC0 byte; the first block clears 4586, so at
 * most one of the two fires per shot unless 3986 is clear. HARNESS. */
static int battle_selftest_v37_post_shot_48b7(void)
{
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleState b;
    BattleDrawLedger l;
    u8 rng[3], exp[3];
    int shots, k;

    /* [bp-0Ch] mapped target index: Path B target or -8, Path A -4/-8. */
    if (battle_shot_story_idx(0) != 0 || battle_shot_story_idx(3) != 3 ||
        battle_shot_story_idx(12) != 4 || battle_shot_story_idx(15) != 7 ||
        battle_shot_story_idx(4) != 0 || battle_shot_story_idx(11) != 7 ||
        battle_shot_story_idx(16) != 8 || battle_shot_story_idx(23) != 15)
        return bbad("v37 mapped story idx");

    battle_init(&b);
    battle_draw_ledger_set(&l);
    rng[0] = 0x05; rng[1] = 0x97; rng[2] = 0x5F;

    /* A) neither flag -> no draw, no state change. */
    battle_draw_ledger_reset();
    memcpy(exp, rng, 3);
    battle_present_post_shot(&b, 1, rng);
    if (l.total_draws != 0 || memcmp(rng, exp, 3) != 0)
        return bbad("v37 neutral");

    /* B) 3986 byte != 0, 2E3A != 0, target != 0xD -> 0D39 draws once,
     * clears 4586, and the 0D76 clear zeroes 3986. */
    b.flag_3986 = 1;
    b.flag_4586 = 7;
    battle_draw_ledger_reset();
    memcpy(exp, rng, 3);
    (void)combat_rng_next(exp);
    battle_present_post_shot(&b, 1, rng);
    if (l.site_draws[BATTLE_DRAW_PRESENT_48B7] != 1 ||
        l.site_calls[BATTLE_DRAW_PRESENT_48B7] != 1 || b.flag_4586 != 0 ||
        b.flag_3986 != 0 ||
        memcmp(rng, exp, 3) != 0)
        return bbad("v37 0d39 draw + 4586 clear");

    /* C) 3986 != 0 but 2E3A == 0: no draw, 4586 still cleared (the store
     * precedes the 2E3A test); 3986 cleared at 0D76. */
    b.flag_3986 = 1;
    b.flag_4586 = 7;
    b.combat_graphics = 0;
    battle_draw_ledger_reset();
    battle_present_post_shot(&b, 1, rng);
    if (l.total_draws != 0 || b.flag_4586 != 0 || b.flag_3986 != 0)
        return bbad("v37 2E3A gate clear-only");

    /* D) 3986 != 0, 2E3A != 0, target 0xD with E48E != 0 -> skip draw;
     * 0D76 still clears 3986. */
    b.combat_graphics = 1;
    b.room_active = 1;
    b.flag_3986 = 1;
    battle_draw_ledger_reset();
    memcpy(exp, rng, 3);
    battle_present_post_shot(&b, 0x0D, rng);
    if (l.total_draws != 0 || memcmp(rng, exp, 3) != 0 ||
        b.flag_3986 != 0)
        return bbad("v37 room target skip");

    /* E) same but E48E == 0 (re-armed 3986) -> draw. */
    b.room_active = 0;
    b.flag_3986 = 1;
    battle_draw_ledger_reset();
    memcpy(exp, rng, 3);
    (void)combat_rng_next(exp);
    battle_present_post_shot(&b, 0x0D, rng);
    if (l.site_draws[BATTLE_DRAW_PRESENT_48B7] != 1 ||
        memcmp(rng, exp, 3) != 0)
        return bbad("v37 room target draw");

    /* F) 3986 == 0, 4586 != 0, C620 == mapped idx (12 -> 4), 2E3A != 0 ->
     * 0D6E draws once and does NOT clear 4586. */
    b.flag_3986 = 0;
    b.flag_4586 = 7;
    b.c620 = 4;
    battle_draw_ledger_reset();
    memcpy(exp, rng, 3);
    (void)combat_rng_next(exp);
    battle_present_post_shot(&b, 12, rng);
    if (l.site_draws[BATTLE_DRAW_PRESENT_48B7] != 1 ||
        b.flag_4586 != 7 || memcmp(rng, exp, 3) != 0)
        return bbad("v37 0d6e draw no clear");

    /* G) C620 mismatch -> no draw. */
    b.c620 = 5;
    battle_draw_ledger_reset();
    battle_present_post_shot(&b, 12, rng);
    if (l.total_draws != 0)
        return bbad("v37 c620 mismatch");

    /* H) 2E3A == 0 -> no draw. */
    b.c620 = 4;
    b.combat_graphics = 0;
    battle_draw_ledger_reset();
    battle_present_post_shot(&b, 12, rng);
    if (l.total_draws != 0)
        return bbad("v37 0d6e 2E3A gate");

    /* I) Both gates armed: 0D39 clears 4586 first, so exactly one draw. */
    b.combat_graphics = 1;
    b.flag_3986 = 1;
    b.flag_4586 = 7;
    b.c620 = 4;
    battle_draw_ledger_reset();
    battle_present_post_shot(&b, 12, rng);
    if (l.site_draws[BATTLE_DRAW_PRESENT_48B7] != 1)
        return bbad("v37 at most one draw");

    /* J) C620 sign-extended: 0x84 never equals a positive mapped idx. */
    b.flag_3986 = 0;
    b.flag_4586 = 7;
    b.c620 = 0x84;
    battle_draw_ledger_reset();
    battle_present_post_shot(&b, 12, rng);
    if (l.total_draws != 0)
        return bbad("v37 c620 sign extend");

    /* K) Executor wiring: flags staged zero -> no post-shot draw in a full
     * AI round; 3986 = 1 -> the first actioned shot's 0D39 draws exactly
     * once, then 0D76 clears 3986 so no later shot leaks another draw. */
    for (k = 0; k < 2; k++) {
        static const u8 ARM255[BATTLE_LOCS] =
            { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
              0xFF };
        u8 st255[BATTLE_STRUCT] =
            { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
        battle_init(&b);
        battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "MECH", ARM20, ARM20,
                        0, 0);
        battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM255,
                        ARM255, 20, 0);
        b.units[0].crit_slots[0] = 0x18; /* raw -> idx 0x17, anm idx 0 */
        b.units[0].ammo_stage[0] = 1;
        b.units[0].walk_mp = 4;
        b.units[0].actuators[0] = 0x07;
        b.units[0].actuators[1] = 0x07;
        b.units[12].walk_mp = 4;
        b.units[12].actuators[0] = 0;
        b.units[12].actuators[1] = 0;
        (void)battle_set_unit_structure(&b, 12, st255);
        b.flag_3986 = (u8)k;
        rng[0] = 4; rng[1] = 3; rng[2] = 2;
        battle_draw_ledger_reset();
        shots = battle_run_round_ai(&b, rng, combat_weapons);
        if (shots < 1)
            return bbad("v37 round fired");
        if (k == 0 && l.site_draws[BATTLE_DRAW_PRESENT_48B7] != 0)
            return bbad("v37 round neutral gates");
        if (k == 1 &&
            (l.site_draws[BATTLE_DRAW_PRESENT_48B7] != 1 ||
             l.site_calls[BATTLE_DRAW_PRESENT_48B7] != 1 ||
             b.flag_3986 != 0))
            return bbad("v37 round one post draw + 0d76 clear");
    }

    battle_draw_ledger_set(NULL);
    return 0;
}

/* V38: 1AE8:1C82..1D58 room/dummy teardown.  Guards: dummy flag arg7
 * [bp+12] != 0, E48E != 0, target slot [bp+8] == 0x0D.  Zero RNG; the only
 * call with side effects is 0800:0E4B at 1D0C (pure cache update). */
static int battle_selftest_v38_room_dummy(void)
{
    BattleState b;
    BattleDrawLedger l;
    int i, k;

    battle_draw_ledger_set(&l);

    /* A) Each guard alone skips every write. */
    for (k = 0; k < 3; k++) {
        battle_init(&b);
        b.room_active = (k == 0) ? 0 : 1;
        b.dummy_flag = (k == 1) ? 0 : 1;
        b.units[0].x = 0x020C;
        b.units[0].y = 0xC037;
        b.cursor_x = 0x1111;
        b.cursor_y = 0x2222;
        b.d32f = 0x33;
        b.room_window = 0x44;
        b.units[14].x = 0x5555;
        b.units[15].y = 0x6666;
        b.facing[14] = 0x77;
        b.room_story_src[0] = 0x99;
        b.room_story_slot6[0] = 0xAA;
        battle_draw_ledger_reset();
        battle_present_room_dummy(&b, (k == 2) ? 0x0C : 0x0D);
        if (b.room_active != ((k == 0) ? 0 : 1) || b.d32f != 0x33 ||
            b.room_window != 0x44 || b.units[14].x != 0x5555 ||
            b.units[15].y != 0x6666 || b.facing[14] != 0x77 ||
            b.room_story_slot6[0] != 0xAA || b.cursor_x != 0x1111 ||
            b.cursor_y != 0x2222 || l.total_draws != 0)
            return bbad("v38 guard skip");
    }

    /* B) Taken branch: exact writes, 0E4B cache call, story copies, no
     * RNG, cursor restored. */
    battle_init(&b);
    b.map.gate = 0xFF;
    memset(b.map.props, 0x11, sizeof b.map.props);
    b.room_active = 1;
    b.dummy_flag = 1;
    b.units[0].x = 0x020C;
    b.units[0].y = 0xC037;
    b.units[12].x = 0x020F;
    b.units[12].y = 0xC043;
    for (i = 0; i < BATTLE_STORY_STRIDE; i++)
        b.room_story_src[i] = (u8)(i ^ 0x5A);
    b.room_story_slot6[0] = 0xAA;
    b.room_story_slot7[0] = 0xBB;
    b.units[14].display_409a = 0x77;
    b.units[15].display_409a = 0x88;
    b.units[14].d55e = 0x77;
    b.units[15].d55e = 0x88;
    b.units[14].x = 0x1111;
    b.units[15].x = 0x2222;
    b.units[14].y = 0x3333;
    b.units[15].y = 0x4444;
    b.units[14].alive = 0;
    b.units[15].alive = 0;
    b.facing[14] = 0x77;
    b.facing[15] = 0x77;
    b.weapon_map[14] = 0x77;
    b.weapon_map[15] = 0x77;
    b.cursor_x = 0x1111;
    b.cursor_y = 0x2222;
    battle_draw_ledger_reset();
    battle_present_room_dummy(&b, 0x0D);
    if (b.room_active != 0)
        return bbad("v38 E48E cleared");
    if (b.d32f != 1)
        return bbad("v38 D32F set");
    if (b.room_window != 4)
        return bbad("v38 window 4");
    if (b.room_stream[0][0] != 0x02A0 || b.room_stream[0][1] != 0x27E8 ||
        b.room_stream[1][0] != 0x02A0 || b.room_stream[1][1] != 0x27E8)
        return bbad("v38 stream words");
    if (b.units[14].display_409a != 0 || b.units[15].display_409a != 0 ||
        b.units[14].d55e != 0 || b.units[15].d55e != 0)
        return bbad("v38 409A/D55E slots 14/15");
    if (b.facing[14] != 4 || b.weapon_map[14] != 4 ||
        b.facing[15] != 0 || b.weapon_map[15] != 0)
        return bbad("v38 3920/396C slots 14/15");
    if (b.units[14].alive != 1 || b.units[15].alive != 1)
        return bbad("v38 406A slots 14/15");
    if (b.units[14].x != 0x097D || b.units[15].x != 0x097D ||
        b.units[14].y != 0x8030 || b.units[15].y != 0x8070)
        return bbad("v38 4004/4036 slots 14/15");
    for (i = 0; i < BATTLE_STORY_STRIDE; i++) {
        if (b.room_story_slot6[i] != b.room_story_src[i] ||
            b.room_story_slot7[i] != b.room_story_src[i])
            return bbad("v38 story 0x7D copies");
    }
    if (b.cursor_x != 0x1111 || b.cursor_y != 0x2222)
        return bbad("v38 cursor restored");
    if (b.map.base != 0x80)
        return bbad("v38 18EF base");
    if (memcmp(b.map_window_save, b.map.props, BATTLE_MAP_WINDOW) != 0)
        return bbad("v38 1ECE window save");
    if (!b.visible[12])
        return bbad("v38 0E4B call visible[12]");
    if (l.total_draws != 0)
        return bbad("v38 zero RNG");

    /* C) Second call is inert (E48E now 0). */
    b.room_story_src[0] ^= 0xFF;
    battle_present_room_dummy(&b, 0x0D);
    if (b.room_story_slot6[0] == b.room_story_src[0] || b.d32f != 1 ||
        b.room_window != 4)
        return bbad("v38 second call inert");

    battle_draw_ledger_set(NULL);
    return 0;
}

/* V39: 1AE8:0BA4/0C71 internal-structure flag setter + 0D76 clear.
 * White-box vectors over the decoded damage-transfer loop (EXE
 * 0x16E24/0x16EF1 stores of [5676]:0x3986 at 0x16E28/0x16EF5) and the
 * unconditional post-shot clear (EXE 0x17015 store 0x17019).  Other
 * armor/structure locations are staged 0xFF so a transfer chain cannot
 * add unrelated passes. HARNESS. */
static int battle_selftest_v39_structure_flag(void)
{
    BattleState b;
    BattleUnit d;
    BattleShot s;
    BattleDrawLedger l;
    u8 rng[3];
    int kill;

    /* A) Exact consume: structure[0]=2, code 0x1C, pool 2 -> set. */
    battle_init(&b);
    memset(&d, 0, sizeof d);
    memset(&s, 0, sizeof s);
    memset(d.armor, 0xFF, sizeof d.armor);
    memset(d.structure, 0xFF, sizeof d.structure);
    d.structure[0] = 2;
    rng[0] = 1; rng[1] = 2; rng[2] = 3;
    kill = battle_apply_damage_loop(&b, &d, 0x1C, 2, &s, rng);
    if (b.flag_3986 != 1 || d.structure[0] != 0 || kill != 0)
        return bbad("v39 exact 1c sets");

    /* B) Overkill from 0x21 (structure[5]=1, pool 3) -> set. */
    battle_init(&b);
    memset(&d, 0, sizeof d);
    memset(&s, 0, sizeof s);
    memset(d.armor, 0xFF, sizeof d.armor);
    memset(d.structure, 0xFF, sizeof d.structure);
    d.structure[5] = 1;
    rng[0] = 1; rng[1] = 2; rng[2] = 3;
    (void)battle_apply_damage_loop(&b, &d, 0x21, 3, &s, rng);
    if (b.flag_3986 != 1 || d.structure[5] != 0)
        return bbad("v39 overkill 21 sets");

    /* C) Overkill with zero old value: structure[0]=0, code 0x1C,
     * pool 5 -> no set (0x0C5F jz). */
    battle_init(&b);
    memset(&d, 0, sizeof d);
    memset(&s, 0, sizeof s);
    memset(d.armor, 0xFF, sizeof d.armor);
    memset(d.structure, 0xFF, sizeof d.structure);
    d.structure[0] = 0;
    rng[0] = 1; rng[1] = 2; rng[2] = 3;
    (void)battle_apply_damage_loop(&b, &d, 0x1C, 5, &s, rng);
    if (b.flag_3986 != 0)
        return bbad("v39 overkill zero-old no set");

    /* D) Exact consume at a non-0x1C/0x21 location: structure[1]=2,
     * code 0x1D, pool 2 -> no set. */
    battle_init(&b);
    memset(&d, 0, sizeof d);
    memset(&s, 0, sizeof s);
    memset(d.armor, 0xFF, sizeof d.armor);
    memset(d.structure, 0xFF, sizeof d.structure);
    d.structure[1] = 2;
    rng[0] = 1; rng[1] = 2; rng[2] = 3;
    (void)battle_apply_damage_loop(&b, &d, 0x1D, 2, &s, rng);
    if (b.flag_3986 != 0 || d.structure[1] != 0)
        return bbad("v39 exact 1d no set");

    /* E) Partial consume: structure[0]=5, code 0x1C, pool 2 -> no set,
     * structure 3 (0x0B96 jnz path). */
    battle_init(&b);
    memset(&d, 0, sizeof d);
    memset(&s, 0, sizeof s);
    memset(d.armor, 0xFF, sizeof d.armor);
    memset(d.structure, 0xFF, sizeof d.structure);
    d.structure[0] = 5;
    rng[0] = 1; rng[1] = 2; rng[2] = 3;
    (void)battle_apply_damage_loop(&b, &d, 0x1C, 2, &s, rng);
    if (b.flag_3986 != 0 || d.structure[0] != 3)
        return bbad("v39 partial no set");

    /* F) Kill cleanup clears the flag (1543:0A35 byte stores). */
    battle_init(&b);
    b.flag_3986 = 9;
    b.flag_4586 = 7;
    battle_kill_cleanup(&b, 0);
    if (b.flag_3986 != 0 || b.flag_4586 != 0)
        return bbad("v39 kill cleanup clears");

    /* G) No leak: two consecutive post-shot blocks with 3986 armed draw
     * once total; 0D76 clears between them. */
    battle_init(&b);
    battle_draw_ledger_set(&l);
    b.combat_graphics = 1;
    b.flag_3986 = 1;
    b.flag_4586 = 7;
    battle_draw_ledger_reset();
    battle_present_post_shot(&b, 1, rng);
    if (l.site_draws[BATTLE_DRAW_PRESENT_48B7] != 1 || b.flag_3986 != 0)
        return bbad("v39 first post-shot draws + clears");
    b.flag_4586 = 7;
    battle_draw_ledger_reset();
    battle_present_post_shot(&b, 1, rng);
    if (l.total_draws != 0)
        return bbad("v39 second post-shot no leak");
    battle_draw_ledger_set(NULL);
    return 0;
}

/* V40: 1E46 tail marker epilogue. White-box: one 2D6 (already modeled);
 * roll 5..9 -> no marker; otherwise 183B:27C9(0x7C, target.x+dx,
 * target.y+dy) with high-bit normalization and the D457/D497/D4D7/D517/
 * D557 ring append (Path A dx=0xFFFF, Path B dy=0xFFFF). HARNESS. */
static int battle_selftest_v40_tail_marker(void)
{
    BattleState b;
    BattleShot s;
    u8 rng[3];
    int i, seed_out = -1, seed_in = -1;

    /* Find seeds whose tail 2D6 is outside / inside [5,9]. */
    for (i = 0; i < 256 && (seed_out < 0 || seed_in < 0); i++) {
        u8 t[3];
        u8 d1, d2;
        t[0] = (u8)i; t[1] = 3; t[2] = 2;
        memcpy(rng, t, 3);
        d1 = combat_rng_die(rng);
        d2 = combat_rng_die(rng);
        if ((d1 + d2 < 5 || d1 + d2 > 9) && seed_out < 0)
            seed_out = i;
        if (d1 + d2 >= 5 && d1 + d2 <= 9 && seed_in < 0)
            seed_in = i;
    }
    if (seed_out < 0 || seed_in < 0)
        return bbad("v40 seed search");

    /* A) Path B (dy = -1) normalization + packed fields. */
    battle_init(&b);
    memset(&s, 0, sizeof s);
    b.units[0].x = 0x1234;
    b.units[0].y = 0xC000;
    rng[0] = (u8)seed_out; rng[1] = 3; rng[2] = 2;
    battle_fire_tail(&b, &s, 0, 1, rng);
    if (!s.tail_fired || b.marker_d557 != 1 ||
        b.marker_d457[0] != 0x7C || b.marker_d4d7[0] != 0x34 ||
        b.marker_d517[0] != 0x7F || b.marker_d497[0] != 0xB2)
        return bbad("v40 path B marker");

    /* B) Path A (dx = -1) normalization + packed fields. */
    b.units[1].x = 0x1200;
    b.units[1].y = 0x2345;
    rng[0] = (u8)seed_out; rng[1] = 3; rng[2] = 2;
    battle_fire_tail(&b, &s, 1, 0, rng);
    if (b.marker_d557 != 2 ||
        b.marker_d457[1] != 0x7C || b.marker_d4d7[1] != 0x7F ||
        b.marker_d517[1] != 0x45 || b.marker_d497[1] != 0x23)
        return bbad("v40 path A marker");

    /* C) Roll in [5,9] -> no append. */
    rng[0] = (u8)seed_in; rng[1] = 3; rng[2] = 2;
    battle_fire_tail(&b, &s, 0, 1, rng);
    if (b.marker_d557 != 2)
        return bbad("v40 in-range roll no marker");

    /* D) Ring wraps 0x3F -> 0. */
    b.marker_d557 = 0x3F;
    rng[0] = (u8)seed_out; rng[1] = 3; rng[2] = 2;
    battle_fire_tail(&b, &s, 0, 1, rng);
    if (b.marker_d557 != 0 || b.marker_d457[0x3F] != 0x7C ||
        b.marker_d457[0] != 0x7C)
        return bbad("v40 marker wrap");
    return 0;
}

int selftest_battle(void)
{
    if (battle_selftest_nat_r1())
        return 1;
    if (battle_selftest_srm_r2())
        return 1;
    if (battle_selftest_v1_dr1())
        return 1;
    if (battle_selftest_v2_exit())
        return 1;
    if (battle_selftest_v3_kick())
        return 1;
    if (battle_selftest_v4_tail())
        return 1;
    if (battle_selftest_v5_path_a())
        return 1;
    if (battle_selftest_v6_dispatch())
        return 1;
    if (battle_selftest_v7_transfer())
        return 1;
    if (battle_selftest_v8_kick_damage())
        return 1;
    if (battle_selftest_v9_path_a_edges())
        return 1;
    if (battle_selftest_v10_path_a_passes())
        return 1;
    if (battle_selftest_elude())
        return 1;
    if (battle_selftest_setup_move_kill())
        return 1;
    if (battle_selftest_v11_crit())
        return 1;
    if (battle_selftest_v12_heat())
        return 1;
    if (battle_selftest_v13_wrap_up())
        return 1;
    if (battle_selftest_v14_kill_cleanup())
        return 1;
    if (battle_selftest_v15_sequence())
        return 1;
    if (battle_selftest_v16_ai_plan())
        return 1;
    if (battle_selftest_v17_executor_helpers())
        return 1;
    if (battle_selftest_v18_ai_round())
        return 1;
    if (battle_selftest_v19_executor_semantics())
        return 1;
    if (battle_selftest_v20_manual_plan())
        return 1;
    if (battle_selftest_v21_map_los())
        return 1;
    if (battle_selftest_v22_step_path())
        return 1;
    if (battle_selftest_v23_planner_dest())
        return 1;
    if (battle_selftest_v24_live_round4())
        return 1;
    if (battle_selftest_v25_map_window())
        return 1;
    if (battle_selftest_v26_facing_stream())
        return 1;
    if (battle_selftest_v27_ammo_alias())
        return 1;
    if (battle_selftest_v28_notarget_edge())
        return 1;
    if (battle_selftest_v29_193b_edges())
        return 1;
    if (battle_selftest_v30_live_row_skill())
        return 1;
    if (battle_selftest_v31_post_round_rout())
        return 1;
    if (battle_selftest_v32_present_0e4b())
        return 1;
    if (battle_selftest_v33_present_wiring())
        return 1;
    if (battle_selftest_v34_draw_ledger())
        return 1;
    if (battle_selftest_v35_present_48b7())
        return 1;
    if (battle_selftest_v36_empty_c614())
        return 1;
    if (battle_selftest_v37_post_shot_48b7())
        return 1;
    if (battle_selftest_v38_room_dummy())
        return 1;
    if (battle_selftest_v39_structure_flag())
        return 1;
    if (battle_selftest_v40_tail_marker())
        return 1;
    if (battle_selftest_perturb())
        return 1;
    return 0;
}

/* --- M3.3b combat presentation helpers (see battle.h) ------------------
 * Decoded from the shipped EXE data and the Reko combat listing; no
 * fitting: every table below is a byte-for-byte copy of an EXE table and
 * every branch mirrors a verified instruction sequence. */

/* DS:0x41D8 (file 0x3E388): fire-FX stream, FF-terminated. Consumed by the
 * 1000:5847 target-unit loop after 1000:5FBB re-arms 1F6[0x18] to it. */
static const u8 s_battle_fire_stream[3] = { 0x7C, 0x7D, 0x7C };

/* DS:0x3B06 (file 0x3DCB6): path-direction glyph ids, indexed
 * (dy + 1) * 4 + (dx + 1) by 183B:1774. */
static const u8 s_battle_path_glyph[16] = {
    0x08, 0x01, 0x02, 0x00, 0x07, 0x00, 0x03, 0x00,
    0x06, 0x05, 0x04, 0x00, 0x09, 0x03, 0x0C, 0x06
};

/* DS:0x2ED8 stride 0x11 (file 0x3D088): 33 weapon names, printed by
 * 0DAB:18E8 / the combat message composer. Entry 32 really has six trailing
 * spaces before its NUL. */
static const char *const s_battle_weapon_name[33] = {
    "Cudgel", "Knife", "Sword", "VibroBlade", "Shortbow", "Longbow",
    "Crossbow", "Pistol", "Rifle", "MachineGun", "SR Missile", "Inferno",
    "LaserPistl", "LaserRifle", "Flamer", "SmallLaser", "Med Laser",
    "LargeLaser", "PPC", "AutoCann/2", "AutoCann/5", "AutoCann10",
    "AutoCann20", "MachineGun", "Flamer", "LRMissile5", "LRMissil10",
    "LRMissil15", "LRMissil20", "SRMissile2", "SRMissile4", "SRMissile6",
    "Kick      "
};

/* DS:0x4DDB (file 0x3EF8B): max armour points per type (8 bytes). */
static const u8 s_battle_armor_max[8] = {
    0x00, 0x19, 0x28, 0x1E, 0x32, 0x32, 0x00, 0x6E
};

/* DS:0x4E8A far pointers -> DS:0x46A2 etc. (file 0x3EF3A): armour type
 * display names. Entries 6/7 point at pilot-skill strings in the same DS
 * area; they are kept verbatim because 0DAB:18E8 indexes with the raw
 * C621 byte and has no range check. */
static const char *const s_battle_armor_name[8] = {
    "None", "Flak Vest", "Flak Suit", "Lt Env Suit", "Hv Env Suit",
    "Ablative", "completely unskilled", "an amateur"
};

int battle_fire_stream(int step)
{
    if (step < 0 || step >= 3)
        return -1;
    return s_battle_fire_stream[step];
}

u8 battle_marker_frame(u8 id, unsigned paint)
{
    /* 0800:2AF7: and al,7E / cmp al,7C / jnz; 0800:2B0C: xor byte [D457],1 */
    if ((id & 0x7Eu) == 0x7Cu)
        return (u8)(id ^ (u8)(paint & 1u));
    return id;
}

int battle_walk_draw_pass(unsigned pass, int adapter)
{
    /* 1000:5EB6: cmp word [4FBA],1 / jnz draw; TEST [bp-4],3 / JNZ skip */
    if (adapter == 1)
        return (pass & 3u) == 0;
    return 1;
}

int battle_unit_blit_id(int stream_value, int target)
{
    if (stream_value < 0)
        return -1;
    return stream_value + (target ? BATTLE_BLIT_BASE_TARGET
                                  : BATTLE_BLIT_BASE_ACTING);
}

u8 battle_path_glyph(int dx, int dy)
{
    int idx;
    if (dx < -1 || dx > 1 || dy < -1 || dy > 1)
        return 0;
    idx = (dy + 1) * 4 + (dx + 1);
    return s_battle_path_glyph[idx];
}

int battle_path_marker_width(int slot)
{
    /* 183B:17D4..1802: slots 0..3 and 12..15 use width 3. */
    if ((slot >= 0 && slot < 4) || (slot >= 12 && slot < 16))
        return 3;
    return 1;
}

int battle_path_glyph_run(const u8 *path_row, int row_len, u8 *out, int cap)
{
    int i = 0, n = 0;
    if (path_row == NULL || row_len <= 0)
        return 0;
    /* 183B:189A: read dx, dy; accumulate; glyph = 3B06[(dy+1)*4+(dx+1)];
     * continue while the next first byte is not the 0x02 sentinel. */
    while (i + 1 < row_len && path_row[i] != 0x02u) {
        int dx = (int)(s8)path_row[i];
        int dy = (int)(s8)path_row[i + 1];
        i += 2;
        if (out != NULL && n < cap)
            out[n] = battle_path_glyph(dx, dy);
        n++;
    }
    return (out != NULL && n > cap) ? cap : n;
}

int battle_setup_force_text(int mechs, int humans, char *out, size_t cap)
{
    int n = 0, k;
    if (out == NULL || cap == 0)
        return -1;
    out[0] = '\0';
    k = snprintf(out, cap, "Attacking force:\r");
    if (k < 0 || (size_t)k >= cap)
        return -1;
    n = k;
    if (mechs > 0) {
        /* 1F3D:0053 decimal + DS:0x3414 + optional 0800:2A69 "s"
         * + DS:0x341B " and\r". */
        k = snprintf(out + n, cap - (size_t)n, "%d 'Mech%s and\r", mechs,
                     mechs > 1 ? "s" : "");
        if (k < 0 || (size_t)(n + k) >= cap)
            return -1;
        n += k;
    }
    /* 1F3D:0053 + DS:0x3421 + ("s" unless exactly 1) + 0800:2A7E ".". */
    k = snprintf(out + n, cap - (size_t)n, "%d human%s.", humans,
                 humans != 1 ? "s" : "");
    if (k < 0 || (size_t)(n + k) >= cap)
        return -1;
    n += k;
    return n;
}

const char *battle_setup_text(int id)
{
    static const char *const texts[BATTLE_TEXT_COUNT] = {
        "Engage in combat?",                     /* DS:0x3428 */
        "You did not evade them!",               /* DS:0x343A */
        "These 'Mechs are unlike any you've fought against.  You feel uneasy.",
                                                 /* DS:0x3452 */
        "\rPress a key.",                        /* DS:0x050D */
        "You have eluded your enemies!",         /* DS:0x3936 */
        "You cannot escape these Jenners!",      /* DS:0x3497 */
        "You do not escape! The enemies engage in combat." /* DS:0x34B8 */
    };
    if (id < 0 || id >= BATTLE_TEXT_COUNT)
        return NULL;
    return texts[id];
}

int battle_setup_engage(int engage_yes, int uneasy, u8 rng[3],
                        BattleEngage *out)
{
    BattleEngage e;
    memset(&e, 0, sizeof e);
    if (uneasy)
        e.uneasy = "These 'Mechs are unlike any you've fought against.  "
                   "You feel uneasy.";
    if (engage_yes) {
        e.fight = 1;
    } else {
        /* 183B:0490: one raw 207F:0BC0 draw; al&3 != 0 leaves the battle. */
        if (rng == NULL)
            return 0;
        e.draw = combat_rng_next(rng);
        e.drew = 1;
        if ((e.draw & 3u) != 0) {
            e.evaded = 1;
        } else {
            e.fight = 1;
            e.text = "You did not evade them!";
        }
    }
    if (out != NULL)
        *out = e;
    return 1;
}

const char *battle_shot_text(u8 msg)
{
    switch (msg) {
    case BATTLE_MSG_MISS: return "\rMissed!";     /* DS:0x3EDE */
    case BATTLE_MSG_HIT:  return "\r\x06\rHit ";  /* DS:0x3EE7 */
    case BATTLE_MSG_KILL: return "\rKilled him!"; /* DS:0x41FC */
    default: return NULL;
    }
}

const char *battle_critical_text(void)
{
    return "\rCritical!"; /* DS:0x315E (file 0x3D30E) */
}

const char *battle_weapon_name(int idx)
{
    if (idx < 0 || idx >= 33)
        return NULL;
    return s_battle_weapon_name[idx];
}

const char *battle_armor_type_name(int type)
{
    if (type < 0 || type >= 8)
        return NULL;
    return s_battle_armor_name[type];
}

int battle_armor_type_max(int type)
{
    if (type < 0 || type >= 8)
        return 0;
    return (int)s_battle_armor_max[type];
}

const char *battle_hud_armor_text(int type, int cur)
{
    /* 0DAB:18E8: C621 == 0 -> DS:0x46A2 "None" (via 4E8A[0]); else
     * C622 == 0 -> DS:0x1257 "Ruined"; else 4E8A[C621] name. */
    if (type < 0 || type >= 8)
        return NULL;
    if (type == 0)
        return s_battle_armor_name[0];
    if (cur == 0)
        return "Ruined"; /* DS:0x1257 (file 0x3B407) */
    return s_battle_armor_name[type];
}

int battle_hud_party_text(const char *pilot, const char *mech,
                          char *out, size_t cap)
{
    int k;
    if (pilot == NULL || mech == NULL || out == NULL || cap == 0)
        return -1;
    /* 0DAB:18E8 <4: pilot name (DS:0x1CA table) + DS:0x121E "'s\r" +
     * mech name (3092:C724 story record). */
    k = snprintf(out, cap, "%s's\r%s", pilot, mech);
    if (k < 0 || (size_t)k >= cap)
        return -1;
    return k;
}
