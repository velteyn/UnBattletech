/* BattleTech CHI C recreation — static-scene composition mechanics.
 * Library only (no main-loop wiring). Ports the byte-level mechanics of the
 * Phase-B render chain (PLAN.md section 3):
 *
 *   staging nibbles (render-seg 0x244B, 32000 B, 2 px/byte, hi = even x)
 *     -> 1bpp tile-plane buffer (40 B/row) via the tile blitters
 *     -> chunky-index framebuffer (g_fb in render.h) via the DAC.
 *
 * NOTE (corrected 2026-12-14): the 1bpp composition plane does NOT carry
 * text pixels (live visualization shows tile stripes, no readable text
 * MSB- or LSB-first). EGA text reaches VRAM via the direct 2251-style
 * read-modify-write path (reko UNBTECH_207F.c fn207F_2251 + fn1F3D_00D5
 * dispatch; see font.h), bypassing the tile plane. The tile plane's
 * content is verified only for staticity/grouping (see render_diff.py),
 * not as text.
 *
 * Provenance per routine. HARNESS-only helpers are marked HARNESS.
 * Render-seg staging layout (Original: fn1F3D_049D dest 246C:244B, 32000 B
 * nibble working buffer; verified live 0x1DE9:0x244B, docs/engine/viewport.md
 * "border strip" + "composition buffer" notes).
 */
#ifndef BTECH_SCENE_H
#define BTECH_SCENE_H

#include "types.h"

#include <stddef.h>

/* Nibble staging image geometry (Original: 320x200 at 2 px/byte). */
#define SCENE_W       320u
#define SCENE_H       200u
#define SCENE_NIBBLES (SCENE_W * SCENE_H)
#define SCENE_NIBBLE_BYTES (SCENE_NIBBLES / 2u)

/* Capture region sizes (Original: tools/playtest/render_capture.py REGIONS:
 * staging seg 0x1DE9 off 0x244B len 32000; ac00 seg 0x1DE9 off 0xAC00
 * len 8192; a000 seg 0xA000 off 0x0000 len 32768). */
#define SCENE_STAGING_LEN 32000u
#define SCENE_AC00_LEN    8192u
#define SCENE_A000_LEN    32768u
#define SCENE_FRAME_N     (SCENE_W * SCENE_H)

/* Unpacks nibble bytes to one EGA index per pixel (hi nibble = even x).
 * Original: write2mode order (high nibble for even x), cf. tile_pixels in
 * assets.c (DERIVED from the Python unpacked output). */
void scene_unpack(const u8 *nibbles, u8 *px);

/* Packs one-EGA-index-per-pixel back to nibble bytes (inverse of unpack).
 * HARNESS (round-trip verifier; the original never packs this way). */
void scene_pack(const u8 *px, u8 *nibbles);

/* Expands one 1bpp row-plane (40 B/row, MSB-first) to chunky indices with
 * explicit fg/bg (the color-select half of the 2251 mask writer; the GC
 * set/reset programming is modeled by the caller's fg/bg choice).
 * Original: 1bpp plane layout (AC00-style 40 B/row x 200, cf.
 * docs/engine/viewport.md "composition buffer is segment 0xAC00: a 1-bpp
 * plane, 40 B/row x 200 rows"). Text itself bypasses this plane (see the
 * header note); this routine covers the tile-plane expansion mechanics. */
void scene_expand_bits(const u8 *plane, u8 *px, size_t rows, u8 fg, u8 bg);

/* Recovered 256-entry DAC (chunky byte -> EGA index). Derived live 2026-12-13
 * from 4 scenes x 32768 a000 bytes vs screenshot.ppm RGB (zero conflicts:
 * every byte value maps to exactly one RGB), then verified identical on all
 * 10 static captures. Low 64 entries follow EGA[(b&7)|((b&0x10)?8:0)];
 * entries 64..255 are black. Whether this is the game's true VGA DAC or an
 * emergent property of the single-plane read path is OPEN (the physical
 * display combines 4 planes; the captures read one); for render_diff's
 * a000->PPM comparison it is the correct table either way. */
extern const u8 scene_dac_idx[256];
extern const u8 scene_dac_ega[16][3];

/* Chunky indices -> RGB triples through the recovered DAC.
 * Original: VGA DAC (live bt_read_palette path in render_capture.py). */
void scene_dac_apply(const u8 *idx, u8 *rgb, size_t n);

/* HARNESS: renders one capture dir into an output dir. Reads
 * DIR/staging.bin + DIR/ac00.bin + DIR/a000.bin; writes OUT/staging_rt.bin
 * (unpack->pack round-trip, must equal staging.bin), OUT/dac_top.ppm
 * (P6 320x200: top 32768 px from a000.bin via scene_dac, remainder black;
 * only the top region is compared), OUT/ac00_chunky.bin (first 8000 AC00
 * bytes expanded fg=15/bg=0; visual aid, NOT byte-compared). Returns 0 ok,
 * nonzero on I/O error (explicit render command: errors are fatal, unlike
 * the selftest SKIP path). */
int scene_render_capture(const char *dir, const char *outdir);

#endif /* BTECH_SCENE_H */
