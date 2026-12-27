/* BattleTech CHI C recreation — 1E56:03F5 text-path font renderer.
 * See font.h for the glyph model, provenance, and the OPEN glyph-data note. */
#include "font.h"
#include "render.h"

#include <string.h>

u8 font_table[FONT_TABLE_SIZE];

void font_table_set(const u8 *src)
{
    memcpy(font_table, src, FONT_TABLE_SIZE);
}

/* Selects the glyph blitter for the boot adapter index.
 * Original: fn1F3D_00D5 dispatch (1F3D:0186/0199/01BA/01D1). */
FontBlitPath font_dispatch(u16 adapter)
{
    /* l1F3D_0186: w4FBA == 0 -> 2209. */
    if (adapter == 0)
        return FONT_BLIT_CGA_ODD;
    /* l1F3D_0199: w4FBA == 1 -> 21A8. */
    if (adapter == 1)
        return FONT_BLIT_CGA_EVEN;
    /* l1F3D_01BA: w4FBA == 2 -> 2251. */
    if (adapter == 2)
        return FONT_BLIT_PLANE;
    /* l1F3D_01D1 (else): -> 22A5. */
    return FONT_BLIT_CHUNKY;
}

/* Byte offset of a character's glyph in the table.
 * Original: fn1F3D_00D5 (1F3D:013F: `and ax,7Fh; shl ax,3`). */
u16 font_glyph_off(u8 ch)
{
    return (u16)((ch & 0x7Fu) * 8u);
}

/* Parses the 6 entry words [BP+6]..[BP+10] into the 00D5 argument frame.
 * Original: fn1F3D_00D5 prologue slot order ([BP+6]=str offset,
 * [BP+8]=str segment, [BP+0A]=col, [BP+0C]=row, [BP+0E]=fg, [BP+10]=bg;
 * colors confirmed via the fn207F_2127 chain into [0xB772]/[0xB775]). */
FontArgs00D5 font_00d5_parse(const u16 w[6])
{
    FontArgs00D5 a;
    a.str_off = w[0];
    a.str_seg = w[1];
    a.col = w[2];
    a.row = w[3];
    a.fg = w[4];
    a.bg = w[5];
    return a;
}

/* One 2251 glyph call.
 * Original: fn1F3D_01C1 push sequence + fn207F_2251. */
void font_blit8_2251(u8 *plane, const u8 *table, u8 ch,
                     u16 x_col, u16 y_base, u8 fg_bit, u8 bg_bit)
{
    /* l207F_2251 prologue: `mov di,[BP+0A]; add di,ax` with ax = y_base,
     * i.e. di = x_col + y_base (col arrives in [BP+0A] via the 01C1 push
     * of [bp-8h], y_base arrives in [BP+8] via the push of [bp-0Ah]). */
    font_blit8_mask(plane, (u16)(x_col + y_base), table, ch, fg_bit, bg_bit);
}

/* Chunky 8x8 glyph write.
 * Original: fn207F_22A5 (207F:22A5). */
void font_blit8_chunky(u8 *dst, u16 dst_off, const u8 *table, u8 ch,
                       u8 fg, u8 bg)
{
    /* l207F_22D2: `lodsb` 8 glyph rows (`dec bl; jnz` over bl = 8). */
    u16 si = font_glyph_off(ch);
    u16 di = dst_off;
    int row;
    for (row = 0; row < 8; row++) {
        /* l207F_22D6: `shl al,1; jc 22E3h` over cx = 8 bits, MSB first. */
        u8 al = table[si++];
        int cx;
        for (cx = 0; cx < 8; cx++) {
            u8 top = (u8)(al & 0x80u);
            al = (u8)(al << 1);
            /* l207F_22E3 (carry): fg else (l207F_22DA) bg. */
            dst[di++] = top ? fg : bg;
        }
        /* l207F_22E9: `add di,138h` (320 - 8: next scanline). */
        di = (u16)(di + 0x138u);
    }
}

/* 1bpp mask writer (2251 core, planes caller-managed). Both GC passes run
 * unconditionally (no skips in l207F_2286), so per plane and per pixel the
 * net effect is a STORE: out = mask ? fg_bit : bg_bit, where fg_bit/bg_bit
 * are the caller's per-plane color bits (the original programs these via
 * GC set/reset + bit mask: `out 0x3CE,0x0205` = write mode 2,
 * mask = glyph byte for the fg `xchg`, `~mask` for the bg `xchg`,
 * fg = [0xB772] via bl, bg = [0xB775] via bh, `add di,0x28` per row).
 * The two passes compose as: fg pass selects glyph pixels, bg pass selects
 * the rest; masked-off pixels keep the latch inside each pass, but across
 * both passes every pixel is written.
 * Original: fn207F_2251 (207F:2251). */
void font_blit8_mask(u8 *plane, u16 dst_off, const u8 *table, u8 ch,
                     u8 fg_bit, u8 bg_bit)
{
    /* si = glyph arg + 0xA661; 8 rows (`mov cx,8; loop 2286h`). */
    u16 si = font_glyph_off(ch);
    u16 di = dst_off;
    int row;
    for (row = 0; row < 8; row++) {
        /* `mov ah,[si]` = mask for the fg pass, `not ah` for the bg pass. */
        u8 mask = table[si++];
        u8 out = 0;
        int b;
        /* Bit 7 first (MSB = leftmost pixel, cf. the shl/jc blitters). */
        for (b = 7; b >= 0; b--) {
            u8 m = (u8)((mask >> (unsigned)b) & 1u);
            /* fg pass writes fg_bit where m=1, bg pass writes bg_bit
             * where m=0; every pixel is written by exactly one pass. */
            u8 nb = m ? (u8)(fg_bit & 1u) : (u8)(bg_bit & 1u);
            out |= (u8)(nb << (unsigned)b);
        }
        plane[di] = out;
        /* `add di,28h`: next 40-byte row. */
        di = (u16)(di + 0x28u);
    }
}

/* CGA masked word writer (one 2209 iteration).
 * Original: fn207F_2209 inner body (207F:2233). */
u16 font_cga_mask_word(u16 glyph_word, u16 fg_mask, u16 bg_mask)
{
    /* `mov bx,ax; and ax,bp; not bx; and bx,[0B776h]; or ax,bx`. */
    u16 keep = (u16)(glyph_word & fg_mask);
    u16 fill = (u16)((u16)~glyph_word & bg_mask);
    return (u16)(keep | fill);
}

/* Mode-0 table expansion (tB764 == 0): bit -> 2bpp pair, `or al,3`.
 * Original: fn207F_2CF7 path at 207F:2D39. */
void font_expand_cga(const u8 *src, u16 *dst)
{
    /* Forward-indexed equivalent of the descending walk: dst[k] expands
     * src[0x3FF-k] for k = 0..1022 (src[0] skipped, mirroring the
     * si != base exit quirk documented in font.h). */
    unsigned k;
    for (k = 0; k < 0x3FFu; k++) {
        u8 bl = src[0x03FFu - k];
        u16 ax = 0;
        int cx;
        for (cx = 0; cx < 8; cx++) {
            /* `shl ax,1; shl ax,1` (make room for the 2-bit pair). */
            ax = (u16)(ax << 2);
            /* `shl bl,1` (next source bit into carry). */
            u8 carry = (u8)(bl & 0x80u);
            bl = (u8)(bl << 1);
            /* `jnc 2D4Eh` else `or al,3`. */
            if (carry)
                ax |= 0x0003u;
        }
        dst[k] = ax;
    }
}

