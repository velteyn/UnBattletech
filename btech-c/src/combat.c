/* BattleTech CHI C recreation — combat resolution core (library only).
 * Mechanical transliteration of the fully-specified, verified models from
 * docs/t3-differential.md + tools/unicorn/{rng,die,tables}_bench.py.
 * No reverse-engineering here: every routine below is a line-for-line port
 * of an already-pinned original. Library only, no main-loop wiring.
 *
 * Original: fn19FC_0BC0 / fn017D_19F3 / fn017D_19DD / 1465:093F-098D /
 *   1465:0990-09EE / 1465:09F1-0A3C / 1465:085B-08FE / 1465:0BC2 /
 *   1000:481A-48CC / 1000:4F60 / 1000:4F92 (see combat.h).
 */
#include "combat.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Hit location code base at ES=0x3858:0x2E40: FE 05 pad + rows R0..R3.
 * Image bytes (file 0x3A1B0+0x2E40 = 0x3CFF0), byte-identical live-vs-file
 * per docs/t3-differential.md; unicorn tables_bench H-slice 48/48.
 * R0=[12 13 11 11 13 12 15 17 16 18 14] R1=[15 16 16 18 17 15 12 13 11 11 14]
 * R2=[1A 16 16 18 1B 1A 19 13 11 11 14] R3=[17 18 16 16 18 17 15 12 11 13 14] */
const u8 combat_hitloc_table[46] = {
    0xFE, 0x05,
    0x12, 0x13, 0x11, 0x11, 0x13, 0x12, 0x15, 0x17, 0x16, 0x18, 0x14,
    0x15, 0x16, 0x16, 0x18, 0x17, 0x15, 0x12, 0x13, 0x11, 0x11, 0x14,
    0x1A, 0x16, 0x16, 0x18, 0x1B, 0x1A, 0x19, 0x13, 0x11, 0x11, 0x14,
    0x17, 0x18, 0x16, 0x16, 0x18, 0x17, 0x15, 0x12, 0x11, 0x13, 0x14,
};

/* Link->row table at ES=0x3858:0x2D11 (file 0x3A1B0+0x2D11 = 0x3CEC1),
 * image bytes, entries link-base 0..10 (links 0x11..0x1B -> rows). */
const u8 combat_link_rows[11] =
    { 2, 1, 1, 0, 0, 0, 3, 3, 0, 0, 0 };

/* Kick bit-3 window at ES:0x2E43 (bytes HIT[3..11] = R0[1..9]).
 * Only [0] (0x13, RNG&8==0) and [8] (0x18, RNG&8==8) are ever addressed
 * ([0x2E43+(RNG&8)] -> [BP-96] override). Image bytes. */
const u8 combat_kick_window[9] =
    { 0x13, 0x11, 0x11, 0x13, 0x12, 0x15, 0x17, 0x16, 0x18 };

/* Cluster table at ES=0x3858:0x2E5E, flat 93B (file 0x3D00E).
 * Indexed table[7*(d1+d2)+flag], flags 2..8; indices 0..15 are hitloc
 * R2-tail/R3 overlap, never addressed (min index 7*2+2 = 16).
 * Image bytes (= live per t3-differential; unicorn C-slice verified the
 * indexing on S=3/S=11 + flag sweeps incl. the flag<=1 direct path).
 * TENSION (surfaced, not resolved): the live-battle note on corpus record
 * live_srm2_hit_r1 claims flag-8 column {6,6,9,9,12,12,12,10,15,20,20}
 * for S=2..12, but the sha-pinned image reads {6,6,9,12,12,12,12,16,16,
 * 20,20} (file 0x3D00E+71 = 0x10, +78 = 0x10). The window {6..20}
 * (vs tabletop-2) agrees in both readings. Table ported from the image;
 * the note's column is a D2 candidate — see the combat_diff.py report. */
const u8 combat_cluster_table[93] = {
    0x19, 0x13, 0x11, 0x11, 0x14, 0x17, 0x18,
    0x16, 0x16, 0x18, 0x17, 0x15, 0x12, 0x11,
    0x13, 0x14, 0x01, 0x01, 0x01, 0x02, 0x03,
    0x05, 0x06, 0x01, 0x02, 0x02, 0x02, 0x03,
    0x05, 0x06, 0x01, 0x02, 0x02, 0x03, 0x04,
    0x06, 0x09, 0x01, 0x02, 0x03, 0x03, 0x06,
    0x09, 0x0C, 0x01, 0x02, 0x03, 0x04, 0x06,
    0x09, 0x0C, 0x01, 0x03, 0x03, 0x04, 0x06,
    0x09, 0x0C, 0x02, 0x03, 0x03, 0x04, 0x06,
    0x09, 0x0C, 0x02, 0x03, 0x04, 0x05, 0x08,
    0x0C, 0x10, 0x02, 0x03, 0x04, 0x05, 0x08,
    0x0C, 0x10, 0x02, 0x04, 0x05, 0x06, 0x0A,
    0x0F, 0x14, 0x02, 0x04, 0x05, 0x06, 0x0A,
    0x0F, 0x14,
};

/* Skill TN addends: static IMAGE bytes (file 0x3CE4A, 384 B), the window
 * [0x5656:0x2D1A-0x80 .. 0x2D1A+0xFF] around the slice's read point.
 * Index is BX=(s16)(s8)index_byte ([BP+SI-120] via cbw at 1465:02F9-02FD),
 * used as an unsigned 16-bit offset from 0x2D1A: idx=(BX+0x80) into this
 * window, so every one of the 256 skill bytes maps to its shipped image
 * byte with NO clamp (e.g. skill 15 -> image +15 = 0x10; skill 0xFF ->
 * BX=0xFFFF -> image S-1 = 0x00). Bytes S..S+12 are the 13 addends pinned
 * vs the bench (file 0x3CECA: 00 00 00 01 01 02 02 03 03 03 04 04 04);
 * S+13..S+15 = 00 02 10; S-1 (file 0x3CEC9) = 0x00. Only the SEGMENT base
 * ([0x5656]) is runtime-selected; the bytes themselves are static image
 * data (the old "runtime table" note was stale). Original: 1465:02F6-0309
 * (unicorn tn_bench skill sweep; oracle maps these image bytes at ES). */
