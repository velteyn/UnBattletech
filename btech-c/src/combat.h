/* BattleTech CHI C recreation — combat resolution core (library only).
 * Mechanical transliteration of the verified post-fire resolution models.
 * No main-loop wiring (Ring 0-3 precedent: assets.c/blit.c are library-only).
 * Segments are caller-managed byte arrays (the original's DS/ES registers are
 * modelled as plain byte arrays passed in by the caller); canonical baked
 * tables below carry provenance. HARNESS-only helpers are marked HARNESS.
 *
 * Original: fn19FC_0BC0 (RNG byte roller), fn017D_19F3 (single die),
 *   fn017D_19DD (2D6), 1465:093F-098D (hitloc row + 2D6 + table),
 *   1465:0990-09EE (kick mod-5 + raw draw + bit-3 override),
 *   1465:09F1-0A3C (weapon record + cluster table), 1465:085B-08FE
 *   (halve-if-armored per-shot loop), 1465:0BC2 (story armor write),
 *   1000:481A-48CC (to-hit TN build), 1000:4F60 (kick override),
 *   1000:4F92 (cluster), 1000:0B3D (damage slot-advance, open).
 */
#ifndef BTECH_COMBAT_H
#define BTECH_COMBAT_H

#include "types.h"

/* Image default RNG state (file 0x3F170): 04 03 02. HARNESS set/get exist so
 * the differential driver can seed exact states without touching globals. */
#define COMBAT_RNG_DEFAULT_S0 0x04
#define COMBAT_RNG_DEFAULT_S1 0x03
#define COMBAT_RNG_DEFAULT_S2 0x02

/* Gate-path marker: the kick slice (1465:0990) with [BP-72] != 0x20 skips
 * everything — no draws, memory untouched. The corpus kick-gate records pin
 * the untouched frame word 0xCAFE (51966); the CLI replays it verbatim. */
#define COMBAT_GATE_UNTOUCHED 0xCAFE

/* One exact 19FC:0BC0 step, in place (carry=(s0>>1)&1; al=s0>>2;
 * s2=rotl1(s2,carry); s1=rotl1(s1,carry); carry=~carry;
 * al=(al-s0_old-carry)&0xFF; c=al&1; al>>=1; s0=(s0_old>>1)|(c<<7);
 * return (s0^s1)&0xFF). Preserves BX/CX/DX/DI/SI i.e. no other state.
 * Original: fn19FC_0BC0 (runtime 19FC:0BC0 = file 0x1C7B0; state
 * ES=0x3858:0x4FC0). */
u8 combat_rng_next(u8 state[3]);

/* Single die via the 19F3 rejection loop (v=AX&7, re-roll while v>5).
 * Original: fn017D_19F3. */
u8 combat_rng_die(u8 state[3]);

/* 2D6: die()+die() (sums 2..12). Original: fn017D_19DD. */
u8 combat_rng_2d6(u8 state[3]);

/* Hitloc table read: hit_table[row*11+(d1+d2)], d1+d2 in 2..12 addresses
 * the 11 row bytes directly. hit_table points at the code base 0x2E40
 * (2-byte FE 05 pad + R0..R3), NOT at R0. Caller-managed segment bytes.
 * Original: 1465:093F-098D ([0x2E40][row*11+2D6]; unicorn tables_bench
 * H-slice 48/48). */
u8 combat_hitloc(const u8 *hit_table, u8 row, u8 d1, u8 d2);

/* Link byte -> row: link==0xFF falls back to the alternate link byte
 * (ES:[BX+0x45B6]), else row_table[link-base] (table at [0x2D11]).
 * Original: 1465:093F head (link=ES:2A0F:[BX+0x396C], FF->ES:[BX+0x45B6];
 * row=[0x2D11][link-[BP-96]]). */
u8 combat_link_row(const u8 *row_table, u8 link, u8 base, u8 fallback);

