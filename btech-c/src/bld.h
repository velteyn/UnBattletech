/* BattleTech CHI C recreation — BLD bytecode interpreter core (library only).
 * Mechanical transliteration of the verified interpreter model: loader
 * decrypt, fetch/dispatch loop with absolute _ip, all 28 opcode bodies.
 * Resumable replay API (bld_run_yield/bld_resume) and harness-staged
 * phase_bld (loop_stage_bld) are implemented; raw-file loader bld_load_raw
 * matches fn1F3D_063B + fn0FDC_1D30. The verified render path is exposed as
 * synchronous BldEventSink events (FE/FD/FA/F0/FC/F2/FB/F5/FF/E4), while the
 * legacy C text accumulator/trace/yield stream is preserved HARNESS state
 * for the 26 pinned replays. The F5 dispatcher has a callback hook plus the
 * pure-state slice A of 1CD3:0004 (bld_dispatch_state: cases 0x0E/0x10/0x11/
 * 0x16/0x19/0x1A/0x1C/0x1D/0x1F/0x25/0x2F), the text/display slice B
 * (0x02 greeting, 0x04 decimal status lines, 0x0A credits + window fg,
 * 0x24/0x26 pilot name) emitted as BLD_EV_PRINT/WINDOW_FG/DRAW_TEXT with the
 * verified 207F:3BB6/3BD2 formatters, and the state/UI-request slice C
 * (0x03/0x0F/0x15/0x17/0x1B/0x2A/0x2B/0x2E state writes plus 0x12/0x13/0x14/
 * 0x27/0x28/0x2C UI requests emitted as BLD_EV_UI), plus the shop/training
 * slice D1 (0x05 training buy, 0x06 stock display, 0x09 armour buy,
 * 0x0B weapon buy, 0x0D unit-slot picker), slice D2 (0x07/0x08 stock
 * trading, 0x20 personal armour repair) and the room push/pop cases
 * (0x21/0x22: 0FDC:1C9B/1A26 story+unit swap with the 1467:0B98 party
 * menu), the hospital case (0x18 with the 1431:000A heal helper) and the
 * arena/room setup case (0x23: 1CD3:1062, state splits + UI delegation).
 * All 1CD3:0004 cases 0x01..0x2F now have implemented bodies; several still
 * delegate OPEN UI/RNG sub-bodies to the host. The opt-in BldLink
 * supplies the verified runtime services
 * the library cannot own: the shared 207F:0BC0 RNG (E8), 1F3D:0006 display
 * retraces and 1F3D:002F/0259 key I/O (F2/FB). HARNESS-only helpers are
 * marked HARNESS.
 *
 * Original: fn0FDC_1D94 (decrypt staged payload in-place at segment offset 0xA0),
 *   fn0FDC_01C0 (dispatch loop over the decrypted stream, jump table at
 *   0FDC:0x5B1), fn207F_0BC0 (single RNG draw for E8), fn0800_1A13 (Yes/No
 *   prompt for F6 returns 1=Yes 0=No), fn1E56_0B5E (menu index for F9).
 * Verified 0FDC:01C0 has NO text accumulator/flush: only FC renders inline
 * NUL-terminated text at base+ip+1 via 1E56:03F5, then advances ip by
 * strlen+1 (207F:3B9E). E4=PLAY_SOUND (0800:19BF, NOT char), F0=SET_TEXT_CURSOR
 * (two cbw bytes -> 2A0F:3748/374E, NOT margins), F2=WAIT_DELAY
 * (1F3D:086A + 0800:2A2B), F5=synchronous 1CD3:0004(case), FA=WINDOW_FRAME
 * 1E56:0004(id), FB=WAIT_KEY 1F3D:0259, FD=CLEAR_WINDOW 1E56:0388,
 * FE=SELECT_WINDOW 1E56:0281(id), FF=exit flag (outer 0FDC:0008 calls
 * 1CD3:0004(0x0E)). E8 width 4, EA 3, ED 5, EF 5, F6 3, F7 4.
 */
#ifndef BTECH_BLD_H
#define BTECH_BLD_H

#include "types.h"

#include <stddef.h>

/* Interpreter image base: bytecode position 0 == staged buffer offset
 * 0xA0 (payload start). Callers stage on-disk files through bld_load_raw,
 * which reads the 2-byte LE length prefix and copies/decrypts the payload
 * at BLD_BASE. Verified original loader: fn1F3D_063B reads the prefix and
 * copies raw[2..2+plen] to 3092:00A0; fn0FDC_1D30 decrypts the fixed
 * 0x2328-byte window at 3092:00A0; fn0FDC_01C0 starts at 3092:00A0. Thus
 * bytecode _ip=0 is raw file offset 2, and staged buffer offset BLD_BASE
 * matches memory 3092:00A0. */
#define BLD_BASE 0xA0u

/* Decrypt a STAGED image's payload in place: plain[i] = ((raw[i] + 0x29)
 * & 0xFF) ^ 0xE9 for i in [BLD_BASE, min(BLD_BASE + 0x2328, len)).
 * This is NOT a raw-file reader; raw on-disk files need bld_load_raw
 * (2-byte LE length prefix before the payload). */
#define BLD_CRYPT_ADD 0x29u
#define BLD_CRYPT_XOR 0xE9u
#define BLD_CRYPT_LEN 0x2328u

/* D30C state block (the opcode-indexed game-state array). */
#define BLD_STATE_N 256u
#define BLD_VISIBILITY_BYTES 2048u

/* Roster STORAGE capacities vs ACTIVE BLD bounds (11B8:104E roster audit,
 * 2026-12-19). The physical game arrays are larger than the leading part
 * the BLD interpreter walks:
 *   aC614  16 unit/pilot records of 0x11 bytes (11B8:11AF clears slots
 *          8..15: mov [bp-6h],8 / cmp [bp-6h],10h; the C6 save body stores
 *          all 16).
 *   aC724  8 story slots of 0x7D bytes (11B8:1193 clears story[4..7]:
 *          imul bx,7Dh over C918 = C724+4*7D, cmp [bp-6h],4; the save body
 *          stores all 8).
 *   aD55E  24 party bytes in the separate [569C] segment (one-segment
 *          reading; >=21 is proven: D566 = D55E+8 is written at i=8..12
 *          -> indices 16..20 by 11B8:104E, D563 = D55E+5, and 1631 combat
 *          code writes up to index 23).
 * Every verified BLD loop walks only the leading entries, so interpreter
 * loops use the ACTIVE bounds and never the capacities:
 *   units  ED 0FDC:0539 (file 0xb609) loops 8 records (cmp [bp-0Ch],8);
 *          outer 135D:0004, room push/pop/1B41 tails, hospital 1431:000A,
 *          0FDC:15E6 equip list, case 0x0C talk flags, arena, unit picker
 *          0x0D and count 0x0E, wounded scan 0x17 and case 0x29 heal loop
 *          all loop 8.
 *   story  135D:0004 prefix, 1467:0B98, arena, and cases 0x11/0x1C/0x1D/
 *          0x2E loop 4 (cmp [bp-1Eh],4).
 *   D55E   1CD3:1529 (cases 0x1B/0x2E) loops 4 (cmp [bp-18h],4).
 * BLD_POS_RECS (8) and the room's stored/saved/backup arrays are separate
 * active structures (D452[4] is D456, D452[5..7] alias D457[0..2]).
 * Use a CAP constant for storage, array sizes and accessors, and an ACTIVE
 * constant for interpreter loops; do not widen a loop to the capacity. */
#define BLD_UNIT_CAP 16u
#define BLD_STORY_CAP 8u
#define BLD_D55E_CAP 24u
#define BLD_ACTIVE_UNITS 8u
#define BLD_ACTIVE_STORY 4u
#define BLD_ACTIVE_D55E 4u

/* Unit records (aC614 / aC618): stride 0x11 bytes. Record byte 0 == 0xFF
 * marks an empty slot; ED compares record byte +4+idx (C618 + slot*0x11 +
 * idx) against the threshold with a SIGNED byte compare (original
 * 0FDC:041A..0473 bytes: mov al,[bx+si+0C618h]; cbw; cmp ax,[bp-4h]; jl). */
#define BLD_UNIT_STRIDE 0x11u
#define BLD_UNIT_EMPTY 0xFFu

/* Story slots are 0x7D bytes each; byte 0 == 0xFF marks an empty slot. */
#define BLD_STORY_STRIDE 0x7D

/* Marker arrays aD457/aD497/aD4D7: 0x40 bytes each in the [569E] segment,
 * outside the 256-byte D30C window (D457-D30C = 0x14B, D497 = 0x18B,
 * D4D7 = 0x1CB). Case 0x03 clears entry i of all three when
 * (D457[i] & 0x7E) == 0x7C. Their identity is OPEN (animation/marker use
 * elsewhere); fresh-boot bytes are assumed zero. */
#define BLD_MARK_N 0x40u
/* aD55E: party bytes in the separate [569C] segment (cases 0x1B/0x2E
 * write 0 or 0x92 to the active first four). Storage is BLD_D55E_CAP. */
/* Saved map positions: [56C8]:4024 x and [56BC]:4056 y (8 words each), and
 * the 8 position records at [569E]:D390 with stride 0x1A (word 0 = x,
 * word 2 = y, word 4/6 = restored extras, byte 8/9 = 0x77/i on save,
 * 0x70/0xFF on restore). The record array crosses the 256-byte D30C window
 * (D390-D30C = 0x84; record 7 ends at 0x16B), so it is modelled as
 * dedicated fields instead of extending state[]. */
#define BLD_POS_RECS 8u
/* Per-slot bytes written by the 0800:4DC7 restart vector for unit slots
 * 0..11 (the original arrays are wider; only this prefix is decoded). */
#define BLD_RESTART_SLOTS 12u
/* 11B8:104E staging arrays: word (or byte) arrays behind the runtime segment
 * selectors [54D8]..[54E8], indexed by unit slot. 104E clears entries 0..23
 * (`cmp word ptr [bp-6h],18h` in the 11B8:11CB loop) and writes generated
 * slots 8..bound-1 with bound = (207F:0BC0() & 3) + 0xA <= 0xD. */
#define BLD_SPAWN_N 24u
/* Record views into the unified word arrays: 400C = 4004+8,
 * 403E = 4036+8, 4072 = 406A+8 (same runtime segment at every consumer
 * that uses both, see BldState). */
#define BLD_REC_X(bs, i)      ((bs)->pos_4004[4 + (i)])
#define BLD_REC_Y(bs, i)      ((bs)->pos_4036[4 + (i)])
#define BLD_REC_ACTIVE(bs, i)  ((bs)->pos_406a[4 + (i)])
/* The same two segments continue past the record views:
 *   4014 = 4004+0x10   and   4024 = 4014+0x10 = 4004+0x20
 *   4046 = 4036+0x10   and   4056 = 4046+0x10 = 4036+0x20
 * (0FDC:0D70 reads 4024/4056, 183B:141A restores them, 183B:0067 saves them,
 * 0800:2A93 renders them, 0800:31C8 clears them, 1CD3:2242/2267 (cases 0x2A/
 * 0x2B) save/restore them, 11B8:1725 saves them). BldState models the 4024
 * view as pos_save_x/y and the 4014 view as pos_4014/4046; these accessors
 * name the overlap and bld_pos_4024_sync() copies between the model fields
 * at a boundary where the original has one memory image. */
#define BLD_POS_4024_X(bs, i)  ((bs)->pos_4014[8 + (i)])
#define BLD_POS_4056_Y(bs, i)  ((bs)->pos_4046[8 + (i)])
/* Entries in each [53CA]:4564 / [53CC]:4596 word table indexed by a byte. */
#define BLD_POS_TABLE_N 256u
/* Recorded writes to the arena graphics staging buffer behind [54EC]
 * (11B8:137F / 11B8:1441).  Each routine writes at most 12 entries (value
 * 2: 1 + 4 + 6 + 1) and both run in the arena case, so 24 is exact. */
#define BLD_ARENA_STAGE_N 24u

/* aD118: eight 16-byte records at [545C]:D118 (D118 - D30C = -0x1F4, so
 * outside the 256-byte D30C window: modelled as a dedicated field). The outer
 * 0FDC:0008 cleanup clears byte 0 of every record (bx = i << 4) when the
 * entered BLD index is 0x14 and D342 (state[0x36]) != 0, then calls
 * 135D:0004 (0FDC:0198..01BB). The rest of each record is untouched and its
 * identity is OPEN. */
#define BLD_D118_N 8u
#define BLD_D118_STRIDE 0x10u

/* fn0FDC_0008 [bp+6] is the BLD file index after the [5460]:4602 slot map
 * (0FDC:002D..003F: slots != 0x12 and < 0x16 are remapped); 0FDC:0179
 * compares it with 0x14 (ENTRANCE.BLD in the DS:0x4EC2 26-name table).
 * BLD_ENTRY_INDEX_NONE = no entry index staged (harness default). */
#define BLD_ENTRY_INDEX_NONE 0xFFFFu

/* Case 0x0C (0FDC:17B9) supporting tables. All identities are runtime
 * data staged by the host; the defaults are zero:
 *   map4602  [5460]:4602 building-group table (runtime MTP-derived; the
 *            identity OPEN). Only the first 8 entries are scanned for
 *            D319 (state[0x0D]); duplicates resolve to the first match.
 *   npc_name 246C:A461 NPC names, 8 entries of 16 NUL-padded bytes
 *            (runtime MTP 0x05..0x85, OPEN).
 *   bldg_name 246C:A561 building names, 16 entries of 16 NUL-padded bytes
 *            (runtime MTP 0x85..0x185, OPEN). Case 0x0C indexes it with
 *            D398[j] & 7, so only entries 0..7 are reachable there. */
#define BLD_MAP4602_N 16u
#define BLD_NPC_N 8u
#define BLD_BLDG_N 16u
#define BLD_NAME_LEN 16u

/* Descriptor menu selection mirrors. [56B6] points at the static 16-byte
 * descriptor table (EXE file 0x2B9B0, len 0x368) whose menu records start
 * at 0x90: menu id m record = 0x90 + m*16 and 1E56:0B9B stores the confirmed
 * selection in record word +8. 41 ids (0..40) cover 0x90..0x31F up to the
 * shape area at 0x320. The F5 dispatcher reads id 0x0D (word 0x168) and
 * 0x0E (0x178) in case 0x09, 0x10/0x11/0x12 (0x198/0x1A8/0x1B8) in case
 * 0x0B, and 0x17 (record 0x200: +2 top row, +6 row count, +8 selection) in
 * case 0x0D. */
#define BLD_MENU_SEL_N 0x29u
/* menu_sel index of [56B6]:01A8: the third weapon-shop submenu selection
 * (1CD3 case 0x0B) and the [01A8] word of the 0800 death-prompt gate
 * ([014A]==0 || [01A8]!=0, 0800:0496). */
#define BLD_MENU_SEL_01A8 0x11u

/* D30C state-block offsets read/written by the F5 dispatcher cases
 * (bD31A..bD32B; D31A - D30C = 0x0E etc.). D450/D451 are OUTSIDE the 256-byte
 * D30C window and live in BldState.training_complete/milestone; D452 is
 * BldRoomState.stored. */
#define BLD_STATE_31A 0x0Eu
#define BLD_STATE_31B 0x0Fu
#define BLD_STATE_31C 0x10u
#define BLD_STATE_32B 0x1Fu
/* Hospital state bytes (1CD3:0004 case 0x18 + 1431:000A):
 *   D325 = state[0x19] wounded flag written by case 0x17 and read by the
 *          hospital helper (bD325 - D30C = 0x19);
 *   D326 = state[0x1A] fee level (0 = free, 1..7 = DS:0x4F6E tier);
 *   D335 = state[0x29] cooldown, nonzero = "more time to recover" branch,
 *          set to 0x3F after a treatment. */
#define BLD_STATE_325 0x19u
#define BLD_STATE_326 0x1Au
#define BLD_STATE_335 0x29u
/* D35B outtake frequency (0..2) is inside the same D30C state block:
 * D35B - D30C = 0x4F, also saved at body offset 0xD47 (save file 0xD48).
 * 0800:3BD0 row3 stores the menu 0x26 result; 0800:33FE copies it to
 * menu record +8 [53E6]:02F8; 0800:48B7 reads DS:0xAC4[D35B]. */
#define BLD_STATE_35B 0x4Fu

typedef struct {
    /* aC724 STORAGE: 8 slots of 0x7D bytes; BLD party loops walk slots 0..3
     * (BLD_ACTIVE_STORY). */
    u8 story[BLD_STORY_CAP][BLD_STORY_STRIDE];
    /* aD452 stored party array (0x1C/0x1D): only the 4 party bytes are
     * modelled; D452[4] is the D456 unit-id counter
     * (BldState.unit_id_counter) and D452[5..7] alias D457[0..2]. */
    u8 stored[BLD_ACTIVE_STORY];
    /* Room push/pop staging (F5 cases 0x21/0x22 = 0FDC:1C9B / 0FDC:1A26;
     * every address is in the 2A0F segment, 8 story slots in the original):
     * a3780 story[0] backup (0x7D bytes), a430E/a3FFA per-slot +0x79/+0x7A
     * saved before the party menu, a3FE9 unit-slot byte-0 backups (shared
     * with 11B8:152F / case 0x23), a0068 the selected story slot (word) and
     * aE48E the room-active flag (word, initial 0). */
    u8 story_backup[BLD_STORY_STRIDE];   /* 2A0F:3780 */
    u8 saved_primary[BLD_ACTIVE_STORY];  /* 2A0F:430E slots 0..3 */
    u8 saved_secondary[BLD_ACTIVE_STORY];/* 2A0F:3FFA slots 0..3 */
    u8 unit_backup[BLD_ACTIVE_UNITS];    /* 2A0F:3FE9 slots 0..7 */
    u16 cur_story;                      /* 2A0F:0068 */
    u16 room_active;                    /* 2A0F:E48E */
} BldRoomState;

