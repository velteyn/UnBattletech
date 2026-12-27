/* BattleTech CHI C recreation - M2.3a world-map left EGA panel.
 * Ports 0800:4CAC/4AA6/4BC1, 1631:1FDF and the 1F3D:031C/01FB primitives;
 * see world_panel.h for the verified layout and provenance. */
#include "world_panel.h"

#include <string.h>

#include "font.h"
#include "render.h"

/* DS:0x0ACA "BDC" (EXE file 0x3AC7A), printed by 0800:4CDA at (9,13) fg 15
 * bg 0 through 1F3D:00D5. */
static const u8 S_BDC[4] = { 'B', 'D', 'C', 0x00 };

/* DS:0x32DA (EXE file 0x3D48A): 06 0F "C-Bills:" 0D 00 - set fg 15, print,
 * newline. 1631:1FDF feeds it to 1E56:03F5 from window-3 cursor (0,9). */
static const u8 S_BILLS[12] = {
    0x06, 0x0F, 'C', '-', 'B', 'i', 'l', 'l', 's', ':', 0x0D, 0x00
};

/* DS:0x1CA far-pointer table targets (EXE file 0x3A37A entries ->
 * 0x3A262.. strings at DS:0xB2..0xEC). Only ids 0..10 are decoded; the
 * runtime-only entries past 10 (segment 0x27E8 region) are OPEN. */
static const char *const PILOT_NAMES[11] = {
    "Jason", "Rex", "Edward", "Russ", "Rick", "Zeke", "Possum", "Marco",
    "Rusty", "Hunter", "Hawk"
};

void world_panel_init(WorldPanel *p)
{
    if (!p)
        return;
    memset(p, 0, sizeof *p);
}

void world_panel_set_win4_pixels(WorldPanel *p,
                                 const u8 px[ANM_FRAME_W * ANM_FRAME_H])
{
    if (!p || !px)
        return;
    memcpy(p->win4, px, sizeof p->win4);
    p->win4_valid = 1;
}

void world_panel_set_o15_frame(WorldPanel *p, const u8 frame[ANM_FRAME_BYTES])
{
    if (!p || !frame)
        return;
    anm_frame_pixels(frame, p->win4);
    p->win4_valid = 1;
}

void world_panel_clear_win4(WorldPanel *p)
{
    if (!p)
        return;
    memset(p->win4, 0, sizeof p->win4);
    p->win4_valid = 0;
    p->win4_cx = 0;
    p->win4_cy = 0;
}

/* --- window-4 direction label (0800:00B3..00E3 / 1E56:03F5) ------------ */
#define WP_WIN4_W 11
#define WP_WIN4_H 11
#define WP_WIN4_PXW (WP_WIN4_W * 8)
#define WP_WIN4_PXH (WP_WIN4_H * 8)

static void wp_win4_cell(WorldPanel *p, int col, int row, u8 ch,
                         u8 fg, u8 bg)
{
    u16 off;
    int gy, gx;
    if (!p || col < 0 || row < 0 || col >= WP_WIN4_W || row >= WP_WIN4_H)
        return;
    off = font_glyph_off(ch);
    for (gy = 0; gy < 8; gy++) {
        u8 bits = font_table[off + (u16)gy];
        int py = (row * 8 + gy) * WP_WIN4_PXW + col * 8;
        for (gx = 0; gx < 8; gx++) {
            u8 bit = (u8)(bits & 0x80u);
            bits = (u8)(bits << 1);
            p->win4[(size_t)py + (size_t)gx] = bit ? fg : bg;
        }
    }
}

static void wp_win4_scroll_up(WorldPanel *p)
{
    size_t row = WP_WIN4_PXW;
    size_t keep = (size_t)(WP_WIN4_PXH - 8) * row;
    memmove(p->win4, p->win4 + 8u * row, keep);
    memset(p->win4 + keep, 0, 8u * row);
}

