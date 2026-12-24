/* BattleTech CHI C recreation - training mission engine (0FDC:0629).
 * See mission.h for the routine map and the OPEN list.
 *
 * Every branch below cites the reko/segments/UNBTECH_0FDC.asm label
 * (l0FDC_xxxx) it transcribes.  16-bit wrap and signed compares are kept
 * explicit; the C-side array guards are marked OPEN (the original has none).
 */
#include "mission.h"

#include <stddef.h>
#include <string.h>

/* --- DS:0x1632/0x163A spawn anchor tables (file 0x3B7E2/0x3B7EA) --- */
const u8 mission_spawn_x[8] = { 0x1D, 0x37, 0x35, 0x3C, 0x3B, 0x30, 0x20, 0x1F };
const u8 mission_spawn_y[8] = { 0x0F, 0x11, 0x18, 0x21, 0x2C, 0x2E, 0x30, 0x1B };

/* DS:0x1642/0x164E per-slot display offsets (signed bytes; the original
 * reads past index 15 into adjacent data - the shipped bytes are kept). */
const s8 mission_spawn_off_x[24] = {
    0, 4, 0, 4, 0, 1, 2, 0, 1, 2, 0, 1,
    0, 0, 4, 4, 1, 1, 1, 2, 2, 2, 3, 3
};
const s8 mission_spawn_off_y[24] = {
    0, 0, 4, 4, 1, 1, 1, 2, 2, 2, 3, 3,
    0, 1, 3, 5, 10, 14, 20, 0x47, 0x69, 0x76, 0x65, 0x20
};

/* DS:0x165A fail-count armour reduction table. */
const u8 mission_fail_armor[7] = { 0, 1, 3, 5, 10, 14, 20 };

/* --- DS text strings (file = DS + 0x3A1B0) --- */
static const char s_txt_snicker[] =
    "Other cadets snicker as you leave the training center.";
static const char s_txt_gate[] =
    "Don't come back here until you complete your mission!";
static const char s_txt_corner[] =
    "You've made it to the southeast corner.  Now get back to the training "
    "center!";
static const char s_txt_no_hands[] =
    "You realize your Locust has no hands and can't pick it up.";
static const char s_txt_hands[] =
    "You use your 'Mech's hands to retrieve the rubble.";
static const char s_txt_ladder[] =
    "You quickly scramble up the boarding ladders of this 'Mech, ";
static const char s_txt_hope[] =
    "hoping that it will function when you get to the cockpit.";
static const char s_txt_switch[] = "\r\rYou flip the activation switch...";
static const char s_txt_started[] = "and the 'Mech starts up!";
static const char s_txt_refused[] = "but this 'Mech refuses to start.";

const char *mission_text(u16 ds_off)
{
    switch (ds_off) {
    case MISSION_TEXT_SNICKER:  return s_txt_snicker;
    case MISSION_TEXT_GATE:     return s_txt_gate;
    case MISSION_TEXT_CORNER:   return s_txt_corner;
    case MISSION_TEXT_NO_HANDS: return s_txt_no_hands;
    case MISSION_TEXT_HANDS:    return s_txt_hands;
    case MISSION_TEXT_LADDER:   return s_txt_ladder;
    case MISSION_TEXT_HOPE:     return s_txt_hope;
    case MISSION_TEXT_SWITCH:   return s_txt_switch;
    case MISSION_TEXT_STARTED:  return s_txt_started;
    case MISSION_TEXT_REFUSED:  return s_txt_refused;
    default:                   return NULL;
    }
}

/* --- 2965 mech template records (file 0x2B280 + offset) ---------------
 * Eight 0x7D-byte records; the DS:0x13E2 far-pointer table selects them.
 * Index order of the shipped table (11 entries):
 *   0:0x561 1:0x65B 2:0x467 3:0x2F0 4:0x36D 5:0x2F0
 *   6:0x3EA 7:0x36D 8:0x467 9:0x561 10:0x65B
 * The 0D49 reserve path indexes this table with 19DD()-2 (0..10) or
 * (RNG&3)+3 (3..6); the invasion path reads records 0x561/0x5DE directly. */
enum {
    MECH_REC_2F0 = 0, MECH_REC_36D, MECH_REC_3EA, MECH_REC_467,
    MECH_REC_4E4, MECH_REC_561, MECH_REC_5DE, MECH_REC_65B,
    MECH_REC_COUNT,
    MECH_TABLE_N = 11
};