/* One saved-position record (D390 + i*0x1A). Only the fields 1CD3 touches
 * are modelled: +0 word x, +2 word y, +4/+6 words restored by case 0x2B,
 * +8/+9 status bytes (0x77/i after a save, 0x70/0xFF after a restore).
 * The remaining record bytes are untouched by 1CD3 and not modelled. */
typedef struct {
    u16 x;   /* +0  D390 */
    u16 y;   /* +2  D392 */
    u16 w4;  /* +4  D394 (case 0x2B only) */
    u16 w6;  /* +6  D396 (case 0x2B only) */
    u8 b8;   /* +8  D398 */
    u8 b9;   /* +9  D399 */
} BldPosRec;

/* HARNESS output capacities (largest BLD is 8501 bytes; traces stay small
 * because text bytes accumulate silently — only flushes/opcodes trace). */
#define BLD_TEXT_CAP 32768u
#define BLD_TRACE_CAP 262144u

/* Yes/No prompt callback (F6): return nonzero for Yes (jump), zero for No
 * (skip). NULL callback = default Yes (matches original Space/Enter which
 * keep the entry default 1). Original: fn0800_1A13(0x01). */
typedef int (*BldYesNoCb)(void *ctx);

/* Menu selection callback (F9): return the chosen table index. NULL
 * callback = default index 0. Original: fn1E56_0B5E(menuId). */
typedef int (*BldMenuCb)(void *ctx, u8 menu_id);

/* Numeric editor callback (F5 dispatch cases 0x07/0x08): return the value
 * entered in the original 1543:0CDE numeric input editor (it returns
 * dx:ax). Non-NULL = host override. NULL runs the internal 0CDE editor
 * (bld.c) when the attached BldLink supplies a key source (key_read, or
 * key_buffer_read in scripted mode): "0" buffer, Enter accepts, digits
 * append while len<7 (leading zeros collapse), ESC resets, Backspace
 * truncates. With no key source it returns 0 and consumes nothing
 * (headless default; the original would block on 1F3D:0259). The editor's
 * buffer print / erase-rect geometry is modelled (only the WINDOW_FG
 * 2-or-1 -> 0x0F request is emitted). */
typedef u32 (*BldNumberCb)(void *ctx);

struct BldState; /* tagged definition below (BldState) */

/* F5 dispatcher callback: the synchronous 1CD3:0004(case) call. `case_id`
 * is the operand byte (the original ignores 0 and > 0x2F). Return 0 to
 * continue immediately; nonzero asks a RESUMABLE walk to yield
 * BLD_YIELD_DISPATCH (the operand is already consumed, so bld_resume simply
 * continues after the F5). One-shot bld_run has no host to wait on and
 * treats a nonzero return as 0. NULL callback = legacy HARNESS flush/yield
 * at F5, keeping the 26 pinned replays byte-identical. */
typedef int (*BldDispatchCb)(void *ctx, u8 case_id, struct BldState *st);

/* E9 CALL_ROOM_HANDLER hook: 0FDC:04CC reads the handler index and calls
 * 11B8:0D58(idx) synchronously (the hireling-generation screen: candidate
 * name display, key wait, 207F:0BC0 draws, D330..D333 writes and a copy
 * into the first empty unit slot). The body owns the keyboard and UI, so
 * the library exposes it as a host hook. NULL = legacy record-only
 * behavior (the trace HOOK E9 line is unchanged). */
typedef int (*BldRoomHandlerCb)(void *ctx, u8 handler, struct BldState *st);

/* EA COND_STATE_ACTION hook: 0FDC:0494 reads cond then action, and calls
 * 0800:48B7(cond, action) only when the global block word [5462]:3938 is
 * zero (a nonzero word suppresses the call but still consumes both
 * operands). NULL = legacy record-only behavior. */
typedef int (*BldCondActionCb)(void *ctx, u8 cond, u8 action,
                               struct BldState *st);

/* 0FDC:0629 mission host hook (F5 dispatch case 0x01 tail, and arena arg 8 /
 * arg 9 from other callers).  `arg` is (s8)D30C[0].  Return 0 when the
 * mission completed synchronously (the script continues), nonzero to ask a
 * RESUMABLE walk to yield BLD_YIELD_DISPATCH while the host drives the
 * mission (the host must finish it before resuming the script).  NULL keeps
 * the legacy BLD_UI_0FDC_0629 request and the 26 pinned replays unchanged. */
typedef int (*BldMissionCb)(void *ctx, struct BldState *st, int arg);

/* 183B:000A battle-setup host hook (11B8:104E tail push 0xFFFF, and the
 * 183B:000A(2) call inside 0FDC:0629(8)). `arg` is the pushed word
 * (0xFFFF = signed -1). The routine is the 4,000-line combat setup/turn
 * driver: it clears the path/order/target arrays, rebuilds positions from
 * the party and story rosters, prints screens and reads the keyboard, and
 * draws at 183B:0490 (only when arg == 0 and the setup Yes/No answer is 0),
 * 0660 (only when the 14C3 selection result is neither 0 nor 2),
 * 0818 (only when all four story slots are occupied and no 14C3 result
 * exists) and 0EC2 (only when [55FA]:374C is nonzero, then stores
 * draw&1 back). It is not a BLD-library body (it owns battle state, the
 * map and the keyboard), so the host may run it. Return 0 when it finished
 * synchronously (the script continues), nonzero to ask a RESUMABLE walk to
 * yield BLD_YIELD_DISPATCH while the host drives it. NULL keeps the
 * legacy append-only BLD_UI_183B_000A request and the pinned replays. */
typedef int (*BldCombatSetupCb)(void *ctx, struct BldState *st, int arg);

/* Opt-in runtime link: the verified original services the interpreter
 * cannot own, supplied by the host. Attach with BldState.link; all
 * callbacks are optional and a NULL field keeps the legacy HARNESS
 * behavior for that service (private BldState.rng draw for E8, no wait
 * and no key read for F2/FB). The struct is caller-owned, must stay valid
 * for the whole run, and is never freed or modified by the library except
 * for the counter/last_key outputs. Zero it before a run (counters
 * accumulate across runs otherwise).
 *
 * Verified sources (reko/segments/UNBTECH_1F3D.asm, _0FDC.asm, _0800.asm):
 *   rng_next    207F:0BC0 raw draw; the 3-byte state is the single global
 *               roller shared by battle/map/economy/BLD (runtime DS
 *               0x3858:0x4FC0; image default 04 03 02 at file 0x3F170).
 *   wait_frames 1F3D:0006(n) loop -> 207F:0B40 vertical-retrace wait, one
 *               full display frame per iteration (F2 passes 0x32 = 50,
 *               FB's 0x48 marker 0x1E, the FB buffer path 1).
 *   key_ready   1F3D:002F (207F:3BDC key check).
 *   key_read    1F3D:0259/207F:0B8A (int 16h read of the real keyboard);
 *               negative = no key so a headless walk never blocks. Also
 *               used for the 02EA discard read.
 *   key_buffer_read
 *               the scripted-buffer read at 02C1 ([3092:39F8] index into
 *               [3092:0A0]); negative = buffer exhausted. Only used when
 *               scripted is nonzero.
 *   key_pending [56F8]:0152 = 1: a real pending key was discarded, or the
 *               buffered key was 0x50 (main-loop exit flag).
 *   scripted    mirror of [5384]:3938 (nonzero = scripted key-buffer mode):
 *               F2 skips its pending-key drain and FB reads the staged
 *               buffer instead of the interactive key source.
 * Demo key recorder ([56F2]:458C, nonzero = record): the interactive FB
 * path stores every key it reads at [56F4]:39F8 into the buffer at
 * [56F6]:0A0. ASCII 'h' (0x68) is rewritten to 'H' (0x48) before storing
 * (this is NOT F10: 207F:0B8A already turned an extended key into -AH, so
 * F10 is 0xFFBC) and another key is read immediately; a stored 0x48 is the
 * playback delay marker. The only writer in the shipped image sets 458C=0
 * (0800:51E0), so this is a dormant author/debug path; 1E56:0B5E also
 * forces its menu cursor to 0 when [3938]|[458C] is nonzero (host menu
 * cursor, HARNESS here). demo_recorder mirrors 458C, key_record is the host
 * buffer store, and the library counts recorded bytes and 0x68->0x48
 * rewrites. wait_phase mirrors [32AC], the retrace entry phase consumed by
 * 1F3D:0006: 0 = wait through the current retrace (start then end),
 * 1 = wait for the next retrace start (207F:0B40). It is set 0 at
 * 0DAB:0B95 and 1 at 0DAB:0C7E (timing calibration); F2's 1F3D:086A does
 * not touch it, so every wait (F2 50, FB marker 0x1E, FB buffer 1) uses the
 * current value. The host owns the real retrace; frames are counted per
 * phase here.
 * OPEN: exact 207F:0B40 hardware timing (host-only), and the 1E56:0B5E
 * cursor reset lives in the host menu. */
/* Optional host services for the full 0800:2DA8 body (M4.4b1).  The
 * original opens MAP<n>.MTP and reads its tables into runtime segments,
 * writes the raw tile buffer into 1DE9:101D, writes the DS:0x170[arg6]
 * cell ramp and (for n==0x0B / latch restore) loads DESTRUCT.ICN or
 * BTTLTECH.ICN into A400.  Those runtime segments are owned by the host
 * (loop.c/world); when host is NULL the library keeps the legacy staged
 * state-subset behavior so in-code BLD replays stay byte-identical.
 *   read_mtp     207F:33D0/3580/3336: return 1 with raw MAP<n>.MTP bytes
 *                (at least 0x21D header bytes; the caller copies 0x1000
 *                tile bytes from +0x21D), 0 when the file is missing.
 *   icn_load     1F3D:063B/049D/0260 (+207F:00D1 EGA no-op): destruct=1
 *                loads DESTRUCT.ICN (DS:0x5AE), 0 loads BTTLTECH.ICN
 *                (DS:0xA9A).  Returns 1 when the ICN was decoded/expanded.
 *   grid_ramp    DS:0x170[cell_index] ramp: origin (col,row) from MTP
 *                header bytes 1/2, rows=height>>3, cols=width>>3, ramp
 *                0x90++; copies raw_tiles (min 0x1000) into 1DE9:101D
 *                first (207F:3580 read 0x1000 from MTP+0x21D).
 *   drive_select 0800:28CC(arg) DOS drive select hook (INT 21h AH=0Eh in
 *                the original; HARNESS no-op in loop.c). */
typedef struct Bld2da8Host {
    int (*read_mtp)(void *ctx, const char *file_name, int map_number,
                    const u8 **raw, size_t *raw_len);
    int (*icn_load)(void *ctx, int destruct);
    void (*grid_ramp)(void *ctx, int cell_index, int col_origin,
                      int row_origin, int rows, int cols,
                      const u8 *raw_tiles, size_t raw_len);
    void (*drive_select)(void *ctx, int drive);
} Bld2da8Host;

typedef struct BldLink {
    u8 (*rng_next)(void *ctx);            /* 207F:0BC0 raw byte */
    void *rng_ctx;
    void (*wait_frames)(void *ctx, unsigned frames); /* 1F3D:0006 */
    void *wait_ctx;
    int wait_phase;                      /* [32AC] retrace entry phase 0/1 */
    int (*key_ready)(void *ctx);          /* 1F3D:002F */
    int (*key_read)(void *ctx);           /* 1F3D:0259, 0..255 or <0 */
    int (*key_buffer_read)(void *ctx);    /* scripted [39F8] buffer, 0..255
                                          * or <0 when exhausted */
    void (*key_pending)(void *ctx);       /* [0152] = 1 */
    void (*key_record)(void *ctx, u8 key);/* demo buffer store [39F8]:0A0 */
    void *key_ctx;
    int scripted;                        /* [3938] key-buffer mode */
    int demo_recorder;                   /* [458C] demo key recording */
    /* 0FDC:0629 mission host (see BldMissionCb). */
    BldMissionCb mission;
    void *mission_ctx;
    /* 183B:000A battle-setup host (see BldCombatSetupCb). */
    BldCombatSetupCb combat_setup;
    void *combat_setup_ctx;
    /* Outputs (interpreter-accumulated): */
    unsigned long rng_draws;    /* E8 draws taken through rng_next */
    unsigned long frames_waited;/* display retraces requested */
    unsigned long frames_phase0;/* retraces requested with [32AC] == 0 */
    unsigned long frames_phase1;/* retraces requested with [32AC] != 0 */
    unsigned long keys_read;    /* real key_read calls that returned a byte */
    unsigned long buffer_keys_read; /* scripted buffer bytes consumed */
    unsigned long keys_drained; /* keys consumed by F2's 0800:2A2B loop */
    unsigned long key_timeouts; /* key source had nothing (no-hang exits) */
    unsigned long drain_overflows; /* F2 drain guard trips */
    unsigned long demo_keys_recorded; /* bytes stored by the 458C recorder */
    unsigned long demo_h_remaps; /* 0x68 -> 0x48 rewrites (not F10) */
    int last_key;               /* last FB result: 0..255, -1 none/timeout */
    /* M4.4b1 full 0800:2DA8 host services (NULL = legacy state subset). */
    const Bld2da8Host *host_2da8;
    void *host_2da8_ctx;
} BldLink;

/* Synchronous verified-render event kinds. One event is emitted at opcode
 * execution in both one-shot and resumable walks (before a resumable yield):
 *   TEXT     FC: str points into the image at base+ip+1, str_len excludes NUL
 *                (bounded by image end if unterminated); text rendered inline
 *                via 1E56:03F5.
 *   WINDOW   FE: arg0 = window descriptor id (cbw sign-extended), 1E56:0281.
 *   CLEAR    FD: 1E56:0388 clear/fill current window.
 *   FRAME    FA: arg0 = frame/shape id (cbw sign-extended), 1E56:0004 9-patch.
 *   CURSOR   F0: arg0 = cursorX, arg1 = cursorY, each (u16)(s16)(s8)byte
 *                per original cbw into 2A0F:3748/374E.
 *   WAIT     F2 (delay, 1F3D:086A) or FB (key wait, 1F3D:0259); op tells which.
 *   DISPATCH F5: arg0 = case byte for synchronous 1CD3:0004(case).
 *   HALT     FF: interpreter exit flag (outer 0FDC:0008 calls dispatch 0x0E).
 *   SOUND    E4: arg0 = sound id for 0800:19BF (NOT a text character).
 *   PRINT    F5 dispatch slice B (cases 0x02/0x0A/0x24/0x26): one
 *               1E56:03F5 call. arg0 = BldPrintSource, arg1 = source index
 *               (pilot-table id for PILOT_NAME, 0 otherwise), str/str_len =
 *               the exact bytes rendered. str is NULL/len 0 when the
 *               original reads unmodelled memory (pilot id outside 0..10 or
 *               unit slot outside the staged records: OPEN).
 *   WINDOW_FG F5 case 0x0A: arg0 = new foreground colour for the window
 *               attribute word [2A0F:37FE] (2, or 1 when w4FBA == 0).
 *   DRAW_TEXT F5 case 0x04: arg0 = column, arg1 = row, arg2 = fg, arg3 = bg
 *               for the direct 1F3D:00D5 draw; str/str_len = the decimal
 *               text (207F:3BB6 of the signed byte formula).
 *   UI       F5 dispatch slice C/D1: arg0 = BldUiId (the original UI/mode
 *               routine called by the case), arg1 = first routine argument
 *               (mode 0/1 for 1467:0002, armour type for 0FDC:13DE, table
 *               index+1 for 0FDC:15E6, else 0), arg2 = second pushed word
 *               ((s8)DS:0x4DDB[type] for 0FDC:13DE, else 0). The event
 *               reports the request; the routine bodies (menus, screens,
 *               their state writes and RNG draws) are OPEN and delegated to
 *               the host, so the interpreter itself draws no RNG for these
 *               cases.
 * ip is the opcode's bytecode offset from BLD_BASE. Callbacks run synchronously
 * on the interpreter's stack; TEXT str is only borrowed for the callback. */
typedef enum {
    BLD_EV_TEXT = 0,
    BLD_EV_WINDOW,
    BLD_EV_CLEAR,
    BLD_EV_FRAME,
    BLD_EV_CURSOR,
    BLD_EV_WAIT,
    BLD_EV_DISPATCH,
    BLD_EV_HALT,
    BLD_EV_SOUND,
    BLD_EV_PRINT,
    BLD_EV_WINDOW_FG,
    BLD_EV_DRAW_TEXT,
    BLD_EV_UI,
    BLD_EV_KIND_COUNT
} BldEventKind;

