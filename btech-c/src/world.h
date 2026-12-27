/* BattleTech CHI C recreation — world map (.MTP) parser + BLD entry tables.
 * Original: fn0800_2EF0 map loader (field layout), fn0FDC_0008 slot map,
 * fn0FDC_1D30 BLD filename table, fn0800_1C12 building trigger.
 *
 * Scope: the MTP/entry-table data level plus the verified M2.4 traversal
 * primitives (1631:0006 passability, 0800:1C12 deep-water mask and property
 * index, 183B:000A formation deltas, 0800:00B3 direction labels). The
 * cursor/unit step itself lives in map_window.c (207F scroll) and loop.c.
 * Save loading, interior art and the full scancode map are NOT modeled here.
 *
 * MTP layout (verified 2026-12-19 against original/mtp/MAP1/MAP2/MAP5 and
 * the loader fn0800_2EF0):
 *   0x00  3 bytes header (first byte -> [bp-4h], next two -> [bp-8h]/
 *         [bp-0Ch]; semantics OPEN, all zero on shipped maps)
 *   0x03  width  (X bound, verified loop bound)   }
 *   0x04  height (Y bound)                        } MAP1 64x64, MAP5 32x32
 *   0x05  0x80 NPC names   -> 246C:A461
 *   0x85  0x100 building names -> 246C:A561 (16-byte fields, slot*0x10)
 *   0x185 0x20 block0 -> 3092:4564 ([0x53CA] building X table)
 *   0x1A5 0x20 block1 -> 3092:4596 ([0x53CC] building Y table)
 *   0x1C5 0x20 block2 -> 3092:39B4 (alt X; 11B8:101C cursor restore)
 *   0x1E5 0x20 block3 -> 3092:39D4 (alt Y)
 *   0x205 0x10 slot map -> 3092:4602 ([0x5460]; 0FDC:0008 maps slot)
 *   0x215 0x08 tail    -> 3092:3768 (per-slot index used by 0800:2831)
 *   0x21D width*height tile bytes -> 246C:101D; tile = (raw & 0x7F) >> 1
 * MAP15.MTP is the 768-byte star map, not this format (8x8 MTPs are
 * MAP12/MAP13). */
#ifndef BTECH_WORLD_H
#define BTECH_WORLD_H

#include "types.h"
#include <stddef.h>

#define WORLD_MTP_HEADER 0x21Du
#define WORLD_BUILDING_SLOTS 12     /* fn0800_1C12 scans slots 0..0xB */
#define WORLD_SLOT_MAP_BYTES 16     /* [0x5460]:0x4602 */
#define WORLD_BUILDING_NAME_LEN 16  /* 246C:A561 + slot*0x10 */
#define WORLD_BLD_COUNT 26         /* DS:0x4EC2 far-pointer table entries */

typedef struct {
    u8  header[3];          /* file 0x00: map id/origin (semantics OPEN) */
    u8  width;              /* file 0x03 */
    u8  height;             /* file 0x04 */
    u8  npc_names[0x80];    /* file 0x05 -> 246C:A461 (packed, quirk) */
    u8  building_names[0x100]; /* file 0x85 -> 246C:A561 */
    u16 building_x[16];     /* file 0x185 -> [0x53CA]:0x4564 */
    u16 building_y[16];     /* file 0x1A5 -> [0x53CC]:0x4596 */
    u16 alt_x[16];          /* file 0x1C5 -> 3092:39B4 */
    u16 alt_y[16];          /* file 0x1E5 -> 3092:39D4 */
    u8  slot_map[16];       /* file 0x205 -> [0x5460]:0x4602 */
    u8  tail8[8];           /* file 0x215 -> 3092:3768 */
    u8 *raw_tiles;         /* file 0x21D..: raw MTP tile bytes as loaded into
                            * 246C:101D (kept: 13D9 reads them back as A400
                            * tile indices; 0FDC/135D mutate that buffer) */
    u8 *tiles;              /* file 0x21D..: decoded (raw & 0x7F) >> 1 */
    size_t tile_count;      /* width * height (current map piece) */
    size_t tile_cap;        /* allocated capacity of raw_tiles/tiles */
} WorldMap;

/* Parse an in-memory .MTP image into out (tiles are malloc'd). out must
 * not hold a live map (call world_map_free first; it is zeroed here).
 * Returns 1 on success; 0 for NULL/zero dimensions/truncated input
 * (len < 0x21D + width*height). world_map_free releases the tiles. */
int world_map_parse(const u8 *data, size_t len, WorldMap *out);
/* Apply a loaded MAP<n>.MTP image to an existing WorldMap in place, like
 * 0800:2DA8's table/tile copies (header, NPC/building names, X/Y/alt
 * tables, slot map, tail8, raw+decoded tile bytes, width/height). Reuses
 * the existing tile buffers when possible; returns 1 on success. */