/* Kick override: kick_window[raw&8] ([0x2E43+(RNG&8)] -> 0x13/0x18).
 * kick_window is the 9-byte 0x2E43 window (HIT[3..11] = R0[1..9]);
 * only indices 0 and 8 are ever addressed. Caller-managed segment bytes.
 * Original: 1465:0990-09EE + 1000:4F60 (unicorn tables_bench K-slice). */
u8 combat_kick_override(const u8 *kick_window, u8 raw);

/* Cluster total: flag<=1 -> dmg directly (no draw, JBE skip);
 * else cluster_table[7*(d1+d2)+flag]*dmg (flags 2..8).
 * Caller draws d1/d2 first (2D6 at 1465:0A1A) and only calls this for the
 * table path; the flag<=1 guard mirrors the JBE and keeps CLI/direct use
 * draw-free. Caller-managed segment bytes.
 * Original: 1465:09F1-0A3C ([0x2E5E][7*2D6+count]; unicorn C-slice). */
u16 combat_cluster_total(const u8 *cluster_table, u8 dmg, u8 flag,
                         u8 d1, u8 d2);

/* Story-direct armor write for one shot: idx=hitloc-0x11 into the 11-byte
 * armor array (hitloc = story offset 0x11..0x1B directly; BX=0x7D*slot+
 * hitloc, -14556 = +0xC724). NO halve on the story path: every live
 * 0BC2 trip (MG 2x3, ML 5x2, SRM2 2x1, 2026-11-08 + 2026-12-12, incl. vs
 * armor 11..20) wrote FULL record dmg, so the sar in 1465:085B and the
 * 08xx halve/absorb fork (armor>=dmg/2) operate scratch-side ([BP-124] /
 * pre-slot scratch per Nov-08 REA sweep) or on an unobserved gate — never
 * observed on a story write. Saturates at 0. NOTE (v3): this is the legacy
 * single-write helper (CLI op=damage); the battle damage loop now uses the
 * decoded armor→structure transfer chain in battle.c plus
 * combat_damage_transfer_code below.
 * Out-of-range hitloc: HARNESS guard, array untouched, returns 0xFF.
 * Original: 1465:085B-08FE (per-shot loop) + 1465:0BC2 (sub ES:[BX-14556],CL). */
u8 combat_apply_damage(u8 armor[11], u8 hitloc, u8 dmg);

/* Damage-transfer code rewrite: 0x0E31:0x1122 map (jump table cs:0x118E,
 * file 0x1289E, decoded 2026-12-16). Armor band 0x11..0x18 -> +0x0B
 * (structure); rear armor 0x19->0x1D, 0x1A->0x20, 0x1B->0x22; structure
 * band 0x1C LA->0x12 LT, 0x1D LT->0x15 CT, 0x1E LL->0x12 LT, 0x21 RA->0x17
 * RT, 0x22 RT->0x15 CT, 0x23 RL->0x17 RT. Head/CT structure 0x1F/0x20
 * transfer to the kill flag (returns 0; callers test 0x1F/0x20 explicitly).
 * Unknown inputs return 0. Original: 0x0E31:0x1122 (file 0x12832). */
u8 combat_damage_transfer_code(u8 code);

/* To-hit number (TN slice 1465:0297-0428): base action*2+4 (weapon 0x20
 * kick -> 3, action ignored); + kick popcounts (two 0FAE:1B44 calls on the
 * kick bytes, 3 minus set-bit count of each byte's low 3 bits); + attacker movement
 * ([0x5654:BX+0x32C6] BX=0x30*slot, cbw sign-extended, +1 — negative bytes
 * subtract); + skill ([0x5656:BX+0x2D1A], NO clamp); + story (+2 on
 * nonzero test byte [0xC79B] party / [0xC3B3] enemy) and heat (four
 * threshold INCs on [BX+0x6E] party / [BX+0x66] enemy: >=8, >=0x0D,
 * >=0x11, >=0x18) ONLY for party slots 0-3 and enemy slots 12-15.
 * NOTE: the separate >>3 term lives LATER at 1465:0924 ([BX+0x32AE]>>3,
 * 091D-path only) and is NOT part of this slice.
 * Original: 1465:0297-0428 (unicorn tn_bench). */