/* Source of a BLD_EV_PRINT string (F5 dispatch slice B). The static strings
 * are verified EXE data; DS-relative file offset = DS + 0x3A1B0:
 *   LOCUST      DS:0x48B3 file 0x3EA63
 *               "Locust, the results are hardly surprising. " (43 B)
 *   WASP        DS:0x48DF file 0x3EA8F "Wasp" (4 B)
 *   CHAMELEON   DS:0x48E4 file 0x3EA94 "Chameleon" (9 B)
 *   IMPRESSIVE  DS:0x48EE file 0x3EA9E
 *               ", the results are all the more impressive. " (43 B)
 *   CREDITS_DIGITS  dynamic: 207F:3BD2 decimal of BldState.credits
 *   CREDITS_SUFFIX  DS:0x4C18 file 0x3EDC8 bytes 06 0F 2E
 *               (03F5 control: fg = 0x0F, then '.')
 *   PILOT_NAME  pilot table DS:0x1CA file 0x3A37A, 4-byte far pointer per
 *               id (offset word, segment word), 52 entries. Ids 0..10 are
 *               text: Jason, Rex, Edward, Russ, Rick, Zeke, Possum, Marco,
 *               Rusty, Hunter, Hawk; 11..51 point at non-text command data
 *               (OPEN, no string is invented).
 * F5 dispatch slice D1 adds the shop/training sources (all verified EXE
 * bytes, DS-relative file offset = DS + 0x3A1B0):
 *   TRAIN_INTRO     DS:0x491A file 0x3EACA (45 B)
 *                   "By looking at your transcript, I see you are "
 *   TRAIN_LEVEL     DS:0x4EA2 far-pointer table entry `level` (arg1, 0..4):
 *                   DS:0x46DC "completely unskilled", 0x46F1 "an amateur",
 *                   0x46FC "competent", 0x4706 "a whiz", 0x470D
 *                   "a grand master"; level outside 0..4 is OPEN (the
 *                   original reads the adjacent skill table unchecked).
 *   TRAIN_SKILL     DS:0x4EB6 far-pointer table entry `cat` (arg1 = bD314,
 *                   0..2): DS:0x471C " in the use of bows and blades.  ",
 *                   0x473E " when it comes to pistols and handguns.  ",
 *                   0x4768 " with a rifle or submachinegun.  "; 3+ is OPEN
 *                   (entry 3 points at DS:0x478A = "TRAINING.BLD").
 *   TRAIN_MAXED     DS:0x4948 file 0x3EAF8 (80 B) "I'm afraid that we here
 *                   can't possibly teach you any more than you already
 *                   know."
 *   TRAIN_POOR      DS:0x4999 file 0x3EB49 (57 B) "\r\rI'm afraid you
 *                   don't have enough C-bills for tuition.  "
 *   TRAIN_COMEBACK  DS:0x4F7E file 0x3F12E (33 B) "Come back when you can
 *                   afford it." (also printed by 1CD3:1809)
 *   STOCK_NAME      DS:0x4E7E far-pointer table entry `i` (arg1, 0..2):
 *                   DS:0x4689 "DefHes\r", 0x4691 "NasDiv\r", 0x4699
 *                   "BakPhar\r" (the CR is part of the printed bytes).
 *   STOCK_NONE      DS:0x49D3 file 0x3EB83 "\rNone"
 *   NEWLINE         1CD3:181E prints DS:0x4FA0 file 0x3F150 "\r" (case 0x0D
 *                   after each unit line).
 * F5 dispatch slice D2 adds the stock-trading and armour-repair sources
 * (all verified EXE bytes, DS-relative file offset = DS + 0x3A1B0; the
 * addresses are listed with each string in bld.c):
 *   STOCK_*         the 0x07/0x08 prompts and result lines (DS:0x49D9..
 *                   0x4C0B), the stock names (DS:0x4E7E, arg1 0..2), the
 *                   "\x06\x0F" colour-run fragments and 0FDC:19E1's
 *                   DS:0x1791 " nothing this time."
 *   NUM32           dynamic: 207F:3BD2 decimal of a u32 quantity/holding
 *                   (the original formats into 3092:0x12 then prints).
 *   NUM16_SIGNED    dynamic: 1F3D:0053 = 207F:3BB6 signed 16-bit decimal of
 *                   the armour points/cost values.
 *   ARMOR_*         the 0x20 armour-repair messages (DS:0x4C1C..0x4D67).
 * The enum is append-only so earlier values never move. */
typedef enum {
    BLD_PRINT_LOCUST = 0,
    BLD_PRINT_WASP,
    BLD_PRINT_CHAMELEON,
    BLD_PRINT_IMPRESSIVE,
    BLD_PRINT_CREDITS_DIGITS,
    BLD_PRINT_CREDITS_SUFFIX,
    BLD_PRINT_PILOT_NAME,
    BLD_PRINT_TRAIN_INTRO,
    BLD_PRINT_TRAIN_LEVEL,
    BLD_PRINT_TRAIN_SKILL,
    BLD_PRINT_TRAIN_MAXED,
    BLD_PRINT_TRAIN_POOR,
    BLD_PRINT_TRAIN_COMEBACK,
    BLD_PRINT_STOCK_NAME,
    BLD_PRINT_STOCK_NONE,
    BLD_PRINT_NEWLINE,
    /* slice D2 (append-only) */
    BLD_PRINT_STOCK_NEED_CASH,     /* DS:0x4AF5 */
    BLD_PRINT_STOCK_BUY_WHICH,     /* DS:0x4B3B */
    BLD_PRINT_STOCK_INVEST_HOW,    /* DS:0x4B52 */
    BLD_PRINT_STOCK_CBILL_ACCT,    /* DS:0x4B67 */
    BLD_PRINT_STOCK_INVEST_ALL,    /* DS:0x4B77 */
    BLD_PRINT_STOCK_INVESTED,      /* DS:0x4BB8 */
    BLD_PRINT_STOCK_IN,            /* DS:0x4BD8 */
    BLD_PRINT_STOCK_BALANCE,       /* DS:0x4BDF */
    BLD_PRINT_STOCK_FG_DOT,        /* DS:0x4C07 / DS:0x4ABC (same bytes) */
    BLD_PRINT_STOCK_INVEST_NOTHING,/* DS:0x4C0B */
    BLD_PRINT_STOCK_NO_SELL,       /* DS:0x49D9 */
    BLD_PRINT_STOCK_SELL_WHICH,    /* DS:0x49F6 */
    BLD_PRINT_STOCK_SELL_HOW,      /* DS:0x4A09 */
    BLD_PRINT_STOCK_ACCT,          /* DS:0x4A1C */
    BLD_PRINT_STOCK_CANT_SELL,     /* DS:0x4ACB */
    BLD_PRINT_STOCK_SELL_ALL,      /* DS:0x4A2B */
    BLD_PRINT_STOCK_SOLD,          /* DS:0x4A6A */
    BLD_PRINT_STOCK_OF,            /* DS:0x4A86 */
    BLD_PRINT_STOCK_SELL_BALANCE,  /* DS:0x4A8D */
    BLD_PRINT_STOCK_SELL_NOTHING,  /* DS:0x4AC0 */
    BLD_PRINT_NOTHING_THIS_TIME,   /* DS:0x1791 via 0FDC:19E1 */
    BLD_PRINT_NUM32,              /* dynamic 207F:3BD2 */
    BLD_PRINT_NUM16_SIGNED,        /* dynamic 1F3D:0053 */
    BLD_PRINT_ARMOR_NEW,           /* DS:0x4C1C */
    BLD_PRINT_ARMOR_LOST,          /* DS:0x4C60 */
    BLD_PRINT_ARMOR_ALL,           /* DS:0x4C75 */
    BLD_PRINT_ARMOR_POINTS,        /* DS:0x4C79 */
    BLD_PRINT_ARMOR_COST_INTRO,    /* DS:0x4C81 */
    BLD_PRINT_ARMOR_CBILLS_HAVE,   /* DS:0x4CAE */
    BLD_PRINT_ARMOR_REPAIR_Q,      /* DS:0x4CD3 */
    BLD_PRINT_ARMOR_NOT_ENOUGH,    /* DS:0x4CEE */
    BLD_PRINT_ARMOR_FINISHED,      /* DS:0x4D14 */
    BLD_PRINT_ARMOR_PATCHED,       /* DS:0x4D4F */
    BLD_PRINT_ARMOR_GOOD_NEW,     /* DS:0x4D67 */
    /* room push/pop (F5 cases 0x21/0x22, append-only) */
    BLD_PRINT_ROOM_PROMPT,        /* DS:0x17A5 "Which 'Mech will you take
                                  * into combat?\r" (39 B, 0FDC:1A26) */
    BLD_PRINT_ROOM_MECH,         /* dynamic story[arg1] NUL-terminated text
                                  * (1467:0B98 candidate line, bounded by
                                  * the 0x7D stride) */
    /* hospital (F5 case 0x18 + 1431:000A, append-only). DS-relative data:
     * file = DS + 0x3A1B0. */
    BLD_PRINT_HOSP_MORE_TIME,    /* DS:0x25A4 file 0x3C754 (42 B) "Your
                                 * characters need more time to recover." */
    BLD_PRINT_HOSP_NOBODY_CF,    /* DS:0x25CF file 0x3C77F (18 B) "Nobody is
                                 * wounded." (1431 cooldown branch) */
    BLD_PRINT_HOSP_NOBODY_91,    /* DS:0x2591 file 0x3C741 (18 B) "Nobody is
                                 * wounded." (1431 no-wounded free path) */
    BLD_PRINT_HOSP_DOCTOR,       /* DS:0x252D file 0x3C6DD (10 B) "The
                                 * doctor" (paid path) */
    BLD_PRINT_HOSP_USES_HIS,     /* DS:0x2538 file 0x3C6E8 (10 B) " uses his " */
    BLD_PRINT_HOSP_SKILL_HIS,    /* DS:0x2543 file 0x3C6F3 (15 B) " skill and
                                 * his " */
    BLD_PRINT_HOSP_FUMBLES,      /* DS:0x2553 file 0x3C703 (27 B) " fumbles
                                 * with some bandages" (skill 0) */
    BLD_PRINT_HOSP_ASSIST,       /* DS:0x256F file 0x3C71F (23 B) " to assist
                                 * the wounded." */
    BLD_PRINT_HOSP_HEALING,      /* DS:0x2587 file 0x3C737 (9 B) " healing." */
    BLD_PRINT_HOSP_LEVEL_TEXT,  /* DS far-pointer text table read at
                                 * 0x25DE/0x25DA/0x25EE; arg1 = pointer slot
                                 * address (0x25DE+4*n / 0x25DA+4*n / 0x25EE) */
    BLD_PRINT_HOSP_TREAT_TEXT,  /* DS:0x25EE+4*loc8 far-pointer entry;
                                 * arg1 = pointer slot address */
    BLD_PRINT_PRESS_KEY,        /* DS:0x050D file 0x3A6BD (13 B) "\rPress a
                                 * key." via 0800:2A4F */
    /* heavy cases 0x01/0x29 (append-only). DS-relative data:
     * file = DS + 0x3A1B0. */
    BLD_PRINT_COMBAT_DROP_INTRO, /* DS:0x4D8A file 0x3EE3A (25 B) "Do you want
                                 * to drop your " (case 0x29 branch B) */
    BLD_PRINT_WEAPON_NAME,       /* DS:0x2ED8 file 0x3D088 weapon name table
                                 * entry `arg1` (0x11-byte stride, 0..32:
                                 * Cudgel .. Kick); the original indexes it
                                 * unchecked by (s8)C61F, out-of-table is
                                 * OPEN (NULL payload) */
    BLD_PRINT_COMBAT_LASER_Q,    /* DS:0x4DA4 file 0x3EE54 (26 B) " and take
                                 * the Laser Rifle?" (case 0x29 branch B) */
    BLD_PRINT_EQUIP_GIVE,        /* DS:0x16AE file 0x3B85E (5 B) "Give "
                                 * (0FDC:15E6 swap prompt) */
    BLD_PRINT_EQUIP_TO,          /* DS:0x16B4 file 0x3B864 (5 B) " to:\r" */
    BLD_PRINT_EQUIP_DROP_IT,     /* DS:0x16BA file 0x3B86A (7 B) "Drop it" */
    BLD_PRINT_EQUIP_ALREADY,     /* DS:0x16C2 file 0x3B872 (25 B) "He already
                                 * has that weapon." */
    /* building talk (F5 case 0x0C = 0FDC:17B9, append-only). Fixed strings
     * are verified EXE bytes, DS-relative: file = DS + 0x3A1B0. */
    BLD_PRINT_NOBODY_INTERESTED, /* DS:0x16DE file 0x3B88E (47 B) "Nobody
                                 * here seems interested in talking to
                                 * you." */
    BLD_PRINT_LOOK_AROUND,      /* DS:0x170E file 0x3B8BE (25 B) "You look
                                 * around and see:\r" */
    BLD_PRINT_NPC_NAME,         /* dynamic BldState.npc_name[arg1], 16-byte
                                 * NUL-padded MTP string */
    BLD_PRINT_DONE,             /* DS:0x1728 file 0x3B8D8 (4 B) "Done" */
    BLD_PRINT_HI_JASON,         /* DS:0x172D file 0x3B8DD (51 B) "Hi, Jason,
                                 * how are you?  I just stopped in here to " */
    BLD_PRINT_ACTIVITY,         /* DS:0x4E32 far-pointer table entry
                                 * (s16)(s8)D319 (16 entries, file 0x3EFE2);
                                 * arg1 = the signed index. The original
                                 * indexes unchecked: outside 0..15 is OPEN
                                 * (NULL payload). */
    BLD_PRINT_AFTER_HERE,       /* DS:0x1761 file 0x3B911 (45 B) "  After I'm
                                 * done here, I'm going over to the " */
    BLD_PRINT_BLDG_NAME,        /* dynamic BldState.bldg_name[arg1], 16-byte
                                 * NUL-padded MTP string */
    BLD_PRINT_PERIOD,           /* DS:0x178F file 0x3B93F (1 B) "." */
    BLD_PRINT_BUMP,            /* DS:0x4E5E far-pointer table entry (RNG &
                                 * 7) (8 entries, file 0x3F00E); arg1 = the
                                 * drawn row 0..7 */
    BLD_PRINT_NUM_EDIT_BUF,    /* 1543:0CDE: the current numeric buffer
                                 * ("0" or the accepted digits) printed via
                                 * 1E56:03F5 at the saved text cursor before
                                 * each key read; str/str_len are the exact
                                 * bytes */
    BLD_PRINT_AMMO_TEXT,       /* 11B8:1762 fixed helper line; arg1 = the
                                 * BldAmmoText sub-id, str/str_len exact
                                 * (weapon names reuse BLD_PRINT_WEAPON_NAME
                                 * with index id-1) */
    BLD_PRINT_ROOM_PILOT_SUFFIX /* 1467:0B98 party-menu formatter: DS:0x2900
                                 * "'s " (3 B) between the pilot name and the
                                 * mech name (append-only) */
} BldPrintSource;

/* Fixed 11B8:1762 ammo-screen lines (BLD_PRINT_AMMO_TEXT arg1). */
typedef enum {
    BLD_AMMO_BUY = 0,   /* DS:0x1E99 "Buy ammo for:\r" */
    BLD_AMMO_NEED,      /* DS:0x1ED1 " could use some ammunition.  You've
                         * expended " */
    BLD_AMMO_ROUNDS,    /* DS:0x1EFF "\x06\x0f rounds.\r\rReloads cost " */
    BLD_AMMO_EACH,      /* DS:0x1F19 "\x06\x0f C-bills each.  How many do
                         * you want to buy? " */
    BLD_AMMO_CARRY,     /* DS:0x1F49 "\rThat's more than you can carry for
                         * that weapon." */
    BLD_AMMO_MONEY,     /* DS:0x1F94 "\r\rYou ran out of money before the
                         * ammo bay was filled." */
    BLD_AMMO_NONE,      /* DS:0x1FC9 "You don't have any functional weapons
                         * that require ammunition." */
    BLD_AMMO_DAMAGED,   /* DS:0x2008 "\r\r\rSome of your weaponry is
                         * damaged, so selling you ammunition for it would
                         * be a waste." */
    BLD_AMMO_MAX,       /* DS:0x1EAE " has maximum ammunition right now." */
    BLD_AMMO_YOUR       /* DS:0x1EA8 "Your " */
} BldAmmoText;

/* Pilot-table text entries (ids 0..10); ids 11..51 are non-text (OPEN). */
#define BLD_PILOT_TEXT_COUNT 11u

/* UI/mode request target for BLD_EV_UI (F5 dispatch slice C, 1CD3:0004).
 * Each id names the original routine a case calls (far-call targets as
 * resolved by Reko). The bodies are OPEN: they draw text through
 * 1E56:03F5, mutate game state and several of them draw the shared RNG, so
 * the dispatcher only reports the request and never runs them.
 *   11B8_0002  1CD3:0CD8 case 0x12  main building-interaction screen
 *   11B8_080A  1CD3:0CE8 case 0x13
 *   11B8_0925  1CD3:0CF0 case 0x14
 *   11B8_1762  1CD3:0CE0 case 0x2C  (party menu + ammo purchase modelled;
 *               the interactive key/menu loop is the host's)
 *   11B8_152F  1CD3:13EC case 0x28  (save/clear/restore + STINGER modelled;
 *               the nested 0FDC:0629(9) is a mission host call)
 *   1467_0002  1CD3:0E92 cases 0x1B/0x27/0x2E; arg1 = pushed mode (0 or 1);
 *               the C620/story state loops and menu 0x17 staging are
 *               modelled, the assignment loop is the host's
 *   1631_1FDF  1CD3:0961 shared tail of cases 0x0F/0x15 (price display)
 * Slice D1 appends the armour/weapon purchase continuations:
 *   0FDC_13DE   1CD3:0A1E case 0x09 tail: arg1 = armour type index,
 *               arg2 = (s8)DS:0x4DDB[type] repair ceiling. The routine body
 *               (restores C622 to the max) is OPEN.
 *   0FDC_15E6   1CD3:0AC2 case 0x0B tail: arg1 = weapon table index + 1
 *               (the original pushes idx+1). The equip routine is OPEN.
 */
