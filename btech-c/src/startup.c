/* BattleTech CHI C recreation - title/boot presentation + startup prompts.
 * Contract and provenance: startup.h.  Original chain: 0D27 boot ->
 * 0800:50C8 title/save prompt -> 0800:5126 key branch -> 0800:32B3 load
 * menu -> 0800:51E0 -> 0800:0000(0) -> 0800:48B7(0x0F) O15.ANM.
 *
 * HARNESS/OPEN (documented, never fitted):
 *  - adapter/drive boot prompts are skipped by the C platform policy;
 *  - the EGA DAC RGB values are not captured: the attribute bytes are exact
 *    and the chunky->DAC mapping is the documented HARNESS fold (U-START-4);
 *  - 2B87/menu bar, 0086 commit and 0260 expansion are modelled by the
 *    chunky framebuffer equivalent (verified index images, no palette);
 *  - DEMOFILE attract replay (51F9) is not implemented: a music-end without
 *    key redraws the title and restarts the music (counted in attract_count);
 *  - MECHSHAP pixel extraction (1F3D:070A/0931) is implemented in
 *    world_overlay.c (M2.3b); the 17 descriptor ranges (id spans, cols,
 *    rows) are kept here as metadata;
 *  - SIF PC playback timing is exact (204B:0048 PIT0 divisor 0x0FFF, 4 ticks
 *    per byte = 13728 us/event, 59.744 s total); Tandy/SN76489 path and exact
 *    PIT waveform/IRQ scheduling are HARNESS.
 */
#include "startup.h"

#include <stdio.h>
#include <string.h>

#include "anm.h"
#include "assets.h"
#include "font.h"
#include "loop.h"
#include "render.h"
#include "scene.h"
#include "world.h"

/* ------------------------------------------------------------------ */
/* Exact DS data (UNBTECH.exe file offsets: DS+0x3A1B0 for strings,      */
/* 0x2B280 for the 2FE8 palette block).  Embedded because the game data  */
/* directory does not ship the EXE image; data tests compare them back  */
/* against original/exe/UNBTECH.exe when present.                       */
/* ------------------------------------------------------------------ */