static const u8 s_mech_records[MECH_REC_COUNT][BLD_STORY_STRIDE] = {
    { /* 0x2F0 LOCUST */
        0x4C,0x4F,0x43,0x55,0x53,0x54,0x20,0x20,0x20,0x20,0x20,0x20,0x20,
        0x20,0x20,0x00,0x14,0x04,0x08,0x08,0x08,0x0A,0x04,0x08,0x08,0x02,
        0x02,0x02,0x03,0x05,0x04,0x03,0x06,0x03,0x05,0x04,0xCF,0xCF,0x06,
        0x64,0x64,0xFF,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x08,0x00,0x18,
        0x00,0x00,0x00,0x00,0x00,0x00,0x22,0x00,0x00,0x00,0x00,0x00,0x00,
        0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x22,0x00,0x00,0x00,0x00,0x00,
        0x00,0x22,0x00,0x22,0x00,0x11,0x00,0x00,0x04,0x08,0x08,0x08,0x0A,
        0x04,0x08,0x08,0x02,0x02,0x02,0x03,0x05,0x04,0x03,0x06,0x03,0x05,
        0x04,0xCF,0xCF,0x64,0x64,0xFF,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x01,0x00,0xFF,0x00,0x00
    },
    { /* 0x36D WASP */
        0x57,0x41,0x53,0x50,0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x20,0x20,
        0x20,0x20,0x00,0x14,0x04,0x06,0x05,0x04,0x06,0x04,0x06,0x05,0x02,
        0x04,0x02,0x03,0x05,0x04,0x03,0x06,0x03,0x05,0x04,0xFF,0xFF,0x04,
        0xFF,0x32,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x06,0x06,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x22,0x22,0x22,0x00,0x00,0x00,0x00,
        0x11,0x00,0x00,0x00,0x00,0x00,0x00,0x22,0x22,0x22,0x00,0x00,0x00,
        0x00,0x1E,0x00,0x00,0x00,0x00,0x00,0x00,0x04,0x06,0x05,0x04,0x06,
        0x04,0x06,0x05,0x02,0x04,0x02,0x03,0x05,0x04,0x03,0x06,0x03,0x05,
        0x04,0xFF,0xFF,0xFF,0x32,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x01,0x00,0xFF,0x01,0x00
    },
    { /* 0x3EA STINGER */
        0x53,0x54,0x49,0x4E,0x47,0x45,0x52,0x20,0x20,0x20,0x20,0x20,0x20,
        0x20,0x20,0x00,0x14,0x04,0x06,0x05,0x04,0x06,0x04,0x06,0x05,0x02,
        0x04,0x02,0x03,0x05,0x04,0x03,0x06,0x03,0x05,0x04,0xFF,0xFF,0x04,
        0x64,0xFF,0x64,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x06,0x06,0x18,
        0x00,0x00,0x00,0x00,0x00,0x00,0x22,0x22,0x22,0x00,0x00,0x00,0x00,
        0x11,0x18,0x00,0x00,0x00,0x00,0x00,0x22,0x22,0x22,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x04,0x06,0x05,0x04,0x06,
        0x04,0x06,0x05,0x02,0x04,0x02,0x03,0x05,0x04,0x03,0x06,0x03,0x05,
        0x04,0xFF,0xFF,0x64,0xFF,0x64,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x01,0x00,0xFF,0x02,0x00
    },
    { /* 0x467 COMMANDO */
        0x43,0x4F,0x4D,0x4D,0x41,0x4E,0x44,0x4F,0x20,0x20,0x20,0x20,0x20,
        0x20,0x20,0x00,0x19,0x06,0x06,0x08,0x06,0x08,0x06,0x06,0x08,0x03,
        0x04,0x03,0x04,0x06,0x06,0x03,0x08,0x04,0x06,0x06,0xFF,0xFF,0x06,
        0xFF,0x19,0x0F,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x06,0x00,0x11,
        0x00,0x00,0x00,0x00,0x00,0x00,0x22,0x22,0x00,0x00,0x00,0x00,0x00,
        0x1F,0x00,0x00,0x00,0x00,0x00,0x00,0x22,0x22,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x20,0x00,0x00,0x06,0x06,0x08,0x06,0x08,
        0x06,0x06,0x08,0x03,0x04,0x03,0x04,0x06,0x06,0x03,0x08,0x04,0x06,
        0x06,0xFF,0xFF,0xFF,0x19,0x0F,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x01,0x00,0xFF,0x03,0x00
    },
    { /* 0x4E4 CHAMELEON */
        0x43,0x48,0x41,0x4D,0x45,0x4C,0x45,0x4F,0x4E,0x20,0x20,0x20,0x20,
        0x20,0x20,0x00,0x32,0x0A,0x0A,0x0C,0x09,0x10,0x0A,0x0A,0x0C,0x02,
        0x03,0x02,0x00,0x00,0x00,0x01,0x01,0x00,0x00,0x00,0xFF,0xFF,0x00,
        0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x64,0x64,0x00,0x06,0x06,0x11,
        0x00,0x00,0x00,0x00,0x00,0x00,0x10,0x10,0x22,0x22,0x22,0x00,0x00,
        0x12,0x11,0x00,0x00,0x00,0x00,0x00,0x10,0x10,0x22,0x22,0x22,0x00,
        0x00,0x22,0x22,0x22,0x22,0x18,0x18,0x00,0x0A,0x0A,0x0C,0x09,0x10,
        0x0A,0x0A,0x0C,0x02,0x03,0x02,0x00,0x00,0x00,0x01,0x01,0x00,0x00,
        0x00,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x64,0x64,0x00,
        0x00,0x00,0x00,0x01,0x00,0xFF,0xC8,0x00
    },
    { /* 0x561 JENNER */
        0x4A,0x45,0x4E,0x4E,0x45,0x52,0x20,0x20,0x20,0x20,0x20,0x20,0x20,
        0x20,0x20,0x00,0x23,0x04,0x08,0x06,0x07,0x0A,0x04,0x08,0x06,0x04,
        0x03,0x04,0x06,0x08,0x08,0x03,0x0B,0x06,0x08,0x08,0xCF,0xCF,0x0A,
        0xFF,0xFF,0xFF,0xFF,0x19,0x00,0x00,0x00,0x00,0x00,0x07,0x05,0x11,
        0x11,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x11,0x11,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x1F,0x00,0x00,0x04,0x08,0x06,0x07,0x0A,
        0x04,0x08,0x06,0x04,0x03,0x04,0x06,0x08,0x08,0x03,0x0B,0x06,0x08,
        0x08,0xCF,0xCF,0xFF,0xFF,0xFF,0xFF,0x19,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x01,0x00,0xFF,0x09,0x00
    },
    { /* 0x5DE spectator */
        0x73,0x70,0x65,0x63,0x74,0x61,0x74,0x6F,0x72,0x00,0x20,0x20,0x20,
        0x20,0x20,0x00,0x14,0x00,0x00,0x00,0x01,0x01,0x00,0x00,0x00,0x01,
        0x01,0x01,0x00,0x01,0x00,0x01,0x01,0x00,0x01,0x00,0xCF,0xCF,0x06,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x18,
        0x00,0x00,0x00,0x00,0x00,0x00,0x22,0x00,0x00,0x00,0x00,0x00,0x00,
        0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x22,0x00,0x00,0x00,0x00,0x00,
        0x00,0x22,0x00,0x22,0x00,0x11,0x00,0x00,0x04,0x08,0x08,0x08,0x0A,
        0x04,0x08,0x08,0x02,0x02,0x02,0x03,0x05,0x04,0x03,0x06,0x03,0x05,
        0x04,0xCF,0xCF,0x64,0x64,0xFF,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x01,0x00,0xFF,0x00,0x00
    },
    { /* 0x65B URBANMECH */
        0x55,0x52,0x42,0x41,0x4E,0x4D,0x45,0x43,0x48,0x20,0x20,0x20,0x20,
        0x20,0x20,0x00,0x1E,0x0A,0x08,0x0C,0x09,0x0B,0x0A,0x08,0x0C,0x04,
        0x08,0x04,0x05,0x07,0x07,0x03,0x0A,0x05,0x07,0x07,0xCF,0xCF,0x02,
        0xFF,0x14,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x02,0x02,0x10,
        0x22,0x22,0x00,0x00,0x00,0x00,0x22,0x22,0x00,0x00,0x00,0x00,0x00,
        0x16,0x22,0x22,0x00,0x00,0x00,0x00,0x22,0x22,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x0A,0x08,0x0C,0x09,0x0B,
        0x0A,0x08,0x0C,0x04,0x08,0x04,0x05,0x07,0x07,0x03,0x0A,0x05,0x07,
        0x07,0xCF,0xCF,0xFF,0x14,0xFF,0xFF,0x19,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x01,0x00,0xFF,0x06,0x00
    }
};