typedef enum {
    BLD_UI_11B8_0002 = 0,
    BLD_UI_11B8_080A,
    BLD_UI_11B8_0925,
    BLD_UI_11B8_1762,
    BLD_UI_11B8_152F,
    BLD_UI_1467_0002,
    BLD_UI_1631_1FDF,
    BLD_UI_0FDC_13DE,
    BLD_UI_0FDC_15E6,
    BLD_UI_0800_4CAC,   /* 1431:000A heal tail (reached via case 0x18):
                         * 0800:4CAC(0) roster summary panel. The body is
                         * implemented by world_panel_draw (M2.3a): select
                         * window 3 / frame 3, optional 1E56:0388 clear,
                         * draw the unit rows (DS:0x0ACA text, up to 4
                         * entries at columns 0x0E+2*i via 0800:4AA6),
                         * call 1631:1FDF, then select window 4 / frame 4.
                         * arg1 = 0 (the pushed argument; 0 skips the
                         * clear). The outer 0FDC:0008 cleanup calls the
                         * same routine with arg 1 (0800:4CAC(1), clear
                         * runs); that request is recorded in
                         * BldState.outer_ui_id/outer_ui_arg, not in the
                         * generic BLD_EV_UI bridge counters, and the loop
                         * epilogue runs the panel body for it. */
    /* heavy cases 0x01/0x29 (append-only) */
    BLD_UI_0800_48B7,   /* case 0x01 1CD3:00AC: 0800:48B7(0,0) when
                         * [56A0]:3938 == 0. The routine draws one raw RNG
                         * (207F:0BC0 at 0800:4900) and renders a text
                         * screen; the interpreter models the draw and
                         * reports the request (rest of the body OPEN).
                         * arg1 = 0 (first pushed word). */
    BLD_UI_0800_1732,   /* case 0x01 1CD3:0145/015F: 0800:1732(0) walks the
                         * [56A4]:01F6/01F8 byte stream; the return AL is
                         * stored at [56A8]:409A. The stream contents and the
                         * resulting bytes are OPEN; the request is reported
                         * with arg1 = 0. */
    BLD_UI_0FDC_0629,   /* case 0x01 1CD3:015F tail: 0FDC:0629((s8)D30C[0])
                         * scene request. arg1 = the sign-extended scene id
                         * state[0]. mission.c implements args 0..9; a
                         * BldLink.mission host runs it, otherwise this
                         * request is reported. Also emitted by 11B8:152F
                         * with arg1 = 9 when no mission host is linked. */
    /* heavy cases (append-only) */
    BLD_UI_11B8_104E,   /* case 0x1E 1CD3:0ED2 (file 0x19002): lcall
                         * 11B8:104E party generation. RETAINED ID: the
                         * 104E prefix/generation is now implemented in
                         * bld.c, so this id is no longer emitted (the
                         * append-only enum keeps it; see
                         * BLD_UI_183B_000A for the remaining tail). It
                         * formerly reported the whole delegated body with
                         * arg1 = 0. */
    BLD_UI_1CD3_2D,     /* case 0x2D 1CD3:15DD (file 0x1970D): the
                         * renderer/sound/wait transition chain (w4FBA
                         * branches, ENDMECH.CMP / STARLEAG.ICN loads,
                         * palette, blits, 0800:28CC(2), 1F3D:086A delay,
                         * 1F3D:0259 key wait, 207F:1FBE, 0800:4CAC(1),
                         * 1E56:0388 clear). It draws no RNG and writes no
                         * story/unit state; the interpreter models the
                         * persistent w4FBC 0 -> 1 write pair and reports
                         * the chain. arg1 = 0 (composite request, no
                         * single pushed argument). */
    /* arena/room setup (F5 case 0x23 = 1CD3:1062, append-only) */
    BLD_UI_11B8_137F,   /* 1CD3:10D9: 11B8:137F. Stores one raw RNG
                         * (207F:0BC0) & 3 at [54EA]:0010 (mirrored in
                         * BldState.arena_render_10) and then writes
                         * render sprite ids selected by it. The draw and
                         * the constant sprite writes are modelled
                         * (arena_stage_*). arg1 = 0. */
    BLD_UI_11B8_1441,   /* 1CD3:114B normal path: 11B8:1441. Reads
                         * [54EA]:0010 (arena_render_10) and, per the
                         * verified switch (11B8:1441..152B), draws
                         * 0/5/10/7 raw RNG bytes for values 0/1/2/3
                         * (value 2 = 4 + 6 draws; value 3 loops
                         * bx=4,12,20,28,36,44,52 = 7 draws). The draws
                         * and the sprite-id staging writes are modelled
                         * (arena_stage_*) through the shared/private
                         * 207F:0BC0 roller. arg1 = 0. */
    BLD_UI_207F_104E,   /* 1CD3:12DB: 207F:104E(0x89) party-roster
                         * staging (copies [246C] unit tables). arg1 =
                         * 0x89 (the pushed argument); body OPEN. */
    BLD_UI_0800_2DA8,   /* 1CD3:1314: 0800:2DA8(cellIndex, v) for each
                         * nonzero [56C4] grid cell. arg1 = (s16)(s8)v
                         * (map number), arg2 = 3*row+col (cell index).
                         * The full body (M4.4b1) is modelled: w0150 =
                         * 0x55 (0x21 when v == 0x0E), state[0x3A]
                         * (D346) = 0/1, MAP<v>.MTP read/tables/DS:170 cell
                         * ramp, 28CC drive-select sequence, DESTRUCT.ICN /
                         * 0800:4621 latch, and when w014c ([014C]) == 0
                         * eight raw draws fill pos_rec/pos_save_x/y,
                         * pos_397c = 0xFF and pos_40aa = 0x10 (records
                         * with signed v > 0x0A are then zeroed). A host
                         * supplies MAP<v>.MTP/grid/ICN (Bld2da8Host); in
                         * code replays without a host keep the staged state
                         * subset. */
    BLD_UI_207F_1DA8,   /* 1CD3:1332: 207F:1DA8 flush of the staged 246C
                         * tables. arg1 = 0; body OPEN. */
    BLD_UI_1543_0C72,   /* 1CD3:133A: 1543:0C72(0). Copies 0x26 bytes
                         * from [5572]:1C1D back to DS:0x5804 and re-applies
                         * DS:0x2B8E overrides; no RNG. arg1 = 0.
                         * Delegated (its state block is outside BldState). */
    /* 11B8:104E tail (F5 case 0x1E, append-only) */
    BLD_UI_183B_000A,   /* 11B8:136D: push 0xFFFF; lcall 183B:000A (EXE file
                         * 0xE2ED) combat encounter setup. arg1 = 0xFFFF
                         * (the pushed word). The body is the host battle
                         * driver (BldCombatSetupCb); the interpreter records
                         * the call in BldState.battle_setup_arg/calls and
                         * emits this request only when no host is
                         * installed, drawing no RNG itself. Verified
                         * structure: with arg != 0 the 8-record position
                         * copy is skipped and 183B:0490 is skipped (its
                         * draw runs only when arg == 0 and the setup Yes/No
                         * answer is 0); 183B:0660 draws when the 14C3
                         * selection result is neither 0 nor 2; 183B:0818
                         * draws when no 14C3 result exists and all four
                         * story slots are occupied; 183B:0EC2 draws only
                         * when [55FA]:374C is nonzero (then stores draw&1
                         * back).
                         * BLD_UI_11B8_104E above is retained (append-only
                         * ids are never renumbered or removed) but is no
                         * longer emitted: case 0x1E now runs the verified
                         * 104E prefix/generation itself and delegates only
                         * this tail. */
    BLD_UI_ID_COUNT
} BldUiId;

typedef struct {
    BldEventKind kind;
    u8 op;
    unsigned ip;
    u16 arg0;
    u16 arg1;
    const u8 *str;
    size_t str_len;
    u16 arg2;
    u16 arg3;
} BldEvent;

typedef void (*BldEventSink)(void *ctx, const BldEvent *event);

/* Caller-provided replay state. Fresh boots zero it (bld_state_reset);
 * non-callback fields may be pre-staged (credits, state bytes, flags). */
