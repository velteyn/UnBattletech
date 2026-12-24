/* BattleTech CHI C recreation - training mission engine (0FDC:0629).
 *
 * Original: fn0FDC_0629 (0FDC:0629, EXE file 0xB7E9), the per-mission
 * setup/world-loop/grade routine called by 1CD3:017C (BLD F5 case 0x01
 * tail, arg (s8)D30C[0]), 1CD3:10E2 (arena, arg 8) and 11B8:15D0 (arg 9).
 * It also owns the spawn staging helper 0FDC:0D49 and the cursor placement
 * helper 0FDC:134B.
 *
 * Verified from reko/segments/UNBTECH_0FDC.asm fn0FDC_0629 / fn0FDC_0D49 /
 * fn0FDC_134B, the 0800/1E56/1F3D/207F callees and the DS data tables
 * (file = DS + 0x3A1B0 in UNBTECH.exe).  Host services (screen, keyboard,
 * world movement, render refresh) are callbacks so the engine stays
 * headless-testable; the original reaches them through runtime segment
 * pointers whose identities are documented per callback below.
 *
 * OPEN (documented, not fitted): 183B:000A / 48B7 bodies and their RNG,
 * [547C]:3992 source, [5478]:32AE / [5476]:398E / [5474]:3772 /
 * [5472]:0090 roles beyond the verified reads/writes, arg9 selection
 * geometry beyond the verified X/Y tests, OOB past the shipped 8-story /
 * 16-unit arrays (C guards here), display-array semantics, post-raid
 * Citadel BLD, IVT/458C.
 */
#ifndef BTECH_MISSION_H
#define BTECH_MISSION_H

#include "types.h"
#include "bld.h"

/* Mission counter 0..7 (TRAINING.BLD state[0], the pass/fail/raid table
 * index); 8 = arena, 9 = arena selection (1CD3:10E2 / 11B8:15D0). */
#define MISSION_COUNT 8
#define MISSION_ARG_ARENA 8
#define MISSION_ARG_ARENA_SELECT 9

/* arg0 timed walk: pass iff the southeast corner was reached and the tick
 * counter (0FDC:09A9 `[bp-14]`, +32AE>>3 per frame) stayed below 0xD7. */
#define MISSION_TIMED_LIMIT 0xD7

/* 0FDC:0D49 staging capacities (original arrays: 8 story slots, 16 unit
 * records, 24 position slots). */
#define MISSION_UNIT_CAP 16
#define MISSION_STORY_CAP 8
#define MISSION_POS_CAP 24

/* Spawn display arrays indexed by slot (0D49 `[bp-0Eh]`). */
#define MISSION_DISPLAY_CAP 16

/* TRAINING.BLD payload offsets (payload = raw file offset 2; the BLD is
 * decrypted with ((b+0x29)&0xFF)^0xE9). */
#define MISSION_TRAIN_F5_01        0x0A87u  /* F5 01 mission dispatch */
#define MISSION_TRAIN_BRIEF_TABLE  0x0219u  /* F3 00 after the greeting */
#define MISSION_TRAIN_MECH_MENU    0x0A3Fu  /* F9 07 mech pick */
#define MISSION_TRAIN_MECH_TABLE   0x0A72u  /* 0A78,0A7E,0A84,02F4 */
#define MISSION_TRAIN_RAID         0x171Fu  /* invasion branch */
#define MISSION_TRAIN_PASS_EPILOG 0x1C66u  /* ADD state[0] += 1 */
#define MISSION_TRAIN_FAIL_EPILOG 0x1C69u  /* retry the same mission */
#define MISSION_TRAIN_FAIL_TABLE  0x0AA4u
#define MISSION_TRAIN_PASS_TABLE  0x0FE0u

typedef enum {
    MISSION_RUNNING = 0,
    MISSION_DONE = 1
} MissionStatus;

/* Render/refresh requests made by the mission loop (verified call sites in
 * 0FDC:0629).  The host maps them to the world render chain; identities:
 *   1314 207F:1314(cursor) rebuild the 24x24 map window
 *   18EF 207F:18EF        compose the map
 *   051B 0800:051B        overlay sprites/units
 *   06C3 1F3D:06C3        commit/border
 *   240B 0800:240B        tile animation
 *   24C2 0800:24C2        NPC wander
 *   086A 1F3D:086A        delay (arg0 message path; 50 retraces)
 */
typedef enum {
    MISSION_DRAW_1314 = 0,
    MISSION_DRAW_18EF,
    MISSION_DRAW_051B,
    MISSION_DRAW_06C3,
    MISSION_DRAW_240B,
    MISSION_DRAW_24C2,
    MISSION_DRAW_086A
} MissionDraw;

/* One 0FDC:0D49 spawn run mutates these slots of the shared BLD state:
 * story[4..7], unit records 8..15, position/display arrays.  The host's
 * scene_setup callback (183B:000A) consumes them. */
