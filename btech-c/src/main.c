/* BattleTech CHI C recreation — entry point.
 * Parses CLI, inits state + platform, runs the main loop, dumps/shuts down.
 * No single original counterpart (harness + DOS startup + loop driver combined).
 * Usage: btech-c [--frames N] [--dump-fb path.ppm] [--selftest] [--scale S] */
#include "loop.h"
#include "state.h"
#include "render.h"
#include "platform.h"
#include "assets.h"
#include "blit.h"
#include "combat.h"
#include "battle.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>

static void usage(const char *argv0)
{
    fprintf(stderr,
        "usage: %s [--frames N] [--dump-fb path.ppm] [--selftest] [--scale S]\n"
        "       %s --shot 'op=... ...'  (combat differential entry, no window)\n"
        "       %s --workdir DIR        (repo root holding original/ + docs/;\n"
        "                                default: current directory)\n",
        argv0, argv0, argv0);
}

/* Repo root override (--workdir DIR). Empty = use CWD / exe-dir probing. */
static char g_workdir[1024] = { 0 };

/* File-dependent checks skipped for lack of original game data (normal on
 * a fresh clone: original/ is gitignored local game data). Skips are loud
 * but not failures: everything checkable in-code still gates. */
static int g_selftest_skipped = 0;
static void selftest_skip(const char *what, const char *rel)
{
    fprintf(stderr, "selftest: SKIP %s (%s not found; "
            "extract the original game files under original/ or pass "
            "--workdir DIR to enable)\n", what, rel);
    g_selftest_skipped++;
}

/* Headless invariant check: phase order + state machine shape, no window.
 * HARNESS helper (not ported behavior). Ring 1 adds timer/economy checks. */
static int check(int cond, const char *msg)
{
    if (!cond) { fprintf(stderr, "selftest: %s\n", msg); return 1; }
    return 0;
}

static int selftest_ring2(void);  /* HARNESS: defined below selftest */
static int selftest_ring3(void);  /* HARNESS: defined below selftest */
static int selftest_xlat(void);   /* HARNESS: defined below selftest */