/* DS:0x13E2 far-pointer indices into s_mech_records (11 entries). */
static const u8 s_mech_table[MECH_TABLE_N] = {
    MECH_REC_561, MECH_REC_65B, MECH_REC_467, MECH_REC_2F0,
    MECH_REC_36D, MECH_REC_2F0, MECH_REC_3EA, MECH_REC_36D,
    MECH_REC_467, MECH_REC_561, MECH_REC_65B
};

/* DS:0x140E bytes behind the pointer table (indexed by the same 19DD-2 /
 * RNG&3+3 index; only 0..10 are read by 0D49). */
static const u8 s_mech_140e[MECH_TABLE_N] = {
    0x00, 0x00, 0x92, 0x00, 0x92, 0x00, 0x92, 0x92, 0x92, 0x00, 0x00
};

const u8 *mission_mech_template(unsigned table_index)
{
    if (table_index >= MECH_TABLE_N)
        return NULL;
    return s_mech_records[s_mech_table[table_index]];
}

u8 mission_mech_140e(unsigned table_index)
{
    return table_index < MECH_TABLE_N ? s_mech_140e[table_index] : 0u;
}

/* --- small accessors ------------------------------------------------- */

static u8 mission_rng_internal(Mission *m)
{
    m->rng_draws++;
    return m->host.rng ? m->host.rng(m->host.ctx) : 0u;
}

u8 mission_rng(Mission *m)
{
    return mission_rng_internal(m);
}

unsigned mission_roll_19f3(Mission *m)
{
    u16 v;
    do {
        v = (u16)(mission_rng_internal(m) & 7u);
    } while (v > 5u);
    return (unsigned)(v + 1u);
}

unsigned mission_roll_19dd(Mission *m)
{
    unsigned a = mission_roll_19f3(m);
    unsigned b = mission_roll_19f3(m);
    return a + b;
}

static u8 *mission_story(Mission *m, unsigned slot)
{
    if (slot >= MISSION_STORY_CAP)
        return NULL;                 /* OPEN: original has no guard */
    return m->bld->room.story[slot];
}

static u8 *mission_unit(Mission *m, unsigned slot)
{
    if (slot >= MISSION_UNIT_CAP)
        return NULL;                 /* OPEN: original has no guard */
    return m->bld->units + (size_t)slot * BLD_UNIT_STRIDE;
}

static u8 mission_world_get(const Mission *m, u16 off)
{
    return m->world ? m->world[off] : 0u;
}

static void mission_world_set(Mission *m, u16 off, u8 v)
{
    if (m->world)
        m->world[off] = v;
}

static void mission_398e_set(Mission *m, u16 v)
{
    if (m->host.set_398e)
        m->host.set_398e(m->host.ctx, v);
    else
        m->bld->ui_53b0_398e = (u8)v;
}

/* --- 0FDC:134B cursor placement + refresh ----------------------------- */
void mission_place_cursor(Mission *m)
{
    BldState *bs;
    if (!m || !m->bld)
        return;
    bs = m->bld;
    if (bs->units[0x0C] != 8u) {          /* cmp byte es:[C620],8 */
        bs->cursor_x = bs->pos_4004[0];   /* [5484]:4004 */
        bs->cursor_y = (u16)(bs->pos_4036[0] + 2u); /* [5486]:4036 + 2 */
        if (bs->cursor_y & 0x80u)         /* test byte [A44D],80h */
            bs->cursor_y = (u16)(bs->cursor_y + 0xF80u);
    } else {
        bs->cursor_x = bs->pos_4004[4];   /* [5484]:400C = 4004+8 */
        bs->cursor_y = bs->pos_4036[4];   /* [5486]:403E = 4036+8 */
    }
    if (m->host.draw) {
        m->host.draw(m->host.ctx, MISSION_DRAW_1314);
        m->host.draw(m->host.ctx, MISSION_DRAW_18EF);
        m->host.draw(m->host.ctx, MISSION_DRAW_051B);
        m->host.draw(m->host.ctx, MISSION_DRAW_06C3);
    }
}

