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

#include <stddef.h>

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

/* Direct 1F3D:00D5 text draw into g_fb at absolute character cell
 * (col,row) with foreground/background EGA colour indices. Bytes are drawn
 * as (byte & 0x7F); 0x0D resets the column to the start col and advances the
 * row; 0x00 ends the string. Like the original, x wraps back to the start
 * col and advances the row when it reaches the 40-column margin
 * ([4FB8] = screen width here), and rows/columns outside 40x25 are clipped
 * (inferred safety; the original has no clip). Adapter-2 chunky model via
 * tw_blit_cell/font_blit8_chunky (see font.h top note). Returns the number
 * of source bytes consumed before the terminator (HARNESS convenience; the
 * original returns nothing). Original: fn1F3D_00D5 (1F3D:00D5). */
size_t font_draw_00d5(u16 col, u16 row, u8 fg, u8 bg,
                      const u8 *str, size_t len);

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

/* --- Text-window engine (1E56:0281/0388/03F5/07CB) ---
 * Library port of the original 1E56 window/menu text path (see
 * docs/engine/viewport.md "Window/menu UI engine" and reko
 * UNBTECH_1E56.asm/.c). The engine draws into this rebuild's shared 320x200
 * chunky-index framebuffer g_fb (render.h) through the 8x8 chunky glyph
 * blitter font_blit8_chunky (22A5 model) and the global font_table. The
 * original adapter-2 live path routed 00D5 -> 2251 planar writes directly
 * into A000; the C recreation uses one chunky framebuffer for all operations
 * (no adapter selection here, no new game data required). Callers load
 * glyphs with font_table_set (selftests install a synthetic table when the
 * vendored live font is not used).
 *
 * Descriptor record (Original: 1E56:0281): 16-byte record at id<<4 copied
 * into the live window words: +0 X (char col), +2 Y (char row), +4 W
 * (chars), +6 H (rows), +8 fg, +0A bg, +0C cursorX, +0E cursorY (all u16
 * little-endian). 0281 also saves the outgoing window's fg/bg/cursor words
 * back into the previous descriptor when [4FA2]!=0; text_window_load alone
 * does not model that bookkeeping, text_window_select below does.
 *
 * Static EXE descriptor/shape table: file offset 0x2B9B0, length 0x368
 * (sha256 2791222fa8e7b04d56e3e9860371c5f407bc091b2e275c325b372bbedd33af4f).
 * Window descriptors are records 0..8 (ids 0..8, 9*16 = 0x90 bytes); menus
 * start at +0x90 and shapes at +0x320..+0x367. The table bytes are embedded
 * in font.c and copied by text_descriptors_defaults. */
#define TEXT_WINDOW_RECORD_SIZE 16u
#define TEXT_DESC_TABLE_LEN 0x368u
#define TEXT_DESC_WINDOW_RECORDS 9u
#define TEXT_DESC_WINDOW_BYTES (TEXT_DESC_WINDOW_RECORDS * TEXT_WINDOW_RECORD_SIZE)
/* Internal line-buffer capacity (Original 03F5 uses fixed stack buffers;
 * live descriptor widths are <= 40 chars, max screen width 40). Text APIs
 * reject a window whose width is 0 or >= this cap rather than overflow. */
#define TEXT_WINDOW_LINE_CAP 256u

typedef struct {
    u16 left_x;   /* left char column (0..39) */
    u16 top_y;    /* top char row (0..24) */
    u16 width;    /* window width in chars */
    u16 height;   /* window height in rows */
    u8 fg;        /* foreground EGA colour index */
    u8 bg;        /* background EGA colour index */
    u16 cur_x;    /* text cursor X (chars, relative to window) */
    u16 cur_y;    /* text cursor Y (rows, relative to window) */
} TextWindow;

/* Load a 16-byte descriptor record (Original: 1E56:0281). Colours are the
 * low byte of the record's colour words (live values 0x000F/0x0000 etc.). */
void text_window_load(TextWindow *w, const u8 *rec);

/* Descriptor table state for the 1E56:0281 [4FA2] save-back bookkeeping.
 * records[] holds the full static table (or a HARNESS override); current_id
 * is [4600] and have_current mirrors [4FA2] != 0. */
typedef struct {
    u8 records[TEXT_DESC_TABLE_LEN];
    u16 current_id;
    u8 have_current;
} TextWindowTable;