/* DS:0B0E, 62 B (0D27:0154 print). */
static const u8 S_COPY1[] = {
    0x22,0x42,0x61,0x74,0x74,0x6C,0x65,0x54,0x65,0x63,0x68,0x22,0x20,0x69,0x73,
    0x20,0x61,0x20,0x72,0x65,0x67,0x69,0x73,0x74,0x65,0x72,0x65,0x64,0x20,0x74,
    0x72,0x61,0x64,0x65,0x6D,0x61,0x72,0x6B,0x20,0x6F,0x66,0x20,0x46,0x41,0x53,
    0x41,0x20,0x63,0x6F,0x72,0x70,0x6F,0x72,0x61,0x74,0x69,0x6F,0x6E,0x2C,0x20,
    0x20,0x00
};
/* DS:0B4C, 68 B. */
static const u8 S_COPY2[] = {
    0x28,0x43,0x29,0x20,0x31,0x39,0x38,0x38,0x20,0x61,0x6E,0x64,0x20,0x69,0x73,
    0x20,0x75,0x73,0x65,0x64,0x20,0x75,0x6E,0x64,0x65,0x72,0x20,0x65,0x78,0x63,
    0x6C,0x75,0x73,0x69,0x76,0x65,0x20,0x6C,0x69,0x63,0x65,0x6E,0x73,0x65,0x2E,
    0x0D,0x0D,0x42,0x6F,0x61,0x72,0x64,0x20,0x67,0x61,0x6D,0x65,0x2C,0x20,0x64,
    0x65,0x73,0x69,0x67,0x6E,0x2C,0x20,0x00
};
/* DS:0B90, 82 B. */
static const u8 S_COPY3[] = {
    0x63,0x68,0x61,0x72,0x61,0x63,0x74,0x65,0x72,0x73,0x20,0x61,0x6E,0x64,0x20,
    0x75,0x6E,0x69,0x76,0x65,0x72,0x73,0x65,0x20,0x28,0x43,0x29,0x20,0x31,0x39,
    0x38,0x38,0x20,0x46,0x41,0x53,0x41,0x2E,0x0D,0x0D,0x43,0x6F,0x6D,0x70,0x75,
    0x74,0x65,0x72,0x20,0x70,0x72,0x6F,0x67,0x72,0x61,0x6D,0x20,0x28,0x43,0x29,
    0x20,0x31,0x39,0x38,0x38,0x20,0x49,0x6E,0x66,0x6F,0x63,0x6F,0x6D,0x2C,0x20,
    0x49,0x6E,0x63,0x2E,0x0D,0x0D,0x00
};
/* DS:0BE2, 43 B. */
static const u8 S_COPY4[] = {
    0x43,0x6F,0x6D,0x70,0x75,0x74,0x65,0x72,0x20,0x70,0x72,0x6F,0x67,0x72,0x61,
    0x6D,0x20,0x62,0x79,0x20,0x57,0x65,0x73,0x74,0x77,0x6F,0x6F,0x64,0x20,0x41,
    0x73,0x73,0x6F,0x63,0x69,0x61,0x74,0x65,0x73,0x2E,0x0D,0x0D,0x00
};
/* DS:0C0D, 44 B: "Is this your first time playing BattleTech?" */
static const u8 S_FIRST_TIME[] = {
    0x49,0x73,0x20,0x74,0x68,0x69,0x73,0x20,0x79,0x6F,0x75,0x72,0x20,0x66,0x69,
    0x72,0x73,0x74,0x20,0x74,0x69,0x6D,0x65,0x20,0x70,0x6C,0x61,0x79,0x69,0x6E,
    0x67,0x20,0x42,0x61,0x74,0x74,0x6C,0x65,0x54,0x65,0x63,0x68,0x3F,0x00
};
/* DS:0C39, 95 B: leading CR CR then the load-old-game question. */
static const u8 S_LOAD_OLD[] = {
    0x0D,0x0D,0x59,0x6F,0x75,0x20,0x63,0x61,0x6E,0x20,0x6C,0x6F,0x61,0x64,0x20,
    0x61,0x20,0x70,0x72,0x65,0x76,0x69,0x6F,0x75,0x73,0x6C,0x79,0x20,0x73,0x61,
    0x76,0x65,0x64,0x20,0x67,0x61,0x6D,0x65,0x2C,0x20,0x6F,0x72,0x20,0x73,0x74,
    0x61,0x72,0x74,0x20,0x61,0x20,0x6E,0x65,0x77,0x20,0x67,0x61,0x6D,0x65,0x2E,
    0x20,0x20,0x44,0x6F,0x20,0x79,0x6F,0x75,0x20,0x77,0x61,0x6E,0x74,0x20,0x74,
    0x6F,0x20,0x6C,0x6F,0x61,0x64,0x20,0x61,0x6E,0x20,0x6F,0x6C,0x64,0x20,0x67,
    0x61,0x6D,0x65,0x3F,0x00
};
/* DS:05C7, 46 B: Load Game:\rOne..Six\rCancel */
static const u8 S_LOAD_MENU[] = {
    0x4C,0x6F,0x61,0x64,0x20,0x47,0x61,0x6D,0x65,0x3A,0x0D,0x4F,0x6E,0x65,0x0D,
    0x54,0x77,0x6F,0x0D,0x54,0x68,0x72,0x65,0x65,0x0D,0x46,0x6F,0x75,0x72,0x0D,
    0x46,0x69,0x76,0x65,0x0D,0x53,0x69,0x78,0x0D,0x43,0x61,0x6E,0x63,0x65,0x6C,
    0x00
};

/* 2FE8:0x000 is the EGA attribute palette source used by 1F3D:0525 at
 * INFOCOM (0D27:01BB) and title (0800:46C8); real file offset 0x2B280
 * (Reko 2FE8 = link 0x27E8 + 0x800). 0x130/0x230 are NOT palettes: those
 * are 32-byte 2bpp->4bpp lookup tables passed to 207F:00D1 (which is a
 * no-op on EGA tB764!=0; corrected 2026-12-22). */
static const u8 PALETTE_000[16] = {
    0x00,0x00,0x02,0x03,0x04,0x09,0x06,0x07,
    0x08,0x01,0x0A,0x0B,0x0C,0x0D,0x0E,0x0F
};
static const u8 PALETTE_130[16] = {
    0x00,0x00,0x01,0x00,0x02,0x00,0x03,0x03,
    0x02,0x01,0x00,0x00,0x02,0x00,0x00,0x03
};
static const u8 PALETTE_230[16] = {
    0x00,0x00,0x00,0x00,0x02,0x02,0x00,0x00,
    0x00,0x00,0x00,0x01,0x00,0x00,0x03,0x03
};

/* 204B:0121 note table (octave 8 base), 12 words. */
static const u16 NOTE_HZ[12] = {
    4186,4435,4699,4978,5274,5588,5920,6272,6645,7040,7459,7902
};

/* 1F3D:070A boot descriptor ranges (0D27 loops; docs/engine/viewport.md
 * "Descriptor table contents"). 17 contiguous groups covering 0x00..0x177;
 * the pixel extraction is OPEN. */