/* --- 0FDC:0D49 spawn staging ----------------------------------------- */
void mission_spawn(Mission *m, int a, int b)
{
    BldState *bs;
    u16 xbase, ybase;
    int i, j;
    unsigned unit_idx;
    unsigned count;
    int tmpl = MECH_REC_2F0;   /* [bp-4]/[bp-2] default 2F0:27E8 */

    if (!m || !m->bld)
        return;
    bs = m->bld;

    m->pos_3994 = 0u;                    /* es:[5482]:3994 = 0 */
    m->mech_140e = 0u;                   /* [bp-6] = 0 */
    for (i = 0; i < 8; i++) {             /* 0D70: aD390/aD392 = 4024/4056 */
        bs->pos_rec[i].x = bs->pos_save_x[i];
        bs->pos_rec[i].y = bs->pos_save_y[i];
    }
    for (i = 0; i < 4; i++)               /* 0DAF: story[4..7][0] = FF */
        bs->room.story[4 + i][0] = 0xFFu;
    for (i = 8; i < 16; i++)              /* 0DCF: unit[8..15][0] = FF */
        bs->units[(size_t)i * BLD_UNIT_STRIDE] = 0xFFu;
    for (i = 0; i < MISSION_POS_CAP; i++) { /* 0DEF: 24 position slots */
        bs->pos_393c[i] = 0u;
        bs->pos_406a[i] = 0u;
        bs->pos_4036[i] = 0xFFFFu;
        bs->pos_4004[i] = 0xFFFFu;
    }
    if ((u16)b < 0x80u)                   /* 0E26 */
        bs->pos_406a[0] = 1u;
    else
        bs->pos_406a[4] = 1u; /* 4072 entry 0 */

    if (((u16)a & 0x80u) != 0u) {         /* 0E45: reserve setup path */
        /* 0E4E: x = (RNG&3)+0xA10; if (RNG&1) x = (RNG&3)+0xA28;
         * y = (RNG&3)+0x806F. */
        xbase = (u16)((mission_rng_internal(m) & 3u) + 0xA10u);
        if ((mission_rng_internal(m) & 1u) != 0u)
            xbase = (u16)((mission_rng_internal(m) & 3u) + 0xA28u);
        ybase = (u16)((mission_rng_internal(m) & 3u) + 0x806Fu);
        if (bs->room.room_active != 0u) { /* 0E73: any stored D452 == FF */
            for (i = 0; i < 4; i++) {
                if (bs->room.stored[i] == 0xFFu)
                    a = 2;
            }
        }
        /* 0EAF: [bp-8] = 19DD() - 2; room-active rerolls with RNG&3+3. */
        {
            int idx = (int)mission_roll_19dd(m) - 2;
            if (bs->room.room_active != 0u)
                idx = (int)(mission_rng_internal(m) & 3u) + 3;
            if (idx < 0)
                idx = 0;                 /* OPEN: 19DD is 2..12 -> 0..10 */
            if (idx >= (int)MECH_TABLE_N)
                idx = (int)MECH_TABLE_N - 1;
            m->mech_index = (u16)idx;
            m->mech_140e = s_mech_140e[idx];     /* [bp-6] */
            tmpl = s_mech_table[idx];            /* [bp-4]/[bp-2] */
        }
    } else {
        /* 0EF5 */
        xbase = (u16)((mission_rng_internal(m) & 7u) + 0xC65u);
        ybase = (u16)((mission_rng_internal(m) & 7u) + 0xC059u);
        if (((u16)b & 0x80u) != 0u) {     /* 0F17 */
            xbase = 0xD10u;
            ybase = 0x7024u;
        }
        if (bs->state[0x00] == 2u)        /* 0F21: D30C[0] == 2 -> tired */
            xbase = 0xC72u;
    }

    count = 8u;                          /* [bp-0Ch] */
    a = (int)((u16)a & 0x7Fu);
    if (bs->invasion_3772 != 0u)          /* 0F32: forced 4 */
        a = 4;

    /* First group: i < a. */
    for (i = 0; i < a; i++) {
        u8 *st = mission_story(m, 4u + (unsigned)i);
        u8 *un = mission_unit(m, count);
        /* 11E1 runs before the 0x7D-byte template copy. */
        if (un) {
            un[0x00] = 0u;
            un[0x0C] = (u8)(i + 4);
        }
        for (j = 0; j < BLD_STORY_STRIDE; j++) {
            u8 v;
            if (bs->invasion_3772 != 0u)
                v = s_mech_records[MECH_REC_561][j]; /* [548E]:0561 */
            else
                v = s_mech_records[tmpl][j];
            if (st)
                st[j] = v;
            if (bs->room.room_active != 0u && i != 0) {
                u8 *st5 = mission_story(m, 5u);
                if (st5)
                    st5[j] = s_mech_records[MECH_REC_5DE][j]; /* [5490]:05DE */
            }
        }
        if (bs->invasion_3772 != 0u)      /* 0FC6: D30F = 0 */
            bs->state[0x03] = 0u;
        if ((s8)bs->state[0x03] > 6)      /* 0FDC clamp */
            bs->state[0x03] = 6u;
        if (st) {
            u8 cut = mission_fail_armor[(s8)bs->state[0x03]];
            for (j = 0x11; j <= 0x1B; j++) {   /* 100D: armour 0x11..0x1B */
                if (st[j] <= cut)
                    st[j] = 0u;
                else
                    st[j] = (u8)(st[j] - cut);
            }
        }
        if ((s8)bs->state[0x03] > 4) {    /* 1049: crit slots */
            for (j = 0; j < 5; j++) {
                u16 off = (u16)((mission_rng_internal(m) & 0x1Fu) + 0x34u);
                if (st && off < BLD_STORY_STRIDE && st[off] != 0u)
                    st[off] |= 0x80u;
            }
            if ((s8)bs->state[0x03] > 5) { /* 1095: three coin flips */
                u8 c1 = (u8)(mission_rng_internal(m) & 1u);
                u8 c2 = (u8)(mission_rng_internal(m) & 1u);
                u8 c3 = (u8)(mission_rng_internal(m) & 1u);
                if (st) {
                    st[0x69] = c1;      /* C98D */
                    st[0x6B] = c2;      /* C98F */
                    st[0x6A] = c3;      /* C98E */
                }
            }
        }
        /* 10EF: display arrays. */
        m->disp_d56a[i] = m->mech_140e;       /* [bp-6] */
        m->disp_40a6[i] = 0x0Cu;
        m->disp_0216[i][0] = 0x02A0u;
        m->disp_0216[i][1] = 0x2FE8u;
        m->disp_392c[i] = 6u;
        m->disp_3978[i] = 6u;
        m->disp_4082[i] = 1u;
        m->disp_401c[i] = (u16)((s16)(s8)mission_spawn_off_x[i] +
                                (s16)xbase);
        m->disp_404e[i] = (u16)((s16)(s8)mission_spawn_off_y[i] +
                                (s16)ybase);
        if (bs->room.room_active != 0u && i != 0) { /* 1188 */
            m->disp_40a7 = 0x10u;
            m->disp_d56b = 0u;
            m->disp_022a = 0x4DD8u;
            m->disp_022c = 0x3EDBu;
            m->disp_392d = 2u;
            m->disp_3979 = 2u;
            m->disp_401e = 0x0A06u;
            m->disp_4050 = 0x8066u;
        }
        count++;
    }

    /* Reserve group: b&0x7F added to the next unit index, capped 0x10. */
    if (b == 0)                          /* 1208 */
        return;
    b = (int)((u16)b & 0x7Fu);
    b = (int)((unsigned)b + count);
    if (b > 0x10)
        b = 0x10;
    unit_idx = count;
    while ((int)unit_idx < b) {           /* 122F */
        u8 *un = mission_unit(m, unit_idx);
        if (un) {
            un[0x00] = 0u;
            un[0x0C] = 8u;
        }
        m->bld->d55e[8u + unit_idx] = 0xFEu;  /* [5492]:D566 */
        m->bld->pos_40a2[unit_idx] = 0x1Cu;
        m->disp_0216[unit_idx][0] = 0x02E0u;
        m->disp_0216[unit_idx][1] = 0x2FE8u;
        m->bld->pos_3928[unit_idx] = 6u;
        m->bld->pos_3974[unit_idx] = 6u;
        m->bld->pos_407a[unit_idx] = 1u;
        m->bld->pos_4014[unit_idx] =
            (u16)((s16)(s8)mission_spawn_off_x[unit_idx] + (s16)xbase);
        m->bld->pos_4046[unit_idx] =
            (u16)((s16)(s8)mission_spawn_off_y[unit_idx] + (s16)ybase);
        if (un) {
            for (j = 0; j < 6; j++)       /* C618..C61D */
                un[4 + j] = (u8)(mission_rng_internal(m) & 1u);
            {
                unsigned s = mission_roll_19dd(m);
                un[0x01] = (u8)s;                    /* C615 */
                un[0x0F] = (u8)(10u * (unsigned)un[0x01]); /* C623 */
            }
            un[0x0B] = (u8)((s16)mission_rng_internal(m) % 14); /* C61F */
        } else {
            /* Guarded OOB: the original still consumes the same draws. */
            for (j = 0; j < 6; j++)
                (void)mission_rng_internal(m);
            (void)mission_roll_19dd(m);
            (void)mission_rng_internal(m);
        }
        unit_idx++;
    }
}

