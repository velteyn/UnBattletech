/* BattleTech CHI C recreation - M4.4a story-state closure.
 *
 * Exact, headless helpers for the story-state machinery decoded from the
 * shipped EXE (static decode; file offsets are UNBTECH.exe offsets):
 *
 *   1631:11AB  story property handler (crit-band marking + story flags).
 *              File offset: segment module base + 0x11AB; the DS data it
 *              reads is DS-relative (file = DS + 0x3A1B0):
 *                DS:0x318A/0x3192 crit band start/length for props 0x1C..0x23
 *                DS:0x316A/0x3172 low-nibble test/clear masks (index 0..7)
 *                DS:0x317A/0x3182 high-nibble test/clear masks
 *                DS:0x315E     "\rCritical!" (13 43 72 ... 21 00)
 *              Story records are 0x7D bytes at [558E]:0xC724 (slot stride).
 *              [bp+6] = story slot, [bp+8] = property/record offset.
 *              0800:19DD = 2D6 (19F3 twice), 0800:19F3 = RNG&7 retried while
 *              > 5 then +1 (1..6).
 *
 *   0800:2DA8  map load/display.  It builds "MAP<n>.MTP" from [bp+8]
 *              (DS:0x5A5 "MAP", DS:0x5A9 ".MTP", 187F:3B68/3BB6/3B22) and
 *              parses it (header blocks to the documented DS tables).  The
 *              entry special cases verified from the bytes:
 *                n == 0x0E: [0150] = 0x21, [538A]:D346 = 1
 *                n == 0x0B: if [53D2]:3988 != 1 then load DESTRUCT.ICN
 *                           (DS:0x5AE), [53E8]:4FBC = 1, latch 3988 = 1
 *                n != 0x0B: if [53D2]:3988 != 0 then 0800:4621 restores
 *                           BTTLTECH.ICN (DS:0xA9A), 4FBC = 1, 3988 = 0
 *              The MTP read itself is skipped for n == 1, n == 0x0B and
 *              n >= 0x0E (0x2EC9: je/je/jl).
 *
 *   0800:24C2  NPC wander record semantics (D398 packed nibbles, D399
 *              countdown) as already ported in world_anim.c; the helpers
 *              below isolate the per-slot transitions so they are testable.
 *
 *   183B:27C9  object-layer append and 1CD3:0027 / 1CD3:1062 marker clears
 *              over the 64-entry D457/D497/D4D7/D517 arrays.
 *
 * Any behavior the shipped bytes do not prove is kept OPEN in the header
 * comments instead of being fitted.
 */
#ifndef BTECH_STORY_H
#define BTECH_STORY_H

#include <stddef.h>

#include "types.h"

#define STORY_REC_STRIDE 0x7Du
#define STORY_SLOT_CAP   8u
#define STORY_MARK_N     64u

/* Property ids accepted by 1631:11AB (record offsets). */
#define STORY_PROP_FIRST 0x1Cu
#define STORY_PROP_LAST  0x23u

/* --- 1631:11AB story property handler ---------------------------------- */

/* Host services the routine performs outside the story record.  Every
 * callback is optional; NULL means "no RNG / no display" (headless no-hang):
 * the routine then sees rolls of 0 and prints nothing. */
typedef struct StoryPropHost {
    void *ctx;
    /* 0800:19DD 2D6 (two 19F3 draws added). */
    u16 (*roll_2d6)(void *ctx);
    /* 0800:19F3: RNG & 7 retried while > 5, then +1 -> 1..6. */
    u16 (*roll_1d6)(void *ctx);
    /* 207F:0BC0 raw draw (1631:163E uses `and ax,3` directly). */
    u16 (*draw_raw)(void *ctx);
    /* DS:0x2E38 word != 0 enables the "\rCritical!" message. */
    int critical_enabled;
    /* 1E56:0281(4) + print DS:0x315E + set [55B4]:0x4586 = 1. */
    void (*show_critical)(void *ctx);
    /* [55B4]:0x4586 (set with the message) and [55B2]:0xE484 (story action
     * complete).  Either may be NULL when the caller does not track it. */
    u16 *flag_4586;
    u16 *flag_e484;
} StoryPropHost;