int world_map_apply_raw(WorldMap *m, const u8 *data, size_t len);
void world_map_free(WorldMap *m);

/* Read + parse a repo-relative .MTP ("original/mtp/MAP1.MTP"). 1 on
 * success. */
int world_map_load(const char *rel, WorldMap *out);

/* Decoded tile at (x,y); -1 when out of bounds / no map. */
int world_tile_at(const WorldMap *m, int x, int y);

/* A building slot is active when its position word pair is not (0,0).
 * NOTE: the original trigger does NOT gate on this — it compares all 12
 * slots unconditionally (inactive slots hold 0/0 and cannot match packed
 * unit position words in practice). Provided for callers/tests that want
 * to filter.
 * Original position words: X = [0x53CA]:0x4564, Y = [0x53CC]:0x4596. */
int world_slot_active(const WorldMap *m, int slot);

/* Building name for a slot from the MTP 0x100-byte list (16-byte field at
 * slot*0x10, NUL-bounded). Returns "" for out-of-range / NULL map.
 * Original: fn0800_1C12 prompt text at 246C:A561 + slot*0x10. */
const char *world_building_name(const WorldMap *m, int slot);

/* The 26 BLD file names in DS:0x4EC2 table order (EXE file 0x3F072):
 * TRAINING, CITADEL, COMSTAR, WEAPON, ARMOR, REPAIR, BARRACKS, LOUNGE,
 * GARAGE, HOSPITAL, ARENA, PARTY, CLOTHES, JAIL, MAYOR, WEAPON2, THEATER,
 * FROB, VIEWDISK, BARRACK2, ENTRANCE, HUT, ENDMECH, INSTRUCT, FINDIT,
 * WINSCENE (all ".BLD"). Returns NULL out of range. Entry 26+ of the
 * original table is garbage and is not modeled. */
const char *world_bld_name(int index);
/* Index for a name ("TRAINING" or "TRAINING.BLD", case-insensitive).
 * -1 when unknown. */
int world_bld_name_index(const char *name);

/* fn0FDC_0008 slot mapping: when slot != 0x12 && slot < 0x16 the map's
 * 16-byte slot table is applied (slot_map[slot]), else the slot is used
 * directly; the result indexes the 26-name table. Returns -1 when out of
 * range. The original indexes unchecked (entry 26+ garbage); slots
 * 16/17/19/20/21 read PAST the 16-byte table in the original, guarded to
 * -1 here (documented OPEN). */
int world_bld_index_for_slot(const WorldMap *m, int slot);
/* Convenience: the resolved name or NULL. */
const char *world_bld_for_slot(const WorldMap *m, int slot);

/* Building trigger, mech site (fn0800_1C12 second loop 0x1FCF..0x20D8,
 * verified 2026-12-19): slots are scanned 0..0xB in order; Y must match
 * exactly, X matches exactly or within +-1. unit_x/unit_y are the
 * tentative unit position (the original adds the pending move delta
 * [bp+6]/[bp+8] to the stored unit word before comparing; the +-1 window
 * is around that sum). Returns 1 and *slot_out on a match (slot_out may be
 * NULL), 0 otherwise. The first matching slot wins (the original sets the
 * loop index past the end after prompting). Does NOT model [D55C].
 * This is the STORY/NPC loop (4004/4036/406A) rule. */
int world_check_building_trigger(const WorldMap *m, s16 unit_x, s16 unit_y,
                                 int *slot_out);

/* Party-unit trigger rule (fn0800_1C12 first loop 0x1DCA..0x1E63): same
 * building tables but BOTH words must match exactly (no +-1 window). */
int world_check_building_trigger_exact(const WorldMap *m, s16 unit_x,
                                       s16 unit_y, int *slot_out);

/* --- M2.4 traversal rules (verified from UNBTECH_0800/207F/1631 asm) --- */

/* 0800:2DA8 sets [0150] = 0x55 on a normal map load (0x21 for the arena
 * argument 0x0E); 135D sets 0x8B or 0x21 per location scene. */
#define WORLD_GATE_DEFAULT 0x55
/* 1631:0006 passability: the tile property is a magnitude and the check
 * is STRICT: prop < gate is passable, prop >= gate is blocked. */
int world_passable(u8 prop, u16 gate);

/* 1DE9:[07AD + idx] property byte (16-bit wrap; 0 out of range). */
u8 world_tile_prop(const u8 *seg, size_t seg_len, u16 idx);

/* Packed cursor word -> MTP tile (tile = (raw & 0x7F) >> 1). */
int world_cursor_tile_x(u16 cursor_x);
int world_cursor_tile_y(u16 cursor_y);

/* 0800:1C12 direction mask: a bit is set only when the movement direction
 * is positive/negative AND the cursor low nibble is on the matching 8-tile
 * block edge (right 0xF, left 0x0, down 0xF, up 0x0). Bits: 1 right,
 * 2 left, 4 down, 8 up. */