/* 1E56:07CB non-scroll/scroll line draw inside the 88x88 window-4 cell. */
static void wp_win4_line(WorldPanel *p, const char *line, size_t len,
                         int linefeed)
{
    u8 fg = 0x0F, bg = 0x00;
    if (p->win4_cy < WP_WIN4_H) {
        size_t i;
        for (i = 0; i < len && (int)p->win4_cx + (int)i < WP_WIN4_W; i++)
            wp_win4_cell(p, (int)p->win4_cx + (int)i, (int)p->win4_cy,
                         (u8)line[i], fg, bg);
        if (linefeed) {
            p->win4_cx = 0;
            p->win4_cy++;
        } else {
            p->win4_cx = (u16)(p->win4_cx + len);
            if (p->win4_cx >= WP_WIN4_W) {
                p->win4_cx = 0;
                p->win4_cy++;
            }
        }
    } else {
        char pad[WP_WIN4_W];
        size_t i;
        for (i = 0; i < WP_WIN4_W; i++)
            pad[i] = (i < len) ? line[i] : ' ';
        wp_win4_scroll_up(p);
        for (i = 0; i < WP_WIN4_W; i++)
            wp_win4_cell(p, (int)i, WP_WIN4_H - 1, (u8)pad[i], fg, bg);
        if (linefeed) {
            p->win4_cx = 0;
            p->win4_cy++;
        } else {
            p->win4_cx = (u16)(p->win4_cx + len);
            p->win4_cy = WP_WIN4_H - 1;
            if (p->win4_cx >= WP_WIN4_W) {
                p->win4_cx = 0;
                p->win4_cy++;
            }
        }
    }
}

int world_panel_print_direction(WorldPanel *p, const char *label)
{
    char chunk[32], line[64];
    size_t clen = 0, llen = 0, pos = 0;
    u16 line_col;
    if (!p || !label)
        return 0;
    if (!p->win4_valid) {
        memset(p->win4, 0, sizeof p->win4);
        p->win4_cx = 0;
        p->win4_cy = 0;
        p->win4_valid = 1;
    }
    chunk[0] = '\0';
    line[0] = '\0';
    line_col = p->win4_cx;
    while (label[pos] != '\0') {
        u8 c = (u8)label[pos++];
        if (c == 0x0Du) {
            if (line_col + clen <= WP_WIN4_W) {
                if (llen + clen >= sizeof line)
                    return 0;
                memcpy(line + llen, chunk, clen);
                llen += clen;
                line[llen] = '\0';
                wp_win4_line(p, line, llen, 1);
                llen = 0;
                line[0] = '\0';
            } else {
                wp_win4_line(p, line, llen, 1);
                llen = 0;
                line[0] = '\0';
                wp_win4_line(p, chunk, clen, 1);
            }
            clen = 0;
            chunk[0] = '\0';
            line_col = 0;
            continue;
        }
        if (clen + 1 >= sizeof chunk)
            return 0;
        chunk[clen++] = (char)c;
        chunk[clen] = '\0';
    }
    if (clen != 0 || llen != 0) {
        if (line_col + clen <= WP_WIN4_W) {
            if (llen + clen >= sizeof line)
                return 0;
            memcpy(line + llen, chunk, clen);
            llen += clen;
            line[llen] = '\0';
            wp_win4_line(p, line, llen, 0);
        } else {
            wp_win4_line(p, line, llen, 1);
            wp_win4_line(p, chunk, clen, 0);
            line_col = 0;
        }
    }
    (void)line_col;
    return 1;
}

/* ------------------------------------------------------------------ */
/* 1F3D:01FB / 1F3D:031C primitive models                              */
/* ------------------------------------------------------------------ */

void world_panel_fill_rect(u8 *fb, int fb_w, int fb_h,
                           int x1, int y1, int x2, int y2, u8 color)
{
    int y;
    if (!fb || fb_w <= 0 || fb_h <= 0)
        return;
    if (y2 < y1)
        return;                 /* 1F3D:0220: jl exit when y2 < y1 */
    if (x2 < x1)
        return;                 /* no panel caller; C safety vs 03EB quirk */
    if (x1 < 0)
        x1 = 0;
    if (x2 >= fb_w)
        x2 = fb_w - 1;
    if (y1 < 0)
        y1 = 0;
    if (y2 >= fb_h)
        y2 = fb_h - 1;
    if (x1 > x2 || y1 > y2)
        return;
    for (y = y1; y <= y2; y++) {
        memset(fb + (size_t)y * (size_t)fb_w + (size_t)x1, color,
               (size_t)(x2 - x1 + 1));
    }
}

