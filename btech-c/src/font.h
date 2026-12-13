/* BattleTech CHI C recreation — 1E56:03F5 text-path font renderer.
 * Library only (no main-loop wiring; phase_render keeps its heartbeat).
 *
 * The original draws text through fn1E56_03F5 (word-wrap + line layout) ->
 * fn1E56_07CB (line setup) -> fn1F3D_00D5 (per-character dispatch) -> one of
 * four adapter-indexed glyph blitters (fn207F_2209/21A8/2251/22A5). This file
 * ports the glyph model, the dispatch/addressing, and the four blitters.
 * Segments are caller-managed byte arrays (the original's DS/ES registers are
 * modelled as plain byte arrays passed in by the caller).
 *
 * Glyph model (Original: fn1F3D_00D5, 1F3D:00D5, file 0x1Fxxx region;
 * reko/segments/UNBTECH_1F3D.asm `fn1F3D_00D5 proc`):
 * - glyph index = character byte & 0x7F (`and ax,7Fh` at l1F3D_013F)
 * - glyph byte offset = index * 8 (`shl ax,3` into [bp-0Ch])
 * - table base = render-seg + 0xA661 (`add si,0A661h` in all four blitters)
 * - cell = 8x8 pixels, 1 bit per pixel, MSB-first (leftmost pixel = bit 7),
 *   8 bytes per glyph, 128 glyphs = 1024 bytes.
 *
 * Glyph DATA status (closed 2026-12-14, live capture). The table is
 * 256 entries x 8 B at render-seg + 0xA661 (2048 B): entries 0x00-0x7F
 * are the live IBM 8x8 glyphs (textbook shapes, MSB-first), entries
 * 0x80-0xFF read all-zero this boot (2CF7 expansion scratch for tB764
 * 0/1; untouched because this boot never takes those paths).
 * Independently verified: live HTTP read of phys 0x284F1 (render-seg
 * 0x1DE9 + 0xA661; seg resolved per boot as the world-map DS via
 * bt_read_ds, this boot 0x1DE9) matches btech-c/testdata/font_live.bin
 * byte-for-byte (2048 B, 771 nonzero, low-1024 FNV daf6074d). The EXE
 * image holds zeros there (file 0x32121), so the table is runtime-
 * populated (likely BIOS ROM font copy at boot; fill mechanism OPEN).
 * `font_table` below mirrors the vendored bytes when loaded via
 * font_table_set (HARNESS); zeros until then.
 */
#ifndef BTECH_FONT_H
#define BTECH_FONT_H

#include "types.h"

/* Glyph table geometry (Original: 1F3D:00D5 `and 7Fh` / `shl 3`,
 * blitter prologues `add si,0A661h`). */
#define FONT_GLYPHS     128u
#define FONT_GLYPH_SIZE 8u
#define FONT_TABLE_BASE 0xA661u
#define FONT_TABLE_SIZE (FONT_GLYPHS * FONT_GLYPH_SIZE)

/* Per-frame border painter selected by border_dispatch (mirrors blit.h).
 * Only adapters 2 and 3 matter for the graphics text path. */
typedef enum {
    FONT_BLIT_CGA_ODD = 0,   /* fn207F_2209 (w4FBA == 0) */
    FONT_BLIT_CGA_EVEN,      /* fn207F_21A8 (w4FBA == 1) */
    FONT_BLIT_PLANE,         /* fn207F_2251 (w4FBA == 2) */
    FONT_BLIT_CHUNKY         /* fn207F_22A5 (else, w4FBA == 3) */
} FontBlitPath;

/* Selects the glyph blitter for the boot adapter index.
 * Original: fn1F3D_00D5 dispatch (1F3D:0186/0199/01BA/01D1: cmp w4FBA). */
FontBlitPath font_dispatch(u16 adapter);

/* Byte offset of a character's glyph in the table.
 * Original: fn1F3D_00D5 (1F3D:013F: `and ax,7Fh; shl ax,3`). */
u16 font_glyph_off(u8 ch);

/* Chunky 8x8 glyph write: 8 rows; per row the glyph byte selects fg/bg
 * per pixel (bit 7 first), destination advances one full 320-px scanline
 * per row (di += 0x138 after 8 pixels: 320 - 8).
 * Colors dh/dst-fg = [0xB772], dl/dst-bg = [0xB775] (render-seg bytes).
 * Original: fn207F_22A5 (207F:22A5: `lodsb; mov cx,8; shl al,1; jc 22E3h`
 * fg-store else bg-store, `add di,138h; dec bl; jnz 22D2h`). */
