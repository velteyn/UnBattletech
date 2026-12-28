/* BattleTech CHI C recreation — battle encounter scaffold (library only).
 * Scripted round runner wiring the Ring 5a resolution core (combat.c) into
 * a drivable battle: 24 unit slots, per-slot path-step rows (24x24),
 * phase tracking,
 * story-slot setup, per-unit scripted orders, single-shot resolution
 * (TN + hitloc + cluster + damage), kill marking, heat stub, wrap-up.
 * v3 combat model: target-class dispatch (mech slots 0-3/12-15 -> Path B,
 * infantry slots 4-11/16-23 -> Path A), Path B armor->structure transfer
 * loop + 0x0E31:0x1122 chain + crit-flagger roll hooks, kick tonnage/5
 * pool, Path A infantry-record damage (16x0x11 C614-mirror array).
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

/* Mirrors CombatTypes.MaxUnits / NumHitLocations (Godot reference); the old
 * "fog grids" were corrected 2026-12-17 to the 24-slot x24-byte path-step
 * array at 0x2A0F:0x40B4 (12 signed dx,dy pairs/slot, 0x02 = empty). */
#define BATTLE_UNITS 24
#define BATTLE_LOCS 11
#define BATTLE_STRUCT 8
#define BATTLE_INFANTRY_RECORDS 16
#define BATTLE_INFANTRY_STRIDE 0x11
#define BATTLE_PATH_ROW 24 /* 12 signed (dx,dy) pairs; 0x02 sentinel */
#define BATTLE_STORY_STRIDE 0x7D /* 125 B story slots (Eq_107947) */
#define BATTLE_STORY_SLOTS 8    /* C724 story slots 0..7 (C530 = C724-4*0x7D) */
#define BATTLE_NO_TARGET 0xFF    /* FIRE order: pick nearest enemy */
#define BATTLE_CRIT_LOG 16       /* HARNESS: max crit-flagger 2D6 rolls kept */
#define BATTLE_DEFAULT_STRUCTURE 10 /* staged default structure per location */
#define BATTLE_DEFAULT_TONNAGE 20   /* staged default tonnage (kick pool = /5) */
#define BATTLE_TARGET_STAGES 12     /* 0x3800 table: 24 units x 12 stages */
#define BATTLE_ORDER_BYTES 48       /* 0x32C6 order-queue row: 12 x4-byte entries */
#define BATTLE_OWNED_UNITS 8        /* aC614 owned-unit records (0..7) */

/* Fixed combat messages printed by 1000:458C (docs/combat-system.md 25.5a:
 * miss DS:0x3EDE, hit DS:0x3EE7, kill DS:0x41FC). Recorded in
 * BattleState.last_shot_msg for the presentation bridge. */
#define BATTLE_MSG_NONE 0
#define BATTLE_MSG_MISS 1
#define BATTLE_MSG_HIT  2
#define BATTLE_MSG_KILL 3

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
    ORDER_FIRE = 2, /* fire weapon_stats_idx at target */
    ORDER_FLEE = 3  /* mark fled (elude path) */
} BattleOrderKind;

typedef enum {
    OUTCOME_VICTORY = 0, /* A7 wrap-up: pool/min-need repair + Tech salvage */
    OUTCOME_ELUDE = 1,   /* skip wrap-up entirely (proven live E4) */
    OUTCOME_PARTY_WIPE = 2 /* [014A]==0 finish (183B:0F41..0F4D): skips wrap-up
                            * and the 1251 victory tail; 183B:12E2 goes
                            * straight to the 141A position restore. The
                            * 0800:0496 death prompt / 0800:4DC7 restart is
                            * wired by loop.c (loop_combat_death_restart). */
} BattleOutcome;

/* Plan source tag (harness/ownership tag; executor core does not branch on
 * it — manual and AI plans both feed order_queue/target_table). */
typedef enum {
    BATTLE_PLAN_SCRIPTED = 0,
    BATTLE_PLAN_AI = 1,
    BATTLE_PLAN_MANUAL = 2
} BattlePlanSource;

/* One combat unit. armor index 0..10 = story +0x11..+0x1B (current);
 * maxarmor = story +0x56..+0x60 (max template); structure[0..7] =
 * story +0x1C..+0x23 (CurrentStructure[8]); max_structure = story
 * +0x61..+0x68 (MaxStructure[8], live-verified; wrap-up 0728:020A reads
 * mech-record +0x45+loc); tonnage = story +0x10 (the kick divisor source,
 * 1000:4F10-4F55). See memory-map §33.1 / §Mech Data. */
typedef struct {
    int slot;              /* 0..23 */
    u8 side;               /* BattleSide */
    u8 kind;               /* BattleKind */
    char name[12];         /* staged display name (story name offset open) */
    u8 armor[BATTLE_LOCS];
    u8 maxarmor[BATTLE_LOCS];
    u8 structure[BATTLE_STRUCT]; /* CurrentStructure[8], story +0x1C..+0x23 */
    u8 max_structure[BATTLE_STRUCT]; /* MaxStructure[8], story +0x61..+0x68 */
    u8 actuators[4];       /* story +0x24..+0x27 (crit handler nibbles +0x24/+0x25) */
    u8 crit_slots[35];     /* story +0x33..+0x55 crit/equipment bands (bit 0x80 = marked) */
    u8 ammo_stage[BATTLE_TARGET_STAGES]; /* story +0x27+stage ammo/weapon gate (10A2); 0 = stage invalid */
    u8 path_index;         /* per-slot path step cursor [562E]:slot+0x78 (0..12) */
    u8 equipped_weapon;    /* infantry equipped weapon idx (C5DB/C597); staged, default 0x10 */
    u8 walk_mp;            /* mech story +0x31 (C755) base walk MP; staged */
    u8 jump_mp;            /* mech story +0x32 (C756) jump MP; 0 = no jump */
    u8 inf_move_mp;        /* aC614 record byte +2 (C616) for 2474 infantry MP; staged */
    u8 inf_armor;          /* aC614 record byte +0xD (C621): >1 halves infantry MP */
    u8 crit_aux[4];        /* story +0x75..+0x78 crit-handler counters/flags */
    u8 tonnage;            /* story +0x10; kick damage pool = tonnage / 5 */
    int x, y;              /* map tile (staged by caller) */
    int alive;             /* 1 in battle, 0 dead/empty */
    int fled;              /* 1 fled this battle */
    u8 action;             /* TN action code (CombatManager ActionCode) */
    u8 skill;              /* TN skill index ([0x5656] via combat.h) */
    u8 display_409a;       /* per-unit byte [0x409A] (16AB attack 0x7E) */
    u16 anim_ptr;          /* [5640]:1F6 animation stream offset (0x270..0x2EF; seg 0x2965) */
    u8 d55e;               /* per-slot byte [0xD55E] (16AB attack 0) */
    u8 move_mode;         /* order-queue entry0 byte0 ([0x5654]:32C6): 0xFF stationary/no move, 0 Walk, 1 Run, 2 Jump; attacker TN uses sign_extend(byte)+1 = 0/1/2/3; heat wLoc06 uses byte+1 */
    u8 heat;               /* heat penalty byte: [0x6E] party/[0x66] enemy
                            * (TN thresholds 8/13/17/24; dissipation target) */
    u8 heat_pool;          /* per-round heat accumulator ([0x92]/[0x8A]) */
    u8 heat_surge;         /* heat-surge counter ([0xD576], Inferno = 3) */
    u8 round_count;        /* per-call accepted non-zero movement count
                            * ([bp-78h+slot], 0..12; CLEARED at each
                            * 1AE8:0034 round start, incremented at
                            * 1465:113F on accepted non-zero steps; feeds
                            * 0FAE:0C63 jump>3 replacement and 2D1A
                            * target-move TN) */
    u8 heat_vis;           /* LEGACY NAME (not heat): [0x32AE] per-slot
                            * render-derived terrain/cover modifier written by
                            * 0800:0E4B (0/2/4 infantry, 0/8/0x10 mech):
                            * TN >>3 (mech) / >>1 (non-mech), tail gate,
                            * -4 relief (aliases OPEN; staged/fixture-loaded;
                            * battle_present_0e4b is the C writer) */
    u8 heat_range;         /* LEGACY NAME (not heat): [0x3750] per-slot raw
                            * map tile-property byte map[0x7AD+cell] written
                            * by 0800:0E4B: tail 0x10..0x3F, relief <0x10,
                            * stale-retained for dead/offscreen slots
                            * (battle_present_0e4b is the C writer) */
    u8 story_byte;         /* TN story bit ([0xC79B] nonzero -> +2) */
    u8 link;               /* hitloc link byte (defender-staged; source open) */
    u8 link_base;          /* link table base ([BP-96]; corpus: 0x11) */
    u8 link_fallback;      /* FF-link alternate (corpus: 0x15) */
    /* A7 wrap-up state. occupied = story slot byte0 != 0xFF (C724+...);
     * marker_393c = combat-state word at [0x393C + slot*2] (kill cleanup
     * sets it to 1; [0x3954 + i*2] == marker_393c[12+i] because
     * 0x3954 = 0x393C + 12*2); story_7b = story slot byte +0x7B
     * (0xC79F; == 0xC8 is the 183B:273D early-out). story_byte0 mirrors
     * story slot +0 (C724+slot*0x7D; A6 saves it to 0x323E then sets 0xFF);
     * story_79/story_7a mirror +0x79/+0x7A (C79D/C79E owned-unit links,
     * 0xFF = unassigned; A6 unlinks them on a party-mech death). */
    u8 occupied;
    u16 marker_393c;
    u8 story_7b;
    u8 story_byte0;
    u8 story_79;
    u8 story_7a;
} BattleUnit;

/* One scripted order, indexed by unit slot in battle_run_round. */
typedef struct {
    BattleOrderKind kind;
    u8 weapon_stats_idx; /* index into the weapons table (record, e.g. 0x10) */
    u8 target;           /* unit slot, or BATTLE_NO_TARGET = nearest enemy */
    u8 range;            /* scripted engage range (Manhattan); over -> step */
} BattleOrder;

