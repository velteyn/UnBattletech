/* Full-loop live-capture replay comparator helper (GAME5, 4 rounds + wrap).
 * Reads the binary staging layout produced by full_loop_diff.py from the
 * tracked fixture fixtures/runtime/full_loop_game5_v1.json and replays the
 * captured base through the C library (battle.c + combat.c):
 *   plan over live base slots -> 4 live rounds (1AE8/EXECRET checkpoints) with
 *   between-round planning -> wrap-up 0728/WRAPRET (battle_wrap_up VICTORY).
 * No JSON parser here. Prints flat CHECK / ROUND / UNMODELED lines consumed
 * by full_loop_diff.py.
 *
 * Compared (gated): x, y, st, orders, target, paths, facing (3920 24 B),
 * weapon_map (396C 24 B; known-open side-channel allowance applied in
 * Python), flags, cursor_xy, unitrec, link45b6 (45B6 fallback 24 B), credits,
 * rng (between-round known-open allowance in Python), kills (derived from
 * live base/post alive slots), active story-slot modeled fields
 * (armor/structure/actuators[0..2]/ammo_stage[0..11]/crit_slots[0..34]/
 * crit_aux[0..3]/story_byte0/story_79/story_7a/story_7b), and plan map_base.
 *
 * Captured fields NOT gated (C API limitation): 32AE heat_vis and 3750
 * heat_range (battle.c declares/reads them but has no writer; original
 * 0800:0E4B map refresh is unported) are emitted as UNMODELED informational
 * lines after divergence; 45CE/4554 have no BattleState field and are kept
 * only in the fixture. Map props/window beyond plan map_base likewise come
 * from the unported map refresh/presentation path.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "battle.h"
#include "combat.h"

static char g_dir[1024];
static int g_base_alive;
static u8 g_active_story[8];

static u8 *readf(const char *prefix, const char *name, size_t *len) {
    char path[1400]; FILE *f; u8 *buf; long n;
    snprintf(path, sizeof path, "%s/%s_%s.bin", g_dir, prefix, name);
    f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    buf = malloc(n ? (size_t)n : 1);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { perror(path); exit(2); }
    fclose(f);
    if (len) *len = (size_t)n;
    return buf;
}

static u16 w16(const u8 *b, int i) {
    return (u16)(b[i * 2] | (b[i * 2 + 1] << 8));
}

static void print_diff_details(const u8 *got, const u8 *want, int n) {
    int i, shown = 0;
    printf(" all=");
    for (i = 0; i < n; i++) {
        if (got[i] != want[i]) {
            if (shown) putchar(',');
            printf("%d:%02x>%02x", i, got[i], want[i]);
            if (++shown >= 8) { printf(",.."); break; }
        }
    }
}

static void cmp_bytes(const char *tag, const char *field,
                      const u8 *got, const u8 *want, int n) {
    int i, diff = 0, first = -1;
    for (i = 0; i < n; i++) {
        if (got[i] != want[i]) {
            diff++;
            if (first < 0) first = i;
        }
    }
    if (!diff) {
        printf("CHECK %s %s OK\n", tag, field);
        return;
    }
    printf("CHECK %s %s DIFF %d/%d first=%d got=%02x want=%02x",
           tag, field, diff, n, first, got[first], want[first]);
    if (diff <= 8) print_diff_details(got, want, n);
    putchar('\n');
}

static void cmp_u16_scalar(const char *tag, const char *field,
                           unsigned got, unsigned want) {
    if (got == want) {
        printf("CHECK %s %s OK\n", tag, field);
        return;
    }
    printf("CHECK %s %s DIFF 1/1 first=0 got=%u want=%u\n",
           tag, field, got, want);
}

static void stage_state(BattleState *b, const char *p, u8 rngv[3]) {
    size_t n; int i;
    const char *names[] = {
        "story", "unitrec", "x", "y", "st", "orders", "target", "paths",
        "facing", "flags", "cursor", "map", "rng", "45b6", "32ae", "3750",
        "credits"
    };
    u8 *buf[17];
    for (i = 0; i < 17; i++) buf[i] = readf(p, names[i], &n);
    battle_setup_story(b, buf[0], 0x7D);
    for (i = 0; i < 8; i++) {
        const u8 *sl = buf[0] + (size_t)i * 0x7D;
        int u = (i < 4) ? i : 12 + (i - 4);
        b->units[u].story_7b = sl[0x7B];
    }
    memcpy(&b->infantry_records[0][0], buf[1], 16 * 17);
    for (i = 0; i < 24; i++) {
        BattleUnit *u = &b->units[i];
        int alive = w16(buf[4], i) != 0;
        u->alive = alive;
        u->x = w16(buf[2], i);
        u->y = w16(buf[3], i);
        if (i >= 16 && alive) {
            int rec = i - 12, wrec = i - 8;
            u->side = 1; u->kind = KIND_HUMAN; u->occupied = 0;
            u->equipped_weapon =
                (wrec >= 0 && wrec < 16) ? buf[1][wrec * 0x11 + 0x0B] : 0x10;
            u->inf_move_mp =
                (i >= 16 && i < 20) ? buf[1][rec * 0x11 + 2] : 6;
            u->inf_armor =
                (i >= 16 && i < 20) ? buf[1][rec * 0x11 + 0x0D] : 1;
            u->tonnage = 20; u->walk_mp = 0; u->jump_mp = 0;
            memset(u->crit_slots, 0, sizeof u->crit_slots);
            memset(u->ammo_stage, 0xFF, sizeof u->ammo_stage);
        }
    }
    memcpy(b->order_queue, buf[5], 24 * 48);
    memcpy(b->target_table, buf[6], 24 * 12);
    memcpy(b->path_steps, buf[7], 24 * 24);
    memcpy(b->facing, buf[8], 24);
    memcpy(b->weapon_map, buf[8] + 0x4C, 24);
    memcpy(b->order_clear_flag, buf[9], 12);
    b->cursor_x = w16(buf[10], 0);
    b->cursor_y = w16(buf[10], 1);
    b->map.len = 0x800; b->map.gate = 0x55;
    b->map.raw_len = BATTLE_MAP_RAW_MAX;
    memcpy(b->map.raw, buf[11], BATTLE_MAP_RAW_MAX);
    memcpy(b->map.props, buf[11] + 0x7AD, 0x800);
    b->map.base = w16(buf[11], 0x9ED);
    memcpy(rngv, buf[12], 3);
    memcpy(b->link45b6, buf[13], 24);
    for (i = 0; i < 24; i++) {
        b->units[i].heat_vis = buf[14][i];
        b->units[i].heat_range = buf[15][i];
    }
    b->credits = (u32)buf[16][0] | ((u32)buf[16][1] << 8) |
                 ((u32)buf[16][2] << 16) | ((u32)buf[16][3] << 24);
    for (i = 0; i < 17; i++) free(buf[i]);
    b->room_active = 0; b->d331 = 0; b->d333 = 0;
    b->flag_3992 = 0; b->flag_374c = 0;
    for (i = 0; i < 24; i++)
        b->units[i].move_mode = b->order_queue[i][0][0];
}

static void load_base(BattleState *b, u8 rngv[3]) {
    size_t n; int i;
    battle_init(b);
    stage_state(b, "base", rngv);
    g_base_alive = 0;
    for (i = 0; i < 24; i++)
        if (b->units[i].alive) g_base_alive++;
    {
        u8 *story = readf("base", "story", &n);
        for (i = 0; i < 8; i++)
            g_active_story[i] =
                (story[i * 0x7D] != 0x00 && story[i * 0x7D] != 0xFF);
        free(story);
    }
}

static void check_story_modeled(const char *tag, BattleState *b,
                                const u8 *exp_story) {
    int i, bad = 0;
    for (i = 0; i < 8; i++) {
        int u;
        const u8 *sl;
        char field[64];
        if (!g_active_story[i]) continue;
        u = (i < 4) ? i : 12 + (i - 4);
        sl = exp_story + (size_t)i * 0x7D;
#define SCMP(name, gotp, wantp, len) do { \
        int _d = 0, _k; \
        for (_k = 0; _k < (len); _k++) \
            if ((gotp)[_k] != (wantp)[_k]) _d++; \
        if (_d) { \
            bad++; \
            snprintf(field, sizeof field, "story.slot%d.%s", i, name); \
            cmp_bytes(tag, field, (const u8 *)(gotp), (const u8 *)(wantp), (len)); \
        } \
    } while (0)
        SCMP("armor", b->units[u].armor, sl + 0x11, 11);
        SCMP("structure", b->units[u].structure, sl + 0x1C, 8);
        SCMP("actuators0_2", b->units[u].actuators, sl + 0x24, 3);
        SCMP("ammo_stage", b->units[u].ammo_stage, sl + 0x27, 12);
        SCMP("crit_slots", b->units[u].crit_slots, sl + 0x33, 35);
        SCMP("crit_aux", b->units[u].crit_aux, sl + 0x75, 4);
        {
            u8 q[3] = { b->units[u].story_byte0, b->units[u].story_79,
                        b->units[u].story_7a };
            u8 w[3] = { sl[0], sl[0x79], sl[0x7A] };
            SCMP("story_byte0_79_7a", q, w, 3);
        }
        {
            u8 q = b->units[u].story_7b;
            u8 w = sl[0x7B];
            SCMP("story_7b", &q, &w, 1);
        }
#undef SCMP
    }
    if (!bad)
        printf("CHECK %s story OK\n", tag);
}

static void check_state(const char *tag, BattleState *b, u8 *rngv,
                        int check_map_base) {
    size_t n; int i;
    u8 tmp[12288];
    u8 *buf[17];
    const char *names[] = {
        "story", "unitrec", "x", "y", "st", "orders", "target", "paths",
        "facing", "weapon_map", "flags", "cursor", "rng", "45b6",
        "32ae", "3750", "credits"
    };
    for (i = 0; i < 17; i++) buf[i] = readf(tag, names[i], &n);
    for (i = 0; i < 24; i++) {
        tmp[i * 2] = (u8)b->units[i].x;
        tmp[i * 2 + 1] = (u8)(b->units[i].x >> 8);
    }
    cmp_bytes(tag, "x", tmp, buf[2], 48);
    for (i = 0; i < 24; i++) {
        tmp[i * 2] = (u8)b->units[i].y;
        tmp[i * 2 + 1] = (u8)(b->units[i].y >> 8);
    }
    cmp_bytes(tag, "y", tmp, buf[3], 48);
    for (i = 0; i < 24; i++) {
        tmp[i * 2] = (u8)(b->units[i].alive ? 1 : 0);
        tmp[i * 2 + 1] = 0;
    }
    cmp_bytes(tag, "st", tmp, buf[4], 48);
    cmp_bytes(tag, "orders", &b->order_queue[0][0][0], buf[5], 24 * 48);
    cmp_bytes(tag, "target", &b->target_table[0][0], buf[6], 24 * 12);
    cmp_bytes(tag, "paths", &b->path_steps[0][0], buf[7], 24 * 24);
    cmp_bytes(tag, "facing", b->facing, buf[8], 24);
    cmp_bytes(tag, "weapon_map", b->weapon_map, buf[9], 24);
    cmp_bytes(tag, "flags", b->order_clear_flag, buf[10], 12);
    {
        u8 cx[4] = { (u8)b->cursor_x, (u8)(b->cursor_x >> 8),
                     (u8)b->cursor_y, (u8)(b->cursor_y >> 8) };
        cmp_bytes(tag, "cursor", cx, buf[11], 4);
    }
    cmp_bytes(tag, "unitrec", &b->infantry_records[0][0], buf[1], 16 * 17);
    cmp_bytes(tag, "link45b6", b->link45b6, buf[13], 24);
    cmp_bytes(tag, "rng", rngv, buf[12], 3);
    {
        u8 cr[4] = { (u8)b->credits, (u8)(b->credits >> 8),
                     (u8)(b->credits >> 16), (u8)(b->credits >> 24) };
        cmp_bytes(tag, "credits", cr, buf[16], 4);
    }
    {
        u8 *mbexp = readf(tag, "map_base", &n);
        u8 mb[2] = { (u8)b->map.base, (u8)(b->map.base >> 8) };
        if (check_map_base) {
            cmp_bytes(tag, "map_base", mb, mbexp, 2);
        } else if (mb[0] != mbexp[0] || mb[1] != mbexp[1]) {
            printf("UNMODELED %s map_base got=%02x%02x want=%02x%02x "
                   "(transient LoS/map-refresh global; C API limitation, "
                   "not gated beyond plan)\n", tag, mb[0], mb[1],
                   mbexp[0], mbexp[1]);
        }
        free(mbexp);
    }
    if (check_map_base) {
        /* 32AE/3750 are directly comparable at the plan checkpoint (both
         * live and C are zero/loaded); later map-refresh updates have no
         * battle.c writer and are reported as UNMODELED above. */
        u8 hv[24], hr[24];
        for (i = 0; i < 24; i++) {
            hv[i] = b->units[i].heat_vis;
            hr[i] = b->units[i].heat_range;
        }
        cmp_bytes(tag, "32ae_heat_vis", hv, buf[14], 24);
        cmp_bytes(tag, "3750_heat_range", hr, buf[15], 24);
    }
    check_story_modeled(tag, b, buf[0]);
    {
        int alive = 0;
        for (i = 0; i < 24; i++)
            if (w16(buf[4], i) != 0) alive++;
        cmp_u16_scalar(tag, "kills", (unsigned)b->kills,
                       (unsigned)(g_base_alive - alive));
    }
    /* Informational only: fields captured in fixture but not produced by
     * battle.c (no writer for heat_vis/heat_range; original 0800:0E4B map
     * refresh unported). Never emits CHECK lines. */
    {
        int d32 = 0, d37 = 0;
        for (i = 0; i < 24; i++) {
            if (b->units[i].heat_vis != buf[14][i]) d32++;
            if (b->units[i].heat_range != buf[15][i]) d37++;
        }
        if (d32 || d37) {
            printf("UNMODELED %s 32ae/3750 diff heat_vis=%d/24 heat_range=%d/24"
                   " (no battle.c writer; C API limitation, not gated)\n",
                   tag, d32, d37);
        }
    }
    for (i = 0; i < 17; i++) free(buf[i]);
}

