/* BattleTech CHI C recreation - M2.3b world sprite overlay.
 *
 * Original routines (link_phys addresses; file = link_phys + 0x3400):
 *   1F3D:070A   descriptor extractor: allocates rows*cols*4+4 bytes, stores
 *               the descriptor far pointer at [56FC]:39FA+id*4, writes
 *               header byte+1 = rows-1 and byte+2 = cols, then calls
 *               207F:0931 to copy the sprite rectangle out of the staged
 *               320x200 4-plane byte-column image at 246C:244B.
 *   207F:0931   word-rectangle copy (source row pitch 0xA0).
 *   207F:0377   sprite blit: descriptor -> EGA AC00 4 planes, transparent
 *               on the combined plane mask, x in pixels (byte column = x>>3),
 *               clipped to 40 byte columns x 200 rows.
 *   0800:2A93   marker layer: 64 marker arrays D457/D497/D4D7/D517,
 *               cursor-relative cull window, 0377 into AC00, animated
 *               0x7C..0x7F ids toggle bit 0 after each paint.
 *   0800:051B   unit layer: party records 0..7 (screen tables DS:2AE/2BE),
 *               story/NPC slots 0x10..0x17, 4 story-gated fade descriptors,
 *               the [398E] descriptor pass and the 191B formation position
 *               recompute at the end.
 *   183B:27C9   marker writer (id, X word, Y word) into the D457 ring.
 *   0800:191B   packed cursor delta step (battle_coord_step).
 *
 * The descriptor data is the exact 4-plane byte-column packing:
 *   per row, per 8-pixel column: byte 0 = plane 0, 1 = plane 1, 2 = plane 2,
 *   3 = plane 3 (bit 7 = leftmost pixel).
 *
 * MECHSHAP.CMP is format 0x02 (207F:2368 column-major nibble decode).  Boot
 * expands the 32000-byte nibble image in place with 207F:0572 (4 input bytes
 * -> plane bytes p0,p1,p2,p3 per 8-pixel column) and then runs the 0D27
 * extraction loops.  The loops cover 0x00..0x177 in the 17 contiguous
 * ranges recorded (cols/rows only) in startup.h; the exact staging x/y of
 * every range is in world_overlay.c.  Every id gets exactly one 070A call.
 */
#ifndef BTECH_WORLD_OVERLAY_H
#define BTECH_WORLD_OVERLAY_H

#include <stddef.h>

#include "types.h"
#include "bld.h"
#include "state.h"
#include "render.h"

/* 0x00..0x177 = 376 sprites ([56FC]:39FA descriptor far-pointer table). */
#define MECHSHAP_IDS        0x178u
/* Expanded 4-plane byte-column image: 200 rows x 40 columns x 4 planes. */
#define MECHSHAP_SHEET_BYTES 32000u
/* Byte-column units per descriptor column (8 pixels). */
#define MECHSHAP_PX_PER_COL 8

/* One extracted sprite descriptor. rows/cols are the decoded header fields
 * (byte+1 = rows-1, byte+2 = cols); data points at rows*cols*4 bytes. */
typedef struct {
    int rows;
    int cols;
    const u8 *data;
} MechshapDesc;

/* Load MECHSHAP.CMP: 207F:2368 decode, 207F:0572 expand, then the 0D27
 * 1F3D:070A loops.  Returns 1 on success, 0 on NULL/short/allocation
 * failure (the table is reset first). */
int mechshap_load(const u8 *cmp_raw, size_t len);
/* Load from an already expanded 32000-byte 4-plane byte-column sheet (the
 * state 1F3D:070A reads; used by the synthetic in-code vectors and future
 * W3a capture differentials).  Returns 1 on success. */
int mechshap_load_sheet(const u8 *sheet, size_t len);
void mechshap_reset(void);
int mechshap_loaded(void);
/* Descriptor for id 0..0x177, or NULL when out of range / not loaded. */
const MechshapDesc *mechshap_desc(unsigned id);

/* Runtime-only overlay bytes that live in the original game-state segment
 * but are not part of the save-visible BldState model. */
typedef struct {
    /* The 051B story/NPC presence gate is the unified record b9 byte
     * (BldState.pos_rec[slot-0x10].b9, D399; old D1F9 view removed:
     * index*0x1A resolves to the same byte).  No separate runtime array. */
    /* [32B2 + i] per-party frame trim recorded by 051B. */
    u8 frame_32b2[8];
    /* [32AE + i] per-fade frame trim recorded by 051B. */
    u8 frame_32ae[4];
    /* [5390]:006A party sprites gated in by the last 051B call. */
    u16 unit_count;
} WorldOverlayState;

void world_overlay_state_reset(WorldOverlayState *st);

/* Exact 207F:0377 EGA sprite blit into the AC00 composition page.
 * row_trim models the 051B `sub [descriptor+1], frame` temporary header
 * edit (0 = none); the descriptor itself is not modified. */
void world_overlay_blit(u8 ac00[4][RENDER_PLANE_BYTES],
                        const MechshapDesc *d, int x, int y, int row_trim);

/* 183B:27C9 marker writer: append (id, wordA, wordB) at D557, store the
 * high byte of (wordA|wordB) in D497, the low 7 bits in D4D7/D517, then
 * advance D557, wrapping 0x3F -> 0. */
void world_overlay_marker_add(BldState *bs, u8 id, u16 word_a, u16 word_b);

/* 0800:2A93 marker layer paint into AC00 (EGA path).  bs supplies the
 * marker arrays; animated 0x7C..0x7F ids are toggled in place. */
void world_overlay_markers(u8 ac00[4][RENDER_PLANE_BYTES], BldState *bs,
                           u16 cursor_x, u16 cursor_y);

/* Draw counters for one 051B call. */
typedef struct {
    unsigned party;   /* party sprites painted */
    unsigned story;   /* story/NPC sprites painted */
    unsigned fade;    /* story-gated fade descriptors painted */
    unsigned special; /* [398E] descriptor pass painted */
} WorldOverlayCounts;

/* One 0800:051B call (EGA path): 2A93 markers (when [D346]==0), the three
 * sprite layers, the [398E] pass and the formation recompute.
 * seg/seg_len is the staged 1DE9 map-window segment used for the tile
 * property lookups (NULL = no staging: property is 0xFF, no frame trim).
 * Returns the per-layer draw counts. */
WorldOverlayCounts world_overlay_units(u8 ac00[4][RENDER_PLANE_BYTES],
                                       BldState *bs, const GameState *gs,
                                       WorldOverlayState *st,
                                       const u8 *seg, size_t seg_len);

/* 0800:191B formation recompute tail of 051B: party slots 0..7 (gated like
 * the draw loop) write 400C/403E/4072, story slots 0..3 write
 * 4004/4036/406A, each from the saved cursor plus the DS:3A16/3A1E (party)
 * or DS:3A26/3A2A (story) delta through battle_coord_step. */
void world_overlay_formation(BldState *bs, const GameState *gs);

#endif /* BTECH_WORLD_OVERLAY_H */
