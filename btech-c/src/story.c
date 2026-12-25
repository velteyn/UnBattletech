/* BattleTech CHI C recreation - M4.4a story-state closure.
 * See story.h for the routine map, byte anchors and the OPEN list.
 *
 * The 1631:11AB body below transcribes reko/segments/UNBTECH_1631.asm
 * fn1631_11AB (labels l1631_11xx), fn1631_15FA and fn1631_163E.  All
 * comparisons keep the original unsigned/signed polarity; the few C array
 * guards the original does not have are marked "C guard (OPEN)".
 */
#include "story.h"

#include <stdio.h>
#include <string.h>

/* --- DS tables read by 1631:11AB (file = DS + 0x3A1B0) ---------------- */
const u8 story_crit_band_start[8] = { 0x33, 0x3A, 0x4F, 0x55, 0x53, 0x41, 0x48, 0x51 };
const u8 story_crit_band_len[8]   = { 0x07, 0x07, 0x02, 0x01, 0x02, 0x07, 0x07, 0x02 };
const u8 story_nib_lo_test[8]     = { 0x00, 0x00, 0x00, 0x08, 0x04, 0x02, 0x01, 0x00 };
const u8 story_nib_lo_clear[8]    = { 0xFF, 0xFF, 0xFF, 0xF7, 0xFB, 0xFD, 0xFE, 0x00 };
const u8 story_nib_hi_test[8]     = { 0x00, 0x00, 0x00, 0x80, 0x40, 0x20, 0x10, 0x00 };
const u8 story_nib_hi_clear[8]    = { 0xFF, 0xFF, 0xFF, 0x7F, 0xBF, 0xDF, 0xEF, 0x00 };
const char story_critical_text[] = "\rCritical!";

static u16 story_draw_raw(const StoryPropHost *host)
{
    return (host && host->draw_raw) ? host->draw_raw(host->ctx) : 0u;
}

static u16 story_roll_2d6(const StoryPropHost *host)
{
    return (host && host->roll_2d6) ? host->roll_2d6(host->ctx) : 0u;
}

static u16 story_roll_1d6(const StoryPropHost *host)
{
    return (host && host->roll_1d6) ? host->roll_1d6(host->ctx) : 0u;
}

/* 1631:15FA: count bytes in rec[off..off+len) that are nonzero and have
 * bit 7 clear.  Returns 0 for a NULL record or an empty/out-of-range span
 * (C guard; the original trusts its callers). */
static unsigned story_count15fa(const u8 *rec, unsigned off, unsigned len)
{
    unsigned i, count = 0;
    if (!rec || off >= STORY_REC_STRIDE)
        return 0;
    if (len > STORY_REC_STRIDE - off)
        len = STORY_REC_STRIDE - off;          /* C guard (OPEN) */
    for (i = 0; i < len; i++) {
        u8 v = rec[off + i];
        if (v != 0u && (v & 0x80u) == 0u)
            count++;
    }
    return count;
}

/* 1631:163E(rec+off, seg, len): if any unprotected nonzero byte exists,
 * start at (raw RNG & 3), scan cyclically and mark the first one found with
 * 0x80; returns 1 (or 0 when nothing was markable).  The original loops
 * forever when the precheck passed but no byte is markable; that cannot
 * happen at the verified call sites, and the C version stops instead. */
static unsigned story_mark163e(u8 *rec, unsigned off, unsigned len,
                               const StoryPropHost *host)
{
    unsigned idx, scanned, guard;
    if (!rec || off >= STORY_REC_STRIDE)
        return 0;
    if (len > STORY_REC_STRIDE - off)
        len = STORY_REC_STRIDE - off;          /* C guard (OPEN) */
    if (len == 0 || story_count15fa(rec, off, len) == 0)
        return 0;
    /* 1631:1663: idx = RNG & 3 with no reduction against len; the scan
     * wraps only after incrementing, so the first reads can be past the
     * band (within the record in the original). */
    idx = story_draw_raw(host) & 3u;
    guard = len + 4u;
    for (scanned = 0; scanned < guard; scanned++) {
        if (off + idx < STORY_REC_STRIDE) {
            u8 v = rec[off + idx];
            if (v != 0u && (v & 0x80u) == 0u) {
                rec[off + idx] = (u8)(v | 0x80u);
                return 1;
            }
        }
        idx++;
        if (idx >= len)
            idx = 0;
    }
    return 0;                                  /* C guard (OPEN) */
}

static void story_set_e484(const StoryPropHost *host, StoryPropResult *out)
{
    if (host && host->flag_e484) {
        *host->flag_e484 = 1u;
        out->e484_set = 1;
    }
}