/* Single-shot dice audit trail. Draw order is the verified per-shot order
 * (live 2026-12-14, supersedes everything older): Path B (mech target
 * slots 0-3/12-15) = hitloc 2D6 -> [kick raw + override] -> [cluster 2D6
 * iff (flag&0x7F)>1] -> to-hit 2D6 -> [damage-loop crit-flag rolls 2D6
 * per structure-band pass]; Path A (infantry target slots 4-11/16-23) =
 * [pool dice per high-nibble count when flag&0x80 on EVERY shot] ->
 * confirm 2D6 -> [tail 2D6 on gated miss]. TN itself is draw-free. */
typedef struct {
    int hit;
    u16 tn;
    u8 d_tn[2];
    u8 d_hit[2];
    u8 d_clu[2];
    u8 d_tail[2];   /* tail 2D6 dice (valid iff tail_fired) */
    u8 hitloc;      /* Path B: rolled/overridden 0x11..0x1B; Path A: 0 */
    u16 damage;     /* damage pool before application (Path B transfer pool
                     * / Path A infantry pool; kick = tonnage/5) */
    int killed;
    int exited;     /* 0x80 silent-shot exit (Path B bit-7 record): no
                     * to-hit, no message, no damage. Consumed exactly
                     * hitloc 2D6 (+ raw if kick). */
    int path_b;     /* 1 = Path B (mech target slot 0-3/12-15),
                     * 0 = Path A (infantry target slot 4-11/16-23) */
    int tail_fired; /* tail 2D6 consumed (miss + gate all-set) */
    u8 kick_raw;    /* kick raw 0BC0 draw (valid iff widx==0x20, Path B) */
    u8 kick_quot;   /* kick idiv-5 quotient (link/5; OPEN: exact dividend
                     * source is presentation-side — tables_bench K-slice
                     * pins quotient=linkbyte/5; modeled here as the
                     * defender effective link / 5). Draw-free, feeds
                     * presentation only. NOTE: the actual kick damage pool
                     * is attacker tonnage/5 in BattleUnit.tonnage. */
    int crit_calls; /* Path B damage-loop crit-flag site calls (site-1 main
                     * path + site-2 Route-B transfer path), each rolls 2D6 */
    int crit_site1; /* site-1 calls (1465:0BDE, main path) */
    int crit_site2; /* site-2 calls (1465:0C8D, Route-B transfer path) */
    u8 crit_dice[BATTLE_CRIT_LOG][2]; /* 2D6 dice per call, in order */
    int inf_dice;   /* Path A pool dice count (flag&0x80 high-nibble count) */
    u8 d_inf[BATTLE_CRIT_LOG]; /* Path A pool dice in draw order */
} BattleShot;

/* --- Optional draw ledger (HARNESS instrumentation; disabled by default) ---
 * Records raw 19FC:0BC0 state advances grouped by the resolved draw site in
 * battle.c.  When disabled (g_battle_draw_ledger == NULL) every wrapper calls
 * combat_rng_next/die directly and observes no state.  Per-site counts are
 * RAW 0BC0 draws (a 19F3 die may consume multiple raw draws on rejection).
 * The executor inline path sites are HITLOC/KICK/CLUSTER/TOHIT/TAIL/
 * CRIT_ROLL/CRIT_DIE/CRIT_MARK/PATH_A_POOL/PATH_A_CONFIRM; PRESENT_48B7 is
 * the post-shot 0800:48B7 ANM-player entry draw (1AE8:1AD6, modeled in
 * battle_present_shot); ROUT is the post-round 183B:0EC2 draw outside
 * 1AE8:000C; WRAP_SCRAP is 0DAB:042A.
 * `shot` is a 1-based battle_fire_shot_core invocation counter (0 outside a
 * shot).  events[] is ordered; events_dropped counts overflow (site_draws/
 * site_calls/total_draws remain exact even when events overflow). */
#define BATTLE_DRAW_MAX_EVENTS 8192
typedef enum {
    BATTLE_DRAW_HITLOC = 0,      /* 1465:0971 Path B hitloc 2D6 */
    BATTLE_DRAW_KICK,            /* 1465:09D9 kick raw 0BC0 */
    BATTLE_DRAW_CLUSTER,         /* 1465:0A1A cluster 2D6 */
    BATTLE_DRAW_TOHIT,           /* 1465:0A42 Path B to-hit 2D6 */
    BATTLE_DRAW_TAIL,            /* 1465:1E52 tail 2D6 (both paths) */
    BATTLE_DRAW_CRIT_ROLL,       /* 1465:0BDE/0C8D -> 0FAE:11AB 2D6 */
    BATTLE_DRAW_CRIT_DIE,        /* 0FAE:11AB inline 19F3 effect die */
    BATTLE_DRAW_CRIT_MARK,       /* 0FAE:163E raw 0BC0 mark */
    BATTLE_DRAW_PATH_A_POOL,     /* 1465:13601/1364A pool 19F3 dice */
    BATTLE_DRAW_PATH_A_CONFIRM,  /* 1465:13659 Path A confirm 2D6 */
    BATTLE_DRAW_ROUT,            /* 183B:0EC2 post-round rout raw */
    BATTLE_DRAW_WRAP_SCRAP,      /* 0DAB:042A wrap scrap raw */
    BATTLE_DRAW_PRESENT_48B7,    /* every 0800:48B7 entry raw draw:
                                 * 1AE8:1AD6 ANM player (battle_present_shot)
                                 * and the outer post-shot 0D39/0D6E calls
                                 * (battle_present_post_shot); each entry
                                 * consumes exactly one raw 0BC0 byte */
    BATTLE_DRAW_POCKET_LOOT,    /* 0DAB:09EE pocket-loot cash draw (one raw
                                 * 0BC0 byte per 3954 marker; 183B:1251) */
    BATTLE_DRAW_SALVAGE,       /* 0DAB:04F9/0926 salvage marker attempt (two
                                 * raw 0BC0 bytes per attempt; 183B:124C) */
    BATTLE_DRAW_SITE_COUNT
} BattleDrawSite;

typedef struct {
    u8 site;   /* BattleDrawSite */
    u8 kind;   /* 0=raw 0BC0 byte, 1=19F3 die */
    u8 draws;  /* raw 0BC0 advances consumed (1..255) */
    u8 value;  /* returned raw byte or die face */
    u16 shot;  /* 1-based fire-core invocation, 0 outside a shot */
} BattleDrawEvent;

typedef struct {
    u32 site_draws[BATTLE_DRAW_SITE_COUNT];
    u32 site_calls[BATTLE_DRAW_SITE_COUNT];
    u32 total_draws;
    u32 total_calls;
    u32 shot_count;
    u32 event_count;
    u32 events_dropped;
    BattleDrawEvent events[BATTLE_DRAW_MAX_EVENTS];
} BattleDrawLedger;

/* Enable (and zero/reset) a caller-owned ledger, or disable with NULL.
 * reset() zeroes the counters of the currently enabled ledger; get() returns
 * the active ledger pointer (NULL when disabled).  Behavior-neutral: enabling
 * never changes RNG values/order or battle outcomes. */
void battle_draw_ledger_set(BattleDrawLedger *ledger);
void battle_draw_ledger_reset(void);
const BattleDrawLedger *battle_draw_ledger_get(void);
const char *battle_draw_site_name(int site);

/* Staged tile-property map for 1631:1BFE/0006 and 183B:193B (2026-12-18).
 * props[] mirrors the [5588]:0x7AD array window; lookup uses
 * props[base + idx] where base = [5586]:0x09ED word and idx follows the
 * routine formulas (0x96 center cell + parity/steps). gate = [558A]:0x0150;
 * blocked iff prop >= gate (passable iff prop < gate). The original has no
 * bounds check; C's len guard returns 0xFF (blocked) for out-of-range. */
#define BATTLE_MAP_MAX 0x800
#define BATTLE_MAP_RAW_MAX 0x3000
#define BATTLE_MAP_WINDOW 0x240 /* [1DE9]:07AD..09EC tile-prop window (3092:4314 staging buffer len 0x120 words) */
typedef struct {
    u8 props[BATTLE_MAP_MAX]; /* mirror of raw[7AD..FAD] (live 1DE9 map seg) */
    u16 len;
    u16 base; /* 09ED word */
    u8 gate;  /* 0150 threshold */
    /* 207F:1DF8 companions of [09ED] (verified UNBTECH_207F.c:2631-2643):
     * [09EF] = xt (block column) and [09F1] = yt*0x18 (block row offset);
     * base = col + row_off. */
    u16 col;     /* 09EF xt */
    u16 row_off; /* 09F1 yt*0x18 */
    /* Optional full 1DE9 map segment (0x0000..0x2FFF) for 207F:1314/13D9
     * dynamic 24x24 property-window rebuild. raw_len == 0 disables it
     * (open-map default used by unit selftests). */
    u8 raw[BATTLE_MAP_RAW_MAX];
    u16 raw_len;
} BattleTileMap;

/* Mirrors CombatState (Godot CombatState.cs): 24 slots, phase + kill-chain
 * state. path_steps replaces the retired fog-grid model (docs/combat-system.md
 * §20.3): [55D8]:0x40B4 24 slots x24 bytes, row stride 0x18, 12 signed
 * (dx,dy) pairs per slot, 0x02 = empty sentinel (init 183B:000A). Segments
 * are caller-managed (weapons table is passed in per call so perturbations
 * can swap bytes without touching the canonical const table). */

/* 0DAB:094B pocket-loot cash result (verified ASM 1085-1210) plus the
 * weapons-confiscated flag (L-AI-3b2). The weapon swap itself is a
 * separate pass (battle_loot_apply_swaps / battle_weapon_swap_15e6). */