/* --- 0FDC:0629 ------------------------------------------------------ */

int mission_begin(Mission *m, const MissionHost *host, BldState *bld,
                  u8 *world, int arg)
{
    if (!m || !host || !bld)
        return 0;
    memset(m, 0, sizeof *m);
    m->host = *host;
    m->bld = bld;
    m->world = world;
    m->arg = arg;
    m->status = MISSION_RUNNING;

    switch (arg) {
    case 0:                              /* l0FDC_0650 */
        if (!world)
            return 0;                    /* OPEN guard: [5470] needed */
        m->saved_200a = (s16)(s8)mission_world_get(m, 0x200Au);
        mission_world_set(m, 0x200Au, 0u);
        m->done = 0u;
        m->ticks = 0;
        if (m->host.key_move)
            m->host.key_move(m->host.ctx, 0); /* 0800:218F(0) */
        break;
    case 1: {                            /* l0FDC_0678 */
        u16 ax, dx;
        if (!world)
            return 0;
        m->table_idx = (u16)(mission_rng_internal(m) & 7u);
        m->target_x = (u16)(s16)(s8)mission_spawn_x[m->table_idx];
        m->target_y = (u16)(s16)(s8)mission_spawn_y[m->table_idx];
        ax = (u16)((m->target_y & 0x78u) << 6);
        dx = (u16)((m->target_y & 7u) << 3);
        ax = (u16)(ax + dx);
        dx = (u16)((m->target_x & 0x78u) << 3);
        ax = (u16)(ax + dx);
        ax = (u16)(ax + (m->target_x & 7u));
        m->tile_idx = ax;
        m->saved_200a = (s16)(s8)mission_world_get(m, (u16)(0x101D + ax));
        mission_world_set(m, (u16)(0x101D + ax), 0x50u);
        if (mission_story(m, 0u) != NULL &&
            mission_story(m, 0u)[0] == 0x4Cu) { /* cmp C724,4Ch */
            if (m->host.clear_text)
                m->host.clear_text(m->host.ctx);
            if (m->host.print_ds)
                m->host.print_ds(m->host.ctx, MISSION_TEXT_SNICKER);
            if (m->host.wait_key)
                (void)m->host.wait_key(m->host.ctx);
        }
        if (m->host.key_move)
            m->host.key_move(m->host.ctx, 0);
        break;
    }
    case 2: {                            /* l0FDC_06F8 */
        int i;
        mission_spawn(m, 0, 1);
        if (mission_story(m, 4u) != NULL) {
            mission_story(m, 4u)[0x25] = 0u; /* C93D */
            mission_story(m, 4u)[0x24] = 0u; /* C93C */
            for (i = 0x27; i <= 0x30; i++)
                mission_story(m, 4u)[i] = 0u;
            mission_story(m, 4u)[0x32] = 0u; /* C94A */
            mission_story(m, 4u)[0x31] = 0u; /* C949 */
        }
        if (m->host.scene_setup)
            m->host.scene_setup(m->host.ctx, 1); /* 183B:000A(1) */
        mission_place_cursor(m);            /* 134B */
        m->done = 1u;
        break;
    }
    case 3:                              /* l0FDC_074D */
        mission_spawn(m, (int)((mission_rng_internal(m) & 3u) + 3u), 0);
        if (m->host.scene_setup)
            m->host.scene_setup(m->host.ctx, 1);
        mission_place_cursor(m);
        m->done = 1u;
        break;
    case 4:                              /* l0FDC_0765 */
        m->ui_0090 = 1u;                 /* [5472]:0090 = 1 */
        /* fall through */
    case 5:
    case 6:
    case 7: {                            /* l0FDC_0770 */
        int i;
        if (arg == 6 && (mission_rng_internal(m) & 1u) != 0u) /* 0776 */
            m->bld->invasion_3772 = 1u;
        if (arg == 7)                    /* 0790 */
            m->bld->invasion_3772 = 1u;
        if (m->bld->invasion_3772 != 0u) { /* 079B: fill 0xFF0..0xFFF */
            if (!world)
                return 0;
            for (i = 0xFF0; i < 0x1000; i++)
                mission_world_set(m, (u16)i + 0x101Du, 0x40u);
        }
        mission_spawn(m, 0, arg - 3);
        if (m->host.scene_setup)
            m->host.scene_setup(m->host.ctx, 1);
        mission_place_cursor(m);
        m->done = 1u;
        m->ui_0090 = 0u;                 /* es:[0090] = 0 */
        break;
    }
    case 8:                              /* l0FDC_07F7 */
        mission_spawn(m, 0, 0x81);
        if (m->host.scene_setup)
            m->host.scene_setup(m->host.ctx, 2);
        m->done = 1u;
        break;
    case 9: {                            /* l0FDC_0814 */
        int i;
        m->done = 0u;
        m->ticks = 0;
        mission_398e_set(m, 1u);          /* [5476]:398E = 1 */
        if (m->host.draw) {
            m->host.draw(m->host.ctx, MISSION_DRAW_1314);
            m->host.draw(m->host.ctx, MISSION_DRAW_18EF);
            m->host.draw(m->host.ctx, MISSION_DRAW_051B);
            m->host.draw(m->host.ctx, MISSION_DRAW_06C3);
        }
        for (i = 0; i < 4; i++)
            m->pick_flag[i] = 0u;
        m->picks = 0u;
        break;
    }
    default:                             /* >9: falls into the common loop */
        break;
    }
    return 1;
}