void world_panel_outline_rect(u8 *fb, int fb_w, int fb_h,
                              int x1, int y1, int x2, int y2, u8 color)
{
    int t;
    if (!fb || fb_w <= 0 || fb_h <= 0)
        return;
    /* 1F3D:031C: normalize each pair (min/max), then clamp 0..0x13F/0..0xC7. */
    if (x2 < x1) { t = x1; x1 = x2; x2 = t; }
    if (y2 < y1) { t = y1; y1 = y2; y2 = t; }
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 < 0) x2 = 0;
    if (y2 < 0) y2 = 0;
    if (x1 > 0x13F) x1 = 0x13F;
    if (x2 > 0x13F) x2 = 0x13F;
    if (y1 > 0xC7) y1 = 0xC7;
    if (y2 > 0xC7) y2 = 0xC7;
    if (x1 >= fb_w) x1 = fb_w - 1;
    if (x2 >= fb_w) x2 = fb_w - 1;
    if (y1 >= fb_h) y1 = fb_h - 1;
    if (y2 >= fb_h) y2 = fb_h - 1;
    if (x1 > x2 || y1 > y2)
        return;
    if (x1 == x2) {             /* vertical line (207F:05D0) */
        int y;
        for (y = y1; y <= y2; y++)
            fb[(size_t)y * (size_t)fb_w + (size_t)x1] = color;
    } else if (y1 == y2) {      /* horizontal line (1F3D:03EB) */
        memset(fb + (size_t)y1 * (size_t)fb_w + (size_t)x1, color,
               (size_t)(x2 - x1 + 1));
    }
    /* Both pairs differ: 1F3D:031C draws nothing (one edge per call). */
}

/* ------------------------------------------------------------------ */
/* 0800:4BC1 / 0800:4AA6                                              */
/* ------------------------------------------------------------------ */

void world_panel_draw_bar(u8 *fb, int fb_w, int fb_h, int value,
                          int col, int y, u16 adapter)
{
    int x = col << 3;          /* 0800:4BC1 shl [bp+8],3 */
    int v = 0x0C - value;       /* 0800:4BC5: ax = 0Ch - value */
    u8 outline = (adapter == 0) ? 0x03 : 0x0E;
    u8 fill = (adapter == 0) ? 0x01 : 0x0A;
    world_panel_outline_rect(fb, fb_w, fb_h, x + 1, y, x + 5, y, outline);
    world_panel_outline_rect(fb, fb_w, fb_h, x, y + 1, x, y + 0x0D, outline);
    world_panel_outline_rect(fb, fb_w, fb_h, x + 6, y + 1, x + 6, y + 0x0D,
                             outline);
    world_panel_outline_rect(fb, fb_w, fb_h, x + 1, y + 0x0E, x + 5, y + 0x0E,
                             outline);
    world_panel_fill_rect(fb, fb_w, fb_h, x + 2, y + v + 2, x + 4, y + 0x0D,
                          fill);
}

void world_panel_draw_unit(const BldState *bs, int slot, int row, u16 adapter)
{
    const u8 *rec;
    const char *name;
    int id, armour, y, q, d;
    if (!bs || slot < 0 || slot >= (int)BLD_ACTIVE_UNITS)
        return;
    rec = bs->units + (size_t)slot * BLD_UNIT_STRIDE;
    /* 0800:4AA6: pilot id = (s8)C614[slot]; name from DS:0x1CA[id]. */
    id = (int)(s8)rec[0];
    name = world_panel_pilot_name(id);
    if (name != NULL)
        (void)font_draw_00d5(1, (u16)row, 0x0F, 0x00,
                             (const u8 *)name, strlen(name));
    y = row << 3;              /* 0800:4ABF shl [bp+8],3 */
    armour = (int)(s8)rec[1];  /* C615 */
    world_panel_draw_bar(g_fb, SCREEN_W, SCREEN_H, armour, 9, y, adapter);
    /* 0800:4AEB..4B7E damage overlay: q = (s8)C623 / 10 (min 1);
     * d = armour - q; when d != 0 fill x 74..76 from
     * y - armour + 14 with height d (colour 4 / CGA 2). */
    q = (int)(s8)rec[0x0F] / 10;
    if (q == 0)
        q = 1;
    d = armour - q;
    if (d != 0) {
        u8 c = (adapter == 0) ? 0x02 : 0x04;
        int ytop = y - armour + 14;
        world_panel_fill_rect(g_fb, SCREEN_W, SCREEN_H, 0x4A, ytop, 0x4C,
                              ytop + d, c);
    }
    world_panel_draw_bar(g_fb, SCREEN_W, SCREEN_H, (int)(s8)rec[2], 0x0A, y,
                         adapter);   /* C616 */
    world_panel_draw_bar(g_fb, SCREEN_W, SCREEN_H, (int)(s8)rec[3], 0x0B, y,
                         adapter);   /* C617 */
}

/* ------------------------------------------------------------------ */
/* 1631:1FDF / 207F:3BD2                                              */
/* ------------------------------------------------------------------ */