void font_blit8_chunky(u8 *dst, u16 dst_off, const u8 *table, u8 ch,
                       u8 fg, u8 bg);

/* 1bpp mask writer (the 2251 core with planes caller-managed): both GC
 * passes run unconditionally, so each pixel is a STORE:
 * out = (mask & fg_row) | (~mask & bg_row), where fg_row/bg_row are the
 * caller's per-plane color bits replicated to all 8 pixels (the original
 * programs these via GC set/reset + bit mask: `out 0x3CE,0x0205` = write
 * mode 2, mask = glyph byte for the fg `xchg`, `~mask` for the bg `xchg`,
 * fg = render-seg [0xB772] via bl, bg = [0xB775] via bh, `add di,0x28`).
 * Original: fn207F_2251 (207F:2251). */
void font_blit8_mask(u8 *plane, u16 dst_off, const u8 *table, u8 ch,
                     u8 fg_bit, u8 bg_bit);

/* CGA masked word writer (one 2209 iteration = one text row = 1 word of
 * char+attr to B800, stride dx alternates 0x2000/0xE050 for the CGA
 * odd/even banks): out = (glyph_word & fg_mask) | (~glyph_word & bg_mask).
 * Original: fn207F_2209 (207F:2209: `lodsw; mov bx,ax; and ax,bp;
 * not bx; and bx,[0B776h]; or ax,bx; mov es:[di],ax`). */
u16 font_cga_mask_word(u16 glyph_word, u16 fg_mask, u16 bg_mask);

/* Mode-0 table expansion (tB764 == 0): each base byte becomes one word,
 * bit -> 2bpp pair `or al,3` (8 bits -> 8x2 bits = 16 bits), descending
 * walk from table+0x3FF, QUIRK: source base+0 is never read (loop exits
 * when si == base after dec, so base+0x3FF..base+1 = 1023 bytes expand to
 * 1023 words at dst+0..203... caller manages buffers).
 * Original: fn207F_2CF7 tB764==0 path (207F:2D39: `shl bl,1; jnc; or al,3`,
 * `mov [di],ax; sub di,2; dec si; cmp si,0A661h; jnz`). */
void font_expand_cga(const u8 *src, u16 *dst);

/* Mode-1 table expansion (tB764 == 1): `fn207F_2D64` maps 4 input bits to
 * 4 nibbles (bit -> 0xF/0x0 into al-lo, al-hi, ah-lo, ah-hi), one stosw per
 * call, two calls per source byte = 8 nibbles; same descending walk with
 * the same base+0 skip quirk.
 * Original: fn207F_2CF7 tB764==1 path + fn207F_2D64 (207F:2D20/2D64). */
void font_expand_ega(const u8 *src, u8 *dst);

/* 00D5 cell addressing. Adapter 3 (chunky, 320-px stride): x = col*8,
 * line base = row*0x140; newline adds 0x140, plus 0x8C0 when w4FBA == 3
 * (line stride 0xA00 = 8 text rows). Adapter 2 (1bpp, 40 B/row): x = col
 * (bytes), line base = row*0x140 (8 rows x 40 B); newline adds 0x140.
 * Original: fn1F3D_00D5 (1F3D:010A row stride select by w4FBA==3;
 * 1F3D:011C newline: `add [bp-0Ah],140h` + `add 8C0h` if adapter 3;
 * 1F3D:01D1 x: `mov ax,[bp-8h]; shl ax,3`).
 * HARNESS struct: pure function of the inputs, no segment state. */
typedef struct {
    u16 x;          /* byte/column offset within the line */
    u16 y_base;     /* line base offset */
    u16 row_stride; /* added per newline */
} FontCellPos;
FontCellPos font_cell_pos(u16 adapter, u16 col, u16 row);

