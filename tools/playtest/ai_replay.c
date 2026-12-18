/* Ring 5d-b AI planner/executor live-capture replay comparator helper.
 * Reads the binary file layout produced by ai_diff.py from the tracked
 * fixture fixtures/runtime/ai_round_game5_v2.json and replays it through
 * the C library (battle.c + combat.c). Prints diff lines consumed by
 * ai_diff.py; no JSON parser here.
 *
 * Usage: ai_replay plan <dir>   (03AB plan replay)
 *        ai_replay round <dir>  (1AE8:000C round replay via battle_run_round_exec)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "battle.h"
#include "combat.h"

static char g_dir[1024];
static u8 *readf(const char *prefix, const char *name, size_t *len) {
    char path[1200]; FILE *f; u8 *buf; long n;
    snprintf(path, sizeof path, "%s/%s_%s.bin", g_dir, prefix, name);
    f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    buf = malloc(n ? (size_t)n : 1);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { perror(path); exit(2); }
    fclose(f); if (len) *len = (size_t)n; return buf;
}
static u16 w16(const u8 *b, int i) { return (u16)(b[i*2] | (b[i*2+1] << 8)); }

static void cmp(const char *tag, const u8 *got, const u8 *want, int n) {
    int i, diff = 0, first = -1;
    for (i = 0; i < n; i++) if (got[i] != want[i]) { diff++; if (first < 0) first = i; }
    if (!diff) { printf("%s OK\n", tag); return; }
    printf("%s DIFF %d/%d first=%d got=%02x want=%02x\n", tag, diff, n,
           first, got[first], want[first]);
}

static void load_units(BattleState *b, const char *prefix) {
    size_t n; int i;
    u8 *story = readf(prefix, "story", &n);
    u8 *urec = readf(prefix, "unitrec", &n);
    u8 *x = readf(prefix, "x", &n); u8 *y = readf(prefix, "y", &n);
    u8 *st = readf(prefix, "st", &n);
    battle_setup_story(b, story, 0x7D);
    memcpy(&b->infantry_records[0][0], urec, 16*17);
    for (i = 0; i < 24; i++) {
        BattleUnit *u = &b->units[i]; int on = w16(st, i) != 0;
        u->alive = on; if (!on) continue;
        u->x = w16(x, i); u->y = w16(y, i);
        if (i >= 16) {
            int rec = i - 12, wrec = i - 8;
            u->side = 1; u->kind = KIND_HUMAN;
            u->equipped_weapon = (wrec >= 0 && wrec < 16) ? urec[wrec*0x11 + 0x0B] : 0x10;
            u->inf_move_mp = (i >= 16 && i < 20) ? urec[rec*0x11 + 2] : 6;
            u->inf_armor = (i >= 16 && i < 20) ? urec[rec*0x11 + 0x0D] : 1;
            u->tonnage = 20; u->walk_mp = 0; u->jump_mp = 0;
            memset(u->crit_slots, 0, sizeof u->crit_slots);
            memset(u->ammo_stage, 0xFF, sizeof u->ammo_stage);
        }
    }
    free(story); free(urec); free(x); free(y); free(st);
}

static void load_table_state(BattleState *b, const char *prefix) {
    size_t n, map_n;
    u8 *orders = readf(prefix, "orders", &n);
    u8 *target = readf(prefix, "target", &n);
    u8 *paths = readf(prefix, "paths", &n);
    u8 *facing = readf(prefix, "facing", &n);
    u8 *flags = readf(prefix, "flags", &n);
    u8 *map = readf(prefix, "map", &map_n);
    u8 *cursor = readf(prefix, "cursor", &n);
    memcpy(b->order_queue, orders, 24*48);
    memcpy(b->target_table, target, 24*12);
    memcpy(b->path_steps, paths, 24*24);
    memcpy(b->facing, facing, 24); /* 3920..3937 facing[24] */
    memcpy(b->weapon_map, facing + 0x4C, 24); /* 396C 24-byte side-channel */
    memcpy(b->order_clear_flag, flags, 12);
    b->map.len = 0x800; b->map.gate = 0x55;
    if (map_n >= BATTLE_MAP_RAW_MAX) {
        memcpy(b->map.raw, map, BATTLE_MAP_RAW_MAX);
        b->map.raw_len = BATTLE_MAP_RAW_MAX;
    }
    memcpy(b->map.props, map + 0x7AD, 0x800);
    b->cursor_x = w16(cursor, 0); b->cursor_y = w16(cursor, 1);
    free(orders); free(target); free(paths); free(facing); free(flags);
    free(map); free(cursor);
}