/* Mode-1 table expansion (tB764 == 1): 2D64 maps 4 bits -> 4 nibbles.
 * Original: fn207F_2D64 (207F:2D64: bit -> `or al,0F0h` / `or al,0Fh` /
 * `or ah,0F0h` / `or ah,0Fh`, `stosw`), two calls per source byte. */
void font_expand_ega(const u8 *src, u8 *dst)
{
    /* Same descending walk with the base+0 skip: dst runs forward here
     * (8 nibble-bytes per source byte, src[0x3FF-k] -> dst[8*k..8*k+8]). */
    unsigned k;
    for (k = 0; k < 0x3FFu; k++) {
        u8 bl = src[0x03FFu - k];
        int call;
        for (call = 0; call < 2; call++) {
            /* One 2D64 call: top 4 bits -> ax nibbles, LE stored.
             * `or al,0F0h` = al-hi (ax 0x00F0) from bit7;
             * `or al,0Fh` = al-lo (ax 0x000F) from bit6;
             * `or ah,0F0h` = ah-hi (ax 0xF000) from bit5;
             * `or ah,0Fh` = ah-lo (ax 0x0F00) from bit4. */
            u16 ax = 0;
            if (bl & 0x80u) ax |= 0x00F0u;
            if (bl & 0x40u) ax |= 0x000Fu;
            if (bl & 0x20u) ax |= 0xF000u;
            if (bl & 0x10u) ax |= 0x0F00u;
            bl = (u8)(bl << 4);
            dst[(k * 8u) + (unsigned)(call * 2)] = (u8)(ax & 0xFFu);
            dst[(k * 8u) + (unsigned)(call * 2) + 1u] = (u8)(ax >> 8);
        }
    }
}

/* 00D5 cell addressing.
 * Original: fn1F3D_00D5 (1F3D:010A/011C/01D1). */
FontCellPos font_cell_pos(u16 adapter, u16 col, u16 row)
{
    FontCellPos p;
    /* l1F3D_010A: adapter 3 line stride is 0xA00, else 0x140. */
    p.row_stride = (adapter == 3) ? 0x0A00u : 0x0140u;
    if (adapter == 3) {
        /* l1F3D_01D1: x = col * 8 (chunky pixels). */
        p.x = (u16)(col * 8u);
    } else {
        /* l1F3D_01C1 (adapter 2): x = col (1bpp bytes). CGA paths
         * scale differently (2209: x*2, 21A8: x*4) and are OPEN here. */
        p.x = col;
    }
    /* l1F3D_010A: line base = row * 0x140 in all paths. */
    p.y_base = (u16)(row * 0x0140u);
    return p;
}

/* ------------------------------------------------------------------ */
/* Text-window engine (1E56:0281/0388/03F5/07CB).                      */
/* Original: reko UNBTECH_1E56.asm/.c; see font.h and viewport.md.      */
/* Framebuffer: g_fb 320x200 chunky indices via font_blit8_chunky and   */
/* font_table (the recreation's single-plane/chunky convention).        */
/* ------------------------------------------------------------------ */