/* Story property loop (1631:129E..12B2): every handler path re-enters the
 * budget test, so one 11AB call can run the same property several times
 * until [bp-0Ah] reaches 0.  The handlers return 1 to keep looping; they
 * set *budget = 0 to stop. */
#define STORY_PROP_SPIN_GUARD 4096

/* High-nibble handler (1631:1525), props 0x1C and 0x21. */
static int story_prop_high(u8 rec[STORY_REC_STRIDE], unsigned prop,
                           int *budget, const StoryPropHost *host)
{
    unsigned field = 0x24u, band = 0x33u;
    u16 r;
    u8 val;
    if (prop == 0x21u) {
        field = 0x25u;
        band = 0x41u;
    }
    if ((rec[field] & 0xF0u) == 0u) {
        if (story_mark163e(rec, band, 7, host) == 0) {
            *budget = 0;
            return 0;
        }
    }
    r = story_roll_1d6(host);
    if (r < 3u) {
        *budget -= (int)story_mark163e(rec, band, 7, host);
        return 1;
    }
    val = rec[field];
    if ((val & 0xF0u) == 0u) {
        *budget -= (int)story_mark163e(rec, band, 7, host);
        return 1;
    }
    if (r < 8u && (val & story_nib_hi_test[r]) == 0u)
        return 1;
    if (r < 8u) {
        rec[field] = (u8)(val & story_nib_hi_clear[r]);
        (*budget)--;
    }
    return 1;
}

/* Low-nibble handler (1631:1422), props 0x1E and 0x23. */
static int story_prop_low(u8 rec[STORY_REC_STRIDE], unsigned prop,
                          int *budget, const StoryPropHost *host)
{
    unsigned field = 0x24u, band = 0x4Fu;
    u16 r;
    u8 val;
    if (prop == 0x23u) {
        field = 0x25u;
        band = 0x51u;
    }
    if ((rec[field] & 0x0Fu) == 0u) {
        if (story_mark163e(rec, band, 2, host) == 0) {
            *budget = 0;
            return 0;
        }
    }
    r = story_roll_1d6(host);
    if (r < 3u) {
        *budget -= (int)story_mark163e(rec, band, 2, host);
        return 1;
    }
    val = rec[field];
    if ((val & 0x0Fu) == 0u) {
        *budget -= (int)story_mark163e(rec, band, 2, host);
        return 1;
    }
    if (r < 8u && (val & story_nib_lo_test[r]) == 0u)
        return 1;
    if (r < 8u) {
        rec[field] = (u8)(val & story_nib_lo_clear[r]);
        (*budget)--;
    }
    return 1;
}

/* 1631:14ED, props 0x1D and 0x22: first mark attempt gates, then a second
 * attempt always runs and its count is subtracted from the budget. */
static int story_prop_mid(u8 rec[STORY_REC_STRIDE], unsigned prop,
                          int *budget, const StoryPropHost *host)
{
    unsigned band = (prop == 0x22u) ? 0x48u : 0x3Au;
    if (story_mark163e(rec, band, 7, host) == 0) {
        *budget = 0;
        return 0;
    }
    *budget -= (int)story_mark163e(rec, band, 7, host);
    return 1;
}