/* Copy the embedded EXE table (file 0x2B9B0, len 0x368) into t->records;
 * current_id=0, have_current=0 (first select must not write back). */
void text_descriptors_defaults(TextWindowTable *t);

/* HARNESS override: replace t->records with caller bytes. Requires non-NULL
 * t/records and 1 <= len <= TEXT_DESC_TABLE_LEN; copies len bytes, zero-fills
 * the remainder (callers should pass at least TEXT_DESC_WINDOW_BYTES=0x90 to
 * define window ids 0..8), resets current_id=0/have_current=0. Returns 1 on
 * success, 0 on invalid arguments. */
int text_descriptors_stage(TextWindowTable *t, const u8 *records, size_t len);

/* Select window descriptor id (Original 1E56:0281, valid ids 0..8). If a
 * previous selection is active (have_current), writes live fg/bg/cur_x/cur_y
 * back into the previous record words +8/+0A/+0C/+0E; first select writes
 * nothing. Then sets current_id=id, have_current=1 and loads the id record
 * into *live via text_window_load. Returns 1 on success, 0 on NULL or
 * out-of-range id (state untouched). */
int text_window_select(TextWindowTable *t, TextWindow *live, u16 id);

/* Clear/fill the window rectangle with w->bg and reset cursor to (0,0).
 * Original: 1E56:0388 -> 1F3D:01FB inclusive pixel rect from
 * (leftX*8,topY*8) to ((leftX+width)*8-1,(topY+height)*8-1), then zero
 * [56E2]:3748 and [56E4]:374E. Screen-clipped (inferred safety; live
 * descriptors are inside 40x25). */
void text_window_clear(TextWindow *w);

/* 1F3D:01FB rectangle fill with INCLUSIVE pixel endpoints (x1..x2, y1..y2),
 * clipped to the 320x200 screen (inferred safety; original assumes in-range).
 * Used by the 1543:0CDE numeric editor erase band (geometry in bld.h). */
void text_fill_rect_1fb(u16 x1, u16 y1, u16 x2, u16 y2, u8 color);

/* 1E56:03F5 control-code text interpreter over a NUL-terminated string.
 * Documented controls (viewport.md; verified against UNBTECH_1E56.asm):
 *   0x0D newline/flush (linefeed=1 line(s), anchor reset to col 0)
 *   0x02 flush, then next byte -> bg
 *   0x06 flush, then next byte -> fg
 *   0x09 flush, then next byte -> cursorX; >= width wraps to 0
 *   0x13 pad with spaces to absolute column operand
 *   0x20 word wrap (space; flushes at width and moves the overlong word)
 *   0x00 end (flush pending line with linefeed=0)
 *   bit7 mask byte to 7 bits, process it, then stop after this char
 *   other chars append/wrap; matches [bp-5E] chunk + [bp-32] line buffers.
 * Buffer bounds: internal 256-byte buffers; inputs whose width/line exceeds
 * the cap, or malformed truncated controls, return -1 without OOB access.
 * Returns the number of source bytes consumed before the NUL/stop (a
 * HARNESS API result; the original function's AL return is not a documented
 * interface). The original CBW sign-extension of colour/cursor operand bytes
 * (0x80..0xFF -> sign-extended word) is simplified to the low byte/u16
 * value; live descriptors/scripts use 0x00..0x7F values. */
int text_03f5(TextWindow *w, const u8 *str);

/* Length-bounded 1E56:03F5 variant for byte streams containing embedded 0x00
 * control operands (e.g. the verified DS:0x3EE/0x3FE Yes/No prompt strings,
 * where 0x06 0x00 / 0x02 0x00 are valid fg/bg operands, not terminators).
 * Reads normal chars up to the first 0x00 byte or len, consumes control
 * operands directly within len (including 0x00), and keeps the same flush
 * semantics as text_03f5. Returns consumed byte count or -1 on invalid
 * args/overflow. */
int text_03f5_len(TextWindow *w, const u8 *str, size_t len);

