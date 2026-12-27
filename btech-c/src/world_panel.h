/* BattleTech CHI C recreation - M2.3a world-map left EGA panel.
 *
 * Original routines (link_phys addresses; file = link_phys + 0x3400):
 *   0800:4CAC  panel composer: select/frame window 3, optional clear,
 *              "BDC" at (9,13), party rows via 4AA6, C-Bills via
 *              1631:1FDF, then select/frame window 4.
 *   0800:4AA6  one party row: pilot name at (1, row), armour/internal/heat
 *              bars via 4BC1 plus the armour-damage overlay.
 *   0800:4BC1  one 6x14 bar box (1F3D:031C outline, 1F3D:01FB fill).
 *   1631:1FDF  "C-Bills:" + width-10 decimal value (207F:3BD2/3B9E).
 *   1F3D:031C rectangle outline, 1F3D:01FB filled rectangle.
 *
 * Panel geometry (verified in docs/engine/viewport.md M2.3/M2.4 audit and
 * the static descriptor table at EXE file 0x2B9B0):
 *   window 3 descriptor (left 1, top 13, width 11, height 11) = 88x88 at
 *   pixel (8,104); window 4 descriptor (1,1,11,11) = 88x88 at (8,8).  The
 *   panel occupies screen columns 0..103 only; the map starts at column
 *   104 (06C3 commits AC00 cols 13..39).
 *
 * Window 4 is NOT cleared by 4CAC: 0800:4DC7 clears it once after the first
 * panel draw, the 0800:48B7 O15 tail clears it again (mode 0), and the
 * direction label later reuses it (0800:00B3..00E3 consumer).  WorldPanel keeps its
 * interior as persistent state so a panel repaint never erases it.
 */
#ifndef BTECH_WORLD_PANEL_H
#define BTECH_WORLD_PANEL_H

#include "types.h"
#include "anm.h"
#include "bld.h"
#include "state.h"

/* Left panel width in pixels: 13 character cells = 104 px (cols 0..12).
 * The map region begins at 104 (RENDER_MAP_X * 8). */
#define WORLD_PANEL_W 104
#define WORLD_PANEL_H 200
#define WORLD_PANEL_MAP_X 104

/* Text-window ids selected by 0800:4CAC. */
#define WORLD_PANEL_WINDOW3 3u
#define WORLD_PANEL_WINDOW4 4u
/* Up to four active party rows are drawn, at rows 14,16,18,20. */
#define WORLD_PANEL_UNIT_ROWS 4
#define WORLD_PANEL_ROW0 0x0Eu
/* Bar box columns: 4BC1 is called with 9, 0x0A, 0x0B -> x 72/80/88. */
#define WORLD_PANEL_BAR_COLS 3
#define WORLD_PANEL_BAR_FIRST_COL 9
/* 1631:1FDF decimal field: digits padded with spaces to width 10. */
#define WORLD_PANEL_CREDIT_WIDTH 10
/* Longest 3BD2 base-10 output is "-2147483648" (11) + NUL. */
#define WORLD_PANEL_CREDIT_CAP 12

/* Persistent window-4 interior (88x88 expanded EGA colour indices) plus the
 * validity latch: 0 models the 1E56:0388 clears (0800:4DC7 after the first
 * panel draw and the 0800:48B7 O15 tail), 1 holds the last ANM frame (or any
 * other staged content, e.g. the direction label). */
typedef struct {
    u8 win4[ANM_FRAME_W * ANM_FRAME_H];
    u8 win4_valid;
    u16 win4_cx;    /* persistent 1E56:03F5 cursor X (0..width-1) */
    u16 win4_cy;    /* persistent 1E56:03F5 cursor Y (0..height-1/height) */
} WorldPanel;

void world_panel_init(WorldPanel *p);

/* Stage one decoded ANM frame (packed 0xF20 bytes, 2 px/byte) as window 4
 * content: anm_frame_pixels expands it (high nibble first). */
void world_panel_set_o15_frame(WorldPanel *p, const u8 frame[ANM_FRAME_BYTES]);
void world_panel_set_win4_pixels(WorldPanel *p,
                                 const u8 px[ANM_FRAME_W * ANM_FRAME_H]);
/* 1E56:0388 on window 4: interior back to black + cursor reset (0,0). */
void world_panel_clear_win4(WorldPanel *p);

/* 0800:00B3..00E3 direction label consumer: print one DS:0x1AA string
 * ("\rNorth" .. "\rNorthwest") into window 4 (1,1,11x11, fg 0x0F, bg 0)
 * through the 1E56:03F5 newline/linefeed path, updating the persistent
 * 88x88 window-4 interior and its cursor.  Returns 1 on success. */
int world_panel_print_direction(WorldPanel *p, const char *label);

/* 1F3D:01FB filled-rectangle model on a chunky index framebuffer.
 * Endpoints are inclusive. y2 < y1 draws nothing (original early exit).
 * The original has no clipping; C clips to fb_w x fb_h (inferred safety). */
void world_panel_fill_rect(u8 *fb, int fb_w, int fb_h,
                           int x1, int y1, int x2, int y2, u8 color);

/* 1F3D:031C rectangle-outline model: normalizes both endpoint pairs,
 * clamps to 0..319 / 0..199, draws a horizontal line when y1==y2, a
 * vertical line when x1==x2, and nothing otherwise (exact original shape
 * of the routine - it is called once per box edge). */
void world_panel_outline_rect(u8 *fb, int fb_w, int fb_h,
                              int x1, int y1, int x2, int y2, u8 color);

/* 0800:4BC1: one 6x14 bar box at (col*8, y) with a signed byte value.
 * Outline colour 0x0E (3 on CGA w4FBA==0), fill 0x0A (1 on CGA); the fill
 * spans y+14-value .. y+13 (no value clamp - exact original). */
void world_panel_draw_bar(u8 *fb, int fb_w, int fb_h, int value,
                          int col, int y, u16 adapter);

/* 0800:4AA6: one party row into g_fb (pilot name via 1F3D:00D5, three bars
 * and the armour-damage overlay). slot is 0..7, row is a character row. */
void world_panel_draw_unit(const BldState *bs, int slot, int row, u16 adapter);

/* Exact 207F:3BD2 base-10 conversion (signed 32-bit, '-' for negative) plus
 * the 1631:1FDF pad-to-width-10 with trailing spaces and NUL. Writes at most
 * WORLD_PANEL_CREDIT_CAP bytes and returns the string length. */
int world_panel_format_credits(u32 value, char out[WORLD_PANEL_CREDIT_CAP]);

/* DS:0x1CA far-pointer table name for a pilot id (0..10). Ids outside that
 * range index runtime-only table entries (OPEN) and return NULL. */
const char *world_panel_pilot_name(int id);

/* 0800:4CAC into the shared g_fb: frame+optional clear window 3, BDC,
 * party rows, C-Bills, frame window 4 and the persistent window-4 interior.
 * clear models the [bp+6] argument (nonzero clears window 3 first).
 * Returns 1 when drawn, 0 on NULL arguments. */
int world_panel_draw(WorldPanel *p, const GameState *g, const BldState *bs,
                     int clear);

#endif /* BTECH_WORLD_PANEL_H */