static int do_plan(void) {
    BattleState b; int i;
    static const int slots[6] = { 0, 1, 16, 18, 19, 23 };
    size_t n; u8 *bases = readf("plan", "bases", &n);
    u8 *orders, *target, *paths, *facing, *flags, *map;
    load_units(&b, "base");
    load_table_state(&b, "base");
    b.room_active = 0; b.d331 = 0; b.d333 = 0; b.flag_3992 = 0; b.flag_374c = 0;
    battle_map_update_base(&b);
    for (i = 0; i < 6; i++) {
        battle_ai_plan_unit(&b, slots[i]);
        printf("plan base slot%d got=%02x want=%02x %s\n", slots[i],
               b.map.base, bases[i], b.map.base == bases[i] ? "OK" : "DIFF");
    }
    orders = readf("ev034_1AE8", "orders", &n);
    target = readf("ev034_1AE8", "target", &n);
    paths = readf("ev034_1AE8", "paths", &n);
    facing = readf("ev034_1AE8", "facing", &n);
    flags = readf("ev034_1AE8", "flags", &n);
    map = readf("ev034_1AE8", "map", &n);
    cmp("plan orders", &b.order_queue[0][0][0], orders, 24*48);
    cmp("plan target", &b.target_table[0][0], target, 24*12);
    cmp("plan paths", &b.path_steps[0][0], paths, 24*24);
    cmp("plan facing", b.facing, facing, 24);
    cmp("plan weapon_map", b.weapon_map, facing + 0x4C, 24);
    cmp("plan flags", b.order_clear_flag, flags, 12);
    {
        int want_base = map[0x9ED] | (map[0x9EE] << 8);
        printf("plan map_base got=%02x want=%02x %s\n", b.map.base, want_base,
               b.map.base == want_base ? "OK" : "DIFF");
    }
    free(bases); free(orders); free(target); free(paths); free(facing); free(flags); free(map);
    return 0;
}

static int do_round(void) {
    BattleState b; int i, bad = 0;
    size_t n; u8 *rngf, *rng;
    u8 *x, *y, *st, *orders, *target, *paths, *flags, *urec, *story, *facing;
    load_units(&b, "ev034_1AE8");
    load_table_state(&b, "ev034_1AE8");
    b.room_active = 0; b.d331 = 0; b.d333 = 0; b.flag_3992 = 0; b.flag_374c = 0;
    rngf = readf("ev034_1AE8", "rng", &n);
    u8 rngv[3]; memcpy(rngv, rngf, 3); free(rngf);
    battle_map_update_base(&b);
    printf("round shots_pre rng=%02x%02x%02x\n", rngv[0], rngv[1], rngv[2]);
    { int shots = battle_run_round_exec(&b, rngv, combat_weapons);
      printf("round shots=%d kills=%d rng=%02x%02x%02x\n", shots, b.kills,
             rngv[0], rngv[1], rngv[2]); }
    x = readf("ev040_EXECRET", "x", &n);
    y = readf("ev040_EXECRET", "y", &n);
    st = readf("ev040_EXECRET", "st", &n);
    orders = readf("ev040_EXECRET", "orders", &n);
    target = readf("ev040_EXECRET", "target", &n);
    paths = readf("ev040_EXECRET", "paths", &n);
    flags = readf("ev040_EXECRET", "flags", &n);
    rng = readf("ev040_EXECRET", "rng", &n);
    urec = readf("ev040_EXECRET", "unitrec", &n);
    story = readf("ev040_EXECRET", "story", &n);
    facing = readf("ev040_EXECRET", "facing", &n);
    {
        u8 tmp[576]; u8 *want;
        for (i = 0; i < 24; i++) { tmp[i*2] = (u8)(b.units[i].x & 0xff); tmp[i*2+1] = (u8)((b.units[i].x >> 8) & 0xff); }
        cmp("round x", tmp, x, 48);
        for (i = 0; i < 24; i++) { tmp[i*2] = (u8)(b.units[i].y & 0xff); tmp[i*2+1] = (u8)((b.units[i].y >> 8) & 0xff); }
        cmp("round y", tmp, y, 48);
        for (i = 0; i < 24; i++) { tmp[i*2] = (u8)(b.units[i].alive ? 1 : 0); tmp[i*2+1] = 0; }
        cmp("round st", tmp, st, 48);
        cmp("round orders", &b.order_queue[0][0][0], orders, 24*48);
        cmp("round target", &b.target_table[0][0], target, 24*12);
        cmp("round paths", &b.path_steps[0][0], paths, 24*24);
        cmp("round flags", b.order_clear_flag, flags, 12);
        cmp("round rng", rngv, rng, 3);
        cmp("round unitrec", &b.infantry_records[0][0], urec, 16*17);
        /* story armor/struct for the two live party mechs (slots 0,1) */
        for (i = 0; i < 2; i++) {
            memcpy(tmp + i*19, b.units[i].armor, 11);
            memcpy(tmp + i*19 + 11, b.units[i].structure, 8);
        }
        { u8 expv[38]; for (i = 0; i < 2; i++) {
            memcpy(expv + i*19, story + i*125 + 0x11, 11);
            memcpy(expv + i*19 + 11, story + i*125 + 0x1C, 8);
          }
          cmp("round story_party", tmp, expv, 38);
        }
        cmp("round facing", b.facing, facing, 24);
        cmp("round weapon_map", b.weapon_map, facing + 0x4C, 24);
        (void)want;
    }
    bad += 0;
    free(x); free(y); free(st); free(orders); free(target); free(paths);
    free(flags); free(rng); free(urec); free(story); free(facing);
    return bad;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: %s plan|round DIR\n", argv[0]);
        return 2;
    }
    snprintf(g_dir, sizeof g_dir, "%s", argv[2]);
    if (!strcmp(argv[1], "plan")) return do_plan();
    if (!strcmp(argv[1], "round")) return do_round();
    fprintf(stderr, "unknown mode %s\n", argv[1]);
    return 2;
}