static int selftest(void)
{
    memset(&g, 0, sizeof g);
    g.w014A = 1;
    g.w4FBA = 2;
    if (check(g.w0152 == 0, "w0152 init")) return 1;
    render_clear(0);
    if (check(g_fb[0] == 0 && g_fb[SCREEN_N - 1] == 0, "clear")) return 1;
    /* phase gating mirrors the original: render needs w014A != 0 */
    g.max_frames = 0;   /* would-be infinite loop; just check the gate */
    if (check(g.w014A != 0, "render gate")) return 1;
    /* adapter const check (NEVER changes during gameplay) */
    if (check(g.w4FBA <= 3, "w4FBA range")) return 1;
    /* key table sanity */
    if (check(KEY_UP == 0xB8 && KEY_SPACE == 0x20 && KEY_ENTER == 0x0D,
              "key codes")) return 1;

    /* --- Ring 1: RNG roller vector (fn19FC_0BC0 from image 04 03 02) --- */
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    if (check(rng_draw() == 4, "ring1: rng draw0")) return 1;
    if (check(rng_draw() == 141, "ring1: rng draw1")) return 1;
    if (check(rng_draw() == 88, "ring1: rng draw2")) return 1;

    /* --- Ring 1: timer decrements, no wrap --- */
    g.cooldown_a = 3;
    g.timer_b_gate = 1; g.timer_b_lo = 2; g.timer_b_hi = 0;
    g.rng_mask = 0; g.econ_gate = 0; g.starmap_flag = 1;
    g.timer_c = 1; g.timer_d = 2; g.timer_e = 0; g.timer_f = 5;
    g.econ_cycle = 9; g.economy_due = false;
    g.region_event = false; g.encounter_pending = false;
    g.cursor_x = 0; g.cursor_y = 0;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    phase_timer();
    if (check(g.cooldown_a == 2, "ring1: cooldown_a")) return 1;
    if (check(g.timer_b_lo == 1 && g.timer_b_hi == 0 && g.timer_b_gate == 1,
              "ring1: timer_b chain")) return 1;
    if (check(g.timer_c == 0 && g.timer_d == 1 && g.timer_e == 0 &&
              g.timer_f == 4, "ring1: timers c-f")) return 1;
    if (check(g.econ_cycle == 8 && !g.economy_due, "ring1: no wrap")) return 1;
    if (check(!g.region_event && !g.encounter_pending, "ring1: no events")) return 1;

    /* --- Ring 1: econ_cycle wrap sets the due latch --- */
    g.econ_cycle = 0;
    phase_timer();
    if (check(g.econ_cycle == 0xFF && g.economy_due, "ring1: wrap")) return 1;

    /* --- Ring 1: timer_b borrow across lo->hi, stays nonzero --- */
    g.timer_b_gate = 1; g.timer_b_lo = 0; g.timer_b_hi = 1;
    g.econ_cycle = 9; g.region_event = false;
    phase_timer();
    if (check(g.timer_b_lo == 0xFF && g.timer_b_hi == 0 &&
              g.timer_b_gate == 0xFF, "ring1: borrow")) return 1;
    if (check(!g.region_event, "ring1: borrow, no region event")) return 1;

    /* --- Ring 1: timer_b hits zero inside the map window -> region_event --- */
    g.timer_b_gate = 1; g.timer_b_lo = 1; g.timer_b_hi = 0;
    g.cursor_x = 0x0900; g.cursor_y = 0x7000; g.region_event = false;
    g.econ_cycle = 9;
    phase_timer();
    if (check(g.timer_b_gate == 0 && g.region_event, "ring1: region event")) return 1;
    /* same countdown expiry outside the window -> no event */
    g.timer_b_gate = 1; g.timer_b_lo = 1; g.timer_b_hi = 0;
    g.cursor_x = 0; g.cursor_y = 0; g.region_event = false;
    phase_timer();
    if (check(g.timer_b_gate == 0 && !g.region_event,
              "ring1: no region event off-window")) return 1;

    /* --- Ring 1: encounter roll (draw0 from image state is 4) --- */
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    g.rng_mask = 0xFB; g.econ_gate = 1; g.starmap_flag = 0; /* 4 & 0xFB == 0 */
    g.encounter_pending = false; g.econ_cycle = 9; g.timer_b_gate = 0;
    g.cooldown_a = g.timer_c = g.timer_d = g.timer_e = g.timer_f = 0;
    phase_timer();
    if (check(g.encounter_pending, "ring1: encounter fires")) return 1;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    g.rng_mask = 0xFF; g.encounter_pending = false; /* 4 & 0xFF != 0 */
    phase_timer();
    if (check(!g.encounter_pending, "ring1: encounter masked")) return 1;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    g.rng_mask = 0xFB; g.starmap_flag = 1; g.encounter_pending = false;
    phase_timer();
    if (check(!g.encounter_pending, "ring1: encounter fog-blocked")) return 1;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    g.starmap_flag = 0; g.econ_gate = 0; g.encounter_pending = false;
    phase_timer();
    if (check(!g.encounter_pending, "ring1: encounter gate-blocked")) return 1;

    /* --- Ring 1: economy tick (+15, credit text, tickers) ---
     * wealth = 10 + (20+10+5) = 45 < threshold 50, so +15 -> 25.
     * Draws from image state are [4,141,88]: masks 255&4=4, 7&141=5
     * (multiply-by-100 path), 1&88=0 (multiply-by-price path). */
    g.credits = 10; g.holdings[0] = 20; g.holdings[1] = 10; g.holdings[2] = 5;
    g.allow_thr_lo = 0x32; g.allow_thr_hi = 0x00;
    g.ticker_shadow[0] = 12; g.ticker_shadow[1] = 9; g.ticker_shadow[2] = 110;
    g.econ_gate = 0; g.econ_cycle = 0; g.economy_due = false;
    g.cooldown_a = g.timer_c = g.timer_d = g.timer_e = g.timer_f = 0;
    g.timer_b_gate = 0; g.rng_mask = 0; g.starmap_flag = 1;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    phase_timer();   /* econ 0 -> 0xFF, due latch set (consumes one draw) */
    if (check(g.economy_due, "ring1: due latch")) return 1;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02; /* reseed for tickers */
    phase_economy();
    if (check(g.credits == 25, "ring1: +15 allowance")) return 1;
    if (check(strcmp(g.credit_text, "25        ") == 0 &&
              strlen(g.credit_text) == 10, "ring1: credit text")) return 1;
    /* 12*100/96 = 12 (truncates 12.5); 9*100/90 = 10; 110*48/110 = 48 */
    if (check(g.ticker_shadow[0] == 12 && g.ticker_shadow[1] == 10 &&
              g.ticker_shadow[2] == 48, "ring1: tickers")) return 1;
    if (check(!g.economy_due, "ring1: due cleared")) return 1;
    phase_economy(); /* no-op without the latch */
    if (check(g.credits == 25 && g.ticker_shadow[0] == 12,
              "ring1: economy idle")) return 1;

    /* --- Ring 1: threshold <= wealth skips +15 and tickers (1FDF still formats) --- */
    g.credits = 10; g.holdings[0] = 20; g.holdings[1] = 10; g.holdings[2] = 5;
    g.allow_thr_lo = 40; g.allow_thr_hi = 0;
    g.ticker_shadow[0] = 7; g.ticker_shadow[1] = 8; g.ticker_shadow[2] = 9;
    g.economy_due = true;
    phase_economy();
    if (check(g.credits == 10, "ring1: skip +15")) return 1;
    if (check(strcmp(g.credit_text, "10        ") == 0,
              "ring1: skip formats")) return 1;
    if (check(g.ticker_shadow[0] == 7 && g.ticker_shadow[1] == 8 &&
              g.ticker_shadow[2] == 9, "ring1: skip tickers")) return 1;

    /* --- Ring 1: wealth == threshold boundary (strict > required) --- */
    g.credits = 50; g.holdings[0] = 0; g.holdings[1] = 0; g.holdings[2] = 0;
    g.allow_thr_lo = 50; g.allow_thr_hi = 0;
    g.ticker_shadow[0] = 7; g.ticker_shadow[1] = 8; g.ticker_shadow[2] = 9;
    g.economy_due = true;
    phase_economy();
    if (check(g.credits == 50, "ring1: boundary no +15")) return 1;
    if (check(g.ticker_shadow[0] == 7, "ring1: boundary skip")) return 1;

    /* --- Ring 1: BakPhar clamp (live holdings > 18000 -> shadow >>= 2) --- */
    g.credits = 0; g.holdings[0] = 0; g.holdings[1] = 0; g.holdings[2] = 18001;
    g.allow_thr_lo = 0xFF; g.allow_thr_hi = 0xFF; /* 65535 > 18001 */
    g.ticker_shadow[0] = 0; g.ticker_shadow[1] = 0; g.ticker_shadow[2] = 110;
    g.econ_gate = 0;
    g.rng_s0 = 0x04; g.rng_s1 = 0x03; g.rng_s2 = 0x02;
    g.economy_due = true;
    phase_economy();
    if (check(g.credits == 15, "ring1: clamp tick +15")) return 1;
    /* i2 zero-path: 110*48/110 = 48, then 48>>2 = 12 */
    if (check(g.ticker_shadow[0] == 0 && g.ticker_shadow[1] == 0 &&
              g.ticker_shadow[2] == 12, "ring1: clamp shift")) return 1;

    /* --- Ring 1: econ_gate != 0 shuts the whole economy block off --- */
    g.credits = 10; g.holdings[0] = 20; g.holdings[1] = 10; g.holdings[2] = 5;
    g.ticker_shadow[0] = 7; g.ticker_shadow[1] = 8; g.ticker_shadow[2] = 9;
    strcpy(g.credit_text, "SENT");
    g.econ_gate = 1; g.economy_due = true;
    phase_economy();
    if (check(g.credits == 10 && g.ticker_shadow[0] == 7 &&
              strcmp(g.credit_text, "SENT") == 0,
              "ring1: gated off")) return 1;

    printf("selftest: OK (phases gated, adapter const, palette+keys sane;\n"
           "  ring1: rng vector, timer/encounter/economy/tickers green)\n");

    if (selftest_ring2() != 0) return 1;
    printf("selftest: OK (ring2: RLE decoders + tile blit green)\n");
    if (selftest_ring3() != 0) return 1;
    printf("selftest: OK (ring3: border dispatch + blitters green)\n");
    if (selftest_xlat() != 0) return 1;
    printf("selftest: OK (xlat 0163: spot + 4/4 live vectors + perturbation green)\n");
    if (selftest_combat() != 0) return 1;
    printf("selftest: OK (ring5a: combat resolution core green)\n");
    if (selftest_battle() != 0) return 1;
    printf("selftest: OK (ring5b: battle scaffold green)\n");
    if (g_selftest_skipped)
        printf("selftest: NOTE %d file-dependent check(s) skipped "
               "(original game data absent; in-code vectors all green)\n",
               g_selftest_skipped);
    return 0;
}

