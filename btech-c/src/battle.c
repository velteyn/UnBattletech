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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* OPEN draw-order ledger (RESOLVED 2026-12-14 — was t3 A9): per-shot
 * draws are ALL in 1465 on TWO disjoint paths, not one linear order.
 * 091D path (attacker slots 0-3/12-15): 0971 hitloc 2D6 (always) ->
 * 09D9 raw (exactly 1, kick widx==0x20 only) -> 0A12 gate (flag&0x80
 * exit, flag&0x7F<=1 single-shot) -> 0A1A cluster 2D6 (masked col>1
 * only) -> 0A42 to-hit 2D6 (always) + conditional 1E46-via-miss-scratch
 * tail. Middle path (slots 4-11/16+): 07D9 TN-confirm 2D6 + conditional
 * 0839-scratch tail; zero hitloc/cluster dice. Compositions land EXACT
 * on corpus records: X1 solo-ML-hit-flag1 = 0971+0A42 (D=4); X2
 * ML+SRM2-1-hit-flag2 = 0971+0A42 + 0971+0A1A+0A42 (D=16). Each 19DD =
 * 2 dice + R rejections (200-seed max 7 raw draws/site). 1000: ZERO dice
 * (4889-4C3F = TN/messages/strings). 0728 (x4) + 0FAE (x1) draws are
 * wrap-up-phase. Open: 1E46 tail-gate scratch values (not in corpus ->
 * miss-round compositions keep a +1x2D6 ambiguity); per-round sequencing
 * for Ring 5. Scripted dice order here = the verified order above. */

void battle_init(BattleState *b)
{
    int i;
    memset(b, 0, sizeof *b);
    for (i = 0; i < BATTLE_UNITS; i++)
        b->units[i].slot = i;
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
    u->x = x;
    u->y = y;
    u->alive = 1;
    u->fled = 0;
    u->action = 0;
    u->skill = 0;
    u->terrain = 0;
    u->heat = 0;
    u->story_byte = 0;
    u->link = 0x11;
    u->link_base = 0x11;
    u->link_fallback = 0x15;
    u->tn_scratch = 0;
    u->mid_hitloc = BATTLE_MID_HITLOC_DEFAULT;
    return slot;
}

