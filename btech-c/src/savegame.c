/* BattleTech CHI C recreation — save-game container.
 * Original: fn0800_32B3 (load) / fn0800_35D3 (save). See savegame.h for the
 * verified file layout, the body anchors and the DS offset formula. */
#include "savegame.h"

#include <string.h>

static u16 rd16le(const u8 *p)
{
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static u32 rd32le(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) |
           ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static void wr16le(u8 *p, u16 v)
{
    p[0] = (u8)(v & 0xFF);
    p[1] = (u8)(v >> 8);
}

/* Body index of a DS offset whose n-byte span must fit C614..D557. */
static int body_span(const SaveGame *sg, u16 ds_offset, size_t n, size_t *idx)
{
    size_t k;
    if (!sg || !idx || n == 0)
        return 0;
    if (ds_offset < SAVEGAME_DS_BASE)
        return 0;
    k = (size_t)(ds_offset - SAVEGAME_DS_BASE);
    if (k + n > SAVEGAME_BODY)
        return 0;
    *idx = k;
    return 1;
}

static const u8 *body_ptr(const SaveGame *sg, u16 ds_offset, size_t n)
{
    size_t idx;
    if (!body_span(sg, ds_offset, n, &idx))
        return NULL;
    return sg->body + idx;
}

int savegame_parse(const u8 *data, size_t len, SaveGame *out)
{
    SaveGame tmp;
    if (!data || !out || len != SAVEGAME_TOTAL)
        return 0;
    if (data[0] != SAVEGAME_VERSION)
        return 0;
    tmp.version = data[0];
    memcpy(tmp.body, data + 1, SAVEGAME_BODY);
    tmp.cursor_x = rd16le(data + 1 + SAVEGAME_BODY);
    tmp.cursor_y = rd16le(data + 3 + SAVEGAME_BODY);
    *out = tmp;
    return 1;
}

size_t savegame_write(const SaveGame *sg, u8 *out, size_t cap)
{
    if (!sg || !out || cap < SAVEGAME_TOTAL)
        return 0;
    out[0] = sg->version;
    memcpy(out + 1, sg->body, SAVEGAME_BODY);
    wr16le(out + 1 + SAVEGAME_BODY, sg->cursor_x);
    wr16le(out + 3 + SAVEGAME_BODY, sg->cursor_y);
    return SAVEGAME_TOTAL;
}

int savegame_byte(const SaveGame *sg, u16 ds_offset, u8 *out)
{
    size_t idx;
    if (!out || !body_span(sg, ds_offset, 1, &idx))
        return 0;
    *out = sg->body[idx];
    return 1;
}

int savegame_credits(const SaveGame *sg, u32 *out)
{
    size_t idx;
    if (!out || !body_span(sg, SAVEGAME_DS_CREDITS, 4, &idx))
        return 0;
    *out = rd32le(sg->body + idx);
    return 1;
}

int savegame_holdings(const SaveGame *sg, int which, u32 *out)
{
    size_t idx;
    if (!out || which < 0 || which >= SAVEGAME_HOLDINGS_COUNT)
        return 0;
    if (!body_span(sg, (u16)(SAVEGAME_DS_HOLDINGS + 4u * (unsigned)which),
                   4, &idx))
        return 0;
    *out = rd32le(sg->body + idx);
    return 1;
}

const u8 *savegame_unit_record(const SaveGame *sg, int unit)
{
    if (unit < 0 || unit >= SAVEGAME_UNITS)
        return NULL;
    return body_ptr(sg, (u16)(SAVEGAME_DS_UNITS +
                              (unsigned)unit * SAVEGAME_UNIT_STRIDE),
                    SAVEGAME_UNIT_STRIDE);
}

const u8 *savegame_story_slot(const SaveGame *sg, int slot)
{
    if (slot < 0 || slot >= SAVEGAME_STORY_SLOTS)
        return NULL;
    return body_ptr(sg, (u16)(SAVEGAME_DS_STORY +
                              (unsigned)slot * SAVEGAME_STORY_STRIDE),
                    SAVEGAME_STORY_STRIDE);
}

const u8 *savegame_visibility(const SaveGame *sg)
{
    return body_ptr(sg, SAVEGAME_DS_VISIBILITY, SAVEGAME_VISIBILITY_BYTES);
}

const u8 *savegame_state_block(const SaveGame *sg)
{
    return body_ptr(sg, SAVEGAME_DS_STATE, SAVEGAME_STATE_BYTES);
}

const u8 *savegame_shared_table_row(const SaveGame *sg, int row)
{
    if (row < 0 || row >= SAVEGAME_SHARED_ROWS)
        return NULL;
    return body_ptr(sg, (u16)(SAVEGAME_DS_SHARED +
                              (unsigned)row * SAVEGAME_SHARED_STRIDE),
                    SAVEGAME_SHARED_STRIDE);
}

const u8 *savegame_marker_array(const SaveGame *sg, int which)
{
    static const u16 anchors[SAVEGAME_MARKER_ARRAYS] = {
        SAVEGAME_DS_MARKER_ID, SAVEGAME_DS_MARKER_HI,
        SAVEGAME_DS_MARKER_X,  SAVEGAME_DS_MARKER_Y
    };
    if (which < 0 || which >= SAVEGAME_MARKER_ARRAYS)
        return NULL;
    return body_ptr(sg, anchors[which], SAVEGAME_MARKER_COUNT);
}