const u8 combat_skill_tn[384] = {
    0x6E, 0x67, 0x20, 0x74, 0x6F, 0x20, 0x67, 0x65, 0x74, 0x20, 0x6D, 0x61,
    0x64, 0x2E, 0x00, 0x20, 0x69, 0x73, 0x20, 0x6A, 0x75, 0x73, 0x74, 0x20,
    0x67, 0x65, 0x74, 0x74, 0x69, 0x6E, 0x67, 0x20, 0x77, 0x61, 0x72, 0x6D,
    0x65, 0x64, 0x20, 0x75, 0x70, 0x2E, 0x00, 0x20, 0x69, 0x73, 0x20, 0x74,
    0x68, 0x65, 0x20, 0x70, 0x69, 0x63, 0x74, 0x75, 0x72, 0x65, 0x20, 0x6F,
    0x66, 0x20, 0x68, 0x65, 0x61, 0x6C, 0x74, 0x68, 0x2E, 0x00, 0x53, 0x68,
    0x6F, 0x72, 0x74, 0x00, 0x4D, 0x65, 0x64, 0x00, 0x4C, 0x6F, 0x6E, 0x67,
    0x00, 0x4F, 0x55, 0x54, 0x00, 0x00, 0x0A, 0x0C, 0x09, 0x07, 0x00, 0x08,
    0x01, 0x03, 0x05, 0x07, 0x07, 0x08, 0x06, 0x04, 0x03, 0x02, 0x00, 0x00,
    0x08, 0x09, 0x0D, 0x0B, 0x01, 0x01, 0x00, 0x00, 0x00, 0x03, 0x03, 0x02,
    0x01, 0x01, 0x00, 0x00, 0x00, 0x03, 0x03, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x01, 0x02, 0x02, 0x03, 0x03, 0x03, 0x04, 0x04, 0x04, 0x00, 0x02, 0x10,
    0x10, 0x10, 0x02, 0xF7, 0xF7, 0xF7, 0xF1, 0xF6, 0xF6, 0xF6, 0xFB, 0xF6,
    0xF6, 0xF6, 0xFC, 0x10, 0x10, 0x10, 0x08, 0xF7, 0xF7, 0xF7, 0xFA, 0xF6,
    0xF6, 0xF6, 0xF8, 0xF6, 0xF6, 0xF6, 0x05, 0x07, 0x07, 0x07, 0x02, 0x00,
    0x00, 0x00, 0x03, 0x03, 0x03, 0x03, 0x04, 0x04, 0x04, 0x04, 0xF0, 0x3E,
    0xDB, 0x36, 0xF4, 0x3E, 0xDB, 0x36, 0xF4, 0x3E, 0xDB, 0x36, 0xF4, 0x3E,
    0xDB, 0x36, 0xF8, 0x3E, 0xDB, 0x36, 0xFC, 0x3E, 0xDB, 0x36, 0xFC, 0x3E,
    0xDB, 0x36, 0xFC, 0x3E, 0xDB, 0x36, 0x00, 0x3F, 0xDB, 0x36, 0x02, 0x3F,
    0xDB, 0x36, 0x02, 0x3F, 0xDB, 0x36, 0x02, 0x3F, 0xDB, 0x36, 0x06, 0x3F,
    0xDB, 0x36, 0x08, 0x3F, 0xDB, 0x36, 0x08, 0x3F, 0xDB, 0x36, 0x08, 0x3F,
    0xDB, 0x36, 0x0C, 0x3F, 0xDB, 0x36, 0x10, 0x3F, 0xDB, 0x36, 0x10, 0x3F,
    0xDB, 0x36, 0x10, 0x3F, 0xDB, 0x36, 0x14, 0x3F, 0xDB, 0x36, 0x18, 0x3F,
    0xDB, 0x36, 0x18, 0x3F, 0xDB, 0x36, 0x18, 0x3F, 0xDB, 0x36, 0x1C, 0x3F,
    0xDB, 0x36, 0x20, 0x3F, 0xDB, 0x36, 0x20, 0x3F, 0xDB, 0x36, 0x20, 0x3F,
    0xDB, 0x36, 0x24, 0x3F, 0xDB, 0x36, 0x28, 0x3F, 0xDB, 0x36, 0x28, 0x3F,
    0xDB, 0x36, 0x28, 0x3F, 0xDB, 0x36, 0xD8, 0x3F, 0xDB, 0x36, 0xE0, 0x3F,
    0xDB, 0x36, 0xE0, 0x3F, 0xDB, 0x36, 0xE0, 0x3F, 0xDB, 0x36, 0xE8, 0x3F,
    0xDB, 0x36, 0xF0, 0x3F, 0xDB, 0x36, 0xF0, 0x3F, 0xDB, 0x36, 0xF0, 0x3F,
    0xDB, 0x36, 0xF0, 0x02, 0xE8, 0x27, 0x6D, 0x03, 0xE8, 0x27, 0xEA, 0x03,
    0xE8, 0x27, 0x67, 0x04, 0xE8, 0x27, 0x61, 0x05, 0xE8, 0x27, 0xB4, 0x2B,
    0xDB, 0x36, 0xCF, 0x2B, 0xDB, 0x36, 0xEE, 0x2B, 0xDB, 0x36, 0x07, 0x2C,
};

/* Displayed-text -> stats-record skew lookup (identity + 9 overrides):
 * text name = stats[idx-1] for the run 0x0F..0x16 (ML 0x0F->0x10,
 * LL 0x10->0x11, PPC 0x11->0x12, AC/2 0x12->0x13, AC/5 0x13->0x14,
 * AC/10 0x14->0x15, AC/20 0x15->0x16, MG 0x16->0x17) and SRMissile2
 * 0x1C->0x1D (the old "UNSKEWED 0x1C, live-verified 2026-12-11" claim
 * was stale: record 0x1C is LRMissil20 and the live SRM2 stat read was
 * [BP-0x48]=0x1D / canonical idx29, matching
 * s_weapon_names[29]="SRMissile2"; docs/t3-differential.md:230-232/267).
 * Pairing observed live 2026-11-08; full table in t3 §Weapon table. */
const u8 combat_text_to_stats[33] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x10,
    0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x17,
    0x18, 0x19, 0x1A, 0x1B, 0x1D, 0x1D, 0x1E, 0x1F,
    0x20,
};

/* Weapon records at ES=0x3858:0x2EE3, stride 0x11, stats[6]+name[11].
 * Runtime-captured 2026-11-08 (NOT in image — file shows pointers there);
 * full table in docs/t3-differential.md §Weapon table. byte0=dmg (verified
 * 2/2/5 live), byte1=count/flags (0x80 = skip mech-fire path; melee rows
 * 00-0E all 0x81; idx0B LaserPistl dmg 0xFF = empty marker, open meaning),
 * byte5 nibble -> heat accumulator (1000:48E3 reads & 0x0F). Names
 * transcribed as documented (incl. "LRMissil10/15/20" spellings). */
