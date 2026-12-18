/* Live-shot corpus C resolver replay helper (tools/playtest/live_shots_diff.py).
 *
 * Flat key=value argv only (no JSON parser).  Two modes:
 *   replay seed=r0,r1,r2 widx=N tn=N [tn_mode=recorded|synthetic]
 *     Constructs a minimal BattleState (attacker 0 party mech, target 12
 *     enemy mech Path B, 255 armor/structure so the damage loop cannot
 *     trigger unrecorded crit draws), seeds combat RNG to rng_before, and
 *     calls battle_fire_shot_replay() (live Path B hitloc row mode, explicit
 *     final TN override).  Canonical combat_weapons[widx] is used -- never a
 *     fitted weapon record.  Prints the BattleShot fields, post-RNG state,
 *     and draw-ledger totals/site breakdown.
 *   explicit row=N hlroll=N tn=N toroll=N
 *     Row/roll-only check for dr2b records with no RNG snapshot: calls
 *     combat_hitloc() with any valid die split summing to hlroll, and checks
 *     the 2D6>=TN hit rule.  Does not call the RNG shot resolver.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "battle.h"
#include "combat.h"

static int parse_ints(const char *s, int out[3])
{
    int n = 0;
    while (*s && n < 3) {
        out[n] = (int)strtol(s, (char **)&s, 10);
        n++;
        if (*s == ',')
            s++;
        else if (*s)
            break;
    }
    return n;
}

static int get_arg(int argc, char **argv, const char *key, char *out,
                   size_t cap)
{
    size_t klen = strlen(key);
    int i;
    for (i = 1; i < argc; i++) {
        if (!strncmp(argv[i], key, klen) && argv[i][klen] == '=') {
            snprintf(out, cap, "%s", argv[i] + klen + 1);
            return 1;
        }
    }
    return 0;
}

static int explicit_mode(int argc, char **argv)
{
    char v[64];
    int row = 0, hlroll = 0, tn = 0, toroll = 0;
    int d1, d2, c_hl, c_hit;
    if (!get_arg(argc, argv, "row", v, sizeof v)) {
        fprintf(stderr, "explicit needs row hlroll tn toroll\n");
        return 2;
    }
    row = atoi(v);
    if (!get_arg(argc, argv, "hlroll", v, sizeof v)) {
        fprintf(stderr, "explicit needs row hlroll tn toroll\n");
        return 2;
    }
    hlroll = atoi(v);
    if (!get_arg(argc, argv, "tn", v, sizeof v)) {
        fprintf(stderr, "explicit needs row hlroll tn toroll\n");
        return 2;
    }
    tn = atoi(v);
    if (!get_arg(argc, argv, "toroll", v, sizeof v)) {
        fprintf(stderr, "explicit needs row hlroll tn toroll\n");
        return 2;
    }
    toroll = atoi(v);
    d1 = hlroll - 1;
    if (d1 > 6) d1 = 6;
    if (d1 < 1) d1 = 1;
    d2 = hlroll - d1;
    if (d2 < 1 || d2 > 6) {
        /* hlroll values 2..12 only; keep a valid split for any sum */
        d1 = 1; d2 = (hlroll > 12) ? 12 : hlroll - 1;
        if (d2 > 6) d2 = 6;
    }
    c_hl = (int)combat_hitloc(combat_hitloc_table, (u8)row, (u8)d1,
                              (u8)d2);
    c_hit = (toroll >= tn) ? 1 : 0;
    printf("c_table_hitloc=%d\n", c_hl);
    printf("c_hit_rule=%d\n", c_hit);
    printf("c_d1=%d\nc_d2=%d\n", d1, d2);
    return 0;
}