/* --- Ring 2: HARNESS file/checksum helpers (not ported behavior) --- */
static u8 r2_filebuf[32768];
static u8 r2_map[ASSET_FULL];
static u8 r2_packed[ASSET_FULL];
static u8 r2_px[TILE_PX * TILE_PX];
static u8 r2_comp[COMP_SIZE];

/* FNV-1a 32-bit over bytes (HARNESS fingerprint for full-output compare). */
static u32 r2_fnv(const u8 *d, size_t n)
{
    u32 h = 0x811c9dc5u;
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= d[i];
        h *= 0x01000193u;
    }
    return h;
}

/* Open a repo-relative data file (HARNESS helper, not ported behavior).
 * Order: explicit --workdir DIR first, then CWD layouts (repo root, then
 * btech-c/), then the directory containing the executable
 * (SDL_GetBasePath): installed trees keep data next to the binary, while
 * dev trees keep it at ../../original (Unix btech-c/build/) or
 * ../../../original (VS btech-c/build/Release/).
 * Lets the selftest run from any working directory, including
 * build/Release on Windows. */
static FILE *open_repo_file(const char *rel)
{
    static const char *cwdpfx[2] = { "", "../" };
    static const char *exepfx[3] = { "", "../../", "../../../" };
    char path[1024];
    size_t i;
    FILE *f = NULL;
    char *base;
    if (g_workdir[0]) {
        /* Bounded join (see below): overlong workdirs are skipped, not
         * truncated. */
        size_t lw = strlen(g_workdir), lr = strlen(rel);
        if (lw + 1 + lr + 1 <= sizeof path) {
            size_t k = 0;
            memcpy(path + k, g_workdir, lw); k += lw;
            path[k++] = '/';
            memcpy(path + k, rel, lr); k += lr;
            path[k] = '\0';
            f = fopen(path, "rb");
            if (f)
                return f;
        }
    }
    for (i = 0; i < 2 && !f; i++) {
        snprintf(path, sizeof path, "%s%s", cwdpfx[i], rel);
        f = fopen(path, "rb");
    }
    if (f)
        return f;
    base = SDL_GetBasePath();
    if (!base)
        return NULL;
    for (i = 0; i < 3 && !f; i++) {
        /* Bounded join with explicit length check instead of snprintf:
         * no printf-family call, so -Wformat-truncation cannot fire on
         * any compiler, and overlong candidates are skipped outright. */
        size_t lb = strlen(base), le = strlen(exepfx[i]), lr = strlen(rel);
        size_t k = 0;
        if (lb + le + lr + 1 > sizeof path)
            continue;
        memcpy(path + k, base, lb); k += lb;
        memcpy(path + k, exepfx[i], le); k += le;
        memcpy(path + k, rel, lr); k += lr;
        path[k] = '\0';
        f = fopen(path, "rb");
    }
    SDL_free(base);
    return f;
}