typedef struct {
    int gate;        /* any 393C[slot] or 393C[slot+12] marker, slots 4..11
                      * (0DAB:096A..09B1 [BP-0Ah]) */
    int count;       /* N = slots 4..11 with 3954 (393C[slot+12]) != 0 */
    int draws;       /* raw 19FC:0BC0 draws performed (== N) */
    u16 sum;         /* cash added to D370:D372 after the max(sum,2) floor */
    u32 credits_before;
    u32 credits_after;
    /* 0DAB:0995..09AE [BP-0Ch]: set when any slot 4..11 with a 3954
     * marker has a nonzero byte at the literal address C6EB + 0x11*slot.
     * c6eb_bytes[i] is that byte for slot 4+i (computed before the cash
     * gate, exactly as the ASM scans). Address arithmetic: C6EB is
     * C614+0xD7 (record 12 +0xB), so C6EB+0x11*slot = C614+0xD7+0x11*slot
     * = record (12+slot) +0xB. For slots 4..11 that walks records
     * 16..23, i.e. bytes 0x0B..0x82 past the story base C724: story[0]
     * +0x0B,+0x1C,+0x2D,+0x3E,+0x4F,+0x60,+0x71 then story[1]+0x05 (NOT
     * story[slot-4]+0x0B; the earlier audit shortcut was wrong and the
     * GAME5 bytes 20 00 FF 22 22 02 FF 4E match the literal walk).
     * The meaning of the flag/bytes stays OPEN. */
    int weapons_flag;
    u8 c6eb_bytes[8];
} BattleLootResult;

/* 183B:117C..124C salvage gate, returned as a 4-bit mask (all four set ->
 * 0DAB:04F9 is called). Pure reads; the original tests them in order
 * 1->2->3->4 with no side effects. */
#define BATTLE_SALVAGE_GATE_MARKERS 0x1u /* any 393C[i] or 3954[i], i=0..3 */
#define BATTLE_SALVAGE_GATE_RECORD  0x2u /* any record i=0..7: byte0!=FF,
                                         * +8!=0, (s8)(+0xC)>=8 */
#define BATTLE_SALVAGE_GATE_STORY   0x4u /* any story[i][0]==FF, i=0..3 */
#define BATTLE_SALVAGE_GATE_WINDOW  0x8u /* all 9 bytes [55D0]:0x7A4..0x7AC
                                         * have bit7 clear */
#define BATTLE_SALVAGE_GATE_ALL     0xFu

/* HARNESS Yes/No callback for 0DAB:04F9 (DS:0FAE prompt, one per qualified
 * record). Returns nonzero = Yes. NULL = No (deterministic default). */
typedef int (*BattleSalvageCb)(void *user, int record, int actor, int attempt);

#define BATTLE_SALVAGE_MAX_GRANTS 16

typedef struct {
    int src;       /* [BP-2h] story source index (k or k-8) */
    int dst;       /* destination story slot 0..3 */
    int record;    /* C614 record index [BP-0Eh] */
    int marker;    /* cleared marker word k (0..15) */
    u8 wreck_type; /* 323E[src] copied to story[dst][0] */
} BattleSalvageGrant;

typedef struct {
    int gate;               /* BATTLE_SALVAGE_GATE_* mask */
    int actor;              /* max-Tech record 0..7 (default 0) */
    int max_tech;           /* signed max of (s8)C61D[+9], starts 0 */
    int records_processed;  /* qualified records that reached the prompt */
    int yes_count;
    int attempts;           /* marker attempts (exactly 2 raw draws each) */
    int draws;              /* == 2 * attempts (no other draws) */
    int refusals;
    int grants;
    int no_destination;     /* marker consumed but story 0..3 all occupied */
    int marker_cleared;     /* markers consumed */
    int marker_no_marker;   /* HARNESS guard: scan wrapped 16 words with no
                             * nonzero marker (the original hangs here) */
    int rng_missing;        /* HARNESS guard: a draw was needed with rng NULL */
    int grant_list_len;
    int grant_list_overflow;
    BattleSalvageGrant grant_list[BATTLE_SALVAGE_MAX_GRANTS];
    u8 rng_end[3];
} BattleSalvageResult;

/* --- 0DAB:094B weapon swap (L-AI-3b2) ---
 * C61F = record0 +0xB (selected weapon byte), C6A7[slot] = record(8+slot)
 * +0xB, C625 = record1 byte0, 395C[slot] = marker word 16+slot. */
typedef enum {
    BATTLE_SWAP_ASK = 0, /* C625 == 0xFF: compare C61F with C6A7[slot] */
    BATTLE_SWAP_MENU = 1 /* 0FDC:15E6 unit menu */
} BattleSwapKind;

typedef struct {
    int kind;            /* BattleSwapKind */
    int slot;            /* ASK: marker slot 0..7 */
    int current;         /* ASK: C61F (s8) */
    int candidate;       /* ASK: C6A7[slot] (s8) */
    int arg;             /* MENU: incoming weapon value */
    int count;           /* MENU: occupied record count */
    int occupied[8];     /* MENU: occupied record indices, record order */
    int weapons[8];      /* MENU: occupied records' +0xB values (s8) */
} BattleSwapCtx;

/* ASK: nonzero = Yes. MENU: return 0..count-1 to swap that list entry,
 * count (or anything out of range) to cancel. NULL cancels. */
typedef int (*BattleSwapCb)(void *user, const BattleSwapCtx *ctx);

#define BATTLE_SWAP_MAX_CHAIN 16

typedef struct {
    int occupied_count;
    int swaps;
    int duplicates;    /* swapped value equal to the old one (16C2 message) */
    int chain_len;
    int chain[BATTLE_SWAP_MAX_CHAIN]; /* swapped record indices, in order */
    int chain_overflow;
    int arg_out;       /* remaining arg (0 = chain ended) */
    int cancelled;
} BattleWeaponSwapResult;

typedef struct {
    int ran;           /* gate open and weapons flag set */
    int slots;         /* marker-present slots 0..7 scanned */
    int asks;          /* C625==FF interactive comparisons shown */
    int yes_count;
    int calls_15e6;    /* C625!=FF 0FDC:15E6 calls */
    int swaps;
    int duplicates;
} BattleLootSwapResult;