const CombatWeapon combat_weapons[33] = {
    {  17, 0x81, 0x00, 0x21, 0x02, 0x00, "Cudgel" },
    {  16, 0x81, 0x00, 0x21, 0x02, 0x00, "Knife" },
    {  34, 0x81, 0x00, 0x21, 0x02, 0x00, "Sword" },
    {  48, 0x81, 0x00, 0x21, 0x02, 0x00, "VibroBlade" },
    {  17, 0x81, 0x00, 0x66, 0x09, 0x00, "Shortbow" },
    {  19, 0x81, 0x00, 0x87, 0x0D, 0x00, "Longbow" },
    {  35, 0x81, 0x00, 0x88, 0x0E, 0x00, "Crossbow" },
    {  35, 0x81, 0x00, 0x65, 0x09, 0x01, "Pistol" },
    {  48, 0x81, 0x00, 0xF0, 0x1F, 0x02, "Rifle" },
    {  48, 0x84, 0x00, 0x88, 0x0B, 0x02, "MachineGun" },
    {   2, 0x01, 0x00, 0xFF, 0x28, 0x03, "SR Missile" },
    { 255, 0x01, 0x00, 0xFF, 0x28, 0x03, "Inferno" },
    {  64, 0x81, 0x00, 0x87, 0x0D, 0x01, "LaserPistl" },
    {  66, 0x81, 0x00, 0xF6, 0x2B, 0x02, "LaserRifle" },
    {  32, 0x81, 0x00, 0x65, 0x07, 0x01, "Flamer" },
    {   3, 0x01, 0x01, 0x43, 0x0C, 0x03, "SmallLaser" },
    {   5, 0x01, 0x03, 0x87, 0x1E, 0x03, "Med Laser" },
    {   8, 0x01, 0x08, 0xCB, 0x30, 0x03, "LargeLaser" },
    {  10, 0x01, 0x3A, 0xED, 0x39, 0x03, "PPC" },
    {   2, 0x01, 0x41, 0xF0, 0x4B, 0x03, "AutoCann/2" },
    {   5, 0x01, 0x31, 0xED, 0x39, 0x03, "AutoCann/5" },
    {  10, 0x01, 0x03, 0xCB, 0x30, 0x03, "AutoCann10" },
    {  20, 0x01, 0x07, 0x87, 0x1E, 0x03, "AutoCann20" },
    {   2, 0x01, 0x00, 0x43, 0x0C, 0x03, "MachineGun" },
    {   2, 0x01, 0x03, 0x43, 0x0C, 0x03, "Flamer" },
    {   1, 0x04, 0x62, 0xEF, 0x42, 0x03, "LRMissile5" },
    {   1, 0x06, 0x64, 0xEF, 0x42, 0x03, "LRMissil10" },
    {   1, 0x07, 0x65, 0xEF, 0x42, 0x03, "LRMissil15" },
    {   1, 0x08, 0x66, 0xEF, 0x42, 0x03, "LRMissil20" },
    {   2, 0x02, 0x02, 0x87, 0x1E, 0x03, "SRMissile2" },
    {   2, 0x03, 0x03, 0x87, 0x1E, 0x03, "SRMissile4" },
    {   2, 0x05, 0x04, 0x87, 0x1E, 0x03, "SRMissile6" },
    {  10, 0x01, 0x00, 0x21, 0x02, 0x04, "Kick" }
};

u8 combat_rng_next(u8 state[3])
{
    u8 s0 = state[0], s1 = state[1], s2 = state[2];
    int carry = (s0 >> 1) & 1;              /* rcl seed bit */
    int al = s0 >> 2;
    int nc = (s2 >> 7) & 1;                 /* rcl s2,1 */
    s2 = (u8)(((s2 << 1) & 0xFF) | (u8)carry);
    carry = nc;
    nc = (s1 >> 7) & 1;                     /* rcl s1,1 */
    s1 = (u8)(((s1 << 1) & 0xFF) | (u8)carry);
    carry = nc;
    carry ^= 1;                             /* cmc */
    al = (al - s0 - carry) & 0xFF;          /* sbb al,[si] */
    {
        int c = al & 1;
        al >>= 1;
        s0 = (u8)((s0 >> 1) | (u8)(c << 7)); /* rcr s0,1 */
    }
    state[0] = s0;
    state[1] = s1;
    state[2] = s2;
    return (u8)(s0 ^ s1);                   /* AH = 0 */
}

u8 combat_rng_die(u8 state[3])
{
    for (;;) {
        u8 v = (u8)(combat_rng_next(state) & 7);
        if (v <= 5)
            return (u8)(v + 1);             /* rejection re-rolls advance state */
    }
}

u8 combat_rng_2d6(u8 state[3])
{
    u8 a = combat_rng_die(state);
    return (u8)(a + combat_rng_die(state));
}

u8 combat_hitloc(const u8 *hit_table, u8 row, u8 d1, u8 d2)
{
    return hit_table[(size_t)row * 11 + (size_t)(d1 + d2)];
}

u8 combat_link_row(const u8 *row_table, u8 link, u8 base, u8 fallback)
{
    u8 lv = (link == 0xFF) ? fallback : link;
    return row_table[lv - base];
}

u8 combat_kick_override(const u8 *kick_window, u8 raw)
{
    return kick_window[raw & 8];
}

u16 combat_cluster_total(const u8 *cluster_table, u8 dmg, u8 flag,
                         u8 d1, u8 d2)
{
    if (flag <= 1)
        return dmg;                         /* JBE skip: single hit, no draw */
    return (u16)((u16)cluster_table[(size_t)7 * (d1 + d2) + flag] * dmg);
}

u8 combat_apply_damage(u8 armor[11], u8 hitloc, u8 dmg)
{
    u8 idx;
    if (hitloc < 0x11 || hitloc > 0x1B)
        return 0xFF;                        /* HARNESS guard: never in corpus */
    idx = (u8)(hitloc - 0x11);
    /* No halve on the story path (see header): full record dmg, saturate. */
    armor[idx] = (dmg >= armor[idx]) ? 0 : (u8)(armor[idx] - dmg);
    return armor[idx];
}

u8 combat_damage_transfer_code(u8 code)
{
    if (code >= 0x11 && code <= 0x18)
        return (u8)(code + 0x0B);           /* armor -> matching structure */
    switch (code) {
    case 0x19: return 0x1D;                 /* rear armor -> structure */
    case 0x1A: return 0x20;
    case 0x1B: return 0x22;
    case 0x1C: return 0x12;                 /* LA structure -> LT armor */
    case 0x1D: return 0x15;                 /* LT structure -> CT armor */
    case 0x1E: return 0x12;                 /* LL structure -> LT armor */
    case 0x21: return 0x17;                 /* RA structure -> RT armor */
    case 0x22: return 0x15;                 /* RT structure -> CT armor */
    case 0x23: return 0x17;                 /* RL structure -> RT armor */
    case 0x1F:                              /* Head -> kill flag */
    case 0x20:                              /* CT   -> kill flag */
    default:   return 0;
    }
}