/* One pass of the common loop bodies (0FDC:09A9 / 0A0A / 0AA8) after the
 * redraw block.  Returns after the body's own jumps back to 0x089E. */
static void mission_arg_body(Mission *m)
{
    BldState *bs = m->bld;

    if (m->arg == 0) {                    /* l0FDC_09A9 */
        m->ticks++;
        if (m->host.terrain_32ae) {
            s8 t = m->host.terrain_32ae(m->host.ctx);
            if (t != 0)                  /* 09B8: sar ax,3 (arithmetic) */
                m->ticks = (s16)(m->ticks + (s16)(t >> 3));
        }
        if (bs->cursor_x < 0xC78u)
            return;
        if (bs->cursor_y < 0xC07Cu)
            return;
        if (m->done != 0u)
            return;
        m->done = 1u;
        if (m->host.clear_text)
            m->host.clear_text(m->host.ctx);
        if (m->host.print_ds)
            m->host.print_ds(m->host.ctx, MISSION_TEXT_CORNER);
        if (m->host.wait_key)
            (void)m->host.wait_key(m->host.ctx); /* 0A02 */
    } else if (m->arg == 1) {             /* l0FDC_0A0A */
        int cx = (int)((bs->cursor_x & 0x7Fu) >> 1);
        int cy = (int)((bs->cursor_y & 0x7Fu) >> 1);
        int sx = (int)(s8)mission_spawn_x[m->table_idx];
        int sy = (int)(s8)mission_spawn_y[m->table_idx];
        if (cx < sx - 1)
            return;
        if (cx > sx)
            return;
        if (cy != sy + 1)
            return;
        if (m->done != 0u)
            return;
        m->done = 1u;
        if (m->host.clear_text)
            m->host.clear_text(m->host.ctx);
        if (mission_story(m, 0u) != NULL && mission_story(m, 0u)[0] == 0x4Cu) {
            if (m->host.print_ds)
                m->host.print_ds(m->host.ctx, MISSION_TEXT_NO_HANDS);
        } else {
            if (m->host.print_ds)
                m->host.print_ds(m->host.ctx, MISSION_TEXT_HANDS);
            mission_world_set(m, (u16)(0x101D + m->tile_idx),
                              (u8)m->saved_200a);
        }
        if (m->host.draw)
            m->host.draw(m->host.ctx, MISSION_DRAW_086A);
        if (m->host.wait_key)
            (void)m->host.wait_key(m->host.ctx); /* 0A02 */
    } else if (m->arg == 9) {             /* l0FDC_0AA8 */
        u16 ax = (u16)m->ticks;
        m->ticks++;
        if (ax >= 0x50u) {               /* 50h-frame spawn */
            mission_spawn(m, 0, 0x88);
            if (m->host.scene_setup)
                m->host.scene_setup(m->host.ctx, 3);
            m->ticks = 0;
            if (bs->w014a == 0u) {
                m->invasion = 1u;
                m->done = 1u;
            }
        }
        if (bs->w014a == 0u)
            return;                     /* 0AE7: jmp 089E */
        if (bs->cursor_y != 0x702Du)
            return;
        for (m->sel = 0; m->sel < 4u; m->sel++) {
            u16 x = (u16)((m->sel << 2) + 0xD14u);
            if (x != bs->cursor_x)
                continue;
            if (m->pick_flag[m->sel] != 0u)
                continue;
            m->pick_flag[m->sel] = 1u;
            if (m->host.window)
                m->host.window(m->host.ctx, 6u);
            if (m->host.window_clear)
                m->host.window_clear(m->host.ctx);
            if (m->host.frame)
                m->host.frame(m->host.ctx, 0u);
            if (m->host.print_ds) {
                m->host.print_ds(m->host.ctx, MISSION_TEXT_LADDER);
                m->host.print_ds(m->host.ctx, MISSION_TEXT_HOPE);
            }
            if (m->host.draw)
                m->host.draw(m->host.ctx, MISSION_DRAW_086A);
            if (m->host.wait_key)
                (void)m->host.wait_key(m->host.ctx);
            if (m->host.print_ds)
                m->host.print_ds(m->host.ctx, MISSION_TEXT_SWITCH);
            {
                u16 axp = m->picks;
                m->picks++;
                if (axp == 2u) {        /* 0BC1: third pick */
                    if (m->host.action)
                        m->host.action(m->host.ctx, 0u, 0u); /* 48B7(0,0) */
                    if (m->host.window)
                        m->host.window(m->host.ctx, 6u);
                    if (m->host.print_ds)
                        m->host.print_ds(m->host.ctx, MISSION_TEXT_STARTED);
                    m->done = 1u;
                    m->invasion = 1u;
                    if (m->host.wait_key)
                        (void)m->host.wait_key(m->host.ctx); /* 0B2B */
                    return;
                }
            }
            if (m->host.unit_draw)
                m->host.unit_draw(m->host.ctx, m->sel); /* 0B0D */
            if (m->host.window)
                m->host.window(m->host.ctx, 6u);
            if (m->host.print_ds)
                m->host.print_ds(m->host.ctx, MISSION_TEXT_REFUSED);
            if (m->host.wait_key)
                (void)m->host.wait_key(m->host.ctx); /* 0B2B */
            /* 0B30: next sel */
        }
    }
}