typedef struct {
    BattleUnit units[BATTLE_UNITS];
    u8 path_steps[BATTLE_UNITS][BATTLE_PATH_ROW];
    /* 0x32C6 per-slot order queue: 24 slots x 12 x4-byte entries
     * {mode, ((y>>12)&0xF)<<4|((x>>8)&0xF), x&0x7F, y&0x7F}; init all 0xFF
     * in 183B:000A (entry0 mode 0xFF=stationary, 0=Walk, 1=Run, 2=Jump). */
    u8 order_queue[BATTLE_UNITS][BATTLE_TARGET_STAGES][4];
    /* Path A infantry/pilot records: 16 records x 0x11, mirroring the
     * runtime array at ES:0xC614 (armor +0x0E, health +0x0F). Index map:
     * combat slots 4-11 -> records 0-7; slots >=16 -> records 8-15
     * (B28-8; memory-map gap 11). Staged by caller/tests. */
    u8 infantry_records[BATTLE_INFANTRY_RECORDS][BATTLE_INFANTRY_STRIDE];
    /* Story-slot mirror at C724 (8 slots x 0x7D). The C530 alias
     * (C724 - 4*0x7D) is the party guard the spawner reads at 0DAB:0F2E;
     * spawner 0DAB:0D3D writes slots 4..7 (enemy mechs) and D55E via
     * BattleUnit.d55e. battle_setup_story fills all 8 from its input. */
    u8 story[BATTLE_STORY_SLOTS][BATTLE_STORY_STRIDE];
    /* HARNESS staging for story slots 8..11 (0DAB:04F9 src = k or k-8 with
     * k up to 15 can reach 8..11). The original addresses are C724+0x7D*8..11
     * = 0xCB0C.., where 0xCB0C is the 2048-byte world-map visibility area
     * (SAVEGAME_DS_VISIBILITY); the game does not use them as story slots.
     * Identity of those bytes is OPEN; zero-filled default, staged by tests. */
    u8 story_hi[4][BATTLE_STORY_STRIDE];
    /* HARNESS fallback for the 9-byte 3x3 block-code window
     * [55D0]:0x7A4..0x7AC when map.raw is not staged (raw_len < 0x7AD).
     * The 183B:117C gate requires all 9 bytes < 0x80 (bit7 clear); ordinary
     * block codes 0x90..0x9F have bit7 set, so bit7 meaning is inferred
     * (tracked GAME5 window blocks salvage) and stays OPEN. */
    u8 block_window[9];
    /* [0x40A2] per-record byte (16 records): 0DAB:0D3D writes 0x10 on
     * infantry-placement success (records 8..15) and 0 on mech success
     * (story 4..7). No consumer exists in the shipped EXE: an exhaustive
     * whole-file scan for the immediate 0x40A2 (byte pair A2 40, which also
     * covers mov reg,40A2h and stored far-pointer offsets) finds exactly
     * the four documented writer stores (0DAB:1925/2230, 0FDC:2086,
     * 11B8:1818) and nothing else. Modelled for state fidelity only. */
    u8 unit_40a2[BATTLE_INFANTRY_RECORDS];
    BattlePhase phase;
    int current_unit;
    u8 kills;
    u8 last_killer;
    u8 last_victim;
    int fled; /* any unit fled (elude path latch) */
    u32 credits; /* staged game credits (D370:D372); A7 scrap adds here */
    /* A6 kill cleanup state (0EC0:0A35, verified 2026-12-17):
     * target_table = 0x3800 24x12 stage-target table (init 0xFF; kill
     * cleanup clears cells equal to the dead slot to 0xFF);
     * wreck_type[16] = 0x323E array (saved story byte0 by mapped story
     * index); owned_{status,x,y}[8] = 0x4072/0x400C/0x403E owned-unit
     * arrays updated when a party story slot 0..3 dies (primary link
     * copies slot x/y, secondary copies x+1 with 0x80 carry adjust);
     * flag_4586/flag_3986 = 0x4586/0x3986 cleared on kill; 3986 is also
     * set by the Path B damage loop (1AE8:0BA4/0C71) and cleared after
     * each actioned shot (1AE8:0D76);
     * death_anim_type = 0x37FE (set 0x000F on kill; presentation). */
    u8 target_table[BATTLE_UNITS][BATTLE_TARGET_STAGES];
    u8 wreck_type[16];
    u16 owned_status[BATTLE_OWNED_UNITS];
    u16 owned_x[BATTLE_OWNED_UNITS];
    u16 owned_y[BATTLE_OWNED_UNITS];
    u16 flag_4586;
    u16 flag_3986;
    u16 death_anim_type;
    /* 183B:27C9 object-layer marker ring mirror (real arrays live in the
     * shared game-state segment [538A]=0x2A0F): d457 = marker/tile id,
     * d497 = packed high bits (high byte of wordA|wordB; low nibble X
     * bits 8-11, high nibble Y bits 12-15), d4d7 = X low 7, d517 = Y low 7,
     * d557 = next-slot word (wraps to 0 after 0x3F). Writer identity of
     * ids 0x7C/0x7E/0x7F/0x80/0x81 is OPEN (docs/world-map.md); combat
     * 1E46 tail appends id 0x7C at the target unit + (-1,0) Path A /
     * (0,-1) Path B. */
    u8 marker_d457[64];
    u8 marker_d497[64];
    u8 marker_d4d7[64];
    u8 marker_d517[64];
    u16 marker_d557;
    /* 0x014A combat-active guard: outer passes skip when 0 and the final
     * epilogue (heat dissipation) is skipped as well (1465:000C). */
    u8 combat_active;
    /* 183B:000A [bp+6] argument (0 normal encounter, 1..3 mission/arena).
     * 183B:056B clears [55F8]:3992 at entry; 183B:06D1 sets it to 1 when the
     * player flees and this argument is > 0; 1631:06EC stores the attacker
     * side. 0FDC:0C88 grades mission args 2..7 on it. */
    u16 setup_arg;
    /* Manual-plan state (1543:0004/07CB, 183B:1C1F): [55E6]:3994 per-slot
     * flags (12 entries; 183B:000A clears only 8 — C memset makes 8-11 0),
     * picker cursor [55CA]:2B20 init 0x0C (range 0x0C..0x17), plan tag. */
    u8 plan_source;
    u8 order_clear_flag[12];
    u8 picker_cursor;
    /* Tile map / 0006 / 1BFE state (2026-12-18): */
    BattleTileMap map;
    u16 cursor_x, cursor_y;   /* [5582/5584] A44B/A44D packed cursor */
    u8 facing[0x80];          /* [5578] 3920[slot&0x7F] (indexed masked) */
    u16 anim_timer;           /* [315A] image init 0x0064 */
    u8 anim_parity;           /* [315C] low byte 0 or 8 */
    u16 step_cursor_x, step_cursor_y; /* [5614/5616] E486/E488 */
    s16 step_dx, step_dy;     /* [561C/561E]/[561C?] 458E/4590 */
    u8 step_blocked;          /* [558C] 0D57E */
    s16 move_mp;              /* [561A] 3770 */
    u8 room_active;           /* [559C] E48E */
    /* 1AE8:1C82..1D58 room/dummy teardown staging (E48E!=0, target slot
     * 0x0D, dummy flag arg7). Zero RNG: 0800:0E4B at 1D0C is the pure
     * render-cache update. Fields whose home segments live outside the
     * combat library mirror the raw original addresses; the verified ASM
     * writes are implemented in battle_present_room_dummy. */
    u8 dummy_flag;            /* 1AE8 arg7 [bp-3Ah] (0CAF sets 1 after the
                               * 1543:0A35 room kill cleanup); staged,
                               * exact live writer OPEN */
    u8 d32f;                  /* [5648]:0xD32F := 1; mirrors
                               * BldState.state[0x23] arena escape flag */
    u8 room_window;           /* 1E56:0281(id) selected window := 4 */
    u16 room_stream[2][2];    /* [5640]:0x22E / 0x232 far-pointer pairs
                               * (offset, segment) := 0x02A0,0x27E8 both
                               * (Reko prints the relocated 2FE8) */
    u8 room_story_src[BATTLE_STORY_STRIDE];   /* [569A]:0x65B source:
                                              * [569A] = mech-definition segment
                                              * 0x27E8 link (runtime 0x2965,
                                              * same as [54F2]) and 0x65B =
                                              * record 7 URBANMECH. battle_init
                                              * fills the exact record (FNV-1a32
                                              * 0x0824F0ED); harnesses may stage
                                              * over it. */
    u8 room_story_slot6[BATTLE_STORY_STRIDE]; /* [5648]:0xCA12 = story slot 6 */
    u8 room_story_slot7[BATTLE_STORY_STRIDE]; /* [5648]:0xCA8F = story slot 7 */
    /* 03AB destination/selection support (2026-12-18): */
    u8 d331;                  /* [558E]:D331 traitor slot helper */
    u8 d333;                  /* [558E]:D333 traitor latch */
    /* Post-combat state subset (L-AI-3a; 183B:08A0/0CA1 and 1251..12E2).
     * d330/d332/d335 are the [558E] game-state bytes the loop stages:
     * d330 = D330 encounter mask (g.rng_mask; only traitor cleanup writes
     * 0x7F), d332 = traitor armed latch (set with D333 at recruit
     * 11B8:0E24), d335 = D335 cooldown (g.cooldown_a; victory tail clears
     * it at 183B:125A). w374a = [55FE]:374A traitor gate word. party_wipe
     * latches the [014A]==0 finish. heal_sum/heal_request = 183B:127B
     * missing-HP sum and its 1431:000A(0) request at 12B4. loot audit is
     * 0DAB:094B. */
    u8 d330;
    u8 d332;
    u8 d335;
    u16 w374a;
    u8 party_wipe;
    s16 heal_sum;
    u8 heal_request;
    BattleLootResult loot;
    u8 flag_3992;             /* [559E]:3992 ±6 branch output */
    u8 flag_374c;             /* [55A0]:374C ±6 enemy output */
    u8 weapon_map[BATTLE_UNITS]; /* [53BE]:396C per-unit direction/facing side-channel (FD stream byte; 03AB melee FF) */
    u8 link45b6[BATTLE_UNITS];   /* game[45B6+slot] fallback copy of 396C used by Path B hitloc row when 396C==FF; synced after each shot via 1AE8:12C7 (actor then target) */
    /* 0800:0E4B combat-overlay render-cache state (2026-12-18):
     * visible[slot] = 42F6 (cleared all 24 at entry, set for accepted slots);
     * mech_row_above[slot] = 45CE map[0x795+cell] (slots 0-3/12-15 only,
     * indexed directly by slot in the 16-byte span); mech_y_parity[slot] =
     * 4554 Y-parity flag ((ry^cursorY)&1) for the same mech slots; d346 =
     * [GAME:D346] gate (nonzero forces 32AE result to 0). */
    u8 visible[BATTLE_UNITS];
    u8 mech_row_above[16];
    u8 mech_y_parity[16];
    u8 d346;
    /* 0800:17BB / 1631:1F09 presentation cursor-center selector (C620):
     * live GAME5 0 (slot 0) -> centers view on slot 0; >=8 clamps to slot 4
     * (both 1AE8:11F7/12C7 and 1631:1F09 use C620<8 ? C620 : 4). */
    u8 c620;
    /* [3858:2E3A] combat graphics/presentation gate (live GAME5 1; 0 skips
     * the 1AE8 movement/post-shot presentation 0E4B chains). */
    u8 combat_graphics;
    /* [3858:2E38] combat-messages setting: 183B:24F0 menu 3 selection
     * (0=None, 1=Brief, 2=Verbose). Nonzero gates 1000:17BB messages and
     * the 0FAE:11AB critical side effect ("\rCritical!" print + 0x4586=1).
     * C default 0 (BSS/None) because the 183B:24F0 menu prompt wiring and
     * live GAME5 [2E38] value remain OPEN; tests/hosts stage 1 or 2. */
    u8 combat_messages;
    /* 1000:458C fixed combat messages (presentation-only record, no RNG):
     * BATTLE_MSG_* set by battle_fire_shot_exec after a resolved shot. The
     * silent flag-0x80 exit (s.exited) records none. */
    u8 last_shot_msg;
    /* 3092:4314 staging buffer used by 207F:1ECE around 1314/1F09:
     * 1ECE(0) saves the 0x240-byte 07AD tile-property window after 1314,
     * 1ECE(1) restores it before 1F09's 17BB/240B/18EF/0E4B chain. */
    u8 map_window_save[BATTLE_MAP_WINDOW];
} BattleState;

/* Zero all slots (alive=0), init path-step rows to 0x02 sentinel (183B:000A),
 * phase INIT. HARNESS-neutral init. */
void battle_init(BattleState *b);

/* Stage one unit explicitly. Returns slot, or -1 on bad slot. Structure
 * defaults to BATTLE_DEFAULT_STRUCTURE per location and tonnage to
 * BATTLE_DEFAULT_TONNAGE (override via the setters or direct field). */
int battle_add_unit(BattleState *b, int slot, u8 side, u8 kind,
                    const char *name, const u8 armor[BATTLE_LOCS],
                    const u8 maxarmor[BATTLE_LOCS], int x, int y);

/* Staging helpers for the v3 fields (HARNESS-friendly; return 0 ok, -1 on
 * bad slot/NULL). */
int battle_set_unit_structure(BattleState *b, int slot,
                              const u8 structure[BATTLE_STRUCT]);
int battle_set_unit_tonnage(BattleState *b, int slot, u8 tonnage);

/* Infantry record index for a Path A target slot: 4-11 -> 0-7,
 * 16-23 -> 8-15; -1 for mech slots / out of range. */
int battle_infantry_record_index(int slot);