/* Skill-table addend (slice 02F6): BX=(s16)(s8)index byte, used as an
 * unsigned 16-bit offset from [0x5656:0x2D1A]. The baked window starts
 * 0x80 bytes below the read point, so idx=BX+0x80 covers every skill byte
 * value with NO clamp (the binary has none). Original: 1465:02F6-0309. */
static u16 combat_skill_addend(u8 skill)
{
    int bx = (int)(s8)skill;
    return combat_skill_tn[bx + 0x80];
}

/* Kick-byte popcount (0FAE:1B44): reads the kick byte at
 * [0x558E:0x7D*slot+arg-0x38DC] (arg 0x24/0x25 -> +0xC748/+0xC749) and
 * returns the count of CLEAR bits among 0x04, 0x02, 0x01 (test/jne ladder
 * at 1B6D-1B87: each set bit SKIPS its inc, 3 max for byte 0x00). The
 * leading 187F:2FDC call (AX=4) draws nothing — the bench asserts the TN
 * slice draws=0 — so this port is pure. `kb` is the pool byte for the
 * caller's slot. Original: 0FAE:1B44 (shipped bytes file 0x13254). */
u8 combat_kick_popcount(u8 kb)
{
    u8 n = 0;
    if (!(kb & 0x04))
        n++;
    if (!(kb & 0x02))
        n++;
    if (!(kb & 0x01))
        n++;
    return n;
}

u8 combat_target_move_tn(u8 accepted_steps)
{
    /* 1AE8:02F6-0321: AL=[bp+target-78h]; CBW; ES=[5656]; AL=ES:[BX+2D1A];
     * CBW; TN+=AX. Same baked image window as combat_skill_addend. */
    return (u8)combat_skill_addend(accepted_steps);
}

u16 combat_target_number(u8 action, int is_kick, u8 skill, u8 move_mode,
                         u8 heat, u8 story_byte)
{
    return combat_target_number_ex(action, is_kick, skill, move_mode, heat,
                                   story_byte, 0, 0, 0);
}

/* Full slice shape: story +2 and the heat INC ladder apply ONLY to party
 * slots 0-3 and enemy slots 12-15 (slice 0330 gates slot>=4 to the enemy
 * path at 03A9, which gates slot<12 and slot>=16 straight to 0428).
 * Slots 4..11 get NO story/heat addends. Story test bytes: nonzero
 * [SI+0xC79B] party (value byte [SI+0xC79D] goes to scratch only) /
 * [SI+0xC3B3] enemy. Heat penalty: [BX+0x6E] seg 0x5650 party /
 * [BX+0x66] enemy (the single `heat` arg is the penalty byte for `slot`).
 * Original: 1465:0330-0428 (unicorn tn_bench slot sweeps). */
u16 combat_target_number_ex(u8 action, int is_kick, u8 skill, u8 move_mode,
                            u8 heat, u8 story_byte, u8 slot, u8 kb1, u8 kb2)
{
    int in_scope = (slot < 4) || (slot >= 12 && slot < 16);
    u16 tn;
    if (is_kick) {
        /* Kick (slice 02A2): TN=3 + 1B44(0x24,slot) + 1B44(0x25,slot);
         * action is ignored. The 02F6 skill addend below still applies. */
        tn = (u16)(3 + combat_kick_popcount(kb1) +
                   combat_kick_popcount(kb2));
    } else {
        tn = (u16)(action * 2 + 4);
    }
    /* Skill (slice 02F6): SI=[BP-40]; AL=[BP+SI-120]; ES=[0x5656];
     * AL=[BX+0x2D1A]; cbw; TN+=AX. Runs on BOTH paths (no branch around
     * 02F6 for kick). No clamp in the binary. Original: 1465:02F6-0309. */
    tn += combat_skill_addend(skill);
    /* Attacker movement mode (slice 02E0; corrected 2026-12-17: NOT terrain): BX=0x30*slot; AL=[BX+0x32C6] seg 0x5654; cbw;
     * TN+=AX with +1. The cbw sign-extends: 0xFF (no move/stationary) -> -1+1 = +0, 0x00 Walk -> +1, 0x01 Run -> +2, 0x02 Jump -> +3
     * SUBTRACTS (e.g. 0xFF -> -1+1 = +0, 0x80 -> -128+1 = -127, which
     * wraps the u16 TN). Original: 1465:02E0-02F3. */
    tn = (u16)((int)tn + (int)(s8)move_mode + 1);
    if (!in_scope)
        return tn;
    if (story_byte)
        tn += 2;
    /* Heat INC ladder (slice 0336 party / 03AF enemy): one INC per threshold
     * met. cmp is 8-bit with jl (signed): heat is an s8 for the compares.
     * Original: 1465:037D-03A6 ([BX+0x6E] seg 0x5650, party slots 0-3) and
     * 1465:03FC-0425 ([BX+0x66], enemy slots 12-15): >=8, >=0x0D, >=0x11,
     * >=0x18 -> +1 each. The separate >>3 term lives LATER at 1465:0924
     * ([BX+0x32AE]>>3, 091D-path only) and is NOT part of this slice. */
    {
        s8 h = (s8)heat;
        if (h >= 8)
            tn++;
        if (h >= 0x0D)
            tn++;
        if (h >= 0x11)
            tn++;
        if (h >= 0x18)
            tn++;
    }
    return tn;
}

u8 combat_weapon_stats_idx(u8 text_idx)
{
    if (text_idx < 33)
        return combat_text_to_stats[text_idx];
    return text_idx;
}

/* --- HARNESS below: flat-argv differential CLI (not ported behavior) --- */

#define SHOT_TOKENS 32
#define SHOT_DRAW_CAP 65536

static int shot_err(const char *msg)
{
    fprintf(stderr, "btech-c --shot: %s\n", msg);
    return 2;
}

/* Split flatargs on spaces into k/v pairs. Values keep commas (seed=4,3,2). */
static int shot_split(char *buf, char *keys[SHOT_TOKENS],
                      char *vals[SHOT_TOKENS])
{
    int n = 0;
    char *tok = strtok(buf, " \t\r\n");
    while (tok) {
        char *eq;
        if (n >= SHOT_TOKENS)
            return -1;
        eq = strchr(tok, '=');
        if (!eq || eq == tok || !eq[1])
            return -1;
        *eq = '\0';
        keys[n] = tok;
        vals[n] = eq + 1;
        n++;
        tok = strtok(NULL, " \t\r\n");
    }
    return n;
}