static u16 tw_rd16(const u8 *p)
{
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static void tw_wr16(u8 *p, u16 v)
{
    p[0] = (u8)(v & 0xFFu);
    p[1] = (u8)(v >> 8);
}

/* Static EXE descriptor/shape table: file offset 0x2B9B0, length 0x368,
 * sha256 2791222fa8e7b04d56e3e9860371c5f407bc091b2e275c325b372bbedd33af4f
 * (from the verified UNBTECH.exe fixture; window records 0..8 at 0..0x8F,
 * menus at 0x90, shapes at 0x320..0x367). */
static const u8 TEXT_DESC_EXE_TABLE[TEXT_DESC_TABLE_LEN] = {
    0x00, 0x00, 0x00, 0x00, 0x28, 0x00, 0x19, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x0F, 0x00, 0x19, 0x00, 0x09, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x01, 0x00, 0x26, 0x00, 0x17, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x0D, 0x00, 0x0B, 0x00, 0x0B, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x01, 0x00, 0x0B, 0x00, 0x0B, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x01, 0x00, 0x1D, 0x00, 0x10, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x01, 0x00, 0x19, 0x00, 0x17, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0E, 0x00, 0x0A, 0x00, 0x19, 0x00, 0x05, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x19, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x02, 0x00, 0x26, 0x00, 0x14, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x19, 0x00, 0x08, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x0B, 0x00, 0x0B, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x19, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x0A, 0x00, 0x01, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x02, 0x00, 0x19, 0x00, 0x02, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x19, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x07, 0x00, 0x19, 0x00, 0x05, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x04, 0x00, 0x19, 0x00, 0x04, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x13, 0x00, 0x19, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x10, 0x00, 0x19, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0A, 0x00, 0x19, 0x00, 0x04, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x09, 0x00, 0x19, 0x00, 0x06, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x09, 0x00, 0x19, 0x00, 0x05, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x05, 0x00, 0x19, 0x00, 0x04, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0B, 0x00, 0x19, 0x00, 0x07, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0A, 0x00, 0x19, 0x00, 0x04, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x09, 0x00, 0x19, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x06, 0x00, 0x19, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x19, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x05, 0x00, 0x19, 0x00, 0x06, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x06, 0x00, 0x19, 0x00, 0x02, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x19, 0x00, 0x07, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x08, 0x00, 0x19, 0x00, 0x02, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0E, 0x00, 0x19, 0x00, 0x05, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0B, 0x00, 0x19, 0x00, 0x08, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0E, 0x00, 0x19, 0x00, 0x06, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0E, 0x00, 0x19, 0x00, 0x07, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0E, 0x00, 0x19, 0x00, 0x02, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0A, 0x00, 0x19, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x08, 0x00, 0x19, 0x00, 0x02, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0E, 0x00, 0x19, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x19, 0x00, 0x06, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x19, 0x00, 0x06, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x07, 0x00, 0x19, 0x00, 0x02, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x0D, 0x00, 0x19, 0x00, 0x02, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x04, 0x00, 0x10, 0x00, 0x14, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x19, 0x00, 0x03, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x19, 0x00, 0x08, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x0B, 0x00, 0x07, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x0E, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0xFF, 0x00, 0x05, 0x00, 0xFF, 0x00,
    0x05, 0x00, 0xFF, 0x00, 0x04, 0x00, 0xFF, 0x00, 0x02, 0x00, 0x03, 0x00, 0x06, 0x00, 0x07, 0x00,
    0x04, 0x00, 0xFF, 0x00, 0x05, 0x00, 0xFF, 0x00, 0x05, 0x00, 0xFF, 0x00, 0x04, 0x00, 0xFF, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x06, 0x00, 0x07, 0x00, 0x04, 0x00, 0xFF, 0x00, 0x05, 0x00, 0xFF, 0x00,
    0x05, 0x00, 0xFF, 0x00, 0x04, 0x00, 0xFF, 0x00,
};

void text_descriptors_defaults(TextWindowTable *t)
{
    if (!t)
        return;
    memcpy(t->records, TEXT_DESC_EXE_TABLE, TEXT_DESC_TABLE_LEN);
    t->current_id = 0;
    t->have_current = 0;
}

int text_descriptors_stage(TextWindowTable *t, const u8 *records, size_t len)
{
    if (!t || !records || len == 0 || len > (size_t)TEXT_DESC_TABLE_LEN)
        return 0;
    memset(t->records, 0, sizeof t->records);
    memcpy(t->records, records, len);
    t->current_id = 0;
    t->have_current = 0;
    return 1;
}

int text_window_select(TextWindowTable *t, TextWindow *live, u16 id)
{
    const u8 *rec;
    u8 *prev;
    if (!t || !live || id >= TEXT_DESC_WINDOW_RECORDS)
        return 0;
    if (t->have_current) {
        if (t->current_id >= TEXT_DESC_WINDOW_RECORDS)
            return 0;
        prev = t->records +
               (size_t)t->current_id * (size_t)TEXT_WINDOW_RECORD_SIZE;
        /* Original 1E56:0293..02E4: save live [37FE] fg, [377E] bg,
         * [3748] cursorX, [374E] cursorY into previous record words
         * +8/+0A/+0C/+0E before loading the new descriptor. */
        tw_wr16(prev + 8u, (u16)live->fg);
        tw_wr16(prev + 10u, (u16)live->bg);
        tw_wr16(prev + 12u, live->cur_x);
        tw_wr16(prev + 14u, live->cur_y);
    }
    t->current_id = id;
    t->have_current = 1;
    rec = t->records + (size_t)id * (size_t)TEXT_WINDOW_RECORD_SIZE;
    text_window_load(live, rec);
    return 1;
}

void text_window_load(TextWindow *w, const u8 *rec)
{
    if (!w || !rec)
        return;
    /* Original 1E56:0281: copies descriptor +0..+E into live window words.
     * The [4FA2] save-back of the outgoing window is caller state, not here. */
    w->left_x = tw_rd16(rec + 0);
    w->top_y = tw_rd16(rec + 2);
    w->width = tw_rd16(rec + 4);
    w->height = tw_rd16(rec + 6);
    w->fg = (u8)tw_rd16(rec + 8);
    w->bg = (u8)tw_rd16(rec + 10);
    w->cur_x = tw_rd16(rec + 12);
    w->cur_y = tw_rd16(rec + 14);
}

/* Fill an exclusive-end pixel rect with a colour, clipped to the screen.
 * Inferred safety: the original 01FB assumes the caller passes in-range
 * inclusive pixel endpoints. */
static void tw_fill_rect(u32 x0, u32 y0, u32 x1, u32 y1, u8 color)
{
    u32 y;
    if (x0 >= SCREEN_W || y0 >= SCREEN_H || x0 >= x1 || y0 >= y1)
        return;
    if (x1 > SCREEN_W)
        x1 = SCREEN_W;
    if (y1 > SCREEN_H)
        y1 = SCREEN_H;
    for (y = y0; y < y1; y++)
        memset(g_fb + y * SCREEN_W + x0, color, (size_t)(x1 - x0));
}

void text_window_clear(TextWindow *w)
{
    if (!w)
        return;
    /* Original 1E56:0388: 1F3D:01FB from (leftX*8,topY*8) to
     * ((leftX+width)*8-1,(topY+height)*8-1) in bg, then zero the text cursor
     * [56E2]:3748 / [56E4]:374E. */
    if (w->width != 0 && w->height != 0) {
        u32 x0 = (u32)w->left_x * 8u;
        u32 y0 = (u32)w->top_y * 8u;
        u32 x1 = ((u32)w->left_x + (u32)w->width) * 8u;
        u32 y1 = ((u32)w->top_y + (u32)w->height) * 8u;
        tw_fill_rect(x0, y0, x1, y1, w->bg);
    }
    w->cur_x = 0;
    w->cur_y = 0;
}

void text_fill_rect_1fb(u16 x1, u16 y1, u16 x2, u16 y2, u8 color)
{
    if (x2 < x1 || y2 < y1)
        return;
    tw_fill_rect(x1, y1, (u32)x2 + 1u, (u32)y2 + 1u, color);
}

/* One glyph cell at absolute character cell (col,row), clipped to 40x25. */
static void tw_blit_cell(u16 col, u16 row, u8 ch, u8 fg, u8 bg)
{
    u16 off;
    if (col >= SCREEN_W / 8u || row >= SCREEN_H / 8u)
        return;
    off = (u16)((u32)row * 8u * SCREEN_W + (u32)col * 8u);
    /* 22A5-model blitter: 8 rows, 320-px stride, fg/bg indices. */
    font_blit8_chunky(g_fb, off, font_table, ch, fg, bg);
}

/* 00D5-style line draw: bytes until NUL, 0x0D resets column to the start
 * column and advances the row, other bytes draw glyph (byte & 0x7F).
 * start_col/start_row are relative to the window's top-left cell.
 * Clipping (inferred safety) mirrors the original's selector/adapter split
 * simplified to the recreation's fixed 320x200 chunky screen. */
static void tw_draw_line(const TextWindow *w, const u8 *s,
                         u16 start_col, u16 start_row)
{
    u16 col = start_col;
    u16 row = start_row;
    while (*s != 0) {
        u8 ch = *s++;
        if (ch == 0x0Du) {
            col = start_col;
            row++;
            continue;
        }
        tw_blit_cell((u16)(w->left_x + col),
                     (u16)(w->top_y + row), ch, w->fg, w->bg);
        col++;
    }
}

size_t font_draw_00d5(u16 col, u16 row, u8 fg, u8 bg,
                      const u8 *str, size_t len)
{
    size_t pos = 0;
    u16 x = col;
    const u16 margin = (u16)(SCREEN_W / 8u);
    if (!str)
        return 0;
    while (pos < len) {
        u8 c = str[pos];
        if (c == 0x00u)
            break;              /* 1F3D:01F7: NUL ends the string */
        if (c == 0x0Du) {       /* 1F3D:011C: newline -> start col, row++ */
            pos++;
            x = col;
            row++;
            continue;
        }
        /* 1F3D:015B: cmp [bp+0Ah],[4FB8h]-1; jle draw else reset col and
         * advance the row (and [4FBE]++, a wrap counter not modelled). */
        if (x >= margin) {
            x = col;
            row++;
        }
        /* 1F3D:013F: fetch, and 7Fh, shl 3 -> glyph offset. */
        tw_blit_cell(x, row, (u8)(c & 0x7Fu), fg, bg);
        x++;
        pos++;
    }
    return pos;
}

/* Scroll window content up one 8-px text row, then clear the bottom 8-px
 * row with bg. Original 1E56:07CB calls 207F:245C (adapter-dependent
 * A000/A000-0xA00/B800 copy) then 1F3D:01FB on the bottom row. In g_fb the
 * same operation is a row memmove + bg fill, clipped to the screen. */
static void tw_scroll_up(const TextWindow *w)
{
    u32 x0 = (u32)w->left_x * 8u;
    u32 x1 = ((u32)w->left_x + (u32)w->width) * 8u;
    u32 y0 = (u32)w->top_y * 8u;
    u32 hpx = (u32)w->height * 8u;
    u32 y;
    if (x0 >= SCREEN_W || y0 >= SCREEN_H || x0 >= x1 || hpx == 0)
        return;
    if (x1 > SCREEN_W)
        x1 = SCREEN_W;
    if (y0 + hpx > SCREEN_H)
        hpx = SCREEN_H - y0;
    {
        size_t row_bytes = (size_t)(x1 - x0);
        if (hpx > 8u) {
            for (y = 0; y < hpx - 8u; y++)
                memmove(g_fb + (y0 + y) * SCREEN_W + x0,
                        g_fb + (y0 + y + 8u) * SCREEN_W + x0, row_bytes);
        }
        /* Clear the bottom text row (last min(8,hpx) scanlines). */
        {
            u32 clear_from = (hpx >= 8u) ? (hpx - 8u) : 0u;
            for (y = clear_from; y < hpx; y++)
                memset(g_fb + (y0 + y) * SCREEN_W + x0, w->bg,
                       row_bytes);
        }
    }
}

int text_07cb(TextWindow *w, const char *line, int linefeed)
{
    size_t len;
    if (!w || !line)
        return -1;
    if (w->width == 0 || w->height == 0 ||
        w->width >= TEXT_WINDOW_LINE_CAP)
        return -1;
    len = strlen(line);

    if (w->cur_y < w->height) {
        /* Non-scroll path (Original 1E56:09AB): draw inline at
         * (leftX+curX, topY+curY), no padding. */
        tw_draw_line(w, (const u8 *)line, w->cur_x, w->cur_y);
        if (linefeed != 0) {
            w->cur_x = 0;
            w->cur_y++;
        } else {
            w->cur_x = (u16)(w->cur_x + len);
            if (w->cur_x >= w->width) {
                w->cur_x = 0;
                w->cur_y++;
            }
        }
    } else {
        /* Scroll path (Original 1E56:07ED): pad/truncate the display copy
         * to exactly width chars, scroll up one text row, clear the bottom
         * row with bg, draw padded line at bottom row. The original does
         * this in place on the caller's line buffer and finally sets
         * line[0]=0; this const API keeps that mutation internal. */
        char pad[TEXT_WINDOW_LINE_CAP];
        size_t i;
        for (i = 0; i < (size_t)w->width; i++)
            pad[i] = (i < len) ? line[i] : ' ';
        pad[w->width] = '\0';

        tw_scroll_up(w);
        tw_draw_line(w, (const u8 *)pad, 0, (u16)(w->height - 1));

        if (linefeed != 0) {
            /* Original 1E56:0985 -> 0A1F: cur_x=0, cur_y++ (from the
             * existing >= height value), no clamp to height-1. */
            w->cur_x = 0;
            w->cur_y++;
        } else {
            /* Original 1E56:098C: cur_x += ORIGINAL strlen(line),
             * cur_y = height-1, then the shared 0A0C width check. */
            w->cur_x = (u16)(w->cur_x + len);
            w->cur_y = (u16)(w->height - 1);
            if (w->cur_x >= w->width) {
                w->cur_x = 0;
                w->cur_y++;
            }
        }
    }
    return 0;
}

/* Bounded append of a C string (no NUL copied): dst[dlen..] += src. */
static int tw_append(char *dst, size_t *dlen, const char *src, size_t slen)
{
    if (*dlen + slen >= TEXT_WINDOW_LINE_CAP)
        return 0;
    if (slen > 0)
        memcpy(dst + *dlen, src, slen);
    *dlen += slen;
    dst[*dlen] = '\0';
    return 1;
}

static int text_03f5_impl(TextWindow *w, const u8 *str, size_t len, int bounded)
{
    char chunk[TEXT_WINDOW_LINE_CAP];
    char line[TEXT_WINDOW_LINE_CAP];
    size_t chunk_len = 0, line_len = 0;
    size_t pos = 0;
    /* Original locals: [bp-8] chunk len, [bp-32] accumulated line,
     * [bp-5E] current chunk, [bp-6] input index, [bp-60] line anchor
     * (line start col + accumulated line length), [bp-2] stop flag. */
    u16 line_col;
    int stop = 0;

    if (!w || !str)
        return -1;
    if (w->width == 0 || w->height == 0 ||
        w->width >= TEXT_WINDOW_LINE_CAP)
        return -1;

    chunk[0] = '\0';
    line[0] = '\0';
    line_col = w->cur_x; /* 1E56:0419 anchor initialized from cursorX */

    for (;;) {
        u8 c;
        if (stop)
            break;
        if (bounded ? (pos >= len || str[pos] == 0) : (str[pos] == 0))
            break;
        c = str[pos++];
        /* 1E56:0428: bit7 -> clear bit, set stop-after-this-char. */
        if ((c & 0x80u) != 0) {
            c = (u8)(c & 0x7Fu);
            stop = 1;
        }

        if (c == 0x0Du) {
            /* 0x0D newline/flush (1E56:043D): if chunk fits on the line,
             * append to line and flush linefeed=1; else flush line then
             * chunk both linefeed=1. Anchor resets to 0. */
            chunk[chunk_len] = '\0';
            if ((u32)line_col + (u32)chunk_len <= (u32)w->width) {
                if (!tw_append(line, &line_len, chunk, chunk_len))
                    return -1;
                if (text_07cb(w, line, 1) != 0)
                    return -1;
                line_len = 0; line[0] = '\0';
            } else {
                if (text_07cb(w, line, 1) != 0)
                    return -1;
                line_len = 0; line[0] = '\0';
                if (text_07cb(w, chunk, 1) != 0)
                    return -1;
            }
            chunk_len = 0; chunk[0] = '\0';
            line_col = 0;
            continue;
        }

        if (c == 0x02u || c == 0x06u || c == 0x09u) {
            /* 0x02/0x06/0x09 flush (linefeed=0, overflow linefeed=1 then
             * chunk linefeed=0), then consume next byte as bg/fg/cursorX. */
            const int is_bg = (c == 0x02u);
            const int is_fg = (c == 0x06u);
            u8 op;
            chunk[chunk_len] = '\0';
            if ((u32)line_col + (u32)chunk_len <= (u32)w->width) {
                if (!tw_append(line, &line_len, chunk, chunk_len))
                    return -1;
                if (text_07cb(w, line, 0) != 0)
                    return -1;
                line_len = 0; line[0] = '\0';
            } else {
                if (text_07cb(w, line, 1) != 0)
                    return -1;
                line_len = 0; line[0] = '\0';
                if (text_07cb(w, chunk, 0) != 0)
                    return -1;
            }
            chunk_len = 0; chunk[0] = '\0';
            line_col = w->cur_x;
            if (bounded ? (pos >= len) : (str[pos] == 0))
                break; /* malformed truncated control (safe stop) */
            op = str[pos++];
            if (is_bg) {
                w->bg = op;
            } else if (is_fg) {
                w->fg = op;
            } else {
                w->cur_x = (u16)op;
                /* 1E56:0622: >= width wraps cursorX/anchor to 0. */
                if (w->cur_x >= w->width) {
                    w->cur_x = 0;
                    line_col = 0;
                } else {
                    line_col = w->cur_x;
                }
            }
            continue;
        }

        if (c == 0x13u) {
            /* 0x13 pad-to-column (1E56:0631). If cursorX >= target, skip
             * entirely (pending chunk stays); else pad spaces to target,
             * append chunk to line and advance anchor by its length. */
            u16 target;
            if (bounded ? (pos >= len) : (str[pos] == 0))
                break; /* malformed truncated control (safe stop) */
            target = (u16)str[pos++];
            if (w->cur_x < target) {
                u32 n = (u32)target - (u32)w->cur_x;
                if ((u32)chunk_len + n >= TEXT_WINDOW_LINE_CAP)
                    return -1;
                while (n-- > 0)
                    chunk[chunk_len++] = ' ';
                chunk[chunk_len] = '\0';
                if (!tw_append(line, &line_len, chunk, chunk_len))
                    return -1;
                line_col = (u16)(line_col + chunk_len);
                chunk_len = 0; chunk[0] = '\0';
            }
            continue;
        }

        if (c == 0x20u) {
            /* 0x20 word wrap (1E56:0693). si = anchor + chunk_len. */
            u32 si = (u32)line_col + (u32)chunk_len;
            if ((u32)w->width >= si) {
                if ((u32)w->width != si && si != 0) {
                    if (chunk_len + 1 >= TEXT_WINDOW_LINE_CAP)
                        return -1;
                    chunk[chunk_len++] = ' ';
                    chunk[chunk_len] = '\0';
                }
                if (!tw_append(line, &line_len, chunk, chunk_len))
                    return -1;
                line_col = (u16)(line_col + chunk_len);
                chunk_len = 0; chunk[0] = '\0';
            } else {
                /* Overflow: append space to chunk, flush accumulated line
                 * linefeed=1, anchor=0, copy chunk to line, skip following
                 * input spaces, anchor += chunk_len, chunk=0 (0685). */
                if (chunk_len + 1 >= TEXT_WINDOW_LINE_CAP)
                    return -1;
                chunk[chunk_len++] = ' ';
                chunk[chunk_len] = '\0';
                if (text_07cb(w, line, 1) != 0)
                    return -1;
                line_len = 0; line[0] = '\0';
                line_col = 0;
                memcpy(line, chunk, chunk_len + 1);
                line_len = chunk_len;
                if (bounded) {
                    while (pos < len && str[pos] == 0x20u)
                        pos++;
                } else {
                    while (str[pos] == 0x20u)
                        pos++;
                }
                line_col = (u16)(line_col + chunk_len);
                chunk_len = 0; chunk[0] = '\0';
            }
            continue;
        }

        /* Ordinary character. 1E56:070C: width-1 > chunk_len -> append;
         * else flush a full/off-edge chunk. */
        if ((u32)(w->width - 1u) > (u32)chunk_len) {
            if (chunk_len + 1 >= TEXT_WINDOW_LINE_CAP)
                return -1;
            chunk[chunk_len++] = (char)c;
            chunk[chunk_len] = '\0';
        } else {
            if (line_len != 0) {
                if (text_07cb(w, line, 1) != 0)
                    return -1;
                line_len = 0; line[0] = '\0';
            }
            if (chunk_len + 1 >= TEXT_WINDOW_LINE_CAP)
                return -1;
            chunk[chunk_len++] = (char)c;
            chunk[chunk_len] = '\0';
            if (!tw_append(line, &line_len, chunk, chunk_len))
                return -1;
            if (text_07cb(w, line, 1) != 0)
                return -1;
            line_len = 0; line[0] = '\0';
            chunk_len = 0; chunk[0] = '\0';
            line_col = 0;
        }
    }

    /* End flush (1E56:0768): if chunk or line not empty, fits -> append and
     * 07CB(line, linefeed=0); overflow -> 07CB(line,1) then 07CB(chunk,0). */
    if (chunk_len != 0 || line_len != 0) {
        chunk[chunk_len] = '\0';
        if ((u32)line_col + (u32)chunk_len <= (u32)w->width) {
            if (!tw_append(line, &line_len, chunk, chunk_len))
                return -1;
            if (text_07cb(w, line, 0) != 0)
                return -1;
        } else {
            if (text_07cb(w, line, 1) != 0)
                return -1;
            if (text_07cb(w, chunk, 0) != 0)
                return -1;
        }
    }
    return (int)pos;
}

int text_03f5(TextWindow *w, const u8 *str)
{
    if (!w || !str)
        return -1;
    return text_03f5_impl(w, str, 0u, 0);
}

int text_03f5_len(TextWindow *w, const u8 *str, size_t len)
{
    if (!w || !str || len == 0u)
        return -1;
    return text_03f5_impl(w, str, len, 1);
}

/* ------------------------------------------------------------------ */
/* 9-patch window frame (1E56:0004/01E7, 207F:275C) + BTBORDER cells.  */
/* See font.h for verified provenance and the planar->chunky note.     */
/* ------------------------------------------------------------------ */

/* Verified BTBORDER cell page: decoded BTBORDER.CMP (sha256 a4095d7e...)
 * via original 207F:22F8 row-major signed-repeat RLE, 207F:0260 nibble->
 * 4-plane expansion, then 0D27:0278 1E56:0AE5(246C:244B,0,0,8)->0A3B->
 * 207F:0313 capture. Cell c at c*32; each cell is 8 rows x 4 plane bytes
 * (plane 0..3), bit 7 = leftmost pixel. FNV-1a 0x014f3f93, sha256
 * 76687e2c14bc6e9785e018412b8322f4336ec2e43b7d670eb52ce7d065be8c1a. */
const u8 text_frame_cells[TEXT_FRAME_CELL_PAGE_BYTES] = {
    /* cell 0 */
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0xC0, 0xFF, 0xFF, 0xFF, 0xD8,
    0xFB, 0xFB, 0xFB, 0xD4, 0xF3, 0xF3, 0xF3, 0xCC,
    0xFC, 0xFC, 0xFC, 0xC3, 0xFC, 0xFC, 0xFC, 0xC3,
    /* cell 1 */
    0xFF, 0xFF, 0xFF, 0xFE, 0xFE, 0xFE, 0xFE, 0xFD,
    0xFC, 0xFC, 0xFC, 0x03, 0xFC, 0xFC, 0xFC, 0x33,
    0xF4, 0xF4, 0xF4, 0x2B, 0xE4, 0xE4, 0xE4, 0x1B,
    0x7C, 0x7C, 0x7C, 0x83, 0xFC, 0xFC, 0xFC, 0x43,
    /* cell 2 */
    0xFD, 0xFD, 0xFD, 0xC2, 0xFF, 0xFF, 0xFF, 0xC1,
    0xFF, 0xFF, 0xFF, 0xC0, 0xFF, 0xFF, 0xFF, 0xD8,
    0xFB, 0xFB, 0xFB, 0xD4, 0xF3, 0xF3, 0xF3, 0xCC,
    0xFC, 0xFC, 0xFC, 0xC3, 0xFC, 0xFC, 0xFC, 0xC3,
    /* cell 3 */
    0xFC, 0xFC, 0xFC, 0xC3, 0xFC, 0xFC, 0xFC, 0xC3,
    0xFC, 0xFC, 0xFC, 0x03, 0xFC, 0xFC, 0xFC, 0x33,
    0xF4, 0xF4, 0xF4, 0x2B, 0xE4, 0xE4, 0xE4, 0x1B,
    0x7C, 0x7C, 0x7C, 0x83, 0xFC, 0xFC, 0xFC, 0x43,
    /* cell 4 */
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
    0xFF, 0xFF, 0xFF, 0x00, 0xFF, 0xFF, 0xFF, 0x00,
    0xFF, 0xFF, 0xFF, 0x00, 0xFF, 0xFF, 0xFF, 0x00,
    0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0xFF,
    /* cell 5 */
    0xFC, 0xFC, 0xFC, 0xC3, 0xFC, 0xFC, 0xFC, 0xC3,
    0xFC, 0xFC, 0xFC, 0xC3, 0xFC, 0xFC, 0xFC, 0xC3,
    0xFC, 0xFC, 0xFC, 0xC3, 0xFC, 0xFC, 0xFC, 0xC3,
    0xFC, 0xFC, 0xFC, 0xC3, 0xFC, 0xFC, 0xFC, 0xC3,
    /* cell 6 */
    0xFD, 0xFD, 0xFD, 0xC2, 0xFF, 0xFF, 0xFF, 0xC1,
    0xFF, 0xFF, 0xFF, 0xD8, 0xFB, 0xFB, 0xFB, 0xD4,
    0xF3, 0xF3, 0xF3, 0xCC, 0xFF, 0xFF, 0xFF, 0xC0,
    0xC0, 0xC0, 0xC0, 0xBF, 0x80, 0x80, 0x80, 0x7F,
    /* cell 7 */
    0xFC, 0xFC, 0xFC, 0xC3, 0xFC, 0xFC, 0xFC, 0xC3,
    0xFC, 0xFC, 0xFC, 0x33, 0xF4, 0xF4, 0xF4, 0x2B,
    0xE4, 0xE4, 0xE4, 0x1B, 0xFC, 0xFC, 0xFC, 0x03,
    0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0xFF
};

/* Frame id -> shape-table offset (original far-pointer table DS:0x4FA4,
 * file 0x3F154: five entries, segment 0x285B, offsets below). */
int text_frame_shape_offset(u16 frame_id)
{
    switch (frame_id) {
    case 0u:
    case 1u:
    case 2u:
        return (int)TEXT_SHAPE_FRAME012_OFF;
    case 3u:
        return (int)TEXT_SHAPE_FRAME3_OFF;
    case 4u:
        return (int)TEXT_SHAPE_FRAME4_OFF;
    default:
        return -1;
    }
}

int text_frame_shape(const TextWindowTable *t, u16 frame_id,
                     u16 out[TEXT_SHAPE_WORDS])
{
    int off;
    unsigned i;
    const u8 *p;
    if (!t || !out)
        return 0;
    off = text_frame_shape_offset(frame_id);
    if (off < 0 || (size_t)off + TEXT_SHAPE_WORDS * 2u >
                       (size_t)TEXT_DESC_TABLE_LEN)
        return 0;
    p = t->records + (size_t)off;
    for (i = 0; i < TEXT_SHAPE_WORDS; i++)
        out[i] = tw_rd16(p + (size_t)i * 2u);
    return 1;
}

u8 text_frame_cell_pixel(u16 cell, u16 x, u16 y)
{
    const u8 *row;
    u8 bit, color = 0;
    unsigned plane;
    if (cell >= TEXT_FRAME_CELL_COUNT || x >= 8u || y >= 8u)
        return 0;
    row = text_frame_cells + (size_t)cell * TEXT_FRAME_CELL_BYTES +
          (size_t)y * 4u;
    bit = (u8)(0x80u >> x);
    for (plane = 0; plane < 4u; plane++) {
        if (row[plane] & bit)
            color |= (u8)(1u << plane);
    }
    return color;
}

/* 207F:275C adapter-2 planar 8x8 cell stamper, chunky g_fb equivalent:
 * origin = character cell (cx,cy) -> pixel (cx*8,cy*8); 8 rows x 8 pixels
 * overwrite g_fb with the cell's EGA colour index. Original mode-2 path
 * writes planes 0..3 at DI = cx + cy*0x140, row stride 0x28, map mask
 * 1/2/4/8, every pixel overwritten (write mode 0). C clips cells outside the
 * 40x25 char grid (inferred safety; original 275C has no bounds check). */
static void tf_stamp_cell(u16 cell, int cx, int cy)
{
    int r, b;
    if (cell >= TEXT_FRAME_CELL_COUNT)
        return;
    if (cx < 0 || cy < 0 || cx >= (int)(SCREEN_W / 8u) ||
        cy >= (int)(SCREEN_H / 8u))
        return;
    for (r = 0; r < 8; r++) {
        size_t dst = (size_t)(cy * 8 + r) * SCREEN_W + (size_t)(cx * 8);
        for (b = 0; b < 8; b++)
            g_fb[dst + (size_t)b] =
                text_frame_cell_pixel(cell, (u16)b, (u16)r);
    }
}

/* Core 1E56:01E7 shape run over a resolved 12-word shape array. */
static int tf_shape_run(const u16 shape[TEXT_SHAPE_WORDS], int start_idx,
                        int x, int y, u16 count, int dir)
{
    int idx, i;
    if (!shape || start_idx < 0 || start_idx >= (int)TEXT_SHAPE_WORDS)
        return -1;
    idx = start_idx;
    for (i = 0; i < (int)count; i++) {
        if (idx < 0 || idx >= (int)TEXT_SHAPE_WORDS)
            return -1;
        tf_stamp_cell(shape[idx], x, y);
        if (dir != 0)
            x++;
        else
            y++;
        idx++;
        if (idx < (int)TEXT_SHAPE_WORDS &&
            shape[idx] == TEXT_SHAPE_SENTINEL)
            idx = start_idx;
    }
    /* l1E56_0267: scan to the next sentinel, then return index past it. */
    while (idx < (int)TEXT_SHAPE_WORDS &&
           shape[idx] != TEXT_SHAPE_SENTINEL)
        idx++;
    if (idx < (int)TEXT_SHAPE_WORDS)
        idx++;
    return idx;
}

int text_frame_shape_run(const TextWindowTable *t, u16 frame_id,
                         u16 start_idx, int x, int y, u16 count, int dir)
{
    u16 shape[TEXT_SHAPE_WORDS];
    if (start_idx >= TEXT_SHAPE_WORDS)
        return -1;
    if (!text_frame_shape(t, frame_id, shape))
        return -1;
    return tf_shape_run(shape, (int)start_idx, x, y, count, dir);
}

int text_frame_draw(const TextWindowTable *t, const TextWindow *w,
                    u16 frame_id)
{
    u16 shape[TEXT_SHAPE_WORDS];
    int lx, ty, ww, hh, idx;
    if (!t || !w)
        return 0;
    if (!text_frame_shape(t, frame_id, shape))
        return 0;
    lx = (int)w->left_x;
    ty = (int)w->top_y;
    ww = (int)w->width;
    hh = (int)w->height;
    /* 0004 corners: shape[0..3] via 207F:275C. */
    tf_stamp_cell(shape[0], lx - 1, ty - 1);
    tf_stamp_cell(shape[1], lx + ww, ty - 1);
    tf_stamp_cell(shape[2], lx - 1, ty + hh);
    tf_stamp_cell(shape[3], lx + ww, ty + hh);
    /* 0004 edges via 01E7 starting at index 4; each call returns the next
     * index (6,8,10; the final bottom-edge return is discarded as original). */
    idx = tf_shape_run(shape, 4, lx, ty - 1, w->width, 1); /* top */
    if (idx < 0)
        return 0;
    idx = tf_shape_run(shape, idx, lx - 1, ty, w->height, 0); /* left */
    if (idx < 0)
        return 0;
    idx = tf_shape_run(shape, idx, lx + ww, ty, w->height, 0); /* right */
    if (idx < 0)
        return 0;
    idx = tf_shape_run(shape, idx, lx, ty + hh, w->width, 1); /* bottom */
    if (idx < 0)
        return 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Menu / Yes-No input engine (1E56:0B5E, 0800:1A13, 1E56:0D1D).       */
/* See font.h for verified provenance and the planar->chunky note.     */
/* ------------------------------------------------------------------ */

/* Verified 0800:1A13 prompt control strings from UNBTECH.exe:
 * DS:0x3EE = file 0x3A59E (default Yes highlighted, arg != 0):
 *   \r \x06\x00 \x02\x0E "Yes" \x06\x0F \x02\x00 " No" \0
 * DS:0x3FE = file 0x3A5AE (default No highlighted, arg == 0):
 *   \r \x02\x00 "Yes " \x06\x00 \x02\x0E "No" \x06\x0F \x02\x00 \0   */
const u8 text_yesno_prompt_yes[16] = {
    0x0Du, 0x06u, 0x00u, 0x02u, 0x0Eu, 'Y', 'e', 's',
    0x06u, 0x0Fu, 0x02u, 0x00u, ' ', 'N', 'o', 0x00u
};
const u8 text_yesno_prompt_no[18] = {
    0x0Du, 0x02u, 0x00u, 'Y', 'e', 's', ' ',
    0x06u, 0x00u, 0x02u, 0x0Eu, 'N', 'o',
    0x06u, 0x0Fu, 0x02u, 0x00u, 0x00u
};

int text_menu_read(const TextWindowTable *t, u16 menu_id,
                   TextMenuRecord *out)
{
    const u8 *rec;
    if (!t || !out || menu_id >= TEXT_MENU_RECORD_COUNT)
        return 0;
    rec = t->records + (size_t)TEXT_MENU_BASE +
          (size_t)menu_id * (size_t)TEXT_MENU_RECORD_SIZE;
    out->id = menu_id;
    out->y_off = tw_rd16(rec + TEXT_MENU_FIELD_YOFF);
    out->width = tw_rd16(rec + TEXT_MENU_FIELD_WIDTH);
    out->rows = tw_rd16(rec + TEXT_MENU_FIELD_ROWS);
    out->selection = tw_rd16(rec + TEXT_MENU_FIELD_SEL);
    out->colour = (u8)(tw_rd16(rec + TEXT_MENU_FIELD_COLOR) & 0xFFu);
    return 1;
}

int text_menu_set_rows(TextWindowTable *t, u16 menu_id, u16 rows)
{
    if (!t || menu_id >= TEXT_MENU_RECORD_COUNT)
        return 0;
    tw_wr16(t->records + (size_t)TEXT_MENU_BASE +
                (size_t)menu_id * (size_t)TEXT_MENU_RECORD_SIZE +
                TEXT_MENU_FIELD_ROWS,
            rows);
    return 1;
}

int text_menu_set_top(TextWindowTable *t, u16 menu_id, u16 top)
{
    if (!t || menu_id >= TEXT_MENU_RECORD_COUNT)
        return 0;
    tw_wr16(t->records + (size_t)TEXT_MENU_BASE +
                (size_t)menu_id * (size_t)TEXT_MENU_RECORD_SIZE +
                TEXT_MENU_FIELD_YOFF,
            top);
    return 1;
}

int text_menu_set_selection(TextWindowTable *t, u16 menu_id, u16 sel)
{
    if (!t || menu_id >= TEXT_MENU_RECORD_COUNT)
        return 0;
    tw_wr16(t->records + (size_t)TEXT_MENU_BASE +
                (size_t)menu_id * (size_t)TEXT_MENU_RECORD_SIZE +
                TEXT_MENU_FIELD_SEL,
            sel);
    return 1;
}

/* 207F:2B87 adapter-2 equivalent: XOR the highlight cell rectangle with the
 * record colour plane mask. In EGA planars GC3=0x18 selects XOR and write
 * mode 2 replicates the colour bits per plane, so a pixel's 4-bit colour
 * index toggles by (colour & 0x0F). The chunky framebuffer does the same
 * XOR directly over the clipped 8-pixel-high text row. */
void text_menu_draw_bar(const TextWindow *w, const TextMenuRecord *rec,
                        u16 selection)
{
    u32 x0, y0, x1, y1, x, y;
    u8 mask;
    if (!w || !rec)
        return;
    mask = (u8)(rec->colour & 0x0Fu);
    if (rec->width == 0u)
        return;
    x0 = (u32)w->left_x * 8u;
    y0 = ((u32)w->top_y + (u32)rec->y_off + (u32)selection) * 8u;
    x1 = x0 + (u32)rec->width * 8u;
    y1 = y0 + 8u;
    if (x0 >= SCREEN_W || y0 >= SCREEN_H || x0 >= x1)
        return;
    if (x1 > SCREEN_W)
        x1 = SCREEN_W;
    if (y1 > SCREEN_H)
        y1 = SCREEN_H;
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++)
            g_fb[(size_t)y * SCREEN_W + (size_t)x] ^= mask;
    }
}

