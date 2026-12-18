/* Full-loop live-capture replay comparator helper (GAME5, 4 rounds + wrap).
 * Reads the binary staging layout produced by full_loop_diff.py from the
 * tracked fixture fixtures/runtime/full_loop_game5_v1.json and replays the
 * captured base through the C library (battle.c + combat.c):
 *   plan over live base slots -> 4 live rounds (1AE8/EXECRET checkpoints) with
 *   between-round planning -> wrap-up 0728/WRAPRET (battle_wrap_up VICTORY).
 * No JSON parser here. Prints flat CHECK / ROUND lines consumed by
 * full_loop_diff.py.
 *
 * Compared (strict exact, every checkpoint): x, y, st, orders, target, paths,
 * facing (3920 24 B), weapon_map (396C 24 B), flags, cursor_xy, unitrec,
 * link45b6 (45B6 fallback 24 B), credits, rng, kills (derived from live
 * base/post alive slots), active story-slot modeled fields
 * (armor/structure/actuators[0..2]/ammo_stage[0..11]/crit_slots[0..34]/
 * crit_aux[0..3]/story_byte0/story_79/story_7a/story_7b), map_base, and the
 * 0800:0E4B render-cache outputs writing 32AE (heat_vis 24 B), 3750
 * (heat_range 24 B), 45CE (mech_row_above[0..15]) and 4554
 * (mech_y_parity[0..15]).  Stage loads the live capture values for all of
 * these, including the 24-byte raw 4554 capture (first 16 bytes are the
 * 4554[16] array; trailing 8 bytes are adjacent 4564 capture data).
 * c620/combat_graphics use live defaults (0/1) from battle_init.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "battle.h"
#include "combat.h"

static char g_dir[1024];
static int g_base_alive;
static u8 g_active_story[8];
static BattleDrawLedger g_ledger;
static int g_ledger_mode;

static void ledger_init(void)
{
    battle_draw_ledger_set(&g_ledger);
}

static void print_ledger_counts(const char *tag, int round)
{
    const BattleDrawLedger *l = battle_draw_ledger_get();
    int i;
    if (!l || !g_ledger_mode)
        return;
    printf("LEDGER %s %d total_draws=%u total_calls=%u shot_count=%u "
           "events=%u dropped=%u\n",
           tag, round, (unsigned)l->total_draws,
           (unsigned)l->total_calls, (unsigned)l->shot_count,
           (unsigned)l->event_count, (unsigned)l->events_dropped);
    for (i = 0; i < BATTLE_DRAW_SITE_COUNT; i++) {
        if (l->site_calls[i] == 0)
            continue;
        printf("LEDGER_SITE %s %d %s %u %u\n", tag, round,
               battle_draw_site_name(i),
               (unsigned)l->site_draws[i],
               (unsigned)l->site_calls[i]);
    }
    if (!strcmp(tag, "round")) {
        u32 k, e;
        for (k = 1; k <= l->shot_count; k++) {
            u32 draws = 0;
            u32 site_draws[BATTLE_DRAW_SITE_COUNT];
            u32 site_calls[BATTLE_DRAW_SITE_COUNT];
            int first = 1;
            memset(site_draws, 0, sizeof site_draws);
            memset(site_calls, 0, sizeof site_calls);
            for (e = 0; e < l->event_count; e++) {
                const BattleDrawEvent *ev = &l->events[e];
                if (ev->shot == (u16)k) {
                    draws += ev->draws;
                    if (ev->site < BATTLE_DRAW_SITE_COUNT) {
                        site_draws[ev->site] += ev->draws;
                        site_calls[ev->site]++;
                    }
                }
            }
            printf("LEDGER_SHOT %d %u draws=%u sites=", round, (unsigned)k,
                   (unsigned)draws);
            for (i = 0; i < BATTLE_DRAW_SITE_COUNT; i++) {
                if (!site_draws[i])
                    continue;
                if (!first)
                    putchar(',');
                printf("%s:%u:%u", battle_draw_site_name(i),
                       (unsigned)site_draws[i],
                       (unsigned)site_calls[i]);
                first = 0;
            }
            if (first)
                putchar('-');
            putchar('\n');
        }
        for (e = 0; e < l->event_count; e++) {
            const BattleDrawEvent *ev = &l->events[e];
            printf("LEDGER_EVENT %d %u %s %u %u %u\n", round,
                   (unsigned)ev->shot, battle_draw_site_name(ev->site),
                   (unsigned)ev->kind, (unsigned)ev->draws,
                   (unsigned)ev->value);
        }
    }
}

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
        "credits", "45ce", "4554"
    };
    u8 *buf[19];
    for (i = 0; i < 19; i++) buf[i] = readf(p, names[i], &n);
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
    for (i = 0; i < 16; i++) {
        b->mech_row_above[i] = buf[17][i];
        b->mech_y_parity[i] = buf[18][i];
    }
    for (i = 0; i < 19; i++) free(buf[i]);
    b->room_active = 0; b->d331 = 0; b->d333 = 0;
    b->flag_3992 = 0; b->flag_374c = 0;
    /* Live GAME5 presentation staging: C620=0 (<8 -> center slot0),
     * [3858:2E3A]=1 combat graphics enabled. */
    b->c620 = 0;
    b->combat_graphics = 1;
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

