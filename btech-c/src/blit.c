/* BattleTech CHI C recreation — border dispatch + two VRAM blitters.
 * See blit.h for contracts, buffer sizes, and the OPEN list. */
#include "blit.h"

/* Selects the per-frame border painter for the boot adapter index.
 * Original: fn1F3D_06C3 (1F3D:06C3, file 0x1AE93). */
BorderPath border_dispatch(u16 adapter, BorderTextArgs *text_args)
{
    /* l1F3D_06D1: w4FBA == 2 pushes the 8 trapped args and tails into
     * fn207F_245C (which sets up blitter context and falls into 24D7). */
    if (adapter == 2) {
        if (text_args) {
            text_args->si_base = 0x0000;
            text_args->src_seg = 0xAC00;
            text_args->di_base = 0x0000;
            text_args->dst_seg = 0xA000;
            text_args->x0 = 0x000D;
            text_args->y0 = 0x0000;
            text_args->width = 0x001B;
            text_args->rows = 200;
        }
        return BORDER_TEXT;
    }
    /* l1F3D_06FD: w4FBA == 3 -> narrow left border. */
    if (adapter == 3)
        return BORDER_NARROW;
    /* l1F3D_0704 (else, adapters 0/1): full decorative border. */
    return BORDER_FULL;
}

/* One `rep movsw` copy of `words` words, advancing both cursors by 2/word
 * exactly like the auto-increment (u16 wrap = 16-bit address wraparound).
 * HARNESS-shaped helper: the original spells this as inline `rep movsw`. */
static void copy_words(const u8 *src, u16 *si, u8 *dst, u16 *di, u16 words)
{
    while (words-- > 0) {
        dst[*di] = src[*si];
        dst[*di + 1] = src[*si + 1];
        *si = (u16)(*si + 2);
        *di = (u16)(*di + 2);
    }
}

/* Copies the full decorative border for non-CGA adapters.
 * Original: fn207F_1CB8 planar branch (207F:1CB8, file 0x1D8A8,
 * Reko labels l207F_1CD3 through the `jnz 1CDEh` loop; live entry
 * 0x1BC78, exit 0x1BCF4 with SI=0xA17F DI=0x1F74 DX=0x00). */
BlitWalkEnd blit_1cb8_full(u8 *dst, const u8 *src)
{
    /* l207F_1CD3 entry (tB764 != 0): DI=0x34, SI += DI past the 0x244B
     * strip base -> 0x247F; DX = 0x32 (50) groups; BX = 0x36 (54 words
     * = 108 bytes per `rep movsw`, the 4 EGA planes 0x2000 apart). */
    u16 si = (u16)(0x244B + 0x34);
    u16 di = 0x0034;
    u16 dx = 0x0032;
    u16 cx;
    BlitWalkEnd end;

    /* l207F_1CDE group: 4 plane copies; SI += 0x34 after each, DI steps
     * +0x1F94 within the group and -0x5FCCh after the 4th (net +0xA0). */
    while (dx != 0) {
        cx = 0x36;
        copy_words(src, &si, dst, &di, cx);
        si += 0x34;
        di += 0x1F94;

        cx = 0x36;
        copy_words(src, &si, dst, &di, cx);
        si += 0x34;
        di += 0x1F94;

        cx = 0x36;
        copy_words(src, &si, dst, &di, cx);
        si += 0x34;
        di += 0x1F94;

        cx = 0x36;
        copy_words(src, &si, dst, &di, cx);
        si += 0x34;
        di -= 0x5FCC;

        dx--;
    }
    /* l207F_1D0D: falls into the shared epilogue (restores only). */
    end.si = si;
    end.di = di;
    end.dx = dx;
    return end;
}

/* Loads the trapped fn207F_24D7 call context.
 * Original: fn207F_245C setup tail + fn207F_24D7 entry clamps
 * (207F:245C/24D7, file 0x1E147 region; live trap ES=0xA000 DS=0xAC00
 * AX=0x0D BX=0x1B SI=DI=0x35 DX=0xC7 mid-loop). */
void strip_state_init(StripState *st)
{
    st->si = 0x000D;
    st->di = 0x000D;
    st->bx = 0x001B;
    st->dx = 200;
}

/* One `l207F_2557` row: copy BX bytes, skip to the next 0x28 stride, DX--.
 * Original: fn207F_24D7 row loop (207F:2557, file 0x1E147). */
void blit_24d7_step(StripState *st, u8 *dst, const u8 *src)
{
    u16 cx = st->bx;        /* mov cx,bx */
    u16 gap;
    while (cx-- > 0)        /* rep movsb */
        dst[st->di++] = src[st->si++];
    gap = (u16)(0x28 - st->bx);  /* mov ax,28h; sub ax,bx */
    st->si = (u16)(st->si + gap);  /* add si,ax */
    st->di = (u16)(st->di + gap);  /* add di,ax */
    st->dx--;               /* dec dx (jnz drives the caller loop) */
}

/* Full 200-row commit of the 27-wide viewport strip.
 * Original: fn207F_24D7 tB764==2 case (207F:24D7, file 0x1E147). */
void blit_24d7_strip(u8 *dst, const u8 *src)
{
    StripState st;

    strip_state_init(&st);
    while (st.dx != 0)      /* jnz 2557h */
        blit_24d7_step(&st, dst, src);
}

/* Expands a CGA loader buffer through the per-load XLAT tables.
 * Original: fn207F_0163 (207F:0163, live 19FC:0163). */
void xlat_expand(u8 *dst_mem, u16 dst_off, const u8 *src_mem, u16 src_off,
                 u8 width, u16 count, const u8 *table0, const u8 *table1)
{
    /* l207F_0198/019B: BX selects the window table (0 = table0 on even
     * windows, 0x100 = table1 on odd), DL counts down the width bytes,
     * DH toggles parity at each window edge. CX is the total output count
     * (200 windows x 80 bytes for the 049D loads: DL=0x50, CX=0x3E80).
     * Per output byte (l207F_019F): two input bytes are table-looked-up
     * (xlat) and packed hi,lo (4x `shl al,1` + `or al,ah`), SI advances 2,
     * one byte goes out via linear stosb (no stride). Forward walk, so the
     * in-place 049D call (SI == DI) is safe: DI never passes SI. */
    u16 si = src_off;
    u16 di = dst_off;
    u16 left = count;
    u8 dl = width;
    const u8 *tab = table0;
    int odd = 0;
    while (left-- > 0) {
        u8 hi = tab[src_mem[si]];
        u8 lo = tab[src_mem[(u16)(si + 1)]];
        si = (u16)(si + 2);
        dst_mem[di++] = (u8)((u8)(hi << 4) | lo);
        if (--dl == 0) {    /* window edge: xor dh,1; reload DL; swap BX */
            dl = width;
            odd ^= 1;
            tab = odd ? table1 : table0;
        }
    }
}
