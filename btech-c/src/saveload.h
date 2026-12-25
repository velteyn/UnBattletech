/* BattleTech CHI C recreation - live save/load session (M1.4).
 *
 * Original: 0800:32B3 (load) / 0800:35D3 (save); the raw container lives in
 * savegame.c/.h. This module maps the saved memory image [0x2A0F]:C614..D557
 * (+ cursor footer) onto the C split state (GameState / BldState) and back.
 *
 * MAPPED body fields (body index = DS offset - 0xC614):
 *   C614..C723  16 x 0x11 unit/pilot records -> BldState.units
 *   C724..CB0B  8 x 0x7D story slots        -> BldState.room.story
 *   CB0C..D30B  2048 B visibility           -> OPAQUE (raw kept; no C field)
 *   D30C..D40B  256 B state block           -> BldState.state and the
 *                GameState aliases (D310 econ_gate, D320..D323 timer_d/e/f +
 *                econ_cycle, D329 timer_c, D330 rng_mask, D335 cooldown_a,
 *                D33F/D340 allowance threshold, D343..D345 timer_b chain,
 *                D346 starmap_flag; D35B outtake frequency = state[0x4F],
 *                copied to menu 0x26 selection by loop after load)
 *   D390..D44F  8 x 0x1A saved-position rows -> BldState.pos_rec (+0 x, +2 y,
 *                +4 w4, +6 w6, +8 b8, +9 b9; the rest of each row stays raw)
 *   D450/D451   training/milestone       -> BldState.training_complete/milestone
 *   D452..D455  stored party            -> BldState.room.stored
 *   D456        unit-id counter         -> BldState.unit_id_counter
 *   D457..D496  marker ids              -> BldState.d457
 *   D497..D4D6  marker packed high bits -> BldState.d497
 *   D4D7..D516  marker X low 7 bits     -> BldState.d4d7
 *   D517..D556  marker Y low 7 bits     -> BldState.d517
 *   D557        marker index low byte  -> BldState.d557 (high byte D558 is
 *                outside the body and stays untouched)
 *   footer 0xF45/0xF47 cursor X/Y      -> GameState.cursor_x/y and
 *                BldState.cursor_x/y (A44B/A44D)
 *
 * OPAQUE / preserved raw for save-back (never interpreted):
 *   - the 2048-byte visibility block, which also contains BldState.d118
 *     ([545C]:D118, segment identity vs the save segment unverified) and
 *     BldState.d138 ([538A]:D138, role OPEN) - both stay raw;
 *   - the unmodelled tail of every D390 row (+0xA..+0x19);
 *   - every body byte not listed above (none: the list above plus the
 *     visibility block covers the whole body).
 *
 * NOT in the container (the original keeps them in memory across a load):
 *   RNG state 0x4FC0, ticker shadow / credit-text scratch (0x3092:D374 and
 *   the 0x12 buffer), [014A]/[014C]/[0150], D55E party bytes, 0x4024/0x4056
 *   saved positions, 0x397C/0x40AA, menu selections, text cursor, D118/D55E
 *   segments beyond D557, the 051B position arrays (4004/4036/4072), the
 *   MTP-derived name tables and map4602. saveload_apply therefore never
 *   touches the RNG, and re-stages only the 051B party record 0 from the
 *   saved cursor for the O15 -> loop hand-off (HARNESS: 0800:051B re-derives
 *   the real arrays every frame).
 *
 * MAP: the save has no map id. The original boot path runs 0800:2DA8(4,1)
 * (MAP1) before the load menu, so a loaded game continues on MAP1; all six
 * shipped saves have cursors inside MAP1's 64x64 tile grid. OPEN if a save
 * from another map exists.
 */
#ifndef BTECH_SAVELOAD_H
#define BTECH_SAVELOAD_H

#include <stddef.h>

#include "bld.h"
#include "savegame.h"
#include "state.h"

#define SAVELOAD_SLOTS    6       /* load-menu rows 0..5 = Game1..Game6 */
#define SAVELOAD_PATH_CAP 128

/* Retained load session: the raw container is kept so a later capture can
 * preserve every unmapped byte for save-back. */
typedef struct {
    SaveGame sg;
    int valid;                   /* a save was loaded in this session */
    int slot;                    /* 0..5, or -1 for an explicit path */
    char path[SAVELOAD_PATH_CAP];
} SaveLoadSession;

/* Path search for load-menu slot `index` (0..SAVELOAD_SLOTS-1). Candidate
 * `which` is tried in this order:
 *   0 original/saves/GAME<N>   1 original/saves/Game<N>
 *   2 GAME<N>                 3 Game<N>
 * (the shipped data uses upper case; the original DOS name is "Game<N>",
 * patched from DS:0154 "Game0" + row + '1'). world_read_file resolves each
 * against --workdir, the CWD and ../, so the search is case-exact on Linux.
 * saveload_candidate returns 1 while a candidate exists, 0 at the end.
 * saveload_find_slot returns 1 and writes the first readable candidate. */
int saveload_candidate(int slot, int which, char *out, size_t cap);
int saveload_find_slot(int slot, char *out, size_t cap);