void battle_setup_story(BattleState *b, const u8 *story, size_t stride)
{
    int i;
    battle_init(b);
    for (i = 0; i < 8; i++) {
        const u8 *sl = story + (size_t)i * stride;
        int unit = (i < 4) ? i : 16 + (i - 4);
        BattleUnit *u = &b->units[unit];
        if (sl[0] == 0x00 || sl[0] == 0xFF)
            continue; /* empty slot (status-byte offset assumed 0) */
        u->slot = unit;
        u->side = (i < 4) ? SIDE_PARTY : SIDE_ENEMY;
        u->kind = KIND_MECH; /* default; human/mech split open */
        memset(u->name, 0, sizeof u->name);
        memcpy(u->armor, sl + 0x11, BATTLE_LOCS);
        memcpy(u->maxarmor, sl + 0x56, BATTLE_LOCS);
        u->x = 0;
        u->y = 0;
        u->alive = 1;
        u->fled = 0;
        u->action = 0;
        u->skill = 0;
        u->terrain = 0;
        u->heat = 0;
        u->story_byte = 0;
        u->link = 0x11;
        u->link_base = 0x11;
        u->link_fallback = 0x15;
        u->tn_scratch = 0;
        u->mid_hitloc = BATTLE_MID_HITLOC_DEFAULT;
    }
    b->phase = BATTLE_INIT;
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

void battle_mark_kill_if_stripped(BattleState *b, int slot)
{
    int i;
    BattleUnit *u = &b->units[slot];
    if (!u->alive)
        return;
    for (i = 0; i < BATTLE_LOCS; i++) {
        if (u->armor[i] != 0)
            return;
    }
    u->alive = 0;
    b->kills++;
    b->last_killer = (u8)b->current_unit;
    b->last_victim = (u8)slot;
}

/* Attacker-slot path dispatch.
 * Original: 1465:0743-0758 (thresholds 4/0x0C/0x10). */
int battle_is_091d_slot(int slot)
{
    if (slot < 4)
        return 1;
    if (slot >= 12 && slot < 16)
        return 1;
    return 0;
}

/* Tail-gate predicate (miss path only).
 * Original: 1E46 fires ONLY via miss-path scratch (0A99) or middle-path
 * scratch (0839); scratch bytes unmodeled (OPEN). */
static int battle_tail_armed(u8 widx, const BattleTailGate *tail)
{
    int in_set;
    if (!tail)
        return 0;
    if (!tail->scratch_nz)
        return 0;
    if (tail->range < 0x10 || tail->range > 0x3F)
        return 0;
    in_set = (widx == 0x0B || widx == 0x10 || widx == 0x11 ||
              widx == 0x12);
    return in_set;
}

/* Consume one tail 2D6 (presentation/position tail unmodeled beyond dice).
 * Original: 1465:1E52 (19DD 2D6; roll in [5,9] -> epilogue skip, else
 * 103B:27C9 position call — both presentation-side, OPEN). */
static void battle_fire_tail(BattleState *b, BattleShot *s, u8 rng[3])
{
    (void)b;
    s->d_tail[0] = combat_rng_die(rng);
    s->d_tail[1] = combat_rng_die(rng);
    s->tail_fired = 1;
}

BattleShot battle_fire_shot(BattleState *b, int attacker, int target,
                            u8 widx, u8 rng[3],
                            const CombatWeapon *weapons,
                            const BattleTailGate *tail)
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
    a = &b->units[attacker];
    d = &b->units[target];
    w = &weapons[widx];
    b->current_unit = attacker;
    b->phase = BATTLE_TARGETING;
    /* TN value is draw-free (slice A 1465:0297-0428 draws 0, re-proven):
     * compute any time. Slot-aware: story/heat addends apply only to
     * party slots 0-3 and enemy slots 12-15 (slice 0330-0428); kick bytes
     * are unmodeled pool bytes (OPEN, staged 0). Caller-staged tn_scratch
     * is the separate 092E >>3 term (source OPEN, default 0). */
    s.tn = (u16)(combat_target_number_ex(a->action, widx == 0x20,
                                        a->skill, a->terrain, a->heat,
                                        a->story_byte, (u8)attacker, 0,
                                        0) + a->tn_scratch);
    s.path091d = battle_is_091d_slot(attacker);
    if (s.path091d) {
        u8 d1, d2, row;
        u8 col;
        u16 total;
        /* (1) Hitloc 2D6 first (091D path ALWAYS). No TN involved yet. */
        row = combat_link_row(combat_link_rows, d->link, d->link_base,
                              d->link_fallback);
        d1 = combat_rng_die(rng);
        d2 = combat_rng_die(rng);
        s.d_hit[0] = d1;
        s.d_hit[1] = d2;
        s.hitloc = combat_hitloc(combat_hitloc_table, row, d1, d2);
        /* (2) Kick slice (widx==0x20 only): one raw + override + idiv-5
         * quotient (presentation-side, draws exactly the 1 raw). The
         * override replaces the rolled hitloc ([BP-96]); the quotient
         * (link/5; OPEN dividend note in battle.h) feeds presentation. */
        if (widx == 0x20) {
            u8 raw = combat_rng_next(rng);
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
            d1 = combat_rng_die(rng);
            d2 = combat_rng_die(rng);
            s.d_clu[0] = d1;
            s.d_clu[1] = d2;
            total = combat_cluster_total(combat_cluster_table, w->dmg,
                                        col, d1, d2);
        }
        /* (5) To-hit 2D6 AFTER hitloc/cluster dice (order fix). Hit iff
         * sum >= TN (replay_corpus check_shot rule). */
        b->phase = BATTLE_TOHIT;
        d1 = combat_rng_die(rng);
        d2 = combat_rng_die(rng);
        s.d_tn[0] = d1;
        s.d_tn[1] = d2;
        s.hit = ((u16)d1 + (u16)d2 >= s.tn) ? 1 : 0;
        if (!s.hit) {
            /* (6m) Miss: tail check, no damage. */
            if (battle_tail_armed(widx, tail))
                battle_fire_tail(b, &s, rng);
            b->phase = BATTLE_POSTFIRE;
            return s;
        }
        /* (6h) Hit: FULL record dmg (live rule), saturate at 0xFF. */
        b->phase = BATTLE_FIRE;
        s.damage = total;
        combat_apply_damage(d->armor, s.hitloc,
                            total > 0xFF ? 0xFF : (u8)total);
        b->phase = BATTLE_POSTFIRE;
        battle_mark_kill_if_stripped(b, target);
        s.killed = !d->alive;
        return s;
    }
    /* Middle path (slots 4-11/16+): (1) NO hitloc dice at all — the
     * 0781-07D6 19F3-loop for flag&0x80 runs zero RNG draws (statically
     * proven: no 0x36DB refs, no far calls in proc+callees), modeled as
     * no-op. (2) Confirm 2D6 at the TN-roll position. */
    {
        u8 d1 = combat_rng_die(rng);
        u8 d2 = combat_rng_die(rng);
        s.d_tn[0] = d1;
        s.d_tn[1] = d2;
        s.hit = ((u16)d1 + (u16)d2 >= s.tn) ? 1 : 0;
        /* Staged middle-hit location (original source OPEN — document
         * only; default per scenario; never rolled for). */
        s.hitloc = d->mid_hitloc;
        b->phase = BATTLE_TOHIT;
        if (!s.hit) {
            if (battle_tail_armed(widx, tail))
                battle_fire_tail(b, &s, rng);
            b->phase = BATTLE_POSTFIRE;
            return s;
        }
        b->phase = BATTLE_FIRE;
        s.damage = w->dmg;
        combat_apply_damage(d->armor, d->mid_hitloc, w->dmg);
        b->phase = BATTLE_POSTFIRE;
        battle_mark_kill_if_stripped(b, target);
        s.killed = !d->alive;
        return s;
    }
}