/* 00D5 argument frame: the 6 stack words at [BP+6]..[BP+10] on entry.
 * Decoded from the live CPU-execution trap (00D5 entry, SPACE-menu text)
 * plus the Reko body: [BP+6]=string offset, [BP+8]=string segment (far
 * pointer copied to [BP-4]/[BP-2], fetched via `les BX,[BP-4]`),
 * [BP+0A]=column, [BP+0C]=row, [BP+0E]=fg color, [BP+10]=bg color.
 * Colors flow through fn207F_2127 into render-seg [0xB772] (fg) / [0xB775]
 * (bg), which the blitters read (2251: bl/bh). Measured live pairs:
 * menu normal fg=15/bg=0, highlighted row fg=11/bg=7.
 * Char fetch (Original: 1F3D:013F + loop bottom 1F3D:01E7): post-increment
 * `les BX,[BP-4]; inc [BP-4]; AL=ES:[BX]` (fetch-then-advance, NO header
 * skip in 00D5 itself), `and 7Fh; shl 3` = glyph offset; byte 0x0D is a
 * newline (row advance + skip, 1F3D:011C), 0x00 ends the string.
 * Row base (Original: 1F3D:010A): [BP-0A] = 0x140*[BP+0C] (0xA00*row when
 * w4FBA == 3); NOTE the slot is [BP-0A], not [BP-10].
 * Worked trap ("Return to game" row, w4FBA=2, EGA boot with adapter
 * key 3): trap at 00D5 entry (live linear 0x18C75, prologue bytes
 * 55 8B EC B8 0E 00 9A DC 2F) with regs AX=14 BX=24288 CX=2006 DX=6099
 * SI=4 DI=2 BP=24308 SP=24270 and stack words [0x5F34, 0x3858, 0x000E,
 * 0x000C, 0x000F, 0x0000] = [BP+6..BP+10]. Parsed: string far pointer
 * 0x3858:0x5F34 (state-dependent: a menu descriptor at trap time; the
 * ASCII now lives in the menu table at 0x3858:0x051F), col 14, row 12,
 * fg 15, bg 0. Row math: y_base = 0x140*12 = 0xF00. 2251 call for the
 * first glyph: di = 14 + 0xF00, mask = table byte, GC 0x3CE<-0x0205
 * (write mode 2), fg from tB772 <- 15, bg from tB775 <- 0,
 * `add di,0x28` per row, ES = 0xA000. Full chain: BLD/engine string
 * bytes -> 03F5 word-wrap -> 07CB line setup -> 00D5 per-char dispatch
 * (fetches bytes via les/inc, 0x0D = newline, 0x00 = end, glyph =
 * (byte & 0x7F) * 8) -> 2251 GC read-modify-write into VRAM planes
 * (bypasses the A000 chunky shadow, which is why capture reads show no
 * text: verified by exhaustive per-(fg,bg) glyph search over the
 * top-32768 A000 bytes = zero matches).
 * Instance addresses are state-dependent (currently 0x5F34 holds a menu
 * descriptor, ASCII table at 0x051F; "East" at 0x007F, "C-Bills:" at
 * 0x32DC, both with 1-2 B record prefixes); the frame layout is stable.
 * Original: reko UNBTECH_1F3D.asm fn1F3D_00D5 + UNBTECH_207F.asm
 * fn207F_2251/fn207F_2127 + live trap + live memory reads 2026-12-14. */
typedef struct {
    u16 str_off;
    u16 str_seg;
    u16 col;
    u16 row;
    u16 fg;
    u16 bg;
} FontArgs00D5;

/* Parses the 6 entry words [BP+6]..[BP+10] into the frame above.
 * Original: fn1F3D_00D5 prologue slot order. */
FontArgs00D5 font_00d5_parse(const u16 w[6]);

/* GC program constants for the 2251 plane blitter.
 * Original: fn207F_2251 prologue (`mov dx,3CEh; mov ax,205h; out dx,ax`
 * = write mode 2; per-row `out` of the bit-mask register). */
#define FONT_GC_WRITE_MODE_2 0x0205u
#define FONT_GC_INDEX_PORT   0x03CEu

/* One 2251 glyph call: di = x_col + y_base (exact add order
 * `mov di,[BP+0A]; add di,ax`), then the 8-row mask/fg/bg write.
 * Colors are the live tB772/tB775 values (fg 15/0 menu, 11/7 highlight).
 * Original: fn1F3D_01C1 push sequence + fn207F_2251. */
void font_blit8_2251(u8 *plane, const u8 *table, u8 ch,
                     u16 x_col, u16 y_base, u8 fg_bit, u8 bg_bit);

/* Zeroed glyph table + HARNESS loader (glyph bytes are caller-supplied
 * until the runtime fill source is mapped; see header note). */
extern u8 font_table[FONT_TABLE_SIZE];
void font_table_set(const u8 *src);

#endif /* BTECH_FONT_H */