typedef struct MissionHost {
    void *ctx;
    /* 207F:0BC0 raw draw (the shared 3-byte roller). */
    u8 (*rng)(void *ctx);
    /* 1F3D:002F key check; nonzero when a key is available. */
    int (*key_ready)(void *ctx);
    /* 1F3D:0259 read one key (0..255, <0 none). */
    int (*key_read)(void *ctx);
    /* 1E56:0D1D normalize a scancode. */
    int (*key_normalize)(void *ctx, int key);
    /* 0800:2A2B drain pending keys. */
    void (*key_drain)(void *ctx);
    /* 0800:231D key dispatch. */
    void (*key_dispatch)(void *ctx, int norm);
    /* 0800:218F world cursor move/scroll. */
    void (*key_move)(void *ctx, int norm);
    /* 1F3D:0259 blocking key wait (return the key, <0 none). */
    int (*wait_key)(void *ctx);
    /* 1F3D:0006(1) one display retrace. */
    void (*wait_frame)(void *ctx);
    /* Render refresh requests (see MissionDraw). */
    void (*draw)(void *ctx, MissionDraw what);
    /* 1CD3:17C6 clear the text window. */
    void (*clear_text)(void *ctx);
    /* 1CD3:17EA / 1E56:03F5 print DS:<off> (MISSION_TEXT_* below). */
    void (*print_ds)(void *ctx, u16 ds_off);
    /* 1E56:0281(id) select window, 1E56:0388 clear it, 1E56:0004(id) frame. */
    void (*window)(void *ctx, u16 id);
    void (*window_clear)(void *ctx);
    void (*frame)(void *ctx, u16 id);
    /* 0800:48B7(x,y); the mission calls (0,0). */
    void (*action)(void *ctx, u16 x, u16 y);
    /* 183B:000A(n) scene/unit setup. */
    void (*scene_setup)(void *ctx, u16 n);
    /* 11B8:16B2(i) per-pick unit draw (arg9). */
    void (*unit_draw)(void *ctx, u16 index);
    /* [5478]:32AE signed terrain/cover byte (0 = no tick penalty). */
    s8 (*terrain_32ae)(void *ctx);
    /* [547C]:3992 word (pass gate for args 2..7 reads == 0). */
    u16 (*flag_3992)(void *ctx);
    /* [547E]:4594 word; nonzero means the BLD image is already loaded and
     * the epilogue reloads [5480]:3FF8 through 0FDC:1D30. */
    u16 (*once_4594)(void *ctx);
    /* [5480]:3FF8 reload argument. */
    u16 (*arg_3ff8)(void *ctx);
    /* 0FDC:1D30(arg) reload/decrypt (the C image is already decrypted, so
     * the loop host is a no-op that clears 4594). */
    void (*reload)(void *ctx, u16 arg);
    /* [5476]:398E word override; NULL keeps BldState.ui_53b0_398e. */
    void (*set_398e)(void *ctx, u16 value);
    u16 (*get_398e)(void *ctx);
} MissionHost;

/* Mission engine state.  `arg` is the 0FDC:0629 argument; locals keep the
 * original stack names ([bp-14] ticks etc.) for auditability. */
typedef struct Mission {
    int arg;
    MissionHost host;
    BldState *bld;         /* shared aD30C/aC614/aC724 block */
    u8 *world;             /* [5470] 64K render segment; 0x101D tiles,
                            * 0x200A saved byte */
    MissionStatus status;
    /* [bp-...] locals */
    s16 ticks;             /* -14 */
    u16 done;              /* -2 */
    u16 gate_warned;       /* -0E */
    u16 invasion;          /* -10 */
    u16 have_key;          /* -12 */
    s16 idle;              /* -1E */
    u16 sel;               /* -1C */
    u16 picks;             /* -24 */
    s16 saved_200a;        /* -18 */
    u16 table_idx;         /* -22 (arg1 spawn-anchor table index) */
    u16 mech_index;        /* 0D49 [bp-8] mech template table index */
    u8 mech_140e;          /* 0D49 [bp-6] DS:0x140E byte */
    u16 tile_idx;          /* -4 */
    u16 target_x;          /* -16 */
    u16 target_y;          /* -1A */
    u16 pick_flag[4];      /* -0C..-6 */
    /* [5802] idle/animation spin counter (global in the original). */
    u16 idle_spin;
    /* [5472]:0090 word staged around args 4..7. */
    u16 ui_0090;
    /* [5482]:3994 byte cleared by 0D49. */
    u8 pos_3994;
    /* 0D49 display arrays (segment identities OPEN). */
    u8 disp_d56a[MISSION_DISPLAY_CAP];
    u8 disp_40a6[MISSION_DISPLAY_CAP];
    u16 disp_0216[MISSION_DISPLAY_CAP][2];
    u8 disp_392c[MISSION_DISPLAY_CAP];
    u8 disp_3978[MISSION_DISPLAY_CAP];
    u16 disp_4082[MISSION_DISPLAY_CAP];
    u16 disp_401c[MISSION_DISPLAY_CAP];
    u16 disp_404e[MISSION_DISPLAY_CAP];
    u8 disp_40a7;
    u8 disp_d56b;
    u16 disp_022a;
    u16 disp_022c;
    u8 disp_392d;
    u8 disp_3979;
    u16 disp_401e;
    u16 disp_4050;
    /* Audit counters (original has no such variables). */
    unsigned rng_draws;
    unsigned reloads;
} Mission;