static void check_state(const char *tag, BattleState *b, u8 *rngv) {
    size_t n; int i;
    u8 tmp[12288];
    u8 *buf[19];
    const char *names[] = {
        "story", "unitrec", "x", "y", "st", "orders", "target", "paths",
        "facing", "weapon_map", "flags", "cursor", "rng", "45b6",
        "32ae", "3750", "credits", "45ce", "4554"
    };
    for (i = 0; i < 19; i++) buf[i] = readf(tag, names[i], &n);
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
        cmp_bytes(tag, "map_base", mb, mbexp, 2);
        free(mbexp);
    }
    {
        /* 0800:0E4B render-cache outputs gated at every checkpoint:
         * 32AE (heat_vis, 24), 3750 (heat_range, 24), 45CE row above
         * (mech_row_above[16] mirrored against capture bytes 0..15) and
         * 4554 Y parity (mech_y_parity[16]). */
        u8 hv[24], hr[24], mr[16], mp[16];
        for (i = 0; i < 24; i++) {
            hv[i] = b->units[i].heat_vis;
            hr[i] = b->units[i].heat_range;
        }
        for (i = 0; i < 16; i++) {
            mr[i] = b->mech_row_above[i];
            mp[i] = b->mech_y_parity[i];
        }
        cmp_bytes(tag, "32ae_heat_vis", hv, buf[14], 24);
        cmp_bytes(tag, "3750_heat_range", hr, buf[15], 24);
        cmp_bytes(tag, "45ce_row_above", mr, buf[17], 16);
        cmp_bytes(tag, "4554_y_parity", mp, buf[18], 16);
    }
    check_story_modeled(tag, b, buf[0]);
    {
        int alive = 0;
        for (i = 0; i < 24; i++)
            if (w16(buf[4], i) != 0) alive++;
        cmp_u16_scalar(tag, "kills", (unsigned)b->kills,
                       (unsigned)(g_base_alive - alive));
    }
    for (i = 0; i < 19; i++) free(buf[i]);
}

int main(int argc, char **argv) {
    BattleState b;
    u8 rngv[3];
    char tag[64];
    int r, i;
    if (argc < 3) {
        fprintf(stderr, "usage: %s run|ledger DIR\n", argv[0]);
        return 2;
    }
    if (strcmp(argv[1], "run") && strcmp(argv[1], "ledger")) {
        fprintf(stderr, "unknown mode %s\n", argv[1]);
        return 2;
    }
    g_ledger_mode = !strcmp(argv[1], "ledger");
    if (g_ledger_mode)
        ledger_init();
    snprintf(g_dir, sizeof g_dir, "%s", argv[2]);
    load_base(&b, rngv);
    printf("BASE rng=%02x%02x%02x credits=%u\n",
           rngv[0], rngv[1], rngv[2], (unsigned)b.credits);
    for (i = 0; i < 12; i++)
        if (b.units[i].alive) battle_ai_plan_unit(&b, i);
    b.flag_374c = 0; /* 183B:082F before enemy planner */
    for (i = 12; i < 24; i++)
        if (b.units[i].alive) battle_ai_plan_unit(&b, i);
    check_state("plan", &b, rngv);
    if (g_ledger_mode) {
        /* Planning is draw-free; report any unexpected draws as a ledger. */
        print_ledger_counts("plan", 0);
        battle_draw_ledger_reset();
    }
    for (r = 0; r < 4; r++) {
        snprintf(tag, sizeof tag, "r%d_pre", r + 1);
        check_state(tag, &b, rngv);
        printf("ROUND %d pre_rng=%02x%02x%02x\n",
               r + 1, rngv[0], rngv[1], rngv[2]);
        if (g_ledger_mode)
            battle_draw_ledger_reset();
        {
            int shots = battle_run_round_exec(&b, rngv, combat_weapons);
            printf("ROUND %d shots=%d kills=%d post_rng=%02x%02x%02x\n",
                   r + 1, shots, b.kills, rngv[0], rngv[1], rngv[2]);
        }
        if (g_ledger_mode)
            print_ledger_counts("round", r + 1);
        /* EXECRET checkpoint is before the outer 183B:0EC2 rout draw. */
        snprintf(tag, sizeof tag, "r%d_post", r + 1);
        check_state(tag, &b, rngv);
        if (g_ledger_mode)
            battle_draw_ledger_reset();
        {
            int ended = battle_post_round_rout(&b, rngv);
            printf("ROUT %d ended=%d flag_374c=%02x rng=%02x%02x%02x\n",
                   r + 1, ended, b.flag_374c, rngv[0], rngv[1], rngv[2]);
            if (g_ledger_mode)
                print_ledger_counts("rout", r + 1);
        }
        if (r < 3) {
            for (i = 0; i < 12; i++)
                if (b.units[i].alive) battle_ai_plan_unit(&b, i);
            b.flag_374c = 0; /* 183B:082F before enemy planner */
            for (i = 12; i < 24; i++)
                if (b.units[i].alive) battle_ai_plan_unit(&b, i);
        } else {
            check_state("wrap_pre", &b, rngv);
            if (g_ledger_mode)
                battle_draw_ledger_reset();
            battle_wrap_up(&b, OUTCOME_VICTORY, rngv);
            check_state("wrap_post", &b, rngv);
            printf("WRAP rng=%02x%02x%02x credits=%u\n",
                   rngv[0], rngv[1], rngv[2], (unsigned)b.credits);
            if (g_ledger_mode)
                print_ledger_counts("wrap", 0);
        }
    }
    return 0;
}