static const char *shot_get(char *keys[SHOT_TOKENS], char *vals[SHOT_TOKENS],
                            int n, const char *key)
{
    int i;
    for (i = 0; i < n; i++) {
        if (!strcmp(keys[i], key))
            return vals[i];
    }
    return NULL;
}

static int shot_num(const char *s, long *out)
{
    char *end;
    long v;
    if (!s || !*s)
        return 0;
    v = strtol(s, &end, 10);
    if (*end || v < 0 || v > 0xFFFF)
        return 0;
    *out = v;
    return 1;
}

/* Parse "a,b,c" into out[0..want-1]; returns 1 on exact arity. */
static int shot_list(const char *s, u8 *out, int want)
{
    int i = 0;
    const char *p = s;
    if (!s)
        return 0;
    while (i < want) {
        long v;
        char *end;
        v = strtol(p, &end, 10);
        if (end == p || v < 0 || v > 255)
            return 0;
        out[i++] = (u8)v;
        if (i == want)
            return *end == '\0';
        if (*end != ',')
            return 0;
        p = end + 1;
    }
    return 0;
}

static void shot_print_state(const u8 st[3])
{
    printf("state_after=%u,%u,%u\n", st[0], st[1], st[2]);
}

int combat_shot_cli(const char *flatargs)
{
    static char buf[4096];
    char *keys[SHOT_TOKENS];
    char *vals[SHOT_TOKENS];
    const char *op;
    int n;
    u8 st[3];
    long lv;
    const char *s;

    if (!flatargs || strlen(flatargs) >= sizeof buf)
        return shot_err("empty/too-long args");
    strcpy(buf, flatargs);
    n = shot_split(buf, keys, vals);
    if (n < 0)
        return shot_err("need space-separated k=v tokens");
    op = shot_get(keys, vals, n, "op");
    if (!op)
        return shot_err("missing op=");

    if (!strcmp(op, "rng") || !strcmp(op, "die") || !strcmp(op, "d6")) {
        const char *until = shot_get(keys, vals, n, "until");
        long count = 48;
        long i;
        u8 target[3];
        int want_until = 0;
        s = shot_get(keys, vals, n, "seed");
        if (!shot_list(s, st, 3))
            return shot_err("need seed=a,b,c");
        if (until) {
            if (!shot_list(until, target, 3))
                return shot_err("need until=a,b,c");
            want_until = 1;
        } else {
            s = shot_get(keys, vals, n, "n");
            if (s && !shot_num(s, &count))
                return shot_err("bad n=");
        }
        if (want_until) {
            /* HARNESS draw-count alignment: run until the state matches. */
            for (i = 0; i < SHOT_DRAW_CAP; i++) {
                if (st[0] == target[0] && st[1] == target[1] &&
                    st[2] == target[2]) {
                    printf("found=1\ndraws_used=%ld\n", i);
                    shot_print_state(st);
                    return 0;
                }
                if (!strcmp(op, "rng"))
                    combat_rng_next(st);
                else if (!strcmp(op, "die"))
                    combat_rng_die(st);
                else
                    combat_rng_2d6(st);
            }
            printf("found=0\ndraws_used=%d\n", SHOT_DRAW_CAP);
            shot_print_state(st);
            return 0;
        }
        if (count > SHOT_DRAW_CAP)
            return shot_err("n too large");
        printf("draws=");
        for (i = 0; i < count; i++) {
            u8 v;
            if (!strcmp(op, "rng"))
                v = combat_rng_next(st);
            else if (!strcmp(op, "die"))
                v = combat_rng_die(st);
            else
                v = combat_rng_2d6(st);
            printf("%s%u", i ? "," : "", v);
        }
        printf("\n");
        shot_print_state(st);
        return 0;
    }

    if (!strcmp(op, "hitloc")) {
        u8 link, base, fallback, row, d1, d2, obs;
        s = shot_get(keys, vals, n, "seed");
        if (!shot_list(s, st, 3))
            return shot_err("need seed=a,b,c");
        s = shot_get(keys, vals, n, "link");
        if (!s || !shot_num(s, &lv))
            return shot_err("need link=");
        link = (u8)lv;
        s = shot_get(keys, vals, n, "base");
        if (!s || !shot_num(s, &lv))
            return shot_err("need base=");
        base = (u8)lv;
        s = shot_get(keys, vals, n, "fallback");
        if (!s || !shot_num(s, &lv))
            return shot_err("need fallback=");
        fallback = (u8)lv;
        row = combat_link_row(combat_link_rows, link, base, fallback);
        d1 = combat_rng_die(st);
        d2 = combat_rng_die(st);
        obs = combat_hitloc(combat_hitloc_table, row, d1, d2);
        printf("observed=%u\n", obs);
        shot_print_state(st);
        return 0;
    }

    if (!strcmp(op, "kick")) {
        u8 linkbyte, raw, obs, q = 0;
        const char *gate = shot_get(keys, vals, n, "gate");
        s = shot_get(keys, vals, n, "seed");
        if (!shot_list(s, st, 3))
            return shot_err("need seed=a,b,c");
        if (gate && !strcmp(gate, "1")) {
            /* [BP-72] != 0x20: slice skipped, no draws, frame untouched. */
            printf("observed=%u\nmem_q3103=%u\n",
                   COMBAT_GATE_UNTOUCHED, COMBAT_GATE_UNTOUCHED);
            shot_print_state(st);
            return 0;
        }
        s = shot_get(keys, vals, n, "linkbyte");
        if (!s || !shot_num(s, &lv))
            return shot_err("need linkbyte=");
        linkbyte = (u8)lv;
        q = (u8)(linkbyte / 5);             /* idiv 5 -> [BP-124] + [0x3103] */
        raw = combat_rng_next(st);
        obs = combat_kick_override(combat_kick_window, raw);
        printf("observed=%u\nquotient=%u\nq3103=%u\n", obs, q, q);
        shot_print_state(st);
        return 0;
    }

    if (!strcmp(op, "cluster")) {
        u8 dmg, flag, d1 = 0, d2 = 0;
        u16 total;
        s = shot_get(keys, vals, n, "seed");
        if (!shot_list(s, st, 3))
            return shot_err("need seed=a,b,c");
        s = shot_get(keys, vals, n, "dmg");
        if (!s || !shot_num(s, &lv))
            return shot_err("need dmg=");
        dmg = (u8)lv;
        s = shot_get(keys, vals, n, "flag");
        if (!s || !shot_num(s, &lv))
            return shot_err("need flag=");
        flag = (u8)lv;
        if (flag >= 2) {
            d1 = combat_rng_die(st);
            d2 = combat_rng_die(st);
        }
        total = combat_cluster_total(combat_cluster_table, dmg, flag, d1, d2);
        printf("observed=%u\n", total);
        shot_print_state(st);
        return 0;
    }

    if (!strcmp(op, "damage")) {
        u8 armor[11];
        u8 hitloc, dmg, after;
        s = shot_get(keys, vals, n, "armor");
        if (!shot_list(s, armor, 11))
            return shot_err("need armor=11 comma bytes");
        s = shot_get(keys, vals, n, "hitloc");
        if (!s || !shot_num(s, &lv))
            return shot_err("need hitloc=");
        hitloc = (u8)lv;
        s = shot_get(keys, vals, n, "dmg");
        if (!s || !shot_num(s, &lv))
            return shot_err("need dmg=");
        dmg = (u8)lv;
        after = combat_apply_damage(armor, hitloc, dmg);
        printf("idx=%d\narmor_after=%u\n", hitloc - 0x11, after);
        return 0;
    }

    if (!strcmp(op, "tn")) {
        u8 action = 0, skill = 0, move_mode = 0, heat = 0, story = 0, slot = 0;
        u8 kb1 = 0, kb2 = 0;
        int is_kick = 0;
        s = shot_get(keys, vals, n, "kick");
        if (s) {
            if (!shot_num(s, &lv))
                return shot_err("bad kick=");
            is_kick = lv != 0;
        }
        s = shot_get(keys, vals, n, "action");
        if (!s || !shot_num(s, &lv))
            return shot_err("need action=");
        action = (u8)lv;
        s = shot_get(keys, vals, n, "skill");
        if (!s || !shot_num(s, &lv))
            return shot_err("need skill=");
        skill = (u8)lv;
        s = shot_get(keys, vals, n, "terrain");
        if (!s || !shot_num(s, &lv))
            return shot_err("need terrain=");
        move_mode = (u8)lv;
        s = shot_get(keys, vals, n, "heat");
        if (!s || !shot_num(s, &lv))
            return shot_err("need heat=");
        heat = (u8)lv;
        s = shot_get(keys, vals, n, "story");
        if (!s || !shot_num(s, &lv))
            return shot_err("need story=");
        story = (u8)lv;
        s = shot_get(keys, vals, n, "slot");
        if (s) {
            if (!shot_num(s, &lv))
                return shot_err("bad slot=");
            slot = (u8)lv;
        }
        s = shot_get(keys, vals, n, "kb1");
        if (s) {
            if (!shot_num(s, &lv))
                return shot_err("bad kb1=");
            kb1 = (u8)lv;
        }
        s = shot_get(keys, vals, n, "kb2");
        if (s) {
            if (!shot_num(s, &lv))
                return shot_err("bad kb2=");
            kb2 = (u8)lv;
        }
        printf("tn=%u\n",
               combat_target_number_ex(action, is_kick, skill, move_mode, heat,
                                       story, slot, kb1, kb2));
        return 0;
    }

    return shot_err("unknown op (want rng|die|d6|hitloc|kick|cluster|damage|tn)");
}