/* 1E56:07CB line flush/draw primitive (linefeed != 0 means line-feed).
 * - cur_y < height: draw line unpadded at (left_x+cur_x, top_y+cur_y) using
 *   00D5 conventions (0x0D resets col to start, row++; glyphs mask 0x7F),
 *   then either linefeed (cur_x=0, cur_y++) or advance cur_x by strlen(line)
 *   (wrapping to cur_x=0, cur_y++ at width).
 * - cur_y >= height: pad/truncate the display copy with spaces to width,
 *   scroll the window up one 8-px text row, clear the bottom text row with
 *   w->bg (01FB), draw the padded line at bottom (top_y+height-1). Linefeed
 *   then sets cur_x=0 and increments the existing cur_y (decoded quirk:
 *   after scroll cur_y can stay >= height and every later call scrolls
 *   again); linefeed==0 adds the ORIGINAL strlen to cur_x, sets cur_y to
 *   height-1 and wraps to (0,height) when cur_x >= width.
 * The original pads/truncates and finally zeroes the caller's mutable line
 * buffer in place; this const API uses an internal display copy and leaves
 * the caller string untouched. Returns 0 on success, -1 on invalid args. */
int text_07cb(TextWindow *w, const char *line, int linefeed);

/* --- 9-patch window frame (1E56:0004 / 1E56:01E7 / 207F:275C) ---
 * Verified against reko/segments/UNBTECH_1E56.asm fn1E56_0004 (1E56:0004),
 * fn1E56_01E7 (1E56:01E7) and UNBTECH_207F.asm fn207F_275C (207F:275C),
 * plus the static EXE descriptor/shape table (file 0x2B9B0, len 0x368).
 * 0004(id) indexes five far pointers at DS:0x4FA4 (+4/id, verified file
 * 0x3F154: offsets 0x350,0x350,0x350,0x338,0x320 with segment 0x285B ==
 * table base selector after relocation): frame ids 0,1,2 -> 0x350; id3 ->
 * 0x338; id4 -> 0x320. Each shape array is 12 words of cell indices 0..7
 * with sentinel 0x00FF (not 0xFFFF):
 *   frame0/1/2: 0,1,6,7, 4,FF, 5,FF, 5,FF, 4,FF
 *   frame3:     2,3,6,7, 4,FF, 5,FF, 5,FF, 4,FF
 *   frame4:     0,1,2,3, 4,FF, 5,FF, 5,FF, 4,FF
 * Corners (0004): shape[0] (leftX-1,topY-1), shape[1]
 * (leftX+width,topY-1), shape[2] (leftX-1,topY+height), shape[3]
 * (leftX+width,topY+height), stamped via 207F:275C. Edges call
 * 01E7(shape,startIdx,x,y,count,dir): top (leftX,topY-1,width,dir1), left
 * (leftX-1,topY,height,dir0), right (leftX+width,topY,height,dir0), bottom
 * (leftX,topY+height,width,dir1), each starting at index 4 or the next index
 * returned by the previous call. 01E7 stamps count cells advancing x if
 * dir!=0 else y; after each stamp idx++ and if shape[idx]==0x00FF it resets
 * idx to the call's startIdx (asm 1E56:0215 `mov ax,[bp+0Ah]`), so each edge
 * segment repeats its own cell; after count cells it advances idx to the
 * next sentinel and returns the word after it (call1 4->6, call2 6->8,
 * call3 8->10, call4 10->12 discarded). Thus top/bottom edges use cell 4
 * and left/right edges cell 5 for all five frame ids.
 * Cell page provenance: BTBORDER.CMP (sha256
 * a4095d7ef9fd31deb470a5932057324ef447476ce5a31ae1aa27f74eb65eeea7, 287 B,
 * format byte 0x01) decoded by original 207F:22F8 row-major signed-repeat
 * RLE (assets.c decode_row_major_22f8; 32000 bytes emitted, FNV-1a
 * 0x06efbe26, only top-left 64x8 px non-zero), then adapter-2 207F:0260
 * nibble->4-plane expansion and boot 0D27:0278 1E56:0AE5(246C:244B,0,0,8)
 * -> 0A3B -> 207F:0313 cell capture: 8 cells of 8 rows x 4 plane bytes
 * (plane0..3, bitmap MSB-first) = 256 bytes (FNV-1a 0x014f3f93, sha256
 * 76687e2c14bc6e9785e018412b8322f4336ec2e43b7d670eb52ce7d065be8c1a).
 * C port: original adapter-2 path 207F:275C writes four A000 bit planes via
 * sequencer map mask 1/2/4/8 (write mode 0), overwriting every pixel of the
 * 8x8 cell; C writes the same EGA colour indices into the shared chunky
 * 320x200 g_fb and clips cells outside the 40x25 grid (inferred safety;
 * original 275C has no clipping). Adapter 0/1/3 planar/CGA cell formats are
 * not modelled (g_fb is the fixed chunky equivalent of adapter 2). */
