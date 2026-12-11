/* BattleTech CHI C recreation — border dispatch + two VRAM blitters.
 * Library only (no main-loop wiring; phase_render keeps its heartbeat).
 * Segments are caller-managed: the original's DS/ES segment registers are
 * modelled as plain byte arrays passed in by the caller.
 *
 * RESOLVED 2026-12-11 (Ring-3b, see docs/engine/viewport.md):
 * - BTBORDER file-decode: fmt byte 0x01 -> fn207F_22F8 row-major to 0x244B
 *   (buffer = file[2:]; live-verified; assets.c format_01, MAP.ICN-gated).
 * - fn207F_0163 XLAT model proven byte-exact vs 4 live CGA-boot captures
 *   (docs/engine/0163-vectors/): in-place, DL=width, CX=count, per-load
 *   tables at render-seg 0x0000/0x0100. CGA-only (skipped when w4FBA != 0).
 * - border-strip-live.png is screen-derived, NOT a loader product: do NOT
 *   gate any loader/blitter work against it (it fuzzy-matches screen pixels,
 *   occurs in no pipeline stage).
 * - fn207F_0163 itself is PORTED as xlat_expand below,
 *   gated vs docs/engine/0163-vectors in --selftest.
 * - fn207F_1C83/fn207F_1B71 per-plane details (which painter writes which
 *   plane/segment; planes 1-3 still homeless) — see docs/engine/viewport.md.
 * - Composer table population (what fills the 2A93 object table; combat/E4
 *   staging is the prime suspect) — see docs/engine/viewport.md.
 */
#ifndef BTECH_BLIT_H
#define BTECH_BLIT_H

#include "types.h"

/* Per-frame border painter selected by border_dispatch. */
typedef enum {
    BORDER_FULL,    /* fn207F_1CB8 full decorative border (adapters 0/1) */
    BORDER_TEXT,    /* fn207F_245C text-strip commit via fn207F_24D7 (adapter 2) */
    BORDER_NARROW   /* fn207F_1D3A narrow left border (adapter 3) */
} BorderPath;

/* The 8 trapped 06C3->245C stack args, in push order ([bp+6]..[bp+14]).
 * Live-trapped values in parentheses; AH/AL/DX/BX/SI/DI matched 06C3's
 * pushes on the stack (docs/engine/viewport.md, commit-blit note). */
typedef struct {
    u16 si_base;   /* [bp+6]:  source row base (0x00) */
    u16 src_seg;   /* [bp+8]:  source segment, composition buffer (0xAC00) */
    u16 di_base;   /* [bp+10]: dest row base (0x00) */
    u16 dst_seg;   /* [bp+12]: dest segment, visible VRAM (0xA000) */
    u16 x0;        /* [bp+14]: first column (0x0D) */
    u16 y0;        /* [bp+16]: first row (0x00) */
    u16 width;     /* [bp+18]: bytes per row (0x1B) */
    u16 rows;      /* [bp+20]: row count (200 = 0xC8) */
} BorderTextArgs;

/* Selects the per-frame border painter for the boot adapter index w4FBA.
 * Original: fn1F3D_06C3 (1F3D:06C3, file 0x1AE93). */
BorderPath border_dispatch(u16 adapter, BorderTextArgs *text_args);

/* Final 16-bit walk state of a blit (mirrors SI/DI/DX at the loop exit). */
typedef struct {
    u16 si;
    u16 di;
    u16 dx;
} BlitWalkEnd;

/* Copies the full decorative border for non-CGA adapters (tB764 != 0 branch).
 * Entry: SI = strip base + 0x34, DI = 0x34, DX = 50 iters, 54-word copies.
 * Callers must provide src >= 0xA14B bytes (last read window ends at 0xA14B)
 * and dst >= 0x9260 bytes (last write window ends at 0x9260).
 * Original: fn207F_1CB8 planar branch (207F:1CB8, file 0x1D8A8,
 * Reko labels l207F_1CD3 through the `jnz 1CDEh` loop; live entry 0x1BC78,
 * exit 0x1BCF4 with SI=0xA17F DI=0x1F74 DX=0x00). */
/* OPEN ring-3: tB764==0 CGA path (l207F_1D10: DI=0x1A, DL=100, BX=0x1B,
 * 2x `rep movsw`/row, DI+=0x1FCA / DI-=0x1FE6) is UNPORTED. */
BlitWalkEnd blit_1cb8_full(u8 *dst, const u8 *src);

/* Row-loop cursor for the EGA commit blitter (one step = one row).
 * Trapped call context (hardcoded by strip_state_init): width BX = 0x1B,
 * rows DX = 200, start offset SI = DI = 0x0D; stride is 0x28 (40). */
typedef struct {
    u16 si;
    u16 di;
    u16 bx;   /* bytes per row */
    u16 dx;   /* rows remaining */
} StripState;

/* Loads the trapped fn207F_24D7 call context (BX=0x1B, DX=200, SI=DI=0x0D).
 * Original: fn207F_245C setup tail + fn207F_24D7 entry clamps
 * (207F:245C/24D7, file 0x1E147 region; live trap ES=0xA000 DS=0xAC00
 * AX=0x0D BX=0x1B SI=DI=0x35 DX=0xC7 mid-loop). */
void strip_state_init(StripState *st);

/* One `l207F_2557` row: copy BX bytes, skip to the next 0x28 stride, DX--.
 * Original: fn207F_24D7 row loop (207F:2557, file 0x1E147). */
void blit_24d7_step(StripState *st, u8 *dst, const u8 *src);

/* Full 200-row commit of the 27-wide viewport strip (flat-VRAM geometry:
 * rows land at [40k+0x0D, 40k+0x28), total 5400 bytes).
 * Callers must provide src/dst >= 0x1F4D bytes (0x0D + 200*40).
 * Original: fn207F_24D7 tB764==2 case (207F:24D7, file 0x1E147). */
void blit_24d7_strip(u8 *dst, const u8 *src);

/* Expands a CGA loader buffer through the per-load XLAT tables.
 * In-place safe (the 049D loads call it with SI == DI): the walk runs
 * forward and the write cursor never passes the read cursor (2 input bytes
 * consumed per output byte). Callers must provide src >= src_off + 2*count
 * bytes, dst >= dst_off + count bytes, and two 256-byte tables. Ported
 * unconditionally; the game itself runs it only when w4FBA == 0 (CGA).
 * Original: fn207F_0163 (207F:0163, live 19FC:0163). */
void xlat_expand(u8 *dst_mem, u16 dst_off, const u8 *src_mem, u16 src_off,
                 u8 width, u16 count, const u8 *table0, const u8 *table1);

#endif /* BTECH_BLIT_H */
