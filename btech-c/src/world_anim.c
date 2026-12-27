/* BattleTech CHI C recreation - M2.3c world animation (1732/231D/240B/24C2).
 * Every routine below is a direct model of the verified ASM; see world_anim.h
 * for the original routines and the byte-anchored evidence. */
#include "world_anim.h"

#include <string.h>

#include "battle.h"
#include "story.h"

/* DS:0x4B0 (EXE file 0x3A660): the ten animated tile ids. */
const u8 WORLD_ANIM_TILES[WORLD_ANIM_TILE_COUNT] = {
    0x57, 0x58, 0x59, 0x5A, 0x5B, 0x69, 0x6A, 0x6B, 0x6F, 0x71
};

/* EXE file 0x2B4F0 (runtime 0x2965:0x0270): 16 streams x 8 bytes.
 * Streams 0..7 = DS:0x25A[dir] for slots 0..3 (initial 0x270 for slots
 * 0..3/0xC..0xF), streams 8..15 = DS:0x27A[dir] for slots 4..0xB (initial
 * 0x2D0).  First stream: FD 00 (marker/direction 0) then the 0,1,2,3 cycle
 * closed by FE 05 (rewind five bytes). */
const u8 WORLD_ANIM_STREAMS_BYTES[WORLD_ANIM_STREAMS]
                                [WORLD_ANIM_STREAM_LEN] = {
    { 0xFD, 0x00, 0x00, 0x01, 0x02, 0x03, 0xFE, 0x05 }, /* N  */
    { 0xFD, 0x01, 0x04, 0x05, 0x06, 0x07, 0xFE, 0x05 }, /* NE */
    { 0xFD, 0x02, 0x06, 0x07, 0x04, 0x05, 0xFE, 0x05 }, /* E  */
    { 0xFD, 0x03, 0x05, 0x06, 0x07, 0x04, 0xFE, 0x05 }, /* SE */
    { 0xFD, 0x04, 0x08, 0x09, 0x0A, 0x0B, 0xFE, 0x05 }, /* S  */
    { 0xFD, 0x05, 0x0C, 0x0D, 0x0E, 0x0F, 0xFE, 0x05 }, /* SW */
    { 0xFD, 0x06, 0x0F, 0x0C, 0x0D, 0x0E, 0xFE, 0x05 }, /* W  */
    { 0xFD, 0x07, 0x0E, 0x0F, 0x0C, 0x0D, 0xFE, 0x05 }, /* NW */
    { 0xFD, 0x00, 0x18, 0x19, 0x1A, 0x1B, 0xFE, 0x05 }, /* N  */
    { 0xFD, 0x01, 0x14, 0x15, 0x16, 0x17, 0xFE, 0x05 }, /* NE */
    { 0xFD, 0x02, 0x14, 0x15, 0x16, 0x17, 0xFE, 0x05 }, /* E  */
    { 0xFD, 0x03, 0x14, 0x15, 0x16, 0x17, 0xFE, 0x05 }, /* SE */
    { 0xFD, 0x04, 0x10, 0x11, 0x12, 0x13, 0xFE, 0x05 }, /* S  */
    { 0xFD, 0x05, 0x1C, 0x1D, 0x1E, 0x1F, 0xFE, 0x05 }, /* SW */
    { 0xFD, 0x06, 0x1C, 0x1D, 0x1E, 0x1F, 0xFE, 0x05 }, /* W  */
    { 0xFD, 0x07, 0x1C, 0x1D, 0x1E, 0x1F, 0xFE, 0x05 }  /* NW */
};

/* DS:0x160 (EXE file 0x3A310): the eight direction key words as the original
 * compares them (sign-extended key codes). */
static const u16 DIR_KEYS[8] = {
    0xFFB8, 0xFFB7, 0xFFB3, 0xFFAF, 0xFFB0, 0xFFB1, 0xFFB5, 0xFFB9
};

/* Bound for the ASM's 0xFF re-read loop (it cannot progress: it re-reads
 * the same 0xFF).  Shipped data has no 0xFF; the bound keeps the API total. */
#define WORLD_ANIM_CTRL_LIMIT 64

void world_anim_stream_init(WorldAnimStream *s, const u8 *data, size_t len)
{
    if (!s)
        return;
    s->data = data;
    s->len = data ? len : 0u;
    s->pos = 0u;
}