void battle_dissipate_heat(BattleState *b)
{
    /* NO-OP: heat pools/model open (C2). Phase shape only. */
    (void)b;
}

void battle_wrap_up(BattleState *b, BattleOutcome outcome)
{
    int i;
    if (outcome == OUTCOME_ELUDE)
        return; /* proven live E4: elude skips wrap-up entirely */
    for (i = 0; i < BATTLE_UNITS; i++) {
        BattleUnit *u = &b->units[i];
        if (u->alive)
            memcpy(u->armor, u->maxarmor, BATTLE_LOCS);
    }
}

int battle_run_round(BattleState *b, const BattleOrder orders[BATTLE_UNITS],
                     u8 rng[3], const CombatWeapon *weapons)
{
    int i, shots = 0;
    b->phase = BATTLE_UNIT_LOOP;
    for (i = 0; i < BATTLE_UNITS; i++) {
        BattleUnit *u = &b->units[i];
        const BattleOrder *o;
        int tgt, dist;
        if (!u->alive || u->fled)
            continue;
        b->current_unit = i;
        o = &orders[i];
        if (o->kind == ORDER_HOLD)
            continue;
        if (o->kind == ORDER_FLEE) {
            u->fled = 1;
            b->fled = 1;
            continue;
        }
        if (o->kind == ORDER_MOVE) {
            tgt = battle_nearest_enemy(b, i);
            if (tgt < 0)
                continue;
            b->phase = BATTLE_MOVEMENT;
            battle_move_toward(b, i, b->units[tgt].x, b->units[tgt].y);
            continue;
        }
        if (o->kind != ORDER_FIRE)
            continue; /* unknown order: hold (HARNESS guard) */
        tgt = (o->target == BATTLE_NO_TARGET) ? battle_nearest_enemy(b, i)
                                              : o->target;
        if (tgt < 0 || tgt >= BATTLE_UNITS)
            continue;
        if (!b->units[tgt].alive ||
            b->units[tgt].side == u->side)
            continue;
        dist = abs(b->units[tgt].x - u->x) + abs(b->units[tgt].y - u->y);
        if (dist > o->range) {
            /* Out of scripted range: step, no shot this tick
             * (simplified; original range/approach open, C2). */
            b->phase = BATTLE_MOVEMENT;
            battle_move_toward(b, i, b->units[tgt].x, b->units[tgt].y);
            continue;
        }
        battle_fire_shot(b, i, tgt, o->weapon_stats_idx, rng, weapons,
                         NULL); /* scripted rounds run tail-disabled (OPEN:
                                 * scratch unmodeled; wire when driven) */
        shots++;
    }
    b->phase = BATTLE_HEAT;
    battle_dissipate_heat(b);
    b->phase = BATTLE_COMPLETE;
    return shots;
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
 * WASP unit 16 (range covers, no step). Seed {24,3,2}: hitloc dice 3,3
 * = 6 -> row 2 (link 0x11) -> 0x1B; to-hit dice 4,2 = 6 (TN 5 -> hit).
 * (Corrected hitloc-first order: the same four dice, regrouped — the old
 * TN-first walk read them as TN(3,3)/hitloc(4,2); both groupings hit the
 * same cells, so this vector is order-invariant.) */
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
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    orders[0].kind = ORDER_FIRE;
    orders[0].weapon_stats_idx = 0x10;
    orders[0].target = 16;
    orders[0].range = 10;
    shots = battle_run_round(&b, orders, rng, combat_weapons);
    if (shots != 1)
        return bbad("nat_r1 shots");
    if (rng[0] != 17 || rng[1] != 48 || rng[2] != 35)
        return bbad("nat_r1 rng end");
    for (i = 0; i < 10; i++) {
        if (b.units[16].armor[i] != 20)
            return bbad("nat_r1 armor stray");
    }
    if (b.units[16].armor[10] != 15)
        return bbad("nat_r1 armor[10] 20->15");
    if (b.units[0].x != 0 || b.units[0].y != 0)
        return bbad("nat_r1 no step in range");
    if (!b.units[16].alive || b.kills != 0)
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
 * NOTE (2026-12-14): the old TN-first walk read the same six dice as
 * TN(3,5)/hitloc(1,1)/cluster(1,5) and landed loc9 (0x1A); the verified
 * order regroups them to loc8 (0x19). Same dice, same count, same rng
 * end -- the regrouping IS the order fix.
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
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_MECH, "WASP", ARM18, ARM18,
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
        if (b.units[16].armor[i] != 18)
            return bbad("srm_r2 armor stray");
    }
    if (b.units[16].armor[8] != 16)
        return bbad("srm_r2 armor[8] 18->16");
    if (!b.units[16].alive)
        return bbad("srm_r2 no kill");
    return 0;
}