/* Start a mission.  arg is sign-extended like the original (s8)D30C[0];
 * 0..9 dispatch through the verified jump table, other values fall into the
 * common loop (the original hangs there unless 3772/grading latches).
 * Returns 0 on NULL m/host/bld (or a missing world segment for args that
 * touch it), 1 when started. */
int mission_begin(Mission *m, const MissionHost *host, BldState *bld,
                  u8 *world, int arg);

/* Run one iteration of the common world loop (0FDC:0883..).  Returns
 * MISSION_RUNNING, or MISSION_DONE after the grading switch and epilogue
 * (0FDC:0BF2..0D44). */
MissionStatus mission_step(Mission *m);

/* The grading switch + epilogue (called by mission_step once the loop
 * latches).  Exposed for the routing tests. */
void mission_grade(Mission *m);

/* 0FDC:0D49(a,b) spawn staging.  a = reserve-unit group byte (bit7 =
 * reserve group, low7 = count), b = first-group count (bit7 = special). */
void mission_spawn(Mission *m, int a, int b);

/* 0FDC:134B cursor placement + render refresh. */
void mission_place_cursor(Mission *m);

/* 0800:19F3 rejection draw (RNG & 7 until <= 5, return +1) and
 * 0800:19DD = 19F3 + 19F3.  Exposed for RNG-sequence tests. */
unsigned mission_roll_19f3(Mission *m);
unsigned mission_roll_19dd(Mission *m);
/* One raw 207F:0BC0 draw through the host (counted). */
u8 mission_rng(Mission *m);

/* --- TRAINING.BLD routing (payload offsets, verified bytes) ---
 * After `F5 01` returns, payload 0xA89.. routes:
 *   F7 04 -> 0x171F invasion/raid if state[4] != 0
 *   F7 01 -> 0x0FDB if state[1] != 0 (mission pass flag; state[3] = 0)
 *   else  F1 03 01 (state[3] += 1) then F3 00 -> fail table
 * The tables are indexed by state[0] (mission counter, incremented by
 * 0x1C66 on pass). */
typedef enum {
    MISSION_ROUTE_RAID = 0,
    MISSION_ROUTE_PASS,
    MISSION_ROUTE_FAIL,
    MISSION_ROUTE_INVALID
} MissionRouteKind;

typedef struct {
    MissionRouteKind kind;
    u16 target;      /* payload offset */
    u16 table_index;
} MissionRoute;

/* Mirror the script routing for a given D30C state block.  Indices >= 8
 * read past the shipped 8-word tables in the original (OPEN); this returns
 * MISSION_ROUTE_INVALID with target 0. */
MissionRoute mission_training_route(const u8 *state);

/* The three 8-word TRAINING.BLD jump tables (payload offsets). */
extern const u16 mission_training_fail[MISSION_COUNT];
extern const u16 mission_training_pass[MISSION_COUNT];
extern const u16 mission_training_brief[MISSION_COUNT];

/* Embedded DS tables used by the engine (exact bytes from UNBTECH.exe). */
extern const u8 mission_spawn_x[8];        /* DS:0x1632 */
extern const u8 mission_spawn_y[8];        /* DS:0x163A */
extern const s8 mission_spawn_off_x[24];   /* DS:0x1642 */
extern const s8 mission_spawn_off_y[24];   /* DS:0x164E */
extern const u8 mission_fail_armor[7];     /* DS:0x165A */

/* DS:0x13E2 mech template table entry (0..10): the 0x7D-byte record the
 * reserve spawn path uses, and the DS:0x140E byte indexed beside it.
 * NULL / 0 for an out-of-range index. */
const u8 *mission_mech_template(unsigned table_index);
u8 mission_mech_140e(unsigned table_index);

/* Text strings (DS offsets, MISSION_TEXT_*). */
#define MISSION_TEXT_SNICKER  0x1434u
#define MISSION_TEXT_GATE     0x146Bu
#define MISSION_TEXT_CORNER   0x14A1u
#define MISSION_TEXT_NO_HANDS 0x14EFu
#define MISSION_TEXT_HANDS    0x152Au
#define MISSION_TEXT_LADDER   0x155Du
#define MISSION_TEXT_HOPE     0x159Au
#define MISSION_TEXT_SWITCH   0x15D4u
#define MISSION_TEXT_STARTED  0x15F8u
#define MISSION_TEXT_REFUSED  0x1611u
const char *mission_text(u16 ds_off);

#endif /* BTECH_MISSION_H */