MissionStatus mission_step(Mission *m)
{
    BldState *bs;

    if (!m || !m->bld)
        return MISSION_DONE;
    bs = m->bld;
    m->invasion = bs->invasion_3772;      /* 0883: [bp-10] = [5474]:3772 */
    if (m->arg == 8)                     /* 0894 */
        m->invasion = 1u;

    if (m->invasion == 0u) {
        /* 08A7: cursor-region gate */
        if (bs->cursor_x > 0xC3Cu &&
            bs->cursor_y >= 0xC049u && bs->cursor_y <= 0xC04Fu) {
            if (m->done != 0u) {          /* 08CA */
                m->invasion = 1u;
            } else if (m->gate_warned == 0u) { /* 08D7 */
                if (m->host.clear_text)
                    m->host.clear_text(m->host.ctx);
                if (m->host.print_ds)
                    m->host.print_ds(m->host.ctx, MISSION_TEXT_GATE);
                if (m->host.draw)
                    m->host.draw(m->host.ctx, MISSION_DRAW_086A);
                if (m->host.wait_key)
                    (void)m->host.wait_key(m->host.ctx);
                m->gate_warned = 1u;
            }
        }
        if (m->invasion == 0u) {
            /* 0904: key path / no-key path */
            m->have_key = 0u;
            if (m->host.key_ready && m->host.key_ready(m->host.ctx)) {
                int key, norm;
                m->have_key = 1u;
                key = m->host.key_read ? m->host.key_read(m->host.ctx) : -1;
                norm = m->host.key_normalize
                           ? m->host.key_normalize(m->host.ctx, key)
                           : key;
                if (m->host.key_drain)
                    m->host.key_drain(m->host.ctx);
                if (m->host.key_dispatch)
                    m->host.key_dispatch(m->host.ctx, norm);
                if (m->host.key_move)
                    m->host.key_move(m->host.ctx, norm);
            } else {
                if (m->host.wait_frame)
                    m->host.wait_frame(m->host.ctx); /* 1F3D:0006(1) */
                m->idle = (s16)(m->idle - 1);
                if (m->idle < 0)
                    m->have_key = 1u;    /* 0956 force redraw */
            }
            if (m->have_key != 0u) {      /* 0964 redraw block */
                m->idle = 0x0A;
                if (m->host.draw)
                    m->host.draw(m->host.ctx, MISSION_DRAW_240B);
                m->idle_spin = (u16)(m->idle_spin + 1u);
                if (m->idle_spin == 1u && m->host.draw)
                    m->host.draw(m->host.ctx, MISSION_DRAW_24C2);
                m->idle_spin &= 3u;
                if (m->host.draw) {
                    m->host.draw(m->host.ctx, MISSION_DRAW_18EF);
                    m->host.draw(m->host.ctx, MISSION_DRAW_051B);
                    m->host.draw(m->host.ctx, MISSION_DRAW_06C3);
                }
                mission_arg_body(m);
            }
        }
    }
    if (m->invasion != 0u) {
        mission_grade(m);
        return MISSION_DONE;
    }
    return MISSION_RUNNING;
}