/* Live vector (c) E4 elude: post-elude story armor identical to pre-elude
 * (no template restore); victory restores armor from max. */
static int battle_selftest_elude(void)
{
    BattleState b;
    static const u8 ARM[BATTLE_LOCS] =
        { 9, 13, 15, 20, 18, 11, 18, 8, 12, 8, 11 };
    static const u8 MAX[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM, MAX, 0, 0);
    battle_wrap_up(&b, OUTCOME_ELUDE);
    if (memcmp(b.units[0].armor, ARM, BATTLE_LOCS) != 0)
        return bbad("elude skips wrap-up");
    battle_wrap_up(&b, OUTCOME_VICTORY);
    if (memcmp(b.units[0].armor, MAX, BATTLE_LOCS) != 0)
        return bbad("victory restores from max");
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
    }
    battle_setup_story(&b, story, BATTLE_STORY_STRIDE);
    if (!b.units[0].alive || !b.units[1].alive)
        return bbad("setup party lanes");
    if (!b.units[16].alive || !b.units[17].alive)
        return bbad("setup enemy lanes");
    if (b.units[0].side != SIDE_PARTY || b.units[16].side != SIDE_ENEMY)
        return bbad("setup sides");
    if (b.units[2].alive || b.units[18].alive)
        return bbad("setup empty slots dead");
    if (b.units[0].armor[10] != 20 || b.units[17].maxarmor[0] != 20)
        return bbad("setup armor copy");
    /* Movement: MOVE steps one 8-dir tile toward nearest enemy. */
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    b.units[0].x = 0;
    b.units[0].y = 0;
    b.units[16].x = 5;
    b.units[16].y = 3;
    b.units[1].x = 9; /* park non-combatants far: nearest of 0 must be 16 */
    b.units[1].y = 9;
    b.units[17].x = 9;
    b.units[17].y = 8;
    orders[0].kind = ORDER_MOVE;
    if (battle_run_round(&b, orders, rng, combat_weapons) != 0)
        return bbad("move no shots");
    if (b.units[0].x != 1 || b.units[0].y != 1)
        return bbad("move sign step");
    /* Out-of-range FIRE steps instead of shooting. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM, ARM, 0, 0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_MECH, "WASP", ARM, ARM, 5, 0);
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    orders[0].kind = ORDER_FIRE;
    orders[0].weapon_stats_idx = 0x10;
    orders[0].target = 16;
    orders[0].range = 2;
    rng[0] = 24;
    rng[1] = 3;
    rng[2] = 2;
    if (battle_run_round(&b, orders, rng, combat_weapons) != 0)
        return bbad("oor no shots");
    if (b.units[0].x != 1 || b.units[16].armor[10] != 20)
        return bbad("oor step no fire");
    if (rng[0] != 24 || rng[1] != 3 || rng[2] != 2)
        return bbad("oor no draws");
    /* Kill marking: fully stripped unit dies with chain bump. */
    battle_init(&b);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_MECH, "WASP", ARM, ARM, 5,
                    0);
    memset(b.units[16].armor, 0, BATTLE_LOCS);
    b.current_unit = 0;
    battle_mark_kill_if_stripped(&b, 16);
    if (b.units[16].alive || b.kills != 1)
        return bbad("kill strip");
    if (b.last_killer != 0 || b.last_victim != 16)
        return bbad("kill chain");
    return 0;
}