int world_anim_stream_next(WorldAnimStream *s, u8 *marker_396c, int *out_id)
{
    int ctrl = 0;
    if (!s || !s->data)
        return 0;
    for (;;) {
        u8 b;
        if (s->pos >= s->len)
            return 0;
        b = s->data[s->pos++];
        if (b < 0x80) {                    /* AX >= 0: sprite id */
            if (out_id)
                *out_id = (int)b;
            return 1;
        }
        if (b == 0xFD) {                  /* 0800:1776 */
            if (s->pos >= s->len)
                return 0;
            if (marker_396c)
                *marker_396c = s->data[s->pos];
            s->pos++;                     /* the count byte is consumed */
        } else if (b == 0xFE) {           /* 0800:1761 */
            u8 n;
            if (s->pos >= s->len)
                return 0;
            n = s->data[s->pos];          /* read at the pointer, no advance */
            if ((size_t)n > s->pos)
                return 0;                 /* 16-bit offset would wrap (OPEN) */
            s->pos -= (size_t)n;
        } else if (b == 0xFF) {           /* 0800:1754 */
            if (s->pos == 0u)
                return 0;
            s->pos--;
        }
        /* 0x80..0xFC: negative, no case -> loop (silently ignored). */
        if (++ctrl > WORLD_ANIM_CTRL_LIMIT)
            return 0;                     /* 0xFF at its own position loops */
    }
}

void world_anim_reset(WorldAnimState *st)
{
    int i;
    if (!st)
        return;
    memset(st, 0, sizeof *st);
    st->step_anim_timer = 0x0064u;  /* DS:0x315A image */
    st->step_anim_parity = 0u;      /* DS:0x315C image */
    for (i = 0; i < WORLD_ANIM_SLOTS; i++) {
        int stream = (i >= 4 && i <= 0x0B) ? 12 : 0;
        world_anim_stream_init(&st->stream[i],
                               WORLD_ANIM_STREAMS_BYTES[stream],
                               WORLD_ANIM_STREAM_LEN);
    }
}

const u8 *world_anim_direction_stream(int slot, int dir)
{
    int group = (slot >= 4 && slot <= 0x0B) ? 8 : 0;
    return WORLD_ANIM_STREAMS_BYTES[group + (dir & 7)];
}

int world_anim_facing_key(WorldAnimState *st, const BldState *bs, int dir)
{
    int count = 0;
    int i;
    if (!st || dir < 0 || dir > 7)
        return 0;
    /* Slots 0..3: story gate [538A]:C724[i*0x7D] != 0xFF. */
    if (bs) {
        for (i = 0; i < 4; i++) {
            int id;
            if (bs->room.story[i][0] == 0xFF)
                continue;
            if (st->marker_396c[i] != (u8)dir)
                world_anim_stream_init(&st->stream[i],
                                       WORLD_ANIM_STREAMS_BYTES[dir],
                                       WORLD_ANIM_STREAM_LEN);
            if (world_anim_stream_next(&st->stream[i], &st->marker_396c[i],
                                       &id)) {
                st->sprite_409a[i] = (u8)id;
                count++;
            }
        }
    }
    /* Slots 4..0xB: no story gate. */
    for (i = 4; i <= 0x0B; i++) {
        int id;
        if (st->marker_396c[i] != (u8)dir)
            world_anim_stream_init(&st->stream[i],
                                   WORLD_ANIM_STREAMS_BYTES[8 + dir],
                                   WORLD_ANIM_STREAM_LEN);
        if (world_anim_stream_next(&st->stream[i], &st->marker_396c[i], &id)) {
            st->sprite_409a[i] = (u8)id;
            count++;
        }
    }
    return count;
}

void world_anim_sync_party(const WorldAnimState *st, BldState *bs)
{
    int i;
    if (!st || !bs)
        return;
    for (i = 0; i < (int)BLD_RESTART_SLOTS; i++)
        bs->pos_396c[i] = st->marker_396c[i];
    for (i = 0; i < (int)BLD_SPAWN_N; i++)
        bs->pos_409a[i] = st->sprite_409a[i];
    bld_pos_409a_aliases(bs);
}

int world_anim_direction_for_key(int key)
{
    u16 k = (u16)(s16)(s8)(u8)key;
    int i;
    for (i = 0; i < 8; i++)
        if (k == DIR_KEYS[i])
            return i;
    return -1;
}

