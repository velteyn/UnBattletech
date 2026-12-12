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

/* OPEN draw-order ledger (t3 A9): this runner draws TN 2d6 -> hitloc
 * 2 dice -> cluster 2d6 (flags>=2 only). The live 000C census (07DE /
 * 0976 / 09D9 / 0A1F / 0A47 + 12C7 tail 19DD at 1E52) is unpinned, so a
 * different interleaving (e.g. extra aim/confirm draws, per-shot vs
 * per-battle E5 draws) would shift every downstream die. Scripted dice
 * order here = the order implemented; live-round replay must re-derive
 * seeds against THIS order, not assume it matches the original. */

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

BattleShot battle_fire_shot(BattleState *b, int attacker, int target,
                            u8 widx, u8 rng[3],
                            const CombatWeapon *weapons)
{
    BattleShot s;
    BattleUnit *a = &b->units[attacker];
    BattleUnit *d = &b->units[target];
    const CombatWeapon *w = &weapons[widx];
    u8 d1, d2, row;
    u16 total;
    memset(&s, 0, sizeof s);
    b->phase = BATTLE_TARGETING;
    s.tn = combat_target_number(a->action, 0, a->skill, a->terrain, a->heat,
                               a->story_byte);
    b->phase = BATTLE_TOHIT;
    d1 = combat_rng_die(rng);
    d2 = combat_rng_die(rng);
    s.d_tn[0] = d1;
    s.d_tn[1] = d2;
    /* Hit iff sum >= TN: replay_corpus check_shot flags
     * (sum < tn) != (not hit), i.e. sum<tn ⟺ miss. */
    s.hit = ((u16)d1 + (u16)d2 >= s.tn) ? 1 : 0;
    if (!s.hit)
        return s;
    b->phase = BATTLE_FIRE;
    row = combat_link_row(combat_link_rows, d->link, d->link_base,
                          d->link_fallback);
    d1 = combat_rng_die(rng);
    d2 = combat_rng_die(rng);
    s.d_hit[0] = d1;
    s.d_hit[1] = d2;
    s.hitloc = combat_hitloc(combat_hitloc_table, row, d1, d2);
    if (w->flags >= 2) {
        d1 = combat_rng_die(rng);
        d2 = combat_rng_die(rng);
        s.d_clu[0] = d1;
        s.d_clu[1] = d2;
        total = combat_cluster_total(combat_cluster_table, w->dmg, w->flags,
                                     d1, d2);
    } else {
        total = w->dmg; /* JBE single-hit path: no draw */
    }
    s.damage = total;
    b->phase = BATTLE_POSTFIRE;
    /* combat_apply_damage takes u8 (original CL sub); cluster totals above
     * 255 saturate (documented scaffold cap; overflow path open). */
    combat_apply_damage(d->armor, s.hitloc,
                        total > 0xFF ? 0xFF : (u8)total);
    b->current_unit = attacker;
    battle_mark_kill_if_stripped(b, target);
    s.killed = !d->alive;
    return s;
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
        battle_fire_shot(b, i, tgt, o->weapon_stats_idx, rng, weapons);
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
 * WASP unit 16 (range covers, no step). Seed {24,3,2}: TN dice 3,3 = 6
 * (TN 5 -> hit), hitloc dice 4,2 = 6 -> row 2 (link 0x11) -> 0x1B. */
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
 * 1 hit) -> Rear Center Torso loc9 (story 0x1A): armor[9] 18 -> 16.
 * Seed {0,1,2}: TN dice 3,5 = 8 (hit), hitloc dice 1,1 = 2 -> row 2 ->
 * 0x1A, cluster dice 1,5 = 6 -> table[7*6+2] = 1 hit x dmg 2 = 2.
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
        if (i == 9)
            continue;
        if (b.units[16].armor[i] != 18)
            return bbad("srm_r2 armor stray");
    }
    if (b.units[16].armor[9] != 16)
        return bbad("srm_r2 armor[9] 18->16");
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
    if (battle_selftest_elude())
        return 1;
    if (battle_selftest_setup_move_kill())
        return 1;
    if (battle_selftest_perturb())
        return 1;
    return 0;
}