static const StartupMechshapRange MECHSHAP_RANGES[STARTUP_MECHSHAP_RANGES] = {
    { 0x00, 0x0B, 3, 24 },
    { 0x0C, 0x0F, 3, 24 },
    { 0x10, 0x23, 1, 8 },
    { 0x24, 0x77, 1, 8 },
    { 0x78, 0x7B, 3, 24 },
    { 0x7C, 0x7D, 2, 14 },
    { 0x7E, 0x7F, 1, 8 },
    { 0x80, 0x81, 2, 16 },
    { 0x82, 0x91, 1, 8 },
    { 0x92, 0x9D, 3, 24 },
    { 0x9E, 0xA1, 3, 24 },
    { 0xA2, 0xA5, 3, 24 },
    { 0xA6, 0xB9, 1, 8 },
    { 0xBA, 0x10D, 1, 8 },
    { 0x10E, 0x121, 1, 8 },
    { 0x122, 0x175, 1, 8 },
    { 0x176, 0x177, 2, 11 }
};

/* ------------------------------------------------------------------ */
/* Small helpers                                                       */
/* ------------------------------------------------------------------ */

static u32 startup_fnv(const u8 *d, size_t n)
{
    u32 h = 0x811C9DC5u;
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= d[i];
        h *= 0x01000193u;
    }
    return h;
}

/* One whole-file read buffer (largest shipped CMP is BTTLTECH 28861 B). */
static u8 s_raw[65536];

static void startup_music_load(Startup *s);
static void startup_music_start(Startup *s);
static void startup_music_stop(Startup *s);

static int startup_read(const char *rel, size_t *len)
{
    return world_read_file(rel, s_raw, sizeof s_raw, len);
}

/* Original 1F3D:049D routing: format 1 -> 207F:22F8, any other format ->
 * 207F:2368 (render_icn_load is deliberately stricter and rejects fmt 0,
 * which MECHSHAP uses). Returns 1 on a valid length prefix. */
static int startup_decode_cmp(const u8 *raw, size_t len, u8 *nib)
{
    u16 plen;
    if (!raw || !nib || len < 3u)
        return 0;
    plen = (u16)(raw[0] | ((u16)raw[1] << 8));
    if ((size_t)plen > len - 2u)
        return 0;
    if (raw[2] == 0x01u) {
        (void)decode_row_major_22f8(raw + 3, plen, nib);
        return 1;
    }
    (void)decode_col_major_2368(raw + 3, plen, nib);
    return 1;
}

/* 1E56:0AE5 cell capture: `count` consecutive 8x8 cells from a 320x200
 * 4bpp image, row-major across 40 columns. Cell c at char (c%40,c/40):
 * 8 rows x 4 plane bytes, pixel bit 7-x, colour = plane bits (same layout as
 * assets.c border_cells_from_decoded, which is the 8-cell row-0 case). */
static void startup_extract_cells(const u8 *decoded, int count, u8 *cells)
{
    int cell, row, bit, plane;
    for (cell = 0; cell < count; cell++) {
        unsigned cx = (unsigned)cell % 40u;
        unsigned cy = (unsigned)cell / 40u;
        for (row = 0; row < 8; row++) {
            u8 row_bytes[4] = { 0, 0, 0, 0 };
            for (bit = 0; bit < 8; bit++) {
                unsigned x = cx * 8u + (unsigned)bit;
                unsigned y = cy * 8u + (unsigned)row;
                u8 packed = decoded[y * 160u + (x / 2u)];
                u8 color = (u8)((x & 1u) ? (packed & 0x0Fu) : (packed >> 4));
                for (plane = 0; plane < 4; plane++)
                    if (color & (u8)(1u << plane))
                        row_bytes[plane] |= (u8)(0x80u >> bit);
            }
            memcpy(cells + (size_t)cell * 32u + (size_t)row * 4u,
                   row_bytes, 4u);
        }
    }
}

static void startup_set_palette(Startup *s, u16 offset)
{
    const u8 *src;
    s->palette_offset = offset;
    if (offset == 0x000u)
        src = PALETTE_000;
    else if (offset == 0x130u)
        src = PALETTE_130;
    else if (offset == 0x230u)
        src = PALETTE_230;
    else {
        memset(s->palette_attrs, 0, sizeof s->palette_attrs);
        return;
    }
    memcpy(s->palette_attrs, src, sizeof s->palette_attrs);
}

/* ------------------------------------------------------------------ */
/* Music: WWOODBT.SIF -> PC-speaker events (204B:0298)                 */
/* ------------------------------------------------------------------ */