#define TEXT_FRAME_COUNT 5u
#define TEXT_SHAPE_WORDS 12u
#define TEXT_SHAPE_SENTINEL 0x00FFu
#define TEXT_SHAPE_FRAME4_OFF 0x320u
#define TEXT_SHAPE_FRAME3_OFF 0x338u
#define TEXT_SHAPE_FRAME012_OFF 0x350u
#define TEXT_FRAME_CELL_COUNT 8u
#define TEXT_FRAME_CELL_BYTES 32u
#define TEXT_FRAME_CELL_PAGE_BYTES (TEXT_FRAME_CELL_COUNT * TEXT_FRAME_CELL_BYTES)

/* Verified 8-cell BTBORDER page (256 bytes; cell c at c*32, 8 rows x 4
 * plane bytes). */
extern const u8 text_frame_cells[TEXT_FRAME_CELL_PAGE_BYTES];

/* Frame id (0..4) -> shape-table offset (0x350/0x338/0x320), or -1 for
 * invalid id (original [4FA4] has exactly five far pointers). */
int text_frame_shape_offset(u16 frame_id);

/* Copy the 12-word shape array for frame id 0..4 from t->records into out.
 * Returns 1 on success, 0 on NULL args/invalid id/record range. */
int text_frame_shape(const TextWindowTable *t, u16 frame_id,
                     u16 out[TEXT_SHAPE_WORDS]);

/* 1E56:01E7 shape-run stamper into g_fb at character-cell (x,y): stamp
 * count cells from frame_id's shape starting at start_idx, advancing x when
 * dir!=0 else y, resetting idx to start_idx when the next word is 0x00FF.
 * Returns the index after the next sentinel (original's last call returns
 * 12; caller discards), or -1 on invalid t/frame_id/start_idx. Out-of-range
 * cell indices (>=8) are skipped (C safety). */
int text_frame_shape_run(const TextWindowTable *t, u16 frame_id,
                         u16 start_idx, int x, int y, u16 count, int dir);

/* 1E56:0004(id): draw the 9-patch frame around window w into g_fb using
 * frame id 0..4 shapes from t and the embedded BTBORDER cell page. Draws
 * four corners then top/left/right/bottom edges in original order, clipped
 * to the 40x25 character grid. Returns 1 when drawn, 0 on NULL args or
 * invalid frame id (>4) with g_fb untouched. */
int text_frame_draw(const TextWindowTable *t, const TextWindow *w,
                    u16 frame_id);

/* Colour index (0..15) of pixel (x,y in 0..7) in BTBORDER cell (0..7):
 * plane 0 bit0 .. plane 3 bit3, bit 7-x of each plane byte (MSB=leftmost).
 * Returns 0 for out-of-range arguments. */
u8 text_frame_cell_pixel(u16 cell, u16 x, u16 y);

/* --- Menu / Yes-No input engine (1E56:0B5E, 0800:1A13, 0D1D) ---
 * Verified against reko UNBTECH_1E56.asm fn1E56_0B5E/fn1E56_0D1D,
 * UNBTECH_0800.asm fn0800_1A13 and the original EXE data (DS:0x3EE /
 * DS:0x3FE prompt control strings, below). The engine drives the same
 * chunky g_fb as the text-window renderer. Planar->chunky simplification:
 * fn207F_2B87 on adapter 2 writes each bit-plane under GC5=02 (write mode 2),
 * GC8=FF (bit mask), GC3=18 (XOR), so a pixel's 4-bit EGA colour index is
 * XORed with the menu record colour nibble. In the single-plane chunky
 * framebuffer this is modelled as fb[pixel] ^= (colour & 0x0F) over the
 * exact cell-pixel rectangle (left_x*8, (top_y+y_off+selection)*8, width*8,
 * 8 px high). fn2B87's adapter 0/1/3 branches are not separate in C. */