int text_key_canonical(int key)
{
    if (key < 0)
        return (int)(u16)(s16)key;
    if (key >= 0x80 && key <= 0xFF)
        return key | 0xFF00;   /* GameKey arrow/function codes */
    return key & 0xFFFF;
}

/* 1E56:0D1D switch tree, decoded from reko UNBTECH_1E56.asm and the
 * original switch table at file 0x1A793 (a..} 29 words). */
int text_key_normalize(int key)
{
    u16 k = (u16)key;
    switch (k) {
    /* Existing extended/arrow words pass through (0xFF0C is the original
     * odd right-arrow alias checked at 0D42). */
    case 0xFFAFu: return 0xFFAF; /* PgDn */
    case 0xFFB0u: return 0xFFB0; /* Down */
    case 0xFFB1u: return 0xFFB1; /* End */
    case 0xFFB3u: return 0xFFB3; /* Right */
    case 0xFFB5u: return 0xFFB5; /* Left */
    case 0xFFB7u: return 0xFFB7; /* PgUp */
    case 0xFFB8u: return 0xFFB8; /* Up */
    case 0xFFB9u: return 0xFFB9; /* Home */
    case 0xFF0Cu: return 0xFFB3; /* Right */
    /* Upper/lower/digit/backtick/backslash aliases (0D1D). */
    case 'A': case 'a': case '4': case '|':
        return 0xFFB5; /* Left */
    case 'C': case 'c': case '3':
        return 0xFFAF; /* PgDn */
    case 'D': case 'd': case '6': case 0x0C:
        return 0xFFB3; /* Right */
    case 'E': case 'e': case '9':
        return 0xFFB7; /* PgUp */
    case 'Q': case 'q': case '7': case '\\':
        return 0xFFB9; /* Home */
    case 'W': case 'w': case '8':
        return 0xFFB8; /* Up */
    case 'X': case 'x': case '2': case '`':
        return 0xFFB0; /* Down */
    case 'Z': case 'z': case '1':
        return 0xFFB1; /* End */
    default:
        return (int)k;
    }
}