/* Story setup: story slots 0-3 -> units 0-3 (party mechs), 4-7 -> units
 * 12-15 (enemy mechs) per the verified combat->story map (memory-map §3 /
 * combat-system §22: combat 12->story 4, 13->5). Occupied = story[0] not
 * 0x00/0xFF (status-byte offset assumed 0 — open). armor = story+0x11
 * (current), maxarmor = story+0x56 (template), structure = story+0x1C..
 * +0x23, max_structure = story+0x61..+0x68, tonnage = story+0x10; kind
 * defaults MECH, x/y zeroed (caller stages positions), TN fields zeroed,
 * link 0x11/base 0x11/fallback 0x15 (corpus defaults). Original:
 * encounter staging around 0728:0F10+ (C1 open). */
void battle_setup_story(BattleState *b, const u8 *story, size_t stride);

/* Nearest alive enemy unit slot, or -1. Manhattan distance (legacy
 * scripted-round helper). */
int battle_nearest_enemy(const BattleState *b, int slot);

/* 1631:0BB5 distance: (max(|dx|,|dy|) >> 1) + min(|dx|,|dy|). NOT max+min/2
 * (2026-12-18 correction: the old 'octile max+min/2' label was wrong). */
int battle_distance_octile(int x1, int y1, int x2, int y2);

/* 1631:03AB target selection: slot-class paired (party mech 0-3 -> 12-15;
 * party infantry 4-11 -> 16-23; enemy mech 12-15 -> 0-3; enemy infantry
 * 16-23 -> 4-11), nearest living candidate by battle_distance_octile with
 * strict '<' (first wins ties). Returns slot or -1. */
int battle_ai_select_target(const BattleState *b, int slot);

/* 207F:0971 direction helper (table at DS 0x246C:0x240 = live 0x1DE9:0x240):
 * returns 0..7 (dir0 up, 2 right, 4 down, 6 left; 311A/312A vectors) or -1
 * when coordinates are equal/non-direction. */
int battle_dir8(u16 x1, u16 y1, u16 x2, u16 y2);
/* Base-128 packed-word unpack helpers (docs §3.7/§3.8): X = (hi)*0x80+lo,
 * Y = (hi)*0x80+lo; raw words are packed 0x4004/0x4036 values. */
int battle_unpack_x(u16 w);
int battle_unpack_y(u16 w);
/* 0800:191B packed cursor delta step used by movement and by 183B:000A
 * formation positioning: applies dx/dy one unit at a time with the base-128
 * carry fixes (X clear 0F80/add 0080, Y clear 0F80/add 0F80 on low bit 7). */
void battle_coord_step(u16 *x, u16 *y, int dx, int dy);
/* Staged tile map lookup: props[base+idx] bounds-guarded; out-of-range 0xFF. */
u8 battle_map_prop(const BattleState *b, int idx);
/* 1631:1BFE LoS ray march: returns 1 clear / 0 blocked. Origin = cursor_x/y;
 * target slot/coords args. It first runs 207F:1314 (24x24 property-window
 * rebuild; no-op unless a full raw map segment is staged) and 207F:1DF8
 * (base/col/row_off from the cursor) before the E48E dummy-target check. */
void battle_map_update_base(BattleState *b);
void battle_map_rebuild_1314(BattleState *b);
/* 207F:13D9 block renderer over the staged map segment (raw/raw_len);
 * the exact port with the 64K segment model is map_window_13d9. */
u8 battle_map_13d9(BattleTileMap *m, u16 *di_io, u8 al, u8 bl);
int battle_los_1bfe(BattleState *b, int target_slot, u16 tx, u16 ty);
/* 0800:0E4B combat-overlay render-cache update (cache portion; sprite queue /
 * 324C/327C/painter calls are presentation-only). Clears visible[24] (42F6),
 * scans infantry slots 4..11/16..23 then mech slots 0..3/12..15 against
 * cursor_x/cursor_y, and writes 32AE (heat_vis), 3750 (heat_range), and for
 * visible mechs 45CE (mech_row_above) / 4554 (mech_y_parity). Dead slots
 * (X==0xFFFF) retain stale caches; alive offscreen mechs still clear
 * 45CE/4554 before range rejection (exact 0800:0E4B order). Map reads use
 * raw[0x795/0x7AD+cell] when raw_len covers them, else props[cell] for the
 * 0x7AD window, else 0xFF (bounds guard). */
void battle_present_0e4b(BattleState *b, u16 cursor_x, u16 cursor_y);
/* 1631:0006 one-step chooser: updates step_cursor_x/y, facing[slot&0x7F],
 * step_dx/step_dy (458E/4590); failure writes none of those (step_dx/dy are
 * zeroed at entry); anim updates 315A countdown/315C parity. */
void battle_step_0006(BattleState *b, int slot, u16 tx, u16 ty,
                      u16 trace_x, u16 trace_y, int anim);

/* 183B:28DB setup scan/path trace (see battle.c): centers the cursor on the
 * C620 unit, traces from (26,12) toward the first active slot 12..23 with a
 * 0x1E-step budget through 1631:0006, restores the cursor and returns 1 only
 * when the trace reached the target (immediate match returns 0, the exact
 * ASM quirk). NULL returns 0. */
int battle_setup_scan_28db(BattleState *b);

/* 183B:27C9 object-layer marker ring append (D457/D497/D4D7/D517/D557). */
void battle_marker_27c9(BattleState *b, u8 id, u16 word_a, u16 word_b);

/* 183B:22BC mech MP / 183B:2474 infantry MP (mode 0 Walk, 1 Run, 2 Jump).
 * Uses staged walk_mp/jump_mp/actuators/heat and inf_move_mp/inf_armor;
 * exact formulas per docs/combat-system.md §3.8. Returns MP budget. */
int battle_mp_budget(const BattleState *b, int slot, int mode);

/* 1631:0F24 range band for target_slot vs weapon idx (0 short, 1 medium,
 * 2 long, 3 out-of-range). Uses attacker_slot as cursor position and the
 * supplied CombatWeapon table. Staged caveat: mech-target packed sub-tile
 * nudge (ux ±1 / uy -2/half-tile) is NOT modeled in integer tile coords
 * (documented open). */
int battle_range_band(const BattleState *b, int attacker_slot, int target_slot,
                      int widx, const CombatWeapon *weapons);

/* 1AE8:0F08 order-queue consume: rows 0..0xB whose entry0 mode!=FF and
 * packed coords match the unit's current X/Y shift entries 1..11 left
 * (44 bytes) and set entry11 byte0 to FF. */
void battle_order_queue_consume(BattleState *b);

/* 183B:193B path builder (terrain/LoS model via map window): clears 40B4
 * row to 02, consumes order_queue entries toward packed target coords within
 * battle_mp_budget, writes signed (dx,dy) pairs into path_steps.  The
 * original order scan (base 0x32C6 + 0x30*slot + unbounded bp-20) and path
 * write (0x40B4 + 0x18*slot + unbounded bp-12) cross into the next slot's
 * row when a row/12-pair budget is exceeded; C models exact cross-row
 * behavior inside the contiguous 24-row arrays and guards at array end
 * (original reads/writes following runtime globals). */
void battle_build_path(BattleState *b, int slot);

/* 1AE8:0034 round-start init: clears per-slot path_index ([562E]:+0x78) and
 * round_count ([bp-78h+slot], accepted non-zero steps) for all 24 slots.
 * Called by battle_run_round_ai and manual-plan executors; scripted
 * battle_run_round_staged keeps its legacy behavior. */
void battle_round_begin(BattleState *b);

/* 1AE8:0239-0297 firing ammo-gate decrement: for mech slots (party 0-3,
 * enemy 12-15) and stage < 0xB, decrement ammo_stage[stage] unless 0xFF.
 * Verified operand mapping: player C74B = C724+0x27; enemy C363 aliases
 * C74B-8*0x7D, so enemy slot 12-15 at C363+slot*0x7D+stage addresses story
 * slot 4-7 at C724+(slot-8)*0x7D+0x27+stage — the same staged field
 * copied by battle_setup_story (story 4-7 -> units 12-15). */
void battle_consume_ammo(BattleUnit *u, int stage);

/* Ring 5d-b autonomous round: battle_ai_plan_all + battle_build_path, then
 * 12 passes of movement (consume path_steps pairs via occupancy check),
 * 0x3800 stage firing (heat cap, 10A2 picker, stage-B kick, range band),
 * order-queue consume, and heat dissipation once. LoS 1BFE and terrain/
 * 0006/0F24 sub-tile nudge are still OPEN/simplified (see docs §3.9). */
int battle_run_round_ai(BattleState *b, u8 rng[3], const CombatWeapon *weapons);

/* Manual player plan writers (docs §3.11; 183B:1C1F / 1543:0004 / 07CB):
 * move_prepare clears row when slot<0xC && order_clear_flag[slot]!=0;
 * move_check returns 2=BYPASS (slot>=4), 1=EXIT (empty entry0 word FFFF,
 * jump>0 gate C756, same-mode) else 0=PROCEED;
 * order_insert scans 4-byte entries, duplicate coords suppress (0), row
 * full returns -1, else writes {sel,packed} and syncs move_mode (1);
 * attack_prepare clears flag only; attack_list collects crit raw bytes with
 * raw&0x7F in 0x10..0x20 (max 12); heat_cap uses ==0x1E; attack_stage
 * clears 0x80 mark/dead FF; can_fire ammo_stage[stage]!=0;
 * picker_step cursor 0x0C..0x17 wrap, choice 0=select, 1=next, 2=cancel. */
void battle_manual_move_prepare(BattleState *b, int slot);
int battle_manual_move_check(const BattleState *b, int slot, int sel);
int battle_manual_order_insert(BattleState *b, int slot, u8 sel, int x, int y);
void battle_manual_attack_prepare(BattleState *b, int slot);
int battle_manual_attack_list(const BattleState *b, int slot, u8 out[12]);
int battle_manual_attack_heat_cap(BattleState *b, int slot);
int battle_manual_attack_stage(BattleState *b, int slot, int stage, u8 raw);
int battle_manual_attack_can_fire(const BattleState *b, int slot, int stage);
int battle_picker_step(BattleState *b, int slot, int stage, int choice);

/* Manual round wrapper: battle_round_begin + battle_build_path for slots with
 * a non-FF order entry0 + shared 12-pass executor core (no AI plan_all). */
