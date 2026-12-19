/* BattleTech CHI C recreation - 1DE9 map-window core.
 * Original: 207F:13D9 (one 8x8 block of tile-property bytes into the
 * 24x24 window), 207F:1314 (9-block rebuild around the cursor) and
 * 207F:1DF8 (map base word). Ported from the verified battle.c slice
 * (2026-12-18) and widened to a full 64K segment model for world rendering
 * (2026-12-19 audit, docs/engine/viewport.md).
 *
 * Segment model: the original addresses one 16-bit segment (1DE9).  The
 * world map's grid1 values 0x90..0x9F index the tile template at
 * 0xC1D + grid1*64, reaching offsets 0x301D..0x33DD, so a 0x3000-byte cap
 * is too small; MAP_WINDOW_SEG_BYTES is a full 64K.  All accesses use the
 * original 16-bit offset (wrapping at 0x10000) and are bounds-checked
 * against seg_len: reads past seg_len return 0 and writes past seg_len are
 * dropped (the original has no bounds check; this is the C-side guard).
 * A 16-bit store is written byte by byte, each byte guarded independently.
 *
 * Static anchors in the shipped EXE (fixture ids, corrected 2026-12-19):
 *   TABLE_1DE9_209D file 0x21B5D len 64  (8x8 block template)
 *   TABLE_1DE9_211D file 0x21BDD len 32  (block lookup table)
 *   TABLE_1DE9_213D file 0x21BFD len 32  (block lookup table)
 * Runtime-staged, NOT static anchors: the 8x8 block grids at 0x424/0x664
 * (zero in the EXE image) and the tile-template block at 0xC1D (overlaps
 * the runtime MTP buffer at 0x101D).
 *
 * Link note: the combat differential helper gates (tools/playtest) compile
 * battle.c + combat.c without this translation unit, so battle.c embeds the
 * implementation with internal linkage (MAP_WINDOW_EMBEDDED; see
 * map_window.c).  The normal build links the external definitions.
 */
#ifndef BTECH_MAP_WINDOW_H
#define BTECH_MAP_WINDOW_H

#include "types.h"
#include <stddef.h>

/* Full 16-bit segment (the original's address space). */
#define MAP_WINDOW_SEG_BYTES   0x10000u
/* 24x24 tile-property window at 1DE9:07AD (0x240 bytes). */
#define MAP_WINDOW_PROP_OFF    0x07ADu
#define MAP_WINDOW_PROP_BYTES  0x0240u
/* 1DF8 outputs: [09ED] base, [09EF] block column, [09F1] row offset. */
#define MAP_WINDOW_BASE_OFF    0x09EDu
#define MAP_WINDOW_COL_OFF     0x09EFu
#define MAP_WINDOW_ROW_OFF     0x09F1u

/* 1DF8 results (also mirrored into the segment by map_window_base_1df8):
 * xt = ((cursor_x>>1)&7)+2, yt = ((cursor_y>>1)&7)+2, row = yt*24,
 * base = xt + yt*24.  Only the low byte of each cursor word is used. */
typedef struct {
    u16 xt;   /* [09EF] */
    u16 yt;   /* block row (not stored directly) */
    u16 row;  /* [09F1] = yt*24 */
    u16 base; /* [09ED] = xt + yt*24 */
} MapWindowBase;

/* Skipped for the private copy embedded by battle.c (see above). */
#ifndef MAP_WINDOW_EMBEDDED

/* 207F:13D9 - render one 8x8 block of tile-property bytes at *di_io
 * (window stride 0x18), reading the block grids 0x424/0x664, the template
 * 0xC1D+grid1*64 and tables 0x211D/0x213D/0x209D.  al/bl are the block
 * coordinates (8-bit, 0xFF/8 edge cases handled as in the original).
 * Returns grid1 | grid2 (the caller stores it at 0x7A4..0x7AC).
 * NULL seg/zero length is a no-op returning 0. */
u8 map_window_13d9(u8 *seg, size_t seg_len, u16 *di_io, u8 al, u8 bl);

/* 207F:1314 - rebuild the whole 24x24 window (9x 13D9) around the cursor:
 * stores cursor/block words at 0x2CF..0x2D2/0x2CD..0x2CE and the 9 block
 * codes at 0x7A4..0x7AC. */
void map_window_rebuild_1314(u8 *seg, size_t seg_len, u16 cursor_x, u16 cursor_y);

MapWindowBase map_window_base_calc(u16 cursor_x, u16 cursor_y);

/* 207F:1DF8 - write [09F1]=yt*24, [09EF]=xt, [09ED]=xt+yt*24 in that
 * original order. */
void map_window_base_1df8(u8 *seg, size_t seg_len, u16 cursor_x, u16 cursor_y);

#endif /* MAP_WINDOW_EMBEDDED */

#endif /* BTECH_MAP_WINDOW_H */