struct BldState {
    u8 state[BLD_STATE_N];  /* D30C block (F1/F4/F7/F3 index here) */
    /* [538A]:0xCB0C 2048-byte world-map visibility bitmask (128x128 bits,
     * 16 bytes/row). Shared save-body block C614..D557; mapped so overhead
     * map 0800:3FAE fog gating (mask 0x80 sar, +0x0B row) and save round-trip
     * have the live bytes. Fresh new game: 0800:0000 reveal writes bits
     * around the cursor (loop_visibility_reveal); load copies raw bytes. */
    u8 visibility[BLD_VISIBILITY_BYTES];
    u8 units[BLD_UNIT_CAP * BLD_UNIT_STRIDE]; /* aC614 STORAGE 16 x 0x11
                             * unit records (byte 0 = type, 0xFF = empty);
                             * ED and the BLD cases walk 8 (active) */
    u32 credits;            /* tD370 32-bit C-Bills (E5/EE/EF) */
    u8 rng[3];              /* 19FC roller bytes (E8 draws here unless a
                             * BldLink.rng_next is attached) */
    u16 cursor_x;           /* tA44B (E6 set, E7 compare) */
    u16 cursor_y;           /* tA44D (E6 set) */
    /* Case 0x01 (1CD3:0027) staging. [56A4]:01F6/01F8 is the word pair the
     * 0800:1732 stream reader walks (offset, segment); 1CD3:00B8 writes
     * 0x0280 and 0x27E8 (link space: runtime segment 0x2965). The stream
     * CONTENTS and their post-walk values are OPEN (not ported), as is
     * [56A8]:409A (the AL 1732 returns). */
    u16 stream_01f6;        /* [56A4]:01F6 staged 0x0280 */
    u16 stream_01f8;        /* [56A4]:01F8 staged 0x27E8 (runtime 0x2965) */
    u16 render_3ff4;        /* [56AA]:3FF4 staged render flag: the 0x01
                             * loop waits 1F3D:0006(3) when (s16) > 8 */
    u16 render_passes;      /* HARNESS-visible count of the 0x01 inner
                             * render passes (24 for a full run; the original
                             * has no such variable) */
    u8 margin_l;            /* legacy harness F0 operand store (raw byte);
                             * original F0 writes text cursor 2A0F:3748
                             * (use BLD_EV_CURSOR for verified values) */
    u8 margin_r;            /* legacy harness F0 operand store (raw byte);
                             * original F0 writes text cursor 2A0F:374E */
    u8 training_complete;   /* bD450 story flag (EC gate; dispatcher 0x19) */
    u8 milestone;           /* bD451 story flag (EB gate; dispatcher 0x1A) */
    /* Per-slot player heat penalty accumulator at [5458]:slot+0x6E
     * (1CD3/0800:378D clears story slot sel; 0DAB:1AFE reads/clamps 0..30
     * for its heat bar). Runtime-only: the save body starts at C614, so
     * this is not in SaveGame; zeroed by bld_state_reset. */
    u8 heat[BLD_ACTIVE_UNITS];
    BldRoomState room;      /* aC724 story slots + aD452 stored party */
    u16 w014a;              /* staged mirror of the world-render gate word
                             * [2A0F:014A] (original reaches it via [56BA]);
                             * dispatcher case 0x25 clears it and the loop
                             * bridge copies changes back to GameState.w014A */
    u16 w014c;              /* staged mirror of [2A0F:014C] (reached via
                             * [56BA]): the world-map overview flag. fn0800_3D40
                             * sets it to 1 while drawing (0800:7306) and clears
                             * it to 0 afterward (0800:7559). 0800:2DA8 runs its
                             * 8-slot position loop only when it is 0; every
                             * other caller (combat/party/arena) sees 0.
                             * Default 0 matches that normal path. */
    u16 w0150;              /* staged mirror of [2A0F:0150]: mode word written
                             * by 0800:2DA8 (0x55, or 0x21 when its v argument
                             * is 0x0E). Its readers 0800:3670/3871/4042 are
                             * render branches (OPEN). Default 0. */
    u16 adapter;            /* w4FBA mirror (0=CGA, 1=Tandy, 2=EGA/VGA,
                             * 3=MCGA). Default 2 (EGA boot); the loop
                             * bridge copies GameState.w4FBA before each
                             * phase. Dispatcher case 0x0A reads it. */
    u16 w4fbc;              /* w4FBC mirror ([56CE]:4FBC, the transition
                             * flag read only by 1F3D:049D's CGA tail).
                             * Default 0; dispatcher case 0x2D writes 0 then
                             * 1 around the renderer/sound/wait chain. */
    /* Case 0x23 (1CD3:1062 arena/room combat setup) staging. The original
     * operands are runtime segment data, so their identities are OPEN and
     * the values are host-staged (defaults zero):
     *   arena_render_10  [54EA]:0010 render-state word. 11B8:137F stores
     *                    (207F:0BC0() & 3) there and 11B8:1441 switches on
     *                    it (its draw loops take 0/5/10/7 draws for values
     *                    0/1/2/3). Both the 137F draw/store and the 1441
     *                    draws are modelled.
     *   pos_4036         [56BC]:4036 word array -> cursor_y entry 0
     *                    (escape path)
     *   pos_406a         [56BE]:406A word array gate (entry 0)
     *   arena_grid       [56C4]:0xA8 + row*0x10 + col 3x3 marker bytes; a
     *                    nonzero v calls 0800:2DA8(v, 3*row+col). If [56C4]
     *                    points at the 2965 template image at runtime, the
     *                    shipped bytes have row 1 col 2 = 0x02 (EXE file
     *                    0x2B33A); the only other nonzero nearby is col 5
     *                    of row 0 (file 0x2B32D), outside the 3x3 read. */
    u16 arena_render_10;    /* [54EA]:0010 mirror */
    u16 pos_4036[BLD_SPAWN_N]; /* [54DA]:4036 word array (arena escape
                             * reads entry 0; 11B8:104E clears all 24 to
                             * 0xFFFF) */
    u16 pos_406a[BLD_SPAWN_N]; /* [54DE]:406A word array (arena gate reads
                             * entry 0; 11B8:104E clears all 24 to 0) */
    u8 arena_grid[3][3];    /* [56C4]:0xA8+row*0x10+col */
    /* 11B8:137F/1441 sprite-id staging writes into the [54EC] graphics
     * buffer (offsets 0x1A78..0x1CD9).  The buffer identity is a runtime
     * segment selector (OPEN), so the writes are recorded in order as
     * (offset, byte) pairs; value 2 of either routine writes 12 entries.
     * 137F writes constants only after its one draw; 1441 writes one
     * constant header, one drawn & 3 | 0x40 byte per draw, and one
     * constant trailer per nonzero arena_render_10 value. */
    u8 arena_stage_n;
    u16 arena_stage_off[BLD_ARENA_STAGE_N];
    u8 arena_stage_val[BLD_ARENA_STAGE_N];
    /* 1543:0CDE numeric editor erase geometry (1F3D:01FB call before each
     * key read): x1 = ([555E]:39A0 + text_x) << 3, y1 = ([555E]:39A4 +
     * text_y) << 3, x2 = (([555E]:39A0 + [5576]:3990) << 3) - 1,
     * y2 = y1 + 7, colour 0.  The three base values are runtime data, so
     * they are host-staged (default 0) and their identities are OPEN. */
    u16 num_col_base;       /* [555E]:39A0 */
    u16 num_row_base;       /* [555E]:39A4 */
    u16 num_width;          /* [5576]:3990 */
    u16 num_rect_x1;
    u16 num_rect_y1;
    u16 num_rect_x2;
    u16 num_rect_y2;
    /* 11B8:1762 ammo-purchase screen working state. */
    u16 party_cur_story;    /* [54B6]:0068 selected story slot */
    u16 party_points;       /* [bp-6] rounds still to buy in the inner loop */
    /* Blocking F5 0x2C ammo-purchase continuation (2026-12-27k). In real
     * wait-hold mode the party menu 0x17, each 1543:0CDE quantity prompt and
     * the full/over-capacity/out-of-money/damaged key waits block on real
     * keys; legacy blocking_ui==0 keeps the synchronous scan/buy path. */
    u8 ammo_wait;           /* BLD_AMMO_WAIT_* */
    u8 ammo_stage;          /* internal key-wait continuation stage */
    u8 ammo_i;              /* current weapon slot 0..9 */
    u8 ammo_raw;            /* current raw weapon byte */
    u8 ammo_damaged;        /* any found weapon had bit 7 set */
    u8 ammo_found[10];      /* scanned raw weapon ids */
    u16 ammo_diff;          /* capacity diff (story +0x6B - +0x27+i) */
    u16 ammo_price;         /* per-round price for current weapon */
    u8 ammo_num_len;
    char ammo_num_buf[8];
    /* 11B8:152F / 135D:0004 presentation subset. */
    u16 pos_3988;           /* [550A]:3988 set to 2 (135D:013D) */
    /* 183B:000A setup-tail ledger.  The full body is a host battle driver
     * (see BldCombatSetupCb); the interpreter records what it proved. */
    u16 mission_pending;    /* nested 0FDC:0629 host asked to yield where the
                             * caller has no resumable continuation (152F) */
    u16 battle_setup_arg;   /* argument of the last 183B:000A call */
    u16 battle_setup_calls;
    u16 battle_setup_rng;   /* conditional draws the documented path takes */
    u16 battle_setup_stage; /* modelled setup steps before the host call */
    u8 battle_setup_window[9]; /* [55D0]:7A4 copied to locals at entry */
    /* 11B8:104E party-generation staging (F5 case 0x1E; 1CD3:0ED2 ->
     * 11B8:104E, ASM 104E..136D, EXE file 0xDFCE). The original keeps each
     * array behind a runtime segment selector, so the identities are OPEN;
     * only the entries 104E writes or clears are modelled. Word elements
     * unless marked byte. 104E also clears pos_4036/pos_406a above. */
    u16 pos_393c[BLD_SPAWN_N];      /* [54DC]:393C cleared to 0 */
    /* 4004/4036/406A are the base of three word arrays whose record
     * views 400C/403E/4072 are the same memory at +8 (1CD3:283 states
     * [5484]:400C = 4004+8; 183B uses one segment for both). Accessors:
     * BLD_REC_X/Y/ACTIVE below. Story slots use entries 0..3. */
    u16 pos_4004[BLD_SPAWN_N];      /* [54D8]:4004 cleared to 0xFFFF */
    u16 pos_407a[BLD_SPAWN_N];      /* [54DE]:407A set to 1 per unit */
    u16 pos_4014[BLD_SPAWN_N];      /* [54D8]:4014 x = DS:1E7A[i]+xbase */
    u16 pos_4046[BLD_SPAWN_N];      /* [54DA]:4046 y = DS:1E82[i]+ybase */
    u16 stream_0216[BLD_SPAWN_N][2]; /* [54E4]:0216/+0218 word pair
                             * (0x2E0, 0x2FE8) per unit */
    u8 pos_40a2[BLD_SPAWN_N];       /* [54E2]:40A2 set to 0x1C per unit */
    u8 pos_3928[BLD_SPAWN_N];       /* [54E6]:3928 set to 6 per unit */
    u8 pos_3974[BLD_SPAWN_N];       /* [54E8]:3974 set to 6 per unit */
    u16 pos_4074;                  /* [54DE]:4074 set to 1 */
    u8 pos_3999;                   /* [54E0]:3999 set to 0 */
    u8 pos_3998;                   /* [54E0]:3998 set to 0 */
    u8 unit_id_counter;     /* bD456, the pilot id printed by dispatcher
                             * case 0x26. Outside the 256-byte D30C window
                             * (D456-D30C = 0x14A). Also aD452[4]: case
                             * 0x1E increments it for the generated record
                             * 1 and, when the party slot search falls
                             * through to slot 4, overwrites it with 0x43
                             * (11B8:104E `inc [D456]` then
                             * `mov [D452+4],0x43`). Default 1 (the
                             * 0800:9354 new-game init). */
    u8 d457[BLD_MARK_N];    /* aD457 [569E] marker array (case 0x03) */
    u8 d497[BLD_MARK_N];    /* aD497 [569E] marker array (case 0x03) */
    u8 d4d7[BLD_MARK_N];    /* aD4D7 [569E] marker array (case 0x03) */
    /* 0800:4DC7 (new-game restart) clears these three 64-byte marker
     * arrays and the marker word index. D517 was previously unmodelled;
     * the save container calls it marker Y low 7 bits. D557 is only the
     * low byte of the word (the high byte D558 is not written by 4DC7). */
    u8 d517[BLD_MARK_N];    /* aD517 [569E] marker array */
    u8 d557;                /* D557 marker word index low byte */
    u8 d55e[BLD_D55E_CAP];  /* aD55E [569C] STORAGE 24 party bytes (cases
                             * 0x1B/0x2E write 0 or 0x92 to the active
                             * first 4; 11B8:104E and combat reach beyond).
                             * 0800:4DC7 writes D562 = D55E+4 (same [539C]
                             * segment, proven by 0800:068F/0946 reading
                             * both via es:[si+...]) and D55E[0x10..0x17]. */
    u8 d118[BLD_D118_N][BLD_D118_STRIDE]; /* [545C]:D118 records; the outer
                             * 0FDC:0008 cleanup clears [i][0] for i<8 when
                             * entry_index == 0x14 && state[0x36] != 0.
                             * Identity OPEN: this is the only writer in the
                             * exported Reko segments and no reader appears
                             * there (accesses go through [545C]). */
    u8 story_saved_3248[BLD_ACTIVE_STORY]; /* [54FC]:3248 saved story[i][0]
                             * (135D:0004 state prefix, 4 active slots).
                             * Identity OPEN: only 135D:0014 writes it in the
                             * exported Reko segments; the reader is not
                             * exported. */
    u16 entry_index;        /* fn0FDC_0008 [bp+6] BLD file index after the
                             * [5460]:4602 slot map; BLD_ENTRY_INDEX_NONE =
                             * unset. Only the outer cleanup conditional
                             * reads it (loop_bld_set_entry_index stages it;
                             * loop_enter_bld_* sets it from the name). */
    u16 outer_ui_id;        /* BLD_UI_0800_4CAC requested by the outer
                             * 0FDC:0008 cleanup (0800:4CAC(1)); the loop
                             * epilogue runs the M2.3a panel body
                             * (world_panel_draw, clear = arg) */
    u16 outer_ui_arg;       /* 1 (0FDC:0179 pushes 1) */
    u16 outer_135d_calls;   /* times the 135D:0004 state subset ran */
    BldPosRec pos_rec[BLD_POS_RECS]; /* aD390 [569E] saved-position
                             * records, stride 0x1A (cases 0x2A/0x2B; case
                             * 0x0C reads b8 group/status and b9 activity) */
    u8 map4602[BLD_MAP4602_N]; /* [5460]:4602 building-group table (case
                             * 0x0C; runtime identity OPEN, host-staged) */
    char npc_name[BLD_NPC_N][BLD_NAME_LEN]; /* 246C:A461 (case 0x0C) */
    char bldg_name[BLD_BLDG_N][BLD_NAME_LEN]; /* 246C:A561 (case 0x0C) */
    u16 pos_save_x[BLD_POS_RECS]; /* [56C8]:4024 saved cursor x */
    u16 pos_save_y[BLD_POS_RECS]; /* [56BC]:4056 saved cursor y */
    /* 0800:2DA8 position staging (the arena case 0x23 3x3 grid calls).
     * M4.4b1 decoded the source tables: the 2DA8 MTP read copies 0x08 tail
     * bytes (MTP 0x215) -> pos_cell_lookup [53DA]:3768, 0x20 X words (MTP
     * 0x185) -> pos_x_table [53CA]:4564, 0x20 Y words (MTP 0x1A5) ->
     * pos_y_table [53CC]:4596; 397C/40AA are per-slot bytes written
     * 0xFF / 0x10 by the verified loop.  Defaults stay zero for in-code
     * staged tests; a Bld2da8Host loads them from MAP<n>.MTP. */
    u8 pos_397c[BLD_POS_RECS];    /* [53BE]:397C */
    u8 pos_40aa[BLD_POS_RECS];    /* [539A]:40AA */
    u8 pos_cell_lookup[8];       /* [53DA]:3768 */
    u16 pos_x_table[BLD_POS_TABLE_N]; /* [53CA]:4564 */
    u16 pos_y_table[BLD_POS_TABLE_N]; /* [53CC]:4596 */
    /* 0800:2DA8 full-body MTP tables and audit (M4.4b1).  Alt X/Y are the
     * MTP 0x1C5/0x1E5 16-word reads into 3092:39B4/39D4; the counters
     * record the exact call/ICN/28CC sequence.  Runtime-only (not saved). */
    u16 alt_x_table[16];        /* 3092:39B4 (MTP 0x1C5) */
    u16 alt_y_table[16];        /* 3092:39D4 (MTP 0x1E5) */
    u32 map2da8_calls;
    u32 map2da8_attempts;       /* 207F:33D0 open attempts */
    u32 map2da8_loads;          /* MAP<n>.MTP found/parsed */
    u32 map2da8_failures;       /* missing/invalid MTP (2913 retry break) */
    u32 map2da8_grid_calls;     /* 207F:3580 ramp writes handed to host */
    u32 map2da8_rng_draws;      /* 207F:0BC0 draws taken by the gate loop */
    u32 drive_select_calls;     /* 0800:28CC(arg) calls */
    u16 drive_select_count[4];  /* args 0..3 */
    u32 drive_select_other;
    u16 drive_select_last;
    u32 icn_destruct_loads;     /* n==0x0B DESTRUCT.ICN loads */
    u32 icn_restore_loads;      /* 0800:4621 BTTLTECH.ICN loads */
    u32 icn_load_failures;
    u32 d1_2da8_calls;          /* 207F:00D1(0x150,0x2FE8) calls */
    u8  map2da8_last_found;
    u16 map2da8_last_map;       /* raw [bp+8] word (cell/map byte) */
    u16 map2da8_last_cell;      /* raw [bp+6] word (DS:0x170 index) */
    u16 map2da8_last_width;
    u16 map2da8_last_height;
    u8  map2da8_last_header[3];
    char map2da8_file[24];      /* last built "MAP<n>.MTP" */
    u16 pos_src_x;          /* [56CA]:4572 entry 0 (case 0x2B source) */
    u16 pos_src_y;          /* [56CC]:45A4 entry 0 (case 0x2B source) */
    u16 pos_src_w4;         /* [56CA]:4564 entry 0 (case 0x2B -> D394) */
    u16 pos_src_w6;         /* [56CC]:4596 entry 0 (case 0x2B -> D396) */
    /* 0800:4DC7 (new-game restart) subset fields not otherwise modelled.
     * Addresses are DS-relative; each is written only by the verified
     * restart vector (roles OPEN unless a consumer is already mapped):
     *   cache_45de [53EA]:45DE 33 cache flags
     *   d138       D138 + 0x10*i block flags (4DC7 ORs 0x1F)
     *   pos_396c/3978/409a/40a6 per-slot bytes for slots 0..11 (the original
     *              arrays are wider; BattleState mirrors 396C as weapon_map
     *              and 409A as display_409a with 24 slots during combat)
     *   ui_53d0_64/ui_53d0_fc [53D0]:0x64 / :0xFC
     *   ui_53b0_398e [53B0]:398E
     *   ui_53ec_374a [53EC]:374A (also BattleState.w374a traitor gate) */
    u8 cache_45de[33];
    u8 d138[6];
    u8 pos_396c[BLD_RESTART_SLOTS];
    u8 pos_3978[BLD_RESTART_SLOTS];
    u8 pos_409a[BLD_SPAWN_N];   /* 24 display/animation bytes (1AE8 reads
                             * slots 0..3 and 12..15; 231D writes 12) */
    u8 pos_40a6[BLD_RESTART_SLOTS];
    /* Original memory aliases (single 24-byte region 409A..40B1):
     *   pos_409a[12..23] == pos_40a6[0..11]
     *   pos_409a[16..23] == pos_40aa[0..7] == pos_40a6[4..11]
     * This C struct keeps separate fields for the same bytes; callers that
     * write pos_409a must keep the alias mirrors in step with
     * bld_pos_409a_aliases(). */
    u8 ui_53d0_64;
    u8 ui_53d0_fc;
    u8 ui_53b0_398e;
    u16 ui_3992;            /* [547C]/[55F8]/[559E]:3992 shared UI word
                             * (all three selectors hold the same segment).
                             * Word writers: 183B:056B clears it at the
                             * 14C3 round setup, 183B:06D1 sets 1 when the
                             * player flees and the 183B arg > 0, and
                             * 1631:06EC stores (attacker slot < 0xC) on the
                             * far-side mech-target branch. Readers:
                             * 183B:0812 (flee exit), 0FDC:0C88 mission
                             * grading args 2..7 (pass iff story0[0] != FF
                             * and 3992 == 0). Mirrored from
                             * BattleState.flag_3992 after each battle. */
    u16 ui_53ec_374a;
    u16 invasion_3772;      /* [5474]:3772 invasion/raid trigger word:
                             * args 6/7 of 0FDC:0629 arm it, grading
                             * converts it to D310/D311 and clears it. */
    u16 menu_sel[BLD_MENU_SEL_N]; /* [56B6] descriptor menu selection
                             * words (+8 of record 0x90 + id*16). Cases
                             * 0x09/0x0B read them and case 0x0D writes id
                             * 0x17; loop.c copies id 0x17 back into the
                             * TextWindowTable before 0B5E reads it
                             * (1CD3:0B46-0B5C shared-record write). */
    u16 menu17_top;         /* [56B6]:0202 menu 0x17 record +2: top row */
    u16 menu17_rows;        /* [56B6]:0206 menu 0x17 record +6: row count */
    u16 menu14_rows;        /* [54A0]:01D6 menu 0x14 record +6: row count
                             * written by case 0x0C (= flagged count + 1) */
    u16 text_x;             /* [2A0F:3748] text cursor X mirror */
    u16 text_y;             /* [2A0F:374E] text cursor Y mirror; case 0x06
                             * draws at this row and case 0x0D copies it */
    u16 draw_col;           /* column operand [56B4]:39A0 pushed by the
                             * stock-trading prompt draws (cases 0x07/0x08).
                             * The t56B4 selector identity is OPEN (a runtime
                             * data pointer; 39A0 is screen data in the same
                             * UI block as 3748/37FE), so the value is
                             * host-staged instead of resolved; default 0. */
    u16 stock_count;        /* [56AE]:E482 nonzero-holding counter (0x06,
                             * read by 0x08) */
    /* Interactive nested-dispatch blocking state (real loop wait_hold
     * mode). blocking_ui is set by the loop's wait_hold switch; when set,
     * F5 case 0x0C stages its key/menu waits for the host instead of
     * using the synchronous menu_cb/keywait no-ops. */
    u8 blocking_ui;
    u8 talk_wait;           /* BLD_TALK_WAIT_* */
    u8 talk_stage;          /* internal continuation stage */
    u16 talk_i;             /* resolved group index 0..7 / 8 */
    u16 talk_count;         /* flagged NPC count */
    s16 talk_last_g;        /* group of the last active slot */
    u16 talk_sel;           /* current menu selection */
    u8 talk_flags[BLD_ACTIVE_UNITS];
    /* Blocking stock trade (F5 cases 0x07/0x08) continuation state, used
     * when blocking_ui && resumable_active. The nested menu 7 and the
     * 1543:0CDE numeric input block on real keys instead of returning a
     * synchronous default; stock_wait selects the pending wait kind and
     * stock_num_buf/len hold the live 0CDE digit buffer. */
    u8 stock_wait;          /* BLD_STOCK_WAIT_* */
    u8 stock_buy;           /* 1 = buy (0x07), 0 = sell (0x08) */
    u8 stock_sel;           /* selected menu-7 stock row 0..2 */
    u8 stock_num_len;
    char stock_num_buf[8];
    /* set after the loop input ack completes; see bld_dispatch_state */
    char fmt[16];           /* scratch for the verified 207F:3BB6/3BD2
                             * formatter; event strings point here and are
                             * borrowed for the synchronous callback only. */
    BldMenuCb menu_cb;      /* F9 index source (NULL = index 0) */
    BldYesNoCb yesno_cb;    /* F6 answer source (NULL = Yes) */
    BldNumberCb number_cb; /* 1543:0CDE numeric editor override for the stock
                            * cases 0x07/0x08 (NULL = internal editor when
                            * the BldLink has a key source, else 0) */
    void *number_ctx;      /* opaque context for number_cb */
    BldDispatchCb dispatch_cb; /* F5 1CD3:0004(case) source (NULL = legacy
                                * HARNESS flush/yield, pinned replays) */
    void *cb_ctx;           /* opaque callback context */
    void *dispatch_ctx;     /* opaque F5 dispatcher context */
    BldRoomHandlerCb room_handler_cb; /* E9 11B8:0D58(idx) hook (NULL =
                                * legacy record-only HOOK E9) */
    void *room_handler_ctx; /* opaque context for room_handler_cb */
    BldCondActionCb cond_action_cb; /* EA 0800:48B7(cond, action) hook */
    void *cond_action_ctx;  /* opaque context for cond_action_cb */
    u16 cond_block;         /* [5462]:3938 global block word gating EA:
                             * nonzero suppresses the 48B7 call. Identity
                             * of the [5462] segment data is OPEN; the
                             * control-flow test (== 0 runs the action) is
                             * verified from 0FDC:04B0/04C6. */
    BldLink *link;          /* opt-in verified runtime services (E8 RNG,
                             * F2/FB waits and keys); NULL = legacy
                             * private-rng/no-wait behavior. Preserved
                             * across bld_run/bld_run_yield/bld_resume
                             * like the callbacks; bld_state_reset
                             * clears it. */
    /* Outputs (legacy HARNESS model, pinned by 26 replays): text stream =
     * flushed accumulated segments joined by '\n'; trace = one event per
     * line (TEXT/MODE/OP/HOOK/HALT/ERR, see bld.c). This is NOT the verified
     * original renderer stream; consume event_sink for FC/FE/FD/FA/F0/... */
    char text[BLD_TEXT_CAP];
    size_t text_len;
    char trace[BLD_TRACE_CAP];
    size_t trace_len;
    /* Legacy HARNESS pending-segment accumulator (current text run; flushed
     * by F2/FC/FB/F5/FF as the old replay model). Exposed so dumps stay
     * reproducible; original 0FDC:01C0 has no accumulator (FC is inline). */
    char seg[BLD_TEXT_CAP];
    size_t seg_len;
    u8 mode;                /* current narrative mode (BldMode) */
    /* Resumable replay state (bld_run_yield / bld_resume). bld_run resets
     * these and never yields; it leaves them at their final values.
     * ip = current absolute bytecode position (offset from BLD_BASE). */
    unsigned ip;
    u8 input_pending;       /* F6/F9 reached, callback not yet consumed */
    u8 halt_pending;        /* FF flushed/traced; next resume returns HALT_FF */
    u8 resumable_active;    /* between bld_run_yield and terminal status */
    u8 yield_op;            /* opcode byte that caused the last yield */
    u8 yield_dispatch_case; /* F5 case operand when BLD_YIELD_DISPATCH
                             * (the callback already ran; 0 otherwise) */
    u16 yield_input_arg;    /* input-site operand captured at a resumable
                             * F9/F6 yield: F9 menu id byte (cbw low byte,
                             * 0..255); F6 = 1 (verified 0800:1A13(1)
                             * default-Yes argument). 0 otherwise. */
    size_t yield_text_off;  /* slice in text appended by the last text yield */
    size_t yield_text_len;  /* flushed segment + '\n' (0 on input yield) */
    /* Verified render event sink (NULL = disabled). Zeroed by
     * bld_state_reset; preserved across bld_run/bld_run_yield/bld_resume
     * like the callbacks so callers can attach it before replay. */
    BldEventSink event_sink;
    void *event_ctx;
};
typedef struct BldState BldState;

