/* BattleTech CHI C recreation - EGA render slices.
 * 320x200 chunky-index framebuffer plus the world-map planar pipeline
 * (207F:18EF composer, 1F3D:06C3 -> 207F:245C -> 24D7 commit, planar to
 * chunky recombine).  Verified against UNBTECH_207F.asm / UNBTECH_1F3D.asm
 * and the 2026-12-19 audit in docs/engine/viewport.md.
 *
 * Planar model: one 8 KB plane = 40 bytes/row x 200 rows; four planes share
 * every offset (VGA aperture model - the CPU address space does not store
 * the planes at separate +0x2000 offsets). */
#ifndef BTECH_RENDER_H
#define BTECH_RENDER_H

#include <stddef.h>

#include "types.h"
#include "assets.h"
#include "map_window.h"

extern u8 g_fb[SCREEN_N];

void render_clear(u8 color);

/* HARNESS: write the framebuffer as PPM (headless verification). */
int  render_save_ppm(const char *path);

/* One 8 KB EGA plane (40 B/row x 200 rows); four planes per page. */
#define RENDER_PLANE_BYTES 0x2000u
#define RENDER_PLANE_COUNT 4
/* Map region: 18EF starts DI=0x0D, draws 13 tiles x 2 B = 26 B, plus one
 * half-width side byte = 27 B/row; 06C3 commits srcX=0x0D,width=0x1B. */
#define RENDER_MAP_X      0x0Du
#define RENDER_MAP_W      0x1Bu
#define RENDER_MAP_ROWS   200u
#define RENDER_ROW_BYTES  40u
/* 24x24 tile-property window consumed by 18EF (1DE9:07AD). */
#define RENDER_PROP_WINDOW 0x240u

/* Call census for one 18EF invocation (static counts, 2026-12-17 audit):
 * 182 painter calls = 13 side + (13 top iff cursor Y odd) + body. */
typedef struct {
    unsigned calls; /* 1AA8+1ACE+1AF4 calls: always 182 */
    unsigned side;  /* 1AA8 -> 1C83: always 13 (one per tile row) */
    unsigned top;   /* 1ACE -> 1BDF: 13 iff cursor Y odd, else 0 */
    unsigned body;  /* 1AF4 -> 1B71: 156 (+13 iff cursor Y even) */
    unsigned bytes; /* source bytes copied; each is a 4-plane copy */
} RenderWorldStats;

/* 207F:18EF EGA (tB764==2) composer: the 13-row tile grid (13 full tiles
 * plus one half-width side byte per row) from atlas A400 into the AC00
 * composition page, using the 0x240-byte property window (24x24 tile codes
 * at 1DE9:07AD) and the packed cursor words A44B/A44D.
 * Only the map region (cols 13..39, rows 0..199) is written; each byte of
 * it exactly once.  No RNG.
 * Model: 18EF sets GC[5]=2 (write mode 2) and GC[8]=0 (bit mask 0), so each
 * movsb write stores the four latches loaded by the preceding A400 read -
 * a 4-plane byte copy (the 1AA8/1ACE/1AF4 wrappers push/pop DI, so only
 * A452/A452>>1 advances between calls).  Cross-checked against the live
 * A400/AC00 page capture: at cursor parity X odd / Y odd, 155/156 body
 * 16x16 blocks are exact A400 tile copies with tile id == property byte
 * (ids 15..249 observed; the "tile=prop>>3" audit note is wrong).  Not a
 * gate - W3 is the capture differential. */
void render_world_compose(u8 ac00[4][RENDER_PLANE_BYTES],
                          const u8 a400[4][RENDER_PLANE_BYTES],
                          const u8 prop_window[RENDER_PROP_WINDOW],
                          u16 cursor_x, u16 cursor_y);

/* Same, recording the call census (stats may be NULL). */
void render_world_compose_stats(u8 ac00[4][RENDER_PLANE_BYTES],
                                const u8 a400[4][RENDER_PLANE_BYTES],
                                const u8 prop_window[RENDER_PROP_WINDOW],
                                u16 cursor_x, u16 cursor_y,
                                RenderWorldStats *stats);

/* 1F3D:06C3 adapter-2 commit -> 207F:245C -> 24D7 mode-2 blit: copy
 * AC00 cols 13..39, rows 0..199 (27 B/row) to A000, all four planes. */
void render_world_commit(u8 a000[4][RENDER_PLANE_BYTES],
                         const u8 ac00[4][RENDER_PLANE_BYTES]);