int main(int argc, char **argv) {
    BattleState b;
    u8 rngv[3];
    char tag[64];
    int r, i;
    if (argc < 3) {
        fprintf(stderr, "usage: %s run DIR\n", argv[0]);
        return 2;
    }
    if (strcmp(argv[1], "run")) {
        fprintf(stderr, "unknown mode %s\n", argv[1]);
        return 2;
    }
    snprintf(g_dir, sizeof g_dir, "%s", argv[2]);
    load_base(&b, rngv);
    printf("BASE rng=%02x%02x%02x credits=%u\n",
           rngv[0], rngv[1], rngv[2], (unsigned)b.credits);
    for (i = 0; i < 12; i++)
        if (b.units[i].alive) battle_ai_plan_unit(&b, i);
    b.flag_374c = 0; /* 183B:082F before enemy planner */
    for (i = 12; i < 24; i++)
        if (b.units[i].alive) battle_ai_plan_unit(&b, i);
    check_state("plan", &b, rngv, 1);
    for (r = 0; r < 4; r++) {
        snprintf(tag, sizeof tag, "r%d_pre", r + 1);
        check_state(tag, &b, rngv, 0);
        printf("ROUND %d pre_rng=%02x%02x%02x\n",
               r + 1, rngv[0], rngv[1], rngv[2]);
        {
            int shots = battle_run_round_exec(&b, rngv, combat_weapons);
            printf("ROUND %d shots=%d kills=%d post_rng=%02x%02x%02x\n",
                   r + 1, shots, b.kills, rngv[0], rngv[1], rngv[2]);
        }
        /* EXECRET checkpoint is before the outer 183B:0EC2 rout draw. */
        snprintf(tag, sizeof tag, "r%d_post", r + 1);
        check_state(tag, &b, rngv, 0);
        {
            int ended = battle_post_round_rout(&b, rngv);
            printf("ROUT %d ended=%d flag_374c=%02x rng=%02x%02x%02x\n",
                   r + 1, ended, b.flag_374c, rngv[0], rngv[1], rngv[2]);
        }
        if (r < 3) {
            for (i = 0; i < 12; i++)
                if (b.units[i].alive) battle_ai_plan_unit(&b, i);
            b.flag_374c = 0; /* 183B:082F before enemy planner */
            for (i = 12; i < 24; i++)
                if (b.units[i].alive) battle_ai_plan_unit(&b, i);
        } else {
            check_state("wrap_pre", &b, rngv, 0);
            battle_wrap_up(&b, OUTCOME_VICTORY, rngv);
            check_state("wrap_post", &b, rngv, 0);
            printf("WRAP rng=%02x%02x%02x credits=%u\n",
                   rngv[0], rngv[1], rngv[2], (unsigned)b.credits);
        }
    }
    return 0;
}
