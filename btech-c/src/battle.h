/* BattleTech CHI C recreation — battle encounter scaffold (library only).
 * Scripted round runner wiring the Ring 5a resolution core (combat.c) into
 * a drivable battle: 24 unit slots, twin fog grids, phase tracking,
 * story-slot setup, per-unit scripted orders, single-shot resolution
 * (TN + hitloc + cluster + damage), kill marking, heat stub, wrap-up.
 * No main-loop wiring (Ring 0-3 precedent: library only).
 *
 * Original: fn0728_xxxx (encounter/wrap-up region) + 1000:458C combat loop
 *   shape (see BattleTechCHI/Scripts/Combat/CombatManager.cs, READ ONLY —
 *   Godot is the frozen reference, never modified; this ports the VERIFIED
 *   core semantics, not Godot approximations).
 */
#ifndef BTECH_BATTLE_H
#define BTECH_BATTLE_H

#include "types.h"
#include "combat.h"

#include <stddef.h>

/* Mirrors CombatTypes.MaxUnits / FogGridW,H / NumHitLocations (Godot
 * CombatTypes.cs, CombatState.cs — read-only reference). */
#define BATTLE_UNITS 24
#define BATTLE_LOCS 11
#define BATTLE_FOG_H 12
#define BATTLE_FOG_W 24
#define BATTLE_STORY_STRIDE 0x7D /* 125 B story slots (Eq_107947) */
#define BATTLE_NO_TARGET 0xFF    /* FIRE order: pick nearest enemy */

/* Mirrors CombatPhase (Godot CombatTypes.cs): Init/UnitLoop/Movement /
 * Targeting/ToHit/Fire/PostFire/HeatDissipation/Complete. */
typedef enum {
    BATTLE_INIT = 0,
    BATTLE_UNIT_LOOP,
    BATTLE_MOVEMENT,
    BATTLE_TARGETING,
    BATTLE_TOHIT,
    BATTLE_FIRE,
    BATTLE_POSTFIRE,
    BATTLE_HEAT,
    BATTLE_COMPLETE
} BattlePhase;

typedef enum {
    SIDE_PARTY = 0,
    SIDE_ENEMY = 1
} BattleSide;

typedef enum {
    KIND_MECH = 0,
    KIND_HUMAN = 1
} BattleKind;

typedef enum {
    ORDER_HOLD = 0, /* do nothing */
    ORDER_MOVE = 1, /* step toward nearest enemy */
    ORDER_FIRE = 2, /* fire weapons[weapon_stats_idx] at target */
    ORDER_FLEE = 3  /* mark fled (elude path) */
} BattleOrderKind;

typedef enum {
    OUTCOME_VICTORY = 0, /* restore armor from max template */
    OUTCOME_ELUDE = 1    /* skip wrap-up entirely (proven live E4) */
} BattleOutcome;

/* One combat unit. armor/maxarmor index 0..10 = story +0x11..+0x1B
 * (current) / +0x56..+0x60 (max template); see WIP 2026-11-07. */
typedef struct {
    int slot;              /* 0..23 */
    u8 side;               /* BattleSide */
    u8 kind;               /* BattleKind */
    char name[12];         /* staged display name (story name offset open) */
    u8 armor[BATTLE_LOCS];
    u8 maxarmor[BATTLE_LOCS];
    int x, y;              /* map tile (staged by caller) */
    int alive;             /* 1 in battle, 0 dead/empty */
    int fled;              /* 1 fled this battle */
    u8 action;             /* TN action code (CombatManager ActionCode) */
    u8 skill;              /* TN skill index ([0x5656] via combat.h) */
    u8 terrain;            /* TN terrain addend ([0x5654]+1) */
    u8 heat;               /* TN heat pool (model open; dissipate is no-op) */
    u8 story_byte;         /* TN story bit ([0xC79B] nonzero -> +2) */
    u8 link;               /* hitloc link byte (defender-staged; source open) */
    u8 link_base;          /* link table base ([BP-96]; corpus: 0x11) */
    u8 link_fallback;      /* FF-link alternate (corpus: 0x15) */
} BattleUnit;

/* One scripted order, indexed by unit slot in battle_run_round. */
typedef struct {
    BattleOrderKind kind;
    u8 weapon_stats_idx; /* index into the weapons table (record, e.g. 0x10) */
    u8 target;           /* unit slot, or BATTLE_NO_TARGET = nearest enemy */
    u8 range;            /* scripted engage range (Manhattan); over -> step */
} BattleOrder;

/* Single-shot dice audit trail (draw order: TN 2d6 -> hitloc 2 dice ->
 * cluster 2d6 only when flags>=2; cf. OPEN draw-census note in battle.c). */
typedef struct {
    int hit;
    u16 tn;
    u8 d_tn[2];
    u8 d_hit[2];
    u8 d_clu[2];
    u8 hitloc;
    u16 damage;
    int killed;
} BattleShot;

/* Mirrors CombatState (Godot CombatState.cs): twin fog grids, 24 slots,
 * phase + kill-chain state. Segments are caller-managed (weapons table is
 * passed in per call so perturbations can swap bytes without touching the
 * canonical const table; default is combat_weapons). */