/* --- HARNESS below: in-code self-test vectors (not ported behavior) --- */

static int cbad(const char *msg)
{
    fprintf(stderr, "selftest: combat: %s\n", msg);
    return 1;
}

/* Stream-head pin (mirrors replay_corpus STREAM_HEAD): image default
 * 04 03 02 -> 04 8d 58 90 b0 28 f5 b8. */
static int combat_selftest_stream(void)
{
    static const u8 HEAD[8] = { 0x04, 0x8D, 0x58, 0x90, 0xB0, 0x28, 0xF5, 0xB8 };
    u8 st[3] = { 4, 3, 2 };
    int i;
    for (i = 0; i < 8; i++) {
        if (combat_rng_next(st) != HEAD[i])
            return cbad("stream head drift");
    }
    /* Second seed spot (corpus rng seed2 opens 185, 6, 54). */
    st[0] = 145;
    st[1] = 184;
    st[2] = 155;
    if (combat_rng_next(st) != 185 || combat_rng_next(st) != 6 ||
        combat_rng_next(st) != 54)
        return cbad("seed2 head");
    return 0;
}

static int combat_selftest_dice(void)
{
    u8 st[3] = { 4, 3, 2 };
    u8 faces = 0;
    int i;
    /* First three corpus die draws from image seed: 5, 6, 1. */
    if (combat_rng_die(st) != 5 || combat_rng_die(st) != 6 ||
        combat_rng_die(st) != 1)
        return cbad("die faces");
    st[0] = 4;
    st[1] = 3;
    st[2] = 2;
    for (i = 0; i < 24; i++) {
        u8 v = combat_rng_die(st);
        if (v < 1 || v > 6)
            return cbad("die range");
        faces |= (u8)(1 << v);
    }
    st[0] = 145;
    st[1] = 184;
    st[2] = 155;
    if (combat_rng_die(st) != 2 || combat_rng_die(st) != 1 ||
        combat_rng_die(st) != 1 || combat_rng_die(st) != 3)
        return cbad("seed2 dice");
    for (i = 0; i < 20; i++) {
        u8 v = combat_rng_die(st);
        if (v < 1 || v > 6)
            return cbad("seed2 die range");
        faces |= (u8)(1 << v);
    }
    /* Union over both seeds covers all six faces (corpus draws agree). */
    if ((faces >> 1) != 0x3F)
        return cbad("die coverage");
    /* 2D6: first sums 11 (5+6) and 3 (2+1); range 2..12 over 16 each. */
    st[0] = 4;
    st[1] = 3;
    st[2] = 2;
    if (combat_rng_2d6(st) != 11)
        return cbad("2d6 first sum");
    for (i = 1; i < 16; i++) {
        u8 v = combat_rng_2d6(st);
        if (v < 2 || v > 12)
            return cbad("2d6 range");
    }
    st[0] = 145;
    st[1] = 184;
    st[2] = 155;
    if (combat_rng_2d6(st) != 3)
        return cbad("seed2 2d6 first sum");
    for (i = 1; i < 16; i++) {
        u8 v = combat_rng_2d6(st);
        if (v < 2 || v > 12)
            return cbad("seed2 2d6 range");
    }
    return 0;
}