StoryPropResult story_prop_11ab(u8 record[STORY_REC_STRIDE], unsigned prop,
                                const StoryPropHost *host)
{
    StoryPropResult out;
    int budget = 1;
    int overkill = 0;
    u16 roll;
    memset(&out, 0, sizeof out);
    if (!record)
        return out;

    /* 1631:11AB entry: story[slot*0x7D + prop] == 0 -> overkill latch. */
    if (prop < STORY_REC_STRIDE && record[prop] == 0u)
        overkill = 1;

    /* 0800:19DD 2D6 -> damage budget. */
    roll = story_roll_2d6(host);
    if ((s16)roll >= 8)
        budget = (int)((((s16)roll - 8) >> 1) + 1);
    out.budget_before = budget;

    /* DS:2E38 != 0 && budget != 0: window(4), "\rCritical!", 4586 = 1. */
    if (host && host->critical_enabled && budget != 0) {
        if (host->show_critical)
            host->show_critical(host->ctx);
        if (host->flag_4586)
            *host->flag_4586 = 1u;
        out.critical_shown = 1;
    }

    /* Overkill: mark the whole crit band, clear the actuator nibble and
     * force the budget to 0. */
    if (overkill && prop >= STORY_PROP_FIRST && prop <= STORY_PROP_LAST) {
        unsigned k = prop - STORY_PROP_FIRST;
        unsigned start = story_crit_band_start[k];
        unsigned len = story_crit_band_len[k];
        unsigned i;
        budget = 0;
        for (i = 0; i < len; i++) {
            unsigned at = start + i;
            if (at >= STORY_REC_STRIDE)
                break;                         /* C guard (OPEN) */
            if (record[at] != 0u) {
                record[at] = (u8)(record[at] | 0x80u);
                out.band_marked++;
            }
        }
        switch (prop) {
        case 0x1C: record[0x24] &= 0x0Fu; break;
        case 0x1E: record[0x24] &= 0xF0u; break;
        case 0x21: record[0x25] &= 0x0Fu; break;
        case 0x23: record[0x25] &= 0xF0u; break;
        default: break;
        }
    }
    out.overkill = overkill;
    if (budget == 0) {
        out.budget = 0;
        return out;
    }
    if (prop < STORY_PROP_FIRST || prop > STORY_PROP_LAST) {
        /* The original re-enters the budget test forever here (0x12A7 ja
         * 0x129E).  C guards by returning. */
        out.budget = (unsigned)budget;
        return out;
    }

    /* 1631:129E..12B2 budget-spending dispatch loop. */
    {
        unsigned spins = 0;
        while (budget != 0 && spins < STORY_PROP_SPIN_GUARD) {
            spins++;
            switch (prop) {
            case 0x1F: {                       /* 1631:12F6 story flags */
                u16 sub = story_roll_1d6(host);
                switch (sub) {
                case 1: case 6:                /* 1631:131C b0058 latch */
                    if (record[0x78] != 0u) {
                        record[0x78] = 0xFFu;
                        budget--;
                    }
                    break;
                case 2: case 5:                /* 1631:1347 b0057 0..2 */
                    if (record[0x77] < 2u) {
                        record[0x77]++;
                        budget--;
                    }
                    break;
                case 3:                        /* 1631:136D */
                    budget = 0;
                    record[0x1F] = 0u;
                    story_set_e484(host, &out);
                    break;
                case 4:                        /* 1631:1393 */
                    budget -= (int)story_mark163e(record, 0x55, 1, host);
                    break;
                default:
                    break;
                }
                break;
            }
            case 0x20: {                       /* 1631:13B5 counters */
                u16 r1 = story_roll_1d6(host);
                if (r1 > 3u) {
                    budget -= (int)story_mark163e(record, 0x53, 2, host);
                    break;
                } else {
                    u16 r2 = story_roll_1d6(host);
                    if (r2 > 3u) {             /* b0055 cap 3 */
                        budget--;
                        record[0x75]++;
                        if (record[0x75] >= 3u) {
                            budget = 0;
                            record[0x20] = 0u;
                            story_set_e484(host, &out);
                        }
                    } else {                   /* b0056 cap 2 */
                        budget--;
                        record[0x76]++;
                        if (record[0x76] >= 2u) {
                            budget = 0;
                            record[0x20] = 0u;
                            story_set_e484(host, &out);
                        }
                    }
                }
                break;
            }
            case 0x1C: case 0x21:
                (void)story_prop_high(record, prop, &budget, host);
                break;
            case 0x1E: case 0x23:
                (void)story_prop_low(record, prop, &budget, host);
                break;
            case 0x1D: case 0x22:
                (void)story_prop_mid(record, prop, &budget, host);
                break;
            default:
                break;
            }
        }
        if (spins >= STORY_PROP_SPIN_GUARD)
            out.guard_tripped = 1;             /* C guard (OPEN) */
    }
    out.budget = (unsigned)(budget < 0 ? 0 : budget);
    return out;
}
/* --- map-number state -------------------------------------------------- */

void story_map_reset(StoryMapState *m)
{
    if (!m)
        return;
    memset(m, 0, sizeof *m);
    m->map_number = 1u;      /* EXE image [53D0]:0xFC = 01 */
}

void story_map_new_game(StoryMapState *m)
{
    if (!m)
        return;
    m->map_number = 1u;      /* 0800:5094 */
    m->field_64 = 0u;        /* 0800:509C */
}

void story_map_after_load(StoryMapState *m, u8 d310, u8 d33e)
{
    if (!m)
        return;
    m->map_number = (d310 != 0u) ? 0x0Bu : 1u;   /* 0800:341B */
    m->field_64 = (d33e != 0u) ? 0x0Cu : 0u;     /* 0800:3431 */
}

void story_map_raid(StoryMapState *m)
{
    if (!m)
        return;
    m->map_number = 0x0Bu;   /* 183B:1389 [5604]:0xFC = 0x0B */
}