u16 world_deep_mask(int dx, int dy, u16 cursor_x, u16 cursor_y);

/* DS:0x4A0 mask -> 3x3 neighbourhood slot (NW,N,NE / W,C,E / SW,S,SE =
 * 0..8). Exact table: {0,5,3,0,7,8,6,0,1,2,0,...}. */
int world_deep_slot(u16 mask);

/* 0800:1C12 deep-water block: when the mask is nonzero, the selected
 * neighbour block code at 1DE9:07A4+slot is compared with 0x0F ("too
 * deep"). Returns 1 when blocked. */
int world_deep_water(const u8 *seg, size_t seg_len, u16 cursor_x,
                     u16 cursor_y, int dx, int dy);

/* The exact message printed by 1C12 (DS:0x410, file 0x3A5C0). */
#define WORLD_DEEP_WATER_MESSAGE "The water is too deep that way."

/* 0800:1C12 property-window index for one formation slot: the original
 * computes x = form_dx + dx + 0x1A, y = form_dy + dy + 0x0C, then
 * row = (y & ~1)>>1 (DS:0x48C holds row*0x18), col = (x - 0xD)>>1, with
 * +1 when x is even and the cursor X low bit is set, +0x18 when y is odd
 * and the cursor Y low bit is set. Added to [09ED] it lands exactly on the
 * cursor's window cell for form_dx=form_dy=0 (even cursor words; the odd
 * low bit adds the verified +1 nudge). */
u16 world_step_prop_index(int form_dx, int form_dy, int dx, int dy,
                          u16 cursor_x, u16 cursor_y);

/* 0800:1C12 property gate for one formation slot: returns 1 when the
 * indexed tile property is >= gate (blocked). prop_out may be NULL. */
int world_step_blocked(const u8 *seg, size_t seg_len, u16 cursor_x,
                       u16 cursor_y, int form_dx, int form_dy, int dx,
                       int dy, u16 gate, u8 *prop_out);

/* Formation delta table (183B:000A, file 0x3DBC6 = DS:0x3A16):
 * story=0 party k=0..7, story=1 story k=0..3. Returns 1 and fills dx/dy
 * (raw sub-tile units) for a valid index. Slot 0 is always (0,0), so
 * party unit0 == cursor. */
int world_formation_delta(int story, int k, int *dx, int *dy);

/* 0800:00B3..00E3 direction label table (DS:0x160 keys, DS:0x1AA far
 * pointers -> strings below). Returns the exact string (leading CR
 * included, printed by 1E56:03F5) or NULL for a non-direction key. */
const char *world_direction_label(u16 key);

/* Latch-aware verified chain: the prompt (and the latch write) only runs
 * while [D55C] == 0. A match sets the latch and records the slot; it stays
 * set after entry (the game clears it before each new attempt). */
typedef struct {
    u16 latch_d55c;   /* [0x5386]:0xD55C */
    int slot;         /* last matched slot, -1 none */
} WorldTrigger;

void world_trigger_reset(WorldTrigger *t);
/* Returns the matched slot (0..0xB) or -1 (no match / latched / NULL). */
int world_trigger_step(WorldTrigger *t, const WorldMap *m,
                       s16 unit_x, s16 unit_y);

/* Minimal HARNESS unit staging for the entry check (not ported behavior).
 * The original keeps unit positions and active gates in the game-state
 * segment: mech unit0 uses X [0x53A4]:0x4004, Y [0x53A6]:0x4036 and gate
 * [0x5392]:0x406A (7 more units at 0x400C/0x403E/0x4072). GameState only
 * carries the cursor (A44B/A44D), so the world layer defines the minimum
 * needed to model the verified chain. x/y are packed cursor words; the
 * caller passes the tentative position (the original adds the pending
 * move delta before comparing). */
typedef struct {
    u16 x;        /* packed cursor word */
    u16 y;
    u16 active;   /* 0x406A gate: only nonzero units are checked */
} WorldUnit;

/* active gate -> [D55C] latch -> slot scan. Returns slot or -1. */
int world_trigger_unit(WorldTrigger *t, const WorldMap *m,
                       const WorldUnit *unit);

/* HARNESS data-file access (not ported behavior). world_set_repo_root is
 * fed by --workdir; world_read_file then searches that root first, then
 * the CWD and "../" (repo root / btech-c), and reads a whole file into buf.
 * Returns 1 and sets *len on success, 0 when not found/too large. */
void world_set_repo_root(const char *dir);
int world_read_file(const char *rel, u8 *buf, size_t cap, size_t *len);
/* HARNESS data-file write (M5.3a save menus): write len bytes to rel,
 * resolving a relative path under --workdir when set (otherwise CWD), or
 * directly when rel is absolute. Returns 1 on success, 0 on failure. */
int world_write_file(const char *rel, const void *data, size_t len);

#endif /* BTECH_WORLD_H */