int battle_run_round_exec(BattleState *b, u8 rng[3],
                            const CombatWeapon *weapons);
int battle_run_round_manual(BattleState *b, u8 rng[3],
                            const CombatWeapon *weapons);

/* Outer combat-loop remainder-rout check after 1AE8:000C returns
 * (183B:0CDB..0ED2, field battle [bp+6]==0). Scans active enemy slots
 * 12..23: no enemy -> return 0; [374C]==0 -> return 0; any enemy mech
 * 12..15 active -> clear [374C]=0 (0DDB) and return 0; otherwise consume
 * exactly one 19FC draw, store [374C] = draw&1, and return 1 if odd
 * ("The enemy humans have fled!" -> battle ends to wrap-up), else 0.
 * Call between battle_run_round_exec and the next AI plan/wrap-up; not
 * inside the 1AE8 executor core. */
int battle_post_round_rout(BattleState *b, u8 rng[3]);

/* 1631:10A2 weapon-stage picker: scan crit_slots (story +0x33..+0x55) for
 * raw&0x7F in 0x10..0x20, count matches; on match==stage return (raw-1)
 * with bit7 preserved if ammo_stage[stage] != 0, else 0xFF. */
u8 battle_ai_pick_weapon(const BattleState *b, int slot, int stage);

/* Ring 5d-a 1631:03AB producer for one unit: clears row, selects target,
 * writes order_queue entry0 (mode Run=1 if mech heat==0 else Walk=0;
 * packed target coords), fills target_table (mechs: stages 0..9 where
 * pick_weapon != 0xFF + stage11; stage10 stays 0xFF; infantry: stage0
 * only). Mech heat>=0x1E: target row all 0xFF and order byte0=0xFF
 * (original 0B46). No-target edge: bp-12 stays 0x17, so 1BFE uses slot
 * 0x17's coords, destination sentinel bp-2/bp-4=0xFFFF yields order bytes
 * {mode,FF,7F,7F} (score==0/LoS blocked) or 07EB stepping, and target row
 * cells receive 0x17 where the normal fill writes target. Dead unit rows
 * stay 0xFF. */
void battle_ai_plan_unit(BattleState *b, int slot);

/* Call battle_ai_plan_unit for all 24 slots (clears dead rows to 0xFF). */
void battle_ai_plan_all(BattleState *b);

/* One 8-dir sign step toward (tx,ty). SIMPLIFIED (no pathfinding, no
 * collision, no path-step writes — original approach/collision open, C2). */
void battle_move_toward(BattleState *b, int slot, int tx, int ty);

/* Path B / mech-class predicate (TARGET slot dispatch).
 * Original: 1465:0743-0758 (thresholds 4/0x0C/0x10): target<4 -> Path B
 * (0971 hitloc route); 12<=target<=15 -> Path B; else (4-11, 16+) ->
 * Path A (anti-infantry early-roll route). */
int battle_is_mech_slot(int slot);

/* Resolve one shot attacker->target with weapon record weapons[widx].
 * Exact verified per-shot model v3 (live spec memory-map §33.1/§33.2,
 * docs/combat-system.md §22/§23.2b/§27.1).
 * Dispatch is by TARGET slot class.
 * Path B (mech targets 0-3/12-15), in order: (1) hitloc 2D6 (die+die via
 * combat_rng_2d6 -> row via combat_link_row -> combat_hitloc; no TN yet);
 * (2) kick iff widx==0x20: one raw combat_rng_next, override via
 * combat_kick_override + idiv-5 quotient into kick_quot (draws only raw);
 * (3) test record flag bit 7: SET -> EXIT immediately (exited=1): consumed
 * hitloc 2D6 (+ raw if kick); NO to-hit, NO damage; (4) else col =
 * flag&0x7F: col<=1 -> single record dmg (no cluster draw), else cluster
 * 2D6 -> combat_cluster_total; for widx==0x20 the damage pool is attacker
 * tonnage/5 instead of the record byte; (5) to-hit 2D6 AFTER
 * hitloc/cluster dice; TN = combat_target_number_ex(..., attacker slot) +
 * target heat_vis term (1465:0924/0771: target [0x32AE] as s8, >>3 for
 * mech target slots 0-3/12-15, >>1 for non-mech slots; replaces the old
 * staged tn_scratch); hit iff roll >= TN; (6m) miss -> tail check;
 * (6h) hit -> decoded damage-transfer loop with pool u16 and code =
 * hitloc: armor band 0x11..0x1B consumes armor (pool<=cur: subtract, no
 * crit; else zero + combat_damage_transfer_code, 0x11..0x18 -> structure
 * +0x0B, rear 0x19/0x1A/0x1B -> structure); structure band 0x1C..0x23
 * consumes structure with crit-flagger call site-1 (main path pool<=cur)
 * or site-2 (Route-B pool>cur, before transfer); 0x1F/0x20 Route-B sets
 * kill_flag; structure->adjacent armor transfers per 0x1122 map; the
 * 0FAE:11AB handler rolls one 2D6 per call (budget ((roll-8)>>1)+1 on
 * roll>=8, else 1), marks crit-band bytes 0x80 on overkill, runs the
 * location jump-table effects (equipment marks, actuator nibbles,
 * 0x1F/0x20 destruction counters); kill marking on kill_flag or
 * all-structure-zero.
 * Path A (infantry targets 4-11/16-23), in order: (1) NO hitloc/cluster
 * dice; (2) pre-roll pool BEFORE the E-site 2D6 (0x13601-0x1364A): if
 * flag&0x80, pool = (dmg&0x0F) + sum of combat_rng_die over (dmg>>4)
 * dice (consumed on EVERY Path A shot, hit or miss); else pool = 0x7F
 * (no dice); ensure >=1; (3) confirm 2D6 at TN-roll position (0x13659);
 * miss -> tail check (pool ignored); hit -> run §23.2b on
 * infantry_records[idx] (armor +0x0E then health +0x0F, <half armor
 * absorbs+shatters, else halve dmg and sub from armor) exactly
 * (flags & 0x7F) passes, reusing/mutating the SAME pool across passes
 * (0x13771 loop); after loop hp==0 -> target not alive (0x1377E).
 * Tail (BOTH paths, miss ONLY): fires iff target heat_vis (s8) != 0 &&
 * widx in {0x0B,0x10,0x11,0x12} && target heat_range in [0x10,0x3F]:
 * consumes exactly one extra 2D6 (1E46/1E52; roll 5..9 is a no-op,
 * otherwise appends marker 0x7C to the D457/D497/D4D7/D517 ring at
 * target.x+dx / target.y+dy: Path A dx=0xFFFF, Path B dy=0xFFFF, with
 * high-bit normalization; no further RNG).
 * Hit rule: hit iff (d1+d2) >= tn.
 * HARNESS guards: bad slots or widx>=33 return a zeroed shot. */
BattleShot battle_fire_shot(BattleState *b, int attacker, int target,
                            u8 widx, u8 rng[3],
                            const CombatWeapon *weapons);

/* AI/executor shot entry (1AE8:0297-0321): same resolution core as
 * battle_fire_shot but TN uses the 0F24 range band as base action
 * (band*2+4, kick still 3+popcounts), actuator bytes +0x24/+0x25 for kick
 * popcounts, and target accepted-step count round_count for the 2D1A
 * target-move term. Public battle_fire_shot keeps legacy staged behavior
 * (a->action, kb=0, a->skill) for corpus compatibility. */
BattleShot battle_fire_shot_exec(BattleState *b, int attacker, int target,
                                 u8 widx, u8 rng[3],
                                 const CombatWeapon *weapons,
                                 u8 range_band, u8 target_move_steps);

/* HARNESS/replay entry: same resolution core as battle_fire_shot_exec (live
 * Path B hitloc row mode enabled, draws identical) but the final compared TN
 * is the explicitly supplied tn_override instead of being computed from
 * attacker/weapon/target state.  Used by observed-TN live-shot differential
 * records where only the TN value (not its staging inputs) is recorded.
 * Does not change any normal battle path (existing entries pass no override). */
BattleShot battle_fire_shot_replay(BattleState *b, int attacker, int target,
                                   u8 widx, u8 rng[3],
                                   const CombatWeapon *weapons,
                                   u16 tn_override);

/* A6 kill cleanup (0EC0:0A35, verified 2026-12-17): status alive=0,
 * marker_393c=1, clear all 0x3800 target-table cells equal to slot
 * (24x12 scan), save story_byte0 to wreck_type[mapped_idx] and set story
 * slot byte0/occupied to 0xFF (mapped idx = slot or slot-8 when slot>=12),
 * clear flags 0x4586/0x3986, set death anim type 0x37FE=0x0F, and for
 * mapped idx<4 (party mechs) unlink primary/secondary owned-unit slots
 * (story_79/story_7a): aC614[unit].+0x0C=8, owned_status[unit]=1, copy
 * position arrays (primary x/y; secondary x+1 with carry 0x80 adjust).
 * Room/dummy E48E branches (story C995/unit 0x4084 + 0EC0:0C72) remain
 * outside this combat library. Presentation text/FX omitted. */
void battle_kill_cleanup(BattleState *b, int slot);

/* Kill marking v3: calls A6 battle_kill_cleanup (alive=0 + kill cleanup)
 * and kill-chain bump when kill_flag (Head/CT structure 0x1F/0x20 Route-B
 * kill) OR all 8 structure bytes are zero. Armor is NOT part of the
 * predicate (a mech with all armor stripped but live structure survives). */
void battle_mark_kill_if_stripped(BattleState *b, int slot, int kill_flag);

/* Heat dissipation: end-of-round per story slot (0-3 party / 4-7 enemy):
 * computes wLoc06 (order-mode move_mode/round_count/record fields), adds pool, surge
 * +6/decrement, -4 relief iff heat_vis != 0 && heat_range < 0x10, clamps
 * 0..0x1E (upper clamp quirk: original indexes outer party slot g only),
 * clears pool. ptrArg04 pass-count semantics and record identities
 * remain OPEN (round_count staged; move_mode is raw [0x32C6] entry0 byte0 — order queue, not terrain, corrected 2026-12-17). */