/* (V1, the killer gate) dr1 5-shot direct sequence, verified live
 * 2026-12-14 (supersedes everything older). Seed {8,198,28}, attacker
 * slot 12 (091D path), target slot 0 (armor all 20), weapons in order
 * [0x17,0x07,0x05,0x17,0x10], TN 8 each (action 2, skill 0, terrain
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
    /* TN 8 staging: action 2 -> base 8; skill 0 -> +0; terrain 0xFF ->
     * (s8)-1+1 = +0; heat/story/scratch 0 (slot 12 in scope, adds 0). */
    b.units[12].action = 2;
    b.units[12].skill = 0;
    b.units[12].terrain = 0xFF;
    b.units[12].heat = 0;
    b.units[12].story_byte = 0;
    b.units[12].tn_scratch = 0;
    /* Hitloc row R1 staging: link 0x12, base 0x11 -> row 1 via
     * combat_link_row (R1[10]=0x11 idx0 for shot-4 sum 10;
     * R1[2]=0x15 idx4 for shot-5 sum 2). */
    b.units[0].link = 0x12;
    b.units[0].link_base = 0x11;
    b.units[0].link_fallback = 0x15;
    for (i = 0; i < 5; i++) {
        s = battle_fire_shot(&b, 12, 0, WEAPONS[i], rng, combat_weapons,
                             NULL);
        if (s.hit != WANT_HIT[i] || s.exited != WANT_EXIT[i])
            return bbad("v1 hit/exit flags");
        if (!s.path091d)
            return bbad("v1 091d path");
        if (s.tn != 8)
            return bbad("v1 tn staged 8");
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
    b.units[12].terrain = 0xFF;
    b.units[0].link = 0x12;
    b.units[0].link_base = 0x11;
    b.units[0].link_fallback = 0x15;
    rng[0] = 8;
    rng[1] = 198;
    rng[2] = 28;
    for (i = 0; i < 5; i++) {
        u8 wx = (i == 1) ? 0x10 : WEAPONS[i];
        s = battle_fire_shot(&b, 12, 0, wx, rng, combat_weapons, NULL);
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
    b.units[12].terrain = 0xFF;
    s = battle_fire_shot(&b, 12, 0, 0x07, rng, combat_weapons, NULL);
    if (!s.exited || s.hit || s.damage || s.tail_fired)
        return bbad("v2 silent exit");
    if (!s.path091d)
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
    b.units[12].terrain = 0xFF;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons, NULL);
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
 * TN kick shape: 3 + pop(0)+pop(0) = 9 + skill 0 + terrain 0 = 9.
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
    b.units[12].terrain = 0xFF;
    b.units[0].link = 0x12;
    b.units[0].link_base = 0x11;
    b.units[0].link_fallback = 0x15;
    s = battle_fire_shot(&b, 12, 0, 0x20, rng, combat_weapons, NULL);
    if (!s.path091d || s.exited || s.tail_fired)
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
    b.units[12].terrain = 0xFF;
    b.units[0].link = 0x12;
    b.units[0].link_base = 0x11;
    b.units[0].link_fallback = 0x15;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons, NULL);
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
 * Gated-off (NULL, or a zeroed struct): no extra dice, exact rng end
 * {160,48,36} (hitloc + to-hit 2D6s only). Gated-on (scratch_nz=1,
 * range 0x20 in [0x10,0x3F]): exactly one extra tail 2D6 (dice 1,1) ->
 * exact rng end {232,192,144}. Both: hit==0, armor untouched.
 * Twins: zeroed gate == off (pins the scratch_nz condition); weapon
 * 0x17 (MG-mech, NOT in the set) with the gate all-set -> no tail
 * (pins the weapon set; byte-proven: MG can never tail). HARNESS. */