size_t world_anim_expand_0572(u8 *buf, size_t bytes)
{
    size_t i, done;
    if (!buf)
        return 0;
    done = bytes & ~(size_t)3u;   /* complete 4-byte groups */
    for (i = 0; i < done; i += 4u) {
        u8 dh = 0, dl = 0, bh = 0, bl = 0;
        int k;
        for (k = 0; k < 4; k++) {
            u8 b = buf[i + (size_t)k];
            int bit;
            for (bit = 7; bit >= 0; bit--) {
                u8 v = (u8)((b >> bit) & 1u);
                switch ((k * 8 + (7 - bit)) & 3) {
                case 0: dh = (u8)((dh << 1) | v); break;
                case 1: dl = (u8)((dl << 1) | v); break;
                case 2: bh = (u8)((bh << 1) | v); break;
                default: bl = (u8)((bl << 1) | v); break;
                }
            }
        }
        /* stosw order: bl,bh then dl,dh. */
        buf[i] = bl;
        buf[i + 1] = bh;
        buf[i + 2] = dl;
        buf[i + 3] = dh;
    }
    return done;
}

int world_anim_source_from_animate(const u8 *nibble, size_t len,
                                   u8 out[WORLD_ANIM_SRC_BYTES])
{
    if (!nibble || !out || len < WORLD_ANIM_ANIMATE_OFF + WORLD_ANIM_SRC_BYTES)
        return 0;
    memcpy(out, nibble + WORLD_ANIM_ANIMATE_OFF, WORLD_ANIM_SRC_BYTES);
    return world_anim_expand_0572(out, WORLD_ANIM_SRC_BYTES) ==
           WORLD_ANIM_SRC_BYTES;
}

void world_anim_tile_0a9f(u8 a400[4][RENDER_PLANE_BYTES], unsigned tile,
                          const u8 *src)
{
    unsigned base = (tile & 0xFFu) * WORLD_ANIM_TILE_PLANE;
    unsigned row, p;
    if (!a400 || !src)
        return;
    for (row = 0; row < 16u; row++) {
        const u8 *s = src + row * 8u;
        for (p = 0; p < 4u; p++) {
            a400[p][base + row * 2u] = s[p];
            a400[p][base + row * 2u + 1u] = s[4u + p];
        }
    }
}

int world_anim_tile_apply(const u8 *src, size_t src_len, int phase,
                          u8 a400[4][RENDER_PLANE_BYTES])
{
    int i;
    if (!src || !a400 || phase < 0 || phase >= WORLD_ANIM_PHASES)
        return 0;
    /* Bounds are an API guard (the original reads unchecked); validate all
     * ten frames before writing anything so a short buffer is a clean 0. */
    for (i = 0; i < WORLD_ANIM_TILE_COUNT; i++) {
        size_t off = (size_t)phase * WORLD_ANIM_FRAME_BYTES +
                     (size_t)i * WORLD_ANIM_TILE_STRIDE;
        if (off + WORLD_ANIM_FRAME_BYTES > src_len)
            return 0;
    }
    for (i = 0; i < WORLD_ANIM_TILE_COUNT; i++) {
        size_t off = (size_t)phase * WORLD_ANIM_FRAME_BYTES +
                     (size_t)i * WORLD_ANIM_TILE_STRIDE;
        world_anim_tile_0a9f(a400, WORLD_ANIM_TILES[i], src + off);
    }
    return 1;
}

int world_anim_tile_240b(WorldAnimState *st, const u8 *src, size_t src_len,
                         u8 a400[4][RENDER_PLANE_BYTES], int guard_3988,
                         int adapter_w4fba)
{
    if (!st)
        return 0;
    /* [53D2]:3988 != 0 -> return (before the phase advances). */
    if (guard_3988 != 0)
        return 0;
    st->w5800 = (u16)((st->w5800 + 1u) % WORLD_ANIM_PHASES);
    /* Non-EGA adapters take the 207F:28A8 CGA/Tandy path (not ported). */
    if (adapter_w4fba != 2)
        return 0;
    return world_anim_tile_apply(src, src_len, (int)st->w5800, a400);
}

/* Original addresses 4024/4056 are the same memory as 4004/4036 entries
 * 0x10..0x17 (4004 word array, 0x20 bytes past the base).  The C model
 * carries both the unified arrays and the 4014/4024 staged views; every
 * 24C2 write to the NPC slots keeps all aliases in step. */
static void world_npc_pos_store(BldState *bs, int slot, u16 x, u16 y)
{
    int unit = slot + 0x10;
    if (!bs || slot < 0 || slot >= 8)
        return;
    bs->pos_4004[unit] = x;
    bs->pos_4036[unit] = y;
    bs->pos_4014[8 + slot] = x;
    bs->pos_4046[8 + slot] = y;
    bs->pos_save_x[slot] = x;
    bs->pos_save_y[slot] = y;
}

