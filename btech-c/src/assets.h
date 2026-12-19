/* BattleTech CHI C recreation — RLE asset decoders + 1bpp tile blit.
 * Library only (no main-loop wiring; phase_render keeps its heartbeat until
 * ring 3). Decoders mirror the VERIFIED Python reference
 * (tools/assets/extract_assets.py, class InceptionExtractor); provenance for
 * each routine below. */
#ifndef BTECH_ASSETS_H
#define BTECH_ASSETS_H

#include <stddef.h>

#include "types.h"

/* Decoded image buffer: 320x200 pixels at 2 pixels/byte (4-bit nibbles),
 * i.e. the Python extractor's `decoded` bytearray before write2mode. */
#define ASSET_FULL 32000u

/* AC00-style 1bpp composition buffer: 320x200 bits, 40 bytes/row. */
#define COMP_W      320
#define COMP_H      200
#define COMP_STRIDE 40
#define COMP_SIZE   (COMP_W * COMP_H / 8)

/* Tile geometry: 16x16 pixels; 2 bytes per row at 1bpp. */
#define TILE_PX         16
#define TILE_ROW_BYTES  2

/* File header layout (all asset files): u16LE size @0, format byte @2,
 * compressed stream @3. Returns the format byte, or -1 on short input.
 * Original: header convention shared by InceptionExtractor.extract_file. */
int asset_format(const u8 *in, size_t in_len);

/* Row-major RLE: nonzero byte = count N of DISTINCT literal bytes that
 * follow; zero byte = u16LE repeat count + 1 data byte repeated N times.
 * Returns bytes written (32000 when the stream fills the buffer); the buffer
 * is zero-initialised first, so short input leaves a zero tail.
 * Original: InceptionExtractor.decompress_format_01
 * (tools/assets/extract_assets.py); format doc docs/formats/file-formats.md.
 * WARNING (verified): the C# RleDecompressor.DecompressFormat01 reads a
 * nonzero byte as a REPEAT count -- that is WRONG; trust the Python output. */
size_t decode_row_major(const u8 *in, size_t in_len, u8 *out);

/* Same run semantics, column-major write walk: each emitted byte advances
 * the cursor by +160, wrapping by -31999 every 200 bytes (columns 0..159).
 * Returns bytes written (see above).
 * Original: InceptionExtractor.decompress_format_02_robust. */
size_t decode_col_major(const u8 *in, size_t in_len, u8 *out);

/* True original fn207F_22F8 row-major RLE (format byte 0x01 path), verified
 * against reko/segments/UNBTECH_207F.asm lines 5743..5835:
 *   nonzero 0x01..0x7F : literal run of N distinct following bytes;
 *   nonzero 0x80..0xFF : signed-negative count -> `neg al` = N = value-256,
 *                        repeat the next byte N times;
 *   zero               : u16LE count follows, repeat the next byte count times.
 * (asm 2343..2347 `jns 2348; neg al; dec bx` sets odd bx = repeat; the
 * Python-derived legacy decode_row_major above treats negative counts as
 * literals, so it mis-decodes BTBORDER.CMP and is kept only to preserve the
 * old parity pins.) Output is zero-filled first; in points at the compressed
 * stream after the 3-byte header (raw+3). Returns bytes emitted (up to
 * ASSET_FULL; 32000 for BTBORDER.CMP). */
size_t decode_row_major_22f8(const u8 *in, size_t in_len, u8 *out);

/* True original fn207F_2368 column-major RLE (the format-byte != 0x01 path
 * of 1F3D:049D), verified against reko/segments/UNBTECH_207F.asm
 * 5837..5940 and the function bytes at EXE file 0x1DF58:
 * same run semantics as decode_row_major_22f8 (nonzero 0x01..0x7F: literal
 * run of N distinct following bytes; nonzero 0x80..0xFF: signed-negative
 * count, repeat the next byte N times; zero: u16LE count follows, repeat the
 * next byte count times), but every emitted byte advances the write cursor
 * by +0xA0 with a wrap of -0x7CFF after each 200 writes (column walk over
 * the 320x200 nibble buffer). The run count is a 16-bit `loop` counter, so a
 * count of 0 runs 0x10000 times exactly as the ASM does (bounded by the
 * 0x7D00 output budget). LEGACY NOTE: decode_col_major above is the
 * Python-derived walk that treats negative counts as literals; it is NOT
 * exact and is kept only for the old parity pins. Returns bytes emitted
 * (up to ASSET_FULL). */
size_t decode_col_major_2368(const u8 *in, size_t in_len, u8 *out);

/* BTBORDER 8-cell page geometry: 8 cells x 8 rows x 4 plane bytes. */
#define BORDER_CELL_COUNT 8u
#define BORDER_CELL_BYTES 32u
#define BORDER_CELL_PAGE_BYTES (BORDER_CELL_COUNT * BORDER_CELL_BYTES)

/* Convert a decoded 320x200 4bpp nibble-packed image (row-major, 160 src
 * bytes/row, high nibble = even pixel) into the 8-cell planar page built by
 * original boot 0D27:0278..0288 -> 1E56:0AE5(246C:244B,0,0,8) -> 0A3B ->
 * 207F:0313, after the adapter-2 207F:0260 nibble->4-plane expansion: cells
 * x=0..7 at char row 0 (top-left 64x8 px). Cell c at c*32: 8 rows of 4 plane
 * bytes (plane 0..3); pixel bit 7-x per plane byte, colour = plane bits. */
void border_cells_from_decoded(const u8 *decoded_4bpp,
                               u8 cells[BORDER_CELL_PAGE_BYTES]);

/* Fetch 16x16 tile `tile` (4-bit pixel values, row-major) from unpacked data.
 * Tile layout (DERIVED from the Python unpacked output, MAP.ICN tiles 89/107
 * are coherent only here; the 320-wide-sheet view shreds one graphic across
 * sheet-tiles 88/89/90): the decoded buffer is a sequence of 16-pixel-wide
 * strips; tile k = packed bytes [k*128, k*128+128) = 16 rows x 8 bytes;
 * pixel (x,y) = unpacked index k*256 + y*16 + x, i.e. packed byte
 * k*128 + y*8 + x/2, high nibble for even x (write2mode order). Decoded data
 * starts at file offset 3 (past size+format header). MAP.ICN (fmt 0x01, file
 * 12135 B) holds blank tiles 0..88, art tiles 89..107, zero tail to 32000. */
void tile_pixels(const u8 *unpacked, int tile, u8 px[TILE_PX * TILE_PX]);

/* Blit a 16x16 4-bit tile into the 1bpp comp buffer at pixel (x0,y0).
 * Bit rule: out bit = pixel LSB (EGA plane 0 / blue), MSB-first packing
 * (leftmost pixel -> bit 7); destination bytes are STORED (cf. the 1B71
 * movsb raw copy), not ORed. x0 must be 8-aligned and the 16x16 block must
 * fit (x0 in [0,304], y0 in [0,184]); returns false otherwise.
 * Original: fn207F_18EF path via fn207F_1B71 (207F:1B71: si = tile*32 from
 * the 0xA400 32-byte 1bpp tiles, 2 bytes/row x 16 rows, di stride 40).
 * OPEN (ring-2): the LSB/plane-0 selection is a Ring-2 choice -- the
 * ICN-load-time nibble->1bpp reduction (fn1F3D_063B region) is not yet
 * mapped; T3 differential in ring 3 must confirm or correct the plane. */
bool blit_tile(u8 comp[COMP_SIZE], int x0, int y0,
               const u8 px[TILE_PX * TILE_PX]);

#endif /* BTECH_ASSETS_H */