int startup_note_hz(u8 note)
{
    unsigned octave, semi, base, period, divisor, hz;
    if (note & 0x80u)
        return 0;                    /* rest (original PIT divisor 0x000E) */
    octave = (unsigned)note / 12u;
    semi = (unsigned)note % 12u;
    if (octave > 8u)
        return 0;                    /* original shift wraps modulo 32 */
    base = NOTE_HZ[semi];
    period = STARTUP_PIT_HZ / base;  /* 204B:00CF: 1193182 / base freq */
    if (period == 0u)
        return 0;
    divisor = period << (8u - octave); /* 204B:0139 shl dx,(8-octave) */
    if (divisor == 0u)
        return 0;
    hz = STARTUP_PIT_HZ / divisor;
    return hz > 0xFFFFu ? 0xFFFF : (int)hz;
}

int startup_sif_parse(const u8 *data, size_t len, u8 *events, int cap)
{
    size_t i = 0;
    int n = 0;
    if (!data || !events || cap <= 0)
        return 0;
    while (i < len && n < cap) {
        u8 al = data[i++];
        if (al == 0u) {
            if (i >= len)
                break;
            al = data[i++];
            if (al == 0u)
                break;               /* end of tune */
        }
        events[n++] = al;
    }
    return n;
}

int startup_sif_tones(const u8 *events, int count, StartupTone *tones, int cap)
{
    int i, n = 0;
    unsigned long long us = (unsigned long long)STARTUP_EVENT_US;
    unsigned ms = (unsigned)((us + 500ull) / 1000ull); /* 13.728 -> 14 ms */
    if (!events || !tones)
        return 0;
    for (i = 0; i < count && n < cap; i++) {
        tones[n].hz = (u16)startup_note_hz(events[i]);
        tones[n].ms = (u16)ms;
        tones[n].us = (u32)us;
        n++;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Asset setup                                                         */
/* ------------------------------------------------------------------ */

static int startup_load_info_com(Startup *s)
{
    size_t len = 0;
    u8 nib[ASSET_FULL];
    if (!startup_read("original/cmp/INFOCOM.CMP", &len) ||
        !startup_decode_cmp(s_raw, len, nib)) {
        s->missing_assets++;
        return 0;
    }
    scene_unpack(nib, s->info_com_px);
    /* 0D27:01BB: 1F3D:0525(0, 2FE8) on adapter 2 (0x10 only adapter 3). */
    startup_set_palette(s, 0x000);
    return 1;
}

static int startup_load_title(Startup *s)
{
    size_t len = 0;
    u8 nib[ASSET_FULL];
    if (!startup_read("original/cmp/BTTITLE.CMP", &len) ||
        !render_icn_load(s_raw, len, nib)) {
        s->missing_assets++;
        return 0;
    }
    scene_unpack(nib, s->title_px);
    return 1;
}

static void startup_load_border(Startup *s)
{
    size_t len = 0;
    u8 nib[ASSET_FULL];
    if (!startup_read("original/cmp/BTBORDER.CMP", &len) ||
        !render_icn_load(s_raw, len, nib)) {
        s->missing_assets++;
        return;
    }
    border_cells_from_decoded(nib, s->border_cells);
}

static void startup_load_tinyland(Startup *s)
{
    size_t len = 0;
    u8 nib[ASSET_FULL];
    if (!startup_read("original/cmp/TINYLAND.CMP", &len) ||
        !render_icn_load(s_raw, len, nib)) {
        s->missing_assets++;
        return;
    }
    startup_extract_cells(nib, 0x42, s->tinyland_cells);
}

static void startup_load_mechshap(Startup *s)
{
    size_t len = 0;
    u8 nib[ASSET_FULL];
    int i;
    if (!startup_read("original/cmp/MECHSHAP.CMP", &len) ||
        !startup_decode_cmp(s_raw, len, nib)) {
        s->missing_assets++;
        return;
    }
    /* Descriptor metadata only (070A/0931 extraction OPEN). */
    s->mechshap_ranges = STARTUP_MECHSHAP_RANGES;
    s->mechshap_ids = 0;
    for (i = 0; i < STARTUP_MECHSHAP_RANGES; i++) {
        s->mechshap[i] = MECHSHAP_RANGES[i];
        s->mechshap_ids += (u32)(MECHSHAP_RANGES[i].id_last -
                                MECHSHAP_RANGES[i].id_first + 1u);
    }
}

static void startup_load_animate(Startup *s)
{
    size_t len = 0;
    if (!startup_read("original/icn/ANIMATE.ICN", &len) ||
        !render_icn_load(s_raw, len, s->animate)) {
        s->missing_assets++;
        return;
    }
    s->animate_fnv = startup_fnv(s->animate, ASSET_FULL);
}

static void startup_load_bttltech(Startup *s)
{
    size_t len = 0;
    u8 nib[ASSET_FULL];
    if (!startup_read("original/icn/BTTLTECH.ICN", &len) ||
        !render_icn_load(s_raw, len, nib)) {
        s->missing_assets++;
        return;
    }
    s->a400_nib_fnv = startup_fnv(nib, ASSET_FULL);
    memset(s->a400, 0, sizeof s->a400);
    render_expand_0260(nib, s->a400);
}

/* Step B: BTTITLE full screen + border/tinyland/mechshap + atlas + dither. */
static void startup_title_setup(Startup *s)
{
    (void)startup_load_title(s);
    (void)startup_load_border(s);
    (void)startup_load_tinyland(s);
    (void)startup_load_mechshap(s);
    (void)startup_load_animate(s);
    (void)startup_load_bttltech(s);
    /* 0800:50C8: 256-byte dither fill from the shared roller. */
    (void)loop_new_game_dither(s->gs, &s->rt);
    /* 50F3..: 207F:00D1(0x130,2FE8) is a CGA lookup table (no-op on EGA);
     * EGA palette stays 2FE8:0 from 46A7, [4FBC]=0 then 1, 0800:320B. */
    startup_set_palette(s, 0x000);
    s->gs->w4FBC = 0;
    s->gs->w4FBC = 1;
    startup_music_load(s);
    startup_music_start(s);
    s->phase = STARTUP_PHASE_MUSIC_WAIT;
}

static void startup_music_load(Startup *s)
{
    size_t len = 0;
    if (s->sif_len > 0)
        return;
    if (!startup_read("original/other/WWOODBT.SIF", &len) || len == 0) {
        s->missing_assets++;
        s->sif_len = 0;
        s->sif_events = 0;
        return;
    }
    if (len > sizeof s->sif)
        len = sizeof s->sif;
    memcpy(s->sif, s_raw, len);
    s->sif_len = (int)len;
    /* In-place compaction is safe: every event consumes at least one input
     * byte, so the write index is always behind the read index. */
    s->sif_events = startup_sif_parse(s->sif, len, s->sif,
                                     STARTUP_SIF_MAX_EVENTS);
    s->tone_count = startup_sif_tones(s->sif, s->sif_events, s->tones,
                                     STARTUP_MAX_TONES);
}

static void startup_music_start(Startup *s)
{
    s->music_event = 0;
    s->music_acc_us = 0;
    s->music_active = s->sif_events > 0;
    s->music_starts++;
    if (s->music_cb && s->tone_count > 0)
        s->music_cb(s->music_user, s->tones, s->tone_count);
}

static void startup_music_stop(Startup *s)
{
    if (!s->music_active)
        return;
    s->music_active = 0;
    s->music_stops++;
    if (s->music_stop_cb)
        s->music_stop_cb(s->music_user);
}

/* ------------------------------------------------------------------ */
/* Text/prompt setup                                                   */
/* ------------------------------------------------------------------ */

static void startup_prompt_first(Startup *s)
{
    (void)text_window_select(&s->table, &s->win, STARTUP_WINDOW_PROMPT);
    text_window_clear(&s->win);
    (void)text_frame_draw(&s->table, &s->win, 0);
    (void)text_03f5(&s->win, S_COPY1);
    (void)text_03f5(&s->win, S_COPY2);
    (void)text_03f5(&s->win, S_COPY3);
    (void)text_03f5(&s->win, S_COPY4);
    (void)text_03f5(&s->win, S_FIRST_TIME);
    s->first_text_cur_x = s->win.cur_x;
    s->first_text_cur_y = s->win.cur_y;
    (void)text_yesno_begin(&s->win, 1, &s->yn);
    s->phase = STARTUP_PHASE_PROMPT_FIRST;
}

static void startup_prompt_load(Startup *s)
{
    (void)text_03f5(&s->win, S_LOAD_OLD);
    s->load_text_cur_x = s->win.cur_x;
    s->load_text_cur_y = s->win.cur_y;
    (void)text_yesno_begin(&s->win, 1, &s->yn);
    s->phase = STARTUP_PHASE_PROMPT_LOAD;
}

static void startup_load_menu_enter(Startup *s)
{
    (void)text_window_select(&s->table, &s->win, STARTUP_WINDOW_LOAD);
    text_window_clear(&s->win);
    (void)text_03f5(&s->win, S_LOAD_MENU);
    (void)text_menu_begin(&s->table, &s->win, STARTUP_LOAD_MENU_ID, &s->menu);
    s->phase = STARTUP_PHASE_LOAD_MENU;
}

/* ------------------------------------------------------------------ */
/* New game / O15                                                      */
/* ------------------------------------------------------------------ */

static void startup_begin_new_game(Startup *s)
{
    u16 draw = 0;
    if (!s->anm_started) {
        /* 0000 entry / 48B7 starts a fresh ANM pass on the screen 4DC7/32B3
         * left: the O15 clip draws only window 4 (8,8 88x88), so the prompt
         * text and the left panel stay visible (map_mcp/title_key captures).
         * Repaint the panel from the live state (idempotent after 4DC7) and
         * keep window 4 persistent state in sync. */
        if (s->gs != NULL && s->bs != NULL)
            (void)loop_world_panel_draw(s->gs, s->bs, 1);
        loop_world_panel_clear_o15();
        (void)loop_new_game_entry_draw(s->gs, &s->rt, &draw);
        s->o15_loaded = anm_load_index(&s->o15, 15, s->anm_buf,
                                       sizeof s->anm_buf);
        if (!s->o15_loaded) {
            s->missing_assets++;
        } else if (anm_player_start(&s->anm, &s->o15, 15, 0, draw, 3)) {
            s->anm_started = 1;
        }
        /* index 0x0F forces the gate open (0800:492B/493D); a failed start
         * is a presentation gap only, the draw is already consumed. */
    }
    s->phase = STARTUP_PHASE_NEW_GAME;
}

static void startup_finish(Startup *s)
{
    /* 51E0: after 0000(0) returns, [5402]:458C is cleared (the C hand-off
     * boundary is O15's end; loop_run continues the 0000 body). Mirror the
     * clear into the loop's staged demo/replay word as well. */
    s->gate_458c = 0;
    loop_set_quiz_ui_flags(0, 0);
    /* 0800:4A85..4AA2 (mode 0 tail): 1E56:0281(4) + 1E56:0388 clear the
     * O15 window-4 interior. The last frame stays visible in g_fb until the
     * main loop repaints the panel. */
    loop_world_panel_clear_o15();
    s->phase = STARTUP_PHASE_DONE;
}

/* ------------------------------------------------------------------ */
/* Key branch 0800:5126                                                */
/* ------------------------------------------------------------------ */

static int startup_ensure_map(Startup *s)
{
    static u8 screen_save[SCREEN_N];
    int ok;
    if (s->map)
        return 1;
    /* HARNESS: loop_world_load clears the visible screen through window 0
     * (a --world-session convenience). The original 0800:2DA8 composes the
     * offscreen AC00 page and never clears the visible A000 title/prompt
     * image, so preserve g_fb across the load. */
    memcpy(screen_save, g_fb, SCREEN_N);
    ok = loop_world_load("MAP1");
    memcpy(g_fb, screen_save, SCREEN_N);
    if (!ok)
        return 0;
    s->map = loop_world_map();
    return 1;
}

static void startup_key_branch(Startup *s, int have_key)
{
    /* 5384:3938 = 0 (demo/replay flag cleared); 458C is the prompt gate. */
    loop_set_quiz_ui_flags(0, (int)s->gate_458c);
    if (!have_key) {
        /* 0800:51F9 attract path. DEMOFILE replay is HARNESS/OPEN: redraw
         * the title and restart the music (the original demo loops back
         * through 46A7/476D when 0000(1) returns). */
        s->attract_count++;
        s->phase = STARTUP_PHASE_ATTRACT;
        return;
    }
    s->keys_drained++;                 /* 0800:2A2B */
    if (!startup_ensure_map(s)) {
        s->phase = STARTUP_PHASE_ERROR;
        return;
    }
    (void)loop_new_game_restart(s->gs, s->bs, &s->rt);
    (void)loop_new_game_map(s->gs, s->bs, s->map, &s->rt);
    /* 0800:4FB6..4FC5: 207F:1FBE clears the visible screen, 0800:4CAC(1)
     * draws the left EGA panel, then 1E56:0388 clears window 4. */
    render_clear(0);
    (void)loop_world_panel_draw(s->gs, s->bs, 1);
    loop_world_panel_clear_o15();
    if (s->gate_458c != 0) {            /* 0D27 gate: skip prompts */
        startup_begin_new_game(s);
        return;
    }
    startup_prompt_first(s);
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */

int startup_init(Startup *s, GameState *gs, BldState *bs)
{
    if (!s || !gs || !bs)
        return 0;
    memset(s, 0, sizeof *s);
    s->gs = gs;
    s->bs = bs;
    s->load_choice = -1;
    s->info_com_left = STARTUP_INFOCOM_RETRACES;
    s->palette_offset = 0;
    text_descriptors_defaults(&s->table);
    if (!loop_new_game_seed(gs, bs))
        return 0;
    memset(&s->rt, 0, sizeof s->rt);
    (void)startup_load_info_com(s);
    s->phase = STARTUP_PHASE_INFOCOM;
    return 1;
}

void startup_set_map(Startup *s, const WorldMap *m)
{
    if (s)
        s->map = m;
}

void startup_set_gate_458c(Startup *s, u16 value)
{
    if (s)
        s->gate_458c = value;
}

void startup_set_load_cb(Startup *s, StartupLoadCb cb, void *user)
{
    if (s) {
        s->load_cb = cb;
        s->load_user = user;
    }
}

void startup_set_music_cb(Startup *s, StartupMusicCb start,
                          StartupMusicStopCb stop, void *user)
{
    if (s) {
        s->music_cb = start;
        s->music_stop_cb = stop;
        s->music_user = user;
    }
}

StartupPhase startup_phase(const Startup *s)
{
    return s ? s->phase : STARTUP_PHASE_ERROR;
}

const char *startup_phase_name(StartupPhase p)
{
    switch (p) {
    case STARTUP_PHASE_INFOCOM:      return "INFOCOM";
    case STARTUP_PHASE_TITLE_SETUP:   return "TITLE_SETUP";
    case STARTUP_PHASE_MUSIC_WAIT:    return "MUSIC_WAIT";
    case STARTUP_PHASE_PROMPT_FIRST:  return "PROMPT_FIRST";
    case STARTUP_PHASE_PROMPT_LOAD:   return "PROMPT_LOAD";
    case STARTUP_PHASE_LOAD_MENU:     return "LOAD_MENU";
    case STARTUP_PHASE_NEW_GAME:     return "NEW_GAME";
    case STARTUP_PHASE_ATTRACT:      return "ATTRACT";
    case STARTUP_PHASE_DONE:         return "DONE";
    case STARTUP_PHASE_ERROR:        return "ERROR";
    }
    return "?";
}

int startup_done(const Startup *s)
{
    return s && (s->phase == STARTUP_PHASE_DONE ||
                 s->phase == STARTUP_PHASE_ERROR);
}

int startup_info_com_wait(int *remaining, int retraces, int key)
{
    if (!remaining)
        return 1;
    if (key) {
        *remaining = 0;
        return 1;
    }
    if (retraces > 0) {
        if (retraces >= *remaining)
            *remaining = 0;
        else
            *remaining -= retraces;
    }
    return *remaining <= 0;
}

int startup_key(Startup *s, int key)
{
    if (!s || key == KEY_NONE)
        return 0;
    switch (s->phase) {
    case STARTUP_PHASE_INFOCOM:
        /* 0D27:0202 key cuts the 700-retrace wait short; 0211 drains. */
        s->info_com_left = 0;
        s->keys_drained++;
        startup_title_setup(s);
        return 1;
    case STARTUP_PHASE_ATTRACT:
    case STARTUP_PHASE_MUSIC_WAIT:
        /* 0800:487D/488D: key stops the music, then 5126 sees it. */
        startup_music_stop(s);
        s->key_pending = 1;
        startup_key_branch(s, 1);
        return 1;
    case STARTUP_PHASE_PROMPT_FIRST: {
        int r = text_yesno_step(&s->win, &s->yn, key);
        if (r == 1) {
            if (s->yn.returned)
                startup_begin_new_game(s);
            else
                startup_prompt_load(s);
        }
        return 1;
    }
    case STARTUP_PHASE_PROMPT_LOAD: {
        int r = text_yesno_step(&s->win, &s->yn, key);
        if (r == 1) {
            if (s->yn.returned)
                startup_load_menu_enter(s);
            else
                startup_begin_new_game(s);
        }
        return 1;
    }
    case STARTUP_PHASE_LOAD_MENU: {
        int r = text_menu_step(&s->table, &s->win, &s->menu, key);
        if (r == 1) {
            int sel = (int)s->menu.returned;
            s->load_choice = sel;
            if (sel == 6) {
                s->cancel_tail++;   /* 0800:35AD */
                startup_begin_new_game(s);
            } else {
                s->load_attempts++;
                s->load_handled = s->load_cb
                    ? s->load_cb(s->load_user, sel) : 0;
                if (s->load_handled) {
                    s->loaded_from_save = 1;
                    startup_begin_new_game(s);
                } else {
                    /* Not handled: keep the menu (no fake load). Erase the
                     * confirmed bar, then reopen at the stored selection. */
                    text_menu_draw_bar(&s->win, &s->menu.rec,
                                       s->menu.selection);
                    (void)text_menu_begin(&s->table, &s->win,
                                          STARTUP_LOAD_MENU_ID, &s->menu);
                }
            }
        }
        return 1;
    }
    case STARTUP_PHASE_NEW_GAME:
    case STARTUP_PHASE_DONE:
    case STARTUP_PHASE_ERROR:
    case STARTUP_PHASE_TITLE_SETUP:
    default:
        return 0;
    }
}

void startup_tick(Startup *s, int retraces)
{
    if (!s || retraces <= 0)
        return;
    switch (s->phase) {
    case STARTUP_PHASE_INFOCOM:
        if (startup_info_com_wait(&s->info_com_left, retraces, 0)) {
            s->keys_drained++;
            startup_title_setup(s);
        }
        return;
    case STARTUP_PHASE_MUSIC_WAIT: {
        unsigned long long step =
            (unsigned long long)STARTUP_EVENT_US;
        if (s->sif_events <= 0)
            return;             /* missing SIF: wait for a key (safe) */
        s->music_acc_us += (unsigned long long)retraces * STARTUP_RETRACE_US;
        while (s->music_acc_us >= step &&
               s->music_event < s->sif_events) {
            s->music_acc_us -= step;
            s->music_event++;
        }
        if (s->music_event >= s->sif_events) {
            startup_music_stop(s);
            startup_key_branch(s, 0);
        }
        return;
    }
    case STARTUP_PHASE_ATTRACT:
        /* Loop back through 46A7/476D: title stays on screen, music from
         * the top. */
        s->phase = STARTUP_PHASE_MUSIC_WAIT;
        startup_music_start(s);
        return;
    case STARTUP_PHASE_NEW_GAME: {
        int k;
        if (!s->anm_started) {
            startup_finish(s);
            return;
        }
        for (k = 0; k < retraces; k++) {
            AnmTick t = anm_player_tick(&s->anm);
            s->anm_retraces++;
            s->anm_frames += t.frames_ready;
            if (t.done) {
                startup_finish(s);
                return;
            }
        }
        return;
    }
    default:
        return;
    }
}

void startup_present(Startup *s)
{
    if (!s)
        return;
    switch (s->phase) {
    case STARTUP_PHASE_INFOCOM:
        memcpy(g_fb, s->info_com_px, SCREEN_N);
        return;
    case STARTUP_PHASE_TITLE_SETUP:
    case STARTUP_PHASE_MUSIC_WAIT:
    case STARTUP_PHASE_ATTRACT:
        memcpy(g_fb, s->title_px, SCREEN_N);
        return;
    case STARTUP_PHASE_NEW_GAME:
        if (s->anm_started) {
            (void)anm_player_draw(&s->anm, g_fb, SCREEN_W, SCREEN_H);
            /* Window 4 holds the current O15 frame until the 48B7 tail
             * clears it; keep the panel state in sync so a repaint shows
             * the same pixels. */
            if (s->anm.have_frame)
                (void)loop_world_panel_set_o15(s->anm.display);
        }
        return;
    case STARTUP_PHASE_DONE:
        /* Keep the last O15 frame on screen for a final dump/screenshot. */
        if (s->anm_started)
            (void)anm_player_draw(&s->anm, g_fb, SCREEN_W, SCREEN_H);
        return;
    default:
        return;   /* text phases draw on their key events */
    }
}

const GameState *startup_game(const Startup *s)
{
    return s ? s->gs : NULL;
}

const BldState *startup_bld(const Startup *s)
{
    return s ? s->bs : NULL;
}

const LoopWorldRuntime *startup_runtime(const Startup *s)
{
    return s ? &s->rt : NULL;
}

const u8 *startup_palette_attrs(const Startup *s)
{
    return s ? s->palette_attrs : NULL;
}

int startup_palette_source(u16 offset, u8 out[16])
{
    const u8 *src;
    if (!out)
        return 0;
    if (offset == 0x000u)
        src = PALETTE_000;
    else if (offset == 0x130u)
        src = PALETTE_130;
    else if (offset == 0x230u)
        src = PALETTE_230;
    else
        return 0;
    memcpy(out, src, 16);
    return 1;
}

void startup_palette_map(const u8 attrs[16], u8 map[16])
{
    int i;
    if (!attrs || !map)
        return;
    for (i = 0; i < 16; i++) {
        u8 a = attrs[i];
        /* HARNESS DAC fold: the attribute register value selects a DAC entry;
         * the default EGA DAC is not captured, so keep the base colour and
         * fold the intensity bit into the 16-colour table. U-START-4 OPEN. */
        map[i] = (u8)((a & 0x0Fu) | ((a & 0x10u) ? 0x08u : 0x00u));
    }
}
