/* BattleTech CHI C recreation - C1a enemy spawner (0DAB:0D3D) subset.
 * Library only (no main-loop wiring): the 183B:000A caller, 28DB path trace
 * and presentation stay outside this slice.
 *
 * Original: fn0DAB_0D3D at 0DAB:0D3D (file 0x9BED, length 0x725; runtime
 *   0728:0D3D), only caller 183B:02E4 in the normal encounter path.
 * Verified against reko/segments/UNBTECH_0DAB.asm and the frozen EXE bytes;
 * canonical decode: docs/combat-system.md 20.3e.
 *
 * Implemented stages (exact ASM order):
 *   0. 207F:1314(cursorX,cursorY) window rebuild (when a property window is
 *      staged) + 207F:1DF8 map base words.
 *   1. 4 raw RNG draws: dx=(RNG&7)+0xA, if (RNG&1) dx=-dx; same for dy;
 *      scan origin (26+dx, 12+dy).
 *   2. Clear combat slots 12..23 only: 406A=0, 4036=0xFFFF, 4004=0xFFFF.
 *   3. Unit records 8..15 (C614+0x11*i): byte0=0xFF; one gate draw; if set:
 *      byte0=1, +0xC=8; wsum=7x(RNG&3); +0xB=DS:2CF4[wsum];
 *      +1=2D6(0800:19DD); +0xF=(u8)(10*+1); +2=2D6; +4..+0xA=7x(RNG&3);
 *      +0xD=RNG&3; +0xE=(u8)(2D6+2D6).
 *   4. Story slots 4..7 (C724+0x7D*i): byte0=0xFF; one gate draw; if set and
 *      party story slot i-4 (C530 alias, byte0) != 0xFF: one selector draw
 *      %3, copy 0x7D template bytes, D55E[8+i]=(sel==0)?0:0x92.
 *   5. Infantry placement records 8..15 over the shared 17-column scan:
 *      prop validity 0x0F < 1DE9:7AD[idx] < t0150(0x55), col 0..23,
 *      row 0..0x23F, idx>=0; success writes 4014/4046[slot 16..23],
 *      40A2[rec]=0x10, 406A[slot]=1; failure X/Y=FFFF, C614 byte0=FF,
 *      406A=0.
 *   6. Mech placement story 4..7 with the ASM's extra initial x++/counter++,
 *      9-column advance (x+=3/counter+=3) and the two-cell check selected by
 *      (x ^ A44B)&1; success writes 4014/4046[slot 12..15], 40A2[rec]=0,
 *      406A[slot]=1; failure story byte0=FF, X/Y=FFFF, 406A=0.
 *
 * HARNESS: the original search is unbounded. C stops after
 * BATTLE_SPAWN_CANDIDATE_CAP examined cells (deterministic), sets
 * BattleSpawnResult.cap_hit and applies the ordinary failure writes to the
 * remaining gated records/story slots (no further draws - placement itself
 * consumes no RNG).
 *
 * OPEN (not modeled): the 40A2 consumer, C620 band semantics, D55E
 * semantics, pathological search termination in the original, sprite/ANM
 * link, slots 4..11 alive/targeting model, and the 28DB path trace.
 */
#ifndef BTECH_SPAWNER_H
#define BTECH_SPAWNER_H

#include "battle.h"

/* Random light-mech pool: [DS:0x2DF8] 3 far pointers (file 0x3CFA8) to
 * 27E8:02F0/036D/03EA -> runtime 2965 records at file 0x2B570/0x2B5ED/0x2B66A
 * (LOCUST/WASP/STINGER, stride 0x7D, mech id +0x7B = selector 0/1/2).
 * Entries 0..2 of the contiguous 4-record mech-definition array (COMMANDO
 * follows at 0x2B6E7). */
#define BATTLE_SPAWN_TEMPLATE_COUNT 3
/* [DS:0x2CF4] 22-byte equipment-index table (file 0x3CEA4). */
#define BATTLE_SPAWN_EQUIP_COUNT 22
/* [DS:0x0150] terrain/passability gate word (file 0x3A300 = 55 00). */
#define BATTLE_SPAWN_TERRAIN_GATE 0x55
/* HARNESS candidate-cell cap for the unbounded original scan. */
#define BATTLE_SPAWN_CANDIDATE_CAP 0x10000u

extern const u8 battle_spawn_templates[BATTLE_SPAWN_TEMPLATE_COUNT]
                                     [BATTLE_STORY_STRIDE];
extern const u8 battle_spawn_equip_index[BATTLE_SPAWN_EQUIP_COUNT];

/* Result audit for one battle_spawn_enemies call. */
typedef struct {
    u32 draws;        /* raw 19FC:0BC0 advances (207F:0BC0 calls, incl. 19F3
                       * rejection re-rolls and every 19DD die) */
    u32 rejections;   /* 19F3 re-rolls ((RNG&7)>5) */
    u8 rng_end[3];    /* RNG state after the call */
    u16 record_mask;  /* bit i-8: C614 record i byte0 != 0xFF at end */
    u16 story_mask;   /* bit i-4: story slot i byte0 != 0xFF at end */
    u32 active_mask;  /* bit slot: 406A[slot] after placement (12..23) */
    u16 x[BATTLE_UNITS]; /* 4004[slot] packed word after placement */
    u16 y[BATTLE_UNITS]; /* 4036[slot] packed word after placement */
    u8 selector[4];   /* story 4..7 template selector (0..2) when copied */
    int cap_hit;      /* HARNESS candidate cap reached */
    u32 candidates;   /* HARNESS candidate cells examined */
} BattleSpawnResult;

/* Run the C1a spawner subset on b.
 * - b->cursor_x/cursor_y are A44B/A44D; b->map supplies 1DE9 (raw when
 *   staged, otherwise the props mirror) and receives the 1DF8 base words.
 * - b->story is the 8x0x7D C724 mirror: slots 0..3 are read as the party
 *   guard (byte0), slots 4..7 are cleared/copied.
 * - b->infantry_records 8..15 mirror C614, b->unit_40a2 mirrors 40A2, and
 *   b->units[12..23] mirror 4004/4036/406A (x/y/alive) + D55E (d55e).
 * - rng is the 3-byte 19FC:0BC0 state, advanced in place.
 * out may be NULL. Returns 0 on success, -1 on NULL b/rng. */
int battle_spawn_enemies(BattleState *b, u8 rng[3], BattleSpawnResult *out);

#endif /* BTECH_SPAWNER_H */