#define TEXT_MENU_BASE       0x90u  /* menu record table starts after 9 windows */
#define TEXT_MENU_RECORD_SIZE 16u
#define TEXT_MENU_RECORD_COUNT 41u  /* ids 0..40: 0x90..0x31F; shapes @0x320 */
#define TEXT_MENU_FIELD_YOFF 2u
#define TEXT_MENU_FIELD_WIDTH 4u
#define TEXT_MENU_FIELD_ROWS 6u
#define TEXT_MENU_FIELD_SEL 8u
#define TEXT_MENU_FIELD_COLOR 0x0Cu

/* Parsed menu record fields used by 0B5E (+2 yoff, +4 highlight width,
 * +6 row count, +8 selection, +C colour low byte). */
typedef struct {
    u16 id;
    u16 y_off;
    u16 width;
    u16 rows;
    u16 selection;
    u8 colour;
} TextMenuRecord;

/* Read a menu record from t->records at 0x90 + id*16. Returns 1 on success,
 * 0 for NULL/out-of-range id (safety; original 0B5E has no bounds check). */
int text_menu_read(const TextWindowTable *t, u16 menu_id,
                   TextMenuRecord *out);

/* Write a menu record's row count (record +6). The original menu records are
 * live memory shared between the caller and 1E56:0B5E (menu 0x17's count is
 * [56B6]:0206), so a caller that stages a row count must make it visible to
 * the menu engine before text_menu_begin reads the record. Returns 1 on
 * success, 0 for NULL t or a menu_id outside TEXT_MENU_RECORD_COUNT. */
int text_menu_set_rows(TextWindowTable *t, u16 menu_id, u16 rows);

/* Write a menu record's top offset (record +2). 1CD3:0B46-0B5C stores the
 * text cursor Y ([2A0F:374E]) there right before 1E56:0B5E(0x17); 0B5E adds
 * it to every highlight/draw row. Returns 1 on success, 0 for NULL t or a
 * menu_id outside TEXT_MENU_RECORD_COUNT. */
int text_menu_set_top(TextWindowTable *t, u16 menu_id, u16 top);

/* Write a menu record's selection word (record +8). This is the reverse of the
 * 0B5E confirm write: the original menu records are shared live memory, and
 * 1CD3:0B46-0B5C stores 0 there (plus top=374E and rows=D31A+1) before
 * 1E56:0B5E(0x17). A caller that stages a selection must make it visible to
 * the menu engine before text_menu_begin reads the record. Returns 1 on
 * success, 0 for NULL t or a menu_id outside TEXT_MENU_RECORD_COUNT. */
int text_menu_set_selection(TextWindowTable *t, u16 menu_id, u16 sel);

/* XOR highlight bar at record selection `selection` for the current window
 * geometry (207F:2B87 adapter-2 equivalent; see note above). Clipped to the
 * 320x200 screen. */
void text_menu_draw_bar(const TextWindow *w, const TextMenuRecord *rec,
                        u16 selection);

/* 0D1D navigation normalizer over the 16-bit original key word. Exact
 * verified aliases: W/w/8 Up(0xFFB8), X/x/2/` Down(0xFFB0), A/a/4 Left(0xFFB5),
 * D/d/6/0x0C Right(0xFFB3), Q/q/7/\ Home(0xFFB9), Z/z/1 End(0xFFB1),
 * E/e/9 PgUp(0xFFB7), C/c/3 PgDn(0xFFAF), plus the original switch-table
 * quirk '|'->Left; existing arrow words pass through; all else unchanged
 * (including ESC 0x1B, S/s, H/h). */
int text_key_normalize(int key);

/* Convert C GameKey positives 0x80..0xFF (e.g. KEY_UP=0xB8) and negative
 * original codes (-72) into the original 16-bit sign-extended word
 * (0xFFB8); ASCII/other values pass through masked to 16 bits. */
int text_key_canonical(int key);

typedef struct {
    int active;             /* awaiting keys */
    int confirmed;          /* last session confirmed */
    u16 menu_id;
    TextMenuRecord rec;     /* snapshot at begin (selection updated on move) */
    u16 selection;          /* current selection */
    u16 returned;           /* selection on confirm */
    int have_returned;
    int last_key;           /* normalized 16-bit key of last consumed step */
    unsigned open_count;    /* session starts */
    unsigned key_count;     /* keys consumed */
    unsigned move_count;    /* Up/Down moves (including wraps) */
    unsigned bar_count;     /* XOR bar toggles drawn (2 per move) */
    unsigned confirm_count; /* confirms */
    unsigned ignored_count; /* non-move/non-confirm keys */
} TextMenuState;