/* 0800:24C2.  All comparisons reproduce the unsigned/signed branches of the
 * ASM exactly; see world_anim.h for the field map. */
void world_anim_npc_24c2(BldState *bs, GameState *gs, WorldAnimState *st,
                         WorldAnimMoveFn move, void *move_ctx,
                         WorldAnimRngFn rng, void *rng_ctx)
{
    u16 saved_x, saved_y;
    int slot;
    if (!bs || !gs || !st)
        return;
    saved_x = gs->cursor_x;
    saved_y = gs->cursor_y;
    for (slot = 0; slot < 8; slot++) {
        BldPosRec *r = &bs->pos_rec[slot];
        int unit = slot + 0x10;
        st->npc_visible[slot] = 0;
        if (r->b9 != 0) {
            if (story_npc_timer_tick(&r->b9,
                                    slot == 0 && bs->state[0x2D] != 0)) {
                unsigned npc = story_npc_hi_nibble(r->b8);
                world_npc_pos_store(bs, slot, bs->pos_x_table[npc],
                                    bs->pos_y_table[npc]);
            }
            continue;
        }
        gs->cursor_x = (u16)(saved_x & 0x0F70u);
        gs->cursor_y = (u16)(saved_y & 0xF070u);
        battle_coord_step(&gs->cursor_x, &gs->cursor_y, -16, 0);
        if (gs->cursor_x >= bs->pos_4004[unit])
            continue;
        gs->cursor_x = (u16)(saved_x | 0x0Fu);
        battle_coord_step(&gs->cursor_x, &gs->cursor_y, 16, 0);
        if (gs->cursor_x <= bs->pos_4004[unit])
            continue;
        if (gs->cursor_y >= bs->pos_4036[unit])
            continue;
        gs->cursor_y = (u16)(saved_y | 0x0Fu);
        battle_coord_step(&gs->cursor_x, &gs->cursor_y, 0, 16);
        if (gs->cursor_y <= bs->pos_4036[unit])
            continue;
        /* Unit is inside the cursor window: move it. */
        st->npc_visible[slot] = 1;
        gs->cursor_x = saved_x;
        gs->cursor_y = saved_y;
        {
            u16 ex = bs->pos_4004[unit];
            u16 ey = bs->pos_4036[unit];
            u16 dx = (u16)(ex - saved_x);
            u16 dy = (u16)(ey - saved_y);
            if ((s16)dx < (s16)0xFF80)
                dx = (u16)(dx + 0x80);
            if ((s16)dx > 0x80)
                dx = (u16)(dx - 0x80);
            dx = (u16)(dx + 0x1A);
            if ((s16)dy < (s16)0xF080)
                dy = (u16)(dy + 0xF80);
            if ((s16)dy > (s16)0xF80)
                dy = (u16)(dy - 0xF80);
            dy = (u16)(dy + 0x0C);
            if (move)
                (void)move(move_ctx, unit, r->w4, r->w6, (s16)dx, (s16)dy,
                           1u, &ex, &ey);
            world_npc_pos_store(bs, slot, ex, ey);
        }
        {
            unsigned face = st->facing_3920[unit];
            int id;
            if (face < 8u && st->marker_396c[unit] != (u8)face)
                world_anim_stream_init(&st->stream[unit],
                                       WORLD_ANIM_STREAMS_BYTES[8 + face],
                                       WORLD_ANIM_STREAM_LEN);
            if (world_anim_stream_next(&st->stream[unit],
                                       &st->marker_396c[unit], &id))
                st->sprite_409a[unit] = (u8)id;
        }
        if (bs->pos_4004[unit] != r->w4)
            continue;
        if (bs->pos_4036[unit] != r->w6)
            continue;
        /* Arrival: timer = RNG & 0x1F, clear position, remap facing. */
        r->b9 = (u8)((rng ? rng(rng_ctx) : 0u) & 0x1Fu);
        world_npc_pos_store(bs, slot, 0u, 0u);
        {
            u8 old = r->b8;
            u8 nd = bs->pos_cell_lookup[old & 7u];
            r->b8 = story_npc_remap(old, bs->pos_cell_lookup);
            r->w4 = bs->pos_x_table[nd];
            r->w6 = bs->pos_y_table[nd];
        }
    }
    gs->cursor_x = saved_x;
    gs->cursor_y = saved_y;
}