int world_panel_format_credits(u32 value, char out[WORLD_PANEL_CREDIT_CAP])
{
    char rev[12];
    int n = 0, o = 0;
    u32 v = value;
    int neg = ((s32)value < 0);
    if (!out)
        return 0;
    if (neg)
        v = 0u - value;          /* 207F:3C27: neg bx; adc dx,0; neg dx
                                  * (unsigned two's complement: INT_MIN safe) */
    do {
        rev[n++] = (char)('0' + (int)(v % 10u));
        v /= 10u;
    } while (v != 0 && n < (int)sizeof rev);
    if (neg)
        out[o++] = '-';
    while (n > 0 && o < WORLD_PANEL_CREDIT_CAP - 1)
        out[o++] = rev[--n];
    while (o < WORLD_PANEL_CREDIT_WIDTH && o < WORLD_PANEL_CREDIT_CAP - 1)
        out[o++] = ' ';
    out[o] = '\0';
    return o;
}

const char *world_panel_pilot_name(int id)
{
    if (id < 0 || id >= (int)(sizeof PILOT_NAMES / sizeof PILOT_NAMES[0]))
        return NULL;
    return PILOT_NAMES[id];
}

/* ------------------------------------------------------------------ */
/* 0800:4CAC                                                          */
/* ------------------------------------------------------------------ */

int world_panel_draw(WorldPanel *p, const GameState *g, const BldState *bs,
                     int clear)
{
    TextWindowTable table;
    TextWindow win;
    u16 adapter;
    int i, slot, x, y;

    if (!p || !g)
        return 0;
    adapter = g->w4FBA;
    text_descriptors_defaults(&table);

    /* 0800:4CB2: 1E56:0281(3); 1E56:0004(3); if arg: 1E56:0388. */
    if (!text_window_select(&table, &win, WORLD_PANEL_WINDOW3))
        return 0;
    (void)text_frame_draw(&table, &win, WORLD_PANEL_WINDOW3);
    if (clear)
        text_window_clear(&win);

    /* 0800:4CDA: 1F3D:00D5(DS:0x0ACA, col 9, row 13, fg 15, bg 0). */
    (void)font_draw_00d5(9, 13, 0x0F, 0x00, S_BDC, 3u);

    /* 0800:4D00..4D30: j = 0..7, skip empty C614 slots, draw at most four
     * rows (i = 0..3) at 0x0E + 2*i. */
    if (bs != NULL) {
        i = 0;
        for (slot = 0; slot < (int)BLD_ACTIVE_UNITS && i < WORLD_PANEL_UNIT_ROWS;
             slot++) {
            if (bs->units[(size_t)slot * BLD_UNIT_STRIDE] == BLD_UNIT_EMPTY)
                continue;
            world_panel_draw_unit(bs, slot, WORLD_PANEL_ROW0 + 2 * i, adapter);
            i++;
        }
    }

    /* 0800:4D39: 1631:1FDF. Select window 3 (saves live fields back),
     * cursor (0,9) = screen (1,22), print "C-Bills:\r", green value at
     * row 23, restore fg, restore the previous window id. */
    (void)text_window_select(&table, &win, WORLD_PANEL_WINDOW3);
    win.cur_x = 0;
    win.cur_y = 9;
    (void)text_03f5(&win, S_BILLS);
    win.fg = 0x0A;             /* 0800:28A2: [37FE] = 0Ah (1 on CGA) */
    {
        char txt[WORLD_PANEL_CREDIT_CAP];
        (void)world_panel_format_credits(g->credits, txt);
        (void)text_03f5(&win, (const u8 *)txt);
    }
    win.fg = 0x0F;            /* restore [37FE] */
    (void)text_window_select(&table, &win, WORLD_PANEL_WINDOW3);

    /* 0800:4D96: 1E56:0281(4); 1E56:0004(4). */
    if (!text_window_select(&table, &win, WORLD_PANEL_WINDOW4))
        return 0;
    (void)text_frame_draw(&table, &win, WORLD_PANEL_WINDOW4);

    /* Window-4 interior: the original keeps whatever is already in VRAM
     * (ANM frames, direction label, or the 0388 clear).  Repaint from the
     * persistent WorldPanel state; invalid = the cleared black interior. */
    for (y = 0; y < ANM_FRAME_H; y++) {
        for (x = 0; x < ANM_FRAME_W; x++) {
            int px = ANM_DRAW_X + x;
            int py = ANM_DRAW_Y + y;
            if (px < 0 || px >= SCREEN_W || py < 0 || py >= SCREEN_H)
                continue;
            g_fb[(size_t)py * SCREEN_W + (size_t)px] =
                p->win4_valid ? p->win4[(size_t)y * ANM_FRAME_W + (size_t)x]
                              : 0x00;
        }
    }
    return 1;
}