/* 0800:32B3 load. saveload_load_slot resolves the slot path and models the
 * full menu routine: the original opens INFOCOM.CMP first and retries
 * forever through the 2913 disk service when it is missing; C treats a
 * missing INFOCOM.CMP as a failed load (menu stays, no fake load) -
 * documented HARNESS boundary. saveload_load_path is the container-level
 * read: it validates the save (version 0x0C, exact 0xF49 length), applies
 * it and retains the raw body in the session. Any failure leaves *gs, *bs
 * and the retained session untouched (the menu stays; the original prints
 * DS:0601 + key wait and then continues to 51E0 with the pre-load state -
 * exact invalid-save UI is U-SAVE-4 OPEN). Returns 1 on success. */
int saveload_load_slot(int slot, GameState *gs, BldState *bs);
int saveload_load_path(const char *rel, GameState *gs, BldState *bs);

/* Detailed result of the 0800:32B3 load-menu slot path (M5.3a). The
 * original distinguishes a missing GameN (clears window, prints DS:0x640 +
 * DS:0x154 GameN + DS:0x658, key wait -> tail), an invalid container
 * (DS:0x601 + key wait), and a missing INFOCOM.CMP (2913 disk-swap retry;
 * C HARNESS keeps the menu open as before). saveload_load_slot keeps its
 * exact 1/0 contract and is implemented over this status call. */
typedef enum {
    SAVELOAD_LOAD_OK = 0,
    SAVELOAD_LOAD_NO_FILE = 1,    /* no GameN candidate readable */
    SAVELOAD_LOAD_NO_INFOCOM = 2, /* INFOCOM.CMP absent: HARNESS menu stays */
    SAVELOAD_LOAD_BAD_SAVE = 3    /* read/parse/version/apply failure */
} SaveLoadStatus;
SaveLoadStatus saveload_load_slot_status(int slot, GameState *gs,
                                         BldState *bs);
/* HARNESS test override for the 32B3 load slot path (NULL clears): when set,
 * saveload_load_slot_status uses this explicit path instead of the slot
 * candidate search (slot/session bookkeeping still records the menu slot).
 * Used by the M5.3a error/invalid-save UI tests without touching shipped
 * saves; normal code leaves it unset. */
void saveload_set_load_override(const char *path);

/* Apply one parsed container to the live state: the mapped body fields
 * above, the GameState aliases, the verified post-load fix-ups
 * (D55E[i] = story[i][0] != 'L' ? 0x92 : 0, 409A[i] = 396C[i] = 0,
 * 01F6/01F8 = 0x0270/0x2FE8 for i<4, [53EC]:374A = 0, [53D0]:0xFC = 1
 * (0x0B when D310 != 0), :0x64 = 0 (0xC when D33E != 0)) and the 051B
 * party-record-0 staging from the cursor. Never writes the RNG.
 * Returns 1 on success, 0 for NULL arguments. */
int saveload_apply(const SaveGame *sg, GameState *gs, BldState *bs);

/* 0800:35D3 save subset: capture the live state into a container. Starts
 * from the retained raw body when a save is loaded in this session (so
 * unmapped bytes survive), else from a zero body + version 0x0C. Mapped
 * fields are overlaid from BldState and the GameState aliases (credits,
 * holdings, cursor, state-block bytes). Does not touch the retained
 * session. Returns 1 on success, 0 for NULL. saveload_capture_base uses an
 * explicit base image instead of the session (NULL = zero body); the data
 * and no-data tests use it to prove unknown-byte preservation. */
int saveload_capture(SaveGame *out, const GameState *gs, const BldState *bs);
int saveload_capture_base(SaveGame *out, const SaveGame *base,
                          const GameState *gs, const BldState *bs);

/* Write a container to `path` (caller resolves the path; the data selftest
 * uses it for load -> save identity). 1 on success. */
int saveload_write_path(const char *path, const SaveGame *sg);

/* M5.3a 0800:35D3 save-menu slot path. The original patches DS:0x158
 * "Game0" -> "Game<N>" (DS:0x154) and opens/creates that 8.3 name on the
 * current drive (no overwrite confirmation; existing files are opened
 * write-only without truncation, new files are created via INT 21h AH=3Ch).
 * C resolves the slot target as:
 *   1. an explicit HARNESS override path (saveload_set_save_override; a
 *      printf-style "%d" is filled with slot+1) when set;
 *   2. the first existing load candidate (saveload_find_slot) so a loaded
 *      slot overwrites the same file name case-insensitively on Linux;
 *   3. the exact original name "Game<N>" (slot 0 -> Game1 .. slot 5 -> Game6).
 * saveload_save_slot_path writes that string without touching the filesystem.
 * saveload_save_slot additionally captures nothing itself: it serializes sg
 * and writes via saveload_write_path for an override path, else through
 * world_write_file (resolved under --workdir for relative paths) so real
 * play writes inside the selected game-data root. `path_out` (optional)
 * receives the resolved path even when the write fails. Returns 1 on
 * success, 0 on invalid arguments/path/serialization/write failure. */
void saveload_set_save_override(const char *path);
int saveload_save_slot_path(int slot, char *out, size_t cap);
int saveload_save_slot(int slot, const SaveGame *sg,
                       char *path_out, size_t path_cap);

/* The retained session (NULL-safe accessor is the pointer itself; never
 * returns NULL). Reset drops the retained body. */
const SaveLoadSession *saveload_session(void);
void saveload_session_reset(void);

#endif /* BTECH_SAVELOAD_H */
