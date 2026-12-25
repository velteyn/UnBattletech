/* BattleTech CHI C recreation — save-game container (0xF49 bytes).
 * Original: fn0800_32B3 (load) / fn0800_35D3 (save).
 *
 * Container (byte-verified 2026-12-19 against original/saves/GAME1..6;
 * docs/formats/memory-map.md §SAVE GAME LAYOUT):
 *   file 0x0000         1      version byte, must be 0x0C on load
 *   file 0x0001..0x0F44  0xF44  raw body [0x2A0F]:0xC614 .. 0xD557
 *     (runtime game-state segment 0x2A0F = static selector 0x2892 + load
 *      0x17D; 0x3092 is a separate staging segment / Reko pseudo label)
 *   file 0x0F45..0x0F46  2      cursor X from [0x246C]:A44B (little-endian)
 *   file 0x0F47..0x0F48  2      cursor Y from [0x246C]:A44D (little-endian)
 * There is no checksum, compression or overlay: a save is exactly the
 * memory image above plus the two cursor words.
 *
 * DS offset formula for the body (savegame_byte and the accessors):
 *   body_index  = DS_offset - SAVEGAME_DS_BASE   (0xC614)
 *   file_offset = 1 + body_index
 * e.g. DS D370 (credits) -> body 0xD5C -> file 0xD5D. */
#ifndef BTECH_SAVEGAME_H
#define BTECH_SAVEGAME_H

#include "types.h"
#include <stddef.h>

#define SAVEGAME_VERSION 0x0C
#define SAVEGAME_BODY    0x0F44
#define SAVEGAME_TOTAL   0x0F49

#define SAVEGAME_DS_BASE 0xC614u  /* [0x2A0F]:0xC614, first body byte */
#define SAVEGAME_DS_END  0xD557u  /* last body byte (inclusive) */

/* Body anchors (DS offsets; verified 2026-12-19). */
#define SAVEGAME_DS_UNITS      0xC614u  /* 16 x 0x11 unit/pilot records */
#define SAVEGAME_DS_STORY      0xC724u  /* 8 x 0x7D story slots */
#define SAVEGAME_DS_VISIBILITY 0xCB0Cu  /* 2048 B world-map visibility */
#define SAVEGAME_DS_STATE      0xD30Cu  /* 256 B BLD state block */
#define SAVEGAME_DS_ENCOUNTER  0xD330u  /* encounter mask byte */
#define SAVEGAME_DS_STARMAP  0xD346u  /* star-map flag byte */
#define SAVEGAME_DS_OUTTAKE    0xD35Bu  /* outtake frequency D35B (0..2) */
#define SAVEGAME_DS_CREDITS    0xD370u  /* C-Bills u32 (little-endian) */
#define SAVEGAME_DS_HOLDINGS   0xD374u  /* 3 x u32 (D374/D378/D37C) */
#define SAVEGAME_DS_SHARED     0xD390u  /* 8 x 0x1A shared table (row layout OPEN) */
#define SAVEGAME_DS_TRAINING   0xD450u  /* training flag byte */
#define SAVEGAME_DS_MILESTONE  0xD451u  /* milestone byte */
#define SAVEGAME_DS_PARTY      0xD452u  /* stored party */
#define SAVEGAME_DS_UNIT_ID    0xD456u  /* unit-id counter */
#define SAVEGAME_DS_MARKER_ID  0xD457u  /* 64 B marker ids */
#define SAVEGAME_DS_MARKER_HI  0xD497u  /* 64 B marker packed high bits */
#define SAVEGAME_DS_MARKER_X   0xD4D7u  /* 64 B marker X low 7 bits */
#define SAVEGAME_DS_MARKER_Y   0xD517u  /* 64 B marker Y low 7 bits */
#define SAVEGAME_DS_MARKER_IDX 0xD557u  /* marker word index low byte */

#define SAVEGAME_UNITS           16
#define SAVEGAME_UNIT_STRIDE     0x11
#define SAVEGAME_STORY_SLOTS     8
#define SAVEGAME_STORY_STRIDE    0x7D
#define SAVEGAME_VISIBILITY_BYTES 2048
#define SAVEGAME_STATE_BYTES     256
#define SAVEGAME_SHARED_ROWS     8
#define SAVEGAME_SHARED_STRIDE   0x1A
#define SAVEGAME_MARKER_ARRAYS   4
#define SAVEGAME_MARKER_COUNT    64
#define SAVEGAME_HOLDINGS_COUNT  3

/* Container image. cursor_x/cursor_y are host-order words; parse/write
 * convert to/from the little-endian file bytes. */
typedef struct {
    u8  version;              /* file byte 0 */
    u8  body[SAVEGAME_BODY];   /* file bytes 1..0xF44 */
    u16 cursor_x;             /* file 0xF45..0xF46, LE */
    u16 cursor_y;             /* file 0xF47..0xF48, LE */
} SaveGame;

/* Parse a 0xF49-byte save image. Returns 1 on success; 0 for NULL data/out,
 * len != SAVEGAME_TOTAL (truncated or oversized), or version byte != 0x0C.
 * On failure out is left untouched. */
int savegame_parse(const u8 *data, size_t len, SaveGame *out);

/* Serialize sg into out (little-endian cursor words). Returns SAVEGAME_TOTAL,
 * or 0 for NULL sg/out or cap < SAVEGAME_TOTAL. sg->version is written
 * verbatim (the original save always writes 0x0C). */
size_t savegame_write(const SaveGame *sg, u8 *out, size_t cap);

/* Raw body byte at a DS offset (bounds-checked to C614..D557). 1 on
 * success, 0 for NULL/out-of-range. */
int savegame_byte(const SaveGame *sg, u16 ds_offset, u8 *out);

/* Scalar anchors: 1 on success, 0 for NULL/out-of-range. */
int savegame_credits(const SaveGame *sg, u32 *out);             /* D370 */
int savegame_holdings(const SaveGame *sg, int which, u32 *out); /* D374+4*which */

/* Bulk anchors: pointer into sg->body (SAVEGAME_* size), or NULL for
 * NULL/out-of-range index. Marker array which: 0=id, 1=hi, 2=X, 3=Y. */
const u8 *savegame_unit_record(const SaveGame *sg, int unit);
const u8 *savegame_story_slot(const SaveGame *sg, int slot);
const u8 *savegame_visibility(const SaveGame *sg);
const u8 *savegame_state_block(const SaveGame *sg);
const u8 *savegame_shared_table_row(const SaveGame *sg, int row);
const u8 *savegame_marker_array(const SaveGame *sg, int which);

#endif /* BTECH_SAVEGAME_H */
