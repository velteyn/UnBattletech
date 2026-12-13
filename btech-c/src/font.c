/* BattleTech CHI C recreation — 1E56:03F5 text-path font renderer.
 * See font.h for the glyph model, provenance, and the OPEN glyph-data note. */
#include "font.h"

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

/* 1bpp mask writer (2251 core, planes caller-managed).
 * Original: fn207F_2251 (207F:2251) minus the GC programming. */
void font_blit8_mask(u8 *plane, u16 dst_off, const u8 *table, u8 ch,
                     u8 fg_bit, u8 bg_bit)
{
    /* si = glyph arg + 0xA661; 8 rows (`mov cx,8; loop 2286h`). */
    u16 si = font_glyph_off(ch);
    u16 di = dst_off;
    int row;
    for (row = 0; row < 8; row++) {
        /* `mov ah,[si]` = mask; fg pass then `not ah` bg pass. */
        u8 mask = table[si++];
        u8 old = plane[di];
        u8 out = 0;
        int b;
        /* Bit 7 first (MSB = leftmost pixel, cf. the shl/jc blitters). */
        for (b = 7; b >= 0; b--) {
            u8 m = (u8)((mask >> (unsigned)b) & 1u);
            u8 oldb = (u8)((old >> (unsigned)b) & 1u);
            /* Selected pixels take the new color bit, the rest keep latch. */
            u8 nb = m ? (u8)(fg_bit & 1u) : oldb;
            /* The bg pass can only clear (bg write through ~mask):
             * model the pair as mask ? fg : (bg ? keep : clear). Since the
             * original always runs both passes, fold them here. */
            if (!m)
                nb = (u8)(bg_bit ? oldb : 0u);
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