void mission_grade(Mission *m)
{
    BldState *bs;
    u8 *st0;

    if (!m || !m->bld)
        return;
    bs = m->bld;
    st0 = mission_story(m, 0u);
    bs->state[0x01] = 0u;                /* 0BF2: D30D = 0 */

    switch (m->arg) {
    case 0:                              /* 0C18 */
        if (st0 && st0[0] == 0x4Cu)
            m->ticks = (s16)(m->ticks - 0x32);
        if (m->done != 0u && m->ticks < MISSION_TIMED_LIMIT)
            bs->state[0x01] = 1u;        /* 0C31: D30D = 1 */
        mission_world_set(m, 0x200Au, (u8)m->saved_200a); /* 0C37 */
        break;
    case 1:                              /* 0C45 */
        mission_world_set(m, (u16)(0x101D + m->tile_idx),
                          (u8)m->saved_200a);
        if (st0 && st0[0] != 0x4Cu)
            bs->state[0x01] = 1u;
        {
            u8 *u0 = mission_unit(m, 0u);
            if (u0) {
                s16 v = (s16)(s8)u0[0x08]; /* C61C */
                if (v < 3)
                    v++;
                u0[0x08] = (u8)v;
            }
        }
        break;
    case 2: case 3: case 4: case 5: case 6: case 7: { /* 0C80 */
        if (st0 && st0[0] != 0xFFu) {
            u16 f3992 = m->host.flag_3992 ? m->host.flag_3992(m->host.ctx)
                                         : 0u;
            if (f3992 == 0u)             /* 0C88 */
                bs->state[0x01] = 1u;
        }
        if (m->arg > 4) {               /* 0C9E */
            u8 *u0 = mission_unit(m, 0u);
            if (u0) {
                s16 v = (s16)(s8)u0[0x07]; /* C61B */
                if (v < 4)
                    v = (s16)(v + (s16)(mission_rng_internal(m) & 1u));
                u0[0x07] = (u8)v;
                v = (s16)(s8)u0[0x08];     /* C61C */
                if (v < 4)
                    v = (s16)(v + (s16)(mission_rng_internal(m) & 1u));
                u0[0x08] = (u8)v;
            }
        }
        if (bs->invasion_3772 != 0u) {   /* 0CEE */
            bs->state[0x04] = 1u;         /* D310 */
            if (st0 && st0[0] != 0xFFu)
                bs->state[0x05] = 1u;     /* D311 */
        }
        bs->invasion_3772 = 0u;          /* 0D12 */
        break;
    }
    default:                             /* arg8/9/other: no grade */
        break;
    }

    /* 0D1D epilogue */
    mission_398e_set(m, 0u);
    if (m->host.once_4594 && m->host.once_4594(m->host.ctx) != 0u) {
        u16 arg = m->host.arg_3ff8 ? m->host.arg_3ff8(m->host.ctx) : 0u;
        if (m->host.reload)
            m->host.reload(m->host.ctx, arg);
        m->reloads++;
    }
}

/* --- TRAINING.BLD routing tables ------------------------------------- */
const u16 mission_training_fail[MISSION_COUNT] = {
    0x0AB4u, 0x0C17u, 0x0C91u, 0x0DB8u, 0x0EBAu, 0x0F44u, 0x0F44u, 0x0F44u
};
const u16 mission_training_pass[MISSION_COUNT] = {
    0x0FF0u, 0x10B3u, 0x1142u, 0x1318u, 0x13E8u, 0x167Du, 0x167Du, 0x167Du
};
const u16 mission_training_brief[MISSION_COUNT] = {
    0x0229u, 0x040Eu, 0x04F3u, 0x06F1u, 0x0812u, 0x09ABu, 0x09ABu, 0x09ABu
};

MissionRoute mission_training_route(const u8 *state)
{
    MissionRoute r;
    unsigned idx;
    r.kind = MISSION_ROUTE_INVALID;
    r.target = 0u;
    r.table_index = 0u;
    if (!state)
        return r;
    idx = state[0];
    r.table_index = (u16)idx;
    if (state[0x04] != 0u) {              /* F7 04 -> 0x171F */
        r.kind = MISSION_ROUTE_RAID;
        r.target = MISSION_TRAIN_RAID;
        return r;
    }
    if (idx >= MISSION_COUNT)             /* OPEN: original reads past */
        return r;
    if (state[0x01] != 0u) {              /* F7 01 -> 0x0FDB */
        r.kind = MISSION_ROUTE_PASS;
        r.target = mission_training_pass[idx];
        return r;
    }
    r.kind = MISSION_ROUTE_FAIL;
    r.target = mission_training_fail[idx];
    return r;
}