/* Begin 0B5E on menu_id: reads the record from t->records, clamps an
 * out-of-range stored selection back to 0 (writing record+8 as original
 * 0B9B does; original demo/replay flags 3938/458C are not modelled), stores
 * the record snapshot into st and draws the initial highlight bar. The
 * blocking 0800:2A2B pre-drain is a no-op for staged input. Returns 1 on
 * success, 0 on invalid args/id (st zeroed). */
int text_menu_begin(TextWindowTable *t, const TextWindow *w, u16 menu_id,
                    TextMenuState *st);

/* Feed one raw key to the active 0B5E session. Normalizes via canonical +
 * 0D1D. Enter(0x0D)/Space(0x20) confirm: writes the chosen selection to
 * record+8, fills st->returned, clears active and returns 1. Up/Down
 * (0xFFB8/0xFFB0) XOR-toggle the old bar, adjust with wrap, and XOR-toggle
 * the new bar (returns 0). Other keys (including ESC 0x1B) are ignored with
 * no redraw and return 0. Returns -1 on invalid/inactive state. */
int text_menu_step(TextWindowTable *t, const TextWindow *w, TextMenuState *st,
                   int key);

/* Key source for blocking helper: returns the next raw key, or <0 when no
 * key is available. */
typedef int (*TextKeySource)(void *ctx);

/* Blocking 0B5E wrapper over text_menu_begin/text_menu_step. Returns 1 when
 * confirmed (stores selection in *out_selected if non-NULL), 0 when the
 * source returned <0 (session state is local and discarded), -1 on invalid
 * arguments/state. For pausing/incremental use text_menu_begin/step. */
int text_menu_run(TextWindowTable *t, const TextWindow *w, u16 menu_id,
                  TextKeySource src, void *ctx, int *out_selected);

/* Verified 0800:1A13 Yes/No prompt control strings, copied byte-for-byte
 * from UNBTECH.exe DS:0x3EE (file 0x3A59E, default-Yes highlighted: "Yes"
 * fg=0 bg=0x0E, " No" fg=0x0F bg=0) and DS:0x3FE (file 0x3A5AE, default-No
 * highlighted: "Yes " normal, "No" fg=0 bg=0x0E, then fg=0F bg=0). Both
 * begin with 0x0D and end with NUL. */
extern const u8 text_yesno_prompt_yes[16];
extern const u8 text_yesno_prompt_no[18];

typedef struct {
    int active;
    int default_yes;      /* 1 from F6 (0800:1A13(1)); direct callers may use 0 */
    int answer;           /* current/default answer: 1 Yes, 0 No */
    int returned;         /* final answer once confirmed */
    int have_returned;
    u16 saved_fg;         /* [5388]:37FE saved across the prompt */
    unsigned key_count;
    unsigned redraw_count;
    unsigned confirm_count;
    int last_key;
} TextYesNoState;

/* Begin 0800:1A13: save window fg, render the default prompt string into the
 * current window via text_03f5_len (when width/height are valid; the
 * verified prompt bytes contain embedded 0x00 fg/bg operands, so the
 * length-bounded variant is required), active=1.
 * Returns 1 even if the window cannot render (keys still drive the answer),
 * 0 on NULL w/st. */
int text_yesno_begin(TextWindow *w, int default_yes, TextYesNoState *st);

/* Feed one raw key: normalizes; Y/y -> Yes, N/n -> No, Left(0xFFB5)->Yes,
 * Right(0xFFB3)->No (redraw, still waiting), Enter(0x0D)/Space(0x20) ->
 * confirm current answer. Every key decrements window cur_y (original word
 * decrement) and redraws the prompt with the current answer; on confirm the
 * saved fg is restored (original restores only fg; bg remains as set by the
 * prompt). Returns 1 when confirmed (st->returned/answer set), 0 while
 * waiting, -1 on invalid/inactive state. */
int text_yesno_step(TextWindow *w, TextYesNoState *st, int key);

/* Blocking 0800:1A13 wrapper. Returns 1 completed (answer in *out_answer if
 * non-NULL), 0 when source returned <0 (state local/discarded), -1 invalid.
 * For pausing/incremental use text_yesno_begin/step. */
int text_yesno_run(TextWindow *w, int default_yes, TextKeySource src,
                   void *ctx, int *out_answer);

#endif /* BTECH_FONT_H */