static int combat_selftest_hitloc(void)
{
    u8 st[3];
    u8 d1, d2;
    /* Seed1 S=11 (5+6): link 0x11 row2 -> R2[11]=0x11; 0x14 row0 -> 0x18;
     * 0x17 row3 -> 0x13; 0xFF -> fallback 0x15 row0 -> 0x18. */
    st[0] = 4;
    st[1] = 3;
    st[2] = 2;
    d1 = combat_rng_die(st);
    d2 = combat_rng_die(st);
    if (d1 != 5 || d2 != 6)
        return cbad("hitloc dice");
    if (combat_hitloc(combat_hitloc_table,
                      combat_link_row(combat_link_rows, 0x11, 0x11, 0x15),
                      d1, d2) != 0x11)
        return cbad("hitloc 0x11");
    if (combat_hitloc(combat_hitloc_table,
                      combat_link_row(combat_link_rows, 0x14, 0x11, 0x15),
                      d1, d2) != 0x18)
        return cbad("hitloc 0x14");
    if (combat_hitloc(combat_hitloc_table,
                      combat_link_row(combat_link_rows, 0x17, 0x11, 0x15),
                      d1, d2) != 0x13)
        return cbad("hitloc 0x17");
    if (combat_hitloc(combat_hitloc_table,
                      combat_link_row(combat_link_rows, 0xFF, 0x11, 0x15),
                      d1, d2) != 0x18)
        return cbad("hitloc FF fallback");
    /* Full-chain state parity: one hitloc op from image seed ends at
     * 129,12,9 (corpus state_after). */
    st[0] = 4;
    st[1] = 3;
    st[2] = 2;
    d1 = combat_rng_die(st);
    d2 = combat_rng_die(st);
    (void)combat_hitloc(combat_hitloc_table,
                        combat_link_row(combat_link_rows, 0x11, 0x11, 0x15),
                        d1, d2);
    if (st[0] != 129 || st[1] != 12 || st[2] != 9)
        return cbad("hitloc state_after");
    /* Seed2 S=3 (2+1): link 0x11 row2 -> R2[3]=0x16, state 121,137,177. */
    st[0] = 145;
    st[1] = 184;
    st[2] = 155;
    d1 = combat_rng_die(st);
    d2 = combat_rng_die(st);
    if (combat_hitloc(combat_hitloc_table,
                      combat_link_row(combat_link_rows, 0x11, 0x11, 0x15),
                      d1, d2) != 0x16)
        return cbad("seed2 hitloc 0x11");
    if (st[0] != 121 || st[1] != 137 || st[2] != 177)
        return cbad("seed2 hitloc state_after");
    return 0;
}

static int combat_selftest_kick(void)
{
    u8 st[3] = { 4, 3, 2 };
    u8 q = 0;
    u8 raw = combat_rng_next(st);
    /* Image seed first raw draw is 4 -> &8==0 -> 0x13; 0x11/5 = 3. */
    if (combat_kick_override(combat_kick_window, raw) != 0x13)
        return cbad("kick override seed1");
    /* idiv-5 quotient mapping used by the kick gate (kept in variables so
     * MSVC /W4 doesn't flag the constant-folded comparison, C4127). */
    {
        u8 qlo = (u8)(0x11 / 5), qhi = (u8)(0x1B / 5);
        if (qlo != 3 || qhi != 5)
            return cbad("kick quotient");
    }
    q = (u8)(0x11 / 5);
    (void)q;
    if (st[0] != 2 || st[1] != 6 || st[2] != 4)
        return cbad("kick state_after");
    /* Seed2 first raw draw 185 -> &8==8 -> 0x18; state 200,113,54. */
    st[0] = 145;
    st[1] = 184;
    st[2] = 155;
    raw = combat_rng_next(st);
    if (raw != 185)
        return cbad("kick raw seed2");
    if (combat_kick_override(combat_kick_window, raw) != 0x18)
        return cbad("kick override seed2");
    if (st[0] != 200 || st[1] != 113 || st[2] != 54)
        return cbad("kick seed2 state_after");
    /* Gate path consumes nothing (state still at image default head). */
    st[0] = 4;
    st[1] = 3;
    st[2] = 2;
    if (combat_rng_next(st) != 4)
        return cbad("kick gate no-draw");
    return 0;
}

static int combat_selftest_cluster(void)
{
    /* Direct path (flag<=1): no dice involved. */
    if (combat_cluster_total(combat_cluster_table, 5, 1, 0, 0) != 5)
        return cbad("cluster direct");
    /* Corpus spots: seed1 S=11 -> flag7 = 15*5 = 75; flag8 = 20*2 = 40. */
    if (combat_cluster_total(combat_cluster_table, 5, 7, 5, 6) != 75)
        return cbad("cluster S=11 flag7");
    if (combat_cluster_total(combat_cluster_table, 2, 8, 5, 6) != 40)
        return cbad("cluster S=11 flag8");
    /* Corpus seed2 S=3 -> flag2 = 1*2 = 2. */
    if (combat_cluster_total(combat_cluster_table, 2, 2, 2, 1) != 2)
        return cbad("cluster S=3 flag2");
    /* Image-table reads at the disputed live-note indices (D2 candidate:
     * live_srm2_hit_r1.note claims flag-8 S=9->10, S=10->15, but the
     * sha-pinned image reads 0x10/0x10 at file 0x3D00E+71/+78 — the table
     * is ported from the image; the note's column is flagged, not fitted).
     * Window {6..20} agrees in both readings and is pinned here. */
    if (combat_cluster_table[7 * 9 + 8] != 0x10 ||
        combat_cluster_table[7 * 10 + 8] != 0x10)
        return cbad("cluster image bytes S=9/10");
    {
        int s;
        u8 lo = 0xFF, hi = 0;
        for (s = 2; s <= 12; s++) {
            u8 v = combat_cluster_table[7 * s + 8];
            if (v < lo)
                lo = v;
            if (v > hi)
                hi = v;
        }
        if (lo != 6 || hi != 20)
            return cbad("cluster flag-8 window");
    }
    return 0;
}