/* Narrative modes (game-domain markers; recorded as MODE switches).
 * Original: higher-level caller handling (no-ops in fn0FDC_01C0). */
typedef enum {
    BLD_MODE_THIRD = 0,     /* 0x9E narrative/description */
    BLD_MODE_SPEECH = 1,    /* 0x9C character speech */
    BLD_MODE_THOUGHT = 2,   /* 0x9B player thought */
    BLD_MODE_DIRECTED = 3,  /* 0x9F player-directed thought */
    BLD_MODE_CONT = 4       /* 0xA5 sentence continuation */
} BldMode;

/* Run outcome. HALT_FF = normal STOP (FF); HALT_END = ran off the end of
 * the buffer (documented open exit per file); ERR_* = harness failure. */
typedef enum {
    BLD_HALT_FF = 0,
    BLD_HALT_END = 1,
    BLD_ERR_NULL = 2,
    BLD_ERR_TRUNC = 3,      /* truncated operand/table read */
    BLD_ERR_OOB = 4,        /* absolute jump target > image end (end =
                             * len - BLD_BASE; target == end is accepted
                             * and ends as HALT_END on the next fetch) */
    BLD_ERR_STEPS = 5,      /* step cap hit (infinite-loop guard) */
    BLD_ERR_OVERFLOW = 6,   /* text/trace buffer full */
    BLD_HALT_LOOP = 7,      /* revisited an interactive site (F9/F6) with an
                             * identical machine snapshot under deterministic
                             * staged inputs: the original would be waiting
                             * for a keypress that never comes (documented
                             * open exit, not a failure). Never reported while
                             * a host answer source is installed
                             * (BldLink.rng_next, menu_cb, yesno_cb or
                             * number_cb): their state is not part of the
                             * snapshot, so the step cap guards instead. */
    BLD_YIELD_TEXT = 8,     /* legacy HARNESS resumable replay flushed a
                             * text segment: text[yield_text_off ..
                             * +yield_text_len) is the flushed segment plus
                             * its trailing '\n' (same bytes one-shot appends
                             * to text); ip is already past F2/FB/FC/F5/FF
                             * (FF has halt_pending set, so the next
                             * bld_resume returns BLD_HALT_FF). F5 already
                             * recorded its OP/HOOK trace lines. Verified
                             * render events were emitted before this yield. */
    BLD_YIELD_INPUT = 9,    /* resumable replay reached F6/F9 at ip before
                             * consuming the callback; trace is unchanged and
                             * the callback runs on the next bld_resume. */
    BLD_YIELD_DISPATCH = 10 /* resumable F5 dispatcher callback returned
                             * nonzero ("wait"): the case operand is already
                             * consumed (ip is past F5), yield_dispatch_case
                             * holds it, yield_text_len is 0, and bld_resume
                             * continues after the F5 without calling the
                             * callback again. */
} BldStatus;

/* Decrypt a staged image's payload in place from BLD_BASE (bound
 * BLD_CRYPT_LEN, clamped to len). Original: fn0FDC_1D94. */
void bld_decrypt(u8 *buf, size_t len);

/* HARNESS loader: stage an on-disk BLD file into dst.
 * Reads the 2-byte LE payload length plen = raw[0] | raw[1]<<8 (all 26
 * shipped files have plen == raw_len - 2), requires raw_len >= 2 + plen
 * and plen <= cap - BLD_BASE, zeroes dst[0..BLD_BASE), copies
 * raw[2..2+plen) to dst + BLD_BASE, decrypts the staged payload
 * (bld_decrypt, clamped to BLD_CRYPT_LEN), and returns BLD_BASE + plen
 * (the image length to pass to bld_run/bld_run_yield/bld_resume/
 * loop_stage_bld; bytecode _ip=0 == payload offset 0 == raw[2]).
 * Returns 0 on NULL/invalid cap/truncated input/oversized payload.
 * Original: fn1F3D_063B load + fn0FDC_1D30 decrypt / 3092:00A0 base. */
size_t bld_load_raw(u8 *dst, size_t cap, const u8 *raw, size_t raw_len);

/* Cipher decode of one game-domain (DECRYPTED) byte: mapped in-stream
 * uppercase bytes (0x81-0x87, 0x90-0x96) -> mapped char, 0xA0 -> space,
 * 0x0D/0x0A/0x02/0x06 -> '\n', 0x09 -> '\t', every other byte < 0x80 passed
 * through literally (decrypted 0x6B is 'k', 0x59 is 'Y'). Returns 1 and
 * stores the char when the byte contributes text, else 0 (terminator 0x00
 * and unmapped structural bytes >= 0x80 are skipped).
 * Original: in-stream uppercase cipher rows (Godot mechanics reference). */
int bld_decode_char(u8 b, char *out);

/* HARNESS: zero a state to fresh-boot defaults (NULL callbacks = menu
 * index 0, Yes/No default Yes; all 16 stored unit slots empty sentinel
 * 0xFF, all 8 story slots empty, 24 D55E bytes zero). */
void bld_state_reset(BldState *st);
void bld_pos_409a_aliases(BldState *st);

/* 0800:2DA8 (file 0x61A8) M4.4b1 full body.
 * Verified from UNBTECH_0800.asm fn0800_2DA8:
 *   [0150]=0x55, D346=0; if map word [bp+8]==0x0E -> [0150]=0x21,D346=1
 *   builds "MAP<decimal [bp+8]>.MTP" via 3B68/3BB6/3B22
 *   28CC(2); if map==0x0B and [1DE9:3988]!=1: 00D1, w4FBC=1,
 *       DESTRUCT.ICN load/expand, latch 3988=1
 *   if map!=0x0B and [3988]!=0: 0800:4621 restore (00D1, w4FBC=1,
 *       28CC(2), BTTLTECH.ICN, latch 3988=0)
 *   28CC(1); extra 28CC(2) when map==1 || map==0x0B || signed map>=0x0E
 *   33D0/3580 MTP read for every map (header bytes 0..4, 0x80 NPC,
 *       0x100 building names, 0x20 X, 0x20 Y, 0x20 altX, 0x20 altY,
 *       0x10 slot map, 0x08 tail8, 0x1000 raw tiles), width/height >>3,
 *       3336 close; missing file = 2913 retry loop (headless break)
 *   grid ramp 0x90++ into DS:0x170[cell] at (header[2]<<3)+header[1],
 *       rows=height>>3, cols=width>>3, row stride 8
 *   if [014C]==0: 8 raw 207F:0BC0 draws filling D398=(d<<4)|lookup[d],
 *       D399=1, D390/D394=4564[c], D392/D396=4596[c], 4024/4056,
 *       397C=FF, 40AA=10; signed map>0x0A then clears D399/4024/4056
 * Default (no host) keeps the legacy staged tables (in-code replays). */
void bld_invoke_0800_2da8(BldState *st, u8 v, u8 cell);
void bld_invoke_0800_2da8_host(BldState *st, u8 v, u8 cell,
                               const Bld2da8Host *host, void *host_ctx);
/* 0800:4621 (file 0x6321): 00D1(0x150,0x2FE8), [4FBC]=1, 28CC(2),
 * load BTTLTECH.ICN (DS:0xA9A) + decode/expand A400, [3988]=0. */
int bld_invoke_0800_4621(BldState *st, const Bld2da8Host *host,
                         void *host_ctx);
/* New-game seed for the shared 207F:0BC0 RNG state (the 3 bytes at runtime
 * DS 0x3858:0x4FC0 used with a BldLink.rng_next, or any other shared
 * roller). Verified 0800:522C..5238 title path: mov [0x4FC0],0x1325 and
 * [0x4FC2],0x0090 -> bytes 25 13 90. The image default is 04 03 02 (file
 * 0x3F170); this helper only writes the seed, the roller is combat_rng_next
 * or the host's own. */
void bld_rng_seed_new_game(u8 state[3]);

/* Unit-record staging for ED UNIT_CHECK_LOOP (aC614 storage: 16 x 0x11
 * bytes, BLD_ACTIVE_UNITS walked by ED).
 * bld_units_clear marks every stored slot empty (record byte 0 = 0xFF,
 * rest zero). bld_unit_set copies one full 0x11-byte record into slot
 * 0..15 (returns 1; 0 on NULL/out-of-range). bld_units_load copies `slots`
 * records from `records` into 0..slots-1 and clears the remaining slots
 * (returns 1; 0 if slots > 16 or NULL). Staged bytes are copied verbatim;
 * the caller sets byte 0 != 0xFF for occupied slots and offsets +4+idx to
 * skill bytes. bld_unit_record returns the mutable record pointer (NULL if
 * out of range). Fresh bld_run/bld_run_yield preserve staged records. */
void bld_units_clear(BldState *st);
int bld_unit_set(BldState *st, unsigned slot,
                 const u8 rec[BLD_UNIT_STRIDE]);
int bld_units_load(BldState *st, const u8 *records, unsigned slots);
const u8 *bld_unit_record(const BldState *st, unsigned slot);

/* Story/room staging (aC724 story slots + aD452 stored party array; see
 * BldRoomState). bld_room_reset zeroes everything and marks every story slot
 * empty (byte 0 = 0xFF) and every stored byte 0. bld_room_story returns the
 * mutable 0x7D-byte slot pointer (NULL out of range), bld_room_story_set
 * copies n bytes into one slot (1; 0 on NULL/out-of-range/n > stride), and
 * bld_room_stored/bld_room_stored_set access the 4-byte stored array (get
 * returns 0 out of range; set returns 1/0). bld_state_reset leaves a fresh
 * empty room; bld_run/bld_run_yield preserve staged values. */
void bld_room_reset(BldRoomState *room);
u8 *bld_room_story(BldRoomState *room, unsigned slot);
const u8 *bld_room_story_get(const BldRoomState *room, unsigned slot);
int bld_room_story_set(BldRoomState *room, unsigned slot, const u8 *bytes,
                       size_t n);
u8 bld_room_stored(const BldRoomState *room, unsigned i);
int bld_room_stored_set(BldRoomState *room, unsigned i, u8 v);

/* 0FDC:1B41 (file 0xCD01): the room restore helper the arena case 0x23 runs
 * after its normal path. No arguments, UI or RNG. E48E (room_active) != 0
 * only restores story[0] from the 3780 backup; otherwise it pushes story[0]
 * into story[cur_story] (0..3 guard; the original indexes 8 slots
 * unchecked: OPEN), marks the slot stored/empty, restores story[0] when the
 * slot was not 0, restores +0x79/+0x7A of all four slots and rebuilds the
 * unit +0xC/byte-0 staging for slots 1..7 (slot 0 byte 0 untouched). */
void bld_room_restore(BldState *st);

/* 1431:000A(0) free field heal (SPACE menu row "Heal Characters" via
 * 0800:2D72: push 0; lcall 1431:000A; 2D9F 1F3D:06C3 tail). Runs the exact
 * hospital helper body documented for BLD case 0x18: D335 cooldown branch
 * (window-7 reset + DS:0x25A4/0x25CF + 50-frame delay + key wait), doctor
 * scan max signed unit[+0xA], nested 1CD3:0004(0x17) wounded scan, free
 * nobody branch (window-7 reset + DS:0x2591 + drain + key wait), treatment
 * window 1/frame1/clear + text + 1D6 draws (DS:0x2601 table via the shared
 * BldState.link rng_next or private rng), C623 clamp to 10*C615, tail
 * fg0F/50-frame delay/DS:0x050D/key wait/UI 0800:4CAC(0)/D335=0x3F.
 * The helper emits BLD_EV_* events to st->event_sink and uses st->link for
 * RNG/waits/keys exactly like the F5 case (no extra RNG, no 1631:1FDF).
 * Returns 1 when st != NULL, 0 on NULL. */
int bld_hospital_free(BldState *st);

/* 1467:0002 party-mech assignment screen (file 0xEED2): public wrapper over
 * the verified state/UI-request body used by F5 cases 0x1B/0x27/0x2E. arg 0
 * maps story +0x79/+0x7A into unit +0xC and builds menu 0x17/top/text_y;
 * arg 1 clears the mapping. Emits the same BLD_UI_1467_0002 event (the
 * interactive assignment loop is delegated/OPEN). No RNG; NULL is a no-op. */
void bld_assign_1467_0002(BldState *st, u16 arg);

/* 1467:0B98 candidate-list model (D558[4]): fills list[0..count) with the
 * story slot indices shown by the party-mech menu (stored[i] != 0xFF when
 * D324 = state[0x18] != 0, else story[i][0] != 0xFF) and returns count.
 * list must hold BLD_ACTIVE_STORY bytes; NULL returns 0. */
unsigned bld_party_menu_candidates(const BldState *st, u8 list[BLD_ACTIVE_STORY]);

/* Run the internal 1543:0CDE numeric input editor: print the buffer at the
 * saved text cursor, erase/redraw the input rectangle (geometry recorded in
 * BldState.num_rect_*), read keys from the BldLink source, and return the
 * 32-bit multiply-add of the accepted digits. Returns 0 when no key source
 * exists or it is dry (no-hang headless behavior; the original blocks).
 * The BldNumberCb override is not consulted here (dispatcher callers use
 * it first). */
u32 bld_number_input(BldState *st);

/* Headless replay from _ip=0 over a DECRYPTED image. Legacy HARNESS text
 * model: text bytes accumulate; F2/FC/FB/F5/FF flush. Verified events are
 * emitted synchronously through st->event_sink (if set) at FE/FD/FA/F0/FC/
 * F2/FB/F5/FF/E4. Branches follow staged/default inputs; F5 runs
 * dispatch_cb when installed (else the legacy flush/yield), EA calls
 * cond_action_cb when [3938] is zero, and E9 calls room_handler_cb; without
 * those hooks EA/E9 only record (their bodies are host UI). E8 draws exactly one RNG
 * byte (BldLink.rng_next when linked, else combat_rng_next on st->rng) and
 * tests (draw & mask). ED scans the staged 8-slot
 * unit array (empty slots skipped; signed byte >= threshold matches).
 * F9 indexes the WORD table directly with explicit image bounds only (the
 * original performs no table scan/clamp; out-of-image -> BLD_ERR_TRUNC for
 * the entry, BLD_ERR_OOB for the target). Absolute jumps are bounds-checked
 * against [0, end] (OOB -> BLD_ERR_OOB); no zero-filled slack is invented
 * (original 1D30's fixed 0x2328 decrypt window beyond the payload is stale
 * memory, and callers may pass an already padded image). step_cap <= 0
 * means no cap. Original: fn0FDC_01C0. */
BldStatus bld_run(const u8 *img, size_t len, BldState *st, int step_cap);

/* HARNESS resumable replay (same decrypted image / BldState layout):
 * bld_run_yield starts from ip=0 like bld_run (resets ip, mode, seg_len,
 * pending flags and the interactive-loop guard; leaves text/trace/state
 * append semantics and event_sink/event_ctx to the caller, who should start
 * from bld_state_reset and may attach event_sink before replay),
 * then runs until the next yield or terminal status. bld_resume continues an
 * active session from st->ip; it returns BLD_ERR_NULL if no session is
 * active. step_cap is per-call, <=0 means no cap; hitting it is the same
 * terminal BLD_ERR_STEPS as one-shot. Concatenating every
 * text[yield_text_off .. yield_text_off + yield_text_len) in yield order
 * equals the one-shot text stream, and the accumulated trace is byte-identical
 * to one-shot for the same staged inputs. */
BldStatus bld_run_yield(const u8 *img, size_t len, BldState *st,
                        int step_cap);
BldStatus bld_resume(const u8 *img, size_t len, BldState *st, int step_cap);