static int battle_selftest_v4_tail(void)
{
    BattleState b;
    u8 rng[3] = { 4, 3, 2 };
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    static const BattleTailGate GATE_ON = { 1, 0x20 };
    static const BattleTailGate GATE_ZERO = { 0, 0x20 };
    BattleShot s;
    battle_init(&b);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[12].action = 2;
    b.units[12].terrain = 0xFF;
    b.units[0].link = 0x12;
    b.units[0].link_base = 0x11;
    b.units[0].link_fallback = 0x15;
    /* Gated-off (NULL): miss consumes hitloc + to-hit only. */
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons, NULL);
    if (s.hit || s.tail_fired || s.exited)
        return bbad("v4 off miss no tail");
    if (rng[0] != 160 || rng[1] != 48 || rng[2] != 36)
        return bbad("v4 off rng end");
    if (memcmp(b.units[0].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("v4 off armor");
    /* Gated-on: exactly one extra tail 2D6. */
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons, &GATE_ON);
    if (s.hit || !s.tail_fired)
        return bbad("v4 on miss + tail");
    if (s.d_tail[0] != 1 || s.d_tail[1] != 1)
        return bbad("v4 on tail dice");
    if (rng[0] != 232 || rng[1] != 192 || rng[2] != 144)
        return bbad("v4 on rng end");
    if (memcmp(b.units[0].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("v4 on armor");
    /* Zeroed gate behaves as off (pins scratch_nz). */
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x10, rng, combat_weapons,
                         &GATE_ZERO);
    if (s.tail_fired)
        return bbad("v4 zero gate no tail");
    if (rng[0] != 160 || rng[1] != 48 || rng[2] != 36)
        return bbad("v4 zero gate rng end");
    /* Out-of-set weapon (0x17 MG-mech) with gate all-set: no tail. */
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 12, 0, 0x17, rng, combat_weapons, &GATE_ON);
    if (s.tail_fired)
        return bbad("v4 MG never tails");
    if (rng[0] != 160 || rng[1] != 48 || rng[2] != 36)
        return bbad("v4 MG rng end");
    if (memcmp(b.units[0].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("v4 MG armor");
    return 0;
}

/* (V5) Middle path: attacker slot 5 (4-11 -> middle), weapon 0x10,
 * seed {4,3,2}, TN 8 (action 2, skill 0, terrain 0xFF, slot 5 out of
 * story/heat scope). Exactly one confirm 2D6 consumed (dice 5,6 = 11
 * -> rng {129,12,9}; NO hitloc dice — d_hit stays zero, the 0781-07D6
 * 19F3-loop runs zero draws). Hit (11>=8) -> FULL record dmg 5 to the
 * caller-staged mid_hitloc 0x15 (idx4): armor[4] 20->15, rest pristine.
 * Miss twin (tn_scratch=10 -> TN 18): same dice, same rng end (dice
 * precede outcome), armor pristine. Perturbation twins: mid 0x11 ->
 * armor[0] 15 instead (pins staging); weapon 0x07 (flag 0x81) on the
 * middle path -> NO exit (exited==0), confirm-hit applies full dmg 35
 * (pins "the middle path has no 0x80 exit"). HARNESS. */
static int battle_selftest_v5_middle(void)
{
    BattleState b;
    u8 rng[3] = { 4, 3, 2 };
    static const u8 ARM20[BATTLE_LOCS] =
        { 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20 };
    BattleShot s;
    battle_init(&b);
    battle_add_unit(&b, 5, SIDE_ENEMY, KIND_MECH, "LOCUST", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[5].action = 2;
    b.units[5].terrain = 0xFF;
    b.units[0].mid_hitloc = 0x15;
    s = battle_fire_shot(&b, 5, 0, 0x10, rng, combat_weapons, NULL);
    if (s.path091d || s.exited || s.tail_fired)
        return bbad("v5 middle path");
    if (s.tn != 8)
        return bbad("v5 tn staged 8");
    if (s.d_tn[0] != 5 || s.d_tn[1] != 6)
        return bbad("v5 confirm dice");
    if (s.d_hit[0] || s.d_hit[1] || s.d_clu[0] || s.d_clu[1])
        return bbad("v5 no hitloc/cluster dice");
    if (rng[0] != 129 || rng[1] != 12 || rng[2] != 9)
        return bbad("v5 rng end");
    if (!s.hit || s.hitloc != 0x15 || s.damage != 5)
        return bbad("v5 hit staged loc dmg");
    if (b.units[0].armor[4] != 15)
        return bbad("v5 armor[4] 20->15");
    if (b.units[0].armor[0] != 20 || b.units[0].armor[10] != 20)
        return bbad("v5 armor stray");
    /* Miss twin: same dice, same rng end, no damage. */
    battle_init(&b);
    battle_add_unit(&b, 5, SIDE_ENEMY, KIND_MECH, "LOCUST", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[5].action = 2;
    b.units[5].terrain = 0xFF;
    b.units[5].tn_scratch = 10; /* TN 18: 11<18 miss */
    b.units[0].mid_hitloc = 0x15;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 5, 0, 0x10, rng, combat_weapons, NULL);
    if (s.hit || s.damage)
        return bbad("v5 miss twin");
    if (rng[0] != 129 || rng[1] != 12 || rng[2] != 9)
        return bbad("v5 miss rng end");
    if (memcmp(b.units[0].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("v5 miss armor");
    /* Staging twin: mid 0x11 moves the damage to idx0. */
    battle_init(&b);
    battle_add_unit(&b, 5, SIDE_ENEMY, KIND_MECH, "LOCUST", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[5].action = 2;
    b.units[5].terrain = 0xFF;
    b.units[0].mid_hitloc = 0x11;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 5, 0, 0x10, rng, combat_weapons, NULL);
    if (!s.hit || b.units[0].armor[0] != 15 ||
        b.units[0].armor[4] != 20)
        return bbad("v5 staging moves damage");
    /* No-exit twin: bit-7 record on the middle path still confirms. */
    battle_init(&b);
    battle_add_unit(&b, 5, SIDE_ENEMY, KIND_MECH, "LOCUST", ARM20, ARM20,
                    5, 0);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20,
                    0, 0);
    b.units[5].action = 2;
    b.units[5].terrain = 0xFF;
    b.units[0].mid_hitloc = 0x15;
    rng[0] = 4;
    rng[1] = 3;
    rng[2] = 2;
    s = battle_fire_shot(&b, 5, 0, 0x07, rng, combat_weapons, NULL);
    if (s.exited || !s.hit)
        return bbad("v5 middle never exits");
    if (b.units[0].armor[4] != 0) /* Rifle dmg 35 saturates 20 -> 0 */
        return bbad("v5 middle full dmg");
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
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD;
    orders[0].kind = ORDER_FIRE;
    orders[0].weapon_stats_idx = 0x10;
    orders[0].target = 16;
    orders[0].range = 10;
    rng[0] = 24;
    rng[1] = 3;
    rng[2] = 2;
    battle_run_round(&b, orders, rng, swapped);
    if (b.units[16].armor[10] == 15)
        return bbad("perturb weapon dmg byte");
    /* Altered scripted order: HOLD fires nothing, armor stays pristine. */
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "WASP", ARM20, ARM20, 0,
                    0);
    battle_add_unit(&b, 16, SIDE_ENEMY, KIND_MECH, "WASP", ARM20, ARM20,
                    5, 0);
    memset(orders, 0, sizeof orders);
    for (i = 0; i < BATTLE_UNITS; i++)
        orders[i].kind = ORDER_HOLD; /* attacker order altered to HOLD */
    rng[0] = 24;
    rng[1] = 3;
    rng[2] = 2;
    if (battle_run_round(&b, orders, rng, combat_weapons) != 0)
        return bbad("perturb order shots");
    if (memcmp(b.units[16].armor, ARM20, BATTLE_LOCS) != 0)
        return bbad("perturb order holds fire");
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
    if (battle_selftest_v5_middle())
        return 1;
    if (battle_selftest_elude())
        return 1;
    if (battle_selftest_setup_move_kill())
        return 1;
    if (battle_selftest_perturb())
        return 1;
    return 0;
}