typedef struct StoryPropResult {
    int budget_before;     /* 2D6 budget before the overkill clamp */
    unsigned budget;       /* [bp-0Ah] after the call */
    int overkill;          /* entry byte story[prop] was 0 */
    int critical_shown;    /* message path taken */
    unsigned band_marked;  /* bytes marked with 0x80 in the overkill band */
    int e484_set;          /* this call wrote [55B2]:0xE484 = 1 */
    int guard_tripped;     /* C guard: the property loop never spent the
                            * budget (the original would spin forever on
                            * that scripted RNG stream) */
} StoryPropResult;

/* Exact 1631:11AB(record, prop).  record is one 0x7D-byte story slot and
 * is mutated in place.  prop outside 0x1C..0x23 is a C guard (the original
 * indexes the DS band tables unchecked: OPEN); the call then only performs
 * the overkill check when prop < STORY_REC_STRIDE, and returns without the
 * jump-table dispatch.  NULL record returns a zeroed result. */
StoryPropResult story_prop_11ab(u8 record[STORY_REC_STRIDE], unsigned prop,
                                const StoryPropHost *host);

/* Verified DS tables (index 0..7 for props 0x1C..0x23). */
extern const u8 story_crit_band_start[8];  /* DS:0x318A */
extern const u8 story_crit_band_len[8];    /* DS:0x3192 */
extern const u8 story_nib_lo_test[8];      /* DS:0x316A */
extern const u8 story_nib_lo_clear[8];     /* DS:0x3172 */
extern const u8 story_nib_hi_test[8];      /* DS:0x317A */
extern const u8 story_nib_hi_clear[8];     /* DS:0x3182 */
extern const char story_critical_text[];   /* DS:0x315E "\rCritical!" */

/* --- map-number state ([53D0]:0xFC / :0x64, [5604]:0xFC, 3988 latch) --- */

/* The map-number byte has NO reader in the shipped EXE: an exhaustive scan
 * finds ten [53D0] references (all `mov es,[53D0]`, using +0x30, +0x64 and
 * +0xFC), three [5604] references (two writers of +0xFC and one +0x30
 * reader) and no read of offset 0xFC (absolute or register-relative).
 * The struct below therefore models only the proven writers/latches;
 * whatever consumes the byte is OPEN (U-R8). */
typedef struct StoryMapState {
    u8 map_number;      /* [53D0]:0xFC / [5604]:0xFC */
    u8 field_64;        /* [53D0]:0x64 */
    u16 map11_latch;    /* [53D2]:0x3988 */
    u16 pass_threshold; /* [0150] passability threshold */
    u8 starmap_flag;    /* [538A]:D346 */
} StoryMapState;

/* Effects reported by one 0800:2DA8 entry. */
#define STORY_MAP_EFFECT_PASS21        0x01u /* [0150] = 0x21 */
#define STORY_MAP_EFFECT_STARMAP       0x02u /* D346 = 1 */
#define STORY_MAP_EFFECT_MAP11_ICONS   0x04u /* DESTRUCT.ICN + 4FBC = 1 */
#define STORY_MAP_EFFECT_RESTORE_ICONS 0x08u /* 0800:4621 BTTLTECH.ICN */
#define STORY_MAP_EFFECT_MTP_LOAD      0x10u /* MTP read not skipped */

/* Initial image values: [53D0]:0xFC = 1, :0x64 = 0, 3988 = 0, D346 = 0.
 * [0150]'s image value is not pinned here (set at every 2DA8 call). */
void story_map_reset(StoryMapState *m);

/* 0800:5094/509C new-game init: map number 1, field 0. */
void story_map_new_game(StoryMapState *m);

/* Load-game fix-ups (0800:341B/3431, already used by saveload.c):
 * map_number = d310 != 0 ? 0x0B : 1; field_64 = d33e != 0 ? 0x0C : 0. */
void story_map_after_load(StoryMapState *m, u8 d310, u8 d33e);

/* 183B post-raid sequence: writes [5604]:0xFC = 0x0B after 2DA8(0x0B,4). */
void story_map_raid(StoryMapState *m);

/* One 0800:2DA8 entry special-case block.  Returns the STORY_MAP_EFFECT_*
 * mask; updates the map state.  n is [bp+8] (the MAP<n>.MTP number). */