int main(int argc, char **argv)
{
    char v[128], seedbuf[128], hitbuf[64], tnbuf[64];
    int seed[3] = {0, 0, 0}, widx = -1, tn_val = -1;
    int tn_mode_synthetic = -1; /* -1 = unset (use recorded if tn present) */
    int hitsel = 1; /* recorded hit flag passed by Python */
    BattleState b;
    BattleDrawLedger ledger;
    BattleShot s;
    u8 rng[3];
    u8 armor[BATTLE_LOCS];
    const CombatWeapon *w;
    int i;
    if (argc < 2) {
        fprintf(stderr, "usage: %s replay|explicit key=val ...\n", argv[0]);
        return 2;
    }
    if (!strcmp(argv[1], "explicit"))
        return explicit_mode(argc - 1, argv + 1);
    if (strcmp(argv[1], "replay")) {
        fprintf(stderr, "unknown mode %s\n", argv[1]);
        return 2;
    }
    argc--;
    argv++;
    if (!get_arg(argc, argv, "seed", seedbuf, sizeof seedbuf) ||
        !get_arg(argc, argv, "widx", v, sizeof v)) {
        fprintf(stderr, "replay needs seed= and widx=\n");
        return 2;
    }
    if (parse_ints(seedbuf, seed) != 3) {
        fprintf(stderr, "seed needs 3 comma-separated bytes\n");
        return 2;
    }
    widx = atoi(v);
    if (widx < 0 || widx >= 33) {
        fprintf(stderr, "widx out of range\n");
        return 2;
    }
    if (get_arg(argc, argv, "tn", tnbuf, sizeof tnbuf))
        tn_val = atoi(tnbuf);
    if (get_arg(argc, argv, "hit", hitbuf, sizeof hitbuf))
        hitsel = atoi(hitbuf);
    if (get_arg(argc, argv, "tn_mode", v, sizeof v))
        tn_mode_synthetic = !strcmp(v, "synthetic");
    if (tn_val < 0) {
        /* No observed TN: exercise the observed branch with a forced TN.
         * This never verifies the to-hit rule (the rule inputs are absent). */
        tn_val = hitsel ? 0 : 13;
        tn_mode_synthetic = 1;
    } else if (tn_mode_synthetic < 0) {
        tn_mode_synthetic = 0;
    }

    memset(armor, 255, sizeof armor);
    battle_init(&b);
    battle_add_unit(&b, 0, SIDE_PARTY, KIND_MECH, "ATT", armor, armor, 0, 0);
    battle_add_unit(&b, 12, SIDE_ENEMY, KIND_MECH, "DEF", armor, armor,
                    5, 0);
    b.units[12].link = 0x11;
    b.units[12].link_base = 0x11;
    b.units[12].link_fallback = 0x15;
    b.weapon_map[12] = 0xFF; /* live row uses 45B6 fallback link */
    b.link45b6[12] = 0x11;
    rng[0] = (u8)seed[0];
    rng[1] = (u8)seed[1];
    rng[2] = (u8)seed[2];

    battle_draw_ledger_set(&ledger);
    s = battle_fire_shot_replay(&b, 0, 12, (u8)widx, rng, combat_weapons,
                                (u16)tn_val);
    battle_draw_ledger_set(NULL);

    w = &combat_weapons[widx];
    printf("tn_mode=%s\n", tn_mode_synthetic ? "synthetic" : "recorded");
    printf("c_tn=%u\n", (unsigned)s.tn);
    printf("c_hit=%d\n", s.hit);
    printf("c_path_b=%d\n", s.path_b);
    printf("c_exited=%d\n", s.exited);
    printf("c_tail=%d\n", s.tail_fired);
    printf("c_hitloc=%u\n", (unsigned)s.hitloc);
    printf("c_damage=%u\n", (unsigned)s.damage);
    printf("c_kick_raw=%u\n", (unsigned)s.kick_raw);
    printf("c_d_tn_sum=%u\n", (unsigned)(s.d_tn[0] + s.d_tn[1]));
    printf("c_d_tn=%u,%u\n", (unsigned)s.d_tn[0], (unsigned)s.d_tn[1]);
    printf("c_d_hit_sum=%u\n", (unsigned)(s.d_hit[0] + s.d_hit[1]));
    printf("c_d_hit=%u,%u\n", (unsigned)s.d_hit[0], (unsigned)s.d_hit[1]);
    printf("c_d_clu=%u,%u\n", (unsigned)s.d_clu[0], (unsigned)s.d_clu[1]);
    printf("c_d_tail=%u,%u\n", (unsigned)s.d_tail[0], (unsigned)s.d_tail[1]);
    printf("c_crit_calls=%d\n", s.crit_calls);
    printf("c_seed_after=%u,%u,%u\n", (unsigned)rng[0], (unsigned)rng[1],
           (unsigned)rng[2]);
    printf("c_draws=%u\n", (unsigned)ledger.total_draws);
    printf("c_calls=%u\n", (unsigned)ledger.total_calls);
    printf("c_w_dmg=%u\nc_w_flags=%02x\n", (unsigned)w->dmg,
           (unsigned)w->flags);
    for (i = 0; i < BATTLE_DRAW_SITE_COUNT; i++) {
        if (ledger.site_draws[i])
            printf("c_site_%s=%u\n", battle_draw_site_name(i),
                   (unsigned)ledger.site_draws[i]);
    }
    return 0;
}