u16 combat_target_number(u8 action, int is_kick, u8 skill, u8 move_mode,
                         u8 heat, u8 story_byte);
/* Slot-aware TN builder (same slice): story/heat addends apply only to
 * party slots 0-3 and enemy slots 12-15; slots 4..11 get neither.
 * Kick bytes kb1/kb2 are the pool bytes at +0xC748/+0xC749 for `slot`
 * (only read when is_kick). The 6-arg wrapper assumes party slot 0 scope
 * with zeroed kick bytes (battle.c callers pass no slot; slot-aware
 * callers use this). HARNESS: --shot op=tn takes optional slot=/kb1=/kb2=
 * keys (default 0) for the differential driver. */
u16 combat_target_number_ex(u8 action, int is_kick, u8 skill, u8 move_mode,
                            u8 heat, u8 story_byte, u8 slot, u8 kb1,
                            u8 kb2);
/* One 0FAE:1B44 popcount: count of CLEAR bits among kb's low 3 bits. */
u8 combat_kick_popcount(u8 kb);
/* DS:0x2D1A target-movement TN addend: 1AE8:02F6/0321 indexes the
 * [0x5656:0x2D1A] table by the TARGET unit's accepted non-zero move
 * count ([bp+target-0x78], 0..12) — classic target-movement ladder
 * 00 00 00 01 01 02 02 03 03 03 04 04 04. (The third parameter of
 * combat_target_number_ex is this same 2D1A index, historically named
 * "skill" before the 2026-12-17 correction.) */
u8 combat_target_move_tn(u8 accepted_steps);

/* Weapon record: byte0=dmg, byte1=count/flags, stride 0x11 stats[6]+name[11].
 * Baked from the runtime-captured table (NOT in image — file shows pointers
 * there). Original: records at ES=0x3858:0x2EE3, SI=0x11*[BP-72]. */
typedef struct {
    u8 dmg;
    u8 flags;
    u8 b2;
    u8 b3;
    u8 b4;
    u8 heat;
    char name[12];
} CombatWeapon;

/* Text<->stats skew map: displayed text name = stats[idx-1] for the 9
 * skewed pairs (text 0x0F..0x16, 0x1C -> stats +1); all else identity.
 * 0x1C is SRMissile2 text -> stats 0x1D (record 0x1C is LRMissil20;
 * live [BP-0x48]=0x1D, canonical idx29, bld.c
 * s_weapon_names[29]="SRMissile2"; t3-differential.md:230-232/267).
 * Returns the stats-table index for a displayed-text index.
 * Original: pairing observed live 2026-11-08 (see t3 §Weapon table). */
u8 combat_weapon_stats_idx(u8 text_idx);

/* Canonical baked tables (see combat.c for byte provenance). */
extern const u8 combat_hitloc_table[46];   /* FE 05 pad + R0..R3 */
extern const u8 combat_link_rows[11];      /* [0x2D11] link-base 0..10 */
extern const u8 combat_kick_window[9];     /* [0x2E43] window HIT[3..11] */
extern const u8 combat_cluster_table[93];  /* [0x2E5E] flat, file 0x3D00E */
extern const u8 combat_skill_tn[384];       /* [0x5656] window, S-0x80..S+0xFF */
extern const u8 combat_text_to_stats[33];  /* skew lookup */
extern const CombatWeapon combat_weapons[33];

/* Flat-argv differential entry: --shot 'op=... ...' (no JSON parser, no new
 * dependencies). Prints flat k=v lines on stdout; returns 0 ok, 2 on bad
 * input. HARNESS (not ported behavior). */
int combat_shot_cli(const char *flatargs);

/* In-code vectors mirroring the replay_corpus self-test (stream head,
 * die faces, 2D6 range, hitloc/cluster spots, TN, damage, weapons) plus
 * anti-tautology perturbations. HARNESS. Returns 0 green, 1 red. */
int selftest_combat(void);

#endif /* BTECH_COMBAT_H */
