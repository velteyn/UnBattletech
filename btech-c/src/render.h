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

#include "types.h"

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

#endif /* BTECH_RENDER_H */
