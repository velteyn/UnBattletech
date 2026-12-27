/* BattleTech CHI C recreation — world map (.MTP) parser + BLD entry tables.
 * See world.h for the verified field layout and original references. */
#include "world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "map_window.h"

/* The 26 BLD names in DS:0x4EC2 table order (EXE file 0x3F072; strings at
 * DS:0x478A..0x48B2 = file 0x3E93A..0x3EA62). Embedded so the table works
 * without original/ present; selftest cross-checks it against the EXE. */
static const char *const s_bld_names[WORLD_BLD_COUNT] = {
    "TRAINING.BLD", "CITADEL.BLD", "COMSTAR.BLD", "WEAPON.BLD",
    "ARMOR.BLD",    "REPAIR.BLD",  "BARRACKS.BLD", "LOUNGE.BLD",
    "GARAGE.BLD",   "HOSPITAL.BLD", "ARENA.BLD",   "PARTY.BLD",
    "CLOTHES.BLD",  "JAIL.BLD",    "MAYOR.BLD",   "WEAPON2.BLD",
    "THEATER.BLD",  "FROB.BLD",    "VIEWDISK.BLD", "BARRACK2.BLD",
    "ENTRANCE.BLD", "HUT.BLD",     "ENDMECH.BLD", "INSTRUCT.BLD",
    "FINDIT.BLD",   "WINSCENE.BLD"
};