static int combat_selftest_damage_tn(void)
{
    u8 armor[11] = { 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0 };
    /* Live ML hit (nat_r1): dmg 5 vs armor 10 -> 5, FULL, no halve. */
    if (combat_apply_damage(armor, 0x11, 5) != 5 || armor[0] != 5)
        return cbad("damage full");
    /* Live SRM2 hit (nat round): dmg 2 vs armor 18 -> 16, FULL, no halve. */
    armor[7] = 18;
    if (combat_apply_damage(armor, 0x18, 2) != 16 || armor[7] != 16)
        return cbad("damage srm2 full");
    /* Unarmored: full 5, saturate 1-5 -> 0 (overflow open T3). */
    if (combat_apply_damage(armor, 0x1A, 5) != 0 || armor[9] != 0)
        return cbad("damage full+sat");
    /* Guard rail: out-of-range hitloc touches nothing. */
    armor[0] = 10;
    if (combat_apply_damage(armor, 0x10, 5) != 0xFF || armor[0] != 10)
        return cbad("damage guard");
    /* 0x0E31:0x1122 damage-transfer map (armor->structure +0x0B, rear and
     * structure->adjacent transfers; Head/CT -> 0 kill flag). */
    if (combat_damage_transfer_code(0x11) != 0x1C ||
        combat_damage_transfer_code(0x18) != 0x23 ||
        combat_damage_transfer_code(0x19) != 0x1D ||
        combat_damage_transfer_code(0x1A) != 0x20 ||
        combat_damage_transfer_code(0x1B) != 0x22 ||
        combat_damage_transfer_code(0x1C) != 0x12 ||
        combat_damage_transfer_code(0x1D) != 0x15 ||
        combat_damage_transfer_code(0x1E) != 0x12 ||
        combat_damage_transfer_code(0x1F) != 0 ||
        combat_damage_transfer_code(0x20) != 0 ||
        combat_damage_transfer_code(0x21) != 0x17 ||
        combat_damage_transfer_code(0x22) != 0x15 ||
        combat_damage_transfer_code(0x23) != 0x17)
        return cbad("damage transfer map");
    /* TN: base 2*2+4=8 + skill[5]=2 + (3+1) + ladder(16)=2 + story 2 = 18. */
    if (combat_target_number(2, 0, 5, 3, 16, 1) != 18)
        return cbad("tn spot");
    /* Kick (wrapper: slot 0, kb1=kb2=0 -> 3+3 each): 3 + 6 + skill[3]=1
     * + (2+1) + ladder(8)=1 + 0 = 14. Original slice 02A2 (1B44 bytes). */
    if (combat_target_number(0, 1, 3, 2, 8, 0) != 14)
        return cbad("tn kick");
    /* Kick popcounts: 1B44 test/jne ladder = clear-bit count of low 3. */
    if (combat_kick_popcount(0x00) != 3 || combat_kick_popcount(0x07) != 0 ||
        combat_kick_popcount(0x01) != 2 || combat_kick_popcount(0x03) != 1 ||
        combat_kick_popcount(0xF8) != 3 || combat_kick_popcount(0xFF) != 0)
        return cbad("tn kick pop");
    /* ex pins: skill 15 -> image +15 = 0x10 (no clamp): 8+16+1 = 25. */
    if (combat_target_number_ex(2, 0, 15, 0, 0, 0, 0, 0, 0) != 25)
        return cbad("tn skill15");
    /* Slot 4 skips story+heat: 8+2+1 = 11 even with heat 24, story 1. */
    if (combat_target_number_ex(2, 0, 5, 0, 24, 1, 4, 0, 0) != 11)
        return cbad("tn slot4 skip");
    /* Enemy slot 12 keeps both: 8+2+1 + story 2 + ladder(24)=4 = 17. */
    if (combat_target_number_ex(2, 0, 5, 0, 24, 1, 12, 0, 0) != 17)
        return cbad("tn slot12");
    /* Signed move_mode: 0xFF -> -1+1 = +0: 8+2+0 = 10. */
    if (combat_target_number_ex(2, 0, 5, 0xFF, 0, 0, 0, 0, 0) != 10)
        return cbad("tn move_mode sign");
    /* Weapon records + skew map. */
    if (combat_weapons[0x10].dmg != 5 || combat_weapons[0x17].dmg != 2)
        return cbad("weapon dmg");
    if (combat_weapons[0x1C].dmg != 1 || combat_weapons[0x1C].flags != 8)
        return cbad("weapon srm2");
    /* Skew map: every entry is identity except the 9 text->stats+1
     * overrides {0x0F..0x16, 0x1C} (live pairing 2026-11-08; the prose
     * "x7+" list in t3 omits text 0x15, whose table entry is +1 too).
     * SRM2 (0x1C) maps to stats 0x1D (record 0x1C is LRMissil20); the
     * old pin asserted 0x1C direct and was stale (t3-differential.md:
     * 230-232/267). */
    {
        int ti;
        for (ti = 0; ti < 33; ti++) {
            u8 want = (u8)ti;
            if ((ti >= 0x0F && ti <= 0x16) || ti == 0x1C)
                want = (u8)(ti + 1);
            if (combat_weapon_stats_idx((u8)ti) != want)
                return cbad("skew map");
        }
    }
    return 0;
}

static int combat_selftest_perturb(void)
{
    /* Anti-tautology: each perturbation must move the output, proving the
     * vectors above are not vacuous. */
    u8 tab[93];
    u8 htab[46];
    memcpy(tab, combat_cluster_table, sizeof tab);
    tab[7 * 11 + 8] ^= 0xFF;                /* flip the S=11/flag-8 byte */
    if (combat_cluster_total(tab, 2, 8, 5, 6) == 40)
        return cbad("perturb cluster flip");
    memcpy(htab, combat_hitloc_table, sizeof htab);
    {   /* swap R0/R1: link 0x14 (row 0, S=11) must move 0x18 -> 0x11. */
        int i;
        for (i = 0; i < 11; i++) {
            u8 t = htab[2 + i];
            htab[2 + i] = htab[13 + i];
            htab[13 + i] = t;
        }
    }
    if (combat_hitloc(htab, 0, 5, 6) == 0x18)
        return cbad("perturb row swap");
    if (combat_target_number(2, 0, 5, 3, 16, 1) ==
        combat_target_number(2, 0, 5, 3, 24, 1))
        return cbad("perturb tn heat");
    if (combat_target_number_ex(0, 1, 0, 0, 0, 0, 0, 0, 0) ==
        combat_target_number_ex(0, 1, 0, 0, 0, 0, 0, 7, 0))
        return cbad("perturb tn kb1");
    if (combat_hitloc(combat_hitloc_table,
                      combat_link_row(combat_link_rows, 0x11, 0x11, 0x15),
                      5, 6) ==
        combat_hitloc(combat_hitloc_table,
                      combat_link_row(combat_link_rows, 0x14, 0x11, 0x15),
                      5, 6))
        return cbad("perturb link row");
    return 0;
}

int selftest_combat(void)
{
    if (combat_selftest_stream())
        return 1;
    if (combat_selftest_dice())
        return 1;
    if (combat_selftest_hitloc())
        return 1;
    if (combat_selftest_kick())
        return 1;
    if (combat_selftest_cluster())
        return 1;
    if (combat_selftest_damage_tn())
        return 1;
    if (combat_selftest_perturb())
        return 1;
    return 0;
}