unsigned story_map_begin_load(StoryMapState *m, unsigned n)
{
    unsigned eff = 0;
    if (!m)
        return 0;
    m->pass_threshold = 0x55u;                  /* 0800:2DB5 */
    m->starmap_flag = 0u;                        /* 0800:2DBF */
    if (n == 0x0Eu) {
        m->pass_threshold = 0x21u;               /* 0800:2DCB */
        m->starmap_flag = 1u;                    /* 0800:2DD1 */
        eff |= STORY_MAP_EFFECT_PASS21 | STORY_MAP_EFFECT_STARMAP;
    }
    if (n == 0x0Bu) {
        if (m->map11_latch != 1u) {              /* 0800:2E23 je skip */
            m->map11_latch = 1u;                /* 0800:2EA1 */
            eff |= STORY_MAP_EFFECT_MAP11_ICONS;
        }
    } else if (m->map11_latch != 0u) {           /* 0800:2EB2 je skip */
        m->map11_latch = 0u;                    /* 0800:469F */
        eff |= STORY_MAP_EFFECT_RESTORE_ICONS;
    }
    /* 0800:2EC9: je/je/jl - the MTP read is skipped for 1, 0xB and >= 0xE. */
    if (!(n == 1u || n == 0x0Bu || n >= 0x0Eu))
        eff |= STORY_MAP_EFFECT_MTP_LOAD;
    return eff;
}

size_t story_map_file_name(unsigned n, char *buf, size_t cap)
{
    int len;
    if (!buf || cap == 0)
        return 0;
    len = snprintf(buf, cap, "MAP%u.MTP", n & 0xFFFFu);
    if (len < 0 || (size_t)len >= cap)
        return 0;
    return (size_t)len;
}

const char *story_map_icon_name(const StoryMapState *m)
{
    return (m && m->map11_latch != 0u) ? "DESTRUCT.ICN" : "BTTLTECH.ICN";
}

/* --- NPC schedule helpers (0800:24C2) --------------------------------- */

u8 story_npc_hi_nibble(u8 d398)
{
    return (u8)(d398 >> 4);
}

u8 story_npc_lo_nibble(u8 d398)
{
    return (u8)(d398 & 0x0Fu);
}

u8 story_npc_pack(u8 hi, u8 lo)
{
    return (u8)((hi << 4) | (lo & 0x0Fu));
}

int story_npc_timer_tick(u8 *d399, int slot0_trigger)
{
    if (!d399 || *d399 == 0u)
        return 0;
    if (slot0_trigger)
        *d399 = 0xFFu;
    (*d399)--;
    return *d399 == 0u;
}

u8 story_npc_remap(u8 old, const u8 lookup[8])
{
    if (!lookup)
        return old;
    return (u8)((old << 4) | lookup[old & 7u]);
}

/* --- marker arrays ----------------------------------------------------- */

void story_marker_append(u8 *d457, u8 *d497, u8 *d4d7, u8 *d517,
                         u16 *index, u8 id, u16 word_a, u16 word_b)
{
    u16 idx;
    if (!index)
        return;
    idx = *index;
    if (idx < STORY_MARK_N) {                   /* C guard; original 0..0x3F */
        if (d457)
            d457[idx] = id;
        if (d497)
            d497[idx] = (u8)((word_a | word_b) >> 8);
        if (d4d7)
            d4d7[idx] = (u8)(word_a & 0x7Fu);
        if (d517)
            d517[idx] = (u8)(word_b & 0x7Fu);
    }
    idx++;
    if (idx > 0x3Fu)
        idx = 0;
    *index = idx;
}

unsigned story_marker_clear_tagged_id(u8 *d457, u8 *d497, u8 *d4d7,
                                      size_t n, u8 id)
{
    size_t i;
    unsigned cleared = 0;
    if (!d457)
        return 0;
    for (i = 0; i < n; i++) {
        if ((d457[i] & 0x7Eu) == 0x7Cu && d497 && d497[i] == id) {
            if (d4d7)
                d4d7[i] = 0u;
            d497[i] = 0u;
            d457[i] = 0u;
            cleared++;
        }
    }
    return cleared;
}

unsigned story_marker_clear_tagged(u8 *d457, u8 *d497, u8 *d4d7, size_t n)
{
    size_t i;
    unsigned cleared = 0;
    if (!d457)
        return 0;
    for (i = 0; i < n; i++) {
        if ((d457[i] & 0x7Eu) == 0x7Cu) {
            if (d4d7)
                d4d7[i] = 0u;
            if (d497)
                d497[i] = 0u;
            d457[i] = 0u;
            cleared++;
        }
    }
    return cleared;
}

void story_marker_unpack(u8 d497, u8 d4d7, u8 d517, u16 *x, u16 *y)
{
    if (x)
        *x = (u16)(((u16)(d497 & 0x0Fu) << 8) | d4d7);
    if (y)
        *y = (u16)(((u16)(d497 & 0xF0u) << 8) | d517);
}

u8 story_marker_anim_toggle(u8 id)
{
    if ((id & 0x7Eu) == 0x7Cu)
        id ^= 1u;
    return id;
}