static u16 rd16(const u8 *p)
{
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

const char *world_bld_name(int index)
{
    if (index < 0 || index >= WORLD_BLD_COUNT)
        return NULL;
    return s_bld_names[index];
}

int world_bld_name_index(const char *name)
{
    char norm[32];
    size_t n = 0;
    int k;
    if (!name || !name[0])
        return -1;
    /* Normalize to upper case and append ".BLD" when absent. */
    while (name[n] && n < sizeof norm - 5) {
        char c = name[n];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        norm[n] = c;
        n++;
    }
    if (name[n] != '\0')
        return -1;   /* too long */
    if (!(n >= 4 && norm[n - 4] == '.' && norm[n - 3] == 'B' &&
          norm[n - 2] == 'L' && norm[n - 1] == 'D')) {
        norm[n++] = '.';
        norm[n++] = 'B';
        norm[n++] = 'L';
        norm[n++] = 'D';
    }
    norm[n] = '\0';
    for (k = 0; k < WORLD_BLD_COUNT; k++) {
        if (strcmp(norm, s_bld_names[k]) == 0)
            return k;
    }
    return -1;
}

int world_map_parse(const u8 *data, size_t len, WorldMap *out)
{
    size_t need, i;
    if (!data || !out)
        return 0;
    memset(out, 0, sizeof *out);
    if (len < WORLD_MTP_HEADER)
        return 0;
    if (data[3] == 0 || data[4] == 0)
        return 0;
    need = WORLD_MTP_HEADER + (size_t)data[3] * (size_t)data[4];
    if (len < need)
        return 0;
    memcpy(out->header, data, 3);
    out->width = data[3];
    out->height = data[4];
    memcpy(out->npc_names, data + 0x05, 0x80);
    memcpy(out->building_names, data + 0x85, 0x100);
    for (i = 0; i < 16; i++) {
        out->building_x[i] = rd16(data + 0x185 + i * 2);
        out->building_y[i] = rd16(data + 0x1A5 + i * 2);
        out->alt_x[i] = rd16(data + 0x1C5 + i * 2);
        out->alt_y[i] = rd16(data + 0x1E5 + i * 2);
    }
    memcpy(out->slot_map, data + 0x205, WORLD_SLOT_MAP_BYTES);
    memcpy(out->tail8, data + 0x215, 8);
    out->tile_count = (size_t)out->width * (size_t)out->height;
    out->raw_tiles = (u8 *)malloc(out->tile_count);
    out->tiles = (u8 *)malloc(out->tile_count);
    if (!out->tiles || !out->raw_tiles) {
        free(out->tiles);
        free(out->raw_tiles);
        out->tiles = NULL;
        out->raw_tiles = NULL;
        out->tile_count = 0;
        return 0;
    }
    for (i = 0; i < out->tile_count; i++) {
        out->raw_tiles[i] = data[WORLD_MTP_HEADER + i];
        out->tiles[i] = (u8)((data[WORLD_MTP_HEADER + i] & 0x7Fu) >> 1);
    }
    out->tile_cap = out->tile_count;
    return 1;
}

int world_map_apply_raw(WorldMap *m, const u8 *data, size_t len)
{
    size_t count, i;
    u8 *nraw = NULL, *ntiles = NULL;
    int grow;
    if (!m || !data || len < WORLD_MTP_HEADER)
        return 0;
    if (data[3] == 0 || data[4] == 0)
        return 0;
    count = (size_t)data[3] * (size_t)data[4];
    if (len < WORLD_MTP_HEADER + count)
        return 0;
    grow = count > m->tile_cap;
    if (grow) {
        nraw = (u8 *)malloc(count);
        ntiles = (u8 *)malloc(count);
        if (!nraw || !ntiles) {
            free(nraw);
            free(ntiles);
            return 0;
        }
    }
    memcpy(m->header, data, 3);
    m->width = data[3];
    m->height = data[4];
    memcpy(m->npc_names, data + 0x05, 0x80);
    memcpy(m->building_names, data + 0x85, 0x100);
    for (i = 0; i < 16; i++) {
        m->building_x[i] = rd16(data + 0x185 + i * 2);
        m->building_y[i] = rd16(data + 0x1A5 + i * 2);
        m->alt_x[i] = rd16(data + 0x1C5 + i * 2);
        m->alt_y[i] = rd16(data + 0x1E5 + i * 2);
    }
    memcpy(m->slot_map, data + 0x205, WORLD_SLOT_MAP_BYTES);
    memcpy(m->tail8, data + 0x215, 8);
    if (grow) {
        free(m->raw_tiles);
        free(m->tiles);
        m->raw_tiles = nraw;
        m->tiles = ntiles;
        m->tile_cap = count;
    }
    for (i = 0; i < count; i++) {
        m->raw_tiles[i] = data[WORLD_MTP_HEADER + i];
        m->tiles[i] = (u8)((data[WORLD_MTP_HEADER + i] & 0x7Fu) >> 1);
    }
    m->tile_count = count;
    return 1;
}

void world_map_free(WorldMap *m)
{
    if (!m)
        return;
    free(m->tiles);
    free(m->raw_tiles);
    memset(m, 0, sizeof *m);
}

int world_tile_at(const WorldMap *m, int x, int y)
{
    if (!m || !m->tiles || x < 0 || y < 0 || x >= (int)m->width ||
        y >= (int)m->height)
        return -1;
    return m->tiles[(size_t)y * m->width + (size_t)x];
}

int world_slot_active(const WorldMap *m, int slot)
{
    if (!m || slot < 0 || slot >= 16)
        return 0;
    return m->building_x[slot] != 0 || m->building_y[slot] != 0;
}

const char *world_building_name(const WorldMap *m, int slot)
{
    if (!m || slot < 0 || slot * WORLD_BUILDING_NAME_LEN >= 0x100)
        return "";
    /* Fixed 16-byte field, NUL-terminated in every shipped map (the
     * original prints it with 1E56:03F5, which stops at the NUL). */
    return (const char *)m->building_names + slot * WORLD_BUILDING_NAME_LEN;
}

int world_bld_index_for_slot(const WorldMap *m, int slot)
{
    int idx;
    if (slot < 0)
        return -1;
    if (slot != 0x12 && slot < 0x16) {
        /* Original reads [0x5460]:0x4602[slot] unchecked; the table is 16
         * bytes, so slots 16/17/19/20/21 read adjacent memory there. */
        if (!m || slot >= WORLD_SLOT_MAP_BYTES)
            return -1;
        idx = m->slot_map[slot];
    } else {
        idx = slot;
    }
    if (idx < 0 || idx >= WORLD_BLD_COUNT)
        return -1;
    return idx;
}

const char *world_bld_for_slot(const WorldMap *m, int slot)
{
    int idx = world_bld_index_for_slot(m, slot);
    return idx < 0 ? NULL : world_bld_name(idx);
}

int world_check_building_trigger(const WorldMap *m, s16 unit_x, s16 unit_y,
                                 int *slot_out)
{
    int slot;
    u16 ux = (u16)unit_x;
    u16 uy = (u16)unit_y;
    if (!m)
        return 0;
    /* fn0800_1C12: slots 0..0xB; Y exact, then X exact / X-1 / X+1. All
     * comparisons are 16-bit word compares in the original. */
    for (slot = 0; slot < WORLD_BUILDING_SLOTS; slot++) {
        u16 tx = m->building_x[slot];
        u16 ty = m->building_y[slot];
        if (uy != ty)
            continue;
        if (tx == ux || tx == (u16)(ux - 1) || tx == (u16)(ux + 1)) {
            if (slot_out)
                *slot_out = slot;
            return 1;
        }
    }
    return 0;
}

void world_trigger_reset(WorldTrigger *t)
{
    if (!t)
        return;
    t->latch_d55c = 0;
    t->slot = -1;
}

int world_trigger_step(WorldTrigger *t, const WorldMap *m,
                       s16 unit_x, s16 unit_y)
{
    int slot = -1;
    if (!t)
        return -1;
    /* [D55C] != 0 skips the prompt entirely (set on match, cleared by the
     * game before a new attempt). */
    if (t->latch_d55c != 0)
        return -1;
    if (!world_check_building_trigger(m, unit_x, unit_y, &slot))
        return -1;
    t->latch_d55c = 1;
    t->slot = slot;
    return slot;
}

int world_trigger_unit(WorldTrigger *t, const WorldMap *m,
                       const WorldUnit *unit)
{
    if (!t || !unit || unit->active == 0)
        return -1;
    return world_trigger_step(t, m, (s16)unit->x, (s16)unit->y);
}

int world_check_building_trigger_exact(const WorldMap *m, s16 unit_x,
                                       s16 unit_y, int *slot_out)
{
    int slot;
    u16 ux = (u16)unit_x;
    u16 uy = (u16)unit_y;
    if (!m)
        return 0;
    /* fn0800_1C12 first loop: exact word compares for both axes. */
    for (slot = 0; slot < WORLD_BUILDING_SLOTS; slot++) {
        if (m->building_y[slot] != uy)
            continue;
        if (m->building_x[slot] != ux)
            continue;
        if (slot_out)
            *slot_out = slot;
        return 1;
    }
    return 0;
}

/* ---- M2.4 traversal rules ---------------------------------------------- */

int world_passable(u8 prop, u16 gate)
{
    return prop < gate;
}

u8 world_tile_prop(const u8 *seg, size_t seg_len, u16 idx)
{
    if (!seg)
        return 0;
    return map_window_prop(seg, seg_len, idx);
}

int world_cursor_tile_x(u16 cursor_x)
{
    return (int)((cursor_x & 0x7Fu) >> 1);
}

int world_cursor_tile_y(u16 cursor_y)
{
    return (int)((cursor_y & 0x7Fu) >> 1);
}

u16 world_deep_mask(int dx, int dy, u16 cursor_x, u16 cursor_y)
{
    u16 mask = 0;
    u16 nx = (u16)(cursor_x & 0x0Fu);
    u16 ny = (u16)(cursor_y & 0x0Fu);
    /* 1C12 orders the tests: up, down, left, right (bits 8,4,2,1). */
    if (dy < 0 && ny == 0x00)
        mask |= 8;
    if (dy > 0 && ny == 0x0F)
        mask |= 4;
    if (dx < 0 && nx == 0x00)
        mask |= 2;
    if (dx > 0 && nx == 0x0F)
        mask |= 1;
    return mask;
}

int world_deep_slot(u16 mask)
{
    /* DS:0x4A0, file 0x3A650: 00 05 03 00 07 08 06 00 01 02 00 00 00 00 00 00 */
    static const u8 s_dir[16] = {
        0, 5, 3, 0, 7, 8, 6, 0, 1, 2, 0, 0, 0, 0, 0, 0
    };
    return (int)s_dir[mask & 0x0Fu];
}

int world_deep_water(const u8 *seg, size_t seg_len, u16 cursor_x,
                     u16 cursor_y, int dx, int dy)
{
    u16 mask = world_deep_mask(dx, dy, cursor_x, cursor_y);
    u16 off;
    int slot;
    if (mask == 0 || !seg)
        return 0;
    slot = world_deep_slot(mask);
    /* 1DE9:07A4+slot (the 13D9 block-code table), NOT the property window. */
    off = (u16)(0x7A4 + slot);
    if ((size_t)off >= seg_len)
        return 0;
    return seg[off] == 0x0F;
}

/* Arithmetic shift right by 1 (the original's `sar cx,1`). */
static int world_sar1(int v)
{
    int q = v / 2;
    if (v < 0 && (v & 1) != 0)
        q--;
    return q;
}

u16 world_step_prop_index(int form_dx, int form_dy, int dx, int dy,
                          u16 cursor_x, u16 cursor_y)
{
    int xw = form_dx + dx + 0x1A;
    int yw = form_dy + dy + 0x0C;
    int row = yw >> 1;             /* DS:0x48C word = (yw>>1)*0x18 */
    int col = world_sar1(xw - 0x0D);
    u16 idx = (u16)(row * 0x18 + col);
    if ((xw & 1) == 0 && (cursor_x & 1) != 0)
        idx = (u16)(idx + 1);
    if ((yw & 1) != 0 && (cursor_y & 1) != 0)
        idx = (u16)(idx + 0x18);
    return idx;
}

int world_step_blocked(const u8 *seg, size_t seg_len, u16 cursor_x,
                       u16 cursor_y, int form_dx, int form_dy, int dx,
                       int dy, u16 gate, u8 *prop_out)
{
    MapWindowBase w = map_window_base_calc(cursor_x, cursor_y);
    u16 rel = world_step_prop_index(form_dx, form_dy, dx, dy,
                                    cursor_x, cursor_y);
    u8 prop = world_tile_prop(seg, seg_len, (u16)(w.base + rel));
    if (prop_out)
        *prop_out = prop;
    return !world_passable(prop, gate);
}

int world_formation_delta(int story, int k, int *dx, int *dy)
{
    /* 183B:000A formation deltas, file 0x3DBC6 (DS:0x3A16):
     * party X {0,0,0,1,-1,1,-1,1}, Y {0,-1,1,0,0,-1,1,1};
     * story X {0,0,3,-3}, Y {-2,4,1,1}. */
    static const s8 s_party_x[8] = { 0, 0, 0, 1, -1, 1, -1, 1 };
    static const s8 s_party_y[8] = { 0, -1, 1, 0, 0, -1, 1, 1 };
    static const s8 s_story_x[4] = { 0, 0, 3, -3 };
    static const s8 s_story_y[4] = { -2, 4, 1, 1 };
    if (k < 0)
        return 0;
    if (story) {
        if (k >= 4)
            return 0;
        if (dx) *dx = s_story_x[k];
        if (dy) *dy = s_story_y[k];
    } else {
        if (k >= 8)
            return 0;
        if (dx) *dx = s_party_x[k];
        if (dy) *dy = s_party_y[k];
    }
    return 1;
}

const char *world_direction_label(u16 key)
{
    /* DS:0x160 keys -> DS:0x1AA far pointers -> segment 0x36DB strings.
     * The strings carry a leading CR (0x0D) and are printed with 03F5. */
    static const u16 s_keys[8] = {
        0xFFB8, 0xFFB7, 0xFFB3, 0xFFAF, 0xFFB0, 0xFFB1, 0xFFB5, 0xFFB9
    };
    static const char *const s_label[8] = {
        "\rNorth", "\rNortheast", "\rEast", "\rSoutheast",
        "\rSouth", "\rSouthwest", "\rWest", "\rNorthwest"
    };
    int i;
    for (i = 0; i < 8; i++)
        if (s_keys[i] == key)
            return s_label[i];
    return NULL;
}

/* ---- HARNESS data-file access (not ported behavior) ---- */

static char s_repo_root[1024];

void world_set_repo_root(const char *dir)
{
    if (!dir) {
        s_repo_root[0] = '\0';
        return;
    }
    snprintf(s_repo_root, sizeof s_repo_root, "%s", dir);
}

static FILE *world_open(const char *rel)
{
    char path[2048];
    FILE *f = NULL;
    if (s_repo_root[0]) {
        int n = snprintf(path, sizeof path, "%s/%s", s_repo_root, rel);
        if (n > 0 && (size_t)n < sizeof path)
            f = fopen(path, "rb");
        if (f)
            return f;
    }
    f = fopen(rel, "rb");
    if (f)
        return f;
    snprintf(path, sizeof path, "../%s", rel);
    return fopen(path, "rb");
}

int world_read_file(const char *rel, u8 *buf, size_t cap, size_t *len)
{
    FILE *f;
    size_t n;
    int extra;
    if (!rel || !buf || cap == 0 || !len)
        return 0;
    f = world_open(rel);
    if (!f)
        return 0;
    n = fread(buf, 1, cap, f);
    extra = fgetc(f);
    fclose(f);
    if (extra != EOF)
        return 0;   /* file larger than cap */
    *len = n;
    return 1;
}

int world_write_file(const char *rel, const void *data, size_t len)
{
    char path[2048];
    FILE *f;
    int absolute;
    if (!rel || !rel[0] || (!data && len != 0))
        return 0;
    absolute = (rel[0] == '/') || (rel[0] == '\\') ||
               (rel[1] == ':');
    f = NULL;
    if (!absolute && s_repo_root[0]) {
        int n = snprintf(path, sizeof path, "%s/%s", s_repo_root, rel);
        if (n > 0 && (size_t)n < sizeof path)
            f = fopen(path, "wb");
        if (f)
            return fwrite(data, 1, len, f) == len && fclose(f) == 0;
    }
    if (absolute || !s_repo_root[0]) {
        f = fopen(rel, "wb");
        if (f)
            return fwrite(data, 1, len, f) == len && fclose(f) == 0;
    }
    if (!absolute) {
        int n = snprintf(path, sizeof path, "../%s", rel);
        if (n > 0 && (size_t)n < sizeof path)
            f = fopen(path, "wb");
        if (f)
            return fwrite(data, 1, len, f) == len && fclose(f) == 0;
    }
    return 0;
}

int world_map_load(const char *rel, WorldMap *out)
{
    FILE *f;
    u8 *buf;
    long sz;
    size_t n;
    int ok;
    if (!rel || !out)
        return 0;
    f = world_open(rel);
    if (!f)
        return 0;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return 0;
    }
    sz = ftell(f);
    if (sz <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return 0;
    }
    buf = (u8 *)malloc((size_t)sz);
    if (!buf) {
        fclose(f);
        return 0;
    }
    n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    ok = n == (size_t)sz && world_map_parse(buf, n, out);
    free(buf);
    return ok;
}