void battle_dissipate_heat(BattleState *b);

/* A7 wrap-up (0728:0002 / 0DAB:0002, verified 2026-12-17). Elude: NO-OP
 * (proven live E4). Victory runs the full routine:
 *  - prologue scans C614 records 0..7 (infantry_records[i][0]!=0xFF) for
 *    signed max Tech at +0x09 -> max_tech + holder record index;
 *  - armor pool = sum current armor (+0x11..+0x1B) over enemy slots
 *    12..15 with marker_393c != 0 (also counts wrecks); repair party
 *    slots 0..3 (occupied) per location 0x1B..0x11, need=max-current
 *    capped by pool;
 *  - if max_tech >= 4: same over structure 0x23..0x1C with max +0x61..68
 *    and a fresh pool from the marked enemies' structure;
 *  - if max_tech >= 2: party crit bytes 0xA2 -> 0x22 when the 183B:273D
 *    probe passes (story_7b==0xC8 or structure at the mapped location
 *    nonzero); enemy 0x22 count is tallied/decremented but not a gate;
 *  - if max_tech >= 3: count enemy crit bytes 0x10..0x20 in marked wrecks,
 *    clear bit 0x80 on party crit bytes with matching value (bounded by
 *    that count) when the probe passes;
 *  - scrap: if wrecks != 0 && holder != 0, sum (RNG&0x7F)+90 wrecks times,
 *    multiply by holder index (low 16 bits), sign-extend and add to
 *    b->credits (D370:D372).
 * Presentation text/format calls are omitted. rng may be NULL only when
 * the scrap branch is not taken. */
void battle_wrap_up(BattleState *b, BattleOutcome outcome, u8 rng[3]);

/* 0DAB:094B pocket loot, cash subset (verified ASM 1085-1210; called
 * from 183B:1251). Scans marker slots 4..11: gate = any
 * 393C[slot] or 393C[slot+12] (3954) nonzero. Gate closed -> return 0 with no
 * draws and no credit change. Gate open -> N = count of slots 4..11 with
 * 3954 != 0, exactly N raw 19FC:0BC0 draws (0 when N == 0), each adding
 * (raw & 0xF) + 3 to the sum; the sum is floored to 2 when below (reachable at
 * N == 0: credits += 2 with no draw) and added to b->credits (D370:D372).
 * BattleUnit.marker_393c mirrors 393C[slot], so 3954[slot] ==
 * units[slot+12].marker_393c. The C6EB weapons-confiscated flag is filled
 * into out (see BattleLootResult); the weapon swap is the separate
 * battle_loot_apply_swaps pass. out may be NULL. Returns 1 when the gate
 * opened (loot ran). */
int battle_pocket_loot(BattleState *b, u8 rng[3], BattleLootResult *out);

/* 183B:117C..124C four-condition gate as a bit mask (BATTLE_SALVAGE_GATE_*).
 * (1) any units[0..3].marker_393c or units[12..15].marker_393c;
 * (2) any infantry_records[i], i=0..7, byte0!=0xFF && +8!=0 &&
 *     (s8)(+0xC)>=8; (3) any story[i][0]==0xFF, i=0..3; (4) all 9 bytes of
 * [55D0]:0x7A4..0x7AC have bit7 clear (map.raw when staged, else
 * block_window). */
unsigned battle_salvage_gate(const BattleState *b);

/* 0DAB:04F9 wreck salvage (runtime 0728:04F9; called from 183B:124C after
 * the gate). Exact state/RNG subset:
 *  - actor = record 0..7 with the signed max (s8)C61D[+9] (strict >, start 0,
 *    ties keep first; empty records skipped but the max starts at 0);
 *  - per record i=0..7 with byte0!=FF, +8!=0 and (s8)(+0xC)>=8: Yes/No cb;
 *    No consumes nothing; Yes enters the attempt loop;
 *  - each attempt consumes exactly 2 raw 19FC:0BC0 draws ->
 *    k=(d1&3)+12*(d2&1), wrap-scan markers units[0..15].marker_393c, clear
 *    the first nonzero, count the rest, src = k>=12 ? k-8 : k;
 *  - refusal when (story[src][0x75]==3 || story[src][0x76]==2 ||
 *    story[src][0x1F]==0) && max_tech<4: marker stays consumed, retry while
 *    markers remain, otherwise stop;
 *  - grant: first story[dst][0]==0xFF (dst 0..3); none -> next record when
 *    markers remain else stop; else copy story[src][1..0x7C] to
 *    story[dst][1..0x7C], story[dst][0]=wreck_type[src],
 *    story[dst][0x79]=i, records[i][0xC]=dst, units[dst].d55e =
 *    (story[dst][0]==0x4C)?0:0x92, story[dst][0x76]=story[dst][0x75]=1,
 *    story[dst][0x20]/[0x1F] set to 1 if zero. No credits, no other draws.
 * HARNESS: text/print/delay/menu; 16-word no-marker scan guard (original
 * hangs); story slots 8..11 via story_hi staging. Returns 1 when the gate
 * passed (body entered), 0 otherwise. out may be NULL. */
int battle_salvage_wrecks(BattleState *b, u8 rng[3], BattleSalvageCb cb,
                          void *user, BattleSalvageResult *out);

/* 0FDC:15E6 state subset: occupied = records 0..7 with byte0!=FF.
 * Loop while arg != 0:
 *  - occupied count <= 1: record0 +0xB (C61F) = (u8)arg; done.
 *  - else menu cb over the occupied list: selection >= count cancels;
 *    record[sel][0xB] = arg, arg = old value (s8), duplicate counted when
 *    old == new; repeat while arg != 0.
 * Text/menu geometry HARNESS/OPEN. NULL cb cancels the menu. */
void battle_weapon_swap_15e6(BattleState *b, int arg, BattleSwapCb cb,
                             void *user, BattleWeaponSwapResult *out);

/* 0DAB:094B weapon-swap tail (0A76..0B59) after the cash pass: runs only
 * when loot->gate and loot->weapons_flag. For slot 0..7 with 395C marker
 * (units[16+slot].marker_393c): C625 = records[1][0] != 0xFF ->
 * battle_weapon_swap_15e6(records[8+slot][0xB]); C625 == 0xFF ->
 * BattleSwapCtx ASK comparing records[0][0xB] with records[8+slot][0xB]
 * (candidate 0 skipped), Yes -> records[0][0xB] = candidate.
 * Returns 1 when the pass ran. out may be NULL. No RNG draws. */
int battle_loot_apply_swaps(BattleState *b, const BattleLootResult *loot,
                            BattleSwapCb cb, void *user,
                            BattleLootSwapResult *out);

/* 183B:127B missing-HP sum: for C614 records 0..7 with byte0 != 0xFF,
 * sum += (s16)(10 * (s8)record[1]) - (s16)(s8)record[0x0F] (C615/C623),
 * accumulated as a 16-bit word (wraps). Nonzero -> caller requests
 * 1431:000A(0) at 183B:12B4. */
s16 battle_heal_sum(const BattleState *b);

/* 183B:0CA1 traitor cleanup state subset (gate 183B:08A0:
 * [014A]!=0 && D333!=0 && [374A]!=0, caller-checked): C614[D331].byte0 = 0xFF,
 * 4072[D331] = 0 (owned_status), D333 = 0, D330 = 0x7F. Text/FX calls
 * (1F3D:086A/0259) and the 08FF/09AD/0B40/0BD4 turn paths stay OPEN. */
void battle_traitor_cleanup(BattleState *b);

/* Sequenced round matching 1465:000C: 12 outer passes (pass count 0..0xB;
 * each pass guarded by b->combat_active == 0x14A != 0), 24 unit slots,
 * 12 stages per unit (stage 0..0xB; cell = target_table[unit][stage]
 * mirroring 0x3800 = 24x12). Each pass a unit scans stages 0..0xB for the
 * first usable cell (0x80-bit skips consumed/invalid cells), performs at
 * most one action, sets the cell high bit (0x80) on action or 0xFF when
 * the target is dead/skip, and ends its stage scan for that pass.
 * Stage 0xB for mech slots is kick/skip: both actuator bytes (+0x24/+0x25)
 * bit 3 set -> weapon 0x20 (plan weapon overridden), else cell=0xFF/no
 * action. Targets come from b->target_table (filled from plan targets at
 * call start; BATTLE_NO_TARGET resolves to nearest enemy at fill time).
 * Legacy BattleOrder semantics inside a stage: MOVE steps toward nearest
 * enemy; FIRE steps (no shot) when Manhattan > order.range; FLEE latches
 * fled; HOLD skipped. Heat dissipation runs once after all 12 passes iff
 * combat_active != 0; phase ends COMPLETE; returns shots fired.
 * Round-level 0x3800 producer/limits remain open (per-round sequencing). */
int battle_run_round_staged(BattleState *b,
                            const BattleOrder plan[BATTLE_UNITS][BATTLE_TARGET_STAGES],
                            u8 rng[3], const CombatWeapon *weapons);

/* Legacy one-order-per-unit round: builds a 12-stage plan with the order
 * at stage 0 (all other stages HOLD) and runs battle_run_round_staged().
 * Preserves existing single-shot/single-step scripted vectors. */
int battle_run_round(BattleState *b, const BattleOrder orders[BATTLE_UNITS],
                     u8 rng[3], const CombatWeapon *weapons);