unsigned story_map_begin_load(StoryMapState *m, unsigned n);

/* 0800:2DD7..2E15 filename construction: strcpy "MAP" (DS:0x5A5),
 * decimal n (187F:3BB6 base 10), strcat ".MTP" (DS:0x5A9) into
 * [2892]:0x12.  Returns the length, or 0 on NULL/insufficient cap. */
size_t story_map_file_name(unsigned n, char *buf, size_t cap);

/* Icon file selected by the current MAP11 latch: "DESTRUCT.ICN" while the
 * post-attack set is active, "BTTLTECH.ICN" otherwise. */
const char *story_map_icon_name(const StoryMapState *m);

/* --- NPC schedule record helpers (0800:24C2) --------------------------- */

/* One 24C2 record byte D398: high nibble indexes the waypoint tables
 * (`r->b8 >> 4`), low nibble selects the direction stream entry
 * (`old & 7`).  The existing docs call the high nibble a BLD index; the
 * verified 24C2 code uses it as the waypoint index, so only the bit
 * extraction is asserted here (semantic identity OPEN). */
u8 story_npc_hi_nibble(u8 d398);
u8 story_npc_lo_nibble(u8 d398);
u8 story_npc_pack(u8 hi, u8 lo);

/* 24C2 countdown for one slot.  slot0_trigger is [538A]:D339 != 0 for slot
 * 0 only.  Returns 1 when the timer just reached zero (the caller then
 * stages the waypoint destination), 0 while it is still counting or after
 * the arrival path has set it to a fresh value. */
int story_npc_timer_tick(u8 *d399, int slot0_trigger);

/* 24C2 arrival remap: b8 = (old << 4) | lookup[old & 7] (8-bit wrap; the
 * original uses the low nibble as the lookup index and rotates it up). */
u8 story_npc_remap(u8 old, const u8 lookup[8]);

/* --- marker arrays (D457/D497/D4D7/D517, 64 entries) ------------------ */

/* 183B:27C9 append: D457[idx]=id; D497[idx]=(word_a|word_b)>>8;
 * D4D7[idx]=word_a&0x7F; D517[idx]=word_b&0x7F; then idx++ with wrap
 * (>0x3F -> 0).  index is the shared D557 counter.  NULL arrays are
 * skipped (C guard; the original always has them). */
void story_marker_append(u8 *d457, u8 *d497, u8 *d4d7, u8 *d517,
                         u16 *index, u8 id, u16 word_a, u16 word_b);

/* 1CD3:0027 / 1CD3:1062 clear: for every i with (D457[i] & 0x7E) == 0x7C
 * clear D4D7[i], D497[i] and D457[i].  D517 is NOT cleared (verified: the
 * original loops touch only three arrays).  Returns the number cleared. */
unsigned story_marker_clear_tagged(u8 *d457, u8 *d497, u8 *d4d7,
                                   size_t n);

/* 1CD3:1062 (arena) variant: same clear but only when D497[i] == id
 * (the original compares the second array with 0x8A). */
unsigned story_marker_clear_tagged_id(u8 *d457, u8 *d497, u8 *d4d7,
                                      size_t n, u8 id);

/* 0800:2A93 marker render unpack (zero RNG):
 *   x12 = D4D7 | ((D497 & 0x0F) << 8)
 *   y   = D517 | ((D497 & 0xF0) << 8)
 * The renderer then compares (D497 & 0x0F) with the cursor band
 * ((cursor_x|cursor_y) >> 8) & 0x0F and computes the screen position
 * (x12 - cursor_x + 0x1A, y - cursor_y + 0x0C), culling by that band.
 * NULL outputs are skipped. */
void story_marker_unpack(u8 d497, u8 d4d7, u8 d517, u16 *x, u16 *y);

/* 0800:2AF7/2B0C two-frame marker animation: when (D457 & 0x7E) == 0x7C
 * the renderer toggles bit 0 after drawing (0x7C/0x7D alternate as frame
 * A/B on each overlay pass). Returns the (possibly toggled) id. */
u8 story_marker_anim_toggle(u8 id);

#endif /* BTECH_STORY_H */