/* Recombine the four A000 planes into 320x200 chunky indices:
 * fb[y*320+x] = sum(((plane[p][y*40+x/8] >> (7-(x&7))) & 1) << p). */
void render_planar_to_chunky(u8 fb[SCREEN_N],
                             const u8 a000[4][RENDER_PLANE_BYTES]);

/* One complete world-map frame from the 64K map-window segment (1DE9):
 *   207F:1314  rebuild the 24x24 tile-property window at 0x7AD
 *   207F:18EF  compose the 13x13 tile grid from A400 into AC00
 *   1F3D:06C3 -> 207F:245C/24D7  commit AC00 cols 13..39 to A000
 *   planar -> chunky into fb
 * The A000 page is cleared first, so everything outside the committed map
 * region (the cols 0..12 left panel, rows 200+) is black - the EGA
 * left-panel writer is still OPEN (docs/engine/viewport.md).  The caller
 * owns the segment (dither/grids/template/MTP staged) and the A400 atlas
 * (render_a400_from_icn).  No RNG. */
void render_world_paint(u8 fb[SCREEN_N],
                        u8 seg[MAP_WINDOW_SEG_BYTES], size_t seg_len,
                        const u8 a400[4][RENDER_PLANE_BYTES],
                        u16 cursor_x, u16 cursor_y);

/* Overlay hook run on AC00 between the 18EF compose and the 06C3 commit
 * (the original per-spin order 18EF -> 051B/2A93 -> 06C3).  The callback may
 * paint anywhere in the 4-plane AC00 page; the commit still copies only
 * columns 13..39, so the left panel is never affected. */
typedef void (*RenderOverlayFn)(u8 ac00[4][RENDER_PLANE_BYTES], void *user);

void render_world_paint_overlay(u8 fb[SCREEN_N],
                                u8 seg[MAP_WINDOW_SEG_BYTES], size_t seg_len,
                                const u8 a400[4][RENDER_PLANE_BYTES],
                                u16 cursor_x, u16 cursor_y,
                                RenderOverlayFn overlay, void *user);

/* --- World render W1a: ICN load chain + 0260 nibble -> 4-plane expander --- */

/* 207F:0260 (adapter 2), exact ASM expansion (EXE file 0x1BE50): 0x1F40
 * source bytes, 4 per destination byte, into four EGA planes under GC[5]=2
 * (write mode 2) with per-pixel bit mask 0x80,0x40,...,0x01.  For output
 * byte `di`: source s = nibble[di*4 + k] (k=0..3) supplies pixel 2k (high
 * nibble) and pixel 2k+1 (low nibble); pixel q is stored in bit 7-q of each
 * plane, plane p = bit p of the colour.  The destination is linear 32-byte
 * planar tile chunks: tile t = source 128-byte chunk [t*128,(t+1)*128) ->
 * planes[*][t*32 .. t*32+32).  Only [0..0x1F3F] (250 tiles) is written;
 * [0x1F40..0x1FFF] (tiles 0xFA..0xFF) is left untouched (stale in the
 * original page). */
void render_expand_0260(const u8 nibble[ASSET_FULL],
                        u8 planes[4][RENDER_PLANE_BYTES]);

/* 1F3D:063B + 1F3D:049D asset load chain: validate the u16LE length prefix
 * (the original reads exactly prefix bytes from raw[2:]), read the format
 * byte at raw[2] and decode raw[3 .. 3+prefix-1) into the 32000-byte nibble
 * staging buffer.  Format 1 -> 207F:22F8 row-major (decode_row_major_22f8);
 * format 2 -> 207F:2368 column-major (decode_col_major_2368).  Returns 1 on
 * success, 0 on NULL/short/truncated/unknown-format input (output zeroed).
 * NOTE: 049D routes *any* format != 1 to 2368; this API is stricter and
 * accepts only formats 1 and 2. */
int render_icn_load(const u8 *raw, size_t raw_len, u8 nibble_out[ASSET_FULL]);

/* Convenience: render_icn_load + render_expand_0260 into a caller-owned A400
 * page.  Returns 1 on success.  The page tail 0x1F40..0x1FFF is left as the
 * caller supplied it (the original keeps stale tiles 0xFA..0xFF there);
 * zero the page first for a deterministic image. */
int render_a400_from_icn(const u8 *raw, size_t raw_len,
                         u8 planes[4][RENDER_PLANE_BYTES]);

#endif /* BTECH_RENDER_H */