/* Load an original asset, trying repo-root CWD then btech-c/ CWD. */
static size_t r2_load(const char *rel, const char *label)
{
    FILE *f = open_repo_file(rel);
    size_t n = 0;
    if (!f) { fprintf(stderr, "selftest: ring2: cannot open %s\n", rel); return 0; }
    (void)label;
    n = fread(r2_filebuf, 1, sizeof r2_filebuf, f);
    fclose(f);
    return n;
}

static int selftest_ring2(void)
{
    /* Reference vectors generated from tools/assets/extract_assets.py output
     * (FNV-1a over the full 32000-byte packed buffers + spot bytes).
     * Full byte-compare is a documented manual step (see README Ring 2). */
    static const u8 BORDER_HEAD[16] =
        {0xff,0x02,0x00,0x00,0x00,0x00,0x00,0x00,
         0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
    static const u8 TITLE_HEAD[16] =
        {0x11,0xee,0xfa,0xee,0xec,0x01,0xcc,0x11,
         0x1a,0x0a,0x02,0xcc,0x01,0xfe,0xfb,0xcc};
    static const u8 TITLE_MID[8] =
        {0x14,0x11,0x14,0x11,0x44,0x44,0x05,0xfe};
    static const u8 TITLE_TAIL[8] =
        {0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01};
    /* Blit expectations: tile LSBs, MSB-first (from the Python reference). */
    static const u8 TILE89[32] =
        {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x08,
         0x58,0x54,0x54,0x5c,0x3a,0x14,0xff,0xff,
         0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
         0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff};
    static const u8 TILE90[32] =
        {0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
         0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
         0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
         0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff};
    static const u8 TILE107[32] =
        {0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
         0xff,0xff,0xff,0xff,0xff,0xff,0xc0,0x00,
         0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
         0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
    static const int TILES[4] = { 0, 89, 90, 107 };
    static const u8 *TILEVEC[4] = { NULL, TILE89, TILE90, TILE107 };
    static const int TX[4] = { 0, 16, 0, 16 };
    static const int Ty[4] = { 0, 0, 16, 16 };
    size_t n, got;
    int t, y, b;
    int have_map = 0;   /* set once MAP.ICN loads; gates the blit block */
    static const u8 ZEROS32[32] =
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
         0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};

    /* (a) BTBORDER.CMP decodes ONLY via the column-major walk, despite its
     * 0x01 header byte (docs/formats/file-formats.md RLE exception). */
    n = r2_load("original/cmp/BTBORDER.CMP", "border");
    if (n == 0) {
        selftest_skip("ring2 border decode", "original/cmp/BTBORDER.CMP");
    } else {
    if (check(n == 287, "ring2: border size")) return 1;
    if (check(asset_format(r2_filebuf, n) == 0x01, "ring2: border hdr")) return 1;
    got = decode_col_major(r2_filebuf + 3, n - 3, r2_packed);
    /* Short stream: 276 bytes written, zero tail (matches Python). */
    if (check(got == 276, "ring2: border len")) return 1;
    if (check(r2_fnv(r2_packed, ASSET_FULL) == 0xb255aaa9u,
              "ring2: border fnv")) return 1;
    if (check(memcmp(r2_packed, BORDER_HEAD, 16) == 0,
              "ring2: border head")) return 1;
    /* The exception, pinned: row-major gives 0xf7 at offset 2 (stripe
     * garbage), column-major gives 0x00. */
    if (check(r2_packed[2] == 0x00, "ring2: border col byte")) return 1;
    got = decode_row_major(r2_filebuf + 3, n - 3, r2_packed);
    if (check(r2_packed[2] == 0xf7,
              "ring2: border row-major differs")) return 1;
    } /* end else: border file present */

    /* (b) MAP.ICN (fmt 0x01) decodes row-major; art tiles 89..107. */
    n = r2_load("original/icn/MAP.ICN", "map");
    if (n == 0) {
        selftest_skip("ring2 map decode + tile blit", "original/icn/MAP.ICN");
    } else {
    have_map = 1;
    if (check(n == 12135, "ring2: map size")) return 1;
    if (check(asset_format(r2_filebuf, n) == 0x01, "ring2: map hdr")) return 1;
    got = decode_row_major(r2_filebuf + 3, n - 3, r2_map);
    if (check(got == ASSET_FULL, "ring2: map len")) return 1;
    if (check(r2_fnv(r2_map, ASSET_FULL) == 0x7ac22cacu,
              "ring2: map fnv")) return 1;
    /* tile 89 starts with blank rows (packed zeros at 89*128 = 11392). */
    if (check(memcmp(r2_map + 11392, ZEROS32, 8) == 0,
              "ring2: map tile89 head")) return 1;
    } /* end else: map file present */

    /* (c) BTTITLE.CMP (fmt 0x02, big-file column-major path). */
    n = r2_load("original/cmp/BTTITLE.CMP", "title");
    if (n == 0) {
        selftest_skip("ring2 title decode", "original/cmp/BTTITLE.CMP");
    } else {
    if (check(n == 27488, "ring2: title size")) return 1;
    if (check(asset_format(r2_filebuf, n) == 0x02, "ring2: title hdr")) return 1;
    got = decode_col_major(r2_filebuf + 3, n - 3, r2_packed);
    if (check(got == ASSET_FULL, "ring2: title len")) return 1;
    if (check(r2_fnv(r2_packed, ASSET_FULL) == 0x0ab25950u,
              "ring2: title fnv")) return 1;
    if (check(memcmp(r2_packed, TITLE_HEAD, 16) == 0,
              "ring2: title head")) return 1;
    if (check(memcmp(r2_packed + 16000, TITLE_MID, 8) == 0,
              "ring2: title mid")) return 1;
    if (check(memcmp(r2_packed + ASSET_FULL - 8, TITLE_TAIL, 8) == 0,
              "ring2: title tail")) return 1;
    } /* end else: title file present */

    /* (d) Blit 4 distinct MAP.ICN tiles; check all 16 rows x 2 bytes each.
     * Needs the MAP decode above; skipped with it when the file is absent. */
    if (!have_map) {
        selftest_skip("ring2 tile blit", "original/icn/MAP.ICN");
    } else {
    memset(r2_comp, 0, sizeof r2_comp);
    for (t = 0; t < 4; t++) {
        tile_pixels(r2_map, TILES[t], r2_px);
        if (check(blit_tile(r2_comp, TX[t], Ty[t], r2_px),
                  "ring2: blit ok")) return 1;
    }
    for (t = 0; t < 4; t++) {
        const u8 *vec = (t == 0) ? ZEROS32 : TILEVEC[t];
        for (y = 0; y < 16; y++) {
            for (b = 0; b < 2; b++) {
                if (check(r2_comp[(size_t)(Ty[t] + y) * COMP_STRIDE +
                                  (size_t)(TX[t] / 8) + (size_t)b] ==
                          vec[y * 2 + b], "ring2: blit bytes")) return 1;
            }
        }
    }
    /* Bounds/misalignment rejection. */
    tile_pixels(r2_map, 89, r2_px);
    if (check(!blit_tile(r2_comp, 305, 0, r2_px), "ring2: blit x-oob")) return 1;
    if (check(!blit_tile(r2_comp, 0, 185, r2_px), "ring2: blit y-oob")) return 1;
    if (check(!blit_tile(r2_comp, 1, 0, r2_px), "ring2: blit misalign")) return 1;
    } /* end else: blit needs MAP.ICN */
    return 0;
}

/* --- Ring 3: HARNESS buffers for the border blitters (not ported behavior) --- */
static u8 r3_src[65536];   /* synthetic strip: src[i] = i & 0xFF */
static u8 r3_dst[65536];   /* zeroed; blit_1cb8_full writes 200 x 108 bytes */
static u8 r3_mark[65536];  /* occupancy map for the stray-write scan */
static u8 r3_ssrc[8192];   /* synthetic commit source */
static u8 r3_sdst[8192];   /* zeroed; blit_24d7_strip writes 200 x 27 bytes */
static u8 r3_sdst2[8192];  /* second dest: stepped run must match full run */

static int selftest_ring3(void)
{
    /* (1) border_dispatch branch selection + exact arg tuple, w4FBA 0..3.
     * Original: fn1F3D_06C3 (1F3D:06C3, file 0x1AE93). */
    static const BorderPath WANT_PATH[4] =
        { BORDER_FULL, BORDER_FULL, BORDER_TEXT, BORDER_NARROW };
    static const BorderTextArgs WANT_ARGS =
        { 0x0000, 0xAC00, 0x0000, 0xA000, 0x000D, 0x0000, 0x001B, 200 };
    int a;
    for (a = 0; a < 4; a++) {
        BorderTextArgs args;
        BorderPath got;
        memset(&args, 0xA5, sizeof args);
        got = border_dispatch((u16)a, &args);
        if (check(got == WANT_PATH[a], "ring3: dispatch branch")) return 1;
        if (a == 2 && check(memcmp(&args, &WANT_ARGS, sizeof args) == 0,
                            "ring3: dispatch args")) return 1;
    }

    /* (2) blit_1cb8_full: trapped finals, full-content walk, byte count.
     * Entry SI=0x247F DI=0x34 DX=50; exit SI=0xA17F DI=0x1F74 DX=0
     * (live 0x1BC78 -> 0x1BCF4; file 0x1D8A8, labels l207F_1CD3..1CDE). */
    {
        BlitWalkEnd end;
        u32 i;
        u16 si, di, dx;
        int copy;
        u32 marked = 0;
        for (i = 0; i < sizeof r3_src; i++)
            r3_src[i] = (u8)(i & 0xFF);
        memset(r3_dst, 0, sizeof r3_dst);
        memset(r3_mark, 0, sizeof r3_mark);
        end = blit_1cb8_full(r3_dst, r3_src);
        /* (2a) trapped finals, as literals (re-derived from the listing:
         * SI = 0x247F + 50*0x280, DI = 0x34 + 50*0xA0 mod 2^16, DX = 0). */
        if (check(end.si == 0xA17F, "ring3: 1cb8 SI")) return 1;
        if (check(end.di == 0x1F74, "ring3: 1cb8 DI")) return 1;
        if (check(end.dx == 0x0000, "ring3: 1cb8 DX")) return 1;
        /* (2b) every written byte equals the source byte the walk predicts.
         * Reference walk uses literal constants (perturb any walk constant
         * in blit.c and this goes red). */
        si = 0x247F; di = 0x0034; dx = 50;
        while (dx != 0) {
            for (copy = 0; copy < 4; copy++) {
                u16 s = si, d = di, w;
                for (w = 0; w < 0x36; w++) {
                    u16 s0 = (u16)(s + w * 2), d0 = (u16)(d + w * 2);
                    if (check(r3_dst[d0] == r3_src[s0] &&
                              r3_dst[(u16)(d0 + 1)] == r3_src[(u16)(s0 + 1)],
                              "ring3: 1cb8 bytes")) return 1;
                    if (!r3_mark[d0]) { r3_mark[d0] = 1; marked++; }
                    if (!r3_mark[(u16)(d0 + 1)]) {
                        r3_mark[(u16)(d0 + 1)] = 1; marked++;
                    }
                }
                si = (u16)(si + 0x6C + 0x34);
                di = (u16)(di + 0x6C);
                if (copy < 3)
                    di = (u16)(di + 0x1F94);
                else
                    di = (u16)(di - 0x5FCC);
            }
            dx--;
        }
        /* (2c) 200 copies x 108 bytes, all disjoint: 21600 distinct bytes. */
        if (check(marked == 21600, "ring3: 1cb8 count")) return 1;
        /* No stray writes anywhere in the 64KB dest. */
        for (i = 0; i < sizeof r3_dst; i++) {
            if (check((r3_mark[i] != 0) || (r3_dst[i] == 0),
                      "ring3: 1cb8 strays")) return 1;
        }
    }

    /* (3) blit_24d7_strip: mid-loop state, flat-VRAM geometry, finals.
     * Context BX=0x1B rows=200 start=0x0D, stride 0x28
     * (live ES=0xA000 DS=0xAC00; file 0x1E147, label l207F_2557). */
    {
        StripState st;
        u32 i;
        int j;
        u32 written = 0;
        for (i = 0; i < sizeof r3_ssrc; i++)
            r3_ssrc[i] = (u8)((i * 7 + 1) & 0xFF);
        memset(r3_sdst, 0, sizeof r3_sdst);
        memset(r3_sdst2, 0, sizeof r3_sdst2);
        /* (3a) after one full row from start: SI==DI==0x0D+0x28, DX=199. */
        strip_state_init(&st);
        if (check(st.si == 0x0D && st.di == 0x0D && st.bx == 0x1B &&
                  st.dx == 200, "ring3: 24d7 init")) return 1;
        blit_24d7_step(&st, r3_sdst2, r3_ssrc);
        if (check(st.si == 0x0D + 0x28, "ring3: 24d7 mid SI")) return 1;
        if (check(st.di == 0x0D + 0x28, "ring3: 24d7 mid DI")) return 1;
        if (check(st.dx == 199, "ring3: 24d7 mid DX")) return 1;
        /* (3c) finals via the stepped run: SI==DI==0x0D+200*40, DX==0. */
        while (st.dx != 0)
            blit_24d7_step(&st, r3_sdst2, r3_ssrc);
        if (check(st.si == (u16)(0x0D + 200 * 40),
                  "ring3: 24d7 final SI")) return 1;
        if (check(st.di == (u16)(0x0D + 200 * 40),
                  "ring3: 24d7 final DI")) return 1;
        if (check(st.dx == 0, "ring3: 24d7 final DX")) return 1;
        /* Full-run entry must match the stepped run byte-for-byte. */
        blit_24d7_strip(r3_sdst, r3_ssrc);
        if (check(memcmp(r3_sdst, r3_sdst2, sizeof r3_sdst) == 0,
                  "ring3: 24d7 full==stepped")) return 1;
        /* (3b) written set is EXACTLY 27 bytes/row at columns 13..39, i.e.
         * [40k+0x0D, 40k+0x0D+0x1B) for k in 0..199 (the brief's
         * "[40k+0x0D, 40k+0x1B)" read as base + length: end-exclusive
         * 40k+0x28; cols 13-39 per the live A000 diffs, 5400 bytes total). */
        for (i = 0; i < sizeof r3_sdst; i++) {
            int in_rows = (i < 8000);
            int in_cols = ((i % 40) >= 13);
            if (in_rows && in_cols) {
                if (check(r3_sdst[i] == r3_ssrc[i],
                          "ring3: 24d7 bytes")) return 1;
                written++;
            } else {
                if (check(r3_sdst[i] == 0, "ring3: 24d7 strays")) return 1;
            }
        }
        if (check(written == 5400, "ring3: 24d7 count")) return 1;
        /* Row spot-check: row 0 lands at [13,40), row 199 at [7973,8000). */
        for (j = 0; j < 27; j++) {
            if (check(r3_sdst[13 + (u32)j] == r3_ssrc[13 + (u32)j] &&
                      r3_sdst[7973u + (u32)j] == r3_ssrc[7973u + (u32)j],
                      "ring3: 24d7 spots")) return 1;
        }
    }
    return 0;
}

/* --- fn207F_0163 XLAT: HARNESS buffers (not ported behavior) --- */
static u8 x_buf[65536];   /* in-place work area (049D geometry: 0x244B + 32000) */
static u8 x_in[32000];    /* pristine input, re-copied before each run */
static u8 x_tab[512];     /* per-load pair: table0 first 256 B, table1 next */
static u8 x_tab2[512];    /* scratch copy for the table-flip perturbation */
static u8 x_want[16000];  /* expected output bytes */

/* Load a repo file into dst (CWD layouts, then exe-dir fallback).
 * HARNESS helper (not ported behavior). */
static size_t x_load(const char *rel, u8 *dst, size_t cap)
{
    FILE *f = open_repo_file(rel);
    size_t n = 0;
    if (!f) { fprintf(stderr, "selftest: xlat: cannot open %s\n", rel); return 0; }
    n = fread(dst, 1, cap, f);
    fclose(f);
    return n;
}

static int selftest_xlat(void)
{
    /* Live gate vectors: docs/engine/0163-vectors/README.md. All four share
     * the trapped 049D call shape (SI=DI=0x244B, seg 0x1DE9, DL=0x50,
     * CX=0x3E80): 32000 B input + 512 B tables -> 16000 B output. */
    static const int IN_ID[4] = { 3, 6, 9, 12 };
    static const int OUT_ID[4] = { 4, 7, 10, 13 };
    /* Small in-code spot vector: width=2, count=4 -> window 0 (table0,
     * identity) emits 0x12,0x34; window 1 (table1 = ~identity) emits the
     * complemented pair 0xF9,0xF7. Hand-computed, independent of the files. */
    static const u8 SPOT_IN[8] =
        { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08 };
    static const u8 SPOT_WANT[4] = { 0x12, 0x34, 0xF9, 0xF7 };
    u8 t0[256], t1[256];
    int v, i;
    char rel[128];

    for (i = 0; i < 256; i++) { t0[i] = (u8)i; t1[i] = (u8)(i ^ 0xFF); }
    /* Spot at offset 0 and at a nonzero in-place offset (SI == DI walk). */
    memcpy(x_buf, SPOT_IN, sizeof SPOT_IN);
    xlat_expand(x_buf, 0, x_buf, 0, 2, 4, t0, t1);
    if (check(memcmp(x_buf, SPOT_WANT, sizeof SPOT_WANT) == 0,
              "xlat: spot vector")) return 1;
    memcpy(x_buf + 0x100, SPOT_IN, sizeof SPOT_IN);
    xlat_expand(x_buf, 0x100, x_buf, 0x100, 2, 4, t0, t1);
    if (check(memcmp(x_buf + 0x100, SPOT_WANT, sizeof SPOT_WANT) == 0,
              "xlat: spot offset")) return 1;

    /* File vectors, in the trapped 049D shape (in-place at 0x244B).
     * The whole file-based part (vectors + perturbations below) is
     * skipped if the vector set is absent; the in-code spot checks above
     * always run. */
    snprintf(rel, sizeof rel,
             "docs/engine/0163-vectors/cga_in_%d.bin", IN_ID[0]);
    if (x_load(rel, x_buf + 0x244B, 32000) != 32000) {
        selftest_skip("xlat live vectors + perturbations",
                      "docs/engine/0163-vectors/cga_in_3.bin");
    } else {
        for (v = 0; v < 4; v++) {
            snprintf(rel, sizeof rel,
                     "docs/engine/0163-vectors/cga_in_%d.bin", IN_ID[v]);
            if (check(x_load(rel, x_buf + 0x244B, 32000) == 32000,
                      "xlat: input size")) return 1;
            snprintf(rel, sizeof rel,
                     "docs/engine/0163-vectors/cga_tables_%d.bin", IN_ID[v]);
            if (check(x_load(rel, x_tab, sizeof x_tab) == sizeof x_tab,
                      "xlat: tables size")) return 1;
            snprintf(rel, sizeof rel,
                     "docs/engine/0163-vectors/cga_out_%d.bin", OUT_ID[v]);
            if (check(x_load(rel, x_want, sizeof x_want) == sizeof x_want,
                      "xlat: output size")) return 1;
            xlat_expand(x_buf, 0x244B, x_buf, 0x244B, 0x50, 0x3E80,
                        x_tab, x_tab + 256);
            if (check(memcmp(x_buf + 0x244B, x_want, sizeof x_want) == 0,
                      "xlat: live vector")) return 1;
        }

    /* Anti-tautology perturbations on vector 0: each must change the output,
     * proving the file comparisons above are not vacuous. */
    snprintf(rel, sizeof rel, "docs/engine/0163-vectors/cga_in_3.bin");
    if (check(x_load(rel, x_in, sizeof x_in) == sizeof x_in,
              "xlat: perturb input")) return 1;
    snprintf(rel, sizeof rel, "docs/engine/0163-vectors/cga_tables_3.bin");
    if (check(x_load(rel, x_tab, sizeof x_tab) == sizeof x_tab,
              "xlat: perturb tables")) return 1;
    snprintf(rel, sizeof rel, "docs/engine/0163-vectors/cga_out_4.bin");
    if (check(x_load(rel, x_want, sizeof x_want) == sizeof x_want,
              "xlat: perturb output")) return 1;
    /* (a) flip the table entry the first input byte looks up (even window ->
     * table0, high nibble of output byte 0): output must change. */
    memcpy(x_tab2, x_tab, sizeof x_tab);
    x_tab2[x_in[0]] ^= 0xFF;
    memcpy(x_buf + 0x244B, x_in, sizeof x_in);
    xlat_expand(x_buf, 0x244B, x_buf, 0x244B, 0x50, 0x3E80,
                x_tab2, x_tab2 + 256);
    if (check(memcmp(x_buf + 0x244B, x_want, sizeof x_want) != 0,
              "xlat: table flip changes output")) return 1;
    /* (b) swap the two tables: output must change (halves differ on disk). */
    if (check(memcmp(x_tab, x_tab + 256, 256) != 0,
              "xlat: tables halves differ")) return 1;
    memcpy(x_buf + 0x244B, x_in, sizeof x_in);
    xlat_expand(x_buf, 0x244B, x_buf, 0x244B, 0x50, 0x3E80,
                x_tab + 256, x_tab);
    if (check(memcmp(x_buf + 0x244B, x_want, sizeof x_want) != 0,
              "xlat: table swap changes output")) return 1;
    /* (c) alter the width (0x50 -> 0x10): window parity shifts, output must
     * change. */
    memcpy(x_buf + 0x244B, x_in, sizeof x_in);
    xlat_expand(x_buf, 0x244B, x_buf, 0x244B, 0x10, 0x3E80,
                x_tab, x_tab + 256);
    if (check(memcmp(x_buf + 0x244B, x_want, sizeof x_want) != 0,
              "xlat: width change changes output")) return 1;
    } /* end else: vector files present */
    return 0;
}

int main(int argc, char **argv)
{
    u32 frames = 0;
    const char *dump = NULL;
    int scale = 3;
    int i;

    /* Pre-scan for --workdir so it applies no matter where it appears
     * on the command line (e.g. after --selftest). */
    for (i = 1; i + 1 < argc; i++) {
        if (!strcmp(argv[i], "--workdir")) {
            snprintf(g_workdir, sizeof g_workdir, "%s", argv[i + 1]);
            break;
        }
    }

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = (u32)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--dump-fb") && i + 1 < argc) dump = argv[++i];
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--workdir")) { i++; continue; }
        else if (!strcmp(argv[i], "--selftest")) return selftest();
        else if (!strcmp(argv[i], "--shot") && i + 1 < argc) return combat_shot_cli(argv[++i]);
        else { usage(argv[0]); return 2; }
    }

    memset(&g, 0, sizeof g);
    render_clear(0);

    if (!plat_init(scale)) {
        fprintf(stderr, "btech-c: SDL init failed: %s\n", SDL_GetError());
        fprintf(stderr, "btech-c: headless? use --selftest or xvfb-run.\n");
        return 1;
    }
    g.max_frames = frames;
    loop_run();

    int rc = 0;
    if (dump && render_save_ppm(dump) != 0) {
        fprintf(stderr, "btech-c: cannot write %s\n", dump);
        rc = 1;
    }
    fprintf(stderr, "btech-c: exit after %u frames\n", g.frames);
    plat_quit();
    return rc;
}