static void tw_menu_store_sel(TextWindowTable *t, u16 menu_id, u16 sel)
{
    (void)text_menu_set_selection(t, menu_id, sel);
}

int text_menu_begin(TextWindowTable *t, const TextWindow *w, u16 menu_id,
                    TextMenuState *st)
{
    TextMenuRecord rec;
    u16 sel;
    if (!st)
        return 0;
    memset(st, 0, sizeof *st);
    if (!t || !w || !text_menu_read(t, menu_id, &rec))
        return 0;
    sel = rec.selection;
    if (rec.rows == 0u || sel >= rec.rows) {
        sel = 0u;
        /* 1E56:0B9B/0BBA writes the reset selection back to record+8. */
        tw_menu_store_sel(t, menu_id, sel);
    }
    rec.selection = sel;
    st->active = 1;
    st->confirmed = 0;
    st->menu_id = menu_id;
    st->rec = rec;
    st->selection = sel;
    st->returned = 0;
    st->have_returned = 0;
    st->open_count = 1u;
    text_menu_draw_bar(w, &st->rec, sel);
    st->bar_count = 1u;
    return 1;
}

int text_menu_step(TextWindowTable *t, const TextWindow *w, TextMenuState *st,
                   int key)
{
    int k;
    u16 old_sel, new_sel;
    if (!t || !w || !st || !st->active)
        return -1;
    k = text_key_normalize(text_key_canonical(key));
    st->last_key = k;
    st->key_count++;
    if (k == 0x0D || k == 0x20) {
        /* Enter/Space confirm; 0CFA writes the current selection to +8
         * (the ESC 0x1B restore branch is unreachable because 0B5E never
         * exits on ESC). */
        tw_menu_store_sel(t, st->menu_id, st->selection);
        st->rec.selection = st->selection;
        st->returned = st->selection;
        st->have_returned = 1;
        st->confirmed = 1;
        st->active = 0;
        st->confirm_count++;
        return 1;
    }
    if (k == 0xFFB8 || k == 0xFFB0) {
        old_sel = st->selection;
        /* 0C4F draws the old bar (XOR erase) before changing selection. */
        text_menu_draw_bar(w, &st->rec, old_sel);
        st->bar_count++;
        new_sel = old_sel;
        if (st->rec.rows == 0u) {
            new_sel = 0u;   /* safety: original wraps rows 0 -> 0xFFFF */
        } else if (k == 0xFFB8) { /* Up */
            new_sel = (old_sel == 0u) ? (u16)(st->rec.rows - 1u)
                                      : (u16)(old_sel - 1u);
        } else {                  /* Down */
            new_sel = (old_sel + 1u >= st->rec.rows) ? 0u
                                                     : (u16)(old_sel + 1u);
        }
        st->selection = new_sel;
        st->rec.selection = new_sel;
        st->move_count++;
        /* 0CC2 draws the new bar (XOR highlight). */
        text_menu_draw_bar(w, &st->rec, new_sel);
        st->bar_count++;
        return 0;
    }
    /* Other keys (including ESC 0x1B, Left/Right, letters in menu context)
     * are ignored with no redraw; 0C4C jumps back to the key loop. */
    st->ignored_count++;
    return 0;
}