/* Slices A+B+C of the F5 dispatcher body (1CD3:0004), usable directly as a
 * BldDispatchCb (ctx ignored) or called by a wrapping callback. Implements
 * the pure-state cases verified from reko/segments/UNBTECH_1CD3.asm:
 *   0x0E 1CD3:0AF2  bD31A = count of occupied unit slots 1..7
 *   0x10 1CD3:0BE1  bD31B = C624[bD31A*0x11] & 1   (unit +0x10)
 *   0x11 1CD3:0CA4  bD31C = count of story slots 0..3 with byte0 != 0xFF
 *   0x16 1CD3:0C46  bD31B = C624[bD31A*0x11] & 2
 *   0x19 1CD3:0DC2  bD450 = 1 (training_complete)
 *   0x1A 1CD3:0DCF  bD451 = 1 (milestone)
 *   0x1C 1CD3:0DDC  for i<4: D452[i]=story[i][0]; story[i][0]=0xFF;
 *                   C620[i*0x11]=8 and C664[i*0x11]=8 (alias: unit
 *                   slots 4..7 +0xC, so all 8 slots' +0xC become 8)
 *   0x1D 1CD3:0E9B  bD31C = count of stored[i] with signed 'A'..'Z'
 *   0x1F 1CD3:0EDA  bD32B = C621[bD31A*0x11]     (unit +0x0D)
 *   0x25 1CD3:139A  w014A = 0; C614[0] = 0xFF
 *   0x2F 1CD3:174E  if (s8)C623[0] > 5: C623[0] -= 4  (unit slot 0 +0x0F)
 * and the text/display slice B (emits BLD_EV_PRINT/WINDOW_FG/DRAW_TEXT
 * through st->event_sink; no RNG draw, no game-state write):
 *   0x02 1CD3:0187  story[0][0]=='L' -> PRINT Locust; =='W' -> PRINT Wasp
 *                   then PRINT impressive tail; else (incl. 0xFF) PRINT
 *                   Chameleon then the tail.
 *   0x04 1CD3:0231  for i<3: v = (s16)((s8)units[4+i] * 0x7D + 0x4B);
 *                   DRAW_TEXT col=0x27-strlen, row=i+5, fg=0x0A, bg=0.
 *                   (C618 = C614+4 is contiguous: flat bytes 4,5,6.)
 *   0x0A 1CD3:096F  WINDOW_FG = (adapter==0 ? 1 : 2); PRINT decimal
 *                   credits (207F:3BD2); PRINT DS:0x4C18 (06 0F '.').
 *   0x24 1CD3:13B2  slot=(s16)((s8)state[0x25]*0x11); PRINT pilot name
 *                   of units[slot] byte 0, else OPEN NULL event.
 *   0x26 1CD3:13C6  PRINT pilot name of unit_id_counter, else OPEN NULL.
 * and the state/UI-request slice C (state writes verified from the case
 * bodies; the original far-call routine bodies are OPEN and only reported
 * as BLD_EV_UI through st->event_sink, so no RNG is drawn):
 *   0x03 1CD3:01C2  story[0][0]=0xFF; units[0xC]=8; cursor_x=0x0C2E;
 *                   cursor_y=0xC076; if state[0x04]==0: for i<0x40 clear
 *                   d4d7/d497/d457[i] when (d457[i]&0x7E)==0x7C.
 *   0x0F 1CD3:0BFC  if credits >= 500 (unsigned 32-bit: D372!=0 ||
 *                   D370>=0x1F4): credits-=500; slot=(s16)((s8)D31A*0x11);
 *                   C61D[slot]++ (unit +9); C624[slot]|=1 (unit +0x10);
 *                   D31A=1; UI 1631:1FDF. Else D31A=0 (no UI).
 *   0x15 1CD3:0C5C  same with unit +0xA and C624 |= 2.
 *   0x17 1CD3:0CF8  D325=0; for i<8 occupied slots: if
 *                   (s16)C623[i*0x11+0xF] != (s16)(10*(s8)C615[+1]) D325=1.
 *   0x1B 1CD3:0E54  for i<4: d55e[i] = (story[i][0]=='L') ? 0 : 0x92;
 *                   UI 1467:0002 arg 0.
 *   0x2A 1CD3:1515  for i<8: pos_save_x/y[i]=cursor_x/y; pos_rec[i].x/y =
 *                   cursor_x/y; pos_rec[i].b9=i; b8=0x77. Then exactly one
 *                   cursor_y++.
 *   0x2B 1CD3:157E  entry 0: pos_save_x[0]=pos_src_x -> pos_rec[0].x;
 *                   pos_save_y[0]=pos_src_y -> pos_rec[0].y; b9=0xFF;
 *                   b8=0x70; w4=pos_src_w4; w6=pos_src_w6.
 *   0x2E 1CD3:0E2C  for i<4: story[i][0]=stored[i]; then the 0x1B tail.
 *   0x12/0x13/0x14/0x2C/0x28 1CD3:0CD8/0CE8/0CF0/0CE0/13EC  UI request
 *                   (11B8:0002/080A/0925/1762/152F); 0x28 additionally sets
 *                   state[0x28]=1 iff w014a==0 after the (OPEN) call.
 *   0x27 1CD3:13E6  UI 1467:0002 arg 1.
 * and the shop/training slice D1:
 *   0x05 1CD3:02A5  cat=(s8)state[0x08]; level=(s8)units[4+cat];
 *                   PRINT DS:0x491A; PRINT level text (0..4) and skill
 *                   text (cat 0..2) else OPEN NULL; if level==4: PRINT
 *                   DS:0x4948, state[0x09]=0 and return. price=(u32)(s32)
 *                   (s16)(0x7D*level + 0x4B). If price > credits
 *                   (UNSIGNED, exactly the cwd/cmp dx/ja/jc/cmp ax
 *                   sequence): PRINT DS:0x4999 + DS:0x4F7E, state[0x09]=0.
 *                   Else state[0x09]=1; units[4+cat]++; credits-=price;
 *                   UI 1631:1FDF.
 *   0x06 1CD3:037A  fg = adapter==0 ? 1 : 2; DRAW_TEXT credits at
 *                   col=0x27-len,row=1,fg,bg=0; stock_count(E482)=0;
 *                   for i<3 with u32 state[0x68+4i] (D374) != 0:
 *                   WINDOW_FG 0x0F; PRINT stock name (with CR);
 *                   DRAW_TEXT holding at col=0x27-len,row=text_y,fg,bg=0;
 *                   stock_count++. If none: PRINT DS:0x49D3 "\rNone".
 *   0x09 1CD3:09C7  idx=menu_sel[0x0E]; if state[0x0A] idx=menu_sel[0x0D];
 *                   state[0x0B]=0; price=u32 DS:0x4F26[idx*4]; if
 *                   credits >= price: credits-=price; state[0x0B]=1;
 *                   UI 1631:1FDF; UI 0FDC:13DE(idx, (s8)DS:0x4DDB[idx]).
 *                   Out-of-table idx is OPEN (adjacent DS memory).
 *   0x0B 1CD3:0A4B  sel=menu_sel[0x10]; if state[0x0C]==6 sel=menu_sel
 *                   [0x11]+6; ==9 sel=menu_sel[0x12]+9; idx=sel-1;
 *                   state[0x0B]=0; price=u32 DS:0x4F44[idx*4]; if
 *                   credits >= price: credits-=price; state[0x0B]=1;
 *                   UI 1631:1FDF; UI 0FDC:15E6(idx+1). Table entries 0..10
 *                   are modelled (entry 10 = inferno = 1500, the u32 at
 *                   DS:0x4F6C); idx > 10 is OPEN (adjacent DS memory).
 *   0x0D 1CD3:0B26  run case 0x0E (count into state[0x0E]); zero an 8-byte
 *                   list; menu17_top=text_y ([374E]); menu17_rows=
 *                   state[0x0E]+1; menu_sel[0x17]=0; for slots 0..7 occupied:
 *                   PRINT pilot name and PRINT newline (181E "\r"),
 *                   list[n++]=slot; sel=menu_cb(0x17) (NULL=0);
 *                   state[0x0E]=list[sel] for sel 0..7 (list is
 *                   zero-filled so an unused row selects 0; sel outside
 *                   0..7 is OPEN and leaves state[0x0E] unchanged).
 * and the stock-trading / armour-repair slice D2:
 *   0x07 1CD3:0725 (file 0x18855) buy stock. If credits == 0 (D370|D372)
 *                   PRINT DS:0x4AF5 and return. Clear window (1E56:0388 ->
 *                   BLD_EV_CLEAR); PRINT DS:0x4B3B; PRINT the 3 stock names;
 *                   sel = menu_cb(7) (NULL=0, then the 0B5E record-7 wrap:
 *                   >= 3 -> 0, < 0 -> 2; menu_sel[7] = sel); PRINT
 *                   DS:0x4B52; DRAW DS:0x4B67 at (draw_col [56B4]:39A0, row
 *                   0x17, fg 0x0F, bg 0) and the credits decimal at
 *                   (0x27-len, row 0x17, fg = adapter==0?1:2, bg 0); qty =
 *                   number editor: number_cb when installed, else the
 *                   internal 1543:0CDE editor when the link has a key
 *                   source (0 with none). If qty > credits
 *                   (u32): qty = credits and PRINT DS:0x4B77. If qty == 0:
 *                   PRINT DS:0x4C0B then DS:0x1791 (0FDC:19E1) and return.
 *                   Else PRINT DS:0x4BB8, WINDOW_FG fg, PRINT qty decimal,
 *                   DS:0x4BD8, stock name, DS:0x4BDF; holding
 *                   state[0x68+4sel] += qty, credits -= qty; WINDOW_FG fg,
 *                   PRINT the new holding decimal, DS:0x4C07; UI 1631:1FDF.
 *   0x08 1CD3:04AD (file 0x185DD; shared body 04BF) sell stock, same shape:
 *                   if stock_count ([56AE]:E482) == 0 PRINT DS:0x49D9 and
 *                   return; PRINT DS:0x49F6; menu; if holding == 0 PRINT
 *                   DS:0x4ACB and return; PRINT DS:0x4A09; DRAW DS:0x4A1C +
 *                   holding; clamp qty to holding (PRINT DS:0x4A2B); qty == 0
 *                   -> PRINT DS:0x4AC0 + DS:0x1791; else PRINT DS:0x4A6A,
 *                   qty, DS:0x4A86, name, DS:0x4A8D; holding -= qty,
 *                   credits += qty; PRINT new holding, DS:0x4ABC; UI
 *                   1631:1FDF. Both directions preserve credits +
 *                   sum(holdings) modulo 2^32 and draw no RNG.
 *   0x20 1CD3:0EF3 (file 0x19023) personal armour repair.
 *                   sel = (s8)state[0x0E]; si = (s16)(sel*0x11) (out-of-range
 *                   slot OPEN, guarded); type = (s8)units[si+0x0D]; idx =
 *                   type-1; cur = (s8)units[si+0x0E]; max = (s8)DS:0x4DDC[idx]
 *                   (= DS:0x4DDB[type]); idx outside -1..5 is OPEN, guarded.
 *                   If max == cur: PRINT DS:0x4C1C, key wait, return.
 *                   PRINT DS:0x4C60; diff = max-cur; cur == 0 -> PRINT
 *                   DS:0x4C75 "all", else PRINT signed diff (1F3D:0053 =
 *                   207F:3BB6) + DS:0x4C79; PRINT DS:0x4C81; cost =
 *                   (s16)((s8)DS:0x4F3E[idx] * diff), PRINT signed cost;
 *                   PRINT DS:0x4CAE; nested dispatch 0x0A (credits);
 *                   PRINT DS:0x4CD3; yesno_cb (NULL = Yes) - No returns with
 *                   no state change. While diff != 0: per-point c =
 *                   (s8)DS:0x4F3E[idx] sign-extended; if (u32)c > credits
 *                   break; diff--, credits -= c, units[si+0x0E]++, UI
 *                   1631:1FDF. Then PRINT DS:0x4CEE + (repaired any ?
 *                   DS:0x4D14 : DS:0x4D4F) when diff != 0, else PRINT
 *                   DS:0x4D67; key wait. No RNG.
 *   0x18 1CD3:0D44 (file 0x18E74) hospital heal. level = (s16)(s8)
 *                   state[0x1A] (D326). level == 0: run 1431:000A(0), return
 *                   (no 1631:1FDF). price = (s32)(s16) DS:0x4F6E[level]
 *                   (word read then cwd, so sign-extended; 8 verified words
 *                   0,50,100,150,200,400,600,750, further entries OPEN). If
 *                   credits < (u32)price (UNSIGNED 32-bit compare: cmp dx /
 *                   ja / cmp ax): PRINT DS:0x4FA0 "\r" (1CD3:181E), PRINT
 *                   DS:0x4F7E "Come back when you can afford it."
 *                   (1CD3:1809), 50-frame delay + key drain (1F3D:086A), key
 *                   wait (1F3D:0259), credits += 0x19 with carry into the
 *                   high word (add/adc; the witnessed original quirk, whose
 *                   purpose is OPEN; with the verified prices the carry
 *                   never triggers), UI 1631:1FDF, return. Else
 *                   credits -= price, run 1431:000A(level), UI 1631:1FDF.
 *                   The helper is the only RNG source (transitive 1D6).
 * and the room push/pop cases (no args, no RNG):
 *   0x21 1CD3:1052 (file 0x19182) lcall 0FDC:1C9B; jmp 1CD3:17C0 (epilogue).
 *                   for i<0x7D: story_backup[i] (2A0F:3780) = story[0][i];
 *                   story[0][i] = [54B0]:02F0 template (runtime 2965:02F0 =
 *                   EXE file 0x2B570, the LOCUST record). For slot 1..7:
 *                   unit[slot]+0xC = 3 and unit[slot-1]+0xC = 3 (so all 8
 *                   slots' +0xC become 3); unit_backup[slot] (2A0F:3FE9) =
 *                   unit[slot] byte 0; unit[slot] byte 0 = 0xFF (slot 0
 *                   byte 0 untouched). room_active (2A0F:E48E) = 1.
 *   0x22 1CD3:105A (file 0x1918A) lcall 0FDC:1A26; jmp 1CD3:17C0.
 *                   for i<4: saved_primary[i] (2A0F:430E) = story[i][0x79],
 *                   saved_secondary[i] (2A0F:3FFA) = story[i][0x7A].
 *                   CLEAR (1E56:0388); PRINT DS:0x17A5 prompt; party-mech
 *                   menu 1467:0B98: list[4] zeroed, cur_story (2A0F:0068)
 *                   = 0, fill list from stored[i] (state[0x18] != 0) or
 *                   story[i][0] != 0xFF, cur_story = list[0], menu17_top =
 *                   text_y, one PRINT per candidate story string (up to the
 *                   first NUL within 0x7D) + PRINT newline, menu17_rows =
 *                   count, menu sel 0x17 = 0, sel = menu_cb(0x17) (NULL=0),
 *                   cur_story = list[sel], menu17_top = 1. Then for i<0x7D:
 *                   story_backup[i] = story[0][i]; story[0][i] =
 *                   story[cur_story][i]; story[0][0] = stored[cur_story];
 *                   the same unit +0xC/backup/0xFF loop; story[0][0x79] = 0
 *                   (C79D); story[0][0x7A] = 0xFF (C79E); room_active = 0.
 *                   The inverse restore helper 0FDC:1B41 is
 *                   bld_room_restore; the arena case 0x23 that runs it is
 *                   implemented in slice E:
 *   0x23 1CD3:1062 (file 0x19192) arena/room combat setup. P1 (always):
 *                   d55e[0] = story[0][0x7B] != 0 ? 0x92 : 0;
 *                   units[0xC] = 0; story[0][0x79] = 0; 0800:48B7(0,0)
 *                   (ONE raw RNG draw at entry 0800:4900; no [56A0]:3938
 *                   gate, unlike case 0x01; BLD_UI_0800_48B7);
 *                   cursor_x = 0x0A2B; cursor_y = 0x8057;
 *                   stream_01f6 = 0x02A0; stream_01f8 = 0x27E8 (Reko prints
 *                   the segment as 2FE8); 0800:1732(0)
 *                   (BLD_UI_0800_1732); 11B8:137F (ONE raw RNG draw stored
 *                   & 3 at arena_render_10 = [54EA]:0010;
 *                   BLD_UI_11B8_137F, sprite writes OPEN); 0FDC:0629(8)
 *                   (BLD_UI_0FDC_0629 arg1 8 = 0FDC:07F7 -> 0D49(0x81,0) +
 *                   183B:000A(2); variable RNG OPEN); marker clear i<0x40
 *                   when (d457[i] & 0x7E) == 0x7C && d497[i] == 0x8A:
 *                   d4d7/d497/d457[i] = 0.
 *                   P2: w014a == 0 -> state[0x28] = 1 (D334).
 *                   D32F (state[0x23]) == 0 (normal path): 11B8:1441
 *                   (BLD_UI_11B8_1441; draws 0/5/10/7 raw RNG bytes for
 *                   arena_render_10 0/1/2/3 - value 2 is 4+6, value 3
 *                   loops bx=4,12,20,28,36,44,52 - then writes sprite
 *                   ids (recorded in arena_stage_*)),
 *                   0FDC:1B41 (bld_room_restore), cursor_x = 0x0A39,
 *                   cursor_y = 0x805D.
 *                   Else (escape path): cursor_x = 0x0970; cursor_y =
 *                   pos_4036[0], or pos_4036[4] (403E entry 0) when pos_406a[0] == 0
 *                   (staged [56BC]:4036/403E and [56BE]:406A; the runtime
 *                   identities are OPEN); units[i*0x11] = unit_backup[i]
 *                   for i=1..7 (slot 0 byte 0 untouched); story copy
 *                   matrix: flag = all stored[0..3] == 0xFF; for i=1..3
 *                   while !flag and stored[i] == 0xFF: story[1..3][0] =
 *                   stored[1..3], story[i] = story_backup,
 *                   story[i][0] = stored[0], flag = 1; if still !flag:
 *                   story[0] = story_backup and story[i][0] = stored[i]
 *                   for i<4. Then 207F:104E(0x89) (BLD_UI_207F_104E), the
 *                   3x3 grid: each nonzero arena_grid[row][col] calls
 *                   0800:2DA8(v, 3*row+col) (BLD_UI_0800_2DA8 arg1
 *                   (s16)(s8)v, arg2 cell). The verified state subset
 *                   runs: w0150 = 0x55 (0x21 and state[0x3A] = 1 when
 *                   v == 0x0E, else state[0x3A] = 0); when w014c == 0,
 *                   for i<8: one raw draw d, D398 = (d&7)<<4 |
 *                   cell_lookup[d&7], D394/D390 = x_table[cell],
 *                   D396/D392 = y_table[cell], 4024/4056 = the same x/y,
 *                   397C = 0xFF, 40AA = 0x10, D399 = 1; a signed v > 0x0A
 *                   then clears D399 and 4056/4024. The surrounding
 *                   graphics/presentation body is OPEN. Then 207F:1DA8
 *                   (BLD_UI_207F_1DA8), 1543:0C72(0) (BLD_UI_1543_0C72),
 *                   stored[i] = 0xFF, story[i][0x7A] = 0xFF,
 *                   story[i][0x79] = 0xFF for i<4, units[i*0x11+0xC] = 8
 *                   for i<8.
 *                   Both paths: room_active ([56C6]:E48E) = 0.
 * and the heavy cases:
 *   0x29 1CD3:140D (file 0x1953D) combat equip / HP clamp.
 *                   n = (s16)(s8)state[0x0E] (D31A). If the raw byte != 0:
 *                   for i = 0..n (inclusive; none when n < 0): arg = 0x0D,
 *                   for i != 0 arg -= 207F:0BC0() & 1 (one raw draw each),
 *                   then 0FDC:15E6(arg) (see bld_disp_equip: count <= 1
 *                   writes C61F = arg; more is the interactive weapon swap
 *                   through menu_cb(4)). Draws = n for n >= 1. If the raw
 *                   byte == 0: CLEAR (1E56:0388); PRINT DS:0x4D8A; PRINT
 *                   weapon name DS:0x2ED8 + 0x11*(s8)C61F; PRINT DS:0x4DA4;
 *                   yesno_cb (0800:1A13(1), NULL = Yes) -> Yes writes
 *                   C61F = 0x0D. No RNG in the prompt. Then the heal loop
 *                   for every occupied slot 0..7: one raw draw;
 *                   cap = (s16)((s8)C615 * ((draw & 1) + 6)) (signed 16-bit
 *                   imul); hp = (s16)(s8)C623; if hp > cap (signed) C623 =
 *                   (u8)cap (a downward clamp, 8-bit truncating store).
 *                   Draws = occupied count.
 *   0x01 1CD3:0027 (file 0x18157) enter building / arena prep.
 *                   d55e[0] = 0; if state[2] (D30E) != 0: d55e[0] = 0x92,
 *                   template = WASP (0x36D), and CHAMELEON (0x4E4) when
 *                   state[2] == 2; else LOCUST (0x2F0). All are static
 *                   [54B0] records at runtime 2965 (files 0x2B570/0x2B5ED/
 *                   0x2B764): copy all 0x7D bytes into story[0]. units[0xC]
 *                   (C620) = 0; story[0][0x79] (C79D) = 0. When
 *                   [56A0]:3938 == 0 (BldLink.scripted mirror; no link = 0):
 *                   0800:48B7(0,0), which draws exactly one raw RNG
 *                   (0800:4900) - modelled, plus BLD_UI_0800_48B7. Then
 *                   cursor_y ([56A2]:A44D) = 0xC04F; [56A4]:01F6 = 0x0280;
 *                   [56A4]:01F8 = 0x27E8 (runtime 0x2965); cursor_x
 *                   ([56A6]:A44B) = 0xC3C. Render loop: while (unsigned)
 *                   cursor_x < 0xC40: 0800:1732(0) (BLD_UI_0800_1732), six
 *                   inner passes (0800:240B, 207F:1314(cursor_y,cursor_x),
 *                   207F:18EF, 0800:051B, 1F3D:06C3, and 1F3D:0006(3) when
 *                   (s16)[56AA]:3FF4 > 8), then cursor_x++. The verified
 *                   direct bodies are RNG-free; the passes are counted in
 *                   render_passes (4 outer x 6 = 24; presentation pixels
 *                   OPEN). A final 0800:1732(0) (BLD_UI_0800_1732; AL ->
 *                   [56A8]:409A, OPEN) and the 0FDC:0629((s8)state[0])
 *                   scene request (BLD_UI_0FDC_0629; body OPEN) end the case.
 *   0x0C 1CD3:0AEA (file 0x18C1A) lcall 0FDC:17B9 (file 0xC979; only
 *                   caller). Building talk / NPC list. i = first index 0..7
 *                   with map4602[i] == state[0x0D] (D319), else 8
 *                   (duplicates resolve first). CLEAR (1E56:0388);
 *                   count = 0; for j<8 with pos_rec[j].b9 (D399) != 0:
 *                   last_g = (pos_rec[j].b8 (D398) >> 4) & 7 (the local is
 *                   overwritten for EVERY active slot, so it ends as the
 *                   group of the LAST active slot, not the matched i);
 *                   if last_g == i: flags[j] = 1, count++. count == 0:
 *                   PRINT DS:0x16DE "Nobody here seems interested in
 *                   talking to you.", key wait, return. PRINT DS:0x170E
 *                   "You look around and see:\r"; for flagged j PRINT
 *                   npc_name[j] + newline DS:0x4FA0; PRINT DS:0x1728
 *                   "Done"; menu14_rows ([54A0]:01D6, menu 0x14 record +6)
 *                   = count + 1; sel = menu_cb(0x14) (NULL = 0);
 *                   menu_sel[0x14] = sel. sel == count: return. Special:
 *                   if state[0x2D] (D339) != 0 && last_g == 7 && sel == 0
 *                   && flags[0]: state[0x2E] (D33A) = 1, pos_rec[0].b9 = 0,
 *                   return (no clear/key wait). Else state[0x2E] = 0;
 *                   CLEAR; if state[0x04] (D310, world map active) != 0:
 *                   exactly ONE raw RNG draw (207F:0BC0, & 7, no
 *                   rejection), PRINT DS:0x4E5E[(draw&7)*4] bump line,
 *                   key wait, return. Else PRINT DS:0x172D; PRINT
 *                   DS:0x4E32[((s16)(s8)D319)*4] activity line (16 entries;
 *                   outside 0..15 is OPEN, NULL payload); PRINT DS:0x1761;
 *                   for flagged j: sel--; if sel >= 0 continue; else k =
 *                   pos_rec[j].b8 & 7, PRINT bldg_name[k] + DS:0x178F ".",
 *                   key wait, break.
 *   0x1E 1CD3:0ED2 (file 0x19002) lcall 11B8:104E party generation. The
 *                   prefix/generation is implemented (ASM 104E..136D, EXE
 *                   file 0xDFCE): cursor A44B=0x0A69/A44D=0x805E; record 1
 *                   (C625) = old D456 with D456 incremented; C626=0x0C,
 *                   C627=0x09, C628=0x08, C629..C62E = DS:1E7A[0..5]
 *                   (file 0x3C02A, 01 03 02 04 04 01), C630=7, C631=8,
 *                   C632/C633/C635=0, C634=0x78 (record +0xA is not
 *                   written); D563 (D55E+5) = 0; slot = first i<4 with
 *                   D452[i]==0xFF else 4; COMMANDO template 2965:0x467
 *                   (file 0x2B6E7) copied to story[slot], story[slot][0]=FF,
 *                   [0x79]=1, D452[slot]=0x43 (slot 4 writes D456=0x43),
 *                   D55E[slot]=0x92; D390[i].x/y = 4024/4056[i]; story[4..7]
 *                   byte 0 = FF; units[8..15] byte 0 = FF; 24-word arrays
 *                   393C=0/406A=0/4036=FFFF/4004=FFFF; 4074=4072=1,
 *                   3999=3998=0; then 3 base draws (xbase, ybase,
 *                   bound=(RNG&3)+0xA) and per generated unit 8..bound-1:
 *                   unit/story staging + 6 record draws, 0800:19DD 2D6 into
 *                   C615 with C623=10*C615, and one %8 draw into C61F.
 *                   Tail: UI request BLD_UI_183B_000A (arg1 0xFFFF,
 *                   push 0xFFFF; lcall 183B:000A) stays OPEN with no RNG.
 *   0x2D 1CD3:15DD (file 0x1970D) renderer/sound/wait transition: w4fbc
 *                   ([56CE]:4FBC) = 0, UI request BLD_UI_1CD3_2D (arg1 0;
 *                   the chain loads ENDMECH.CMP / STARLEAG.ICN, palette,
 *                   blits, sound 0800:28CC(2), delay 1F3D:086A, key wait
 *                   1F3D:0259, 207F:1FBE, 0800:4CAC(1), clear 1E56:0388;
 *                   body OPEN), w4fbc = 1. No RNG, no story/unit writes.
 * Case 0 and > 0x2F return (the original's case-1 table bounds); every other
 * case is a documented no-op here (remaining bodies are later slices).
 * Unit field reads/writes with a signed bD31A*0x11 index outside the 16
 * stored records are guarded (the original accesses adjacent memory
 * unchecked: OPEN). Returns 0 (immediate) always. */