typedef struct {
    BattleUnit units[BATTLE_UNITS];
    u8 fog[2][BATTLE_FOG_H][BATTLE_FOG_W];
    BattlePhase phase;
    int current_unit;
    u8 kills;
    u8 last_killer;
    u8 last_victim;
    int fled; /* any unit fled (elude path latch) */
} BattleState;

/* Zero all slots (alive=0), zero fog, phase INIT. HARNESS-neutral init. */
void battle_init(BattleState *b);

/* Stage one unit explicitly. Returns slot, or -1 on bad slot. */
int battle_add_unit(BattleState *b, int slot, u8 side, u8 kind,
                    const char *name, const u8 armor[BATTLE_LOCS],
                    const u8 maxarmor[BATTLE_LOCS], int x, int y);

/* Story setup: story slots 0-3 -> units 0-3 (party), 4-7 -> units 16-19
 * (enemy). ASSUMPTION (informed, not fully pinned): slot->unit lane choice
 * mirrors the live spawner layout (party lance low, enemy mechs high);
 * full slot->unit mapping beyond 0-7 is OPEN, humans fill remaining slots
 * in order (unstaged here). Occupied = story[0] not 0x00/0xFF (status-byte
 * offset assumed 0 — open). armor = story+0x11 (current), max = story+0x56
 * (template); kind defaults MECH, x/y zeroed (caller stages positions),
 * TN fields zeroed, link 0x11/base 0x11/fallback 0x15 (corpus defaults).
 * Original: encounter staging around 0728:0F10+ (C1 open). */
void battle_setup_story(BattleState *b, const u8 *story, size_t stride);

/* Nearest alive enemy unit slot, or -1. Manhattan distance. */
int battle_nearest_enemy(const BattleState *b, int slot);

/* One 8-dir sign step toward (tx,ty). SIMPLIFIED (no pathfinding, no
 * collision, no fog writes — original approach/collision open, C2). */
void battle_move_toward(BattleState *b, int slot, int tx, int ty);

/* Resolve one shot attacker->target with weapon record weapons[widx].
 * Drives phases TARGETING/TOHIT/FIRE/POSTFIRE. Hit rule: hit iff
 * (d1+d2) >= tn — read exactly off replay_corpus check_shot, which flags
 * (sum(tn_roll) < tn) != (not hit), i.e. sum<tn ⟺ miss. Dice order:
 * TN 2d6, then hitloc 2 dice (link row via combat_link_row), then cluster
 * 2d6 iff flags>=2 (combat_cluster_total), then combat_apply_damage
 * (full record dmg, saturate; crits/aux/structure OPEN). Kills via
 * battle_mark_kill_if_stripped. Draw-order vs the t3 census (A9) is OPEN:
 * this order is the one implemented; deviation risk noted in battle.c. */
BattleShot battle_fire_shot(BattleState *b, int attacker, int target,
                            u8 widx, u8 rng[3],
                            const CombatWeapon *weapons);

/* All-zero armor -> alive=0 + kill-chain bump. SIMPLIFIED kill rule: the
 * real cleanup (0EC0 roster scan + fog writes + destroyed markers, A6) is
 * OPEN; structure/crit kills are OPEN (A5). */
void battle_mark_kill_if_stripped(BattleState *b, int slot);

/* Heat dissipation: NO-OP. Heat pools/model are OPEN (C2); the hook exists
 * so the round driver mirrors the original phase shape. */
void battle_dissipate_heat(BattleState *b);

/* Wrap-up. Victory: restore every alive unit's armor from maxarmor
 * (template restore; the original 0728 pool/min-need loop, A7, is OPEN —
 * scaffold restores directly). Elude: NO-OP, proven live E4 (post-elude
 * story armor identical to pre-elude). No auto-detection (open). */
void battle_wrap_up(BattleState *b, BattleOutcome outcome);

/* One scripted round: phase UNIT_LOOP, iterate alive non-fled units in
 * slot order; MOVE steps toward nearest enemy; FIRE defaults target to
 * nearest enemy and steps (no shot) when Manhattan > order.range;
 * FLEE latches fled; HOLD skips. Ends with HEAT (no-op) + COMPLETE.
 * Returns shots fired. */
int battle_run_round(BattleState *b, const BattleOrder orders[BATTLE_UNITS],
                     u8 rng[3], const CombatWeapon *weapons);

/* In-code vectors from live observations (ground truth; corpus
 * transcription stays with the primary — vectors here are in-code only):
 * (a) nat_r1 ML text->rec 0x10 dmg 5 -> RRT loc10 (0x1B) 20->15;
 * (b) srm nat_r2 SRM2 text->rec 0x1D dmg 2 flag 2 1 hit -> RCT loc9
 * (0x1A) 18->16; (c) elude wrap-up no-restore. Plus setup/move/kill
 * spots and anti-tautology perturbations. HARNESS. Returns 0 green. */
int selftest_battle(void);

#endif /* BTECH_BATTLE_H */