int text_menu_run(TextWindowTable *t, const TextWindow *w, u16 menu_id,
                  TextKeySource src, void *ctx, int *out_selected)
{
    TextMenuState st;
    if (!src || !text_menu_begin(t, w, menu_id, &st))
        return -1;
    for (;;) {
        int key = src(ctx);
        int r;
        if (key < 0)
            return 0;   /* source dry; blocking wrapper state is local */
        r = text_menu_step(t, w, &st, key);
        if (r < 0)
            return -1;
        if (r == 1) {
            if (out_selected)
                *out_selected = (int)st.returned;
            return 1;
        }
    }
}

static void tyn_render(TextWindow *w, int answer, TextYesNoState *st)
{
    if (w && w->width != 0u && w->height != 0u) {
        if (answer)
            (void)text_03f5_len(w, text_yesno_prompt_yes,
                               sizeof text_yesno_prompt_yes);
        else
            (void)text_03f5_len(w, text_yesno_prompt_no,
                               sizeof text_yesno_prompt_no);
    }
    if (st)
        st->redraw_count++;
}

int text_yesno_begin(TextWindow *w, int default_yes, TextYesNoState *st)
{
    if (!w || !st)
        return 0;
    memset(st, 0, sizeof *st);
    st->active = 1;
    st->default_yes = default_yes ? 1 : 0;
    st->answer = st->default_yes;
    st->returned = -1;
    st->have_returned = 0;
    st->saved_fg = (u16)w->fg;
    tyn_render(w, st->answer, st);
    return 1;
}