int bld_dispatch_state(void *ctx, u8 case_id, BldState *st);

/* Blocking nested F5 case 0x0C (talk) handoff for the interactive loop.
 * When st->blocking_ui is set and the walk is resumable, the dispatcher
 * returns wait to the interpreter; the loop reads talk_wait (0 none,
 * 1 key wait, 2 menu 0x14), renders/drives that wait with real keys, and
 * calls bld_talk_continue(result) (result = confirmed menu row, or 0 for
 * a dismissed key wait). bld_talk_continue may stage another wait or
 * complete the talk; the interpreter then resumes past the F5. */
#define BLD_TALK_WAIT_NONE   0u
#define BLD_TALK_WAIT_KEY    1u
#define BLD_TALK_WAIT_MENU14 2u
int bld_talk_wait_kind(const BldState *st);
void bld_talk_continue(BldState *st, int result);

/* Blocking nested F5 stock buy/sell (cases 0x07/0x08) handoff. When
 * blocking_ui && resumable_active, bld_dispatch_state starts the same
 * prompts/guards, stages menu 7 (stock picker) as BLD_STOCK_WAIT_MENU7 and
 * returns wait; the loop renders/drives menu 7 and calls
 * bld_stock_continue_menu(result). That either ends the trade (sell stock
 * not owned, wait NONE) or stages BLD_STOCK_WAIT_NUMBER for the 1543:0CDE
 * editor. The loop feeds each raw key to bld_stock_number_key(); it returns
 * 1 when Enter accepts and the transaction/state writes complete (wait
 * NONE), 0 while editing (digits/backspace/ESC/ignored keys). Legacy
 * synchronous callers (blocking_ui == 0) keep the menu_cb/number_cb path. */
#define BLD_STOCK_WAIT_NONE   0u
#define BLD_STOCK_WAIT_MENU7  1u
#define BLD_STOCK_WAIT_NUMBER 2u
int bld_stock_wait_kind(const BldState *st);
void bld_stock_continue_menu(BldState *st, int sel);
int bld_stock_number_key(BldState *st, int key);

/* Blocking nested F5 0x2C ammo purchase (11B8:1762) handoff. In
 * blocking_ui && resumable_active mode the dispatcher returns wait and
 * stages: MENU17 (1467:0B98 party-mech picker menu 0x17, candidates printed
 * with the story name lines), NUMBER (1543:0CDE quantity per ammo-using
 * weapon) or KEY (1F3D:0259 full/over-capacity/out-of-money/no-ammo/damaged
 * messages). The loop drives menu17, feeds raw numeric keys, and dismisses
 * key waits; each continuation advances the same weapon loop and stages the
 * next wait or NONE to resume the BLD script. Legacy callers keep the
 * synchronous internal-editor/key_read path. */
#define BLD_AMMO_WAIT_NONE   0u
#define BLD_AMMO_WAIT_MENU17 1u
#define BLD_AMMO_WAIT_NUMBER 2u
#define BLD_AMMO_WAIT_KEY    3u
int bld_ammo_wait_kind(const BldState *st);
void bld_ammo_continue_menu(BldState *st, int sel);
int bld_ammo_number_key(BldState *st, int key);
void bld_ammo_key_dismiss(BldState *st);

/* Stage the four [56CA]/[56CC] source words read by dispatcher case 0x2B
 * (only entry 0 is read: x [56CA]:4572, y [56CC]:45A4, w4 [56CA]:4564,
 * w6 [56CC]:4596). The tables' full identity/length beyond entry 0 is OPEN
 * (they are map position tables shared with 0800 code); NULL is a no-op. */
void bld_pos_src_set(BldState *st, u16 x, u16 y, u16 w4, u16 w6);

/* 4014/4024 (and 4046/4056) are one memory image each: 4024 = 4014+0x10.
 * BldState keeps the two views in separate fields (see BLD_POS_4024_X), so
 * these helpers copy between them at a boundary where the original has a
 * single array. to_4014 == 0: pos_save_x/y <- pos_4014/4046[8..15] (the
 * 0FDC:0D70 read of 4024/4056). to_4014 != 0: pos_4014/4046[8..15] <-
 * pos_save_x/y (the 183B:141A restore of 4024/4056). NULL is a no-op. */
void bld_pos_4024_sync(BldState *st, int to_4014);

/* Stage the BLD file index fn0FDC_0008 receives in [bp+6] after its
 * [5460]:4602 slot map (valid indexes 0..25; 0x14 = ENTRANCE.BLD). A negative
 * index stores BLD_ENTRY_INDEX_NONE (unset). The outer 0FDC:0008 cleanup uses
 * it only for its 0x14 conditional; NULL is a no-op. */
void bld_set_entry_index(BldState *st, int index);

/* Outer 0FDC:0008 post-interpreter cleanup, state part (0FDC:017A..01BB).
 * The caller owns the unconditional window sequence verified at
 * 0FDC:015D..0179 (1E56:0281(4), 1E56:0388, 1E56:0281(3)); this function
 * records the 0800:4CAC(1) request (0FDC:017A..0185: outer_ui_id =
 * BLD_UI_0800_4CAC, outer_ui_arg = 1) and runs the conditional state subset
 * at 0FDC:0186..01BB: only when entry_index == 0x14 and state[0x36] (D342)
 * != 0:
 *   for i < 8: d118[i][0] = 0            (0FDC:019D; bx = i << 4, ONE byte)
 *   135D:0004 state prefix (file 0xE9D4, verified bytes):
 *     for i < 4: story_saved_3248[i] = story[i][0]; story[i][0] = 0xFF
 *     for i < 8: units[i*0x11 + 0xC] = 0
 *     cursor_x = 0xC06 ([54FE]:A44B); cursor_y = 0xC07E ([5500]:A44D)
 * The rest of 135D:0004 is OPEN and not run: 207F:00D1(0x1B0,0x2FE8),
 * 0800:28CC(2), the 0x240-byte 0xD0 fill at [5502]:0x564, 0800:2DA8(4,0x0E),
 * the [5504]:0x9F3 marker clear, [5506]:4FBC=1, the 1F3D blits, 135D:0AB6,
 * the unit +0xC = 8 tail and the recursive 0FDC:0008(0x17). */
void bld_outer_cleanup(BldState *st);

/* Verified 207F:3BB6 (16-bit) / 207F:3BD2 (32-bit) integer formatter.
 * Writes a NUL-terminated string to out (cap > 0) and returns its length.
 * base 10 is SIGNED (16-bit sign-extends via cwd; 32-bit tests the high
 * word) with a '-' prefix and no zero padding; other bases 2..36 convert
 * UNSIGNED with digits 0-9 then A-Z (original `cmp al,39h; jbe; add
 * al,27h`). value carries the original bit pattern. INT16_MIN/INT32_MIN are
 * handled without UB (magnitude in unsigned arithmetic). Returns 0 with
 * out[0]='\0' for NULL/out-of-range base or a cap too small for the text +
 * NUL (the original would overflow the caller buffer). */
size_t bld_format_num16(char *out, size_t cap, u16 value, unsigned base);
size_t bld_format_num32(char *out, size_t cap, u32 value, unsigned base);

/* HARNESS: FNV-1a/32 fingerprint (same construction as r2_fnv/s_fnv). */
u32 bld_fnv(const u8 *d, size_t n);

/* HARNESS: opcode mnemonic for trace lines (NULL when not 0xE4-0xFF). */
const char *bld_op_name(u8 op);

#endif /* BTECH_BLD_H */