/* In-code vectors from live observations (ground truth; corpus
 * transcription stays with the primary — vectors here are in-code only):
 * (V1) dr1 5-shot direct sequence (seed {8,198,28}, attacker 12, target 0,
 * weapons [0x17,0x07,0x05,0x17,0x10], TN 8): exact armor (idx0 18, idx4
 * 15) + exact rng end {106,65,160} (17 draws) + perturbation; (V2)
 * 0x80-exit (Rifle 0x07: exactly one 2D6, armor untouched) + perturbation;
 * (V3) kick (0x20: hitloc + 1 raw + override + to-hit, exact rng) +
 * perturbation; (V4) tail gate; (V5) Path A infantry path (slot 16 ->
 * record 8: pool 0x7F, §23.2b armor/hp, kill, record mapping; bit-7
 * pool dice BEFORE confirm on hit AND miss) + perturbations; (V6)
 * dispatch-by-target (attacker 5 -> target 0 = Path B; attacker 0 ->
 * target 16 = Path A); (V7) transfer chain armor->structure->adjacent +
 * 0x1122 map + crit site accounting + kill flag 0x1F/0x20 +
 * all-structure-zero kill; (V8) kick pool tonnage/5; (V9) Path A record
 * mapping + pool clamp / zero-pass edge; (V10) Path A repeat loop
 * (flags&0x7F passes, shared mutated pool); (a/b) nat_r1/srm round spots
 * (targets moved to enemy mech slot 12); (c) elude wrap-up no-restore;
 * plus setup/move/kill spots and anti-tautology perturbations. HARNESS.
 * Returns 0 green. */
int selftest_battle(void);

/* Optional host sound hook for the verified 0800:19BF call sites modeled in
 * battle.c. `cue` is the exact 1-based DS:0x5008 cue id pushed at the site
 * (currently 1AE8:1A14 cue 4 on a hit); the host wires it to audio_play_cue.
 * Default NULL: battle.c stays free of any audio dependency and the
 * differential tools linking battle.c + combat.c are unaffected. Cue
 * playback is sound-only and consumes no RNG. */
typedef void (*BattleSoundCb)(void *ctx, int cue);
void battle_set_sound_cb(BattleSoundCb cb, void *ctx);

/* --- M3.3b combat presentation: HUD/effects (docs/combat-system.md §25.5,
 * §28) -------------------------------------------------------------------
 * Every constant here is decoded from the shipped EXE bytes or the Reko
 * listing of the combat presentation code; the runtime art identities that
 * remain unresolved are marked OPEN instead of guessed. */

/* MECHSHAP.CMP combat art ids (§28.1 art table; these are ART ids in the
 * sprite sheet, NOT runtime descriptor indices). */
#define BATTLE_SPRITE_LOCUST_RIGHT0 0x78u /* Locust combat Right 01 */
#define BATTLE_SPRITE_LOCUST_RIGHT1 0x79u /* Locust combat Right 02 */
#define BATTLE_SPRITE_LOCUST_LEFT0  0x7Au /* Locust combat Left 01 */
#define BATTLE_SPRITE_LOCUST_LEFT1  0x7Bu /* Locust combat Left 02 */
#define BATTLE_SPRITE_FIRE_LARGE    0x7Cu
#define BATTLE_SPRITE_FIRE_SMALL    0x7Du
#define BATTLE_SPRITE_IMPACT_SMALL  0x7Eu
#define BATTLE_SPRITE_IMPACT_LARGE  0x7Fu
#define BATTLE_SPRITE_LOCUST_WRECK  0x80u
#define BATTLE_SPRITE_COMMANDO_WRECK 0x81u
#define BATTLE_SPRITE_COMMANDO_FWD  0xA2u
#define BATTLE_SPRITE_COMMANDO_REAR 0xA3u
#define BATTLE_SPRITE_COMMANDO_RIGHT 0xA4u
#define BATTLE_SPRITE_COMMANDO_LEFT 0xA5u

/* 1000:5E8F acting-unit blit base and 1000:601E target-unit blit base. */
#define BATTLE_BLIT_BASE_ACTING 0x68u
#define BATTLE_BLIT_BASE_TARGET 0xFAu

/* Fire-FX stream DS:0x41D8 = 7C 7D 7C FF (file 0x3E388), re-armed into the
 * 0x1F6 stream table for id 0x18 by 1000:5FBB and consumed by the
 * target-unit blit loop. Returns the raw stream byte for step 0..2, or -1
 * once past the 0xFF terminator. The blitted descriptor id is
 * raw + BATTLE_BLIT_BASE_TARGET (1000:601E); its art identity is OPEN. */
int battle_fire_stream(int step);

/* 0800:2AF7/2B0C object-marker two-frame animation: for marker ids with
 * (id & 0x7E) == 0x7C (only 0x7C and 0x7D match; 0x7E/0x7F do not) the
 * stored id has bit0 XORed after every paint, so successive paints
 * alternate 0x7C<->0x7D. Returns the id to paint for paint index `paint`. */
u8 battle_marker_frame(u8 id, unsigned paint);

/* 1000:5EBE walk-blit timing: TEST [bp-0x4],3 is only reached when
 * w4FBA == 1 (Tandy). Returns 1 when the unit blit runs this pass:
 * adapter 1 -> every 4th pass, any other adapter -> every pass. */
int battle_walk_draw_pass(unsigned pass, int adapter);

/* Unit blit descriptor id: 1732(0x18) stream value + base
 * (1000:5E8F acting / 1000:601E target). Returns -1 for a negative value. */
int battle_unit_blit_id(int stream_value, int target);

/* 183B:1774 path glyph: DS:0x3B06[(dy+1)*4+(dx+1)] (file 0x3DCB6). Returns
 * 0 when the index is out of the 16-byte table. */
u8 battle_path_glyph(int dx, int dy);

/* 183B:1774 path marker width: 3 for slots 0..3 and 12..15, else 1. */
int battle_path_marker_width(int slot);

/* 183B:1774 path replay over a 40B4 row: signed (dx,dy) pairs terminated by
 * a 0x02 first byte. Accumulates the position and emits one DS:0x3B06 glyph
 * per step into out (at most cap). Returns the number of glyphs written.
 * The original reads 0x18 bytes with no bound; row_len is the C guard. */
int battle_path_glyph_run(const u8 *path_row, int row_len, u8 *out, int cap);

/* Exact 183B:000A force text printed into window 4 (DS:0x3402/3414/341B/
 * 3421/0800:2A69/2A7E): "Attacking force:\r" always; when mechs > 0
 * "<mechs> 'Mech" + ("s" when mechs > 1) + " and\r"; then "<humans> human" +
 * ("s" when humans != 1) + ".". Quotes the original quirks (0 mechs skips
 * the " and", exactly 1 human omits the "s"). Returns strlen or -1 on
 * NULL/too-small buffer. */
int battle_setup_force_text(int mechs, int humans, char *out, size_t cap);

/* Static presentation strings of the 183B:000A setup/exit path (exact DS
 * bytes, file offsets in battle.c). */
typedef enum {
    BATTLE_TEXT_ENGAGE = 0,   /* DS:0x3428 "Engage in combat?" */
    BATTLE_TEXT_EVADE_FAIL,   /* DS:0x343A "You did not evade them!" */
    BATTLE_TEXT_UNEASY,       /* DS:0x3452 "These 'Mechs are unlike ..." */
    BATTLE_TEXT_PRESS_KEY,    /* DS:0x050D "\rPress a key." */
    BATTLE_TEXT_ELUDED,       /* DS:0x3936 "You have eluded your enemies!" */
    BATTLE_TEXT_NO_ESCAPE,    /* DS:0x3497 "You cannot escape these Jenners!" */
    BATTLE_TEXT_ENGAGED,      /* DS:0x34B8 "You do not escape! ..." */
    BATTLE_TEXT_COUNT
} BattleSetupText;
const char *battle_setup_text(int id);

/* Exact 183B:048A..04BE engage/evade gate. engage_yes != 0 (Yes) -> fight
 * with no RNG draw. engage_yes == 0 (No) -> exactly one raw 19FC:0BC0 draw:
 * (draw & 3) != 0 -> evaded (leave the encounter), else fight after
 * "You did not evade them!". uneasy != 0 ([55EE]:0x3772) adds the uneasy
 * text. text/uneasy are static DS strings (NULL when not applicable). */
typedef struct {
    int fight;        /* 1 = run the battle */
    int evaded;       /* 1 = leave without fighting */
    int drew;         /* one raw draw consumed */
    u8 draw;          /* raw draw value (valid iff drew) */
    const char *text; /* did-not-evade text or NULL */
    const char *uneasy; /* uneasy text or NULL */
} BattleEngage;
int battle_setup_engage(int engage_yes, int uneasy, u8 rng[3],
                        BattleEngage *out);

/* Exact combat message strings from the 1000:458C/1000:5847 path (DS far
 * pointers, control bytes preserved: 0x0D newline, 0x06 fg operand):
 * BATTLE_MSG_MISS -> "\rMissed!" (DS:0x3EDE), HIT -> "\r\x06\rHit "
 * (DS:0x3EE7), KILL -> "\rKilled him!" (DS:0x41FC). NONE/unknown -> NULL. */
const char *battle_shot_text(u8 msg);

/* 0FAE:11AB critical-hit text DS:0x315E "\rCritical!" (sets 0x4586). */
const char *battle_critical_text(void);

/* Weapon name table DS:0x2ED8 stride 0x11, 33 entries (file 0x3D088).
 * Returns NULL for an out-of-range index. */
const char *battle_weapon_name(int idx);

/* Armour display tables from 0DAB:18E8: max points per type DS:0x4DDB
 * (8 bytes) and type names DS:0x4E8A far pointers ("None", "Flak Vest",
 * "Flak Suit", "Lt Env Suit", "Hv Env Suit", "Ablative", ...). Out-of-range
 * type -> NULL / 0. */
const char *battle_armor_type_name(int type);
int battle_armor_type_max(int type);

/* 0DAB:18E8 armour display: type == 0 -> "None" (DS:0x46A2 via 4E8A[0]);
 * cur == 0 -> "Ruined" (DS:0x1257); else the type name. Exact order:
 * type check first, then current points. */
const char *battle_hud_armor_text(int type, int cur);

/* 0DAB:18E8 window-4 header for a party slot (<4): "<pilot>'s\r<mech>"
 * (DS:0x121E "'s\r"). Returns strlen or -1 on NULL/too-small buffer. */
int battle_hud_party_text(const char *pilot, const char *mech,
                          char *out, size_t cap);

#endif /* BTECH_BATTLE_H */