int text_yesno_step(TextWindow *w, TextYesNoState *st, int key)
{
    int k, done = 0;
    if (!w || !st || !st->active)
        return -1;
    k = text_key_normalize(text_key_canonical(key));
    st->last_key = k;
    st->key_count++;
    /* 0800:1A13 key dispatch after 0D1D normalization. */
    if (k == 'Y' || k == 'y') {
        st->answer = 1;
        done = 1;
    } else if (k == 'N' || k == 'n') {
        st->answer = 0;
        done = 1;
    } else if (k == 0x0D || k == 0x20) {
        done = 1;          /* confirm current/default answer */
    } else if (k == 0xFFB5) {
        st->answer = 1;    /* Left selects Yes (stays in loop) */
    } else if (k == 0xFFB3) {
        st->answer = 0;    /* Right selects No (stays in loop) */
    }
    /* 1A98: decrement window cursorY as a word then redraw the prompt with
     * the current answer (even on the confirming key). */
    w->cur_y = (u16)(w->cur_y - 1u);
    tyn_render(w, st->answer, st);
    if (done) {
        w->fg = (u8)st->saved_fg;   /* 1AEB restores saved fg only */
        st->returned = st->answer;
        st->have_returned = 1;
        st->active = 0;
        st->confirm_count++;
        return 1;
    }
    return 0;
}

int text_yesno_run(TextWindow *w, int default_yes, TextKeySource src,
                   void *ctx, int *out_answer)
{
    TextYesNoState st;
    if (!src || !text_yesno_begin(w, default_yes, &st))
        return -1;
    for (;;) {
        int key = src(ctx);
        int r;
        if (key < 0)
            return 0;
        r = text_yesno_step(w, &st, key);
        if (r < 0)
            return -1;
        if (r == 1) {
            if (out_answer)
                *out_answer = st.returned;
            return 1;
        }
    }
}
